# Examples

Complete programs in the [examples](https://github.com/tdslite/tdslite/tree/main/examples) folder of the repository. CI builds the board, ESP-IDF and desktop examples on every pull request.

## Arduino

In the Arduino IDE, they're under **File → Examples → tdslite** once the library is installed. Written for an Arduino Uno with an Ethernet shield.

| Example                                                                                                                      | Shows                                    |
| ---------------------------------------------------------------------------------------------------------------------------- | ---------------------------------------- |
| [01 - Initialize library](https://github.com/tdslite/tdslite/tree/main/examples/arduino/01-initialize-library)               | Every connection parameter, explained    |
| [02 - CRUD with tdslite](https://github.com/tdslite/tdslite/tree/main/examples/arduino/02-create-insert-select-delete)       | Create, read, update and delete          |
| [03 - Read rows from table](https://github.com/tdslite/tdslite/tree/main/examples/arduino/03-select-rows)                    | Reading a result set with a row callback |
| [04 - Read info/error messages](https://github.com/tdslite/tdslite/tree/main/examples/arduino/04-info-callback)              | The info callback                        |
| [05 - Execute query with parameters](https://github.com/tdslite/tdslite/tree/main/examples/arduino/05-query-with-parameters) | `execute_rpc` with bound parameters      |
| [06 - Custom memory allocator functions](https://github.com/tdslite/tdslite/tree/main/examples/arduino/06-custom-malloc)     | Your own malloc and free                 |

## Boards

| Example                                                                                                    | Board                   | Shows                                                  |
| ---------------------------------------------------------------------------------------------------------- | ----------------------- | ------------------------------------------------------ |
| [esp_wifi](https://github.com/tdslite/tdslite/blob/main/examples/boards/esp_wifi/esp_wifi.ino)             | ESP32, ESP8266          | `WiFiClient`, parameterized inserts, reading rows back |
| [esp_wifi_tls](https://github.com/tdslite/tdslite/blob/main/examples/boards/esp_wifi_tls/esp_wifi_tls.ino) | ESP32, ESP8266          | `WiFiClientSecure`, TDS 8.0 strict mode                |
| [uno_wifi_r2](https://github.com/tdslite/tdslite/blob/main/examples/boards/uno_wifi_r2/uno_wifi_r2.ino)    | Arduino Uno WiFi Rev. 2 | WiFiNINA, insert and select                            |

## Projects

Complete projects for the ESP32 and the ESP8266, each with a sketch, `setup.sql` and `queries.sql`. Their guides are under [Projects](https://tdslite.github.io/tdslite/latest/latest/how-to/projects/index.md).

| Example                                                                                           | Libraries       | Shows                                                                |
| ------------------------------------------------------------------------------------------------- | --------------- | -------------------------------------------------------------------- |
| [mqtt_sql_bridge](https://github.com/tdslite/tdslite/tree/main/examples/projects/mqtt_sql_bridge) | PubSubClient    | Storing MQTT messages; reading JSON payloads in SQL                  |
| [weather_station](https://github.com/tdslite/tdslite/tree/main/examples/projects/weather_station) | Adafruit BME280 | Deep sleep between readings; checks in a stored procedure            |
| [rfid_attendance](https://github.com/tdslite/tdslite/tree/main/examples/projects/rfid_attendance) | MFRC522         | A lookup and a log in one call; reading `bit`, `nvarchar` and `NULL` |
| [energy_monitor](https://github.com/tdslite/tdslite/tree/main/examples/projects/energy_monitor)   | PZEM-004T-v30   | Readings every 10 seconds; consumption reports with window functions |

## ESP-IDF

| Example                                                                                      | Shows                                                                    |
| -------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------ |
| [esp-idf/query](https://github.com/tdslite/tdslite/tree/main/examples/esp-idf/query)         | `socket_driver` over Wi-Fi or Ethernet, settings in `menuconfig`         |
| [esp-idf/query-tls](https://github.com/tdslite/tdslite/tree/main/examples/esp-idf/query-tls) | `esp_tls_driver`, an embedded CA certificate, SNTP for certificate dates |

CI builds both with ESP-IDF 5.3 and the latest ESP-IDF, for ESP32, ESP32-C3 and ESP32-S3, and runs an end-to-end test in QEMU.

## Desktop

| Example                                                                                      | Shows                                                                            |
| -------------------------------------------------------------------------------------------- | -------------------------------------------------------------------------------- |
| [minimal-sql-shell](https://github.com/tdslite/tdslite/tree/main/examples/minimal-sql-shell) | An interactive SQL shell over the Boost.ASIO backend, printing results as tables |

Build tdslite's CMake project (see [the contributing guide](https://github.com/tdslite/tdslite/blob/main/CONTRIBUTING.md)) and run `./build/bin/tdslite.examples.minimal`.
