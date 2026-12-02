/**
 * ____________________________________________________
 * RFID attendance and access
 *
 * Reads a card with an RC522 reader, asks SQL Server
 * whose card it is, and logs the scan. One round trip,
 * no web server or PHP script in between.
 *
 * Board:     ESP32 or ESP8266 (Arduino core)
 * Wiring:    RC522 on SPI, at 3.3 V.
 *            ESP32:   SDA/SS 5, SCK 18, MOSI 23, MISO 19, RST 22
 *            ESP8266: SDA/SS D8, SCK D5, MOSI D7, MISO D6, RST D3
 *            Optional LEDs: green and red, with resistors.
 * Libraries: tdslite, MFRC522 (miguelbalboa)
 * Database:  run setup.sql first, then add cards with
 *            dbo.cards (see queries.sql).
 *
 * Guide: https://tdslite.github.io/tdslite/latest/how-to/projects/rfid-attendance/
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
#include <SPI.h>
#include <MFRC522.h>
#include <tdslite.h>

static const char * wifi_ssid      = "<your Wi-Fi name>";
static const char * wifi_password  = "<your Wi-Fi password>";
static const char db_server []     = "192.168.1.10";
static const char db_name []       = "office";
static const char db_user []       = "door_reader";
static const char db_password []   = "<password>";
static const char reader_name []   = "front-door";

#if defined(ESP32)
static constexpr uint8_t pin_ss = 5, pin_rst = 22, pin_green = 25, pin_red = 26;
#else
static constexpr uint8_t pin_ss = D8, pin_rst = D3, pin_green = D1, pin_red = D2;
#endif

static tdsl::uint8_t net_buf [2048] = {};
static tdsl::arduino_driver<WiFiClient> driver{net_buf};
static MFRC522 reader{pin_ss, pin_rst};

// --8<-- [start:result]
// What SQL Server answered for a card. (Declared before the
// functions: the Arduino IDE puts its prototypes there.)
struct scan_result {
    bool answered = false; // the procedure returned its row
    bool accepted = false;
    char holder [65] = {}; // the card holder's name, ASCII only
};
// --8<-- [end:result]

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
    params.app_name    = reader_name;
    params.packet_size = 1024;
    return driver.connect(params) == decltype(driver)::e_driver_error_code::success;
}

// --8<-- [start:uid]
// The card's UID as hex text, e.g. "04A23B1C"
static void uid_to_hex(const MFRC522::Uid & uid, char (&out) [21]) {
    static const char digits [] = "0123456789ABCDEF";
    uint8_t n = 0;
    for (uint8_t i = 0; i < uid.size && i < 10; i++) {
        out [n++] = digits [uid.uidByte [i] >> 4];
        out [n++] = digits [uid.uidByte [i] & 0x0F];
    }
    out [n] = '\0';
}
// --8<-- [end:uid]

// --8<-- [start:check]
static void read_result(void * user, const tdsl::tds_colmetadata_token &,
                        const tdsl::tdsl_row & row) {
    scan_result & r = *static_cast<scan_result *>(user);
    r.answered      = true;
    r.accepted      = row [0].as<bool>();
    if (not row [1].is_null()) {
        // nvarchar: UTF-16. Keep the ASCII characters for the serial
        // monitor; a display library could take all of them.
        const auto name = row [1].as<tdsl::u16le_view>();
        size_t n        = 0;
        for (const char16_t c : name) {
            if (n + 1 < sizeof(r.holder)) {
                r.holder [n++] = c < 0x80 ? static_cast<char>(c) : '?';
            }
        }
    }
}

// Logs the scan and returns whether the card is allowed in
static scan_result check_card(const char * uid) {
    tdsl::sql_parameter_varchar card{tdsl::string_view{uid, strlen(uid)}};
    tdsl::sql_parameter_varchar where{reader_name};
    tdsl::sql_parameter_binding params []{card, where};
    for (int attempt = 0; attempt < 2; attempt++) {
        scan_result r;
        const auto result = driver.execute_rpc(
            tdsl::string_view{"EXEC dbo.scan_card @uid = @p0, @reader = @p1"}, params,
            tdsl::rpc_mode::executesql, read_result, &r);
        if (result || not(result.error() == tdsl::detail::e_rpc_error_code::network_error) ||
            not connect_to_db()) {
            return r;
        }
    }
    return {};
}
// --8<-- [end:check]

static void signal(uint8_t pin) {
    digitalWrite(pin, HIGH);
    delay(1500);
    digitalWrite(pin, LOW);
}

void setup() {
    Serial.begin(115200);
    pinMode(pin_green, OUTPUT);
    pinMode(pin_red, OUTPUT);

    SPI.begin();
    reader.PCD_Init();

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
    Serial.println("Ready: hold a card to the reader");
}

// --8<-- [start:loop]
void loop() {
    if (not reader.PICC_IsNewCardPresent() || not reader.PICC_ReadCardSerial()) {
        delay(50);
        return;
    }
    char uid [21];
    uid_to_hex(reader.uid, uid);
    reader.PICC_HaltA(); // one scan per tap

    const scan_result r = check_card(uid);
    if (not r.answered) {
        // No answer from the database: fail closed
        Serial.printf("%s: no answer from SQL Server\n", uid);
        signal(pin_red);
    } else if (r.accepted) {
        Serial.printf("%s: welcome, %s\n", uid, r.holder);
        signal(pin_green);
    } else {
        Serial.printf("%s: unknown or blocked card\n", uid);
        signal(pin_red);
    }
}
// --8<-- [end:loop]
// --8<-- [end:full]
