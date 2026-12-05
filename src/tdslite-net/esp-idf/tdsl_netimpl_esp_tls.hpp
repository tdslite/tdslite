/**
 * ____________________________________________________
 * Network implementation for ESP-IDF with TLS (esp-tls),
 * in TDS 8.0 "strict" mode.
 *
 * ESP-IDF only. The tdslite component already depends
 * on esp-tls, so nothing else needs to be added to the
 * application's REQUIRES.
 *
 * @file   tdsl_netimpl_esp_tls.hpp
 * @author mkg <hello@mkg.dev>
 * @date   02.12.2026
 *
 * SPDX-License-Identifier: MIT
 * ____________________________________________________
 */

#ifndef TDSL_NET_NETIMPL_ESP_TLS_HPP
#define TDSL_NET_NETIMPL_ESP_TLS_HPP

#include <tdslite/tdslite.hpp>
#include <tdslite-net/base/network_io_base.hpp>

#include <tdslite/util/tdsl_span.hpp>
#include <tdslite/util/tdsl_macrodef.hpp>
#include <tdslite/util/tdsl_expected.hpp>
#include <tdslite/util/tdsl_debug_print.hpp>

#include <sdkconfig.h>
#include <esp_tls.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <netinet/tcp.h>

#if defined(CONFIG_MBEDTLS_CERTIFICATE_BUNDLE)
#include <esp_crt_bundle.h>
#endif

#include <string.h>
#include <errno.h>

namespace tdsl { namespace net {

    /**
     * The most data mbedTLS puts into one outgoing TLS record. A larger
     * write is split into several records, and SQL Server drops a strict
     * connection when a TDS packet arrives in more than one record, so a
     * TDS packet must not be larger than this. The default TDS packet size
     * (4096) fits mbedTLS's default.
     */
#if defined(CONFIG_ESP_TLS_USING_MBEDTLS) && defined(CONFIG_MBEDTLS_SSL_OUT_CONTENT_LEN)
    constexpr tdsl::size_t k_max_tls_record_payload = CONFIG_MBEDTLS_SSL_OUT_CONTENT_LEN;
#elif defined(CONFIG_ESP_TLS_USING_MBEDTLS) && defined(CONFIG_MBEDTLS_SSL_MAX_CONTENT_LEN)
    constexpr tdsl::size_t k_max_tls_record_payload = CONFIG_MBEDTLS_SSL_MAX_CONTENT_LEN;
#else
    constexpr tdsl::size_t k_max_tls_record_payload = 16384; // TLS's own limit
#endif

    /**
     * TLS settings of @ref tdsl_netimpl_esp_tls
     *
     * The strings are not copied: they must stay valid while connecting
     * (string literals and static buffers do).
     */
    struct tdsl_esp_tls_options {
        /**
         * PEM text of the CA certificate(s) to trust, NUL-terminated.
         * Takes precedence over use_crt_bundle.
         */
        const char * ca_pem   = {nullptr};

        /**
         * Trust the public CAs of ESP-IDF's certificate bundle
         * (CONFIG_MBEDTLS_CERTIFICATE_BUNDLE), e.g. for Azure SQL
         */
        bool use_crt_bundle   = {false};

        /**
         * Host name to check the certificate against, and to send as SNI.
         * nullptr: the host name given to connect(). Set this when
         * connecting by IP address to a server whose certificate has only
         * host names.
         */
        const char * host_name = {nullptr};

        /**
         * Send the "tds/8.0" ALPN protocol ID (recommended by the TDS 8.0
         * specification; needs CONFIG_MBEDTLS_SSL_ALPN)
         */
        bool alpn             = {true};
    };

    /**
     * Synchronous networking code for ESP-IDF, with TLS through esp-tls.
     *
     * Every connection is a TDS 8.0 "strict" one: the TLS handshake happens
     * right after the TCP connection, before any TDS traffic. The server must
     * support strict mode and have a TLS certificate configured (SQL Server
     * 2025, SQL Server 2022 on Windows, Azure SQL). The server's certificate
     * is always verified, against @ref tdsl_esp_tls_options::ca_pem or the
     * certificate bundle.
     *
     * The caller supplies the network buffer, like the other embedded
     * implementations.
     */
    struct tdsl_netimpl_esp_tls : public network_io_base<tdsl_netimpl_esp_tls> {

        using network_io_result =
            typename network_io_base<tdsl_netimpl_esp_tls>::network_io_result;

