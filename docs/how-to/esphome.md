---
title: "Send ESPHome sensor data to SQL Server"
description: "Store ESPHome sensor readings in Microsoft SQL Server straight from an ESP32, with the tdslite sql_server external component: YAML only, no MQTT broker, Node-RED or gateway in between."
---

# Send ESPHome sensor data to SQL Server

[ESPHome](https://esphome.io) builds firmware for ESP32 boards from a YAML
file. tdslite's `sql_server` component adds an action, `sql_server.execute`,
that sends a query or a stored procedure call to SQL Server: for example,
each time a sensor has a new reading. There's no code to write, and nothing
runs between the board and the server.

!!! warning "Experimental"
    The component is new. It's built in CI with the current ESPHome, and
    the part that talks to SQL Server is tested against a real server, but
    it hasn't run on many boards yet. Please
    [report problems](https://github.com/tdslite/tdslite/issues).

What it does and doesn't do:

- **Boards:** ESP32 boards (ESP32, -S2, -S3, -C3, ...), with either of
  ESPHome's frameworks (ESP-IDF, the default, or Arduino). Not the
  ESP8266 or RP2040: the queries run on a thread of their own, which these
  don't have.
- **Writes only:** the action sends data. Query results aren't returned
  to ESPHome.
- **No TLS yet:** the connection isn't encrypted. Use it on a network you
  trust, and give the device a login that may do one thing only (below).
- **Not durable:** requests wait in RAM while the server is unreachable,
  up to `queue_size`, and the oldest are dropped first. A restart loses
  them.

## Prepare the database

This guide reuses the [battery weather station](projects/weather-station.md)'s
database: a table, a procedure that checks and stores a reading, and a
login that may only call that procedure. Run the station's `setup.sql`:

```sql
--8<-- "examples/projects/weather_station/setup.sql:tables"
```

```sql
--8<-- "examples/projects/weather_station/setup.sql:login"
```

SQL Server must accept SQL Server logins and TCP connections; see
[Troubleshoot](troubleshooting.md) if the device can't connect.

## Add the component

Load the component from the tdslite repository, and tell it where the
server is:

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
```

`ref` picks the tdslite version. `main` is the latest; once a release
includes the component, use its tag (for example `v0.10.0`) so that your
firmware doesn't change when the repository does.

| Option       | Default   | Meaning |
|--------------|-----------|---------|
| `host`       | required  | The server's name or IP address |
| `port`       | `1433`    | The server's TCP port |
| `database`   | the login's default | The database to use |
| `username`   | required  | A SQL Server login (not a Windows account) |
| `password`   | required  | Its password; keep it in `secrets.yaml` |
| `app_name`   | `esphome` | Shown as the program name in SQL Server's session list |
| `queue_size` | `16`      | Requests that may wait for the server; beyond this, the oldest are dropped |

The component connects when the first request comes, stays connected,
and reconnects when the connection drops, waiting longer after each
failure (2 seconds at first, up to a minute).

## Store readings

Call `sql_server.execute` from any automation. The query refers to the
parameters as `@p0`, `@p1`, ... in the order of the `parameters` list:

```yaml
--8<-- "extras/esphome/example.yaml:sensors"
```

Each parameter is a constant or a `!lambda`. Its C++ type picks the SQL
type:

| Value                        | Sent as   |
|------------------------------|-----------|
| `float`, `double`            | `REAL`    |
| integers (`int`, `uint32_t`, ...) | `BIGINT` |
| `bool`                       | `BIT`     |
| `std::string`, text          | `VARCHAR` |

SQL Server converts them to the procedure's or the column's types, so a
`BIGINT` parameter can go into an `INT` column, for example.

A sensor that has no reading yet has the state `NaN`. SQL Server can't
store it, so a request with a `NaN` or infinite `REAL` parameter is
skipped, with a warning in the log.

## Check that it works

The log shows the connection, and each error the server reports:

```text
[I][sql_server]: Connected to 192.168.1.10, database home
[E][sql_server]: SQL Server error 50001: Reading out of the BME280's range
```

The component's settings, and the counts of succeeded, failed and dropped
requests, are in the configuration dump at the top of the log. On the
server, check the latest rows:

```sql
--8<-- "examples/projects/weather_station/queries.sql:latest"
```

To act on the connection state in an automation, use the
`sql_server.is_connected` condition:

```yaml
interval:
  - interval: 5min
    then:
      - if:
          condition:
            not: sql_server.is_connected
          then:
            - logger.log: "SQL Server unreachable; readings are waiting"
```

## When a request fails

- **Server errors** (a `THROW` in the procedure, a missing permission, a
  wrong column) are logged and counted as failed. The request isn't sent
  again: it would fail the same way.
- **A lost connection:** the component reconnects and sends the request
  again. If the server had already run it before the connection dropped,
  it runs twice. If a duplicate matters, have the procedure ignore
  repeats, for example by a unique key on the device and the reading's
  time. After 3 lost connections in a row while sending the same request,
  the request is given up, in case it's what breaks the connection.
- **An unreachable server:** requests wait in the queue, and the
  component keeps trying to connect.

## How it works

ESPHome runs all components in one loop, which must not wait: a
component that blocks for more than a few milliseconds holds up Wi-Fi,
the API connection and every other sensor. tdslite waits for each
response. So the component runs tdslite on a thread of its own, with a
queue between the two: `sql_server.execute` puts the request in the queue
and returns at once, and the thread sends the requests one at a time.

The component builds against the tdslite headers in the same repository
(`src/`), so the component and the library are always the same version.

## See also

- [Log sensor readings](log-sensor-data.md): the same in an Arduino sketch.
- [MQTT to SQL Server bridge](projects/mqtt-sql-bridge.md): for devices
  that already publish to an MQTT broker.
- [Direct connections and gateways](../explanation/direct-vs-gateway.md):
  when a device should talk to the database itself.
