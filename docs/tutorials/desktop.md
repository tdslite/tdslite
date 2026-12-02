---
title: "Query SQL Server from C++ on Linux and macOS"
description: "Query Microsoft SQL Server from a C++ program on Linux or macOS with tdslite, a header-only library: build with one compiler command and read rows."
---

# Your first query on desktop

In this tutorial you'll write a small command line program that logs in to
SQL Server, creates a table and prints its rows. You need no hardware, and
because tdslite is header-only, nothing to build or install except your own
program.

**You need:**

- Linux or macOS, with `git` and a C++11 compiler (`g++` or `clang++`)
- A SQL Server: see [Before you start](index.md#before-you-start-a-sql-server-to-talk-to).
  Running it in Docker on the same computer is the easiest.

!!! note "Windows"

    The backend this tutorial uses is written against BSD sockets, which
    Windows doesn't provide. On Windows, follow the tutorial inside
    [WSL](https://learn.microsoft.com/windows/wsl/install).

## 1. Get tdslite

Make a folder for the tutorial and clone tdslite into it:

```bash
mkdir first-query && cd first-query
git clone --depth 1 https://github.com/tdslite/tdslite.git
```

That's all the setup: the program only needs `tdslite/src` on its include
path.

## 2. Write the program

Create `first_query.cpp` next to the `tdslite` folder. Start with the header
of the BSD sockets backend, which brings in the rest of tdslite:

```c++
--8<-- "docs/tutorials/code/desktop/first_query.cpp:includes"
```

tdslite sends and receives through a buffer that you give it:

```c++
--8<-- "docs/tutorials/code/desktop/first_query.cpp:driver"
```

SQL Server sends messages along with its answers, such as the reason a login
failed. tdslite passes each one to an *info callback*:

```c++
--8<-- "docs/tutorials/code/desktop/first_query.cpp:info_callback"
```

and each row of a result set to a *row callback*:

```c++
--8<-- "docs/tutorials/code/desktop/first_query.cpp:row_callback"
```

In `main`, create the driver, register the info callback and log in:

```c++
int main() {
--8<-- "docs/tutorials/code/desktop/first_query.cpp:connect"
```

Then create a table, fill it and read it back:

```c++
--8<-- "docs/tutorials/code/desktop/first_query.cpp:query"
    return 0;
}
```

## 3. Build and run

```bash
c++ -std=c++11 -I tdslite/src first_query.cpp -o first_query
./first_query
```

You'll see:

```text
server info 5701: Changed database context to 'master'.
server info 5703: Changed language setting to us_english.
connected
1: apple
2: banana
3: cherry
3 row(s)
```

The first two lines are SQL Server confirming the login, through your info
callback.

## 4. See a failed login

Change the password in `first_query.cpp` to something wrong, build and run
again:

```text
server error 18456: Login failed for user 'sa'.
could not connect to SQL Server (error 2)
```

`connect` returned `login_failed` (2), and the info callback received SQL
Server's explanation. Put the right password back.

## What you've done

You've built a program with tdslite straight from its source folder, logged
in to SQL Server, read rows, and seen how tdslite reports a failed login.

??? example "The complete program"

    ```c++
    --8<-- "docs/tutorials/code/desktop/first_query.cpp:full"
    ```

## Next steps

- [Run parameterized queries](../how-to/parameterized-queries.md).
- [Connect with TLS](../how-to/tls.md) using the Boost.ASIO backend.
- [Handle errors and server messages](../how-to/handle-errors.md).
- [Results and error codes](../reference/errors.md) lists every value
  `connect` and the queries can return.
