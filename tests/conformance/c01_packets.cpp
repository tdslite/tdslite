/**
 * _________________________________________________
 * TDS 7.1 conformance: packets and versioning
 * (MS-TDS 1.7, 1.9, 2.2.3, 2.2.5.1 general rules, and
 *  the section 6 notes that bear on them)
 *
 * Packet header fields of every client message, how a
 * message is split into packets, how the client reads
 * server messages that span packets, byte and bit
 * order, and the 7.1 version values.
 *
 * Header checks that apply to EVERY packet (type,
 * Length, Status, Window, PacketID) run in the fake
 * server for all tests; the tests here make sure the
 * interesting cases (multi-packet messages, negotiated
 * packet sizes, boundaries) actually occur.
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#include "support/conformance.hpp"

using namespace tds71;

namespace {

    struct packets : conformance_test {};

    /**
     * A batch of exactly @p chars characters ("SELECT 'xxx...'")
     */
    std::string long_sql(std::size_t chars) {
        std::string s = "SELECT '";
        while (s.size() < chars - 1) {
            s.push_back('x');
        }
        s.push_back('\'');
        return s;
    }

    /**
     * A server packet with every header field chosen by the test
     */
    bytes server_packet(std::uint8_t type, std::uint8_t status, std::uint16_t spid,
                        std::uint8_t packetid, std::uint8_t window, const bytes & data) {
        writer w;
        w.u8(type)
            .u8(status)
            .u16be(static_cast<std::uint16_t>(data.size() + k_packet_header_size))
            .u16be(spid)
            .u8(packetid)
            .u8(window)
            .raw(data);
        return w.buf;
    }

    /**
     * COLMETADATA for one NVARCHAR(10) column with the given 5 collation bytes
     */
    bytes nvarchar_colmetadata_with_collation(const std::uint8_t (&collation) [5]) {
        writer w;
        w.u8(k_tok_colmetadata).u16le(1);
        w.u16le(0).u16le(0x0001).u8(k_NVARCHARTYPE).u16le(20);
        w.raw(bytes(collation, collation + 5));
        w.b_varchar(u"s");
        return w.buf;
    }

} // namespace

// --------------------------------------------------------------------------------
// 1.7, 1.9 Versioning, standards assignments, section 6 version notes
// --------------------------------------------------------------------------------

TEST_F(packets, login7_negotiates_tds_7_1_revision_1) {
    TDS_SPEC("1.7, 2.2.6.4, <1>, <17>, <63>", "VER-001, APXA-001");
    // "In TDS 7.x, the explicit version is negotiated as part of the
    // LOGIN7 message." 7.1 Revision 1 in network transfer format is
    // 0x01000071: bytes 01 00 00 71 on the wire.
    const auto & m = login();
    const auto l   = decode_login7(m.payload);
    EXPECT_EQ(bytes(l.tds_version, l.tds_version + 4), (bytes{0x01, 0x00, 0x00, 0x71}));
}

TEST_F(packets, both_71_loginack_version_forms_are_accepted) {
    TDS_SPEC("<63>, 2.2.7.14", "APXA-001");
    // Server-to-client form: 0x71000001 (7.1 Revision 1, bytes 71 00 00 01)
    // and 0x07010000 (7.1, bytes 07 01 00 00)
    auto try_version = [this](const std::uint8_t(&v) [4]) {
        server.then_respond(packetize(k_pkt_tabular_result, concat({loginack(v), done(k_done_final)})));
        EXPECT_EQ(drv().connect(default_params()), driver_t::e_driver_error_code::success)
            << "LOGINACK version " << hex(bytes(v, v + 4));
    };
    try_version(k_loginack_version_71_rev1);
    try_version(k_loginack_version_71);
}

TEST_F(packets, first_bytes_are_a_tds_packet_not_a_tls_handshake) {
    TDS_SPEC("1.7, 2.2.3.1.1, <5>, <6>", "VER-003, HDR-017");
    // TDS 8.0 starts with a TLS ClientHello (0x16 0x03 ...). A 7.1 client
    // starts with a TDS packet header: PRELOGIN (18) or LOGIN7 (16), and
    // never the pre-TDS7 login (2).
    login();
    ASSERT_FALSE(server.messages.empty());
    const auto t = server.messages [0].type;
    EXPECT_TRUE(t == k_pkt_prelogin || t == k_pkt_login7) << "first packet type " << int(t);
    for (const auto & m : server.messages) {
        EXPECT_NE(m.type, 0x02) << "Pre-TDS7 Login is for clients of servers before SQL Server 7.0";
    }
}

