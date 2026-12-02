/**
 * ____________________________________________________
 * Desktop test of the ESPHome component's SQL worker
 *
 * Runs the worker (the part of the component that talks
 * to SQL Server) against a real server: typed parameters,
 * NaN readings, server errors, the queue limit and an
 * unreachable server.
 *
 * Usage: sql_worker_test [sa password]
 * Needs SQL Server on 127.0.0.1:1433.
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#include "../components/sql_server/sql_worker.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace tdsl_esphome;

static int failures = 0;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::printf("FAILED line %d: %s\n", __LINE__, #cond);                                  \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

static void print_log(log_level level, const std::string & message) {
    static const char * names [] = {"E", "W", "I", "D"};
    std::printf("  [%s] %s\n", names [static_cast<int>(level)], message.c_str());
}

static sql_request query(std::string text, std::vector<sql_value> params = {}) {
    sql_request r;
    r.query  = std::move(text);
    r.params = std::move(params);
    return r;
}

int main(int argc, char ** argv) {
    sql_settings s;
    s.host     = "127.0.0.1";
    s.username = "sa";
    s.password = argc > 1 ? argv [1] : "Tutorial-Passw0rd";
    s.database = "tempdb";

    std::printf("Typed parameters, NaN, and server errors\n");
    {
        sql_worker w{s, print_log};
        w.start();
        w.submit(query("IF OBJECT_ID('dbo.esphome_test') IS NOT NULL DROP TABLE dbo.esphome_test; "
                       "CREATE TABLE dbo.esphome_test (r REAL, i BIGINT, b BIT, t VARCHAR(32))"));
        w.submit(query("INSERT INTO dbo.esphome_test VALUES (@p0, @p1, @p2, @p3)",
                       {sql_value::real(21.5f), sql_value::integer(-5000000000LL),
                        sql_value::boolean(true), sql_value::text("greenhouse")}));
        w.submit(query("INSERT INTO dbo.esphome_test VALUES (@p0, @p1, @p2, @p3)",
                       {sql_value::real(-3.25f), sql_value::integer(7),
                        sql_value::boolean(false), sql_value::text("garden")}));
        // Skipped before it reaches the server
        w.submit(query("INSERT INTO dbo.esphome_test VALUES (@p0, 0, 0, 'nan')",
                       {sql_value::real(std::nanf(""))}));
        // A server error, with and without parameters
        w.submit(query("THROW 50001, 'rejected on purpose', 1"));
        w.submit(query("INSERT INTO dbo.no_such_table VALUES (@p0)", {sql_value::integer(1)}));
        // Succeeds only if the rows arrived intact
        w.submit(query("IF (SELECT COUNT(*) FROM dbo.esphome_test) <> 2 "
                       "OR NOT EXISTS (SELECT 1 FROM dbo.esphome_test WHERE r = 21.5 AND "
                       "i = -5000000000 AND b = 1 AND t = 'greenhouse') "
                       "OR NOT EXISTS (SELECT 1 FROM dbo.esphome_test WHERE r = -3.25 AND "
                       "i = 7 AND b = 0 AND t = 'garden') "
                       "THROW 50002, 'rows not as expected', 1"));
        w.submit(query("DROP TABLE dbo.esphome_test"));
        CHECK(w.wait_idle(30000));
        const auto st = w.stats();
        std::printf("  succeeded %u, failed %u, dropped %u\n", st.succeeded, st.failed,
                    st.dropped);
        CHECK(st.succeeded == 5);
        CHECK(st.failed == 2);
        CHECK(st.dropped == 1);
        CHECK(w.is_connected());
    }

    std::printf("Unreachable server: requests wait, the oldest are dropped\n");
    {
        sql_settings bad       = s;
        bad.host               = "127.0.0.1";
        bad.port               = 1; // nothing listens here
        bad.queue_size         = 2;
        bad.connect_timeout_ms = 500;
        bad.reconnect_min_ms   = 100;
        bad.reconnect_max_ms   = 200;
        sql_worker w{bad, print_log};
        for (int i = 0; i < 5; i++) {
            w.submit(query("SELECT " + std::to_string(i)));
        }
        w.start();
        CHECK(not w.wait_idle(1500));
        const auto st = w.stats();
        CHECK(st.dropped == 3);
        CHECK(st.succeeded == 0);
        // One is being sent (waiting for a connection), one waits behind it
        CHECK(w.queued() == 1);
        CHECK(not w.is_connected());
        // Stops promptly while waiting to reconnect
    }

    std::printf("Connection killed by the server: reconnect, and send again\n");
    {
        sql_worker w{s, print_log};
        sql_worker killer{s, print_log};
        w.start();
        killer.start();
        w.submit(query("IF OBJECT_ID('dbo.esphome_spid') IS NOT NULL DROP TABLE dbo.esphome_spid; "
                       "CREATE TABLE dbo.esphome_spid (spid INT, n INT); "
                       "INSERT INTO dbo.esphome_spid VALUES (@@SPID, 0)"));
        CHECK(w.wait_idle(10000));
        killer.submit(query("DECLARE @k NVARCHAR(32) = N'KILL ' + "
                            "(SELECT CAST(spid AS NVARCHAR(10)) FROM dbo.esphome_spid); "
                            "EXEC(@k)"));
        CHECK(killer.wait_idle(10000));
        // The first attempt finds the connection gone
        w.submit(query("UPDATE dbo.esphome_spid SET n = n + 1"));
        CHECK(w.wait_idle(30000));
        killer.submit(query("IF (SELECT n FROM dbo.esphome_spid) <> 1 "
                            "THROW 50003, 'the update ran other than once', 1; "
                            "DROP TABLE dbo.esphome_spid"));
        CHECK(killer.wait_idle(10000));
        const auto st = w.stats();
        const auto ks = killer.stats();
        std::printf("  succeeded %u, failed %u, reconnects %u\n", st.succeeded, st.failed,
                    st.reconnects);
        CHECK(st.succeeded == 2);
        CHECK(st.failed == 0);
        CHECK(st.reconnects == 1);
        CHECK(ks.succeeded == 2);
        CHECK(ks.failed == 0);
    }

    std::printf("Results: the first row, of each column type\n");
    {
        sql_worker w{s, print_log};
        w.start();
        sql_result r;
        auto keep = [&r](sql_result && res) { r = std::move(res); };

        sql_request q = query(
            "SELECT CAST(1 AS BIT), CAST(200 AS TINYINT), CAST(-300 AS SMALLINT), "
            "CAST(-70000 AS INT), CAST(-5000000000 AS BIGINT), CAST(1.5 AS REAL), "
            "CAST(2.25 AS FLOAT), CAST(12.3456 AS MONEY), CAST(-1.5 AS SMALLMONEY), "
            "CAST('abc' AS VARCHAR(10)), "
            "NCHAR(231) + NCHAR(287) + NCHAR(8364) + NCHAR(55357) + NCHAR(56832), "
            "CAST(NULL AS INT), 0x0A0BFF, CAST('42' AS VARCHAR(4))");
        q.on_done = keep;
        w.submit(std::move(q));
        CHECK(w.wait_idle(10000));
        CHECK(r.ok);
        CHECK(r.row_count == 1);
        CHECK(r.columns() == 14);
        CHECK(r.get_bool(0) && r.get_int(0) == 1);
        CHECK(r.get_int(1) == 200);
        CHECK(r.get_int(2) == -300);
        CHECK(r.get_int(3) == -70000);
        CHECK(r.get_int(4) == -5000000000LL);
        CHECK(r.get_float(5) == 1.5f);
        CHECK(r.get_double(6) == 2.25);
        CHECK(std::fabs(r.get_double(7) - 12.3456) < 1e-9);
        CHECK(r.get_double(8) == -1.5);
        CHECK(r.get_string(9) == "abc");
        CHECK(std::isnan(r.get_float(9)));
        CHECK(r.get_string(10) == "\xC3\xA7\xC4\x9F\xE2\x82\xAC\xF0\x9F\x98\x80");
        CHECK(r.is_null(11) && std::isnan(r.get_float(11)) && r.get_string(11).empty());
        CHECK(r.get_string(12) == "0A0BFF");
        CHECK(r.get_int(13) == 42 && r.get_float(13) == 42.0f && r.get_bool(13) == false);
        CHECK(r.get_string(4) == "-5000000000" && r.get_string(5) == "1.5");
        CHECK(r.is_null(99) && std::isnan(r.get_float(99)));

        // Nullable columns (sent as other TDS types), several rows
        q         = query("SELECT x, y FROM (VALUES (CAST(NULL AS INT), CAST(NULL AS FLOAT)), "
                          "(5, 2.5)) v(x, y)");
        q.on_done = keep;
        w.submit(std::move(q));
        CHECK(w.wait_idle(10000));
        CHECK(r.ok && r.row_count == 2 && r.is_null(0) && r.is_null(1));
        q         = query("SELECT x, y FROM (VALUES (5, 2.5), (CAST(NULL AS INT), "
                          "CAST(NULL AS FLOAT))) v(x, y)");
        q.on_done = keep;
        w.submit(std::move(q));
        CHECK(w.wait_idle(10000));
        CHECK(r.ok && r.get_int(0) == 5 && r.get_double(1) == 2.5);

        // With parameters (an RPC), and no rows
        q         = query("SELECT @p0 + 1, @p1", {sql_value::integer(41), sql_value::text("hi")});
        q.on_done = keep;
        w.submit(std::move(q));
        CHECK(w.wait_idle(10000));
        CHECK(r.ok && r.get_int(0) == 42 && r.get_string(1) == "hi");
        q         = query("SELECT 1 WHERE 1 = 0");
        q.on_done = keep;
        w.submit(std::move(q));
        CHECK(w.wait_idle(10000));
        CHECK(r.ok && r.row_count == 0 && not r.has_row() && r.is_null(0));

        // Errors
        q         = query("THROW 50001, 'rejected on purpose', 1");
        q.on_done = keep;
        w.submit(std::move(q));
        CHECK(w.wait_idle(10000));
        CHECK(not r.ok && r.error_code == 50001 && r.error == "rejected on purpose");
        q         = query("SELECT @p0", {sql_value::real(std::nanf(""))});
        q.on_done = keep;
        w.submit(std::move(q));
        CHECK(not r.ok && r.error.find("not a number") != std::string::npos);
    }

    std::printf("Dropped requests complete too\n");
    {
        sql_settings bad       = s;
        bad.port               = 1;
        bad.queue_size         = 1;
        bad.connect_timeout_ms = 500;
        sql_worker w{bad, print_log};
        int dropped = 0;
        for (int i = 0; i < 3; i++) {
            sql_request q = query("SELECT 1");
            q.on_done     = [&dropped](sql_result && res) {
                if (not res.ok && res.error.find("queue was full") != std::string::npos) {
                    dropped++;
                }
            };
            w.submit(std::move(q));
        }
        CHECK(dropped == 2);
    }

    if (failures != 0) {
        std::printf("%d check(s) failed\n", failures);
        return EXIT_FAILURE;
    }
    std::printf("All checks passed\n");
    return EXIT_SUCCESS;
}
