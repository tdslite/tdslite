/**
 * ____________________________________________________
 * command_context integration tests
 *
 * @file   it_tdsl_command_context.cpp
 * @author mkg <me@mustafagilor.com>
 * @date   23.05.2022
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

// #define TDSL_DEBUG_PRINT_ENABLED

#include <tdslite/detail/tdsl_login_context.hpp>
#include <tdslite/detail/tdsl_command_context.hpp>
#include <tdslite-net/asio/tdsl_netimpl_asio.hpp>
#include <tdslite/util/tdsl_expected.hpp>
#include <tdslite/util/tdsl_hex_dump.hpp>
#include <tdslite/detail/sqltypes/sql_decimal.hpp>
#include <tdslite/detail/sqltypes/sql_money.hpp>
#include <vector>
#include <tdslite/detail/sqltypes/sql_datetime.hpp>
#include <tdslite/detail/sqltypes/sql_smalldatetime.hpp>

#include <gtest/gtest.h>
#include <gmock/gmock.h>

#include <chrono>
#include <cstring>
#include <string>

/**
 * The type of the unit-under-test
 */
using uut_t       = tdsl::detail::command_context<tdsl::net::tdsl_netimpl_asio>;
using login_ctx_t = tdsl::detail::login_context<tdsl::net::tdsl_netimpl_asio>;
using tds_ctx_t   = uut_t::tds_context_type;

// --------------------------------------------------------------------------------

static void default_row_callback(void *, uut_t::column_metadata_cref colmd,
                                 uut_t::row_cref row_data) {
#ifdef TDSL_TEST_VERBOSE_OUTPUT
    std::printf("colcnt %d\n", colmd.columns.size());
    std::printf("row with %d fields\n", row_data.size());
    for (tdsl::uint32_t i = 0; i < row_data.size(); i++) {
        std::printf("%d: ", i);
        tdsl::util::hexprint(row_data [i].data(), row_data [i].size());
    }
    std::printf("\n");
#else
    (void) colmd;
    (void) row_data;
#endif
}

/**
 * Credentials for internal mssql 2022
 *
 * @return const login_ctx_t::login_parameters&
 */
static inline auto mssql_2022_creds() -> const login_ctx_t::login_parameters & {
    static login_ctx_t::login_parameters params = [] {
        login_ctx_t::login_parameters p;
        p.server_name  = "mssql-2022";
        p.user_name    = "sa";
        p.password     = "2022-tds-lite-test!";
        p.client_name  = "tdslite integration test case";
        p.app_name     = "tdslite integration test";
        p.library_name = "tdslite";
        p.db_name      = "master";
        return p;
    }();

    return params;
}

/**
 * tds_command_context integration tests.
 *
 * NOTE: Prefix all table names with single `#` so
 * the table becomes a session-specific temporary table.
 * Otherwise, concurrent tests running in parallel can step
 * each other's feet.
 */
namespace {
    /**
     * sql_parameter_binding has a default member initializer, so it isn't an
     * aggregate (no brace initialization) in C++11.
     */
    inline tdsl::detail::sql_parameter_binding make_binding(tdsl::detail::e_tds_data_type type,
                                                            tdsl::byte_view value,
                                                            tdsl::uint32_t type_size) {
        tdsl::detail::sql_parameter_binding pb{};
        pb.type      = type;
        pb.value     = value;
        pb.type_size = type_size;
        return pb;
    }

} // namespace

struct tds_command_ctx_it_fixture : public ::testing::Test {

    virtual void SetUp() override {
        login_ctx_t login{tds_ctx};
        const auto & params = mssql_2022_creds();
        ASSERT_TRUE(tds_ctx.do_connect(params.server_name, /*port=*/1433));
        ASSERT_EQ(login.do_login(params), login_ctx_t::e_login_status::success);
        ASSERT_TRUE(tds_ctx.is_authenticated());
    }

    struct owning_string_view {
        inline operator tdsl::string_view() const noexcept {
            return tdsl::string_view{v.data(), static_cast<tdsl::uint32_t>(v.size())};
        }

        std::string v;
    };

    template <typename... Args>
    static inline owning_string_view cq(Args... args) noexcept {
        std::string result{"CREATE TABLE #"};
        result +=
            std::string(::testing::UnitTest::GetInstance()->current_test_info()->name()) + " (";
        int unpack []{0, (result += (std::string(args) + std::string(",")), 0)...};
        (void) unpack;
        result.pop_back(); // remove last excess comma
        result += ");";
        return {result};
    }

    template <typename... Args>
    static inline owning_string_view iq(Args... args) noexcept {
        std::string result{"INSERT INTO #"};
        result += std::string(::testing::UnitTest::GetInstance()->current_test_info()->name()) +
                  " VALUES(";
        int unpack []{0, (result += (std::string(args) + std::string(",")), 0)...};
        (void) unpack;
        result.pop_back(); // remove last excess comma
        result += ");";
        return {result};
    }

    // template <typename... Args>
    static inline owning_string_view sq(const char * s = "*", const char * w = nullptr,
                                        const char * o = nullptr) noexcept {
        std::string result{"SELECT "};
        result += s;
        result += " FROM #" +
                  std::string(::testing::UnitTest::GetInstance()->current_test_info()->name());
        if (w) {
            result += " WHERE " + std::string(w);
        }
        if (o) {
            result += " ORDER BY " + std::string(o);
        }
        result += ";";
        return {result};
    }

    template <tdsl::uint32_t Times = 1>
    inline tdsl::uint64_t exec(const owning_string_view & query,
                               uut_t::row_callback_fn_t rcb = default_row_callback,
                               void * uptr                  = nullptr) noexcept {
        tdsl::uint64_t total_rows_affected = 0;
        for (tdsl::uint32_t i = 0; i < Times; i++) {

            auto result =
                command_ctx.execute_query(static_cast<tdsl::string_view>(query), rcb, uptr);

            total_rows_affected += result.affected_rows;
        }
        return total_rows_affected;
    }

    template <tdsl::uint32_t Times = 1>
    inline tdsl::uint64_t
    exec_as_one(const owning_string_view & query, void * uptr = nullptr,
                uut_t::row_callback_fn_t rcb = default_row_callback) noexcept {
        std::string q;
        for (tdsl::uint32_t i = 0; i < Times; i++) {
            q += query.v;
        }

        TDSL_DEBUG_PRINTLN("exec_as_one--query length %lu", q.length());

        return command_ctx
            .execute_query(tdsl::string_view{q.data(), static_cast<tdsl::uint32_t>(q.size())}, rcb,
                           uptr)
            .affected_rows;
    }

    tds_ctx_t tds_ctx;
    uut_t command_ctx{tds_ctx};
    tdsl::size_t validator_called_times = {0};

    static inline void validator_called(void * v) noexcept {
        *reinterpret_cast<decltype(validator_called_times) *>(v) =
            *reinterpret_cast<decltype(validator_called_times) *>(v) + 1;
    }
};

TEST_F(tds_command_ctx_it_fixture, ct_int_int) {
    ASSERT_EQ(0, exec(cq("q int", "y int")));
}

TEST_F(tds_command_ctx_it_fixture, cti_int_int) {
    ASSERT_EQ(0, exec(cq("q int", "y int")));
    ASSERT_EQ(1, exec(iq("1", "1")));
}

TEST_F(tds_command_ctx_it_fixture, ctis_int_int) {
    ASSERT_EQ(0, exec(cq("q int", "y int")));
    ASSERT_EQ(3, exec<3>(iq("1", "1")));
}

// data_fill

TEST_F(tds_command_ctx_it_fixture, ctis_varcharn_real) {
    ASSERT_EQ(0, exec(cq("q varchar(255)", "y real")));
    ASSERT_EQ(5, exec<5>(iq("'aaaa'", "0.5")));
    ASSERT_EQ(5, exec(sq()));
}

TEST_F(tds_command_ctx_it_fixture, ctis_decimal_real) {
    ASSERT_EQ(0, exec(cq("q decimal", "y real")));
    ASSERT_EQ(3, exec<3>(iq("1", "0.5")));
    ASSERT_EQ(3, exec(sq()));
}

TEST_F(tds_command_ctx_it_fixture, ctis_guid_varchar_int) {
    ASSERT_EQ(0, exec(cq("q UNIQUEIDENTIFIER", "y varchar(512)", "z int")));
    ASSERT_EQ(3, exec<3>(iq("0x0", "'this is a test'", "0")));
    ASSERT_EQ(3, exec(sq()));
}

TEST_F(tds_command_ctx_it_fixture, ctis_10k_rows_multi_packet) {
    static int callback_invoked = 0;

    auto callback = +[](void *, uut_t::column_metadata_cref colmd, uut_t::row_cref row_data) {
        default_row_callback(nullptr, colmd, row_data);
        callback_invoked++;
    };
    ASSERT_EQ(0, exec(cq("q UNIQUEIDENTIFIER", "y varchar(512)", "z int")));
    ASSERT_EQ(10000, exec<10000>(iq("0x0", "'this is a test'", "0")));
    ASSERT_EQ(10000, exec(sq(), callback));
    ASSERT_EQ(callback_invoked, 10000);
    ASSERT_EQ(500, exec(sq("TOP 500 q,y,z", nullptr, "z"), callback));
    ASSERT_EQ(callback_invoked, 10500);
}

TEST_F(tds_command_ctx_it_fixture, ctis_guid_varchar_int_null) {
    ASSERT_EQ(0, exec(cq("q UNIQUEIDENTIFIER", "y varchar(512)", "z int")));
    ASSERT_EQ(3, exec<3>(iq("NULL", "NULL", "NULL")));
    ASSERT_EQ(3,
              exec(
                  sq(), +[](void *, uut_t::column_metadata_cref colmd, uut_t::row_cref row_data) {
                      default_row_callback(nullptr, colmd, row_data);
                      for (tdsl::uint32_t i = 0; i < row_data.size(); i++) {
                          EXPECT_EQ(true, row_data [i].is_null());
                      }
                  }));
}

