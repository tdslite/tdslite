/**
 * ____________________________________________________
 * Network implementation for tdslite using boost::asio
 * and TLS (OpenSSL), in TDS 8.0 "strict" mode.
 *
 * Link with the `tdslite.net.asio.tls` target (only
 * available when CMake finds OpenSSL).
 *
 * @file   tdsl_netimpl_asio_tls.hpp
 * @author mkg <hello@mkg.dev>
 * @date   01.12.2026
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#ifndef TDSL_NET_NETIMPL_ASIO_TLS_HPP
#define TDSL_NET_NETIMPL_ASIO_TLS_HPP

#include <tdslite-net/base/network_io_base.hpp>

#include <tdslite/util/tdsl_span.hpp>
#include <tdslite/util/tdsl_macrodef.hpp>
#include <tdslite/util/tdsl_expected.hpp>
#include <tdslite/util/tdsl_buffer_object.hpp>

#include <vector>
#include <memory>
#include <string>

namespace tdsl { namespace net {

    /**
     * TLS settings of @ref tdsl_netimpl_asio_tls
     */
    struct tdsl_asio_tls_options {
        /**
         * Verify the server's certificate chain and host name. Turning this
         * off makes the connection open to man-in-the-middle attacks.
         */
        bool verify           = {true};

        /**
         * PEM file with the CA certificate(s) to trust. Empty: the system's
         * default certificate store.
         */
        std::string ca_file   = {};

        /**
         * Host name to check the certificate against, and to send as SNI.
         * Empty: the host name given to connect(). Set this when connecting
         * by IP address.
         */
        std::string host_name = {};

        /**
         * Send the "tds/8.0" ALPN protocol ID (recommended by the TDS 8.0
         * specification)
         */
        bool alpn             = {true};
    };

    /**
     * Synchronous ASIO networking code for tdslite, with TLS.
     *
     * Every connection is a TDS 8.0 "strict" one: the TLS handshake happens
     * right after the TCP connection, before any TDS traffic. The server must
     * support strict mode and have a TLS certificate configured (SQL Server
     * 2025, SQL Server 2022 on Windows, Azure SQL).
     */
    struct tdsl_netimpl_asio_tls : public network_io_base<tdsl_netimpl_asio_tls> {

        using network_io_base<tdsl_netimpl_asio_tls>::network_io_result;

        /**
         * do_connect() error codes
         */
        enum e_connect_error : int
        {
            resolve_failed       = -2,
            connection_failed    = -3,
            /**
             * TLS handshake failed (e.g. the server does not support strict
             * mode, or no TLS version / cipher in common)
             */
            tls_handshake_failed = -4,
            /**
             * The server's certificate was rejected (unknown CA, wrong host
             * name, expired, ...)
             */
            tls_verify_failed    = -5,
            /**
             * The TLS settings could not be applied (e.g. unreadable CA file)
             */
            tls_setup_failed     = -6,
        };

        // --------------------------------------------------------------------------------

        TDSL_SYMBOL_VISIBLE tdsl_netimpl_asio_tls();

        TDSL_SYMBOL_VISIBLE ~tdsl_netimpl_asio_tls();

        // Not copyable: a copy would share the connection, and its network
        // buffer would point into the other object's storage
        tdsl_netimpl_asio_tls(const tdsl_netimpl_asio_tls &)             = delete;
        tdsl_netimpl_asio_tls & operator=(const tdsl_netimpl_asio_tls &) = delete;

        // --------------------------------------------------------------------------------

        /**
         * Set the TLS settings for the following connections. The current
         * connection, if any, is not affected.
         */
        TDSL_SYMBOL_VISIBLE void set_tls_options(const tdsl_asio_tls_options & options);

        // --------------------------------------------------------------------------------

        /**
         * Connect to @p target : @p port and do the TLS handshake. An
         * existing connection is closed first.
         *
         * @returns true_type when connected
         * @returns one of @ref e_connect_error otherwise
         */
        TDSL_SYMBOL_VISIBLE tdsl::expected<tdsl::traits::true_type, int>
        do_connect(tdsl::char_view target, tdsl::uint16_t port);

        // --------------------------------------------------------------------------------

        /**
         * Close the connection
         *
         * @returns 0 if disconnected, -1 if not connected
         */
        TDSL_SYMBOL_VISIBLE tdsl::int32_t do_disconnect() noexcept;

        // --------------------------------------------------------------------------------

        /**
         * Send @p header and @p message as one TLS record
         *
         * @returns 0 when sent, -2 when the connection is lost (and closed)
         */
        TDSL_SYMBOL_VISIBLE tdsl::int32_t do_send(byte_view header, byte_view message) noexcept;

        // --------------------------------------------------------------------------------

        /**
         * Read exactly @p transfer_amount bytes into the network buffer
         */
        TDSL_SYMBOL_VISIBLE network_io_result do_recv(tdsl::uint32_t transfer_amount) noexcept;

        // --------------------------------------------------------------------------------

        /**
         * Read exactly @p transfer_amount bytes into @p dst_buf
         */
        TDSL_SYMBOL_VISIBLE network_io_result do_recv(tdsl::uint32_t transfer_amount,
                                                      byte_span dst_buf);

    private:
        int start_tls(const std::string & connect_host);

        static constexpr tdsl::uint32_t k_buffer_size = {16384};
        std::vector<tdsl::uint8_t> underlying_buffer{std::vector<tdsl::uint8_t>(k_buffer_size)};
        tdsl_asio_tls_options options{};
        // Type-erased: the TCP connection, the SSL context and the TLS
        // stream over the connection's socket
        std::shared_ptr<void> tcp{nullptr};
        std::shared_ptr<void> tls_context{nullptr};
        std::shared_ptr<void> tls_stream{nullptr};
    };

}} // namespace tdsl::net

#endif
