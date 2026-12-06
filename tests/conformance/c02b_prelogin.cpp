/**
 * _________________________________________________
 * TDS 7.1 conformance: PRELOGIN (MS-TDS 2.2.6.5, 3.2.4)
 *
 * tdslite sends no PRELOGIN (DEV-PRELOGIN): it opens with
 * LOGIN7. These tests are written as the spec requires
 * all the same, so that they become the conformance
 * suite for PRELOGIN once it is implemented. Until then
 * each is skipped as DEV-PRELOGIN, and fails in strict
 * mode because the first message is not a PRELOGIN.
 *
 * The client modelled here does not encrypt TDS 7.x
 * connections (tdslite's TLS is TDS 8.0 strict mode),
 * so it has to announce ENCRYPT_NOT_SUP.
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#include "support/conformance.hpp"

#include <map>

using namespace tds71;

namespace {

    // 2.2.6.5 PL_OPTION_TOKEN values
    constexpr std::uint8_t k_pl_version         = 0x00;
    constexpr std::uint8_t k_pl_encryption      = 0x01;
    constexpr std::uint8_t k_pl_instopt         = 0x02;
    constexpr std::uint8_t k_pl_threadid        = 0x03;
    constexpr std::uint8_t k_pl_mars            = 0x04;
    constexpr std::uint8_t k_pl_fedauthrequired = 0x06;
    constexpr std::uint8_t k_pl_nonceopt        = 0x07;
    constexpr std::uint8_t k_pl_terminator      = 0xFF;

    // 2.2.6.5 Encryption values
    constexpr std::uint8_t k_encrypt_off     = 0x00;
    constexpr std::uint8_t k_encrypt_on      = 0x01;
    constexpr std::uint8_t k_encrypt_not_sup = 0x02;
    constexpr std::uint8_t k_encrypt_req     = 0x03;

    struct pl_option {
        std::uint8_t token;
        std::uint16_t offset, length;
        bytes data;
    };

    /**
     * Decode a PRELOGIN option table: (token BYTE, offset USHORT BE,
     * length USHORT BE)* terminated by 0xFF, offsets relative to the
     * start of the payload. Throws std::runtime_error on a malformed one.
     */
    std::vector<pl_option> decode_prelogin(const bytes & p) {
        std::vector<pl_option> out;
        std::size_t i = 0;
        for (;;) {
            if (i >= p.size()) {
                throw std::runtime_error("option table has no TERMINATOR");
            }
            if (p [i] == k_pl_terminator) {
                i++;
                break;
            }
            if (i + 5 > p.size()) {
                throw std::runtime_error("truncated option");
            }
            pl_option o;
            o.token  = p [i];
            o.offset = static_cast<std::uint16_t>((p [i + 1] << 8) | p [i + 2]);
            o.length = static_cast<std::uint16_t>((p [i + 3] << 8) | p [i + 4]);
            out.push_back(o);
            i += 5;
        }
        const std::size_t table_end = i;
        for (auto & o : out) {
            if (o.length && (o.offset < table_end || o.offset + o.length > p.size())) {
                throw std::runtime_error("option " + std::to_string(o.token) +
                                         " data lies outside the data area");
            }
            o.data.assign(p.begin() + o.offset, p.begin() + o.offset + o.length);
        }
        return out;
    }

    const pl_option * find(const std::vector<pl_option> & v, std::uint8_t token) {
        for (const auto & o : v) {
            if (o.token == token) {
                return &o;
            }
        }
        return nullptr;
    }

    /**
     * Build a PRELOGIN response (the server's PRELOGIN structure, sent in a
     * tabular result 0x04 message). @p data_order lists the tokens in the
     * order their data is laid out; by default the table order.
     */
    bytes prelogin_response(const std::vector<std::pair<std::uint8_t, bytes>> & options,
                            std::vector<std::uint8_t> data_order = {}) {
        if (data_order.empty()) {
            for (const auto & o : options) {
                data_order.push_back(o.first);
            }
        }
        std::map<std::uint8_t, std::uint16_t> off;
        std::uint16_t pos = static_cast<std::uint16_t>(options.size() * 5 + 1);
        bytes data;
        for (auto t : data_order) {
            for (const auto & o : options) {
                if (o.first == t) {
                    off [t] = pos;
                    data.insert(data.end(), o.second.begin(), o.second.end());
                    pos = static_cast<std::uint16_t>(pos + o.second.size());
                }
            }
        }
        writer w;
        for (const auto & o : options) {
            w.u8(o.first).u16be(off [o.first]).u16be(static_cast<std::uint16_t>(o.second.size()));
        }
        w.u8(k_pl_terminator).raw(data);
        return w.buf;
    }

    // A SQL Server 2000 SP1 style response: version 8.0.384, no
    // encryption, instance matches, no MARS
    std::vector<std::pair<std::uint8_t, bytes>> plain_server_options() {
        return {{k_pl_version, {0x08, 0x00, 0x01, 0x80, 0x00, 0x00}},
                {k_pl_encryption, {k_encrypt_not_sup}},
                {k_pl_instopt, {0x00}}};
    }

    struct prelogin : conformance_test {
        /**
         * Connect with a scripted PRELOGIN response followed by a
         * successful login response
         */
        driver_t::e_driver_error_code connect_with(const bytes & prelogin_payload) {
            server.then_respond(packetize(k_pkt_tabular_result, prelogin_payload));
            server.then_respond(packetize(k_pkt_tabular_result, standard_login_response()));
            return drv().connect(default_params());
        }

        /**
         * The client's PRELOGIN: the first message on the connection
         */
        const client_message & first_message() {
            connect_with(prelogin_response(plain_server_options()));
            if (server.messages.empty()) {
                static const client_message none{};
                ADD_FAILURE() << "the client sent nothing";
                return none;
            }
            return server.messages [0];
        }

        std::vector<pl_option> client_options() {
            const auto & m = first_message();
            EXPECT_EQ(m.type, k_pkt_prelogin) << "the first message is not a PRELOGIN";
            if (m.type != k_pkt_prelogin) {
                return {};
            }
            return decode_prelogin(m.payload);
        }

        /**
         * True if a LOGIN7 was sent on the connection
         */
        bool sent_login7() const {
            for (const auto & m : server.messages) {
                if (m.type == k_pkt_login7) {
                    return true;
                }
            }
            return false;
        }

        /**
         * A PRELOGIN response that must stop the login: the client sends no
         * LOGIN7, closes the connection and reports the failure.
         */
        void expect_login_abandoned(const bytes & prelogin_payload, const char * why) {
            EXPECT_NE(connect_with(prelogin_payload), driver_t::e_driver_error_code::success)
                << why;
            ASSERT_FALSE(server.messages.empty());
            EXPECT_EQ(server.messages [0].type, k_pkt_prelogin);
            EXPECT_FALSE(sent_login7()) << why << ": no LOGIN7 may follow";
            EXPECT_FALSE(server.connected) << why << ": the connection is closed";
        }
    };

} // namespace

