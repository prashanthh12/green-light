#ifndef GREENLIGHT_APPLICATION_CAREER_MEDIA_H
#define GREENLIGHT_APPLICATION_CAREER_MEDIA_H

#include "studio_operations.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

/**
 * T6.6 news, rumours, talk and showcases (ADR 0016). Every value here is
 * PROVISIONAL.
 *
 * Once a day the news desk reads what the other modules recorded and writes it
 * up. Every item names the record it comes from and is written once. It is
 * official (somebody announced it), reported (figures, results, reviews) or a
 * rumour.
 *
 * A rumour is only what people say. Some come from somebody who talked, some
 * are guesses, and the game never tells which. A rumour changes no fact. It is
 * settled by facts that are public by then: confirmed, proved wrong, or
 * forgotten.
 *
 * What people say about a film (how many, and in what mood) is kept apart from
 * awareness and anticipation. It moves those two a little: fresh news keeps a
 * film in conversation, and long silence cools the hopes for it.
 *
 * A showcase presents several films on one day through the same announcement
 * and trailer rules as everywhere else. Its outcome is stored when it is held;
 * a replay only reads it. Other studios follow the same rules.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRuleMedia = 25;
    inline constexpr const char* kMediaVersion = "t6-media-1";

    inline constexpr const char* kEventMediaDaily = "media.daily";
    inline constexpr const char* kEventShowcase = "media.showcase";
    inline constexpr std::int32_t kPriorityShowcase = 350;    // after the day's productions are finished
    inline constexpr std::int32_t kPriorityMediaDaily = 900;  // last: it writes about everything else that happened

    // ------------------------------------------------------------ reviews
    inline constexpr std::int64_t kReviewLeadDays = 2;
    inline constexpr std::int64_t kReviewNoise = 900;
    inline constexpr std::int64_t kReviewFocusPct = 45;        // how much an outlet's own interest counts
    inline constexpr std::int64_t kReviewDivisor = 6, kReviewMaxEffect = 500;
    inline constexpr std::int64_t kReviewAwareness = 60;
    /** One outlet's score, 0..100, from the finished film. */
    std::int64_t review_score(std::int64_t overall, std::int64_t focus, std::int64_t strictness, std::int64_t noise) noexcept;
    /** What an average score (0..100) does to the hopes for a film. */
    std::int64_t review_effect(std::int64_t average) noexcept;

    // ------------------------------------------------------------ rumours
    inline constexpr std::int64_t kRumourChancePct = 60;       // of each of a week's chances to become one
    inline constexpr std::int64_t kStudiosPerRumour = 12;      // one chance a week for every so many studios
    inline constexpr std::int64_t kRumourGuessPct = 35;        // the rest come from somebody who knows
    inline constexpr std::int64_t kRumourSecretDays = 14;      // a new project stays quiet at least this long
    inline constexpr std::int64_t kRumourRestDays = 365;       // before the same thing is said again
    inline constexpr std::int64_t kRumourDays[4] = {240, 150, 365, 120}; // project, casting, sequel, licence
    inline constexpr std::int64_t kRumourMinPopularity = 3'500;
    inline constexpr std::int64_t kRumourHeard = 200;          // awareness when a rumour turns out to be true
    inline constexpr std::int64_t kRumourDenialCost = 300;     // hopes lost when a studio denied what was true
    inline constexpr std::int64_t kRumourLetdown = 150;        // hopes lost when nobody denied what was wrong
    inline constexpr std::int64_t kNpcDenialPct = 12;          // a week, whether true or not

    // ------------------------------------------------------------ talk
    inline constexpr std::int64_t kTalkWeeks = 6;              // after the opening
    inline constexpr std::int64_t kFreshNewsDays = 56, kStaleNewsDays = 182;
    inline constexpr std::int64_t kTalkAwareness = 10;         // a week, at a neutral mood
    inline constexpr std::int64_t kSilenceCost = 40, kSilenceFloor = 1'200;

    // ------------------------------------------------------------ showcases
    enum class ShowcaseScale : std::uint8_t
    {
        Stream = 0,
        Theatre = 1,
        Arena = 2
    };
    struct ShowcaseScaleRule
    {
        const char* code;
        std::int64_t cost_tickets;
        std::int64_t min_items;
        std::int64_t awareness;       // what one item alone gains at home (bp)
        std::int64_t viewers_bp;      // of the home market's people
        std::int64_t foreign_markets; // the largest others that watch
        std::int64_t foreign_bp;      // how much of the effect reaches them
    };
    inline constexpr ShowcaseScaleRule kShowcaseScales[3] = {
        {"stream", 2'500, 1, 400, 60, 3, 1'500},
        {"theatre", 12'000, 2, 900, 150, 5, 3'000},
        {"arena", 40'000, 3, 1'600, 400, 1'000, 5'000},
    };
    bool parse_showcase_scale(const std::string& code, ShowcaseScale& out) noexcept;
    inline constexpr std::int64_t kMaxShowcaseItems = 8;
    inline constexpr std::int64_t kShowcaseMinDays = 21, kShowcaseMaxDays = 180;
    inline constexpr std::size_t kMinShowcaseName = 3, kMaxShowcaseName = 48;
    inline constexpr std::int64_t kShowcaseRestDays = 365;     // people tire of a studio that calls them again too soon
    inline constexpr std::int64_t kSurprise = 900;             // for something nobody expected
    inline constexpr std::int64_t kShowcaseNoise = 700;
    inline constexpr std::int64_t kClosingBp = 12'500, kOpeningBp = 11'000;
    /** Attention for each item (bp): more films share one audience. */
    std::int64_t showcase_share_bp(std::int64_t items) noexcept;
    /** The last item gets the most attention, then the first. */
    std::int64_t showcase_position_bp(std::int64_t position, std::int64_t items) noexcept;
    /** How many of the usual viewers come (bp), by days since the studio's last showcase. */
    std::int64_t showcase_rest_bp(std::optional<std::int64_t> days_since_last) noexcept;
    inline constexpr std::int64_t kNpcShowcasePct = 12, kNpcShowcaseRestDays = 300, kNpcShowcaseCash = 40;

    // ------------------------------------------------------------ records and milestones
    inline constexpr std::int64_t kRecordQuietDays = 365;      // records of the first year are only written down
    inline constexpr std::int64_t kCinemaDayRestDays = 60;     // a busy season makes the news once

    // ------------------------------------------------------------ commands
    OpResult op_plan_showcase(StudioContext& ctx, std::int64_t actor, const std::string& name, const std::string& scale, std::int64_t held_at,
                              const std::vector<std::pair<std::string, std::int64_t>>& items);
    OpResult op_cancel_showcase(StudioContext& ctx, std::int64_t actor, std::int64_t showcase_id);
    /** The studio says a rumour about it is not true, whether it is or not. */
    OpResult op_deny_rumour(StudioContext& ctx, std::int64_t actor, std::int64_t rumour_id);

    // ------------------------------------------------------------ what a studio could show
    struct ShowcaseOption
    {
        std::string kind;            // reveal, first_look, trailer, film_plan
        std::int64_t id = 0;         // project, or planned film for film_plan
        std::string title;
        std::string genre;
        std::string stage;
        std::int64_t pull = 0;       // how strongly it should draw people, before any surprise
        bool rumoured = false;       // people already talk about it
        std::optional<std::int64_t> ready_at;    // first day it can be shown, when that is not today
        std::optional<std::int64_t> finished_at; // first_look: when the film should be finished, and a trailer says more
    };
    struct ShowcaseOptions
    {
        struct Scale
        {
            std::string code;
            std::int64_t cost_minor = 0;
            std::int64_t min_items = 0;
            std::int64_t viewers = 0;  // expected, with ordinary films
            std::int64_t markets = 0;
        };
        std::string currency;
        std::int64_t available_minor = 0;
        std::int64_t earliest = 0, latest = 0;
        std::int64_t rest_bp = 10'000;
        std::string problem;         // why none can be planned now
        std::vector<Scale> scales;
        std::vector<ShowcaseOption> items;
    };
    bool showcase_options(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t now, ShowcaseOptions& out, std::string* e);

    /** Whether a planned showcase of its studio will announce this project or show its trailer. */
    bool reserved_for_showcase(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, bool& out, std::string* e);
    /** Another studio now and then books a showcase when it has enough to show. */
    bool npc_showcase(StudioContext& ctx, std::int64_t company_id, std::string* e);

    void register_media_handlers(CareerCalendar& calendar);
    /** Idempotent: outlets, the rule version, records from before the career and the first news desk. Runs its own transaction. */
    bool ensure_media(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