TEST_F(tds_command_ctx_it_fixture, ctis_long_query_test) {
    ASSERT_EQ(0, exec(cq("q UNIQUEIDENTIFIER", "y varchar(512)", "z int")));
    ASSERT_EQ(1, exec_as_one<100>(iq("NULL", "NULL", "NULL")));
    ASSERT_EQ(100,
              exec(
                  sq(), +[](void *, uut_t::column_metadata_cref colmd, uut_t::row_cref row_data) {
                      default_row_callback(nullptr, colmd, row_data);
                      for (tdsl::uint32_t i = 0; i < row_data.size(); i++) {
                          EXPECT_EQ(true, row_data [i].is_null());
                      }
                  }));
}

// ------------------------------
// Exact numerics
// numeric,   ,decimal
// smallmoney, , money

// --------------------------------------------------------------------------------
TEST_F(tds_command_ctx_it_fixture, exact_numerics_bit) {
    auto validator = +[](void * b, uut_t::column_metadata_cref c, uut_t::row_cref r) {
        validator_called(b);
        ASSERT_EQ(c.columns.size(), 2);
        ASSERT_EQ(r.size(), 2);
        EXPECT_EQ(r [0].as<bool>(), true);
        EXPECT_EQ(r [1].as<bool>(), false);
    };
    ASSERT_EQ(0, exec(cq("q bit", "y bit")));
    ASSERT_EQ(1, exec(iq("'true'", "'false'")));
    ASSERT_EQ(1, exec(sq(), validator, &validator_called_times));
    ASSERT_EQ(1, validator_called_times);
}

// --------------------------------------------------------------------------------
TEST_F(tds_command_ctx_it_fixture, exact_numerics_tinyint) {
    auto validator = +[](void * b, uut_t::column_metadata_cref c, uut_t::row_cref r) {
        validator_called(b);
        ASSERT_EQ(c.columns.size(), 2);
        ASSERT_EQ(r.size(), 2);
        EXPECT_EQ(r [0].as<tdsl::uint8_t>(), tdsl::numeric_limits::min_value<tdsl::uint8_t>());
        EXPECT_EQ(r [1].as<tdsl::uint8_t>(), tdsl::numeric_limits::max_value<tdsl::uint8_t>());
    };
    ASSERT_EQ(0, exec(cq("q tinyint", "y tinyint")));
    ASSERT_EQ(1, exec(iq("0", "255")));
    ASSERT_EQ(1, exec(sq(), validator, &validator_called_times));
    ASSERT_EQ(1, validator_called_times);
}

// --------------------------------------------------------------------------------
TEST_F(tds_command_ctx_it_fixture, exact_numerics_smallint) {
    auto validator = +[](void * b, uut_t::column_metadata_cref c, uut_t::row_cref r) {
        validator_called(b);
        ASSERT_EQ(c.columns.size(), 2);
        ASSERT_EQ(r.size(), 2);
        EXPECT_EQ(r [0].as<tdsl::int16_t>(), tdsl::numeric_limits::min_value<tdsl::int16_t>());
        EXPECT_EQ(r [1].as<tdsl::int16_t>(), tdsl::numeric_limits::max_value<tdsl::int16_t>());
    };
    ASSERT_EQ(0, exec(cq("q smallint", "y smallint")));
    ASSERT_EQ(1, exec(iq("-32768", "32767")));
    ASSERT_EQ(1, exec(sq(), validator, &validator_called_times));
    ASSERT_EQ(1, validator_called_times);
}

// --------------------------------------------------------------------------------
TEST_F(tds_command_ctx_it_fixture, exact_numerics_int) {
    auto validator = +[](void * b, uut_t::column_metadata_cref c, uut_t::row_cref r) {
        validator_called(b);
        ASSERT_EQ(c.columns.size(), 2);
        ASSERT_EQ(r.size(), 2);
        EXPECT_EQ(r [0].as<tdsl::int32_t>(), tdsl::numeric_limits::min_value<tdsl::int32_t>());
        EXPECT_EQ(r [1].as<tdsl::int32_t>(), tdsl::numeric_limits::max_value<tdsl::int32_t>());
    };
    ASSERT_EQ(0, exec(cq("q int", "y int")));
    ASSERT_EQ(1, exec(iq("-2147483648", "2147483647")));
    ASSERT_EQ(1, exec(sq(), validator, &validator_called_times));
    ASSERT_EQ(1, validator_called_times);
}

// --------------------------------------------------------------------------------
TEST_F(tds_command_ctx_it_fixture, exact_numerics_bigint) {
    auto validator = +[](void * b, uut_t::column_metadata_cref c, uut_t::row_cref r) {
        validator_called(b);
        ASSERT_EQ(c.columns.size(), 2);
        ASSERT_EQ(r.size(), 2);
        EXPECT_EQ(r [0].as<tdsl::int64_t>(), tdsl::numeric_limits::min_value<tdsl::int64_t>());
        EXPECT_EQ(r [1].as<tdsl::int64_t>(), tdsl::numeric_limits::max_value<tdsl::int64_t>());
    };
    ASSERT_EQ(0, exec(cq("q bigint", "y bigint")));
    ASSERT_EQ(1, exec(iq("-9223372036854775808", "9223372036854775807")));
    ASSERT_EQ(1, exec(sq(), validator, &validator_called_times));
    ASSERT_EQ(1, validator_called_times);
}

// --------------------------------------------------------------------------------
TEST_F(tds_command_ctx_it_fixture, exact_numerics_numeric) {
    /**
    * Precision	Storage bytes
           1 - 9	5
           10-19	9
           20-28	13
           29-38	17
    *
    */

    struct test_data {
        struct data {
            tdsl::uint8_t precision;
            tdsl::uint8_t scale;
            const char * value;
        } data;

        struct aa {
            tdsl::int64_t integer;
            tdsl::int64_t fraction;
        } expected;
    } td [] = {
        {{1, 0, "1.0"},                                       {1, 0}                           },
        {{1, 0, "0.1"},                                       {0, 0}                           },
        {{1, 1, "0.1"},                                       {0, 1}                           },
        {{2, 1, "1.1"},                                       {1, 1}                           },
        {{2, 2, "0.12"},                                      {0, 12}                          },
        {{10, 1, "999999999.9"},                              {999999999, 9}                   },
        {{10, 5, "99999.99999"},                              {99999, 99999}                   },
        {{18, 9, "999999999.999999999"},                      {999999999, 999999999}           },
        {{18, 0, "999999999999999999"},                       {999999999999999999, 0}          },
        {{18, 18, "0.999999999999999999"},                    {0, 999999999999999999}          },
        {{19, 2, "12345678901234567.12"},                     {12345678901234567, 12}          },
        {{20, 10, "9999999999.9999999999"},                   {9999999999, 9999999999}         },
        {{28, 14, "99999999999999.99999999999999"},           {99999999999999, 99999999999999} },
        {{29, 14, "999999999999999.99999999999999"},          {999999999999999, 99999999999999}},
        {{38, 10, "9999999999999999999999999999.9999999999"}, {0, 0}                           },
    };

    tdsl::span<test_data> tds{std::begin(td), std::end(td)};

    for (auto elem : tds) {

        auto validator = +[](void * uptr, uut_t::column_metadata_cref c, uut_t::row_cref r) {
            auto precision_size_validator = [](tdsl::uint32_t p, tdsl::uint32_t l) {
                if (p <= 9) {
                    EXPECT_EQ(l, 5);
                }
                else if (p >= 10 && p <= 19) {
                    EXPECT_EQ(l, 9);
                }
                else if (p >= 20 && p <= 28) {
                    EXPECT_EQ(l, 13);
                }
                else if (p >= 29 && p <= 38) {
                    EXPECT_EQ(l, 17);
                }
                else {
                    ASSERT_TRUE(false);
                }
            };
            const test_data & td = *reinterpret_cast<const test_data *>(uptr);
            ASSERT_EQ(c.columns.size(), 2);
            ASSERT_EQ(r.size(), 2);
            EXPECT_EQ(c.columns [0].typeprops.ps.precision, td.data.precision);
            EXPECT_EQ(c.columns [0].typeprops.ps.scale, td.data.scale);
            EXPECT_EQ(c.columns [1].typeprops.ps.precision, td.data.precision);
            EXPECT_EQ(c.columns [1].typeprops.ps.scale, td.data.scale);
            precision_size_validator(td.data.precision, r [0].size_bytes());
            precision_size_validator(td.data.precision, r [1].size_bytes());

            if (td.data.precision <= 18) {

                auto v1_decimal = r [0].as<tdsl::sql_decimal>();
                auto v2_decimal = r [1].as<tdsl::sql_decimal>();

                EXPECT_EQ(v1_decimal.integer(), td.expected.integer);
                EXPECT_EQ(v1_decimal.fraction(), td.expected.fraction);

                EXPECT_EQ(v2_decimal.integer(), td.expected.integer * -1);
                EXPECT_EQ(v2_decimal.fraction(), td.expected.fraction * -1);
            }
        };

        owning_string_view c1{"q numeric(" + std::to_string(elem.data.precision) + "," +
                              std::to_string(elem.data.scale) + ")"};

        owning_string_view c2{"y numeric(" + std::to_string(elem.data.precision) + "," +
                              std::to_string(elem.data.scale) + ")"};

        owning_string_view v1{std::string(elem.data.value)};
        owning_string_view v2{std::string("-") + std::string(elem.data.value)};

        exec({"DROP TABLE #exact_numerics_numeric;"});
        ASSERT_EQ(0, exec(cq(c1.v.c_str(), c2.v.c_str())));
        ASSERT_EQ(1, exec(iq(v1.v.c_str(), v2.v.c_str())));
        ASSERT_EQ(1, exec(sq(), validator, reinterpret_cast<void *>(&elem)));
    }
}

// --------------------------------------------------------------------------------
TEST_F(tds_command_ctx_it_fixture, exact_numerics_smallmoney) {
    auto validator = +[](void * b, uut_t::column_metadata_cref c, uut_t::row_cref r) {
        validator_called(b);
        ASSERT_EQ(c.columns.size(), 2);
        ASSERT_EQ(r.size(), 2);
        ASSERT_EQ(r [0].size_bytes(), 4);
        ASSERT_EQ(r [1].size_bytes(), 4);

        // prec-scale 10/4
        // FIXME: Use decimal after implementing it.
        EXPECT_EQ(r [0].as<tdsl::int32_t>(), tdsl::numeric_limits::min_value<tdsl::int32_t>());
        EXPECT_EQ(r [1].as<tdsl::int32_t>(), tdsl::numeric_limits::max_value<tdsl::int32_t>());
    };
    // smallmoney	- 214,748.3648 to 214,748.3647
    ASSERT_EQ(0, exec(cq("q smallmoney", "y smallmoney")));
    ASSERT_EQ(1, exec(iq("-214748.3648", "214748.3647")));
    ASSERT_EQ(1, exec(sq(), validator, &validator_called_times));
    ASSERT_EQ(1, validator_called_times);
}

