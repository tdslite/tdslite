/**
 * ____________________________________________________
 * Tests the SQL of the projects in examples/projects/
 * against a real SQL Server:
 *
 *  - runs each project's setup.sql (split at GO)
 *  - makes the calls its sketch makes, with the same
 *    parameter types, logged in as the project's own
 *    least-privilege login
 *  - runs the report queries of queries.sql that the
 *    guides show, and checks their results
 *
 * Usage: projects_sql_test <repository root> [sa password]
 * .github/workflows/docs.yml runs it in CI. It creates
 * the database tdsl_projects and four logins, and drops
 * them at the end.
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#include <tdslite-net/socket/tdsl_netimpl_socket.hpp>

#include <cstring>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

static const char * device_password = "Device-Passw0rd-123!";
static std::string root;
static std::string sa_password = "Tutorial-Passw0rd";
static int failures            = 0;

static void check(bool ok, const std::string & what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what.c_str());
    if (not ok) {
        failures++;
    }
}

static void print_error(void *, const tdsl::tds_info_token & token) noexcept {
    if (not token.is_error()) {
        return;
    }
    std::printf("  server error %u: ", static_cast<unsigned>(token.number));
    for (const char16_t c : token.msgtext) {
        std::putchar(static_cast<char>(c));
    }
    std::putchar('\n');
}

static tdsl::string_view sv(const std::string & s) {
    return tdsl::string_view{s.data(), static_cast<tdsl::uint32_t>(s.size())};
}

static std::string read_file(const std::string & path) {
    std::ifstream f{path, std::ios::binary};
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static void replace_all(std::string & s, const std::string & from, const std::string & to) {
    for (size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) {
        s.replace(at, from.size(), to);
    }
}

// The batches of a script, split at lines that read GO
static std::vector<std::string> batches(const std::string & script) {
    std::vector<std::string> out{std::string{}};
    std::istringstream in{script};
    std::string line;
    while (std::getline(in, line)) {
        std::string t = line;
        t.erase(0, t.find_first_not_of(" \t\r"));
        t.erase(t.find_last_not_of(" \t\r") + 1);
        if (t == "GO" || t == "go") {
            out.emplace_back();
        } else {
            out.back() += line + "\n";
        }
    }
    return out;
}

// The text between "-- --8<-- [start:name]" and "-- --8<-- [end:name]"
static std::string snippet(const std::string & file, const std::string & name) {
    const std::string text  = read_file(file);
    const std::string start = "-- --8<-- [start:" + name + "]\n";
    const std::string end   = "-- --8<-- [end:" + name + "]";
    const size_t a          = text.find(start);
    const size_t b          = text.find(end);
    if (a == std::string::npos || b == std::string::npos) {
        std::printf("no snippet %s in %s\n", name.c_str(), file.c_str());
        failures++;
        return "SELECT 1 WHERE 1 = 0";
    }
    return text.substr(a + start.size(), b - a - start.size());
}

static tdsl::uint8_t admin_buf [16384] = {};
static tdsl::socket_driver admin{admin_buf};

static bool run(tdsl::socket_driver & d, const std::string & sql) {
    return static_cast<bool>(d.execute_query(sv(sql)));
}

// Runs a query whose first column is an int, and returns the values
static std::vector<tdsl::int32_t> ints(const std::string & sql) {
    std::vector<tdsl::int32_t> out;
    const auto r = admin.execute_query(
        sv(sql),
        [](void * u, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
            static_cast<std::vector<tdsl::int32_t> *>(u)->push_back(
                row [0].is_null() ? -999999 : row [0].as<tdsl::int32_t>());
        },
        &out);
    if (not r) {
        std::printf("  query failed: %s\n", sql.c_str());
        failures++;
    }
    return out;
}

// Runs a queries.sql snippet into a temp table, then `select` on it
static std::vector<tdsl::int32_t> report(const std::string & project, const std::string & name,
                                         const std::string & columns, const std::string & select) {
    std::string body = snippet(root + "/examples/projects/" + project + "/queries.sql", name);
    replace_all(body, "'", "''");
    run(admin, "IF OBJECT_ID('tempdb..#r') IS NOT NULL DROP TABLE #r");
    const std::string sql =
        "CREATE TABLE #r (" + columns + "); INSERT INTO #r EXEC (N'" + body + "')";
    if (not run(admin, sql)) {
        std::printf("  snippet %s/%s failed\n", project.c_str(), name.c_str());
        failures++;
    }
    return ints(select);
}

static void setup_project(const std::string & project) {
    std::string script = read_file(root + "/examples/projects/" + project + "/setup.sql");
    check(not script.empty(), project + ": setup.sql found");
    replace_all(script, "<a long random password>", device_password);
    int n = 0, ok = 0;
    for (const auto & batch : batches(script)) {
        if (batch.find_first_not_of(" \t\r\n") == std::string::npos) {
            continue;
        }
        n++;
        ok += run(admin, batch) ? 1 : 0;
    }
    check(n > 0 && ok == n, project + ": setup.sql runs (" + std::to_string(ok) + "/" +
                                std::to_string(n) + " batches)");
}

// Logs in as a project's device login, as the sketch does
static bool device_connect(tdsl::socket_driver & d, const char * login) {
    tdsl::socket_driver::connection_parameters p;
    p.server_name = "127.0.0.1";
    p.user_name   = tdsl::string_view{login, static_cast<tdsl::uint32_t>(std::strlen(login))};
    p.password    = tdsl::string_view{device_password,
                                   static_cast<tdsl::uint32_t>(std::strlen(device_password))};
    p.db_name     = "tdsl_projects";
    d.set_info_callback(print_error);
    return d.connect(p) == tdsl::socket_driver::e_driver_error_code::success;
}

static tdsl::uint8_t device_buf [4096] = {};

// ----------------------------------------------------------------------------

static void test_mqtt_bridge() {
    setup_project("mqtt_sql_bridge");
    tdsl::socket_driver d{device_buf};
    check(device_connect(d, "mqtt_bridge"), "mqtt_sql_bridge: device login");
    const char * messages [][2] = {
        {"tele/livingroom/SENSOR",
         R"({"Time":"2026-12-02T10:00:00","AM2301":{"Temperature":21.5,"Humidity":40.2}})"},
        {"tele/kitchen/SENSOR",
         R"({"Time":"2026-12-02T10:00:05","AM2301":{"Temperature":23.0,"Humidity":45.0}})"},
        {"tele/kitchen/STATE", R"({"Uptime":"0T01:00:00"})"},
    };
    for (const auto & m : messages) {
        // As the sketch: views of a buffer and its length
        tdsl::sql_parameter_varchar topic{
            tdsl::string_view{m [0], static_cast<tdsl::uint32_t>(std::strlen(m [0]))}};
        tdsl::sql_parameter_varchar payload{
            tdsl::string_view{m [1], static_cast<tdsl::uint32_t>(std::strlen(m [1]))}};
        tdsl::sql_parameter_binding params []{topic, payload};
        check(static_cast<bool>(d.execute_rpc(
                  tdsl::string_view{"EXEC dbo.store_message @topic = @p0, @payload = @p1"},
                  params)),
              std::string{"mqtt_sql_bridge: store "} + m [0]);
    }
    tdsl::sql_parameter_varchar t{"x"}, p{"y"};
    tdsl::sql_parameter_binding params []{t, p};
    check(not d.execute_rpc(tdsl::string_view{"SELECT * FROM dbo.mqtt_messages"}, params),
          "mqtt_sql_bridge: the device login can't read the table");

    check(report("mqtt_sql_bridge", "latest",
                 "topic VARCHAR(128), payload VARCHAR(512), received_at DATETIME2",
                 "SELECT COUNT(*) FROM #r") == std::vector<tdsl::int32_t>{3},
          "mqtt_sql_bridge: latest message per topic");
    check(report("mqtt_sql_bridge", "json",
                 "device VARCHAR(128), temperature REAL, humidity REAL, received_at DATETIME2",
                 "SELECT CAST(ROUND(SUM(temperature) * 10, 0) AS INT) FROM #r UNION ALL "
                 "SELECT COUNT(*) FROM #r WHERE device IN ('livingroom', 'kitchen')") ==
              (std::vector<tdsl::int32_t>{445, 2}),
          "mqtt_sql_bridge: JSON values, device from the topic");
    check(report("mqtt_sql_bridge", "hourly",
                 "device VARCHAR(128), hour DATETIME, temperature REAL",
                 "SELECT COUNT(*) FROM #r") == std::vector<tdsl::int32_t>{2},
          "mqtt_sql_bridge: hourly averages");
    check(run(admin, snippet(root + "/examples/projects/mqtt_sql_bridge/queries.sql", "cleanup")),
          "mqtt_sql_bridge: cleanup");
}

// ----------------------------------------------------------------------------

static bool add_weather(tdsl::socket_driver & d, float temperature, float humidity,
                        float pressure) {
    tdsl::sql_parameter_varchar station{"garden"};
    tdsl::sql_parameter_float4 t{temperature}, h{humidity}, p{pressure};
    tdsl::sql_parameter_binding values []{station, t, h, p};
    return static_cast<bool>(d.execute_rpc(
        tdsl::string_view{"EXEC dbo.add_weather @station = @p0, @temperature = @p1, "
                          "@humidity = @p2, @pressure_hpa = @p3"},
        values));
}

static void test_weather_station() {
    setup_project("weather_station");
    tdsl::socket_driver d{device_buf};
    check(device_connect(d, "weather"), "weather_station: device login");
    check(add_weather(d, 12.5f, 80.0f, 1013.2f), "weather_station: store a reading");
    check(add_weather(d, 14.0f, 75.5f, 1009.8f), "weather_station: store another");
    check(not add_weather(d, 0.0f, 0.0f, 0.0f), "weather_station: out-of-range reading fails");

    check(report("weather_station", "latest",
                 "station VARCHAR(32), temperature REAL, humidity REAL, pressure_hpa REAL, "
                 "recorded_at DATETIME2, minutes_ago INT",
                 "SELECT COUNT(*) FROM #r UNION ALL "
                 "SELECT CAST(temperature * 10 AS INT) FROM #r") ==
              (std::vector<tdsl::int32_t>{1, 140}),
          "weather_station: latest reading");
    check(report("weather_station", "daily",
                 "station VARCHAR(32), day DATE, min_temperature REAL, max_temperature REAL, "
                 "avg_temperature REAL, avg_humidity REAL",
                 "SELECT CAST(min_temperature * 10 AS INT) FROM #r UNION ALL "
                 "SELECT CAST(max_temperature * 10 AS INT) FROM #r") ==
              (std::vector<tdsl::int32_t>{125, 140}),
          "weather_station: daily min and max");
    check(report("weather_station", "pressure_trend", "station VARCHAR(32), change_hpa REAL",
                 "SELECT CAST(ROUND(change_hpa * 10, 0) AS INT) FROM #r") ==
              std::vector<tdsl::int32_t>{-34},
          "weather_station: pressure trend");
    check(report("weather_station", "missing", "station VARCHAR(32), last_reading DATETIME2",
                 "SELECT COUNT(*) FROM #r") == std::vector<tdsl::int32_t>{0},
          "weather_station: no missing stations");
}

// ----------------------------------------------------------------------------

struct scan_result {
    bool answered     = false;
    bool accepted     = false;
    bool holder_null  = true;
    std::string holder;
};

static scan_result scan(tdsl::socket_driver & d, const char * uid) {
    scan_result r;
    tdsl::sql_parameter_varchar card{
        tdsl::string_view{uid, static_cast<tdsl::uint32_t>(std::strlen(uid))}};
    tdsl::sql_parameter_varchar where{"front-door"};
    tdsl::sql_parameter_binding params []{card, where};
    const auto result = d.execute_rpc(
        tdsl::string_view{"EXEC dbo.scan_card @uid = @p0, @reader = @p1"}, params,
        tdsl::rpc_mode::executesql,
        [](void * u, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
            scan_result & r = *static_cast<scan_result *>(u);
            r.answered      = true;
            r.accepted      = row [0].as<bool>();
            r.holder_null   = row [1].is_null();
            for (const char16_t c : row [1].as<tdsl::u16le_view>()) {
                r.holder += static_cast<char>(c);
            }
        },
        &r);
    if (not result) {
        r.answered = false;
    }
    return r;
}

static void test_rfid_attendance() {
    setup_project("rfid_attendance");
    run(admin, "INSERT INTO dbo.cards (uid, holder) VALUES ('AABBCCDD', N'Grace Hopper')");
    tdsl::socket_driver d{device_buf};
    check(device_connect(d, "door_reader"), "rfid_attendance: device login");

    scan_result r = scan(d, "AABBCCDD");
    check(r.answered && r.accepted && r.holder == "Grace Hopper", "rfid_attendance: known card");
    r = scan(d, "DEADBEEF");
    check(r.answered && not r.accepted && r.holder_null, "rfid_attendance: unknown card");

    // queries.sql adds 04A23B1C (Ada Lovelace), then blocks it
    std::string cards = snippet(root + "/examples/projects/rfid_attendance/queries.sql", "cards");
    check(run(admin, cards), "rfid_attendance: card management queries");
    r = scan(d, "04A23B1C");
    check(r.answered && not r.accepted && r.holder == "Ada Lovelace",
          "rfid_attendance: blocked card");

    check(report("rfid_attendance", "attendance",
                 "holder NVARCHAR(64), day DATE, first_scan DATETIME2, last_scan DATETIME2, "
                 "hours DECIMAL(18, 6)",
                 "SELECT COUNT(*) FROM #r") == std::vector<tdsl::int32_t>{1},
          "rfid_attendance: attendance report");
    check(report("rfid_attendance", "today", "holder NVARCHAR(64)",
                 "SELECT COUNT(*) FROM #r WHERE holder = N'Grace Hopper'") ==
              std::vector<tdsl::int32_t>{1},
          "rfid_attendance: who is in today");
    check(ints("SELECT COUNT(*) FROM dbo.scans") == std::vector<tdsl::int32_t>{3},
          "rfid_attendance: every scan logged");
}

// ----------------------------------------------------------------------------

static bool add_energy(tdsl::socket_driver & d, tdsl::int32_t energy_wh, float power) {
    tdsl::sql_parameter_varchar meter{"main"};
    tdsl::sql_parameter_float4 voltage{230.1f}, current{power / 230.1f}, power_w{power},
        frequency{50.0f}, pf{0.95f};
    tdsl::sql_parameter_int energy{energy_wh};
    tdsl::sql_parameter_binding params []{meter, voltage, current, power_w, energy, frequency, pf};
    return static_cast<bool>(
        d.execute_rpc(tdsl::string_view{"EXEC dbo.add_energy @meter = @p0, @voltage = @p1, "
                                        "@current_a = @p2, @power_w = @p3, @energy_wh = @p4, "
                                        "@frequency = @p5, @power_factor = @p6"},
                      params));
}

static void test_energy_monitor() {
    setup_project("energy_monitor");
    tdsl::socket_driver d{device_buf};
    check(device_connect(d, "energy"), "energy_monitor: device login");
    // +250 Wh, a counter reset (-50, counts as 0), +100 Wh: 350 Wh
    bool ok = true;
    for (tdsl::int32_t wh : {1000, 1250, 1200, 1300}) {
        ok = add_energy(d, wh, 500.0f) && ok;
    }
    check(ok, "energy_monitor: store readings");

    check(report("energy_monitor", "daily", "meter VARCHAR(32), day DATE, kwh DECIMAL(18, 6)",
                 "SELECT CAST(SUM(kwh) * 1000 AS INT) FROM #r") == std::vector<tdsl::int32_t>{350},
          "energy_monitor: daily consumption");
    check(report("energy_monitor", "monthly",
                 "meter VARCHAR(32), month DATE, kwh DECIMAL(18, 6), cost DECIMAL(18, 6)",
                 "SELECT CAST(SUM(kwh) * 1000 AS INT) FROM #r UNION ALL "
                 "SELECT CAST(SUM(cost) * 1000 AS INT) FROM #r") ==
              (std::vector<tdsl::int32_t>{350, 105}),
          "energy_monitor: monthly consumption and cost");
    check(report("energy_monitor", "profile",
                 "meter VARCHAR(32), hour_utc INT, avg_power_w REAL, peak_power_w REAL",
                 "SELECT CAST(MAX(avg_power_w) AS INT) FROM #r") == std::vector<tdsl::int32_t>{500},
          "energy_monitor: hourly profile");
    check(report("energy_monitor", "standby", "meter VARCHAR(32), night DATE, standby_w REAL",
                 "SELECT COUNT(*) FROM #r WHERE standby_w < 0") == std::vector<tdsl::int32_t>{0},
          "energy_monitor: standby load");
}

// ----------------------------------------------------------------------------

static void drop_everything() {
    run(admin, "USE master");
    run(admin, "IF DB_ID('tdsl_projects') IS NOT NULL BEGIN "
               "ALTER DATABASE tdsl_projects SET SINGLE_USER WITH ROLLBACK IMMEDIATE; "
               "DROP DATABASE tdsl_projects; END");
    for (const char * login : {"mqtt_bridge", "weather", "door_reader", "energy"}) {
        run(admin, std::string{"IF SUSER_ID('"} + login + "') IS NOT NULL DROP LOGIN " + login);
    }
}

int main(int argc, char ** argv) {
    if (argc < 2) {
        std::puts("usage: projects_sql_test <repository root> [sa password]");
        return 2;
    }
    root = argv [1];
    if (argc > 2) {
        sa_password = argv [2];
    }

    admin.set_info_callback(print_error);
    tdsl::socket_driver::connection_parameters p;
    p.server_name = "127.0.0.1";
    p.user_name   = "sa";
    p.password    = sv(sa_password);
    if (not(admin.connect(p) == tdsl::socket_driver::e_driver_error_code::success)) {
        std::puts("could not connect as sa");
        return 1;
    }
    drop_everything();
    run(admin, "CREATE DATABASE tdsl_projects");
    run(admin, "USE tdsl_projects");

    test_mqtt_bridge();
    test_weather_station();
    test_rfid_attendance();
    test_energy_monitor();

    drop_everything();
    std::printf("%s: %d failure(s)\n", failures == 0 ? "all ok" : "FAILED", failures);
    return failures == 0 ? 0 : 1;
}
