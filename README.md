<p align="center">
  <img width="600" height="213" src="./extras/markdown-assets/img/banner.png" alt="tdslite banner">
</p>

----
<p align="center">
<a href="https://www.arduino.cc/reference/en/libraries/tdslite/"><img src="https://www.ardu-badge.com/badge/tdslite.svg" alt="Arduino Library Index" /></a> <a href="https://registry.platformio.org/libraries/mustafakemalgilor/tdslite"><img src="https://badges.registry.platformio.org/packages/mustafakemalgilor/library/tdslite.svg" alt="PlatformIO Registry" /></a> <a href="https://github.com/tdslite/tdslite/actions/workflows/pipeline.yml"><img src="https://github.com/tdslite/tdslite/actions/workflows/pipeline.yml/badge.svg"></a> <img src="https://img.shields.io/github/v/release/tdslite/tdslite?include_prereleases"/> <a href="https://opensource.org/licenses/MIT"><img src="https://img.shields.io/badge/license-MIT-blue.svg"/></a>
</p>
<p align="center">
    <i>Lightweight</i>, platform independent Microsoft SQL Server (MSSQL) connector (MS-TDS implementation) written in pure C++11 that can work with just <strong>2kB</strong> of SRAM!
<br />
</p>

----

Built around C++'s `zero cost / only pay for what you use` mantra. The implementation is based on Microsoft's `MS-TDS: Tabular Data Stream Protocol` technical specification (revision number 33).

----

