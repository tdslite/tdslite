/**
 * ____________________________________________________
 * The sketch of the "Connect an ESP8266 to SQL Server"
 * how-to guide (docs/how-to/esp8266.md).
 *
 * Board: ESP8266 (NodeMCU, Wemos D1 mini, ...), Arduino core.
 * Set SKETCH_USE_TLS to 1 for an encrypted connection.
 *
 * The --8<-- lines mark the parts that the guide shows.
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

// --8<-- [start:full]
#include <ESP8266WiFi.h>
#include <time.h>
#include <tdslite.h>

#ifndef SKETCH_USE_TLS
#define SKETCH_USE_TLS 0 // 1: TLS (TDS 8.0 strict), needs SQL Server 2022+ with a certificate
#endif

static const char * wifi_ssid      = "<your Wi-Fi name>";
static const char * wifi_password  = "<your Wi-Fi password>";
static const char db_server []     = "192.168.1.10"; // with TLS: a host name the certificate lists
static const char db_user []       = "sa";
static const char db_password []   = "<password>";

// --8<-- [start:plaintext]
#if not SKETCH_USE_TLS
// 2048 bytes of buffer, 1024-byte packets: plenty for typical rows,
// and light on the ESP8266's ~50 kB of free heap
static tdsl::uint8_t net_buf [2048] = {};
static tdsl::arduino_driver<WiFiClient> driver{net_buf};
static constexpr tdsl::uint32_t packet_size = 1024;
#endif
// --8<-- [end:plaintext]

// --8<-- [start:tls]
#if SKETCH_USE_TLS
// PEM text of the CA that signed the server's certificate
static const char ca_pem []        = R"(-----BEGIN CERTIFICATE-----
...
-----END CERTIFICATE-----
)";

// BearSSL's trust anchors must outlive the connection
static BearSSL::X509List trusted_ca{ca_pem};

static tdsl::uint8_t net_buf [4096] = {};
static tdsl::arduino_driver<BearSSL::WiFiClientSecure> driver{net_buf};
// A TDS packet must fit into one TLS record (see setBufferSizes below)
static constexpr tdsl::uint32_t packet_size = 2048;
#endif
// --8<-- [end:tls]

static void print_message(void *, const tdsl::tds_info_token & token) noexcept {
    Serial.print(token.is_error() ? "server error: " : "server info: ");
    for (const char16_t c : token.msgtext) {
        Serial.print(static_cast<char>(c));
    }
    Serial.println();
}

static void print_row(void *, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
    const auto version = row [0].as<tdsl::char_view>();
    Serial.write(version.data(), version.size());
    Serial.println();
}

void setup() {
    Serial.begin(115200);

    WiFi.mode(WIFI_STA);
    WiFi.begin(wifi_ssid, wifi_password);
    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
    }
    Serial.print("Wi-Fi connected, IP address ");
    Serial.println(WiFi.localIP());

    // --8<-- [start:tls_setup]
#if SKETCH_USE_TLS
    // Checking the certificate needs the current time
    configTime(0, 0, "pool.ntp.org");
    while (time(nullptr) < 1700000000) {
        delay(500);
    }

    auto & tls = driver.network().client();
    tls.setTrustAnchors(&trusted_ca);
    // BearSSL puts at most 512 bytes into a TLS record by default: raise
    // it to the TDS packet size, and tell tdslite the limit
    tls.setBufferSizes(16384, packet_size);
    driver.network().set_tls_client(true, packet_size);
#endif
    // --8<-- [end:tls_setup]

    // --8<-- [start:connect]
    driver.set_info_callback(print_message);

    decltype(driver)::connection_parameters params;
    params.server_name = db_server;
    params.user_name   = db_user;
    params.password    = db_password;
    params.packet_size = packet_size;

    if (not(driver.connect(params) == decltype(driver)::e_driver_error_code::success)) {
        Serial.println("Could not connect to SQL Server");
        return;
    }

    // varchar(128): the server's version, e.g. "16.0.4135.4"
    driver.execute_query("SELECT CAST(SERVERPROPERTY('ProductVersion') AS VARCHAR(128))",
                         print_row);
    Serial.printf("Free heap: %u bytes\n", ESP.getFreeHeap());
    // --8<-- [end:connect]
}

void loop() {
    delay(1000);
}
// --8<-- [end:full]