TEST_F(packets, encryption_is_negotiated_in_prelogin) {
    TDS_SPEC("1.7, 2.2.6.5", "VER-004");
    TDS_DEVIATION("DEV-PRELOGIN");
    // "In TDS 7.x, the encryption behavior ... is negotiated in the initial
    // messages exchanged by the client and the server" (PRELOGIN). A
    // client without TLS sends ENCRYPTION = ENCRYPT_NOT_SUP.
    login();
    ASSERT_FALSE(server.messages.empty());
    ASSERT_EQ(server.messages [0].type, k_pkt_prelogin);
    // PRELOGIN option list: token 0x01 (ENCRYPTION) must be present
    const bytes & p = server.messages [0].payload;
    bool has_encryption = false;
    for (std::size_t i = 0; i + 5 <= p.size() && p [i] != 0xFF; i += 5) {
        has_encryption |= (p [i] == 0x01);
    }
    EXPECT_TRUE(has_encryption);
}

TEST_F(packets, default_port_is_1433) {
    TDS_SPEC("1.9", "VER-005");
    // The connection the driver opens when no port is given goes to 1433
    // (default_params() leaves the port alone)
    login();
    EXPECT_EQ(drv().network().last_port, 1433u);
    EXPECT_EQ(wconn_params{}.port, 1433u);
}

TEST_F(packets, login7_option_flags_declare_little_endian_and_ieee_floats) {
    TDS_SPEC("2.2.6.4, <18>, <19>", "APXA-006");
    // fByteOrder = 1 is "supported only by SQL Server 7.0"; SQL Server
    // assumes fFloat = IEEE 754. A 7.1 client sends both as 0.
    const auto l = decode_login7(login().payload);
    EXPECT_EQ(l.option_flags1 & 0x01, 0) << "fByteOrder: ORDER_X86 (little-endian)";
    EXPECT_EQ(l.option_flags1 & 0x0C, 0) << "fFloat: FLOAT_IEEE_754";
}

// --------------------------------------------------------------------------------
// 2.2.3.1.1 Type
// --------------------------------------------------------------------------------

TEST_F(packets, login7_uses_packet_type_16) {
    TDS_SPEC("2.2.3.1.1", "HDR-002, HDR-004");
    login();
    ASSERT_EQ(server.messages.size(), 1u);
    EXPECT_EQ(server.messages [0].type, k_pkt_login7);
}

TEST_F(packets, sql_batch_uses_packet_type_1) {
    TDS_SPEC("2.2.3.1.1", "HDR-002, HDR-004");
    login();
    query("SELECT 1", done(k_done_final));
    EXPECT_EQ(last_request().type, k_pkt_sql_batch);
}

TEST_F(packets, rpc_uses_packet_type_3) {
    TDS_SPEC("2.2.3.1.1", "HDR-002, HDR-004");
    login();
    server.then_respond(packetize(k_pkt_tabular_result, doneproc(k_done_final)));
    auto r = drv().execute_rpc(tdsl::string_view{"SELECT 1"});
    EXPECT_TRUE(r.has_value());
    EXPECT_EQ(last_request().type, k_pkt_rpc);
}

TEST_F(packets, no_login7_on_a_logged_in_connection) {
    TDS_SPEC("2.2.3.1.1", "HDR-017");
    // "the server could disconnect the connection if the server receives a
    // message with Type equal 16 when the connection is already logged
    // in." Logging in again must use a new connection.
    login();
    login();
    ASSERT_EQ(server.messages.size(), 2u);
    EXPECT_EQ(server.connect_count, 2u) << "the second LOGIN7 went over a new connection";
    EXPECT_GE(server.disconnect_count, 1u);
}

