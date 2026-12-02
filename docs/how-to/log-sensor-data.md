---
title: "Log sensor data from an Arduino or ESP32 to SQL Server"
description: "Insert sensor readings (temperature, humidity, ...) from an ESP32, ESP8266 or Arduino into a Microsoft SQL Server table with tdslite, and reconnect when the connection drops."
---

# Log sensor readings to SQL Server

Send a reading to SQL Server every few seconds: the table, a login that may
only insert, the insert itself, and reconnecting when the connection drops.
The sketch is for an ESP32. For an ESP8266, include `ESP8266WiFi.h` in place
of `WiFi.h`; for other boards, see [Install the library](install.md) and the
[Arduino tutorial](../tutorials/arduino.md).

## Create the table and a login

Let the server set the time of each reading: the device then needs no
clock, and every reading uses the same one.

```sql
CREATE DATABASE sensors;
GO
USE sensors;
CREATE TABLE dbo.readings (
    id          INT IDENTITY PRIMARY KEY,
    device      VARCHAR(32) NOT NULL,
    temperature REAL        NOT NULL,
    humidity    REAL        NOT NULL,
    recorded_at DATETIME2   NOT NULL DEFAULT SYSUTCDATETIME()
);
```

Give the devices a login of their own that can insert into this table and
nothing else. Anyone with the device can read the password from its flash,
so don't use `sa` or your own login:

```sql
CREATE LOGIN logger WITH PASSWORD = '<a long random password>';
CREATE USER logger FOR LOGIN logger;
GRANT INSERT ON dbo.readings TO logger;
```

[Direct connections and gateways](../explanation/direct-vs-gateway.md)
explains what else to consider before putting a database login on a device.

## Connect

Set the database in the connection parameters, so the inserts don't depend
on the login's default database. `app_name` names the device in
`sys.dm_exec_sessions`, which helps when several devices log to one server:

```c++
--8<-- "docs/how-to/code/sensor-logging/sensor-logging.ino:connect"
```

## Insert a reading

Use a parameterized `INSERT`. Bind the parameters once; `execute_rpc` reads
their current values each time, so set them and send again:

```c++
--8<-- "docs/how-to/code/sensor-logging/sensor-logging.ino:insert"
```

`REAL` columns take `sql_parameter_float4`. For other column types, see the
parameter types in [Data types](../reference/data-types.md).

## Reconnect when the connection drops

Connections drop: the server restarts, Wi-Fi goes away for a while, a
firewall closes idle connections. A request on a dropped connection fails
with `network_error`, and calling `connect` again starts a new session on the
same driver. `log_reading` above does that, then sends the reading once more.

Retry only on `network_error`. A `server_error` (e.g. a value that breaks a
constraint, or a missing permission) fails the same way every time, and its
message went to the info callback. With `network_error`, the server may
still have run the insert before the connection broke, so a retry can, rarely,
store a reading twice. If that matters, send a reading ID from the device and
make it unique in the table.

## Send it every 30 seconds

Use `millis()` rather than `delay()`, so the loop is free for other work:

```c++
--8<-- "docs/how-to/code/sensor-logging/sensor-logging.ino:loop"
```

`read_sensor()` is a stand-in; replace it with your sensor library's code:

```c++
--8<-- "docs/how-to/code/sensor-logging/sensor-logging.ino:sensor"
```

## The complete sketch

CI builds it for `esp32dev`.

??? example "sensor-logging.ino"

    ```c++
    --8<-- "docs/how-to/code/sensor-logging/sensor-logging.ino:full"
    ```

## Going further

- **Readings while offline:** if a reading can't be sent, keep it in a small
  array and send the backlog after reconnecting. Without a clock on the
  device, add the age of each reading to the insert, e.g.
  `DATEADD(SECOND, -@p3, SYSUTCDATETIME())`.
- **Several readings at once:** one `INSERT ... VALUES (@p0, @p1, @p2), (@p3,
  @p4, @p5)` takes fewer round trips than one insert per reading.
- **A stored procedure** keeps the SQL on the server, so you can change the
  table without updating the firmware. See
  [Call a stored procedure](stored-procedures.md).
- **Encrypt the connection** when the network isn't yours: see
  [Connect with TLS](tls.md).

## Related

- [Run parameterized queries](parameterized-queries.md)
- [Handle errors and server messages](handle-errors.md)
- [Fit tdslite into a small RAM budget](memory.md), for boards smaller than
  the ESP32
