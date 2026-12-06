/**
 * _________________________________________________
 * TDS 7.1 conformance: login response
 * (MS-TDS 2.2.2.2, 2.2.7.14 LOGINACK, 3.2.5.4)
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#include "support/conformance.hpp"

using namespace tds71;

namespace {
    struct login_response : conformance_test {
        driver_t::e_driver_error_code connect_with(bytes response_tokens,
                                                   const conn_params & p = default_params()) {
            server.then_respond(packetize(k_pkt_tabular_result, response_tokens));
            return drv().connect(p);
        }
    };
    using ec = driver_t::e_driver_error_code;
} // namespace

TEST_F(login_response, loginack_means_logged_in) {
    TDS_SPEC("2.2.2.2, 3.2.5.4", "SEQ-001, SEQ-005");
    EXPECT_EQ(connect_with(standard_login_response()), ec::success);
    // Logged In: requests are now sent
    auto r = query("SELECT 1", done(k_done_final));
    EXPECT_TRUE(r);
    EXPECT_EQ(server.messages.size(), 2u);
}

TEST_F(login_response, minimal_response_loginack_and_done) {
    TDS_SPEC("2.2.2.2, 2.2.7.14", "SEQ-001, SEQ-003, TOK-LACK-001");
    EXPECT_EQ(connect_with(concat({loginack(), done(k_done_final, 0, 0)})), ec::success);
}

TEST_F(login_response, rev1_loginack_version_is_accepted) {
    TDS_SPEC("2.2.7.14, <63>", "TOK-LACK-004, LGN-008");
    // 7.1 Revision 1 in network transfer format: 71 00 00 01
    EXPECT_EQ(connect_with(concat({loginack(k_loginack_version_71_rev1), done(k_done_final, 0, 0)})),
              ec::success);
}

TEST_F(login_response, plain_71_loginack_version_is_accepted) {
    TDS_SPEC("2.2.7.14, <63>", "TOK-LACK-004");
    // A SQL Server 2000 without SP1 answers TDS 7.1 (07 01 00 00)
    EXPECT_EQ(connect_with(concat({loginack(k_loginack_version_71), done(k_done_final, 0, 0)})),
              ec::success);
}

TEST_F(login_response, loginack_with_empty_program_name) {
    TDS_SPEC("2.2.7.14", "TOK-LACK-005");
    EXPECT_EQ(connect_with(concat({loginack(k_loginack_version_71_rev1, 1, u""),
                                   done(k_done_final, 0, 0)})),
              ec::success);
}

TEST_F(login_response, no_loginack_means_login_failed) {
    TDS_SPEC("2.2.2.2", "SEQ-004");
    // Everything but the LOGINACK
    EXPECT_EQ(connect_with(concat({envchange(k_env_database, u"master", u"master"),
                                   done(k_done_final, 0, 0)})),
              ec::login_failed);
}

TEST_F(login_response, error_and_done_error_means_login_failed) {
    TDS_SPEC("3.3.5.5, 2.2.7.10", "SEQ-007, SEQ-023");
    EXPECT_EQ(connect_with(failed_login_response()), ec::login_failed);
    ASSERT_EQ(infos.size(), 1u);
    EXPECT_EQ(infos [0].number, 18456u);
    EXPECT_EQ(infos [0].class_, 14u);
}

TEST_F(login_response, requests_are_refused_after_a_failed_login) {
    TDS_SPEC("3.2.5.4, 3.2.5.11", "SEQ-006 (Final State)");
    connect_with(failed_login_response());
    const auto before = server.messages.size();
    auto r            = drv().execute_query(tdsl::string_view{"SELECT 1"});
    EXPECT_FALSE(r);
    EXPECT_EQ(server.messages.size(), before) << "nothing is sent outside the Logged In state";
}

TEST_F(login_response, failed_login_closes_the_connection) {
    TDS_SPEC("3.2.5.4", "SEQ-006");
    TDS_DEVIATION("DEV-LOGIN-FAIL-CLOSE");
    connect_with(failed_login_response());
    EXPECT_FALSE(server.connected)
        << "on login failure the client MUST close the underlying transport connection";
}

TEST_F(login_response, connection_lost_during_login_fails_the_login) {
    TDS_SPEC("3.2.5.4, 3.1.7", "STM-002");
    server.then_respond_cut(packetize(k_pkt_tabular_result, standard_login_response()), 40);
    EXPECT_EQ(drv().connect(default_params()), ec::login_failed);
}

TEST_F(login_response, done_in_login_response_has_a_4_byte_row_count) {
    TDS_SPEC("2.2.7.6, <44>", "SEQ-007, APXA-002");
    // An extra token after an 8-byte-body DONE would be misparsed if the
    // client expected a 12-byte DONE: put an INFO behind a DONE_MORE DONE
    // and check it arrives intact. (The login outcome alone proves
    // nothing: tdslite reports success once the LOGINACK is seen.)
    EXPECT_EQ(connect_with(concat({loginack(), done(k_done_more, 0, 0),
                                   info(5701, u"Changed database context to 'master'."),
                                   done(k_done_final, 0, 0)})),
              ec::success);
    ASSERT_EQ(infos.size(), 1u) << "the token after the first DONE was not found";
    EXPECT_EQ(infos [0].number, 5701u);
    EXPECT_EQ(infos [0].msgtext, u"Changed database context to 'master'.");
}

TEST_F(login_response, login_response_with_many_messages_across_small_packets) {
    TDS_SPEC("2.2.3.2, 2.2.2.2", "HDR-016 (login response), SEQ-001");
    bytes tokens;
    for (int i = 0; i < 20; i++) {
        tokens = concat({tokens, info(5701, u"Changed database context to 'master'.")});
    }
    tokens = concat({tokens, loginack(), done(k_done_final, 0, 0)});
    server.then_respond(packetize(k_pkt_tabular_result, tokens, 512));
    EXPECT_EQ(drv().connect(default_params()), ec::success);
    EXPECT_EQ(infos.size(), 20u);
}

TEST_F(login_response, invalid_packet_size_envchange_is_ignored) {
    TDS_SPEC("2.2.7.9", "TOK-ENV-004");
    // "That value MUST be greater than or equal to 512 and smaller than or
    // equal to 32767." A server sending 100 is broken; the client keeps
    // its packet size (4096) rather than using an invalid one.
    EXPECT_EQ(connect_with(standard_login_response(u"100")), ec::success);
    query(std::string(3000, ' ').insert(0, "SELECT 1").c_str(), done(k_done_final));
    for (const auto & p : last_request().packets) {
        EXPECT_GE(p.length, p.status & k_status_eom ? 8u : 512u);
    }
    EXPECT_EQ(last_request().packets.size(), 2u) << "6016 bytes in 4096-byte packets";
}

TEST_F(login_response, reconnect_starts_a_new_login) {
    TDS_SPEC("3.2.4", "STM-006, STM-007");
    EXPECT_EQ(connect_with(standard_login_response()), ec::success);
    EXPECT_EQ(connect_with(standard_login_response()), ec::success);
    EXPECT_EQ(server.connect_count, 2u);
    ASSERT_EQ(server.messages.size(), 2u);
    EXPECT_EQ(server.messages [1].type, k_pkt_login7) << "a new connection starts with a login";
}

// --------------------------------------------------------------------------------
// 2.2.7.14 LOGINACK
// --------------------------------------------------------------------------------

namespace {
    /**
     * A LOGINACK with a raw body and an explicit Length
     */
    bytes raw_loginack(const bytes & body, std::uint16_t length) {
        writer w;
        w.u8(k_tok_loginack).u16le(length).raw(body);
        return w.buf;
    }

    bytes loginack_body() {
        writer b;
        b.u8(1).raw({0x71, 0x00, 0x00, 0x01}).b_varchar(u"Microsoft SQL Server").raw({8, 0, 0x07, 0xF7});
        return b.buf;
    }
} // namespace

