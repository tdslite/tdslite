/**
 * ____________________________________________________
 * Unit tests for tdslite command context
 *
 * @file   ut_tdsl_command_context.cpp
 * @author mkg <me@mustafagilor.com>
 * @date   05.10.2022
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#include <string>
#include <algorithm>
#include <tdslite/detail/tdsl_command_context.hpp>
#include <tdslite/detail/tdsl_login_context.hpp>
#include <tdslite/util/tdsl_hex_dump.hpp>

#include <gtest/gtest.h>
#include <gmock/gmock.h>

#include <vector>
#include <cstring>
#include <array>

namespace {

    struct mock_network_impl {

        template <typename T>
        inline void do_write(tdsl::span<T> data) noexcept {
            send_buffer.insert(send_buffer.end(), data.begin(), data.end());
        }

        template <typename T>
        inline void do_write(tdsl::size_t offset, tdsl::span<T> data) noexcept {

            auto beg = std::next(send_buffer.begin(), offset);
            auto end = std::next(beg, data.size_bytes());
            if (beg >= send_buffer.end() || end > send_buffer.end()) {
                return;
            }

            std::copy(data.begin(), data.end(), beg);
        }

        /**
         * Get current write offset
         */
        inline tdsl::size_t do_get_write_offset() noexcept {
            return send_buffer.size();
        }

        inline void do_send(void) noexcept {}

        // Drop the message being built (network_io_base::discard_tx())
        inline void discard_tx() noexcept {
            send_buffer.clear();
        }

        inline tdsl::detail::e_send_status
        do_send_tds_pdu(tdsl::detail::e_tds_message_type) noexcept {
            return tdsl::detail::e_send_status::success;
        }

        inline void do_receive_tds_pdu() {}

        inline void set_tds_packet_size(tdsl::uint16_t) {}

        void register_packet_data_callback(
            tdsl::uint32_t (*)(void *, tdsl::detail::e_tds_message_type,
                               tdsl::binary_reader<tdsl::endian::little> &),
            void *) {}

        std::vector<uint8_t> send_buffer;
    };
} // namespace

// --------------------------------------------------------------------------------

/**
 * The type of the unit-under-test
 */
using uut_t     = tdsl::detail::command_context<mock_network_impl>;

using tds_ctx_t = uut_t::tds_context_type;

struct tdsl_command_ctx_ut_fixture : public ::testing::Test {

    virtual void TearDown() override {
        tdsl::util::hexdump(tds_ctx.send_buffer.data(), tds_ctx.send_buffer.size());
    }

    tds_ctx_t tds_ctx;

    uut_t command_ctx{tds_ctx};
};

// --------------------------------------------------------------------------------

TEST_F(tdsl_command_ctx_ut_fixture, test_01) {
    command_ctx.execute_query(tdsl::string_view{"SELECT * FROM FOO;"});

    constexpr std::array<tdsl::uint8_t, 36> expected_packet_bytes{
        0x53, 0x00, 0x45, 0x00, 0x4c, 0x00, 0x45, 0x00, 0x43, 0x00, 0x54, 0x00,
        0x20, 0x00, 0x2a, 0x00, 0x20, 0x00, 0x46, 0x00, 0x52, 0x00, 0x4f, 0x00,
        0x4d, 0x00, 0x20, 0x00, 0x46, 0x00, 0x4f, 0x00, 0x4f, 0x00, 0x3b, 0x00};

    ASSERT_EQ(sizeof(expected_packet_bytes), tds_ctx.send_buffer.size());
    ASSERT_EQ(sizeof(expected_packet_bytes), tds_ctx.send_buffer.size());
    ASSERT_THAT(tds_ctx.send_buffer, testing::ElementsAreArray(expected_packet_bytes));
}

// --------------------------------------------------------------------------------

