/**
 * ____________________________________________________
 * Network implementation based on BSD sockets.
 *
 * Written against the BSD socket API, for platforms such
 * as Linux, macOS, *BSD, ESP-IDF (lwIP), Zephyr (with
 * CONFIG_POSIX_API) and FreeRTOS+lwIP. Tested on Linux.
 *
 * @file   tdsl_netimpl_socket.hpp
 * @author mkg <me@mustafagilor.com>
 * @date   01.12.2026
 *
 * SPDX-License-Identifier: MIT
 * ____________________________________________________
 */

#ifndef TDSL_NET_NETIMPL_SOCKET_HPP
#define TDSL_NET_NETIMPL_SOCKET_HPP

#include <tdslite/tdslite.hpp>
#include <tdslite-net/base/network_io_base.hpp>

#include <tdslite/util/tdsl_span.hpp>
#include <tdslite/util/tdsl_macrodef.hpp>
#include <tdslite/util/tdsl_expected.hpp>
#include <tdslite/util/tdsl_debug_print.hpp>

#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <netdb.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <stdio.h>

namespace tdsl { namespace net {

    /**
     * Synchronous networking code based on BSD sockets.
     *
     * The caller supplies the network buffer, like the Arduino
     * implementation. Receive operations block until the requested
     * amount of data arrives, the I/O timeout expires or the peer
     * disconnects.
     */
    struct tdsl_netimpl_socket : public network_io_base<tdsl_netimpl_socket> {

        using network_io_result = typename network_io_base<tdsl_netimpl_socket>::network_io_result;

        enum class e_socket_error : tdsl::int32_t
        {
            host_too_long       = -1,
            resolve_failed      = -2,
            connection_failed   = -3,
            disconnected        = -4,
            timeout             = -5,
            io_error            = -6,
            not_enough_capacity = -7,
            not_connected       = -8,
        };

        // --------------------------------------------------------------------------------

        /**
         * Construct a new socket network implementation
         *
         * @param [in] network_io_buffer Network I/O buffer
         */
        template <tdsl::uint32_t BufSize>
        inline tdsl_netimpl_socket(tdsl::uint8_t (&network_io_buffer) [BufSize]) noexcept {
            this->network_buffer = tdsl::tdsl_buffer_object{network_io_buffer};
        }

        // --------------------------------------------------------------------------------

        /**
         * Construct a new socket network implementation
         *
         * @param [in] network_io_buffer Network I/O buffer
         */
        inline tdsl_netimpl_socket(tdsl::byte_span network_io_buffer) noexcept {
            this->network_buffer = tdsl::tdsl_buffer_object{network_io_buffer};
        }

        // --------------------------------------------------------------------------------

        inline ~tdsl_netimpl_socket() noexcept {
            do_disconnect();
        }

        tdsl_netimpl_socket(const tdsl_netimpl_socket &)             = delete;
        tdsl_netimpl_socket & operator=(const tdsl_netimpl_socket &) = delete;

        // --------------------------------------------------------------------------------

        /**
         * Set socket timeouts.
         *
         * @param [in] connect_ms Timeout for each connection attempt (milliseconds)
         * @param [in] io_ms Timeout for send and receive operations (milliseconds).
         *             A receive fails if no data arrives for this long.
         */
        inline void set_socket_timeouts(tdsl::uint32_t connect_ms, tdsl::uint32_t io_ms) noexcept {
            connect_timeout_ms = connect_ms;
            io_timeout_ms      = io_ms;
        }

        // --------------------------------------------------------------------------------

        /**
         * Whether the socket is connected
         */
        inline bool is_connected() const noexcept {
            return sockfd >= 0;
        }

        // --------------------------------------------------------------------------------

