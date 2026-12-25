#ifndef GREENLIGHT_DOMAIN_CAREER_CAREER_TYPES_H
#define GREENLIGHT_DOMAIN_CAREER_CAREER_TYPES_H

#include <cstdint>
#include <string>

namespace greenlight::domain::career
{
    /**
     * Starting-capital presets. Amounts are expressed in "tickets-worth": a
     * multiple of the home market's average ticket price, so a preset means the
     * same relative purchasing power in every currency.
     *
     * PROVISIONAL (roadmap §12, "Starting budget, year, career presets"):
     * these values let T2 create valid careers; economy tuning happens later.
     */
    enum class CapitalTier : std::uint8_t
    {
        Indie = 0,
        Established = 1,
        Major = 2,
        Custom = 3
    };

    inline constexpr std::int64_t kIndieTicketsWorth = 2'250'000LL;
    inline constexpr std::int64_t kEstablishedTicketsWorth = 9'000'000LL;
    inline constexpr std::int64_t kMajorTicketsWorth = 37'500'000LL;
    inline constexpr std::int64_t kMinCustomTicketsWorth = 300'000LL;
    inline constexpr std::int64_t kMaxCustomTicketsWorth = 750'000'000LL;

    inline constexpr std::int32_t kMinStartYear = 1970;
    inline constexpr std::int32_t kMaxStartYear = 2060;
    inline constexpr std::int32_t kDefaultStartYear = 2026;

    inline constexpr std::size_t kMaxStudioNameLength = 48U;
    inline constexpr std::size_t kMaxFounderNameLength = 48U;

    /** Named world-size fixtures (GDD §23 MVP sizes are test fixtures, not caps). */
    enum class WorldSize : std::uint8_t
    {
        Tiny = 0,   // fast automated tests
        Mvp = 1,    // GDD §23 first-playable fixture: the small world with five countries
        Medium = 2, // scaling check
        Standard = 3 // what players get: every country (ADR 0023)
    };

    struct WorldCounts
    {
        std::uint32_t markets = 0U;
        std::uint32_t npc_studios = 0U;
        std::uint32_t actors = 0U;
        std::uint32_t directors = 0U;
        std::uint32_t writers = 0U;
        std::uint32_t distributors = 0U;
        std::uint32_t exhibitors = 0U;
        std::uint32_t ott_platforms = 0U;
        std::uint32_t historical_movies = 0U;
        std::uint32_t history_years = 0U;
        std::uint32_t sure_cinema_companies = 1U; // distributors and cinema chains that every country has at least

        static constexpr WorldCounts for_size(WorldSize size) noexcept
        {
            switch (size)
            {
            case WorldSize::Tiny:
                return WorldCounts{5U, 6U, 30U, 10U, 12U, 5U, 5U, 2U, 40U, 10U}; // a distributor and a cinema chain in every country
            case WorldSize::Medium:
                return WorldCounts{19U, 100U, 1000U, 200U, 300U, 60U, 80U, 15U, 5000U, 40U};
            case WorldSize::Standard:
                return WorldCounts{19U, 42U, 380U, 95U, 145U, 42U, 46U, 8U, 900U, 25U, 2U};
            case WorldSize::Mvp:
            default:
                return WorldCounts{5U, 25U, 200U, 50U, 75U, 15U, 20U, 5U, 500U, 25U};
            }
        }
    };

    inline const char* world_size_name(WorldSize size) noexcept
    {
        switch (size)
        {
        case WorldSize::Tiny: return "tiny";
        case WorldSize::Medium: return "medium";
        case WorldSize::Standard: return "standard";
        case WorldSize::Mvp:
        default: return "mvp";
        }
    }

    inline const char* capital_tier_name(CapitalTier tier) noexcept
    {
        switch (tier)
        {
        case CapitalTier::Indie: return "indie";
        case CapitalTier::Major: return "major";
        case CapitalTier::Custom: return "custom";
        case CapitalTier::Established:
        default: return "established";
        }
    }

    /** Player choices from the New Career flow (GDD §2). */
    struct CareerSetup
    {
        std::string studio_name;
        std::string founder_name;
        std::string home_market_code;
        CapitalTier capital_tier = CapitalTier::Established;
        std::int64_t custom_capital_tickets_worth = 0LL;
        std::int32_t start_year = kDefaultStartYear;
        std::uint32_t seed = 2026U;
        std::string difficulty = "standard"; // stored only; difficulty rules pending
        WorldSize world_size = WorldSize::Mvp;
    };

    inline constexpr std::int64_t tickets_worth_for(CapitalTier tier, std::int64_t custom) noexcept
    {
        switch (tier)
        {
        case CapitalTier::Indie: return kIndieTicketsWorth;
        case CapitalTier::Major: return kMajorTicketsWorth;
        case CapitalTier::Custom: return custom;
        case CapitalTier::Established:
        default: return kEstablishedTicketsWorth;
        }
    }

    enum class Profession : std::uint8_t
    {
        Actor = 0,
        Director = 1,
        Writer = 2
    };

    inline constexpr std::uint8_t profession_bit(Profession p) noexcept
    {
        return static_cast<std::uint8_t>(1U << static_cast<std::uint8_t>(p));
    }

    inline const char* profession_name(Profession p) noexcept
    {
        switch (p)
        {
        case Profession::Director: return "director";
        case Profession::Writer: return "writer";
        case Profession::Actor:
        default: return "actor";
        }
    }

    enum CompanyRoleBits : std::uint8_t
    {
        kRoleStudio = 1U << 0U,
        kRoleDistributor = 1U << 1U,
        kRoleExhibitor = 1U << 2U,
        kRoleOtt = 1U << 3U
    };

    /** Rule-version row ids fixed at creation so world rows can reference them. */
    inline constexpr std::int64_t kRuleRuleset = 1;
    inline constexpr std::int64_t kRuleWorldGeneration = 2;
    inline constexpr std::int64_t kRuleCareerPresets = 3;
    inline constexpr std::int64_t kRuleCalendar = 4;
    inline constexpr std::int64_t kRuleTalentAttributes = 5;
    inline constexpr std::int64_t kRuleHistoricalQuality = 6;

    inline constexpr const char* kGeneratorVersion = "t2-worldgen-1";
}

#endif
