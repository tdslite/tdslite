---
title: "Connect an ESP32 to SQL Server with PlatformIO"
description: "Connect an ESP32 to Microsoft SQL Server over Wi-Fi with PlatformIO and tdslite: create a project, log in, run queries and read SQL Server's error messages."
---

# Your first query with PlatformIO

In this tutorial you'll build a PlatformIO project for an ESP32 that joins
your Wi-Fi network, logs in to SQL Server and prints rows from a table. On the
way, you'll see how SQL Server tells you about a mistake in a query.

**You need:**

- An ESP32 development board (any ESP32 DevKit will do) and a USB cable
- [PlatformIO](https://platformio.org/install): the VS Code extension, or
  PlatformIO Core on the command line
- A 2.4 GHz Wi-Fi network that your computer is on too
- A SQL Server: see [Before you start](index.md#before-you-start-a-sql-server-to-talk-to)

## 1. Create the project

Create an empty folder called `first-query`, with a `platformio.ini` file in
it:

```ini
--8<-- "docs/tutorials/code/platformio/platformio.ini:ini"
```

`lib_deps` tells PlatformIO to download tdslite from its registry the first
time you build.

Create a `src` folder next to it, and a `src/main.cpp` file. You'll fill it in
the next steps.

## 2. Set up the driver

Start `main.cpp` with the headers:

```c++
--8<-- "docs/tutorials/code/platformio/src/main.cpp:includes"
```

Add your Wi-Fi network's name and password, and your computer's IP address:

```c++
--8<-- "docs/tutorials/code/platformio/src/main.cpp:settings"
```

Create the network buffer and the driver. On Arduino-style boards, the driver
works with the board's own network client; here it's `WiFiClient`:

```c++
--8<-- "docs/tutorials/code/platformio/src/main.cpp:driver"
```

## 3. Add the callbacks

SQL Server sends messages along with its answers: a note that the database
changed, or the reason a query failed. tdslite passes each one to an *info
callback*:

```c++
--8<-- "docs/tutorials/code/platformio/src/main.cpp:info_callback"
```

And it passes each row of a result set to a *row callback*:

```c++
--8<-- "docs/tutorials/code/platformio/src/main.cpp:row_callback"
```

## 4. Connect

Write `setup()`. Join the Wi-Fi network first:

```c++
void setup() {
    Serial.begin(115200);

--8<-- "docs/tutorials/code/platformio/src/main.cpp:wifi"
```

Then register the info callback and log in:

```c++
--8<-- "docs/tutorials/code/platformio/src/main.cpp:connect"
```

## 5. Run queries

Create a table, fill it, and read it back:

```c++
--8<-- "docs/tutorials/code/platformio/src/main.cpp:query"
```

Now make a mistake on purpose: select from a table that doesn't exist.

```c++
--8<-- "docs/tutorials/code/platformio/src/main.cpp:mistake"
}

void loop() {
    delay(1000);
}
```

## 6. Build, upload and watch

Plug in the board, then run:

```bash
pio run --target upload
pio device monitor
```

In VS Code, click **PlatformIO: Upload** and then **PlatformIO: Serial
Monitor** in the status bar instead.

You'll see something like:

```text
Connecting to Wi-Fi..... connected, IP address 192.168.1.42
server info: Changed database context to 'master'.
server info: Changed language setting to us_english.
Connected to SQL Server
1: apple
2: banana
3: cherry
3 row(s)
server error: Invalid object name '#vegetables'.
The query failed, see the server error above
```

The `server info` lines are SQL Server confirming the login. The `server
error` line is its answer to the bad query: the result of `execute_query`
told you that the query failed, and the info callback told you why.

## What you've done

You've built a PlatformIO project that pulls tdslite from the registry,
connected an ESP32 to SQL Server over Wi-Fi, read rows, and seen how a failed
query reports its error.

??? example "The complete program"

    ```c++
    --8<-- "docs/tutorials/code/platformio/src/main.cpp:full"
    ```

## Next steps

- [Run parameterized queries](../how-to/parameterized-queries.md) to put
  sensor readings into a table safely.
- [Connect with TLS](../how-to/tls.md) to encrypt the connection with
  `WiFiClientSecure`.
- [Handle errors and server messages](../how-to/handle-errors.md) for all the
  ways a query can fail.
