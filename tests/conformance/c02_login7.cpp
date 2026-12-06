/**
 * _________________________________________________
 * TDS 7.1 conformance: LOGIN7 (MS-TDS 2.2.6.4)
 *
 * Decodes the LOGIN7 message the client sends with the
 * harness's own TDS 7.1 decoder and checks each field
 * against the spec. PRELOGIN is in c02b_prelogin.cpp,
 * the server's login response in c03_login_response.cpp.
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#include "support/conformance.hpp"

using namespace tds71;

namespace {

    struct login7_msg : conformance_test {
        login7 sent(const conn_params & p = default_params()) {
            const auto & m = login(p);
            return decode_login7(m.payload);
        }
    };

    std::uint32_t le32_at(const bytes & b, std::size_t off) {
        return static_cast<std::uint32_t>(b [off] | (b [off + 1] << 8) | (b [off + 2] << 16) |
                                          (b [off + 3] << 24));
    }

    /**
     * Every (ib, length) reference of a 7.1 LOGIN7, with the length in
     * bytes (cbSSPI and cbUnused count bytes, the others UCS-2 characters)
     */
    struct ref_t {
        const char * name;
        std::size_t ib, len;
    };

    std::vector<ref_t> refs_of(const login7 & l) {
        return {{"HostName", l.host_name.ib, l.host_name.cch * 2u},
                {"UserName", l.user_name.ib, l.user_name.cch * 2u},
                {"Password", l.password.ib, l.password.cch * 2u},
                {"AppName", l.app_name.ib, l.app_name.cch * 2u},
                {"ServerName", l.server_name.ib, l.server_name.cch * 2u},
                {"Unused", l.unused.ib, l.unused.cch},
                {"CltIntName", l.clt_int_name.ib, l.clt_int_name.cch * 2u},
                {"Language", l.language.ib, l.language.cch * 2u},
                {"Database", l.database.ib, l.database.cch * 2u},
                {"SSPI", l.sspi.ib, l.sspi.cch},
                {"AtchDBFile", l.atch_db_file.ib, l.atch_db_file.cch * 2u}};
    }

} // namespace

// --------------------------------------------------------------------------------
// Message and fixed portion
// --------------------------------------------------------------------------------

TEST_F(login7_msg, login7_is_sent_as_packet_type_0x10_ending_with_eom) {
    TDS_SPEC("2.2.6.4, 2.2.3.1.1", "LGN-001");
    const auto & m = login();
    EXPECT_EQ(m.type, k_pkt_login7);
    ASSERT_FALSE(m.packets.empty());
    for (const auto & p : m.packets) {
        EXPECT_EQ(p.type, k_pkt_login7) << "every packet of the message has type 0x10";
    }
    EXPECT_TRUE(m.packets.back().status & k_status_eom);
}

TEST_F(login7_msg, length_field_is_the_whole_message) {
    TDS_SPEC("2.2.6.4", "LGN-007");
    const auto & m = login();
    EXPECT_EQ(le32_at(m.payload, 0), m.payload.size());
}

TEST_F(login7_msg, length_is_below_128k) {
    TDS_SPEC("2.2.6.4", "LGN-002");
    // The longest login tdslite can build: every string at its limit
    auto p             = default_params();
    const std::string s128(128, 'w');
    p.app_name         = sv(s128);
    p.client_name      = sv(s128);
    p.db_name          = sv(s128);
    p.user_name        = sv(s128);
    p.password         = sv(s128);
    p.server_name      = sv(s128);
    p.library_name     = sv(s128);
    const auto l       = sent(p);
    EXPECT_LE(l.length, 128u * 1024u - 1u);
}

TEST_F(login7_msg, tds_version_is_7_1_revision_1) {
    TDS_SPEC("2.2.6.4, <17>", "LGN-008, APXA-001");
    const auto l = sent();
    // 7.1 Rev 1 (SQL Server 2000 SP1) goes on the wire as 01 00 00 71
    const bytes v(l.tds_version, l.tds_version + 4);
    EXPECT_EQ(v, (bytes{0x01, 0x00, 0x00, 0x71})) << hex(v);
}

