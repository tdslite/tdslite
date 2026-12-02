---
title: "Connect an Arduino to SQL Server: first query tutorial"
description: "Connect an Arduino Uno with an Ethernet shield to Microsoft SQL Server: install tdslite in the Arduino IDE, log in, create a table and read rows."
---

# Your first query on Arduino

In this tutorial you'll program an Arduino Uno to log in to SQL Server, create
a table, and print its rows to the Serial Monitor.

**You need:**

- An Arduino Uno, Mega or Nano, with a W5100 or W5500 Ethernet shield, plugged
  into the same network as your computer
- The [Arduino IDE](https://www.arduino.cc/en/software) 2.x
- A SQL Server: see [Before you start](index.md#before-you-start-a-sql-server-to-talk-to)

## 1. Install tdslite

1. In the Arduino IDE, open **Tools → Manage Libraries...**
2. Search for `tdslite` and click **Install**.

The Ethernet library comes with the IDE, so there's nothing else to install.

## 2. Create the sketch

Open **File → New Sketch** and save it as `first-query`. Replace its contents
step by step with the code below.

Start with the two libraries the sketch uses:

```c++
--8<-- "docs/tutorials/code/arduino/first-query/first-query.ino:includes"
```

tdslite needs a buffer to send and receive data through. You give it one when
you create the driver, so you decide how much RAM it uses:

```c++
--8<-- "docs/tutorials/code/arduino/first-query/first-query.ino:driver"
```

When a query returns rows, tdslite calls a function of yours once for each
row. This one prints the two columns of the table you'll create:

```c++
--8<-- "docs/tutorials/code/arduino/first-query/first-query.ino:row_callback"
```

Add a small helper that stops the sketch when something goes wrong:

```c++
--8<-- "docs/tutorials/code/arduino/first-query/first-query.ino:halt"
```

## 3. Connect to SQL Server

Now write `setup()`. First bring up the Ethernet shield. Pick an IP address
that is free in your network:

```c++
void setup() {
--8<-- "docs/tutorials/code/arduino/first-query/first-query.ino:network"
```

Then tell tdslite where the server is and log in. Put your computer's IP
address in `server_name`:

```c++
--8<-- "docs/tutorials/code/arduino/first-query/first-query.ino:connect"
```

## 4. Create a table

Still in `setup()`, create a table and put three rows in it, then close the
function:

```c++
--8<-- "docs/tutorials/code/arduino/first-query/first-query.ino:create"
}
```

## 5. Read the rows

Finally, select the rows every ten seconds in `loop()`:

```c++
void loop() {
--8<-- "docs/tutorials/code/arduino/first-query/first-query.ino:select"
    delay(10000);
}
```

## 6. Run it

1. Select your board and port in the IDE, and click **Upload**.
2. Open **Tools → Serial Monitor** and set it to 115200 baud.

After a few seconds you'll see:

```text
Connecting...
Connected
1: apple
2: banana
3: cherry
3 row(s)
```

and the last four lines again every ten seconds.

If you see `Could not connect to SQL Server` instead, check the server's IP
address and that your computer's firewall lets port 1433 in.
[Troubleshoot](../how-to/troubleshooting.md) has more.

## What you've done

You've connected an Arduino to SQL Server, created a table, and read rows from
it through a callback, all within the 2 kB of RAM of an Uno. When you compile
the sketch, the IDE prints how much RAM it uses: the 768-byte network buffer
is most of it.

??? example "The complete sketch"

    ```c++
    --8<-- "docs/tutorials/code/arduino/first-query/first-query.ino:full"
    ```

## Next steps

- [Run parameterized queries](../how-to/parameterized-queries.md) to put
  values in a query safely.
- [Handle errors and server messages](../how-to/handle-errors.md) to find out
  why a query failed.
- [Fit tdslite into a small RAM budget](../how-to/memory.md) to choose the
  buffer size for your own queries.