**Contents:** [Key features](#key-features) · [What is supported](#what-is-supported) · [Installing](#installing-the-library) · [Quick start](#quick-start) · [Queries with parameters](#queries-with-parameters) · [Handling errors](#handling-errors) · [Memory usage](#memory-usage) · [Examples](#examples) · [The design](#the-design) · [Tested hardware](#tested-hardware) · [Troubleshooting](#troubleshooting)

----

## Key features

- Pure C++11, header-only library
- *Zero* external dependencies
- Dead simple, intuitive API
- Permissive open-source license (MIT)
- Suitable for embedded development
- Low memory footprint
- Decoupled networking design that can be easily extended
- Callback based design that reduces the memory consumption
- Supports networking interfaces that implement Arduino's `EthernetClient`, and BSD sockets.

----

## What is supported

| | |
|---|---|
| **SQL Server versions** | The integration tests run against SQL Server 2017, 2019 and 2022 on every pull request. |
| **C++ standard** | C++11 or newer. The unit tests are also compiled in C++14, C++17 and C++20 modes. |
| **Authentication** | SQL Server authentication (user name and password). Windows (integrated) authentication is not implemented. |
| **Encryption** | TLS in TDS 8.0 "strict" mode, with the Boost.ASIO and the ESP-IDF TLS networking implementations, or with an Arduino TLS client such as `WiFiClientSecure` (see [TLS](#tls-tds-80-strict-mode)). The other implementations send the login and all the data unencrypted, so use them on networks you trust. A server that forces encryption rejects an unencrypted connection (`connect` returns `login_failed`). |
| **Protocol** | tdslite logs in as a TDS 7.1 client. |
| **Queries** | SQL batches with `driver.execute_query(...)`, and parameterized queries (`sp_executesql`) with `driver.execute_rpc(...)`. |
| **Result sets** | Rows are delivered one by one to a callback function, so a result set can be much larger than the network buffer. Each row must fit into the network buffer, see [Memory usage](#memory-usage). |

### Reading column values

A field of a row is read with `row[i].as<T>()`. For integer and floating point types, `T` must have the same size as the column: a narrower column, or a `NULL`, reads as zero. Use `row[i].is_null()` to tell a `NULL` from a zero or an empty value.

| SQL type | Read as |
|---|---|
| `bit` | `as<bool>()` |
| `tinyint` | `as<tdsl::uint8_t>()` |
| `smallint` | `as<tdsl::int16_t>()` |
| `int` | `as<tdsl::int32_t>()` |
| `bigint` | `as<tdsl::int64_t>()` |
| `real` | `as<float>()` |
| `float` | `as<double>()`, on platforms where `double` is 8 bytes |
| `char`, `varchar`, `text` | `as<tdsl::char_view>()`. The view is not null-terminated, use its `data()` and `size()`. |
| `nchar`, `nvarchar`, `ntext` | `as<tdsl::u16le_view>()`, a view of UTF-16 code units |
| `money`, `smallmoney` | `as<tdsl::sql_money>()`, which has `integer()`, `fraction()` (four decimal digits) and `raw()` |
| `binary`, `varbinary`, `image`, `uniqueidentifier`, `timestamp` | the field itself is a view of the raw bytes (`data()`, `size_bytes()`) |

Because tdslite is a TDS 7.1 client, SQL Server converts the newer types before sending them:

- `date`, `time`, `datetime2` and `datetimeoffset` arrive as `nvarchar` strings (e.g. `2020-01-02 03:04:05.0000000`).
- `varchar(max)`, `nvarchar(max)` and `xml` arrive as `text`, `ntext` and `ntext`; `varbinary(max)` arrives as `image`.

`sql_variant` columns are not supported: the query result reports `response_error`.

### Query parameters

`execute_rpc` accepts the following parameter types:

| SQL type | Parameter type |
|---|---|
| `bit` | `tdsl::sql_parameter_bit` |
| `tinyint` | `tdsl::sql_parameter_tinyint` |
| `smallint` | `tdsl::sql_parameter_smallint` |
| `int` | `tdsl::sql_parameter_int` |
| `bigint` | `tdsl::sql_parameter_bigint` |
| `real` | `tdsl::sql_parameter_float4` |
| `char`, `varchar` | `tdsl::sql_parameter_char`, `tdsl::sql_parameter_varchar` |
| `nchar`, `nvarchar` | `tdsl::sql_parameter_nchar`, `tdsl::sql_parameter_nvarchar` |
| `binary`, `varbinary` | `tdsl::sql_parameter_binary`, `tdsl::sql_parameter_varbinary` |
| `uniqueidentifier` | `tdsl::sql_parameter_guid` |

`float` (8 bytes), `decimal`, `numeric`, `money` and the date/time types cannot be bound as parameters yet.

----

## Installing the library

### ... via the Arduino IDE library manager

Just search for `tdslite`, and install it.

Also, take a look at the [ardu-badge](https://www.ardu-badge.com/tdslite) page for a detailed installation guide.

### ... via PlatformIO

```bash
pio pkg install --library "mustafakemalgilor/tdslite"
```

See [the official PlatformIO registry page](https://registry.platformio.org/libraries/tdslite/tdslite/installation) for details.

### ... via the Arduino IDE, manually

Download the `tdslite-<version>.zip` from the [releases](https://github.com/tdslite/tdslite/releases) page, then `Sketch -> Include Library -> Add .ZIP Library...` and select the downloaded file.

### ... via the ESP-IDF Component Manager

```bash
idf.py add-dependency "tdslite/tdslite"
```

Then use the [BSD sockets](#bsd-sockets) networking implementation (`tdsl::socket_driver`), or `tdsl::esp_tls_driver` for an encrypted connection (see [TLS](#esp-idf)). See [examples/esp-idf/query](https://github.com/tdslite/tdslite/tree/main/examples/esp-idf/query) for a complete project that connects over Wi-Fi or Ethernet, and [examples/esp-idf/query-tls](https://github.com/tdslite/tdslite/tree/main/examples/esp-idf/query-tls) for the same over TLS. ESP-IDF 5.0 or newer is required; CI builds the example with ESP-IDF 5.3 and the latest ESP-IDF, for ESP32, ESP32-C3 and ESP32-S3, and runs an end-to-end test in QEMU.

----

## Quick start

Connect to a server, run a query and read the rows:

```c++
#include <Ethernet.h>
#include <tdslite.h>

// The buffer that the library will use for network I/O
tdsl::uint8_t net_buf [768] = {};
tdsl::arduino_driver<EthernetClient> driver{net_buf};

// Invoked once for each row in the result set
static void row_callback(void *, const tdsl::tds_colmetadata_token &,
                         const tdsl::tdsl_row & row) {
    const auto name = row [0].as<tdsl::char_view>();
    Serial.write(name.data(), name.size());
    Serial.print(' ');
    Serial.println(row [1].as<tdsl::int32_t>());
}

void setup() {
    Serial.begin(115200);

    byte mac [] = {0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xEE};
    Ethernet.begin(mac, IPAddress(192, 168, 1, 244));

    // Connection parameters are stored in program memory to save SRAM
    decltype(driver)::progmem_connection_parameters params;
    params.server_name = TDSL_PMEMSTR("192.168.1.22");
    params.port        = 1433;
    params.user_name   = TDSL_PMEMSTR("sa");
    params.password    = TDSL_PMEMSTR("<your-password>");
    params.db_name     = TDSL_PMEMSTR("master");
    params.packet_size = {512};

    if (not(decltype(driver)::e_driver_error_code::success == driver.connect(params))) {
        Serial.println(F("Database connection failed!"));
        while (true) {
            delay(1000);
        }
    }

    driver.execute_query(TDSL_PMEMSTR("CREATE TABLE #example_table(a varchar(12), b int);"));
    driver.execute_query(TDSL_PMEMSTR("INSERT INTO #example_table VALUES('test', 1)"));
}

void loop() {
    auto result = driver.execute_query(TDSL_PMEMSTR("SELECT * FROM #example_table"), row_callback);
    Serial.println(result.affected_rows);
    delay(10000);
}
```

See [the examples](#examples) below for complete, commented sketches.

----

## Queries with parameters

Parameters are named `@p0`, `@p1`, ... in the order they are given:

```c++
tdsl::sql_parameter_varchar a{"test"};
tdsl::sql_parameter_int b{1};
tdsl::sql_parameter_binding params []{a, b};

auto result = driver.execute_rpc(
    TDSL_PMEMSTR("SELECT * FROM #example_table WHERE a = @p0 AND b = @p1"), params,
    tdsl::rpc_mode::executesql, row_callback);

if (result) {
    Serial.println(result.get()); // number of rows
}
```

`execute_rpc` returns the number of rows on success, and a `tdsl::detail::e_rpc_error_code` (`result.error()`) on failure. The query text is limited to 4000 characters. Unlike `execute_query`, `execute_rpc` does not accept a plain string literal: wrap it with `TDSL_PMEMSTR(...)` or `tdsl::string_view{...}`.

----

## Handling errors

The result of `execute_query` converts to `false` when the query failed, and tells why:

```c++
driver.set_info_callback(info_callback);

auto result = driver.execute_query(TDSL_PMEMSTR("SELECT * FROM #example_table"), row_callback);

if (not result) {
    if (result.request_too_large) {
        // The query does not fit into the network buffer. Nothing was sent.
    } else if (result.network_error) {
        // The connection is lost. Call driver.connect(...) again.
    } else if (result.response_error) {
        // The response could not be processed (e.g. unsupported column
        // type, out of memory). The result set might be incomplete.
    } else {
        // The server reported an error. The message was delivered to
        // the info callback.
    }
}
```

The messages that the server sends (e.g. `Invalid object name 'no_such_table'.`) are delivered to the info callback:

```c++
// Invoked for every info/error message that the server sends
static void info_callback(void *, const tdsl::tds_info_token & token) noexcept {
    Serial.print(token.is_error() ? F("error ") : F("info "));
    Serial.print(token.number);
    Serial.print(F(": "));
    for (char16_t c : token.msgtext) {
        Serial.print(static_cast<char>(c));
    }
    Serial.println();
}
```

The connection stays usable after an error that is reported by the server. `driver.connect(...)` can be called again on the same driver object to reconnect; it starts a new session, so temporary tables of the previous session are gone.

----

## Memory usage

tdslite uses the network buffer that you give to the driver for both sending and receiving, and allocates the column and field descriptors of a result set from the heap (`malloc`/`free` by default, see the [custom memory allocator example](https://github.com/tdslite/tdslite/tree/main/examples/arduino/06-custom-malloc)).

The size of the network buffer determines two things:

- **The longest query.** Queries are sent as UTF-16, so every character takes two bytes: `execute_query` can send a query of at most *(buffer size - 8) / 2* characters, since 8 bytes are kept for the packet header (380 characters with a 768 byte buffer; 11 fewer on a TLS connection, which adds a 22-byte header to each query). A longer query is not sent, and the result reports `request_too_large`.
- **The largest row.** Every row of a result set must fit into the network buffer. For example, a row with a single `varchar` field of 760 characters can be read with a 768 byte buffer, but one of 800 characters cannot. A row that does not fit ends the query with `network_error`, and the driver must be reconnected.

The number of rows does not matter: a 500 row result set can be read through a 256 byte buffer.

Some numbers for the Arduino Uno (ATmega328P, 2 kB of SRAM):

| Sketch | Network buffer | Packet size | RAM | Flash |
|---|---|---|---|---|
| The [quick start](#quick-start) sketch above, with the Ethernet library (2.0.2) | 768 bytes | 512 | 1236 bytes used by global variables, out of 2048 | 23296 bytes |
| The [simulation test firmware](https://github.com/tdslite/tdslite/tree/main/tests/simulation/avr), which runs queries, parameterized queries and multi-packet result sets on a simulated Uno | 640 bytes | 512 | 501 bytes free while running | 25848 bytes |

The `packet_size` connection parameter must be between 512 and 32767.

----

## Examples

Take a look at the examples below to get your hands dirty!

- [01 - Initialize library](https://github.com/tdslite/tdslite/tree/main/examples/arduino/01-initialize-library): how to initialize the library.
- [02 - CRUD with tdslite](https://github.com/tdslite/tdslite/tree/main/examples/arduino/02-create-insert-select-delete): the four basic operations: create, read, update, delete.
- [03 - Read rows from table](https://github.com/tdslite/tdslite/tree/main/examples/arduino/03-select-rows): retrieve a result set with a query (a.k.a. `SELECT`ing rows).
- [04 - Read info/error messages](https://github.com/tdslite/tdslite/tree/main/examples/arduino/04-info-callback): use the info callback to read info/error messages sent by the server.
- [05 - Execute query with parameters](https://github.com/tdslite/tdslite/tree/main/examples/arduino/05-query-with-parameters): use and bind parameters in queries.
- [06 - Custom memory allocator functions](https://github.com/tdslite/tdslite/tree/main/examples/arduino/06-custom-malloc): set user-defined malloc/free functions for tdslite's memory allocation.
- [ESP32 / ESP8266 (WiFi)](https://github.com/tdslite/tdslite/blob/main/examples/boards/esp_wifi/esp_wifi.ino): connects over WiFi with `WiFiClient`, inserts rows with a parameterized query and reads them back.
- [ESP32 / ESP8266 (WiFi, TLS)](https://github.com/tdslite/tdslite/blob/main/examples/boards/esp_wifi_tls/esp_wifi_tls.ino): connects over WiFi with `WiFiClientSecure`, in TDS 8.0 strict mode (see [TLS](#tls-tds-80-strict-mode)).
- [Arduino Uno WiFi rev.2](https://github.com/tdslite/tdslite/blob/main/examples/boards/uno_wifi_r2/uno_wifi_r2.ino): uses WiFiNINA & tdslite to perform INSERT & SELECT.
- [minimal-sql-shell](https://github.com/tdslite/tdslite/tree/main/examples/minimal-sql-shell): a desktop playground to try SQL commands. Build the project (see [the contributing guide](https://github.com/tdslite/tdslite/blob/main/CONTRIBUTING.md)) and run the `./build/bin/tdslite.examples.minimal` executable.

----

## The goal

The main design goal of the project is to enable a wide variety of constrained devices (e.g. embedded, IoT) to talk to a TDS server (e.g. Microsoft SQL Server). The aim is not to implement the TDS standard down to every single letter. Most of the use cases do not require many legacy features that the TDS standard carries along, so the remaining feature set that TDS offers will be implemented on an `as-needed` basis, rather than being implemented upfront.

`tdslite` is not tied to any particular architecture, platform or environment. It is a self-contained library with no external dependencies, and it does not rely on the C++ standard library to function. Instead, the needed functionality from the C++ standard library is implemented from scratch (e.g., type_traits, span). The only things used from the toolchain are a few basic C headers (e.g. `stdint.h`, `stddef.h`, `string.h`, `stdlib.h`). Therefore, the only requirement to use this library is **to have a decent, C++11 compliant compiler**.

----

## The design

`tdslite` is made from two main parts: the `tdslite` library, and the networking implementation. They're located in the [`src/tdslite`](https://github.com/tdslite/tdslite/tree/main/src/tdslite) and [`src/tdslite-net`](https://github.com/tdslite/tdslite/tree/main/src/tdslite-net) folders respectively.

The main user-facing class of `tdslite` is the `tdsl::driver<T>` class, where the `T` is the networking implementation of choice. `tdslite` does not depend on any concrete networking implementation and can work with anything that satisfies the constraints defined in the [network_io_contract](https://github.com/tdslite/tdslite/blob/main/src/tdslite-net/base/network_io_contract.hpp) class.

The `tdslite-net` library provides three such networking implementations: one based on `Boost.ASIO` (tdslite-net-asio), one compatible with the `Arduino EthernetClient` interface (tdslite-net-arduino), and one based on BSD sockets (tdslite-net-socket, see [below](#bsd-sockets)). ASIO-based networking implementation is used for the integration tests and the [example `sql shell` application](https://github.com/tdslite/tdslite/blob/main/examples/minimal-sql-shell/minimal.cpp). `tdslite-net-arduino` can work with anything that implements the `EthernetClient` interface (e.g. EthernetClient, WiFiClient):

```c++
#include <Ethernet.h>
#include <WiFi.h>
#include <tdslite.h>

tdsl::uint8_t net_buf [768] = {};

/* You can use the arduino_driver with EthernetClient: */
tdsl::arduino_driver<EthernetClient> driver_e{net_buf};

/* ... or with WiFiClient: ... */
tdsl::arduino_driver<WiFiClient> driver_w{net_buf};

/* ... or, even with your own, custom type that implements the EthernetClient interface: */
struct my_client {
    int connect(const char * host, unsigned short port);
    bool connected();
    int available();
    void flush();
    void stop();
    tdsl::size_t write(const unsigned char * buf, tdsl::size_t len);
    int read(unsigned char * buf, unsigned long amount);
    /* The two below are only needed when debug printing is enabled (TDSL_DEBUG_PRINT_ENABLED) */
    tdsl::uint16_t remotePort();
    IPAddress remoteIP();
};
/* use your own custom type */
tdsl::arduino_driver<my_client> driver_c{net_buf};
```

### BSD sockets

`tdslite-net-socket` is written against the BSD sockets API, so it is meant for platforms such as Linux, macOS, ESP-IDF (lwIP), Zephyr (with `CONFIG_POSIX_API`) and FreeRTOS with lwIP. It is tested on Linux; the other platforms are not yet covered by CI. It is header-only, so there is nothing to link:

```c++
#include <tdslite-net/socket/tdsl_netimpl_socket.hpp>

tdsl::uint8_t net_buf [2048] = {};
tdsl::socket_driver driver{net_buf};

/* Optional: timeout for each connection attempt, and for send/receive (milliseconds) */
driver.network().set_socket_timeouts(/*connect_ms=*/10000, /*io_ms=*/30000);
```

The rest of the API is the same as `arduino_driver`. A receive fails with a timeout when no data arrives for `io_ms` milliseconds, and the connection is closed.

### TLS (TDS 8.0 strict mode)

Two networking implementations encrypt the connection with TLS: `tdsl_netimpl_asio_tls` (Boost.ASIO and OpenSSL) and `tdsl_netimpl_esp_tls` (ESP-IDF's esp-tls). Every connection they make is a TDS 8.0 "strict" one: the TLS handshake comes first, and everything after it, the login included, is encrypted. The server's certificate chain and host name are always checked, unless explicitly turned off where that's possible. On Arduino, the [Arduino networking implementation](#arduino) works with a TLS client such as `WiFiClientSecure`.

Server requirements:

- SQL Server 2025, SQL Server 2022 on Windows, or Azure SQL. SQL Server 2022 on Linux does not accept strict connections.
- A TLS certificate configured on the server (`network.tlscert` and `network.tlskey` in `mssql-conf` on Linux). SQL Server's self-generated certificate is not enough for strict mode: the server closes the connection (error 17821 in its log).

A failed TLS connection makes `connect` return `connection_failed`. The network implementation's own `do_connect` gives the reason: `tls_verify_failed` (certificate rejected), `tls_handshake_failed`, `tls_setup_failed` (e.g. the CA certificate can't be read), or, on ESP-IDF, `tls_init_failed` (e.g. not enough heap). On ESP-IDF, `connect` doesn't retry (`conn_retry_count`) after `tls_verify_failed` or `tls_setup_failed`, since another attempt fails the same way.

**Transactions:** on a TLS connection, a transaction must start and end within one query (or one stored procedure), e.g. `BEGIN TRAN; ...; COMMIT;` in a single `execute_query`. tdslite logs in as TDS 7.1, and with that, SQL Server doesn't tell the client the descriptor of a transaction left open, but then requires it in every later request. Every request after `BEGIN TRAN` on its own, `COMMIT` and `ROLLBACK` included, fails with error 3989 ("New request is not allowed to start because it should come with valid transaction descriptor"), until the driver reconnects. Plaintext connections are not affected.

#### Boost.ASIO

Link with the `tdslite.net.asio.tls` CMake target, which exists when CMake finds OpenSSL (`tdslite.net.asio.tls: enabled` in the CMake output). The plain `tdsl_netimpl_asio` stays unencrypted and doesn't need OpenSSL.

tdslite's own CMake project gets OpenSSL (3.3.2) from conan, with its other dependencies: there's nothing to install. Conan builds it from source the first time, which takes a minute or so. It is linked statically, so `tdslite.net.asio.tls` doesn't depend on the system's OpenSSL at run time, and on Linux its symbols aren't exported from the library.

```c++
#include <tdslite/tdslite.hpp>
#include <tdslite-net/asio/tdsl_netimpl_asio_tls.hpp>

tdsl::detail::tdsl_driver<tdsl::net::tdsl_netimpl_asio_tls> driver;

tdsl::net::tdsl_asio_tls_options tls;
tls.ca_file = "/path/to/ca.pem"; // empty: the system's certificate store
driver.network().set_tls_options(tls);
// then driver.connect(...) as usual
```

The certificate is checked against the host name given to `connect`. When connecting by IP address, either the certificate must list that address, or `tls.host_name` must name a host that it lists. `tls.verify = false` turns the checks off, which leaves the connection open to anyone who can sit in the middle.

#### ESP-IDF

`tdsl::esp_tls_driver` works like `tdsl::socket_driver` (the caller supplies the network buffer), with esp-tls underneath. The tdslite component already depends on esp-tls. [examples/esp-idf/query-tls](https://github.com/tdslite/tdslite/tree/main/examples/esp-idf/query-tls) is a complete project.

```c++
#include <tdslite-net/esp-idf/tdsl_netimpl_esp_tls.hpp>

// PEM text of the CA that signed the server's certificate, e.g. embedded
// with EMBED_TXTFILES in the component's CMakeLists.txt
extern const char ca_pem [] asm("_binary_ca_pem_start");

static tdsl::uint8_t net_buf [2048] = {};
static tdsl::esp_tls_driver driver{net_buf};

tdsl::net::tdsl_esp_tls_options tls;
tls.ca_pem = ca_pem;             // or tls.use_crt_bundle = true for public CAs (Azure SQL)
// tls.host_name = "db.example"; // when connecting by IP address to a certificate with host names only
driver.network().set_tls_options(tls);
// then driver.connect(...) as usual
```

ESP-IDF doesn't check a certificate's validity dates by default (`CONFIG_MBEDTLS_HAVE_TIME_DATE=n`): an expired certificate signed by a trusted CA is accepted. To check them, enable `CONFIG_MBEDTLS_HAVE_TIME_DATE` and set the clock before connecting, e.g. via SNTP, as the example does. Otherwise the clock starts in 1970 and every certificate looks not yet valid.

Resources, measured on an ESP32 (in QEMU) with ESP-IDF 5.5's default mbedTLS settings:

- About 30 kB of heap while connected, all of it mbedTLS's: the TLS backend itself allocates nothing. Everything is freed on disconnect.
- About 500 bytes more stack than the plaintext driver. With the default main task stack (3584 bytes), the test firmware has about 1 kB left; give the task that runs tdslite some headroom.
- `CONFIG_MBEDTLS_SSL_OUT_CONTENT_LEN` must be at least the TDS packet size (4096 by default, which is also mbedTLS's default). A TDS packet that doesn't fit into one TLS record is not sent (`do_send` returns `packet_too_large`, and the query reports `network_error`), since SQL Server drops a strict connection when a packet arrives in more than one record.

#### Arduino

`tdsl::arduino_driver` works with a TLS client too, such as `WiFiClientSecure` on ESP32 and ESP8266. The client does the TLS part, including checking the server's certificate, so configure it through `driver.network().client()`. Then tell tdslite that the connection is encrypted with `set_tls_client(true)`: it can't tell by itself, and a strict connection needs different framing after the login.

```c++
tdsl::arduino_driver<WiFiClientSecure> driver{net_buf};

// ESP32
driver.network().client().setCACert(ca_pem);
driver.network().set_tls_client(true);

// ESP8266 (BearSSL)
static BearSSL::X509List trusted_ca{ca_pem};
driver.network().client().setTrustAnchors(&trusted_ca);
driver.network().client().setBufferSizes(16384, 2048); // see below
driver.network().set_tls_client(true, 2048);
// with connection_parameters::packet_size = 2048
```

SQL Server drops a strict connection when a TDS packet arrives in more than one TLS record. tdslite writes each packet with a single `write`, and the client must put that write into one record:

- The ESP32 core's `WiFiClientSecure` puts up to 4096 bytes into a record, which matches tdslite's default TDS packet size (4096) and `set_tls_client`'s default.
- The ESP8266 core's `WiFiClientSecure` (BearSSL) puts at most 512 bytes into a record by default. Raise that with `setBufferSizes(<receive>, <transmit>)` to at least the TDS packet size, or lower the packet size (`connection_parameters::packet_size`, 512 at least).
- Pass the client's limit as `set_tls_client`'s second argument: a larger TDS packet is then refused (the query reports `network_error`, and the connection stays usable) instead of being dropped by the server.

Checking the certificate needs the current time on most boards (e.g. `configTime(...)` with NTP). See the [ESP32 / ESP8266 TLS example](https://github.com/tdslite/tdslite/blob/main/examples/boards/esp_wifi_tls/esp_wifi_tls.ino). The Arduino backend's TLS support is tested in QEMU with an esp-tls client that writes like the ESP32 core's `WiFiClientSecure`, and CI compiles the example with both cores' real clients.

----

## Tested hardware

Before each release, the [verification sketches](https://github.com/tdslite/tdslite/tree/main/tests/sketches) must run stable for at least 3 days straight on the following hardware:

- [Arduino sketch](https://github.com/tdslite/tdslite/blob/main/tests/sketches/arduino/arduino.cpp):
  - Arduino Mega
  - Arduino Nano
  - Arduino Uno
  - Arduino Uno WiFi Rev. 2
  - Arduino Portenta H7
- [ESP sketch](https://github.com/tdslite/tdslite/blob/main/tests/sketches/esp/esp.cpp):
  - NodeMCU-32 (ESP32S)
  - NodeMCU V3 (ESP8266MOD)

We're intending to make this grow larger with more hardware and different kinds of tests. You can donate real hardware or a few bucks in order to make this list grow bigger.

----

## Contributing

See [the contributing guide](https://github.com/tdslite/tdslite/blob/main/CONTRIBUTING.md) for detailed instructions on how to get started with our project, including the development environment, the tests and the release process.

We accept different types of contributions, including some that don't require you to write a single line of code.

----

## Troubleshooting

**`connect` returns `connection_failed`.** The TCP connection could not be established. Check the server address and the port (1433 by default).

**`connect` returns `login_failed`.** Either the user name or the password is wrong (the info callback receives SQL Server error 18456, `Login failed for user ...`), or the server requires encryption and the connection isn't encrypted (see [TLS](#tls-tds-80-strict-mode)).

**A TLS connection fails with `connection_failed`.** Check the SQL Server error log: error 17821 means the server has no certificate configured for strict connections. Otherwise the certificate was rejected: the CA file must contain the CA that signed it, and the host name (or IP address) used to connect must be in the certificate.

**A number reads as zero.** The type given to `as<T>()` is wider than the column. For example, a `smallint` column reads as zero with `as<tdsl::int32_t>()`; use `as<tdsl::int16_t>()`. See [Reading column values](#reading-column-values).

**A string looks garbled, or has a `\0` after every character.** The column is `nchar`/`nvarchar`, which is UTF-16. Read it with `as<tdsl::u16le_view>()` instead of `as<tdsl::char_view>()`.

**The query result reports `request_too_large`.** The query does not fit into the network buffer. Shorten the query or enlarge the buffer, see [Memory usage](#memory-usage).

**The query result reports `network_error` while reading a result set.** Either the connection is lost, or a row is larger than the network buffer. Reconnect with `driver.connect(...)`.

**The query result reports `response_error`.** The response could not be processed: it has a column of an unsupported type (e.g. `sql_variant`), or there is not enough memory.

**My ethernet library is not supported. What can I do?** Most of the mainstream third-party ethernet libraries are compatible with the `EthernetClient` interface. For the ethernet libraries that are not compatible with it, you may:

- a) roll your own wrapper class (see [The design](#the-design))
- b) suggest the third-party library author to implement a compatible interface
- c) suggest tdslite inclusion

The option `c` may be feasible if it's a widely adopted Ethernet library.

----

Built with ❤︎ by [mkg](https://www.twitter.com/mgilor) and <a href="https://github.com/tdslite/tdslite/graphs/contributors"><img src="https://img.shields.io/github/contributors/tdslite/tdslite?color=green&label=the%20contributors"> </a>
