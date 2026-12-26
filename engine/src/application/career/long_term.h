#ifndef GREENLIGHT_APPLICATION_CAREER_LONG_TERM_H
#define GREENLIGHT_APPLICATION_CAREER_LONG_TERM_H

#include "career_calendar.h"

#include <cstdint>
#include <map>
#include <string>

/**
 * T6.7 the industry over many years (ADR 0021). Every value here is
 * PROVISIONAL.
 *
 * Without this module nobody ages out, no studio ever closes and fame only
 * grows. With it an industry can run for decades:
 *
 * - People learn towards their potential, faster when they work, and lose a
 *   little of their craft late in life. Fame fades a little every year, faster
 *   for those nobody sees any more. People retire, and newcomers follow them.
 * - A rival studio that cannot pay for even the smallest film for a year
 *   closes; its films stay on record and under its name. New studios are
 *   founded. A studio's plans grow and shrink with its money. The player's
 *   studio is never closed: ending a career is not decided yet.
 * - Every country's cinema-going follows its own course for some years at a
 *   time, between fixed limits, and cinemas build or close screens after it.
 *
 * The books of a year are written once, on the first of January, from what
 * the other modules recorded. Hidden values stay hidden: news and read models
 * only tell what anybody could see.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRuleLongTerm = 28;
    inline constexpr const char* kLongTermVersion = "t6-longterm-1";

    inline constexpr const char* kEventGenerations = "industry.generations"; // the first of every month
    inline constexpr const char* kEventScreens = "industry.screens";         // the first Friday of a year
    inline constexpr std::int32_t kPriorityScreens = 105;                    // before the cinemas set the week's programme
    inline constexpr std::int32_t kPriorityGenerations = 145;                // after last night's receipts, before studios decide

    enum class Craft : std::uint8_t
    {
        Actor = 0,
        Director = 1,
        Writer = 2,
        Cinematographer = 3, // T6.10
        Composer = 4,
        Editor = 5
    };
    inline constexpr Craft kAllCrafts[] = {Craft::Actor, Craft::Director, Craft::Writer, Craft::Cinematographer, Craft::Composer, Craft::Editor};
    const char* craft_name(Craft craft) noexcept;
    Craft craft_of(const std::string& profession) noexcept;

    // ------------------------------------------------------------ people
    inline constexpr std::int64_t kLearnBp = 300, kLearnPerFilmBp = 500, kLearnFilmsMost = 2; // of what is left to learn, a year
    inline constexpr std::int64_t kPresenceUntilAge = 50, kPresencePerFilm = 40, kPresenceLoss = 60;
    inline constexpr std::int64_t kCraftLossPerYear = 12, kCraftLossMost = 150;               // for every year past the best age
    inline constexpr std::int64_t kFameWorkingPct = 3, kFameQuietPct = 9, kFameForgottenPct = 20, kFameFloor = 500; // of the rating's square: who has most loses most
    inline constexpr std::int64_t kFamous = 6'000;                                            // says goodbye a year ahead
    inline constexpr std::int64_t kRetireStartBp = 300, kRetirePerYearBp = 120, kLastAge = 88;
    inline constexpr std::int64_t kIdleYears = 4, kLongIdleYears = 8, kIdleLeaveBp = 700, kLongIdleLeaveBp = 1'600;
    inline constexpr std::int64_t kNewDirectorAge = 32, kNewDirectorFilms = 6, kNewDirectorBp = 100;

    /** The age from which a craft slowly fades and people start to think of stopping. */
    inline constexpr std::int64_t best_until(Craft c) noexcept
    {
        return c == Craft::Actor ? 60 : (c == Craft::Cinematographer ? 64 : (c == Craft::Director || c == Craft::Editor ? 66 : 68));
    }

    /** Craft after a year: closer to the potential, faster for the young and for those who work; past the best age it fades. */
    std::int64_t craft_after_year(Craft craft, std::int64_t value, std::int64_t potential, std::int64_t age, std::int64_t films) noexcept;
    /** An actor's presence on screen after a year. */
    std::int64_t presence_after_year(std::int64_t value, std::int64_t age, std::int64_t films) noexcept;
    /** Fame in one country after a year; `quiet_years` since a film of theirs opened anywhere. */
    std::int64_t fame_after_year(std::int64_t rating, std::int64_t quiet_years) noexcept;
    /** The chance to stop this year (bp). */
    std::int64_t retire_chance_bp(Craft craft, std::int64_t age, std::int64_t quiet_years, std::int64_t fame) noexcept;

    // ------------------------------------------------------------ studios
    inline constexpr std::int64_t kTroubleDays = 365;                  // unable to pay for the smallest film this long, even at its boldest: the studio closes
    inline constexpr std::int64_t kFoundingBp = 1'500;                 // a month, for every studio a country lacks
    inline constexpr std::int64_t kFounderKnownPct = 40, kFounderAge = 35, kFounderFame = 3'500;
    inline constexpr std::int64_t kStartingTicketsBase = 100'000, kStartingTicketsPerPoint = 300; // as the smaller studios of a new world
    inline constexpr std::int64_t kNewStudioReputationLo = 500, kNewStudioReputationHi = 2'000;
    // It plans one more film at a time when it can pay for this many of its usual size and at most half of last year's flopped,
    // and one fewer when it can hardly pay for the next or all of last year's (two or more) flopped.
    inline constexpr std::int64_t kGrowFilms = 6, kShrinkFilms = 2;
    inline constexpr std::int64_t kSmallSlate = 2, kSmallGrowFilms = 4; // T7.2: who makes one or two films a year needs less for one more
    inline constexpr std::int64_t kMostSlate = 6;
    inline constexpr std::int64_t kBolder = 2'000, kBoldest = 8'000;   // risk appetite of a studio that did nothing for a year
    inline constexpr std::int64_t kPassingYearPct = 3, kQuietYearPct = 9; // of the reputation's square, as with fame
    inline constexpr std::int64_t kReputationKept = 1'000;                // a passing year takes nothing below this

    /** Reputation after a calendar year; `quiet` when no film of the studio was in cinemas. The same rule holds for the player. */
    std::int64_t reputation_after_year(std::int64_t reputation, bool quiet) noexcept;

    // ------------------------------------------------------------ countries
    inline constexpr std::int64_t kCourseYearsLo = 3, kCourseYearsHi = 7;
    inline constexpr std::int64_t kGrowLoBp = 100, kGrowHiBp = 350, kShrinkLoBp = 80, kShrinkHiBp = 280, kSteadyBp = 40;
    inline constexpr std::int64_t kLeastAdmissionsPct = 60, kMostAdmissionsPct = 160; // of the country's own start
    inline constexpr std::int64_t kInflationReturnMonths = 48, kDemandReturnMonths = 120;
    /** T7.1: a country's usual inflation moves towards this level, half of the way in so many years (three quarters in three times as many). */
    inline constexpr std::int64_t kNormalInflationBp = 300, kInflationHalfYears = 10;
    std::int64_t usual_inflation_bp(std::int64_t at_start_bp, std::int64_t years) noexcept;
    inline constexpr std::int64_t kPopulationSlowdownPct = 2;          // of today's growth, every year after 2026
    inline constexpr std::int64_t kUnknownCountryGrowthBp = 40;
    inline constexpr std::int64_t kScreensStepPct = 6;                 // of a circuit, at most, in a year

    struct CourseWeights
    {
        std::int64_t growing = 0, steady = 0, shrinking = 0;
    };
    /** How likely each course is, from where a country's cinema-going stands next to its start (pct) and from how often people go. */
    CourseWeights course_weights(std::int64_t level_pct, std::int64_t start_admissions_milli) noexcept;

    /** Population growth a year (bp) in a calendar year; it slows down over the decades. */
    std::int64_t population_growth_bp(const std::string& market_code, std::int32_t year);

    /** Where a country is heading at a month's review. */
    struct MarketDrift
    {
        std::int64_t inflation_bp = 0;   // the country's own usual level, which nears the normal one over the decades
        std::int64_t demand_index = 0;   // the same
        std::int64_t growth_bp = 0;      // population, a year
        std::int64_t admissions_milli = 0; // tickets per person and thousand this month
    };
    bool load_market_drift(persistence::sqlite::SqliteConnection& conn, std::int64_t at_minute, std::map<std::int64_t, MarketDrift>& out, std::string* error_message);

    /** Screens of one circuit after a year on its way to what the audience can fill. */
    std::int64_t screens_after_year(std::int64_t screens, std::int64_t wanted) noexcept;

    // ------------------------------------------------------------ in the news
    inline constexpr std::int64_t kNotedPerson = 2'500, kNotedNewcomer = 1'500, kNotedTurnBp = 150;

    // ------------------------------------------------------------ in the engine
    /** Whether a person has stopped for good, or finishes only what is signed. */
    bool takes_no_new_work(persistence::sqlite::SqliteConnection& conn, std::int64_t person_id, std::int64_t now, bool& out, std::string* error_message);

    void register_long_term_handlers(CareerCalendar& calendar);
    /** Idempotent: the rule version, the size of the industry, the countries' first courses and the first events. Runs its own transaction. */
    bool ensure_long_term(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