// --------------------------------------------------------------------------------
TEST_F(tds_command_ctx_it_fixture, exact_numerics_money) {

    auto validator = +[](void * b, uut_t::column_metadata_cref c, uut_t::row_cref r) {
        validator_called(b);
        ASSERT_EQ(c.columns.size(), 2);
        ASSERT_EQ(r.size(), 2);
        ASSERT_EQ(r [0].size_bytes(), 8);
        ASSERT_EQ(r [1].size_bytes(), 8);

        auto m0 = r [0].as<tdsl::sql_money>();
        auto m1 = r [1].as<tdsl::sql_money>();

        EXPECT_EQ(m0.raw(), tdsl::numeric_limits::min_value<tdsl::int64_t>());
        EXPECT_EQ(m1.raw(), tdsl::numeric_limits::max_value<tdsl::int64_t>());

        EXPECT_EQ(m0.integer(), -922337203685477);
        EXPECT_EQ(m0.fraction(), -5808);
        EXPECT_EQ(m1.integer(), 922337203685477);
        EXPECT_EQ(m1.fraction(), 5807);
    };
    // smallmoney	- 214,748.3648 to 214,748.3647
    ASSERT_EQ(0, exec(cq("q money", "y money")));
    ASSERT_EQ(1, exec(iq("-922337203685477.5808", "922337203685477.5807")));
    ASSERT_EQ(1, exec(sq(), validator, &validator_called_times));
    ASSERT_EQ(1, validator_called_times);
}

// --------------------------------------------------------------------------------
TEST_F(tds_command_ctx_it_fixture, exact_numerics_real) {
    auto validator = +[](void * b, uut_t::column_metadata_cref c, uut_t::row_cref r) {
        validator_called(b);
        ASSERT_EQ(c.columns.size(), 2);
        ASSERT_EQ(r.size(), 2);
        EXPECT_EQ(r [0].as<tdsl::sql_float4>(), tdsl::sql_float4{1.17549e-038f});
        EXPECT_EQ(r [1].as<tdsl::sql_float4>(), tdsl::sql_float4{3.40282e+038f});
    };
    ASSERT_EQ(0, exec(cq("q real", "y real")));
    ASSERT_EQ(1, exec(iq("1.17549e-038", "3.40282e+038")));
    ASSERT_EQ(1, exec(sq(), validator, &validator_called_times));
    ASSERT_EQ(1, validator_called_times);
}

// --------------------------------------------------------------------------------

TEST_F(tds_command_ctx_it_fixture, test_rpc_inttype) {
    tdsl::detail::sql_parameter_bit px{};
    tdsl::detail::sql_parameter_tinyint p1{};
    tdsl::detail::sql_parameter_smallint p2{};
    tdsl::detail::sql_parameter_int p3{};
    tdsl::detail::sql_parameter_bigint p4{};

    // The binding order determines the variable name, e.g. bound parameter 0 is p0
    // and bound parameter 1 is p1 and so on.
    tdsl::detail::sql_parameter_binding params [] = {px, p1, p2, p3, p4};

    auto validator = +[](void * b, uut_t::column_metadata_cref c, uut_t::row_cref r) {
        validator_called(b);
        ASSERT_EQ(c.columns.size(), 5);
        ASSERT_EQ(r.size(), 5);
        ASSERT_EQ(r [0].size_bytes(), 1);
        ASSERT_EQ(r [1].size_bytes(), 1);
        ASSERT_EQ(r [2].size_bytes(), 2);
        ASSERT_EQ(r [3].size_bytes(), 4);
        ASSERT_EQ(r [4].size_bytes(), 8);

        EXPECT_EQ(r [0].as<tdsl::sql_bit>(), true);
        EXPECT_EQ(r [1].as<tdsl::sql_tinyint>(), 255);
        EXPECT_EQ(r [2].as<tdsl::sql_smallint>(), 32767);
        EXPECT_EQ(r [3].as<tdsl::sql_int>(), 2100000000);
        EXPECT_EQ(r [4].as<tdsl::sql_bigint>(), 42);
    };

    // Create the table
    auto r1 = command_ctx.execute_query(
        tdsl::string_view{"CREATE TABLE #test_rpc(x bit, a tinyint, b smallint, c int, d bigint)"});

    ASSERT_TRUE(r1);
    ASSERT_FALSE(r1.status.count_valid());
    ASSERT_FALSE(r1.status.attn());
    ASSERT_FALSE(r1.status.error());
    ASSERT_FALSE(r1.status.in_xact());
    ASSERT_FALSE(r1.status.more());
    ASSERT_FALSE(r1.status.srverror());
    ASSERT_EQ(0, r1.affected_rows);

    // Fill some data
    auto r2 = command_ctx.execute_query(
        tdsl::string_view{"INSERT INTO #test_rpc VALUES(1, 255, 32767, 2100000000, 42)"});

    ASSERT_TRUE(r2);
    ASSERT_TRUE(r2.status.count_valid());
    ASSERT_FALSE(r2.status.attn());
    ASSERT_FALSE(r2.status.error());
    ASSERT_FALSE(r2.status.in_xact());
    ASSERT_FALSE(r2.status.more());
    ASSERT_FALSE(r2.status.srverror());
    ASSERT_EQ(1, r2.affected_rows);

    command_ctx.execute_rpc(
        tdsl::string_view{
            "SELECT * FROM #test_rpc WHERE x=@p0 AND a=@p1 AND b=@p2 AND c=@p3 and d=@p4"},
        params, tdsl::detail::e_rpc_mode::executesql, validator, &validator_called_times);

    // Response should not contain a result set.

    // Update the parameters and execute the query again
    px = true, p1 = 255, p2 = 32767, p3 = 2100000000, p4 = 42;

    command_ctx.execute_rpc(
        tdsl::string_view{
            "SELECT * FROM #test_rpc WHERE x=@p0 AND a=@p1 AND b=@p2 AND c=@p3 and d=@p4"},
        params, tdsl::detail::e_rpc_mode::executesql, validator, &validator_called_times);
    ASSERT_EQ(validator_called_times, 1);
}

// --------------------------------------------------------------------------------

TEST_F(tds_command_ctx_it_fixture, test_rpc_varchar) {
    tdsl::detail::sql_parameter_varchar p1{};
    p1                                            = tdsl::string_view{"abc"};

    // Text types does not support variable update and must be rebound
    // to parameter binding again.

    // The binding order determines the variable name, e.g. bound parameter 0 is p0
    // and bound parameter 1 is p1 and so on.
    tdsl::detail::sql_parameter_binding params [] = {p1};

    auto validator = +[](void * b, uut_t::column_metadata_cref c, uut_t::row_cref r) {
        validator_called(b);
        ASSERT_EQ(c.columns.size(), 1);
        ASSERT_EQ(r.size(), 1);
        ASSERT_EQ(c.columns [0].type, tdsl::detail::e_tds_data_type::BIGVARCHRTYPE);
        ASSERT_EQ(r [0].as<tdsl::char_view>().size(), 3);
        ASSERT_EQ(r [0].as<tdsl::char_view>().size_bytes(), 3);
    };

    // Create the table
    command_ctx.execute_query(tdsl::string_view{"CREATE TABLE #test_rpc(a varchar(255))"});
    // Fill some data
    command_ctx.execute_query(tdsl::string_view{"INSERT INTO #test_rpc VALUES('abc')"});

    command_ctx.execute_rpc(tdsl::string_view{"SELECT * FROM #test_rpc WHERE a=@p0"}, params,
                            tdsl::detail::e_rpc_mode::executesql, validator,
                            &validator_called_times);
    ASSERT_EQ(1, validator_called_times);
}

// --------------------------------------------------------------------------------

TEST_F(tds_command_ctx_it_fixture, test_rpc_nvarchar) {
    tdsl::detail::sql_parameter_nvarchar p1{};
    p1                                            = tdsl::wstring_view{u"abc"};

    // Text types does not support variable update and must be rebound
    // to parameter binding again.

    // The binding order determines the variable name, e.g. bound parameter 0 is p0
    // and bound parameter 1 is p1 and so on.
    tdsl::detail::sql_parameter_binding params [] = {p1};

    auto validator = +[](void * b, uut_t::column_metadata_cref c, uut_t::row_cref r) {
        validator_called(b);
        ASSERT_EQ(c.columns.size(), 1);
        ASSERT_EQ(r.size(), 1);
        ASSERT_EQ(c.columns [0].type, tdsl::detail::e_tds_data_type::NVARCHARTYPE);
        ASSERT_EQ(r [0].as<tdsl::u16char_view>().size(), 3);
        ASSERT_EQ(r [0].as<tdsl::u16char_view>().size_bytes(), 6);
    };

    // Create the table
    command_ctx.execute_query(tdsl::string_view{"CREATE TABLE #test_rpc(a nvarchar(255))"});
    // Fill some data
    command_ctx.execute_query(tdsl::string_view{"INSERT INTO #test_rpc VALUES(N'abc')"});

    command_ctx.execute_rpc(tdsl::string_view{"SELECT * FROM #test_rpc WHERE a=@p0"}, params,
                            tdsl::detail::e_rpc_mode::executesql, validator,
                            &validator_called_times);
    ASSERT_EQ(1, validator_called_times);
}

// --------------------------------------------------------------------------------

