/**
 * ____________________________________________________
 * tdsl_field class unit tests
 *
 * @file   ut_tdsl_field.cpp
 * @author mkg <me@mustafagilor.com>
 * @date   05.10.2022
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#include <tdslite/detail/sqltypes/sql_smalldatetime.hpp>
#include <tdslite/detail/sqltypes/sql_datetime.hpp>
#include <tdslite/detail/sqltypes/sql_money.hpp>
#include <tdslite/detail/sqltypes/sql_decimal.hpp>
#include <tdslite/detail/tdsl_field.hpp>
#include <tdslite/util/tdsl_span.hpp>
#include <tdslite/util/tdsl_string_view.hpp>
#include <tdslite/util/tdsl_u16le_view.hpp>
#include <gtest/gtest.h>
#include <gmock/gmock.h>

#include <cstring>
#include <string>

tdsl::tds_column_info col{};
using uut_t = tdsl::tdsl_field;

struct tdsl_field_fixture : public ::testing::Test {
    uut_t field{col, nullptr, nullptr};
};

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_fixture, field_as_uint8) {
    tdsl::uint8_t buf [1] = {0x01};
    field                 = buf;
    EXPECT_EQ(field.as<tdsl::uint8_t>(), tdsl::uint8_t{1});
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_fixture, field_as_uint16) {
    tdsl::uint8_t buf [2] = {0x01, 0x02};
    field                 = buf;
    EXPECT_EQ(field.as<tdsl::uint16_t>(), tdsl::uint16_t{513});
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_fixture, field_as_uint32) {
    tdsl::uint8_t buf [4] = {0x01, 0x02, 0x03, 0x04};
    field                 = buf;
    EXPECT_EQ(field.as<tdsl::uint32_t>(), tdsl::uint32_t{67305985});
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_fixture, field_as_uint64) {
    tdsl::uint8_t buf [8] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};
    field                 = buf;
    EXPECT_EQ(field.as<tdsl::uint64_t>(), tdsl::uint64_t{578437695752307201});
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_fixture, field_as_sqlmoney) {
    tdsl::uint8_t buf1 [8] = {0x00, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00};
    tdsl::uint8_t buf2 [8] = {0xff, 0xff, 0xff, 0x7f, 0xff, 0xff, 0xff, 0xff};
    field                  = buf1;

    auto field_as_money    = field.as<tdsl::sql_money>();
    EXPECT_EQ(field_as_money.raw(), tdsl::numeric_limits::min_value<tdsl::int64_t>());
    EXPECT_EQ(field_as_money.integer(), -922337203685477);
    EXPECT_EQ(field_as_money.fraction(), -5808);

    field          = buf2;
    field_as_money = field.as<tdsl::sql_money>();
    EXPECT_EQ(field.as<tdsl::sql_money>().raw(), tdsl::numeric_limits::max_value<tdsl::int64_t>());
    EXPECT_EQ(field_as_money.integer(), 922337203685477);
    EXPECT_EQ(field_as_money.fraction(), 5807);
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_fixture, field_as_int64) {
    tdsl::uint8_t buf [8] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};
    field                 = buf;
    EXPECT_EQ(field.as<tdsl::uint64_t>(), tdsl::uint64_t{578437695752307201});
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_fixture, field_as_string_view) {
    constexpr tdsl::uint8_t buf [14] = {0x74, 0x68, 0x69, 0x73, 0x20, 0x69, 0x73,
                                        0x20, 0x61, 0x20, 0x74, 0x65, 0x73, 0x74};
    field                            = buf;
    const constexpr char str []      = "this is a test";
    tdsl::char_view expected_span{str, sizeof(str) - 1};
    ASSERT_THAT(field.as<tdsl::char_view>(), testing::ElementsAreArray(expected_span));
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_fixture, field_as_u16le_view) {
    constexpr tdsl::uint8_t buf [28] = {0x74, 0x00, 0x68, 0x00, 0x69, 0x00, 0x73, 0x00, 0x20, 0x00,
                                        0x69, 0x00, 0x73, 0x00, 0x20, 0x00, 0x61, 0x00, 0x20, 0x00,
                                        0x74, 0x00, 0x65, 0x00, 0x73, 0x00, 0x74, 0x00};
    field                            = buf;
    auto result                      = field.as<tdsl::u16le_view>();
    ASSERT_EQ(result.size(), 14);
    ASSERT_EQ(result.size_bytes(), 28);
    EXPECT_TRUE(result.equals(tdsl::wstring_view{u"this is a test"}));
    std::u16string copy;
    for (char16_t ch : result) {
        copy.push_back(ch);
    }
    EXPECT_EQ(u"this is a test", copy);
}

// --------------------------------------------------------------------------------

/**
 * Field data in a TDS message is not aligned. Reading it must not depend on
 * the alignment (UBSan reports misaligned char16_t loads).
 */
