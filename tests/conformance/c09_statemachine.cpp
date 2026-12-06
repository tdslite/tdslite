/**
 * _________________________________________________
 * TDS 7.1 conformance: client state machine
 * (MS-TDS 3.1, 3.2.4-3.2.7)
 *
 * The client's states are internal; these tests check
 * their observable consequences: what the client sends
 * in each state, what it reports to the caller, and
 * when it closes the transport.
 *
 * Timer expiry: the fake server has no clock. The timer
 * tests use timeout_net, whose receive times out (the
 * connection stays up) when nothing is left to read, as
 * a platform backend's receive timeout does. With the
 * shared loopback_net, a read with nothing left to read
 * fails like a lost connection and closes it itself.
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#include "support/conformance.hpp"

#include <algorithm>

using namespace tds71;

namespace {

    struct statemachine : conformance_test {};

    const std::vector<column> k_one_int = {bytelen_col(k_INTNTYPE, 4).named(u"n")};

    bytes one_row(std::uint32_t v) {
        return concat({colmetadata(k_one_int), row(k_one_int, {value::of(le32(v))})});
    }

    /**
     * Response streams that are not structurally valid TDS (2.2.4, 2.2.7)
     */
    struct invalid_stream {
        const char * what;
        bytes tokens;
    };

    std::vector<invalid_stream> invalid_streams() {
        std::vector<invalid_stream> v;
        {
            // COLMETADATA with a type byte that is no TDS data type
            writer w;
            w.u8(k_tok_colmetadata).u16le(1).u16le(0).u16le(0x0001).u8(0x00).b_varchar(u"x");
            v.push_back({"COLMETADATA with data type 0x00", concat({w.buf, done(k_done_final)})});
        }
        v.push_back({"ROW without a preceding COLMETADATA",
                     concat({row(k_one_int, {value::of(le32(1))}), done(k_done_count, 1)})});
        {
            // An INFO token whose Length runs past the end of the message
            writer w;
            w.u8(k_tok_info).u16le(0x0200).u32le(1).u8(1).u8(0);
            v.push_back({"token Length past the end of the message", w.buf});
        }
        // A DONE token cut short by the end of the message
        v.push_back({"DONE truncated at EOM", bytes{k_tok_done, 0x00, 0x00}});
        return v;
    }

    /**
     * After the transport is closed, tdslite still hands a later request to
     * the transport, whose send fails locally (the platform backends return
     * "not connected" without any I/O). loopback_net forwards such a send to
     * the fake server, which flags it as a packet sent over a closed
     * connection. No byte reaches the server either way (the tests check
     * the message count), so drop that report.
     */
    void drop_sends_on_closed_transport(fake_server & s) {
        s.violations.erase(std::remove_if(s.violations.begin(), s.violations.end(),
                                          [](const fake_server::wire_violation & v) {
                                              return v.text.find("over a closed connection") !=
                                                     std::string::npos;
                                          }),
                           s.violations.end());
    }

    /**
     * A network implementation whose receive times out (instead of
     * failing like a closed connection) when the server has nothing to
     * send, as a platform backend's receive timeout does. The shared
     * loopback_net closes the connection itself on a failed read, so with
     * it a timer expiry cannot be told apart from the server going away:
     * whether the client closes the transport (or sends an Attention
     * first) is only observable with this one.
     */
    struct timeout_net : public tdsl::net::network_io_base<timeout_net> {
        static constexpr tdsl::int32_t k_timeout = -2;

        timeout_net(fake_server & server, tdsl::byte_span buffer) : srv(server) {
            this->network_buffer = tdsl::tdsl_buffer_object{buffer};
        }

        template <typename T>
        tdsl::expected<tdsl::traits::true_type, int> do_connect(T, tdsl::uint16_t) {
            do_disconnect();
            this->network_buffer.get_writer()->reset();
            if (not srv.on_connect()) {
                return tdsl::unexpected(-1);
            }
            return tdsl::traits::true_type{};
        }

        tdsl::int32_t do_disconnect() {
            srv.on_disconnect();
            return 0;
        }

        tdsl::int32_t do_send(tdsl::byte_view header, tdsl::byte_view message) noexcept {
            const auto packet = as_packet(header, message);
            if (packet.size_bytes() == 0) {
                return -3;
            }
            return srv.on_packet(packet.data(), packet.size_bytes()) ? 0 : -1;
        }

        auto do_recv(tdsl::uint32_t transfer_exactly, tdsl::byte_span dst)
            -> tdsl::expected<tdsl::uint32_t, tdsl::int32_t> {
            if (dst.size_bytes() < transfer_exactly) {
                return tdsl::unexpected(-3);
            }
            if (not srv.connected) {
                return tdsl::unexpected(-1);
            }
            if (srv.unread_bytes() < transfer_exactly) {
                // Nothing (more) arrived in time. The connection stays up.
                return tdsl::unexpected(k_timeout);
            }
            srv.on_read(dst.data(), transfer_exactly);
            return transfer_exactly;
        }

        auto do_recv(tdsl::uint32_t transfer_exactly)
            -> tdsl::expected<tdsl::uint32_t, tdsl::int32_t> {
            auto writer = this->network_buffer.get_writer();
            if (transfer_exactly > writer->remaining_bytes()) {
                return tdsl::unexpected(-3);
            }
            auto result = do_recv(transfer_exactly, writer->free_span());
            if (result) {
                writer->advance(static_cast<tdsl::int32_t>(transfer_exactly));
            }
            return result;
        }

        fake_server & srv;
    };

    using timeout_driver_t = tdsl::detail::tdsl_driver<timeout_net>;

    timeout_driver_t::connection_parameters timeout_params() {
        timeout_driver_t::connection_parameters p;
        p.server_name         = "conformance.example";
        p.db_name             = "master";
        p.user_name           = "sa";
        p.password            = "secret";
        p.conn_retry_count    = 1;
        p.conn_retry_delay_ms = 0;
        return p;
    }

    // A PRELOGIN response (2.2.6.5): VERSION and ENCRYPTION = ENCRYPT_NOT_SUP
    // (0x02), option offsets and lengths big-endian, then the option data
    const bytes k_prelogin_response_not_sup = {0x00, 0x00, 0x0B, 0x00, 0x06, 0x01, 0x00, 0x11, 0x00,
                                               0x01, 0xFF, 0x08, 0x00, 0x07, 0xEF, 0x00, 0x00, 0x02};

} // namespace

