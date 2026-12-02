/**
 * ____________________________________________________
 * Network implementation for tdslite using boost::asio.
 *
 * @file   tdsl_netimpl_asio.hpp
 * @author mkg <me@mustafagilor.com>
 * @date   20.04.2022
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#ifndef TDSL_NET_NETIMPL_ASIO_HPP
#define TDSL_NET_NETIMPL_ASIO_HPP

#include <tdslite-net/base/network_io_base.hpp>

#include <tdslite/util/tdsl_span.hpp>
#include <tdslite/util/tdsl_macrodef.hpp>
#include <tdslite/util/tdsl_expected.hpp>
#include <tdslite/util/tdsl_buffer_object.hpp>

#include <vector>
#include <memory>

namespace tdsl { namespace net {

    /**
     * Synchronous ASIO networking code for tdslite. Unencrypted; see
     * tdsl_netimpl_asio_tls.hpp for TLS.
     */
    struct tdsl_netimpl_asio : public network_io_base<tdsl_netimpl_asio> {

        using network_io_base<tdsl_netimpl_asio>::network_io_result;

        /**
         * do_connect() error codes
         */
        enum e_connect_error : int
        {
            resolve_failed    = -2,
            connection_failed = -3,
        };

        // --------------------------------------------------------------------------------

        /**
         * Default c-tor
         */
        TDSL_SYMBOL_VISIBLE tdsl_netimpl_asio();

        // --------------------------------------------------------------------------------

        /**
         * D-tor
         */
        TDSL_SYMBOL_VISIBLE ~tdsl_netimpl_asio();

        // Not copyable: a copy would share the connection, and its network
        // buffer would point into the other object's storage
        tdsl_netimpl_asio(const tdsl_netimpl_asio &)             = delete;
        tdsl_netimpl_asio & operator=(const tdsl_netimpl_asio &) = delete;

        // --------------------------------------------------------------------------------

        /**
         * Connect to the target endpoint @p target : @p port. An existing
         * connection is closed first.
         *
         * @param [in] target Hostname or IP
         * @param [in] port Port number
         *
         * @returns true_type when connected
         * @returns one of @ref e_connect_error otherwise
         */
        TDSL_SYMBOL_VISIBLE tdsl::expected<tdsl::traits::true_type, int>
        do_connect(tdsl::char_view target, tdsl::uint16_t port);

        // --------------------------------------------------------------------------------

        /**
         * Disconnect the socket from the connected endpoint and destroy
         * the socket.
         *
         * @returns 0 if socket is disconnected and the class is ready for re-use
         * @returns -1 if socket is not alive
         */
        TDSL_SYMBOL_VISIBLE tdsl::int32_t do_disconnect() noexcept;

        // --------------------------------------------------------------------------------

        /**
         * Send byte_views @p header and @p bufs sequentially to the connected endpoint
         *
         * (scatter-gather I/O)
         *
         * @returns 0 when sent
         * @returns -1 when the send was cancelled
         * @returns -2 when the connection is lost (and closed)
         */
        TDSL_SYMBOL_VISIBLE tdsl::int32_t do_send(byte_view header, byte_view message) noexcept;

        // --------------------------------------------------------------------------------

        /**
         * Read exactly @p exact_amount bytes from socket
         * into network buffer.
         *
         * @param [in] transfer_amount Exact amount of bytes to read
         */
        TDSL_SYMBOL_VISIBLE network_io_result do_recv(tdsl::uint32_t transfer_amount) noexcept;

        // --------------------------------------------------------------------------------

        /**
         * Read exactly @p exact_amount bytes from socket
         * into @p dst_buf
         *
         * @param [in] dst_buf Destination
         * @param [in] transfer_amount Exact amount of bytes to read
         */
        TDSL_SYMBOL_VISIBLE network_io_result do_recv(tdsl::uint32_t transfer_amount,
                                                      byte_span dst_buf);

    private:
        // Underlying buffer
        static constexpr tdsl::uint32_t k_buffer_size = {16384};
        std::vector<tdsl::uint8_t> underlying_buffer{std::vector<tdsl::uint8_t>(k_buffer_size)};
        // The TCP connection (type-erased, see tdsl_netimpl_asio_common.hpp)
        std::shared_ptr<void> tcp{nullptr};
    };

}} // namespace tdsl::net

#endif
