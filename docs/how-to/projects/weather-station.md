---
title: "ESP32 battery weather station with a BME280 and SQL Server"
description: "Build a battery-powered ESP32 or ESP8266 weather station that reads a BME280, stores each reading in Microsoft SQL Server with tdslite, and deep-sleeps in between."
---

# Battery weather station

A BME280 measures temperature, humidity and air pressure; the board wakes up
every 10 minutes, stores a reading in SQL Server and goes back to deep sleep.
No MQTT broker or cloud service in between, and SQL queries for the daily
summary, the pressure trend, and stations that stopped reporting.

## Parts and wiring

- ESP32 or ESP8266 board. For battery use, pick one with a low-power
  regulator; many development boards draw several mA even while the chip
  sleeps.
- BME280 breakout, on I2C:

| BME280 | ESP32 | ESP8266 |
|---|---|---|
| VIN | 3V3 | 3V3 |
| GND | GND | GND |
| SDA | GPIO21 | D2 (GPIO4) |
| SCL | GPIO22 | D1 (GPIO5) |

On the ESP8266, also connect **D0 (GPIO16) to RST**: the chip wakes from
deep sleep by resetting itself through that pin. Disconnect it while
uploading if the upload fails.

## Set up the database

Run
[setup.sql](https://github.com/tdslite/tdslite/blob/main/examples/projects/weather_station/setup.sql)
in your database:

```sql
--8<-- "examples/projects/weather_station/setup.sql:tables"
```

```sql
--8<-- "examples/projects/weather_station/setup.sql:login"
```

The procedure rejects readings that a BME280 can't produce, with `THROW`, so
a faulty sensor shows up as failed calls rather than as bad data.

## Configure the sketch

Install the **Adafruit BME280 Library**, open
[weather_station.ino](https://github.com/tdslite/tdslite/blob/main/examples/projects/weather_station/weather_station.ino),
and fill in the Wi-Fi and database settings at the top. With PlatformIO:

```ini
lib_deps =
    mustafakemalgilor/tdslite
    adafruit/Adafruit BME280 Library@^2.2
```

## How it works

After deep sleep, the board starts from the beginning, so everything happens
in `setup()`: read the sensor, connect, store, sleep. Nothing is kept from one
wake-up to the next.

```c++
--8<-- "examples/projects/weather_station/weather_station.ino:setup"
```

Each wake-up logs in afresh, with few retries: a station that can't reach
the server gives up and sleeps, rather than draining the battery.

```c++
--8<-- "examples/projects/weather_station/weather_station.ino:store"
```

```c++
--8<-- "examples/projects/weather_station/weather_station.ino:sleep"
```

The server stamps each reading with its own clock (`DEFAULT
SYSUTCDATETIME()`), so the station needs no clock and no NTP.

## Reports

From
[queries.sql](https://github.com/tdslite/tdslite/blob/main/examples/projects/weather_station/queries.sql).
The times are in UTC.

The latest reading of each station:

```sql
--8<-- "examples/projects/weather_station/queries.sql:latest"
```

Daily minimum, maximum and average:

```sql
--8<-- "examples/projects/weather_station/queries.sql:daily"
```

The pressure trend over the last 3 hours:

```sql
--8<-- "examples/projects/weather_station/queries.sql:pressure_trend"
```

Stations that stopped reporting:

```sql
--8<-- "examples/projects/weather_station/queries.sql:missing"
```

## The complete sketch

??? example "weather_station.ino"

    ```c++
    --8<-- "examples/projects/weather_station/weather_station.ino:full"
    ```

## Going further

- **Battery life:** most of the energy goes into Wi-Fi and the login, a few
  seconds per wake-up. A longer `sleep_minutes` helps the most. A static IP
  address saves the time DHCP takes.
- **Several stations:** give each its own `station_name`; the reports group
  by it.
- **Readings while offline:** a reading that can't be sent is lost. To keep
  them, store them in RTC memory and send them on the next wake-up.

## Related

- [Log sensor readings](../log-sensor-data.md): a station that stays
  connected
- [Fit tdslite into a small RAM budget](../memory.md)
