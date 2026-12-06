/**
 * _________________________________________________
 * TDS 7.1 conformance harness: byte-level helpers
 *
 * Deliberately independent of tdslite's own binary
 * reader/writer, so that a bug there can't hide a
 * bug in the code under test.
 *
 * @file   wire.hpp
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#ifndef TDSL_CONFORMANCE_WIRE_HPP
#define TDSL_CONFORMANCE_WIRE_HPP

#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>
#include <initializer_list>
#include <stdexcept>
#include <sstream>
#include <iomanip>

namespace tds71 {

    using bytes = std::vector<std::uint8_t>;

    // --------------------------------------------------------------------------------
    // Writing
    // --------------------------------------------------------------------------------

    /**
     * Append-only byte sink with explicit-endianness writers.
     *
     * MS-TDS 2.2.5.1.1: integers are little-endian unless
     * otherwise specified (the packet header's Length and
     * SPID fields are big-endian, 2.2.3.1).
     */
    struct writer {
        bytes buf;

        writer & u8(std::uint8_t v) {
            buf.push_back(v);
            return *this;
        }

        writer & u16le(std::uint16_t v) {
            buf.push_back(static_cast<std::uint8_t>(v & 0xFF));
            buf.push_back(static_cast<std::uint8_t>(v >> 8));
            return *this;
        }

        writer & u16be(std::uint16_t v) {
            buf.push_back(static_cast<std::uint8_t>(v >> 8));
            buf.push_back(static_cast<std::uint8_t>(v & 0xFF));
            return *this;
        }

        writer & u32le(std::uint32_t v) {
            for (int i = 0; i < 4; i++) {
                buf.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF));
            }
            return *this;
        }

        writer & u32be(std::uint32_t v) {
            for (int i = 3; i >= 0; i--) {
                buf.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF));
            }
            return *this;
        }

        writer & u64le(std::uint64_t v) {
            for (int i = 0; i < 8; i++) {
                buf.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF));
            }
            return *this;
        }

        writer & raw(const bytes & b) {
            buf.insert(buf.end(), b.begin(), b.end());
            return *this;
        }

        writer & raw(std::initializer_list<std::uint8_t> b) {
            buf.insert(buf.end(), b.begin(), b.end());
            return *this;
        }

        /**
         * UCS-2 (UTF-16LE) code units of an ASCII/UTF-16 string, no length
         */
        writer & ucs2(const std::u16string & s) {
            for (char16_t c : s) {
                u16le(static_cast<std::uint16_t>(c));
            }
            return *this;
        }

        /**
         * B_VARCHAR (2.2.5.1): BYTELEN character count, then UCS-2 characters
         */
        writer & b_varchar(const std::u16string & s) {
            u8(static_cast<std::uint8_t>(s.size()));
            return ucs2(s);
        }

        /**
         * US_VARCHAR (2.2.5.1): USHORTLEN character count, then UCS-2 characters
         */
        writer & us_varchar(const std::u16string & s) {
            u16le(static_cast<std::uint16_t>(s.size()));
            return ucs2(s);
        }

        /**
         * B_VARBYTE (2.2.5.1): BYTELEN byte count, then the bytes
         */
        writer & b_varbyte(const bytes & b) {
            u8(static_cast<std::uint8_t>(b.size()));
            return raw(b);
        }

        std::size_t size() const {
            return buf.size();
        }
    };

    // --------------------------------------------------------------------------------
    // Reading
    // --------------------------------------------------------------------------------

    /**
     * Thrown when a client message is shorter than its own
     * fields say. Tests treat it as a conformance failure.
     */
    struct truncated : std::runtime_error {
        using std::runtime_error::runtime_error;
    };

    /**
     * Bounds-checked cursor over a byte vector.
     */
    struct reader {
        const bytes & buf;
        std::size_t pos = 0;

        explicit reader(const bytes & b, std::size_t start = 0) : buf(b), pos(start) {}

        void need(std::size_t n, const char * what) const {
            if (pos + n > buf.size()) {
                std::ostringstream os;
                os << "truncated while reading " << what << " at offset " << pos << " (need " << n
                   << ", have " << (buf.size() - pos) << ")";
                throw truncated(os.str());
            }
        }

        std::uint8_t u8(const char * what = "u8") {
            need(1, what);
            return buf [pos++];
        }

        std::uint16_t u16le(const char * what = "u16le") {
            need(2, what);
            std::uint16_t v = static_cast<std::uint16_t>(buf [pos] | (buf [pos + 1] << 8));
            pos += 2;
            return v;
        }

        std::uint16_t u16be(const char * what = "u16be") {
            need(2, what);
            std::uint16_t v = static_cast<std::uint16_t>((buf [pos] << 8) | buf [pos + 1]);
            pos += 2;
            return v;
        }

        std::uint32_t u32le(const char * what = "u32le") {
            need(4, what);
            std::uint32_t v = 0;
            for (int i = 3; i >= 0; i--) {
                v = (v << 8) | buf [pos + static_cast<std::size_t>(i)];
            }
            pos += 4;
            return v;
        }

        std::uint32_t u32be(const char * what = "u32be") {
            need(4, what);
            std::uint32_t v = 0;
            for (int i = 0; i < 4; i++) {
                v = (v << 8) | buf [pos + static_cast<std::size_t>(i)];
            }
            pos += 4;
            return v;
        }

        bytes take(std::size_t n, const char * what = "bytes") {
            need(n, what);
            bytes r(buf.begin() + static_cast<std::ptrdiff_t>(pos),
                    buf.begin() + static_cast<std::ptrdiff_t>(pos + n));
            pos += n;
            return r;
        }

        std::u16string ucs2(std::size_t chars, const char * what = "ucs2") {
            need(chars * 2, what);
            std::u16string s;
            for (std::size_t i = 0; i < chars; i++) {
                s.push_back(static_cast<char16_t>(buf [pos] | (buf [pos + 1] << 8)));
                pos += 2;
            }
            return s;
        }

        std::u16string b_varchar(const char * what = "B_VARCHAR") {
            const auto n = u8(what);
            return ucs2(n, what);
        }

        std::u16string us_varchar(const char * what = "US_VARCHAR") {
            const auto n = u16le(what);
            return ucs2(n, what);
        }

        std::size_t remaining() const {
            return buf.size() - pos;
        }
    };

    // --------------------------------------------------------------------------------
    // Diagnostics
    // --------------------------------------------------------------------------------

    inline std::string hex(const bytes & b, std::size_t max = 256) {
        std::ostringstream os;
        os << std::hex << std::setfill('0');
        for (std::size_t i = 0; i < b.size() && i < max; i++) {
            os << (i ? " " : "") << std::setw(2) << static_cast<unsigned>(b [i]);
        }
        if (b.size() > max) {
            os << " ... (" << std::dec << b.size() << " bytes)";
        }
        return os.str();
    }

    inline std::string narrow(const std::u16string & s) {
        std::string r;
        for (char16_t c : s) {
            r.push_back(c < 0x80 ? static_cast<char>(c) : '?');
        }
        return r;
    }

    inline bytes concat(std::initializer_list<bytes> parts) {
        bytes r;
        for (const auto & p : parts) {
            r.insert(r.end(), p.begin(), p.end());
        }
        return r;
    }

} // namespace tds71

#endif
