/**
 * _________________________________________________
 * TDS 7.1 conformance: data types the client sends
 * (MS-TDS 2.2.5.2 data streams, 2.2.5.4 data type
 *  definitions, 2.2.5.5.1 value encodings, 2.2.5.6
 *  TYPE_INFO), as RPC parameter TYPE_INFO + TYPE_VARBYTE
 *
 * tdslite sends parameters through sp_executesql; the
 * first two parameters are @stmt and @params, the bound
 * values follow.
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#include "support/conformance.hpp"

#include <tdslite/detail/tdsl_sql_parameter.hpp>

#include <cstring>

using namespace tds71;
using tdsl::detail::e_tds_data_type;
using binding = tdsl::detail::sql_parameter_binding;

namespace {

    struct datatypes_emit : conformance_test {
        void SetUp() override {
            login();
        }

        /**
         * Send @p params with sp_executesql; returns the decoded bound
         * parameters (without @stmt and @params)
         */
        std::vector<rpc_param> send(std::vector<binding> params) {
            server.then_respond(
                packetize(k_pkt_tabular_result, concat({returnstatus(0), doneproc(k_done_final)})));
            auto r = drv().execute_rpc(sv("SELECT 1"),
                                       tdsl::span<binding>{params.data(), params.size()});
            EXPECT_TRUE(r.has_value());
            const auto req = decode_rpc_71(last_request().payload);
            EXPECT_EQ(req.batches.size(), 1u);
            if (req.batches.empty() || req.batches [0].params.size() < 2) {
                return {};
            }
            return std::vector<rpc_param>(req.batches [0].params.begin() + 2,
                                          req.batches [0].params.end());
        }

        /**
         * Try to send @p params; true if the driver refused them without
         * sending anything
         */
        bool refused(std::vector<binding> params) {
            const auto before = server.messages.size();
            auto r            = drv().execute_rpc(sv("SELECT 1"),
                                                  tdsl::span<binding>{params.data(), params.size()});
            return not r.has_value() && server.messages.size() == before;
        }
    };

    template <typename T>
    tdsl::byte_view bv(const T & v) {
        return tdsl::byte_view{reinterpret_cast<const tdsl::uint8_t *>(&v),
                               static_cast<tdsl::uint32_t>(sizeof(T))};
    }

    tdsl::byte_view bv(const bytes & b) {
        return tdsl::byte_view{b.data(), static_cast<tdsl::uint32_t>(b.size())};
    }

} // namespace

// --------------------------------------------------------------------------------
// Integers and floats (typed tdsl::detail::sql_parameter<>)
// --------------------------------------------------------------------------------

TEST_F(datatypes_emit, integer_parameters_are_little_endian_intn_and_bitn) {
    TDS_SPEC("2.2.5.5.1.1, 2.2.5.4.3, 2.2.5.6", "VAL-001, DT-011, DT-014, DT-004, TI-001");
    using namespace tdsl::detail;
    const sql_parameter<e_tds_data_type::INT1TYPE> tiny{254};
    const sql_parameter<e_tds_data_type::INT2TYPE> small{-2};
    const sql_parameter<e_tds_data_type::INT4TYPE> i{-123};
    const sql_parameter<e_tds_data_type::INT8TYPE> big{0x0102030405060708LL};
    const sql_parameter<e_tds_data_type::BITTYPE> bit{true};
    const auto ps = send({tiny, small, i, big, bit});
    ASSERT_EQ(ps.size(), 5u);
    // Fixed-length types are sent as their nullable counterparts with
    // TYPE_VARLEN = the type's width, and the value's BYTELEN
    const struct {
        std::uint8_t type;
        std::uint32_t maxlen;
        bytes value;
    } expect [] = {
        {k_INTNTYPE, 1, {0xFE}},
        {k_INTNTYPE, 2, {0xFE, 0xFF}},
        {k_INTNTYPE, 4, {0x85, 0xFF, 0xFF, 0xFF}},
        {k_INTNTYPE, 8, {0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01}},
        {k_BITNTYPE, 1, {0x01}},
    };
    for (std::size_t n = 0; n < ps.size(); n++) {
        EXPECT_EQ(ps [n].type, expect [n].type) << n;
        EXPECT_EQ(ps [n].maxlen, expect [n].maxlen) << n;
        EXPECT_FALSE(ps [n].is_null) << n;
        EXPECT_EQ(ps [n].value, expect [n].value) << n;
    }
}

