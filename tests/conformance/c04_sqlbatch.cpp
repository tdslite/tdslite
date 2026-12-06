/**
 * _________________________________________________
 * TDS 7.1 conformance: SQLBatch and the transport
 * (MS-TDS 2.1, 2.2.1.4, 2.2.5.3, 2.2.6.7)
 *
 * In TDS 7.1 a SQL batch is the UCS-2 text and nothing
 * else: ALL_HEADERS was introduced in TDS 7.2 (2.2.5.3)
 * and EnclavePackage in TDS 7.4.
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#include "support/conformance.hpp"

using namespace tds71;
using binding = tdsl::detail::sql_parameter_binding;

namespace {
    struct sqlbatch : conformance_test {};

    const std::vector<column> k_one_int = {bytelen_col(k_INTNTYPE, 4).named(u"n")};
} // namespace

// --------------------------------------------------------------------------------
// 2.2.6.7 SQLBatch
// --------------------------------------------------------------------------------

TEST_F(sqlbatch, select_1_is_exactly_its_ucs2_text_in_one_packet) {
    TDS_SPEC("2.2.6.7, 2.2.1.4, 2.2.5.3", "BAT-001, BAT-002, BAT-003, AHD-001, AHD-005, AHD-006");
    login();
    query("SELECT 1", done(k_done_final));
    const auto & m = last_request();
    EXPECT_EQ(m.type, k_pkt_sql_batch) << "packet header type 0x01";
    ASSERT_EQ(m.packets.size(), 1u);
    EXPECT_EQ(m.packets [0].status, k_status_eom);
    // The whole payload: no ALL_HEADERS (TotalLength 16 00 00 00 ...), no
    // EnclavePackage, no length prefix, no terminator
    const bytes expected = {0x53, 0x00, 0x45, 0x00, 0x4C, 0x00, 0x45, 0x00,
                            0x43, 0x00, 0x54, 0x00, 0x20, 0x00, 0x31, 0x00};
    EXPECT_EQ(m.payload, expected) << hex(m.payload);
    EXPECT_EQ(m.packets [0].length, k_packet_header_size + expected.size());
}

TEST_F(sqlbatch, non_ascii_text_is_sent_as_utf16le_code_units) {
    TDS_SPEC("2.2.6.7, 2.2.5.2.1", "BAT-003, STR-001");
    login();
    server.then_respond(packetize(k_pkt_tabular_result, done(k_done_final)));
    drv().execute_query(u"SELECT N'çğ€'");
    EXPECT_EQ(last_request().payload, utf16(u"SELECT N'çğ€'"));
    EXPECT_EQ(decode_sqlbatch_71(last_request().payload), u"SELECT N'çğ€'");
}

TEST_F(sqlbatch, text_has_no_terminator_and_no_length_prefix) {
    TDS_SPEC("2.2.6.7, 2.2.5.2.1", "BAT-003");
    login();
    query("X", done(k_done_final));
    EXPECT_EQ(last_request().payload, (bytes{'X', 0x00}));
}

TEST_F(sqlbatch, empty_batch_is_one_empty_packet) {
    TDS_SPEC("2.2.6.7, 2.2.5.2.1", "BAT-001, BAT-003 (an empty UNICODESTREAM)");
    login();
    query("", done(k_done_final));
    const auto & m = last_request();
    EXPECT_EQ(m.type, k_pkt_sql_batch);
    ASSERT_EQ(m.packets.size(), 1u);
    EXPECT_EQ(m.packets [0].length, k_packet_header_size);
    EXPECT_EQ(m.packets [0].status, k_status_eom);
}

TEST_F(sqlbatch, batch_spanning_several_packets) {
    TDS_SPEC("2.2.1.4, 2.2.6.7, 2.2.5.3", "BAT-004, AHD-002");
    login();
    std::string sql = "SELECT '";
    sql.append(5000, 'z');
    sql += "'";
    query(sql.c_str(), done(k_done_final));
    const auto & m = last_request();
    ASSERT_GE(m.packets.size(), 3u) << "10018 bytes in 4096-byte packets";
    for (std::size_t i = 0; i < m.packets.size(); i++) {
        const auto & p = m.packets [i];
        const bool last = (i + 1 == m.packets.size());
        EXPECT_EQ(p.type, k_pkt_sql_batch) << "packet " << i;
        EXPECT_EQ(p.status, last ? k_status_eom : k_status_normal) << "packet " << i;
    }
    // No stream header in any packet, the first included: the packets'
    // data is exactly the text
    std::u16string expected(sql.begin(), sql.end());
    EXPECT_EQ(m.payload, utf16(expected));
}

TEST_F(sqlbatch, one_request_per_response) {
    TDS_SPEC("3.1, 3.2.5.8", "STM-001");
    login();
    for (int i = 0; i < 5; i++) {
        query("SELECT 1", done(k_done_final));
    }
    // The fake server records a violation if a request is sent while a
    // response is still unread; also check the counts line up.
    EXPECT_EQ(server.messages.size(), 6u);
    EXPECT_EQ(server.unread_bytes(), 0u);
}

// --------------------------------------------------------------------------------
// 2.1 Transport
// --------------------------------------------------------------------------------

TEST_F(sqlbatch, response_arriving_one_byte_at_a_time_is_reassembled) {
    TDS_SPEC("2.1", "TRN-001");
    login();
    server.max_read = 1;
    auto r = query("SELECT n FROM t",
                   concat({colmetadata(k_one_int), row(k_one_int, {value::of(le32(0x01020304))}),
                           row(k_one_int, {value::null()}), done(k_done_count, 2)}));
    EXPECT_TRUE(r);
    EXPECT_EQ(r.affected_rows, 2u);
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows [0].fields [0], le32(0x01020304));
    EXPECT_TRUE(rows [1].nulls [0]);
}

TEST_F(sqlbatch, every_transport_write_is_exactly_one_tds_packet) {
    TDS_SPEC("2.1", "TRN-002 (a packet is never split across, or merged into, transport writes)");
    // The loopback transport hands the fake server one buffer per write;
    // each must be one whole packet whose Length is the buffer size.
    login();
    std::string sql(5000, 'q'); // 10000 bytes: three packets
    query(sql.c_str(), done(k_done_final));
    std::int32_t v = 1;
    std::vector<binding> ps = {binding{tdsl::detail::e_tds_data_type::INT4TYPE,
                                       tdsl::byte_view{reinterpret_cast<const tdsl::uint8_t *>(&v), 4}}};
    server.then_respond(packetize(k_pkt_tabular_result, doneproc(k_done_final)));
    drv().execute_rpc(tdsl::string_view{"SELECT @p0"}, tdsl::span<binding>{ps.data(), 1});
    std::size_t packets = 0;
    for (const auto & m : server.messages) {
        for (const auto & p : m.packets) {
            packets++;
            EXPECT_EQ(p.length, p.data.size() + k_packet_header_size);
        }
    }
    EXPECT_GE(packets, 5u) << "login, a multi-packet batch and an RPC";
    EXPECT_TRUE(server.violations.empty() ||
                server.violations.front().deviation == "DEV-PACKETID")
        << "no length/framing violations";
}

TEST_F(sqlbatch, no_smp_or_mars_framing_is_ever_sent) {
    TDS_SPEC("2.1, 2.2.3.1.1", "TRN-004 (SMP/MARS is not available in TDS 7.1)");
    // An SMP header starts with SMID 0x53; MARS needs the 7.2 PRELOGIN
    // option and Transaction Descriptor header. Every client packet must
    // be a plain TDS packet of a client message type.
    login();
    query("SELECT 1", done(k_done_final));
    server.then_respond(packetize(k_pkt_tabular_result, doneproc(k_done_final)));
    drv().execute_rpc(tdsl::string_view{"SELECT 1"});
    for (const auto & m : server.messages) {
        for (const auto & p : m.packets) {
            EXPECT_NE(p.type, 0x53);
            EXPECT_TRUE(p.type == k_pkt_login7 || p.type == k_pkt_sql_batch || p.type == k_pkt_rpc)
                << "type " << int(p.type);
        }
    }
}