TEST_F(tdsl_field_fixture, field_as_u16le_view_misaligned) {
    // 'h', 'i', U+00E7 ('ç'), U+4E2D (CJK), at an odd address
    alignas(4) tdsl::uint8_t storage [16] = {0xff, 0x68, 0x00, 0x69, 0x00,
                                            0xe7, 0x00, 0x2d, 0x4e};
    field                                 = tdsl::byte_view{storage + 1, 8};
    const auto v                          = field.as<tdsl::u16le_view>();
    ASSERT_EQ(4u, v.size());
    EXPECT_EQ(u'h', v [0]);
    EXPECT_EQ(u'i', v [1]);
    EXPECT_EQ(u'\u00e7', v [2]);
    EXPECT_EQ(u'\u4e2d', v [3]);

    char16_t out [8] = {};
    EXPECT_EQ(4u, v.copy_to(out, 8));
    EXPECT_EQ(u'\u4e2d', out [3]);
    EXPECT_EQ(2u, v.copy_to(out, 2));
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_fixture, field_as_u16le_view_odd_byte_count) {
    constexpr tdsl::uint8_t buf [3] = {0x41, 0x00, 0x42};
    field                           = buf;
    const auto v                    = field.as<tdsl::u16le_view>();
    ASSERT_EQ(1u, v.size());
    EXPECT_EQ(u'A', v [0]);
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_fixture, field_as_sql_smalldatetime) {
    // 135, 26874
    tdsl::uint8_t buf1 [4] = {0xfa, 0x68, 0x87, 0x00};

    field                  = buf1;
    EXPECT_EQ(field.as<tdsl::sql_smalldatetime>().days_elapsed, 26874);
    EXPECT_EQ(field.as<tdsl::sql_smalldatetime>().minutes_elapsed, 135);
    // 1973-07-31 02:15 UTC
    EXPECT_EQ(field.as<tdsl::sql_smalldatetime>().to_unix_timestamp(), 112932900u);
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_fixture, field_as_sql_smalldatetime_zero) {
    // 136, 26874
    tdsl::uint8_t buf1 [4] = {0xcd, 0x63, 0x88, 0x00};

    field                  = buf1;
    EXPECT_EQ(field.as<tdsl::sql_smalldatetime>().days_elapsed, 25549);
    EXPECT_EQ(field.as<tdsl::sql_smalldatetime>().minutes_elapsed, 136);
    EXPECT_EQ(field.as<tdsl::sql_smalldatetime>().to_unix_timestamp(), 0);
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_fixture, field_as_sql_datetime) {
    // 987000, 26874
    tdsl::uint8_t buf1 [8] = {0xfa, 0x68, 0x00, 0x00, 0x78, 0x0f, 0x0f, 0x00};

    // F0F78

    field                  = buf1;
    EXPECT_EQ(field.as<tdsl::sql_datetime>().days_elapsed, 26874);
    EXPECT_EQ(field.as<tdsl::sql_datetime>().centiseconds_elapsed, 987000);
    // 1973-07-31 00:54:50 UTC: the time is in 1/300 seconds
    EXPECT_EQ(field.as<tdsl::sql_datetime>().to_unix_timestamp(), 112928090u);
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_fixture, field_as_sql_datetime_zero) {
    // 136, 26874
    tdsl::uint8_t buf1 [8] = {0xfa, 0x58, 0x00, 0x00, 0x78, 0x0f, 0x0f, 0x00};

    field                  = buf1;
    EXPECT_EQ(field.as<tdsl::sql_datetime>().days_elapsed, 22778);
    EXPECT_EQ(field.as<tdsl::sql_datetime>().centiseconds_elapsed, 987000);
    EXPECT_EQ(field.as<tdsl::sql_datetime>().to_unix_timestamp(), 0);
}