TEST_F(datatypes_emit, float_parameters_are_ieee754_fltn) {
    TDS_SPEC("2.2.5.5.1.5, 2.2.5.4.3", "VAL-005, DT-012");
    const tdsl::detail::sql_parameter<e_tds_data_type::FLT4TYPE> real{1.5f};
    const bytes dbl = {0, 0, 0, 0, 0, 0, 0xC0, 0xBF}; // -0.125
    const auto ps   = send({real, binding{e_tds_data_type::FLT8TYPE, bv(dbl), 8}});
    ASSERT_EQ(ps.size(), 2u);
    EXPECT_EQ(ps [0].type, k_FLTNTYPE);
    EXPECT_EQ(ps [0].maxlen, 4u);
    EXPECT_EQ(ps [0].value, (bytes{0x00, 0x00, 0xC0, 0x3F}));
    EXPECT_EQ(ps [1].type, k_FLTNTYPE);
    EXPECT_EQ(ps [1].maxlen, 8u);
    EXPECT_EQ(ps [1].value, dbl);
}

// --------------------------------------------------------------------------------
// MONEYN, DATETIMN, GUID
// --------------------------------------------------------------------------------

TEST_F(datatypes_emit, money_and_datetime_parameters_use_moneyn_and_datetimn) {
    TDS_SPEC("2.2.5.4.3, 2.2.5.5.1.4, 2.2.5.5.1.8", "DT-009, DT-010, VAL-003, VAL-004, VAL-008, "
                                                    "VAL-009");
    const bytes smallmoney = {0x39, 0x30, 0x00, 0x00};                         // 1.2345
    const bytes money      = {0xFF, 0xFF, 0xFF, 0xFF, 0xF0, 0xD8, 0xFF, 0xFF}; // -1.0000
    const bytes sdt        = {0x01, 0x00, 0x01, 0x00};                         // 1900-01-02 00:01
    const bytes dt         = {0x46, 0x2E, 0xFF, 0xFF, 0x2C, 0x01, 0x00, 0x00}; // 1753-01-01 00:00:01
    const auto ps          = send({binding{e_tds_data_type::MONEY4TYPE, bv(smallmoney), 4},
                                   binding{e_tds_data_type::MONEYTYPE, bv(money), 8},
                                   binding{e_tds_data_type::DATETIM4TYPE, bv(sdt), 4},
                                   binding{e_tds_data_type::DATETIMETYPE, bv(dt), 8}});
    ASSERT_EQ(ps.size(), 4u);
    EXPECT_EQ(ps [0].type, k_MONEYNTYPE);
    EXPECT_EQ(ps [0].maxlen, 4u) << "smallmoney is MONEYN length 4";
    EXPECT_EQ(ps [1].type, k_MONEYNTYPE);
    EXPECT_EQ(ps [1].maxlen, 8u) << "money is MONEYN length 8";
    EXPECT_EQ(ps [2].type, k_DATETIMNTYPE);
    EXPECT_EQ(ps [2].maxlen, 4u) << "smalldatetime is DATETIMN length 4";
    EXPECT_EQ(ps [3].type, k_DATETIMNTYPE);
    EXPECT_EQ(ps [3].maxlen, 8u) << "datetime is DATETIMN length 8";
    // The value bytes are the application's encoding, sent unchanged
    EXPECT_EQ(ps [0].value, smallmoney);
    EXPECT_EQ(ps [1].value, money);
    EXPECT_EQ(ps [2].value, sdt);
    EXPECT_EQ(ps [3].value, dt);
}

