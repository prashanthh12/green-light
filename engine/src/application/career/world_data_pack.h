#ifndef GREENLIGHT_APPLICATION_CAREER_WORLD_DATA_PACK_H
#define GREENLIGHT_APPLICATION_CAREER_WORLD_DATA_PACK_H

#include "../../core/random/random_engine.h"

#include <cstdint>
#include <string>
#include <vector>

namespace greenlight::application::career
{
    /**
     * Curated fictional data pack, version "t2-datapack-1".
     *
     * All markets, currencies, languages, names and titles are fictional.
     * Currency codes use the ISO 3166 user-assigned prefixes QM..QZ, so they
     * cannot collide with a real ISO 4217 currency code.
     */
    inline constexpr const char* kDataPackVersion = "t2-datapack-1";

    struct MarketTemplate
    {
        const char* code;
        const char* name;
        const char* currency_code;
        const char* currency_name;
        const char* currency_symbol;
        std::uint32_t minor_scale;
        const char* language_code;
        const char* language_name;
        std::int32_t utc_offset_minutes;
        std::int64_t population;
        std::int64_t admissions_per_capita_milli;
        std::int64_t avg_ticket_price_minor;   // at the career start year
        std::int64_t inflation_bp;             // annual
        std::int64_t demand_index;             // 0..10000
        std::uint32_t name_style;              // index into the name-style pools
        std::uint32_t runtime_min;
        std::uint32_t runtime_max;
    };

    /** The five curated MVP markets players choose their home country from. */
    const std::vector<MarketTemplate>& curated_market_templates();

    inline constexpr std::uint32_t kNameStyleCount = 5U;

    struct GenreInfo
    {
        const char* code;
        const char* name;
        std::uint32_t weight;
    };

    const std::vector<GenreInfo>& genre_catalogue();

    /** Uniform integer in [lo, hi]; ranges here are always valid. */
    std::int64_t uniform_i64(core::random::RandomEngine& rng, std::int64_t lo, std::int64_t hi);
    std::uint32_t uniform_index(core::random::RandomEngine& rng, std::size_t count);

    std::string make_person_name(core::random::RandomEngine& rng, std::uint32_t style);
    std::string make_family_name(core::random::RandomEngine& rng, std::uint32_t style);
    std::string make_place_name(core::random::RandomEngine& rng, std::uint32_t style);

    enum class CompanyKind : std::uint8_t
    {
        Studio = 0,
        Distributor = 1,
        Exhibitor = 2,
        Ott = 3,
        Television = 4,
        Music = 5,
        Goods = 6
    };

    std::string make_company_name(core::random::RandomEngine& rng, CompanyKind kind, std::uint32_t style);
    std::string make_movie_title(core::random::RandomEngine& rng);
}

#endif