TEST_F(login_response, both_interface_values_are_accepted) {
    TDS_SPEC("2.2.7.14", "TOK-LACK-003");
    // 0: SQL_DFLT (whatever the client sent is acceptable), 1: SQL_TSQL
    for (std::uint8_t iface : {0, 1}) {
        EXPECT_EQ(connect_with(concat({loginack(k_loginack_version_71_rev1, iface),
                                       done(k_done_final, 0, 0)})),
                  ec::success)
            << "Interface " << +iface;
    }
}

TEST_F(login_response, loginack_fields_are_parsed_and_the_stream_stays_in_sync) {
    TDS_SPEC("2.2.7.14", "TOK-LACK-001, TOK-LACK-005");
    // A long ProgName (with the trailing NULs SQL Server 2000 sends) and a
    // version using every byte (8.0 build 2039 = 0x07F7). tdslite does
    // not expose the values, so check the tokens after LOGINACK are still
    // found: an INFO, then the final DONE.
    EXPECT_EQ(connect_with(concat({loginack(k_loginack_version_71_rev1, 1,
                                            std::u16string(u"Microsoft SQL Server") +
                                                std::u16string(2, u'\0') + std::u16string(200, u'x'),
                                            255, 255, 0xFFFF),
                                   info(5703, u"Changed language setting to us_english."),
                                   done(k_done_final, 0, 0)})),
              ec::success);
    ASSERT_EQ(infos.size(), 1u) << "the INFO after LOGINACK was not delivered";
    EXPECT_EQ(infos [0].number, 5703u);
}

