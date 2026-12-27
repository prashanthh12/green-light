#ifndef GREENLIGHT_APPLICATION_CAREER_PUBLICITY_H
#define GREENLIGHT_APPLICATION_CAREER_PUBLICITY_H

#include "career_calendar.h"
#include "studio_operations.h"
#include "studio_rules.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/**
 * T6.11 posters, teasers, songs and trailers (ADR 0025). Every value here is
 * PROVISIONAL.
 *
 * - A studio shows a film in steps: a first look poster, a teaser, songs, a
 *   first trailer and a final trailer. It chooses the day of each, or shows it
 *   at once. Each needs something to show: pictures, scenes, finished songs,
 *   finished effects, a planned opening.
 * - Each brings people who know the film (awareness) and changes how much they
 *   look forward to it (anticipation). A teaser shows little and rarely hurts;
 *   a trailer shows what the film is like.
 * - Shown too early, people forget again. Teasers and trailers that come out
 *   around the same day share the attention of the public.
 * - Songs count most where people love film music. A hit makes a film known
 *   and its music rights more valuable.
 *
 * Rival studios use the same actions. The days everybody has chosen are public.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRulePublicity = 32;
    inline constexpr const char* kPublicityVersion = "t6-publicity-1";

    inline constexpr const char* kEventPublicity = "publicity.release"; // subject: publicity_item
    inline constexpr std::int32_t kPriorityPublicity = 340;             // after the day's productions, before a showcase
    inline constexpr std::int64_t kPublicityHour = 10;

    // ------------------------------------------------------------ the five kinds
    struct PublicityRule
    {
        const char* code;
        const char* name;
        std::int64_t cost_permille; // of the production budget
        std::int64_t least_tickets; // but at least this
        std::int64_t step;          // each step comes after the one before it; 0: whenever it is ready
        bool scenes;                // moving pictures, which compete for attention
    };
    inline constexpr std::array<PublicityRule, 5> kPublicityRules = {{{"poster", "first look poster", 1, 200, 1, false},
                                                                      {"teaser", "teaser", 5, 600, 2, true},
                                                                      {"song", "song", 4, 500, 0, false},
                                                                      {"trailer", "trailer", kTrailerPctOfBudget * 10, kTrailerMinTickets, 3, true},
                                                                      {"final_trailer", "final trailer", 10, 1'500, 4, true}}};
    const PublicityRule* publicity_rule(const std::string& code) noexcept;

    // When there is something to show.
    inline constexpr std::int64_t kTeaserShotPct = 30;             // of the shooting days are over
    inline constexpr std::int64_t kTrailerCutDays = 14;            // after the last shooting day
    inline constexpr std::int64_t kFirstSongDays = 45, kNextSongDays = 30; // after the music director signed
    inline constexpr std::int64_t kFinalTrailerFrom = 56, kFinalTrailerUntil = 3; // days before the opening
    inline constexpr std::int64_t kBetweenTrailers = 14;
    inline constexpr std::int64_t kPlanAheadDays = 400;

    // What each does. A reaction is 0..10,000; 5,000 is lukewarm.
    inline constexpr std::int64_t kPosterReactionBase = 2'800, kPosterReactionStarPct = 60, kPosterNoise = 900;
    inline constexpr std::int64_t kPosterAwareness = 80, kPosterPerReaction = 60;
    inline constexpr std::int64_t kTeaserReactionBase = 1'500, kTeaserLookPct = 45, kTeaserStarPct = 30, kTeaserNoise = 900;
    inline constexpr std::int64_t kTeaserAwareness = 150, kTeaserPerReaction = 40, kTeaserHopes = 60;
    inline constexpr std::int64_t kTrailerAwareness = 500, kFinalTrailerAwareness = 350;
    inline constexpr std::int64_t kFinalTrailerNoise = 400;
    inline constexpr std::int64_t kSongCraftPct = 55, kHitSong = 7'500, kWeakSong = 4'000;
    inline constexpr std::array<std::int64_t, 8> kSongWeightPct = {100, 75, 60, 45, 35, 30, 30, 30}; // the first songs are heard most
    inline constexpr std::int64_t kSongMostAwareness = 1'500;
    inline constexpr std::int64_t kSongListenersBp = 1'200;        // of a country, for a perfect song where music counts most

    /** How many songs of a film are released on their own. */
    std::int64_t songs_of_film(const std::string& market_code, const std::string& genre, const std::string& second_genre = {}) noexcept;
    /** People who come to know a film through a song (bp of the country), before the attention of the day. */
    std::int64_t song_awareness(std::int64_t reaction, std::int64_t music_bp, std::int64_t genre_bp, std::int64_t number) noexcept;
    /** What the songs people already know do to the sales of the whole soundtrack (bp). */
    std::int64_t song_value_bp(std::int64_t reaction) noexcept; // added for each song
    inline constexpr std::int64_t kSongsMostValueBp = 5'000;
    /** All of them together, 10,000 for a film without songs. */
    bool songs_value_bp(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t& out, std::string* error_message);

    // Attention: what comes out the same day counts whole, the day before or after half.
    inline constexpr std::int64_t kAttentionBase = 2'000, kLeastAttentionBp = 5'000, kTeaserCrowdPct = 50;
    std::int64_t attention_bp(std::int64_t own_awareness, std::int64_t crowd) noexcept;

    // Forgetting: weeks after the last thing people saw or heard.
    inline constexpr std::int64_t kHypeDays = 56, kForgetAwarenessBp = 300, kForgetHopes = 40, kForgetFloor = 300, kForgetHopesFloor = 1'200;

    // ------------------------------------------------------------ operations
    /** Chooses the day of one of the five kinds, or shows it at once when `release_at` is 0; an item already planned is moved. */
    OpResult op_plan_publicity(StudioContext& ctx, std::int64_t actor, const StudioArgs& args);
    OpResult op_cancel_publicity(StudioContext& ctx, std::int64_t actor, std::int64_t item_id);

    // ------------------------------------------------------------ called by the rest of the engine
    /** The film will not be made: what was planned for it is called off. */
    bool publicity_cancelled(StudioContext& ctx, std::int64_t project_id, std::string* error_message);
    /** Whether people have begun to forget a film that is still on its way. */
    bool hype_fades(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t now, bool& out, std::string* error_message);
    /** The part of a soundtrack nobody has heard yet (bp). */
    bool songs_unheard_bp(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t& out, std::string* error_message);
    /** What a rival studio shows of one of its films in the coming month. */
    bool npc_publicity(StudioContext& ctx, const studio_detail::CompanyInfo& studio, std::int64_t project_id, std::string* error_message);

    // ------------------------------------------------------------ what the player can plan
    struct PublicityOption
    {
        std::string kind;
        std::int64_t number = 1;
        std::string title;                        // of a song
        std::string status;                       // open, waiting (not ready before `earliest`), planned, released, blocked
        std::int64_t item_id = 0;
        std::int64_t earliest = 0;                // the first day it can come out
        std::optional<std::int64_t> latest;
        std::optional<std::int64_t> release_at;   // planned or released
        std::int64_t cost_minor = 0;
        std::int64_t suggested_at = 0;            // a day the studio's own people would choose
        std::string problem;                      // why it cannot be planned
        std::string waits_for;                    // what it needs before `earliest`
    };
    struct PublicityRival
    {
        std::int64_t release_at = 0;
        std::string title, studio, kind;
    };
    struct PublicityOptions
    {
        std::int64_t project_id = 0;
        std::string currency;
        std::string problem;                      // why nothing can be shown now
        std::int64_t songs_total = 0;
        std::int64_t music_bp = 0;                // how much songs count at home
        std::string composer;
        std::optional<std::int64_t> opening_at;   // the planned opening, when there is one
        std::int64_t finished_at = 0;             // the day the film should be finished
        std::optional<std::int64_t> remembered_until; // people begin to forget after this day
        bool forgetting = false;
        std::vector<PublicityOption> items;
        std::vector<PublicityRival> rivals;       // the teasers and trailers of others in the coming weeks
        std::vector<std::pair<std::int64_t, std::int64_t>> crowded; // (day, attention left for a teaser or trailer of this film)
    };
    bool publicity_options(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t project_id, std::int64_t now, PublicityOptions& out,
                           std::string* error_message);

    // ------------------------------------------------------------ events and setup
    void register_publicity_handlers(CareerCalendar& calendar);
    /** Idempotent: the rule version. Runs its own transaction. Films whose trailer is already out go on from there. */
    bool ensure_publicity(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
