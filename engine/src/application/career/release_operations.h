#ifndef GREENLIGHT_APPLICATION_CAREER_RELEASE_OPERATIONS_H
#define GREENLIGHT_APPLICATION_CAREER_RELEASE_OPERATIONS_H

#include "release_rules.h"
#include "studio_operations.h"

#include <cstdint>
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

    /** Public forecast a distributor uses to accept or decline a film in its market. */
    struct DistributionQuote
    {
        bool eligible = false;      // distributor exists, is active and covers the market
        bool accepts = false;
        std::int64_t forecast_share_bp = 0;
        std::int64_t required_share_bp = 0;
        std::int64_t push_awareness = 0;
        std::string reason;
    };
    bool quote_distribution(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t market_id,
                            std::int64_t distributor_id, DistributionQuote& out, std::string* error_message);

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
    bool ensure_release_operations(persistence::sqlite::SqliteConnection& conn, std::string* error_message);

    /** NPC release planning (called from the monthly review for release-ready films). */
    bool npc_plan_release(StudioContext& ctx, std::int64_t company_id, std::int64_t project_id, std::int64_t risk_appetite,
                          std::string* error_message);

    /** Public drawing power (0..10000) of a film's director and two leads in a market. */
    bool film_star_power(persistence::sqlite::SqliteConnection& conn, std::int64_t movie_id, std::int64_t market_id, std::int64_t& out,
                         std::string* error_message);
    /** Public taste (0..10000) for a genre in a market. */
    bool film_genre_fit(persistence::sqlite::SqliteConnection& conn, std::int64_t market_id, const std::string& genre, std::int64_t& out,
                        std::string* error_message);

    /** Show-slot plan for a runtime: shows per screen per day (0 if the film is too long for any slot). */
    std::int64_t shows_per_screen_for_runtime(std::int64_t runtime_minutes) noexcept;
}

#endif
