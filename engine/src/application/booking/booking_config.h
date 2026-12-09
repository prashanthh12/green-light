#ifndef GREENLIGHT_APPLICATION_BOOKING_BOOKING_CONFIG_H
#define GREENLIGHT_APPLICATION_BOOKING_BOOKING_CONFIG_H

#include "../../core/calendar/simulation_clock.h"

#include <cstdint>
#include <string>

namespace greenlight::application::booking
{
    enum class DemandIntensity : std::uint8_t
    {
        Low = 0,
        Normal = 1,
        High = 2,
        Saturation = 3
    };

    inline const char* demand_intensity_name(DemandIntensity d) noexcept
    {
        switch (d)
        {
            case DemandIntensity::Low: return "Low";
            case DemandIntensity::Normal: return "Normal";
            case DemandIntensity::High: return "High";
            case DemandIntensity::Saturation: return "Saturation";
            default: return "Unknown";
        }
    }

    /**
     * Benchmark-only synthetic booking and scheduling parameters.
     */
    struct BookingConfig
    {
        std::uint32_t min_tickets_per_request = 1U;
        std::uint32_t max_tickets_per_request = 6U;
        std::uint32_t shows_per_screen_per_day = 4U;
        std::int64_t screening_duration_minutes = 150LL;
        std::int64_t turnaround_minutes = 30LL;
        std::int64_t first_show_minute_of_day = 540LL; // 09:00
        std::int64_t epoch_release_offset_days = 7LL;  // releases start on day 7 (minute 10,080)
        std::int64_t advance_booking_window_minutes = 7LL * core::calendar::kMinutesPerDay;
        std::int64_t min_ticket_price_minor = 1000LL;
        std::int64_t max_ticket_price_minor = 5000LL;
        bool retain_booking_records = false;
        std::uint64_t expected_operation_capacity_hint = 0ULL;

        bool is_valid(std::string* error_message = nullptr) const
        {
            auto fail = [&](const char* msg) -> bool
            {
                if (error_message != nullptr) *error_message = msg;
                return false;
            };

            if (min_tickets_per_request == 0U ||
                max_tickets_per_request < min_tickets_per_request)
            {
                return fail("Ticket quantity limits must be positive and min <= max.");
            }
            if (shows_per_screen_per_day == 0U || shows_per_screen_per_day > 12U)
            {
                return fail("shows_per_screen_per_day must be within 1..12.");
            }
            if (screening_duration_minutes <= 0LL || turnaround_minutes < 0LL)
            {
                return fail("Screening duration must be positive and turnaround >= 0.");
            }
            if (first_show_minute_of_day < 0LL)
            {
                return fail("first_show_minute_of_day must be non-negative.");
            }
            const std::int64_t last_show_end =
                first_show_minute_of_day +
                static_cast<std::int64_t>(shows_per_screen_per_day - 1U) *
                    (screening_duration_minutes + turnaround_minutes) +
                screening_duration_minutes;
            if (last_show_end > core::calendar::kMinutesPerDay)
            {
                return fail("Daily show schedule exceeds 1,440-minute day boundary.");
            }
            if (epoch_release_offset_days < 0LL || advance_booking_window_minutes < 0LL)
            {
                return fail("Epoch offset and advance booking window must be non-negative.");
            }
            if (min_ticket_price_minor <= 0LL || max_ticket_price_minor < min_ticket_price_minor)
            {
                return fail("Ticket prices must be positive with min <= max.");
            }
            return true;
        }
    };
}

#endif
