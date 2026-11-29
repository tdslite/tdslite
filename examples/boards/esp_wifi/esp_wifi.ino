/**
 * ____________________________________________________
 * Board-specific tdslite example for ESP32 and ESP8266
 * boards (WiFi).
 *
 * Connects to a WiFi network and a SQL Server, then
 * inserts a row with a parameterized query and reads
 * the rows back, periodically.
 *
 * @file   esp_wifi.ino
 * @author mkg <hello@mkg.dev>
 * @date   29.11.2026
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#if defined(ESP32)
#include <WiFi.h>
#elif defined(ESP8266)
#include <ESP8266WiFi.h>
#else
#error "This example is for ESP32 and ESP8266 boards."
#endif

#include <tdslite.h>

// --------------------------------------------------------------------------------
// Sketch options
// --------------------------------------------------------------------------------

#define SKETCH_TDSL_NETBUF_SIZE  512 * 16       // tdslite network buffer size
#define SKETCH_TDSL_PACKET_SIZE  1400           // tds PDU size
#define SKETCH_WIFI_SSID         "<>"           // put your SSID (i.e. wifi name) here
#define SKETCH_WIFI_PASSWORD     "<>"           // wifi password
#define SKETCH_DB_IP_OR_HOSTNAME "192.168.1.27" // database server IP
#define SKETCH_DB_NAME           "master"       // database to connect
#define SKETCH_DB_PORT           1433           // port number
#define SKETCH_DB_USERNAME       "sa"           // database user
#define SKETCH_DB_PASSWORD       "<>"           // database user's password

// --------------------------------------------------------------------------------
// tdslite
// --------------------------------------------------------------------------------

/**
 * The network buffer.
 *
 * The library will use this buffer for network I/O.
 * A query, and each row of a result set must fit
 * into this buffer.
 */
tdsl::uint8_t net_buf [SKETCH_TDSL_NETBUF_SIZE] = {};

/**
 * The tdslite driver object.
 *
 * tdsl::arduino_driver works with any client type that
 * is compatible with Arduino's EthernetClient interface,
 * including the WiFiClient.
 */
tdsl::arduino_driver<WiFiClient> driver{net_buf};

// --------------------------------------------------------------------------------

/**
 * Prints INFO/ERROR messages from SQL server to the serial output.
 *
 * @param [in] token INFO/ERROR token
 */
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

/**
 * Handle row data coming from tdsl driver. The function
 * is called once for each row in the result set.
 *
 * @param [in] row Row information
 */
static void row_callback(void *, const tdsl::tds_colmetadata_token &,
                         const tdsl::tdsl_row & row) {
    // The types must match the column types of the table:
    // `a` is an int, and `b` is a varchar.
    const auto a = row [0].as<tdsl::int32_t>();
    const auto b = row [1].as<tdsl::char_view>();
    // (the string is not null-terminated)
    Serial.printf("row: %d %.*s\n", static_cast<int>(a), static_cast<int>(b.size()), b.data());
}

// --------------------------------------------------------------------------------

/**
 * Connect to the WiFi network
 */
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
}

// --------------------------------------------------------------------------------

/**
 * Connect to the database server, and create
 * the example table
 *
 * @return true if successful
 */
static bool tdslite_setup() {
    Serial.println("... connecting to the database ...");

    decltype(driver)::connection_parameters params;
    // Server's hostname or IP address.
    params.server_name         = SKETCH_DB_IP_OR_HOSTNAME;
    // SQL server port number
    params.port                = SKETCH_DB_PORT;
    // Login user
    params.user_name           = SKETCH_DB_USERNAME;
    // Login user password
    params.password            = SKETCH_DB_PASSWORD;
    // Client name(optional)
    params.client_name         = "esp";
    // App name(optional)
    params.app_name            = "sketch";
    // Database name(optional)
    params.db_name             = SKETCH_DB_NAME;
    // TDS packet size
    params.packet_size         = {SKETCH_TDSL_PACKET_SIZE};
    // How many times the driver should attempt to connect to the server
    params.conn_retry_count    = 5;
    // Delay between each connection attempt (milliseconds)
    params.conn_retry_delay_ms = 2000;

    // The info callback receives the messages (including
    // the error messages) that the server sends.
    driver.set_info_callback(info_callback);

    const auto cr = driver.connect(params);
    if (not(decltype(driver)::e_driver_error_code::success == cr)) {
        Serial.printf("... database connection failed, error code %d ...\n",
                      static_cast<int>(cr));
        return false;
    }

    // A temporary table, which lives until the connection is closed.
    const auto qr = driver.execute_query("CREATE TABLE #example_table(a int, b varchar(32));");
    if (not qr) {
        Serial.println("... could not create the example table ...");
        return false;
    }
    return true;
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

/**
 * The loop function inserts a row with a parameterized
 * query on every second, and reads the rows back on
 * every tenth second.
 */
void loop() {
    static int loop_counter = {0};

    // Insert a row. The parameters are named @p0, @p1, ...
    // in the order they are given.
    tdsl::sql_parameter_int a{loop_counter};
    tdsl::sql_parameter_varchar b{"hello from esp"};
    tdsl::sql_parameter_binding params []{a, b};
    const auto ir = driver.execute_rpc(
        tdsl::string_view{"INSERT INTO #example_table VALUES(@p0, @p1)"}, params);
    if (not ir) {
        Serial.printf("... insert failed, error code %d ...\n", static_cast<int>(ir.error()));
    }

    // Read the rows on every tenth loop.
    if (0 == (loop_counter % 10)) {
        const auto qr = driver.execute_query("SELECT a, b FROM #example_table", row_callback);
        if (qr) {
            Serial.printf(">> row count [%u] <<\n", static_cast<unsigned int>(qr.affected_rows));
        }
        else if (qr.network_error) {
            // The connection is lost. Reconnecting starts a new
            // session, so the temporary table must be created again.
            Serial.println("... connection lost, reconnecting ...");
            tdslite_setup();
        }
    }

    loop_counter++;
    delay(1000);
}