TEST_F(packets, unexpected_server_packet_type_disconnects) {
    TDS_SPEC("2.2.3.1.1", "HDR-003 (valid but unexpected type, SHOULD)");
    TDS_DEVIATION("DEV-UNEXPECTED-TYPE");
    login();
    // A SQL batch packet (type 1) from the server is unexpected
    server.then_respond(raw_packet(k_pkt_sql_batch, k_status_eom, done(k_done_final)));
    auto r = drv().execute_query(tdsl::string_view{"SELECT 1"});
    EXPECT_FALSE(r);
    EXPECT_FALSE(server.connected);
}

TEST_F(packets, unknown_server_packet_type_disconnects) {
    TDS_SPEC("2.2.3.1.1", "HDR-003 (unknown type, SHOULD)");
    TDS_DEVIATION("DEV-UNEXPECTED-TYPE");
    login();
    // Type 5 is "Unused"
    server.then_respond(raw_packet(0x05, k_status_eom, done(k_done_final)));
    auto r = drv().execute_query(tdsl::string_view{"SELECT 1"});
    EXPECT_FALSE(r);
    EXPECT_FALSE(server.connected);
}

// --------------------------------------------------------------------------------
// 2.2.3.1.2 Status, 2.2.3.1.3 Length, 2.2.3.1.4 SPID, 2.2.3.1.6 Window
// --------------------------------------------------------------------------------

TEST_F(packets, single_packet_message_has_eom_and_exact_length) {
    TDS_SPEC("2.2.3.1.2, 2.2.3.1.3", "HDR-005, HDR-010");
    login();
    query("SELECT 1", done(k_done_final));
    const auto & m = last_request();
    ASSERT_EQ(m.packets.size(), 1u);
    EXPECT_EQ(m.packets [0].status, k_status_eom);
    // "SELECT 1" = 16 bytes of UCS-2: Length 00 18 (big-endian)
    EXPECT_EQ(m.packets [0].length, 0x18u);
    EXPECT_EQ(m.packets [0].length, m.packets [0].data.size() + k_packet_header_size);
}

TEST_F(packets, status_of_every_client_packet_is_normal_or_eom_only) {
    TDS_SPEC("2.2.3.1.2", "HDR-005, HDR-006, HDR-007, HDR-008, HDR-009");
    // tdslite offers neither cancel-by-IGNORE nor connection reset, so the
    // only status values it may send are 0x00 (more packets follow) and
    // 0x01 (EOM). In particular: IGNORE (0x02) never without EOM,
    // RESETCONNECTION (0x08) never, RESETCONNECTIONSKIPTRAN (0x10, 7.3)
    // never, unused bits always 0.
    auto p        = default_params();
    p.packet_size = 512;
    server.max_client_packet = 512;
    login(p, standard_login_response(u"512"));
    query(long_sql(1000).c_str(), done(k_done_final));
    server.then_respond(packetize(k_pkt_tabular_result, doneproc(k_done_final)));
    EXPECT_TRUE(drv().execute_rpc(sv(long_sql(600))).has_value());
    std::size_t multi = 0;
    for (const auto & m : server.messages) {
        multi += m.packets.size() > 1;
        for (std::size_t i = 0; i < m.packets.size(); i++) {
            const bool last = (i + 1 == m.packets.size());
            EXPECT_EQ(m.packets [i].status, last ? k_status_eom : k_status_normal)
                << "message type " << int(m.type) << ", packet " << i;
        }
    }
    EXPECT_GE(multi, 2u) << "the test must exercise multi-packet messages";
}

TEST_F(packets, header_is_big_endian_and_payload_little_endian) {
    TDS_SPEC("2.2.3.1.3, 2.2.5.1", "HDR-010, GRM-001");
    // Length (header) is big-endian; integers inside messages are
    // little-endian: LOGIN7's own Length field.
    const auto & m = login();
    ASSERT_EQ(m.packets.size(), 1u);
    EXPECT_EQ(m.packets [0].length, m.payload.size() + k_packet_header_size);
    reader r(m.payload);
    EXPECT_EQ(r.u32le(), m.payload.size());
    // And from the server: DONE row count 0x00000105 is 261, not 0x05010000
    auto q = query("UPDATE t", done(k_done_count, 0x105));
    EXPECT_TRUE(q);
    EXPECT_EQ(q.affected_rows, 261u);
}

