/**
 * _________________________________________________
 * TDS 7.1 conformance: harness self-tests
 *
 * The harness's decoders and builders are checked
 * against the byte-exact examples in MS-TDS section 4,
 * so a conformance verdict never rests on a decoder bug.
 *
 * Section 4's examples are TDS 7.2 messages; where the
 * 7.1 layout differs (ALL_HEADERS, LOGIN7's 94-byte
 * fixed part) the test notes it.
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#include "support/conformance.hpp"

using namespace tds71;

namespace {

    /**
     * Split a raw packet into header fields and data
     */
    struct parsed_packet {
        std::uint8_t type, status;
        std::uint16_t length;
        bytes data;
    };

    parsed_packet parse(const bytes & pkt) {
        reader r(pkt);
        parsed_packet p;
        p.type   = r.u8();
        p.status = r.u8();
        p.length = r.u16be();
        r.u16be(); // SPID
        r.u8();    // PacketID
        r.u8();    // Window
        p.data   = r.take(r.remaining());
        return p;
    }

    // MS-TDS 4.2 Login Request (a TDS 7.2 LOGIN7, 144 bytes with header)
    const bytes k_example_4_2 = {
        0x10, 0x01, 0x00, 0x90, 0x00, 0x00, 0x01, 0x00, 0x88, 0x00, 0x00, 0x00, 0x02, 0x00, 0x09,
        0x72, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0xE0, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x09, 0x04, 0x00, 0x00, 0x5E,
        0x00, 0x08, 0x00, 0x6E, 0x00, 0x02, 0x00, 0x72, 0x00, 0x00, 0x00, 0x72, 0x00, 0x07, 0x00,
        0x80, 0x00, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0x80, 0x00, 0x04, 0x00, 0x88, 0x00, 0x00,
        0x00, 0x88, 0x00, 0x00, 0x00, 0x00, 0x50, 0x8B, 0xE2, 0xB7, 0x8F, 0x88, 0x00, 0x00, 0x00,
        0x88, 0x00, 0x00, 0x00, 0x88, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x73, 0x00, 0x6B,
        0x00, 0x6F, 0x00, 0x73, 0x00, 0x74, 0x00, 0x6F, 0x00, 0x76, 0x00, 0x31, 0x00, 0x73, 0x00,
        0x61, 0x00, 0x4F, 0x00, 0x53, 0x00, 0x51, 0x00, 0x4C, 0x00, 0x2D, 0x00, 0x33, 0x00, 0x32,
        0x00, 0x4F, 0x00, 0x44, 0x00, 0x42, 0x00, 0x43, 0x00};

    // MS-TDS 4.8 RPC Client Request (TDS 7.2+: starts with ALL_HEADERS)
    const bytes k_example_4_8 = {0x03, 0x01, 0x00, 0x2F, 0x00, 0x00, 0x01, 0x00, 0x16, 0x00,
                                 0x00, 0x00, 0x12, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
                                 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
                                 0x04, 0x00, 0x66, 0x00, 0x6F, 0x00, 0x6F, 0x00, 0x33, 0x00,
                                 0x00, 0x00, 0x00, 0x02, 0x26, 0x02, 0x00};

} // namespace

TEST(harness_selftest, example_4_2_packet_header) {
    TDS_SPEC("4.2, 2.2.3.1", "SELFTEST");
    const auto p = parse(k_example_4_2);
    EXPECT_EQ(p.type, k_pkt_login7);
    EXPECT_EQ(p.status, k_status_eom);
    EXPECT_EQ(p.length, k_example_4_2.size());
}

TEST(harness_selftest, example_4_2_login7_decodes) {
    TDS_SPEC("4.2, 2.2.6.4", "SELFTEST");
    const auto l = decode_login7(parse(k_example_4_2).data);
    EXPECT_EQ(l.length, 0x88u);
    EXPECT_EQ(bytes(l.tds_version, l.tds_version + 4), (bytes{0x02, 0x00, 0x09, 0x72}))
        << "the example is a TDS 7.2 login";
    EXPECT_EQ(l.packet_size, 4096u);
    EXPECT_EQ(l.option_flags1, 0xE0);
    EXPECT_EQ(l.option_flags2, 0x03);
    EXPECT_EQ(l.host, u"skostov1");
    EXPECT_EQ(l.user, u"sa");
    EXPECT_EQ(l.pass, u"");
    EXPECT_EQ(l.app, u"OSQL-32");
    EXPECT_EQ(l.library, u"ODBC");
    EXPECT_EQ(l.db, u"");
    EXPECT_EQ(bytes(l.client_id, l.client_id + 6), (bytes{0x00, 0x50, 0x8B, 0xE2, 0xB7, 0x8F}));
    // A 7.2 login: the fixed part is 94 bytes (ibChangePassword and
    // cbSSPILong follow ibAtchDBFile). A 7.1 login has 86.
    EXPECT_EQ(l.host_name.ib, 0x5Eu);
}

