#ifndef GREENLIGHT_APPLICATION_CAREER_CAREER_WORLD_BUILDER_H
#define GREENLIGHT_APPLICATION_CAREER_CAREER_WORLD_BUILDER_H

#include "career_world.h"

#include <cstdint>
#include <string>
#include <vector>

namespace greenlight::application::career
{
    /** Validates player input from the New Career flow before any generation. */
    bool validate_career_setup(const domain::career::CareerSetup& setup, std::string* error_message);

    struct CapitalPreset
    {
        domain::career::CapitalTier tier = domain::career::CapitalTier::Established;
        std::int64_t tickets_worth = 0;
        std::int64_t amount_minor = 0;
    };

    /** A selectable home market for the New Career screen. */
    struct HomeMarketChoice
    {
        std::string code;
        std::string name;
        std::string continent;
        std::string currency_code;
        std::string currency_name;
        std::string currency_symbol;
        std::uint32_t minor_scale = 2U;
        std::int64_t avg_ticket_price_minor = 0;
        std::int64_t screens = 0; // cinema screens in the country
        std::int64_t per_dollar_micro = 0; // what one US dollar buys that year
        std::vector<CapitalPreset> capital_presets;
    };

    std::vector<HomeMarketChoice> list_home_market_choices(std::int32_t start_year);

    /** Average ticket price for a curated market template at a start year. */
    std::int64_t ticket_price_at_year(std::int64_t base_price_2026, std::int64_t inflation_bp, std::int32_t year);

    struct WorldBuildResult
    {
        bool ok = false;
        CareerWorld world;
        std::string error;
    };

    /**
     * Deterministically generates a complete career world in memory from the
     * setup: same setup + same generator/data-pack versions => identical world
     * on every platform. Integer-only arithmetic; independent RNG streams per
     * phase (markets, companies, people, history, popularity). The result is
     * validated before it is returned.
     */
    WorldBuildResult build_career_world(const domain::career::CareerSetup& setup);

    /** Reference, chronology, fixture-count and finance checks on a built world. */
    bool validate_career_world(const CareerWorld& world, std::string* error_message);
}

#endif
