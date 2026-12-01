/**
 * _________________________________________________
 * End-to-end tdslite test for ESP-IDF, using the BSD
 * sockets backend over lwIP. Runs in Espressif's QEMU
 * with an emulated Ethernet MAC (see ../run.sh), against
 * a real SQL Server.
 *
 * @file   main.cpp
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 *
 * Prints "@@PASS" or "@@FAIL <reason>" when done.
 */

#include <tdslite-net/socket/tdsl_netimpl_socket.hpp>

#include <esp_event.h>
#include <esp_netif.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nvs_flash.h>
#include <protocol_examples_common.h>

#include <cstdio>
#include <cstring>

// --------------------------------------------------------------------------------

#define LOG(...)                                                                                   \
    do {                                                                                           \
        std::printf(__VA_ARGS__);                                                                  \
        std::printf("\n");                                                                         \
        std::fflush(stdout);                                                                       \
    } while (0)

static int failures = 0;

#define CHECK(COND)                                                                                \
    do {                                                                                           \
        if (!(COND)) {                                                                             \
            LOG("  CHECK FAILED (line %d): %s", __LINE__, #COND);                                  \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

// --------------------------------------------------------------------------------

// Smaller than the default packet size (4096), so packets are
// received in several chunks
static tdsl::uint8_t net_buf [2048] = {};
static tdsl::socket_driver driver{net_buf};
using driver_t = tdsl::socket_driver;

static void info_callback(void *, const tdsl::tds_info_token & token) noexcept {
    char msg [96];
    size_t n = 0;
    for (const auto ch : token.msgtext) {
        if (n == sizeof(msg) - 1) {
            break;
        }
        msg [n++] = static_cast<char>(ch);
    }
    msg [n] = '\0';
    LOG("  server %s: %s", token.is_info() ? "info" : "error", msg);
}

// --------------------------------------------------------------------------------

struct rows_state {
    tdsl::uint32_t count = 0;
    tdsl::int32_t a_sum  = 0;
    tdsl::int32_t b_sum  = 0;
    bool text_ok         = true;
};

static void collect_rows(void * u, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
    auto & s = *static_cast<rows_state *>(u);
    s.count++;
    s.a_sum += row [0].as<tdsl::int32_t>();
    if (row.size() > 1) {
        s.b_sum += row [1].as<tdsl::int32_t>();
    }
    if (row.size() > 2) {
        // VARCHAR column: 'row<a>'
        const auto t = row [2].as<tdsl::char_view>();
        char expect [16];
        std::snprintf(expect, sizeof(expect), "row%ld",
                      static_cast<long>(row [0].as<tdsl::int32_t>()));
        s.text_ok = s.text_ok && t.size() == std::strlen(expect) &&
                    std::memcmp(t.data(), expect, t.size()) == 0;
    }
}

static driver_t::connection_parameters make_params() {
    driver_t::connection_parameters p;
    p.server_name         = CONFIG_TDSLITE_SIM_SERVER;
    p.port                = 1433;
    p.user_name           = "sa";
    p.password            = CONFIG_TDSLITE_SIM_PASSWORD;
    p.client_name         = "tdslite-sim-idf";
    p.app_name            = "tdslite-sim-idf";
    p.db_name             = "master";
    p.conn_retry_count    = 3;
    p.conn_retry_delay_ms = 1000;
    return p;
}

// --------------------------------------------------------------------------------

static void test_connect() {
    LOG("[test] connect + login");
    CHECK(driver_t::e_driver_error_code::success == driver.connect(make_params()));
}

static void test_create_insert_select() {
    LOG("[test] create / insert / select");
    auto r = driver.execute_query("CREATE TABLE #t(a INT NOT NULL, b INT NULL, c VARCHAR(16) NOT NULL);");
    CHECK(static_cast<bool>(r));

    r = driver.execute_query("INSERT INTO #t VALUES (1, 10, 'row1'), (2, 20, 'row2'), (3, NULL, 'row3');");
    CHECK(static_cast<bool>(r));
    CHECK(r.affected_rows == 3);

    rows_state s;
    r = driver.execute_query("SELECT a, b, c FROM #t ORDER BY a;", collect_rows, &s);
    CHECK(static_cast<bool>(r));
    CHECK(r.affected_rows == 3);
    CHECK(s.count == 3);
    CHECK(s.a_sum == 6);
    CHECK(s.b_sum == 30); // NULL reads as 0
    CHECK(s.text_ok);
}

static void test_rpc_with_parameters() {
    LOG("[test] rpc with parameters");
    tdsl::sql_parameter_int p0{2};
    tdsl::sql_parameter_varchar p1{"row2"};
    tdsl::sql_parameter_binding params [] = {p0, p1};
    rows_state s;
    const auto r =
        driver.execute_rpc(tdsl::string_view{"SELECT a, b, c FROM #t WHERE a = @p0 AND c = @p1"},
                           params, tdsl::rpc_mode::executesql, collect_rows, &s);
    CHECK(static_cast<bool>(r));
    CHECK(s.count == 1);
    CHECK(s.a_sum == 2);
    CHECK(s.b_sum == 20);
    CHECK(s.text_ok);
}

static void test_multi_packet_result() {
    // Much larger than the packet size and the network buffer
    LOG("[test] multi-packet result set");
    rows_state s;
    const auto r = driver.execute_query(
        "SELECT TOP 5000 CAST(ROW_NUMBER() OVER (ORDER BY (SELECT NULL)) AS INT), 7 "
        "FROM sys.all_objects a CROSS JOIN sys.all_objects b;",
        collect_rows, &s);
    CHECK(static_cast<bool>(r));
    CHECK(s.count == 5000);
    CHECK(s.a_sum == 12502500L); // 1 + 2 + ... + 5000
    CHECK(s.b_sum == 35000);
}

static void test_server_error_keeps_connection() {
    LOG("[test] server error, then connection still usable");
    auto r = driver.execute_query("SELECT * FROM #does_not_exist;");
    CHECK(!static_cast<bool>(r));
    CHECK(!r.network_error);

    rows_state s;
    r = driver.execute_query("SELECT CAST(42 AS INT);", collect_rows, &s);
    CHECK(static_cast<bool>(r));
    CHECK(s.count == 1);
    CHECK(s.a_sum == 42);
}

static void test_wrong_password() {
    LOG("[test] wrong password");
    auto p     = make_params();
    p.password = "wrong-password";
    CHECK(driver_t::e_driver_error_code::login_failed == driver.connect(p));
}

static void test_unknown_host() {
    LOG("[test] unknown host");
    auto p             = make_params();
    p.server_name      = "tdslite.invalid";
    p.conn_retry_count = 1;
    CHECK(driver_t::e_driver_error_code::connection_failed == driver.connect(p));
}

static void test_reconnect() {
    LOG("[test] reconnect after failures");
    CHECK(driver_t::e_driver_error_code::success == driver.connect(make_params()));
    rows_state s;
    const auto r = driver.execute_query("SELECT CAST(7 AS INT);", collect_rows, &s);
    CHECK(static_cast<bool>(r));
    CHECK(s.a_sum == 7);
}

// --------------------------------------------------------------------------------

extern "C" void app_main(void) {
    LOG("[setup] network");
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(example_connect());

    driver.set_info_callback(&info_callback, nullptr);
    const auto heap_before = esp_get_free_heap_size();

    test_connect();
    if (failures == 0) {
        test_create_insert_select();
        test_rpc_with_parameters();
        test_multi_packet_result();
        test_server_error_keeps_connection();
    }
    test_wrong_password();
    test_unknown_host();
    test_reconnect();

    LOG("[stats] free heap: %lu bytes (%ld bytes used since start), main task stack high "
        "water mark: %lu bytes",
        static_cast<unsigned long>(esp_get_free_heap_size()),
        static_cast<long>(heap_before) - static_cast<long>(esp_get_free_heap_size()),
        static_cast<unsigned long>(uxTaskGetStackHighWaterMark(nullptr)));

    if (failures == 0) {
        LOG("@@PASS");
    }
    else {
        LOG("@@FAIL %d check(s) failed", failures);
    }
}
