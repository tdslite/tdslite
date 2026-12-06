/**
 * _________________________________________________
 * TDS 7.1 conformance: message sequencing
 * (MS-TDS 2.2.1 client messages, 2.2.2 server messages,
 *  2.2.1.7 / 2.2.4.3 attention, 2.2.7.1 ALTMETADATA,
 *  2.2.7.2 ALTROW, 2.2.7.19 RETURNVALUE, 3.2.5 client
 *  states, 4.9 / 4.10 / 4.19 examples)
 *
 * The order of the messages and token streams the client
 * and the server exchange, and what the client does with
 * a response as a whole: login responses, batch and
 * procedure completion, return status and values,
 * COMPUTE results, attention, invalid responses.
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#include "support/conformance.hpp"

using namespace tds71;
using binding = tdsl::detail::sql_parameter_binding;
using tdsl::detail::e_rpc_error_code;

namespace {

    struct sequencing : conformance_test {
        // Log in, then forget what the login response delivered (its INFOs)
        void logged_in() {
            login();
            infos.clear();
            rows.clear();
        }

        driver_t::e_driver_error_code connect_with(const bytes & login_response_tokens) {
            server.then_respond(packetize(k_pkt_tabular_result, login_response_tokens));
            return drv().connect(default_params());
        }
    };

    const std::vector<column> k_one_int = {bytelen_col(k_INTNTYPE, 4).named(u"n")};

    bytes one_row_result(std::uint32_t v) {
        return concat({colmetadata(k_one_int), row(k_one_int, {value::of(le32(v))})});
    }

    // --------------------------------------------------------------------------------
    // RETURNVALUE in the TDS 7.1 layout (2.2.7.19): no length field.
    // ParamOrdinal USHORT, ParamName B_VARCHAR, Status BYTE, UserType
    // USHORT (ULONG from 7.2), Flags USHORT, TYPE_INFO, Value. No
    // CryptoMetadata (7.4).
    // --------------------------------------------------------------------------------

    bytes returnvalue(std::uint16_t ordinal, const std::u16string & name, std::uint8_t status,
                      const column & c, const value & v) {
        writer w;
        w.u8(k_tok_returnvalue).u16le(ordinal).b_varchar(name).u8(status);
        w.u16le(c.user_type).u16le(c.flags);
        write_type_info(w, c);
        write_value(w, c, v);
        return w.buf;
    }

    constexpr std::uint8_t k_rv_output_param = 0x01;
    constexpr std::uint8_t k_rv_udf_result   = 0x02;

    // --------------------------------------------------------------------------------
    // ALTMETADATA / ALTROW in the TDS 7.1 layout (2.2.7.1, 2.2.7.2):
    // ALTMETADATA = 0x88 Count:USHORT Id:USHORT ByCols:UCHAR
    //               *(ByCols ColNum:USHORT) 1*ComputeData
    // ComputeData = Op:BYTE Operand:USHORT UserType:USHORT Flags:USHORT
    //               TYPE_INFO [TableName] ColName:B_VARCHAR
    // ALTROW      = 0xD3 Id:USHORT 1*(TYPE_VARBYTE), Count values
    // --------------------------------------------------------------------------------

    struct compute_col {
        std::uint8_t op;
        std::uint16_t operand;
        column col;
    };

    constexpr std::uint8_t k_aop_cnt = 0x4B;
    constexpr std::uint8_t k_aop_sum = 0x4D;
    constexpr std::uint8_t k_aop_avg = 0x4F;
    constexpr std::uint8_t k_aop_max = 0x52;

    bytes altmetadata(std::uint16_t id, const std::vector<std::uint16_t> & by_cols,
                      const std::vector<compute_col> & cols) {
        writer w;
        w.u8(k_tok_altmetadata).u16le(static_cast<std::uint16_t>(cols.size())).u16le(id);
        w.u8(static_cast<std::uint8_t>(by_cols.size()));
        for (auto c : by_cols) {
            w.u16le(c);
        }
        for (const auto & c : cols) {
            w.u8(c.op).u16le(c.operand).u16le(c.col.user_type).u16le(c.col.flags);
            write_type_info(w, c.col);
            w.b_varchar(c.col.name);
        }
        return w.buf;
    }

    bytes altrow(std::uint16_t id, const std::vector<compute_col> & cols,
                 const std::vector<value> & values) {
        writer w;
        w.u8(k_tok_altrow).u16le(id);
        for (std::size_t i = 0; i < cols.size(); i++) {
            write_value(w, cols [i].col, values [i]);
        }
        return w.buf;
    }

    // --------------------------------------------------------------------------------
    // A network implementation whose receive times out (instead of
    // failing like a closed connection) when the server has nothing to
    // send. That is what a real backend does when a query runs longer
    // than the receive timeout, and the situation in which a client with
    // a request timer MUST send an Attention (3.2.2, 3.2.6). The shared
    // loopback_net closes the connection itself on a failed read, which
    // would leave no room for an Attention.
    // --------------------------------------------------------------------------------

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

} // namespace

// ================================================================================
// 2.2.1 Client messages
// ================================================================================

TEST_F(sequencing, sql_text_is_unicode_and_lengths_count_characters) {
    TDS_SPEC("2.2", "MSG-001");
    logged_in();
    // Server-side B_VARCHAR / US_VARCHAR lengths count characters: a
    // 6-character, non-ASCII server name occupies 12 bytes.
    query("SELECT 1",
          concat({message_token(k_tok_info, 0, 1, 0, u"été à l'île",
                                u"Sérvér", u"pröc", 1),
                  done(k_done_final)}));
    EXPECT_EQ(last_request().payload, utf16(u"SELECT 1")) << "SQL text is UTF-16LE (UCS-2)";
    ASSERT_EQ(infos.size(), 1u);
    EXPECT_EQ(infos [0].msgtext, u"été à l'île");
    EXPECT_EQ(infos [0].server_name, u"Sérvér");
    EXPECT_EQ(infos [0].proc_name, u"pröc");
}

TEST_F(sequencing, sql_batch_spans_packets) {
    TDS_SPEC("2.2.1.4, 2.2.3", "MSG-002");
    logged_in();
    const std::string sql = "SELECT '" + std::string(5000, 'b') + "'";
    query(sql.c_str(), done(k_done_final));
    const auto & m = last_request();
    EXPECT_EQ(m.type, k_pkt_sql_batch);
    ASSERT_GE(m.packets.size(), 2u) << "a batch larger than a packet spans packets";
    for (std::size_t i = 0; i < m.packets.size(); i++) {
        const bool last = (i + 1 == m.packets.size());
        EXPECT_EQ(m.packets [i].type, k_pkt_sql_batch);
        EXPECT_EQ((m.packets [i].status & k_status_eom) != 0, last) << "EOM on the last packet only";
        EXPECT_EQ(m.packets [i].status & k_status_ignore, 0) << "IGNORE would cancel the batch";
    }
    EXPECT_EQ(m.payload, utf16(std::u16string(sql.begin(), sql.end())))
        << "the packets' data concatenate to the batch text, with no ALL_HEADERS in 7.1";
}

TEST_F(sequencing, rpc_is_a_separate_message) {
    TDS_SPEC("2.2.1.6", "MSG-004");
    logged_in();
    server.then_respond(packetize(k_pkt_tabular_result, doneproc(k_done_final)));
    ASSERT_TRUE(drv().execute_rpc(tdsl::string_view{"SELECT 1"}).has_value());
    query("SELECT 2", done(k_done_final));
    ASSERT_EQ(server.messages.size(), 3u);
    const auto & rpc = server.messages [1];
    EXPECT_EQ(rpc.type, k_pkt_rpc);
    ASSERT_GE(rpc.payload.size(), 4u);
    // ProcIDSwitch 0xFFFF + ProcID: an RPC request, not SQL text
    EXPECT_EQ(bytes(rpc.payload.begin(), rpc.payload.begin() + 4),
              (bytes{0xFF, 0xFF, static_cast<std::uint8_t>(k_proc_executesql), 0x00}));
    const auto req = decode_rpc_71(rpc.payload);
    EXPECT_EQ(req.batches.size(), 1u) << "exactly one RPC, nothing else, in the message";
    EXPECT_EQ(server.messages [2].type, k_pkt_sql_batch) << "SQL text goes in its own message";
}

// ================================================================================
// 2.2.2.1-2 Pre-login and login responses
// ================================================================================

TEST_F(sequencing, prelogin_response_is_a_tokenless_stream) {
    TDS_SPEC("2.2.2.1, 2.2.6.5", "SRV-001");
    TDS_DEVIATION("DEV-PRELOGIN");
    // PRELOGIN response: option table VERSION, ENCRYPTION (NOT_SUP),
    // terminator, then the option data. No token, no length prefix.
    const bytes prelogin_resp = {0x00, 0x00, 0x0B, 0x00, 0x06, 0x01, 0x00, 0x11, 0x00, 0x01,
                                 0xFF, 0x08, 0x00, 0x07, 0xEF, 0x00, 0x00, 0x02};
    server.then_respond(packetize(k_pkt_tabular_result, prelogin_resp));
    server.then_respond(packetize(k_pkt_tabular_result, standard_login_response()));
    const auto ec = drv().connect(default_params());
    ASSERT_GE(server.messages.size(), 1u);
    EXPECT_EQ(server.messages [0].type, k_pkt_prelogin);
    EXPECT_EQ(ec, driver_t::e_driver_error_code::success);
    ASSERT_GE(server.messages.size(), 2u);
    EXPECT_EQ(server.messages [1].type, k_pkt_login7);
}

TEST_F(sequencing, login_response_composition) {
    TDS_SPEC("2.2.2.2, 3.2.5.4, 4.4", "SEQ-001, SEQ-002, SEQ-005, SRV-002");
    struct variant {
        const char * what;
        bytes tokens;
    };
    const std::vector<variant> variants = {
        {"LOGINACK and DONE only", concat({loginack(), done(k_done_final)})},
        {"one ENVCHANGE", concat({envchange(k_env_database, u"master", u""), loginack(),
                                  done(k_done_final)})},
        // The order SQL Server 2000 uses (4.4): database, collation,
        // language, packet size with their INFOs, then LOGINACK
        {"SQL Server 2000 order",
         concat({envchange(k_env_database, u"master", u"master"),
                 info(5701, u"Changed database context to 'master'."),
                 envchange_bytes(k_env_sql_collation,
                                 bytes(k_collation_latin1_ci_as, k_collation_latin1_ci_as + 5),
                                 bytes{}),
                 envchange(k_env_language, u"us_english", u""),
                 info(5703, u"Changed language setting to us_english."),
                 envchange(k_env_packet_size, u"4096", u"4096"), loginack(),
                 done(k_done_final)})},
        // ENVCHANGEs may follow the LOGINACK too
        {"ENVCHANGE after LOGINACK",
         concat({loginack(), envchange(k_env_database, u"tempdb", u"master"),
                 envchange(k_env_packet_size, u"512", u"4096"), done(k_done_final)})},
    };
    for (const auto & v : variants) {
        EXPECT_EQ(connect_with(v.tokens), driver_t::e_driver_error_code::success) << v.what;
        EXPECT_TRUE(server.connected) << v.what;
        auto r = query("SELECT 1", concat({one_row_result(1), done(k_done_count, 1)}));
        EXPECT_TRUE(r) << v.what << ": the client is in the Logged In state";
    }
    // The last variant set the packet size to 512 after the LOGINACK: it
    // applies from the message following the login response (2.2.7.9)
    server.max_client_packet = 512;
    const std::string sql    = "SELECT '" + std::string(600, 'x') + "'";
    query(sql.c_str(), done(k_done_final));
    for (const auto & p : last_request().packets) {
        EXPECT_LE(p.length, 512u);
    }
}

TEST_F(sequencing, login_without_final_done_is_not_successful) {
    TDS_SPEC("2.2.2.2, 3.2.5.4", "SEQ-003");
    TDS_DEVIATION("DEV-LOGIN-NO-DONE");
    // "A done packet MUST be present as the final part of the login
    // response": without it, the response is not a structurally valid
    // Login response, and the client MUST NOT report success.
    {
        SCOPED_TRACE("LOGINACK, then EOM without a DONE");
        EXPECT_NE(connect_with(loginack()), driver_t::e_driver_error_code::success);
    }
    {
        SCOPED_TRACE("the last DONE has DONE_MORE set");
        EXPECT_NE(connect_with(concat({loginack(), done(k_done_more)})),
                  driver_t::e_driver_error_code::success);
    }
}

TEST_F(sequencing, login_cut_after_loginack_is_not_successful) {
    TDS_SPEC("2.2.2.2, 3.2.5.4", "SEQ-003 (connection lost before the final DONE)");
    const bytes resp = packetize(k_pkt_tabular_result,
                                 concat({loginack(), envchange(k_env_database, u"m", u""),
                                         done(k_done_final)}));
    const std::size_t cut = k_packet_header_size + loginack().size() + 3;
    server.then_respond_cut(resp, cut);
    EXPECT_NE(drv().connect(default_params()), driver_t::e_driver_error_code::success);
    EXPECT_FALSE(drv().execute_query(tdsl::string_view{"SELECT 1"}));
}

TEST_F(sequencing, failed_login_reports_the_server_error) {
    TDS_SPEC("2.2.2.2, 2.2.7.14, 3.3.5.5, <44>", "SRV-003, SEQ-004, SEQ-007, SEQ-023");
    // ERROR + DONE(DONE_ERROR|DONE_MORE) + INFO + DONE(DONE_ERROR), no
    // LOGINACK. The DONEs have a 4-byte row count (<44>): reading 8 bytes
    // would swallow the INFO that follows. The server then closes the
    // connection (3.3.5.5): the reads run dry.
    const auto ec = connect_with(concat({error(18456, u"Login failed for user 'sa'.", 14),
                                         done(k_done_error | k_done_more, 0),
                                         info(5701, u"after"), done(k_done_error, 0)}));
    EXPECT_EQ(ec, driver_t::e_driver_error_code::login_failed)
        << "a login failure, not a connection failure";
    ASSERT_EQ(infos.size(), 2u) << "the DONE with a LONG row count is 9 bytes";
    EXPECT_EQ(infos [0].number, 18456u);
    EXPECT_EQ(infos [0].msgtext, u"Login failed for user 'sa'.");
    EXPECT_EQ(infos [1].number, 5701u);
    EXPECT_FALSE(drv().execute_query(tdsl::string_view{"SELECT 1"}))
        << "not logged in after a failed login";
}

TEST_F(sequencing, failed_login_closes_the_connection) {
    TDS_SPEC("3.2.5.4", "SEQ-006");
    TDS_DEVIATION("DEV-LOGIN-FAIL-CLOSE");
    EXPECT_EQ(connect_with(failed_login_response()), driver_t::e_driver_error_code::login_failed);
    EXPECT_FALSE(server.connected) << "the client MUST close the transport after a failed login";
}

TEST_F(sequencing, routing_is_not_requested_and_an_unrequested_routing_envchange_is_skipped) {
    TDS_SPEC("3.2.5.10, 2.2.7.9, 2.2.6.4", "SEQ-021");
    // Type 20 (routing) can be sent to a 7.1 client only if it set
    // fReadOnlyIntent (TypeFlags 0x20). tdslite doesn't set it.
    writer rv;
    rv.u8(0x00 /* TCP */).u16le(1433).us_varchar(u"replica.example");
    writer body;
    body.u8(20).u16le(static_cast<std::uint16_t>(rv.size())).raw(rv.buf).u16le(0);
    const bytes routing =
        concat({bytes{k_tok_envchange}, le16(static_cast<std::uint16_t>(body.size())), body.buf});
    EXPECT_EQ(connect_with(concat({loginack(), routing, done(k_done_final)})),
              driver_t::e_driver_error_code::success);
    ASSERT_FALSE(server.messages.empty());
    const auto l = decode_login7(server.messages [0].payload);
    EXPECT_EQ(l.type_flags & 0x20, 0) << "fReadOnlyIntent";
    auto r = query("SELECT 1", concat({one_row_result(4), done(k_done_count, 1)}));
    EXPECT_TRUE(r) << "the token stream stayed in sync";
}

