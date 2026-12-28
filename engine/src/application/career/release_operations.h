#ifndef GREENLIGHT_APPLICATION_CAREER_RELEASE_OPERATIONS_H
#define GREENLIGHT_APPLICATION_CAREER_RELEASE_OPERATIONS_H

#include "release_rules.h"
#include "studio_operations.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace greenlight::application::career
{
    /**
     * T4 distribution, exhibition, CineBook and box office (ADR 0008).
     *
     * Release planning goes through the same studio command path as every
     * other studio action (StudioAction::PlanRelease / CancelRelease), so the
     * player and NPC studios meet the same checks. One daily calendar event,
     * release.daily, runs the whole theatrical market while any release is
     * active:
     *   1. recognises yesterday's show days once (admissions, tax, net),
     *      then updates word of mouth and awareness;
     *   2. opens bookings (committing opening-week programmes) and releases films;
     *   3. on Thursdays settles the past week's receipts under each contract's
     *      signed terms and sets next week's programme from forecast demand;
     *   4. books today's tickets for every programmed show day within the
     *      booking window, never beyond capacity.
     */

    /** One market of a release plan: the market and the distributor partnering there. */
    struct DistributionAssignment
    {
        std::int64_t market_id = 0;
        std::int64_t distributor_id = 0;
    };

    OpResult op_plan_release(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, std::int64_t release_at,
                             const std::vector<DistributionAssignment>& assignments);
    /** Withdraws a planned release before bookings open; the film returns to release_ready. */
    OpResult op_cancel_release(StudioContext& ctx, std::int64_t actor, std::int64_t project_id);

    // ------------------------------------------------------------ shared with re-releases (T6.5, rereleases.h)
    /** Checks that a day can be an opening day: a Friday, two weeks to a year ahead. */
    OpResult check_opening_day(std::int64_t release_at, std::int64_t now);
    bool market_has_cinemas(persistence::sqlite::SqliteConnection& conn, std::int64_t market_id, bool& out, std::string* error_message);

    /** Where a run starts in one market. A first run has no word of mouth yet and everybody's curiosity. */
    struct RunMarketStart
    {
        std::int64_t market_id = 0;
        std::int64_t distributor_id = 0;
        std::int64_t awareness = 0;
        std::int64_t anticipation = 0;
        std::int64_t star = 0;
        std::int64_t genre_fit = 0;
        std::int64_t language_bp = 10000;
        std::optional<std::int64_t> wom;
        std::int64_t wom_weight = 0;
        std::int64_t interest_bp = 10000;
        std::int64_t reach_bp = 10000; // what the size of the film does for it here (ADR 0019)
        std::int64_t first_people = 0; // who saw a returning film the first time it ran here (0: it never did)
        std::string shown_in = "original"; // original, subtitles or dub (T7.13)
    };
    /** What the size and the language of a finished film mean for its return to cinemas in one country. 10000 twice in older careers. */
    bool return_reach(persistence::sqlite::SqliteConnection& conn, std::int64_t movie_id, std::int64_t market_id, std::int64_t& reach_bp,
                      std::int64_t& taste_bp, std::string* error_message);
    struct RunPlan
    {
        std::int64_t producer_id = 0;
        std::int64_t project_id = 0;
        std::int64_t movie_id = 0;
        std::int64_t version_id = 0;
        bool returning = false;
        std::optional<std::int64_t> marathon_id;
        std::optional<std::int64_t> print_rating;
        std::int64_t release_at = 0;
        std::vector<RunMarketStart> markets;
    };
    /** Writes a checked plan down: the run, one contract with TEST-ONLY terms per market, and the daily market event. */
    bool book_run(StudioContext& ctx, const RunPlan& plan, std::int64_t& run_id, std::string* error_message);

    /** How the curiosity about a returning film fades from day to day (bp of the opening day). */
    std::int64_t return_novelty_bp(std::int64_t release_at, std::int64_t day) noexcept;
    struct ReturnForecast
    {
        std::int64_t share_bp = 0;    // of the market's cinema-goers on the opening day
        std::int64_t admissions = 0;  // over the run, in an ordinary season
    };
    /** The part of all tickets sold in the last half year that went to films of this world's studios, by market (bp). */
    bool films_share_lately(persistence::sqlite::SqliteConnection& conn, std::int64_t now, std::map<std::int64_t, std::int64_t>& out_bp, std::string* error_message);
    /**
     * What the trade expects of a returning film in one market, from public
     * facts alone: other films are expected to be as popular as they have been
     * lately (`others_share_bp`, see films_share_lately).
     */
    bool forecast_return(persistence::sqlite::SqliteConnection& conn, const RunMarketStart& start, std::int64_t release_at, std::int64_t weeks,
                         std::int64_t runtime, std::int64_t streams_at, std::int64_t others_share_bp, ReturnForecast& out, std::string* error_message);

    /** Public forecast a distributor uses to accept or decline a film in its market. */
    struct DistributionQuote
    {
        bool eligible = false;      // distributor exists, is active and covers the market
        bool accepts = false;
        std::int64_t forecast_share_bp = 0;
        std::int64_t required_share_bp = 0;
        std::int64_t push_awareness = 0;
        std::string reason;
        std::string shown_in = "original";  // original, subtitles or dub: as people there would see it (T7.13)
        std::int64_t dub_ready_at = 0;      // of the studio's own dub; the share counts it, also when it comes after the opening
        std::int64_t dubbed_share_bp = 0;   // what a dub would make of the share
    };
    bool quote_distribution(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t market_id,
                            std::int64_t distributor_id, DistributionQuote& out, std::string* error_message);

    /** What a dub in the language of one country would do for a film there, from public facts alone (T7.13, dubbing.h). */
    struct DubOutlook
    {
        std::int64_t market_id = 0;
        bool event = false;              // distributors there dub it themselves
        bool opens = false;              // its release is planned there, or a distributor would take it
        std::int64_t subtitled_bp = 0;   // who can follow it without this dub
        std::int64_t dubbed_bp = 0;      // and with it
        std::int64_t extra_tickets = 0;  // over the run
        std::int64_t earns_minor = 0;    // what they leave the studio, in its own money
    };
    /** Every country with cinemas and another language, for a dub that is ready on `ready_at`. The film may still be edited. */
    bool dub_outlook(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t ready_at, std::int64_t now, std::vector<DubOutlook>& out,
                     std::string* error_message);
    /** Lets a planned or running release be heard in every dub that is ready, or will be on its opening day. */
    bool update_run_languages(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t now, std::string* error_message);

    /**
     * Signs a new terms revision for show days on or after `effective_from`.
     * Amendments are prospective only: effective_from must be later than any
     * show day already settled and not before today. Used by tests and future
     * renegotiation; the player UI does not offer it in T4.
     */
    bool amend_distribution_terms(persistence::sqlite::SqliteConnection& conn, std::int64_t contract_id, std::int64_t effective_from,
                                  const std::string& policy_code, bool test_only, std::int64_t exhibitor_bp, std::int64_t distributor_bp,
                                  std::int64_t now, std::int64_t& out_terms_id, std::string* error_message);

    bool handle_release_daily(EventContext& ctx, std::string* error_message);
    void register_release_handlers(CareerCalendar& calendar);

    /**
     * Idempotent upgrade and last step of career creation: T4 rule versions,
     * market exhibition parameters and genre affinities, and each exhibitor's
     * cinema circuit. Runs its own transaction.
     */
    /** Screens a country has room for: the real number, more or fewer as visits (tickets a year times demand) move away from the start. */
    std::int64_t screens_for_visits(const std::string& market_code, bool real, std::int64_t visits, std::int64_t visits_at_start) noexcept;

    bool ensure_release_operations(persistence::sqlite::SqliteConnection& conn, std::string* error_message);

    /** NPC release planning (called from the monthly review for release-ready films). */
    bool npc_plan_release(StudioContext& ctx, std::int64_t company_id, std::int64_t project_id, std::int64_t risk_appetite,
                          std::string* error_message);

    /** Public drawing power (0..10000) of a film's director and two leads in a market. */
    bool film_star_power(persistence::sqlite::SqliteConnection& conn, std::int64_t movie_id, std::int64_t market_id, std::int64_t& out,
                         std::string* error_message);
    /** Public taste (0..10000) for a film of one or two genres in a market. */
    bool film_genre_fit(persistence::sqlite::SqliteConnection& conn, std::int64_t market_id, const std::string& genre, const std::string& second, std::int64_t& out,
                        std::string* error_message);

    /** Show-slot plan for a runtime: shows per screen per day (0 if the film is too long for any slot). */
    std::int64_t shows_per_screen_for_runtime(std::int64_t runtime_minutes) noexcept;
}

#endif