        enum class e_socket_error : tdsl::int32_t
        {
            host_too_long        = -1,
            resolve_failed       = -2,
            connection_failed    = -3,
            disconnected         = -4,
            timeout              = -5,
            io_error             = -6,
            not_enough_capacity  = -7,
            not_connected        = -8,
            /**
             * TLS handshake failed (e.g. the server does not support strict
             * mode, or no TLS version / cipher in common)
             */
            tls_handshake_failed = -9,
            /**
             * The server's certificate was rejected (unknown CA, wrong host
             * name, expired, ...)
             */
            tls_verify_failed    = -10,
            /**
             * The TLS settings could not be applied (e.g. no CA given, or the
             * CA certificate can't be parsed). Connecting again doesn't help.
             */
            tls_setup_failed     = -11,
            // A TDS packet is larger than a TLS record can hold (see
            // k_max_tls_record_payload); nothing was sent
            packet_too_large     = -12,
            /**
             * The TLS session could not be set up for another reason, e.g.
             * not enough heap for mbedTLS. Connecting again may help.
             */
            tls_init_failed      = -13,
            // do_send() was given a header that isn't directly in front of
            // the message (see network_io_base::as_packet()); nothing sent
            not_contiguous       = -14,
        };

        // --------------------------------------------------------------------------------

        /**
         * @param [in] network_io_buffer Network I/O buffer
         */
        template <tdsl::uint32_t BufSize>
        inline tdsl_netimpl_esp_tls(tdsl::uint8_t (&network_io_buffer) [BufSize]) noexcept {
            this->network_buffer = tdsl::tdsl_buffer_object{network_io_buffer};
        }

        /**
         * @param [in] network_io_buffer Network I/O buffer
         */
        inline tdsl_netimpl_esp_tls(tdsl::byte_span network_io_buffer) noexcept {
            this->network_buffer = tdsl::tdsl_buffer_object{network_io_buffer};
        }

        inline ~tdsl_netimpl_esp_tls() noexcept {
            do_disconnect();
        }

        tdsl_netimpl_esp_tls(const tdsl_netimpl_esp_tls &)             = delete;
        tdsl_netimpl_esp_tls & operator=(const tdsl_netimpl_esp_tls &) = delete;

        // --------------------------------------------------------------------------------

        /**
         * Set the TLS settings for the following connections
         */
        inline void set_tls_options(const tdsl_esp_tls_options & o) noexcept {
            options = o;
        }

        // --------------------------------------------------------------------------------

        /**
         * Set timeouts.
         *
         * @param [in] connect_ms Timeout for each connection attempt, TLS
         *             handshake included (milliseconds)
         * @param [in] io_ms Timeout for send and receive operations
         *             (milliseconds). A receive fails if no data arrives for
         *             this long.
         */
        inline void set_socket_timeouts(tdsl::uint32_t connect_ms, tdsl::uint32_t io_ms) noexcept {
            connect_timeout_ms = connect_ms;
            io_timeout_ms      = io_ms;
        }

        // --------------------------------------------------------------------------------

        inline bool is_connected() const noexcept {
            return tls != nullptr;
        }

        // --------------------------------------------------------------------------------

        /**
         * Whether the server has closed the connection (or reset it, or
         * sent data nobody asked for, e.g. a TLS close_notify: TDS is
         * request/response, so an idle connection has nothing to read).
         * Doesn't block. Call it between requests, e.g. to reconnect
         * before sending instead of losing the request to a connection the
         * server ended while it was idle.
         *
         * @return true if not connected, or the connection can't be used
         */
        inline bool peer_closed() const noexcept {
            if (not is_connected()) {
                return true;
            }
            if (esp_tls_get_bytes_avail(tls) > 0) {
                return true;
            }
            int fd = -1;
            if (not(esp_tls_get_conn_sockfd(tls, &fd) == ESP_OK) || fd < 0) {
                return true;
            }
            char c       = 0;
            const auto r = recv(fd, &c, 1, MSG_PEEK | MSG_DONTWAIT);
            if (r < 0) {
                return not(errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR);
            }
            return true; // 0: closed; > 0: data nobody asked for
        }

        // --------------------------------------------------------------------------------

        /**
         * Why the last do_connect() failed; e_socket_error{} (0) after a
         * successful one
         */
        inline e_socket_error last_connect_error() const noexcept {
            return connect_error_;
        }

