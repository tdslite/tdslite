/**
 * ____________________________________________________
 * Network implementation compatible with Official arduino
 * ethernet library's EthernetClient. Also compatible with
 * other implementations that implements the same interface.
 * (e.g. WiFiClient)
 *
 * @file   tdsl_netimpl_arduino.hpp
 * @author mkg <me@mustafagilor.com>
 * @date   20.04.2022
 *
 * SPDX-License-Identifier: MIT
 * ____________________________________________________
 */

#ifndef TDSL_NET_NETIMPL_ARDUINO_HPP
#define TDSL_NET_NETIMPL_ARDUINO_HPP

#include <tdslite-net/base/network_io_base.hpp>

#include <tdslite/util/tdsl_span.hpp>
#include <tdslite/util/tdsl_macrodef.hpp>
#include <tdslite/util/tdsl_expected.hpp>

namespace tdsl { namespace net {

    /**
     * Synchronous networking code for Arduino-like devices.
     *
     * This implementation does not depend on any concrete type and will
     * work with any EthernetClientType class that provides the following
     * public API interface:
     *
     * - A write function that can be called with `const unsigned char* buf, unsigned long len`
     *   * Should write the content to the network buffer
     * - connect() function that can be called with `const char* host, unsigned short port`
     *   * Must try to establish connection to host:port
     * - read() function that can be called with `unsigned char* buf, unsigned long amount`
     *   * Transfers 'exactly' amount bytes to the 'buf'. 'buf' is guaranteed to have 'amount'
     *     bytes of space.
     * - `stop()` function
     *
     * Also, the implementation depends on following global free functions as well:
     *
     *  * millis()   -> milliseconds obtained from a steady clock
     *  * delay(ms)  -> must put current caller to sleep for at least ms milliseconds
     */
    template <typename EthernetClientType>
    struct tdsl_netimpl_arduino : public network_io_base<tdsl_netimpl_arduino<EthernetClientType>> {

        using network_io_result =
            typename network_io_base<tdsl_netimpl_arduino<EthernetClientType>>::network_io_result;

        /**
         * Error codes of do_send()
         */
        enum e_send_error : tdsl::int32_t
        {
            // Writing failed; the connection is closed
            write_failed     = -1,
            // A TDS packet is larger than a TLS record of the client can
            // hold (see set_tls_client()). Nothing is sent, and the
            // connection stays usable.
            packet_too_large = -2,
            // do_send() was given a header that isn't directly in front of
            // the message (see network_io_base::as_packet()). Nothing is
            // sent, and the connection stays usable.
            not_contiguous   = -3,
        };

        /**
         * The default for set_tls_client()'s max_record_payload: the ESP32
         * Arduino core's NetworkClientSecure (WiFiClientSecure) puts up to
         * 4096 bytes into a TLS record.
         */
        static constexpr tdsl::uint32_t k_default_tls_max_record_payload = {4096};

        /**
         * The default for set_receive_timeout()
         */
        static constexpr tdsl::uint32_t k_default_receive_timeout_ms = {30000};

        // --------------------------------------------------------------------------------

        /**
         * Construct a new tdsl driver object
         *
         * @param [in] network_io_buffer Network I/O buffer
         */
        template <tdsl::uint32_t BufSize, typename... Args>
        inline tdsl_netimpl_arduino(tdsl::uint8_t (&network_io_buffer) [BufSize], Args &&... args) :
            net_client(TDSL_FORWARD(args)...) {
            this->network_buffer = tdsl::tdsl_buffer_object{network_io_buffer};
        }

        // --------------------------------------------------------------------------------

        /**
         * Construct a new tdsl driver object
         *
         * @param [in] network_io_buffer Network I/O buffer
         */
        template <typename... Args>
        inline tdsl_netimpl_arduino(tdsl::byte_span network_io_buffer, Args &&... args) :
            net_client(TDSL_FORWARD(args)...) {
            this->network_buffer = tdsl::tdsl_buffer_object{network_io_buffer};
        }

        // --------------------------------------------------------------------------------

