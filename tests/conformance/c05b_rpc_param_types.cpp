/**
 * _________________________________________________
 * TDS 7.1 conformance: RPC parameter encoding, one
 * case per type tdslite accepts (MS-TDS 2.2.6.6,
 * 2.2.5.2.3, 2.2.5.4, 2.2.5.6)
 *
 * Each accepted binding is sent through sp_executesql
 * and the ParameterData checked against the spec:
 * TYPE_INFO (type, maximum length, COLLATION only for
 * character types), TYPE_VARBYTE (length prefix, value,
 * NULL), and the @params declaration that has to match
 * it. Bindings the client cannot encode validly must be
 * refused before anything is sent.
 *
 * Note: the value bytes are the caller's (tdslite sends
 * them as given), so the value encodings of 2.2.5.5.1
 * are the caller's responsibility; the tests check that
 * they reach the wire unchanged.
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#include "support/conformance.hpp"

using namespace tds71;
using tdsl::detail::e_rpc_error_code;
using tdsl::detail::e_tds_data_type;
using binding = tdsl::detail::sql_parameter_binding;

namespace {

    struct rpc_types : conformance_test {
        void SetUp() override {
            login();
        }

        /**
         * Send one parameter, return its decoded ParameterData and the
         * @params declaration
         */
        std::pair<rpc_param, std::u16string> send_one(const binding & b) {
            std::vector<binding> ps = {b};
            server.then_respond(packetize(k_pkt_tabular_result, doneproc(k_done_final)));
            auto r = drv().execute_rpc(tdsl::string_view{"SELECT @p0"},
                                       tdsl::span<binding>{ps.data(), 1});
            EXPECT_TRUE(r.has_value());
            const auto req = decode_rpc_71(last_request().payload);
            EXPECT_EQ(req.batches.size(), 1u);
            EXPECT_TRUE(req.separators.empty());
            if (req.batches.empty() || req.batches [0].params.size() != 3) {
                ADD_FAILURE() << "expected @stmt, @params and one value";
                return {};
            }
            const auto & decl = req.batches [0].params [1].value;
            std::u16string d;
            for (std::size_t i = 0; i + 1 < decl.size(); i += 2) {
                d.push_back(static_cast<char16_t>(decl [i] | (decl [i + 1] << 8)));
            }
            return {req.batches [0].params [2], d};
        }

        void expect_refused(const binding & b) {
            std::vector<binding> ps = {b};
            const auto before       = server.messages.size();
            auto r = drv().execute_rpc(tdsl::string_view{"SELECT @p0"},
                                       tdsl::span<binding>{ps.data(), 1});
            ASSERT_FALSE(r.has_value());
            EXPECT_EQ(r.error(), e_rpc_error_code::invalid_parameter);
            EXPECT_EQ(server.messages.size(), before) << "nothing is sent";
        }
    };

    tdsl::byte_view view(const bytes & b) {
        return tdsl::byte_view{b.data(), static_cast<tdsl::uint32_t>(b.size())};
    }

    bytes seq(std::size_t n, std::uint8_t start = 1) {
        bytes b(n);
        for (std::size_t i = 0; i < n; i++) {
            b [i] = static_cast<std::uint8_t>(start + i);
        }
        return b;
    }

    struct bytelen_case {
        e_tds_data_type type;  // what the caller binds
        std::uint32_t size;    // type_size for N-types (fixed types: 0)
        std::uint8_t wire;     // TYPE_INFO type on the wire
        std::uint8_t len;      // TYPE_INFO BYTELEN
        const char16_t * decl; // @params declaration
    };

    // Fixed-length types are sent as their nullable (BYTELEN) counterparts:
    // a fixed-length TYPE_INFO has no length and cannot carry a NULL.
    const bytelen_case k_bytelen_cases [] = {
        {e_tds_data_type::BITTYPE, 0, k_BITNTYPE, 1, u"@p0 BIT"},
        {e_tds_data_type::INT1TYPE, 0, k_INTNTYPE, 1, u"@p0 TINYINT"},
        {e_tds_data_type::INT2TYPE, 0, k_INTNTYPE, 2, u"@p0 SMALLINT"},
        {e_tds_data_type::INT4TYPE, 0, k_INTNTYPE, 4, u"@p0 INT"},
        {e_tds_data_type::INT8TYPE, 0, k_INTNTYPE, 8, u"@p0 BIGINT"},
        {e_tds_data_type::FLT4TYPE, 0, k_FLTNTYPE, 4, u"@p0 REAL"},
        {e_tds_data_type::FLT8TYPE, 0, k_FLTNTYPE, 8, u"@p0 FLOAT"},
        {e_tds_data_type::DATETIM4TYPE, 0, k_DATETIMNTYPE, 4, u"@p0 SMALLDATETIME"},
        {e_tds_data_type::DATETIMETYPE, 0, k_DATETIMNTYPE, 8, u"@p0 DATETIME"},
        {e_tds_data_type::MONEY4TYPE, 0, k_MONEYNTYPE, 4, u"@p0 SMALLMONEY"},
        {e_tds_data_type::MONEYTYPE, 0, k_MONEYNTYPE, 8, u"@p0 MONEY"},
        {e_tds_data_type::BITNTYPE, 1, k_BITNTYPE, 1, u"@p0 BIT"},
        {e_tds_data_type::INTNTYPE, 1, k_INTNTYPE, 1, u"@p0 TINYINT"},
        {e_tds_data_type::INTNTYPE, 2, k_INTNTYPE, 2, u"@p0 SMALLINT"},
        {e_tds_data_type::INTNTYPE, 4, k_INTNTYPE, 4, u"@p0 INT"},
        {e_tds_data_type::INTNTYPE, 8, k_INTNTYPE, 8, u"@p0 BIGINT"},
        {e_tds_data_type::FLTNTYPE, 4, k_FLTNTYPE, 4, u"@p0 REAL"},
        {e_tds_data_type::FLTNTYPE, 8, k_FLTNTYPE, 8, u"@p0 FLOAT"},
        {e_tds_data_type::DATETIMNTYPE, 4, k_DATETIMNTYPE, 4, u"@p0 SMALLDATETIME"},
        {e_tds_data_type::DATETIMNTYPE, 8, k_DATETIMNTYPE, 8, u"@p0 DATETIME"},
        {e_tds_data_type::MONEYNTYPE, 4, k_MONEYNTYPE, 4, u"@p0 SMALLMONEY"},
        {e_tds_data_type::MONEYNTYPE, 8, k_MONEYNTYPE, 8, u"@p0 MONEY"},
        {e_tds_data_type::GUIDTYPE, 16, k_GUIDTYPE, 16, u"@p0 UNIQUEIDENTIFIER"},
    };

} // namespace

