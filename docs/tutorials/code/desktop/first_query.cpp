/**
 * ____________________________________________________
 * The program of the "Your first query on desktop"
 * tutorial (docs/tutorials/desktop.md).
 *
 * Build (Linux, macOS):
 *   c++ -std=c++11 -I tdslite/src first_query.cpp -o first_query
 *
 * The --8<-- lines mark the parts that the tutorial shows.
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

// --8<-- [start:full]
// --8<-- [start:includes]
#include <tdslite-net/socket/tdsl_netimpl_socket.hpp>

#include <cstdio>
// --8<-- [end:includes]

// --8<-- [start:driver]
// The buffer that tdslite uses to send and receive data
static tdsl::uint8_t net_buf [8192] = {};
// --8<-- [end:driver]

// --8<-- [start:info_callback]
// Called for each message that SQL Server sends, errors included
static void print_message(void *, const tdsl::tds_info_token & token) noexcept {
    std::printf("server %s %u: ", token.is_error() ? "error" : "info",
                static_cast<unsigned>(token.number));
    // The message text is UTF-16; this prints its ASCII characters
    for (const char16_t c : token.msgtext) {
        std::putchar(static_cast<char>(c));
    }
    std::putchar('\n');
}
// --8<-- [end:info_callback]

// --8<-- [start:row_callback]
// Called once for each row of a result set
static void print_row(void *, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
    const auto id   = row [0].as<tdsl::int32_t>();
    const auto name = row [1].as<tdsl::char_view>();
    std::printf("%d: %.*s\n", static_cast<int>(id), static_cast<int>(name.size()), name.data());
}
// --8<-- [end:row_callback]

int main() {
    // --8<-- [start:connect]
    tdsl::socket_driver driver{net_buf};
    driver.set_info_callback(print_message);

    tdsl::socket_driver::connection_parameters params;
    params.server_name      = "127.0.0.1";
    params.port             = 1433;
    params.user_name        = "sa";
    params.password         = "Tutorial-Passw0rd";
    params.conn_retry_count = 1;

    const auto cr = driver.connect(params);
    if (not(cr == tdsl::socket_driver::e_driver_error_code::success)) {
        std::printf("could not connect to SQL Server (error %d)\n", static_cast<int>(cr));
        return 1;
    }
    std::printf("connected\n");
    // --8<-- [end:connect]

    // --8<-- [start:query]
    driver.execute_query("CREATE TABLE #fruits(id INT, name VARCHAR(16))");
    driver.execute_query("INSERT INTO #fruits VALUES (1, 'apple'), (2, 'banana'), (3, 'cherry')");

    const auto result = driver.execute_query("SELECT id, name FROM #fruits", print_row);
    if (not result) {
        std::printf("the query failed\n");
        return 1;
    }
    std::printf("%u row(s)\n", static_cast<unsigned>(result.affected_rows));
    // --8<-- [end:query]
    return 0;
}
// --8<-- [end:full]
