#ifndef GREENLIGHT_APPLICATION_CAREER_CREW_H
#define GREENLIGHT_APPLICATION_CAREER_CREW_H

#include "career_calendar.h"
#include "studio_operations.h"
#include "studio_rules.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/**
 * T6.10 crew and visual effects (ADR 0024). Every value here is PROVISIONAL.
 *
 * - A film can hire a director of photography, a composer (called the music
 *   director in the game) and an editor. They are people like the cast: they
 *   answer offers, have fees, fame and other films, learn, retire and are
 *   followed by newcomers. Each of them does a part of the film's quality.
 *   Without one, somebody from the studio does the work, and it shows.
 * - Visual effects are made by companies. A studio says how much of the film
 *   they are, a few companies with a free team name a price, and one of them
 *   signs. It works from the first day of shooting. A film cannot be finished
 *   before its effects are.
 *
 * Rival studios hire the same people and companies through the same actions.
 * How good somebody is stays hidden; everybody sees fame, past films and
 * reputation.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRuleCrew = 31;
    inline constexpr const char* kCrewVersion = "t6-crew-1";

    inline constexpr const char* kEventEffectsBids = "effects.bids";         // companies answer a studio
    inline constexpr const char* kEventEffectsReply = "effects.reply";       // one of them answers a lower price
    inline constexpr const char* kEventEffectsDelivery = "effects.delivery";
    inline constexpr const char* kEventEffectsYear = "effects.year";         // the first of January
    inline constexpr std::int32_t kPriorityEffectsYear = 147;                // before studios decide what to do in the new year
    inline constexpr std::int32_t kPriorityEffectsBids = 205;
    inline constexpr std::int32_t kPriorityEffectsReply = 206;
    inline constexpr std::int32_t kPriorityEffectsDelivery = 290;            // before the end of a production stage

    // ------------------------------------------------------------ people
    inline constexpr std::array<const char*, 3> kCrewRoles = {"cinematographer", "composer", "editor"};
    bool is_crew_role(const std::string& role_kind) noexcept;
    /** What the game calls a role or profession in a sentence. */
    const char* role_words(const std::string& role_kind) noexcept;
    /** The cast is signed during development; crew can still join until its work begins. */
    bool role_can_be_filled(const std::string& stage, const std::string& role_kind) noexcept;

    // Asking fees in tickets, as for the cast: base + most * fame^3.
    inline constexpr std::int64_t kCinematographerPayBase = 6'000, kCinematographerPayMost = 250'000;
    inline constexpr std::int64_t kComposerPayBase = 8'000, kComposerPayMost = 500'000;
    inline constexpr std::int64_t kEditorPayBase = 4'000, kEditorPayMost = 150'000;
    // Careers from before ADR 0019: base + points of fame.
    inline constexpr std::int64_t kCinematographerFeeBase = 700, kCinematographerFeePer10 = 12;
    inline constexpr std::int64_t kComposerFeeBase = 800, kComposerFeePer10 = 20;
    inline constexpr std::int64_t kEditorFeeBase = 500, kEditorFeePer10 = 9;
    inline constexpr std::int64_t kNpcCrewPayPct = 4; // of the production budget, at most, for one person

    inline constexpr std::int64_t kCameraLeadInDays = 14, kCameraBufferDays = 7; // around the shooting days
    inline constexpr std::int64_t kEditorLeadInDays = 14;                        // before the last shooting day; then until the film is finished
    inline constexpr std::int64_t kComposerLeadInDays = 30;
    inline constexpr std::int64_t kComposerFilms = 4;                            // a composer writes for so many films at a time

    // How many a country has, next to its directors (pct).
    inline constexpr std::int64_t kCinematographersPct = 100, kComposersPct = 75, kEditorsPct = 80;
    inline constexpr std::int64_t kCrewYoungest = 24, kCrewOldest = 76;

    // ------------------------------------------------------------ what music does for a film
    /** How much a composer's name counts in a country, next to a star's (bp). Songs sell a film in India more than anywhere. */
    std::int64_t music_matters_bp(const std::string& market_code) noexcept;
    inline constexpr std::int64_t kComposerBuzzDivisor = 10;                     // an announcement: fame * music_matters / this
    inline constexpr std::int64_t kComposerStarPct = 60;                         // what is added to the stars of a film: fame * music_matters * this
    /** What a composer's name does to the sales of a soundtrack (bp); nobody known: less than usual. */
    inline constexpr std::int64_t kUnknownSoundtrackBp = 8'500, kSoundtrackBaseBp = 9'000, kSoundtrackPerFamePct = 40;

    // ------------------------------------------------------------ quality
    struct QualityWeights
    {
        std::int64_t screenplay = 28, direction = 25, acting = 23, technical = 8, cinematography = 6, editing = 4, music = 6, effects = 0;

        constexpr std::int64_t total() const noexcept { return screenplay + direction + acting + technical + cinematography + editing + music + effects; }
    };
    /** How much of what audiences expect from a film are effects: 0 none, 1 some, 2 a lot, 3 huge. */
    std::int64_t effects_expected(const std::string& genre, BudgetTier tier, const std::string& second = {}) noexcept;
    QualityWeights quality_weights(const std::string& genre, BudgetTier tier, std::int64_t effects_level, const std::string& second = {}) noexcept;

    inline constexpr std::int64_t kUnnamedCrew = 3'500;     // the work of a studio's own people
    inline constexpr std::int64_t kOwnEffectsBase = 2'500;  // effects made without a company, plus a fifth of what the budget allows
    inline constexpr std::int64_t kMoreEffects = 300;       // for every step more than expected

    struct CrewWork
    {
        bool applies = false;                      // films planned before ADR 0024 keep the older model
        std::int64_t cinematography = kUnnamedCrew; // craft
        std::int64_t editing = kUnnamedCrew;
        std::int64_t music = kUnnamedCrew;
        std::int64_t effects_level = 0;             // what a company delivered
        std::int64_t effects_work = 0;
    };
    struct CrewQuality
    {
        QualityResult film;
        std::int64_t cinematography = 0, editing = 0, music = 0, effects = 0;
        QualityWeights weights;
    };
    CrewQuality compute_crew_quality(const QualityInputs& in, const CrewWork& crew, const std::string& genre, BudgetTier tier, const std::string& second = {}) noexcept;

    // ------------------------------------------------------------ effects companies
    struct EffectsLevel
    {
        const char* code;
        const char* name;
        std::int64_t budget_pct;    // of the production budget
        std::int64_t least_tickets; // but at least this
        std::int64_t days;
        std::int64_t teams;
    };
    inline constexpr std::array<EffectsLevel, 4> kEffectsLevels = {{{"none", "None", 0, 0, 0, 0},
                                                                    {"some", "Some", 3, 2'000, 45, 1},
                                                                    {"a_lot", "A lot", 10, 20'000, 80, 2},
                                                                    {"huge", "Huge", 22, 80'000, 125, 4}}};
    inline constexpr std::int64_t kStudiosPerHouse = 3, kFewestHouses = 4;
    inline constexpr std::int64_t kHouseTeamsLo = 3, kHouseTeamsHi = 8, kHouseTeamsLeast = 2, kHouseTeamsMost = 12;
    inline constexpr std::int64_t kHouseCashTickets = 40'000;
    inline constexpr std::int64_t kMostBids = 4;
    inline constexpr std::int64_t kBidDaysLo = 3, kBidDaysHi = 6, kBidValidDays = 30, kEffectsAskAgainDays = 14;
    inline constexpr std::int64_t kPriceReputationBase = 7'000, kPriceReputationPct = 60, kPriceBusyBp = 1'500, kPriceNoiseBp = 800;
    inline constexpr std::int64_t kEffectsReplyDaysLo = 1, kEffectsReplyDaysHi = 3;
    inline constexpr std::int64_t kFloorBase = 8'200, kFloorReputationPct = 10, kFloorBusyBp = 600, kFloorNoiseBp = 400; // of the price it named
    inline constexpr std::int64_t kMeetWithinBp = 1'500, kOffendedBelowBp = 6'500;
    inline constexpr std::int64_t kHousePaySigningPct = 30, kHousePayStartPct = 40;                          // the rest on delivery
    inline constexpr std::int64_t kLateBaseBp = 1'500, kLateReliabilityDivisor = 4, kLateFullBp = 1'000;     // chance to be late
    inline constexpr std::int64_t kLateDaysLo = 7, kLateDaysHi = 28, kLateDaysPerLevel = 7;
    inline constexpr std::int64_t kPenaltyPctPerDay = 1, kPenaltyMostPct = 15;                               // of the price
    inline constexpr std::int64_t kWorkNoise = 900;
    inline constexpr std::int64_t kHouseGrowBp = 6'000, kHouseShrinkBp = 2'000, kHouseIdleYears = 3, kHouseFoundingPct = 50;
    inline constexpr std::int64_t kHouseReputationPerNomination = 40, kHouseReputationPerWin = 200;          // the award for visual effects
    inline constexpr std::array<std::int64_t, 4> kNpcEffectsPct = {0, 12, 20, 32};                           // of the production budget, at most

    struct HouseTerms
    {
        std::int64_t price_minor = 0;
        std::int64_t work_days = 0;
    };

    /** Teams of a company that work now or are promised. */
    bool effects_teams_busy(persistence::sqlite::SqliteConnection& conn, std::int64_t house_id, std::int64_t& out, std::string* error_message);

    // ------------------------------------------------------------ operations
    /** Asks companies for a price for this much work; level 0 decides to do without them. */
    OpResult op_ask_effects(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, std::int64_t level);
    /** Signs a company at the price of its bid. */
    OpResult op_accept_effects(StudioContext& ctx, std::int64_t actor, std::int64_t bid_id);
    /** Asks for a lower price, once for each bid. */
    OpResult op_bargain_effects(StudioContext& ctx, std::int64_t actor, std::int64_t bid_id, std::int64_t amount_minor);

    // ------------------------------------------------------------ called by the rest of the engine
    /** When the camera starts and stops and the film is finished, for a film in production. */
    bool load_production_dates(persistence::sqlite::SqliteConnection& conn, studio_detail::ProjectInfo& project, std::string* error_message);
    bool composer_is_full(persistence::sqlite::SqliteConnection& conn, std::int64_t person_id, bool& out, std::string* error_message);
    /** What the hired crew and the effects company give to a film that is being finished. */
    bool load_crew_work(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, CrewWork& out, std::string* error_message);
    /** Cameras roll: the effects company begins. */
    bool effects_shooting_started(StudioContext& ctx, const studio_detail::ProjectInfo& project, std::string* error_message);
    /** The day a film has to wait for its effects until; nothing when there is nothing to wait for. */
    bool effects_waited_for(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t now, std::optional<std::int64_t>& until, std::string& house,
                            std::string* error_message);
    /** The cameras stop: prices that were not taken no longer matter. */
    bool effects_shooting_ended(StudioContext& ctx, std::int64_t project_id, std::string* error_message);
    bool effects_cancelled(StudioContext& ctx, std::int64_t project_id, std::string* error_message);
    /** The film costs more or less than before: prices that were named for its effects follow (T7.9). */
    bool reprice_effects(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t project_id, std::int64_t old_cost, std::int64_t new_cost, std::string* error_message);
    /** A rival studio asks for prices when its film needs effects. */
    bool npc_ask_effects(StudioContext& ctx, std::int64_t company_id, const studio_detail::ProjectInfo& project, std::string* error_message);

    // ------------------------------------------------------------ what the player can order
    struct EffectsChoice
    {
        std::int64_t level = 0;
        std::int64_t low_minor = 0, high_minor = 0; // what companies usually ask
        std::int64_t days = 0;
        std::int64_t houses = 0;                    // with enough free teams today
    };
    struct EffectsOptions
    {
        std::int64_t project_id = 0;
        std::int64_t chosen = 0;
        std::int64_t expected = 0; // what audiences expect of such a film
        std::string currency;
        std::string problem;       // why nothing can be ordered now
        std::vector<EffectsChoice> choices;
    };
    bool effects_options(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t project_id, EffectsOptions& out, std::string* error_message);

    // ------------------------------------------------------------ events and setup
    void register_crew_handlers(CareerCalendar& calendar);
    /** Idempotent: the rule version, crew and effects companies for a world that has none, and the yearly review. Runs its own transaction. */
    bool ensure_crew(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