TEST_F(tds_command_ctx_it_fixture, test_rpc_float) {
    tdsl::detail::sql_parameter_float4 p1{};
    // tdsl::detail::sql_parameter_float8 p2{};
    p1                                            = float{0.3f};
    // FIXME: Enable this back!
    // p2                                            = double{2.4};

    // Text types does not support variable update and must be rebound
    // to parameter binding again.

    // The binding order determines the variable name, e.g. bound parameter 0 is p0
    // and bound parameter 1 is p1 and so on.
    tdsl::detail::sql_parameter_binding params [] = {p1};
    tdsl::size_t validator_called_times           = {0};
    auto validator = +[](void * b, uut_t::column_metadata_cref c, uut_t::row_cref r) {
        validator_called(b);
        ASSERT_EQ(c.columns.size(), 2);
        ASSERT_EQ(r.size(), 2);
        ASSERT_EQ(c.columns [0].type, tdsl::detail::e_tds_data_type::FLTNTYPE);
        ASSERT_EQ(c.columns [0].typeprops.u8l.length, 4);
        ASSERT_EQ(c.columns [1].type, tdsl::detail::e_tds_data_type::FLTNTYPE);
        ASSERT_EQ(c.columns [1].typeprops.u8l.length, 8);
        ASSERT_EQ(r [0].size_bytes(), 4);
        ASSERT_EQ(r [0].as<float>(), float{0.3f});
        ASSERT_EQ(r [1].size_bytes(), 8);
        ASSERT_EQ(r [1].as<double>(), double{0.3});
    };

    // Create the table
    auto r1 =
        command_ctx.execute_query(tdsl::string_view{"CREATE TABLE #test_rpc(a real, b float)"});

    ASSERT_TRUE(r1);
    ASSERT_FALSE(r1.status.count_valid());
    ASSERT_FALSE(r1.status.attn());
    ASSERT_FALSE(r1.status.error());
    ASSERT_FALSE(r1.status.in_xact());
    ASSERT_FALSE(r1.status.more());
    ASSERT_FALSE(r1.status.srverror());
    ASSERT_EQ(0, r1.affected_rows);

    // Fill some data
    auto r2 =
        command_ctx.execute_query(tdsl::string_view{"INSERT INTO #test_rpc VALUES(0.3, 0.3)"});
    ASSERT_TRUE(r2);
    ASSERT_TRUE(r2.status.count_valid());
    ASSERT_FALSE(r2.status.attn());
    ASSERT_FALSE(r2.status.error());
    ASSERT_FALSE(r2.status.in_xact());
    ASSERT_FALSE(r2.status.more());
    ASSERT_FALSE(r2.status.srverror());
    ASSERT_EQ(1, r2.affected_rows);

    command_ctx.execute_rpc(tdsl::string_view{"SELECT * FROM #test_rpc WHERE a=@p0"}, params,
                            tdsl::detail::e_rpc_mode::executesql, validator,
                            &validator_called_times);
    ASSERT_EQ(1, validator_called_times);
}

// --------------------------------------------------------------------------------

TEST_F(tds_command_ctx_it_fixture, test_rpc_guid) {
    tdsl::detail::sql_parameter_guid p1{};

    static constexpr std::uint8_t buf [] = {0x76, 0x6D, 0xE8, 0xE2, 0xE1, 0x8F, 0x28, 0x47,
                                            0xAC, 0x9D, 0x1C, 0xED, 0x7E, 0xFE, 0xA9, 0xD2};
    static constexpr tdsl::byte_view bv{buf};
    p1                                            = bv;

    tdsl::detail::sql_parameter_binding params [] = {p1};
    tdsl::size_t validator_called_times           = {0};
    auto validator = +[](void * b, uut_t::column_metadata_cref c, uut_t::row_cref r) {
        validator_called(b);
        ASSERT_EQ(c.columns.size(), 1);
        ASSERT_EQ(r.size(), 1);
        ASSERT_EQ(c.columns [0].type, tdsl::detail::e_tds_data_type::GUIDTYPE);
        ASSERT_EQ(c.columns [0].typeprops.u8l.length, 16);
        ASSERT_EQ(r [0].size_bytes(), 16);
        ASSERT_THAT(r [0].as<tdsl::byte_view>(), testing::ElementsAreArray(bv));
    };

    // Create the table
    auto r1 =
        command_ctx.execute_query(tdsl::string_view{"CREATE TABLE #test_rpc(a uniqueidentifier)"});

    ASSERT_TRUE(r1);
    ASSERT_FALSE(r1.status.count_valid());
    ASSERT_FALSE(r1.status.attn());
    ASSERT_FALSE(r1.status.error());
    ASSERT_FALSE(r1.status.in_xact());
    ASSERT_FALSE(r1.status.more());
    ASSERT_FALSE(r1.status.srverror());
    ASSERT_EQ(0, r1.affected_rows);

    // Fill some data
    auto r2 = command_ctx.execute_query(
        tdsl::string_view{"INSERT INTO #test_rpc VALUES('E2E86D76-8FE1-4728-AC9D-1CED7EFEA9D2')"});
    ASSERT_TRUE(r2);
    ASSERT_TRUE(r2.status.count_valid());
    ASSERT_FALSE(r2.status.attn());
    ASSERT_FALSE(r2.status.error());
    ASSERT_FALSE(r2.status.in_xact());
    ASSERT_FALSE(r2.status.more());
    ASSERT_FALSE(r2.status.srverror());
    ASSERT_EQ(1, r2.affected_rows);

    command_ctx.execute_rpc(tdsl::string_view{"SELECT * FROM #test_rpc WHERE a=@p0"}, params,
                            tdsl::detail::e_rpc_mode::executesql, validator,
                            &validator_called_times);
    ASSERT_EQ(1, validator_called_times);
}

// --------------------------------------------------------------------------------

TEST_F(tds_command_ctx_it_fixture, test_rpc_char) {
    tdsl::detail::sql_parameter_char p1{};
    p1                                            = tdsl::string_view{"abc"};

    tdsl::detail::sql_parameter_binding params [] = {p1};

    auto validator = +[](void * b, uut_t::column_metadata_cref c, uut_t::row_cref r) {
        validator_called(b);
        ASSERT_EQ(c.columns.size(), 1);
        ASSERT_EQ(r.size(), 1);
        ASSERT_EQ(c.columns [0].type, tdsl::detail::e_tds_data_type::BIGCHARTYPE);
        ASSERT_EQ(r [0].as<tdsl::char_view>().size(), 3);
        ASSERT_EQ(r [0].as<tdsl::char_view>().size_bytes(), 3);
    };

    // Create the table
    command_ctx.execute_query(tdsl::string_view{"CREATE TABLE #test_rpc(a char(3))"});
    // Fill some data
    command_ctx.execute_query(tdsl::string_view{"INSERT INTO #test_rpc VALUES('abc')"});

    command_ctx.execute_rpc(tdsl::string_view{"SELECT * FROM #test_rpc WHERE a=@p0"}, params,
                            tdsl::detail::e_rpc_mode::executesql, validator,
                            &validator_called_times);
    ASSERT_EQ(1, validator_called_times);
}

// --------------------------------------------------------------------------------

TEST_F(tds_command_ctx_it_fixture, test_rpc_nchar) {
    tdsl::detail::sql_parameter_nchar p1{};
    p1                                            = tdsl::wstring_view{u"abc"};

    tdsl::detail::sql_parameter_binding params [] = {p1};

    auto validator = +[](void * b, uut_t::column_metadata_cref c, uut_t::row_cref r) {
        validator_called(b);
        ASSERT_EQ(c.columns.size(), 1);
        ASSERT_EQ(r.size(), 1);
        ASSERT_EQ(c.columns [0].type, tdsl::detail::e_tds_data_type::NCHARTYPE);
        ASSERT_EQ(r [0].as<tdsl::u16char_view>().size(), 3);
        ASSERT_EQ(r [0].as<tdsl::u16char_view>().size_bytes(), 6);
    };

    // Create the table
    command_ctx.execute_query(tdsl::string_view{"CREATE TABLE #test_rpc(a nchar(3))"});
    // Fill some data
    command_ctx.execute_query(tdsl::string_view{"INSERT INTO #test_rpc VALUES(N'abc')"});

    command_ctx.execute_rpc(tdsl::string_view{"SELECT * FROM #test_rpc WHERE a=@p0"}, params,
                            tdsl::detail::e_rpc_mode::executesql, validator,
                            &validator_called_times);
    ASSERT_EQ(1, validator_called_times);
}

// --------------------------------------------------------------------------------

TEST_F(tds_command_ctx_it_fixture, test_rpc_binary) {
    tdsl::detail::sql_parameter_binary p1{};
    tdsl::uint8_t binary []                       = {0x01, 0x02, 0x03, 0x04, 0x05};
    p1                                            = tdsl::byte_view{binary};

    tdsl::detail::sql_parameter_binding params [] = {p1};

    auto validator = +[](void * b, uut_t::column_metadata_cref c, uut_t::row_cref r) {
        validator_called(b);
        ASSERT_EQ(c.columns.size(), 1);
        ASSERT_EQ(r.size(), 1);
        ASSERT_EQ(c.columns [0].type, tdsl::detail::e_tds_data_type::BIGBINARYTYPE);
        ASSERT_EQ(r [0].as<tdsl::byte_view>().size(), 5);
        ASSERT_EQ(r [0].as<tdsl::byte_view>().size_bytes(), 5);
    };

    // Create the table
    command_ctx.execute_query(tdsl::string_view{"CREATE TABLE #test_rpc(a binary(5))"});
    // Fill some data
    command_ctx.execute_query(tdsl::string_view{"INSERT INTO #test_rpc VALUES(0x0102030405)"});

    command_ctx.execute_rpc(tdsl::string_view{"SELECT * FROM #test_rpc WHERE a=@p0"}, params,
                            tdsl::detail::e_rpc_mode::executesql, validator,
                            &validator_called_times);
    ASSERT_EQ(1, validator_called_times);
}

// --------------------------------------------------------------------------------

TEST_F(tds_command_ctx_it_fixture, test_rpc_varbinary) {
    tdsl::detail::sql_parameter_varbinary p1{};
    tdsl::uint8_t binary []                       = {0x01, 0x02, 0x03, 0x04, 0x05};
    p1                                            = tdsl::byte_view{binary};

    tdsl::detail::sql_parameter_binding params [] = {p1};

    auto validator = +[](void * b, uut_t::column_metadata_cref c, uut_t::row_cref r) {
        validator_called(b);
        ASSERT_EQ(c.columns.size(), 1);
        ASSERT_EQ(r.size(), 1);
        ASSERT_EQ(c.columns [0].type, tdsl::detail::e_tds_data_type::BIGVARBINTYPE);
        ASSERT_EQ(r [0].as<tdsl::byte_view>().size(), 5);
        ASSERT_EQ(r [0].as<tdsl::byte_view>().size_bytes(), 5);
    };

    // Create the table
    command_ctx.execute_query(tdsl::string_view{"CREATE TABLE #test_rpc(a varbinary(5))"});
    // Fill some data
    command_ctx.execute_query(tdsl::string_view{"INSERT INTO #test_rpc VALUES(0x0102030405)"});

    command_ctx.execute_rpc(tdsl::string_view{"SELECT * FROM #test_rpc WHERE a=@p0"}, params,
                            tdsl::detail::e_rpc_mode::executesql, validator,
                            &validator_called_times);
    ASSERT_EQ(1, validator_called_times);
}

