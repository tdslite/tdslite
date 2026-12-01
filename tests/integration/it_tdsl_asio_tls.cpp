/**
 * ____________________________________________________
 * tdsl_driver integration tests for TLS (TDS 8.0 strict
 * mode) with the boost::asio network implementation
 *
 * Needs a SQL Server that accepts strict connections
 * (SQL Server 2025, or 2022 on Windows) with a
 * certificate signed by a test CA:
 *
 *   TDSL_TLS_TEST_CA_FILE  PEM file of the test CA (required,
 *                          the tests are skipped without it)
 *   TDSL_TLS_TEST_SERVER   server host name (default: localhost),
 *                          must be in the certificate
 *   TDSL_TLS_TEST_SERVER_IP server IP address in the certificate
 *                          (default: 127.0.0.1)
 *
 * @file   it_tdsl_asio_tls.cpp
 * @author mkg <hello@mkg.dev>
 * @date   01.12.2026
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#include <tdslite/tdslite.hpp>
#include <tdslite-net/asio/tdsl_netimpl_asio_tls.hpp>

#include <gtest/gtest.h>

#include <cstdlib>
#include <string>

using netimpl_t = tdsl::net::tdsl_netimpl_asio_tls;
using uut_t     = tdsl::detail::tdsl_driver<netimpl_t>;
using tls_opt_t = tdsl::net::tdsl_asio_tls_options;

namespace {

    std::string env_or(const char * name, const char * fallback) {
        const char * v = std::getenv(name);
        return (v && *v) ? std::string{v} : std::string{fallback};
    }

    const std::string & ca_file() {
        static const std::string v = env_or("TDSL_TLS_TEST_CA_FILE", "");
        return v;
    }

    const std::string & server() {
        static const std::string v = env_or("TDSL_TLS_TEST_SERVER", "localhost");
        return v;
    }

    const std::string & server_ip() {
        static const std::string v = env_or("TDSL_TLS_TEST_SERVER_IP", "127.0.0.1");
        return v;
    }

    uut_t::connection_parameters params_for(const std::string & host) {
        uut_t::connection_parameters p;
        p.server_name      = tdsl::string_view{host.data(), host.size()};
        p.user_name        = "sa";
        p.password         = "2022-tds-lite-test!";
        p.client_name      = "tdslite integration test case";
        p.app_name         = "tdslite integration test (asio tls)";
        p.library_name     = "tdslite";
        p.db_name          = "master";
        // Certificate errors don't go away by retrying
        p.conn_retry_count = 1;
        return p;
    }

    tls_opt_t verified_tls() {
        tls_opt_t o;
        o.ca_file = ca_file();
        return o;
    }

    // Connect with the network implementation directly, for its error code
    int net_connect_error(const tls_opt_t & options, const std::string & host) {
        netimpl_t net;
        net.set_tls_options(options);
        const auto r = net.do_connect(tdsl::char_view{host.data(), host.size()}, 1433);
        return r ? 0 : r.error();
    }

} // namespace

#define SKIP_WITHOUT_TLS_SETUP()                                                                   \
    do {                                                                                           \
        if (ca_file().empty()) {                                                                   \
            GTEST_SKIP() << "TDSL_TLS_TEST_CA_FILE is not set";                                    \
        }                                                                                          \
    } while (0)

// --------------------------------------------------------------------------------

struct tds_asio_tls_it_fixture : public ::testing::Test {
    void SetUp() override {
        SKIP_WITHOUT_TLS_SETUP();
        uut.network().set_tls_options(verified_tls());
        ASSERT_EQ(uut.connect(params_for(server())), uut_t::e_driver_error_code::success);
    }

    uut_t uut;
};

// --------------------------------------------------------------------------------

TEST_F(tds_asio_tls_it_fixture, select_rows) {
    struct ctx_t {
        int rows = 0;
        int sum  = 0;
    } ctx;

    auto r = uut.execute_query(
        "SELECT v FROM (VALUES (1), (2), (3)) AS t(v)",
        +[](void * uptr, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
            auto & c = *static_cast<ctx_t *>(uptr);
            c.rows++;
            c.sum += row [0].as<tdsl::int32_t>();
        },
        &ctx);

    ASSERT_TRUE(r);
    EXPECT_EQ(r.affected_rows, 3u);
    EXPECT_EQ(ctx.rows, 3);
    EXPECT_EQ(ctx.sum, 6);
}

// --------------------------------------------------------------------------------

TEST_F(tds_asio_tls_it_fixture, connection_is_encrypted) {
    // Ask the server how it sees this connection
    static std::string encrypt_option;
    static std::string protocol;
    encrypt_option.clear();
    protocol.clear();
    auto r = uut.execute_query(
        "SELECT CAST(encrypt_option AS VARCHAR(16)), CAST(protocol_version AS VARCHAR(16)) "
        "FROM sys.dm_exec_connections WHERE session_id = @@SPID",
        +[](void *, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
            const auto e   = row [0].as<tdsl::char_view>();
            const auto p   = row [1].as<tdsl::char_view>();
            encrypt_option = std::string{e.data(), e.size()};
            protocol       = std::string{p.data(), p.size()};
        });
    ASSERT_TRUE(r);
    EXPECT_EQ(encrypt_option, "TRUE");
}

// --------------------------------------------------------------------------------

TEST_F(tds_asio_tls_it_fixture, many_rows_multi_packet) {
    // Many TDS packets, and many TLS records
    static int rows = 0;
    rows            = 0;
    auto r          = uut.execute_query(
        "SELECT TOP 10000 a.object_id, b.name FROM sys.all_objects a CROSS JOIN "
                 "sys.all_objects b",
        +[](void *, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row &) { rows++; });

    ASSERT_TRUE(r);
    EXPECT_EQ(r.affected_rows, 10000u);
    EXPECT_EQ(rows, 10000);
}

// --------------------------------------------------------------------------------

TEST_F(tds_asio_tls_it_fixture, large_request) {
    // A request spanning several TDS packets (4096 bytes each). 12 KB in
    // UTF-16, within the 16 KB network buffer.
    std::string query = "SELECT LEN('";
    query.append(6000, 'x');
    query += "')";
    static tdsl::int32_t len = 0;
    len                      = 0;
    auto r                   = uut.execute_query(
        tdsl::string_view{query.data(), query.size()},
        +[](void *, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
            len = row [0].as<tdsl::int32_t>();
        });
    ASSERT_TRUE(r);
    EXPECT_EQ(len, 6000);
}

// --------------------------------------------------------------------------------

TEST_F(tds_asio_tls_it_fixture, affected_rows) {
    // Row counts come in the (64-bit on strict connections) DONE tokens
    ASSERT_TRUE(uut.execute_query("CREATE TABLE #t(a INT NOT NULL, c VARCHAR(16) NOT NULL)"));
    auto r = uut.execute_query("INSERT INTO #t VALUES (1, 'row1'), (2, 'row2'), (3, 'row3')");
    ASSERT_TRUE(r);
    EXPECT_EQ(r.affected_rows, 3u);
    r = uut.execute_query("UPDATE #t SET a = a + 10 WHERE a > 1");
    ASSERT_TRUE(r);
    EXPECT_EQ(r.affected_rows, 2u);
}

// --------------------------------------------------------------------------------

TEST_F(tds_asio_tls_it_fixture, rpc_with_parameters) {
    ASSERT_TRUE(uut.execute_query("CREATE TABLE #t(a INT NOT NULL, c VARCHAR(16) NOT NULL)"));
    ASSERT_TRUE(uut.execute_query("INSERT INTO #t VALUES (1, 'row1'), (2, 'row2'), (3, 'row3')"));

    tdsl::sql_parameter_int p0{2};
    tdsl::sql_parameter_varchar p1{"row2"};
    tdsl::sql_parameter_binding params [] = {p0, p1};
    static int rows                       = 0;
    static tdsl::int32_t a                = 0;
    rows                                  = 0;
    a                                     = 0;
    const auto r                          = uut.execute_rpc(
        tdsl::string_view{"SELECT a FROM #t WHERE a = @p0 AND c = @p1"}, params,
        tdsl::rpc_mode::executesql,
        +[](void *, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
            rows++;
            a = row [0].as<tdsl::int32_t>();
        });
    ASSERT_TRUE(r);
    EXPECT_EQ(rows, 1);
    EXPECT_EQ(a, 2);
}

// --------------------------------------------------------------------------------

TEST_F(tds_asio_tls_it_fixture, server_error_keeps_connection) {
    EXPECT_FALSE(uut.execute_query("SELECT * FROM #does_not_exist"));
    auto r = uut.execute_query("SELECT 1");
    ASSERT_TRUE(r);
    EXPECT_EQ(r.affected_rows, 1u);
}

// --------------------------------------------------------------------------------

TEST_F(tds_asio_tls_it_fixture, reconnect) {
    ASSERT_EQ(uut.connect(params_for(server())), uut_t::e_driver_error_code::success);
    auto r = uut.execute_query("SELECT 1");
    ASSERT_TRUE(r);
    EXPECT_EQ(r.affected_rows, 1u);
}

// --------------------------------------------------------------------------------

// After the connection is closed (as after an I/O error), the driver still
// considers the session logged in: a query must fail with a network error,
// not crash.
TEST_F(tds_asio_tls_it_fixture, query_after_disconnect_is_a_network_error) {
    uut.network().do_disconnect();
    auto r = uut.execute_query("SELECT 1");
    EXPECT_FALSE(r);
    EXPECT_TRUE(r.network_error);

    ASSERT_EQ(uut.connect(params_for(server())), uut_t::e_driver_error_code::success);
    EXPECT_TRUE(uut.execute_query("SELECT 1"));
}

// --------------------------------------------------------------------------------

namespace {
    void sum_first_column(void * uptr, const tdsl::tds_colmetadata_token &,
                          const tdsl::tdsl_row & row) {
        *static_cast<int *>(uptr) += row [0].as<tdsl::int32_t>();
    }
} // namespace

// A transaction that starts and ends in one batch works on a strict
// connection.
TEST_F(tds_asio_tls_it_fixture, transaction_within_one_batch) {
    int sum = 0;
    auto r  = uut.execute_query("CREATE TABLE #tx (a INT); "
                                 "BEGIN TRAN; INSERT INTO #tx VALUES (5); COMMIT; "
                                 "BEGIN TRAN; INSERT INTO #tx VALUES (6); ROLLBACK; "
                                 "SELECT SUM(a) + 100 * @@TRANCOUNT FROM #tx;",
                                 &sum_first_column, &sum);
    ASSERT_TRUE(r);
    EXPECT_EQ(sum, 5);
    EXPECT_TRUE(uut.execute_query("SELECT 1"));
}

// Known limitation: tdslite logs in as TDS 7.1, so on a strict connection the
// server doesn't send the descriptor of a transaction that is left open, but
// requires it in every later request (error 3989), COMMIT and ROLLBACK
// included. The session stays unusable until it is reconnected. If this test
// starts failing, the server (or tdslite) has changed: update the README.
TEST_F(tds_asio_tls_it_fixture, transaction_left_open_needs_a_reconnect) {
    ASSERT_TRUE(uut.execute_query("BEGIN TRAN"));
    auto r = uut.execute_query("ROLLBACK");
    EXPECT_FALSE(r);
    EXPECT_FALSE(r.network_error); // a server error: the connection is fine

    ASSERT_EQ(uut.connect(params_for(server())), uut_t::e_driver_error_code::success);
    int trancount = 0;
    ASSERT_TRUE(uut.execute_query("SELECT @@TRANCOUNT", &sum_first_column, &trancount));
    EXPECT_EQ(trancount, 0);
}

// --------------------------------------------------------------------------------

TEST(tds_asio_tls_it, connect_by_ip_address) {
    SKIP_WITHOUT_TLS_SETUP();
    // The certificate has the IP address too
    uut_t uut;
    uut.network().set_tls_options(verified_tls());
    EXPECT_EQ(uut.connect(params_for(server_ip())), uut_t::e_driver_error_code::success);
}

// --------------------------------------------------------------------------------

TEST(tds_asio_tls_it, host_name_override) {
    SKIP_WITHOUT_TLS_SETUP();
    // Connect by IP address, verify against the host name
    auto o      = verified_tls();
    o.host_name = server();
    uut_t uut;
    uut.network().set_tls_options(o);
    EXPECT_EQ(uut.connect(params_for(server_ip())), uut_t::e_driver_error_code::success);
}

// --------------------------------------------------------------------------------

TEST(tds_asio_tls_it, wrong_host_name_is_rejected) {
    SKIP_WITHOUT_TLS_SETUP();
    auto o      = verified_tls();
    o.host_name = "not-in-the-certificate.example";
    EXPECT_EQ(net_connect_error(o, server()), netimpl_t::tls_verify_failed);

    uut_t uut;
    uut.network().set_tls_options(o);
    EXPECT_EQ(uut.connect(params_for(server())), uut_t::e_driver_error_code::connection_failed);
}

// --------------------------------------------------------------------------------

TEST(tds_asio_tls_it, unknown_ca_is_rejected) {
    SKIP_WITHOUT_TLS_SETUP();
    // The system's certificate store doesn't have the test CA
    auto o    = verified_tls();
    o.ca_file = "";
    EXPECT_EQ(net_connect_error(o, server()), netimpl_t::tls_verify_failed);
}

// --------------------------------------------------------------------------------

TEST(tds_asio_tls_it, unreadable_ca_file) {
    SKIP_WITHOUT_TLS_SETUP();
    auto o    = verified_tls();
    o.ca_file = "/nonexistent/ca.pem";
    EXPECT_EQ(net_connect_error(o, server()), netimpl_t::tls_setup_failed);
}

// --------------------------------------------------------------------------------

TEST(tds_asio_tls_it, no_verification) {
    SKIP_WITHOUT_TLS_SETUP();
    // Encrypted, but anyone could be on the other end
    tls_opt_t o;
    o.verify = false;
    uut_t uut;
    uut.network().set_tls_options(o);
    ASSERT_EQ(uut.connect(params_for(server())), uut_t::e_driver_error_code::success);
    EXPECT_TRUE(uut.execute_query("SELECT 1"));
}

// --------------------------------------------------------------------------------

TEST(tds_asio_tls_it, without_alpn) {
    SKIP_WITHOUT_TLS_SETUP();
    auto o = verified_tls();
    o.alpn = false;
    uut_t uut;
    uut.network().set_tls_options(o);
    EXPECT_EQ(uut.connect(params_for(server())), uut_t::e_driver_error_code::success);
}