// --------------------------------------------------------------------------------

#include <tdslite/detail/tdsl_tds_column_info.hpp>
#include <tdslite/detail/tdsl_data_type.hpp>

bool field_to_string(const tdsl::tds_column_info & colinfo, const tdsl::tdsl_field & field,
                     tdsl::char_span buf,
                     int (*snprintf_fn)(char *, size_t n, const char *, ...) = std::snprintf) {

    using data_type = tdsl::detail::e_tds_data_type;
    switch (colinfo.type) {
        case data_type::NULLTYPE:
            snprintf_fn(buf.data(), buf.size_bytes(), "<NULL>");
            break;
        case data_type::INT1TYPE:
            snprintf_fn(buf.data(), buf.size_bytes(), "%d", field.as<tdsl::int8_t>());
            break;
        case data_type::INTNTYPE:

            switch (colinfo.typeprops.u8l.length) {
                case 1:
                    snprintf_fn(buf.data(), buf.size_bytes(), "%d", field.as<tdsl::int8_t>());
                    break;
                case 2:
                    snprintf_fn(buf.data(), buf.size_bytes(), "%d", field.as<tdsl::int16_t>());
                    break;
                case 4:
                    snprintf_fn(buf.data(), buf.size_bytes(), "%ld", field.as<tdsl::int32_t>());
                    break;
                case 8:
                    snprintf_fn(buf.data(), buf.size_bytes(), "%lld", field.as<tdsl::int64_t>());
                    break;
                default:
                    snprintf_fn(buf.data(), buf.size_bytes(), "<INVALID>");
                    return false;
            }

            break;
        case data_type::BITTYPE:
            snprintf_fn(buf.data(), buf.size_bytes(),
                        (field.as<tdsl::int8_t>() == 0 ? "FALSE" : "TRUE"));
            break;
        case data_type::GUIDTYPE: {
            tdsl::binary_reader<tdsl::endian::little> guid_reader{field};
            constexpr int k_guid_size = 16;
            if (guid_reader.size_bytes() == k_guid_size) {
                const auto time_low          = guid_reader.read<tdsl::uint32_t>();
                const auto time_mid          = guid_reader.read<tdsl::uint16_t>();
                const auto time_hi_ver       = guid_reader.read<tdsl::uint16_t>();
                const auto cseqh_rcseql_node = guid_reader.read(/*number_of_elements=*/8);
                snprintf_fn(buf.data(), buf.size_bytes(),
                            "%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", time_low, time_mid,
                            time_hi_ver, cseqh_rcseql_node [0], cseqh_rcseql_node [1],
                            cseqh_rcseql_node [2], cseqh_rcseql_node [3], cseqh_rcseql_node [4],
                            cseqh_rcseql_node [5], cseqh_rcseql_node [6], cseqh_rcseql_node [7]);
                break;
            }
            else {
                snprintf_fn(buf.data(), buf.size_bytes(), "<INVALID>");
                return false;
            }
        } break;

        case data_type::DECIMALTYPE:
        case data_type::MONEYTYPE: {
            auto mt = field.as<tdsl::sql_money>();
            snprintf_fn(buf.data(), buf.size_bytes(), "%f", mt);
        } break;
        default:
            return false;
    }
    return true;
}