// --------------------------------------------------------------------------------

TEST_F(tds_command_ctx_it_fixture, test_affected_rows_insert) {
    // Create the table
    command_ctx.execute_query(tdsl::string_view{"CREATE TABLE #test_rpc(a varbinary(5))"});
    // Fill some data
    for (int i = 0; i < 10; i++) {
        auto result = command_ctx.execute_query(
            tdsl::string_view{"INSERT INTO #test_rpc VALUES(0x0102030405)"});
        ASSERT_TRUE(result.status.count_valid());
        ASSERT_EQ(result.affected_rows, 1);
    }

    auto result = command_ctx.execute_rpc(tdsl::string_view{"UPDATE #test_rpc SET a=0x0102030406"},
                                          {}, tdsl::detail::e_rpc_mode::executesql);
}

// --------------------------------------------------------------------------------

TEST_F(tds_command_ctx_it_fixture, test_affected_rows_update) {
    // Create the table
    command_ctx.execute_query(tdsl::string_view{"CREATE TABLE #test_rpc(a varbinary(5))"});
    // Fill some data
    for (int i = 0; i < 10; i++) {
        command_ctx.execute_query(tdsl::string_view{"INSERT INTO #test_rpc VALUES(0x0102030405)"});
    }

    auto result = command_ctx.execute_rpc(tdsl::string_view{"UPDATE #test_rpc SET a=0x0102030406"},
                                          {}, tdsl::detail::e_rpc_mode::executesql);
    ASSERT_TRUE(result);
    ASSERT_EQ(result.get(), 10);
}

// --------------------------------------------------------------------------------

TEST_F(tds_command_ctx_it_fixture, test_affected_rows_del) {
    // Create the table
    command_ctx.execute_query(tdsl::string_view{"CREATE TABLE #test_rpc(a varbinary(5))"});
    // Fill some data
    for (int i = 0; i < 10; i++) {
        command_ctx.execute_query(tdsl::string_view{"INSERT INTO #test_rpc VALUES(0x0102030405)"});
    }

    auto result = command_ctx.execute_rpc(tdsl::string_view{"DELETE FROM #test_rpc"}, {},
                                          tdsl::detail::e_rpc_mode::executesql);
    ASSERT_TRUE(result);
    ASSERT_EQ(result.get(), 10);
}

// --------------------------------------------------------------------------------
TEST_F(tds_command_ctx_it_fixture, numeric_bug_test) {

    // Create the table
    command_ctx.execute_query(
        tdsl::string_view{"CREATE TABLE #test_rpc(n varchar(20), a numeric(5,2))"});
    command_ctx.execute_query(tdsl::string_view{"INSERT INTO #test_rpc VALUES('test2', -999.99)"});
    bool called = false;
    command_ctx.execute_query(
        tdsl::string_view{"SELECT a from #test_rpc"},
        [](void * u, const tdsl::tds_colmetadata_token & colmd, const tdsl::tdsl_row & row) {
            *static_cast<bool *>(u) = true;
            ASSERT_NE(u, nullptr);
            ASSERT_EQ(colmd.columns.size(), 1);
            tdsl::sql_decimal dec = row [0].as<tdsl::sql_decimal>();
            ASSERT_EQ(dec.integer(), -999);
            ASSERT_EQ(dec.fraction(), -99);
        },
        &called);
    ASSERT_TRUE(called);
}

// --------------------------------------------------------------------------------
TEST_F(tds_command_ctx_it_fixture, utf16_query_string) {

    // Create the table
    command_ctx.execute_query(
        tdsl::wstring_view{u"CREATE TABLE #test_rpc(n varchar(20), a numeric(5,2))"});
    command_ctx.execute_query(
        tdsl::wstring_view{u"INSERT INTO #test_rpc VALUES('test2', -999.99)"});
    bool called = false;
    command_ctx.execute_query(
        tdsl::wstring_view{u"SELECT a from #test_rpc"},
        [](void * u, const tdsl::tds_colmetadata_token & colmd, const tdsl::tdsl_row & row) {
            *static_cast<bool *>(u) = true;
            ASSERT_NE(u, nullptr);
            ASSERT_EQ(colmd.columns.size(), 1);
            tdsl::sql_decimal dec = row [0].as<tdsl::sql_decimal>();
            ASSERT_EQ(dec.integer(), -999);
            ASSERT_EQ(dec.fraction(), -99);
        },
        &called);
    ASSERT_TRUE(called);
}

// --------------------------------------------------------------------------------

// tdsl_netimpl_asio's network buffer size
static constexpr tdsl::uint32_t k_asio_network_buffer_size = 16384;

/**
 * Log in with the requested @p packet_size, receive a large (~650 KiB)
 * result set and verify it, then verify the connection is still in sync.
 */
static void check_large_result_set(tdsl::uint32_t packet_size) {
    tds_ctx_t tds_ctx;
    login_ctx_t::login_parameters params = mssql_2022_creds();
    params.packet_size                   = packet_size;
    {
        login_ctx_t login{tds_ctx};
        ASSERT_TRUE(tds_ctx.do_connect(params.server_name, /*port=*/1433));
        ASSERT_EQ(login.do_login(params), login_ctx_t::e_login_status::success);
        ASSERT_TRUE(tds_ctx.is_authenticated());
    }

    uut_t command_ctx{tds_ctx};

    struct result_state {
        tdsl::uint64_t rows     = {0};
        tdsl::uint64_t sum      = {0};
        tdsl::uint64_t bad_rows = {0};
    } state;

    // ~130 bytes per row, ~650 KiB in total. The packet data size is
    // not a multiple of the row size, so rows straddle the packets.
    constexpr tdsl::uint64_t k_row_count = 5000;
    const auto result                    = command_ctx.execute_query(
        tdsl::string_view{"SELECT TOP (5000) "
                          "CAST(ROW_NUMBER() OVER (ORDER BY (SELECT NULL)) AS INT) AS n, "
                          "REPLICATE(N'x', 61) AS pad "
                          "FROM sys.all_columns a CROSS JOIN sys.all_columns b;"},
        [](void * u, const tdsl::tds_colmetadata_token & colmd, const tdsl::tdsl_row & row) {
            auto & st = *static_cast<result_state *>(u);
            st.rows++;
            if (colmd.columns.size() != 2 || row.size() != 2 || row [0].size_bytes() != 4 ||
                row [1].size_bytes() != 61 * sizeof(char16_t)) {
                st.bad_rows++;
                return;
            }
            st.sum += static_cast<tdsl::uint64_t>(row [0].as<tdsl::int32_t>());
        },
        &state);

    EXPECT_TRUE(static_cast<bool>(result));
    EXPECT_EQ(k_row_count, result.affected_rows);
    EXPECT_EQ(k_row_count, state.rows);
    EXPECT_EQ(0u, state.bad_rows);
    EXPECT_EQ((k_row_count * (k_row_count + 1)) / 2, state.sum);

    // The connection must still be in sync after the large result set
    tdsl::int32_t value = {0};
    const auto result2  = command_ctx.execute_query(
        tdsl::string_view{"SELECT CAST(42 AS INT);"},
        [](void * u, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
            *static_cast<tdsl::int32_t *>(u) = row [0].as<tdsl::int32_t>();
        },
        &value);
    EXPECT_TRUE(static_cast<bool>(result2));
    EXPECT_EQ(42, value);
}

/**
 * Regression test for the network receive path.
 *
 * When the negotiated packet size equals the size of the network buffer,
 * every row that straddles a TDS packet boundary leaves unconsumed data in
 * the buffer, so the next packet no longer fits into the remaining free
 * space and has to be received in chunks. This used to crash (buffer
 * object's in-use guard) and, past that, to desync the stream because the
 * tail of the packet was never received.
 */
TEST(tds_command_ctx_it, result_set_packets_larger_than_free_space) {
    check_large_result_set(k_asio_network_buffer_size);
}

/**
 * Regression test: a negotiated packet size larger than the network buffer.
 *
 * The server confirms the requested packet size (32767) in the login
 * response, which used to trap the client because it is larger than the
 * network buffer. Packets larger than the buffer are received in chunks.
 */
TEST(tds_command_ctx_it, packet_size_larger_than_network_buffer) {
    static_assert(32767 > k_asio_network_buffer_size, "must exceed the network buffer");
    check_large_result_set(32767);
}

// --------------------------------------------------------------------------------

/**
 * Regression test: a statement larger than the network buffer must not be
 * executed. It used to be truncated at the buffer boundary and sent anyway,
 * so an UPDATE whose WHERE clause did not fit updated every row.
 */
TEST_F(tds_command_ctx_it_fixture, request_too_large_query_is_not_executed) {
    ASSERT_EQ(0, exec(cq("id int", "v int")));
    ASSERT_EQ(1, exec(iq("1", "0")));
    ASSERT_EQ(1, exec(iq("42", "0")));

    const std::string table =
        std::string("#") + ::testing::UnitTest::GetInstance()->current_test_info()->name();

    // The padding pushes the WHERE clause past the end of the
    // network buffer (2 bytes per character on the wire).
    const owning_string_view too_large{"UPDATE " + table + " SET v = 1 /*" +
                                       std::string(k_asio_network_buffer_size / 2, '.') +
                                       "*/ WHERE id = 42;"};
    const auto result = command_ctx.execute_query(static_cast<tdsl::string_view>(too_large));
    EXPECT_TRUE(result.request_too_large);
    EXPECT_FALSE(static_cast<bool>(result));
    EXPECT_EQ(0, result.affected_rows);

    // Nothing must have been updated, and the connection must be usable
    EXPECT_EQ(0, exec(sq("*", "v = 1")));
    EXPECT_EQ(2, exec(sq("*", "v = 0")));

    // The same statement without the padding works
    const owning_string_view fits{"UPDATE " + table + " SET v = 1 WHERE id = 42;"};
    EXPECT_EQ(1, exec(fits));
    EXPECT_EQ(1, exec(sq("*", "v = 1")));
}

