#ifndef GREENLIGHT_APPLICATION_BOX_OFFICE_BOX_OFFICE_CONFIG_H
#define GREENLIGHT_APPLICATION_BOX_OFFICE_BOX_OFFICE_CONFIG_H

#include "../../domain/box_office/box_office_types.h"

#include <cstdint>
#include <string>

namespace greenlight::application::box_office
{
    /**
     * Benchmark-only configuration for T1.7 box office calculation.
     */
    struct BoxOfficeConfig
    {
        domain::box_office::CurrencyCode primary_currency =
            domain::box_office::kDefaultBenchmarkCurrency;
        bool enforce_single_currency = false;
        bool retain_settlement_history = false;
        bool track_screen_aggregates = true;
        bool track_movie_market_aggregates = true;
        std::uint64_t expected_settlement_capacity_hint = 0ULL;

        bool is_valid(std::string* error_message = nullptr) const
        {
            if (!domain::box_office::is_valid_currency(primary_currency))
            {
                if (error_message != nullptr) *error_message = "Invalid primary reporting currency.";
                return false;
            }
            return true;
        }
    };
}

#endif
