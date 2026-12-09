#ifndef GREENLIGHT_APPLICATION_BOX_OFFICE_BOX_OFFICE_FINGERPRINT_H
#define GREENLIGHT_APPLICATION_BOX_OFFICE_BOX_OFFICE_FINGERPRINT_H

#include "box_office_engine.h"

#include <cstdint>

namespace greenlight::application::box_office
{
    inline constexpr std::uint32_t kBoxOfficeFingerprintVersion = 1U;

    /**
     * Computes a deterministic versioned 64-bit FNV-1a fingerprint over
     * configuration, simulation cutoff, settled identity digests, currency totals,
     * and canonically sorted movie/market/screen/daily/weekly aggregates.
     */
    std::uint64_t compute_box_office_fingerprint(const BoxOfficeEngine& engine);
}

#endif
