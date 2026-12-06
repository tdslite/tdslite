/**
 * _________________________________________________
 * TDS 7.1 conformance: data types in result sets
 * (MS-TDS 2.2.5.4 data type definitions, 2.2.5.5.1 value
 *  encodings, 2.2.5.6 TYPE_INFO, 2.2.7.4 COLMETADATA,
 *  2.2.7.20 ROW)
 *
 * One test per TDS 7.1 type (or type group): the server
 * sends COLMETADATA + ROW with the spec's encoding, and
 * the test checks the client parsed the stream (row
 * delivered, stream still in sync for the following
 * token) and, where tdslite offers it, that the value is
 * interpreted as the spec defines.
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#include "support/conformance.hpp"

#include <tdslite/detail/sqltypes/sql_money.hpp>
#include <tdslite/detail/sqltypes/sql_datetime.hpp>
#include <tdslite/detail/sqltypes/sql_smalldatetime.hpp>
#include <tdslite/detail/sqltypes/sql_decimal.hpp>

#include <cstring>
#include <functional>
#include <limits>

using namespace tds71;

namespace {

    struct datatypes : conformance_test {
        void SetUp() override {
            login();
            // Only what the request under test produces
            infos.clear();
            rows.clear();
        }

        /**
         * Send one result set with the given columns and rows, followed by
         * a sentinel result set (one INT row, value 0x5A5A5A5A) that only
         * parses if the stream stayed in sync.
         */
        driver_t::sql_command_query_result roundtrip(const std::vector<column> & cols,
                                                    const std::vector<std::vector<value>> & vals) {
            bytes s = colmetadata(cols);
            for (const auto & v : vals) {
                s = concat({s, row(cols, v)});
            }
            const std::vector<column> sentinel = {bytelen_col(k_INTNTYPE, 4).named(u"sentinel")};
            s = concat({s, done(k_done_count | k_done_more, static_cast<std::uint32_t>(vals.size())),
                        colmetadata(sentinel), row(sentinel, {value::of(le32(0x5A5A5A5A))}),
                        done(k_done_count, 1)});
            return query("SELECT ...", s);
        }

        void expect_in_sync(std::size_t data_rows) {
            ASSERT_EQ(rows.size(), data_rows + 1) << "rows delivered (incl. the sentinel)";
            EXPECT_EQ(rows.back().fields [0], le32(0x5A5A5A5A)) << "stream out of sync";
        }

        // Interpret a captured field of result set 1 with a tdslite SQL type
        template <typename T>
        T as(std::size_t row_ix, std::size_t col_ix, const tdsl::tds_column_info & ci) {
            const auto & f = rows [row_ix].fields [col_ix];
            return T{tdsl::byte_view{f.data(), static_cast<tdsl::uint32_t>(f.size())}, ci};
        }

        // The column info is captured per row callback; the sentinel's
        // overwrote it, so capture result-set-1 column info separately.
        std::vector<tdsl::tds_column_info> cols1;

        static void row_cb_first(void * p, const tdsl::tds_colmetadata_token & md,
                                 const tdsl::tdsl_row & r) {
            auto & self = *static_cast<datatypes *>(p);
            if (self.cols1.empty()) {
                self.cols1.assign(md.columns.begin(), md.columns.end());
            }
            if (self.inspect) {
                self.inspect(r);
            }
            row_cb(p, md, r);
        }

        // Runs inside the row callback of roundtrip_capture(), while the
        // row's fields are alive: lets a test use tdsl_field::as<T>()
        std::function<void(const tdsl::tdsl_row &)> inspect;

        driver_t::sql_command_query_result roundtrip_capture(const std::vector<column> & cols,
                                                            const std::vector<std::vector<value>> & vals) {
            bytes s = colmetadata(cols);
            for (const auto & v : vals) {
                s = concat({s, row(cols, v)});
            }
            s = concat({s, done(k_done_count, static_cast<std::uint32_t>(vals.size()))});
            server.then_respond(packetize(k_pkt_tabular_result, s));
            return drv().execute_query(tdsl::string_view{"SELECT ..."}, &row_cb_first, this);
        }
    };

    /**
     * One COLMETADATA ColumnData built from raw TYPE_INFO bytes, for type
     * info the column factories can't express (custom collations, type
     * codes that are not TDS types)
     */
    bytes raw_column(const bytes & type_info, const std::u16string & name = u"c") {
        writer w;
        w.u16le(0).u16le(0x0001); // UserType, Flags (fNullable)
        w.raw(type_info).b_varchar(name);
        return w.buf;
    }

    bytes raw_colmetadata(const std::vector<bytes> & columns) {
        writer w;
        w.u8(k_tok_colmetadata).u16le(static_cast<std::uint16_t>(columns.size()));
        for (const auto & c : columns) {
            w.raw(c);
        }
        return w.buf;
    }

    bytes raw_row(const bytes & column_data) {
        return concat({bytes{k_tok_row}, column_data});
    }

    // One INT row that only parses if the stream is in sync
    bytes sentinel_result() {
        const std::vector<column> sentinel = {bytelen_col(k_INTNTYPE, 4).named(u"sentinel")};
        return concat({colmetadata(sentinel), row(sentinel, {value::of(le32(0x5A5A5A5A))})});
    }

    bytes f32(float f) {
        bytes b(4);
        std::memcpy(b.data(), &f, 4); // IEEE-754 binary32; the test host is little-endian
        return b;
    }
    bytes f64(double d) {
        bytes b(8);
        std::memcpy(b.data(), &d, 8);
        return b;
    }

} // namespace

// --------------------------------------------------------------------------------
// 2.2.5.4.2 Fixed-length types: no TYPE_VARLEN, no length prefix in ROW
// --------------------------------------------------------------------------------

