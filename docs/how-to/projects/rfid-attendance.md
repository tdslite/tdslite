---
title: "RFID attendance system with an ESP32, RC522 and SQL Server"
description: "Build an RFID attendance and access system: an ESP32 or ESP8266 with an RC522 reader checks cards against Microsoft SQL Server with tdslite and logs every scan, without a web server or PHP."
---

# RFID attendance

Hold a card to an RC522 reader, and the board asks SQL Server whose card it
is, logs the scan, and lights a green or red LED. One stored procedure call
per scan does the lookup and the logging; there's no web server or PHP
script in between. SQL queries give the attendance: who came in today, and
when each person arrived and left.

## Parts and wiring

- ESP32 or ESP8266 board
- RC522 RFID reader (13.56 MHz, MIFARE cards and tags). It runs on **3.3 V**;
  5 V damages it.
- Optional: a green and a red LED, each with a resistor (220 Ω to 1 kΩ)

| RC522 | ESP32 | ESP8266 |
|---|---|---|
| SDA (SS) | GPIO5 | D8 |
| SCK | GPIO18 | D5 |
| MOSI | GPIO23 | D7 |
| MISO | GPIO19 | D6 |
| RST | GPIO22 | D3 |
| 3.3V | 3V3 | 3V3 |
| GND | GND | GND |
| green LED | GPIO25 | D1 |
| red LED | GPIO26 | D2 |

## Set up the database

Run
[setup.sql](https://github.com/tdslite/tdslite/blob/main/examples/projects/rfid_attendance/setup.sql)
in your database:

```sql
--8<-- "examples/projects/rfid_attendance/setup.sql:tables"
```

```sql
--8<-- "examples/projects/rfid_attendance/setup.sql:login"
```

The reader's login can only call `scan_card`. It can't list the cards or
the scans, and can't add cards.

## Configure the sketch

Install the **MFRC522** library (by GithubCommunity / miguelbalboa), open
[rfid_attendance.ino](https://github.com/tdslite/tdslite/blob/main/examples/projects/rfid_attendance/rfid_attendance.ino),
and fill in the settings at the top. With PlatformIO:

```ini
lib_deps =
    mustafakemalgilor/tdslite
    miguelbalboa/MFRC522@^1.4
```

## Add cards

Scan a card: the serial monitor shows its UID, e.g.
`04A23B1C: unknown or blocked card`. Add it, and block lost cards:

```sql
--8<-- "examples/projects/rfid_attendance/queries.sql:cards"
```

## How it works

The card's UID becomes hex text:

```c++
--8<-- "examples/projects/rfid_attendance/rfid_attendance.ino:uid"
```

`check_card` calls the procedure, and its row callback reads the answer:
`accepted` is a `bit`, the holder's name an `nvarchar` (UTF-16), or `NULL` for
an unknown card:

```c++
--8<-- "examples/projects/rfid_attendance/rfid_attendance.ino:result"
```

```c++
--8<-- "examples/projects/rfid_attendance/rfid_attendance.ino:check"
```

If SQL Server doesn't answer, the sketch fails closed: red LED, as for an
unknown card.

```c++
--8<-- "examples/projects/rfid_attendance/rfid_attendance.ino:loop"
```

## Reports

From
[queries.sql](https://github.com/tdslite/tdslite/blob/main/examples/projects/rfid_attendance/queries.sql).
The times are in UTC.

First and last scan per person and day:

```sql
--8<-- "examples/projects/rfid_attendance/queries.sql:attendance"
```

Who has scanned in today:

```sql
--8<-- "examples/projects/rfid_attendance/queries.sql:today"
```

## The complete sketch

??? example "rfid_attendance.ino"

    ```c++
    --8<-- "examples/projects/rfid_attendance/rfid_attendance.ino:full"
    ```

## Before you use it for a door

A card's UID is easy to copy: cheap cards and phones can pretend to have any
UID. That's fine for attendance, where the worst case is a wrong entry in a
report. For a door lock, use cards with cryptographic authentication (e.g.
MIFARE DESFire), keep the lock working when the network is down, and follow
the fire safety rules for doors.

## Related

- [Call a stored procedure](../stored-procedures.md): result sets and errors
- [Read column values](../read-columns.md): `bit`, `nvarchar` and `NULL`
