/**
 * ____________________________________________________
 * Shared code of the boost::asio network implementations
 * (plain and TLS): resolving, connecting and reading.
 * Internal, not installed.
 *
 * @file   tdsl_netimpl_asio_common.hpp
 * @author mkg <hello@mkg.dev>
 * @date   01.12.2026
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#ifndef TDSL_NET_NETIMPL_ASIO_COMMON_HPP
#define TDSL_NET_NETIMPL_ASIO_COMMON_HPP

#include <tdslite/util/tdsl_span.hpp>
#include <tdslite/util/tdsl_expected.hpp>
#include <tdslite/util/tdsl_inttypes.hpp>
#include <tdslite/util/tdsl_debug_print.hpp>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wnull-dereference"
#include <boost/asio.hpp>
#include <boost/asio/read.hpp>
#pragma GCC diagnostic pop

#include <memory>
#include <string>

namespace tdsl { namespace net { namespace asio_detail {

    namespace asio       = boost::asio;
    using io_context_t   = asio::io_context;
    using work_guard_t   = asio::executor_work_guard<io_context_t::executor_type>;
    using tcp_t          = asio::ip::tcp;
    using tcp_socket_t   = tcp_t::socket;
    using tcp_resolver_t = tcp_t::resolver;

    /**
     * A synchronous TCP connection with its own io_context
     */
    struct tcp_connection {
        enum e_connect_result : int
        {
            connected         = 0,
            resolve_failed    = -2,
            connection_failed = -3,
        };

        tcp_connection() : guard(asio::make_work_guard(ctx)) {}

        ~tcp_connection() {
            close();
            guard.reset();
            ctx.stop();
        }

        tcp_connection(const tcp_connection &)             = delete;
        tcp_connection & operator=(const tcp_connection &) = delete;

        /**
         * Resolve @p host and connect to the first endpoint that accepts.
         * An existing connection is closed first.
         *
         * @returns one of e_connect_result
         */
        int connect(const std::string & host, tdsl::uint16_t port) {
            close();

            tcp_resolver_t resolver{ctx};
            boost::system::error_code ec;
            tcp_resolver_t::query q(host, std::to_string(port));
            const auto endpoints = resolver.resolve(q, ec);
            if (ec) {
                TDSL_DEBUG_PRINT("asio tcp_connection::connect(...) -> resolve failed, %s\n",
                                 ec.message().c_str());
                return resolve_failed;
            }

            auto sock = std::unique_ptr<tcp_socket_t>(new tcp_socket_t{ctx});
            for (const auto & re : endpoints) {
                TDSL_DEBUG_PRINT("asio tcp_connection::connect(...) -> attempting to connect "
                                 "%s:%s\n",
                                 re.host_name().c_str(), re.service_name().c_str());
                sock->close(ec);
                sock->connect(re.endpoint(), ec);
                if (not ec) {
                    socket = std::move(sock);
                    return connected;
                }
            }
            TDSL_DEBUG_PRINT("asio tcp_connection::connect(...) -> connection failed\n");
            return connection_failed;
        }

        bool is_connected() const noexcept {
            return static_cast<bool>(socket);
        }

        void close() noexcept {
            if (socket) {
                boost::system::error_code ec;
                socket->close(ec);
                socket.reset();
            }
        }

        io_context_t ctx{1};
        work_guard_t guard;
        std::unique_ptr<tcp_socket_t> socket{};
    };

    // --------------------------------------------------------------------------------

    inline auto as_tcp(std::shared_ptr<void> & v) noexcept -> tcp_connection * {
        return reinterpret_cast<tcp_connection *>(v.get());
    }

    // --------------------------------------------------------------------------------

    /**
     * Read exactly @p transfer_amount bytes from @p stream into @p dst_buf
     *
     * @returns the amount of bytes read, or an error (the caller should
     *          disconnect)
     */
    template <typename Stream>
    inline auto read_exactly(Stream & stream, tdsl::uint32_t transfer_amount,
                             tdsl::span<tdsl::uint8_t> dst_buf)
        -> tdsl::expected<tdsl::size_t, tdsl::int32_t> {
        boost::system::error_code ec;
        tdsl::size_t read_bytes =
            asio::read(stream, asio::buffer(dst_buf.data(), dst_buf.size_bytes()),
                       asio::transfer_exactly(transfer_amount), ec);
        if (ec) {
            TDSL_DEBUG_PRINT("asio read_exactly(...) -> error, %d (%s)\n", ec.value(),
                             ec.message().c_str());
            return tdsl::unexpected(-1);
        }
        return read_bytes;
    }

}}} // namespace tdsl::net::asio_detail

#endif
