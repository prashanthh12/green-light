#ifndef GREENLIGHT_APPLICATION_CAREER_FILM_PLAN_H
#define GREENLIGHT_APPLICATION_CAREER_FILM_PLAN_H

#include "studio_operations.h"
#include "studio_rules.h"
#include "world_data_pack.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/**
 * T7.9 how a film is planned (ADR 0034). Every value here is PROVISIONAL.
 *
 * - A film has a main genre and, if its studio likes, a second one. The main
 *   one counts twice as much wherever the kind of a film matters.
 * - Nobody chooses a budget. What a film costs follows from how it is made:
 *   the crew, the sets, the places and the days of shooting. Its size (micro
 *   to mega) is read from that cost.
 * - Rival studios make their films alike in everything, so the size they
 *   choose costs what it always did.
 * - Actors play somebody: characters have names, also outside of franchises.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRuleFilmPlan = 37;
    inline constexpr const char* kFilmPlanVersion = "t7-plan-1";

    // ------------------------------------------------------------ genres
    // The main genre counts twice, the second once (`mixed` in studio_rules.h). Where people like both genres, a mix has a little more to offer than the main genre alone.
    inline constexpr std::int64_t kBothLikedFrom = 6'500; // the middle of all tastes
    inline constexpr std::int64_t kBothLikedPct = 15;
    inline constexpr std::int64_t mixed_taste(std::int64_t main, std::int64_t second) noexcept
    {
        const std::int64_t less = main < second ? main : second;
        return clamp_i64(mixed(main, second) + (less > kBothLikedFrom ? (less - kBothLikedFrom) * kBothLikedPct / 100 : 0), 0, 10'000);
    }
    /** The same as an SQL expression for a row of movie; `market` is a column or a parameter and is written twice, `neutral` for genres nobody asked about. */
    std::string mixed_taste_sql(const std::string& market, const std::string& movie, std::int64_t neutral);
    /** Genres that often go together, the most usual first; any other mix is allowed. */
    const std::vector<std::string>& goes_well_with(const std::string& genre);
    /** What films of this kind need, next to other kinds: 10000 is usual (the "norm" of the quality rules). */
    std::int64_t norm_bp(const std::string& genre, const std::string& second) noexcept;
    /** The size films of this kind usually have. */
    BudgetTier usual_size(const std::string& genre, const std::string& second) noexcept;
    /** How often a rival, or a director with an idea, thinks of a second genre. They leave it out when the audiences of the world like the main genre alone better. */
    inline constexpr std::int64_t kRivalMixPct = 50;
    /** What the audiences of all countries together gain by the second genre; below 0 they like the main genre alone better. */
    bool mix_gain(persistence::sqlite::SqliteConnection& conn, const std::string& genre, const std::string& second, std::int64_t& out, std::string* error_message);
    /** A second genre for a rival's film, or an empty text. `other` is what the studio likes beside the main genre. */
    bool choose_second_genre(persistence::sqlite::SqliteConnection& conn, core::random::RandomEngine& rng, const std::string& genre, const std::string& other, std::string& out, std::string* error_message);

    // ------------------------------------------------------------ how a film is made
    enum class PlanPart : std::uint8_t
    {
        Crew = 0,  // crew and equipment, by the day
        Sets = 1,  // sets, costumes and props
        Places = 2 // where it is shot
    };
    inline constexpr std::array<PlanPart, 3> kPlanParts{PlanPart::Crew, PlanPart::Sets, PlanPart::Places};
    inline constexpr std::array<std::int64_t, 3> kPlanSharePct{45, 30, 25}; // of the cost of a film that is made alike in everything
    inline constexpr std::int64_t kPlanLevels = 6;                          // one for each size of film
    const char* plan_part_code(PlanPart part) noexcept;

    /** Days of shooting that a crew of this size usually needs. */
    inline constexpr std::int64_t usual_days(std::int64_t crew_level) noexcept { return kShootDaysLo + (kShootDaysHi - kShootDaysLo) * crew_level / 4; }
    inline constexpr std::int64_t kFewestDaysPct = 50, kMostDaysPct = 200; // of the usual days
    inline constexpr std::int64_t fewest_days(std::int64_t crew_level) noexcept { return usual_days(crew_level) * kFewestDaysPct / 100; }
    inline constexpr std::int64_t most_days(std::int64_t crew_level) noexcept { return usual_days(crew_level) * kMostDaysPct / 100; }
    // Every percent of haste makes accidents likelier, every percent of patience a little less likely.
    inline constexpr std::int64_t kHasteBp = 20, kPatienceBpPerPct = 5;

    struct ShootPlan
    {
        std::array<std::int64_t, 3> level{2, 2, 2};
        std::int64_t days = usual_days(2);
    };
    inline constexpr ShootPlan even_plan(BudgetTier size) noexcept
    {
        const std::int64_t l = tier_index(size);
        return ShootPlan{{l, l, l}, usual_days(l)};
    }
    /** What one part of a plan costs, in tickets of the rules (before the size of money). */
    std::int64_t part_tickets(const ShootPlan& plan, PlanPart part) noexcept;
    std::int64_t plan_tickets(const ShootPlan& plan) noexcept;
    /** A film is as large as the largest size whose usual cost it reaches; a little less is enough. */
    inline constexpr std::int64_t kSizeReachedPct = 95;
    BudgetTier size_of_cost(std::int64_t tickets) noexcept;
    /** How much each part matters for the look of a film of this kind, in percent. */
    std::array<std::int64_t, 3> part_weights(const std::string& genre, const std::string& second) noexcept;
    /** What the money does for the look of the film (0..10000): each part by itself, weighted by what this kind of film needs. */
    std::int64_t look_of_plan(const ShootPlan& plan, const std::string& genre, const std::string& second) noexcept;
    /** How much likelier an accident is than with the usual days. */
    std::int64_t haste_bp(const ShootPlan& plan) noexcept;

    /** The plan of a film; empty for films that are made alike in everything. */
    bool load_shoot_plan(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::optional<ShootPlan>& out, std::string* error_message);
    /** A new film of the player: alike in everything until they plan it. */
    bool begin_shoot_plan(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, const ShootPlan& plan, std::string* error_message);
    /** The size to begin with: usual for this kind of film, and no larger than the studio and its home can carry. */
    bool suggested_size(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, const std::string& genre, const std::string& second, BudgetTier& out, std::string* error_message);
    /** Prices rise every month: films without the green light cost what their plan costs now. Prices that companies have named stay. */
    bool plans_at_todays_prices(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
    /** Somebody signed for a share: from now on the film cannot become smaller than it is. */
    bool promise_size(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::string* error_message);

    // ------------------------------------------------------------ operations
    /** A new project with everything that is decided at its start. */
    OpResult op_new_film(StudioContext& ctx, std::int64_t actor, const StudioArgs& args);
    /** How the film is made: possible until the green light. Sets its cost, its size and its dates. */
    OpResult op_plan_shoot(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, const ShootPlan& plan);
    /** Who a part is. An empty name takes it away; in a franchise the character is found or added there. */
    OpResult op_name_character(StudioContext& ctx, std::int64_t actor, std::int64_t role_id, const std::string& name);
    /** Names the characters of a rival's film. They come from a dice of their own, so nothing else changes. */
    bool name_rival_characters(StudioContext& ctx, std::int64_t project_id, std::int64_t home_market_id, std::string* error_message);
    struct CharacterIdea
    {
        std::string name;
        Gender gender = Gender::Female; // never Any
    };
    /** Ideas for characters, from a dice of their own; only women or only men when `wanted` says so. */
    std::vector<CharacterIdea> character_ideas(std::uint32_t seed, std::uint32_t name_style, std::size_t count, Gender wanted = Gender::Any);

    // ------------------------------------------------------------ for the pages
    struct GenreOutlook
    {
        BudgetTier usual = BudgetTier::Mid;     // for this kind of film
        BudgetTier suggested = BudgetTier::Mid; // for this studio
        std::int64_t low_minor = 0, high_minor = 0; // what such films usually cost to make
        std::int64_t taste = 5'000;                 // of the audience at home
        std::int64_t effects = 0;                   // level people expect (crew.h)
        std::array<std::int64_t, 3> weights{};
        std::vector<std::string> goes_well;
    };
    bool genre_outlook(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, const std::string& genre, const std::string& second, GenreOutlook& out, std::string* error_message);

    struct PlanView
    {
        std::int64_t project_id = 0;
        std::string currency;
        ShootPlan plan;
        bool chosen = false;              // by the player, not only suggested
        std::int64_t unit_minor = 0;      // what one ticket of the rules costs
        std::int64_t most_level = 5;      // the largest films exist only in careers with real money
        std::int64_t least_tickets = 0;   // promised to people who work for a share
        bool effects_signed = false;      // a company has priced the effects for this size: the film cannot grow
        BudgetTier usual = BudgetTier::Mid;
        std::array<std::int64_t, 3> weights{};
        std::int64_t fees_minor = 0;      // of everybody who has signed
        std::int64_t effects_minor = 0;   // the price that was agreed, 0 while nobody has signed
        std::int64_t effects_expected = 0;
        std::int64_t available_minor = 0; // free to spend
    };
    bool plan_view(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t project_id, PlanView& out, std::string* error_message);

    /** What a film made like this would cost and be. */
    struct PlanQuote
    {
        ShootPlan plan;
        std::array<std::int64_t, 3> part_minor{};
        std::int64_t total_minor = 0;
        BudgetTier size = BudgetTier::Micro;
        std::optional<BudgetTier> next; // the next size, and what is missing to it
        std::int64_t more_minor = 0;
        std::int64_t look_bp = 0, haste_bp = 0;
        std::int64_t usual_days = 0, fewest_days = 0, most_days = 0;
        std::int64_t pre_days = 0, post_days = 0;
        std::int64_t effects = 0;       // level people expect of a film of this size
        std::string problem;            // why it cannot be made like this
    };
    bool quote_plan(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t project_id, const ShootPlan& plan, PlanQuote& out, std::string* error_message);

    /** Registers the rules (new and updated careers). Call inside a transaction, or on its own. */
    bool ensure_film_plan(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
