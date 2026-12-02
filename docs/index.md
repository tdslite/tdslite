---
title: "Microsoft SQL Server client for Arduino, ESP32 and C++"
description: "tdslite is a lightweight, header-only Microsoft SQL Server (MSSQL) client in C++11. Connect Arduino, ESP32, ESP8266, ESP-IDF and desktop programs directly to SQL Server, in as little as 2 kB of RAM."
hide:
  - navigation
  - toc
---

<div class="tdsl-hero" markdown>

![tdslite](assets/banner.png)

<h1 class="tdsl-title">Connect Arduino, ESP32 and C++ to Microsoft SQL Server</h1>

<p class="tdsl-tagline">
A lightweight, header-only SQL Server client in pure C++11.<br>
Query a database from an Arduino Uno with 2 kB of RAM, or from anything bigger.
</p>

[Get started](tutorials/index.md){ .md-button .md-button--primary }
[Install](how-to/install.md){ .md-button }
[View on GitHub](https://github.com/tdslite/tdslite){ .md-button }

<ul class="tdsl-facts">
  <li>Header-only</li>
  <li>Zero dependencies</li>
  <li>No C++ standard library needed</li>
  <li>MIT licensed</li>
  <li>Tested on SQL Server 2017 – 2025</li>
</ul>

</div>

<div class="grid cards" markdown>

-   :material-chip:{ .lg .middle } __Fits on the smallest boards__

    ---

    One fixed network buffer that you size, rows streamed to a callback one
    at a time. A 500-row result set reads through a 256-byte buffer.

-   :material-lan-connect:{ .lg .middle } __Runs on any network stack__

    ---

    Arduino `EthernetClient` and `WiFiClient`, BSD sockets, ESP-IDF,
    Boost.ASIO, or a backend you write yourself in five functions.

-   :material-lock-outline:{ .lg .middle } __TLS when you need it__

    ---

    TDS 8.0 strict encryption on ESP32 and ESP8266, ESP-IDF and desktop,
    with certificate checks on by default.

-   :material-code-braces:{ .lg .middle } __Small, plain API__

    ---

    Connect, `execute_query`, `execute_rpc` with bound parameters. No
    exceptions, no RTTI: every call returns a result you can check.

</div>

## A taste

```c++
--8<-- "docs/tutorials/code/platformio/src/main.cpp:row_callback"

void setup() {
    // ... connect to Wi-Fi, then:
    decltype(driver)::connection_parameters params;
    params.server_name = "192.168.1.10";
    params.user_name   = "sa";
    params.password    = "<password>";

    if (driver.connect(params) == decltype(driver)::e_driver_error_code::success) {
        driver.execute_query("SELECT id, name FROM fruits", print_row);
    }
}
```

## Where to go next

<div class="grid cards" markdown>

-   __[Tutorials](tutorials/index.md)__

    New to tdslite? Run your first query on Arduino, PlatformIO,
    ESP-IDF or a desktop computer, step by step.

-   __[How-to guides](how-to/index.md)__

    Recipes for a specific job: parameterized queries, TLS, error
    handling, squeezing into a small RAM budget.

-   __[Reference](reference/index.md)__

    Connection parameters, type mappings, error codes, limits and
    the C++ API.

-   __[Explanation](explanation/index.md)__

    Why tdslite is built the way it is: the design goals, the network
    abstraction, the memory model and TDS encryption.

</div>

## Frequently asked questions

**Can an Arduino connect to SQL Server directly?**
:   Yes. tdslite speaks SQL Server's own protocol (TDS), so an Arduino with an
    Ethernet shield or Wi-Fi logs in and runs queries without a web service or
    gateway in between. It runs on an Arduino Uno, with 2 kB of RAM. See the
    [Arduino tutorial](tutorials/arduino.md).

**Does it work with ESP32 and ESP8266?**
:   Yes, with the Arduino core (`WiFiClient`, or `WiFiClientSecure` for TLS),
    PlatformIO, or ESP-IDF. See the [PlatformIO](tutorials/platformio.md) and
    [ESP-IDF](tutorials/esp-idf.md) tutorials, and
    [Connect an ESP8266](how-to/esp8266.md).

**Which SQL Server versions are supported?**
:   CI tests SQL Server 2017, 2019, 2022 and 2025 on every pull request.
    Encrypted connections need SQL Server 2025, SQL Server 2022 on Windows, or
    Azure SQL. See [Limits](reference/limits.md#platform), and
    [Connect to Azure SQL Database](how-to/azure-sql.md) (not tested in CI).

**Is the connection encrypted?**
:   It can be: tdslite supports TLS in TDS 8.0 strict mode on ESP32, ESP8266,
    ESP-IDF and desktop. The plaintext backends send everything unencrypted.
    See [Connect with TLS](how-to/tls.md).

**Does it support parameterized queries?**
:   Yes, with `execute_rpc`, which sends the values separately from the SQL
    text. See [Run parameterized queries](how-to/parameterized-queries.md).

**Does it support Windows authentication?**
:   No, only SQL Server authentication (user name and password).

**What does it need from the compiler and platform?**
:   A C++11 compiler, nothing more: no C++ standard library, no exceptions, no
    RTTI, no external dependencies. It's header-only, so there's nothing to
    build or link.
