# tdslite C++ API reference {#mainpage}

The classes and functions of tdslite, generated from the source code. For
tutorials, how-to guides and explanations, see the
[documentation site](../../).

## Where to start

- **The driver:** `tdsl::detail::tdsl_driver` (`tdsl::driver<NetImpl>`), with
  `connect`, `execute_query`, `execute_rpc` and `set_info_callback`
- **Platform drivers:** `tdsl::arduino_driver`, `tdsl::socket_driver`,
  `tdsl::esp_tls_driver`
- **Result sets:** `tdsl::tdsl_row`, `tdsl::tdsl_field`,
  `tdsl::tds_colmetadata_token`
- **Server messages:** `tdsl::tds_info_token`
- **Parameters:** `tdsl::detail::sql_parameter`,
  `tdsl::detail::sql_parameter_binding`
- **Network backends:** `tdsl::net::network_io_base`,
  `tdsl::net::tdsl_netimpl_arduino`, `tdsl::net::tdsl_netimpl_socket`,
  `tdsl::net::tdsl_netimpl_esp_tls`, `tdsl::net::tdsl_netimpl_asio`,
  `tdsl::net::tdsl_netimpl_asio_tls`

Many public types live in the `tdsl::detail` namespace and are re-exported
under shorter names in `tdsl` (see `tdslite.hpp`).
