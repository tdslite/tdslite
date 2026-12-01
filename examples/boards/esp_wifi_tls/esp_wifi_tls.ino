/**
 * ____________________________________________________
 * Board-specific tdslite example for ESP32 and ESP8266
 * boards (WiFi), with an encrypted connection: TLS in
 * TDS 8.0 "strict" mode.
 *
 * Connects to a WiFi network and a SQL Server over TLS,
 * checks that the server sees the connection as
 * encrypted, then reads a few rows periodically.
 *
 * Needs SQL Server 2025 (or SQL Server 2022 on Windows,
 * or Azure SQL) with a TLS certificate configured, and
 * the PEM text of the CA that signed it (SKETCH_DB_CA).
 *
 * @file   esp_wifi_tls.ino
 * @author mkg <hello@mkg.dev>
 * @date   02.12.2026
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#if defined(ESP32)
#include <WiFi.h>
#include <WiFiClientSecure.h>
#elif defined(ESP8266)
#include <ESP8266WiFi.h>
#else
#error "This example is for ESP32 and ESP8266 boards."
#endif

#include <time.h>

#include <tdslite.h>

// --------------------------------------------------------------------------------
// Sketch options
// --------------------------------------------------------------------------------

#define SKETCH_TDSL_NETBUF_SIZE  512 * 8 // tdslite network buffer size
#define SKETCH_TDSL_PACKET_SIZE  2048    // tds PDU size: at most what one TLS record holds
#define SKETCH_WIFI_SSID         "<>"    // put your SSID (i.e. wifi name) here
#define SKETCH_WIFI_PASSWORD     "<>"    // wifi password
#define SKETCH_DB_HOSTNAME       "db.example" // a name the server's certificate lists
#define SKETCH_DB_NAME           "master"     // database to connect
#define SKETCH_DB_PORT           1433         // port number
#define SKETCH_DB_USERNAME       "sa"         // database user
#define SKETCH_DB_PASSWORD       "<>"         // database user's password

// PEM text of the CA that signed the server's certificate
static const char SKETCH_DB_CA [] = R"(-----BEGIN CERTIFICATE-----
...
-----END CERTIFICATE-----
)";

// --------------------------------------------------------------------------------
// tdslite
// --------------------------------------------------------------------------------

tdsl::uint8_t net_buf [SKETCH_TDSL_NETBUF_SIZE] = {};

/**
 * The tdslite driver object, with the board's TLS client. The client
 * does the TLS part, including checking the server's certificate;
 * tdslite needs to be told that the connection is encrypted (see
 * tdslite_setup()).
 */
tdsl::arduino_driver<WiFiClientSecure> driver{net_buf};

#if defined(ESP8266)
// BearSSL's trust anchors must outlive the connection
static BearSSL::X509List trusted_ca{SKETCH_DB_CA};
#endif

// --------------------------------------------------------------------------------

static void info_callback(void *, const tdsl::tds_info_token & token) noexcept {
    Serial.printf("%c: [%u] --> ", (token.is_info() ? 'I' : 'E'),
                  static_cast<unsigned int>(token.number));
    // The message text is UTF-16.
    for (char16_t c : token.msgtext) {
        Serial.print(static_cast<char>(c));
    }
    Serial.println();
}

// --------------------------------------------------------------------------------

static void row_callback(void *, const tdsl::tds_colmetadata_token &,
                         const tdsl::tdsl_row & row) {
    Serial.printf("row: %d\n", static_cast<int>(row [0].as<tdsl::int32_t>()));
}

// --------------------------------------------------------------------------------

static void wifi_setup() {
    Serial.println("... connecting to the WiFi network ...");
    WiFi.mode(WIFI_STA);
    WiFi.begin(SKETCH_WIFI_SSID, SKETCH_WIFI_PASSWORD);
    while (not(WiFi.status() == WL_CONNECTED)) {
        Serial.println("... waiting for WiFi connection ...");
        delay(1000);
    }
    Serial.print("... connected, IP address is: ");
    Serial.println(WiFi.localIP());

    // Checking a certificate needs the current time
    Serial.println("... setting the clock (NTP) ...");
    configTime(0, 0, "pool.ntp.org");
    while (time(nullptr) < 1700000000) {
        delay(500);
    }
}

// --------------------------------------------------------------------------------

static bool tdslite_setup() {
    Serial.println("... connecting to the database ...");

    // The TLS client: trust the server's CA. The certificate must list
    // the host name given to connect().
    auto & tls = driver.network().client();
#if defined(ESP32)
    tls.setCACert(SKETCH_DB_CA);
    // Optional: tell the server that this is TDS 8.0 (ALPN)
    static const char * alpn [] = {"tds/8.0", nullptr};
    tls.setAlpnProtocols(alpn);
    // The ESP32 core puts up to 4096 bytes into a TLS record: the default
    driver.network().set_tls_client(true);
#elif defined(ESP8266)
    tls.setTrustAnchors(&trusted_ca);
    // BearSSL puts at most 512 bytes into a TLS record by default; a TDS
    // packet must fit into one
    tls.setBufferSizes(16384, SKETCH_TDSL_PACKET_SIZE);
    driver.network().set_tls_client(true, SKETCH_TDSL_PACKET_SIZE);
#endif

    decltype(driver)::connection_parameters params;
    params.server_name         = SKETCH_DB_HOSTNAME;
    params.port                = SKETCH_DB_PORT;
    params.user_name           = SKETCH_DB_USERNAME;
    params.password            = SKETCH_DB_PASSWORD;
    params.client_name         = "esp";
    params.app_name            = "sketch";
    params.db_name             = SKETCH_DB_NAME;
    params.packet_size         = {SKETCH_TDSL_PACKET_SIZE};
    params.conn_retry_count    = 5;
    params.conn_retry_delay_ms = 2000;

    driver.set_info_callback(info_callback);

    const auto cr = driver.connect(params);
    if (not(decltype(driver)::e_driver_error_code::success == cr)) {
        // e.g. the certificate is not trusted, or doesn't list the host name
        Serial.printf("... database connection failed, error code %d ...\n",
                      static_cast<int>(cr));
        return false;
    }

    // 1 if the server sees the connection as encrypted
    const auto qr = driver.execute_query(
        "SELECT CAST(CASE WHEN encrypt_option = 'TRUE' THEN 1 ELSE 0 END AS INT) "
        "FROM sys.dm_exec_connections WHERE session_id = @@SPID",
        row_callback);
    return static_cast<bool>(qr);
}

// --------------------------------------------------------------------------------

void setup() {
    Serial.begin(115200);
    delay(100);

    wifi_setup();

    if (not tdslite_setup()) {
        Serial.println("... setup failed ...");
        for (;;) {
            delay(1000);
        }
    }
    Serial.println("--- setup finished ---");
}

// --------------------------------------------------------------------------------

void loop() {
    const auto qr = driver.execute_query("SELECT v FROM (VALUES (1), (2), (3)) AS t(v)",
                                         row_callback);
    if (qr) {
        Serial.printf(">> row count [%u] <<\n", static_cast<unsigned int>(qr.affected_rows));
    }
    else if (qr.network_error) {
        Serial.println("... connection lost, reconnecting ...");
        tdslite_setup();
    }
    delay(10000);
}
