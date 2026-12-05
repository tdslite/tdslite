/**
 * ____________________________________________________
 *
 * @file   tds_info_token.hpp
 * @author mkg <me@mustafagilor.com>
 * @date   22.05.2022
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#ifndef TDSL_DETAIL_TOKEN_TDS_INFO_TOKEN_HPP
#define TDSL_DETAIL_TOKEN_TDS_INFO_TOKEN_HPP

#include <tdslite/util/tdsl_span.hpp>
#include <tdslite/util/tdsl_u16le_view.hpp>
#include <tdslite/util/tdsl_inttypes.hpp>

namespace tdsl {
    struct tds_info_token {
        tdsl::uint32_t number                  = {0};
        tdsl::uint8_t state                    = {0};
        tdsl::uint8_t class_                   = {0};
        tdsl::uint16_t line_number             = {0};
        tdsl::u16le_view msgtext               = {};
        tdsl::u16le_view server_name           = {};
        tdsl::u16le_view proc_name             = {};

        // --------------------------------------------------------------------------------

        /**
         * Check whether the token is an ERROR token or not
         *
         * @return true Token is an ERROR token
         * @return false Token is an INFO token
         */
        inline auto is_error() const noexcept -> bool {
            return class_ > 10;
        }

        // --------------------------------------------------------------------------------

        /**
         * Check whether the token is an INFO token or not
         *
         * @return true Token is an INFO token
         * @return false Token is an ERROR token
         */
        inline auto is_info() const noexcept -> bool {
            return !is_error();
        }

        // --------------------------------------------------------------------------------

        /**
         * Check whether the error is fatal: severity 20 and above (e.g. the
         * session was killed). SQL Server closes the connection after it.
         */
        inline auto is_fatal() const noexcept -> bool {
            return class_ >= 20;
        }
    };
} // namespace tdsl

#endif