// --------------------------------------------------------------------------------
// 3.1 Request/response: one complete message each way
// --------------------------------------------------------------------------------

TEST_F(statemachine, one_complete_request_then_one_complete_response) {
    TDS_SPEC("3.1, 3.2.5.8", "STM-001, STM-027");
    login();
    // Multi-result responses, read in 7-byte pieces: the client must
    // read each response to its final DONE before sending the next
    // request (the fake server flags a request sent while response bytes
    // are unread, 3.2.5.8).
    server.max_read = 7;
    for (std::uint32_t i = 0; i < 5; i++) {
        rows.clear();
        auto r = query("SELECT 1; SELECT 2",
                       concat({one_row(i), done(k_done_count | k_done_more, 1), info(0, u"between"),
                               one_row(i + 100), done(k_done_count, 1)}));
        ASSERT_TRUE(r) << "request " << i;
        ASSERT_EQ(rows.size(), 2u) << "request " << i;
        EXPECT_EQ(rows [1].fields [0], le32(i + 100));
        EXPECT_EQ(server.unread_bytes(), 0u) << "the whole response is consumed";
    }
    // Back in "Logged In" after each response: the same connection serves
    // every request
    EXPECT_EQ(server.connect_count, 1u);
    EXPECT_TRUE(server.connected);
}

// --------------------------------------------------------------------------------
// 3.2.4 Higher-layer triggered events
// --------------------------------------------------------------------------------

TEST_F(statemachine, connection_open_and_client_requests_are_supported) {
    TDS_SPEC("3.2.4", "STM-006 (Connection Open Request, SQL Command, RPC)");
    login();
    auto q = query("SELECT 1", concat({one_row(1), done(k_done_count, 1)}));
    EXPECT_TRUE(q);
    server.then_respond(packetize(k_pkt_tabular_result, doneproc(k_done_count, 1)));
    auto r = drv().execute_rpc(sv("SELECT 1"));
    EXPECT_TRUE(r.has_value());
    ASSERT_EQ(server.messages.size(), 3u);
    EXPECT_EQ(server.messages [0].type, k_pkt_login7);
    EXPECT_EQ(server.messages [1].type, k_pkt_sql_batch);
    EXPECT_EQ(server.messages [2].type, k_pkt_rpc);
}

