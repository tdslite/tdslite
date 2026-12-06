/**
 * _________________________________________________
 * TDS 7.1 conformance: RPC request (MS-TDS 2.2.1.6,
 * 2.2.6.6)
 *
 * tdslite sends parameterized queries as sp_executesql
 * (ProcID 10). Each request is decoded with the
 * harness's strict TDS 7.1 RPC decoder: no ALL_HEADERS,
 * NameLenProcID, OptionFlags, then ParameterData with
 * TYPE_INFO and TYPE_VARBYTE per 2.2.5.6/2.2.5.2.3.
 * The encoding of each parameter type is in
 * c05b_rpc_param_types.cpp.
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#include "support/conformance.hpp"

#include <cstring>

using namespace tds71;
using tdsl::detail::e_rpc_error_code;
using tdsl::detail::e_tds_data_type;
using binding = tdsl::detail::sql_parameter_binding;

namespace {

    struct rpc : conformance_test {
        rpc_request send(const char * sql, std::vector<binding> params = {}) {
            if (not driver) {
                login();
            }
            server.then_respond(
                packetize(k_pkt_tabular_result, concat({returnstatus(0), doneproc(k_done_final)})));
            auto r = drv().execute_rpc(sv(sql), tdsl::span<binding>{params.data(), params.size()});
            EXPECT_TRUE(r.has_value());
            return decode_rpc_71(last_request().payload);
        }

        template <typename T>
        static tdsl::byte_view bv(const T & v) {
            return tdsl::byte_view{reinterpret_cast<const tdsl::uint8_t *>(&v),
                                   static_cast<tdsl::uint32_t>(sizeof(T))};
        }
    };

    const std::vector<column> k_one_int = {bytelen_col(k_INTNTYPE, 4).named(u"n")};

    // NVARCHAR(4000) TYPE_INFO with the raw (all-zero) collation
    const bytes k_nvarchar_4000_ti = {k_NVARCHARTYPE, 0x40, 0x1F, 0x00, 0x00, 0x00, 0x00, 0x00};

} // namespace

// --------------------------------------------------------------------------------
// Whole-message layout
// --------------------------------------------------------------------------------

TEST_F(rpc, executesql_request_byte_for_byte) {
    TDS_SPEC("2.2.6.6, 2.2.5.3, 2.2.5.6", "RPC-001, RPC-002, RPC-004, RPC-005, RPC-007, RPC-008, "
                                          "RPC-009, RPC-013, RPC-014, AHD-001, AHD-006");
    std::int32_t v = 42;
    send("SELECT @p0", {binding{e_tds_data_type::INT4TYPE, bv(v)}});
    const auto & m = last_request();
    EXPECT_EQ(m.type, k_pkt_rpc) << "packet header type 0x03";
    // RPCReqBatch with no ALL_HEADERS in front: NameLenProcID = ProcIDSwitch
    // + ProcID 10 (Sp_ExecuteSql), OptionFlags 0, then three ParameterData:
    // nameless, StatusFlags 0, TYPE_INFO, TYPE_VARBYTE. Nothing follows.
    const bytes expected = concat({
        {0xFF, 0xFF, 0x0A, 0x00},                                  // ProcIDSwitch, ProcID
        {0x00, 0x00},                                              // OptionFlags
        {0x00, 0x00}, k_nvarchar_4000_ti, le16(20), utf16(u"SELECT @p0"), // @stmt
        {0x00, 0x00}, k_nvarchar_4000_ti, le16(14), utf16(u"@p0 INT"),    // @params
        {0x00, 0x00, k_INTNTYPE, 0x04, 0x04, 0x2A, 0x00, 0x00, 0x00},     // @p0
    });
    EXPECT_EQ(m.payload, expected) << hex(m.payload);
}

TEST_F(rpc, only_the_procid_form_of_name_len_proc_id_is_used) {
    TDS_SPEC("2.2.6.6", "RPC-002, RPC-003 (by name is never used, so the 1046-byte limit never "
                        "applies), RPC-004");
    const auto req = send("SELECT 1");
    ASSERT_EQ(req.batches.size(), 1u);
    EXPECT_TRUE(req.batches [0].by_id) << "NameLenProcID 0xFFFF";
    EXPECT_EQ(req.batches [0].proc_id, k_proc_executesql);
}

TEST_F(rpc, unsupported_procid_mode_is_refused_before_anything_is_sent) {
    TDS_SPEC("2.2.6.6", "RPC-004 (only ProcIDs the client implements correctly are sent)");
    login();
    const auto before = server.messages.size();
    auto r = drv().execute_rpc(tdsl::string_view{"SELECT 1"}, {},
                               driver_t::sql_command_rpc_mode::prepexec);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error(), e_rpc_error_code::invalid_mode);
    EXPECT_EQ(server.messages.size(), before);
}

TEST_F(rpc, option_flags_are_zero) {
    TDS_SPEC("2.2.6.6", "RPC-005, RPC-006 (fNoMetaData never set), RPC-017 (fReuseMetaData never "
                        "set), RPC-011 (no 7.4 EnclavePackage after OptionFlags)");
    std::int32_t v = 7;
    const auto req = send("SELECT @p0", {binding{e_tds_data_type::INT4TYPE, bv(v)}});
    EXPECT_EQ(req.batches [0].option_flags, 0u) << "fWithRecomp, fNoMetaData, fReuseMetaData "
                                                   "and the 13 reserved bits";
    // The byte after OptionFlags starts the first ParameterData (B_VARCHAR
    // name length 0), not an L_VARBYTE EnclavePackage
    const auto & p = last_request().payload;
    ASSERT_GE(p.size(), 9u);
    EXPECT_EQ(p [6], 0x00);
    EXPECT_EQ(p [7], 0x00);
    EXPECT_EQ(p [8], k_NVARCHARTYPE);
}

TEST_F(rpc, status_flags_are_zero_for_every_parameter) {
    TDS_SPEC("2.2.6.6", "RPC-007 (fByRefValue, fDefaultValue 0; fEncrypted is 7.4; reserved bits "
                        "0), RPC-011 (no ParamCipherInfo)");
    std::int32_t v = 1;
    const char s [] = "ab";
    const auto req  = send("SELECT @p0, @p1",
                          {binding{e_tds_data_type::INT4TYPE, bv(v)},
                           binding{e_tds_data_type::BIGVARCHRTYPE,
                                   tdsl::byte_view{reinterpret_cast<const tdsl::uint8_t *>(s), 2}, 2}});
    ASSERT_EQ(req.batches [0].params.size(), 4u);
    for (const auto & p : req.batches [0].params) {
        EXPECT_EQ(p.status, 0u);
        EXPECT_TRUE(p.name.empty()) << "parameters are passed by position (B_VARCHAR length 0)";
    }
}

TEST_F(rpc, parameters_follow_each_other_without_a_count_and_nothing_trails_them) {
    TDS_SPEC("2.2.6.6", "RPC-009, RPC-012 (one RPC per message: no BatchFlag), RPC-014, RPC-015 "
                        "(no 7.2 NoExecFlag)");
    std::int32_t a = 5;
    std::int64_t b = 6;
    const char vc [] = "hello";
    send("SELECT 1", {binding{e_tds_data_type::INT4TYPE, bv(a)},
                      binding{e_tds_data_type::INT8TYPE, bv(b)},
                      binding{e_tds_data_type::BIGCHARTYPE,
                              tdsl::byte_view{reinterpret_cast<const tdsl::uint8_t *>(vc), 5}, 5}});
    // decode_rpc_71 consumes ParameterData until the end of the message,
    // and stops at a 0x80/0xFF/0xFE separator if there is one
    const auto req = decode_rpc_71(last_request().payload);
    ASSERT_EQ(req.batches.size(), 1u);
    EXPECT_TRUE(req.separators.empty()) << "BatchFlag SHOULD NOT be sent after the last RPC";
    EXPECT_EQ(req.batches [0].params.size(), 5u);
}

TEST_F(rpc, executesql_statement_and_declarations_are_nvarchar_4000) {
    TDS_SPEC("2.2.6.6, 2.2.5.6", "RPC-008, RPC-018");
    std::int32_t v = 42;
    const auto req = send("SELECT @p0", {binding{e_tds_data_type::INT4TYPE, bv(v)}});
    const auto & ps = req.batches [0].params;
    ASSERT_EQ(ps.size(), 3u) << "@stmt, @params, then the value";
    for (int i = 0; i < 2; i++) {
        EXPECT_EQ(ps [i].type, k_NVARCHARTYPE);
        EXPECT_TRUE(ps [i].has_collation) << "NVARCHAR TYPE_INFO carries a 5-byte COLLATION";
        EXPECT_EQ(ps [i].maxlen, k_max_short_len) << "no (max) types in 7.1";
        EXPECT_LE(ps [i].value.size(), ps [i].maxlen);
        EXPECT_EQ(ps [i].value.size() % 2, 0u);
    }
    EXPECT_EQ(ps [0].value, utf16(u"SELECT @p0"));
    EXPECT_EQ(ps [1].value, utf16(u"@p0 INT"));
}

TEST_F(rpc, statement_of_4000_characters_fits_and_4001_is_refused) {
    TDS_SPEC("2.2.6.6, 2.2.5.4.3", "RPC-018 (value within the NVARCHAR(4000) TYPE_INFO maximum), "
                                   "DT-022");
    login();
    const std::string fits(4000, 's');
    send(fits.c_str());
    const auto req = decode_rpc_71(last_request().payload);
    EXPECT_EQ(req.batches [0].params [0].value.size(), 8000u);

    const std::string too_long(4001, 's');
    const auto before = server.messages.size();
    auto r = drv().execute_rpc(sv(too_long));
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error(), e_rpc_error_code::request_too_large);
    EXPECT_EQ(server.messages.size(), before) << "nothing is sent";
}

TEST_F(rpc, values_longer_than_8000_bytes_are_refused) {
    TDS_SPEC("2.2.5.4.3, 2.2.5.4.4", "RPC-018, DT-022 (no (max) types in 7.1)");
    login();
    std::vector<std::uint8_t> big(8001, 'a');
    std::vector<binding> ps = {
        binding{e_tds_data_type::BIGVARCHRTYPE, tdsl::byte_view{big.data(), 8001}, 8001}};
    const auto before = server.messages.size();
    auto r = drv().execute_rpc(tdsl::string_view{"SELECT @p0"}, tdsl::span<binding>{ps.data(), 1});
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error(), e_rpc_error_code::invalid_parameter);
    EXPECT_EQ(server.messages.size(), before) << "nothing is sent";
}

TEST_F(rpc, rpc_and_sql_batches_are_separate_messages) {
    TDS_SPEC("2.2.1.6, 2.2.6.6", "RPC-001");
    login();
    query("SELECT 1", done(k_done_final));
    std::int32_t v = 3;
    send("SELECT @p0", {binding{e_tds_data_type::INT4TYPE, bv(v)}});
    query("SELECT 2", done(k_done_final));
    ASSERT_EQ(server.messages.size(), 4u);
    EXPECT_EQ(server.messages [1].type, k_pkt_sql_batch);
    EXPECT_EQ(server.messages [2].type, k_pkt_rpc);
    EXPECT_EQ(server.messages [3].type, k_pkt_sql_batch);
    for (const auto & p : server.messages [2].packets) {
        EXPECT_EQ(p.type, k_pkt_rpc) << "no SQL batch packet inside the RPC message";
    }
    EXPECT_EQ(server.messages [3].payload, utf16(u"SELECT 2"));
}

TEST_F(rpc, rpc_spanning_several_packets) {
    TDS_SPEC("2.2.6.6, 2.2.3.1.2", "RPC-001, RPC-013 (no stream headers in any packet)");
    login();
    std::vector<std::uint8_t> big(7000, 'b');
    std::vector<binding> ps = {
        binding{e_tds_data_type::BIGVARBINTYPE, tdsl::byte_view{big.data(), 7000}, 7000}};
    server.then_respond(packetize(k_pkt_tabular_result, doneproc(k_done_final)));
    auto r = drv().execute_rpc(tdsl::string_view{"SELECT @p0"}, tdsl::span<binding>{ps.data(), 1});
    EXPECT_TRUE(r.has_value());
    const auto & m = last_request();
    ASSERT_GE(m.packets.size(), 2u);
    for (std::size_t i = 0; i < m.packets.size(); i++) {
        EXPECT_EQ(m.packets [i].type, k_pkt_rpc);
        EXPECT_EQ(m.packets [i].status, i + 1 == m.packets.size() ? k_status_eom : k_status_normal);
    }
    const auto req = decode_rpc_71(m.payload);
    ASSERT_EQ(req.batches.size(), 1u);
    EXPECT_EQ(req.batches [0].params [2].value, bytes(7000, 'b'));
}

// --------------------------------------------------------------------------------
// The response to an RPC
// --------------------------------------------------------------------------------

TEST_F(rpc, response_with_result_set_returnstatus_and_doneproc) {
    TDS_SPEC("2.2.6.6, 2.2.7.18, 2.2.7.8", "RPC-016");
    login();
    server.then_respond(packetize(
        k_pkt_tabular_result,
        concat({colmetadata(k_one_int), row(k_one_int, {value::of(le32(11))}),
                row(k_one_int, {value::of(le32(12))}), doneinproc(k_done_count | k_done_more, 2),
                returnstatus(0), doneproc(k_done_final)})));
    auto r = drv().execute_rpc(tdsl::string_view{"SELECT n FROM t"}, {},
                               driver_t::sql_command_rpc_mode::executesql, &row_cb, this);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(*r, 2u) << "the DONEINPROC row count (DONEPROC carries no DONE_COUNT)";
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows [1].fields [0], le32(12));
}

TEST_F(rpc, unrequested_nometadata_result_is_not_misparsed) {
    TDS_SPEC("2.2.6.6, 2.2.7.4", "RPC-006 (the server sends NoMetaData only if fNoMetaData was set)");
    // The client never sets fNoMetaData, so a COLMETADATA with Count 0xFFFF
    // followed by rows is invalid for it: the rows cannot be described and
    // must not be delivered as if they were. A result set described
    // earlier on the connection must not be reused for them either (the
    // client sent no fReuseMetaData/fNoMetaData that would allow it).
    login();
    server.then_respond(packetize(
        k_pkt_tabular_result,
        concat({colmetadata(k_one_int), row(k_one_int, {value::of(le32(7))}),
                doneinproc(k_done_count | k_done_more, 1), doneproc(k_done_final)})));
    ASSERT_TRUE(drv().execute_rpc(tdsl::string_view{"SELECT n FROM t"}, {},
                                  driver_t::sql_command_rpc_mode::executesql, &row_cb, this)
                    .has_value());
    ASSERT_EQ(rows.size(), 1u);
    rows.clear();
    writer nometa;
    nometa.u8(k_tok_colmetadata).u16le(0xFFFF);
    server.then_respond(packetize(
        k_pkt_tabular_result,
        concat({nometa.buf, row(k_one_int, {value::of(le32(1))}), doneproc(k_done_count, 1)})));
    auto r = drv().execute_rpc(tdsl::string_view{"SELECT n FROM t"}, {},
                               driver_t::sql_command_rpc_mode::executesql, &row_cb, this);
    EXPECT_FALSE(r.has_value());
    EXPECT_TRUE(rows.empty());
}