TEST_F(packets, spid_is_zero_and_window_is_zero) {
    TDS_SPEC("2.2.3.1.4, 2.2.3.1.6", "HDR-013, HDR-015");
    // "The client MAY send the SPID value to the server. If the client does
    // not, then a value of 0x0000 SHOULD be sent": 0, or the SPID the
    // server sent in its response headers (packetize() uses 0x0034)
    login();
    query("SELECT 1", done(k_done_final));
    for (const auto & m : server.messages) {
        for (const auto & p : m.packets) {
            const bool after_login = &m != &server.messages.front();
            EXPECT_TRUE(p.spid == 0u || (after_login && p.spid == 0x0034u))
                << "SPID 0x" << std::hex << p.spid << ": neither 0x0000 nor the server's SPID";
            EXPECT_EQ(p.window, 0u);
        }
    }
}

TEST_F(packets, server_spid_packetid_and_window_values_are_not_validated) {
    TDS_SPEC("2.2.3.1.4, 2.2.3.1.5, 2.2.3.1.6", "HDR-013, HDR-014, HDR-015");
    // SPID is informational, PacketID "is currently ignored", Window
    // "SHOULD be ignored by the receiver". Three response packets with
    // PacketID 0, 0, 7 (no sequence), Window 0xFF and SPID 0x0035.
    login();
    const std::vector<column> cols = {bytelen_col(k_INTNTYPE, 4).named(u"n")};
    const bytes stream = concat({colmetadata(cols), row(cols, {value::of(le32(42))}),
                                 done(k_done_count, 1)});
    const std::size_t a = 5, b = 15;
    writer w;
    w.raw(server_packet(k_pkt_tabular_result, k_status_normal, 0x35, 0, 0xFF,
                        bytes(stream.begin(), stream.begin() + a)));
    w.raw(server_packet(k_pkt_tabular_result, k_status_normal, 0x35, 0, 0xFF,
                        bytes(stream.begin() + a, stream.begin() + b)));
    w.raw(server_packet(k_pkt_tabular_result, k_status_eom, 0x35, 7, 0xFF,
                        bytes(stream.begin() + b, stream.end())));
    server.then_respond(w.buf);
    auto r = drv().execute_query(tdsl::string_view{"SELECT n"}, &row_cb, this);
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows [0].fields [0], le32(42));
}

TEST_F(packets, undefined_status_bits_from_server_are_ignored) {
    TDS_SPEC("2.2.3.1.2", "HDR-009");
    login();
    // 0x01 EOM plus unused bits 0x04 and 0x80: "All other bits are not
    // used and MUST be ignored."
    server.then_respond(raw_packet(k_pkt_tabular_result, 0x85, done(k_done_count, 3)));
    auto r = drv().execute_query(tdsl::string_view{"UPDATE t SET a = 1"});
    EXPECT_TRUE(r);
    EXPECT_EQ(r.affected_rows, 3u);
}

TEST_F(packets, non_final_server_packet_with_unused_status_bits_is_not_eom) {
    TDS_SPEC("2.2.3.1.2", "HDR-005, HDR-009");
    // First packet status 0x84 (unused bits, no EOM): the client must keep
    // reading until the packet with EOM.
    login();
    const bytes stream = concat({info(0, u"first"), done(k_done_count, 2)});
    writer w;
    w.raw(raw_packet(k_pkt_tabular_result, 0x84, bytes(stream.begin(), stream.begin() + 7)));
    w.raw(raw_packet(k_pkt_tabular_result, k_status_eom, bytes(stream.begin() + 7, stream.end())));
    server.then_respond(w.buf);
    infos.clear();
    auto r = drv().execute_query(tdsl::string_view{"UPDATE t"});
    EXPECT_TRUE(r);
    EXPECT_EQ(r.affected_rows, 2u);
    EXPECT_EQ(infos.size(), 1u);
}

TEST_F(packets, response_packet_with_length_below_header_size_is_rejected) {
    TDS_SPEC("2.2.3.1, 2.2.3.1.3", "HDR-001");
    login();
    server.then_respond(raw_packet(k_pkt_tabular_result, k_status_eom, done(k_done_final), 4));
    auto r = drv().execute_query(tdsl::string_view{"SELECT 1"});
    EXPECT_FALSE(r);
    EXPECT_TRUE(r.network_error) << "an unparseable stream leaves the connection unusable";
    EXPECT_FALSE(server.connected) << "the client closes the connection (3.2.5: invalid message)";
}