TEST_F(datatypes, fixed_length_types) {
    TDS_SPEC("2.2.5.4.2, 2.2.5.2.3, 2.2.5.6", "DT-002, DT-004, STR-004, STR-005, TI-001, TI-005");
    const std::vector<column> cols = {
        fixed_col(k_INT1TYPE).named(u"ti"),       fixed_col(k_BITTYPE).named(u"b"),
        fixed_col(k_INT2TYPE).named(u"si"),       fixed_col(k_INT4TYPE).named(u"i"),
        fixed_col(k_INT8TYPE).named(u"bi"),       fixed_col(k_FLT4TYPE).named(u"r"),
        fixed_col(k_FLT8TYPE).named(u"f"),        fixed_col(k_MONEY4TYPE).named(u"sm"),
        fixed_col(k_MONEYTYPE).named(u"m"),       fixed_col(k_DATETIM4TYPE).named(u"sdt"),
        fixed_col(k_DATETIMETYPE).named(u"dt")};
    const std::vector<value> v = {
        value::of({0xFE}),
        value::of({0x01}),
        value::of(le16(0x8001)),
        value::of(le32(0xDEADBEEF)),
        value::of(le64(0x0102030405060708ULL)),
        value::of(f32(3.5f)),
        value::of(f64(-0.125)),
        value::of(le32(1234567)),
        value::of({0x05, 0, 0, 0, 0x07, 0, 0, 0}),
        value::of(concat({le16(36524), le16(90)})),
        value::of(concat({le32(36524), le32(300u * 3600u)}))};
    auto r = roundtrip(cols, {v});
    EXPECT_TRUE(r);
    expect_in_sync(1);
    ASSERT_FALSE(HasFatalFailure());
    for (std::size_t i = 0; i < v.size(); i++) {
        EXPECT_EQ(rows [0].fields [i], v [i].data) << "column " << i;
        EXPECT_FALSE(rows [0].nulls [i]);
    }
}

TEST_F(datatypes, money_is_two_halves_more_significant_first) {
    TDS_SPEC("2.2.5.5.1.4, 2.2.5.4.3", "VAL-003, VAL-004, DT-009");
    const std::vector<column> cols = {fixed_col(k_MONEYTYPE), bytelen_col(k_MONEYNTYPE, 8),
                                      bytelen_col(k_MONEYNTYPE, 4)};
    // 0x0000000500000007 = 21474836487 -> 2147483.6487
    roundtrip_capture(cols, {{value::of({0x05, 0, 0, 0, 0x07, 0, 0, 0}),
                              value::of({0xFF, 0xFF, 0xFF, 0xFF, 0xF0, 0xFF, 0xFF, 0xFF}),
                              value::of(le32(static_cast<std::uint32_t>(-15000)))}});
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(as<tdsl::sql_money>(0, 0, cols1 [0]).raw(), 0x0000000500000007LL);
    EXPECT_EQ(as<tdsl::sql_money>(0, 1, cols1 [1]).raw(), -16) << "negative money (two's complement)";
    EXPECT_EQ(as<tdsl::sql_money>(0, 2, cols1 [2]).raw(), -15000) << "smallmoney is one int32";
    EXPECT_EQ(as<tdsl::sql_money>(0, 2, cols1 [2]).integer(), -1);
}

TEST_F(datatypes, datetime_is_days_and_three_hundredths) {
    TDS_SPEC("2.2.5.5.1.8", "VAL-009");
    const std::vector<column> cols = {fixed_col(k_DATETIMETYPE), bytelen_col(k_DATETIMNTYPE, 8)};
    // 2000-01-01 is day 36524 after 1900-01-01; 01:00:00 is 300*3600 ticks
    roundtrip_capture(cols, {{value::of(concat({le32(36524), le32(300u * 3600u)})),
                              value::of(concat({le32(36524), le32(0)}))}});
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(as<tdsl::sql_datetime>(0, 0, cols1 [0]).to_unix_timestamp(), 946684800u + 3600u);
    EXPECT_EQ(as<tdsl::sql_datetime>(0, 1, cols1 [1]).to_unix_timestamp(), 946684800u);
}

TEST_F(datatypes, smalldatetime_is_days_and_minutes) {
    TDS_SPEC("2.2.5.5.1.8", "VAL-008");
    const std::vector<column> cols = {fixed_col(k_DATETIM4TYPE), bytelen_col(k_DATETIMNTYPE, 4)};
    roundtrip_capture(cols, {{value::of(concat({le16(36524), le16(90)})),
                              value::of(concat({le16(36525), le16(0)}))}});
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(as<tdsl::sql_smalldatetime>(0, 0, cols1 [0]).to_unix_timestamp(), 946684800u + 5400u);
    EXPECT_EQ(as<tdsl::sql_smalldatetime>(0, 1, cols1 [1]).to_unix_timestamp(), 946684800u + 86400u);
}

// --------------------------------------------------------------------------------
// 2.2.5.4.3 BYTELEN types
// --------------------------------------------------------------------------------

TEST_F(datatypes, intn_of_every_width_and_null) {
    TDS_SPEC("2.2.5.4.3, 2.2.5.6", "DT-011, DT-017, DT-021, TI-001");
    const std::vector<column> cols = {bytelen_col(k_INTNTYPE, 1), bytelen_col(k_INTNTYPE, 2),
                                      bytelen_col(k_INTNTYPE, 4), bytelen_col(k_INTNTYPE, 8)};
    auto r = roundtrip(cols, {{value::of({0x7F}), value::of(le16(0x1234)), value::of(le32(1)),
                               value::of(le64(~0ULL))},
                              {value::null(), value::null(), value::null(), value::null()}});
    EXPECT_TRUE(r);
    expect_in_sync(2);
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(rows [0].fields [3], le64(~0ULL));
    for (int c = 0; c < 4; c++) {
        EXPECT_TRUE(rows [1].nulls [c]) << "BYTELEN 0 is NULL";
    }
}