// --------------------------------------------------------------------------------

/**
 * Regression test: an RPC request whose parameter value does not fit into
 * the network buffer must not be sent (the value used to be dropped while
 * its length prefix was still sent).
 */
TEST_F(tds_command_ctx_it_fixture, request_too_large_rpc_is_not_executed) {
    // Each parameter is a valid NVARCHAR(4000) (8000 bytes), but together
    // they don't fit into the network buffer. (A single parameter larger
    // than 8000 bytes is rejected earlier with invalid_parameter.)
    const std::u16string big(4000, u'x');
    static_assert(3 * 4000 * 2 > k_asio_network_buffer_size, "must exceed the network buffer");
    tdsl::detail::sql_parameter_nvarchar p0{};
    p0 = tdsl::wstring_view{big.data(), static_cast<tdsl::uint32_t>(big.size())};
    tdsl::detail::sql_parameter_binding params [] = {p0, p0, p0};

    const auto result = command_ctx.execute_rpc(
        tdsl::string_view{"SELECT LEN(@p0) + LEN(@p1) + LEN(@p2)"}, params);
    ASSERT_FALSE(static_cast<bool>(result));
    EXPECT_EQ(tdsl::detail::e_rpc_error_code::request_too_large, result.error());

    // The connection must still be usable
    tdsl::int32_t value = {0};
    const auto result2  = command_ctx.execute_query(
        tdsl::string_view{"SELECT CAST(42 AS INT);"},
        [](void * u, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
            *static_cast<tdsl::int32_t *>(u) = row [0].as<tdsl::int32_t>();
        },
        &value);
    EXPECT_TRUE(static_cast<bool>(result2));
    EXPECT_EQ(42, value);
}

// --------------------------------------------------------------------------------

/**
 * Log in with the smallest packet size (512) and run @p query, whose
 * COLMETADATA token spans several packets.
 *
 * Regression test: a COLMETADATA token cut at a packet boundary used to be
 * accepted with the remaining columns missing, and the rest of the token was
 * parsed as tokens.
 */
template <typename State>
static void run_with_min_packet_size(const std::string & query, State & state,
                                     void (*cb)(void *, const tdsl::tds_colmetadata_token &,
                                                const tdsl::tdsl_row &),
                                     tdsl::uint32_t expected_affected_rows) {
    tds_ctx_t tds_ctx;
    login_ctx_t::login_parameters params = mssql_2022_creds();
    params.packet_size                   = 512;
    {
        login_ctx_t login{tds_ctx};
        ASSERT_TRUE(tds_ctx.do_connect(params.server_name, /*port=*/1433));
        ASSERT_EQ(login.do_login(params), login_ctx_t::e_login_status::success);
        ASSERT_TRUE(tds_ctx.is_authenticated());
    }

    uut_t command_ctx{tds_ctx};
    const tdsl::string_view q{query.data(), static_cast<tdsl::uint32_t>(query.size())};
    const auto result = command_ctx.execute_query(q, cb, &state);
    EXPECT_FALSE(result.response_error);
    EXPECT_TRUE(static_cast<bool>(result));
    EXPECT_EQ(expected_affected_rows, result.affected_rows);

    // The connection must still be in sync
    tdsl::int32_t value = {0};
    const auto result2  = command_ctx.execute_query(
        tdsl::string_view{"SELECT CAST(42 AS INT);"},
        [](void * u, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
            *static_cast<tdsl::int32_t *>(u) = row [0].as<tdsl::int32_t>();
        },
        &value);
    EXPECT_TRUE(static_cast<bool>(result2));
    EXPECT_EQ(42, value);
}

// --------------------------------------------------------------------------------

// ~40 * 54 bytes of column metadata, in 504-byte packets
TEST(tds_command_ctx_it, colmetadata_larger_than_packet) {
    constexpr int k_column_count = 40;
    std::string query            = "SELECT ";
    for (int i = 0; i < k_column_count; i++) {
        query += (i ? ", " : "") + std::string("CAST(") + std::to_string(i) +
                 " AS INT) AS a_rather_long_column_name_" + std::to_string(100 + i);
    }
    query += ";";

    struct state_t {
        int rows     = {0};
        int bad_rows = {0};
    } state;

    run_with_min_packet_size(
        query, state,
        [](void * u, const tdsl::tds_colmetadata_token & colmd, const tdsl::tdsl_row & row) {
            auto & st = *static_cast<state_t *>(u);
            st.rows++;
            if (colmd.columns.size() != k_column_count || row.size() != k_column_count) {
                st.bad_rows++;
                return;
            }
            for (int i = 0; i < k_column_count; i++) {
                if (row [i].as<tdsl::int32_t>() != i) {
                    st.bad_rows++;
                    return;
                }
            }
        },
        1);
    EXPECT_EQ(1, state.rows);
    EXPECT_EQ(0, state.bad_rows);
}

// --------------------------------------------------------------------------------

// Same, with TEXT columns (collation and table name in their metadata)
TEST(tds_command_ctx_it, text_colmetadata_larger_than_packet) {
    constexpr int k_column_count = 40;
    std::string query            = "SELECT TOP (0) ";
    for (int i = 0; i < k_column_count; i++) {
        query += (i ? ", " : "") + std::string("CAST(NULL AS TEXT) AS a_rather_long_column_name_") +
                 std::to_string(100 + i);
    }
    query += ";";

    int rows = 0;
    run_with_min_packet_size(
        query, rows,
        [](void * u, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row &) {
            ++*static_cast<int *>(u);
        },
        0);
    EXPECT_EQ(0, rows);
}

// --------------------------------------------------------------------------------

/**
 * Regression test: a result set with a column type the library can't parse
 * (sql_variant) must be reported as an error, and the rest of the response
 * must be discarded instead of being parsed as tokens.
 */
TEST_F(tds_command_ctx_it_fixture, unsupported_column_type_is_reported) {
    int rows          = 0;
    const auto result = command_ctx.execute_query(
        tdsl::string_view{"SELECT CAST(1 AS SQL_VARIANT) AS v, CAST(2 AS INT) AS n;"},
        [](void * u, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row &) {
            ++*static_cast<int *>(u);
        },
        &rows);
    EXPECT_TRUE(result.response_error);
    EXPECT_FALSE(static_cast<bool>(result));
    EXPECT_EQ(0, rows);

    // The connection must still be usable
    tdsl::int32_t value = {0};
    const auto result2  = command_ctx.execute_query(
        tdsl::string_view{"SELECT CAST(42 AS INT);"},
        [](void * u, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
            *static_cast<tdsl::int32_t *>(u) = row [0].as<tdsl::int32_t>();
        },
        &value);
    EXPECT_FALSE(result2.response_error);
    EXPECT_TRUE(static_cast<bool>(result2));
    EXPECT_EQ(42, value);
}

// --------------------------------------------------------------------------------

/**
 * Regression test: an RPC that fails on the server must report the error.
 * It used to report success with 0 affected rows.
 */
TEST_F(tds_command_ctx_it_fixture, rpc_server_error_is_reported) {
    ASSERT_TRUE(static_cast<bool>(
        command_ctx.execute_query(tdsl::string_view{"CREATE TABLE #rpc_err(id INT PRIMARY KEY)"})));
    ASSERT_TRUE(static_cast<bool>(
        command_ctx.execute_query(tdsl::string_view{"INSERT INTO #rpc_err VALUES(1)"})));

    tdsl::detail::sql_parameter_int p0{};
    p0                                            = 1;
    tdsl::detail::sql_parameter_binding params [] = {p0};

    // Primary key violation
    auto r1 =
        command_ctx.execute_rpc(tdsl::string_view{"INSERT INTO #rpc_err VALUES(@p0)"}, params);
    ASSERT_FALSE(static_cast<bool>(r1));
    EXPECT_EQ(tdsl::detail::e_rpc_error_code::server_error, r1.error());

    // The error does not leak into the next command
    p0                                             = 2;
    tdsl::detail::sql_parameter_binding params2 [] = {p0};
    auto r2 =
        command_ctx.execute_rpc(tdsl::string_view{"INSERT INTO #rpc_err VALUES(@p0)"}, params2);
    ASSERT_TRUE(static_cast<bool>(r2));
    EXPECT_EQ(1u, *r2);
}

// --------------------------------------------------------------------------------

/**
 * Regression test: a batch whose first statement fails (statement-terminating
 * error, the batch continues) must report the error. It used to be hidden by
 * the DONE token of the second, successful statement.
 */
TEST_F(tds_command_ctx_it_fixture, query_error_in_earlier_statement_is_reported) {
    ASSERT_TRUE(static_cast<bool>(command_ctx.execute_query(
        tdsl::string_view{"CREATE TABLE #batch_err(id INT PRIMARY KEY)"})));
    ASSERT_TRUE(static_cast<bool>(
        command_ctx.execute_query(tdsl::string_view{"INSERT INTO #batch_err VALUES(1)"})));

    const auto r = command_ctx.execute_query(
        tdsl::string_view{"INSERT INTO #batch_err VALUES(1); INSERT INTO #batch_err VALUES(2);"});
    EXPECT_FALSE(static_cast<bool>(r));
    EXPECT_TRUE(r.status.error());

    // The second statement was still executed
    tdsl::int32_t count = {0};
    const auto r2       = command_ctx.execute_query(
        tdsl::string_view{"SELECT CAST(COUNT(*) AS INT) FROM #batch_err;"},
        [](void * u, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
            *static_cast<tdsl::int32_t *>(u) = row [0].as<tdsl::int32_t>();
        },
        &count);
    EXPECT_TRUE(static_cast<bool>(r2));
    EXPECT_EQ(2, count);
}

// --------------------------------------------------------------------------------

/**
 * Regression test: a request of exactly N packets' worth of data used to be
 * followed by an empty end-of-message packet.
 */
