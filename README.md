<p align="center">
  <img width="600" height="213" src="./extras/markdown-assets/img/banner.png" alt="tdslite banner">
</p>

----
<p align="center">
<a href="https://www.arduino.cc/reference/en/libraries/tdslite/"><img src="https://www.ardu-badge.com/badge/tdslite.svg" alt="Arduino Library Index" /></a> <a href="https://registry.platformio.org/libraries/mustafakemalgilor/tdslite"><img src="https://badges.registry.platformio.org/packages/mustafakemalgilor/library/tdslite.svg" alt="PlatformIO Registry" /></a> <a href="https://components.espressif.com/components/tdslite/tdslite"><img src="https://components.espressif.com/components/tdslite/tdslite/badge.svg" alt="ESP Component Registry" /></a> <a href="https://github.com/tdslite/tdslite/actions/workflows/pipeline.yml"><img src="https://github.com/tdslite/tdslite/actions/workflows/pipeline.yml/badge.svg"></a> <a href="https://tdslite.github.io/tdslite/"><img src="https://img.shields.io/badge/docs-tdslite.github.io-blue"/></a> <img src="https://img.shields.io/github/v/release/tdslite/tdslite?include_prereleases"/> <img src="https://img.shields.io/badge/C%2B%2B-11-blue.svg" alt="C++11" /> <img src="https://img.shields.io/badge/header--only-yes-brightgreen.svg" alt="Header-only" /> <a href="https://opensource.org/licenses/MIT"><img src="https://img.shields.io/badge/license-MIT-blue.svg"/></a> <a href="https://deepwiki.com/tdslite/tdslite"><img src="https://img.shields.io/badge/Ask-DeepWiki-blue.svg" alt="Ask DeepWiki" /></a>
</p>
<p align="center">
    <i>Lightweight</i>, platform independent Microsoft SQL Server (MSSQL) connector (MS-TDS implementation) written in pure C++11 that can work with just <strong>2kB</strong> of SRAM!
<br />
</p>

----

<p align="center">
<strong><a href="https://tdslite.github.io/tdslite/">📖 Documentation</a></strong> ·
<a href="https://tdslite.github.io/tdslite/latest/tutorials/">Tutorials</a> ·
<a href="https://tdslite.github.io/tdslite/latest/how-to/">How-to guides</a> ·
<a href="https://tdslite.github.io/tdslite/latest/reference/">Reference</a> ·
<a href="https://tdslite.github.io/tdslite/latest/explanation/">Explanation</a>
</p>

----

## Key features

- Pure C++11, header-only library, with *zero* external dependencies
- Runs on boards with 2 kB of RAM: one fixed network buffer, rows streamed to a callback
- Arduino `EthernetClient`/`WiFiClient`, BSD sockets, ESP-IDF and Boost.ASIO backends, or your own
- TLS (TDS 8.0 strict mode) on ESP32/ESP8266, ESP-IDF and desktop
- Queries and parameterized queries; no exceptions, no RTTI
- Tested against SQL Server 2017, 2019, 2022 and 2025 on every pull request
- Permissive open-source license (MIT)

## Installing

| | |
|---|---|
| **Arduino IDE** | Search for `tdslite` in the Library Manager |
| **PlatformIO** | `lib_deps = mustafakemalgilor/tdslite` |
| **ESP-IDF** | `idf.py add-dependency "tdslite/tdslite"` |
| **CMake / desktop** | Add `src/` to your include path; it's header-only |

See [Install the library](https://tdslite.github.io/tdslite/latest/how-to/install/) for details.

## A taste

```c++
#include <Ethernet.h>
#include <tdslite.h>

tdsl::uint8_t net_buf [768] = {};
tdsl::arduino_driver<EthernetClient> driver{net_buf};

static void print_row(void *, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
    const auto name = row [1].as<tdsl::char_view>();
    Serial.print(row [0].as<tdsl::int32_t>());
    Serial.print(F(": "));
    Serial.write(name.data(), name.size());
    Serial.println();
}

void setup() {
    Serial.begin(115200);
    byte mac [] = {0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xED};
    Ethernet.begin(mac, IPAddress(192, 168, 1, 50));

    decltype(driver)::progmem_connection_parameters params;
    params.server_name = TDSL_PMEMSTR("192.168.1.10");
    params.user_name   = TDSL_PMEMSTR("sa");
    params.password    = TDSL_PMEMSTR("<password>");
    params.packet_size = 512;

    if (driver.connect(params) == decltype(driver)::e_driver_error_code::success) {
        driver.execute_query(TDSL_PMEMSTR("SELECT id, name FROM fruits"), print_row);
    }
}

void loop() {}
```

New to tdslite? The [tutorials](https://tdslite.github.io/tdslite/latest/tutorials/) walk you through your first query on Arduino, PlatformIO, ESP-IDF or a desktop computer.

## Contributing

See [the contributing guide](CONTRIBUTING.md) for the development environment, the tests and the release process. We accept different types of contributions, including some that don't require you to write a single line of code.

The documentation lives in [`docs/`](docs/); preview it with `pip install -r docs/requirements.txt && mkdocs serve`.

----

Built with ❤︎ by [mkg](https://www.twitter.com/mgilor) and <a href="https://github.com/tdslite/tdslite/graphs/contributors"><img src="https://img.shields.io/github/contributors/tdslite/tdslite?color=green&label=the%20contributors"> </a>
