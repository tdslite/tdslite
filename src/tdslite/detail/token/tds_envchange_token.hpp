/**
 * ____________________________________________________
 *
 * @file   tds_envchange_token.hpp
 * @author mkg <me@mustafagilor.com>
 * @date   22.05.2022
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#ifndef TDSL_DETAIL_TOKEN_TDS_ENVCHANGE_TOKEN_HPP
#define TDSL_DETAIL_TOKEN_TDS_ENVCHANGE_TOKEN_HPP

#include <tdslite/detail/tdsl_envchange_type.hpp>
#include <tdslite/util/tdsl_span.hpp>
#include <tdslite/util/tdsl_u16le_view.hpp>

namespace tdsl {
    /**
     * Environment change token
     */
    struct tds_envchange_token {
        // Environment change type
        detail::e_tds_envchange_type type = {static_cast<detail::e_tds_envchange_type>(0)};
        // New value (if applicable)
        tdsl::u16le_view new_value        = {};
        // Previous value (if applicable)
        tdsl::u16le_view old_value        = {};
    };
} // namespace tdsl

#endif