TEST_F(login7_msg, packet_size_is_the_requested_one) {
    TDS_SPEC("2.2.6.4", "LGN-009");
    for (std::uint32_t size : {512u, 2048u, 32767u}) {
        server       = fake_server{};
        make_driver();
        auto p        = default_params();
        p.packet_size = size;
        EXPECT_EQ(sent(p).packet_size, size);
    }
}

TEST_F(login7_msg, connection_id_is_zero) {
    TDS_SPEC("2.2.6.4", "LGN-012");
    // "The connection ID of the primary Server. Used when connecting to an
    // "Always Up" backup server." Zero for an ordinary connection.
    EXPECT_EQ(sent().connection_id, 0u);
}

TEST_F(login7_msg, option_flags1_describe_an_x86_ascii_ieee_client) {
    TDS_SPEC("2.2.6.4, <18>, <19>", "LGN-013, LGN-014, LGN-015");
    // tdslite sends numbers little-endian, strings as UCS-2/ASCII and
    // floats as IEEE 754: the flags have to say so
    const auto f = sent().option_flags1;
    EXPECT_EQ(f & 0x01, 0) << "fByteOrder: ORDER_X86 (little-endian)";
    EXPECT_EQ(f & 0x02, 0) << "fChar: CHARSET_ASCII";
    EXPECT_EQ(f & 0x0C, 0) << "fFloat: FLOAT_IEEE_754";
}

TEST_F(login7_msg, option_flags2_has_no_integrated_security_and_no_71_only_bits) {
    TDS_SPEC("2.2.6.4", "LGN-022, LGN-023, LGN-024");
    const auto f = sent().option_flags2;
    EXPECT_EQ(f & 0x80, 0) << "fIntSecurity: SQL authentication, no SSPI data follows";
    EXPECT_EQ(f & 0x0C, 0) << "fTranBoundary/fCacheConnect: no meaning is defined, send 0";
    EXPECT_EQ(f & 0x70, 0) << "fUserType: USER_NORMAL";
}

TEST_F(login7_msg, type_flags_have_no_post_71_bits) {
    TDS_SPEC("2.2.6.4", "LGN-025, LGN-026, LGN-028");
    const auto f = sent().type_flags;
    EXPECT_LE(f & 0x0F, 1) << "fSQLType: SQL_DFLT (0) or SQL_TSQL (1)";
    EXPECT_EQ(f & 0x10, 0) << "fOLEDB is a TDS 7.2 bit: reserved in 7.1";
    EXPECT_EQ(f & 0xC0, 0) << "reserved bits";
}

TEST_F(login7_msg, byte_27_is_reserved_in_71) {
    TDS_SPEC("2.2.6.4", "LGN-029, LGN-030, LGN-031, LGN-032, LGN-033, LGN-034");
    // OptionFlags3 (fChangePassword, fSendYukonBinaryXML, fUserInstance,
    // fUnknownCollationHandling, fExtension) does not exist in TDS 7.1:
    // the byte is FRESERVEDBYTE and 0.
    EXPECT_EQ(sent().reserved_or_of3, 0u);
}

// --------------------------------------------------------------------------------
// Offset/length table
// --------------------------------------------------------------------------------

TEST_F(login7_msg, fixed_portion_is_the_71_layout_of_86_bytes) {
    TDS_SPEC("2.2.6.4", "LGN-004, LGN-006, LGN-045, LGN-046");
    // 7.1 ends the table at ibAtchDBFile/cchAtchDBFile (offset 86).
    // ibChangePassword/cchChangePassword/cbSSPILong are TDS 7.2.
    const auto l = sent();
    EXPECT_EQ(l.host_name.ib, 86u);
    EXPECT_EQ(l.data_start, 86u);
}

TEST_F(login7_msg, ib_host_name_is_never_zero) {
    TDS_SPEC("2.2.6.4", "LGN-004");
    auto p        = default_params();
    p.client_name = "";
    const auto l  = sent(p);
    EXPECT_EQ(l.host_name.cch, 0u);
    EXPECT_EQ(l.host_name.ib, 86u)
        << "ibHostName starts the variable portion and MUST NOT be 0, even when empty";
}

