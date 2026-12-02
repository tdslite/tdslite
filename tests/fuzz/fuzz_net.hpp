/**
 * ____________________________________________________
 * A tdslite network backend for fuzzing: what the server
 * "sends" is the fuzzer's input, and what tdslite sends is
 * dropped. Once the input runs out, the connection is
 * gone, as if the server had closed it.
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#pragma once

#include <tdslite/tdslite.hpp>
#include <tdslite-net/base/network_io_base.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace tdsl_fuzz {

    struct fuzz_net : public tdsl::net::network_io_base<fuzz_net> {
        using network_io_result = typename network_io_base<fuzz_net>::network_io_result;

        explicit fuzz_net(tdsl::byte_span buf) noexcept {
            this->network_buffer = tdsl::tdsl_buffer_object{buf};
        }

        /// The bytes the server sends, read in order. They must outlive
        /// the connection.
        void set_input(const uint8_t * data, size_t size) noexcept {
            input     = data;
            remaining = size;
        }

        /// Whether to act as a TDS 8.0 strict (TLS) connection, which
        /// switches tdslite to the TDS 7.2 framing after the login
        bool strict = false;

        bool is_strict_encryption() const noexcept {
            return strict;
        }

        template <typename T>
        tdsl::expected<tdsl::traits::true_type, int> do_connect(T, tdsl::uint16_t) noexcept {
            this->network_buffer.get_writer()->reset();
            connected = true;
            return tdsl::traits::true_type{};
        }

        tdsl::int32_t do_disconnect() noexcept {
            connected = false;
            return 0;
        }

        tdsl::int32_t do_send(tdsl::byte_view, tdsl::byte_view) noexcept {
            return connected ? 0 : -1;
        }

        network_io_result do_recv(tdsl::uint32_t amount, tdsl::byte_span dst) noexcept {
            if (not connected || amount > dst.size_bytes()) {
                return tdsl::unexpected(-1);
            }
            if (amount > remaining) {
                // The server "closed the connection" mid-packet
                connected = false;
                return tdsl::unexpected(-2);
            }
            std::memcpy(dst.data(), input, amount);
            input += amount;
            remaining -= amount;
            return amount;
        }

        network_io_result do_recv(tdsl::uint32_t amount) noexcept {
            auto writer = this->network_buffer.get_writer();
            if (amount > writer->remaining_bytes()) {
                return tdsl::unexpected(-3);
            }
            auto result = do_recv(amount, writer->free_span());
            if (result) {
                writer->advance(static_cast<tdsl::int32_t>(amount));
            }
            return result;
        }

    private:
        const uint8_t * input = nullptr;
        size_t remaining      = 0;
        bool connected        = false;
    };

    using driver = tdsl::driver<fuzz_net>;

    /// Reads the fuzzer's input from the front. Past its end, reads give
    /// zeros and empty views.
    struct input_reader {
        const uint8_t * data;
        size_t size;

        uint8_t u8() noexcept {
            return size ? (size--, *data++) : 0;
        }

        uint16_t u16() noexcept {
            const uint16_t lo = u8();
            return static_cast<uint16_t>(lo | (u8() << 8));
        }

        uint32_t u32() noexcept {
            const uint32_t lo = u16();
            return lo | (static_cast<uint32_t>(u16()) << 16);
        }

        /// Up to n bytes
        const uint8_t * take(size_t & n) noexcept {
            n = n < size ? n : size;
            const uint8_t * p = data;
            data += n;
            size -= n;
            return p;
        }
    };

    // --------------------------------------------------------------------------------

    /// How many more allocations succeed: below zero, all of them. The
    /// fuzzer sets it to test the handling of allocation failures.
    inline long & alloc_budget() noexcept {
        static long budget = -1;
        return budget;
    }

    inline void * budget_malloc(unsigned long n) noexcept {
        long & budget = alloc_budget();
        if (budget == 0) {
            return nullptr;
        }
        if (budget > 0) {
            budget--;
        }
        return std::malloc(n);
    }

    inline void budget_free(void * p) noexcept {
        std::free(p);
    }

    /// The second option byte of the query and request targets:
    ///   bit 0: read column names
    ///   bits 1-7: if non-zero, allocations fail after (n - 1) of them
    inline void apply_options2(driver & d, uint8_t options2) noexcept {
        static const bool installed =
            (tdsl::tdslite_malloc_free(&budget_malloc, &budget_free), true);
        (void) installed;
        d.option_set_read_column_names((options2 & 1) != 0);
        const long n      = options2 >> 1;
        alloc_budget()    = n ? n - 1 : -1;
    }

    /// Reads every byte of each field, and converts it the ways a program
    /// would: AddressSanitizer then sees any read beyond the data
    inline void read_row(void *, const tdsl::tds_colmetadata_token & colmd,
                         const tdsl::tdsl_row & row) noexcept {
        volatile uint32_t sink = 0;
        sink                   = sink + colmd.columns.size();
        for (const auto & name : colmd.column_names) {
            for (const char16_t c : name) {
                sink = sink + c;
            }
        }
        for (const auto & field : row) {
            if (field.is_null()) {
                continue;
            }
            const auto n = field.size_bytes();
            const auto * p = field.data();
            for (uint32_t i = 0; i < n; i++) {
                sink = sink + p [i];
            }
            switch (n) {
                case 1:
                    sink = sink + field.as<tdsl::uint8_t>();
                    break;
                case 2:
                    sink = sink + static_cast<uint32_t>(field.as<tdsl::int16_t>());
                    break;
                case 4:
                    sink = sink + static_cast<uint32_t>(field.as<tdsl::int32_t>());
                    break;
                case 8:
                    sink = sink + static_cast<uint32_t>(field.as<tdsl::int64_t>());
                    break;
                default:
                    break;
            }
            for (const char16_t c : field.as<tdsl::u16le_view>()) {
                sink = sink + c;
            }
            for (const char c : field.as<tdsl::char_view>()) {
                sink = sink + static_cast<uint8_t>(c);
            }
            // Every typed conversion, whatever the column's type: a program
            // may ask for the wrong one, and each must cope with any bytes
            const auto dec = field.as<tdsl::sql_decimal>();
            sink           = sink + dec.is_valid() + static_cast<uint32_t>(dec.integer()) +
                   static_cast<uint32_t>(dec.fraction());
            const auto money = field.as<tdsl::sql_money>();
            sink = sink + static_cast<uint32_t>(money.integer()) +
                   static_cast<uint32_t>(money.fraction()) + static_cast<uint32_t>(money.raw());
            sink = sink + static_cast<uint32_t>(field.as<tdsl::sql_datetime>().to_unix_timestamp());
            sink = sink +
                   static_cast<uint32_t>(field.as<tdsl::sql_smalldatetime>().to_unix_timestamp());
        }
    }

    /// Reads every part of an INFO or ERROR token
    inline void read_info(void *, const tdsl::tds_info_token & token) noexcept {
        volatile uint32_t sink = token.number + token.state + token.class_ + token.line_number;
        for (const char16_t c : token.msgtext) {
            sink = sink + c;
        }
        for (const char16_t c : token.server_name) {
            sink = sink + c;
        }
        for (const char16_t c : token.proc_name) {
            sink = sink + c;
        }
        (void) sink;
    }

    /// A login response: LOGINACK (TDS 7.1, program "x") and DONE, in one
    /// packet. The query target logs in with it before its input.
    static const uint8_t canned_login [] = {
        // Packet header: tabular result, end of message, 32 bytes
        0x04, 0x01, 0x00, 0x20, 0x00, 0x00, 0x01, 0x00,
        // LOGINACK, 12 bytes: interface, TDS version, "x", version 16.0.0.0
        0xAD, 0x0C, 0x00, 0x01, 0x71, 0x00, 0x00, 0x01, 0x01, 'x', 0x00, 0x10, 0x00, 0x00, 0x00,
        // DONE: status, command, row count (32-bit before TDS 7.2)
        0xFD, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

    inline driver::connection_parameters login_parameters() noexcept {
        driver::connection_parameters p;
        p.server_name         = "fuzz";
        p.user_name           = "sa";
        p.password            = "fuzz";
        p.db_name             = "tempdb";
        p.conn_retry_count    = 1;
        p.conn_retry_delay_ms = 0;
        return p;
    }

} // namespace tdsl_fuzz
