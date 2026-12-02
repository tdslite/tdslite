/**
 * ____________________________________________________
 * Seed client for the fuzz targets: sends requests whose
 * responses cover the TDS tokens and data types, through
 * record_seeds.py's proxy, which saves each response.
 *
 * Prints one line per request, in order: "query <name>"
 * or "rpc <name>". The proxy's responses are in the same
 * order, after the login's.
 *
 * Usage: seed_client <port> <sa password>
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#include <tdslite/tdslite.hpp>
#include <tdslite-net/socket/tdsl_netimpl_socket.hpp>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

    tdsl::uint8_t net_buf [8192] = {};

    tdsl::string_view sv(const char * s) {
        return tdsl::string_view{s, static_cast<tdsl::uint32_t>(std::strlen(s))};
    }
    tdsl::socket_driver driver{net_buf};

    void query(const char * name, const std::string & sql) {
        std::printf("query %s\n", name);
        std::fflush(stdout);
        const auto r = driver.execute_query(sv(sql.c_str()));
        std::fprintf(stderr, "%s: %s%s\n", name, r ? "ok" : "failed",
                     r.network_error ? " (network error)" : "");
    }

    // The fuzz target's RPC: two parameters, an INT and a VARCHAR
    void rpc(const char * name, const char * sql) {
        std::printf("rpc %s\n", name);
        std::fflush(stdout);
        tdsl::sql_parameter_int i{42};
        tdsl::sql_parameter_varchar s{tdsl::string_view{"fuzz"}};
        tdsl::sql_parameter_binding params [] = {i, s};
        const auto r =
            driver.execute_rpc(sv(sql), tdsl::span<tdsl::sql_parameter_binding>{params},
                               tdsl::socket_driver::sql_command_rpc_mode::executesql);
        std::fprintf(stderr, "%s: %s\n", name, r ? "ok" : "failed");
    }

} // namespace

int main(int argc, char ** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <port> <sa password>\n", argv [0]);
        return EXIT_FAILURE;
    }
    tdsl::socket_driver::connection_parameters p;
    p.server_name = "127.0.0.1";
    p.port        = static_cast<tdsl::uint16_t>(std::atoi(argv [1]));
    p.user_name   = "sa";
    p.password    = sv(argv [2]);
    p.db_name     = "tempdb";
    p.app_name    = "tdslite-fuzz-seeds";
    if (not(driver.connect(p) == tdsl::socket_driver::e_driver_error_code::success)) {
        std::fprintf(stderr, "could not connect\n");
        return EXIT_FAILURE;
    }

    // Every column type, with a value and with NULL
    query("integers", "SELECT CAST(1 AS BIT), CAST(200 AS TINYINT), CAST(-300 AS SMALLINT), "
                      "CAST(-70000 AS INT), CAST(-5000000000 AS BIGINT)");
    query("integers_null", "SELECT CAST(NULL AS BIT), CAST(NULL AS TINYINT), "
                           "CAST(NULL AS SMALLINT), CAST(NULL AS INT), CAST(NULL AS BIGINT)");
    query("floats", "SELECT CAST(1.5 AS REAL), CAST(-2.25 AS FLOAT), CAST(NULL AS FLOAT), "
                    "CAST(12.3456 AS MONEY), CAST(-1.5 AS SMALLMONEY), CAST(NULL AS MONEY)");
    query("decimals", "SELECT CAST(123.45 AS DECIMAL(5,2)), CAST(-1 AS NUMERIC(38,10)), "
                      "CAST(12345678901234567890 AS DECIMAL(20,0)), CAST(NULL AS DECIMAL(9,2))");
    query("dates", "SELECT CAST('2026-12-03 10:20:30' AS DATETIME), "
                   "CAST('2026-12-03 10:20' AS SMALLDATETIME), CAST('2026-12-03' AS DATE), "
                   "CAST('10:20:30.1234567' AS TIME), "
                   "CAST('2026-12-03 10:20:30.1234567' AS DATETIME2), "
                   "CAST('2026-12-03 10:20:30 +01:00' AS DATETIMEOFFSET), "
                   "CAST(NULL AS DATETIME), CAST(NULL AS DATE)");
    query("strings", "SELECT CAST('abc' AS CHAR(5)), CAST('abc' AS VARCHAR(10)), "
                     "CAST(N'\xC3\xA7\xE2\x82\xAC' AS NCHAR(4)), N'\xF0\x9F\x98\x80', "
                     "CAST('' AS VARCHAR(10)), CAST(NULL AS VARCHAR(10)), CAST(NULL AS NVARCHAR(5))");
    query("max_types", "SELECT CAST(REPLICATE('x', 100) AS VARCHAR(MAX)), "
                       "CAST(REPLICATE(N'y', 100) AS NVARCHAR(MAX)), "
                       "CAST(0x0102 AS VARBINARY(MAX)), CAST(NULL AS VARCHAR(MAX))");
    query("lobs", "SELECT CAST('text' AS TEXT), CAST(N'ntext' AS NTEXT), CAST(0x0A0B AS IMAGE), "
                  "CAST(NULL AS TEXT)");
    query("binary", "SELECT CAST(0x0A0BFF AS BINARY(4)), CAST(0x0A0BFF AS VARBINARY(10)), "
                    "CAST(NULL AS VARBINARY(10)), "
                    "CAST('A1B2C3D4-E5F6-0718-293A-4B5C6D7E8F90' AS UNIQUEIDENTIFIER), "
                    "CAST(NULL AS UNIQUEIDENTIFIER)");
    query("variant_xml", "SELECT CAST(42 AS SQL_VARIANT), CAST(N'v' AS SQL_VARIANT), "
                         "CAST('<a b=\"1\">x</a>' AS XML), CAST(NULL AS XML)");

    // Shapes of results
    query("no_rows", "SELECT 1 AS a WHERE 1 = 0");
    query("many_rows", "SELECT TOP 300 o.name, o.object_id, o.create_date FROM sys.all_objects o "
                       "ORDER BY o.object_id");
    // Values that span packets (4096 bytes), but fit in the 8 KB buffer:
    // tdslite reads no token larger than its buffer
    query("long_value", "SELECT REPLICATE(CAST(N'z' AS NVARCHAR(MAX)), 3000)");
    query("wide_row", "SELECT REPLICATE('a', 3000) AS a, REPLICATE('b', 3000) AS b");
    query("result_sets", "SELECT 1 AS a; SELECT N'two' AS b, 2.5 AS c; SELECT 3 WHERE 1 = 0");
    query("nullable_rows", "SELECT x, y FROM (VALUES (CAST(NULL AS INT), CAST(NULL AS FLOAT)), "
                           "(5, 2.5), (NULL, 1.0), (7, NULL)) v(x, y)");
    query("long_names", "SELECT 1 AS [" + std::string(128, 'n') + "]");
    query("rowcount", "DECLARE @t TABLE (a INT); INSERT INTO @t VALUES (1), (2), (3); "
                      "UPDATE @t SET a = a + 1");
    query("nocount", "SET NOCOUNT ON; SELECT 1; SET NOCOUNT OFF");

    // Messages and errors
    query("print", "PRINT 'hello'; SELECT 1");
    query("info", "RAISERROR('a message', 10, 1) WITH NOWAIT; SELECT 1");
    query("error", "THROW 50001, 'rejected on purpose', 1");
    query("error_after_row", "SELECT 42; THROW 50002, 'after the row', 1");
    query("bad_column", "SELECT no_such_column FROM sys.objects");
    query("conversion", "SELECT CAST('x' AS INT)");
    query("use_db", "USE master; USE tempdb");
    query("language", "SET LANGUAGE us_english");
    query("transaction", "BEGIN TRAN; SELECT @@TRANCOUNT; COMMIT");

    // RPCs: rows, return status and values, errors
    rpc("rpc_select", "SELECT @p0, @p1");
    rpc("rpc_rows", "SELECT TOP 50 name, object_id FROM sys.all_objects WHERE object_id > @p0");
    rpc("rpc_error", "SELECT @p0 / 0");
    rpc("rpc_proc", "EXEC sp_executesql N'SELECT @a', N'@a INT', @p0");
    rpc("rpc_return", "DECLARE @r INT; EXEC @r = sp_executesql N'RETURN 7'; SELECT @r, @p1");
    rpc("rpc_no_rows", "SELECT @p0 WHERE 1 = 0");
    return EXIT_SUCCESS;
}