TEST_F(statemachine, connection_open_sends_prelogin_first) {
    TDS_SPEC("3.2.4, 3.2.5.2",
             "STM-007 (PRELOGIN first), STM-014 (valid PRELOGIN response, no encryption), "
             "STM-015 (then LOGIN7)");
    TDS_DEVIATION("DEV-PRELOGIN");
    // The PRELOGIN response (ENCRYPT_NOT_SUP), then the login response
    server.then_respond(packetize(k_pkt_tabular_result, k_prelogin_response_not_sup));
    server.then_respond(packetize(k_pkt_tabular_result, standard_login_response()));
    EXPECT_EQ(drv().connect(default_params()), driver_t::e_driver_error_code::success);
    ASSERT_GE(server.messages.size(), 2u);
    EXPECT_EQ(server.messages [0].type, k_pkt_prelogin) << "Connection Open sends PRELOGIN";
    EXPECT_EQ(server.messages [1].type, k_pkt_login7) << "then, without encryption, LOGIN7";
}

TEST_F(statemachine, invalid_prelogin_response_closes_and_reports) {
    TDS_SPEC("3.2.5.2, 3.2.5", "STM-017");
    TDS_DEVIATION("DEV-PRELOGIN");
    // PRELOGIN answered with an ERROR token stream instead of an option
    // table: not a structurally valid PRELOGIN response. The client MUST
    // close the transport and report an error; no LOGIN7 follows.
    server.then_respond(packetize(k_pkt_tabular_result,
                                  concat({error(17809, u"no PRELOGIN expected", 20),
                                          done(k_done_error)})));
    const auto ec = drv().connect(default_params());
    ASSERT_EQ(server.messages.size(), 1u) << "PRELOGIN only";
    EXPECT_EQ(server.messages [0].type, k_pkt_prelogin);
    EXPECT_NE(ec, driver_t::e_driver_error_code::success);
    EXPECT_FALSE(server.connected) << "the client closes the transport";
}

TEST_F(statemachine, login7_is_sent_in_plaintext_without_encryption) {
    TDS_SPEC("3.2.5.2", "STM-015 (no encryption negotiated: plaintext LOGIN7)");
    const auto & msg = login();
    ASSERT_EQ(msg.type, k_pkt_login7);
    // Readable as is: the password is only obfuscated (2.2.6.4), not encrypted
    const auto l = decode_login7(msg.payload);
    EXPECT_EQ(bytes(l.tds_version, l.tds_version + 4), (bytes{0x01, 0x00, 0x00, 0x71}));
    EXPECT_EQ(l.user, u"sa");
    EXPECT_EQ(l.pass, u"secret");
}

TEST_F(statemachine, connection_open_on_a_connected_driver_starts_a_new_connection) {
    TDS_SPEC("3.2.4, 3.2.5.11", "STM-007 (Connection Open only in Initial State)");
    // tdslite's connect() on a logged-in driver ends the current TDS
    // connection and opens a new one, which starts in "Initial State".
    // No state of the old connection may carry over: here, the packet
    // size it negotiated (8192) must not be used for the new LOGIN7.
    auto p        = default_params();
    p.packet_size = 4096;
    login(p, standard_login_response(u"8192"));
    server.max_client_packet = 8192;
    auto again               = default_params();
    again.packet_size        = 512;
    server.max_client_packet = 512;
    // Large enough to need more than one 512-byte packet
    const std::string user = "u" + std::string(119, 'u'), pw(120, 'x'), app(120, 'a');
    again.user_name = sv(user);
    again.password  = sv(pw);
    again.app_name  = sv(app);
    login(again, standard_login_response(u"512"));
    EXPECT_EQ(server.connect_count, 2u);
    const auto & l2 = server.messages.back();
    EXPECT_EQ(l2.type, k_pkt_login7) << "a complete new login";
    EXPECT_GT(l2.packets.size(), 1u) << "sent in packets of the new connection's size";
    for (const auto & pk : l2.packets) {
        EXPECT_LE(pk.length, 512u);
    }
    EXPECT_EQ(decode_login7(l2.payload).user, std::u16string(user.begin(), user.end()));
}