// --------------------------------------------------------------------------------
// BYTELEN types
// --------------------------------------------------------------------------------

TEST_F(rpc_types, bytelen_types_value_encoding) {
    TDS_SPEC("2.2.6.6, 2.2.5.4.3, 2.2.5.6, 2.2.5.2.3",
             "RPC-008, RPC-018, DT-009, DT-010, DT-011, DT-012, DT-013, DT-014, DT-021, TI-001, "
             "TI-004, STR-005");
    for (const auto & c : k_bytelen_cases) {
        SCOPED_TRACE(::testing::Message() << "bound type 0x" << std::hex << int(c.type) << " size "
                                          << std::dec << c.size);
        const bytes v = seq(c.len, 0x40);
        const auto r  = send_one(binding{c.type, view(v), c.size});
        EXPECT_EQ(r.first.type, c.wire);
        EXPECT_EQ(r.first.maxlen, c.len) << "TYPE_INFO BYTELEN";
        EXPECT_FALSE(r.first.has_collation);
        EXPECT_FALSE(r.first.is_null);
        EXPECT_EQ(r.first.value, v) << "TYPE_VARBYTE: BYTELEN = value length, then the value";
        EXPECT_EQ(r.second, c.decl);
    }
}

TEST_F(rpc_types, bytelen_types_null_is_length_zero) {
    TDS_SPEC("2.2.5.4.3, 2.2.5.2.3", "DT-013, DT-014, DT-017, STR-005");
    for (const auto & c : k_bytelen_cases) {
        SCOPED_TRACE(::testing::Message() << "bound type 0x" << std::hex << int(c.type) << " size "
                                          << std::dec << c.size);
        const auto r = send_one(binding{c.type, tdsl::byte_view{}, c.size});
        EXPECT_EQ(r.first.type, c.wire);
        EXPECT_EQ(r.first.maxlen, c.len) << "the TYPE_INFO still has the type's length";
        EXPECT_TRUE(r.first.is_null) << "TYPE_VARBYTE length 0x00 is NULL";
        EXPECT_EQ(r.second, c.decl);
    }
}