        /**
         * Whether the server has closed the connection (or reset it, or
         * sent data nobody asked for: TDS is request/response, so an idle
         * connection has nothing to read). Doesn't block. Call it between
         * requests, e.g. to reconnect before sending instead of losing the
         * request to a connection the server ended while it was idle.
         *
         * @return true if not connected, or the connection can't be used
         */
        inline bool peer_closed() const noexcept {
            if (not is_connected()) {
                return true;
            }
            char c       = 0;
            const auto r = ::recv(sockfd, &c, 1, MSG_PEEK | MSG_DONTWAIT);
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

        // --------------------------------------------------------------------------------

        /**
         * Try to connect to the target endpoint @p target : @p port
         *
         * Each resolved address is tried in order. The whole procedure
         * (resolve + connect) is retried `conn_retry_count` times, with
         * `conn_retry_delay_ms` milliseconds between the attempts.
         *
         * @param [in] target Host name or IP address
         * @param [in] port Port number
         * @return true_type if connection is successful, e_socket_error otherwise.
         */
        template <typename T>
        TDSL_SYMBOL_VISIBLE tdsl::expected<tdsl::traits::true_type, int>
        do_connect(T target, tdsl::uint16_t port) noexcept {
            // Disconnect if already connected
            do_disconnect();

            // There may be residue data in network buffer
            // Reset it to ensure a clean start
            this->network_buffer.get_writer()->reset();

            // getaddrinfo expects NUL-terminated strings. Copy the host name,
            // which may be a PROGMEM or a wide string, into a local buffer.
            // DNS names are at most 253 characters long.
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

            char service [8] = {};
            snprintf(service, sizeof(service), "%u", static_cast<unsigned>(port));

            e_socket_error last_error = e_socket_error::connection_failed;
            tdsl::uint32_t attempts   = this->conn_retry_count ? this->conn_retry_count : 1;

            while (attempts--) {
                TDSL_DEBUG_PRINTLN("tdsl_netimpl_socket::do_connect(...) -> attempting to "
                                   "connect to %s:%s, %lu retries remaining",
                                   host, service, static_cast<unsigned long>(attempts));

                last_error = try_connect(host, service);
                if (is_connected()) {
                    TDSL_DEBUG_PRINTLN("tdsl_netimpl_socket::do_connect(...) -> connected");
                    connect_error_ = e_socket_error{};
                    return tdsl::traits::true_type{};
                }

                if (attempts) {
                    sleep_ms(this->conn_retry_delay_ms);
                }
            }

            TDSL_DEBUG_PRINTLN("tdsl_netimpl_socket::do_connect(...) -> all attempts failed (%d)",
                               static_cast<int>(last_error));
            connect_error_ = last_error;
            return tdsl::unexpected(static_cast<int>(last_error));
        }

        // --------------------------------------------------------------------------------

        /**
         * Close the connection, if any.
         *
         * @return 0
         */
        TDSL_SYMBOL_VISIBLE tdsl::int32_t do_disconnect() noexcept {
            if (sockfd >= 0) {
                ::shutdown(sockfd, SHUT_RDWR);
                ::close(sockfd);
                sockfd = -1;
            }
            return 0;
        }

        // --------------------------------------------------------------------------------

        /**
         * Send byte_views @p header and @p message sequentially to the connected endpoint
         *
         * @return 0 on success, e_socket_error otherwise. The connection is closed
         *         if sending fails.
         */
        TDSL_SYMBOL_VISIBLE tdsl::int32_t do_send(byte_view header, byte_view message) noexcept {
            if (not is_connected()) {
                return static_cast<tdsl::int32_t>(e_socket_error::not_connected);
            }

            // Hint the kernel that more data follows the header so that the
            // header and the message go out in the same segment, where supported.
            if (not send_all(header, message.size_bytes() ? k_msg_more : 0) ||
                not send_all(message, 0)) {
                TDSL_DEBUG_PRINTLN("tdsl_netimpl_socket::do_send(...) -> error, send failed (%d), "
                                   "disconnecting",
                                   errno);
                do_disconnect();
                return static_cast<tdsl::int32_t>(e_socket_error::io_error);
            }
            return 0;
        }

        // --------------------------------------------------------------------------------

        /**
         * Read exactly @p transfer_exactly bytes from socket into @p dst_buf
         *
         * @return Amount of bytes read (always @p transfer_exactly) on success,
         *         e_socket_error otherwise. The connection is closed on error.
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
            while (bytes_recvd < transfer_exactly) {
                const auto r = ::recv(sockfd, dst_buf.data() + bytes_recvd,
                                      transfer_exactly - bytes_recvd, 0);
                if (r > 0) {
                    bytes_recvd += static_cast<tdsl::uint32_t>(r);
                    continue;
                }

                e_socket_error err = e_socket_error::disconnected;
                if (r < 0) {
                    if (errno == EINTR) {
                        continue;
                    }
                    // SO_RCVTIMEO expired
                    err = (errno == EAGAIN || errno == EWOULDBLOCK) ? e_socket_error::timeout
                                                                    : e_socket_error::io_error;
                }

                TDSL_DEBUG_PRINTLN("tdsl_netimpl_socket::do_recv(...) -> error %d (errno %d), "
                                   "disconnecting",
                                   static_cast<int>(err), r < 0 ? errno : 0);
                do_disconnect();
                return tdsl::unexpected(static_cast<int>(err));
            }

            TDSL_TRACE_PRINTLN("tdsl_netimpl_socket::do_recv(...) -> received %u bytes",
                               bytes_recvd);
            return bytes_recvd;
        }

        // --------------------------------------------------------------------------------

        /**
         * Read exactly @p transfer_exactly bytes from socket into the network buffer
         */
        TDSL_SYMBOL_VISIBLE auto do_recv(tdsl::uint32_t transfer_exactly) noexcept
            -> network_io_result {
            auto writer = this->network_buffer.get_writer();

            if (transfer_exactly > writer->remaining_bytes()) {
                TDSL_DEBUG_PRINTLN("tdsl_netimpl_socket::do_recv(...) -> error, not enough "
                                   "space in recv buffer (%u vs " TDSL_SIZET_FORMAT_SPECIFIER ")",
                                   transfer_exactly, writer->remaining_bytes());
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
        // (an enum instead of static constexpr members, which
        // would need out-of-class definitions when ODR-used in C++11)
        enum : int
        {
#if defined(MSG_NOSIGNAL)
            // Do not raise SIGPIPE when the peer has closed the connection
            k_send_flags = MSG_NOSIGNAL,
#else
            k_send_flags = 0,
#endif

#if defined(MSG_MORE)
            k_msg_more = MSG_MORE,
#else
            k_msg_more = 0,
#endif
        };

        // --------------------------------------------------------------------------------

        /**
         * Resolve @p host and try to connect to each resolved address.
         *
         * Sets `sockfd` on success.
         */
        inline e_socket_error try_connect(const char * host, const char * service) noexcept {
            struct addrinfo hints = {};
            hints.ai_family       = AF_UNSPEC;
            hints.ai_socktype     = SOCK_STREAM;
            hints.ai_protocol     = IPPROTO_TCP;

            struct addrinfo * res = nullptr;
            const int gr          = ::getaddrinfo(host, service, &hints, &res);
            if (not(gr == 0) || res == nullptr) {
                TDSL_DEBUG_PRINTLN("tdsl_netimpl_socket::try_connect(...) -> resolve failed (%d)",
                                   gr);
                return e_socket_error::resolve_failed;
            }

            e_socket_error result = e_socket_error::connection_failed;
            for (auto ai = res; ai != nullptr; ai = ai->ai_next) {
                const int fd = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
                if (fd < 0) {
                    continue;
                }

                if (connect_with_timeout(fd, ai->ai_addr, ai->ai_addrlen) &&
                    configure_socket(fd)) {
                    sockfd = fd;
                    break;
                }
                ::close(fd);
            }

            ::freeaddrinfo(res);
            return result;
        }

        // --------------------------------------------------------------------------------

        /**
         * Non-blocking connect with a timeout. Leaves @p fd in blocking mode.
         */
        inline bool connect_with_timeout(int fd, const struct sockaddr * addr,
                                         socklen_t addrlen) const noexcept {
            const int flags = ::fcntl(fd, F_GETFL, 0);
            if (flags < 0 || ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
                return false;
            }

            int cr = ::connect(fd, addr, addrlen);
            if (cr < 0 && (errno == EINPROGRESS || errno == EINTR)) {
                fd_set wfds;
                FD_ZERO(&wfds);
                FD_SET(fd, &wfds);
                struct timeval tv = to_timeval(connect_timeout_ms);
                const int sr      = ::select(fd + 1, nullptr, &wfds, nullptr, &tv);
                if (sr == 1) {
                    int so_error  = 0;
                    socklen_t len = sizeof(so_error);
                    if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_error, &len) == 0 &&
                        so_error == 0) {
                        cr = 0;
                    }
                }
                else {
                    TDSL_DEBUG_PRINTLN("tdsl_netimpl_socket::connect_with_timeout(...) -> "
                                       "connect timed out or failed (%d)",
                                       sr);
                }
            }

            if (not(cr == 0)) {
                return false;
            }

            // Back to blocking mode. Send/receive timeouts are
            // handled with SO_SNDTIMEO/SO_RCVTIMEO.
            return ::fcntl(fd, F_SETFL, flags) == 0;
        }

        // --------------------------------------------------------------------------------

        /**
         * Set I/O timeouts and disable Nagle's algorithm.
         *
         * TDS is a request/response protocol. With Nagle's algorithm enabled,
         * a small request could wait for the peer's delayed ACK.
         */
        inline bool configure_socket(int fd) const noexcept {
            struct timeval tv = to_timeval(io_timeout_ms);
            if (::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) < 0 ||
                ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)) < 0) {
                return false;
            }

