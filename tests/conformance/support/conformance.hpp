/**
 * _________________________________________________
 * TDS 7.1 conformance harness: test fixture
 *
 * Wires the real tdslite driver to the fake server and
 * provides:
 *  - TDS_SPEC(section, req_id): tags a test with the spec
 *    section and requirement ID(s) it checks. The tags are
 *    written to the gtest XML/JSON report as properties
 *    (spec_section, requirement), giving a machine-readable
 *    traceability matrix (see REQUIREMENTS.md).
 *  - automatic failure on any wire violation recorded by
 *    the fake server (packet header checks, sequencing).
 *  - helpers to log in and run requests with one call.
 *
 * @file   conformance.hpp
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#ifndef TDSL_CONFORMANCE_CONFORMANCE_HPP
#define TDSL_CONFORMANCE_CONFORMANCE_HPP

#include "wire.hpp"
#include "tds71_spec.hpp"
#include "fake_server.hpp"
#include "server_tokens.hpp"
#include "client_messages.hpp"
#include "deviations.hpp"

#include <tdslite/detail/tdsl_driver.hpp>

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

/**
 * Tag the current test with the MS-TDS section and requirement
 * ID(s) (comma separated) it verifies.
 */
#define TDS_SPEC(section, reqs)                                                                    \
    do {                                                                                           \
        ::testing::Test::RecordProperty("spec_section", section);                                 \
        ::testing::Test::RecordProperty("requirement", reqs);                                     \
    } while (0)

namespace tds71 {

    /**
     * A tdsl::string_view over a runtime NUL-terminated string
     */
    inline tdsl::string_view sv(const char * s) {
        return tdsl::string_view{
            tdsl::char_view{s, static_cast<tdsl::uint32_t>(std::char_traits<char>::length(s))}};
    }

    inline tdsl::string_view sv(const std::string & s) {
        return tdsl::string_view{
            tdsl::char_view{s.data(), static_cast<tdsl::uint32_t>(s.size())}};
    }

    using driver_t     = tdsl::detail::tdsl_driver<loopback_net>;
    using conn_params  = driver_t::connection_parameters;
    using wconn_params = driver_t::wconnection_parameters;

    /**
     * Everything the row callback saw, as plain data
     */
    struct captured_row {
        std::vector<bytes> fields;
        std::vector<bool> nulls;
    };

    struct captured_info {
        std::uint32_t number = 0;
        std::uint8_t state   = 0;
        std::uint8_t class_  = 0;
        std::u16string msgtext, server_name, proc_name;
        std::uint32_t line_number = 0;
    };

    // --------------------------------------------------------------------------------

    struct conformance_test : public ::testing::Test {

        // The network buffer size. Large by default so that the tests
        // exercise the protocol, not the buffer limits; tests about
        // limits shrink it before calling make_driver().
        std::size_t buffer_size = 16384;

        fake_server server;
        std::vector<std::uint8_t> netbuf;
        std::unique_ptr<driver_t> driver;

        std::vector<captured_row> rows;
        std::vector<captured_info> infos;
        std::vector<std::u16string> column_names;
        // Column info of the last result set seen by the row callback, so
        // tests can check how tdslite interprets a value (e.g. sql_money)
        std::vector<tdsl::tds_column_info> columns;

        driver_t & make_driver() {
            netbuf.assign(buffer_size, 0);
            driver.reset(new driver_t(server, tdsl::byte_span{netbuf.data(), netbuf.size()}));
            driver->set_info_callback(&info_cb, this);
            return *driver;
        }

        driver_t & drv() {
            return driver ? *driver : make_driver();
        }

        static conn_params default_params() {
            conn_params p;
            p.server_name = "conformance.example";
            p.db_name     = "master";
            p.user_name   = "sa";
            p.password    = "secret";
            p.app_name    = "tds71-conformance";
            p.client_name = "harness";
            p.conn_retry_count    = 1;
            p.conn_retry_delay_ms = 0;
            return p;
        }

        /**
         * Script a successful login response and connect.
         *
         * @returns the LOGIN7 message the client sent
         */
        const client_message & login(const conn_params & p = default_params(),
                                     bytes login_response = standard_login_response()) {
            server.then_respond(packetize(k_pkt_tabular_result, login_response));
            const auto r = drv().connect(p);
            EXPECT_EQ(r, driver_t::e_driver_error_code::success) << "login failed";
            EXPECT_FALSE(server.messages.empty());
            return server.messages.back();
        }

        /**
         * Run a SQL batch against a scripted response
         */
        driver_t::sql_command_query_result query(const char * sql, bytes response_tokens) {
            server.then_respond(packetize(k_pkt_tabular_result, response_tokens));
            return drv().execute_query(sv(sql), &row_cb, this);
        }

        const client_message & last_request() const {
            return server.messages.back();
        }

        // ----- callbacks -----------------------------------------------------------

        static void row_cb(void * self_ptr, const tdsl::tds_colmetadata_token & md,
                           const tdsl::tdsl_row & row) {
            auto & self = *static_cast<conformance_test *>(self_ptr);
            captured_row r;
            for (const auto & f : row) {
                r.nulls.push_back(f.is_null());
                // A field is a view over its value's bytes
                r.fields.emplace_back(f.begin(), f.end());
            }
            self.rows.push_back(std::move(r));
            self.columns.assign(md.columns.begin(), md.columns.end());
            if (self.column_names.empty() && md.column_names) {
                for (tdsl::uint32_t i = 0; i < md.columns.size(); i++) {
                    const auto & cn = md.column_names [i];
                    std::u16string s;
                    for (tdsl::size_t c = 0; c < cn.size(); c++) {
                        s.push_back(static_cast<char16_t>(cn [c]));
                    }
                    self.column_names.push_back(s);
                }
            }
        }

        static void info_cb(void * self_ptr, const tdsl::tds_info_token & t) noexcept {
            auto & self = *static_cast<conformance_test *>(self_ptr);
            captured_info ci;
            ci.number      = t.number;
            ci.state       = t.state;
            ci.class_      = t.class_;
            ci.line_number = t.line_number;
            auto conv      = [](const tdsl::u16le_view & v) {
                std::u16string s;
                for (tdsl::size_t i = 0; i < v.size(); i++) {
                    s.push_back(static_cast<char16_t>(v [i]));
                }
                return s;
            };
            ci.msgtext     = conv(t.msgtext);
            ci.server_name = conv(t.server_name);
            ci.proc_name   = conv(t.proc_name);
            self.infos.push_back(ci);
        }

        // ----- teardown: wire violations fail the test -----------------------------

        void TearDown() override {
            std::string deviations_seen;
            for (const auto & v : server.violations) {
                if (not v.deviation.empty() && find_deviation(v.deviation.c_str()) &&
                    not strict_mode()) {
                    // A known deviation: reported, not failed (see deviations.hpp)
                    deviations_seen += v.deviation + ": " + v.text + "\n";
                    continue;
                }
                ADD_FAILURE() << "wire violation: " << v.text;
            }
            if (not deviations_seen.empty()) {
                ::testing::Test::RecordProperty("wire_deviations", deviations_seen);
            }
            if (not server.advisories.empty()) {
                std::string all;
                for (const auto & a : server.advisories) {
                    all += a + "\n";
                }
                ::testing::Test::RecordProperty("advisories", all);
            }
        }
    };

} // namespace tds71

#endif