// --------------------------------------------------------------------------------
// 2.2.3, 2.2.3.2 Messages split into packets (client -> server)
// --------------------------------------------------------------------------------

TEST_F(packets, large_batch_is_split_into_packets_of_the_negotiated_size) {
    TDS_SPEC("2.2.3, 2.2.3.2", "PKT-001, PKT-003 (7.3 rule, checked anyway), HDR-016");
    // The login response leaves the packet size at 4096: a 6000-char
    // batch (12000 bytes of UCS-2) needs three packets.
    login();
    query(long_sql(6000).c_str(), done(k_done_final));
    const auto & m = last_request();
    ASSERT_EQ(m.packets.size(), 3u);
    for (std::size_t i = 0; i < m.packets.size(); i++) {
        const bool last = (i + 1 == m.packets.size());
        EXPECT_EQ(m.packets [i].status & k_status_eom, last ? k_status_eom : 0)
            << "EOM MUST be 0 in all but the last packet (2.2.3.2)";
        EXPECT_LE(m.packets [i].length, k_default_packet_size);
        if (not last) {
            EXPECT_EQ(m.packets [i].length, k_default_packet_size)
                << "non-final packets are full (required from 7.3, done here anyway)";
        }
    }
    EXPECT_EQ(decode_sqlbatch_71(m.payload).size(), 6000u);
}

TEST_F(packets, message_of_exactly_the_maximum_packet_data_size_is_one_packet) {
    TDS_SPEC("2.2.3.2", "HDR-016");
    // "a message that spans more than one packet only occurs if the data to
    // be sent exceeds the maximum packet data size, which is computed as
    // (negotiated packet size - 8 bytes)". 2044 chars = 4088 bytes.
    login();
    query(long_sql(2044).c_str(), done(k_done_final));
    ASSERT_EQ(last_request().packets.size(), 1u);
    EXPECT_EQ(last_request().packets [0].length, k_default_packet_size);
    EXPECT_EQ(last_request().packets [0].status, k_status_eom);
    // One character more: 4096 + a packet of 8 + 2 bytes
    query(long_sql(2045).c_str(), done(k_done_final));
    const auto & m = last_request();
    ASSERT_EQ(m.packets.size(), 2u);
    EXPECT_EQ(m.packets [0].length, k_default_packet_size);
    EXPECT_EQ(m.packets [0].status, k_status_normal);
    EXPECT_EQ(m.packets [1].length, 10u);
    EXPECT_EQ(m.packets [1].status, k_status_eom);
}

TEST_F(packets, packet_id_increments_within_a_message) {
    TDS_SPEC("2.2.3.2, 2.2.3.1.5, <7>", "HDR-014, HDR-016, APXA-003, APXB-008");
    TDS_DEVIATION("DEV-PACKETID");
    login();
    query(long_sql(6000).c_str(), done(k_done_final));
    const auto & m = last_request();
    ASSERT_GT(m.packets.size(), 1u);
    // <7>: the first PacketID is 0 or 1
    EXPECT_LE(m.packets [0].packetid, 1u);
    for (std::size_t i = 1; i < m.packets.size(); i++) {
        EXPECT_EQ(m.packets [i].packetid,
                  static_cast<std::uint8_t>(m.packets [i - 1].packetid + 1));
    }
}

struct packets_big_buffer : packets {
    packets_big_buffer() {
        buffer_size = 150000;
    }
};

TEST_F(packets_big_buffer, packet_id_wraps_modulo_256) {
    TDS_SPEC("2.2.3.1.5", "HDR-014");
    TDS_DEVIATION("DEV-PACKETID");
    // 260 packets of 512 bytes: PacketID goes ..., 255, 0, 1, ...
    auto p        = default_params();
    p.packet_size = 512;
    server.max_client_packet = 512;
    login(p, standard_login_response(u"512"));
    query(long_sql(260 * 252).c_str(), done(k_done_final));
    const auto & m = last_request();
    ASSERT_GE(m.packets.size(), 258u);
    for (std::size_t i = 1; i < m.packets.size(); i++) {
        ASSERT_EQ(m.packets [i].packetid, static_cast<std::uint8_t>(m.packets [i - 1].packetid + 1))
            << "packet " << i;
    }
}

