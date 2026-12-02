/**
 * ____________________________________________________
 * The program of the "Call a stored procedure" how-to
 * guide (docs/how-to/stored-procedures.md).
 *
 * Runs against the SQL Server of the tutorials (see
 * docs/tutorials/index.md); .github/workflows/docs.yml
 * runs it in CI and checks its output. The procedures
 * are created in tempdb and dropped at the end.
 *
 * The --8<-- lines mark the parts that the guide shows.
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#include <tdslite-net/socket/tdsl_netimpl_socket.hpp>

#include <cstdio>

static tdsl::uint8_t net_buf [4096] = {};
static tdsl::socket_driver driver{net_buf};

// --8<-- [start:info_callback]
// Errors the server reported for the current request
static int server_errors = 0;

static void print_message(void *, const tdsl::tds_info_token & token) noexcept {
    if (not token.is_error()) {
        return;
    }
    server_errors++;
    std::printf("server error %u: ", static_cast<unsigned>(token.number));
    for (const char16_t c : token.msgtext) {
        std::putchar(static_cast<char>(c));
    }
    std::putchar('\n');
}
// --8<-- [end:info_callback]

// --8<-- [start:row_callback]
// One callback receives the rows of every result set the procedure
// returns. The column metadata tells them apart, e.g. by column count.
static void print_row(void *, const tdsl::tds_colmetadata_token & columns,
                      const tdsl::tdsl_row & row) {
    if (columns.columns.size() == 2) {
        const auto device = row [1].as<tdsl::char_view>();
        std::printf("count: %d (%.*s)\n", static_cast<int>(row [0].as<tdsl::int32_t>()),
                    static_cast<int>(device.size()), device.data());
    } else {
        std::printf("value: %d\n", static_cast<int>(row [0].as<tdsl::int32_t>()));
    }
}
// --8<-- [end:row_callback]

template <typename T>
static bool run(const T & sql) {
    return static_cast<bool>(driver.execute_query(sql));
}

int main() {
    driver.set_info_callback(print_message);

    tdsl::socket_driver::connection_parameters params;
    params.server_name = "127.0.0.1";
    params.user_name   = "sa";
    params.password    = "Tutorial-Passw0rd";
    params.db_name     = "tempdb";
    if (not(driver.connect(params) == tdsl::socket_driver::e_driver_error_code::success)) {
        std::puts("could not connect");
        return 1;
    }

    run("CREATE TABLE dbo.readings (id INT IDENTITY PRIMARY KEY, device VARCHAR(32) NOT NULL, "
        "temperature REAL NOT NULL)");
    // --8<-- [start:procedures]
    run("CREATE PROCEDURE dbo.add_reading @device VARCHAR(32), @temperature REAL AS "
        "BEGIN SET NOCOUNT ON; "
        "IF @temperature > 80 RAISERROR('temperature out of range', 16, 1); "
        "ELSE INSERT INTO dbo.readings (device, temperature) VALUES (@device, @temperature); END");
    run("CREATE PROCEDURE dbo.count_readings @device VARCHAR(32), @total INT OUTPUT AS "
        "BEGIN SELECT COUNT(*), @device FROM dbo.readings WHERE device = @device; "
        "SELECT @total = COUNT(*) FROM dbo.readings; RETURN 7; END");
    // --8<-- [end:procedures]

    // --8<-- [start:exec_query]
    // Fixed arguments: EXEC in a plain query
    const auto qr = driver.execute_query("EXEC dbo.add_reading 'greenhouse-1', 21.5");
    std::printf("exec: %s\n", qr ? "ok" : "failed");
    // --8<-- [end:exec_query]

    // --8<-- [start:exec_rpc]
    // Values from the program: parameters, passed on to the procedure
    tdsl::sql_parameter_varchar device{"greenhouse-1"};
    tdsl::sql_parameter_float4 temperature{22.0f};
    tdsl::sql_parameter_binding args []{device, temperature};
    const auto rr = driver.execute_rpc(
        tdsl::string_view{"EXEC dbo.add_reading @device = @p0, @temperature = @p1"}, args);
    std::printf("exec with parameters: %s\n", rr ? "ok" : "failed");
    // --8<-- [end:exec_rpc]

    // --8<-- [start:exec_error]
    // RAISERROR in a procedure with SET NOCOUNT ON: the result can say
    // success, so count the errors that reach the info callback too
    temperature   = 95.0f;
    server_errors = 0;
    const auto er = driver.execute_rpc(
        tdsl::string_view{"EXEC dbo.add_reading @device = @p0, @temperature = @p1"}, args);
    const bool rejected = not er || server_errors > 0;
    if (rejected) {
        std::puts("rejected by the procedure");
    }
    // --8<-- [end:exec_error]

    // --8<-- [start:exec_output]
    // Result sets, the OUTPUT parameter and the return value. tdslite
    // has no OUTPUT bindings: catch them in variables, then SELECT them.
    tdsl::sql_parameter_binding count_args []{device};
    const auto cr = driver.execute_rpc(
        tdsl::string_view{"DECLARE @total INT, @status INT; "
                          "EXEC @status = dbo.count_readings "
                          "    @device = @p0, @total = @total OUTPUT; "
                          "SELECT @total; SELECT @status;"},
        count_args, tdsl::rpc_mode::executesql, print_row);
    std::printf("count: %s\n", cr ? "ok" : "failed");
    // --8<-- [end:exec_output]

    run("DROP PROCEDURE dbo.add_reading; DROP PROCEDURE dbo.count_readings; "
        "DROP TABLE dbo.readings");
    return (qr && rr && rejected && cr) ? 0 : 1;
}