        /**
         * The client object, e.g. to configure a TLS client (CA
         * certificate, ALPN) before connecting.
         */
        inline EthernetClientType & client() noexcept {
            return net_client;
        }

        // --------------------------------------------------------------------------------

        /**
         * Tell whether the client encrypts the connection with TLS (e.g.
         * WiFiClientSecure). Its connections are then TDS 8.0 "strict"
         * ones: the TLS handshake comes first, and everything after it, the
         * login included, is encrypted. The client does the TLS part
         * (including checking the server's certificate), so it must be
         * configured for that.
         *
         * SQL Server drops a strict connection when a TDS packet arrives in
         * more than one TLS record. tdslite writes each packet with a single
         * write() call, and refuses a packet larger than
         * @p max_record_payload, the most data the client puts into one
         * record. A packet is at most the TDS packet size (4096 by default,
         * see connection_parameters::packet_size).
         *
         * @param [in] enabled            The client encrypts the connection
         * @param [in] max_record_payload The most data the client puts into
         *                                one TLS record
         */
        inline void set_tls_client(bool enabled, tdsl::uint32_t max_record_payload =
                                                     k_default_tls_max_record_payload) noexcept {
            tls_client             = enabled;
            tls_max_record_payload = max_record_payload;
        }

        // --------------------------------------------------------------------------------

        /**
         * How long to wait for more of a response before giving up on it
         * (30 seconds by default). Raise it for requests that take longer
         * than that before sending their result.
         *
         * When the time is up, the request fails with a network error and
         * the connection is closed: the rest of the response may still
         * arrive, and it would otherwise be read as the response to the
         * next request. Reconnect before the next request.
         *
         * @param [in] timeout_ms Timeout, in milliseconds
         */
        inline void set_receive_timeout(tdsl::uint32_t timeout_ms) noexcept {
            receive_timeout_ms = timeout_ms;
        }

        // --------------------------------------------------------------------------------

        /**
         * Try to connect to the target endpoint @p target : @p port
         *
         * @param [in] target Host name or IP address
         * @param [in] port Port number
         * @return 0 if connection is successful, implementation-specific error code
         *         otherwise.
         */
        template <typename T>
        TDSL_SYMBOL_VISIBLE tdsl::expected<tdsl::traits::true_type, int>
        do_connect(T target, tdsl::uint16_t port) {
            // Disconnect if already connected
            do_disconnect();

            int cr      = 0;
            int retries = this->conn_retry_count;

            // There may be residue data in network buffer
            // Reset it to ensure a clean start
            this->network_buffer.get_writer()->reset();

            tdsl::char_view destination_host{};

            // Given that @p target can be a progmem string,
            // we need to ensure that it is in SRAM before passing
            // it to `connect` function. For that, instead of allocating
            // a new buffer, we use the network buffer since it's sufficiently
            // large free space not yet in use for anything.

            // `connect` expects a NUL-terminated string, so there must be
            // space for the NUL terminator as well.
            if (target.size_bytes() < this->network_buffer.get_writer()->remaining_bytes()) {

                auto w = this->network_buffer.get_writer();
                for (auto c : target) {
                    auto wr = w->write(c);
                    (void) wr;
                }
                // The buffer may contain stale data after the host name
                auto wr = w->write(char{'\0'});
                (void) wr;
                destination_host = w->inuse_span().template rebind_cast<const char>();
            }
            else {
                return tdsl::unexpected(-99); // FIXME: proper error code
            }

            // Retry up to MAX_CONNECT_ATTEMPTS times.
            while (retries--) {
                TDSL_DEBUG_PRINTLN("... attempting to connect to %s:%d, %d retries remaining ...",
                                   destination_host.data(), port, retries);
                cr = net_client.connect(destination_host.data(), port);
                if (cr == 1) {
                    TDSL_DEBUG_PRINTLN("... connected to --> %d.%d.%d.%d:%d ...",
                                       net_client.remoteIP() [0], net_client.remoteIP() [1],
                                       net_client.remoteIP() [2], net_client.remoteIP() [3],
                                       net_client.remotePort());
                    break;
                }

                TDSL_DEBUG_PRINTLN("... connection attempt failed (%d) ...", cr);
                delay(this->conn_retry_delay_ms);
            }

            // Reset the network buffer so it's ready to
            // use by its real purpose
            this->network_buffer.get_writer()->reset();

            if (cr == 1) {
                this->strict_encryption = tls_client;
                return tdsl::traits::true_type{};
            }
            return tdsl::unexpected(cr);
        }

