---
description: "Task-focused guides for tdslite: installing, ESP8266, Azure SQL, parameterized queries, stored procedures, logging sensor data, error handling, TLS, memory tuning and custom network backends."
---

# How-to guides

Recipes for specific jobs. They assume you've got tdslite running; if not,
start with a [tutorial](../tutorials/index.md).

**Getting set up**

- [Install the library](install.md) in the Arduino IDE, PlatformIO, ESP-IDF
  or a CMake project
- [Connect an ESP8266](esp8266.md) (NodeMCU, Wemos D1 mini), with or
  without TLS
- [Connect to Azure SQL Database](azure-sql.md) (not tested in CI)

**Working with data**

- [Run parameterized queries](parameterized-queries.md)
- [Read column values](read-columns.md): numbers, strings, NULLs, column names
- [Call a stored procedure](stored-procedures.md): parameters, result sets,
  OUTPUT parameters and errors
- [Log sensor readings](log-sensor-data.md): insert readings on a schedule,
  and reconnect when the connection drops

**Projects**

- [Complete projects](projects/index.md) for the ESP32 and the ESP8266: an
  MQTT to SQL Server bridge, a battery weather station, RFID attendance, and
  an energy monitor

**When things go wrong**

- [Handle errors and server messages](handle-errors.md)
- [Troubleshoot](troubleshooting.md) common problems

**Security**

- [Connect with TLS](tls.md) on ESP32/ESP8266, ESP-IDF and desktop

**Constrained devices**

- [Fit tdslite into a small RAM budget](memory.md)
- [Use your own memory allocator](custom-allocator.md)

**Extending tdslite**

- [Write a network backend](custom-backend.md) for a network stack tdslite
  doesn't support yet
