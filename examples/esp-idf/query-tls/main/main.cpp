/**
 * ____________________________________________________
 * tdslite ESP-IDF example: TLS (TDS 8.0 strict mode)
 *
 * Connects to a network (Wi-Fi or Ethernet, see menuconfig ->
 * "Example Connection Configuration"), logs in to SQL Server over
 * TLS (menuconfig -> "tdslite example") and runs a few queries.
 *
 * Needs SQL Server 2025 (or SQL Server 2022 on Windows, or Azure
 * SQL) with a TLS certificate configured. The server's certificate
 * is checked against the CA in main/ca.pem, or against ESP-IDF's
 * certificate bundle (menuconfig), including its validity dates: the
 * clock is set via SNTP first. Needs ESP-IDF 5.1 or newer.
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#include <tdslite-net/esp-idf/tdsl_netimpl_esp_tls.hpp>

#include <esp_event.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_netif_sntp.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nvs_flash.h>
#include <protocol_examples_common.h>

#include <cstring>
#include <ctime>

static const char * TAG = "tdslite-example";

// main/ca.pem, embedded by main/CMakeLists.txt (NUL-terminated)
extern const char ca_pem [] asm("_binary_ca_pem_start");

// The network buffer. Each row of a result set must fit into it.
// Kept off the stack: the main task's stack is small.
static tdsl::uint8_t net_buf [4096] = {};
static tdsl::esp_tls_driver driver{net_buf};

// Print INFO and ERROR messages that the server sends (e.g. "Changed database
// context to 'master'", or the reason of a failed login)
static void info_callback(void *, const tdsl::tds_info_token & token) noexcept {
    char msg [128];
    size_t n = 0;
    for (const auto ch : token.msgtext) {
        if (n == sizeof(msg) - 1) {
            break;
        }
        msg [n++] = static_cast<char>(ch); // ASCII is enough for an example
    }
    msg [n] = '\0';
    ESP_LOGI(TAG, "server %s: %s", token.is_info() ? "info" : "error", msg);
}

// Called for each row of a result set
static void print_row(void *, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
    const auto id   = row [0].as<tdsl::int32_t>();
    const auto name = row [1].as<tdsl::char_view>();
    ESP_LOGI(TAG, "  row: id=%ld name=%.*s", static_cast<long>(id), static_cast<int>(name.size()),
             name.data());
}

static void print_encrypted(void *, const tdsl::tds_colmetadata_token &,
                            const tdsl::tdsl_row & row) {
    ESP_LOGI(TAG, "the server sees the connection as %s",
             row [0].as<tdsl::int32_t>() == 1 ? "encrypted" : "NOT encrypted");
}

// Checking the certificate's validity dates needs the current time
static bool set_clock() {
    if (std::strlen(CONFIG_TDSLITE_EXAMPLE_NTP_SERVER) == 0) {
        return true;
    }
    ESP_LOGI(TAG, "setting the clock from %s", CONFIG_TDSLITE_EXAMPLE_NTP_SERVER);
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG(CONFIG_TDSLITE_EXAMPLE_NTP_SERVER);
    esp_netif_sntp_init(&cfg);
    const bool ok = esp_netif_sntp_sync_wait(pdMS_TO_TICKS(30000)) == ESP_OK;
    esp_netif_sntp_deinit();
    if (not ok) {
        ESP_LOGE(TAG, "no answer from the NTP server");
        return false;
    }
    const std::time_t now = std::time(nullptr);
    char text [32];
    std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", std::gmtime(&now));
    ESP_LOGI(TAG, "the time is %s UTC", text);
    return true;
}

extern "C" void app_main(void) {
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(example_connect());

    if (not set_clock()) {
        return;
    }

    // How the server's certificate is checked
    tdsl::net::tdsl_esp_tls_options tls;
#if defined(CONFIG_TDSLITE_EXAMPLE_USE_CRT_BUNDLE)
    tls.use_crt_bundle = true;
#else
    if (std::strstr(ca_pem, "-----BEGIN CERTIFICATE-----") == nullptr ||
        std::strstr(ca_pem, "-----END CERTIFICATE-----") == nullptr) {
        ESP_LOGE(TAG, "main/ca.pem has no CA certificate: put the PEM text of the CA that "
                      "signed the server's certificate there (see the file)");
        return;
    }
    tls.ca_pem = ca_pem;
#endif
    if (std::strlen(CONFIG_TDSLITE_EXAMPLE_TLS_HOST_NAME) > 0) {
        tls.host_name = CONFIG_TDSLITE_EXAMPLE_TLS_HOST_NAME;
    }
    driver.network().set_tls_options(tls);

    driver.set_info_callback(&info_callback, nullptr);

    tdsl::esp_tls_driver::connection_parameters params;
    params.server_name = CONFIG_TDSLITE_EXAMPLE_SERVER;
    params.port        = CONFIG_TDSLITE_EXAMPLE_PORT;
    params.user_name   = CONFIG_TDSLITE_EXAMPLE_USER;
    params.password    = CONFIG_TDSLITE_EXAMPLE_PASSWORD;
    params.db_name     = CONFIG_TDSLITE_EXAMPLE_DATABASE;
    params.app_name    = "tdslite esp-idf tls example";

    ESP_LOGI(TAG, "connecting to %s:%d over TLS", CONFIG_TDSLITE_EXAMPLE_SERVER,
             CONFIG_TDSLITE_EXAMPLE_PORT);
    const auto cr = driver.connect(params);
    if (not(cr == tdsl::esp_tls_driver::e_driver_error_code::success)) {
        // connection_failed: e.g. the certificate isn't trusted, or doesn't
        // list the server name (the esp-tls log above says which), or the
        // server doesn't do strict mode. login_failed: user name/password.
        ESP_LOGE(TAG, "connect failed (%d)", static_cast<int>(cr));
        return;
    }
    ESP_LOGI(TAG, "logged in");

    driver.execute_query("SELECT CAST(CASE WHEN encrypt_option = 'TRUE' THEN 1 ELSE 0 END AS INT) "
                         "FROM sys.dm_exec_connections WHERE session_id = @@SPID;",
                         &print_encrypted);

    // `#` makes it a temporary table that's dropped when the session ends
    const auto ct =
        driver.execute_query("CREATE TABLE #example(id INT NOT NULL, name VARCHAR(32) NOT NULL);");
    if (not ct) {
        ESP_LOGE(TAG, "CREATE TABLE failed");
        return;
    }

    // On a TLS connection, a transaction must start and end in one query
    // (see the TLS section of tdslite's README)
    const auto ir = driver.execute_query(
        "BEGIN TRAN; INSERT INTO #example VALUES (1, 'apple'), (2, 'banana'), (3, 'cherry'); "
        "COMMIT;");
    if (not ir) {
        ESP_LOGE(TAG, "INSERT failed");
        return;
    }

    const auto sr = driver.execute_query("SELECT id, name FROM #example ORDER BY id;", &print_row);
    if (not sr) {
        ESP_LOGE(TAG, "SELECT failed");
        return;
    }
    ESP_LOGI(TAG, "selected %lu row(s)", static_cast<unsigned long>(sr.affected_rows));

    ESP_LOGI(TAG, "done. free heap: %lu bytes, main task stack high water mark: %lu bytes",
             static_cast<unsigned long>(esp_get_free_heap_size()),
             static_cast<unsigned long>(uxTaskGetStackHighWaterMark(nullptr)));
}