TEST_F(packets, envchange_packet_size_applies_from_the_next_message) {
    TDS_SPEC("2.2.3, 2.2.7.9", "PKT-002");
    login(default_params(), standard_login_response(u"1024"));
    server.max_client_packet = 1024;
    query(long_sql(1500).c_str(), done(k_done_final));
    const auto & m = last_request();
    // 3000 bytes of text in packets of at most 1024 bytes
    ASSERT_EQ(m.packets.size(), 3u);
    EXPECT_EQ(m.packets [0].length, 1024u);
    EXPECT_EQ(m.packets [1].length, 1024u);
}

TEST_F(packets, larger_negotiated_packet_size_is_used) {
    TDS_SPEC("2.2.3, 2.2.7.9", "PKT-002");
    auto p        = default_params();
    p.packet_size = 8192;
    login(p, standard_login_response(u"8192"));
    server.max_client_packet = 8192;
    query(long_sql(6000).c_str(), done(k_done_final));
    EXPECT_EQ(last_request().packets.size(), 2u) << "12000 bytes fit in two 8192-byte packets";
}

TEST_F(packets, odd_negotiated_packet_size_splits_inside_a_character) {
    TDS_SPEC("2.2.3, 2.2.3.2", "PKT-002, HDR-016");
    // Packets are byte-oriented: with 1023-byte packets (1015 data bytes)
    // a UCS-2 code unit straddles each boundary, and the message still
    // reassembles to the exact text.
    login(default_params(), standard_login_response(u"1023"));
    server.max_client_packet = 1023;
    const std::string sql    = long_sql(1500);
    query(sql.c_str(), done(k_done_final));
    const auto & m = last_request();
    ASSERT_EQ(m.packets.size(), 3u);
    EXPECT_EQ(m.packets [0].length, 1023u);
    EXPECT_EQ(m.packets [1].length, 1023u);
    EXPECT_EQ(narrow(decode_sqlbatch_71(m.payload)), sql);
}

TEST_F(packets, login7_is_split_when_larger_than_the_requested_packet_size) {
    TDS_SPEC("2.2.3, 2.2.3.1.3, 2.2.6.4", "PKT-001, PKT-002, HDR-011");
    auto p        = default_params();
    p.packet_size = 512;
    // 7 strings of up to 128 characters: well over 512 bytes
    const std::string s128(128, 'q');
    p.app_name    = sv(s128);
    p.client_name = p.app_name;
    p.db_name     = p.app_name;
    server.max_client_packet = 512;
    const auto & m           = login(p, standard_login_response(u"512"));
    EXPECT_GT(m.packets.size(), 1u);
    for (const auto & pk : m.packets) {
        EXPECT_LE(pk.length, 512u) << "the requested size is the maximum before the server answers";
    }
    const auto l = decode_login7(m.payload);
    EXPECT_EQ(l.length, m.payload.size());
}

TEST_F(packets, requested_packet_size_defaults_to_4096) {
    TDS_SPEC("2.2.3.1.3, 2.2.6.4", "HDR-011");
    conn_params p = default_params();
    p.packet_size = conn_params{}.packet_size; // whatever the API default is
    const auto l  = decode_login7(login(p).payload);
    EXPECT_GE(l.packet_size, k_min_packet_size);
    EXPECT_LE(l.packet_size, k_max_packet_size);
    EXPECT_EQ(l.packet_size, k_default_packet_size) << "\"The default value is 4,096 bytes.\"";
}

TEST_F(packets, negotiated_packet_size_above_32767_is_not_used) {
    TDS_SPEC("2.2.3.1.3, 2.2.7.9", "HDR-011");
    // The server cannot grant a size the protocol does not allow: the
    // client keeps sending packets of at most 32767 bytes (here: keeps
    // the 4096 it asked for).
    login(default_params(), standard_login_response(u"40000"));
    query(long_sql(6000).c_str(), done(k_done_final));
    for (const auto & p : last_request().packets) {
        EXPECT_LE(p.length, k_max_packet_size);
        EXPECT_LE(p.length, k_default_packet_size);
    }
}

