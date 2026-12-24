#ifndef GREENLIGHT_APPLICATION_CAREER_WORLD_DATA_PACK_H
#define GREENLIGHT_APPLICATION_CAREER_WORLD_DATA_PACK_H

#include "../../core/random/random_engine.h"

#include <cstdint>
#include <string>
#include <vector>

namespace greenlight::application::career
{
    /**
     * Curated data pack, version "t6-datapack-2" (ADR 0017).
     *
     * Countries, continents, currencies and languages are real: ISO 3166-1
     * alpha-3, ISO 4217 and ISO 639-3 codes. People, companies and titles are
     * invented. Populations are rounded; prices, visits and demand are
     * provisional game values. Careers from "t2-datapack-1" keep the invented
     * countries they were created with.
     */
    inline constexpr const char* kDataPackVersion = "t6-datapack-2";

    struct MarketTemplate
    {
        const char* code;
        const char* name;
        const char* continent;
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
        std::int64_t per_dollar_micro;         // real: what one US dollar buys (ADR 0018), in millionths
        std::int64_t demand_index;             // 0..10000
        std::uint32_t name_style;              // index into the name-style pools
        std::uint32_t runtime_min;
        std::uint32_t runtime_max;
        std::int64_t ticket_tax_bp;
        std::int64_t other_films_bp = 10'000;  // what the films outside this world pull, next to a usual country (ADR 0019)
        std::int64_t foreign_films_bp = 10'000; // how open people are to films in another language, next to a usual country
    };

    /** Every country the largest world has, in the order of the market ids. */
    const std::vector<MarketTemplate>& curated_market_templates();

    /** The first countries are in every world; players choose their home from them. */
    inline constexpr std::size_t kHomeMarketCount = 5U;
    /** In markets that sell this many tickets a year the oldest studio is a giant: it can pay for event films from the start (ADR 0019, provisional). */
    inline constexpr std::int64_t kGiantHomeTickets = 300'000'000;
    inline constexpr std::int64_t kGiantStudioTickets = 120'000'000; // opening cash, in tickets' worth
    /** Companies are as large as their home lets them be: full size from this many tickets a year, less by the square root below it. */
    inline constexpr std::int64_t kFullSizeHomeTickets = 800'000'000;

    /** nullptr for the invented countries of careers made before "t6-datapack-2". */
    const MarketTemplate* find_market_template(const std::string& code);

    inline constexpr std::uint32_t kNameStyleCount = 10U;

    /** The pool that people and founders from a market are named from. */
    std::uint32_t name_style_of_market(std::int64_t market_id);

    /** A country's name inside a sentence: "the United States", but "India". */
    std::string in_sentence(const std::string& market_name);
    /** The same as an SQL expression over a name column. */
    std::string in_sentence_sql(const std::string& column);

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

    /** Never one of the real companies the word lists could spell by chance. */
    std::string make_company_name(core::random::RandomEngine& rng, CompanyKind kind, std::uint32_t style);
    std::string make_movie_title(core::random::RandomEngine& rng);
}

#endif