TEST_F(rpc_types, bytelen_lengths_the_spec_does_not_allow_are_refused) {
    TDS_SPEC("2.2.5.4.3", "DT-009, DT-010, DT-011, DT-012, DT-013, DT-014, DT-016");
    const bytes three = seq(3);
    expect_refused(binding{e_tds_data_type::INTNTYPE, view(three), 3});
    const bytes two = seq(2);
    expect_refused(binding{e_tds_data_type::FLTNTYPE, view(two), 2});
    expect_refused(binding{e_tds_data_type::MONEYNTYPE, view(two), 2});
    expect_refused(binding{e_tds_data_type::DATETIMNTYPE, view(two), 2});
    expect_refused(binding{e_tds_data_type::BITNTYPE, view(two), 2});
    const bytes fifteen = seq(15);
    expect_refused(binding{e_tds_data_type::GUIDTYPE, view(fifteen), 15});
    // A value whose size does not match the type
    expect_refused(binding{e_tds_data_type::INT4TYPE, view(three)});
    expect_refused(binding{e_tds_data_type::INTNTYPE, view(two), 4});
}

// --------------------------------------------------------------------------------
// USHORTLEN types
// --------------------------------------------------------------------------------

TEST_F(rpc_types, ushortlen_character_and_binary_types) {
    TDS_SPEC("2.2.6.6, 2.2.5.4.3, 2.2.5.6, 2.2.5.1.2, 2.2.5.2.3",
             "RPC-008, RPC-018, DT-018, DT-022, TI-004, COL-004, STR-004");
    struct ushort_case {
        e_tds_data_type type;
        std::uint32_t size; // bytes
        bool collation;
        const char16_t * decl;
    } cases [] = {
        {e_tds_data_type::BIGVARCHRTYPE, 10, true, u"@p0 VARCHAR(10)"},
        {e_tds_data_type::BIGCHARTYPE, 10, true, u"@p0 CHAR(10)"},
        {e_tds_data_type::NVARCHARTYPE, 10, true, u"@p0 NVARCHAR(5)"},
        {e_tds_data_type::NCHARTYPE, 10, true, u"@p0 NCHAR(5)"},
        {e_tds_data_type::BIGVARBINTYPE, 10, false, u"@p0 VARBINARY(10)"},
        {e_tds_data_type::BIGBINARYTYPE, 10, false, u"@p0 BINARY(10)"},
    };
    for (const auto & c : cases) {
        SCOPED_TRACE(::testing::Message() << "type 0x" << std::hex << int(c.type));
        const bytes v = seq(6, 0x41);
        const auto r  = send_one(binding{c.type, view(v), c.size});
        EXPECT_EQ(r.first.type, static_cast<std::uint8_t>(c.type));
        EXPECT_EQ(r.first.maxlen, c.size) << "USHORTLEN maximum length in bytes";
        EXPECT_EQ(r.first.has_collation, c.collation)
            << "COLLATION occurs only for character types";
        if (c.collation) {
            // 0x00 00 00 00 00: the raw collation (2.2.5.1.2)
            EXPECT_EQ(bytes(r.first.collation, r.first.collation + 5), bytes(5, 0));
        }
        EXPECT_FALSE(r.first.is_null);
        EXPECT_EQ(r.first.value, v) << "USHORTLEN actual length, then the value";
        EXPECT_EQ(r.second, c.decl) << "the declared length counts characters";
    }
}

TEST_F(rpc_types, declared_length_is_never_shorter_than_the_value) {
    TDS_SPEC("2.2.5.6, 2.2.5.2.3", "RPC-018 (the value fits the TYPE_INFO maximum length)");
    // Bound with a smaller size than the value: the TYPE_INFO maximum and
    // the declaration grow to the value, so neither the server's TYPE_INFO
    // check nor sp_executesql truncates it
    const bytes v = utf16(u"twelve chars");
    const auto r  = send_one(binding{e_tds_data_type::NVARCHARTYPE, view(v), 4});
    EXPECT_EQ(r.first.maxlen, v.size());
    EXPECT_EQ(r.first.value, v);
    EXPECT_EQ(r.second, u"@p0 NVARCHAR(12)");
}

TEST_F(rpc_types, zero_length_types_are_not_declared) {
    TDS_SPEC("2.2.5.4.4, 2.2.5.6", "DT-022 (a USHORTLEN maximum length of 0 is not a valid type)");
    // VARCHAR(0) / NVARCHAR(0) do not exist: an empty value bound with no
    // size is declared with one character
    const auto a = send_one(binding{e_tds_data_type::BIGVARCHRTYPE, tdsl::byte_view{}, 0});
    EXPECT_EQ(a.first.maxlen, 1u);
    EXPECT_TRUE(a.first.value.empty());
    EXPECT_FALSE(a.first.is_null) << "length 0 is an empty value; 0xFFFF would be NULL";
    EXPECT_EQ(a.second, u"@p0 VARCHAR(1)");
    const auto n = send_one(binding{e_tds_data_type::NVARCHARTYPE, tdsl::byte_view{}, 0});
    EXPECT_EQ(n.first.maxlen, 2u);
    EXPECT_EQ(n.second, u"@p0 NVARCHAR(1)");
}