TEST_F(statemachine, client_request_outside_logged_in_sends_nothing) {
    TDS_SPEC("3.2.4, 3.2.5.11", "STM-008 (Client Request only in Logged In), STM-032");
    make_driver();
    EXPECT_FALSE(drv().execute_query(sv("SELECT 1")));
    EXPECT_FALSE(drv().execute_rpc(sv("SELECT 1")).has_value());
    EXPECT_TRUE(server.messages.empty()) << "nothing is sent before login";

    // After a failed login ("Final State")
    server.then_respond(packetize(k_pkt_tabular_result, failed_login_response()));
    EXPECT_EQ(drv().connect(default_params()), driver_t::e_driver_error_code::login_failed);
    const auto sent = server.messages.size();
    EXPECT_FALSE(drv().execute_query(sv("SELECT 1")));
    EXPECT_FALSE(drv().execute_rpc(sv("SELECT 1")).has_value());
    EXPECT_EQ(server.messages.size(), sent) << "nothing is sent after a failed login";
}

TEST_F(statemachine, client_request_sends_exactly_the_requested_message) {
    TDS_SPEC("3.2.4", "STM-008 (the message matches the Client Request)");
    login();
    const char16_t * text = u"SELECT N'été' -- 1";
    server.then_respond(packetize(k_pkt_tabular_result, done(k_done_final)));
    drv().execute_query(tdsl::wstring_view{u"SELECT N'été' -- 1"});
    ASSERT_EQ(server.messages.size(), 2u) << "one request, one message";
    EXPECT_EQ(last_request().type, k_pkt_sql_batch);
    EXPECT_EQ(decode_sqlbatch_71(last_request().payload), std::u16string(text));

    server.then_respond(packetize(k_pkt_tabular_result, doneproc(k_done_final)));
    drv().execute_rpc(sv("SELECT 42"));
    ASSERT_EQ(server.messages.size(), 3u);
    EXPECT_EQ(last_request().type, k_pkt_rpc);
    const auto rpc = decode_rpc_71(last_request().payload);
    ASSERT_EQ(rpc.batches.size(), 1u);
    ASSERT_FALSE(rpc.batches [0].params.empty());
    EXPECT_EQ(rpc.batches [0].params [0].value, utf16(u"SELECT 42"));
}

TEST_F(statemachine, post_login_client_messages_are_request_types) {
    TDS_SPEC("3.3.5.8", "STM-042 (only types 1, 3, 7, 14 after login)");
    login();
    query("SELECT 1", concat({one_row(1), done(k_done_count, 1)}));
    server.then_respond(packetize(k_pkt_tabular_result, doneproc(k_done_final)));
    drv().execute_rpc(sv("SELECT 1"));
    query("PRINT 'x'", concat({info(0, u"x"), done(k_done_final)}));
    const auto login_ix = std::find_if(server.messages.begin(), server.messages.end(),
                                       [](const client_message & m) { return m.type == k_pkt_login7; });
    ASSERT_NE(login_ix, server.messages.end());
    for (auto it = login_ix + 1; it != server.messages.end(); ++it) {
        const auto t = it->type;
        EXPECT_TRUE(t == k_pkt_sql_batch || t == k_pkt_rpc || t == k_pkt_bulk_load ||
                    t == k_pkt_transaction_mgr)
            << "message type " << int(t) << " after login";
    }
}

// --------------------------------------------------------------------------------
// 3.2.5 Structurally invalid messages
// --------------------------------------------------------------------------------

TEST_F(statemachine, structurally_invalid_response_is_reported_as_an_error) {
    TDS_SPEC("3.2.5, 3.2.5.8", "STM-011 (indicate an error), STM-027");
    for (const auto & s : invalid_streams()) {
        login();
        auto r = query("SELECT x", s.tokens);
        EXPECT_FALSE(r) << s.what;
        EXPECT_TRUE(r.response_error || r.network_error) << s.what;
    }
}

TEST_F(statemachine, structurally_invalid_response_closes_the_connection) {
    TDS_SPEC("3.2.5, 3.2.5.8", "STM-011 (close the transport, Final State), STM-027");
    TDS_DEVIATION("DEV-INVALID-CLOSE");
    for (const auto & s : invalid_streams()) {
        login();
        query("SELECT x", s.tokens);
        EXPECT_FALSE(server.connected) << s.what;
    }
}

