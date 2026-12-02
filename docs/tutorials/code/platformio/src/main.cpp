/**
 * ____________________________________________________
 * The program of the "Your first query with PlatformIO"
 * tutorial (docs/tutorials/platformio.md).
 *
 * Board: any ESP32 board (esp32dev in platformio.ini).
 *
 * The --8<-- lines mark the parts that the tutorial shows.
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

// --8<-- [start:full]
// --8<-- [start:includes]
#include <Arduino.h>
#include <WiFi.h>
#include <tdslite.h>
// --8<-- [end:includes]

// --8<-- [start:settings]
// Your Wi-Fi network
static const char * wifi_ssid     = "<your Wi-Fi name>";
static const char * wifi_password = "<your Wi-Fi password>";

// The computer that runs SQL Server
static const char db_server []     = "192.168.1.10";
// --8<-- [end:settings]

// --8<-- [start:driver]
// The buffer that tdslite uses to send and receive data
static tdsl::uint8_t net_buf [4096] = {};

// The driver, talking over Wi-Fi
static tdsl::arduino_driver<WiFiClient> driver{net_buf};
// --8<-- [end:driver]

// --8<-- [start:info_callback]
// Called for each message that SQL Server sends, errors included
static void print_message(void *, const tdsl::tds_info_token & token) noexcept {
    Serial.print(token.is_error() ? "server error: " : "server info: ");
    // The message text is UTF-16; this prints its ASCII characters
    for (const char16_t c : token.msgtext) {
        Serial.print(static_cast<char>(c));
    }
    Serial.println();
}
// --8<-- [end:info_callback]

// --8<-- [start:row_callback]
// Called once for each row of a result set
static void print_row(void *, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
    const auto id   = row [0].as<tdsl::int32_t>();
    const auto name = row [1].as<tdsl::char_view>();
    Serial.printf("%d: %.*s\n", static_cast<int>(id), static_cast<int>(name.size()), name.data());
}
// --8<-- [end:row_callback]

void setup() {
    Serial.begin(115200);

    // --8<-- [start:wifi]
    WiFi.mode(WIFI_STA);
    WiFi.begin(wifi_ssid, wifi_password);
    Serial.print("Connecting to Wi-Fi");
    while (WiFi.status() != WL_CONNECTED) {
        Serial.print('.');
        delay(500);
    }
    Serial.print(" connected, IP address ");
    Serial.println(WiFi.localIP());
    // --8<-- [end:wifi]

    // --8<-- [start:connect]
    driver.set_info_callback(print_message);

    decltype(driver)::connection_parameters params;
    params.server_name = db_server;
    params.port        = 1433;
    params.user_name   = "sa";
    params.password    = "Tutorial-Passw0rd";

    const auto cr = driver.connect(params);
    if (not(cr == decltype(driver)::e_driver_error_code::success)) {
        Serial.printf("Could not connect to SQL Server (error %d)\n", static_cast<int>(cr));
        return;
    }
    Serial.println("Connected to SQL Server");
    // --8<-- [end:connect]

    // --8<-- [start:query]
    driver.execute_query("CREATE TABLE #fruits(id INT, name VARCHAR(16))");
    driver.execute_query("INSERT INTO #fruits VALUES (1, 'apple'), (2, 'banana'), (3, 'cherry')");

    const auto result = driver.execute_query("SELECT id, name FROM #fruits", print_row);
    Serial.printf("%u row(s)\n", static_cast<unsigned>(result.affected_rows));
    // --8<-- [end:query]

    // --8<-- [start:mistake]
    // This table doesn't exist: SQL Server answers with an error message
    const auto bad = driver.execute_query("SELECT * FROM #vegetables");
    if (not bad) {
        Serial.println("The query failed, see the server error above");
    }
    // --8<-- [end:mistake]
}

void loop() {
    delay(1000);
}
// --8<-- [end:full]