// --------------------------------------------------------------------------------
// Harness self-test: the PRELOGIN decoder against MS-TDS 4.1
// --------------------------------------------------------------------------------

TEST(prelogin_selftest, example_4_1_decodes) {
    TDS_SPEC("4.1, 2.2.6.5", "SELFTEST");
    // The example's payload (after the 8-byte header 12 01 00 2F ...)
    const bytes payload = {0x00, 0x00, 0x1A, 0x00, 0x06, 0x01, 0x00, 0x20, 0x00, 0x01,
                           0x02, 0x00, 0x21, 0x00, 0x01, 0x03, 0x00, 0x22, 0x00, 0x04,
                           0x04, 0x00, 0x26, 0x00, 0x01, 0xFF, 0x09, 0x00, 0x00, 0x00,
                           0x00, 0x00, 0x01, 0x00, 0xB8, 0x0D, 0x00, 0x00, 0x01};
    const auto o = decode_prelogin(payload);
    ASSERT_EQ(o.size(), 5u);
    EXPECT_EQ(o [0].token, k_pl_version);
    EXPECT_EQ(o [0].data, (bytes{0x09, 0x00, 0x00, 0x00, 0x00, 0x00}));
    EXPECT_EQ(o [1].data, (bytes{k_encrypt_on}));
    EXPECT_EQ(o [2].data, (bytes{0x00})) << "INSTOPT: empty instance name";
    EXPECT_EQ(o [3].data, (bytes{0xB8, 0x0D, 0x00, 0x00}));
    EXPECT_EQ(o [4].data, (bytes{0x01})) << "MARS on";
    // ... and the response builder produces what the decoder reads back
    const auto r = decode_prelogin(prelogin_response(plain_server_options(),
                                                     {k_pl_instopt, k_pl_version, k_pl_encryption}));
    ASSERT_EQ(r.size(), 3u);
    EXPECT_EQ(r [0].data, plain_server_options() [0].second);
    EXPECT_EQ(r [2].data, (bytes{0x00}));
    EXPECT_THROW(decode_prelogin({0x00, 0x00, 0x06, 0x00, 0x06}), std::runtime_error)
        << "no TERMINATOR";
}

// --------------------------------------------------------------------------------
// The client's PRELOGIN message
// --------------------------------------------------------------------------------

