---
description: "The tdslite C++ API reference, generated with Doxygen: the driver, rows and fields, query parameters, server messages and network backends."
---

# C++ API

The classes and functions of tdslite, generated from the comments in the
headers with Doxygen.

[Open the C++ API reference](cpp-api/index.html){ .md-button .md-button--primary }

It covers the user-facing headers:

| Header | Contents |
|---|---|
| `tdslite.h` | `tdsl::arduino_driver`, for Arduino sketches |
| `tdslite/tdslite.hpp` | `tdsl::driver`, the parameter types, `tdsl::rpc_mode` |
| `tdslite/detail/tdsl_driver.hpp` | The driver: `connect`, `execute_query`, `execute_rpc`, `set_info_callback`, `network()` |
| `tdslite/detail/tdsl_row.hpp`, `tdsl_field.hpp` | Rows and fields of a result set |
| `tdslite/detail/tdsl_sql_parameter.hpp` | Query parameters |
| `tdslite/detail/token/tds_info_token.hpp` | Server messages |
| `tdslite-net/...` | The network backends and their base class |

## API at a glance

Every public call of the driver, with the types involved. This file is
compiled in CI, so it matches the library:

```c++
--8<-- "docs/reference/code/api_at_a_glance.cpp:glance"
```

## Namespaces

Several public types are declared in the `tdsl::detail` namespace and re-exported
in `tdsl` under shorter names, e.g. `tdsl::driver` for
`tdsl::detail::tdsl_driver`. Prefer the `tdsl` names in your code.
