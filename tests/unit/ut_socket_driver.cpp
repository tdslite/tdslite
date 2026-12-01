/**
 * _________________________________________________
 * Unit tests for tdslite-net-socket
 *
 * The tests run against a loopback TCP listener.
 *
 * @file   ut_socket_driver.cpp
 * @author mkg <me@mustafagilor.com>
 * @date   01.12.2026
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#include <tdslite-net/socket/tdsl_netimpl_socket.hpp>
#include <tdslite/util/tdsl_string_view.hpp>

#include <gtest/gtest.h>

#include <arpa/inet.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <functional>
#include <thread>
#include <string>
#include <vector>

namespace {

    using uut_t   = tdsl::net::tdsl_netimpl_socket;
    using errc_t  = uut_t::e_socket_error;

    /**
     * A loopback TCP listener that accepts a single connection
     * and runs the given function on it in a separate thread.
     */
    struct loopback_server {

        loopback_server() {
            listen_fd = ::socket(AF_INET, SOCK_STREAM, 0);
            EXPECT_GE(listen_fd, 0);
            int one = 1;
            ::setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
            sockaddr_in addr     = {};
            addr.sin_family      = AF_INET;
            addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            addr.sin_port        = 0;
            EXPECT_EQ(::bind(listen_fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)), 0);
            EXPECT_EQ(::listen(listen_fd, 1), 0);
            socklen_t len = sizeof(addr);
            EXPECT_EQ(::getsockname(listen_fd, reinterpret_cast<sockaddr *>(&addr), &len), 0);
            port = ntohs(addr.sin_port);
        }

        ~loopback_server() {
            stopping = true;
            // Wake up accept() in case no client has connected
            ::shutdown(listen_fd, SHUT_RDWR);
            if (worker.joinable()) {
                worker.join();
            }
            ::close(listen_fd);
        }

        void serve(std::function<void(int)> fn) {
            worker = std::thread([this, fn] {
                const int fd = ::accept(listen_fd, nullptr, nullptr);
                if (fd < 0) {
                    return;
                }
                fn(fd);
                ::close(fd);
            });
        }

        static std::vector<tdsl::uint8_t> read_exactly(int fd, std::size_t n) {
            std::vector<tdsl::uint8_t> v(n);
            std::size_t got = 0;
            while (got < n) {
                const auto r = ::recv(fd, v.data() + got, n - got, 0);
                if (r <= 0) {
                    v.resize(got);
                    break;
                }
                got += static_cast<std::size_t>(r);
            }
            return v;
        }

        static void write_all(int fd, const void * data, std::size_t n) {
            auto p = static_cast<const char *>(data);
            while (n > 0) {
                const auto r = ::send(fd, p, n, MSG_NOSIGNAL);
                if (r <= 0) {
                    return;
                }
                p += r;
                n -= static_cast<std::size_t>(r);
            }
        }

        int listen_fd       = {-1};
        tdsl::uint16_t port = {0};
        std::atomic<bool> stopping{false};
        std::vector<tdsl::uint8_t> received;
        // NOTE: The function passed to serve() runs in this thread and
        // may outlive the test body, so it must only refer to static
        // data or to members of the fixture/server, never to the test's
        // local variables.
        std::thread worker;
    };

    struct socket_driver_fixture : public ::testing::Test {
        void SetUp() override {
            // Fail fast
            uut.set_connection_timeout_params(1, 0);
            uut.set_socket_timeouts(2000, 2000);
        }

        bool connect_to_server() {
            return static_cast<bool>(uut.do_connect(tdsl::string_view{"127.0.0.1"}, server.port));
        }

        tdsl::uint8_t buf [1024] = {};
        uut_t uut{buf};
        loopback_server server;
    };

} // namespace

// --------------------------------------------------------------------------------

TEST_F(socket_driver_fixture, connect_disconnect) {
    server.serve([](int) {});
    ASSERT_TRUE(connect_to_server());
    EXPECT_TRUE(uut.is_connected());
    EXPECT_EQ(uut.do_disconnect(), 0);
    EXPECT_FALSE(uut.is_connected());
    // Disconnecting twice is harmless
    EXPECT_EQ(uut.do_disconnect(), 0);
}

// --------------------------------------------------------------------------------

TEST_F(socket_driver_fixture, connect_by_hostname) {
    server.serve([](int) {});
    ASSERT_TRUE(uut.do_connect(tdsl::string_view{"localhost"}, server.port));
    EXPECT_TRUE(uut.is_connected());
}

// --------------------------------------------------------------------------------

TEST_F(socket_driver_fixture, connect_refused) {
    // Nobody listens on this port after the listener is closed
    const auto port = server.port;
    ::close(server.listen_fd);
    server.listen_fd = ::socket(AF_INET, SOCK_STREAM, 0);
    auto r           = uut.do_connect(tdsl::string_view{"127.0.0.1"}, port);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error(), static_cast<int>(errc_t::connection_failed));
    EXPECT_FALSE(uut.is_connected());
}

// --------------------------------------------------------------------------------

TEST_F(socket_driver_fixture, connect_resolve_failed) {
    // .invalid is guaranteed to never resolve (RFC 6761)
    auto r = uut.do_connect(tdsl::string_view{"tdslite.invalid"}, 1433);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error(), static_cast<int>(errc_t::resolve_failed));
}

// --------------------------------------------------------------------------------

TEST_F(socket_driver_fixture, connect_host_too_long) {
    const std::string host(300, 'a');
    auto r = uut.do_connect(tdsl::char_view{host.data(), host.size()}, 1433);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error(), static_cast<int>(errc_t::host_too_long));
}