TEST_F(login_response, loginack_length_is_authoritative) {
    TDS_SPEC("2.2.7.14, 2.2.4.2.1.3", "TOK-LACK-002");
    // Length covers 3 bytes more than the fields this version defines:
    // the client skips them by Length and finds the next token
    bytes longer = loginack_body();
    longer.insert(longer.end(), {0xEE, 0xEE, 0xEE});
    EXPECT_EQ(connect_with(concat({raw_loginack(longer, static_cast<std::uint16_t>(longer.size())),
                                   info(5701, u"db"), done(k_done_final, 0, 0)})),
              ec::success);
    EXPECT_EQ(infos.size(), 1u);
}

TEST_F(login_response, loginack_shorter_than_its_fields_is_not_an_acknowledgement) {
    TDS_SPEC("2.2.7.14, 2.2.2.2", "TOK-LACK-002, SEQ-004");
    // Length ends inside ProgName: a structurally invalid LOGINACK does
    // not log the client in
    const bytes body = loginack_body();
    EXPECT_EQ(connect_with(concat({raw_loginack(bytes(body.begin(), body.begin() + 12), 12),
                                   done(k_done_final, 0, 0)})),
              ec::login_failed);
}

TEST_F(login_response, loginack_split_at_every_byte) {
    TDS_SPEC("2.2.7.14, 2.2.3.2", "TOK-LACK-001, HDR-016");
    const bytes stream = concat({loginack(), done(k_done_final, 0, 0)});
    for (std::size_t cut = 1; cut < stream.size(); cut++) {
        writer w;
        w.raw(raw_packet(k_pkt_tabular_result, k_status_normal,
                         bytes(stream.begin(), stream.begin() + static_cast<std::ptrdiff_t>(cut))));
        w.raw(raw_packet(k_pkt_tabular_result, k_status_eom,
                         bytes(stream.begin() + static_cast<std::ptrdiff_t>(cut), stream.end())));
        server.then_respond(w.buf);
        EXPECT_EQ(drv().connect(default_params()), ec::success) << "cut at " << cut;
    }
}

// --------------------------------------------------------------------------------
// fDatabase (OptionFlags1 bit 6) and the login outcome
// --------------------------------------------------------------------------------

TEST_F(login_response, initial_database_failure_with_init_db_fatal_fails_the_login) {
    TDS_SPEC("2.2.6.4, 2.2.2.2", "LGN-018, SEQ-004");
    // tdslite asks for INIT_DB_FATAL: a database that cannot be opened
    // fails the login (ERROR 4060, ERROR 18456, DONE_ERROR, no LOGINACK)
    auto p    = default_params();
    p.db_name = "nope";
    const auto l7 = [&] {
        server.then_respond(packetize(
            k_pkt_tabular_result,
            concat({error(4060, u"Cannot open database \"nope\" requested by the login.", 11),
                    error(18456, u"Login failed for user 'sa'.", 14), done(k_done_error, 0, 0)})));
        return drv().connect(p);
    }();
    EXPECT_EQ(l7, ec::login_failed);
    ASSERT_FALSE(server.messages.empty());
    EXPECT_NE(decode_login7(server.messages.back().payload).option_flags1 & 0x40, 0)
        << "fDatabase: INIT_DB_FATAL";
    EXPECT_EQ(infos.size(), 2u) << "both errors reach the application";
}

TEST_F(login_response, initial_database_warning_with_init_db_warn_still_logs_in) {
    TDS_SPEC("2.2.6.4, 2.2.2.2", "LGN-018, SEQ-001");
    // INIT_DB_WARN: the server reports the database error and logs the
    // client in all the same. An ERROR token before LOGINACK does not
    // fail an acknowledged login.
    auto p           = default_params();
    p.db_name        = "nope";
    p.option_flags_1 = static_cast<tdsl::uint8_t>(p.option_flags_1 & ~0x40);
    server.then_respond(packetize(
        k_pkt_tabular_result,
        concat({error(4060, u"Cannot open database \"nope\" requested by the login.", 11),
                envchange(k_env_database, u"master", u"master"), loginack(),
                done(k_done_final, 0, 0)})));
    EXPECT_EQ(drv().connect(p), ec::success);
    EXPECT_EQ(decode_login7(server.messages.back().payload).option_flags1 & 0x40, 0);
    EXPECT_EQ(infos.size(), 1u);
}
