---
title: "MQTT to SQL Server bridge on an ESP32 (Tasmota, ESPHome)"
description: "Store MQTT messages from Tasmota, ESPHome or your own devices in Microsoft SQL Server with an ESP32 or ESP8266 running tdslite and PubSubClient: no Node-RED, Telegraf or PC in between."
---

# MQTT to SQL Server bridge

Keep your MQTT devices as they are, and get their history into SQL Server:
an ESP32 subscribes to the topics, and stores each message in a table. It
replaces the PC that usually does this with Node-RED, Telegraf or a script.
SQL Server's JSON functions then pull the values out of the payloads.

**You need:** an ESP32 or ESP8266, an MQTT broker (e.g. Mosquitto), and
SQL Server 2016 or later on the same network.

## Set up the database

Run
[setup.sql](https://github.com/tdslite/tdslite/blob/main/examples/projects/mqtt_sql_bridge/setup.sql)
in your database. It creates the table, the procedure that stores a message,
and a login that may only call that procedure:

```sql
--8<-- "examples/projects/mqtt_sql_bridge/setup.sql:tables"
```

```sql
--8<-- "examples/projects/mqtt_sql_bridge/setup.sql:login"
```

## Configure the sketch

Install the **PubSubClient** library (by Nick O'Leary), open
[mqtt_sql_bridge.ino](https://github.com/tdslite/tdslite/blob/main/examples/projects/mqtt_sql_bridge/mqtt_sql_bridge.ino),
and fill in the settings:

```c++
--8<-- "examples/projects/mqtt_sql_bridge/mqtt_sql_bridge.ino:settings"
```

`mqtt_topic` takes MQTT wildcards: `+` for one level, `#` for the rest. The
default, `tele/+/SENSOR`, gets the sensor readings of every Tasmota device.
For ESPHome, use e.g. `esphome/#` or your devices' topic prefix.

With PlatformIO, add the library to `lib_deps`:

```ini
lib_deps =
    mustafakemalgilor/tdslite
    knolleary/PubSubClient@^2.8
```

## How it works

The MQTT callback runs inside `mqtt.loop()`. A database round trip there
would hold up the MQTT client, so the callback only copies the message into
a queue:

```c++
--8<-- "examples/projects/mqtt_sql_bridge/mqtt_sql_bridge.ino:queue"
```

`loop()` stores one queued message per pass. A message that can't be stored
stays in the queue, and is tried again:

```c++
--8<-- "examples/projects/mqtt_sql_bridge/mqtt_sql_bridge.ino:loop"
```

Storing binds the topic and the payload as `varchar` parameters that point
at the queued message, and reconnects once if the connection dropped:

```c++
--8<-- "examples/projects/mqtt_sql_bridge/mqtt_sql_bridge.ino:store"
```

Messages larger than 512 bytes, and messages that arrive while the queue is
full, are dropped and counted; the sketch reports the count every minute.
For larger payloads, raise the sizes in `struct message` and in the table,
and keep an eye on the RAM: each queued message takes about 650 bytes.

## Read the messages

The payloads are stored as they arrived. SQL Server's `JSON_VALUE` reads
values out of them; these examples use Tasmota's `SENSOR` messages, so adjust
the JSON paths for your devices. More in
[queries.sql](https://github.com/tdslite/tdslite/blob/main/examples/projects/mqtt_sql_bridge/queries.sql).

The latest message of each topic:

```sql
--8<-- "examples/projects/mqtt_sql_bridge/queries.sql:latest"
```

The values, with the device name taken from the topic:

```sql
--8<-- "examples/projects/mqtt_sql_bridge/queries.sql:json"
```

Hourly averages:

```sql
--8<-- "examples/projects/mqtt_sql_bridge/queries.sql:hourly"
```

The table grows with every message. Delete old ones from time to time, e.g.
with a SQL Server Agent job:

```sql
--8<-- "examples/projects/mqtt_sql_bridge/queries.sql:cleanup"
```

## The complete sketch

??? example "mqtt_sql_bridge.ino"

    ```c++
    --8<-- "examples/projects/mqtt_sql_bridge/mqtt_sql_bridge.ino:full"
    ```

## Going further

- **Store only what you need:** subscribe to specific topics, or filter in
  `on_mqtt_message`, rather than storing everything.
- **Parse on the device:** if your devices send plain numbers, add columns
  for them and a procedure that takes numbers, instead of storing text.
- **Encrypt:** for a broker or a SQL Server outside your network, use TLS on
  both connections; see [Connect with TLS](../tls.md).

## Related

- [Log sensor readings](../log-sensor-data.md): the same reconnect logic,
  without MQTT
- [Call a stored procedure](../stored-procedures.md)
- [Direct connections and gateways](../../explanation/direct-vs-gateway.md)