        /**
         * Of the last failed connection attempt: mbedTLS' error code
         * (negative, e.g. -0x2700 when the certificate was rejected), or 0
         */
        inline int last_mbedtls_error() const noexcept {
            return mbedtls_error_;
        }

        /**
         * Of the last failed connection attempt: mbedTLS' certificate
         * verification flags (MBEDTLS_X509_BADCERT_*), or 0
         */
        inline int last_verify_flags() const noexcept {
            return verify_flags_;
        }

        // --------------------------------------------------------------------------------

        /**
         * Connect to @p target : @p port and do the TLS handshake. An
         * existing connection is closed first.
         *
         * The whole procedure is retried `conn_retry_count` times, with
         * `conn_retry_delay_ms` milliseconds between the attempts. TLS
         * setup and certificate errors are not retried.
         *
         * @return true_type if connected, e_socket_error otherwise
         */
        template <typename T>
        TDSL_SYMBOL_VISIBLE tdsl::expected<tdsl::traits::true_type, int>
        do_connect(T target, tdsl::uint16_t port) noexcept {
            do_disconnect();
            this->network_buffer.get_writer()->reset();

            // The host name may be a PROGMEM or a wide string: copy it into
            // a NUL-terminated buffer. DNS names are at most 253 characters.
            char host [256] = {};
            {
                tdsl::size_t idx = 0;
                for (auto c : target) {
                    if (c == 0) {
                        break;
                    }
                    if (idx >= sizeof(host) - 1) {
                        connect_error_ = e_socket_error::host_too_long;
                        return tdsl::unexpected(static_cast<int>(e_socket_error::host_too_long));
                    }
                    host [idx++] = static_cast<char>(c);
                }
                host [idx] = '\0';
            }

            e_socket_error last_error = e_socket_error::connection_failed;
            tdsl::uint32_t attempts   = this->conn_retry_count ? this->conn_retry_count : 1;

            while (attempts--) {
                TDSL_DEBUG_PRINTLN("tdsl_netimpl_esp_tls::do_connect(...) -> connecting to "
                                   "%s:%u, %lu retries remaining",
                                   host, static_cast<unsigned>(port),
                                   static_cast<unsigned long>(attempts));
                last_error = try_connect(host, port);
                if (is_connected()) {
                    connect_error_          = e_socket_error{};
                    mbedtls_error_          = 0;
                    verify_flags_           = 0;
                    this->strict_encryption = true;
                    return tdsl::traits::true_type{};
                }
                // Retrying doesn't fix these
                if (last_error == e_socket_error::tls_verify_failed ||
                    last_error == e_socket_error::tls_setup_failed) {
                    break;
                }
                if (attempts) {
                    vTaskDelay(pdMS_TO_TICKS(this->conn_retry_delay_ms));
                }
            }
            connect_error_ = last_error;
            return tdsl::unexpected(static_cast<int>(last_error));
        }

        // --------------------------------------------------------------------------------

        /**
         * Close the connection, if any. No TLS close_notify is sent: SQL
         * Server doesn't need one.
         *
         * @return 0
         */
        TDSL_SYMBOL_VISIBLE tdsl::int32_t do_disconnect() noexcept {
            if (tls) {
                esp_tls_conn_destroy(tls);
                tls = nullptr;
            }
            this->strict_encryption = false;
            return 0;
        }

        // --------------------------------------------------------------------------------

