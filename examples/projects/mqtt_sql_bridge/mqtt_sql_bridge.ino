/**
 * ____________________________________________________
 * MQTT to SQL Server bridge
 *
 * Subscribes to MQTT topics and stores every message in
 * SQL Server: the history of your MQTT sensors (Tasmota,
 * ESPHome, your own sketches) without a PC running
 * Node-RED, Telegraf or a script in between.
 *
 * Board:     ESP32 or ESP8266 (Arduino core)
 * Libraries: tdslite, PubSubClient (knolleary)
 * Database:  run setup.sql first; queries.sql reads the
 *            stored JSON payloads.
 *
 * Guide: https://tdslite.github.io/tdslite/latest/how-to/projects/mqtt-sql-bridge/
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
#include <PubSubClient.h>
#include <tdslite.h>

// --8<-- [start:settings]
static const char * wifi_ssid      = "<your Wi-Fi name>";
static const char * wifi_password  = "<your Wi-Fi password>";
static const char * mqtt_broker    = "192.168.1.20";
static const uint16_t mqtt_port    = 1883;
static const char * mqtt_user      = nullptr; // or "<user>"
static const char * mqtt_password  = nullptr; // or "<password>"
static const char * mqtt_topic     = "tele/+/SENSOR"; // Tasmota; or e.g. "sensors/#"
static const char db_server []     = "192.168.1.10";
static const char db_name []       = "home";
static const char db_user []       = "mqtt_bridge";
static const char db_password []   = "<password>";
// --8<-- [end:settings]

static tdsl::uint8_t net_buf [2048] = {};
static tdsl::arduino_driver<WiFiClient> driver{net_buf};

static WiFiClient mqtt_net;
static PubSubClient mqtt{mqtt_net};

// --8<-- [start:queue]
// Messages wait here until loop() stores them. The MQTT callback only
// copies: a database round trip inside it would hold up the MQTT client.
struct message {
    char topic [128];
    char payload [512];
    unsigned int payload_size;
};

static constexpr int queue_capacity = 8;
static message queue [queue_capacity];
static int queue_head = 0, queue_count = 0;
static unsigned long dropped = 0;

static void on_mqtt_message(char * topic, uint8_t * payload, unsigned int size) {
    if (queue_count == queue_capacity || strlen(topic) >= sizeof(message::topic) ||
        size > sizeof(message::payload)) {
        dropped++;
        return;
    }
    message & m = queue [(queue_head + queue_count) % queue_capacity];
    strcpy(m.topic, topic);
    memcpy(m.payload, payload, size);
    m.payload_size = size;
    queue_count++;
}
// --8<-- [end:queue]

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
    params.app_name    = "mqtt-sql-bridge";
    params.packet_size = 1024;
    return driver.connect(params) == decltype(driver)::e_driver_error_code::success;
}

// --8<-- [start:store]
static bool store(const message & m) {
    // The parameters point at the message; nothing is copied
    tdsl::sql_parameter_varchar topic{tdsl::string_view{m.topic, strlen(m.topic)}};
    tdsl::sql_parameter_varchar payload{tdsl::string_view{m.payload, m.payload_size}};
    tdsl::sql_parameter_binding params []{topic, payload};
    for (int attempt = 0; attempt < 2; attempt++) {
        const auto result = driver.execute_rpc(
            tdsl::string_view{"EXEC dbo.store_message @topic = @p0, @payload = @p1"}, params);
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

static void connect_mqtt() {
    String client_id = "tdslite-bridge-" + String(WiFi.macAddress());
    while (not mqtt.connected()) {
        if (mqtt.connect(client_id.c_str(), mqtt_user, mqtt_password)) {
            mqtt.subscribe(mqtt_topic);
            Serial.printf("MQTT: subscribed to %s\n", mqtt_topic);
        } else {
            Serial.printf("MQTT: connect failed (%d), retrying\n", mqtt.state());
            delay(2000);
        }
    }
}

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

    mqtt.setServer(mqtt_broker, mqtt_port);
    // PubSubClient's default buffer (256 bytes) is too small for many
    // JSON payloads; it holds the topic and the payload
    mqtt.setBufferSize(sizeof(message::topic) + sizeof(message::payload) + 16);
    mqtt.setCallback(on_mqtt_message);
    connect_mqtt();
}

// --8<-- [start:loop]
void loop() {
    if (not mqtt.connected()) {
        connect_mqtt();
    }
    mqtt.loop();

    // Store one message per pass, so the MQTT client gets its turn
    if (queue_count > 0) {
        const message & m = queue [queue_head];
        if (store(m)) {
            queue_head = (queue_head + 1) % queue_capacity;
            queue_count--;
        } else {
            // Kept in the queue; try again shortly
            delay(1000);
        }
    }

    static unsigned long last_report = 0;
    if (dropped > 0 && millis() - last_report > 60000) {
        last_report = millis();
        Serial.printf("%lu message(s) dropped: queue full or message too large\n", dropped);
    }
}
// --8<-- [end:loop]
// --8<-- [end:full]