TEST_F(prelogin, prelogin_is_the_first_message) {
    TDS_SPEC("3.2.4, 2.2.6.5", "STM-007, PRL-001, PRL-015");
    TDS_DEVIATION("DEV-PRELOGIN");
    const auto & m = first_message();
    ASSERT_EQ(m.type, k_pkt_prelogin) << "the client MUST send PRELOGIN on Connection Open (3.2.4)";
    ASSERT_FALSE(m.payload.empty());
    EXPECT_NE(m.payload [0], 0x16)
        << "in TDS 7.x the first PRELOGIN carries the option table, never a raw TLS record";
    EXPECT_TRUE(m.packets.back().status & k_status_eom);
}

TEST_F(prelogin, option_table_is_well_formed) {
    TDS_SPEC("2.2.6.5", "PRL-003, PRL-004, PRL-006, PRL-024");
    TDS_DEVIATION("DEV-PRELOGIN");
    // decode_prelogin() checks the 5-byte entries, the TERMINATOR, and
    // that every big-endian (offset, length) lies in the data area
    // after the table
    const auto & m = first_message();
    ASSERT_EQ(m.type, k_pkt_prelogin);
    std::vector<pl_option> opts;
    ASSERT_NO_THROW(opts = decode_prelogin(m.payload));
    std::map<std::uint8_t, int> seen;
    for (const auto & o : opts) {
        EXPECT_EQ(++seen [o.token], 1) << "option " << +o.token << " sent twice";
    }
}

TEST_F(prelogin, version_is_the_first_option) {
    TDS_SPEC("2.2.6.5", "PRL-005, PRL-007");
    TDS_DEVIATION("DEV-PRELOGIN");
    const auto opts = client_options();
    ASSERT_FALSE(opts.empty());
    EXPECT_EQ(opts [0].token, k_pl_version)
        << "VERSION MUST be the first token (the server closes the connection otherwise)";
    EXPECT_EQ(opts [0].length, 6u) << "UL_VERSION (4 bytes) + US_SUBBUILD (2 bytes)";
}

TEST_F(prelogin, encryption_option_announces_no_encryption) {
    TDS_SPEC("2.2.6.5", "PRL-009, PRL-010, PRL-011, PRL-013");
    TDS_DEVIATION("DEV-PRELOGIN");
    // A client that cannot encrypt a TDS 7.x connection has to send
    // ENCRYPT_NOT_SUP: with ENCRYPT_OFF the server may answer
    // "encrypt the login packet", which it could not honour.
    const auto opts = client_options();
    const auto * e  = find(opts, k_pl_encryption);
    ASSERT_NE(e, nullptr) << "no ENCRYPTION option";
    ASSERT_EQ(e->length, 1u) << "B_FENCRYPTION is one byte";
    EXPECT_EQ(e->data [0], k_encrypt_not_sup);
    EXPECT_NE(e->data [0], k_encrypt_req) << "ENCRYPT_REQ is not a client value";
    EXPECT_EQ(e->data [0] & 0x80, 0) << "ENCRYPT_CLIENT_CERT with ENCRYPT_NOT_SUP terminates";
}

TEST_F(prelogin, optional_options_are_well_formed_and_not_from_later_versions) {
    TDS_SPEC("2.2.6.5", "PRL-017, PRL-019, PRL-020, PRL-022, PRL-023");
    TDS_DEVIATION("DEV-PRELOGIN");
    const auto opts = client_options();
    ASSERT_FALSE(opts.empty());
    if (const auto * i = find(opts, k_pl_instopt)) {
        ASSERT_GE(i->length, 1u);
        EXPECT_EQ(i->data.back(), 0x00) << "INSTOPT is a NUL-terminated MBCS string";
    }
    if (const auto * t = find(opts, k_pl_threadid)) {
        EXPECT_TRUE(t->length == 4u || t->length == 0u) << "UL_THREADID is a ULONG";
    }
    if (const auto * m = find(opts, k_pl_mars)) {
        ASSERT_EQ(m->length, 1u);
        EXPECT_EQ(m->data [0], 0x00) << "MARS needs SMP, which a TDS 7.1 client does not speak";
    }
    EXPECT_EQ(find(opts, k_pl_fedauthrequired), nullptr) << "FEDAUTHREQUIRED is TDS 7.4";
    EXPECT_EQ(find(opts, k_pl_nonceopt), nullptr) << "NONCEOPT is TDS 7.4";
}

// --------------------------------------------------------------------------------
// The server's PRELOGIN response
// --------------------------------------------------------------------------------

