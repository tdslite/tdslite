/**
 * _________________________________________________
 * TDS 7.1 conformance: token stream structure
 * (MS-TDS 2.2.4 token classes, 2.2.5.8 token list,
 *  2.2.7.3 COLINFO, 2.2.7.4 COLMETADATA structure,
 *  2.2.7.16 OFFSET, 2.2.7.17 ORDER, 2.2.7.18
 *  RETURNSTATUS, 2.2.7.20 ROW structure, 2.2.7.22
 *  SSPI, 2.2.7.23 TABNAME)
 *
 * How the client walks the token stream: each token
 * class by its length rule, the variable-count
 * COLMETADATA token and the ROW token it sizes, and the
 * browse-mode/cursor tokens the client skips by length.
 * Completion tokens, ENVCHANGE and ERROR/INFO are in
 * c06b_done_env_messages.cpp. Requirement IDs refer to
 * requirements/tokens.md.
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#include "support/conformance.hpp"

using namespace tds71;

namespace {

    struct tokens : conformance_test {
        void SetUp() override {
            login();
            // Only what the request under test produces
            infos.clear();
            rows.clear();
            columns.clear();
            column_names.clear();
        }
    };

    const std::vector<column> k_one_int = {bytelen_col(k_INTNTYPE, 4).named(u"n")};

    bytes one_row_result(std::uint32_t v) {
        return concat({colmetadata(k_one_int), row(k_one_int, {value::of(le32(v))})});
    }

    /**
     * RETURNVALUE in the TDS 7.1 layout (2.2.7.19): no length field.
     * ParamOrdinal USHORT, ParamName B_VARCHAR, Status BYTE, UserType
     * USHORT, Flags USHORT, TYPE_INFO, Value
     */
    bytes returnvalue_intn(std::uint16_t ordinal, const std::u16string & name, std::uint32_t v) {
        writer w;
        w.u8(k_tok_returnvalue).u16le(ordinal).b_varchar(name).u8(0x01 /* output param */);
        w.u16le(0).u16le(0x0001).u8(k_INTNTYPE).u8(4).u8(4).u32le(v);
        return w.buf;
    }

    /**
     * ALTMETADATA for COMPUTE SUM(n) over one INTN column, 7.1 layout
     * (2.2.7.1): Count USHORT, Id USHORT, ByCols UCHAR, then per column
     * Op BYTE, Operand USHORT, UserType USHORT, Flags USHORT, TYPE_INFO,
     * ColName B_VARCHAR. It follows the COLMETADATA, before the rows.
     */
    bytes compute_sum_metadata() {
        writer alt;
        alt.u8(k_tok_altmetadata).u16le(1).u16le(1).u8(0);
        alt.u8(0x4D /* SUM */).u16le(1).u16le(0).u16le(0x0001).u8(k_INTNTYPE).u8(4).b_varchar(u"");
        return alt.buf;
    }

    /**
     * The ALTROW for compute_sum_metadata() (2.2.7.2): Id USHORT, values
     */
    bytes compute_sum_row(std::uint32_t sum) {
        writer altrow;
        altrow.u8(k_tok_altrow).u16le(1).u8(4).u32le(sum);
        return altrow.buf;
    }

    /**
     * TABNAME with each table name in the multi-part form: NumParts BYTE,
     * then NumParts x US_VARCHAR (one reading of the garbled 7.1 Rev 1
     * grammar, see TOK-TAB-002)
     */
    bytes tabname_multipart(const std::vector<std::vector<std::u16string>> & names) {
        writer body;
        for (const auto & parts : names) {
            body.u8(static_cast<std::uint8_t>(parts.size()));
            for (const auto & p : parts) {
                body.us_varchar(p);
            }
        }
        return varlen_token(k_tok_tabname, body.buf);
    }

} // namespace

// --------------------------------------------------------------------------------
// 2.2.4 Token and tokenless streams
// --------------------------------------------------------------------------------

