/**
 * ____________________________________________________
 * Fuzz target: the login response
 *
 * The input is what the server sends after the LOGIN7
 * request: LOGINACK, ENVCHANGE, INFO and ERROR tokens,
 * possibly in several packets. After a login that the
 * input accepts, a query reads whatever input is left.
 *
 * Input: 2 bytes of options, then the server's bytes.
 *   bit 0: a strict (TDS 8.0) connection
 *   bit 1: a 512-byte network buffer instead of 4096
 * Second byte: see tdsl_fuzz::apply_options2() (column
 * names, allocation failures).
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#include "fuzz_net.hpp"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t * data, size_t size) {
    if (size < 2) {
        return 0;
    }
    const uint8_t options = data [0];
    static uint8_t buf [4096];
    tdsl_fuzz::driver driver{
        tdsl::byte_span{buf, static_cast<tdsl::uint32_t>((options & 2) ? 512 : sizeof(buf))}};
    driver.network().strict = (options & 1) != 0;
    driver.network().set_input(data + 2, size - 2);
    tdsl_fuzz::apply_options2(driver, data [1]);
    driver.set_info_callback(&tdsl_fuzz::read_info, nullptr);

    auto params        = tdsl_fuzz::login_parameters();
    params.packet_size = (options & 2) ? 512 : 4096;
    if (driver.connect(params) == tdsl_fuzz::driver::e_driver_error_code::success) {
        driver.execute_query(tdsl::string_view{"SELECT 1"}, &tdsl_fuzz::read_row, nullptr);
    }
    tdsl_fuzz::alloc_budget() = -1;
    return 0;
}
