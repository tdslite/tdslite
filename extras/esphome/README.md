# ESPHome component: `sql_server`

Sends queries and stored procedure calls from ESPHome to Microsoft SQL
Server, acts on their results, and shows database values as sensors,
using tdslite. Optionally over TLS (TDS 8.0 strict mode). ESP32 only.
Experimental.

Guide: https://tdslite.github.io/tdslite/latest/how-to/esphome/

```yaml
external_components:
  - source:
      type: git
      url: https://github.com/tdslite/tdslite
      ref: main
      path: extras/esphome/components
    components: [sql_server]

sql_server:
  host: 192.168.1.10
  database: home
  username: weather
  password: !secret sql_password

sensor:
  - platform: bme280_i2c
    temperature:
      name: "Temperature"
      on_value:
        - sql_server.execute:
            query: "INSERT INTO dbo.readings (device, temperature) VALUES (@p0, @p1)"
            parameters: ["greenhouse", !lambda "return x;"]
            on_error:
              - logger.log: "Not stored"

  - platform: sql_server
    name: "Readings today"
    query: "SELECT COUNT(*) FROM dbo.readings WHERE recorded_at >= CAST(SYSUTCDATETIME() AS DATE)"
    update_interval: 5min
```

The table, and a login that may only add and read its rows:

```sql
CREATE TABLE dbo.readings (
    id          INT IDENTITY PRIMARY KEY,
    device      VARCHAR(32) NOT NULL,
    temperature REAL        NOT NULL,
    recorded_at DATETIME2   NOT NULL DEFAULT SYSUTCDATETIME()
);
CREATE LOGIN weather WITH PASSWORD = '<a strong password>';
CREATE USER weather FOR LOGIN weather;
GRANT INSERT, SELECT ON dbo.readings TO weather;
```

## Files

- `components/sql_server/`: the component. It builds against the tdslite
  headers in this repository (`src/`), so it needs the whole repository,
  not this folder alone.
  - `sql_worker.h`: the part that talks to SQL Server, on a thread of its
    own, and the result type (`result` in the YAML lambdas). It doesn't
    depend on ESPHome.
  - `sql_server.h`/`.cpp`: the component, the action and the condition.
  - `sql_server_sensors.h`/`.cpp`, `sensor.py`, `text_sensor.py`,
    `binary_sensor.py`: the sensor platforms.
- `example.yaml`: a BME280 logging to SQL Server; CI compiles it.
- `rfid-checkin.yaml`: an RFID check-in reader that asks SQL Server about each card
  (`on_result`), and sensors showing database values; CI compiles it.
- `test/sql_worker_test.cpp`: tests the worker against a real SQL Server.
- `test/host.yaml`: tests the whole component against a real SQL Server,
  built for ESPHome's host platform (a Linux program).
- `test/host-multi.yaml`: the same, for two `sql_server` components in one
  firmware.
- `test/qemu-tls.yaml`, `test/run-qemu.sh`: tests TLS on a simulated
  ESP32 (Espressif's QEMU) against SQL Server 2025.
- `test/tls-bundle.yaml`: TLS with the certificate bundle; CI compiles it.
- `device-*.yaml`, `device/`: tests on a real ESP32; see
  [On real hardware](#on-real-hardware).

## Build and test

```sh
pip install esphome
cd extras/esphome
esphome compile example.yaml

# The worker, against SQL Server on 127.0.0.1:1433 (Linux or macOS)
c++ -std=c++11 -pthread -I ../../src test/sql_worker_test.cpp -o sql_worker_test
./sql_worker_test '<sa password>'

# The whole component (Linux or macOS): 13 "OK:" lines, no "FAIL:"
esphome -s sa_password '<sa password>' compile test/host.yaml
test/.esphome/build/sqltest/.pioenvs/sqltest/program
# Two sql_server components: 4 "OK:" lines
esphome -s sa_password '<sa password>' compile test/host-multi.yaml
test/.esphome/build/sqltest-multi/.pioenvs/sqltest-multi/program

# TLS on a simulated ESP32, against SQL Server 2025 with a certificate from
# ca.pem that's valid for localhost (see tests/integration/tls/make-test-certs.sh)
esphome -s sa_password '<sa password>' -s ca_pem "$(cat ca.pem)" compile test/qemu-tls.yaml
test/run-qemu.sh test/.esphome/build/tlstest
```

## On real hardware

The `device-*.yaml` firmwares check the guide's claims on an ESP32 board,
against a SQL Server on the network. Each check logs `OK: <name>` or
`FAIL: <name>`, and the last line is `DONE: <n> ok, <m> failed`. A board
with a 128x64 SSD1306 display (SDA GPIO5, SCL GPIO4, as on Lolin32 OLED
boards) shows the progress; on others, `display:` in `device/common.yaml`
does nothing.

Put the Wi-Fi network and the `sa` password into `secrets.yaml` next to
this file (`wifi_ssid`, `wifi_password`, `sql_password`), then:

```sh
cd extras/esphome
esphome -s sql_host 192.168.1.10 run device-claims.yaml
```

Add `-s framework arduino` for the Arduino framework, and
`-s device_name <name>` to keep a second board apart.

| Firmware | Checks | Also needs |
|---|---|---|
| `device-host.yaml` | `test/host.yaml`'s checks | |
| `device-claims.yaml` | Each claim of the guide: types, results, errors, sensors | `device/kill-helper.py` |
| `device-limits.yaml` | `queue_size`, `max_text_size`, timeouts, lost connections, `retry`, Wi-Fi off and back. About 4 minutes | `device/kill-helper.py` |
| `device-stress.yaml` | Throughput, bursts, the size limits, an 8-minute soak | `device/kill-helper.py` |
| `device-repeat.yaml` | A `repeat` of 200 requests, against the loop task's stack (`-s loop_stack 8192` crashes, `32768` doesn't) | |
| `device-tls.yaml` | TLS: encryption, reconnects, throughput, what it costs | `-s tls_ca "$(cat ca.pem)"`; `device/kill-helper.py` |
| `device-tls-neg.yaml` | TLS refuses a server it can't verify | `-s tls_ca` of another CA, or `-s tls_server_name wrong.example` |
| `device-multi.yaml` | Two `sql_server` components, two logins, one over TLS | The RFID project's database; `-s door_reader_password`, `-s tls_ca` |
| `device-example-*.yaml` | The published examples' requests, verbatim (generated by `device/make-examples.py`) | The projects' databases and logins |

A device can't `KILL` its own session: `device/kill-helper.py` does it for
the firmwares that ask, from the PC. Run it next to them:

```sh
python device/kill-helper.py 127.0.0.1 600   # python-tds; sa password from secrets.yaml
```