TEST(tds_command_ctx_it, query_of_exact_packet_multiple) {
    // 504 bytes of data per 512-byte packet; 2 * 504 bytes = 504 characters
    std::string query = "SELECT CAST(42 AS INT) AS v; --";
    query.resize(504, 'x');
    tdsl::int32_t value = 0;
    run_with_min_packet_size(
        query, value,
        [](void * u, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
            *static_cast<tdsl::int32_t *>(u) = row [0].as<tdsl::int32_t>();
        },
        1);
    EXPECT_EQ(42, value);
}

// --------------------------------------------------------------------------------

/**
 * Regression test: a NULL NTEXT value used to be read with a timestamp that
 * isn't there, consuming the next column's data.
 */
TEST_F(tds_command_ctx_it_fixture, null_ntext_value) {
    struct state_t {
        std::vector<bool> nulls;
        std::vector<std::u16string> texts;
        std::vector<tdsl::int32_t> ints;
    } st;

    const auto r = command_ctx.execute_query(
        tdsl::string_view{"SELECT CAST(NULL AS NTEXT) AS t, CAST(7 AS INT) AS n "
                          "UNION ALL SELECT CAST(N'hi' AS NTEXT), CAST(8 AS INT);"},
        [](void * u, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
            auto & s = *static_cast<state_t *>(u);
            s.nulls.push_back(row [0].is_null());
            const auto t = row [0].as<tdsl::u16char_view>();
            s.texts.push_back(std::u16string(t.data(), t.size()));
            s.ints.push_back(row [1].as<tdsl::int32_t>());
        },
        &st);
    EXPECT_TRUE(static_cast<bool>(r));
    EXPECT_EQ((std::vector<bool>{true, false}), st.nulls);
    EXPECT_EQ((std::vector<std::u16string>{u"", u"hi"}), st.texts);
    EXPECT_EQ((std::vector<tdsl::int32_t>{7, 8}), st.ints);
}

// --------------------------------------------------------------------------------

/**
 * Regression test: an empty string parameter used to be declared as
 * NVARCHAR(0), and one longer than 2000 characters as NVARCHAR(2 * length).
 * Both are rejected by the server.
 */
TEST_F(tds_command_ctx_it_fixture, rpc_nvarchar_parameter_lengths) {
    for (const tdsl::uint32_t len : {0u, 1u, 2500u, 4000u}) {
        SCOPED_TRACE(len);
        const std::u16string s(len, u'x');
        tdsl::detail::sql_parameter_nvarchar p0{};
        p0                                            = tdsl::wstring_view{s.data(), len};
        tdsl::detail::sql_parameter_binding params [] = {p0};

        tdsl::int32_t value                           = -1;
        auto r                                        = command_ctx.execute_rpc(
            tdsl::string_view{"SELECT CAST(LEN(@p0) AS INT)"}, params,
            tdsl::detail::e_rpc_mode::executesql,
            [](void * u, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
                *static_cast<tdsl::int32_t *>(u) = row [0].as<tdsl::int32_t>();
            },
            &value);
        ASSERT_TRUE(static_cast<bool>(r));
        EXPECT_EQ(static_cast<tdsl::int32_t>(len), value);
    }
}

// --------------------------------------------------------------------------------

/**
 * Regression test: unsupported parameters (DECIMAL) used to trap.
 */
TEST_F(tds_command_ctx_it_fixture, rpc_unsupported_parameter_is_rejected) {
    const tdsl::uint8_t dec [5]                   = {1, 1, 0, 0, 0};
    tdsl::detail::sql_parameter_binding params [] = {
        make_binding(tdsl::detail::e_tds_data_type::DECIMALNTYPE, tdsl::byte_view{dec}, 5)};
    const auto r = command_ctx.execute_rpc(tdsl::string_view{"SELECT @p0"}, params);
    ASSERT_FALSE(static_cast<bool>(r));
    EXPECT_EQ(tdsl::detail::e_rpc_error_code::invalid_parameter, r.error());

    // Nothing was sent, the connection is still usable
    EXPECT_TRUE(static_cast<bool>(command_ctx.execute_query(tdsl::string_view{"SELECT 1;"})));
}

// --------------------------------------------------------------------------------

/**
 * Regression test: reading NULL money/datetime values, SMALLMONEY values,
 * and decimals with precision > 18 used to trap.
 */
TEST_F(tds_command_ctx_it_fixture, read_null_and_unsupported_values) {
    struct state_t {
        int rows                = {0};
        tdsl::int64_t money     = {-1};
        tdsl::int64_t smallm    = {-1};
        bool dec_valid          = {true};
        bool null_money_is_null = {false};
        tdsl::uint64_t dt_ts    = {1};
        tdsl::uint64_t sdt_ts   = {1};
        tdsl::int32_t null_int  = {-1};
    } st;

    const auto r = command_ctx.execute_query(
        tdsl::string_view{"SELECT CAST(NULL AS MONEY), CAST(12.5 AS SMALLMONEY), "
                          "CAST(1 AS DECIMAL(20, 0)), CAST(NULL AS DATETIME), "
                          "CAST(NULL AS SMALLDATETIME), CAST(NULL AS INT);"},
        [](void * u, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
            auto & s = *static_cast<state_t *>(u);
            s.rows++;
            s.null_money_is_null = row [0].is_null();
            s.money              = row [0].as<tdsl::sql_money>().integer();
            s.smallm             = row [1].as<tdsl::sql_money>().integer();
            s.dec_valid          = row [2].as<tdsl::sql_decimal>().is_valid();
            s.dt_ts              = row [3].as<tdsl::sql_datetime>().to_unix_timestamp();
            s.sdt_ts             = row [4].as<tdsl::sql_smalldatetime>().to_unix_timestamp();
            s.null_int           = row [5].as<tdsl::int32_t>();
        },
        &st);
    EXPECT_TRUE(static_cast<bool>(r));
    EXPECT_EQ(1, st.rows);
    EXPECT_TRUE(st.null_money_is_null);
    EXPECT_EQ(0, st.money);
    EXPECT_EQ(12, st.smallm);
    EXPECT_FALSE(st.dec_valid);
    EXPECT_EQ(0, st.null_int);
}

// --------------------------------------------------------------------------------
// Stored procedures and batches with multiple result sets
// --------------------------------------------------------------------------------

namespace {

    /**
     * Records everything a query delivers: each row (with its column metadata)
     * and each INFO/ERROR message.
     */
    struct response_recorder {
        struct row_t {
            tdsl::size_t column_count = {0};
            std::vector<tdsl::detail::e_tds_data_type> types;
            std::vector<std::string> values; // integers as decimal, strings as-is, NULL as "NULL"
        };

        struct message_t {
            bool is_info = {false};
            tdsl::uint32_t number = {0};
            std::string text;
        };

        std::vector<row_t> rows;
        std::vector<message_t> messages;

        static void on_row(void * u, const tdsl::tds_colmetadata_token & colmd,
                           const tdsl::tdsl_row & row) {
            auto & self = *static_cast<response_recorder *>(u);
            row_t r;
            r.column_count = colmd.columns.size();
            for (tdsl::uint32_t i = 0; i < row.size(); i++) {
                const auto & field = row [i];
                const auto type    = colmd.columns [i].type;
                r.types.push_back(type);
                if (field.is_null()) {
                    r.values.emplace_back("NULL");
                    continue;
                }
                switch (type) {
                    case tdsl::detail::e_tds_data_type::BIGVARCHRTYPE:
                    case tdsl::detail::e_tds_data_type::BIGCHARTYPE:
                        r.values.emplace_back(reinterpret_cast<const char *>(field.data()),
                                              field.size());
                        break;
                    default:
                        switch (field.size()) {
                            case 1:
                                r.values.push_back(std::to_string(field.as<tdsl::uint8_t>()));
                                break;
                            case 2:
                                r.values.push_back(std::to_string(field.as<tdsl::int16_t>()));
                                break;
                            case 4:
                                r.values.push_back(std::to_string(field.as<tdsl::int32_t>()));
                                break;
                            case 8:
                                r.values.push_back(std::to_string(field.as<tdsl::int64_t>()));
                                break;
                            default:
                                r.values.emplace_back("?");
                                break;
                        }
                        break;
                }
            }
            self.rows.push_back(r);
        }

        static void on_message(void * u, const tdsl::tds_info_token & token) noexcept {
            auto & self = *static_cast<response_recorder *>(u);
            message_t m;
            m.is_info = token.is_info();
            m.number  = token.number;
            // msgtext points into the network buffer and may be misaligned
            // for char16_t, so copy the bytes instead of reading elements.
            const auto bytes = token.msgtext.size_bytes();
            const auto * raw = reinterpret_cast<const unsigned char *>(token.msgtext.data());
            for (tdsl::size_t i = 0; i + 1 < bytes; i += 2) {
                char16_t ch;
                std::memcpy(&ch, raw + i, sizeof(ch));
                m.text.push_back(static_cast<char>(ch));
            }
            self.messages.push_back(m);
        }

        std::vector<std::string> first_column() const {
            std::vector<std::string> v;
            for (const auto & r : rows) {
                v.push_back(r.values.empty() ? std::string{} : r.values [0]);
            }
            return v;
        }
    };

} // namespace

struct tds_command_ctx_response_it_fixture : public tds_command_ctx_it_fixture {

    virtual void SetUp() override {
        tds_command_ctx_it_fixture::SetUp();
        tds_ctx.callbacks.info = {&response_recorder::on_message, &rec};
    }

    static tdsl::string_view sv(const char * s) noexcept {
        return tdsl::string_view{s, static_cast<tdsl::uint32_t>(std::strlen(s))};
    }

    uut_t::query_result run(const char * query) {
        return command_ctx.execute_query(sv(query), &response_recorder::on_row, &rec);
    }

    // Must be the only statement in its batch
    void create_procedure(const char * definition) {
        const auto r = command_ctx.execute_query(sv(definition));
        ASSERT_TRUE(static_cast<bool>(r)) << definition;
    }

    // The connection must still be in sync after whatever ran before
    void expect_connection_usable() {
        response_recorder probe;
        const auto r = command_ctx.execute_query(tdsl::string_view{"SELECT CAST(42 AS INT);"},
                                                 &response_recorder::on_row, &probe);
        EXPECT_TRUE(static_cast<bool>(r));
        EXPECT_EQ(std::vector<std::string>{"42"}, probe.first_column());
    }

    response_recorder rec;
};

