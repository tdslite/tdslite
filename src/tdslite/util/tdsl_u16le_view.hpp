/**
 * ____________________________________________________
 * Read-only view of a UTF-16LE (UCS-2LE) string in a byte buffer.
 *
 * @file   tdsl_u16le_view.hpp
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#ifndef TDSL_UTIL_U16LE_VIEW_HPP
#define TDSL_UTIL_U16LE_VIEW_HPP

#include <tdslite/util/tdsl_span.hpp>
#include <tdslite/util/tdsl_macrodef.hpp>

namespace tdsl {

    /**
     * Non-owning view of a UTF-16LE string stored in a byte buffer, such as
     * a string in a server response.
     *
     * Strings in a TDS message are not aligned to 2 bytes, so they can't be
     * read through a `const char16_t *` (a misaligned load is undefined
     * behavior, and faults on some CPUs). This view keeps the bytes as they
     * are and builds each code unit from two bytes when it is read, which
     * also gives the right value on big-endian hosts.
     *
     * Iterating yields `char16_t` values:
     *
     *     for (char16_t ch : token.msgtext) { ... }
     *
     * Use copy_to() to get the string into a `char16_t` array.
     */
    struct u16le_view {
        using value_type = char16_t;
        using size_type  = tdsl::byte_view::size_type;

        struct const_iterator {
            inline constexpr const_iterator(const tdsl::uint8_t * p) noexcept : pos(p) {}

            inline TDSL_NODISCARD constexpr char16_t operator*() const noexcept {
                return static_cast<char16_t>(pos [0] | (pos [1] << 8));
            }

            inline const_iterator & operator++() noexcept {
                pos += 2;
                return *this;
            }

            inline const_iterator operator++(int) noexcept {
                const_iterator prev = *this;
                pos += 2;
                return prev;
            }

            inline TDSL_NODISCARD constexpr bool
            operator==(const const_iterator & other) const noexcept {
                return pos == other.pos;
            }

            inline TDSL_NODISCARD constexpr bool
            operator!=(const const_iterator & other) const noexcept {
                return pos != other.pos;
            }

        private:
            const tdsl::uint8_t * pos;
        };

        // --------------------------------------------------------------------------------

        inline constexpr u16le_view() noexcept = default;

        /**
         * @param [in] bytes UTF-16LE encoded string. A trailing odd byte is ignored.
         */
        inline explicit constexpr u16le_view(tdsl::byte_view bytes) noexcept :
            raw(bytes.data(), bytes.size_bytes() - (bytes.size_bytes() % 2)) {}

        // --------------------------------------------------------------------------------

        /**
         * Number of UTF-16 code units
         */
        inline TDSL_NODISCARD constexpr size_type size() const noexcept {
            return raw.size_bytes() / 2;
        }

        inline TDSL_NODISCARD constexpr size_type size_bytes() const noexcept {
            return raw.size_bytes();
        }

        inline TDSL_NODISCARD constexpr bool empty() const noexcept {
            return raw.size_bytes() == 0;
        }

        /**
         * Code unit at @p index (must be less than size())
         */
        inline TDSL_NODISCARD constexpr char16_t operator[](size_type index) const noexcept {
            return static_cast<char16_t>(raw.data() [index * 2] | (raw.data() [index * 2 + 1] << 8));
        }

        inline TDSL_NODISCARD const_iterator begin() const noexcept {
            return const_iterator{raw.data()};
        }

        inline TDSL_NODISCARD const_iterator end() const noexcept {
            return const_iterator{raw.data() + raw.size_bytes()};
        }

        /**
         * The underlying UTF-16LE bytes
         */
        inline TDSL_NODISCARD constexpr tdsl::byte_view bytes() const noexcept {
            return raw;
        }

        /**
         * Copy up to @p capacity code units to @p dst
         *
         * @returns Number of code units copied
         */
        inline size_type copy_to(char16_t * dst, size_type capacity) const noexcept {
            const size_type n = size() < capacity ? size() : capacity;
            for (size_type i = 0; i < n; i++) {
                dst [i] = (*this) [i];
            }
            return n;
        }

        /**
         * Compare with a char16_t string (e.g. u"text")
         */
        template <typename T>
        inline TDSL_NODISCARD bool equals(const T & other) const noexcept {
            if (other.size() != size()) {
                return false;
            }
            for (size_type i = 0; i < size(); i++) {
                if (static_cast<char16_t>(other [i]) != (*this) [i]) {
                    return false;
                }
            }
            return true;
        }

    private:
        tdsl::byte_view raw = {};
    };
} // namespace tdsl

#endif