// --------------------------------------------------------------------------------

struct tdsl_field_to_string_fixture : public ::testing::Test {
    tdsl::tds_column_info ci{};
    uut_t field{col, nullptr, nullptr};
    tdsl::char_span out{};

    inline void resize_out(tdsl::size_t n) {
        out_str_buf.resize(n);
        out = tdsl::char_span{out_str_buf.data(), out_str_buf.size()};
    }

    inline void update_field_data(void (*mutator)(std::vector<tdsl::uint8_t> &)) {
        mutator(field_data);
        field = uut_t{col, field_data.data(), field_data.size()};
    }

private:
    std::vector<tdsl::uint8_t> field_data{};
    std::vector<char> out_str_buf{};
};

// --------------------------------------------------------------------------------

// given when then
// WHEN("Field is null")

// GIVEN

// All of these are just syntatic sugar.
#define GIVEN
#define WHEN
#define THEN

TEST_F(tdsl_field_to_string_fixture, field_to_string_null) {
    GIVEN {
        resize_out(/*n=*/7);
        ci.type = tdsl::detail::e_tds_data_type::NULLTYPE;
    }
    WHEN {
        field_to_string(ci, field, out);
    }
    THEN {
        ASSERT_STREQ(out.data(), "<NULL>");
    }
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_to_string_fixture, field_to_string_bool_true) {

    GIVEN {
        resize_out(/*n=*/5);
        update_field_data(+[](std::vector<tdsl::uint8_t> & vec) {
            tdsl::int8_t a{1};
            vec.resize(sizeof(tdsl::int8_t));
            std::memcpy(vec.data(), &a, sizeof(tdsl::int8_t));
        });
        ci.type = tdsl::detail::e_tds_data_type::BITTYPE;
    }
    WHEN {
        field_to_string(ci, field, out);
    }
    THEN {
        ASSERT_STREQ(out.data(), "TRUE");
    }
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_to_string_fixture, field_to_string_bool_false) {
    GIVEN {
        resize_out(/*n=*/6);
        update_field_data(+[](std::vector<tdsl::uint8_t> & vec) {
            tdsl::int8_t a{0};
            vec.resize(sizeof(tdsl::int8_t));
            std::memcpy(vec.data(), &a, sizeof(tdsl::int8_t));
        });
        ci.type = tdsl::detail::e_tds_data_type::BITTYPE;
    }
    WHEN {
        field_to_string(ci, field, out);
    }
    THEN {
        ASSERT_STREQ(out.data(), "FALSE");
    }
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_to_string_fixture, field_to_string_int8) {
    GIVEN {
        resize_out(/*n=*/4);
        update_field_data(+[](std::vector<tdsl::uint8_t> & vec) {
            tdsl::int8_t a{127};
            vec.resize(sizeof(tdsl::int8_t));
            std::memcpy(vec.data(), &a, sizeof(tdsl::int8_t));
        });
        ci.type                 = tdsl::detail::e_tds_data_type::INT1TYPE;
        ci.typeprops.u8l.length = 1;
    }
    WHEN {
        field_to_string(ci, field, out);
    }
    THEN {
        ASSERT_STREQ(out.data(), "127");
    }
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_to_string_fixture, field_to_string_intn1) {
    GIVEN {
        resize_out(/*n=*/4);
        update_field_data(+[](std::vector<tdsl::uint8_t> & vec) {
            tdsl::int8_t a{127};
            vec.resize(sizeof(tdsl::int8_t));
            std::memcpy(vec.data(), &a, sizeof(tdsl::int8_t));
        });
        ci.type                 = tdsl::detail::e_tds_data_type::INTNTYPE;
        ci.typeprops.u8l.length = 1;
    }
    WHEN {
        field_to_string(ci, field, out);
    }
    THEN {
        ASSERT_STREQ(out.data(), "127");
    }
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_to_string_fixture, field_to_string_intn2) {
    GIVEN {
        resize_out(/*n=*/6);
        update_field_data(+[](std::vector<tdsl::uint8_t> & vec) {
            tdsl::int16_t a{32639};
            vec.resize(sizeof(tdsl::int16_t));
            std::memcpy(vec.data(), &a, sizeof(tdsl::int16_t));
        });
        ci.type                 = tdsl::detail::e_tds_data_type::INTNTYPE;
        ci.typeprops.u8l.length = 2;
    }
    WHEN {
        field_to_string(ci, field, out);
    }
    THEN {
        ASSERT_STREQ(out.data(), "32639");
    }
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_to_string_fixture, field_to_string_intn4) {
    GIVEN {
        resize_out(/*n=*/11);
        update_field_data(+[](std::vector<tdsl::uint8_t> & vec) {
            tdsl::int32_t a{2139062143};
            vec.resize(sizeof(tdsl::int32_t));
            std::memcpy(vec.data(), &a, sizeof(tdsl::int32_t));
        });
        ci.type                 = tdsl::detail::e_tds_data_type::INTNTYPE;
        ci.typeprops.u8l.length = 4;
    }
    WHEN {
        field_to_string(ci, field, out);
    }
    THEN {
        ASSERT_STREQ(out.data(), "2139062143");
    }
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_to_string_fixture, field_to_string_intn8) {
    GIVEN {
        resize_out(/*n=*/20);
        update_field_data(+[](std::vector<tdsl::uint8_t> & vec) {
            tdsl::int64_t a{9187201950435737471};
            vec.resize(sizeof(tdsl::int64_t));
            std::memcpy(vec.data(), &a, sizeof(tdsl::int64_t));
        });
        ci.type                 = tdsl::detail::e_tds_data_type::INTNTYPE;
        ci.typeprops.u8l.length = 8;
    }
    WHEN {
        field_to_string(ci, field, out);
    }
    THEN {
        ASSERT_STREQ(out.data(), "9187201950435737471");
    }
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_to_string_fixture, field_to_string_intn9) {
    GIVEN {
        resize_out(/*n=*/10);
        ci.type                 = tdsl::detail::e_tds_data_type::INTNTYPE;
        ci.typeprops.u8l.length = 9;
    }
    WHEN {
        field_to_string(ci, field, out);
    }
    THEN {
        ASSERT_STREQ(out.data(), "<INVALID>");
    }
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_to_string_fixture, field_to_string_guid) {
    // E2E86D76-8FE1-4728-AC9D-1CED7EFEA9D2
    GIVEN {
        resize_out(/*n=*/37);
        update_field_data(+[](std::vector<tdsl::uint8_t> & vec) {
            std::uint8_t buf [] = {0x76, 0x6D, 0xE8, 0xE2, 0xE1, 0x8F, 0x28, 0x47,
                                   0xAC, 0x9D, 0x1C, 0xED, 0x7E, 0xFE, 0xA9, 0xD2};
            vec.resize(sizeof(buf));
            std::memcpy(vec.data(), &buf, sizeof(buf));
        });
        ci.type = tdsl::detail::e_tds_data_type::GUIDTYPE;
    }
    WHEN {
        field_to_string(ci, field, out);
    }
    THEN {
        ASSERT_STRCASEEQ(out.data(), "E2E86D76-8FE1-4728-AC9D-1CED7EFEA9D2");
    }
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_field_to_string_fixture, field_to_string_guid_false) {
    GIVEN {
        resize_out(/*n=*/37);
        update_field_data(+[](std::vector<tdsl::uint8_t> & vec) {
            std::uint8_t buf [] = {0x76, 0x6D, 0xE8, 0xE2, 0xE1, 0x8F, 0x28, 0x47,
                                   0xAC, 0x9D, 0x1C, 0xED, 0x7E, 0xFE, 0xA9};
            vec.resize(sizeof(buf));
            std::memcpy(vec.data(), &buf, sizeof(buf));
        });
        ci.type = tdsl::detail::e_tds_data_type::GUIDTYPE;
    }
    WHEN {
        field_to_string(ci, field, out);
    }
    THEN {
        ASSERT_STREQ(out.data(), "<INVALID>");
    }
}

