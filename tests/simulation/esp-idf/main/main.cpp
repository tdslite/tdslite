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
 *  - TLS through the Arduino backend, with a TLS client
 *    built on esp-tls that writes like the ESP32 Arduino
 *    core's WiFiClientSecure.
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
#include <string>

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

    LOG("[test] a CA that doesn't parse is a setup error");
    auto bad_ca   = tls_options();
    bad_ca.ca_pem = "-----BEGIN CERTIFICATE-----\nnot base64\n-----END CERTIFICATE-----\n";
    CHECK(tls_connect_error(bad_ca) == static_cast<int>(err_t::tls_setup_failed));

    LOG("[test] without ALPN");
    auto no_alpn = tls_options();
    no_alpn.alpn = false;
    CHECK(tls_connect_error(no_alpn) == 0);

    LOG("[stats] after the TLS tests: free heap %lu bytes (%ld bytes less than before)",
        static_cast<unsigned long>(esp_get_free_heap_size()),
        static_cast<long>(heap_before) - static_cast<long>(esp_get_free_heap_size()));
}

// --------------------------------------------------------------------------------
// The Arduino backend with a TLS client (tdsl_netimpl_arduino::set_tls_client)
//
// There's no WiFiClientSecure in QEMU (the ESP32 Arduino core has no driver for
// the emulated Ethernet MAC), so this is a client with the same interface on
// top of esp-tls. Like WiFiClientSecure, it passes each write() of up to 4096
// bytes to mbedTLS in one call, so in one TLS record.

// The Arduino backend's clock and sleep
static inline unsigned long millis() {
    return static_cast<unsigned long>(xTaskGetTickCount()) * portTICK_PERIOD_MS;
}

static inline void delay(unsigned long ms) {
    vTaskDelay(pdMS_TO_TICKS(ms));
}

#include <tdslite.h>

#include <sys/select.h>

struct esp_tls_arduino_client {
    int connect(const char * host, unsigned short port) {
        stop();
        esp_tls_cfg_t cfg = {};
        cfg.cacert_buf    = reinterpret_cast<const unsigned char *>(test_ca_pem);
        cfg.cacert_bytes  = static_cast<unsigned int>(std::strlen(test_ca_pem) + 1);
        cfg.common_name   = CONFIG_TDSLITE_SIM_TLS_HOST_NAME;
        cfg.timeout_ms    = 10000;
        tls               = esp_tls_init();
        if (tls == nullptr) {
            return 0;
        }
        if (esp_tls_conn_new_sync(host, static_cast<int>(std::strlen(host)), port, &cfg, tls) !=
            1) {
            stop();
            return 0;
        }
        return 1;
    }

    size_t write(const unsigned char * buf, size_t len) {
        if (tls == nullptr) {
            return 0;
        }
        largest_write = len > largest_write ? len : largest_write;
        size_t sent   = 0;
        while (sent < len) {
            const size_t chunk = (len - sent) > 4096 ? 4096 : (len - sent);
            const ssize_t r    = esp_tls_conn_write(tls, buf + sent, chunk);
            if (r > 0) {
                sent += static_cast<size_t>(r);
            }
            else if (r != ESP_TLS_ERR_SSL_WANT_READ && r != ESP_TLS_ERR_SSL_WANT_WRITE) {
                break;
            }
        }
        return sent;
    }

    // Decrypted data waiting, or encrypted data on the socket
    int available() {
        if (tls == nullptr) {
            return 0;
        }
        const ssize_t n = esp_tls_get_bytes_avail(tls);
        if (n > 0) {
            return static_cast<int>(n);
        }
        int fd = -1;
        if (esp_tls_get_conn_sockfd(tls, &fd) != ESP_OK || fd < 0) {
            return 0;
        }
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(fd, &rfds);
        timeval tv = {0, 0};
        return select(fd + 1, &rfds, nullptr, nullptr, &tv) > 0 ? 1 : 0;
    }

