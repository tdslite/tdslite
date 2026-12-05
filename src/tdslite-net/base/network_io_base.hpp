/**
 * ____________________________________________________
 * Base class for network I/O implementations
 *
 * @file   network_io_base.hpp
 * @author mkg <me@mustafagilor.com>
 * @date   25.04.2022
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#ifndef TDSL_NET_NETWORK_IO_BASE_HPP
#define TDSL_NET_NETWORK_IO_BASE_HPP

#include <tdslite-net/base/network_io_contract.hpp>

#include <tdslite/detail/tdsl_callback.hpp>
#include <tdslite/detail/tdsl_message_type.hpp>
#include <tdslite/detail/tdsl_send_status.hpp>
#include <tdslite/detail/tdsl_message_token_type.hpp>
#include <tdslite/detail/tdsl_envchange_type.hpp>
#include <tdslite/detail/tdsl_packet_handler_result.hpp>
#include <tdslite/detail/tdsl_message_status.hpp>
#include <tdslite/detail/tdsl_tds_header.hpp>

#include <tdslite/util/tdsl_span.hpp>
#include <tdslite/util/tdsl_macrodef.hpp>
#include <tdslite/util/tdsl_binary_reader.hpp>
#include <tdslite/util/tdsl_debug_print.hpp>
#include <tdslite/util/tdsl_type_traits.hpp>
#include <tdslite/util/tdsl_expected.hpp>
#include <tdslite/util/tdsl_buffer_object.hpp>
#include <tdslite/util/tdsl_type_traits.hpp>

namespace tdsl {

    struct string_view;
    struct wstring_view;
    struct progmem_string_view;

    namespace net {

        /**
         * Base network type
         *
         * @tparam Implementation Concrete network implementation type
         */
        template <typename Implementation>
        struct network_io_base : private network_io_contract<Implementation> {
        private:
            inline Implementation & impl() noexcept {
                return static_cast<Implementation &>(*this);
            }

        public:
            using network_io_result      = expected<tdsl::size_t, tdsl::int32_t>;
            using tds_msg_handler_result = packet_handler_result<bool, false>;

            /**
             * Packet data callback
             *
             * Returns amount of needed bytes, if any.
             */
            using tds_packet_data_callback =
                callback<void, tdsl::uint32_t (*)(void *, tdsl::detail::e_tds_message_type,
                                                  tdsl::binary_reader<tdsl::endian::little> &)>;

            enum class e_conection_state : tdsl::int8_t
            {
                attempt_in_progress = 0,
                connected           = 1,
                disconnected        = -1,
                connection_failed   = -2,
                resolve_failed      = -3,
            };

            using connection_state_callback_ctx =
                callback<void, void (*)(/*user_ptr*/ void *, e_conection_state)>;

            network_io_base() noexcept {
                if (tds_packet_size <= 512) {
                    TDSL_ASSERT(0);
                    TDSL_UNREACHABLE;
                }
            }

            /**
             * Connect to @p host: @p port
             *
             * @param [in] host Hostname or IP address
             * @param [in] port TCP port number
             * @return int 0 if connection is successful, false otherwise.
             */
            template <typename T, traits::enable_when::same_any_of<T, string_view, wstring_view,
                                                                   progmem_string_view> = true>
            TDSL_NODISCARD inline tdsl::expected<tdsl::traits::true_type, int>
            connect(T host, tdsl::uint16_t port) noexcept {
                return static_cast<Implementation &>(*this).do_connect(host, port);
            }

            /**
             * Give up on the response currently being received.
             *
             * The rest of the response (if any) is still on its way, and
             * nothing tells where it ends: the next request would read it
             * as its own response (e.g. the previous query's result, as a
             * success). The only way to keep the stream in step is to close
             * the connection, so that the next request fails instead and
             * the application reconnects.
             *
             * @param [in] processed Number of complete TDS messages so far
             *
             * @return @p processed
             */
            inline tdsl::uint32_t abandon_response(tdsl::uint32_t processed) noexcept {
                network_buffer.get_writer()->reset();
                impl().do_disconnect();
                return processed;
            }

            /**
             * Whether the last response had an item (e.g. a row, the column
             * metadata or a message) larger than the network buffer. Such a
             * response is given up on, and the connection closed (see
             * abandon_response()).
             */
            inline bool is_response_too_large() const noexcept {
                return response_too_large;
            }

            /**
             * Receive one, complete TDS PDU.
             */
            tdsl::uint32_t do_receive_tds_pdu() noexcept {
                TDSL_ASSERT_MSG(not(network_buffer.get_underlying_view().data() == nullptr),
                                "The network implementation MUST initialize network_buffer prior "
                                "any network I/O!");

                response_too_large = false;

                /**
                 * TDS packet data can span multiple TDS messages.
                 * In such scenarios, each TDS message will have its
                 * EOM flag set to false except the last TDS message
                 * for the packet data.
                 */
                bool eom_flag                              = {false};

                /**
                 * The amount of successfully read TDS messages.
                 * (for diagnostic purposes only)
                 */
                tdsl::uint32_t processed_tds_message_count = 0;

                /**
                 * The main TDS message receive loop.
                 *
                 * The loop is mildly stream-based, meaning it will not
                 * wait for a whole TDS packet data to arrive before
                 * delivering the data down to parsing, but it waits until
                 * we have a complete TDS message before doing so.
                 *
                 * The downstream parsing code immediately parses the
                 * tokens and fires the callback functions, which allows
                 * us to discard the processed data from receive buffer
                 * (e.g. a processed ROW token's data)
                 */
                do {
                    // We're using a stack buffer to read TDS header
                    // because we only need it to determine the amount of
                    // bytes to expect in the message and whether the received
                    // message is the final one. The downstream parser does
                    // not need these information. Therefore, we only read
                    // packet data into internal packet buffer of network
                    // stack, which allows us to handle fragmented packets
                    // more easily (no header data to remove from buffer)
                    tdsl::uint8_t tds_hbuf [sizeof(detail::tds_header)] = {0};
                    byte_span tds_hbuf_s{tds_hbuf};

                    // We demand exactly `k_tds_hdr_len` bytes,even if the network
                    // receive buffer has more available. This is done preventing
                    // fragmented reads. When we read the header first, we know
                    // exactly how many bytes we will need to read the whole message
                    // so the second read call becomes a `read_exactly` call too,
                    // which allows us to avoid dealing with fragmentation at TCP
                    // level.
                    const auto hdr_recv_result =
                        impl().do_recv(tds_hbuf_s.size_bytes(), tds_hbuf_s);
                    if (not hdr_recv_result) {
                        TDSL_DEBUG_PRINTLN(
                            "network_io_base::do_receive_tds_pdu(...) -> error, cannot "
                            "receive TDS header, receive error %d",
                            static_cast<int>(hdr_recv_result.error()));
                        // Whatever remains in the buffer belongs to a message
                        // that we can no longer complete, so discard it.
                        return abandon_response(processed_tds_message_count);
                    }
                    auto thdr_rdr = binary_reader<tdsl::endian::big>{tds_hbuf};

                    // Type defines the type of message. Type is a 1-byte unsigned char.
                    const tdsl::detail::e_tds_message_type message_type =
                        static_cast<tdsl::detail::e_tds_message_type>(
                            thdr_rdr.read<tdsl::uint8_t>());

                    // Status is a bit field used to indicate the message state. Status is a 1-byte
                    // unsigned char.
                    const auto status = thdr_rdr.read_raw<tdsl::detail::tds_message_status>();
                    // Length is the size of the packet including the 8 bytes in the packet header.
                    // It is the number of bytes from the start of this header to the start of the
                    // next packet header. Length is a 2-byte, unsigned short and is represented
                    // in network byte order (big-endian). The Length value MUST be greater than
                    // or equal to 512 bytes and smaller than or equal to 32,767 bytes. The default
                    // value is 4,096 bytes. Starting with TDS 7.3, the Length MUST be the
                    // negotiated packet size when sending a packet from client to server, unless it
                    // is the last packet of a request (that is, the EOM bit in Status is ON) or the
                    // client has not logged in.
                    static constexpr auto k_max_length = 32767;
                    const auto length                  = thdr_rdr.read<tdsl::uint16_t>();
                    if (length < sizeof(detail::tds_header) || length > k_max_length) {
                        // Invalid length. It comes from the server: an error,
                        // not an assertion, as for any other malformed data.
                        TDSL_DEBUG_PRINTLN("invalid tds message length %u", length);
                        return abandon_response(processed_tds_message_count);
                    }

                    // Length field includes the header length too, so subtract it
                    auto packet_data_size = length - sizeof(detail::tds_header);

                    // Pull the packet data into the network buffer and pass it down
                    // to the packet data callback. The network buffer may already
                    // contain unconsumed data from the previous packet(s) (e.g. a token
                    // that spans multiple packets), or the packet itself may simply be
                    // larger than the network buffer. Therefore, the packet data is
                    // received in chunks of at most `free space` bytes. After each chunk,
                    // the callback consumes all the complete tokens, which frees up
                    // space for the next chunk.
                    while (packet_data_size > 0) {
                        // NOTE: The writer object must not outlive this statement. The
                        // network implementation's do_recv() obtains its own writer, and
                        // there can only be one active reader/writer at a time.
                        const tdsl::size_t free_space =
                            network_buffer.get_writer()->remaining_bytes();

                        if (free_space == 0) {
                            // The callback could not consume anything from a full
                            // buffer, which means a single token is larger than the
                            // network buffer itself. We cannot make progress.
                            TDSL_DEBUG_PRINTLN(
                                "network_io_base::do_receive_tds_pdu(...) -> error, cannot "
                                "pull " TDSL_SIZET_FORMAT_SPECIFIER
                                " byte(s) of data from network, network buffer exhausted!",
                                packet_data_size);
                            response_too_large = true;
                            return abandon_response(processed_tds_message_count);
                        }

                        const tdsl::size_t chunk_size =
                            packet_data_size < free_space ? packet_data_size : free_space;

                        const auto recv_result =
                            impl().do_recv(static_cast<tdsl::uint32_t>(chunk_size));
                        if (not recv_result) {
                            TDSL_DEBUG_PRINTLN(
                                "network_io_base::do_receive_tds_pdu(...) -> error, cannot "
                                "receive " TDSL_SIZET_FORMAT_SPECIFIER
                                " byte(s) of data from network, receive error %d",
                                chunk_size, static_cast<int>(recv_result.error()));
                            return abandon_response(processed_tds_message_count);
                        }

                        packet_data_size -= chunk_size;

                        // This is a progressive reader instance. Read operations on it
                        // are committed to the underlying buffer on destruction, e.g.
                        // nmsg_rdr->read(2) causes 2 bytes from the start of the
                        // underlying buffer to be removed. Unconsumed data (e.g. a
                        // partial token) stays in the buffer for the next round.
                        auto nmsg_rdr           = network_buffer.get_reader();
                        const auto needed_bytes = packet_data_cb(message_type, *nmsg_rdr);
                        if (needed_bytes) {
                            TDSL_TRACE_PRINTLN("network_io_base::do_receive_tds_pdu(...) -> "
                                               "packet_data_cb needs `%u` more bytes",
                                               static_cast<unsigned>(needed_bytes));
                        }
                    }

                    eom_flag = status.end_of_message;
                } while (processed_tds_message_count++, not eom_flag);

                // NOTE: Sometimes, the message contains some parts that
                // not yet be parsed, which results in parsing failure.
                // The unparsed data remains in the receive buffer and
                // affects the consequent responses' parsing. In such case
                // it is for better to flush the receive buffer.
                {
                    auto rbuf_reader = network_buffer.get_reader();
                    if (rbuf_reader->remaining_bytes()) {
                        TDSL_DEBUG_PRINTLN("Although the EOM is received, receive buffer still "
                                           "contains " TDSL_SIZET_FORMAT_SPECIFIER " bytes of "
                                           "data which means packet handler failed to handle "
                                           "all the data in the "
                                           "message. Discarding the data.",
                                           rbuf_reader->remaining_bytes());
                        // Consume the remaining data
                        rbuf_reader->advance(
                            static_cast<tdsl::ssize_t>(rbuf_reader->remaining_bytes()));
                    }
                }
                return processed_tds_message_count;
            }

            /**
             * Send contents of the message buffer in one or more TDS PDU's,
             * depending on negotiated packet size.
             *
             * If any part of the message could not be written into the
             * network buffer (i.e. the message is larger than the buffer),
             * nothing is sent and the message is discarded.
             *
             * @param [in] mtype The type of the message currently in
             *                   the network buffer
             *
             * If sending a packet fails, the rest of the message is discarded.
             *
             * @return e_send_status::success if the message is sent
             * @return e_send_status::request_too_large if the message was
             *         incomplete and discarded (nothing is sent)
             * @return e_send_status::network_error if sending failed
             */
            TDSL_NODISCARD tdsl::detail::e_send_status
            do_send_tds_pdu(tdsl::detail::e_tds_message_type mtype) noexcept {
                using tdsl::detail::e_send_status;
                TDSL_ASSERT_MSG(not(network_buffer.get_underlying_view().data() == nullptr),
                                "The network implementation MUST initialize network_buffer "
                                "prior any network I/O!");

                if (tx_overflow) {
                    TDSL_DEBUG_PRINTLN(
                        "network_io_base::do_send_tds_pdu(...) -> error, the "
                        "message does not fit into the network buffer (" TDSL_SIZET_FORMAT_SPECIFIER
                        " bytes), discarding it",
                        network_buffer.get_underlying_view().size_bytes());
                    discard_tx();
                    return e_send_status::request_too_large;
                }

                // Each packet's header is written into the network buffer
                // directly in front of the packet's data, so the network
                // implementation gets the whole packet as one contiguous
                // block and can send it with a single write (one TCP segment,
                // one TLS record: SQL Server drops a strict connection when a
                // packet arrives in more than one record).
                //
                // The first packet's header needs room in front of the
                // message, so the message is moved forward by the size of a
                // header first. Every later packet's header overwrites the
                // last bytes of the packet before it, which are already sent.
                tdsl::uint8_t * base = {nullptr};
                {
                    auto writer             = network_buffer.get_writer();
                    const tdsl::size_t size = writer->offset();
                    const tdsl::uint8_t room [sizeof(detail::tds_header)] = {};
                    if (not writer->write(byte_view{room})) {
                        TDSL_DEBUG_PRINTLN(
                            "network_io_base::do_send_tds_pdu(...) -> error, the message "
                            "does not leave room for the packet header in the network "
                            "buffer (" TDSL_SIZET_FORMAT_SPECIFIER " bytes), discarding it",
                            network_buffer.get_underlying_view().size_bytes());
                        writer->reset();
                        tx_overflow = false;
                        return e_send_status::request_too_large;
                    }
                    base = writer->data();
                    memmove(base + sizeof(detail::tds_header), base, size);
                }

                const tdsl::size_t k_message_segmentation_size =
                    (tds_packet_size - sizeof(detail::tds_header));
                auto buf_rdr = network_buffer.get_reader();
                buf_rdr->advance(static_cast<tdsl::ssize_t>(sizeof(detail::tds_header)));
                // Send the message in packets of at most `tds_packet_size` bytes.
                // The last packet carrying data has the end-of-message flag set.
                // An empty message is sent as a single, empty packet.
                do {
                    const tdsl::size_t remaining     = buf_rdr->remaining_bytes();
                    const tdsl::size_t segment_size  = remaining > k_message_segmentation_size
                                                           ? k_message_segmentation_size
                                                           : remaining;
                    const bool is_last               = (segment_size == remaining);
                    // The header goes right in front of the segment (see above).
                    // Note: an empty segment's view has no data pointer.
                    tdsl::uint8_t * const tds_hbuf =
                        base + buf_rdr->offset() - sizeof(detail::tds_header);
                    auto segment = buf_rdr->read(segment_size);
                    const tdsl::uint16_t segsize_nbo = host_to_network(static_cast<tdsl::uint16_t>(
                        segment.size_bytes() + sizeof(detail::tds_header)));
                    const tdsl::uint8_t(&segsize_nbo_b) [2] =
                        reinterpret_cast<const tdsl::uint8_t(&) [2]>(segsize_nbo);

                    const tdsl::uint8_t header [sizeof(detail::tds_header)] = {
                        static_cast<tdsl::uint8_t>(mtype),
                        static_cast<tdsl::uint8_t>(is_last),
                        segsize_nbo_b [0],
                        segsize_nbo_b [1],
                        0x00,
                        0x00,
                        0x00,
                        0x00};
                    memcpy(tds_hbuf, header, sizeof(header));

                    if (not(impl().do_send(byte_view{tds_hbuf, static_cast<tdsl::uint32_t>(sizeof(detail::tds_header))},
                                           segment) == 0)) {
                        TDSL_DEBUG_PRINTLN("network_io_base::do_send_tds_pdu(...) -> error, send "
                                           "failed, discarding the rest of the message");
                        // Consume the rest so the buffer is empty afterwards
                        buf_rdr->advance(static_cast<tdsl::ssize_t>(buf_rdr->remaining_bytes()));
                        return e_send_status::network_error;
                    }
                } while (buf_rdr->has_bytes(1));

                return e_send_status::success;
            }

            // --------------------------------------------------------------------------------

            /**
             * Discard the message being built in the network buffer,
             * including its overflow state.
             */
            inline void discard_tx() noexcept {
                network_buffer.get_writer()->reset();
                tx_overflow = false;
            }

            // --------------------------------------------------------------------------------

            /**
             * Append @p data to network buffer
             *
             * @param [in] data Data to append
             */
            template <typename T>
            inline void do_write(tdsl::span<T> data) noexcept {
                if (not network_buffer.get_writer()->write(data)) {
                    // Remember the failure. The incomplete message
                    // is discarded instead of being sent.
                    tx_overflow = true;
                }
            }

            // --------------------------------------------------------------------------------

            /**
             * Get current write offset
             */
            inline tdsl::size_t do_get_write_offset() noexcept {
                return network_buffer.get_writer()->offset();
            }

            // --------------------------------------------------------------------------------

            /**
             * Append @p data to network buffer,
             * starting from @p offset
             *
             * @param [in] offset Offset to start from
             * @param [in] data Data to append
             */
            template <typename T>
            inline void do_write(tdsl::size_t offset, tdsl::span<T> data) noexcept {
                if (not network_buffer.get_writer()->write(offset, data)) {
                    tx_overflow = true;
                }
            }

            // --------------------------------------------------------------------------------

            /**
             * Set TDS packet data callback
             *
             * @param [in] cb New callback
             * @param [in] user_ptr uptr
             */
            TDSL_SYMBOL_VISIBLE inline void
            register_packet_data_callback(tds_packet_data_callback::function_type cb,
                                          void * user_ptr) noexcept {
                packet_data_cb = {cb, user_ptr};
            }

            /**
             * Smallest/largest valid TDS packet size (MS-TDS 2.2.7.9)
             */
            static constexpr tdsl::uint16_t k_min_tds_packet_size = {512};
            static constexpr tdsl::uint16_t k_max_tds_packet_size = {32767};

            /**
             * Update negotiated packet size
             *
             * The packet size may be larger than the network buffer. Incoming
             * packets are received in chunks, and outgoing messages are
             * never larger than the network buffer anyway.
             *
             * @param [in] value New packet size. Values outside of the
             *                   [512, 32767] range are ignored and the
             *                   current packet size is kept.
             */
            TDSL_SYMBOL_VISIBLE inline void set_tds_packet_size(tdsl::uint16_t value) noexcept {
                if (value < k_min_tds_packet_size || value > k_max_tds_packet_size) {
                    TDSL_DEBUG_PRINTLN("network_io_base::set_tds_packet_size(...) -> ignoring "
                                       "invalid packet size [%u], keeping [%u]",
                                       value, tds_packet_size);
                    return;
                }

                TDSL_DEBUG_PRINTLN(
                    "network_io_base::set_tds_packet_size(...) -> old [%u], new [%u]",
                    tds_packet_size, value);

                tds_packet_size = value;
            }

            /**
             * Set the conn retry count
             *
             * @param attempts Number of attempts
             * @param delay_ms Delay between each attempt (millseconds)
             */
            inline void set_connection_timeout_params(tdsl::uint16_t attempts,
                                                      tdsl::uint16_t delay_ms) noexcept {
                conn_retry_count    = attempts;
                conn_retry_delay_ms = delay_ms;
            }

        private:
            // The callback to be invoked for each TDS packet.
            // The callback is invoked in streaming fashion to
            // free occupied space as soon as possible, which
            // enables network driver to process TDS messages
            // where message_len > network_buffer.
            tds_packet_data_callback packet_data_cb{};

            // Set when a write into the network buffer fails because
            // the message being built does not fit. Cleared when the
            // message is sent or discarded.
            bool tx_overflow               = {false};

            // Negotiated TDS packet size. Always in [512, 32767]
            // range. Can be larger than the network buffer.
            tdsl::uint16_t tds_packet_size = {4096};

        public:
            /**
             * Whether the current connection is a TDS 8.0 "strict" one (TLS
             * from the first byte). The server then uses the TDS 7.2+ message
             * framing (ALL_HEADERS, 8-byte DONE row counts), even though
             * tdslite logs in as TDS 7.1.
             */
            inline bool is_strict_encryption() const noexcept {
                return strict_encryption;
            }

        protected:
            /**
             * The whole TDS packet given to do_send(header, message).
             *
             * do_send_tds_pdu() always puts the header directly in front of
             * the message in memory, so a network implementation can send
             * a packet with a single write.
             *
             * @return An empty view when the header isn't directly in front
             *         of the message (do_send() called by other code with
             *         two separate buffers): the caller must not send then.
             */
            static inline byte_view as_packet(byte_view header, byte_view message) noexcept {
                if (header.size_bytes() == 0 ||
                    (message.size_bytes() > 0 &&
                     header.data() + header.size_bytes() != message.data())) {
                    return byte_view{};
                }
                return byte_view{header.data(), static_cast<tdsl::uint32_t>(
                                                    header.size_bytes() + message.size_bytes())};
            }

            // Set by the network implementation for strict (TDS 8.0)
            // connections, cleared on disconnect
            bool strict_encryption = {false};

            // See is_response_too_large()
            bool response_too_large = {false};

            // How many attempts the driver should make to establish a connection
            tdsl::uint16_t conn_retry_count{10};
            // The delay between each connection attempt (milliseconds)
            tdsl::uint16_t conn_retry_delay_ms{3000};

            // The network I/O buffer.
            //
            // Network implementation share a single buffer
            // for sending/receiving network packets since
            // TDS protocol is a request/response based
            // protocol.
            //
            // MUST be initialized by deriving class
            tdsl_buffer_object network_buffer = {};
        };
    } // namespace net
} // namespace tdsl

#endif