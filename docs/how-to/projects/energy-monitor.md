---
title: "ESP32 energy monitor with a PZEM-004T and SQL Server"
description: "Log household power use with an ESP32 or ESP8266 and a PZEM-004T v3 meter into Microsoft SQL Server with tdslite, and get daily and monthly kWh, cost and standby load from SQL queries."
---

# Energy monitor

A PZEM-004T v3 meter measures voltage, current, power and energy; the board
stores a reading every 10 seconds in SQL Server. SQL queries turn them into
daily and monthly consumption, the cost, the power use by hour of the day,
and the standby load at night.

!!! danger "Mains voltage"

    The PZEM-004T's measuring side connects to mains voltage. Wire it only if
    you're qualified to, with the power off, in a closed enclosure, and as
    your local rules require. The current is measured with a clamp
    (current transformer) around one wire; nothing has to be cut.

## Parts and wiring

- ESP32 or ESP8266 board
- PZEM-004T **v3** with its current transformer. The v3 uses Modbus; older
  versions need another library.

The TTL side, at 5 V:

| PZEM-004T | ESP32 | ESP8266 |
|---|---|---|
| 5V | 5V (VIN) | 5V (VIN) |
| GND | GND | GND |
| TX | GPIO16 (Serial2 RX) | D5 (SoftwareSerial RX) |
| RX | GPIO17 (Serial2 TX) | D6 (SoftwareSerial TX) |

## Set up the database

Run
[setup.sql](https://github.com/tdslite/tdslite/blob/main/examples/projects/energy_monitor/setup.sql)
in your database:

```sql
--8<-- "examples/projects/energy_monitor/setup.sql:tables"
```

```sql
--8<-- "examples/projects/energy_monitor/setup.sql:login"
```

## Configure the sketch

Install the **PZEM-004T-v30** library (by Jakub Mandula), open
[energy_monitor.ino](https://github.com/tdslite/tdslite/blob/main/examples/projects/energy_monitor/energy_monitor.ino),
and fill in the settings at the top. With PlatformIO:

```ini
lib_deps =
    mustafakemalgilor/tdslite
    mandulaj/PZEM-004T-v30@^1.1
```

## How it works

The meter is on a serial port: a hardware one on the ESP32, a software one
on the ESP8266:

```c++
--8<-- "examples/projects/energy_monitor/energy_monitor.ino:meter"
```

The parameters are bound once; each reading sets their values and calls the
procedure. The energy counter goes into an `int`, in Wh: tdslite has no
8-byte `float` parameter, and a 4-byte `float` loses precision on a large
kWh counter.

```c++
--8<-- "examples/projects/energy_monitor/energy_monitor.ino:store"
```

The meter answers with NaN when it can't measure, e.g. without mains power.
Those readings are skipped:

```c++
--8<-- "examples/projects/energy_monitor/energy_monitor.ino:loop"
```

At one reading every 10 seconds, the table grows by about 8,600 rows a day,
which SQL Server handles easily. Raise `interval_ms` if you don't need that
detail.

## Reports

From
[queries.sql](https://github.com/tdslite/tdslite/blob/main/examples/projects/energy_monitor/queries.sql).
The meter's counter only goes up, unless it's reset; the reports add up the
increases between readings, so a reset doesn't count as negative use.

Daily consumption:

```sql
--8<-- "examples/projects/energy_monitor/queries.sql:daily"
```

Monthly consumption and cost:

```sql
--8<-- "examples/projects/energy_monitor/queries.sql:monthly"
```

Power use by hour of the day (UTC):

```sql
--8<-- "examples/projects/energy_monitor/queries.sql:profile"
```

The standby load: what the house draws when everything should be off:

```sql
--8<-- "examples/projects/energy_monitor/queries.sql:standby"
```

## The complete sketch

??? example "energy_monitor.ino"

    ```c++
    --8<-- "examples/projects/energy_monitor/energy_monitor.ino:full"
    ```

## Going further

- **Several circuits:** several PZEM-004T meters can share one serial port
  with different Modbus addresses; give each its own `meter` name.
- **Local time:** the reports group by UTC. On SQL Server 2016 and later,
  `recorded_at AT TIME ZONE 'UTC' AT TIME ZONE 'W. Europe Standard Time'`
  converts to a local time zone.

## Related

- [Log sensor readings](../log-sensor-data.md)
- [Run parameterized queries](../parameterized-queries.md): the parameter
  types
