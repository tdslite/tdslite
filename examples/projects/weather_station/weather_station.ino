/**
 * ____________________________________________________
 * Battery weather station
 *
 * Wakes up, reads a BME280 (temperature, humidity, air
 * pressure), stores the reading in SQL Server, and goes
 * back to deep sleep. No MQTT broker, no cloud service.
 *
 * Board:     ESP32 or ESP8266 (Arduino core). On the
 *            ESP8266, connect GPIO16 (D0) to RST, or it
 *            won't wake up.
 * Wiring:    BME280 on I2C. ESP32: SDA 21, SCL 22.
 *            ESP8266: SDA D2 (GPIO4), SCL D1 (GPIO5).
 * Libraries: tdslite, Adafruit BME280 Library
 * Database:  run setup.sql first.
 *
 * Guide: https://tdslite.github.io/tdslite/latest/how-to/projects/weather-station/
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
#include <Wire.h>
#include <Adafruit_BME280.h>
#include <tdslite.h>

static const char * wifi_ssid      = "<your Wi-Fi name>";
static const char * wifi_password  = "<your Wi-Fi password>";
static const char db_server []     = "192.168.1.10";
static const char db_name []       = "home";
static const char db_user []       = "weather";
static const char db_password []   = "<password>";
static const char station_name []  = "garden";

// Minutes between readings
static constexpr uint32_t sleep_minutes = 10;

static tdsl::uint8_t net_buf [2048] = {};
static tdsl::arduino_driver<WiFiClient> driver{net_buf};
static Adafruit_BME280 bme;

// --8<-- [start:sleep]
static void sleep_until_next_reading() {
    Serial.printf("Sleeping for %u minute(s)\n", static_cast<unsigned>(sleep_minutes));
    Serial.flush();
    const uint64_t us = uint64_t{sleep_minutes} * 60u * 1000000u;
#if defined(ESP32)
    esp_sleep_enable_timer_wakeup(us);
    esp_deep_sleep_start();
#else
    ESP.deepSleep(us); // wakes up through GPIO16 -> RST
#endif
}
// --8<-- [end:sleep]

static bool connect_wifi() {
    WiFi.mode(WIFI_STA);
    WiFi.begin(wifi_ssid, wifi_password);
    // Don't drain the battery waiting for a network that isn't there
    for (int i = 0; i < 30 && WiFi.status() != WL_CONNECTED; i++) {
        delay(500);
    }
    return WiFi.status() == WL_CONNECTED;
}

// --8<-- [start:store]
static bool store_reading(float temperature, float humidity, float pressure_hpa) {
    decltype(driver)::connection_parameters params;
    params.server_name         = db_server;
    params.db_name             = db_name;
    params.user_name           = db_user;
    params.password            = db_password;
    params.app_name            = station_name;
    params.packet_size         = 1024;
    params.conn_retry_count    = 2;
    params.conn_retry_delay_ms = 1000;
    if (not(driver.connect(params) == decltype(driver)::e_driver_error_code::success)) {
        return false;
    }

    tdsl::sql_parameter_varchar station{station_name};
    tdsl::sql_parameter_float4 t{temperature}, h{humidity}, p{pressure_hpa};
    tdsl::sql_parameter_binding values []{station, t, h, p};
    return static_cast<bool>(driver.execute_rpc(
        tdsl::string_view{"EXEC dbo.add_weather @station = @p0, @temperature = @p1, "
                          "@humidity = @p2, @pressure_hpa = @p3"},
        values));
}
// --8<-- [end:store]

// --8<-- [start:setup]
// Everything happens in setup(): each wake-up starts the sketch anew
void setup() {
    Serial.begin(115200);

    if (not bme.begin(0x76) && not bme.begin(0x77)) {
        Serial.println("No BME280 found; check the wiring");
        sleep_until_next_reading();
    }
    // Forced mode: one measurement on request, then the sensor sleeps too
    bme.setSampling(Adafruit_BME280::MODE_FORCED, Adafruit_BME280::SAMPLING_X1,
                    Adafruit_BME280::SAMPLING_X1, Adafruit_BME280::SAMPLING_X1,
                    Adafruit_BME280::FILTER_OFF);
    bme.takeForcedMeasurement();
    const float temperature = bme.readTemperature();
    const float humidity    = bme.readHumidity();
    const float pressure    = bme.readPressure() / 100.0f; // Pa -> hPa
    Serial.printf("%.2f C, %.1f %%, %.1f hPa\n", temperature, humidity, pressure);

    if (isnan(temperature) || isnan(humidity) || isnan(pressure)) {
        // SQL Server can't store NaN; the sensor didn't answer
        Serial.println("The BME280 returned no reading");
    } else if (not connect_wifi()) {
        Serial.println("No Wi-Fi; this reading is lost");
    } else if (not store_reading(temperature, humidity, pressure)) {
        Serial.println("Could not store the reading");
    } else {
        Serial.println("Stored");
    }
    sleep_until_next_reading();
}

void loop() {
    // Not reached: deep sleep ends with a restart
}
// --8<-- [end:setup]
// --8<-- [end:full]