            int one = 1;
            // Not fatal if unsupported
            (void) ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
#if defined(SO_NOSIGPIPE)
            // macOS/BSD equivalent of MSG_NOSIGNAL
            (void) ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
            return true;
        }

        // --------------------------------------------------------------------------------

        /**
         * Send all of @p data
         */
        inline bool send_all(byte_view data, int extra_flags) const noexcept {
            const tdsl::uint8_t * p = data.data();
            tdsl::size_t remaining  = data.size_bytes();
            while (remaining > 0) {
                const auto r = ::send(sockfd, p, remaining, k_send_flags | extra_flags);
                if (r < 0) {
                    if (errno == EINTR) {
                        continue;
                    }
                    return false;
                }
                p += r;
                remaining -= static_cast<tdsl::size_t>(r);
            }
            return true;
        }

        // --------------------------------------------------------------------------------

        static inline struct timeval to_timeval(tdsl::uint32_t ms) noexcept {
            struct timeval tv = {};
            tv.tv_sec         = static_cast<decltype(tv.tv_sec)>(ms / 1000);
            tv.tv_usec        = static_cast<decltype(tv.tv_usec)>((ms % 1000) * 1000);
            return tv;
        }

        // --------------------------------------------------------------------------------

        static inline void sleep_ms(tdsl::uint32_t ms) noexcept {
            // usleep() only accepts values below one second
            while (ms > 0) {
                const tdsl::uint32_t chunk = ms > 500 ? 500 : ms;
                // chunk * 1000 <= 500000, which useconds_t can always hold
                ::usleep(chunk * 1000);
                ms -= chunk;
            }
        }

        // The socket descriptor, -1 when not connected
        int sockfd                        = {-1};
        // Why the last do_connect() failed; 0 after a successful one
        e_socket_error connect_error_     = {};
        // Timeout for each connection attempt (milliseconds)
        tdsl::uint32_t connect_timeout_ms = {10000};
        // Timeout for send/receive operations (milliseconds)
        tdsl::uint32_t io_timeout_ms      = {30000};
    };

    // --------------------------------------------------------------------------------

}} // namespace tdsl::net

namespace tdsl {
    /**
     * alias type for tdslite driver with BSD sockets
     * implementation for networking.
     */
    using socket_driver = driver<net::tdsl_netimpl_socket>;
} // namespace tdsl

#endif