        /**
         * Send a TDS packet (@p header and @p message) to the server, in one
         * TLS record.
         *
         * SQL Server closes a strict connection when a TDS packet arrives in
         * more than one TLS record. network_io_base puts the header directly
         * in front of the message, so the packet goes out in one write.
         *
         * @return 0 on success, e_socket_error otherwise. The connection is
         *         closed if sending fails. A packet larger than a TLS record
         *         (k_max_tls_record_payload, i.e. a TDS packet size above it)
         *         is not sent (packet_too_large), and the connection stays
         *         usable: the first packet of a message is its largest, so
         *         nothing of the message has been sent.
         */
        TDSL_SYMBOL_VISIBLE tdsl::int32_t do_send(byte_view header, byte_view message) noexcept {
            if (not is_connected()) {
                return static_cast<tdsl::int32_t>(e_socket_error::not_connected);
            }

            const auto packet = this->as_packet(header, message);
            if (packet.size_bytes() == 0) {
                TDSL_DEBUG_PRINTLN("tdsl_netimpl_esp_tls::do_send(...) -> error, the header "
                                   "must be directly in front of the message");
                return static_cast<tdsl::int32_t>(e_socket_error::not_contiguous);
            }
            if (packet.size_bytes() > k_max_tls_record_payload) {
                TDSL_DEBUG_PRINTLN("tdsl_netimpl_esp_tls::do_send(...) -> error, a TDS packet "
                                   "of %u bytes doesn't fit into a TLS record (%u bytes): use a "
                                   "smaller TDS packet size",
                                   static_cast<unsigned>(packet.size_bytes()),
                                   static_cast<unsigned>(k_max_tls_record_payload));
                return static_cast<tdsl::int32_t>(e_socket_error::packet_too_large);
            }

            if (not write_all(packet)) {
                TDSL_DEBUG_PRINTLN("tdsl_netimpl_esp_tls::do_send(...) -> send failed, "
                                   "disconnecting");
                do_disconnect();
                return static_cast<tdsl::int32_t>(e_socket_error::io_error);
            }
            return 0;
        }

        // --------------------------------------------------------------------------------

        /**
         * Read exactly @p transfer_exactly bytes into @p dst_buf
         *
         * @return Amount of bytes read (always @p transfer_exactly) on
         *         success, e_socket_error otherwise. The connection is closed
         *         on error.
         */
        TDSL_SYMBOL_VISIBLE auto do_recv(tdsl::uint32_t transfer_exactly,
                                         byte_span dst_buf) noexcept -> network_io_result {
            if (transfer_exactly > dst_buf.size_bytes()) {
                return tdsl::unexpected(static_cast<int>(e_socket_error::not_enough_capacity));
            }
            if (not is_connected()) {
                return tdsl::unexpected(static_cast<int>(e_socket_error::not_connected));
            }

            tdsl::uint32_t bytes_recvd = 0;
            TickType_t last_progress   = xTaskGetTickCount();
            while (bytes_recvd < transfer_exactly) {
                const ssize_t r = esp_tls_conn_read(tls, dst_buf.data() + bytes_recvd,
                                                    transfer_exactly - bytes_recvd);
                if (r > 0) {
                    bytes_recvd += static_cast<tdsl::uint32_t>(r);
                    last_progress = xTaskGetTickCount();
                    continue;
                }

                e_socket_error err = e_socket_error::disconnected;
                if (r == ESP_TLS_ERR_SSL_WANT_READ || r == ESP_TLS_ERR_SSL_WANT_WRITE) {
                    // The socket's receive timeout expired, or a TLS record
                    // without application data arrived (e.g. a TLS 1.3
                    // session ticket)
                    if (not timed_out(last_progress)) {
                        continue;
                    }
                    err = e_socket_error::timeout;
                }
                else if (r < 0) {
                    err = e_socket_error::io_error;
                }

                TDSL_DEBUG_PRINTLN("tdsl_netimpl_esp_tls::do_recv(...) -> error %d (%d), "
                                   "disconnecting",
                                   static_cast<int>(err), static_cast<int>(r));
                do_disconnect();
                return tdsl::unexpected(static_cast<int>(err));
            }
            return bytes_recvd;
        }

        // --------------------------------------------------------------------------------

        /**
         * Read exactly @p transfer_exactly bytes into the network buffer
         */
        TDSL_SYMBOL_VISIBLE auto do_recv(tdsl::uint32_t transfer_exactly) noexcept
            -> network_io_result {
            auto writer = this->network_buffer.get_writer();
            if (transfer_exactly > writer->remaining_bytes()) {
                return tdsl::unexpected(static_cast<int>(e_socket_error::not_enough_capacity));
            }

            auto result = do_recv(transfer_exactly, writer->free_span());
            if (result) {
                const auto adv_r = writer->advance(static_cast<tdsl::int32_t>(transfer_exactly));
                TDSL_ASSERT(adv_r);
                (void) adv_r;
            }
            return result;
        }

    private:
        // --------------------------------------------------------------------------------

