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

    if (failures != 0) {
        std::printf("%d check(s) failed\n", failures);
        return EXIT_FAILURE;
    }
    std::printf("All checks passed\n");
    return EXIT_SUCCESS;
}