TEST_F(datatypes_emit, guid_parameter_is_16_bytes_in_the_given_order) {
    TDS_SPEC("2.2.5.4.3, 2.2.5.5.1.7", "DT-013, VAL-007");
    const bytes g = {0x33, 0x22, 0x11, 0x00, 0x55, 0x44, 0x77, 0x66,
                     0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF};
    const auto ps = send({binding{e_tds_data_type::GUIDTYPE, bv(g), 16}});
    ASSERT_EQ(ps.size(), 1u);
    EXPECT_EQ(ps [0].type, k_GUIDTYPE);
    EXPECT_EQ(ps [0].maxlen, 16u);
    EXPECT_EQ(ps [0].value, g) << "no byte reordering: the GUID has no specific interpretation";
}

// --------------------------------------------------------------------------------
// NULL values (GEN_NULL)
// --------------------------------------------------------------------------------

TEST_F(datatypes_emit, null_parameters_of_bytelen_types_are_gen_null) {
    TDS_SPEC("2.2.5.2.3, 2.2.5.4.3, 2.2.5.1", "STR-006, DT-017, DT-013, DT-014");
    const auto ps = send({binding{e_tds_data_type::INT4TYPE, tdsl::byte_view{}, 4},
                          binding{e_tds_data_type::MONEYTYPE, tdsl::byte_view{}, 8},
                          binding{e_tds_data_type::BITTYPE, tdsl::byte_view{}, 1},
                          binding{e_tds_data_type::GUIDTYPE, tdsl::byte_view{}, 16}});
    ASSERT_EQ(ps.size(), 4u);
    const std::uint8_t types [] = {k_INTNTYPE, k_MONEYNTYPE, k_BITNTYPE, k_GUIDTYPE};
    const std::uint32_t lens [] = {4, 8, 1, 16};
    for (std::size_t n = 0; n < ps.size(); n++) {
        EXPECT_EQ(ps [n].type, types [n]) << n;
        EXPECT_EQ(ps [n].maxlen, lens [n]) << n << ": TYPE_VARLEN keeps the type's width";
        EXPECT_TRUE(ps [n].is_null) << n << ": the value is GEN_NULL (length 0x00)";
    }
}

// --------------------------------------------------------------------------------
// Only valid lengths are sent
// --------------------------------------------------------------------------------

TEST_F(datatypes_emit, parameters_with_invalid_lengths_are_never_sent) {
    TDS_SPEC("2.2.5.4.3", "DT-016, DT-009, DT-010, DT-011, DT-012, DT-013, DT-014");
    const bytes b8(8, 0x01), b3(3, 0x01), b2(2, 0x01);
    EXPECT_TRUE(refused({binding{e_tds_data_type::INTNTYPE, bv(b3), 3}})) << "INTN length 3";
    EXPECT_TRUE(refused({binding{e_tds_data_type::FLTNTYPE, bv(b2), 2}})) << "FLTN length 2";
    EXPECT_TRUE(refused({binding{e_tds_data_type::MONEYNTYPE, bv(b2), 2}})) << "MONEYN length 2";
    EXPECT_TRUE(refused({binding{e_tds_data_type::DATETIMNTYPE, bv(b3), 3}})) << "DATETIMN length 3";
    EXPECT_TRUE(refused({binding{e_tds_data_type::BITNTYPE, bv(b2), 2}})) << "BITN length 2";
    EXPECT_TRUE(refused({binding{e_tds_data_type::GUIDTYPE, bv(b8), 8}})) << "GUID length 8";
    EXPECT_TRUE(refused({binding{e_tds_data_type::INT4TYPE, bv(b2), 4}}))
        << "an INT value that is not 4 bytes";
    // A valid parameter after the refusals is still sent correctly
    const auto ps = send({binding{e_tds_data_type::INTNTYPE, bv(b8), 8}});
    ASSERT_EQ(ps.size(), 1u);
    EXPECT_EQ(ps [0].maxlen, 8u);
}

// --------------------------------------------------------------------------------
// USHORTLEN types: regular range only (no PLP in 7.1), collation
// --------------------------------------------------------------------------------