TEST_F(datatypes, bitn_fltn_moneyn_datetimn) {
    TDS_SPEC("2.2.5.4.3", "DT-009, DT-010, DT-012, DT-014, DT-021");
    const std::vector<column> cols = {bytelen_col(k_BITNTYPE, 1),     bytelen_col(k_FLTNTYPE, 4),
                                      bytelen_col(k_FLTNTYPE, 8),     bytelen_col(k_MONEYNTYPE, 4),
                                      bytelen_col(k_MONEYNTYPE, 8),   bytelen_col(k_DATETIMNTYPE, 4),
                                      bytelen_col(k_DATETIMNTYPE, 8)};
    const std::vector<value> v = {value::of({1}),
                                  value::of(f32(1.25f)),
                                  value::of(f64(2.5)),
                                  value::of(le32(10000)),
                                  value::of({0, 0, 0, 0, 0x10, 0x27, 0, 0}),
                                  value::of(concat({le16(1), le16(2)})),
                                  value::of(concat({le32(3), le32(4)}))};
    std::vector<value> nulls(cols.size(), value::null());
    auto r = roundtrip(cols, {v, nulls});
    EXPECT_TRUE(r);
    expect_in_sync(2);
    ASSERT_FALSE(HasFatalFailure());
    for (std::size_t i = 0; i < v.size(); i++) {
        EXPECT_EQ(rows [0].fields [i], v [i].data) << i;
        EXPECT_TRUE(rows [1].nulls [i]) << i;
    }
}

TEST_F(datatypes, guid_is_16_opaque_bytes) {
    TDS_SPEC("2.2.5.4.3, 2.2.5.5.1.7", "DT-013, VAL-007");
    const std::vector<column> cols = {bytelen_col(k_GUIDTYPE, 16)};
    bytes g(16);
    for (int i = 0; i < 16; i++) {
        g [static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(0xA0 + i);
    }
    auto r = roundtrip(cols, {{value::of(g)}, {value::null()}});
    EXPECT_TRUE(r);
    expect_in_sync(2);
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(rows [0].fields [0], g);
    EXPECT_TRUE(rows [1].nulls [0]);
}

TEST_F(datatypes, decimal_and_numeric_of_every_storage_width) {
    TDS_SPEC("2.2.5.4.3, 2.2.5.6", "DT-005, DT-008, TI-003, TI-005");
    const std::vector<column> cols = {
        decimal_col(k_DECIMALNTYPE, 9, 2), decimal_col(k_NUMERICNTYPE, 19, 4),
        decimal_col(k_DECIMALNTYPE, 28, 0), decimal_col(k_NUMERICNTYPE, 38, 38)};
    auto mag = [](std::uint8_t sign, std::size_t n, std::uint8_t lsb) {
        bytes b(1 + n, 0);
        b [0] = sign;
        b [1] = lsb;
        return b;
    };
    auto r = roundtrip(cols, {{value::of(mag(1, 4, 1)), value::of(mag(0, 8, 2)),
                               value::of(mag(1, 12, 3)), value::of(mag(1, 16, 4))},
                              {value::null(), value::null(), value::null(), value::null()}});
    EXPECT_TRUE(r);
    expect_in_sync(2);
    ASSERT_FALSE(HasFatalFailure());
    const bytes sent [] = {mag(1, 4, 1), mag(0, 8, 2), mag(1, 12, 3), mag(1, 16, 4)};
    for (int c = 0; c < 4; c++) {
        EXPECT_EQ(rows [0].fields [c], sent [c]) << "column " << c;
        EXPECT_TRUE(rows [1].nulls [c]);
    }
}

TEST_F(datatypes, decimal_value_is_sign_byte_and_scaled_magnitude) {
    TDS_SPEC("2.2.5.5.1.6, 2.2.5.6", "VAL-006, TI-003");
    const std::vector<column> cols = {decimal_col(k_DECIMALNTYPE, 9, 2),
                                      decimal_col(k_NUMERICNTYPE, 18, 3)};
    // 123.45 (sign 1, 12345) and -7.250 (sign 0, 7250)
    roundtrip_capture(cols, {{value::of({0x01, 0x39, 0x30, 0x00, 0x00}),
                              value::of({0x00, 0x52, 0x1C, 0, 0, 0, 0, 0, 0})}});
    ASSERT_EQ(rows.size(), 1u);
    const auto a = as<tdsl::sql_decimal>(0, 0, cols1 [0]);
    ASSERT_TRUE(a.is_valid());
    EXPECT_EQ(a.integer(), 123);
    EXPECT_EQ(a.fraction(), 45);
    const auto b = as<tdsl::sql_decimal>(0, 1, cols1 [1]);
    ASSERT_TRUE(b.is_valid());
    EXPECT_EQ(b.integer(), -7) << "sign byte 0 means negative";
    EXPECT_EQ(b.fraction(), -250);
}

TEST_F(datatypes, decimal_magnitude_narrower_than_the_precision_maximum) {
    TDS_SPEC("2.2.5.5.1.6", "VAL-006 (narrower magnitude)");
    TDS_DEVIATION("DEV-DECIMAL-WIDTH");
    // "The actual size of this integer could be less than the maximum
    // size, depending on the value. In all cases, the integer part MUST be
    // 4, 8, 12, or 16 bytes." decimal(18,2) holding 1.00 in 4 bytes:
    const std::vector<column> cols = {decimal_col(k_DECIMALNTYPE, 18, 2)};
    auto r = roundtrip_capture(cols, {{value::of({0x01, 0x64, 0x00, 0x00, 0x00})}});
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 1u);
    const auto d = as<tdsl::sql_decimal>(0, 0, cols1 [0]);
    EXPECT_TRUE(d.is_valid());
    EXPECT_EQ(d.integer(), 1);
}

// --------------------------------------------------------------------------------
// USHORTLEN character and binary types
// --------------------------------------------------------------------------------

TEST_F(datatypes, character_types_with_collation) {
    TDS_SPEC("2.2.5.4.3, 2.2.5.6, 2.2.5.1.2", "DT-005, DT-018, DT-023, TI-004, COL-001");
    const std::vector<column> cols = {
        ushort_col(k_BIGVARCHRTYPE, 50), ushort_col(k_BIGCHARTYPE, 5),
        ushort_col(k_NVARCHARTYPE, 100), ushort_col(k_NCHARTYPE, 10)};
    auto r = roundtrip(cols, {{value::of({'a', 'b'}), value::of({'x', ' ', ' ', ' ', ' '}),
                               value::of(utf16(u"üñî")), value::of(utf16(u"ab   "))}});
    EXPECT_TRUE(r);
    expect_in_sync(1);
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(rows [0].fields [2], utf16(u"üñî"));
    // char(n)/nchar(n) values arrive padded with blanks (DT-023): the
    // client delivers them as sent, padding included
    EXPECT_EQ(rows [0].fields [1], (bytes{'x', ' ', ' ', ' ', ' '}));
    EXPECT_EQ(rows [0].fields [3], utf16(u"ab   "));
}

