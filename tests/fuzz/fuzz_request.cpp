/**
 * ____________________________________________________
 * Fuzz target: what the program asks for
 *
 * The other targets fuzz the server's side. This one fuzzes
 * what a program passes to tdslite: the login parameters,
 * the packet size, the command text, the RPC mode and the
 * parameter bindings (any type, size and value: a binding
 * can be built by hand). tdslite must reject what it can't
 * encode, and encode the rest within its buffer.
 *
 * Input:
 *   options      u8   bit 0: strict connection
 *                     bit 1: 512-byte network buffer
 *                     bit 2: UTF-16 login parameters and command
 *                     bits 3-4: RPC mode executesql, prepexec,
 *                               a SQL batch (no parameters),
 *                               or executesql
 *   options2     u8   see tdsl_fuzz::apply_options2()
 *   5 strings         server, database, user, password and
 *                     application name: u8 length in
 *                     characters, then the characters
 *   packet size  u16
 *   command           u16 length in characters, then them
 *   parameters   u8   count (at most 8), then for each:
 *                     type u8, type size u32, value length
 *                     u16, then the value
 *   the rest          the server's response to the command,
 *                     after a canned login
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#include "fuzz_net.hpp"

#include <vector>

namespace {

    using tdsl_fuzz::input_reader;

    /// A string from the input: narrow, or UTF-16 copied out so that it
    /// is aligned
    struct fuzz_string {
        const uint8_t * narrow = nullptr;
        std::vector<char16_t> wide;
        uint32_t chars = 0;

        void read(input_reader & in, size_t chars_wanted, bool is_wide) {
            size_t n = is_wide ? chars_wanted * 2 : chars_wanted;
            const uint8_t * p = in.take(n);
            if (is_wide) {
                chars = static_cast<uint32_t>(n / 2);
                wide.resize(chars);
                if (chars) {
                    std::memcpy(wide.data(), p, chars * 2);
                }
            }
            else {
                chars  = static_cast<uint32_t>(n);
                narrow = p;
            }
        }

        tdsl::string_view sv() const noexcept {
            return tdsl::string_view{reinterpret_cast<const char *>(narrow), chars};
        }

        tdsl::wstring_view wsv() const noexcept {
            return tdsl::wstring_view{wide.data(), chars};
        }
    };

    template <typename Params, typename Get>
    void set_login(Params & p, fuzz_string (&s) [5], Get get) {
        p.server_name = get(s [0]);
        p.db_name     = get(s [1]);
        p.user_name   = get(s [2]);
        p.password    = get(s [3]);
        p.app_name    = get(s [4]);
    }

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t * data, size_t size) {
    input_reader in{data, size};
    const uint8_t options  = in.u8();
    const uint8_t options2 = in.u8();
    const bool small       = (options & 2) != 0;
    const bool wide        = (options & 4) != 0;
    const int mode         = (options >> 3) & 3;

    fuzz_string login [5];
    for (auto & s : login) {
        s.read(in, in.u8(), wide);
    }
    const uint16_t packet_size = in.u16();
    fuzz_string command;
    command.read(in, in.u16(), wide);

    tdsl::sql_parameter_binding params [8] = {};
    const uint8_t param_count              = in.u8() % 9;
    for (uint8_t i = 0; i < param_count; i++) {
        params [i].type      = static_cast<tdsl::detail::e_tds_data_type>(in.u8());
        params [i].type_size = in.u32();
        size_t n             = in.u16();
        const uint8_t * p    = in.take(n);
        params [i].value     = tdsl::byte_view{p, static_cast<tdsl::uint32_t>(n)};
    }

    // The canned login, then the rest of the input
    std::vector<uint8_t> server(std::begin(tdsl_fuzz::canned_login),
                                std::end(tdsl_fuzz::canned_login));
    server.insert(server.end(), in.data, in.data + in.size);

    static uint8_t buf [4096];
    tdsl_fuzz::driver driver{
        tdsl::byte_span{buf, static_cast<tdsl::uint32_t>(small ? 512 : sizeof(buf))}};
    driver.network().strict = (options & 1) != 0;
    driver.network().set_input(server.data(), server.size());
    driver.set_info_callback(&tdsl_fuzz::read_info, nullptr);

    using e_code = tdsl_fuzz::driver::e_driver_error_code;
    e_code connected;
    if (wide) {
        tdsl_fuzz::driver::wconnection_parameters p;
        set_login(p, login, [](const fuzz_string & s) { return s.wsv(); });
        p.packet_size         = packet_size;
        p.conn_retry_count    = 1;
        p.conn_retry_delay_ms = 0;
        connected             = driver.connect(p);
    }
    else {
        tdsl_fuzz::driver::connection_parameters p;
        set_login(p, login, [](const fuzz_string & s) { return s.sv(); });
        p.packet_size         = packet_size;
        p.conn_retry_count    = 1;
        p.conn_retry_delay_ms = 0;
        connected             = driver.connect(p);
    }
    if (not(connected == e_code::success)) {
        return 0; // a login parameter was rejected
    }
    tdsl_fuzz::apply_options2(driver, options2);

    const auto rpc_mode = mode == 1 ? tdsl_fuzz::driver::sql_command_rpc_mode::prepexec
                                    : tdsl_fuzz::driver::sql_command_rpc_mode::executesql;
    const tdsl::span<tdsl::sql_parameter_binding> bindings{params, param_count};
    if (wide) {
        if (mode == 2) {
            driver.execute_query(command.wsv(), &tdsl_fuzz::read_row, nullptr);
        }
        else {
            driver.execute_rpc(command.wsv(), bindings, rpc_mode, &tdsl_fuzz::read_row, nullptr);
        }
    }
    else {
        if (mode == 2) {
            driver.execute_query(command.sv(), &tdsl_fuzz::read_row, nullptr);
        }
        else {
            driver.execute_rpc(command.sv(), bindings, rpc_mode, &tdsl_fuzz::read_row, nullptr);
        }
    }
    tdsl_fuzz::alloc_budget() = -1;
    return 0;
}
