/**
 * ____________________________________________________
 * The "API at a glance" of the C++ API reference page
 * (docs/reference/api.md): every public call of the
 * driver, in one compilable file. CI compiles it, so the
 * page can't drift from the library.
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#include <tdslite-net/socket/tdsl_netimpl_socket.hpp>

// --8<-- [start:glance]
// The driver: tdsl::driver<NetImpl>, with a network backend as NetImpl.
// tdsl::socket_driver, tdsl::esp_tls_driver and tdsl::arduino_driver<Client>
// are ready-made aliases.
static tdsl::uint8_t net_buf [4096] = {};
static tdsl::socket_driver driver{net_buf}; // the backend takes the buffer

// Callback types
void on_info(void * user, const tdsl::tds_info_token & msg) noexcept;
void on_row(void * user, const tdsl::tds_colmetadata_token & columns, const tdsl::tdsl_row & row);

void api_at_a_glance() {
    using driver_t = decltype(driver);

    // Server messages (errors included) go to the info callback
    driver.set_info_callback(on_info, /*user=*/nullptr);

    // Read column names into tds_colmetadata_token::column_names (off by default)
    driver.option_set_read_column_names(true);

    // Backend options, before connect (here: BSD sockets timeouts)
    driver.network().set_socket_timeouts(/*connect_ms=*/10000, /*io_ms=*/30000);

    // Connect and log in. Also progmem_connection_parameters (TDSL_PMEMSTR
    // strings) and wconnection_parameters (UTF-16 strings).
    driver_t::connection_parameters params;
    params.server_name         = "db.example"; // required
    params.port                = 1433;
    params.user_name           = "sa";
    params.password            = "<password>";
    params.db_name             = "master";
    params.app_name            = "my app";
    params.packet_size         = 4096; // 512 - 32767
    params.conn_retry_count    = 10;
    params.conn_retry_delay_ms = 3000;
    const driver_t::e_driver_error_code cr = driver.connect(params);
    if (not(cr == driver_t::e_driver_error_code::success)) {
        // connection_failed, login_failed, connection_param_*
        return;
    }

    // A SQL batch. The row callback and its user pointer are optional.
    const auto qr = driver.execute_query("SELECT id, name FROM fruits", on_row, /*user=*/nullptr);
    if (qr) {
        const tdsl::uint32_t rows = qr.affected_rows;
        (void) rows;
    } else {
        // qr.request_too_large, qr.network_error, qr.response_error,
        // or none of them: SQL Server reported an error
    }

    // A parameterized query (sp_executesql). Parameters are @p0, @p1, ...
    tdsl::sql_parameter_varchar name{"apple"};
    tdsl::sql_parameter_int stock{12};
    tdsl::sql_parameter_binding bindings []{name, stock};
    const auto rr = driver.execute_rpc(
        tdsl::string_view{"SELECT id FROM fruits WHERE name = @p0 AND stock > @p1"}, bindings,
        tdsl::rpc_mode::executesql, on_row, /*user=*/nullptr);
    if (rr) {
        const tdsl::uint32_t rows = rr.get();
        (void) rows;
    } else {
        const tdsl::detail::e_rpc_error_code why = rr.error(); // e.g. server_error
        (void) why;
    }
}

void on_row(void *, const tdsl::tds_colmetadata_token & columns, const tdsl::tdsl_row & row) {
    const tdsl::uint32_t column_count = columns.columns.size();
    const tdsl::uint32_t field_count  = row.size();
    const tdsl::tdsl_field & field    = row [0];
    const bool is_null                = field.is_null();
    // Numbers: the C++ type must have the size of the column
    const tdsl::int32_t number        = field.as<tdsl::int32_t>();
    // varchar: not NUL-terminated
    const tdsl::char_view text        = row [1].as<tdsl::char_view>();
    // nvarchar: UTF-16
    const tdsl::u16le_view wide       = row [1].as<tdsl::u16le_view>();
    // money: integer(), fraction()
    const tdsl::sql_money money       = row [1].as<tdsl::sql_money>();
    // binary and other raw types: the field itself, data() and size_bytes()
    const tdsl::uint32_t raw_size     = field.size_bytes();
    (void) column_count, (void) field_count, (void) is_null, (void) number;
    (void) text, (void) wide, (void) money, (void) raw_size;
}

void on_info(void *, const tdsl::tds_info_token & msg) noexcept {
    // msg.number (e.g. 18456), msg.state, msg.class_ (severity), msg.line_number,
    // msg.msgtext, msg.server_name, msg.proc_name (UTF-16 views)
    const bool error = msg.is_error(); // severity above 10
    (void) error;
}
// --8<-- [end:glance]
