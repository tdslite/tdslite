# How-to guides

Recipes for specific jobs. They assume you've got tdslite running; if not,
start with a [tutorial](../tutorials/index.md).

**Getting set up**

- [Install the library](install.md) in the Arduino IDE, PlatformIO, ESP-IDF
  or a CMake project

**Working with data**

- [Run parameterized queries](parameterized-queries.md)
- [Read column values](read-columns.md): numbers, strings, NULLs, column names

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