    // > 0: bytes read, < 0: no data yet, 0: connection closed
    int read(unsigned char * buf, unsigned long amount) {
        if (tls == nullptr) {
            return 0;
        }
        const ssize_t r = esp_tls_conn_read(tls, buf, amount);
        if (r > 0) {
            return static_cast<int>(r);
        }
        if (r == ESP_TLS_ERR_SSL_WANT_READ || r == ESP_TLS_ERR_SSL_WANT_WRITE) {
            return -1;
        }
        return 0;
    }

    void flush() {}

    void stop() {
        if (tls) {
            esp_tls_conn_destroy(tls);
            tls = nullptr;
        }
    }

    esp_tls_t * tls      = {nullptr};
    size_t largest_write = {0};
};

static tdsl::uint8_t arduino_tls_net_buf [2048] = {};
static tdsl::arduino_driver<esp_tls_arduino_client> arduino_tls_driver{arduino_tls_net_buf};

static void run_arduino_tls_tests() {
    using driver_t = tdsl::arduino_driver<esp_tls_arduino_client>;
    LOG("[suite] TLS through the Arduino backend (a WiFiClientSecure-like client)");
    arduino_tls_driver.set_info_callback(&info_callback, nullptr);

    LOG("[test] without set_tls_client: logs in, but queries fail");
    {
        // The connection is encrypted, but the driver doesn't know. The
        // login is the same on a strict connection, but requests after it
        // lack the headers the server requires there (error 4009).
        CHECK(driver_t::e_driver_error_code::success ==
              arduino_tls_driver.connect(make_params<driver_t>()));
        CHECK(!arduino_tls_driver.network().is_strict_encryption());
        CHECK(!static_cast<bool>(arduino_tls_driver.execute_query("SELECT 1;")));
    }

    LOG("[test] connect + login with set_tls_client");
    arduino_tls_driver.network().set_tls_client(true);
    const bool connected =
        driver_t::e_driver_error_code::success == arduino_tls_driver.connect(make_params<driver_t>());
    CHECK(connected);
    CHECK(arduino_tls_driver.network().is_strict_encryption());

    if (connected) {
        rows_state s;
        const auto r = arduino_tls_driver.execute_query(
            "SELECT CAST(CASE WHEN encrypt_option = 'TRUE' THEN 1 ELSE 0 END AS INT) "
            "FROM sys.dm_exec_connections WHERE session_id = @@SPID;",
            collect_rows, &s);
        LOG("[test] the server sees the connection as encrypted");
        CHECK(static_cast<bool>(r));
        CHECK(s.count == 1 && s.a_sum == 1);
        run_query_tests(arduino_tls_driver);

        // Each TDS packet went out as one write (at most the 2048-byte
        // network buffer, so in one TLS record)
        LOG("[test] each packet in one write, %u bytes at most",
            static_cast<unsigned>(arduino_tls_driver.network().client().largest_write));
        CHECK(arduino_tls_driver.network().client().largest_write <= sizeof(arduino_tls_net_buf));

        LOG("[test] TDS packet larger than the client's TLS record is refused");
        arduino_tls_driver.network().set_tls_client(true, /*max_record_payload=*/512);
        const std::string long_query = "SELECT 1 /*" + std::string(400, '.') + "*/;";
        const auto big = arduino_tls_driver.execute_query(
            tdsl::string_view{long_query.data(), static_cast<tdsl::uint32_t>(long_query.size())});
        CHECK(!static_cast<bool>(big));
        CHECK(big.network_error);
        rows_state u;
        CHECK(static_cast<bool>(arduino_tls_driver.execute_query("SELECT 3;", collect_rows, &u)));
        CHECK(u.count == 1 && u.a_sum == 3);
        arduino_tls_driver.network().set_tls_client(true);
    }

    arduino_tls_driver.network().do_disconnect();
    CHECK(!arduino_tls_driver.network().is_strict_encryption());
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
    run_arduino_tls_tests();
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
