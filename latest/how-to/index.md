# How-to guides

Recipes for specific jobs. They assume you've got tdslite running; if not, start with a [tutorial](https://tdslite.github.io/tdslite/latest/latest/tutorials/index.md).

**Getting set up**

- [Install the library](https://tdslite.github.io/tdslite/latest/latest/how-to/install/index.md) in the Arduino IDE, PlatformIO, ESP-IDF or a CMake project
- [Connect an ESP8266](https://tdslite.github.io/tdslite/latest/latest/how-to/esp8266/index.md) (NodeMCU, Wemos D1 mini), with or without TLS
- [Connect to Azure SQL Database](https://tdslite.github.io/tdslite/latest/latest/how-to/azure-sql/index.md) (not tested in CI)

**Working with data**

- [Run parameterized queries](https://tdslite.github.io/tdslite/latest/latest/how-to/parameterized-queries/index.md)
- [Read column values](https://tdslite.github.io/tdslite/latest/latest/how-to/read-columns/index.md): numbers, strings, NULLs, column names
- [Call a stored procedure](https://tdslite.github.io/tdslite/latest/latest/how-to/stored-procedures/index.md): parameters, result sets, OUTPUT parameters and errors
- [Log sensor readings](https://tdslite.github.io/tdslite/latest/latest/how-to/log-sensor-data/index.md): insert readings on a schedule, and reconnect when the connection drops

**Projects**

- [Complete projects](https://tdslite.github.io/tdslite/latest/latest/how-to/projects/index.md) for the ESP32 and the ESP8266: an MQTT to SQL Server bridge, a battery weather station, RFID attendance, and an energy monitor

**When things go wrong**

- [Handle errors and server messages](https://tdslite.github.io/tdslite/latest/latest/how-to/handle-errors/index.md)
- [Troubleshoot](https://tdslite.github.io/tdslite/latest/latest/how-to/troubleshooting/index.md) common problems

**Security**

- [Connect with TLS](https://tdslite.github.io/tdslite/latest/latest/how-to/tls/index.md) on ESP32/ESP8266, ESP-IDF and desktop

**Constrained devices**

- [Fit tdslite into a small RAM budget](https://tdslite.github.io/tdslite/latest/latest/how-to/memory/index.md)
- [Use your own memory allocator](https://tdslite.github.io/tdslite/latest/latest/how-to/custom-allocator/index.md)

**Extending tdslite**

- [Write a network backend](https://tdslite.github.io/tdslite/latest/latest/how-to/custom-backend/index.md) for a network stack tdslite doesn't support yet
