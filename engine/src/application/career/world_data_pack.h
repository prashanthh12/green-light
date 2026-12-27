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
    inline constexpr const char* kDataPackVersion = "t6-datapack-3"; // real screens (ADR 0023); "t6-datapack-2" had the same countries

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
        std::int64_t screens;                  // real: cinema screens, the newest published number (ADR 0023)
        std::int64_t ticket_tax_bp;
        std::int64_t other_films_bp = 10'000;  // what the films outside this world pull, next to a usual country (ADR 0019)
        std::int64_t foreign_films_bp = 10'000; // how open people are to films in another language, next to a usual country
        std::int64_t population_growth_bp = 0;  // a year, around 2026 (ADR 0021)
        std::int64_t same_language_bp = 10'000; // the same for films in their own language that come from elsewhere (ADR 0023)
        std::int64_t travels_bp = 5'000;        // what films in its language win of a foreign audience, next to films in English (ADR 0023)
    };

    /** Every country there is, in the order of the market ids of a world that has them all. Players choose their home from them. */
    const std::vector<MarketTemplate>& curated_market_templates();

    /** The countries of a world: the first `count`, and the player's home in the last place when it is not among them. */
    std::vector<const MarketTemplate*> world_countries(std::size_t count, const std::string& home_code);

    /** Tickets a country is made to sell in a year: what its cinemas are busy with. */
    constexpr std::int64_t yearly_tickets(const MarketTemplate& t) noexcept { return t.population / 10'000 * t.admissions_per_capita_milli / 1'000 * t.demand_index; }
    /** In markets that sell this many tickets a year the oldest studio is a giant: it can pay for event films from the start (ADR 0019, provisional). */
    inline constexpr std::int64_t kGiantHomeTickets = 300'000'000;
    inline constexpr std::int64_t kGiantStudioTickets = 120'000'000; // opening cash, in tickets' worth
    /** Companies are as large as their home lets them be: full size from this many tickets a year, less by the square root below it. */
    inline constexpr std::int64_t kFullSizeHomeTickets = 800'000'000;
    std::int64_t company_size_bp(std::int64_t home_tickets) noexcept;

    // Real screens, and what else follows from the size of a country (ADR 0023). Careers made before it have no such rule: they
    // keep cinemas sized by visits, the same pay everywhere and the old taste for foreign films.
    inline constexpr std::int64_t kRuleCountries = 30;
    inline constexpr const char* kCountriesVersion = "t6-countries-1";
    /** What the special halls of a chain are counted from: as many screens as its visitors would fill, not the empty ones. */
    std::int64_t busy_screens(std::int64_t screens, const MarketTemplate& country) noexcept;
    /** Small film industries pay their people less: full pay from this many tickets a year, less by the square root below it. */
    inline constexpr std::int64_t kFullPayHomeTickets = 600'000'000;
    std::int64_t pay_level_bp(std::int64_t home_tickets) noexcept;
    /** `travels_bp` of the country with this language. */
    std::int64_t language_travels_bp(const std::string& language_code) noexcept;
    /** `foreign_films_bp` as it was before "t6-countries-1". */
    std::int64_t foreign_films_before(const MarketTemplate& country) noexcept;

    /** nullptr for the invented countries of careers made before "t6-datapack-2". */
    const MarketTemplate* find_market_template(const std::string& code);

    inline constexpr std::uint32_t kNameStyleCount = 15U;
    inline constexpr std::uint32_t kRussianNames = 12U; // the pool whose family names have an ending for women

    /** The pool that people and founders from a country are named from. Invented countries take turns by their id. */
    std::uint32_t name_style_of(const std::string& market_code, std::int64_t market_id);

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

    /** Of somebody, or of whom a part is written for; Any: not said, or both. */
    enum class Gender : std::uint8_t
    {
        Any = 0,
        Female = 1,
        Male = 2
    };
    /** "female", "male", or nothing for Any. */
    const char* gender_code(Gender gender) noexcept;
    bool parse_gender(const std::string& code, Gender& out) noexcept;
    /** Who is called so in this pool; Any for a first name that women and men have, and for one from elsewhere. */
    Gender name_gender(const std::string& person_name, std::uint32_t style);
    /** A name that somebody of this gender could have. */
    std::string make_person_name(core::random::RandomEngine& rng, std::uint32_t style, Gender gender);
    std::string make_family_name(core::random::RandomEngine& rng, std::uint32_t style);

    enum class CompanyKind : std::uint8_t
    {
        Studio = 0,
        Distributor = 1,
        Exhibitor = 2,
        Ott = 3,
        Television = 4,
        Music = 5,
        Goods = 6,
        Effects = 7
    };

    /** Never one of the real companies the word lists could spell by chance. */
    std::string make_company_name(core::random::RandomEngine& rng, CompanyKind kind, std::uint32_t style);
    std::string make_movie_title(core::random::RandomEngine& rng);
}

#endif
