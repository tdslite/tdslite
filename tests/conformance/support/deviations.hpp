/**
 * _________________________________________________
 * TDS 7.1 conformance harness: known deviations
 *
 * Places where tdslite knowingly departs from a MUST
 * or SHOULD in MS-TDS. Each has an ID used by:
 *
 *  - TDS_DEVIATION(id): at the start of a test that
 *    checks the spec requirement. By default the test
 *    is skipped with the deviation's ID and reason, so
 *    the suite stays green but the gap is visible in
 *    the output and in the XML report. With the
 *    environment variable TDS71_STRICT=1 the test runs
 *    and fails until the deviation is fixed.
 *
 *  - fake_server violations tagged with the same ID:
 *    reported (not failed) unless TDS71_STRICT=1.
 *
 * When a deviation is fixed, delete its entry: every
 * test that referenced it then runs unconditionally.
 *
 * @file   deviations.hpp
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#ifndef TDSL_CONFORMANCE_DEVIATIONS_HPP
#define TDSL_CONFORMANCE_DEVIATIONS_HPP

#include <cstdlib>
#include <cstring>
#include <string>

namespace tds71 {

    struct deviation {
        const char * id;
        const char * section;
        const char * level; // MUST / SHOULD
        const char * summary;
    };

    // Keep in sync with REQUIREMENTS.md, "Known deviations". Entries live in
    // support/deviations/<area>.inc.
    constexpr deviation k_deviations [] = {
#include "deviations/core.inc"
#include "deviations/packets.inc"
#include "deviations/login.inc"
#include "deviations/requests.inc"
#include "deviations/tokens.inc"
#include "deviations/datatypes.inc"
#include "deviations/sequencing.inc"
#include "deviations/statemachine.inc"
    };

    inline const deviation * find_deviation(const char * id) {
        for (const auto & d : k_deviations) {
            if (std::strcmp(d.id, id) == 0) {
                return &d;
            }
        }
        return nullptr;
    }

    inline bool strict_mode() {
        const char * v = std::getenv("TDS71_STRICT");
        return v && v [0] == '1';
    }

} // namespace tds71

/**
 * Mark the current test as checking a requirement tdslite is known to
 * deviate from. Skips (with the reason) unless TDS71_STRICT=1.
 */
#define TDS_DEVIATION(dev_id)                                                                          \
    do {                                                                                           \
        const ::tds71::deviation * tds71_dev_ = ::tds71::find_deviation(dev_id);                       \
        ASSERT_NE(tds71_dev_, nullptr) << "unknown deviation id " << (dev_id);                         \
        ::testing::Test::RecordProperty("deviation", dev_id);                                         \
        if (not ::tds71::strict_mode()) {                                                          \
            GTEST_SKIP() << "known deviation " << tds71_dev_->id << " (MS-TDS "                   \
                         << tds71_dev_->section << ", " << tds71_dev_->level                       \
                         << "): " << tds71_dev_->summary;                                          \
        }                                                                                          \
    } while (0)

#endif
