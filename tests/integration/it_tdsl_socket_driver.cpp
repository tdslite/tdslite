/**
 * ____________________________________________________
 * tdsl_driver integration tests with the BSD sockets
 * network implementation
 *
 * @file   it_tdsl_socket_driver.cpp
 * @author mkg <hello@mkg.dev>
 * @date   01.12.2026
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#include <tdslite-net/socket/tdsl_netimpl_socket.hpp>

#include <gtest/gtest.h>

using uut_t = tdsl::socket_driver;

/**
 * Credentials for internal mssql 2022
 */
static inline auto mssql_2022_creds() -> const uut_t::connection_parameters & {
    static uut_t::connection_parameters params = [] {
        uut_t::connection_parameters p;
        p.server_name  = "mssql-2022";
        p.user_name    = "sa";
        p.password     = "2022-tds-lite-test!";
        p.client_name  = "tdslite integration test case";
        p.app_name     = "tdslite integration test (socket)";
        p.library_name = "tdslite";
        p.db_name      = "master";
        return p;
    }();

    return params;
}

struct tds_socket_driver_it_fixture : public ::testing::Test {

    void SetUp() override {
        auto r = uut.connect(mssql_2022_creds());
        ASSERT_EQ(r, uut_t::e_driver_error_code::success);
    }

    // Smaller than the default packet size, so that
    // packets are received in multiple chunks.
    tdsl::uint8_t net_buf [2048] = {};
    uut_t uut{net_buf};
};

// --------------------------------------------------------------------------------

TEST_F(tds_socket_driver_it_fixture, select_rows) {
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

TEST_F(tds_socket_driver_it_fixture, many_rows_multi_packet) {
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

TEST_F(tds_socket_driver_it_fixture, reconnect) {
    ASSERT_EQ(uut.connect(mssql_2022_creds()), uut_t::e_driver_error_code::success);
    auto r = uut.execute_query("SELECT 1");
    ASSERT_TRUE(r);
    EXPECT_EQ(r.affected_rows, 1u);
}

// --------------------------------------------------------------------------------

TEST(tds_socket_driver_it, login_failed) {
    tdsl::uint8_t net_buf [2048] = {};
    uut_t uut{net_buf};
    auto params     = mssql_2022_creds();
    params.password = "wrong-password";
    EXPECT_EQ(uut.connect(params), uut_t::e_driver_error_code::login_failed);
}

// --------------------------------------------------------------------------------

TEST(tds_socket_driver_it, connection_failed) {
    tdsl::uint8_t net_buf [2048] = {};
    uut_t uut{net_buf};
    auto params             = mssql_2022_creds();
    params.server_name      = "tdslite.invalid";
    params.conn_retry_count = 1;
    EXPECT_EQ(uut.connect(params), uut_t::e_driver_error_code::connection_failed);
}
