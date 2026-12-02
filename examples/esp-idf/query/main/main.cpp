/**
 * ____________________________________________________
 * tdslite ESP-IDF example
 *
 * Connects to a network (Wi-Fi or Ethernet, see menuconfig ->
 * "Example Connection Configuration"), logs in to SQL Server
 * (menuconfig -> "tdslite example") and runs a few queries.
 *
 * The --8<-- lines mark the parts that the ESP-IDF tutorial
 * shows (docs/tutorials/esp-idf.md).
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

// --8<-- [start:includes]
#include <tdslite-net/socket/tdsl_netimpl_socket.hpp>

#include <esp_event.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nvs_flash.h>
#include <protocol_examples_common.h>

#include <cstdio>
// --8<-- [end:includes]

static const char * TAG = "tdslite-example";

// --8<-- [start:driver]
// The network buffer. Each row of a result set must fit into it.
// Kept off the stack: the main task's stack is small.
static tdsl::uint8_t net_buf [4096] = {};
static tdsl::socket_driver driver{net_buf};
// --8<-- [end:driver]

// --8<-- [start:info_callback]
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
// --8<-- [end:info_callback]

// --8<-- [start:row_callback]
// Called for each row of a result set
static void print_row(void *, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
    const auto id   = row [0].as<tdsl::int32_t>();
    const auto name = row [1].as<tdsl::char_view>();
    ESP_LOGI(TAG, "  row: id=%ld name=%.*s", static_cast<long>(id), static_cast<int>(name.size()),
             name.data());
}
// --8<-- [end:row_callback]

extern "C" void app_main(void) {
    // --8<-- [start:network]
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(example_connect());
    // --8<-- [end:network]

    // --8<-- [start:connect]
    driver.set_info_callback(&info_callback, nullptr);

    tdsl::socket_driver::connection_parameters params;
    params.server_name = CONFIG_TDSLITE_EXAMPLE_SERVER;
    params.port        = CONFIG_TDSLITE_EXAMPLE_PORT;
    params.user_name   = CONFIG_TDSLITE_EXAMPLE_USER;
    params.password    = CONFIG_TDSLITE_EXAMPLE_PASSWORD;
    params.db_name     = CONFIG_TDSLITE_EXAMPLE_DATABASE;
    params.app_name    = "tdslite esp-idf example";

    ESP_LOGI(TAG, "connecting to %s:%d", CONFIG_TDSLITE_EXAMPLE_SERVER,
             CONFIG_TDSLITE_EXAMPLE_PORT);
    const auto cr = driver.connect(params);
    if (not(cr == tdsl::socket_driver::e_driver_error_code::success)) {
        ESP_LOGE(TAG, "connect failed (%d)", static_cast<int>(cr));
        return;
    }
    ESP_LOGI(TAG, "logged in");
    // --8<-- [end:connect]

    // --8<-- [start:query]
    // `#` makes it a temporary table that's dropped when the session ends
    const auto ct =
        driver.execute_query("CREATE TABLE #example(id INT NOT NULL, name VARCHAR(32) NOT NULL);");
    if (not ct) {
        ESP_LOGE(TAG, "CREATE TABLE failed");
        return;
    }

    const auto ir =
        driver.execute_query("INSERT INTO #example VALUES (1, 'apple'), (2, 'banana'), (3, 'cherry');");
    if (not ir) {
        ESP_LOGE(TAG, "INSERT failed");
        return;
    }
    ESP_LOGI(TAG, "inserted %lu row(s)", static_cast<unsigned long>(ir.affected_rows));

    const auto sr = driver.execute_query("SELECT id, name FROM #example ORDER BY id;", &print_row);
    if (not sr) {
        ESP_LOGE(TAG, "SELECT failed");
        return;
    }
    ESP_LOGI(TAG, "selected %lu row(s)", static_cast<unsigned long>(sr.affected_rows));
    // --8<-- [end:query]

    ESP_LOGI(TAG, "done. free heap: %lu bytes, main task stack high water mark: %lu bytes",
             static_cast<unsigned long>(esp_get_free_heap_size()),
             static_cast<unsigned long>(uxTaskGetStackHighWaterMark(nullptr)));
}