// --------------------------------------------------------------------------------
// NULL and short fields
//
// Reading a NULL field, or one with fewer bytes than the requested type,
// used to trap (unchecked read).
// --------------------------------------------------------------------------------

TEST_F(tdsl_field_fixture, arithmetic_as_on_null_field_is_zero) {
    // The fixture's field is NULL (no data)
    EXPECT_EQ(0, field.as<tdsl::int32_t>());
    EXPECT_EQ(0u, field.as<tdsl::uint64_t>());
    EXPECT_EQ(0.0, field.as<double>());
}

TEST_F(tdsl_field_fixture, arithmetic_as_on_narrower_field_is_zero) {
    tdsl::uint8_t buf [2] = {0x01, 0x02};
    field                 = buf;
    EXPECT_EQ(0, field.as<tdsl::int32_t>());
    EXPECT_EQ(tdsl::uint16_t{513}, field.as<tdsl::uint16_t>());
}

TEST(tdsl_field_sqltypes, null_values_read_as_zero) {
    tdsl::tds_column_info c{};
    const tdsl::tdsl_field null_field{c, nullptr, nullptr};
    EXPECT_EQ(0, null_field.as<tdsl::sql_money>().integer());
    EXPECT_EQ(0u, null_field.as<tdsl::sql_datetime>().to_unix_timestamp());
    EXPECT_EQ(0u, null_field.as<tdsl::sql_smalldatetime>().to_unix_timestamp());

    c.typeprops.ps.precision = 5;
    c.typeprops.ps.scale     = 2;
    const auto d             = null_field.as<tdsl::sql_decimal>();
    EXPECT_FALSE(d.is_valid());
    EXPECT_EQ(0, d.integer());
}

