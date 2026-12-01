/**
 * _________________________________________________
 * End-to-end tdslite test for ESP-IDF. Runs in
 * Espressif's QEMU with an emulated Ethernet MAC (see
 * ../run.sh), against a real SQL Server:
 *
 *  - plaintext, with the BSD sockets backend over lwIP
 *  - TLS (TDS 8.0 strict mode), with the esp-tls backend,
 *    when the test CA is embedded (see CMakeLists.txt).
 *    Needs SQL Server 2025 with a certificate from that
 *    CA.
 *
 * @file   main.cpp
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 *
 * Prints "@@PASS" or "@@FAIL <reason>" when done.
 */

#include <tdslite-net/socket/tdsl_netimpl_socket.hpp>
#if defined(TDSLITE_SIM_TLS)
#include <tdslite-net/esp-idf/tdsl_netimpl_esp_tls.hpp>
#endif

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

template <typename Driver>
static typename Driver::connection_parameters make_params() {
    typename Driver::connection_parameters p;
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
// Tests that run over both plaintext and TLS

template <typename Driver>
static void test_create_insert_select(Driver & d) {
    LOG("[test] create / insert / select");
    auto r = d.execute_query("CREATE TABLE #t(a INT NOT NULL, b INT NULL, c VARCHAR(16) NOT NULL);");
    CHECK(static_cast<bool>(r));

    r = d.execute_query("INSERT INTO #t VALUES (1, 10, 'row1'), (2, 20, 'row2'), (3, NULL, 'row3');");
    CHECK(static_cast<bool>(r));
    CHECK(r.affected_rows == 3);

    rows_state s;
    r = d.execute_query("SELECT a, b, c FROM #t ORDER BY a;", collect_rows, &s);
    CHECK(static_cast<bool>(r));
    CHECK(r.affected_rows == 3);
    CHECK(s.count == 3);
    CHECK(s.a_sum == 6);
    CHECK(s.b_sum == 30); // NULL reads as 0
    CHECK(s.text_ok);
}

template <typename Driver>
static void test_rpc_with_parameters(Driver & d) {
    LOG("[test] rpc with parameters");
    tdsl::sql_parameter_int p0{2};
    tdsl::sql_parameter_varchar p1{"row2"};
    tdsl::sql_parameter_binding params [] = {p0, p1};
    rows_state s;
    const auto r =
        d.execute_rpc(tdsl::string_view{"SELECT a, b, c FROM #t WHERE a = @p0 AND c = @p1"},
                      params, tdsl::rpc_mode::executesql, collect_rows, &s);
    CHECK(static_cast<bool>(r));
    CHECK(s.count == 1);
    CHECK(s.a_sum == 2);
    CHECK(s.b_sum == 20);
    CHECK(s.text_ok);
}

template <typename Driver>
static void test_multi_packet_result(Driver & d) {
    // Much larger than the packet size and the network buffer
    LOG("[test] multi-packet result set");
    rows_state s;
    const auto r = d.execute_query(
        "SELECT TOP 5000 CAST(ROW_NUMBER() OVER (ORDER BY (SELECT NULL)) AS INT), 7 "
        "FROM sys.all_objects a CROSS JOIN sys.all_objects b;",
        collect_rows, &s);
    CHECK(static_cast<bool>(r));
    CHECK(s.count == 5000);
    CHECK(s.a_sum == 12502500L); // 1 + 2 + ... + 5000
    CHECK(s.b_sum == 35000);
    CHECK(r.affected_rows == 5000);
}

template <typename Driver>
static void test_server_error_keeps_connection(Driver & d) {
    LOG("[test] server error, then connection still usable");
    auto r = d.execute_query("SELECT * FROM #does_not_exist;");
    CHECK(!static_cast<bool>(r));
    CHECK(!r.network_error);

    rows_state s;
    r = d.execute_query("SELECT CAST(42 AS INT);", collect_rows, &s);
    CHECK(static_cast<bool>(r));
    CHECK(s.count == 1);
    CHECK(s.a_sum == 42);
}

template <typename Driver>
static void run_query_tests(Driver & d) {
    test_create_insert_select(d);
    test_rpc_with_parameters(d);
    test_multi_packet_result(d);
    test_server_error_keeps_connection(d);
}

// --------------------------------------------------------------------------------
// Plaintext (BSD sockets)

static void run_plaintext_tests() {
    using driver_t = tdsl::socket_driver;
    LOG("[suite] plaintext (BSD sockets)");
    driver.set_info_callback(&info_callback, nullptr);

    LOG("[test] connect + login");
    const bool connected =
        driver_t::e_driver_error_code::success == driver.connect(make_params<driver_t>());
    CHECK(connected);
    if (connected) {
        run_query_tests(driver);
    }

    LOG("[test] wrong password");
    auto p     = make_params<driver_t>();
    p.password = "wrong-password";
    CHECK(driver_t::e_driver_error_code::login_failed == driver.connect(p));

    LOG("[test] unknown host");
    p                  = make_params<driver_t>();
    p.server_name      = "tdslite.invalid";
    p.conn_retry_count = 1;
    CHECK(driver_t::e_driver_error_code::connection_failed == driver.connect(p));

    LOG("[test] reconnect after failures");
    CHECK(driver_t::e_driver_error_code::success == driver.connect(make_params<driver_t>()));
    rows_state s;
    const auto r = driver.execute_query("SELECT CAST(7 AS INT);", collect_rows, &s);
    CHECK(static_cast<bool>(r));
    CHECK(s.a_sum == 7);
    driver.network().do_disconnect();
}

// --------------------------------------------------------------------------------
// TLS (esp-tls, TDS 8.0 strict mode)

#if defined(TDSLITE_SIM_TLS)

extern const char test_ca_pem [] asm("_binary_ca_pem_start");
extern const char other_ca_pem [] asm("_binary_other_ca_pem_start");

static tdsl::uint8_t tls_net_buf [2048] = {};
static tdsl::esp_tls_driver tls_driver{tls_net_buf};

static tdsl::net::tdsl_esp_tls_options tls_options() {
    tdsl::net::tdsl_esp_tls_options o;
    o.ca_pem    = test_ca_pem;
    o.host_name = CONFIG_TDSLITE_SIM_TLS_HOST_NAME;
    return o;
}

// Connect with the network implementation directly, for its error code
static int tls_connect_error(const tdsl::net::tdsl_esp_tls_options & o) {
    static tdsl::uint8_t buf [64] = {};
    tdsl::net::tdsl_netimpl_esp_tls net{buf};
    net.set_tls_options(o);
    net.set_connection_timeout_params(1, 0); // one attempt
    const auto r = net.do_connect(tdsl::string_view{CONFIG_TDSLITE_SIM_SERVER}, 1433);
    return r ? 0 : r.error();
}

static void run_tls_tests() {
    using driver_t = tdsl::esp_tls_driver;
    using err_t    = tdsl::net::tdsl_netimpl_esp_tls::e_socket_error;
    LOG("[suite] TLS (esp-tls, TDS 8.0 strict mode)");
    tls_driver.set_info_callback(&info_callback, nullptr);

    const auto heap_before = esp_get_free_heap_size();
    const auto min_before  = esp_get_minimum_free_heap_size();

    LOG("[test] connect + login over TLS (host name override)");
    tls_driver.network().set_tls_options(tls_options());
    const bool connected =
        driver_t::e_driver_error_code::success == tls_driver.connect(make_params<driver_t>());
    CHECK(connected);
    CHECK(tls_driver.network().is_strict_encryption());
    LOG("[stats] TLS connection: %ld bytes of heap in use, minimum free heap %lu bytes "
        "(%ld bytes lower than before)",
        static_cast<long>(heap_before) - static_cast<long>(esp_get_free_heap_size()),
        static_cast<unsigned long>(esp_get_minimum_free_heap_size()),
        static_cast<long>(min_before) - static_cast<long>(esp_get_minimum_free_heap_size()));

    if (connected) {
        rows_state s;
        const auto r = tls_driver.execute_query(
            "SELECT CAST(CASE WHEN encrypt_option = 'TRUE' THEN 1 ELSE 0 END AS INT) "
            "FROM sys.dm_exec_connections WHERE session_id = @@SPID;",
            collect_rows, &s);
        LOG("[test] the server sees the connection as encrypted");
        CHECK(static_cast<bool>(r));
        CHECK(s.count == 1 && s.a_sum == 1);
        run_query_tests(tls_driver);

        // A transaction that starts and ends in one batch works. (One left
        // open across requests doesn't: see the README's TLS section.)
        LOG("[test] transaction within one batch");
        rows_state t;
        const auto tr = tls_driver.execute_query(
            "CREATE TABLE #tx (a INT); "
            "BEGIN TRAN; INSERT INTO #tx VALUES (5); COMMIT; "
            "BEGIN TRAN; INSERT INTO #tx VALUES (6); ROLLBACK; "
            "SELECT SUM(a) + 100 * @@TRANCOUNT FROM #tx;",
            collect_rows, &t);
        CHECK(static_cast<bool>(tr));
        CHECK(t.count == 1 && t.a_sum == 5);

        // A TDS packet larger than a TLS record is refused before anything
        // is sent, and the connection stays usable
        LOG("[test] TDS packet larger than a TLS record is refused");
        static tdsl::uint8_t big [8 + tdsl::net::k_max_tls_record_payload] = {};
        CHECK(static_cast<tdsl::int32_t>(
                  tdsl::net::tdsl_netimpl_esp_tls::e_socket_error::packet_too_large) ==
              tls_driver.network().do_send(
                  tdsl::byte_view{big, 8},
                  tdsl::byte_view{big + 8,
                                  static_cast<tdsl::uint32_t>(sizeof(big) - 8)}));
        rows_state u;
        CHECK(static_cast<bool>(tls_driver.execute_query("SELECT 3;", collect_rows, &u)));
        CHECK(u.count == 1 && u.a_sum == 3);
    }

    LOG("[test] reconnect over TLS");
    CHECK(driver_t::e_driver_error_code::success == tls_driver.connect(make_params<driver_t>()));
    tls_driver.network().do_disconnect();

    // The driver still considers the session logged in: a query must fail
    // with a network error, not crash
    LOG("[test] query after the connection is closed");
    {
        const auto r = tls_driver.execute_query("SELECT 1;");
        CHECK(!static_cast<bool>(r));
        CHECK(r.network_error);
    }

#if defined(CONFIG_TDSLITE_SIM_TLS_IP_IN_CERT)
    LOG("[test] connect by IP address, certificate checked against the address");
    auto by_ip      = tls_options();
    by_ip.host_name = nullptr;
    CHECK(tls_connect_error(by_ip) == 0);
#endif

    LOG("[test] wrong host name is rejected");
    auto wrong_name      = tls_options();
    wrong_name.host_name = "not-in-the-certificate.example";
    CHECK(tls_connect_error(wrong_name) == static_cast<int>(err_t::tls_verify_failed));

    LOG("[test] certificate from an untrusted CA is rejected");
    auto other_ca   = tls_options();
    other_ca.ca_pem = other_ca_pem;
    CHECK(tls_connect_error(other_ca) == static_cast<int>(err_t::tls_verify_failed));

    LOG("[test] no CA is a setup error");
    auto no_ca   = tls_options();
    no_ca.ca_pem = nullptr;
    CHECK(tls_connect_error(no_ca) == static_cast<int>(err_t::tls_setup_failed));

    LOG("[test] without ALPN");
    auto no_alpn = tls_options();
    no_alpn.alpn = false;
    CHECK(tls_connect_error(no_alpn) == 0);

    LOG("[stats] after the TLS tests: free heap %lu bytes (%ld bytes less than before)",
        static_cast<unsigned long>(esp_get_free_heap_size()),
        static_cast<long>(heap_before) - static_cast<long>(esp_get_free_heap_size()));
}

#endif

// --------------------------------------------------------------------------------

extern "C" void app_main(void) {
    LOG("[setup] network");
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(example_connect());

    const auto heap_before = esp_get_free_heap_size();

    run_plaintext_tests();
    LOG("[stats] after the plaintext tests: main task stack high water mark: %lu bytes",
        static_cast<unsigned long>(uxTaskGetStackHighWaterMark(nullptr)));
#if defined(TDSLITE_SIM_TLS)
    run_tls_tests();
#else
    LOG("[suite] TLS skipped (built without the test CA)");
#endif

    LOG("[stats] free heap: %lu bytes (%ld bytes used since start), minimum free heap: %lu "
        "bytes, main task stack high water mark: %lu bytes",
        static_cast<unsigned long>(esp_get_free_heap_size()),
        static_cast<long>(heap_before) - static_cast<long>(esp_get_free_heap_size()),
        static_cast<unsigned long>(esp_get_minimum_free_heap_size()),
        static_cast<unsigned long>(uxTaskGetStackHighWaterMark(nullptr)));

    if (failures == 0) {
        LOG("@@PASS");
    }
    else {
        LOG("@@FAIL %d check(s) failed", failures);
    }
}
