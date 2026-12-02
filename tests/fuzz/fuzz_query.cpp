/**
 * ____________________________________________________
 * Fuzz target: query and RPC responses
 *
 * Logs in with a canned response, then the input is what
 * the server sends for the requests: COLMETADATA, ROW,
 * NBCROW, DONE, INFO, ERROR, ... Up to three requests
 * read it in turn, so the state a response leaves behind
 * (e.g. a column set, a broken packet) meets the next one.
 *
 * Input: 2 bytes of options, then the server's bytes.
 *   bit 0: a strict (TDS 8.0) connection: TDS 7.2 framing
 *   bit 1: a 512-byte network buffer instead of 4096
 *   bits 2-3: the kind of request: a SQL batch, an RPC
 *             with parameters, or one of each
 * Second byte: see tdsl_fuzz::apply_options2() (column
 * names, allocation failures).
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#include "fuzz_net.hpp"

#include <vector>

namespace {

    void run_rpc(tdsl_fuzz::driver & driver) {
        tdsl::sql_parameter_int i{42};
        tdsl::sql_parameter_varchar s{tdsl::string_view{"fuzz"}};
        tdsl::sql_parameter_binding params [] = {i, s};
        driver.execute_rpc(tdsl::string_view{"SELECT @p0, @p1"},
                           tdsl::span<tdsl::sql_parameter_binding>{params},
                           tdsl_fuzz::driver::sql_command_rpc_mode::executesql,
                           &tdsl_fuzz::read_row, nullptr);
    }

    void run_query(tdsl_fuzz::driver & driver) {
        driver.execute_query(tdsl::string_view{"SELECT 1"}, &tdsl_fuzz::read_row, nullptr);
    }

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t * data, size_t size) {
    if (size < 2) {
        return 0;
    }
    const uint8_t options = data [0];
    const bool small      = (options & 2) != 0;
    const int kind        = (options >> 2) & 3;

    // The canned login, then the input
    std::vector<uint8_t> server(std::begin(tdsl_fuzz::canned_login),
                                std::end(tdsl_fuzz::canned_login));
    server.insert(server.end(), data + 2, data + size);

    static uint8_t buf [4096];
    tdsl_fuzz::driver driver{
        tdsl::byte_span{buf, static_cast<tdsl::uint32_t>(small ? 512 : sizeof(buf))}};
    driver.network().strict = (options & 1) != 0;
    driver.network().set_input(server.data(), server.size());
    driver.set_info_callback(&tdsl_fuzz::read_info, nullptr);
    // After the login: the canned login must not fail for lack of memory
    const uint8_t options2 = data [1];

    auto params        = tdsl_fuzz::login_parameters();
    params.packet_size = small ? 512 : 4096;
    if (not(driver.connect(params) == tdsl_fuzz::driver::e_driver_error_code::success)) {
        __builtin_trap(); // the canned login must work
    }
    tdsl_fuzz::apply_options2(driver, options2);
    for (int n = 0; n < 3; n++) {
        if (kind == 1 || (kind == 2 && n % 2 == 1)) {
            run_rpc(driver);
        } else {
            run_query(driver);
        }
    }
    tdsl_fuzz::alloc_budget() = -1;
    return 0;
}