TEST(tdsl_field_sqltypes, decimal_values) {
    tdsl::tds_column_info c{};
    c.typeprops.ps.precision = 5;
    c.typeprops.ps.scale     = 2;
    // 123.45, nonnegative
    tdsl::uint8_t buf [5]    = {0x01, 0x39, 0x30, 0x00, 0x00};
    const tdsl::tdsl_field f{c, tdsl::byte_view{buf}};
    const auto d = f.as<tdsl::sql_decimal>();
    EXPECT_TRUE(d.is_valid());
    EXPECT_EQ(123, d.integer());
    EXPECT_EQ(45, d.fraction());

    // Negative
    buf [0]       = 0x00;
    const auto d2 = f.as<tdsl::sql_decimal>();
    EXPECT_TRUE(d2.is_valid());
    EXPECT_EQ(-123, d2.integer());
}

// Precision > 18 used to trap (TDSL_NOT_YET_IMPLEMENTED)
TEST(tdsl_field_sqltypes, decimal_with_unsupported_precision_is_invalid) {
    tdsl::tds_column_info c{};
    c.typeprops.ps.precision = 20;
    tdsl::uint8_t buf [13]   = {0x01, 0x01};
    const tdsl::tdsl_field f{c, tdsl::byte_view{buf}};
    EXPECT_FALSE(f.as<tdsl::sql_decimal>().is_valid());
}