TEST_F(rpc_types, maximum_length_values) {
    TDS_SPEC("2.2.5.4.4", "DT-022 (0-8000 bytes, NVARCHAR 4000 characters)");
    const bytes b(8000, 0x5A);
    auto r = send_one(binding{e_tds_data_type::BIGVARBINTYPE, view(b), 8000});
    EXPECT_EQ(r.first.maxlen, 8000u);
    EXPECT_EQ(r.first.value.size(), 8000u);
    EXPECT_EQ(r.second, u"@p0 VARBINARY(8000)");
    r = send_one(binding{e_tds_data_type::NCHARTYPE, view(b), 8000});
    EXPECT_EQ(r.first.maxlen, 8000u);
    EXPECT_EQ(r.second, u"@p0 NCHAR(4000)");
}

TEST_F(rpc_types, odd_byte_unicode_values_are_refused) {
    TDS_SPEC("2.2.5.4.4, 2.2.5.2.2", "DT-022 (NVARCHAR/NCHAR lengths are whole 2-byte characters)");
    const bytes three = seq(3);
    expect_refused(binding{e_tds_data_type::NVARCHARTYPE, view(three), 4});
    const bytes four = seq(4);
    expect_refused(binding{e_tds_data_type::NCHARTYPE, view(four), 5});
}

// --------------------------------------------------------------------------------
// Types tdslite does not send
// --------------------------------------------------------------------------------

TEST_F(rpc_types, types_without_an_encoder_are_refused_not_misencoded) {
    TDS_SPEC("2.2.5.4.1, 2.2.5.4.3, 2.2.5.6", "DT-001, DT-008, DT-016, DT-019, TI-003");
    // DECIMALN/NUMERICN need PRECISION and SCALE in TYPE_INFO; TEXT, NTEXT
    // and IMAGE are LONGLEN types; NULLTYPE is 0x1F on the wire (tdslite's
    // enum has 0x1). tdslite has no encoder for any of them, so they must
    // be refused rather than sent with a malformed TYPE_INFO.
    const bytes dec = {1, 1, 0, 0, 0};
    expect_refused(binding{e_tds_data_type::DECIMALNTYPE, view(dec), 5});
    expect_refused(binding{e_tds_data_type::NUMERICNTYPE, view(dec), 5});
    expect_refused(binding{e_tds_data_type::DECIMALTYPE, view(dec), 5});
    expect_refused(binding{e_tds_data_type::NUMERICTYPE, view(dec), 5});
    const bytes txt = {'t'};
    expect_refused(binding{e_tds_data_type::TEXTTYPE, view(txt), 1});
    expect_refused(binding{e_tds_data_type::NTEXTTYPE, view(txt), 2});
    expect_refused(binding{e_tds_data_type::IMAGETYPE, view(txt), 1});
    expect_refused(binding{e_tds_data_type::NULLTYPE, tdsl::byte_view{}});
}

TEST_F(rpc_types, no_type_newer_than_71_is_ever_sent) {
    TDS_SPEC("2.2.5.4.3, 2.2.5.5.5", "DT-006, DT-007, TVP-001, RPC-010, AHD-005");
    // Every type the client can send, in one request: none of the 7.2+
    // types (XML 0xF1, UDT 0xF0, TVP 0xF3, date/time 0x28-0x2B), and no
    // PLP (0xFFFF) maximum length.
    std::vector<binding> ps;
    std::vector<bytes> keep;
    for (const auto & c : k_bytelen_cases) {
        keep.push_back(seq(c.len));
        ps.push_back(binding{c.type, view(keep.back()), c.size});
    }
    keep.push_back(seq(4));
    ps.push_back(binding{e_tds_data_type::NVARCHARTYPE, view(keep.back()), 8});
    server.then_respond(packetize(k_pkt_tabular_result, doneproc(k_done_final)));
    auto r = drv().execute_rpc(tdsl::string_view{"SELECT 1"}, tdsl::span<binding>{ps.data(), ps.size()});
    ASSERT_TRUE(r.has_value());
    const auto req = decode_rpc_71(last_request().payload);
    ASSERT_EQ(req.batches.size(), 1u);
    ASSERT_EQ(req.batches [0].params.size(), ps.size() + 2);
    for (const auto & p : req.batches [0].params) {
        EXPECT_FALSE(p.type == 0xF0 || p.type == 0xF1 || p.type == 0xF3 ||
                     (p.type >= 0x28 && p.type <= 0x2B))
            << "type 0x" << std::hex << int(p.type);
        EXPECT_NE(p.maxlen, 0xFFFFu) << "no PLP (max) length in 7.1";
    }
}