        // --------------------------------------------------------------------------------

        TDSL_SYMBOL_VISIBLE tdsl::int32_t do_disconnect() {
            net_client.stop();
            this->strict_encryption = false;
            return 0;
        }

        // --------------------------------------------------------------------------------

        /**
         * Send a TDS packet (@p header and @p message) to the connected
         * endpoint, in a single write: network_io_base puts the header
         * directly in front of the message. Two writes would cost an extra
         * small TCP segment per packet, and with Nagle's algorithm on, a
         * delayed ACK wait. On a TLS connection, it also keeps the packet in
         * one TLS record (see set_tls_client()).
         *
         * @return 0 on success, e_send_error otherwise
         */
        TDSL_SYMBOL_VISIBLE tdsl::int32_t do_send(byte_view header, byte_view message) noexcept {
            const auto packet = this->as_packet(header, message);
            if (packet.size_bytes() == 0) {
                TDSL_DEBUG_PRINTLN("tdsl_netimpl_arduino::do_send(...) -> error, the header "
                                   "must be directly in front of the message");
                return e_send_error::not_contiguous;
            }
            if (this->strict_encryption && packet.size_bytes() > tls_max_record_payload) {
                TDSL_DEBUG_PRINTLN("tdsl_netimpl_arduino::do_send(...) -> error, a TDS packet "
                                   "of %u bytes doesn't fit into a TLS record of the client "
                                   "(%u bytes): use a smaller TDS packet size",
                                   static_cast<unsigned>(packet.size_bytes()),
                                   static_cast<unsigned>(tls_max_record_payload));
                return e_send_error::packet_too_large;
            }
            if (static_cast<tdsl::size_t>(net_client.write(packet.data(), packet.size_bytes())) !=
                packet.size_bytes()) {
                // A partially written packet leaves the connection in an
                // unknown state, so it can't be used anymore.
                TDSL_DEBUG_PRINTLN("tdsl_netimpl_arduino::do_send(...) -> error, write failed, "
                                   "disconnecting");
                do_disconnect();
                return e_send_error::write_failed;
            }
            net_client.flush();
            return 0;
        }

        // --------------------------------------------------------------------------------