TEST_F(tdsl_command_ctx_ut_fixture, test_rpc) {

    tdsl::detail::sql_parameter_tinyint p1;
    tdsl::detail::sql_parameter_smallint p2;
    tdsl::detail::sql_parameter_int p3;
    tdsl::detail::sql_parameter_bigint p4         = 5;
    p4                                            = tdsl::int64_t{5};
    tdsl::detail::sql_parameter_binding params [] = {p1, p2, p3, p4};
    tdsl::uint8_t b                               = p1;
    (void) b;

    // params[0].value =
    command_ctx.execute_rpc(tdsl::string_view{"SELECT * FROM TEST WHERE a=@P1"}, params);

    // This data begins after TDS header
    std::array<tdsl::uint8_t, 6> header{// Procedure name length
                                        0xFF, 0xFF,
                                        // Special Procedure ID
                                        0x0a, 0x00, // sp_executesql(10)
                                                    // Option flags
                                        0x00, 0x00};
    std::array<tdsl::uint8_t, 10> query_typeinfo{// Name length, status flags
                                                 0x00, 0x00,
                                                 // Type (NVARCHAR)
                                                 0xE7,
                                                 // Max length (8000)
                                                 0x40, 0x1f,
                                                 // Collation info
                                                 0x00, 0x00, 0x00, 0x00, 0x00};

    tdsl::wstring_view query{u"SELECT * FROM TEST WHERE a=@P1"};
    const tdsl::uint16_t query_bytelen = tdsl::native_to_le(query.size_bytes());

    std::array<tdsl::uint8_t, 10> vardecl_typeinfo{// Name length, status flags
                                                   0x00, 0x00,
                                                   // Type (NVARCHAR)
                                                   0xE7,
                                                   // Max length (8000)
                                                   0x40, 0x1f,
                                                   // Collation info
                                                   0x00, 0x00, 0x00, 0x00, 0x00};
    tdsl::wstring_view vardecl{u"@p0 TINYINT,@p1 SMALLINT,@p2 INT,@p3 BIGINT"};
    const tdsl::uint16_t vardecl_bytelen = tdsl::native_to_le(vardecl.size_bytes());

    std::array<tdsl::uint8_t, 6> param_p0{
        0x00, 0x00, 0x26, 0x01, 0x01, 0x00,
    };
    std::array<tdsl::uint8_t, 7> param_p1{
        0x00, 0x00, 0x26, 0x02, 0x02, 0x00, 0x00,
    };
    std::array<tdsl::uint8_t, 9> param_p2{
        0x00, 0x00, 0x26, 0x04, 0x04, 0x00, 0x00, 0x00, 0x00,
    };
    std::array<tdsl::uint8_t, 13> param_p3{0x00, 0x00, 0x26, 0x08, 0x08, 0x05, 0x00,
                                           0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

    std::vector<tdsl::uint8_t> expected_packet_bytes{};

    expected_packet_bytes.insert(expected_packet_bytes.end(), header.begin(), header.end());
    expected_packet_bytes.insert(expected_packet_bytes.end(), query_typeinfo.begin(),
                                 query_typeinfo.end());
    expected_packet_bytes.insert(expected_packet_bytes.end(),
                                 reinterpret_cast<const tdsl::uint8_t *>(&query_bytelen),
                                 reinterpret_cast<const tdsl::uint8_t *>(&query_bytelen) + 2);
    expected_packet_bytes.insert(expected_packet_bytes.end(),
                                 query.rebind_cast<const char>().begin(),
                                 query.rebind_cast<const char>().end());
    expected_packet_bytes.insert(expected_packet_bytes.end(), vardecl_typeinfo.begin(),
                                 vardecl_typeinfo.end());
    expected_packet_bytes.insert(expected_packet_bytes.end(),
                                 reinterpret_cast<const tdsl::uint8_t *>(&vardecl_bytelen),
                                 reinterpret_cast<const tdsl::uint8_t *>(&vardecl_bytelen) + 2);
    expected_packet_bytes.insert(expected_packet_bytes.end(),
                                 vardecl.rebind_cast<const char>().begin(),
                                 vardecl.rebind_cast<const char>().end());

    expected_packet_bytes.insert(expected_packet_bytes.end(), param_p0.begin(), param_p0.end());
    expected_packet_bytes.insert(expected_packet_bytes.end(), param_p1.begin(), param_p1.end());
    expected_packet_bytes.insert(expected_packet_bytes.end(), param_p2.begin(), param_p2.end());
    expected_packet_bytes.insert(expected_packet_bytes.end(), param_p3.begin(), param_p3.end());

    EXPECT_THAT(tds_ctx.send_buffer, testing::ElementsAreArray(expected_packet_bytes));
    // Expected
    tdsl::util::hexdump(expected_packet_bytes.data(), expected_packet_bytes.size());
}

// --------------------------------------------------------------------------------

/**
 * Regression test: the command context must unregister the callbacks it
 * registered into the (longer-living) tds_context when it is destroyed.
 * Otherwise, a later DONE token (e.g. one received during a re-login)
 * is delivered to a dangling pointer and corrupts the stack.
 */
TEST(tdsl_command_ctx_ut, callbacks_unregistered_on_destruction) {
    tds_ctx_t tds_ctx;
    {
        uut_t command_ctx{tds_ctx};
        EXPECT_TRUE(tds_ctx.callbacks.done);
        EXPECT_TRUE(tds_ctx.callbacks.sub_token_handler);
    }
    EXPECT_FALSE(tds_ctx.callbacks.done);
    EXPECT_FALSE(tds_ctx.callbacks.sub_token_handler);

    // Must be a no-op now (was a stack-use-after-scope write before the fix)
    tds_ctx.callbacks.done(tdsl::tds_done_token{});
}

// --------------------------------------------------------------------------------
// RPC parameter declarations and validation
// --------------------------------------------------------------------------------

namespace {

    /**
     * sql_parameter_binding has a default member initializer, so it isn't an
     * aggregate (no brace initialization) in C++11.
     */
    inline tdsl::detail::sql_parameter_binding make_binding(tdsl::detail::e_tds_data_type type,
                                                            tdsl::byte_view value,
                                                            tdsl::uint32_t type_size) {
        tdsl::detail::sql_parameter_binding pb{};
        pb.type      = type;
        pb.value     = value;
        pb.type_size = type_size;
        return pb;
    }

    /**
     * UTF-16LE bytes of an ASCII string
     */
    inline std::vector<tdsl::uint8_t> u16le(const std::string & s) {
        std::vector<tdsl::uint8_t> r;
        for (const char c : s) {
            r.push_back(static_cast<tdsl::uint8_t>(c));
            r.push_back(0x00);
        }
        return r;
    }

    /**
     * Whether the sent request contains the parameter declaration
     * string @p decl
     */
    inline bool request_contains(const std::vector<tdsl::uint8_t> & buf, const std::string & decl) {
        const auto needle = u16le(decl);
        return std::search(buf.begin(), buf.end(), needle.begin(), needle.end()) != buf.end();
    }

    struct rpc_param_fixture : public ::testing::Test {
        uut_t::execute_rpc_result rpc(tdsl::detail::sql_parameter_binding pb) {
            tdsl::detail::sql_parameter_binding params [] = {pb};
            return command_ctx.execute_rpc(tdsl::string_view{"SELECT @p0"}, params);
        }

        tds_ctx_t tds_ctx;
        uut_t command_ctx{tds_ctx};
    };

    const std::u16string k_hello = u"hello";
} // namespace

// The NVARCHAR length used to be the byte count (NVARCHAR(10) for 5 chars)
TEST_F(rpc_param_fixture, nvarchar_length_is_in_characters) {
    tdsl::detail::sql_parameter_nvarchar p{};
    p = tdsl::wstring_view{k_hello.data(), static_cast<tdsl::uint32_t>(k_hello.size())};
    (void) rpc(p);
    EXPECT_TRUE(request_contains(tds_ctx.send_buffer, "@p0 NVARCHAR(5)"));
}

// Empty strings used to be declared as NVARCHAR(0)/VARCHAR(0), which are invalid
TEST_F(rpc_param_fixture, empty_string_is_declared_with_length_one) {
    tdsl::detail::sql_parameter_nvarchar p{};
    p = tdsl::wstring_view{u""};
    (void) rpc(p);
    EXPECT_TRUE(request_contains(tds_ctx.send_buffer, "@p0 NVARCHAR(1)"));

    tds_ctx.send_buffer.clear();
    tdsl::detail::sql_parameter_varchar v{};
    v = tdsl::string_view{""};
    (void) rpc(v);
    EXPECT_TRUE(request_contains(tds_ctx.send_buffer, "@p0 VARCHAR(1)"));
}

TEST_F(rpc_param_fixture, longest_nvarchar_is_accepted) {
    const std::u16string s(4000, u'x');
    tdsl::detail::sql_parameter_nvarchar p{};
    p = tdsl::wstring_view{s.data(), static_cast<tdsl::uint32_t>(s.size())};
    (void) rpc(p);
    EXPECT_TRUE(request_contains(tds_ctx.send_buffer, "@p0 NVARCHAR(4000)"));
}

// Values longer than 8000 bytes used to be sent with a truncated length
TEST_F(rpc_param_fixture, too_long_values_are_rejected) {
    const std::u16string s(4001, u'x');
    tdsl::detail::sql_parameter_nvarchar p{};
    p            = tdsl::wstring_view{s.data(), static_cast<tdsl::uint32_t>(s.size())};
    const auto r = rpc(p);
    ASSERT_FALSE(static_cast<bool>(r));
    EXPECT_EQ(tdsl::detail::e_rpc_error_code::invalid_parameter, r.error());
    EXPECT_TRUE(tds_ctx.send_buffer.empty()) << "nothing must be written";

    const std::vector<tdsl::uint8_t> b(8001, 0x01);
    tdsl::detail::sql_parameter_varbinary vb{};
    vb            = tdsl::byte_view{b.data(), static_cast<tdsl::uint32_t>(b.size())};
    const auto r2 = rpc(vb);
    ASSERT_FALSE(static_cast<bool>(r2));
    EXPECT_EQ(tdsl::detail::e_rpc_error_code::invalid_parameter, r2.error());
}

// These used to trap (TDSL_CANNOT_HAPPEN / TDSL_NOT_YET_IMPLEMENTED)
TEST_F(rpc_param_fixture, unsupported_parameters_are_rejected) {
    const tdsl::uint8_t three [3]                    = {1, 2, 3};
    const tdsl::uint8_t five [5]                     = {1, 0, 0, 0, 0};
    const tdsl::uint8_t four [4]                     = {0x61, 0x00, 0x62, 0x00};

    const tdsl::detail::sql_parameter_binding bad [] = {
        // INTN with an invalid size
        make_binding(tdsl::detail::e_tds_data_type::INTNTYPE, tdsl::byte_view{three}, 3),
        // DECIMAL
        make_binding(tdsl::detail::e_tds_data_type::DECIMALNTYPE, tdsl::byte_view{five}, 5),
        // TEXT
        make_binding(tdsl::detail::e_tds_data_type::NTEXTTYPE, tdsl::byte_view{four}, 4),
        // Unknown type
        make_binding(static_cast<tdsl::detail::e_tds_data_type>(0xF1), tdsl::byte_view{four}, 4),
        // GUID with a wrong size
        make_binding(tdsl::detail::e_tds_data_type::GUIDTYPE, tdsl::byte_view{four}, 4),
        // NVARCHAR with an odd byte count
        make_binding(tdsl::detail::e_tds_data_type::NVARCHARTYPE, tdsl::byte_view{three}, 3),
    };
    for (const auto & pb : bad) {
        SCOPED_TRACE(static_cast<int>(pb.type));
        tds_ctx.send_buffer.clear();
        const auto r = rpc(pb);
        ASSERT_FALSE(static_cast<bool>(r));
        EXPECT_EQ(tdsl::detail::e_rpc_error_code::invalid_parameter, r.error());
        EXPECT_TRUE(tds_ctx.send_buffer.empty());
    }
}

// MONEY and BIT(N) used to trap in the declaration writer
TEST_F(rpc_param_fixture, money_and_bitn_parameters_are_declared) {
    const tdsl::uint8_t eight [8] = {0};
    const tdsl::uint8_t one [1]   = {1};
    (void) rpc(make_binding(tdsl::detail::e_tds_data_type::MONEYNTYPE, tdsl::byte_view{eight}, 8));
    EXPECT_TRUE(request_contains(tds_ctx.send_buffer, "@p0 MONEY"));
    tds_ctx.send_buffer.clear();
    (void) rpc(make_binding(tdsl::detail::e_tds_data_type::BITNTYPE, tdsl::byte_view{one}, 1));
    EXPECT_TRUE(request_contains(tds_ctx.send_buffer, "@p0 BIT"));
}

// prepexec used to trap (TDSL_NOT_YET_IMPLEMENTED)
TEST_F(rpc_param_fixture, prepexec_mode_is_rejected) {
    const auto r = command_ctx.execute_rpc(tdsl::string_view{"SELECT 1"}, {},
                                           tdsl::detail::e_rpc_mode::prepexec);
    ASSERT_FALSE(static_cast<bool>(r));
    EXPECT_EQ(tdsl::detail::e_rpc_error_code::invalid_mode, r.error());
    EXPECT_TRUE(tds_ctx.send_buffer.empty());
}

// The command is sent as NVARCHAR(4000)
TEST_F(rpc_param_fixture, command_longer_than_4000_chars_is_rejected) {
    const std::string cmd(4001, ' ');
    const auto r = command_ctx.execute_rpc(
        tdsl::string_view{cmd.data(), static_cast<tdsl::uint32_t>(cmd.size())});
    ASSERT_FALSE(static_cast<bool>(r));
    EXPECT_EQ(tdsl::detail::e_rpc_error_code::request_too_large, r.error());
    EXPECT_TRUE(tds_ctx.send_buffer.empty());
}

// The parameter declarations ("@p0 INT,@p1 INT,...") are sent as
// NVARCHAR(4000) too. Longer ones used to be sent anyway, and the server
// rejected the request (error 8016, the RPC stream is incorrect).
TEST_F(rpc_param_fixture, parameter_declarations_longer_than_4000_chars_are_rejected) {
    // The most INT parameters whose declarations fit in 4000 characters
    std::string decls;
    std::size_t fit = 0;
    for (;; fit++) {
        const std::string next = (fit ? "," : "") + std::string{"@p"} + std::to_string(fit) + " INT";
        if (decls.size() + next.size() > 4000) {
            break;
        }
        decls += next;
    }

    std::vector<tdsl::detail::sql_parameter_int> ints(fit + 1);
    std::vector<tdsl::detail::sql_parameter_binding> params;
    for (auto & i : ints) {
        params.push_back(i);
    }

    {
        const auto r = command_ctx.execute_rpc(
            tdsl::string_view{"SELECT 1"},
            tdsl::span<tdsl::detail::sql_parameter_binding>{params.data(), fit});
        // Sent (the mock gives no response, so it can't succeed)
        EXPECT_TRUE(r || r.error() != tdsl::detail::e_rpc_error_code::request_too_large);
        EXPECT_TRUE(request_contains(tds_ctx.send_buffer, decls));
    }

    tds_ctx.send_buffer.clear();
    {
        const auto r = command_ctx.execute_rpc(
            tdsl::string_view{"SELECT 1"},
            tdsl::span<tdsl::detail::sql_parameter_binding>{params.data(), fit + 1});
        ASSERT_FALSE(static_cast<bool>(r));
        EXPECT_EQ(tdsl::detail::e_rpc_error_code::request_too_large, r.error());
        EXPECT_TRUE(tds_ctx.send_buffer.empty());
    }
}

// --------------------------------------------------------------------------------
// Strict (TDS 8.0) connections: the server uses the TDS 7.2+ framing.

namespace {

    /**
     * Mock network implementation that answers every request with a canned
     * response, and reports itself as strict or not
     */
    template <bool Strict>
    struct mock_replying_network_impl : public mock_network_impl {
        inline bool is_strict_encryption() const noexcept {
            return Strict;
        }

        void register_packet_data_callback(
            tdsl::uint32_t (*cb)(void *, tdsl::detail::e_tds_message_type,
                                 tdsl::binary_reader<tdsl::endian::little> &),
            void * uptr) {
            packet_cb   = cb;
            packet_uptr = uptr;
        }

        inline void do_receive_tds_pdu() {
            tdsl::binary_reader<tdsl::endian::little> rr{
                tdsl::byte_view{response.data(), response.size()}
            };
            needed_bytes =
                packet_cb(packet_uptr, tdsl::detail::e_tds_message_type::tabular_result, rr);
        }

        tdsl::uint32_t (*packet_cb)(void *, tdsl::detail::e_tds_message_type,
                                    tdsl::binary_reader<tdsl::endian::little> &) = nullptr;
        void * packet_uptr                                                       = nullptr;
        std::vector<tdsl::uint8_t> response;
        // What the parser said it still needs after the last response; 0
        // when it consumed the response completely
        tdsl::uint32_t needed_bytes = {0};
    };

    // Login response: LOGINACK, then a DONE with a 32-bit row count. That's
    // the 7.1 framing, which SQL Server uses for the login response on
    // strict connections too.
    const std::vector<tdsl::uint8_t> k_login_response{
        0xAD, 0x0C, 0x00,             // LOGINACK, 12 bytes
        0x01,                         // interface
        0x71, 0x00, 0x00, 0x01,       // TDS version
        0x01, 'x',  0x00,             // program name
        0x10, 0x00, 0x00, 0x00,       // program version
        0xFD, 0x00, 0x00, 0x00, 0x00, // DONE
        0x00, 0x00, 0x00, 0x00        // row count (32 bits)
    };

    // ALL_HEADERS with one transaction descriptor header
    constexpr std::array<tdsl::uint8_t, 22> k_all_headers{
        0x16, 0x00, 0x00, 0x00,                         // total length (22)
        0x12, 0x00, 0x00, 0x00,                         // header length (18)
        0x02, 0x00,                                     // transaction descriptor
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // no transaction
        0x01, 0x00, 0x00, 0x00                          // one outstanding request
    };

    template <bool Strict>
    struct strict_fixture : public ::testing::Test {
        using net_t   = mock_replying_network_impl<Strict>;
        using cc_t    = tdsl::detail::command_context<net_t>;
        using ctx_t   = typename cc_t::tds_context_type;
        using login_t = tdsl::detail::login_context<net_t>;

        // Log in first: the framing switches after the login
        void SetUp() override {
            ASSERT_FALSE(tds_ctx.uses_tds72_framing());
            tds_ctx.response = k_login_response;
            {
                login_t login{tds_ctx};
                typename login_t::login_parameters params;
                params.server_name = "localhost";
                params.db_name     = "test";
                params.user_name   = "sa";
                params.password    = "test";
                params.client_name = "unit test";
                ASSERT_EQ(login.do_login(params), login_t::e_login_status::success);
            }
            // The login response is parsed completely, its DONE included
            ASSERT_EQ(tds_ctx.needed_bytes, 0u);
            ASSERT_EQ(tds_ctx.uses_tds72_framing(), Strict);
            tds_ctx.send_buffer.clear();
        }

        ctx_t tds_ctx;
        cc_t command_ctx{tds_ctx};
    };

    using strict_command_ctx_ut_fixture     = strict_fixture<true>;
    using non_strict_command_ctx_ut_fixture = strict_fixture<false>;

} // namespace

TEST_F(strict_command_ctx_ut_fixture, sql_batch_starts_with_all_headers) {
    tds_ctx.response = {0xFD, 0x00, 0x00, 0xC1, 0x00, 0, 0, 0, 0, 0, 0, 0, 0};
    command_ctx.execute_query(tdsl::string_view{"SELECT 1"});

    const auto & sent = tds_ctx.send_buffer;
    ASSERT_EQ(sent.size(), k_all_headers.size() + 16);
    EXPECT_TRUE(std::equal(k_all_headers.begin(), k_all_headers.end(), sent.begin()));
    // Then the query text
    EXPECT_EQ(sent [22], 'S');
    EXPECT_EQ(sent [23], 0x00);
}

// --------------------------------------------------------------------------------

TEST_F(strict_command_ctx_ut_fixture, rpc_starts_with_all_headers) {
    tds_ctx.response = {0xFD, 0x00, 0x00, 0xE0, 0x00, 0, 0, 0, 0, 0, 0, 0, 0};
    tdsl::detail::sql_parameter_int p0{1};
    tdsl::detail::sql_parameter_binding params [] = {p0};
    command_ctx.execute_rpc(tdsl::string_view{"SELECT @p0"}, params);

    const auto & sent = tds_ctx.send_buffer;
    ASSERT_GT(sent.size(), k_all_headers.size() + 2);
    EXPECT_TRUE(std::equal(k_all_headers.begin(), k_all_headers.end(), sent.begin()));
    // Then the procedure name length (0xFFFF: special procedure ID)
    EXPECT_EQ(sent [22], 0xFF);
    EXPECT_EQ(sent [23], 0xFF);
}

// --------------------------------------------------------------------------------

TEST_F(strict_command_ctx_ut_fixture, done_token_has_64_bit_row_count) {
    // DONE: status DONE_COUNT, curcmd INSERT (0xC3), row count 5 (8 bytes),
    // followed by a second DONE to make sure the parser stays in sync
    tds_ctx.response = {0xFD, 0x11, 0x00, 0xC3, 0x00, 0x05, 0, 0, 0, 0, 0, 0, 0,
                        0xFD, 0x10, 0x00, 0xC3, 0x00, 0x07, 0, 0, 0, 0, 0, 0, 0};
    const auto r     = command_ctx.execute_query(tdsl::string_view{"INSERT ..."});
    ASSERT_TRUE(r);
    EXPECT_EQ(r.affected_rows, 7u);
}

// --------------------------------------------------------------------------------

TEST_F(strict_command_ctx_ut_fixture, huge_row_count_is_capped) {
    // 2^32 rows do not fit the 32-bit counter
    tds_ctx.response = {0xFD, 0x10, 0x00, 0xC3, 0x00, 0, 0, 0, 0, 0x01, 0, 0, 0};
    const auto r     = command_ctx.execute_query(tdsl::string_view{"UPDATE ..."});
    ASSERT_TRUE(r);
    EXPECT_EQ(r.affected_rows, 0xFFFFFFFFu);
}

// --------------------------------------------------------------------------------

TEST_F(non_strict_command_ctx_ut_fixture, no_all_headers_and_32_bit_row_count) {
    tds_ctx.response = {0xFD, 0x11, 0x00, 0xC3, 0x00, 0x05, 0, 0, 0,
                        0xFD, 0x10, 0x00, 0xC3, 0x00, 0x07, 0, 0, 0};
    const auto r     = command_ctx.execute_query(tdsl::string_view{"SELECT 1"});
    ASSERT_TRUE(r);
    EXPECT_EQ(r.affected_rows, 7u);
    // Just the query text
    EXPECT_EQ(tds_ctx.send_buffer.size(), 16u);
}

// --------------------------------------------------------------------------------

TEST_F(strict_command_ctx_ut_fixture, failed_login_resets_the_framing) {
    // No LOGINACK this time
    tds_ctx.response = {0xFD, 0x02, 0x00, 0x00, 0x00, 0, 0, 0, 0};
    login_t login{tds_ctx};
    login_t::login_parameters params;
    params.server_name = "localhost";
    params.db_name     = "test";
    params.user_name   = "sa";
    params.password    = "wrong";
    params.client_name = "unit test";
    EXPECT_EQ(login.do_login(params), login_t::e_login_status::failure);
    EXPECT_FALSE(tds_ctx.uses_tds72_framing());
}