TEST(harness_selftest, example_4_8_rpc_decodes_after_all_headers) {
    TDS_SPEC("4.8, 2.2.6.6", "SELFTEST");
    const auto p = parse(k_example_4_8);
    EXPECT_EQ(p.type, k_pkt_rpc);
    EXPECT_EQ(p.length, k_example_4_8.size());
    // The 7.1 form of this request is the payload without the 22-byte
    // ALL_HEADERS block (2.2.5.3: introduced in TDS 7.2)
    reader r(p.data);
    ASSERT_EQ(r.u32le(), 22u) << "ALL_HEADERS TotalLength";
    const bytes rpc71(p.data.begin() + 22, p.data.end());
    const auto req = decode_rpc_71(rpc71);
    ASSERT_EQ(req.batches.size(), 1u);
    EXPECT_FALSE(req.batches [0].by_id);
    EXPECT_EQ(req.batches [0].proc_name, u"foo3");
    EXPECT_EQ(req.batches [0].option_flags, 0u);
    ASSERT_EQ(req.batches [0].params.size(), 1u);
    const auto & prm = req.batches [0].params [0];
    EXPECT_EQ(prm.name, u"");
    EXPECT_EQ(prm.status, k_param_default_value);
    EXPECT_EQ(prm.type, k_INTNTYPE);
    EXPECT_EQ(prm.maxlen, 2u);
    EXPECT_TRUE(prm.is_null);
}

TEST(harness_selftest, password_obfuscation_round_trips) {
    TDS_SPEC("2.2.6.4", "SELFTEST LGN-051");
    // "sa" in UCS-2: 73 00 61 00 -> 92 A5 B3 A5
    const bytes clear = {0x73, 0x00, 0x61, 0x00};
    bytes obf;
    for (auto b : clear) {
        obf.push_back(obfuscate(b));
    }
    EXPECT_EQ(obf, (bytes{0x92, 0xA5, 0xB3, 0xA5}));
    for (unsigned v = 0; v < 256; v++) {
        EXPECT_EQ(deobfuscate(obfuscate(static_cast<std::uint8_t>(v))), v);
    }
}

TEST(harness_selftest, packetize_splits_and_numbers_packets) {
    TDS_SPEC("2.2.3", "SELFTEST");
    const bytes payload(1000, 0x42);
    const bytes out = packetize(k_pkt_tabular_result, payload, 512);
    // 504 data bytes per packet: 504 + 496
    ASSERT_EQ(out.size(), 1000u + 2 * k_packet_header_size);
    EXPECT_EQ(out [0], k_pkt_tabular_result);
    EXPECT_EQ(out [1], k_status_normal);
    EXPECT_EQ((out [2] << 8) | out [3], 512);
    EXPECT_EQ(out [6], 1);
    EXPECT_EQ(out [512 + 1], k_status_eom);
    EXPECT_EQ((out [512 + 2] << 8) | out [512 + 3], 496 + 8);
    EXPECT_EQ(out [512 + 6], 2);
}

TEST(harness_selftest, done_token_is_9_bytes_in_71) {
    TDS_SPEC("2.2.7.6, <44>", "SELFTEST");
    EXPECT_EQ(done(k_done_count, 0x01020304, 0xC1),
              (bytes{0xFD, 0x10, 0x00, 0xC1, 0x00, 0x04, 0x03, 0x02, 0x01}));
}

TEST(harness_selftest, fake_server_flags_a_bad_header) {
    TDS_SPEC("2.2.3.1", "SELFTEST");
    fake_server s;
    s.on_connect();
    // Length says 20 but the packet is 10 bytes; Window is non-zero
    const bytes bad = {0x01, 0x01, 0x00, 0x14, 0x00, 0x00, 0x01, 0x07, 'x', 0x00};
    s.on_packet(bad.data(), bad.size());
    ASSERT_EQ(s.violations.size(), 2u);
    EXPECT_NE(s.violations [0].text.find("2.2.3.1.3"), std::string::npos);
    EXPECT_NE(s.violations [1].text.find("2.2.3.1.6"), std::string::npos);
}

TEST(harness_selftest, fake_server_flags_a_request_before_the_response_is_read) {
    TDS_SPEC("3.2.5.8", "SELFTEST");
    fake_server s;
    s.on_connect();
    s.then_respond(packetize(k_pkt_tabular_result, done(k_done_final)));
    const bytes req = {0x01, 0x01, 0x00, 0x0A, 0x00, 0x00, 0x01, 0x00, 'x', 0x00};
    s.on_packet(req.data(), req.size());
    EXPECT_TRUE(s.violations.empty());
    s.on_packet(req.data(), req.size()); // the response was never read
    ASSERT_EQ(s.violations.size(), 1u);
    EXPECT_NE(s.violations [0].text.find("3.2.5.8"), std::string::npos);
}