TEST_F(packets, each_packet_is_written_as_one_unit) {
    TDS_SPEC("2.2.3", "PKT-004");
    // "A packet is the unit written or read at one time." Every write the
    // client makes is exactly one packet: its header's Length equals the
    // size of the write. (The fake server records a violation otherwise.)
    auto p        = default_params();
    p.packet_size = 512;
    server.max_client_packet = 512;
    login(p, standard_login_response(u"512"));
    query(long_sql(2000).c_str(), done(k_done_final));
    std::size_t n = 0;
    for (const auto & m : server.messages) {
        for (const auto & pk : m.packets) {
            EXPECT_EQ(pk.length, pk.data.size() + k_packet_header_size);
            n++;
        }
    }
    EXPECT_GT(n, 8u);
    for (const auto & v : server.violations) {
        // PacketID (DEV-PACKETID) is reported by TearDown; anything else
        // here is a framing error
        EXPECT_FALSE(v.deviation.empty()) << v.text;
    }
}

// --------------------------------------------------------------------------------
// 2.2.3, 2.2.3.2 Messages split into packets (server -> client)
// --------------------------------------------------------------------------------

TEST_F(packets, response_spanning_many_packets_is_reassembled) {
    TDS_SPEC("2.2.3, 2.2.3.1.3, 2.2.3.2", "PKT-001, HDR-005, HDR-010, HDR-016");
    login();
    const std::vector<column> cols = {bytelen_col(k_INTNTYPE, 4).named(u"n")};
    bytes stream                   = colmetadata(cols);
    for (std::uint32_t i = 0; i < 200; i++) {
        stream = concat({stream, row(cols, {value::of(le32(i))})});
    }
    stream = concat({stream, done(k_done_count, 200)});
    // Tiny packets: every token straddles packet boundaries
    server.then_respond(packetize(k_pkt_tabular_result, stream, 512));
    auto r = drv().execute_query(tdsl::string_view{"SELECT n"}, &row_cb, this);
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 200u);
    EXPECT_EQ(rows [199].fields [0], le32(199));
    EXPECT_EQ(r.affected_rows, 200u);
}

TEST_F(packets, short_final_server_packet_is_accepted) {
    TDS_SPEC("2.2.3.1.3", "HDR-011 (the 512 minimum bounds the packet size, not every packet)");
    login();
    // A 17-byte packet: header + one DONE token
    server.then_respond(raw_packet(k_pkt_tabular_result, k_status_eom, done(k_done_count, 1)));
    auto r = drv().execute_query(tdsl::string_view{"UPDATE t"});
    EXPECT_TRUE(r);
    EXPECT_EQ(r.affected_rows, 1u);
}

TEST_F(packets, response_delivered_one_byte_at_a_time) {
    TDS_SPEC("2.2.3", "PKT-004 (the receiver reads the header to see how much more data there is)");
    login();
    server.max_read = 1;
    const std::vector<column> cols = {ushort_col(k_NVARCHARTYPE, 20).named(u"s")};
    auto r = query("SELECT s", concat({colmetadata(cols), row(cols, {value::of(utf16(u"hello"))}),
                                       done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows [0].fields [0], utf16(u"hello"));
}

// --------------------------------------------------------------------------------
// 2.2.5.1 General rules: byte order, reserved bits, UCS-2, bit order
// --------------------------------------------------------------------------------

TEST_F(packets, reserved_bits_are_sent_as_zero_and_ignored_on_receipt) {
    TDS_SPEC("2.2.5.1, 2.2.5.1.2", "GRM-004");
    // Sent: the LOGIN7 byte that is reserved in 7.1 (OptionFlags3 only
    // exists from 7.2) is 0x00.
    const auto & m = login();
    ASSERT_GT(m.payload.size(), 27u);
    EXPECT_EQ(m.payload [27], 0x00);
    // Received: the collation's FRESERVEDBIT (byte 3, bit 3) is set; the
    // column still parses.
    const std::uint8_t collation [5] = {0x09, 0x04, 0xD0, 0x08, 0x34};
    const std::vector<column> cols   = {ushort_col(k_NVARCHARTYPE, 20).named(u"s")};
    auto r = query("SELECT s", concat({nvarchar_colmetadata_with_collation(collation),
                                       row(cols, {value::of(utf16(u"ok"))}), done(k_done_count, 1)}));
    EXPECT_TRUE(r);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows [0].fields [0], utf16(u"ok"));
}

TEST_F(packets, ucs2_surrogate_pairs_pass_through_unchanged) {
    TDS_SPEC("2.2.5.1, 2.2", "GRM-005");
    // U+1F600 is D83D DE00 in UTF-16: two UCS-2 code units, sent and
    // received as they are.
    login();
    const std::u16string smile = u"\U0001F600";
    const std::vector<column> cols = {ushort_col(k_NVARCHARTYPE, 20).named(u"s")};
    server.then_respond(packetize(k_pkt_tabular_result,
                                  concat({colmetadata(cols), row(cols, {value::of(utf16(smile))}),
                                          done(k_done_count, 1)})));
    const char16_t sql [] = u"SELECT N'\U0001F600'";
    auto r = drv().execute_query(tdsl::wstring_view{sql}, &row_cb, this);
    EXPECT_TRUE(r);
    EXPECT_EQ(decode_sqlbatch_71(last_request().payload), u"SELECT N'\U0001F600'");
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows [0].fields [0], (bytes{0x3D, 0xD8, 0x00, 0xDE}));
}

