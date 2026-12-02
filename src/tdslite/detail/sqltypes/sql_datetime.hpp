/**
 * ____________________________________________________
 * sql_datetime data type
 *
 * @file   sql_datetime.hpp
 * @author mkg <me@mustafagilor.com>
 * @date   05.10.2022
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#ifndef TDSL_DETAIL_SQLTYPES_SQLDATETIME_HPP
#define TDSL_DETAIL_SQLTYPES_SQLDATETIME_HPP

#include <tdslite/util/tdsl_binary_reader.hpp>
#include <tdslite/util/tdsl_span.hpp>
#include <tdslite/detail/sqltypes/sql_type_base.hpp>
#include <tdslite/detail/tdsl_tds_column_info.hpp>

namespace tdsl {

    /**
     * datetime sql type
     */
    struct sql_datetime : public sql_type_base {

        // --------------------------------------------------------------------------------

        /**
         * Construct a new SQL smalldatetime object
         *
         * @param [in] v View to bytes to be interpreted as sql_smalldatetime
         */
        inline explicit sql_datetime(tdsl::byte_view v,
                                     const tdsl::tds_column_info & col) noexcept {
            (void) col;
            // NULL (no data), or malformed value: leave it as zero
            if (not(v.size_bytes() == (sizeof(tdsl::int32_t) + sizeof(uint32_t)))) {
                return;
            }
            tdsl::binary_reader<tdsl::endian::little> br{v};
            days_elapsed         = br.read<tdsl::int32_t>();
            centiseconds_elapsed = br.read<tdsl::uint32_t>();
        }

        // --------------------------------------------------------------------------------

        /**
         * Convert datetime to unix timestamp
         *
         * @return tdsl::uint64_t datetime value as unix timestamp
         */
        inline tdsl::uint64_t to_unix_timestamp() const noexcept {
            // Days from 1900-01-01 to 1970-01-01, leap days included
            constexpr tdsl::int32_t days_between_epochs = 25567;
            if (days_elapsed < days_between_epochs) {
                return 0; // 1-1-1970
            }
            // 64-bit arithmetic: unsigned long is 32 bits on many targets
            return (static_cast<tdsl::uint64_t>(days_elapsed - days_between_epochs) * 86400u) +
                   (centiseconds_elapsed / 300u);
        }

        // --------------------------------------------------------------------------------

        // One 4-byte signed integer that represents the number of days
        // since January 1, 1900. Negative numbers are allowed to represent
        // dates since January 1, 1753.
        tdsl::int32_t days_elapsed          = {0};
        // One 4-byte unsigned integer that represents the number of one
        // three-hundredths of a second (300 counts per second) elapsed
        // since 12 AM that day. (Despite the name: not centiseconds.)
        tdsl::uint32_t centiseconds_elapsed = {0};
    };

} // namespace tdsl

#endif