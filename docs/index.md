---
hide:
  - navigation
  - toc
---

<div class="tdsl-hero" markdown>

![tdslite](assets/banner.png)

<p class="tdsl-tagline">
A lightweight Microsoft SQL Server client in pure C++11.<br>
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