TEST_F(prelogin, login_follows_a_response_parsed_by_offset) {
    TDS_SPEC("2.2.6.5", "PRL-001, PRL-004, PRL-019, PRL-022");
    TDS_DEVIATION("DEV-PRELOGIN");
    // The response's data is not in table order (the client must use the
    // offsets, not the positions), THREADID is empty as a server sends it,
    // and an option the client does not know (FEDAUTHREQUIRED, TDS 7.4) is
    // present: the login goes ahead in plaintext. The layout is chosen so
    // that reading by position fails: the data starts with INSTOPT (00),
    // then VERSION ending in 03, so a client taking VERSION as the first 6
    // data bytes and ENCRYPTION as the 7th sees ENCRYPT_REQ and must stop.
    auto opts       = plain_server_options();
    opts [0].second = {0x08, 0x00, 0x01, 0x80, 0x00, 0x03};
    opts.push_back({k_pl_threadid, {}});
    opts.push_back({k_pl_fedauthrequired, {0x00}});
    const bytes resp = prelogin_response(
        opts, {k_pl_instopt, k_pl_version, k_pl_encryption, k_pl_threadid, k_pl_fedauthrequired});
    EXPECT_EQ(connect_with(resp), driver_t::e_driver_error_code::success);
    ASSERT_EQ(server.messages.size(), 2u);
    EXPECT_EQ(server.messages [0].type, k_pkt_prelogin);
    EXPECT_EQ(server.messages [1].type, k_pkt_login7);
}

TEST_F(prelogin, server_requiring_encryption_stops_the_login) {
    TDS_SPEC("2.2.6.5", "PRL-012");
    TDS_DEVIATION("DEV-PRELOGIN");
    // Client ENCRYPT_NOT_SUP, server ENCRYPT_REQ (or ON): "connection
    // terminated". The credentials must not go out in plaintext.
    for (std::uint8_t srv : {k_encrypt_req, k_encrypt_on}) {
        server = fake_server{};
        make_driver();
        auto opts      = plain_server_options();
        opts [1].second = {srv};
        expect_login_abandoned(prelogin_response(opts),
                               srv == k_encrypt_req ? "ENCRYPT_REQ" : "ENCRYPT_ON");
    }
}

TEST_F(prelogin, instance_mismatch_terminates_the_connection) {
    TDS_SPEC("2.2.6.5", "PRL-018");
    TDS_DEVIATION("DEV-PRELOGIN");
    // "The client SHOULD ... terminate the connection if the INSTOPT
    // option has the value 1."
    auto opts       = plain_server_options();
    opts [2].second = {0x01};
    expect_login_abandoned(prelogin_response(opts), "INSTOPT 1 (instance mismatch)");
}

TEST_F(prelogin, mars_on_in_the_response_does_not_start_smp) {
    TDS_SPEC("2.2.6.5", "PRL-020");
    TDS_DEVIATION("DEV-PRELOGIN");
    // The client did not ask for MARS: whatever the server answers, the
    // next message is a plain TDS LOGIN7 (no SMP header, 0x53).
    auto opts = plain_server_options();
    opts.push_back({k_pl_mars, {0x01}});
    EXPECT_EQ(connect_with(prelogin_response(opts)), driver_t::e_driver_error_code::success);
    ASSERT_EQ(server.messages.size(), 2u);
    EXPECT_EQ(server.messages [1].type, k_pkt_login7);
}

TEST_F(prelogin, malformed_responses_close_the_connection) {
    TDS_SPEC("2.2.6.5, 3.2.5", "PRL-025, PRL-006, PRL-007, PRL-009");
    TDS_DEVIATION("DEV-PRELOGIN");
    const bytes good = prelogin_response(plain_server_options());
    // (a) an option's data runs past the end of the message
    bytes past_end = good;
    past_end [4]   = 0x40; // VERSION length 0x0040
    // (b) no TERMINATOR: the table runs into the data
    writer no_term;
    no_term.u8(k_pl_version).u16be(5).u16be(6).raw({8, 0, 1, 0x80, 0, 0});
    // (c) VERSION shorter than 6 bytes
    const bytes short_version = prelogin_response(
        {{k_pl_version, {0x08, 0x00}}, {k_pl_encryption, {k_encrypt_not_sup}}});
    // (d) ENCRYPTION without its byte
    const bytes empty_encryption = prelogin_response(
        {{k_pl_version, {0x08, 0x00, 0x01, 0x80, 0x00, 0x00}}, {k_pl_encryption, {}}});

    const struct {
        const bytes & payload;
        const char * name;
    } cases [] = {{past_end, "option data past the end"},
                  {no_term.buf, "no TERMINATOR"},
                  {short_version, "VERSION shorter than 6 bytes"},
                  {empty_encryption, "ENCRYPTION of length 0"}};
    for (const auto & c : cases) {
        server = fake_server{};
        make_driver();
        expect_login_abandoned(c.payload, c.name);
    }
}
