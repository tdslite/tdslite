/**
 * ____________________________________________________
 * Fault-injection client: runs a fixed workload through a
 * proxy that injects network faults (run_faults.py drives
 * Toxiproxy), and checks every result.
 *
 * The workload: log in, a 500-row query that spans many
 * packets, an RPC with parameters, a query that fails with
 * an error, and a PRINT. Each step prints one line:
 *
 *   step <name> ok <ms>
 *   step <name> fail <reason> <ms>
 *   step <name> wrong <what> <ms>    <- data reported as
 *                                       success, but wrong
 *
 * After the workload it prints "phase1 done" and waits for
 * a line on stdin (the runner removes the fault), then
 * reconnects with the same driver and runs it again,
 * printing "phase2 ok" if every step succeeded.
 *
 * Usage: fault_client <host> <port> <sa password> <io timeout ms>
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#include <tdslite/tdslite.hpp>
#include <tdslite-net/socket/tdsl_netimpl_socket.hpp>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

namespace {

    tdsl::uint8_t net_buf [8192] = {};
    tdsl::socket_driver driver{net_buf};

    tdsl::string_view sv(const char * s) {
        return tdsl::string_view{s, static_cast<tdsl::uint32_t>(std::strlen(s))};
    }

    using clock_type = std::chrono::steady_clock;

    long elapsed_ms(clock_type::time_point since) {
        return static_cast<long>(
            std::chrono::duration_cast<std::chrono::milliseconds>(clock_type::now() - since)
                .count());
    }

    /// Prints a step's outcome. Returns whether it succeeded.
    bool report(const char * step, const char * outcome, const std::string & detail,
                clock_type::time_point start) {
        std::printf("step %s %s%s%s %ld\n", step, outcome, detail.empty() ? "" : " ",
                    detail.c_str(), elapsed_ms(start));
        std::fflush(stdout);
        return std::strcmp(outcome, "ok") == 0;
    }

    // --------------------------------------------------------------------------------

    constexpr int k_rows = 500;

    /// n, n * 7 (BIGINT), n % 50 x's (NVARCHAR), n as text (VARCHAR)
    const char * k_rows_query =
        "SELECT TOP (500) t.n, CAST(t.n AS BIGINT) * 7, REPLICATE(N'x', t.n % 50), "
        "CAST(t.n AS VARCHAR(10)) FROM (SELECT ROW_NUMBER() OVER (ORDER BY (SELECT NULL)) AS n "
        "FROM sys.all_objects a CROSS JOIN sys.all_objects b) t ORDER BY t.n";

    struct rows_state {
        int rows       = 0;
        int next       = 1;
        bool bad       = false;
        std::string why;
    };

    void check_row(void * u, const tdsl::tds_colmetadata_token & colmd,
                   const tdsl::tdsl_row & row) noexcept {
        auto & s = *static_cast<rows_state *>(u);
        s.rows++;
        if (s.bad) {
            return;
        }
        const int n = s.next++;
        if (colmd.columns.size() != 4 || row.size() != 4) {
            s.bad = true;
            s.why = "columns";
            return;
        }
        const auto text  = row [2].as<tdsl::u16le_view>();
        const auto digit = row [3].as<tdsl::char_view>();
        const std::string expected_digits = std::to_string(n);
        bool ok = row [0].as<tdsl::int32_t>() == n && row [1].as<tdsl::int64_t>() == n * 7LL &&
                  static_cast<int>(text.size()) == n % 50 &&
                  std::string(digit.data(), digit.size()) == expected_digits;
        for (const char16_t c : text) {
            ok = ok && c == u'x';
        }
        if (not ok) {
            s.bad = true;
            s.why = "row" + std::to_string(n);
        }
    }

    bool step_rows() {
        const auto start = clock_type::now();
        rows_state s;
        const auto r = driver.execute_query(sv(k_rows_query), &check_row, &s);
        if (not r) {
            return report("rows", "fail", r.network_error ? "network" : "response", start);
        }
        if (s.bad || s.rows != k_rows || r.affected_rows != k_rows) {
            return report("rows", "wrong",
                          s.bad ? s.why
                                : "count" + std::to_string(s.rows) + "/" +
                                      std::to_string(r.affected_rows),
                          start);
        }
        return report("rows", "ok", "", start);
    }

    // --------------------------------------------------------------------------------

    struct rpc_state {
        int rows = 0;
        bool bad = false;
    };

    bool step_rpc() {
        const auto start = clock_type::now();
        tdsl::sql_parameter_int i{41};
        tdsl::sql_parameter_varchar v{tdsl::string_view{"fault"}};
        tdsl::sql_parameter_binding params [] = {i, v};
        rpc_state s;
        const auto r = driver.execute_rpc(
            sv("SELECT @p0 + 1, @p1"), tdsl::span<tdsl::sql_parameter_binding>{params},
            tdsl::socket_driver::sql_command_rpc_mode::executesql,
            [](void * u, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) noexcept {
                auto & st = *static_cast<rpc_state *>(u);
                st.rows++;
                const auto text = row [1].as<tdsl::char_view>();
                st.bad          = st.bad || row.size() != 2 || row [0].as<tdsl::int32_t>() != 42 ||
                         std::string(text.data(), text.size()) != "fault";
            },
            &s);
        if (not r) {
            return report("rpc", "fail", "error" + std::to_string(static_cast<int>(r.error())),
                          start);
        }
        if (s.bad || s.rows != 1) {
            return report("rpc", "wrong", "rows" + std::to_string(s.rows), start);
        }
        return report("rpc", "ok", "", start);
    }

    // --------------------------------------------------------------------------------

    struct info_state {
        bool error_50001 = false;
        bool print       = false;
    };

    info_state infos;

    bool step_error() {
        const auto start  = clock_type::now();
        infos.error_50001 = false;
        const auto r      = driver.execute_query(sv("THROW 50001, 'fault-injection', 1"));
        if (r.network_error) {
            return report("error", "fail", "network", start);
        }
        // Must not be reported as success, and must carry the server's error
        if (r || not infos.error_50001) {
            return report("error", "wrong", r ? "success" : "no-error-token", start);
        }
        return report("error", "ok", "", start);
    }

    bool step_print() {
        const auto start = clock_type::now();
        infos.print      = false;
        const auto r     = driver.execute_query(sv("PRINT 'fault-injection'"));
        if (not r) {
            return report("print", "fail", r.network_error ? "network" : "response", start);
        }
        if (not infos.print) {
            return report("print", "wrong", "no-info-token", start);
        }
        return report("print", "ok", "", start);
    }

    // --------------------------------------------------------------------------------

    tdsl::socket_driver::connection_parameters params;

    bool step_login() {
        const auto start = clock_type::now();
        const auto r     = driver.connect(params);
        if (not(r == tdsl::socket_driver::e_driver_error_code::success)) {
            return report("login", "fail", "code" + std::to_string(static_cast<int>(r)), start);
        }
        return report("login", "ok", "", start);
    }

    /// The workload. Stops at the first failed step: the connection is gone
    /// or unusable. Returns whether all steps succeeded.
    bool workload() {
        return step_login() && step_rows() && step_rpc() && step_error() && step_print() &&
               step_rows();
    }

} // namespace

int main(int argc, char ** argv) {
    if (argc < 5) {
        std::fprintf(stderr, "usage: %s <host> <port> <sa password> <io timeout ms>\n", argv [0]);
        return EXIT_FAILURE;
    }
    params.server_name         = sv(argv [1]);
    params.port                = static_cast<tdsl::uint16_t>(std::atoi(argv [2]));
    params.user_name           = "sa";
    params.password            = sv(argv [3]);
    params.db_name             = "tempdb";
    params.app_name            = "tdslite-fault-injection";
    params.conn_retry_count    = 1;
    params.conn_retry_delay_ms = 0;
    const auto io_timeout      = static_cast<tdsl::uint32_t>(std::atoi(argv [4]));
    driver.network().set_socket_timeouts(io_timeout, io_timeout);

    driver.set_info_callback(
        [](void *, const tdsl::tds_info_token & t) noexcept {
            if (t.number == 50001) {
                infos.error_50001 = true;
            }
            if (t.number == 0 && t.class_ == 0) {
                infos.print = true;
            }
        },
        nullptr);

    workload();
    std::printf("phase1 done\n");
    std::fflush(stdout);

    std::string line;
    std::getline(std::cin, line);

    const bool ok = workload();
    std::printf("phase2 %s\n", ok ? "ok" : "fail");
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