TEST_F(datatypes, charbin_null_and_empty_string_differ) {
    TDS_SPEC("2.2.5.2.3, 2.2.5.4.3", "STR-006, DT-024");
    const std::vector<column> cols = {ushort_col(k_NVARCHARTYPE, 100), ushort_col(k_BIGVARBINTYPE, 10)};
    auto r = roundtrip(cols, {{value::of({}), value::of({})}, {value::null(), value::null()}});
    EXPECT_TRUE(r);
    expect_in_sync(2);
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_FALSE(rows [0].nulls [0]) << "length 0 is an empty string, not NULL";
    EXPECT_TRUE(rows [0].fields [0].empty());
    EXPECT_TRUE(rows [1].nulls [0]) << "0xFFFF (CHARBIN_NULL) is NULL";
    EXPECT_TRUE(rows [1].nulls [1]);
}

TEST_F(datatypes, binary_types_have_no_collation) {
    TDS_SPEC("2.2.5.4.3, 2.2.5.6", "DT-018, TI-004");
    const std::vector<column> cols = {ushort_col(k_BIGVARBINTYPE, 8000), ushort_col(k_BIGBINARYTYPE, 4)};
    auto r = roundtrip(cols, {{value::of(bytes(8000, 0x77)), value::of({1, 2, 3, 4})}});
    EXPECT_TRUE(r);
    expect_in_sync(1);
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(rows [0].fields [0], bytes(8000, 0x77));
    EXPECT_EQ(rows [0].fields [1], (bytes{1, 2, 3, 4}));
}

TEST_F(datatypes, maximum_length_character_value) {
    TDS_SPEC("2.2.5.4.4, 2.2.5.1", "DT-022");
    const std::vector<column> cols = {ushort_col(k_NVARCHARTYPE, 8000)};
    auto r = roundtrip(cols, {{value::of(utf16(std::u16string(4000, u'q')))}});
    EXPECT_TRUE(r);
    expect_in_sync(1);
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(rows [0].fields [0], utf16(std::u16string(4000, u'q')));
}

// --------------------------------------------------------------------------------
// LONGLEN: text, ntext, image (TextPointer + Timestamp in ROW)
// --------------------------------------------------------------------------------

TEST_F(datatypes, text_ntext_image_with_text_pointer) {
    TDS_SPEC("2.2.5.4.3, 2.2.7.4, 2.2.7.20", "DT-019, STR-003, STR-004, TI-004, TI-007, TOK-CMD-006, TOK-ROW-002");
    const std::vector<column> cols = {text_col(k_TEXTTYPE), text_col(k_NTEXTTYPE), text_col(k_IMAGETYPE)};
    auto r = roundtrip(cols, {{value::of({'t', 'x', 't'}), value::of(utf16(u"nt")), value::of({0, 1, 2})},
                              {value::null(), value::null(), value::null()}});
    EXPECT_TRUE(r);
    expect_in_sync(2);
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(rows [0].fields [0], (bytes{'t', 'x', 't'}));
    EXPECT_EQ(rows [0].fields [1], utf16(u"nt"));
    for (int c = 0; c < 3; c++) {
        EXPECT_TRUE(rows [1].nulls [c]) << "a zero-length TextPointer is NULL";
    }
}

// --------------------------------------------------------------------------------
// Types that exist in TDS 7.1 but tdslite does not parse
// --------------------------------------------------------------------------------

TEST_F(datatypes, legacy_bytelen_character_and_binary_types) {
    TDS_SPEC("2.2.5.4.3, 2.2.5.6", "DT-005 (legacy types), DT-017, TI-004");
    TDS_DEVIATION("DEV-LEGACY-TYPES");
    const std::vector<column> cols = {bytelen_col(k_CHARTYPE, 10), bytelen_col(k_VARCHARTYPE, 10),
                                      bytelen_col(k_BINARYTYPE, 4), bytelen_col(k_VARBINARYTYPE, 4)};
    // TYPE_INFO is type + BYTELEN maximum, with no COLLATION (TI-004); in
    // ROW a BYTELEN length of 0 is NULL for these types too (DT-017)
    auto r = roundtrip(cols, {{value::of({'a'}), value::of({'b'}), value::of({1}), value::of({2})},
                              {value::null(), value::null(), value::null(), value::null()}});
    EXPECT_TRUE(r);
    expect_in_sync(2);
    ASSERT_FALSE(HasFatalFailure());
    const bytes sent [] = {{'a'}, {'b'}, {1}, {2}};
    for (int c = 0; c < 4; c++) {
        EXPECT_EQ(rows [0].fields [c], sent [c]) << "column " << c;
        EXPECT_TRUE(rows [1].nulls [c]) << "column " << c << ": BYTELEN 0 is NULL";
    }
}

TEST_F(datatypes, legacy_decimal_and_numeric_types) {
    TDS_SPEC("2.2.5.4.2, 2.2.5.6", "DT-003, TI-003");
    TDS_DEVIATION("DEV-LEGACY-TYPES");
    const std::vector<column> cols = {decimal_col(k_DECIMALTYPE, 9, 2), decimal_col(k_NUMERICTYPE, 9, 0)};
    auto r = roundtrip(cols, {{value::of({1, 1, 0, 0, 0}), value::of({1, 2, 0, 0, 0})}});
    EXPECT_TRUE(r);
    expect_in_sync(1);
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(rows [0].fields [0], (bytes{1, 1, 0, 0, 0}));
    EXPECT_EQ(rows [0].fields [1], (bytes{1, 2, 0, 0, 0}));
}

