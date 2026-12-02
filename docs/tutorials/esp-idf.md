---
title: "Query SQL Server from ESP-IDF (ESP32)"
description: "Query Microsoft SQL Server from an ESP-IDF application on ESP32, ESP32-C3 or ESP32-S3: add tdslite from the ESP Component Registry, configure it in menuconfig, read rows."
---

# Your first query on ESP-IDF

In this tutorial you'll build an ESP-IDF application that connects to your
network, logs in to SQL Server, and logs the rows of a table. You'll set the
connection details in `menuconfig`, the way ESP-IDF projects usually do.

**You need:**

- An ESP32, ESP32-C3 or ESP32-S3 board and a USB cable
- [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/get-started/)
  5.0 or newer, installed and set up in your shell (`idf.py --version` works)
- A Wi-Fi network that your computer is on too
- A SQL Server: see [Before you start](index.md#before-you-start-a-sql-server-to-talk-to)

## 1. Create the project

Create a project and choose your chip:

```bash
idf.py create-project first-query
cd first-query
idf.py set-target esp32   # or esp32c3, esp32s3
```

tdslite is C++, so rename the generated source file:

```bash
mv main/first-query.c main/main.cpp
```

and replace `main/CMakeLists.txt` with:

```cmake
--8<-- "examples/esp-idf/query/main/CMakeLists.txt"
```

## 2. Add the dependencies

Add tdslite from the ESP Component Registry:

```bash
idf.py add-dependency "tdslite/tdslite"
```

This creates `main/idf_component.yml`. The program also uses the Wi-Fi helper
that comes with ESP-IDF's examples. Add it to the `dependencies` in
`main/idf_component.yml`:

```yaml
dependencies:
  tdslite/tdslite: "*"
  protocol_examples_common:
    path: ${IDF_PATH}/examples/common_components/protocol_examples_common
```

tdslite reports errors through return values, so exceptions and RTTI can stay
off. Create `sdkconfig.defaults` in the project folder:

```ini
--8<-- "examples/esp-idf/query/sdkconfig.defaults"
```

## 3. Add the settings

Create `main/Kconfig.projbuild`. It adds a **tdslite example** menu to
`menuconfig`, where you'll enter the server's details:

```kconfig
--8<-- "examples/esp-idf/query/main/Kconfig.projbuild"
```

## 4. Write the program

Open `main/main.cpp` and replace its contents. Start with the headers. The
driver comes from the BSD sockets backend, which works on top of ESP-IDF's
lwIP:

```c++
--8<-- "examples/esp-idf/query/main/main.cpp:includes"

static const char * TAG = "tdslite-example";
```

Create the network buffer and the driver, outside any function:

```c++
--8<-- "examples/esp-idf/query/main/main.cpp:driver"
```

Add a callback for the messages SQL Server sends, and one for the rows of a
result set:

```c++
--8<-- "examples/esp-idf/query/main/main.cpp:info_callback"

--8<-- "examples/esp-idf/query/main/main.cpp:row_callback"
```

Now `app_main`. Bring up the network first:

```c++
extern "C" void app_main(void) {
--8<-- "examples/esp-idf/query/main/main.cpp:network"
```

Log in with the settings from `menuconfig`:

```c++
--8<-- "examples/esp-idf/query/main/main.cpp:connect"
```

Then create a table, fill it, and read it back:

```c++
--8<-- "examples/esp-idf/query/main/main.cpp:query"
}
```

## 5. Configure, build and run

Open the configuration menu:

```bash
idf.py menuconfig
```

- In **Example Connection Configuration**, enter your Wi-Fi network's name
  and password.
- In **tdslite example**, enter your computer's IP address as the host name,
  and `Tutorial-Passw0rd` as the password.

Save with ++s++ and quit with ++q++. Then build, flash and watch the log:

```bash
idf.py flash monitor
```

After the Wi-Fi connection, you'll see something like this (the timestamps
will differ):

```text
I (3021) tdslite-example: connecting to 192.168.1.10:1433
I (3215) tdslite-example: server info: Changed database context to 'master'.
I (3216) tdslite-example: server info: Changed language setting to us_english.
I (3218) tdslite-example: logged in
I (3260) tdslite-example: inserted 3 row(s)
I (3281) tdslite-example:   row: id=1 name=apple
I (3282) tdslite-example:   row: id=2 name=banana
I (3283) tdslite-example:   row: id=3 name=cherry
I (3284) tdslite-example: selected 3 row(s)
```

Quit the monitor with ++ctrl+bracket-right++.

## What you've done

You've built an ESP-IDF application with tdslite from the component registry,
configured it through `menuconfig`, and run queries on SQL Server from an ESP32.

??? example "The complete program"

    This is [examples/esp-idf/query](https://github.com/tdslite/tdslite/tree/main/examples/esp-idf/query)
    in the tdslite repository, which also prints the free heap and stack at the
    end.

    ```c++
    --8<-- "examples/esp-idf/query/main/main.cpp"
    ```

## Next steps

- [Connect with TLS](../how-to/tls.md) to encrypt the connection with
  `esp_tls_driver`.
- [Run parameterized queries](../how-to/parameterized-queries.md).
- [Fit tdslite into a small RAM budget](../how-to/memory.md) to size the
  network buffer for your queries.
