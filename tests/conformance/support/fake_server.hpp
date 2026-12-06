/**
 * _________________________________________________
 * TDS 7.1 conformance harness: in-memory transport
 * and scripted fake server
 *
 * The fake server:
 *  - receives the client's packets, checks every packet
 *    header against MS-TDS 2.2.3.1 as it arrives, and
 *    reassembles them into client messages,
 *  - releases the next scripted response only after the
 *    client has sent a complete message (EOM), so a client
 *    that reads before finishing its request is caught,
 *  - can deliver the response in small reads, cut the
 *    connection at any byte, or close after the response.
 *
 * Every header problem is recorded as a violation string
 * that cites the spec section. The test fixture fails the
 * test if any violation was recorded.
 *
 * @file   fake_server.hpp
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#ifndef TDSL_CONFORMANCE_FAKE_SERVER_HPP
#define TDSL_CONFORMANCE_FAKE_SERVER_HPP

#include "wire.hpp"
#include "tds71_spec.hpp"

#include <tdslite-net/base/network_io_base.hpp>
#include <tdslite/util/tdsl_span.hpp>
#include <tdslite/util/tdsl_expected.hpp>

#include <cstring>
#include <deque>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace tds71 {

    /**
     * One TDS packet as the client sent it
     */
    struct client_packet {
        std::uint8_t type     = 0;
        std::uint8_t status   = 0;
        std::uint16_t length  = 0;
        std::uint16_t spid    = 0;
        std::uint8_t packetid = 0;
        std::uint8_t window   = 0;
        bytes data; // packet data, header excluded
    };

    /**
     * One complete client message (packets up to and including EOM)
     */
    struct client_message {
        std::uint8_t type = 0;
        std::vector<client_packet> packets;
        bytes payload; // concatenated packet data
    };

    /**
     * A scripted server reaction to one client message
     */
    struct exchange {
        // The raw bytes (one or more packets) the server sends back
        bytes response;
        // Close the connection after sending `cut_at` bytes of the
        // response (the rest is never delivered)
        std::size_t cut_at = std::numeric_limits<std::size_t>::max();
        // Send nothing at all and close the connection
        bool close_instead = false;
    };

    // --------------------------------------------------------------------------------

    struct fake_server {

        // ----- configuration -------------------------------------------------------

        // Largest number of bytes handed out per read (fragmentation tests)
        std::size_t max_read      = std::numeric_limits<std::size_t>::max();

        // Fail connect() attempts
        bool refuse_connections   = false;

        // The largest packet the client may send right now. Before and
        // during login this is the packet size the client asked for in
        // LOGIN7 (capped at the default, see tds71::k_default_packet_size);
        // after an ENVCHANGE(4) it is the value the server announced
        // (2.2.7.9: "Both the client and the server MUST start using this
        // value for packet size with the message following the login
        // response message.").
        std::uint32_t max_client_packet = k_max_packet_size;

        // ----- state ---------------------------------------------------------------

        std::deque<exchange> script;
        std::vector<client_message> messages; // complete messages, in order
        client_message partial;               // packets of the message being received
        // Conformance violations seen on the wire
        struct wire_violation {
            std::string text;
            std::string deviation; // known deviation ID (deviations.hpp), if any
        };
        std::vector<wire_violation> violations;

        bytes rx;              // bytes the client can read now
        std::size_t rx_pos = 0;

        bool connected            = false;
        std::size_t connect_count = 0;
        std::size_t disconnect_count = 0;
        std::size_t reads_without_response = 0;

        // ----- script helpers ------------------------------------------------------

        fake_server & then_respond(bytes response) {
            exchange e;
            e.response = std::move(response);
            script.push_back(std::move(e));
            return *this;
        }

        fake_server & then_respond_cut(bytes response, std::size_t cut_at) {
            exchange e;
            e.response = std::move(response);
            e.cut_at   = cut_at;
            script.push_back(std::move(e));
            return *this;
        }

        fake_server & then_close() {
            exchange e;
            e.close_instead = true;
            script.push_back(std::move(e));
            return *this;
        }

        void violation(const std::string & spec_section, const std::string & what,
                       const std::string & deviation_id = std::string{}) {
            violations.push_back({"[MS-TDS " + spec_section + "] " + what, deviation_id});
        }

        // ----- transport side (called by loopback_net) -----------------------------

        bool on_connect() {
            if (refuse_connections) {
                return false;
            }
            connected = true;
            connect_count++;
            // A new TCP connection: nothing is in flight
            rx.clear();
            rx_pos  = 0;
            partial = client_message{};
            return true;
        }

        void on_disconnect() {
            if (connected) {
                disconnect_count++;
            }
            connected = false;
        }

        /**
         * One packet from the client (header + data, as one write)
         */
        bool on_packet(const std::uint8_t * p, std::size_t n) {
            if (not connected) {
                violation("3.2.5", "the client sent a packet over a closed connection");
                return false;
            }
            if (n < k_packet_header_size) {
                violation("2.2.3.1", "a packet shorter than the 8-byte header was sent");
                return true;
            }

            client_packet pkt;
            pkt.type     = p [0];
            pkt.status   = p [1];
            pkt.length   = static_cast<std::uint16_t>((p [2] << 8) | p [3]);
            pkt.spid     = static_cast<std::uint16_t>((p [4] << 8) | p [5]);
            pkt.packetid = p [6];
            pkt.window   = p [7];
            pkt.data.assign(p + k_packet_header_size, p + n);

            check_header(pkt, n);

            if (rx_pos < rx.size()) {
                violation("3.2.5.8",
                          "the client sent a new request before reading the whole response "
                          "to the previous one");
            }

            if (not partial.packets.empty() && partial.type != pkt.type) {
                violation("2.2.3.1.1",
                          "packet type changed within a message (" + std::to_string(partial.type) +
                              " -> " + std::to_string(pkt.type) + ")");
            }
            partial.type = pkt.type;
            partial.payload.insert(partial.payload.end(), pkt.data.begin(), pkt.data.end());
            partial.packets.push_back(std::move(pkt));

            if (partial.packets.back().status & k_status_eom) {
                messages.push_back(std::move(partial));
                partial = client_message{};
                release_next_response();
            }
            return true;
        }

        /**
         * Read exactly @p n bytes for the client. Fails (like a closed
         * connection) when fewer bytes are available: the fake server
         * has nothing more to say, so waiting would hang.
         */
        bool on_read(std::uint8_t * dst, std::size_t n) {
            if (not connected) {
                return false;
            }
            if (rx_pos >= rx.size() && not partial.packets.empty()) {
                reads_without_response++;
                violation("3.2.5.8", "the client read before finishing its request (no EOM yet)");
            }
            std::size_t done = 0;
            while (done < n) {
                if (rx_pos >= rx.size()) {
                    return false;
                }
                std::size_t chunk = n - done;
                if (chunk > max_read) {
                    chunk = max_read;
                }
                if (chunk > rx.size() - rx_pos) {
                    chunk = rx.size() - rx_pos;
                }
                std::memcpy(dst + done, rx.data() + rx_pos, chunk);
                rx_pos += chunk;
                done += chunk;
            }
            return true;
        }

        std::size_t unread_bytes() const {
            return rx.size() - rx_pos;
        }

    private:
        bool closing_after_rx = false;

        void release_next_response() {
            if (script.empty()) {
                // No scripted reply: the client will time out / see a disconnect
                return;
            }
            exchange e = std::move(script.front());
            script.pop_front();
            if (e.close_instead) {
                on_disconnect();
                return;
            }
            const std::size_t n = e.response.size() < e.cut_at ? e.response.size() : e.cut_at;
            rx.insert(rx.end(), e.response.begin(),
                      e.response.begin() + static_cast<std::ptrdiff_t>(n));
        }

        void check_header(const client_packet & pkt, std::size_t wire_size) {
            std::ostringstream ctx;
            ctx << "packet #" << partial.packets.size() << " of message #" << messages.size()
                << " (type " << static_cast<unsigned>(pkt.type) << ")";

            if (not is_client_packet_type(pkt.type)) {
                violation("2.2.3.1.1", ctx.str() + ": not a client message type");
            }
            if (pkt.length != wire_size) {
                violation("2.2.3.1.3", ctx.str() + ": Length " + std::to_string(pkt.length) +
                                           " differs from the packet's size " +
                                           std::to_string(wire_size));
            }
            if (pkt.length > max_client_packet) {
                violation("2.2.3.1.3", ctx.str() + ": Length " + std::to_string(pkt.length) +
                                           " exceeds the packet size in effect (" +
                                           std::to_string(max_client_packet) + ")");
            }
            if (pkt.status & ~k_status_defined_mask_71) {
                violation("2.2.3.1.2", ctx.str() + ": undefined Status bits set (0x" +
                                           hex(bytes{pkt.status}) + ")");
            }
            if (pkt.window != 0) {
                violation("2.2.3.1.6", ctx.str() + ": Window MUST be 0x00, is 0x" +
                                           hex(bytes{pkt.window}));
            }
            // "Starting with TDS 7.3, the Length MUST be the negotiated packet
            // size when sending a packet from client to server, unless it is
            // the last packet of a request" (2.2.3.1.3). Not required in 7.1,
            // so a short non-final packet is only an advisory here.
            if (not(pkt.status & k_status_eom) && pkt.length != max_client_packet) {
                advisories.push_back("[MS-TDS 2.2.3.1.3] " + ctx.str() + ": non-final packet of " +
                                     std::to_string(pkt.length) +
                                     " bytes, smaller than the packet size in effect (" +
                                     std::to_string(max_client_packet) +
                                     "); a MUST only from TDS 7.3 on");
            }
            // PacketID (2.2.3.1.5): "Each time packet data is sent, the value
            // of PacketID is incremented by 1, modulo 256." The first value
            // is the implementation's choice (0 or 1, note <7>), but within
            // a message 2.2.3.2 makes it a MUST: "the PacketID field of
            // subsequent packets MUST be incremented as defined in section
            // 2.2.3.1.5." (Servers currently ignore it, 2.2.3.1.5.)
            if (not partial.packets.empty()) {
                const std::uint8_t expected_id =
                    static_cast<std::uint8_t>(partial.packets.back().packetid + 1);
                if (pkt.packetid != expected_id) {
                    violation("2.2.3.2", ctx.str() + ": PacketID " +
                                             std::to_string(pkt.packetid) + ", expected " +
                                             std::to_string(expected_id) +
                                             " (incremented from the previous packet)",
                              "DEV-PACKETID");
                }
            }
            if (pkt.spid != 0) {
                advisories.push_back("[MS-TDS 2.2.3.1.4] " + ctx.str() +
                                     ": SPID is not 0x0000 (MAY send the server's SPID)");
            }
        }

    public:
        // SHOULD-level findings: reported, but don't fail tests
        std::vector<std::string> advisories;
    };

    // --------------------------------------------------------------------------------

    /**
     * tdslite network implementation backed by fake_server
     */
    struct loopback_net : public tdsl::net::network_io_base<loopback_net> {

        loopback_net(fake_server & server, tdsl::byte_span buffer) : srv(server) {
            this->network_buffer = tdsl::tdsl_buffer_object{buffer};
        }

        template <typename T>
        tdsl::expected<tdsl::traits::true_type, int> do_connect(T target, tdsl::uint16_t port) {
            do_disconnect();
            this->network_buffer.get_writer()->reset();
            last_host.clear();
            for (auto c : target) {
                last_host.push_back(static_cast<char16_t>(c));
            }
            last_port = port;
            if (not srv.on_connect()) {
                return tdsl::unexpected(-1);
            }
            return tdsl::traits::true_type{};
        }

        tdsl::int32_t do_disconnect() {
            srv.on_disconnect();
            return 0;
        }

        tdsl::int32_t do_send(tdsl::byte_view header, tdsl::byte_view message) noexcept {
            const auto packet = as_packet(header, message);
            if (packet.size_bytes() == 0) {
                return -3;
            }
            return srv.on_packet(packet.data(), packet.size_bytes()) ? 0 : -1;
        }

        auto do_recv(tdsl::uint32_t transfer_exactly, tdsl::byte_span dst)
            -> tdsl::expected<tdsl::uint32_t, tdsl::int32_t> {
            if (dst.size_bytes() < transfer_exactly) {
                return tdsl::unexpected(-3);
            }
            if (not srv.on_read(dst.data(), transfer_exactly)) {
                do_disconnect();
                return tdsl::unexpected(-1);
            }
            return transfer_exactly;
        }

        auto do_recv(tdsl::uint32_t transfer_exactly)
            -> tdsl::expected<tdsl::uint32_t, tdsl::int32_t> {
            auto writer = this->network_buffer.get_writer();
            if (transfer_exactly > writer->remaining_bytes()) {
                return tdsl::unexpected(-2);
            }
            auto result = do_recv(transfer_exactly, writer->free_span());
            if (result) {
                writer->advance(static_cast<tdsl::int32_t>(transfer_exactly));
            }
            return result;
        }

        fake_server & srv;
        std::u16string last_host;
        tdsl::uint16_t last_port = 0;
    };

} // namespace tds71

#endif