TEST_F(datatypes, sql_variant) {
    TDS_SPEC("2.2.5.4.3, 2.2.5.5.4", "DT-007, DT-020, STR-004, VAR-001, VAR-002");
    TDS_DEVIATION("DEV-SSVARIANT");
    column c;
    c.type   = k_SSVARIANTTYPE;
    c.cls    = len_class::longlen;
    c.maxlen = 8009;
    // An INT4 variant: BaseType 0x38, PropBytes 0, then 4 data bytes.
    // An NVARCHAR variant: BaseType 0xE7, PropBytes 7 (COLLATION + max
    // length), then the UCS-2 data. A NULL sql_variant has length 0.
    const auto & k = k_collation_latin1_ci_as;
    const bytes nv = {k_NVARCHARTYPE, 0x07, k [0], k [1], k [2], k [3], k [4], 0x40, 0x1F,
                      'h', 0x00, 'i', 0x00};
    auto r = roundtrip({c}, {{value::of({k_INT4TYPE, 0x00, 0x2A, 0, 0, 0})}, {value::of(nv)},
                             {value::null()}});
    EXPECT_TRUE(r);
    expect_in_sync(3);
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(rows [1].fields [0], nv) << "the variant instance is delivered whole";
    EXPECT_TRUE(rows [2].nulls [0]);
}

// --------------------------------------------------------------------------------
// COLMETADATA details
// --------------------------------------------------------------------------------

TEST_F(datatypes, column_names_are_b_varchar_ucs2) {
    TDS_SPEC("2.2.5.2.2, 2.2.7.4", "STR-002, TOK-CMD-010");
    drv().option_set_read_column_names(true);
    const std::vector<column> cols = {bytelen_col(k_INTNTYPE, 4).named(u"id"),
                                      ushort_col(k_NVARCHARTYPE, 20).named(u"äö"),
                                      bytelen_col(k_INTNTYPE, 4).named(u"")};
    auto r = roundtrip(cols, {{value::of(le32(1)), value::of({}), value::null()}});
    EXPECT_TRUE(r);
    ASSERT_EQ(column_names.size(), 3u);
    EXPECT_EQ(column_names [0], u"id");
    EXPECT_EQ(column_names [1], u"äö");
    EXPECT_EQ(column_names [2], u"") << "an unnamed column (e.g. SELECT 1)";
}

TEST_F(datatypes, user_type_is_a_ushort_and_reserved_flags_are_ignored) {
    TDS_SPEC("2.2.5.5.1.2, 2.2.7.4", "VAL-002, TOK-CMD-002, TOK-CMD-005, TOK-CMD-009");
    // UserType 80 (timestamp) with all reserved/7.2+ flag bits set:
    // fComputed 0x20, fFixedLenCLRType 0x100, 0x2000-0x8000.
    std::vector<column> cols = {ushort_col(k_BIGBINARYTYPE, 8), bytelen_col(k_INTNTYPE, 4)};
    cols [0].user_type = 80;
    cols [0].flags     = 0x0001 | 0x0020 | 0x0100 | 0xE000;
    cols [1].flags     = 0x0001 | 0x0010; // fIdentity
    // timestamp/rowversion: 8 bytes with no particular interpretation
    // (VAL-002), so the client must hand them over unchanged (no swap)
    const bytes rowversion = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07, 0xD1};
    auto r = roundtrip(cols, {{value::of(rowversion), value::of(le32(9))}});
    EXPECT_TRUE(r);
    expect_in_sync(1);
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(rows [0].fields [0], rowversion);
    EXPECT_EQ(rows [0].fields [1], le32(9));
}

TEST_F(datatypes, many_columns) {
    TDS_SPEC("2.2.7.4", "TOK-CMD-007");
    std::vector<column> cols;
    std::vector<value> v;
    for (std::uint32_t i = 0; i < 300; i++) {
        cols.push_back(bytelen_col(k_INTNTYPE, 4));
        v.push_back(value::of(le32(i)));
    }
    auto r = roundtrip(cols, {v});
    EXPECT_TRUE(r);
    expect_in_sync(1);
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(rows [0].fields [299], le32(299));
}