TEST_F(tds_command_ctx_response_it_fixture, procedure_rows_and_return_status) {
    ASSERT_TRUE(static_cast<bool>(run("CREATE TABLE #proc_t(a INT NOT NULL);")));
    create_procedure("CREATE PROCEDURE #proc_rows AS BEGIN "
                     "INSERT INTO #proc_t VALUES (1), (2), (3); "
                     "SELECT a FROM #proc_t ORDER BY a; "
                     "RETURN 5; END");

    // The response has DONEINPROC tokens for each statement, a RETURNSTATUS
    // token and a DONEPROC token.
    const auto r = run("EXEC #proc_rows;");
    EXPECT_TRUE(static_cast<bool>(r));
    EXPECT_EQ((std::vector<std::string>{"1", "2", "3"}), rec.first_column());
    // Not checking affected_rows: it is the count of the last DONE token that
    // has one, and SQL Server ends the procedure with an extra DONEINPROC
    // (count 1) after the SELECT's.
    expect_connection_usable();

    // Again, the procedure must not leave anything behind in the stream
    rec.rows.clear();
    const auto r2 = run("EXEC #proc_rows;");
    EXPECT_TRUE(static_cast<bool>(r2));
    EXPECT_EQ(6u, rec.rows.size());
    expect_connection_usable();
}

TEST_F(tds_command_ctx_response_it_fixture, procedure_output_parameter_in_batch) {
    create_procedure("CREATE PROCEDURE #proc_out @in INT, @out INT OUTPUT AS "
                     "SET @out = @in * 2;");
    const auto r = run("DECLARE @o INT; EXEC #proc_out 21, @o OUTPUT; SELECT @o;");
    EXPECT_TRUE(static_cast<bool>(r));
    EXPECT_EQ(std::vector<std::string>{"42"}, rec.first_column());
    expect_connection_usable();
}

TEST_F(tds_command_ctx_response_it_fixture, procedure_raiserror_is_reported) {
    create_procedure("CREATE PROCEDURE #proc_err AS BEGIN "
                     "SELECT CAST(1 AS INT); "
                     "RAISERROR('tdslite test error', 16, 1); "
                     "SELECT CAST(2 AS INT); END");
    const auto r = run("EXEC #proc_err;");
    // Severity 16 doesn't abort the procedure: both result sets arrive...
    EXPECT_EQ((std::vector<std::string>{"1", "2"}), rec.first_column());
    // ...but the error must be reported
    EXPECT_FALSE(static_cast<bool>(r));
    EXPECT_FALSE(r.network_error);
    EXPECT_FALSE(r.response_error);
    ASSERT_EQ(1u, rec.messages.size());
    EXPECT_FALSE(rec.messages [0].is_info);
    EXPECT_EQ(50000u, rec.messages [0].number);
    EXPECT_EQ("tdslite test error", rec.messages [0].text);
    expect_connection_usable();
}

TEST_F(tds_command_ctx_response_it_fixture, procedure_print_is_delivered_as_info) {
    create_procedure("CREATE PROCEDURE #proc_print AS BEGIN "
                     "PRINT 'hello from a procedure'; SELECT CAST(7 AS INT); END");
    const auto r = run("EXEC #proc_print;");
    EXPECT_TRUE(static_cast<bool>(r));
    EXPECT_EQ(std::vector<std::string>{"7"}, rec.first_column());
    ASSERT_EQ(1u, rec.messages.size());
    EXPECT_TRUE(rec.messages [0].is_info);
    EXPECT_EQ("hello from a procedure", rec.messages [0].text);
    expect_connection_usable();
}

TEST_F(tds_command_ctx_response_it_fixture, nested_procedures) {
    create_procedure("CREATE PROCEDURE #proc_inner @v INT AS SELECT @v, CAST('in' AS VARCHAR(4));");
    create_procedure("CREATE PROCEDURE #proc_outer AS BEGIN "
                     "SELECT CAST(1 AS BIGINT); EXEC #proc_inner 2; EXEC #proc_inner 3; "
                     "RETURN 1; END");
    const auto r = run("EXEC #proc_outer;");
    EXPECT_TRUE(static_cast<bool>(r));
    ASSERT_EQ(3u, rec.rows.size());
    EXPECT_EQ(1u, rec.rows [0].column_count);
    EXPECT_EQ(tdsl::detail::e_tds_data_type::INTNTYPE, rec.rows [0].types [0]);
    EXPECT_EQ("1", rec.rows [0].values [0]);
    for (int i = 1; i < 3; i++) {
        EXPECT_EQ(2u, rec.rows [i].column_count);
        EXPECT_EQ(std::to_string(i + 1), rec.rows [i].values [0]);
        EXPECT_EQ("in", rec.rows [i].values [1]);
    }
    expect_connection_usable();
}

TEST_F(tds_command_ctx_response_it_fixture, procedure_with_nocount_on) {
    ASSERT_TRUE(static_cast<bool>(run("CREATE TABLE #proc_nc(a INT);")));
    create_procedure("CREATE PROCEDURE #proc_nocount AS BEGIN SET NOCOUNT ON; "
                     "INSERT INTO #proc_nc VALUES (1), (2); END");
    const auto r = run("EXEC #proc_nocount;");
    EXPECT_TRUE(static_cast<bool>(r));
    EXPECT_TRUE(rec.rows.empty());
    EXPECT_EQ(0u, r.affected_rows);
    expect_connection_usable();
}

// --------------------------------------------------------------------------------

TEST_F(tds_command_ctx_response_it_fixture, result_sets_have_their_own_metadata) {
    const auto r = run("SELECT CAST(1 AS INT); "
                       "SELECT CAST('x' AS VARCHAR(4)), CAST(2 AS SMALLINT); "
                       "SELECT CAST(3 AS BIGINT);");
    EXPECT_TRUE(static_cast<bool>(r));
    ASSERT_EQ(3u, rec.rows.size());

    EXPECT_EQ(1u, rec.rows [0].column_count);
    EXPECT_EQ("1", rec.rows [0].values [0]);

    EXPECT_EQ(2u, rec.rows [1].column_count);
    EXPECT_EQ(tdsl::detail::e_tds_data_type::BIGVARCHRTYPE, rec.rows [1].types [0]);
    EXPECT_EQ("x", rec.rows [1].values [0]);
    EXPECT_EQ("2", rec.rows [1].values [1]);

    EXPECT_EQ(1u, rec.rows [2].column_count);
    EXPECT_EQ("3", rec.rows [2].values [0]);
    EXPECT_EQ(1u, r.affected_rows);
    expect_connection_usable();
}

TEST_F(tds_command_ctx_response_it_fixture, empty_result_set_between_others) {
    const auto r = run("SELECT CAST(1 AS INT); "
                       "SELECT CAST('never' AS VARCHAR(8)) WHERE 1 = 0; "
                       "SELECT CAST(3 AS INT);");
    EXPECT_TRUE(static_cast<bool>(r));
    ASSERT_EQ(2u, rec.rows.size());
    EXPECT_EQ(1u, rec.rows [0].column_count);
    EXPECT_EQ("1", rec.rows [0].values [0]);
    EXPECT_EQ(1u, rec.rows [1].column_count);
    EXPECT_EQ(tdsl::detail::e_tds_data_type::INTNTYPE, rec.rows [1].types [0]);
    EXPECT_EQ("3", rec.rows [1].values [0]);
    expect_connection_usable();
}

TEST_F(tds_command_ctx_response_it_fixture, set_statements_between_result_sets) {
    const auto r = run("SET ARITHABORT ON; SELECT CAST(1 AS INT); "
                       "SET ARITHABORT ON; SELECT CAST(2 AS INT);");
    EXPECT_TRUE(static_cast<bool>(r));
    EXPECT_EQ((std::vector<std::string>{"1", "2"}), rec.first_column());
    expect_connection_usable();
}

TEST_F(tds_command_ctx_response_it_fixture, affected_rows_is_from_last_counted_statement) {
    ASSERT_TRUE(static_cast<bool>(run("CREATE TABLE #ar(a INT);")));
    auto r = run("INSERT INTO #ar VALUES (1), (2), (3); UPDATE #ar SET a = a + 1 WHERE a < 3;");
    EXPECT_TRUE(static_cast<bool>(r));
    EXPECT_EQ(2u, r.affected_rows);

    // A statement without a row count doesn't reset it (#ar is {2, 3, 3})
    r = run("DELETE FROM #ar WHERE a = 3; SET ARITHABORT ON;");
    EXPECT_TRUE(static_cast<bool>(r));
    EXPECT_EQ(2u, r.affected_rows);

    // NOCOUNT ON: no counts at all
    r = run("SET NOCOUNT ON; INSERT INTO #ar VALUES (9); SET NOCOUNT OFF;");
    EXPECT_TRUE(static_cast<bool>(r));
    EXPECT_EQ(0u, r.affected_rows);
    expect_connection_usable();
}

TEST_F(tds_command_ctx_response_it_fixture, many_result_sets_in_one_batch) {
    // Each result set allocates new column metadata
    std::string q;
    for (int i = 0; i < 100; i++) {
        q += "SELECT CAST(" + std::to_string(i) + " AS INT), CAST('v" + std::to_string(i) +
             "' AS VARCHAR(8));";
    }
    const auto r = run(q.c_str());
    EXPECT_TRUE(static_cast<bool>(r));
    ASSERT_EQ(100u, rec.rows.size());
    for (int i = 0; i < 100; i++) {
        EXPECT_EQ(std::to_string(i), rec.rows [i].values [0]);
        EXPECT_EQ("v" + std::to_string(i), rec.rows [i].values [1]);
    }
    expect_connection_usable();
}

TEST_F(tds_command_ctx_response_it_fixture, error_in_middle_result_set) {
    const auto r = run("SELECT CAST(1 AS INT); SELECT 1 / 0; SELECT CAST(3 AS INT);");
    EXPECT_FALSE(static_cast<bool>(r));
    EXPECT_FALSE(r.network_error);
    EXPECT_FALSE(r.response_error);
    // Divide by zero ends the statement, the batch continues
    EXPECT_EQ((std::vector<std::string>{"1", "3"}), rec.first_column());
    ASSERT_FALSE(rec.messages.empty());
    EXPECT_EQ(8134u, rec.messages.back().number); // Divide by zero error encountered
    expect_connection_usable();
}
