---
title: "Call a SQL Server stored procedure from Arduino, ESP32 and C++"
description: "Execute SQL Server stored procedures with tdslite: pass parameters, read their result sets, get OUTPUT parameters and return values, and detect errors raised inside them."
---

# Call a stored procedure

Run a stored procedure with `EXEC`, through `execute_query` or, with
parameters, `execute_rpc`. The examples use two procedures:

```c++
--8<-- "docs/how-to/code/stored_procedures.cpp:procedures"
```

`add_reading` inserts a reading, or raises an error if the temperature is out
of range. `count_readings` returns a result set, an `OUTPUT` parameter and a
return value.

## Call it with fixed arguments

When the arguments are part of your code, put the whole `EXEC` in a query:

```c++
--8<-- "docs/how-to/code/stored_procedures.cpp:exec_query"
```

## Pass values from your program

For values that come from your program (sensor readings, user input), use
parameters: `@p0`, `@p1`, ... in the order of the bindings, passed on to the
procedure's parameters by name. Don't paste the values into the SQL text;
see [Run parameterized queries](parameterized-queries.md) for why.

```c++
--8<-- "docs/how-to/code/stored_procedures.cpp:exec_rpc"
```

## Read what it returns

Every `SELECT` in the procedure returns a result set, and each row arrives
at the row callback. When a procedure returns several result sets, the
callback receives them in order; use the column metadata to tell them apart:

```c++
--8<-- "docs/how-to/code/stored_procedures.cpp:row_callback"
```

tdslite has no bindings for `OUTPUT` parameters or the return value. Catch
them in variables in the same request, then `SELECT` them:

```c++
--8<-- "docs/how-to/code/stored_procedures.cpp:exec_output"
```

This prints:

```text
count: 2 (greenhouse-1)
value: 2
value: 7
```

The first line comes from the procedure's own `SELECT`, then the `OUTPUT`
parameter (`@total`), then the return value (`@status`).

## Detect errors inside the procedure

An error raised inside a procedure goes to the info callback, as usual. The
result of the call does **not** always report it: when the procedure uses
`SET NOCOUNT ON` (most do) and the error doesn't end it, e.g. a `RAISERROR`
or a failed `INSERT`, the call reports success. `THROW`, and errors that end
the procedure, do make the call fail with `server_error`.

To catch every error, count them in the info callback:

```c++
--8<-- "docs/how-to/code/stored_procedures.cpp:info_callback"
```

and check the count along with the result:

```c++
--8<-- "docs/how-to/code/stored_procedures.cpp:exec_error"
```

In your own procedures, `THROW` (SQL Server 2012 and later) is the simpler
choice: it ends the procedure, and the call fails with `server_error`.

## Let a device run only the procedure

A login that may only run the procedure can't read or change the tables
directly, which limits what a stolen device password can do:

```sql
CREATE LOGIN device WITH PASSWORD = '<a long random password>';
CREATE USER device FOR LOGIN device;
GRANT EXECUTE ON dbo.add_reading TO device;
```

The procedure can still insert into its table: when a procedure and the
tables it uses have the same owner (e.g. both in `dbo`), SQL Server doesn't
check the caller's permissions on those tables. This is called ownership
chaining.

## Related

- [Run parameterized queries](parameterized-queries.md): parameter types and
  binding
- [Read column values](read-columns.md)
- [Handle errors and server messages](handle-errors.md)
- [Log sensor readings](log-sensor-data.md)