TEST_F(datatypes, second_result_set_replaces_the_metadata) {
    TDS_SPEC("2.2.7.4, 2.2.2.4", "SEQ-009, TOK-CMD-001");
    const std::vector<column> a = {bytelen_col(k_INTNTYPE, 4)};
    const std::vector<column> b = {ushort_col(k_NVARCHARTYPE, 10), fixed_col(k_INT2TYPE)};
    auto r = query("SELECT 1; SELECT N'x', 2",
                   concat({colmetadata(a), row(a, {value::of(le32(1))}), done(k_done_count | k_done_more, 1),
                           colmetadata(b), row(b, {value::of(utf16(u"x")), value::of(le16(2))}),
                           done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows [1].fields.size(), 2u);
    EXPECT_EQ(rows [1].fields [1], le16(2));
}

// --------------------------------------------------------------------------------
// 2.2.5.1.2 COLLATION: five bytes in TYPE_INFO, whatever they say
// --------------------------------------------------------------------------------

TEST_F(datatypes, collation_is_consumed_as_five_bytes_whatever_its_content) {
    TDS_SPEC("2.2.5.1.2, <10>, 2.2.5.6", "COL-001, COL-002, COL-003, COL-004, COL-005, COL-006, "
                                         "TI-004");
    // LCID (20 bits), ColFlags (8 bits, least significant bit order:
    // fIgnoreCase is bit 20), Version (4 bits), SortId (1 byte). tdslite
    // delivers character data undecoded, so the collation must change
    // nothing but the number of bytes consumed.
    const std::vector<bytes> collations = {
        {0x09, 0x04, 0xD0, 0x00, 0x34}, // LCID 0x0409, IgnoreCase|IgnoreKana|IgnoreWidth, SortId 52
        {0x19, 0x04, 0x00, 0x00, 0x00}, // Windows collation: LCID 0x0419, SortId 0
        {0x00, 0x00, 0x00, 0x00, 0x00}, // raw collation
        {0x09, 0x04, 0xD0, 0x20, 0x00}, // Version 2 (a SQL Server 2008 collation)
        {0x09, 0x04, 0xD0, 0x04, 0x00}, // fUTF8 (7.4 feature extension) set anyway
        {0xFF, 0xFF, 0xFF, 0xFF, 0xFF}, // every bit set, reserved bit included
    };
    std::vector<bytes> cols;
    writer data;
    for (std::size_t i = 0; i < collations.size(); i++) {
        cols.push_back(raw_column(concat({bytes{k_BIGVARCHRTYPE, 0x32, 0x00}, collations [i]})));
        data.u16le(2).u8('a').u8(static_cast<std::uint8_t>('0' + i));
    }
    auto r = query("SELECT ...", concat({raw_colmetadata(cols), raw_row(data.buf),
                                        done(k_done_count | k_done_more, 1), sentinel_result(),
                                        done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    expect_in_sync(1);
    ASSERT_FALSE(HasFatalFailure());
    for (std::size_t i = 0; i < collations.size(); i++) {
        EXPECT_EQ(rows [0].fields [i], (bytes{'a', static_cast<std::uint8_t>('0' + i)})) << i;
    }
}

// --------------------------------------------------------------------------------
// 2.2.5.4.1 NULLTYPE
// --------------------------------------------------------------------------------

TEST_F(datatypes, nulltype_column_carries_no_data) {
    TDS_SPEC("2.2.5.4.1, <13>", "DT-001");
    TDS_DEVIATION("DEV-NULLTYPE-VALUE");
    // NULLTYPE (0x1F) has no TYPE_VARLEN and no data. SQL Server never
    // sends it (<13>), but the grammar allows it.
    const auto cols = {raw_column({k_INTNTYPE, 4}), raw_column({k_NULLTYPE}),
                       raw_column({k_INTNTYPE, 4})};
    auto r = query("SELECT 1, NULL, 2",
                   concat({raw_colmetadata(cols),
                           raw_row(concat({bytes{4}, le32(1), bytes{4}, le32(2)})),
                           done(k_done_count | k_done_more, 1), sentinel_result(),
                           done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    expect_in_sync(1);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_EQ(rows [0].fields.size(), 3u);
    EXPECT_EQ(rows [0].fields [0], le32(1));
    EXPECT_TRUE(rows [0].fields [1].empty());
    EXPECT_EQ(rows [0].fields [2], le32(2));
}

TEST_F(datatypes, type_code_0x01_is_not_a_data_type) {
    TDS_SPEC("2.2.5.4.1, 2.2.5.4", "DT-001 (NULLTYPE is 0x1F; 0x01 is no type)");
    TDS_DEVIATION("DEV-NULLTYPE-VALUE");
    const auto cols = {raw_column({k_INTNTYPE, 4}), raw_column({0x01}), raw_column({k_INTNTYPE, 4})};
    auto r = query("SELECT ...",
                   concat({raw_colmetadata(cols),
                           raw_row(concat({bytes{4}, le32(1), bytes{4}, le32(2)})),
                           done(k_done_count, 1)}));
    EXPECT_FALSE(r) << "an undefined type code is a malformed response, not a zero-length column";
    EXPECT_TRUE(rows.empty());
}

// --------------------------------------------------------------------------------
// 2.2.5.4.3 Valid lengths of BYTELEN values
// --------------------------------------------------------------------------------

TEST_F(datatypes, values_with_a_length_the_type_does_not_allow_are_rejected) {
    TDS_SPEC("2.2.5.4.3", "DT-008, DT-009, DT-010, DT-011, DT-012, DT-013, DT-014");
    struct bad_case {
        const char * what;
        column col;
        std::size_t length;
    };
    const bad_case cases [] = {
        {"DECIMALN length 7", decimal_col(k_DECIMALNTYPE, 18, 0), 7},
        {"NUMERICN length 3", decimal_col(k_NUMERICNTYPE, 9, 0), 3},
        {"MONEYN length 2", bytelen_col(k_MONEYNTYPE, 8), 2},
        {"DATETIMN length 6", bytelen_col(k_DATETIMNTYPE, 8), 6},
        {"INTN length 3", bytelen_col(k_INTNTYPE, 4), 3},
        {"FLTN length 2", bytelen_col(k_FLTNTYPE, 8), 2},
        {"GUID length 8", bytelen_col(k_GUIDTYPE, 16), 8},
        {"BITN length 2", bytelen_col(k_BITNTYPE, 1), 2},
    };
    for (const auto & c : cases) {
        rows.clear();
        const std::vector<column> cols = {c.col};
        auto r = query("SELECT ...", concat({colmetadata(cols),
                                             row(cols, {value::of(bytes(c.length, 0x01))}),
                                             done(k_done_count, 1)}));
        EXPECT_FALSE(r) << c.what;
        EXPECT_TRUE(r.response_error) << c.what;
        EXPECT_TRUE(rows.empty()) << c.what << ": the value must not be delivered";
    }
}

TEST_F(datatypes, nullable_type_value_length_selects_the_sql_type) {
    TDS_SPEC("2.2.5.4.3", "DT-009, DT-010, DT-011, DT-012, DT-021");
    // TYPE_VARLEN in TYPE_INFO is a maximum; each value's own length says
    // which SQL type it is (4 bytes in a MONEYN(8) column is smallmoney)
    const std::vector<column> cols = {bytelen_col(k_MONEYNTYPE, 8), bytelen_col(k_DATETIMNTYPE, 8),
                                      bytelen_col(k_INTNTYPE, 8), bytelen_col(k_FLTNTYPE, 8)};
    std::int64_t money = 0;
    std::uint64_t ts   = 0;
    std::int16_t i16   = 0;
    float f            = 0;
    inspect            = [&](const tdsl::tdsl_row & r) {
        money = r [0].as<tdsl::sql_money>().raw();
        ts    = r [1].as<tdsl::sql_smalldatetime>().to_unix_timestamp();
        i16   = r [2].as<tdsl::int16_t>();
        f     = r [3].as<float>();
    };
    auto r = roundtrip_capture(cols, {{value::of(le32(static_cast<std::uint32_t>(-15000))),
                                       value::of(concat({le16(36524), le16(90)})),
                                       value::of({0xFE, 0xFF}), value::of({0x00, 0x00, 0xC0, 0x3F})}});
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows [0].fields [0].size(), 4u);
    EXPECT_EQ(money, -15000) << "smallmoney in a MONEYN(8) column";
    EXPECT_EQ(ts, 946684800u + 5400u) << "smalldatetime in a DATETIMN(8) column";
    EXPECT_EQ(i16, -2) << "smallint in an INTN(8) column";
    EXPECT_EQ(f, 1.5f) << "real in a FLTN(8) column";
}

// --------------------------------------------------------------------------------
// 2.2.5.5.1 Value encodings, through tdsl_field::as<T>() and tdslite's SQL types
// --------------------------------------------------------------------------------

TEST_F(datatypes, integer_values_are_little_endian) {
    TDS_SPEC("2.2.5.5.1.1", "VAL-001");
    const std::vector<column> cols = {fixed_col(k_INT1TYPE), fixed_col(k_INT2TYPE),
                                      fixed_col(k_INT4TYPE), fixed_col(k_INT8TYPE),
                                      fixed_col(k_BITTYPE),  bytelen_col(k_INTNTYPE, 8)};
    std::uint8_t tiny = 0, bit = 0;
    std::int16_t small = 0;
    std::int32_t i     = 0;
    std::int64_t big = 0, bign = 0;
    inspect          = [&](const tdsl::tdsl_row & r) {
        tiny  = r [0].as<tdsl::uint8_t>();
        small = r [1].as<tdsl::int16_t>();
        i     = r [2].as<tdsl::int32_t>();
        big   = r [3].as<tdsl::int64_t>();
        bit   = r [4].as<tdsl::uint8_t>();
        bign  = r [5].as<tdsl::int64_t>();
    };
    auto r = roundtrip_capture(
        cols, {{value::of({0xFE}), value::of({0xFE, 0xFF}), value::of({0x85, 0xFF, 0xFF, 0xFF}),
                value::of({0, 0, 0, 0, 0, 0, 0, 0x80}), value::of({0x01}),
                value::of({0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01})}});
    EXPECT_TRUE(r);
    EXPECT_EQ(tiny, 254) << "tinyint is unsigned";
    EXPECT_EQ(small, -2);
    EXPECT_EQ(i, -123);
    EXPECT_EQ(big, std::numeric_limits<std::int64_t>::min());
    EXPECT_EQ(bit, 1);
    EXPECT_EQ(bign, 0x0102030405060708LL);
}

TEST_F(datatypes, float_values_are_ieee754) {
    TDS_SPEC("2.2.5.5.1.5", "VAL-005, DT-012");
    const std::vector<column> cols = {fixed_col(k_FLT4TYPE), fixed_col(k_FLT8TYPE),
                                      bytelen_col(k_FLTNTYPE, 4), bytelen_col(k_FLTNTYPE, 8)};
    float a = 0, c = 0;
    double b = 0, d = 0;
    inspect  = [&](const tdsl::tdsl_row & r) {
        a = r [0].as<float>();
        b = r [1].as<double>();
        c = r [2].as<float>();
        d = r [3].as<double>();
    };
    auto r = roundtrip_capture(cols, {{value::of({0x00, 0x00, 0xC0, 0x3F}),
                                       value::of({0, 0, 0, 0, 0, 0, 0xF8, 0x3F}),
                                       value::of({0x00, 0x00, 0x20, 0xC1}),
                                       value::of({0, 0, 0, 0, 0, 0, 0xC0, 0xBF})}});
    EXPECT_TRUE(r);
    EXPECT_EQ(a, 1.5f) << "real: IEEE-754 binary32";
    EXPECT_EQ(b, 1.5) << "float: IEEE-754 binary64";
    EXPECT_EQ(c, -10.0f);
    EXPECT_EQ(d, -0.125);
}

TEST_F(datatypes, smalldatetime_field_order_and_range) {
    TDS_SPEC("2.2.5.5.1.8", "VAL-008");
    const std::vector<column> cols = {fixed_col(k_DATETIM4TYPE), fixed_col(k_DATETIM4TYPE)};
    roundtrip_capture(cols, {{value::of({0x01, 0x00, 0x01, 0x00}), // 1900-01-02 00:01
                              value::of({0xFF, 0xFF, 0x9F, 0x05})}}); // 2079-06-06 23:59
    ASSERT_EQ(rows.size(), 1u);
    const auto a = as<tdsl::sql_smalldatetime>(0, 0, cols1 [0]);
    EXPECT_EQ(a.days_elapsed, 1u) << "days first";
    EXPECT_EQ(a.minutes_elapsed, 1u) << "then minutes";
    const auto b = as<tdsl::sql_smalldatetime>(0, 1, cols1 [1]);
    EXPECT_EQ(b.days_elapsed, 65535u) << "days are unsigned";
    EXPECT_EQ(b.minutes_elapsed, 1439u);
    EXPECT_EQ(b.to_unix_timestamp(), (65535ull - 25567ull) * 86400ull + 1439ull * 60ull);
}

TEST_F(datatypes, datetime_days_are_signed_and_ticks_are_three_hundredths) {
    TDS_SPEC("2.2.5.5.1.8", "VAL-009");
    const std::vector<column> cols = {fixed_col(k_DATETIMETYPE), fixed_col(k_DATETIMETYPE),
                                      bytelen_col(k_DATETIMNTYPE, 8)};
    roundtrip_capture(cols, {{value::of({0x46, 0x2E, 0xFF, 0xFF, 0, 0, 0, 0}), // 1753-01-01
                              value::of({0, 0, 0, 0, 0x2C, 0x01, 0, 0}), // 1900-01-01 00:00:01
                              value::of(concat({le32(36524), le32(25919999)}))}}); // 23:59:59.997
    ASSERT_EQ(rows.size(), 1u);
    const auto a = as<tdsl::sql_datetime>(0, 0, cols1 [0]);
    EXPECT_EQ(a.days_elapsed, -53690) << "days before 1900 are negative";
    EXPECT_EQ(a.centiseconds_elapsed, 0u);
    const auto b = as<tdsl::sql_datetime>(0, 1, cols1 [1]);
    EXPECT_EQ(b.days_elapsed, 0);
    EXPECT_EQ(b.centiseconds_elapsed, 300u) << "300 ticks per second";
    const auto c = as<tdsl::sql_datetime>(0, 2, cols1 [2]);
    EXPECT_EQ(c.to_unix_timestamp(), 946684800u + 86399u);
}

TEST_F(datatypes, decimal_negative_zero_is_zero) {
    TDS_SPEC("2.2.5.5.1.6", "VAL-006 (sign 0, magnitude 0)");
    const std::vector<column> cols = {decimal_col(k_DECIMALNTYPE, 9, 2)};
    roundtrip_capture(cols, {{value::of({0x00, 0x00, 0x00, 0x00, 0x00})}});
    ASSERT_EQ(rows.size(), 1u);
    const auto d = as<tdsl::sql_decimal>(0, 0, cols1 [0]);
    EXPECT_TRUE(d.is_valid());
    EXPECT_EQ(d.integer(), 0);
    EXPECT_EQ(d.fraction(), 0);
}

TEST_F(datatypes, precision_and_scale_come_from_type_info) {
    TDS_SPEC("2.2.5.6, 2.2.5.5.1.6", "TI-003, VAL-006");
    // The same value bytes (sign 1, magnitude 12345) under two scales
    const std::vector<column> cols = {decimal_col(k_DECIMALNTYPE, 9, 0),
                                      decimal_col(k_NUMERICNTYPE, 9, 4)};
    roundtrip_capture(cols, {{value::of({0x01, 0x39, 0x30, 0x00, 0x00}),
                              value::of({0x01, 0x39, 0x30, 0x00, 0x00})}});
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(cols1 [1].typeprops.ps.precision, 9);
    EXPECT_EQ(cols1 [1].typeprops.ps.scale, 4);
    const auto a = as<tdsl::sql_decimal>(0, 0, cols1 [0]);
    EXPECT_EQ(a.integer(), 12345);
    EXPECT_EQ(a.fraction(), 0);
    const auto b = as<tdsl::sql_decimal>(0, 1, cols1 [1]);
    EXPECT_EQ(b.integer(), 1);
    EXPECT_EQ(b.fraction(), 2345);
}

TEST_F(datatypes, decimal_precision_above_18_is_interpreted) {
    TDS_SPEC("2.2.5.5.1.6", "VAL-006 (p 19-38: 8-, 12- and 16-byte magnitudes)");
    TDS_DEVIATION("DEV-DECIMAL-PRECISION");
    const std::vector<column> cols = {decimal_col(k_DECIMALNTYPE, 19, 0),
                                      decimal_col(k_NUMERICNTYPE, 28, 2),
                                      decimal_col(k_DECIMALNTYPE, 38, 0)};
    bytes p28(13, 0), p38(17, 0);
    p28 [0] = 1;
    p28 [1] = 0x39;
    p28 [2] = 0x30; // 123.45
    p38 [0] = 0;
    p38 [1] = 42; // -42
    auto r = roundtrip_capture(cols, {{value::of(concat({bytes{1}, le64(1234567890123456789ULL)})),
                                       value::of(p28), value::of(p38)}});
    EXPECT_TRUE(r) << "the row itself parses";
    ASSERT_EQ(rows.size(), 1u);
    const auto a = as<tdsl::sql_decimal>(0, 0, cols1 [0]);
    EXPECT_TRUE(a.is_valid());
    EXPECT_EQ(a.integer(), 1234567890123456789LL);
    const auto b = as<tdsl::sql_decimal>(0, 1, cols1 [1]);
    EXPECT_TRUE(b.is_valid());
    EXPECT_EQ(b.integer(), 123);
    EXPECT_EQ(b.fraction(), 45);
    const auto c = as<tdsl::sql_decimal>(0, 2, cols1 [2]);
    EXPECT_TRUE(c.is_valid());
    EXPECT_EQ(c.integer(), -42);
}

// --------------------------------------------------------------------------------
// LONGLEN values: TextPointer and lengths
// --------------------------------------------------------------------------------

TEST_F(datatypes, text_pointer_length_is_honoured) {
    TDS_SPEC("2.2.5.2.2, 2.2.7.20", "STR-003, TOK-ROW-002");
    // TextPointer is a B_VARBYTE: its length is whatever BYTELEN says
    // (SQL Server uses 16, but the client must not assume it)
    const std::vector<column> cols = {text_col(k_TEXTTYPE)};
    const bytes data = concat({bytes{5, 1, 2, 3, 4, 5}, bytes(8, 0xCD), le32(3), bytes{'a', 'b', 'c'}});
    auto r = query("SELECT t", concat({colmetadata(cols), raw_row(data),
                                       done(k_done_count | k_done_more, 1), sentinel_result(),
                                       done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    expect_in_sync(1);
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(rows [0].fields [0], (bytes{'a', 'b', 'c'}));
}

TEST_F(datatypes, text_value_length_above_2_gigabytes_is_invalid) {
    TDS_SPEC("2.2.5.4.3", "DT-025");
    TDS_DEVIATION("DEV-TEXT-LENGTH");
    // "0 to 2 gigabytes (0x00000000 to 0x7FFFFFFF bytes) ... Null is
    // represented by a length of -1 (0xFFFFFFFF). No other length
    // specification is supported."
    const std::vector<column> cols = {text_col(k_IMAGETYPE)};
    const bytes data = concat({bytes{16}, bytes(16, 0xAB), bytes(8, 0xCD), le32(0x80000000u),
                               bytes{'x'}});
    auto r = query("SELECT i", concat({colmetadata(cols), raw_row(data), done(k_done_count, 1)}));
    EXPECT_FALSE(r);
    // A client that takes the length at face value also fails here, because
    // the 2 GB never arrive: it waits for them and sees the connection end
    // (network_error) or an item larger than its buffer. Only a client that
    // checks the length reports the value itself as malformed.
    EXPECT_TRUE(r.response_error) << "the length is rejected, not waited for";
    EXPECT_FALSE(r.response_too_large);
    EXPECT_TRUE(rows.empty());
}