TEST_F(statemachine, only_table_response_packets_carry_a_response) {
    TDS_SPEC("3.2.5, 2.2.3.1.1", "STM-012");
    // The login response in a PRELOGIN (0x12) packet: not a table response
    server.then_respond(packetize(k_pkt_prelogin, standard_login_response()));
    EXPECT_NE(drv().connect(default_params()), driver_t::e_driver_error_code::success);

    // A query response in an SQLBatch (0x01) packet
    login();
    server.then_respond(packetize(k_pkt_sql_batch, concat({one_row(1), done(k_done_count, 1)})));
    auto r = drv().execute_query(sv("SELECT 1"), &row_cb, this);
    EXPECT_FALSE(r);
    EXPECT_TRUE(rows.empty());
}

// --------------------------------------------------------------------------------
// 3.2.5.4 Login response
// --------------------------------------------------------------------------------

TEST_F(statemachine, successful_login_enters_logged_in) {
    TDS_SPEC("3.2.5.4", "STM-021");
    server.then_respond(packetize(k_pkt_tabular_result, standard_login_response()));
    EXPECT_EQ(drv().connect(default_params()), driver_t::e_driver_error_code::success);
    // Logged In: a Client Request goes out on the same connection
    auto r = query("SELECT 1", concat({one_row(1), done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    EXPECT_EQ(server.connect_count, 1u);
}

TEST_F(statemachine, failed_login_is_reported_with_the_server_error) {
    TDS_SPEC("3.2.5.4, 3.3.5.5", "STM-023 (indicate an error), STM-039 (ERROR, or silent close)");
    // (a) ERROR + DONE(error), no LOGINACK
    server.then_respond(packetize(k_pkt_tabular_result, failed_login_response()));
    EXPECT_EQ(drv().connect(default_params()), driver_t::e_driver_error_code::login_failed);
    ASSERT_FALSE(infos.empty());
    EXPECT_EQ(infos.back().number, 18456u) << "the server's message reaches the caller";

    // (b) The server closes without a response (invalid LOGIN7, 3.3.5.5)
    server.then_close();
    EXPECT_EQ(drv().connect(default_params()), driver_t::e_driver_error_code::login_failed);

    // (c) A login response cut short (not structurally valid)
    const bytes resp = packetize(k_pkt_tabular_result, standard_login_response());
    server.then_respond_cut(resp, resp.size() - 6);
    EXPECT_EQ(drv().connect(default_params()), driver_t::e_driver_error_code::login_failed);
    EXPECT_FALSE(server.connected) << "a read error closes the transport";
}

TEST_F(statemachine, failed_login_closes_the_connection) {
    TDS_SPEC("3.2.5.4", "STM-023 (close the transport, Final State)");
    TDS_DEVIATION("DEV-LOGIN-FAIL-CLOSE");
    server.then_respond(packetize(k_pkt_tabular_result, failed_login_response()));
    EXPECT_EQ(drv().connect(default_params()), driver_t::e_driver_error_code::login_failed);
    EXPECT_FALSE(server.connected);
}

// --------------------------------------------------------------------------------
// 3.2.5.7 Logged In, 3.2.7 transport errors, 3.1.7 session = connection
// --------------------------------------------------------------------------------

TEST_F(statemachine, connection_lost_mid_response_ends_the_session) {
    TDS_SPEC("3.1.7, 3.2.7, 3.2.5.11", "STM-002, STM-033, STM-032");
    login();
    const bytes resp = packetize(
        k_pkt_tabular_result,
        concat({one_row(1), row(k_one_int, {value::of(le32(2))}), done(k_done_count, 2)}));
    server.then_respond_cut(resp, resp.size() - 12);
    auto r = drv().execute_query(sv("SELECT n"), &row_cb, this);
    EXPECT_FALSE(r);
    EXPECT_TRUE(r.network_error) << "the error is indicated to the caller";
    EXPECT_FALSE(server.connected) << "the transport is closed";

    // Final State: the session is gone. A request is not sent, and the
    // driver does not silently reconnect with the old session's state.
    const auto sent = server.messages.size();
    auto again      = drv().execute_query(sv("SELECT 1"));
    EXPECT_FALSE(again);
    EXPECT_EQ(server.messages.size(), sent);
    EXPECT_EQ(server.connect_count, 1u);
    drop_sends_on_closed_transport(server);
}

TEST_F(statemachine, server_killing_the_connection_mid_request_is_a_transport_error) {
    TDS_SPEC("3.3.4, 3.3.7, 3.2.7", "STM-045, STM-033");
    login();
    server.then_close(); // KILL: no response at all
    auto r = drv().execute_query(sv("WAITFOR DELAY '00:10'"));
    EXPECT_FALSE(r);
    EXPECT_TRUE(r.network_error);
    EXPECT_FALSE(server.connected);
}

TEST_F(statemachine, connection_lost_while_idle_is_detected_on_the_next_request) {
    TDS_SPEC("3.2.5.7, 3.2.7", "STM-026 (connection error in Logged In), STM-033");
    login();
    server.on_disconnect(); // the server goes away between requests
    auto r = drv().execute_query(sv("SELECT 1"));
    EXPECT_FALSE(r);
    EXPECT_TRUE(r.network_error);
    // The client cannot know before it tries: its send fails, as on a
    // closed socket. From then on it is in Final State.
    const auto sent = server.messages.size();
    EXPECT_FALSE(drv().execute_query(sv("SELECT 1")));
    EXPECT_EQ(server.messages.size(), sent);
    drop_sends_on_closed_transport(server);
}

// --------------------------------------------------------------------------------
// 3.2.6 Timer events
// --------------------------------------------------------------------------------

TEST_F(statemachine, connection_timer_expiry_closes_and_reports) {
    TDS_SPEC("3.2.6, 3.2.2", "STM-029, STM-048");
    // No login response: the receive times out, the transport is still up.
    // The client MUST close it and report the error.
    std::vector<std::uint8_t> buf(16384);
    timeout_driver_t d(server, tdsl::byte_span{buf.data(), buf.size()});
    EXPECT_EQ(d.connect(timeout_params()), timeout_driver_t::e_driver_error_code::login_failed);
    ASSERT_EQ(server.messages.size(), 1u);
    EXPECT_EQ(server.messages [0].type, k_pkt_login7);
    EXPECT_FALSE(server.connected) << "the client closes the transport";
    EXPECT_FALSE(d.execute_query(sv("SELECT 1"))) << "Final State";
    EXPECT_EQ(server.messages.size(), 1u);
}

TEST_F(statemachine, request_timer_expiry_sends_attention_and_completes_on_its_ack) {
    TDS_SPEC("3.2.6, 3.2.5.9, 2.2.4.3, 2.2.7.6",
             "STM-030 (Attention on request timeout), STM-028 (Sent Attention), STM-048, "
             "TOK-014 (discard until the acknowledging DONE), TOK-DONE-009 (DONE_ATTN)");
    TDS_DEVIATION("DEV-ATTENTION");
    std::vector<std::uint8_t> buf(16384);
    timeout_driver_t d(server, tdsl::byte_span{buf.data(), buf.size()});
    server.then_respond(packetize(k_pkt_tabular_result, standard_login_response()));
    ASSERT_EQ(d.connect(timeout_params()), timeout_driver_t::e_driver_error_code::success);
    // No response to the batch in time (the receive times out, the
    // connection stays up); the Attention's response: a late result (to
    // be discarded) and then the acknowledgment, in one message
    server.then_respond(bytes{});
    server.then_respond(packetize(
        k_pkt_tabular_result,
        concat({one_row(1), done(k_done_count | k_done_more, 1), done(k_done_attn)})));
    auto r = d.execute_query(sv("WAITFOR DELAY '01:00'"), &row_cb, this);
    EXPECT_FALSE(r) << "the query did not complete";
    ASSERT_EQ(server.messages.size(), 3u) << "login, batch, Attention";
    EXPECT_EQ(server.messages [2].type, k_pkt_attention);
    EXPECT_TRUE(server.messages [2].payload.empty()) << "Attention is a header-only message";
    EXPECT_TRUE(rows.empty()) << "data before the acknowledgment is discarded";
    EXPECT_EQ(server.unread_bytes(), 0u) << "read up to the DONE with DONE_ATTN";
    // Back in Logged In on the same connection
    server.then_respond(packetize(k_pkt_tabular_result, concat({one_row(2), done(k_done_count, 1)})));
    auto next = d.execute_query(sv("SELECT 2"), &row_cb, this);
    EXPECT_TRUE(next);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows [0].fields [0], le32(2));
    EXPECT_EQ(server.connect_count, 1u);
}