        /**
         * Read exactly @p dst_buf.size() bytes from socket
         *
         * @param [in] dst_buf Destination
         */
        TDSL_SYMBOL_VISIBLE auto do_recv(tdsl::uint32_t transfer_exactly, byte_span dst_buf)
            -> network_io_result {

            enum class errc : int
            {
                disconnected           = -1,
                timeout                = -2,
                not_enough_capacity    = -3,
                unexpected_read_amount = -99
            };

            // How long to wait before checking for data again. Short: a
            // longer wait adds up to that much to every packet that hasn't
            // fully arrived yet (300 ms made large results ~20x slower).
            const tdsl::uint32_t poll_interval = 1, timeout = receive_timeout_ms;

            if (transfer_exactly > dst_buf.size_bytes()) {
                // Destination buffer does not have the capacity
                return tdsl::unexpected(static_cast<int>(errc::not_enough_capacity));
            }

            // When we started waiting. The elapsed time is calculated with
            // unsigned subtraction, which gives the correct result even if
            // millis() wraps around (every ~49.7 days with 32-bit millis()).
            const tdsl::uint32_t start = static_cast<tdsl::uint32_t>(millis());

            // amount of bytes we've been able to
            // pull from the client so far
            tdsl::uint32_t bytes_recvd = {0};

            do {

                if (not net_client.available()) {
                    delay(poll_interval);
                }
                else {

                    const auto amount_demanded = transfer_exactly - bytes_recvd;

                    // Read as much data as we can right now.
                    const auto read_amount =
                        net_client.read(dst_buf.data() + bytes_recvd, amount_demanded);

                    TDSL_TRACE_PRINTLN(
                        "tdsl_netimpl_arduino::do_recv(...) -> read amount: %u, demanded:%u",
                        read_amount, amount_demanded);

                    if (read_amount == 0) {
                        TDSL_DEBUG_PRINTLN(
                            "tdsl_netimpl_arduino::do_recv(...) -> ret 0, disconnected");
                        // disconnected
                        do_disconnect();
                        return tdsl::unexpected(static_cast<int>(errc::disconnected)); // error case
                    }
                    else if (read_amount < 0) {
                        TDSL_TRACE_PRINTLN(
                            "tdsl_netimpl_arduino::do_recv(...) -> ret <0, no data avail, waiting");
                        // No data available, so wait for some time
                        delay(poll_interval);
                    }
                    else {
                        if (static_cast<tdsl::uint32_t>(read_amount) > amount_demanded) {
                            TDSL_ASSERT(false);
                            // This cannot happen in a normal implementation
                            // i.e. the client's read() function is buggy.
                            return tdsl::unexpected(static_cast<int>(errc::unexpected_read_amount));
                        }
                        TDSL_ASSERT((bytes_recvd + read_amount) <= transfer_exactly);
                        // Data received
                        bytes_recvd += read_amount;
                    }
                }

                // Do not report a timeout if all the data has arrived. The
                // received data would be lost otherwise.
                if (bytes_recvd == transfer_exactly) {
                    break;
                }

                if ((static_cast<tdsl::uint32_t>(millis()) - start) >= timeout) {
                    // timeout
                    TDSL_DEBUG_PRINTLN("tdsl_netimpl_arduino::do_recv(...) -> error, time out!");
                    // The rest of the response may still arrive: it must not
                    // be read as the next request's response.
                    do_disconnect();
                    return tdsl::unexpected(static_cast<int>(errc::timeout));
                }

            } while (!(bytes_recvd == transfer_exactly));

            TDSL_TRACE_PRINTLN("tdsl_netimpl_arduino::do_recv(...) -> received %u bytes",
                               bytes_recvd);

            TDSL_ASSERT(bytes_recvd == transfer_exactly);
            return bytes_recvd;
        }

        // --------------------------------------------------------------------------------

        TDSL_SYMBOL_VISIBLE auto do_recv(tdsl::uint32_t transfer_exactly) noexcept
            -> network_io_result {
            auto writer          = this->network_buffer.get_writer();
            const auto rem_space = writer->remaining_bytes();

            if (transfer_exactly > rem_space) {
                TDSL_DEBUG_PRINTLN("tdsl_netimpl_arduino::do_recv(...) -> error, not enough "
                                   "space in recv buffer (%u vs " TDSL_SIZET_FORMAT_SPECIFIER ")",
                                   transfer_exactly, rem_space);
                TDSL_ASSERT(0);
                return tdsl::unexpected(-2);
            }
            auto free_space_span = writer->free_span();
            auto result          = do_recv(transfer_exactly, free_space_span);

            if (result) {
                writer->advance(static_cast<tdsl::int32_t>(transfer_exactly));
            }

            return result;
        }

    private:
        // --------------------------------------------------------------------------------

        /**
         * The client instance. Any client type compatible with
         * arduino's EthernetClient interface will work with this
         * class.
         */
        EthernetClientType net_client;

        // Whether net_client encrypts the connection (set_tls_client())
        bool tls_client                       = {false};

        // The most data net_client puts into one TLS record
        tdsl::uint32_t tls_max_record_payload = {k_default_tls_max_record_payload};

        // How long do_recv() waits for data (set_receive_timeout())
        tdsl::uint32_t receive_timeout_ms     = {k_default_receive_timeout_ms};
    };
}} // namespace tdsl::net

#endif