TEST_F(packets, sixteen_bit_flags_are_little_endian_lsb_first) {
    TDS_SPEC("2.2.5.1.1", "GRM-006");
    // DONE Status is a 16-bit flag field: F7..F0 in the first byte, F15..F8
    // in the second. DONE_COUNT (0x0010) is bit 4 of byte 0; DONE_SRVERROR
    // (0x0100) is bit 0 of byte 1.
    login();
    auto a = query("UPDATE t", done(k_done_count, 4));
    EXPECT_TRUE(a);
    EXPECT_EQ(a.affected_rows, 4u);
    EXPECT_FALSE(a.status.srverror());
    auto b = query("UPDATE t", concat({error(50000, u"severe", 16), done(k_done_srverror, 4)}));
    EXPECT_FALSE(b);
    EXPECT_TRUE(b.status.srverror()) << "bytes 00 01 are DONE_SRVERROR";
    EXPECT_NE(b.affected_rows, 4u) << "bytes 00 01 do not include DONE_COUNT";
}

// --------------------------------------------------------------------------------
// Section 6 notes with 7.1 impact on the token stream
// --------------------------------------------------------------------------------

TEST_F(packets, done_row_count_is_a_long_for_71_clients) {
    TDS_SPEC("<44>, 2.2.7.6", "APXA-002");
    // "If the client TDS level is 7.0 or 7.1, DoneRowCount is always LONG."
    // FD 10 00 C1 00 05 00 00 00, then the next token at byte 9.
    login();
    const bytes first = {0xFD, 0x11, 0x00, 0xC1, 0x00, 0x05, 0x00, 0x00, 0x00};
    auto r            = query("UPDATE a; UPDATE b", concat({first, done(k_done_count, 7)}));
    EXPECT_TRUE(r);
    EXPECT_EQ(r.affected_rows, 7u) << "the second DONE starts right after a 4-byte row count";
}

TEST_F(packets, severity_0_is_informational_and_11_is_an_error) {
    TDS_SPEC("<49>, <50>, 2.2.7.10, 2.2.7.13", "APXA-007");
    // SQL Server returns severity 10 as 0; errors have severity 11 or more
    // ("A class of less than 10 indicates an informational message"). The
    // request outcome follows DONE, so check how the client classifies
    // each message it hands to the application.
    struct seen_t {
        std::vector<std::pair<std::uint32_t, bool>> v; // number, is_error()
        static void cb(void * self, const tdsl::tds_info_token & t) noexcept {
            static_cast<seen_t *>(self)->v.emplace_back(t.number, t.is_error());
        }
    } seen;
    login();
    drv().set_info_callback(&seen_t::cb, &seen);
    auto ok = query("PRINT 'x'", concat({info(0, u"x", 0), done(k_done_final)}));
    EXPECT_TRUE(ok) << "an INFO with class 0 is not an error";
    auto bad = query("SELECT * FROM nope", concat({error(208, u"Invalid object name", 11),
                                                    done(k_done_error)}));
    EXPECT_FALSE(bad);
    ASSERT_EQ(seen.v.size(), 2u);
    EXPECT_EQ(seen.v [0], std::make_pair(0u, false)) << "class 0: informational";
    EXPECT_EQ(seen.v [1], std::make_pair(208u, true)) << "class 11: an error";
}