// A large scale overflowed computing 10^scale, and a magnitude above
// 2^63 overflowed negating it (both found by fuzzing)
TEST(tdsl_field_sqltypes, decimal_with_bad_scale_or_magnitude_is_invalid) {
    tdsl::tds_column_info c{};
    // DECIMAL(38, 20): a real type, unsupported, and its integer() was UB
    c.typeprops.ps.precision = 38;
    c.typeprops.ps.scale     = 20;
    tdsl::uint8_t buf [17]   = {0x01, 0x01};
    const tdsl::tdsl_field f{c, tdsl::byte_view{buf}};
    EXPECT_FALSE(f.as<tdsl::sql_decimal>().is_valid());
    EXPECT_EQ(0, f.as<tdsl::sql_decimal>().integer());
    EXPECT_EQ(0, f.as<tdsl::sql_decimal>().fraction());

    // Scale above the precision
    c.typeprops.ps.precision = 5;
    c.typeprops.ps.scale     = 9;
    EXPECT_FALSE(f.as<tdsl::sql_decimal>().is_valid());

    // A magnitude of 2^63, and one of 10^precision: too many digits
    c.typeprops.ps.precision = 18;
    c.typeprops.ps.scale     = 0;
    tdsl::uint8_t big [9]    = {0x00, 0, 0, 0, 0, 0, 0, 0, 0x80};
    const tdsl::tdsl_field fb{c, tdsl::byte_view{big}};
    EXPECT_FALSE(fb.as<tdsl::sql_decimal>().is_valid());
    EXPECT_EQ(0, fb.as<tdsl::sql_decimal>().integer());
    c.typeprops.ps.precision  = 2;
    tdsl::uint8_t hundred [5] = {0x01, 100, 0, 0, 0};
    const tdsl::tdsl_field fh{c, tdsl::byte_view{hundred}};
    EXPECT_FALSE(fh.as<tdsl::sql_decimal>().is_valid());
    hundred [1] = 99;
    EXPECT_TRUE(fh.as<tdsl::sql_decimal>().is_valid());
    EXPECT_EQ(99, fh.as<tdsl::sql_decimal>().integer());
}

// A value shorter than its precision requires used to trap
TEST(tdsl_field_sqltypes, decimal_with_short_value_is_invalid) {
    tdsl::tds_column_info c{};
    c.typeprops.ps.precision = 15; // needs 8 bytes
    tdsl::uint8_t buf [5]    = {0x01, 0x01, 0x00, 0x00, 0x00};
    const tdsl::tdsl_field f{c, tdsl::byte_view{buf}};
    EXPECT_FALSE(f.as<tdsl::sql_decimal>().is_valid());
}

// SMALLMONEY (4 bytes) used to trap
TEST(tdsl_field_sqltypes, smallmoney_values) {
    tdsl::tds_column_info c{};
    // 12.3456 * 10^4 = 123456
    tdsl::uint8_t buf [4] = {0x40, 0xE2, 0x01, 0x00};
    const tdsl::tdsl_field f{c, tdsl::byte_view{buf}};
    EXPECT_EQ(12, f.as<tdsl::sql_money>().integer());
}

// --------------------------------------------------------------------------------

// Values recorded from SQL Server: 2026-12-03 10:20:30 as DATETIME and
// 2026-12-03 10:20 as SMALLDATETIME
TEST_F(tdsl_field_fixture, sql_datetime_real_value) {
    tdsl::uint8_t dt [8] = {0x15, 0xb5, 0x00, 0x00, 0xe8, 0x6c, 0xaa, 0x00};
    field                = dt;
    EXPECT_EQ(field.as<tdsl::sql_datetime>().to_unix_timestamp(), 1796293230u);

    tdsl::uint8_t sdt [4] = {0x15, 0xb5, 0x6c, 0x02};
    field                 = sdt;
    EXPECT_EQ(field.as<tdsl::sql_smalldatetime>().to_unix_timestamp(), 1796293200u);
}

// --------------------------------------------------------------------------------

// The largest SMALLDATETIME, 2079-06-06 23:59, once overflowed int (found by
// fuzzing): every date from 2038 on did
TEST_F(tdsl_field_fixture, sql_smalldatetime_max) {
    tdsl::uint8_t sdt [4] = {0xff, 0xff, 0x9f, 0x05};
    field                 = sdt;
    EXPECT_EQ(field.as<tdsl::sql_smalldatetime>().to_unix_timestamp(), 3453321540u);
}
