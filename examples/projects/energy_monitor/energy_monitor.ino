/**
 * ____________________________________________________
 * Energy monitor
 *
 * Reads a PZEM-004T v3 power meter (voltage, current,
 * power, energy) every 10 seconds and stores the readings
 * in SQL Server, where queries.sql turns them into daily
 * and monthly consumption.
 *
 * Board:     ESP32 or ESP8266 (Arduino core)
 * Wiring:    PZEM-004T v3 TTL side, at 5 V.
 *            ESP32:   PZEM TX -> GPIO16, PZEM RX -> GPIO17 (Serial2)
 *            ESP8266: PZEM TX -> D5, PZEM RX -> D6 (SoftwareSerial)
 *            The meter's other side carries mains voltage: wire
 *            it only if you're qualified to, and enclose it.
 * Libraries: tdslite, PZEM-004T-v30 (mandulaj)
 * Database:  run setup.sql first.
 *
 * Guide: https://tdslite.github.io/tdslite/latest/how-to/projects/energy-monitor/
 *
 * The --8<-- lines mark the parts that the guide shows.
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

// --8<-- [start:full]
#if defined(ESP32)
#include <WiFi.h>
#elif defined(ESP8266)
#include <ESP8266WiFi.h>
#else
#error "This sketch is for the ESP32 and the ESP8266"
#endif
#if defined(ESP8266)
#include <SoftwareSerial.h>
#endif
#include <PZEM004Tv30.h>
#include <tdslite.h>

static const char * wifi_ssid      = "<your Wi-Fi name>";
static const char * wifi_password  = "<your Wi-Fi password>";
static const char db_server []     = "192.168.1.10";
static const char db_name []       = "home";
static const char db_user []       = "energy";
static const char db_password []   = "<password>";
static const char meter_name []    = "main";

static constexpr unsigned long interval_ms = 10000;

static tdsl::uint8_t net_buf [2048] = {};
static tdsl::arduino_driver<WiFiClient> driver{net_buf};

// --8<-- [start:meter]
#if defined(ESP32)
static PZEM004Tv30 meter{Serial2, 16, 17};
#else
static SoftwareSerial meter_serial{D5, D6}; // RX, TX
static PZEM004Tv30 meter{meter_serial};
#endif
// --8<-- [end:meter]

static void print_message(void *, const tdsl::tds_info_token & token) noexcept {
    if (not token.is_error()) {
        return;
    }
    Serial.print("SQL Server error: ");
    for (const char16_t c : token.msgtext) {
        Serial.print(static_cast<char>(c));
    }
    Serial.println();
}

static bool connect_to_db() {
    decltype(driver)::connection_parameters params;
    params.server_name = db_server;
    params.db_name     = db_name;
    params.user_name   = db_user;
    params.password    = db_password;
    params.app_name    = meter_name;
    params.packet_size = 1024;
    return driver.connect(params) == decltype(driver)::e_driver_error_code::success;
}

// --8<-- [start:store]
// Bound once; set the values before each call
static tdsl::sql_parameter_varchar p_meter{meter_name};
static tdsl::sql_parameter_float4 p_voltage{}, p_current{}, p_power{}, p_frequency{}, p_pf{};
static tdsl::sql_parameter_int p_energy_wh{};
static tdsl::sql_parameter_binding params []{p_meter,   p_voltage,   p_current, p_power,
                                             p_energy_wh, p_frequency, p_pf};

static bool store_reading() {
    for (int attempt = 0; attempt < 2; attempt++) {
        const auto result = driver.execute_rpc(
            tdsl::string_view{"EXEC dbo.add_energy @meter = @p0, @voltage = @p1, "
                              "@current_a = @p2, @power_w = @p3, @energy_wh = @p4, "
                              "@frequency = @p5, @power_factor = @p6"},
            params);
        if (result) {
            return true;
        }
        if (not(result.error() == tdsl::detail::e_rpc_error_code::network_error) ||
            not connect_to_db()) {
            return false;
        }
    }
    return false;
}
// --8<-- [end:store]

void setup() {
    Serial.begin(115200);
    WiFi.mode(WIFI_STA);
    WiFi.begin(wifi_ssid, wifi_password);
    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
    }
    driver.set_info_callback(print_message);
    while (not connect_to_db()) {
        Serial.println("SQL Server: connect failed, retrying");
        delay(5000);
    }
}

// --8<-- [start:loop]
void loop() {
    static unsigned long last = 0;
    if (last != 0 && millis() - last < interval_ms) {
        return;
    }
    last = millis();

    const float voltage = meter.voltage();
    const float energy  = meter.energy(); // kWh since the meter's last reset
    if (isnan(voltage) || isnan(energy)) {
        // No answer: wiring, or the meter has no mains power
        Serial.println("No reading from the PZEM-004T");
        return;
    }
    p_voltage   = voltage;
    p_current   = meter.current();
    p_power     = meter.power();
    p_energy_wh = static_cast<tdsl::int32_t>(energy * 1000.0f + 0.5f);
    p_frequency = meter.frequency();
    p_pf        = meter.pf();

    Serial.printf("%.1f V, %.0f W, %.3f kWh -> %s\n", voltage, static_cast<float>(p_power),
                  energy, store_reading() ? "stored" : "not stored");
}
// --8<-- [end:loop]
// --8<-- [end:full]