        /**
         * Connect and do the TLS handshake. Sets `tls` on success.
         */
        inline e_socket_error try_connect(const char * host, tdsl::uint16_t port) noexcept {
            esp_tls_cfg_t cfg = {};
            cfg.timeout_ms    = static_cast<int>(connect_timeout_ms);

            if (options.ca_pem) {
                cfg.cacert_buf   = reinterpret_cast<const unsigned char *>(options.ca_pem);
                cfg.cacert_bytes = static_cast<unsigned int>(strlen(options.ca_pem) + 1);
            }
            else if (options.use_crt_bundle) {
#if defined(CONFIG_MBEDTLS_CERTIFICATE_BUNDLE)
                cfg.crt_bundle_attach = esp_crt_bundle_attach;
#else
                TDSL_DEBUG_PRINTLN("tdsl_netimpl_esp_tls::try_connect(...) -> the certificate "
                                   "bundle is disabled (CONFIG_MBEDTLS_CERTIFICATE_BUNDLE)");
                return e_socket_error::tls_setup_failed;
#endif
            }
            else {
                TDSL_DEBUG_PRINTLN("tdsl_netimpl_esp_tls::try_connect(...) -> no CA "
                                   "certificate to verify the server with");
                return e_socket_error::tls_setup_failed;
            }

            if (options.host_name) {
                cfg.common_name = options.host_name;
            }

#if defined(CONFIG_MBEDTLS_SSL_ALPN)
            static const char * k_alpn [] = {"tds/8.0", nullptr};
            if (options.alpn) {
                cfg.alpn_protos = k_alpn;
            }
#endif

            esp_tls_t * t = esp_tls_init();
            if (t == nullptr) {
                return e_socket_error::tls_init_failed; // out of memory
            }

            if (esp_tls_conn_new_sync(host, static_cast<int>(strlen(host)), port, &cfg, t) == 1) {
                tls = t;
                configure_socket();
                // The caller checks is_connected(); the value is not used
                return e_socket_error::connection_failed;
            }

            const e_socket_error err = classify_connect_error(t);
            esp_tls_conn_destroy(t);
            return err;
        }

        // --------------------------------------------------------------------------------

        /**
         * Map esp-tls' last error to e_socket_error. Keeps mbedTLS' error
         * code and the certificate flags in mbedtls_error_ and
         * verify_flags_.
         */
        inline e_socket_error classify_connect_error(esp_tls_t * t) noexcept {
            esp_tls_error_handle_t eh = nullptr;
            int mbedtls_code          = 0;
            int verify_flags          = 0;
            esp_err_t last            = ESP_FAIL;
            if (esp_tls_get_error_handle(t, &eh) == ESP_OK && eh != nullptr) {
                last = esp_tls_get_and_clear_last_error(eh, &mbedtls_code, &verify_flags);
            }
            // esp-tls keeps mbedTLS' code negated (positive): mbedTLS' own
            // convention is negative
            if (mbedtls_code > 0) {
                mbedtls_code = -mbedtls_code;
            }
            // esp-tls doesn't always keep the certificate's verification
            // flags: ask mbedTLS (0xFFFFFFFF: no result, e.g. freed)
            if (verify_flags == 0) {
                const auto * ssl =
                    static_cast<const mbedtls_ssl_context *>(esp_tls_get_ssl_context(t));
                if (ssl != nullptr) {
                    const uint32_t r = mbedtls_ssl_get_verify_result(ssl);
                    if (r != 0xFFFFFFFFu) {
                        verify_flags = static_cast<int>(r);
                    }
                }
            }

            TDSL_DEBUG_PRINTLN("tdsl_netimpl_esp_tls::try_connect(...) -> failed, esp-tls "
                               "error 0x%x, mbedtls error -0x%x, certificate flags 0x%x",
                               static_cast<unsigned>(last),
                               static_cast<unsigned>(-mbedtls_code),
                               static_cast<unsigned>(verify_flags));
            mbedtls_error_ = mbedtls_code;
            verify_flags_  = verify_flags;

            if (not(verify_flags == 0) || mbedtls_code == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED) {
                return e_socket_error::tls_verify_failed;
            }
            switch (last) {
                case ESP_ERR_ESP_TLS_CANNOT_RESOLVE_HOSTNAME:
                    return e_socket_error::resolve_failed;
                case ESP_ERR_ESP_TLS_CANNOT_CREATE_SOCKET:
                case ESP_ERR_ESP_TLS_UNSUPPORTED_PROTOCOL_FAMILY:
                case ESP_ERR_ESP_TLS_FAILED_CONNECT_TO_HOST:
                case ESP_ERR_ESP_TLS_SOCKET_SETOPT_FAILED:
                case ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT:
                    return e_socket_error::connection_failed;
                case ESP_ERR_MBEDTLS_SSL_HANDSHAKE_FAILED:
                case ESP_ERR_ESP_TLS_TCP_CLOSED_FIN:
                    return e_socket_error::tls_handshake_failed;
                // The settings are wrong: the CA certificate doesn't parse,
                // or an option can't be applied (e.g. the bundle is disabled)
                case ESP_ERR_MBEDTLS_X509_CRT_PARSE_FAILED:
                case ESP_ERR_MBEDTLS_CERT_PARTLY_OK:
                case ESP_ERR_MBEDTLS_PK_PARSE_KEY_FAILED:
                case ESP_ERR_MBEDTLS_SSL_CONF_OWN_CERT_FAILED:
                case ESP_ERR_MBEDTLS_SSL_CONF_ALPN_PROTOCOLS_FAILED:
                case ESP_ERR_MBEDTLS_SSL_CONF_PSK_FAILED:
                case ESP_ERR_MBEDTLS_SSL_SET_HOSTNAME_FAILED:
                case ESP_ERR_INVALID_ARG:
                case ESP_ERR_INVALID_STATE:
                    return e_socket_error::tls_setup_failed;
                // Anything else, e.g. not enough heap for mbedTLS
                // (ESP_ERR_NO_MEM, ESP_ERR_MBEDTLS_SSL_SETUP_FAILED)
                default:
                    return e_socket_error::tls_init_failed;
            }
        }

