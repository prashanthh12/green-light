#ifndef GREENLIGHT_APPLICATION_BOOKING_BOOKING_FINGERPRINT_H
#define GREENLIGHT_APPLICATION_BOOKING_BOOKING_FINGERPRINT_H

#include "booking_engine.h"

#include <cstdint>

namespace greenlight::application::booking
{
    inline constexpr std::uint32_t kBookingFingerprintVersion = 1U;

    /**
     * Computes a deterministic versioned 64-bit FNV-1a logical fingerprint
     * over canonicalized screenings, accepted operation IDs, counters,
     * and sorted hourly/daily aggregates (independent of struct padding or pointers).
     */
    std::uint64_t compute_booking_fingerprint(const BookingEngine& engine);
}

#endif
