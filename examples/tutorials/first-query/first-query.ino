/**
 * ____________________________________________________
 * The sketch of the "Your first query on Arduino" tutorial
 * (docs/tutorials/arduino.md).
 *
 * Board: Arduino Uno (or Mega, Nano...) with a W5100/W5500
 *        Ethernet shield.
 *
 * The --8<-- lines mark the parts that the tutorial shows.
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

// --8<-- [start:full]
// --8<-- [start:includes]
#include <Ethernet.h>
#include <tdslite.h>
// --8<-- [end:includes]

// --8<-- [start:driver]
// The buffer that tdslite uses to send and receive data
tdsl::uint8_t net_buf [768] = {};

// The driver, talking over the Ethernet shield
tdsl::arduino_driver<EthernetClient> driver{net_buf};
// --8<-- [end:driver]

// --8<-- [start:row_callback]
// Called once for each row of a result set
static void print_row(void *, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
    const auto name = row [1].as<tdsl::char_view>();
    Serial.print(row [0].as<tdsl::int32_t>());
    Serial.print(F(": "));
    Serial.write(name.data(), name.size());
    Serial.println();
}
// --8<-- [end:row_callback]

// --8<-- [start:halt]
static void halt(const __FlashStringHelper * why) {
    Serial.println(why);
    while (true) {
        delay(1000);
    }
}
// --8<-- [end:halt]

void setup() {
    // --8<-- [start:network]
    Serial.begin(115200);
    while (!Serial) {
    }

    // Change the IP address to a free one in your network
    byte mac [] = {0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xED};
    Ethernet.begin(mac, IPAddress(192, 168, 1, 50));
    if (Ethernet.hardwareStatus() == EthernetNoHardware) {
        halt(F("No Ethernet shield found"));
    }
    // --8<-- [end:network]

    // --8<-- [start:connect]
    // TDSL_PMEMSTR keeps the strings in flash, which saves RAM
    decltype(driver)::progmem_connection_parameters params;
    params.server_name = TDSL_PMEMSTR("192.168.1.10"); // your computer's IP address
    params.port        = 1433;
    params.user_name   = TDSL_PMEMSTR("sa");
    params.password    = TDSL_PMEMSTR("Tutorial-Passw0rd");
    params.packet_size = 512;

    Serial.println(F("Connecting..."));
    if (not(driver.connect(params) == decltype(driver)::e_driver_error_code::success)) {
        halt(F("Could not connect to SQL Server"));
    }
    Serial.println(F("Connected"));
    // --8<-- [end:connect]

    // --8<-- [start:create]
    // A table whose name starts with # is temporary: SQL Server drops it
    // when the connection closes
    driver.execute_query(TDSL_PMEMSTR("CREATE TABLE #fruits(id INT, name VARCHAR(16))"));
    driver.execute_query(
        TDSL_PMEMSTR("INSERT INTO #fruits VALUES (1, 'apple'), (2, 'banana'), (3, 'cherry')"));
    // --8<-- [end:create]
}

void loop() {
    // --8<-- [start:select]
    const auto result =
        driver.execute_query(TDSL_PMEMSTR("SELECT id, name FROM #fruits"), print_row);
    Serial.print(result.affected_rows);
    Serial.println(F(" row(s)"));
    // --8<-- [end:select]
    delay(10000);
}
// --8<-- [end:full]
