/**
 * _________________________________________________
 * TDS 7.1 conformance: completion, environment and
 * message tokens
 * (MS-TDS 2.2.4.3, 2.2.7.6 DONE, 2.2.7.7 DONEINPROC,
 *  2.2.7.8 DONEPROC, 2.2.7.9 ENVCHANGE, 2.2.7.10 ERROR,
 *  2.2.7.13 INFO)
 *
 * Requirement IDs refer to requirements/tokens.md.
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#include "support/conformance.hpp"

#include <string>

using namespace tds71;

namespace {

    struct completion : conformance_test {
        void SetUp() override {
            login();
            // Only what the request under test produces
            infos.clear();
            rows.clear();
        }
    };

    // Tests that need their own login response
    struct login_tokens : conformance_test {};

    const std::vector<column> k_one_int = {bytelen_col(k_INTNTYPE, 4).named(u"n")};

    bytes one_row_result(std::uint32_t v) {
        return concat({colmetadata(k_one_int), row(k_one_int, {value::of(le32(v))})});
    }

    // An SQL text large enough to need several 512-byte packets
    std::string large_sql() {
        return "SELECT '" + std::string(1500, 'p') + "'";
    }

} // namespace

// --------------------------------------------------------------------------------
// 2.2.7.6 DONE
// --------------------------------------------------------------------------------

TEST_F(completion, done_row_count_is_4_bytes_in_71) {
    TDS_SPEC("2.2.7.6, <44>, 2.2.5.1", "TOK-DONE-004, GEN-008");
    // FD 10 00 C1 00 05 00 00 00 FD ...: with an 8-byte (7.2) row count
    // the second DONE would be swallowed. Little-endian: 2A 00 00 00 = 42.
    auto r = query("UPDATE a; UPDATE b",
                   concat({done(k_done_count | k_done_more, 0x01020304), done(k_done_count, 42)}));
    EXPECT_TRUE(r);
    EXPECT_EQ(r.affected_rows, 42u);
}

TEST_F(completion, done_count_bit_says_whether_the_row_count_is_valid) {
    TDS_SPEC("2.2.7.6", "TOK-DONE-008");
    // DONE without DONE_COUNT: DoneRowCount is not a row count (77 is junk)
    auto r = query("UPDATE a; PRINT 'x'",
                   concat({done(k_done_count | k_done_more, 5), done(k_done_final, 77)}));
    EXPECT_TRUE(r);
    EXPECT_EQ(r.affected_rows, 5u) << "a DoneRowCount without DONE_COUNT is not a row count";
    // DONE_COUNT with 0: a valid count of zero rows
    auto r2 = query("UPDATE a; UPDATE b WHERE 1 = 0",
                    concat({done(k_done_count | k_done_more, 5), done(k_done_count, 0)}));
    EXPECT_TRUE(r2);
    EXPECT_EQ(r2.affected_rows, 0u) << "DONE_COUNT with 0 is a valid count of 0";
}

TEST_F(completion, done_more_means_the_response_continues) {
    TDS_SPEC("2.2.7.6", "TOK-DONE-001, TOK-DONE-005");
    // All but the final DONE have DONE_MORE: the results after a DONE_MORE
    // belong to the same response
    auto r = query("SELECT 1; SELECT 2; SELECT 3",
                   concat({one_row_result(1), done(k_done_count | k_done_more, 1),
                           one_row_result(2), done(k_done_count | k_done_more, 1),
                           one_row_result(3), done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 3u);
    EXPECT_EQ(rows [2].fields [0], le32(3));
}

TEST_F(completion, response_without_final_done_is_incomplete) {
    TDS_SPEC("2.2.7.6", "TOK-DONE-005 (DONE_FINAL)");
    // The response ends (EOM) with a DONE_MORE: no final DONE
    auto r = query("SELECT 1", concat({one_row_result(1), done(k_done_count | k_done_more, 1)}));
    EXPECT_FALSE(r) << "a response whose last DONE has DONE_MORE set is not complete";
}

TEST_F(completion, done_error_reports_the_statement_error) {
    TDS_SPEC("2.2.7.6, 2.2.7.10", "TOK-DONE-006");
    auto r = query("SELECT * FROM nope",
                   concat({error(208, u"Invalid object name 'nope'."), done(k_done_error)}));
    EXPECT_FALSE(r);
    EXPECT_TRUE(r.status.error());
    ASSERT_EQ(infos.size(), 1u);
    EXPECT_EQ(infos [0].number, 208u);
}

TEST_F(completion, done_error_without_an_error_token_is_still_a_failure) {
    TDS_SPEC("2.2.7.6", "TOK-DONE-006 (a preceding ERROR token SHOULD, not MUST, be sent)");
    auto r = query("SELECT 1", done(k_done_error));
    EXPECT_FALSE(r);
    EXPECT_TRUE(r.status.error());
    EXPECT_FALSE(r.response_error) << "a valid response, reporting a failed statement";
}

TEST_F(completion, an_error_in_an_earlier_statement_is_not_hidden) {
    TDS_SPEC("2.2.7.6", "TOK-DONE-001, TOK-DONE-006");
    auto r = query("BAD; SELECT 1",
                   concat({error(102, u"syntax"), done(k_done_error | k_done_more),
                           one_row_result(1), done(k_done_count, 1)}));
    EXPECT_FALSE(r) << "the batch had an error, even if the last statement succeeded";
    EXPECT_EQ(rows.size(), 1u);
}

TEST_F(completion, done_srverror_marks_the_result_set_for_discarding) {
    TDS_SPEC("2.2.7.6", "TOK-DONE-010");
    // Rows, then a severe error: DONE_SRVERROR says the result set (rows
    // already delivered) is to be discarded. The client must report it,
    // so the application can drop the rows.
    auto r = query("SELECT n FROM t",
                   concat({colmetadata(k_one_int), row(k_one_int, {value::of(le32(1))}),
                           row(k_one_int, {value::of(le32(2))}), error(50000, u"severe", 18),
                           done(k_done_srverror)}));
    EXPECT_FALSE(r);
    EXPECT_TRUE(r.status.srverror());
}

TEST_F(completion, done_inxact_bit_is_not_an_error) {
    TDS_SPEC("2.2.7.6, <43>", "TOK-DONE-007");
    // DONE_INXACT is "not set by SQL Server and reserved": 0x14 is 0x10
    auto r = query("BEGIN TRAN; UPDATE t SET a = 1", done(k_done_count | k_done_inxact, 4));
    EXPECT_TRUE(r);
    EXPECT_EQ(r.affected_rows, 4u);
}

TEST_F(completion, curcmd_is_opaque) {
    TDS_SPEC("2.2.7.6", "TOK-DONE-011");
    // "The TDS layer does not evaluate the value"
    for (std::uint16_t curcmd : {0x0000, 0x00C1, 0x00C3, 0x00E0, 0xFFFF}) {
        rows.clear();
        auto r = query("SELECT 1", concat({one_row_result(1), done(k_done_count, 1, curcmd)}));
        EXPECT_TRUE(r) << "CurCmd " << curcmd;
        EXPECT_EQ(r.affected_rows, 1u) << "CurCmd " << curcmd;
        EXPECT_EQ(rows.size(), 1u) << "CurCmd " << curcmd;
    }
}

TEST_F(completion, undefined_done_status_bits_are_ignored) {
    TDS_SPEC("2.2.7.6", "TOK-DONE-012");
    // 0x40, 0x80 (DONE_RPCINBATCH is DONEPROC only) and 0x200-0x8000 are
    // not defined for DONE: a DONE_COUNT with them is still a successful,
    // final DONE with a valid count.
    auto r = query("UPDATE t SET a = 1",
                   done(static_cast<std::uint16_t>(k_done_count | 0x0040 | 0x0080 | 0xFE00), 3));
    EXPECT_TRUE(r);
    EXPECT_EQ(r.affected_rows, 3u);
}

// --------------------------------------------------------------------------------
// 2.2.4.3, 2.2.7.7 DONEINPROC, 2.2.7.8 DONEPROC
// --------------------------------------------------------------------------------

TEST_F(completion, a_batch_response_may_end_with_doneproc) {
    TDS_SPEC("2.2.4.3", "TOK-013");
    // "the server MAY generate a DONEPROC or DONEINPROC token instead"
    auto r = query("EXEC p", concat({one_row_result(1), doneinproc(k_done_count | k_done_more, 1),
                                     returnstatus(0), doneproc(k_done_count, 1)}));
    EXPECT_TRUE(r);
    EXPECT_EQ(rows.size(), 1u);
    EXPECT_EQ(r.affected_rows, 1u);
}

TEST_F(completion, procedure_statements_complete_with_doneinproc_and_doneproc) {
    TDS_SPEC("2.2.7.6, 2.2.7.7, 2.2.7.8, 4.9",
             "TOK-DONE-003, TOK-DIP-001, TOK-DIP-002, TOK-DP-001, TOK-DP-002, TOK-RST-001");
    // EXEC from a batch: DONEINPROC per statement in the procedure (with
    // a 4-byte count: FF 11 00 C1 00 01 00 00 00), RETURNSTATUS between
    // DONEINPROC and DONEPROC (as in example 4.9), DONEPROC for the
    // procedure, DONE for the EXEC statement itself.
    auto r = query("EXEC p",
                   concat({one_row_result(1), doneinproc(k_done_count | k_done_more, 1),
                           one_row_result(2), doneinproc(k_done_count | k_done_more, 0x00FDFDFD),
                           returnstatus(0), doneproc(k_done_count | k_done_more, 2, 0xE0),
                           done(k_done_final, 0, 0xE0)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows [1].fields [0], le32(2));
}

TEST_F(completion, doneinproc_error_fails_the_statement_and_the_procedure_continues) {
    TDS_SPEC("2.2.7.7", "TOK-DIP-003");
    auto r = query("EXEC p",
                   concat({error(547, u"constraint", 16), doneinproc(k_done_error | k_done_more),
                           one_row_result(3), doneinproc(k_done_count | k_done_more, 1),
                           returnstatus(-6), doneproc(k_done_error)}));
    EXPECT_FALSE(r) << "a statement in the procedure failed";
    EXPECT_TRUE(r.status.error());
    ASSERT_EQ(rows.size(), 1u) << "the rest of the procedure is delivered";
    EXPECT_EQ(rows [0].fields [0], le32(3));
}

TEST_F(completion, doneproc_followed_by_more_only_with_done_more) {
    TDS_SPEC("2.2.7.8", "TOK-DP-001, TOK-DP-003");
    // Two procedures in one batch: a DONEPROC for each; the first has
    // DONE_MORE (and DONE_RPCINBATCH 0x80, as in a batch of RPCs), the
    // last is final
    auto r = query("EXEC a; EXEC b",
                   concat({one_row_result(1), doneproc(0x0080 | k_done_count | k_done_more, 1),
                           one_row_result(2), doneproc(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 2u);
    // A DONEPROC with DONE_ERROR is a failed procedure
    auto r2 = query("EXEC c", concat({error(50000, u"failed", 16), doneproc(k_done_error)}));
    EXPECT_FALSE(r2);
    EXPECT_TRUE(r2.status.error());
}

// --------------------------------------------------------------------------------
// 2.2.7.9 ENVCHANGE
// --------------------------------------------------------------------------------

TEST_F(completion, envchange_types_of_71_are_parsed) {
    TDS_SPEC("2.2.7.9, 4.4, 2.2.5.2",
             "TOK-ENV-001, TOK-ENV-003, TOK-ENV-005, TOK-ENV-006, TOK-ENV-007, GEN-010, GEN-011");
    // Types 1-4: B_VARCHAR new/old; 5, 6: B_VARCHAR new, old %x00
    // (sent to 7.0 clients only, so a 7.1 client tolerates them); 7: a
    // 5-byte COLLATION as B_VARBYTE, empty old value (example 4.4)
    auto r = query("USE tempdb",
                   concat({envchange(k_env_database, u"tempdb", u"master"),
                           envchange(k_env_language, u"Deutsch", u""),
                           envchange(k_env_charset, u"iso_1", u"cp850"),
                           envchange(k_env_unicode_lcid, u"1033", u""),
                           envchange(k_env_unicode_cmpflags, u"196609", u""),
                           envchange_bytes(k_env_sql_collation,
                                           bytes(k_collation_latin1_ci_as,
                                                 k_collation_latin1_ci_as + 5),
                                           bytes{}),
                           one_row_result(1), done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    EXPECT_FALSE(r.response_error);
    ASSERT_EQ(rows.size(), 1u) << "the stream stays in sync after every ENVCHANGE type";
}

TEST_F(completion, envchange_of_unknown_type_is_skipped_by_length) {
    TDS_SPEC("2.2.7.9, 2.2.4.2.1.3", "TOK-ENV-002");
    // Length covers Type + NewValue + OldValue. Type 8 (begin transaction,
    // TDS 7.2) with B_VARBYTE values, and an undefined type 0x63.
    auto r = query("SELECT 1", concat({envchange_bytes(8, bytes(8, 0x11), bytes{}),
                                       varlen_token(k_tok_envchange, {0x63, 0x00, 0x00}),
                                       one_row_result(1), done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 1u);
}

TEST_F(login_tokens, packet_size_envchange_applies_from_the_next_message) {
    TDS_SPEC("2.2.7.9", "TOK-ENV-004");
    // Login response with ENVCHANGE type 4 "512" (a decimal string). The
    // client MUST use it from the message following the login response.
    login(default_params(), standard_login_response(u"512"));
    server.max_client_packet = 512;
    const std::string sql    = large_sql();
    query(sql.c_str(), done(k_done_final));
    const auto & req = last_request();
    ASSERT_GE(req.packets.size(), 2u);
    EXPECT_EQ(req.packets [0].length, 512u);
    for (const auto & p : req.packets) {
        EXPECT_LE(p.length, 512u);
    }
}

TEST_F(completion, packet_size_outside_512_to_32767_is_not_used) {
    TDS_SPEC("2.2.7.9, 2.2.3.1.3", "TOK-ENV-004 (the server MUST send 512-32767)");
    // A server that breaks the rule must not make the client send packets
    // of an invalid size (2.2.3.1.3: 512 to 32767). Whether it keeps the
    // current size, clamps the value or rejects it is its choice; the
    // packets of the next request must be valid either way.
    for (const char16_t * v : {u"511", u"32768", u"40000", u"100", u"", u"4k"}) {
        query("x", concat({envchange(k_env_packet_size, v, u"4096"), done(k_done_final)}));
        const auto before     = server.messages.size();
        const std::string sql = "SELECT '" + std::string(5000, 'q') + "'";
        query(sql.c_str(), done(k_done_final));
        ASSERT_EQ(server.messages.size(), before + 1) << "after packet size \"" << narrow(v) << "\"";
        const auto & pkts = last_request().packets;
        for (std::size_t i = 0; i < pkts.size(); i++) {
            EXPECT_LE(pkts [i].length, k_max_packet_size) << "after packet size \"" << narrow(v) << "\"";
            if (i + 1 < pkts.size()) {
                EXPECT_GE(pkts [i].length, 512u)
                    << "a non-final packet after packet size \"" << narrow(v) << "\"";
            }
        }
    }
}

// --------------------------------------------------------------------------------
// 2.2.7.10 ERROR, 2.2.7.13 INFO
// --------------------------------------------------------------------------------

TEST_F(login_tokens, info_messages_of_the_login_response) {
    TDS_SPEC("2.2.7.13, 4.4", "TOK-INFO-001");
    // The 7.1 form of the login response (USHORT LineNumber) with INFO
    // 5701 (database context) and 5703 (language), class 0
    login();
    ASSERT_EQ(infos.size(), 2u);
    EXPECT_EQ(infos [0].number, 5701u);
    EXPECT_EQ(infos [1].number, 5703u);
    EXPECT_EQ(infos [0].class_, 0u);
    EXPECT_FALSE(infos [0].msgtext.empty());
}

TEST_F(completion, info_fields_are_delivered) {
    TDS_SPEC("2.2.7.13", "TOK-INFO-002");
    query("PRINT 'hello'",
          concat({message_token(k_tok_info, 0, 1, 0, u"hello", u"SRV1", u"proc_x", 3),
                  done(k_done_final)}));
    ASSERT_EQ(infos.size(), 1u);
    EXPECT_EQ(infos [0].msgtext, u"hello");
    EXPECT_EQ(infos [0].server_name, u"SRV1");
    EXPECT_EQ(infos [0].proc_name, u"proc_x");
    EXPECT_EQ(infos [0].line_number, 3u);
    EXPECT_EQ(infos [0].state, 1u);
    EXPECT_EQ(infos [0].class_, 0u);
}

TEST_F(completion, error_layout_has_a_ushort_line_number_in_71) {
    TDS_SPEC("2.2.7.10, 2.2.7.13, 2.2.5.1", "TOK-ERR-001, TOK-INFO-001, GEN-008");
    // AA 12 00 | 9C 4E 00 00 | 01 | 10 | 03 00 'abc' | 00 | 00 | EF BE,
    // then DONE. A LONG LineNumber reader would swallow the DONE.
    writer tok;
    tok.u8(k_tok_error).u16le(0x12).u32le(20124).u8(1).u8(16).us_varchar(u"abc").b_varchar(u"")
        .b_varchar(u"").u16le(0xBEEF);
    auto r = query("x", concat({tok.buf, done(k_done_error)}));
    EXPECT_FALSE(r);
    EXPECT_FALSE(r.response_error) << "the token is understood";
    ASSERT_EQ(infos.size(), 1u);
    EXPECT_EQ(infos [0].number, 20124u);
    EXPECT_EQ(infos [0].state, 1u);
    EXPECT_EQ(infos [0].class_, 16u);
    EXPECT_EQ(infos [0].msgtext, u"abc");
    EXPECT_EQ(infos [0].line_number, 0xBEEFu);
}

TEST_F(completion, long_message_text_is_delivered) {
    TDS_SPEC("2.2.7.13, 2.2.5.2", "TOK-INFO-001 (MsgText US_VARCHAR), GEN-010");
    const std::u16string text(1000, u'm');
    query("PRINT", concat({info(0, text), done(k_done_final)}));
    ASSERT_EQ(infos.size(), 1u);
    EXPECT_EQ(infos [0].msgtext, text);
}

TEST_F(completion, info_class_0_is_informational) {
    TDS_SPEC("2.2.7.13, <50>", "TOK-INFO-002, TOK-ERR-006");
    // SQL Server sends severity 10 as 0: an INFO is not a failure
    auto r = query("PRINT 'x'", concat({info(0, u"x", 0), info(0, u"y", 10), done(k_done_final)}));
    EXPECT_TRUE(r);
    EXPECT_EQ(infos.size(), 2u);
}

TEST_F(completion, error_class_below_10_is_informational) {
    TDS_SPEC("2.2.7.10", "TOK-ERR-003");
    // "A class of less than 10 indicates an informational message", and
    // LineNumber 0 means "not applicable". The statement succeeded.
    auto r = query("x", concat({message_token(k_tok_error, 50001, 2, 5, u"note", u"S", u"", 0),
                                done(k_done_final)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(infos.size(), 1u);
    EXPECT_EQ(infos [0].class_, 5u);
    EXPECT_EQ(infos [0].state, 2u);
    EXPECT_EQ(infos [0].line_number, 0u);
}

TEST_F(completion, severity_19_stops_the_batch_but_not_the_session) {
    TDS_SPEC("2.2.7.10", "TOK-ERR-004");
    auto r = query("x", concat({error(50000, u"resource", 19), done(k_done_error)}));
    EXPECT_FALSE(r);
    EXPECT_FALSE(r.network_error);
    EXPECT_TRUE(server.connected);
    rows.clear();
    auto r2 = query("SELECT 1", concat({one_row_result(1), done(k_done_count, 1)}));
    EXPECT_TRUE(r2) << "the session is still usable";
}

TEST_F(completion, severity_20_and_above_is_a_failed_batch) {
    TDS_SPEC("2.2.7.10", "TOK-ERR-004 (classes 20-25 are fatal)");
    // A fatal error ends the server's task; the server "can also"
    // terminate the connection. The spec puts no duty on the client to
    // close it (tdslite does, by its own choice), only the failure must be
    // reported, whatever the DONE that follows.
    auto r = query("KILL", concat({error(596, u"session killed", 20), done(k_done_srverror)}));
    EXPECT_FALSE(r);
    EXPECT_TRUE(r.status.srverror() || r.network_error);
    ASSERT_EQ(infos.size(), 1u);
    EXPECT_EQ(infos [0].class_, 20u);
}

TEST_F(completion, error_in_a_result_set_comes_before_its_done) {
    TDS_SPEC("2.2.7.10", "TOK-ERR-005");
    // COLMETADATA ROW ERROR DONE(error): the row, then the error, in the
    // order they arrive
    struct order_t {
        std::vector<std::string> events;
    } seen;
    drv().set_info_callback(
        +[](void * p, const tdsl::tds_info_token & t) noexcept {
            static_cast<order_t *>(p)->events.push_back("error " + std::to_string(t.number));
        },
        &seen);
    server.then_respond(packetize(
        k_pkt_tabular_result,
        concat({colmetadata(k_one_int), row(k_one_int, {value::of(le32(1))}),
                error(8134, u"Divide by zero error encountered.", 16), done(k_done_error)})));
    auto r = drv().execute_query(
        tdsl::string_view{"SELECT 1/0"},
        +[](void * p, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row &) {
            static_cast<order_t *>(p)->events.push_back("row");
        },
        &seen);
    EXPECT_FALSE(r);
    EXPECT_EQ(seen.events, (std::vector<std::string>{"row", "error 8134"}));
}

TEST_F(completion, message_with_stray_trailing_bytes_is_skipped_by_length) {
    TDS_SPEC("2.2.7.10, 2.2.4.2.1.3", "TOK-ERR-002");
    // An INFO token whose Length covers 4 extra bytes (e.g. a 7.2-style
    // LONG LineNumber): Length is the token's extent, so the next token
    // is still found
    writer body;
    body.u32le(1).u8(1).u8(0).us_varchar(u"a").b_varchar(u"s").b_varchar(u"").u32le(5);
    const bytes tok = concat({bytes{k_tok_info}, le16(static_cast<std::uint16_t>(body.size())), body.buf});
    auto r = query("PRINT 'a'", concat({tok, one_row_result(8), done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows [0].fields [0], le32(8));
}

TEST_F(completion, message_shorter_than_its_fields_is_an_error_and_bounded_by_length) {
    TDS_SPEC("2.2.7.10, 2.2.7.13", "TOK-ERR-002 (Length bounds the token)");
    // An INFO whose Length ends inside MsgText: malformed. The client
    // reports it, does not read past Length, and still finds the row.
    writer body;
    body.u32le(1).u8(1).u8(0).us_varchar(u"abcdef").b_varchar(u"s").b_varchar(u"").u16le(1);
    bytes truncated(body.buf.begin(), body.buf.begin() + 10); // ends inside MsgText
    const bytes tok = concat({bytes{k_tok_info}, le16(static_cast<std::uint16_t>(truncated.size())),
                              truncated});
    auto r = query("PRINT 'abcdef'", concat({tok, one_row_result(8), done(k_done_count, 1)}));
    EXPECT_FALSE(r) << "a malformed token is reported";
    EXPECT_TRUE(r.response_error);
    ASSERT_EQ(rows.size(), 1u) << "the next token is found at Length";
    EXPECT_EQ(rows [0].fields [0], le32(8));
}
