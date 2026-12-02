/**
 * ____________________________________________________
 * The sketch of the "Log sensor readings to SQL Server"
 * how-to guide (docs/how-to/log-sensor-data.md).
 *
 * Board: ESP32, Arduino core. Inserts a reading every 30
 * seconds, and reconnects when the connection drops.
 *
 * The --8<-- lines mark the parts that the guide shows.
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

// --8<-- [start:full]
#include <WiFi.h>
#include <tdslite.h>

static const char * wifi_ssid     = "<your Wi-Fi name>";
static const char * wifi_password = "<your Wi-Fi password>";
static const char db_server []    = "192.168.1.10";
static const char db_name []      = "sensors";
static const char db_user []      = "logger";
static const char db_password []  = "<password>";
static const char device_name []  = "greenhouse-1";

static tdsl::uint8_t net_buf [4096] = {};
static tdsl::arduino_driver<WiFiClient> driver{net_buf};

// --8<-- [start:sensor]
struct reading {
    float temperature;
    float humidity;
};

// Replace with your sensor's code (DHT22, BME280, ...)
static reading read_sensor() {
    return {21.5f, 40.25f};
}
// --8<-- [end:sensor]

static void print_message(void *, const tdsl::tds_info_token & token) noexcept {
    Serial.print(token.is_error() ? "server error: " : "server info: ");
    for (const char16_t c : token.msgtext) {
        Serial.print(static_cast<char>(c));
    }
    Serial.println();
}

// --8<-- [start:connect]
static bool connect_to_db() {
    decltype(driver)::connection_parameters params;
    params.server_name         = db_server;
    params.db_name             = db_name;
    params.user_name           = db_user;
    params.password            = db_password;
    params.app_name            = device_name; // shows up in sys.dm_exec_sessions
    params.conn_retry_count    = 3;
    params.conn_retry_delay_ms = 2000;
    return driver.connect(params) == decltype(driver)::e_driver_error_code::success;
}
// --8<-- [end:connect]

// --8<-- [start:insert]
// Bound once: execute_rpc reads the parameters' current values
static tdsl::sql_parameter_varchar device{device_name};
static tdsl::sql_parameter_float4 temperature{};
static tdsl::sql_parameter_float4 humidity{};
static tdsl::sql_parameter_binding parameters []{device, temperature, humidity};

static bool log_reading(const reading & r) {
    temperature = r.temperature;
    humidity    = r.humidity;
    for (int attempt = 0; attempt < 2; attempt++) {
        const auto result = driver.execute_rpc(
            tdsl::string_view{"INSERT INTO dbo.readings (device, temperature, humidity) "
                              "VALUES (@p0, @p1, @p2)"},
            parameters);
        if (result) {
            return true;
        }
        // A server error (e.g. a constraint) won't go away by retrying;
        // the message went to print_message
        if (not(result.error() == tdsl::detail::e_rpc_error_code::network_error)) {
            return false;
        }
        // The connection dropped (server restart, Wi-Fi, idle timeout):
        // connect() starts a new session on the same driver
        Serial.println("Connection lost, reconnecting");
        if (not connect_to_db()) {
            return false;
        }
    }
    return false;
}
// --8<-- [end:insert]

void setup() {
    Serial.begin(115200);
    WiFi.mode(WIFI_STA);
    WiFi.begin(wifi_ssid, wifi_password);
    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
    }
    driver.set_info_callback(print_message);
    if (not connect_to_db()) {
        Serial.println("Could not connect to SQL Server; retrying in loop()");
    }
}

// --8<-- [start:loop]
void loop() {
    static unsigned long last = 0;
    if (last != 0 && millis() - last < 30000) {
        return;
    }
    last = millis();

    const reading r = read_sensor();
    Serial.printf("%.2f C, %.2f %% -> %s\n", r.temperature, r.humidity,
                  log_reading(r) ? "logged" : "not logged");
}
// --8<-- [end:loop]
// --8<-- [end:full]