// ================================================================================
// 2.2.2.4-8 Row data, return status, return parameters, completion
// ================================================================================

TEST_F(sequencing, warnings_and_messages_may_precede_and_interleave_row_data) {
    TDS_SPEC("2.2.2.4, 2.2.2.8", "SRV-004, SRV-010");
    logged_in();
    auto r = query("SELECT n FROM t",
                   concat({info(8153, u"Warning: Null value is eliminated by an aggregate.", 10),
                           colmetadata(k_one_int), row(k_one_int, {value::of(le32(1))}),
                           info(0, u"between rows"), row(k_one_int, {value::of(le32(2))}),
                           done(k_done_count, 2)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows [1].fields [0], le32(2));
    EXPECT_EQ(infos.size(), 2u);
}

TEST_F(sequencing, row_without_colmetadata_is_invalid) {
    TDS_SPEC("2.2.2.4", "SEQ-009, SRV-004");
    logged_in();
    auto r = query("SELECT 1", concat({row(k_one_int, {value::of(le32(1))}), done(k_done_count, 1)}));
    EXPECT_FALSE(r);
    EXPECT_TRUE(r.response_error);
    EXPECT_TRUE(rows.empty());
}

TEST_F(sequencing, batch_results_example_4_19_1) {
    TDS_SPEC("2.2.2.7, 4.19.1", "SEQ-012, SEQ-025, SRV-007, ATN-007");
    logged_in();
    // select name, empid from employees; update employees ...;
    // select name from employees where department = 'HR'
    const std::vector<column> a = {ushort_col(k_NVARCHARTYPE, 100).named(u"name"),
                                   bytelen_col(k_INTNTYPE, 4).named(u"empid")};
    const std::vector<column> b = {ushort_col(k_NVARCHARTYPE, 100).named(u"name")};
    auto r = query("select ...; update ...; select ...",
                   concat({colmetadata(a), row(a, {value::of(utf16(u"ann")), value::of(le32(1))}),
                           row(a, {value::of(utf16(u"bob")), value::of(le32(2))}),
                           done(k_done_count | k_done_more, 2), done(k_done_count | k_done_more, 2),
                           colmetadata(b), row(b, {value::of(utf16(u"cyd"))}),
                           done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 3u) << "rows of both result sets";
    EXPECT_EQ(rows [0].fields.size(), 2u);
    EXPECT_EQ(rows [2].fields.size(), 1u) << "the second COLMETADATA replaces the first";
    EXPECT_EQ(rows [2].fields [0], utf16(u"cyd"));
    EXPECT_EQ(r.affected_rows, 1u) << "the count of the final DONE";
}

TEST_F(sequencing, procedure_completion_and_return_status) {
    TDS_SPEC("2.2.2.5, 2.2.2.7, 2.2.4.3, 2.2.7.18, 4.9", "SEQ-010, SEQ-013, SEQ-026, SRV-005, "
                                                       "SRV-008");
    logged_in();
    // Example 4.9 in its 7.1 form (4-byte row counts), with two
    // statements in the procedure and a negative return status
    server.then_respond(packetize(
        k_pkt_tabular_result,
        concat({one_row_result(11), doneinproc(k_done_count | k_done_more, 1, 0xC1),
                one_row_result(12), doneinproc(k_done_count | k_done_more, 1, 0xC1),
                returnstatus(-2), doneproc(k_done_final, 0, 0xE0)})));
    auto r = drv().execute_rpc(tdsl::string_view{"EXEC p"}, {},
                               driver_t::sql_command_rpc_mode::executesql, &row_cb, this);
    ASSERT_TRUE(r.has_value()) << "the response does not end at a DONEINPROC";
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows [1].fields [0], le32(12));
    // RETURNSTATUS is a fixed 4-byte token: the stream continues after it
    auto q = query("EXEC p", concat({returnstatus(-2), one_row_result(13), done(k_done_count, 1)}));
    EXPECT_TRUE(q);
    ASSERT_EQ(rows.size(), 3u);
    EXPECT_EQ(rows [2].fields [0], le32(13));
}

TEST_F(sequencing, procedure_response_is_the_same_for_sql_batch_and_rpc) {
    TDS_SPEC("2.2.2.6", "SRV-006");
    logged_in();
    const bytes stream = concat({info(0, u"proc says hi"), one_row_result(21),
                                 doneinproc(k_done_count | k_done_more, 1), returnstatus(0),
                                 doneproc(k_done_final)});
    auto q = query("EXEC p", stream);
    EXPECT_TRUE(q);
    server.then_respond(packetize(k_pkt_tabular_result, stream));
    auto r = drv().execute_rpc(tdsl::string_view{"EXEC p"}, {},
                               driver_t::sql_command_rpc_mode::executesql, &row_cb, this);
    EXPECT_TRUE(r.has_value());
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows [0].fields, rows [1].fields);
    EXPECT_EQ(infos.size(), 2u);
}

TEST_F(sequencing, rpc_response_with_error_reports_server_error) {
    TDS_SPEC("2.2.2.8, 2.2.7.10", "SRV-010");
    logged_in();
    server.then_respond(packetize(
        k_pkt_tabular_result,
        concat({error(2627, u"duplicate key", 14), doneinproc(k_done_error | k_done_more),
                returnstatus(-6), doneproc(k_done_error)})));
    auto r = drv().execute_rpc(tdsl::string_view{"INSERT ..."});
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error(), e_rpc_error_code::server_error);
    ASSERT_EQ(infos.size(), 1u);
    EXPECT_EQ(infos [0].number, 2627u);
}

// ================================================================================
// 2.2.7.19 RETURNVALUE
// ================================================================================

TEST_F(sequencing, returnvalue_tokens_have_no_length_field) {
    TDS_SPEC("2.2.7.19, 2.2.2.6", "SEQ-011, SRV-006, TOK-RV-001, TOK-RV-002, TOK-RV-004, "
                                  "TOK-RV-006, TOK-RV-007, TOK-RV-008, TOK-RV-009");
    TDS_DEVIATION("DEV-RETURNVALUE");
    logged_in();
    // Three output parameters, arriving out of ordinal order (3 before
    // 2, as after the LOB reordering): INT, NVARCHAR(10) with collation
    // and an alias UserType, a NULL INT. All Flags nullable. Then a
    // result set that only parses if every RETURNVALUE was walked exactly.
    column nv          = ushort_col(k_NVARCHARTYPE, 20);
    nv.user_type       = 0x0101; // alias type (> 0x00FF)
    const column intn  = bytelen_col(k_INTNTYPE, 4);
    server.then_respond(packetize(
        k_pkt_tabular_result,
        concat({returnvalue(1, u"@a", k_rv_output_param, intn, value::of(le32(0x01020304))),
                returnvalue(3, u"@c", k_rv_output_param, nv, value::of(utf16(u"out"))),
                returnvalue(2, u"@b", k_rv_output_param, intn, value::null()),
                returnstatus(0), one_row_result(5), doneproc(k_done_count, 1)})));
    auto r = drv().execute_rpc(tdsl::string_view{"EXEC p @a OUT, @b OUT, @c OUT"}, {},
                               driver_t::sql_command_rpc_mode::executesql, &row_cb, this);
    EXPECT_TRUE(r.has_value());
    ASSERT_EQ(rows.size(), 1u) << "the result set after the RETURNVALUEs is found";
    EXPECT_EQ(rows [0].fields [0], le32(5));
}

TEST_F(sequencing, udf_called_as_rpc_returns_one_returnvalue) {
    TDS_SPEC("2.2.7.19", "TOK-RV-003, TOK-RV-005");
    TDS_DEVIATION("DEV-RETURNVALUE");
    logged_in();
    // Status 0x02: the return value of a user-defined function. Its
    // ParamOrdinal is 0 and it has no name.
    server.then_respond(packetize(
        k_pkt_tabular_result,
        concat({returnvalue(0, u"", k_rv_udf_result, bytelen_col(k_INTNTYPE, 4),
                            value::of(le32(42))),
                info(0, u"sentinel"), doneproc(k_done_final)})));
    auto r = drv().execute_rpc(tdsl::string_view{"dbo.f"});
    EXPECT_TRUE(r.has_value());
    ASSERT_EQ(infos.size(), 1u) << "the token after the RETURNVALUE is found";
    EXPECT_EQ(infos [0].msgtext, u"sentinel");
}

// ================================================================================
// 2.2.7.1 ALTMETADATA, 2.2.7.2 ALTROW (COMPUTE)
// ================================================================================

TEST_F(sequencing, compute_results) {
    TDS_SPEC("2.2.7.1, 2.2.7.2", "TOK-ALTM-001, TOK-ALTM-003, TOK-ALTM-005, TOK-ALTM-006, "
                                 "TOK-ALTR-001, TOK-ALTR-002");
    TDS_DEVIATION("DEV-ALTMETADATA");
    logged_in();
    // SELECT n FROM t COMPUTE SUM(n), COUNT(n): one ALTMETADATA with two
    // aggregates (no TableName: not a text column), an ALTROW with two
    // values, then a second statement's result set
    const std::vector<compute_col> alt = {
        {k_aop_sum, 1, bytelen_col(k_INTNTYPE, 4)},
        {k_aop_cnt, 1, bytelen_col(k_INTNTYPE, 4)},
    };
    auto r = query("SELECT n FROM t COMPUTE SUM(n), COUNT(n); SELECT 9",
                   concat({colmetadata(k_one_int), altmetadata(1, {}, alt),
                           row(k_one_int, {value::of(le32(40))}),
                           row(k_one_int, {value::of(le32(2))}),
                           altrow(1, alt, {value::of(le32(42)), value::of(le32(2))}),
                           done(k_done_count | k_done_more, 2), one_row_result(9),
                           done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 3u);
    EXPECT_EQ(rows [2].fields [0], le32(9)) << "the stream stays in sync after ALTROW";
}

TEST_F(sequencing, compute_by_with_several_compute_clauses) {
    TDS_SPEC("2.2.7.1, 2.2.7.2", "TOK-ALTM-002, TOK-ALTM-004, TOK-ALTM-007");
    TDS_DEVIATION("DEV-ALTMETADATA");
    logged_in();
    // SELECT g, v FROM t ORDER BY g COMPUTE MAX(v) BY g COMPUTE AVG(v)
    // FOR BROWSE: TABNAME and COLINFO between COLMETADATA and the grouped
    // ALTMETADATA tokens. Id 1 (by g: ColNum 1) has an INT aggregate with
    // an alias UserType, Id 2 a FLOAT one; the ALTROWs use their own
    // Id's layout.
    const std::vector<column> cols = {bytelen_col(k_INTNTYPE, 4).named(u"g"),
                                      bytelen_col(k_INTNTYPE, 4).named(u"v")};
    compute_col max_v = {k_aop_max, 2, bytelen_col(k_INTNTYPE, 4)};
    max_v.col.user_type = 0x0105;
    const std::vector<compute_col> id1 = {max_v};
    const std::vector<compute_col> id2 = {{k_aop_avg, 2, fixed_col(k_FLT8TYPE)}};
    auto r = query("SELECT g, v FROM t ORDER BY g COMPUTE MAX(v) BY g COMPUTE AVG(v)",
                   concat({colmetadata(cols), tabname({u"dbo.t"}),
                           colinfo({{1, 1, 0x00, u""}, {2, 1, 0x00, u""}}),
                           altmetadata(1, {1}, id1), altmetadata(2, {}, id2),
                           row(cols, {value::of(le32(1)), value::of(le32(5))}),
                           altrow(1, id1, {value::of(le32(5))}),
                           row(cols, {value::of(le32(2)), value::of(le32(7))}),
                           altrow(1, id1, {value::of(le32(7))}),
                           altrow(2, id2, {value::of({0, 0, 0, 0, 0, 0, 0x18, 0x40})}),
                           info(0, u"sentinel"), done(k_done_count, 2)}));
    EXPECT_TRUE(r);
    EXPECT_EQ(rows.size(), 2u);
    ASSERT_EQ(infos.size(), 1u) << "the stream stays in sync";
}

TEST_F(sequencing, compute_tokens_out_of_place_are_invalid) {
    TDS_SPEC("2.2.7.1, 2.2.7.2, 3.2.5", "TOK-ALTM-002, TOK-ALTR-002");
    // tdslite does not parse COMPUTE tokens at all (DEV-ALTMETADATA), but
    // it does report these responses as errors, which is what the spec
    // requires of them.
    logged_in();
    const std::vector<compute_col> alt = {{k_aop_cnt, 1, bytelen_col(k_INTNTYPE, 4)}};
    {
        SCOPED_TRACE("ALTMETADATA without a preceding COLMETADATA");
        auto r = query("x", concat({altmetadata(1, {}, alt), done(k_done_final)}));
        EXPECT_FALSE(r);
    }
    {
        SCOPED_TRACE("ALTROW whose Id has no ALTMETADATA");
        auto r = query("x", concat({colmetadata(k_one_int), altmetadata(1, {}, alt),
                                    row(k_one_int, {value::of(le32(1))}),
                                    altrow(7, alt, {value::of(le32(1))}), done(k_done_count, 1)}));
        EXPECT_FALSE(r);
    }
}

// ================================================================================
// 2.2.1.7, 2.2.2.9, 2.2.4.3, 3.2.5.9 Attention
// ================================================================================

TEST_F(sequencing, request_timeout_sends_attention_and_discards_until_acknowledged) {
    TDS_SPEC("2.2.1.7, 2.2.2.9, 2.2.4.3, 3.2.5.9, 3.2.6, 4.10, 4.19.2",
             "MSG-005, MSG-006, SRV-009, ATN-001, ATN-002, ATN-003, ATN-005, ATN-006, SEQ-014, "
             "SEQ-015, SEQ-017, SEQ-018, SEQ-019 (STM-030, STM-028)");
    TDS_DEVIATION("DEV-ATTENTION");
    std::vector<std::uint8_t> buf(16384);
    timeout_driver_t d(server, tdsl::byte_span{buf.data(), buf.size()});
    server.then_respond(packetize(k_pkt_tabular_result, standard_login_response()));
    timeout_driver_t::connection_parameters p;
    p.server_name         = "conformance.example";
    p.user_name           = "sa";
    p.password            = "secret";
    p.conn_retry_count    = 1;
    p.conn_retry_delay_ms = 0;
    ASSERT_EQ(d.connect(p), timeout_driver_t::e_driver_error_code::success);
    // The query gets no response in time ...
    server.then_respond(bytes{});
    // ... and the Attention gets: data the server had already buffered,
    // ending in a DONE without DONE_ATTN, in one message; then the
    // acknowledgment, DONE with DONE_ATTN, in another (4.19.2).
    server.then_respond(concat(
        {packetize(k_pkt_tabular_result,
                   concat({one_row_result(1), error(3621, u"stopped", 10), done(k_done_count, 1)})),
         packetize(k_pkt_tabular_result, done(k_done_attn))}));
    auto r = d.execute_query(tdsl::string_view{"WAITFOR DELAY '01:00'"}, &row_cb, this);

    ASSERT_EQ(server.messages.size(), 3u) << "login, batch, Attention";
    const auto & attn = server.messages [2];
    EXPECT_EQ(attn.type, k_pkt_attention);
    ASSERT_EQ(attn.packets.size(), 1u);
    EXPECT_EQ(attn.packets [0].status, k_status_eom);
    EXPECT_EQ(attn.packets [0].length, k_packet_header_size) << "4.10: 06 01 00 08 00 00 xx 00";
    EXPECT_TRUE(attn.payload.empty());

    EXPECT_FALSE(r) << "the query was cancelled";
    EXPECT_TRUE(rows.empty()) << "data received after the Attention is discarded";
    EXPECT_EQ(server.unread_bytes(), 0u) << "read until the DONE with DONE_ATTN";
    EXPECT_TRUE(server.connected) << "back in the Logged In state";
    server.then_respond(packetize(k_pkt_tabular_result, concat({one_row_result(2), done(k_done_count, 1)})));
    auto next = d.execute_query(tdsl::string_view{"SELECT 2"}, &row_cb, this);
    EXPECT_TRUE(next);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows [0].fields [0], le32(2));
}

// ================================================================================
// 3.2.5 Client states: valid and invalid responses
// ================================================================================

TEST_F(sequencing, valid_response_returns_to_logged_in) {
    TDS_SPEC("3.2.5.8", "SEQ-020 (STM-027)");
    logged_in();
    for (std::uint32_t i = 0; i < 3; i++) {
        rows.clear();
        auto r = query("SELECT i", concat({one_row_result(i), done(k_done_count, 1)}));
        EXPECT_TRUE(r);
        ASSERT_EQ(rows.size(), 1u);
        EXPECT_EQ(rows [0].fields [0], le32(i)) << "each response belongs to its own request";
    }
    EXPECT_TRUE(server.connected);
}

namespace {
    struct invalid_case {
        const char * what;
        bytes tokens;
    };

    std::vector<invalid_case> invalid_responses() {
        // COLMETADATA with a type byte that is no TDS type (0x00)
        writer bad_type;
        bad_type.u8(k_tok_colmetadata).u16le(1).u16le(0).u16le(0).u8(0x00).b_varchar(u"x");
        // An INFO token whose Length runs past the end of the message
        writer truncated;
        truncated.u8(k_tok_info).u16le(200).u32le(1).u8(1).u8(0).us_varchar(u"cut");
        return {
            {"unknown data type in COLMETADATA", concat({bad_type.buf, done(k_done_final)})},
            {"token longer than the message", truncated.buf},
            {"ROW without COLMETADATA",
             concat({row(k_one_int, {value::of(le32(1))}), done(k_done_count, 1)})},
        };
    }
} // namespace

TEST_F(sequencing, invalid_response_is_reported_as_an_error) {
    TDS_SPEC("3.2.5, 3.2.5.8", "SEQ-008, SEQ-020 (STM-011)");
    for (const auto & c : invalid_responses()) {
        logged_in();
        auto r = query("SELECT x", c.tokens);
        EXPECT_FALSE(r) << c.what << ": the error is indicated to the upper layer";
    }
}

TEST_F(sequencing, invalid_response_closes_the_connection) {
    TDS_SPEC("3.2.5, 3.2.5.8", "SEQ-008, SEQ-020 (STM-011)");
    TDS_DEVIATION("DEV-INVALID-CLOSE");
    for (const auto & c : invalid_responses()) {
        logged_in();
        query("SELECT x", c.tokens);
        EXPECT_FALSE(server.connected) << c.what << ": the client MUST close the connection";
    }
}

TEST_F(sequencing, unexpected_packet_type_disconnects) {
    TDS_SPEC("2.2.3.1.1", "SEQ-024");
    TDS_DEVIATION("DEV-UNEXPECTED-TYPE");
    logged_in();
    // The response arrives as a SQL batch (0x01) packet: a valid type,
    // but not one a server sends
    server.then_respond(packetize(k_pkt_sql_batch, concat({one_row_result(1), done(k_done_count, 1)})));
    auto r = drv().execute_query(tdsl::string_view{"SELECT 1"}, &row_cb, this);
    EXPECT_FALSE(r);
    EXPECT_FALSE(server.connected) << "the receiver SHOULD disconnect";
}

// ================================================================================
// 3.1 / 3.2 State machine scenarios (statemachine area IDs)
// ================================================================================

TEST_F(sequencing, no_request_before_login) {
    TDS_SPEC("3.2.5.7, 3.2.4", "STM-LOGGED-IN-ONLY (STM-026)");
    make_driver();
    auto r = drv().execute_query(tdsl::string_view{"SELECT 1"});
    EXPECT_FALSE(r);
    EXPECT_TRUE(server.messages.empty());
    auto rr = drv().execute_rpc(tdsl::string_view{"SELECT 1"});
    EXPECT_FALSE(rr.has_value());
    EXPECT_TRUE(server.messages.empty());
}

TEST_F(sequencing, connection_failure_sends_nothing) {
    TDS_SPEC("3.2.4", "STM-CONNECT-FAIL (STM-033)");
    server.refuse_connections = true;
    EXPECT_EQ(drv().connect(default_params()), driver_t::e_driver_error_code::connection_failed);
    EXPECT_TRUE(server.messages.empty());
}

TEST_F(sequencing, connection_lost_mid_response_is_reported_and_final) {
    TDS_SPEC("3.1.7, 3.2.5.8", "STM-002, SEQ-020 (STM-033)");
    logged_in();
    const bytes resp = packetize(k_pkt_tabular_result,
                                 concat({colmetadata(k_one_int), row(k_one_int, {value::of(le32(1))}),
                                         done(k_done_count, 1)}));
    server.then_respond_cut(resp, resp.size() - 3);
    auto r = drv().execute_query(tdsl::string_view{"SELECT 1"}, &row_cb, this);
    EXPECT_FALSE(r);
    EXPECT_TRUE(r.network_error);
    EXPECT_FALSE(server.connected);
}

TEST_F(sequencing, server_closing_instead_of_responding_is_reported) {
    TDS_SPEC("3.1.7", "STM-002 (STM-033)");
    logged_in();
    server.then_close();
    auto r = drv().execute_query(tdsl::string_view{"SELECT 1"});
    EXPECT_FALSE(r);
    EXPECT_TRUE(r.network_error);
}

TEST_F(sequencing, request_from_inside_a_callback_is_refused) {
    TDS_SPEC("3.1, 3.2.5.8", "STM-001 (one outstanding request)");
    logged_in();
    struct ctx_t {
        driver_t * d;
        bool refused = false;
    } ctx{&drv()};
    server.then_respond(packetize(k_pkt_tabular_result,
                                  concat({colmetadata(k_one_int), row(k_one_int, {value::of(le32(1))}),
                                          done(k_done_count, 1)})));
    drv().execute_query(
        tdsl::string_view{"SELECT 1"},
        +[](void * p, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row &) {
            auto & c  = *static_cast<ctx_t *>(p);
            auto r    = c.d->execute_query(tdsl::string_view{"SELECT 2"});
            c.refused = r.busy;
        },
        &ctx);
    EXPECT_TRUE(ctx.refused);
    EXPECT_EQ(server.messages.size(), 2u) << "no request is sent while a response is being read";
}

TEST_F(sequencing, bulk_load_and_transaction_manager_requests) {
    TDS_SPEC("3.2.4, 2.2.1.5, 2.2.1.8", "STM-006, MSG-003, MSG-008");
    TDS_DEVIATION("DEV-UPPER-EVENTS");
    FAIL() << "tdslite offers no Bulk Load or Transaction Manager Request API";
}
