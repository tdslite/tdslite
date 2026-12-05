/**
 * ____________________________________________________
 * Desktop test of the ESPHome component's SQL worker
 *
 * Runs the worker (the part of the component that talks
 * to SQL Server) against a real server: typed parameters,
 * NaN readings, server errors, the queue limit, an
 * unreachable server, lost connections and timeouts.
 *
 * Usage: sql_worker_test [sa password]
 * Needs SQL Server on 127.0.0.1:1433.
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#include "../components/sql_server/sql_worker.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <vector>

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

    std::printf("Unreachable server: requests that don't wait fail at once\n");
    {
        sql_settings bad       = s;
        bad.port               = 1;
        bad.connect_timeout_ms = 500;
        bad.reconnect_min_ms   = 5000; // no second attempt during the test
        sql_worker w{bad, print_log};
        w.start();
        std::vector<std::string> results;
        std::mutex m;
        auto record = [&](sql_result && r) {
            std::lock_guard<std::mutex> lock{m};
            results.push_back(r.ok ? "ok" : r.error);
        };
        sql_request waits = query("SELECT 1");
        waits.on_done     = record;
        w.submit(std::move(waits));
        for (int i = 0; i < 2; i++) {
            sql_request q           = query("SELECT 2");
            q.wait_for_connection   = false;
            q.on_done               = record;
            w.submit(std::move(q));
        }
        // Both fail after the first attempt, the one that waits doesn't
        std::this_thread::sleep_for(std::chrono::milliseconds{2000});
        {
            std::lock_guard<std::mutex> lock{m};
            CHECK(results.size() == 2);
            for (const auto & r : results) {
                CHECK(r.find("Not connected: could not connect") == 0);
            }
        }
        // One that comes during the backoff fails without a new attempt
        sql_request late         = query("SELECT 3");
        late.wait_for_connection = false;
        late.on_done             = record;
        const auto t0            = std::chrono::steady_clock::now();
        w.submit(std::move(late));
        for (int i = 0; i < 100; i++) {
            {
                std::lock_guard<std::mutex> lock{m};
                if (results.size() == 3) {
                    break;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds{10});
        }
        CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds{400});
        // Stopping completes the one still waiting
        CHECK(w.stop(1000));
        std::lock_guard<std::mutex> lock{m};
        CHECK(results.size() == 4 && results.back() == "Stopped");
        CHECK(w.stats().failed == 3);
    }

    std::printf("Connection killed by the server\n");
    {
        sql_worker w{s, print_log};
        sql_worker killer{s, print_log};
        w.start();
        killer.start();
        sql_result r;
        auto keep = [&r](sql_result && res) { r = std::move(res); };
        auto kill = [&] {
            killer.submit(query("DECLARE @k NVARCHAR(32) = N'KILL ' + "
                                "(SELECT CAST(spid AS NVARCHAR(10)) FROM dbo.esphome_spid); "
                                "EXEC(@k)"));
            CHECK(killer.wait_idle(10000));
        };
        auto note_spid = [&] {
            w.submit(query("UPDATE dbo.esphome_spid SET spid = @@SPID"));
            CHECK(w.wait_idle(30000));
        };
        w.submit(query("IF OBJECT_ID('dbo.esphome_spid') IS NOT NULL DROP TABLE dbo.esphome_spid; "
                       "CREATE TABLE dbo.esphome_spid (spid INT, n INT); "
                       "INSERT INTO dbo.esphome_spid VALUES (@@SPID, 0)"));
        CHECK(w.wait_idle(10000));

        // Killed while idle: the worker sees the closed connection before
        // sending, reconnects, and the request runs once
        kill();
        std::this_thread::sleep_for(std::chrono::milliseconds{300});
        sql_request q = query("UPDATE dbo.esphome_spid SET n = n + 1");
        q.on_done     = keep;
        w.submit(std::move(q));
        CHECK(w.wait_idle(30000));
        CHECK(r.ok);

        // Killed while running: the server may or may not have run it, so
        // it isn't sent again
        note_spid();
        q         = query("WAITFOR DELAY '00:00:02'; UPDATE dbo.esphome_spid SET n = n + 10");
        q.on_done = keep;
        w.submit(std::move(q));
        std::this_thread::sleep_for(std::chrono::milliseconds{700});
        kill();
        CHECK(w.wait_idle(30000));
        // The server says why (596: killed), or the connection just drops
        CHECK(not r.ok && (r.error_code == 596 ||
                           r.error.find("Connection lost: the server may or may not") == 0));

        // ... unless it may be sent again
        note_spid();
        q                = query("WAITFOR DELAY '00:00:02'; UPDATE dbo.esphome_spid SET n = n + 100");
        q.resend_if_lost = true;
        q.on_done        = keep;
        w.submit(std::move(q));
        std::this_thread::sleep_for(std::chrono::milliseconds{700});
        kill();
        CHECK(w.wait_idle(30000));
        CHECK(r.ok);

        killer.submit(query("IF (SELECT n FROM dbo.esphome_spid) <> 101 "
                            "THROW 50003, 'the updates ran other than expected', 1; "
                            "DROP TABLE dbo.esphome_spid"));
        CHECK(killer.wait_idle(10000));
        const auto st = w.stats();
        const auto ks = killer.stats();
        std::printf("  succeeded %u, failed %u, reconnects %u\n", st.succeeded, st.failed,
                    st.reconnects);
        CHECK(st.succeeded == 5);
        CHECK(st.failed == 1);
        CHECK(st.reconnects == 3);
        CHECK(ks.succeeded == 4);
        CHECK(ks.failed == 0);
    }

    std::printf("The network goes down and comes back\n");
    {
        sql_settings slow     = s;
        slow.reconnect_min_ms = 30000; // only the network's return can hurry it
        slow.reconnect_max_ms = 30000;
        sql_worker w{slow, print_log};
        w.set_network_up(false); // as at boot, before Wi-Fi is up
        w.start();
        std::vector<std::string> results;
        std::mutex m;
        auto record = [&](sql_result && r) {
            std::lock_guard<std::mutex> lock{m};
            results.push_back(r.ok ? "ok" : r.error);
        };
        auto count = [&] {
            std::lock_guard<std::mutex> lock{m};
            return results.size();
        };
        sql_request q         = query("SELECT 1");
        q.wait_for_connection = false;
        q.on_done             = record;
        w.submit(std::move(q));
        q         = query("SELECT 2");
        q.on_done = record;
        w.submit(std::move(q));
        std::this_thread::sleep_for(std::chrono::milliseconds{500});
        {
            std::lock_guard<std::mutex> lock{m};
            CHECK(results.size() == 1 && results [0] == "Not connected: the network is down");
        }
        CHECK(not w.is_connected());
        // Up: it connects at once, and the waiting request runs
        auto t0 = std::chrono::steady_clock::now();
        w.set_network_up(true);
        CHECK(w.wait_idle(5000));
        CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds{3000});
        CHECK(count() == 2 && results [1] == "ok");
        CHECK(w.is_connected());
        // Down while connected: the connection is closed at once, idle or
        // not; back, it reconnects
        w.set_network_up(false);
        CHECK(not w.is_connected());
        std::this_thread::sleep_for(std::chrono::milliseconds{200});
        w.set_network_up(true);
        q         = query("SELECT 1");
        q.on_done = record;
        w.submit(std::move(q));
        CHECK(w.wait_idle(5000));
        CHECK(count() == 3 && results [2] == "ok");
        CHECK(w.stats().reconnects == 0);
        w.set_network_up(false);
        q         = query("SELECT 3");
        q.on_done = record;
        w.submit(std::move(q));
        std::this_thread::sleep_for(std::chrono::milliseconds{300});
        CHECK(not w.is_connected() && count() == 3);
        w.set_network_up(true);
        CHECK(w.wait_idle(5000));
        CHECK(count() == 4 && results [3] == "ok");
    }

    std::printf("The network's return cuts the backoff short\n");
    {
        sql_settings bad       = s;
        bad.port               = 1;
        bad.connect_timeout_ms = 500;
        bad.reconnect_min_ms   = 30000;
        bad.reconnect_max_ms   = 30000;
        int attempts           = 0;
        std::mutex m;
        sql_worker w{bad, [&](log_level level, const std::string & message) {
                         print_log(level, message);
                         if (message.find("could not connect") == 0) {
                             std::lock_guard<std::mutex> lock{m};
                             attempts++;
                         }
                     }};
        w.start();
        w.submit(query("SELECT 1"));
        std::this_thread::sleep_for(std::chrono::milliseconds{1000});
        w.set_network_up(false);
        w.set_network_up(true);
        std::this_thread::sleep_for(std::chrono::milliseconds{1000});
        std::lock_guard<std::mutex> lock{m};
        CHECK(attempts == 2);
    }

    std::printf("Too large for the network buffer\n");
    {
        sql_worker w{s, print_log};
        w.start();
        sql_result r;
        auto keep = [&r](sql_result && res) { r = std::move(res); };
        // A row of 8000 bytes: it ran, and isn't sent again
        sql_request q    = query("SELECT CAST(REPLICATE(N'x', 4000) AS NVARCHAR(4000))");
        q.resend_if_lost = true;
        q.on_done        = keep;
        w.submit(std::move(q));
        CHECK(w.wait_idle(10000));
        CHECK(not r.ok && r.error.find("Response too large") == 0);
        CHECK(w.stats().reconnects == 1);
        // A query of 2100 characters, and a parameter of 4000
        q         = query("SELECT '" + std::string(2100, 'q') + "'");
        q.on_done = keep;
        w.submit(std::move(q));
        CHECK(w.wait_idle(10000));
        CHECK(not r.ok && r.error.find("too large for the 4 KB network buffer") != std::string::npos);
        q         = query("SELECT LEN(@p0)", {sql_value::text(std::string(4000, 'p'))});
        q.on_done = keep;
        w.submit(std::move(q));
        CHECK(w.wait_idle(10000));
        CHECK(not r.ok && r.error.find("too large for the 4 KB network buffer") != std::string::npos);
        // A row of 4000 bytes fits
        {
            sql_settings big  = s;
            big.max_text_size = 4000;
            sql_worker wb{big, print_log};
            wb.start();
            q         = query("SELECT CAST(REPLICATE('y', 4000) AS VARCHAR(4000))");
            q.on_done = keep;
            wb.submit(std::move(q));
            CHECK(wb.wait_idle(10000));
            CHECK(r.ok && r.get_string(0).size() == 4000);
        }
        // Neither broke the connection
        q         = query("SELECT LEN(@p0)", {sql_value::text(std::string(1900, 'p'))});
        q.on_done = keep;
        w.submit(std::move(q));
        CHECK(w.wait_idle(10000));
        CHECK(r.ok && r.get_int(0) == 1900);
        CHECK(w.stats().reconnects == 1);
    }

    std::printf("Drop warnings: one a second at most\n");
    {
        sql_settings bad       = s;
        bad.port               = 1;
        bad.queue_size         = 1;
        bad.connect_timeout_ms = 300;
        bad.reconnect_min_ms   = 30000;
        std::vector<std::string> warnings;
        std::mutex m;
        sql_worker w{bad, [&](log_level, const std::string & message) {
                         if (message.find("Queue full") == 0) {
                             std::lock_guard<std::mutex> lock{m};
                             warnings.push_back(message);
                         }
                     }};
        for (int i = 0; i < 500; i++) {
            w.submit(query("SELECT 1"));
        }
        CHECK(w.stats().dropped == 499);
        {
            std::lock_guard<std::mutex> lock{m};
            CHECK(warnings.size() == 1);
        }
        // The worker logs the rest before it waits for the server
        w.start();
        std::this_thread::sleep_for(std::chrono::milliseconds{1000});
        std::lock_guard<std::mutex> lock{m};
        CHECK(warnings.size() == 2 &&
              warnings.back().find("dropped 498 requests") != std::string::npos);
    }

    std::printf("A query slower than the response timeout: fails once\n");
    {
        sql_settings quick  = s;
        quick.io_timeout_ms = 1000;
        sql_worker w{quick, print_log};
        w.start();
        sql_result r;
        sql_request q = query("WAITFOR DELAY '00:00:03'");
        q.on_done     = [&r](sql_result && res) { r = std::move(res); };
        const auto t0 = std::chrono::steady_clock::now();
        w.submit(std::move(q));
        CHECK(w.wait_idle(10000));
        CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds{2500});
        CHECK(not r.ok && r.error.find("Connection lost") == 0);
        CHECK(w.stats().reconnects == 1);
    }

    std::printf("A response item larger than the network buffer: fails once, not sent again\n");
    {
        sql_worker w{s, print_log};
        w.start();
        sql_result r1, r2, r3, r4;
        w.submit(query("IF OBJECT_ID('dbo.esphome_big') IS NOT NULL DROP TABLE dbo.esphome_big; "
                       "CREATE TABLE dbo.esphome_big (n INT)"));
        // Sending it again would insert another row
        sql_request q1 = query("INSERT INTO dbo.esphome_big VALUES (1); "
                               "SELECT REPLICATE(CAST('z' AS VARCHAR(MAX)), 9000)");
        q1.resend_if_lost = true;
        q1.on_done        = [&r1](sql_result && res) { r1 = std::move(res); };
        w.submit(std::move(q1));
        // Same, with parameters
        sql_request q2 = query("INSERT INTO dbo.esphome_big VALUES (@p0); "
                               "SELECT REPLICATE(CAST('z' AS VARCHAR(MAX)), 9000)",
                               {sql_value::integer(2)});
        q2.resend_if_lost = true;
        q2.on_done        = [&r2](sql_result && res) { r2 = std::move(res); };
        w.submit(std::move(q2));
        // A message larger than the buffer
        sql_request q3 = query("PRINT REPLICATE(CAST('m' AS VARCHAR(MAX)), 5000)");
        q3.on_done     = [&r3](sql_result && res) { r3 = std::move(res); };
        w.submit(std::move(q3));
        // The next request is answered, by a new connection
        sql_request q4 = query("SELECT COUNT(*), SUM(n) FROM dbo.esphome_big");
        q4.on_done     = [&r4](sql_result && res) { r4 = std::move(res); };
        w.submit(std::move(q4));
        CHECK(w.wait_idle(30000));
        CHECK(not r1.ok && r1.error.find("Response too large") == 0);
        CHECK(not r2.ok && r2.error.find("Response too large") == 0);
        CHECK(not r3.ok && r3.error.find("Response too large") == 0);
        CHECK(r4.ok && r4.get_int(0) == 2 && r4.get_int(1) == 3);
        CHECK(w.stats().reconnects == 3);
        w.submit(query("DROP TABLE dbo.esphome_big"));
        CHECK(w.wait_idle(10000));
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

        // Text parameters are NVARCHAR: any text arrives as it was.
        // Doubles are FLOAT. Invalid UTF-8 becomes U+FFFD.
        q = query("SELECT @p0, CAST(SQL_VARIANT_PROPERTY(@p0, 'BaseType') AS VARCHAR(20)), "
                  "@p1, CAST(SQL_VARIANT_PROPERTY(@p1, 'BaseType') AS VARCHAR(20)), @p2",
                  {sql_value::text("M\xC3\xBCller \xF0\x9F\x98\x80"), sql_value::real8(1e300),
                   sql_value::text("a\xFF" "b\xC3")});
        q.on_done = keep;
        w.submit(std::move(q));
        CHECK(w.wait_idle(10000));
        CHECK(r.ok && r.get_string(0) == "M\xC3\xBCller \xF0\x9F\x98\x80");
        CHECK(r.get_string(1) == "nvarchar");
        CHECK(r.get_double(2) == 1e300 && r.get_string(3) == "float");
        CHECK(r.get_string(4) == "a\xEF\xBF\xBD" "b\xEF\xBF\xBD");

        // GUIDs in their usual text form
        q         = query("SELECT CAST('A1B2C3D4-E5F6-0718-293A-4B5C6D7E8F90' AS UNIQUEIDENTIFIER)");
        q.on_done = keep;
        w.submit(std::move(q));
        CHECK(w.wait_idle(10000));
        CHECK(r.ok && r.get_string(0) == "A1B2C3D4-E5F6-0718-293A-4B5C6D7E8F90");

        // Non-ASCII in the query text, with and without parameters
        q         = query("SELECT N'M\xC3\xBCller \xF0\x9F\x98\x80'");
        q.on_done = keep;
        w.submit(std::move(q));
        CHECK(w.wait_idle(10000));
        CHECK(r.ok && r.get_string(0) == "M\xC3\xBCller \xF0\x9F\x98\x80");
        q = query("SELECT CASE WHEN @p0 = N'M\xC3\xBCller' THEN 1 ELSE 0 END",
                  {sql_value::text("M\xC3\xBCller")});
        q.on_done = keep;
        w.submit(std::move(q));
        CHECK(w.wait_idle(10000));
        CHECK(r.ok && r.get_int(0) == 1);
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

    std::printf("Long text is cut, not in the middle of a UTF-8 character\n");
    {
        sql_settings small  = s;
        small.max_text_size = 2;
        sql_worker w{small, print_log};
        w.start();
        sql_result r;
        sql_request q = query(
            "SELECT CAST(N'a' + NCHAR(233) COLLATE Latin1_General_100_CI_AS_SC_UTF8 AS VARCHAR(10)), "
            "CAST('abc' AS VARCHAR(10)), N'x' + NCHAR(233)");
        q.on_done = [&r](sql_result && res) { r = std::move(res); };
        w.submit(std::move(q));
        CHECK(w.wait_idle(10000));
        CHECK(r.ok && r.get_string(0) == "a" && r.get_string(1) == "ab");
        CHECK(r.get_string(2) == "x");
    }

    std::printf("A login with a non-ASCII password\n");
    {
        // P, a-umlaut, ssw, o-umlaut, rd-, the euro sign, -1!; as UTF-8
        const std::string password = "P\xC3\xA4ssw\xC3\xB6rd-\xE2\x82\xAC-1!";
        sql_worker admin{s, print_log};
        admin.start();
        admin.submit(query("IF SUSER_ID('esphome_unicode') IS NOT NULL DROP LOGIN esphome_unicode; "
                           "CREATE LOGIN esphome_unicode WITH PASSWORD = N'" + password +
                           "', CHECK_POLICY = OFF"));
        CHECK(admin.wait_idle(10000) && admin.stats().failed == 0);
        {
            sql_settings u = s;
            u.username     = "esphome_unicode";
            u.password     = password;
            u.database     = "";
            sql_worker w{u, print_log};
            w.start();
            sql_result r;
            sql_request q = query("SELECT SUSER_SNAME()");
            q.on_done     = [&r](sql_result && res) { r = std::move(res); };
            w.submit(std::move(q));
            CHECK(w.wait_idle(15000));
            CHECK(r.ok && r.get_string(0) == "esphome_unicode");
        }
        // The worker's session may still be logging out: kill what's left
        // until none is, then drop the login
        admin.submit(query("DECLARE @k NVARCHAR(400), @n INT = 0; "
                           "WHILE @n < 50 AND EXISTS (SELECT 1 FROM sys.dm_exec_sessions "
                           "WHERE login_name = N'esphome_unicode') BEGIN "
                           "SET @k = N''; "
                           "SELECT @k += N'KILL ' + CAST(session_id AS NVARCHAR(10)) + N'; ' "
                           "FROM sys.dm_exec_sessions WHERE login_name = N'esphome_unicode'; "
                           "BEGIN TRY EXEC(@k) END TRY BEGIN CATCH END CATCH; "
                           "WAITFOR DELAY '00:00:00.100'; SET @n += 1 END; "
                           "DROP LOGIN esphome_unicode"));
        CHECK(admin.wait_idle(10000) && admin.stats().failed == 0);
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

    std::printf("Stopping doesn't wait out a blocking read\n");
    {
        // Not deleted: the detached thread still uses it
        auto * w = new sql_worker{s, print_log};
        w->start();
        // The detached thread completes it after the test: nothing of the
        // test's may be touched then
        w->submit(query("WAITFOR DELAY '00:00:03'"));
        std::this_thread::sleep_for(std::chrono::milliseconds{800}); // connected, waiting
        w->submit(query("SELECT 1"));
        const auto t0 = std::chrono::steady_clock::now();
        CHECK(not w->stop(200));
        CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds{1000});
        CHECK(w->queued() == 0);
        // Let the thread finish before the program ends
        std::this_thread::sleep_for(std::chrono::milliseconds{3500});
    }

    if (failures != 0) {
        std::printf("%d check(s) failed\n", failures);
        return EXIT_FAILURE;
    }
    std::printf("All checks passed\n");
    return EXIT_SUCCESS;
}
