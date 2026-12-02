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
- `test/qemu-tls.yaml`, `test/run-qemu.sh`: tests TLS on a simulated
  ESP32 (Espressif's QEMU) against SQL Server 2025.
- `test/tls-bundle.yaml`: TLS with the certificate bundle; CI compiles it.

## Build and test

```sh
pip install esphome
cd extras/esphome
esphome compile example.yaml

# The worker, against SQL Server on 127.0.0.1:1433 (Linux or macOS)
c++ -std=c++11 -pthread -I ../../src test/sql_worker_test.cpp -o sql_worker_test
./sql_worker_test '<sa password>'

# The whole component (Linux or macOS): 9 "OK:" lines, no "FAIL:"
esphome -s sa_password '<sa password>' compile test/host.yaml
test/.esphome/build/sqltest/.pioenvs/sqltest/program

# TLS on a simulated ESP32, against SQL Server 2025 with a certificate from
# ca.pem that's valid for localhost (see tests/integration/tls/make-test-certs.sh)
esphome -s sa_password '<sa password>' -s ca_pem "$(cat ca.pem)" compile test/qemu-tls.yaml
test/run-qemu.sh test/.esphome/build/tlstest
```