TEST_F(login7_msg, every_reference_lies_inside_the_message) {
    TDS_SPEC("2.2.6.4", "LGN-003");
    // Offsets count from the start of LOGIN7 (its Length field).
    // decode_login7() throws when an (ib, cch) pair points outside.
    const auto & m = login();
    EXPECT_NO_THROW(decode_login7(m.payload));
    for (const auto & r : refs_of(decode_login7(m.payload))) {
        if (r.len) {
            EXPECT_GE(r.ib, 86u) << r.name << " points into the fixed portion";
        }
    }
}

TEST_F(login7_msg, variable_data_does_not_overlap) {
    TDS_SPEC("2.2.6.4", "LGN-003, LGN-047");
    std::vector<ref_t> v;
    for (const auto & r : refs_of(sent())) {
        if (r.len) {
            v.push_back(r);
        }
    }
    for (std::size_t i = 0; i < v.size(); i++) {
        for (std::size_t j = i + 1; j < v.size(); j++) {
            EXPECT_TRUE(v [i].ib + v [i].len <= v [j].ib || v [j].ib + v [j].len <= v [i].ib)
                << v [i].name << " overlaps " << v [j].name;
        }
    }
}

TEST_F(login7_msg, nothing_follows_the_referenced_data) {
    TDS_SPEC("2.2.6.4", "LGN-047, LGN-048");
    // Data is the bytes the OffsetLength table refers to. FeatureExt
    // (and its 0xFF terminator) is TDS 7.4.
    const auto & m = login();
    const auto l   = decode_login7(m.payload);
    std::size_t end = 86;
    for (const auto & r : refs_of(l)) {
        if (r.len && r.ib + r.len > end) {
            end = r.ib + r.len;
        }
    }
    EXPECT_EQ(m.payload.size(), end) << "no trailing bytes (no FeatureExt) after the last field";
    EXPECT_EQ(l.length, end);
}

TEST_F(login7_msg, strings_are_ucs2_with_character_counts_in_table_order) {
    TDS_SPEC("2.2.6.4", "LGN-037, LGN-040, LGN-041, LGN-052");
    // Each string is found through its own slot of the table, so a
    // swapped slot shows up as a wrong value
    const auto l = sent();
    EXPECT_EQ(l.host, u"harness");
    EXPECT_EQ(l.user, u"sa");
    EXPECT_EQ(l.pass, u"secret");
    EXPECT_EQ(l.app, u"tds71-conformance");
    EXPECT_EQ(l.server, u"conformance.example");
    EXPECT_EQ(l.library, u"tdslite");
    EXPECT_EQ(l.db, u"master");
    EXPECT_EQ(l.database.cch, 6u) << "cch counts characters, not bytes";
}

TEST_F(login7_msg, unused_parameters_have_zero_length) {
    TDS_SPEC("2.2.6.4", "LGN-003, LGN-038, LGN-039, LGN-041, LGN-043, LGN-044");
    const auto l = sent();
    EXPECT_EQ(l.sspi.cch, 0u) << "no SSPI data without integrated security";
    EXPECT_EQ(l.unused.cch, 0u) << "ibUnused/cbUnused: reserved in 7.1";
    EXPECT_EQ(l.atch_db_file.cch, 0u) << "no database file to attach";
    EXPECT_EQ(l.language.cch, 0u) << "no initial language: the login's default is used";
}

TEST_F(login7_msg, empty_database_is_sent_with_length_zero) {
    TDS_SPEC("2.2.6.4", "LGN-003, LGN-041");
    // No initial database: the user's default database is used
    auto p    = default_params();
    p.db_name = "";
    EXPECT_EQ(sent(p).database.cch, 0u);
}