// --------------------------------------------------------------------------------

TEST_F(socket_driver_fixture, send_header_and_message) {
    // The server stores what it reads in its own member, which
    // outlives the server thread (unlike the test's locals).
    server.serve([this](int fd) { server.received = loopback_server::read_exactly(fd, 7); });
    ASSERT_TRUE(connect_to_server());

    const tdsl::uint8_t hdr [] = {1, 2, 3};
    const tdsl::uint8_t msg [] = {4, 5, 6, 7};
    EXPECT_EQ(uut.do_send(tdsl::byte_view{hdr}, tdsl::byte_view{msg}), 0);
    server.worker.join();
    EXPECT_EQ(server.received, (std::vector<tdsl::uint8_t>{1, 2, 3, 4, 5, 6, 7}));
}

// --------------------------------------------------------------------------------

TEST_F(socket_driver_fixture, send_not_connected) {
    const tdsl::uint8_t hdr [] = {1};
    EXPECT_EQ(uut.do_send(tdsl::byte_view{hdr}, tdsl::byte_view{}),
              static_cast<tdsl::int32_t>(errc_t::not_connected));
}

// --------------------------------------------------------------------------------

TEST_F(socket_driver_fixture, recv_exact_fragmented) {
    server.serve([](int fd) {
        // Deliver the data in small pieces
        for (tdsl::uint8_t i = 0; i < 10; i++) {
            loopback_server::write_all(fd, &i, 1);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    });
    ASSERT_TRUE(connect_to_server());

    tdsl::uint8_t dst [10] = {};
    auto r                 = uut.do_recv(10, tdsl::byte_span{dst});
    ASSERT_TRUE(r);
    EXPECT_EQ(*r, 10u);
    for (tdsl::uint8_t i = 0; i < 10; i++) {
        EXPECT_EQ(dst [i], i);
    }
}

// --------------------------------------------------------------------------------

TEST_F(socket_driver_fixture, recv_into_network_buffer) {
    server.serve([](int fd) { loopback_server::write_all(fd, "abcd", 4); });
    ASSERT_TRUE(connect_to_server());

    auto r = uut.do_recv(4);
    ASSERT_TRUE(r);
    EXPECT_EQ(*r, 4u);
    EXPECT_EQ(std::memcmp(buf, "abcd", 4), 0);
}

// --------------------------------------------------------------------------------

TEST_F(socket_driver_fixture, recv_not_enough_capacity) {
    server.serve([](int) {});
    ASSERT_TRUE(connect_to_server());
    tdsl::uint8_t dst [2] = {};
    auto r                = uut.do_recv(3, tdsl::byte_span{dst});
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error(), static_cast<int>(errc_t::not_enough_capacity));
    auto r2 = uut.do_recv(static_cast<tdsl::uint32_t>(sizeof(buf) + 1));
    ASSERT_FALSE(r2);
    EXPECT_EQ(r2.error(), static_cast<int>(errc_t::not_enough_capacity));
}

// --------------------------------------------------------------------------------

TEST_F(socket_driver_fixture, recv_peer_disconnected) {
    server.serve([](int fd) { loopback_server::write_all(fd, "ab", 2); });
    ASSERT_TRUE(connect_to_server());

    tdsl::uint8_t dst [4] = {};
    auto r                = uut.do_recv(4, tdsl::byte_span{dst});
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error(), static_cast<int>(errc_t::disconnected));
    EXPECT_FALSE(uut.is_connected());
}

// --------------------------------------------------------------------------------

TEST_F(socket_driver_fixture, recv_timeout) {
    uut.set_socket_timeouts(2000, 200);
    // Keep the connection open, but send nothing
    server.serve([this](int) {
        while (not server.stopping) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    });
    ASSERT_TRUE(connect_to_server());

    const auto start      = std::chrono::steady_clock::now();
    tdsl::uint8_t dst [4] = {};
    auto r                = uut.do_recv(4, tdsl::byte_span{dst});
    const auto elapsed    = std::chrono::steady_clock::now() - start;
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error(), static_cast<int>(errc_t::timeout));
    EXPECT_GE(elapsed, std::chrono::milliseconds(150));
    EXPECT_FALSE(uut.is_connected());
}

// --------------------------------------------------------------------------------

TEST_F(socket_driver_fixture, receive_tds_pdu) {
    // Two TDS packets, the first one without the EOM flag.
    // (static: the server thread must not refer to the test's stack)
    static const tdsl::uint8_t pdu [] = {
        0x04, 0x00, 0x00, 0x0A, 0x00, 0x00, 0x00, 0x00, 'a', 'b',
        0x04, 0x01, 0x00, 0x0B, 0x00, 0x00, 0x00, 0x00, 'c', 'd', 'e',
    };
    server.serve([](int fd) { loopback_server::write_all(fd, pdu, sizeof(pdu)); });
    ASSERT_TRUE(connect_to_server());

    std::string payload;
    uut.register_packet_data_callback(
        +[](void * uptr, tdsl::detail::e_tds_message_type,
            tdsl::binary_reader<tdsl::endian::little> & rr) -> tdsl::uint32_t {
            auto & s = *static_cast<std::string *>(uptr);
            while (rr.has_bytes(1)) {
                s.push_back(static_cast<char>(rr.read<tdsl::uint8_t>()));
            }
            return 0;
        },
        &payload);

    EXPECT_EQ(uut.do_receive_tds_pdu(), 2u);
    EXPECT_EQ(payload, "abcde");
}