TEST_F(tokens, sql_batch_is_tokenless_and_its_response_is_a_token_stream) {
    TDS_SPEC("2.2.4, 2.2.4.1, 2.2.4.2", "TOK-001, TOK-002, GEN-001");
    // The request: tokenless, all described by the packet header (the
    // payload is the UCS-2 text, nothing in front of it). The response:
    // tokens back to back, consumed exactly up to EOM.
    auto r = query("SELECT 1", concat({one_row_result(1), done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    EXPECT_EQ(last_request().type, k_pkt_sql_batch);
    EXPECT_EQ(last_request().payload, utf16(u"SELECT 1"));
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows [0].fields [0], le32(1));
    EXPECT_EQ(server.unread_bytes(), 0u) << "the whole response is consumed";
}

TEST_F(tokens, every_token_split_at_every_byte_boundary) {
    TDS_SPEC("2.2.4.2, 2.2.3.2", "GEN-001 (a token may straddle packets anywhere)");
    // "Each new message starts in a new packet", but tokens may straddle
    // packets anywhere. Cut a response into two packets at every offset.
    const std::vector<column> cols = {bytelen_col(k_INTNTYPE, 4).named(u"id"),
                                      ushort_col(k_NVARCHARTYPE, 40).named(u"name"),
                                      decimal_col(k_DECIMALNTYPE, 10, 2).named(u"amount")};
    const bytes stream = concat(
        {envchange(k_env_database, u"tempdb", u"master"), info(5701, u"db changed"),
         colmetadata(cols),
         row(cols, {value::of(le32(1)), value::of(utf16(u"alice")),
                    value::of({0x01, 0x39, 0x30, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00})}),
         row(cols, {value::null(), value::null(), value::null()}), order({1}),
         done(k_done_count | k_done_more, 2), returnstatus(0), done(k_done_final, 0)});

    for (std::size_t cut = 1; cut < stream.size(); cut++) {
        rows.clear();
        infos.clear();
        const bytes first(stream.begin(), stream.begin() + static_cast<std::ptrdiff_t>(cut));
        const bytes second(stream.begin() + static_cast<std::ptrdiff_t>(cut), stream.end());
        writer w;
        w.raw(raw_packet(k_pkt_tabular_result, k_status_normal, first));
        w.raw(raw_packet(k_pkt_tabular_result, k_status_eom, second));
        server.then_respond(w.buf);
        auto r = drv().execute_query(tdsl::string_view{"SELECT id, name, amount"}, &row_cb, this);
        ASSERT_TRUE(r) << "cut at " << cut;
        ASSERT_EQ(rows.size(), 2u) << "cut at " << cut;
        EXPECT_EQ(rows [0].fields [1], utf16(u"alice")) << "cut at " << cut;
        EXPECT_TRUE(rows [1].nulls [0] && rows [1].nulls [1] && rows [1].nulls [2])
            << "cut at " << cut;
        EXPECT_EQ(infos.size(), 1u) << "cut at " << cut;
    }
}

// --------------------------------------------------------------------------------
// 2.2.4.2.1 Token classes
// --------------------------------------------------------------------------------

TEST_F(tokens, zero_length_class_row_is_sized_by_colmetadata) {
    TDS_SPEC("2.2.4.2.1, 2.2.4.2.1.1, 2.2.7.20", "TOK-003, TOK-004, GEN-002, TOK-ROW-001");
    // ROW (0xD1 = 1101 0001) is in the zero-length class, yet ColumnData
    // follows it: its size comes from COLMETADATA, never from a length
    // field. Two rows of different sizes, back to back.
    const std::vector<column> cols = {bytelen_col(k_INTNTYPE, 8).named(u"a"),
                                      ushort_col(k_BIGVARCHRTYPE, 10).named(u"b")};
    auto r = query("SELECT a, b FROM t",
                   concat({colmetadata(cols),
                           row(cols, {value::of(le64(0x1122334455667788ULL)), value::of({'f', 'o', 'o'})}),
                           row(cols, {value::of({0x05}), value::of({})}), done(k_done_count, 2)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows [0].fields [0], le64(0x1122334455667788ULL));
    EXPECT_EQ(rows [0].fields [1], (bytes{'f', 'o', 'o'}));
    EXPECT_EQ(rows [1].fields [0], (bytes{0x05}));
    EXPECT_EQ(r.affected_rows, 2u);
}

TEST_F(tokens, fixed_length_class_tokens_carry_their_size_in_the_token) {
    TDS_SPEC("2.2.4.2.1.2", "TOK-005, GEN-003, TKL-002 (OFFSET)");
    // Every fixed-length token of TDS 7.1, back to back, with values that
    // would look like token bytes if the client got a size wrong:
    // OFFSET 0x78 (4), RETURNSTATUS 0x79 (4), DONEINPROC/DONEPROC/DONE
    // 0xFF/0xFE/0xFD (8 in 7.1).
    auto r = query("EXEC p",
                   concat({offset(0x00FD, 0x00FD), one_row_result(0xFDFDFDFD),
                           doneinproc(k_done_count | k_done_more, 0xFDFDFDFD), returnstatus(-3),
                           doneproc(k_done_count | k_done_more, 0x000000FD), one_row_result(2),
                           done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows [0].fields [0], le32(0xFDFDFDFD));
    EXPECT_EQ(rows [1].fields [0], le32(2));
    EXPECT_EQ(r.affected_rows, 1u);
}

TEST_F(tokens, variable_length_tokens_the_client_does_not_use_are_skipped_by_length) {
    TDS_SPEC("2.2.4.2.1.3, 2.2.7.3, 2.2.7.17, 2.2.7.23",
             "TOK-007, TOK-CINF-001, TOK-CINF-002, TOK-ORD-001, TOK-TAB-001");
    // Browse-mode metadata around a result set (SELECT ... FOR BROWSE):
    // TABNAME, COLINFO and ORDER, each skipped by its USHORT length
    auto r = query("SELECT n FROM t ORDER BY n FOR BROWSE",
                   concat({colmetadata(k_one_int), tabname({u"dbo.t"}), colinfo({{1, 1, 0x00, u""}}),
                           order({1}), row(k_one_int, {value::of(le32(7))}),
                           done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows [0].fields [0], le32(7));
}

TEST_F(tokens, colinfo_column_name_is_present_only_with_different_name) {
    TDS_SPEC("2.2.7.3", "TOK-CINF-002, TOK-CINF-003");
    // Four ColProperty entries: an EXPRESSION (TableNum 0), a KEY, a
    // HIDDEN column, and one with DIFFERENT_NAME followed by its base name
    const std::vector<column> cols = {bytelen_col(k_INTNTYPE, 4).named(u"x"),
                                      bytelen_col(k_INTNTYPE, 4).named(u"k"),
                                      bytelen_col(k_INTNTYPE, 4).named(u"h"),
                                      bytelen_col(k_INTNTYPE, 4).named(u"m")};
    const std::vector<value> v = {value::of(le32(1)), value::of(le32(2)), value::of(le32(3)),
                                  value::of(le32(4))};
    auto r = query("SELECT n + 1 AS x, k, m AS m FROM t FOR BROWSE",
                   concat({colmetadata(cols), tabname({u"t"}),
                           colinfo({{1, 0, 0x04, u""}, {2, 1, 0x08, u""}, {3, 1, 0x10, u""},
                                    {4, 1, 0x20, u"realname"}}),
                           row(cols, v), done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows [0].fields [3], le32(4));
}

TEST_F(tokens, order_with_several_columns) {
    TDS_SPEC("2.2.7.17", "TOK-ORD-001");
    // ORDER BY 2, 1: ColNum is repeated, Length = 2 * columns
    const std::vector<column> cols = {bytelen_col(k_INTNTYPE, 4).named(u"a"),
                                      bytelen_col(k_INTNTYPE, 4).named(u"b")};
    auto r = query("SELECT a, b FROM t ORDER BY 2, 1",
                   concat({colmetadata(cols), order({2, 1}),
                           row(cols, {value::of(le32(1)), value::of(le32(2))}),
                           done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows [0].fields [1], le32(2));
}

TEST_F(tokens, tabname_is_skipped_whatever_the_table_name_form) {
    TDS_SPEC("2.2.7.23", "TOK-TAB-001, TOK-TAB-002");
    // The 7.1 Rev 1 TABNAME grammar is garbled: either one US_VARCHAR per
    // table name, or NumParts BYTE + NumParts x US_VARCHAR. The client
    // only needs Length. Both forms, with two table names each.
    auto r = query("SELECT ... FOR BROWSE",
                   concat({colmetadata(k_one_int), tabname({u"dbo.t", u"dbo.u"}),
                           row(k_one_int, {value::of(le32(1))}), done(k_done_count | k_done_more, 1),
                           colmetadata(k_one_int), tabname_multipart({{u"dbo", u"t"}, {u"u"}}),
                           row(k_one_int, {value::of(le32(2))}), done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows [1].fields [0], le32(2));
}

TEST_F(tokens, sspi_token_is_skipped_by_its_ushort_length) {
    TDS_SPEC("2.2.7.22, 2.2.4.2.1.3", "TOK-SSPI-001, TOK-007");
    // SSPIBuffer = US_VARBYTE (the description's "B_VARBYTE format"
    // contradicts the grammar; the USHORT length is the established
    // reading). Unexpected for a SQL-auth client, but its length is known.
    auto r = query("SELECT 1", concat({varlen_token(k_tok_sspi, bytes(300, 0x55)),
                                       one_row_result(3), done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows [0].fields [0], le32(3));
}

TEST_F(tokens, offset_token_is_a_fixed_4_byte_token) {
    TDS_SPEC("2.2.7.16, 2.2.4.2.1.2", "TOK-OFF-001, TOK-OFF-002, TKL-002");
    // OFFSET (0x78) exists in TDS 7.1 (removed in 7.2): Identifier USHORT,
    // OffSetLen USHORT. Sent after SET OFFSETS; the fields are opaque.
    auto r = query("SET OFFSETS SELECT ON SELECT 1",
                   concat({offset(0x00C1, 0x0004), offset(0x0000, 0xFFFF), one_row_result(5),
                           done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows [0].fields [0], le32(5));
}

TEST_F(tokens, returnstatus_is_a_fixed_4_byte_token_in_a_batch_response) {
    TDS_SPEC("2.2.7.18", "TOK-RST-001, TOK-RST-002");
    // EXEC from a SQL batch: RETURNSTATUS appears in a batch response too.
    // The value is a signed LONG (-1 = FF FF FF FF).
    // An INFO right after it is only found if exactly 4 bytes were taken.
    auto r = query("EXEC p", concat({one_row_result(1), doneinproc(k_done_count | k_done_more, 1),
                                     returnstatus(-1), info(0, u"after the status"),
                                     doneproc(k_done_more), done(k_done_final)}));
    EXPECT_TRUE(r);
    EXPECT_FALSE(r.response_error);
    EXPECT_EQ(rows.size(), 1u);
    ASSERT_EQ(infos.size(), 1u) << "the token after RETURNSTATUS is found";
    EXPECT_EQ(infos [0].msgtext, u"after the status");
}

TEST_F(tokens, returnvalue_is_a_variable_length_class_token_without_a_length) {
    TDS_SPEC("2.2.4.2.1.3, 2.2.7.19", "GEN-004");
    TDS_DEVIATION("DEV-RETURNVALUE");
    // "Except as noted": RETURNVALUE (0xAC = 1010 1100) is in the
    // variable-length class but has no Length. The two bytes after the
    // token are ParamOrdinal, not a length.
    server.then_respond(packetize(k_pkt_tabular_result,
                                  concat({returnstatus(0), returnvalue_intn(1, u"@out", 7),
                                          one_row_result(9), doneproc(k_done_count, 1)})));
    auto r = drv().execute_rpc(tdsl::string_view{"SET @out = 7; SELECT 9"}, {},
                               driver_t::sql_command_rpc_mode::executesql, &row_cb, this);
    EXPECT_TRUE(r.has_value());
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows [0].fields [0], le32(9));
}

// --------------------------------------------------------------------------------
// 2.2.5.8 The TDS 7.1 token set
// --------------------------------------------------------------------------------

TEST_F(tokens, every_71_server_token_in_one_response) {
    TDS_SPEC("2.2.5.8", "TKL-001");
    // All server tokens of TDS 7.1 that can appear in a response to a SQL
    // batch, except LOGINACK (login only) and the COMPUTE/RETURNVALUE
    // tokens (see the next tests): every one parsed or skipped, in sync.
    const std::vector<column> cols = {bytelen_col(k_INTNTYPE, 4).named(u"n"),
                                      text_col(k_TEXTTYPE).named(u"t")};
    auto r = query("...",
                   concat({envchange(k_env_database, u"db2", u"master"), info(5701, u"ctx"),
                           offset(0x00C1, 0), colmetadata(cols), tabname({u"dbo.t"}),
                           colinfo({{1, 1, 0, u""}, {2, 1, 0, u""}}), order({1}),
                           row(cols, {value::of(le32(1)), value::of({'x'})}),
                           done(k_done_count | k_done_more, 1), varlen_token(k_tok_sspi, bytes(4, 0)),
                           error(50000, u"user error", 16), done(k_done_error | k_done_more),
                           one_row_result(2), doneinproc(k_done_count | k_done_more, 1),
                           returnstatus(0), doneproc(k_done_more), done(k_done_final)}));
    EXPECT_FALSE(r) << "the ERROR/DONE_ERROR is reported";
    EXPECT_TRUE(r.status.error());
    EXPECT_FALSE(r.response_error) << "every token is understood";
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows [0].fields [1], (bytes{'x'}));
    EXPECT_EQ(rows [1].fields [0], le32(2));
    EXPECT_EQ(infos.size(), 2u);
}

TEST_F(tokens, compute_result_tokens_of_a_71_server) {
    TDS_SPEC("2.2.5.8, 2.2.7.1, 2.2.7.2, <38>, <39>", "TKL-001, TKL-002");
    TDS_DEVIATION("DEV-ALTMETADATA");
    // SQL Server 2000 (TDS 7.1) sends ALTMETADATA/ALTROW for COMPUTE
    auto r = query("SELECT n FROM t COMPUTE SUM(n)",
                   concat({colmetadata(k_one_int), compute_sum_metadata(),
                           row(k_one_int, {value::of(le32(42))}), compute_sum_row(42),
                           done(k_done_count | k_done_more, 1), one_row_result(5),
                           done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    EXPECT_EQ(rows.size(), 2u) << "the result set after the COMPUTE row is delivered";
}

// --------------------------------------------------------------------------------
// 2.2.4.2.1.4 Variable count token: COLMETADATA structure
// --------------------------------------------------------------------------------

TEST_F(tokens, colmetadata_count_is_a_ushort_column_count) {
    TDS_SPEC("2.2.4.2.1.4, 2.2.7.4", "TOK-012, GEN-006, TOK-CMD-001, TOK-CMD-007");
    // Count (LE USHORT) ColumnData entries, the first one right after
    // Count (no CekTable in 7.1); the metadata describes the ROW layout
    drv().option_set_read_column_names(true);
    const std::vector<column> cols = {bytelen_col(k_INTNTYPE, 4).named(u"id"),
                                      ushort_col(k_BIGVARCHRTYPE, 3).named(u"bar"),
                                      fixed_col(k_INT2TYPE).named(u"s")};
    auto r = query("SELECT id, bar, s FROM t",
                   concat({colmetadata(cols),
                           row(cols, {value::of(le32(1)), value::of({'f', 'o', 'o'}), value::of(le16(3))}),
                           done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(columns.size(), 3u);
    EXPECT_EQ(columns [1].type, static_cast<tdsl::detail::e_tds_data_type>(k_BIGVARCHRTYPE));
    ASSERT_EQ(column_names.size(), 3u);
    EXPECT_EQ(column_names [1], u"bar");
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows [0].fields [1], (bytes{'f', 'o', 'o'}));
    EXPECT_EQ(rows [0].fields [2], le16(3));
}

TEST_F(tokens, colmetadata_without_columns) {
    TDS_SPEC("2.2.7.4, 2.2.4.2.1.4, <41>", "TOK-CMD-008, TOK-012");
    // Count 0xFFFF (NoMetaData) "has the same effect on Count as a zero
    // value": no ColumnData follows. Either must not be walked as 65535
    // columns; the next token follows right after Count.
    writer nometa;
    nometa.u8(k_tok_colmetadata).u16le(0xFFFF);
    writer zero;
    zero.u8(k_tok_colmetadata).u16le(0x0000);
    auto r = query("EXEC p", concat({nometa.buf, done(k_done_more), zero.buf, done(k_done_more),
                                     one_row_result(4), done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows [0].fields [0], le32(4));
}

TEST_F(tokens, fixed_length_types_have_a_one_byte_type_info) {
    TDS_SPEC("2.2.4.2.1.2, 2.2.7.4", "TOK-006");
    // INT4/MONEY/BIT/DATETIME: TYPE_INFO is the Type byte only, then
    // ColName follows directly
    drv().option_set_read_column_names(true);
    const std::vector<column> cols = {fixed_col(k_INT4TYPE).named(u"i"),
                                      fixed_col(k_MONEYTYPE).named(u"m"),
                                      fixed_col(k_BITTYPE).named(u"b"),
                                      fixed_col(k_DATETIMETYPE).named(u"d")};
    auto r = query("SELECT i, m, b, d FROM t",
                   concat({colmetadata(cols),
                           row(cols, {value::of(le32(5)), value::of(bytes(8, 0)), value::of({1}),
                                      value::of(bytes(8, 0x11))}),
                           done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(column_names.size(), 4u);
    EXPECT_EQ(column_names [3], u"d");
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows [0].fields [2], (bytes{1}));
    EXPECT_EQ(rows [0].fields [3], bytes(8, 0x11));
}

TEST_F(tokens, user_type_is_a_ushort_and_does_not_change_the_type) {
    TDS_SPEC("2.2.7.4", "TOK-CMD-002, TOK-CMD-009");
    // UserType 0x0050 (timestamp, a BIGBINARY(8)) and 0x0101 (an alias
    // type over INTN): two bytes each, the value decoded by TYPE_INFO
    std::vector<column> cols = {ushort_col(k_BIGBINARYTYPE, 8).named(u"ts"),
                                bytelen_col(k_INTNTYPE, 4).named(u"a")};
    cols [0].user_type = 0x0050;
    cols [1].user_type = 0x0101;
    auto r = query("SELECT ts, a FROM t",
                   concat({colmetadata(cols), row(cols, {value::of(bytes(8, 0x07)), value::of(le32(6))}),
                           done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(columns.size(), 2u);
    EXPECT_EQ(columns [0].user_type, 0x0050u);
    EXPECT_EQ(columns [1].user_type, 0x0101u);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows [0].fields [0], bytes(8, 0x07));
    EXPECT_EQ(rows [0].fields [1], le32(6));
}

TEST_F(tokens, flags_are_a_little_endian_ushort) {
    TDS_SPEC("2.2.7.4, 2.2.5.1.1", "TOK-CMD-003, TOK-CMD-004, GEN-009");
    // Flags 0x0019 (fNullable, usUpdateable = 2 "unknown", fIdentity) on
    // the wire as 19 00; 0x0003 (fNullable, fCaseSen) as 03 00
    std::vector<column> cols = {bytelen_col(k_INTNTYPE, 4).named(u"id"),
                                ushort_col(k_BIGVARCHRTYPE, 10).named(u"s")};
    cols [0].flags = 0x0019;
    cols [1].flags = 0x0003;
    const bytes md = colmetadata(cols);
    // 81 | 02 00 | UserType 00 00 | Flags 19 00 | ...
    ASSERT_EQ(md [5], 0x19);
    ASSERT_EQ(md [6], 0x00);
    auto r = query("SELECT id, s FROM t",
                   concat({md, row(cols, {value::of(le32(1)), value::of({'a'})}), done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(columns.size(), 2u);
    EXPECT_EQ(columns [0].flags, 0x0019u);
    EXPECT_TRUE(columns [0].flags & 0x0001) << "fNullable is the least significant bit";
    EXPECT_EQ(columns [1].flags, 0x0003u);
}

TEST_F(tokens, reserved_flag_bits_are_ignored) {
    TDS_SPEC("2.2.5.1, 2.2.7.4", "GEN-007, TOK-CMD-005");
    // In 7.1, fComputed (0x0020), fFixedLenCLRType (0x0100), usReserved
    // (0x1E00) and fHidden/fKey/fNullableUnknown (0xE000) are reserved:
    // "MUST be ignored on receipt". The result must equal Flags = 0x0001.
    auto run = [this](std::uint16_t extra) {
        rows.clear();
        std::vector<column> cols = {bytelen_col(k_INTNTYPE, 4).named(u"a"),
                                    ushort_col(k_NVARCHARTYPE, 20).named(u"b"),
                                    text_col(k_NTEXTTYPE).named(u"c")};
        for (auto & c : cols) {
            c.flags = static_cast<std::uint16_t>(0x0001 | extra);
        }
        auto r = query("SELECT a, b, c FROM t",
                       concat({colmetadata(cols),
                               row(cols, {value::of(le32(1)), value::of(utf16(u"x")), value::null()}),
                               done(k_done_count, 1)}));
        EXPECT_TRUE(r) << std::hex << extra;
        return rows;
    };
    const auto plain    = run(0x0000);
    const auto reserved = run(0x0020 | 0x0100 | 0x1E00 | 0xE000);
    ASSERT_EQ(plain.size(), 1u);
    ASSERT_EQ(reserved.size(), 1u);
    EXPECT_EQ(reserved [0].fields, plain [0].fields);
    EXPECT_EQ(reserved [0].nulls, plain [0].nulls);
}

TEST_F(tokens, table_name_is_present_only_for_text_ntext_image_columns) {
    TDS_SPEC("2.2.7.4", "TOK-CMD-006");
    // TableName (7.1: one US_VARCHAR) follows TYPE_INFO for the TEXT,
    // NTEXT and IMAGE columns only. If the client read it for the other
    // columns (or skipped it for these), the names would be garbage.
    drv().option_set_read_column_names(true);
    std::vector<column> cols = {bytelen_col(k_INTNTYPE, 4).named(u"a"),
                                text_col(k_TEXTTYPE).named(u"b"),
                                ushort_col(k_NVARCHARTYPE, 10).named(u"c"),
                                text_col(k_NTEXTTYPE).named(u"d"),
                                text_col(k_IMAGETYPE).named(u"e")};
    cols [1].table = u"dbo.mytable";
    cols [3].table = u"";
    cols [4].table = u"server.db.dbo.t";
    auto r = query("SELECT a, b, c, d, e FROM t",
                   concat({colmetadata(cols),
                           row(cols, {value::of(le32(1)), value::of({'t'}), value::of(utf16(u"n")),
                                      value::null(), value::of({0xFF})}),
                           done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(column_names.size(), 5u);
    EXPECT_EQ(column_names [0], u"a");
    EXPECT_EQ(column_names [1], u"b");
    EXPECT_EQ(column_names [2], u"c");
    EXPECT_EQ(column_names [3], u"d");
    EXPECT_EQ(column_names [4], u"e");
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows [0].fields [4], (bytes{0xFF}));
}

TEST_F(tokens, column_names_are_b_varchar_in_characters) {
    TDS_SPEC("2.2.7.4, 2.2.5.2", "TOK-CMD-010, GEN-010");
    // ColName B_VARCHAR: the length counts UCS-2 characters (3 = 6
    // bytes). An expression column has an empty name (length 0).
    drv().option_set_read_column_names(true);
    const std::vector<column> cols = {bytelen_col(k_INTNTYPE, 4).named(u""),
                                      bytelen_col(k_INTNTYPE, 4).named(u"bar"),
                                      bytelen_col(k_INTNTYPE, 4).named(std::u16string(128, u'z'))};
    auto r = query("SELECT 1, bar, zzz FROM t",
                   concat({colmetadata(cols),
                           row(cols, {value::of(le32(1)), value::of(le32(2)), value::of(le32(3))}),
                           done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(column_names.size(), 3u);
    EXPECT_EQ(column_names [0], u"");
    EXPECT_EQ(column_names [1], u"bar");
    EXPECT_EQ(column_names [2], std::u16string(128, u'z'));
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows [0].fields [2], le32(3));
}

// --------------------------------------------------------------------------------
// 2.2.7.20 ROW structure and value lengths (2.2.4.2.1.3)
// --------------------------------------------------------------------------------

TEST_F(tokens, row_value_lengths_null_and_empty) {
    TDS_SPEC("2.2.4.2.1.3, 2.2.7.20",
             "TOK-008, TOK-009, TOK-010, GEN-005, TOK-ROW-001, TOK-ROW-002");
    // One row with values, one with NULLs, one with empty values, each
    // ending in a sentinel column that is only right if the lengths are:
    //  - char/binary: 0xFFFF is NULL, 0x0000 is empty (not NULL)
    //  - nullable fixed types (INTN): length 0 is NULL
    //  - text/ntext/image: a NULL has TextPointer length 0 and neither
    //    TextPointer, Timestamp nor data
    const std::vector<column> cols = {bytelen_col(k_INTNTYPE, 4), ushort_col(k_NVARCHARTYPE, 20),
                                      ushort_col(k_BIGVARBINTYPE, 20), text_col(k_TEXTTYPE),
                                      text_col(k_IMAGETYPE), fixed_col(k_INT4TYPE)};
    auto r = query("SELECT ...",
                   concat({colmetadata(cols),
                           row(cols, {value::of(le32(1)), value::of(utf16(u"ab")), value::of({9}),
                                      value::of({'t', 'x'}), value::of({0}), value::of(le32(0xA1))}),
                           row(cols, {value::null(), value::null(), value::null(), value::null(),
                                      value::null(), value::of(le32(0xA2))}),
                           row(cols, {value::null(), value::of({}), value::of({}), value::of({}),
                                      value::of({}), value::of(le32(0xA3))}),
                           done(k_done_count, 3)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 3u);
    EXPECT_EQ(rows [0].fields [3], (bytes{'t', 'x'}));
    EXPECT_EQ(rows [0].fields [5], le32(0xA1));
    for (int c = 0; c < 5; c++) {
        EXPECT_TRUE(rows [1].nulls [c]) << "column " << c;
    }
    EXPECT_EQ(rows [1].fields [5], le32(0xA2));
    EXPECT_FALSE(rows [2].nulls [1]) << "a zero length NVARCHAR is empty, not NULL";
    EXPECT_TRUE(rows [2].fields [1].empty());
    EXPECT_FALSE(rows [2].nulls [2]) << "a zero length VARBINARY is empty, not NULL";
    EXPECT_FALSE(rows [2].nulls [3]) << "a zero length TEXT (with a TextPointer) is empty";
    EXPECT_EQ(rows [2].fields [5], le32(0xA3));
}

TEST_F(tokens, text_length_above_2_gigabytes_is_rejected) {
    TDS_SPEC("2.2.4.2.1.3", "TOK-009 (0 to 0x7FFFFFFF; no other length is supported)");
    TDS_DEVIATION("DEV-TEXT-LENGTH");
    // A TEXT value claiming 0x80000000 bytes: not a valid length. The
    // client must report it as an invalid response, not wait for 2 GB
    // (which ends in a network error once the data runs out).
    const std::vector<column> cols = {text_col(k_TEXTTYPE)};
    writer w;
    w.raw(colmetadata(cols));
    w.u8(k_tok_row).b_varbyte(bytes(16, 0xAB)).raw(bytes(8, 0xCD)).u32le(0x80000000u).raw({'a', 'b'});
    w.raw(done(k_done_count, 1));
    auto r = query("SELECT t FROM t", w.buf);
    EXPECT_FALSE(r);
    EXPECT_TRUE(r.response_error) << "the length is rejected as invalid";
    EXPECT_FALSE(r.network_error) << "not by waiting for data that never comes";
    EXPECT_TRUE(rows.empty());
}