TEST_F(login7_msg, names_are_sent_verbatim) {
    TDS_SPEC("2.2.6.4", "LGN-050");
    // The server reads UserName and Database as delimited identifiers
    // ("semantically enclosed in brackets"): the client must not add
    // brackets or quote ']' itself.
    auto p      = default_params();
    p.user_name = "app user";
    p.db_name   = "odd]name";
    const auto l = sent(p);
    EXPECT_EQ(l.user, u"app user");
    EXPECT_EQ(l.db, u"odd]name");
}

// --------------------------------------------------------------------------------
// Password
// --------------------------------------------------------------------------------

TEST_F(login7_msg, password_is_obfuscated) {
    TDS_SPEC("2.2.6.4", "LGN-051");
    const auto & m = login();
    const auto l   = decode_login7(m.payload);
    EXPECT_EQ(l.pass, u"secret");
    // On the wire: nibble-swapped then XOR 0xA5. "s" (0x73) -> 0x92,
    // and the high byte of every ASCII character (0x00) -> 0xA5.
    ASSERT_GE(l.password.raw.size(), 2u);
    EXPECT_EQ(l.password.raw [0], 0x92);
    EXPECT_EQ(l.password.raw [1], 0xA5);
}

TEST_F(login7_msg, non_ascii_password_is_obfuscated_utf16) {
    TDS_SPEC("2.2.6.4", "LGN-051, LGN-037");
    wconn_params p;
    p.server_name = u"srv";
    p.user_name   = u"sa";
    p.password    = u"Päss€";
    p.db_name     = u"master";
    p.conn_retry_count    = 1;
    p.conn_retry_delay_ms = 0;
    server.then_respond(packetize(k_pkt_tabular_result, standard_login_response()));
    ASSERT_EQ(drv().connect(p), driver_t::e_driver_error_code::success);
    const auto l = decode_login7(server.messages.back().payload);
    EXPECT_EQ(l.pass, u"Päss€");
    EXPECT_EQ(l.password.cch, 5u);
}

// --------------------------------------------------------------------------------
// Login data validation rules
// --------------------------------------------------------------------------------

TEST_F(login7_msg, strings_at_the_128_character_limit_are_sent) {
    TDS_SPEC("2.2.6.4", "LGN-049");
    auto p = default_params();
    const std::string s128(128, 'k');
    p.app_name   = sv(s128);
    p.user_name  = sv(s128);
    const auto l = sent(p);
    EXPECT_EQ(l.app_name.cch, 128u);
    EXPECT_EQ(l.user_name.cch, 128u);
}

TEST_F(login7_msg, strings_over_128_characters_are_not_sent) {
    TDS_SPEC("2.2.6.4", "LGN-049");
    const std::string s129(129, 'k');
    using field_t = tdsl::string_view conn_params::*;
    const struct {
        field_t f;
        const char * name;
    } fields [] = {{&conn_params::client_name, "HostName"},   {&conn_params::user_name, "UserName"},
                   {&conn_params::password, "Password"},      {&conn_params::app_name, "AppName"},
                   {&conn_params::server_name, "ServerName"}, {&conn_params::library_name, "CltIntName"},
                   {&conn_params::db_name, "Database"}};
    for (const auto & fld : fields) {
        server = fake_server{};
        make_driver();
        auto p    = default_params();
        p.*fld.f  = sv(s129);
        server.then_respond(packetize(k_pkt_tabular_result, standard_login_response()));
        EXPECT_NE(drv().connect(p), driver_t::e_driver_error_code::success) << fld.name;
        EXPECT_TRUE(server.messages.empty())
            << fld.name << ": a login that breaks a MUST is not sent at all";
    }
}

TEST_F(login7_msg, requested_packet_size_is_within_the_valid_range) {
    TDS_SPEC("2.2.6.4, 2.2.3.1.3", "LGN-009, HDR-011");
    for (std::uint32_t bad : {0u, 511u, 32768u}) {
        auto p        = default_params();
        p.packet_size = bad;
        EXPECT_EQ(drv().connect(p),
                  driver_t::e_driver_error_code::connection_param_packet_size_invalid)
            << bad;
    }
    EXPECT_TRUE(server.messages.empty());
}