        // --------------------------------------------------------------------------------

        /**
         * After connecting: the I/O timeouts (esp-tls set the connect
         * timeout on the socket), and no Nagle delay, since TDS is a
         * request/response protocol
         */
        inline void configure_socket() noexcept {
            int fd = -1;
            if (not(esp_tls_get_conn_sockfd(tls, &fd) == ESP_OK) || fd < 0) {
                return;
            }
            struct timeval tv = {};
            tv.tv_sec         = static_cast<decltype(tv.tv_sec)>(io_timeout_ms / 1000);
            tv.tv_usec        = static_cast<decltype(tv.tv_usec)>((io_timeout_ms % 1000) * 1000);
            (void) setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
            (void) setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
            int one = 1;
            (void) setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        }

        // --------------------------------------------------------------------------------

        inline bool timed_out(TickType_t since) const noexcept {
            return (xTaskGetTickCount() - since) >= pdMS_TO_TICKS(io_timeout_ms);
        }

        // --------------------------------------------------------------------------------

        // do_send() makes sure that @p data fits into one TLS record: a
        // partial write here means WANT_WRITE/WANT_READ, after which mbedTLS
        // must be called again with the rest of the same data.
        inline bool write_all(byte_view data) noexcept {
            const tdsl::uint8_t * p  = data.data();
            tdsl::size_t remaining   = data.size_bytes();
            TickType_t last_progress = xTaskGetTickCount();
            while (remaining > 0) {
                const ssize_t r = esp_tls_conn_write(tls, p, remaining);
                if (r > 0) {
                    p += r;
                    remaining -= static_cast<tdsl::size_t>(r);
                    last_progress = xTaskGetTickCount();
                    continue;
                }
                if ((r == ESP_TLS_ERR_SSL_WANT_WRITE || r == ESP_TLS_ERR_SSL_WANT_READ) &&
                    not timed_out(last_progress)) {
                    continue;
                }
                return false;
            }
            return true;
        }

        esp_tls_t * tls                   = {nullptr};
        tdsl_esp_tls_options options      = {};
        // Why the last do_connect() failed; 0 after a successful one
        e_socket_error connect_error_     = {};
        // Of the last failed attempt: mbedTLS' error code (negative, e.g.
        // -0x2700 when the certificate was rejected), and mbedTLS'
        // certificate verification flags (MBEDTLS_X509_BADCERT_*)
        int mbedtls_error_                = {0};
        int verify_flags_                 = {0};
        // Timeout for each connection attempt (milliseconds)
        tdsl::uint32_t connect_timeout_ms = {10000};
        // Timeout for send/receive operations (milliseconds)
        tdsl::uint32_t io_timeout_ms      = {30000};
    };

}} // namespace tdsl::net

namespace tdsl {
    /**
     * alias type for tdslite driver with the ESP-IDF TLS (esp-tls)
     * implementation for networking.
     */
    using esp_tls_driver = driver<net::tdsl_netimpl_esp_tls>;
} // namespace tdsl

#endif