TEST_F(datatypes_emit, character_and_binary_lengths_stay_in_the_regular_range) {
    TDS_SPEC("2.2.5.4.4, 2.2.5.1, 2.2.5.2.3", "DT-022, DT-018, STR-007");
    const std::u16string nv4000(4000, u'n');
    const bytes nv4000b = utf16(nv4000);
    const bytes vb8000(8000, 0x42);
    const auto ps = send({binding{e_tds_data_type::NVARCHARTYPE, bv(nv4000b), 0},
                          binding{e_tds_data_type::BIGVARBINTYPE, bv(vb8000), 0}});
    ASSERT_EQ(ps.size(), 2u);
    EXPECT_EQ(ps [0].type, k_NVARCHARTYPE);
    EXPECT_EQ(ps [0].maxlen, 8000u) << "nvarchar(4000) is 8000 bytes: USHORTCHARBINLEN";
    EXPECT_EQ(ps [0].value.size(), 8000u);
    EXPECT_EQ(ps [1].maxlen, 8000u);
    for (const auto & p : ps) {
        EXPECT_NE(p.maxlen, 0xFFFFu) << "0xFFFF is the PLP (max) form, introduced in TDS 7.2";
    }
    // Longer values have no USHORTLEN form in 7.1
    const bytes nv4001b = utf16(std::u16string(4001, u'n'));
    const bytes vb8001(8001, 0x42);
    EXPECT_TRUE(refused({binding{e_tds_data_type::NVARCHARTYPE, bv(nv4001b), 0}}));
    EXPECT_TRUE(refused({binding{e_tds_data_type::BIGVARBINTYPE, bv(vb8001), 0}}));
    EXPECT_TRUE(refused({binding{e_tds_data_type::BIGVARCHRTYPE, tdsl::byte_view{}, 8001}}))
        << "a declared maximum above 8000";
}

TEST_F(datatypes_emit, collation_only_on_character_types) {
    TDS_SPEC("2.2.5.6, 2.2.5.1.2", "TI-004, COL-001, COL-004, TI-005");
    const bytes c = {'a', 'b'};
    const bytes n = utf16(u"ab");
    const auto ps = send({binding{e_tds_data_type::BIGVARCHRTYPE, bv(c), 10},
                          binding{e_tds_data_type::BIGCHARTYPE, bv(c), 2},
                          binding{e_tds_data_type::NVARCHARTYPE, bv(n), 10},
                          binding{e_tds_data_type::NCHARTYPE, bv(n), 4},
                          binding{e_tds_data_type::BIGVARBINTYPE, bv(c), 10},
                          binding{e_tds_data_type::BIGBINARYTYPE, bv(c), 2}});
    ASSERT_EQ(ps.size(), 6u);
    for (std::size_t i = 0; i < 4; i++) {
        EXPECT_TRUE(ps [i].has_collation) << i << ": character types carry a 5-byte COLLATION";
    }
    EXPECT_FALSE(ps [4].has_collation);
    EXPECT_FALSE(ps [5].has_collation);
    // tdslite sends 00 00 00 00 00, which COL-004 defines as a request
    // for the raw collation: a valid value. Record what was sent.
    ::testing::Test::RecordProperty(
        "character_parameter_collation",
        hex(bytes(ps [0].collation, ps [0].collation + sizeof(ps [0].collation))));
    // The decoder consumed the whole request: TYPE_INFO lengths were right
    EXPECT_EQ(ps [5].value, c);
}

// --------------------------------------------------------------------------------
// 2.2.5.2.1 Unknown length data streams
// --------------------------------------------------------------------------------

TEST_F(datatypes_emit, sql_batch_is_a_unicode_stream_sized_by_the_packet_header) {
    TDS_SPEC("2.2.5.2.1", "STR-001");
    const std::string sql = "SELECT name FROM sys.databases WHERE database_id > 4";
    query(sql.c_str(), done(k_done_final));
    const auto & m = last_request();
    EXPECT_EQ(m.type, k_pkt_sql_batch);
    EXPECT_EQ(m.payload.size(), 2 * sql.size()) << "UNICODESTREAM: 2 bytes per character, no "
                                                   "length prefix or terminator";
    EXPECT_EQ(m.payload, utf16(std::u16string(sql.begin(), sql.end())));
}
