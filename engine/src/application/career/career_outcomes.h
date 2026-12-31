#ifndef GREENLIGHT_APPLICATION_CAREER_CAREER_OUTCOMES_H
#define GREENLIGHT_APPLICATION_CAREER_CAREER_OUTCOMES_H

#include "../../persistence/sqlite/sqlite_connection.h"

#include <cstdint>
#include <string>
#include <vector>

/**
 * T5 career outcomes (rule t5-outcome-1, ADR 0009). Every value is
 * PROVISIONAL. When a theatrical run completes, the film leaves an immutable
 * public record (film_result), the producer's reputation moves with the
 * verdict and the audience's reception, and the credited talent's popularity
 * moves in each market the film played, by reception and reach. The same
 * rule applies to the player and to every NPC studio, and nothing here reads
 * hidden quality: only audience score, admissions and the verdict.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRuleOutcome = 18;
    inline constexpr const char* kOutcomeVersion = "t5-outcome-1";

    /** Reputation change (0..10000 scale) by verdict, before the audience-score term. */
    inline constexpr std::int64_t reputation_verdict_delta(const std::string& verdict) noexcept
    {
        return verdict == "blockbuster" ? 350 : verdict == "hit" ? 180 : verdict == "average" ? 40 : verdict == "flop" ? -120 : -250;
    }
    inline constexpr std::int64_t kReputationPerScorePoint = 3;  // (audience score - 50) x 3
    inline constexpr std::int64_t kReputationFloor = 500;        // a studio never falls below 5.0

    /** Popularity change per market: reception (score - 50) x 8 plus reach, weighted by role. */
    inline constexpr std::int64_t kPopularityPerScorePoint = 8;
    inline constexpr std::int64_t kReachFullBp = 500;            // 5% of a market's annual admissions = full reach
    inline constexpr std::int64_t kPopularityReachMax = 300;
    inline constexpr std::int64_t kReceptionMinSeenPct = 25;     // reception counts at least 25% even where few saw it
    inline constexpr std::int64_t popularity_role_weight_pct(const std::string& role_kind, std::int64_t billing) noexcept
    {
        if (role_kind == "lead_actor") return billing <= 1 ? 100 : 80;
        if (role_kind == "director") return 70;
        if (role_kind == "supporting_actor") return 50;
        if (role_kind == "composer") return 40; // T6.10
        if (role_kind == "cinematographer") return 25;
        if (role_kind == "editor") return 15;
        return 30; // writer
    }

    struct TalentMove
    {
        std::int64_t person_id = 0;
        std::string name;
        std::string role_kind;
        std::int64_t market_id = 0;
        std::int64_t before = 0;
        std::int64_t after = 0;
    };

    struct ReleaseOutcome
    {
        std::int64_t audience_score = 0;
        std::int64_t reputation_before = 0;
        std::int64_t reputation_after = 0;
        std::int64_t reputation_delta = 0; // before the limits
        std::int64_t headline_market_id = 0;
        std::vector<TalentMove> talent; // home-market moves first
    };

    /**
     * Applies t5-outcome-1 for a run that has just completed with `verdict`.
     * Idempotent per run (film_result and reputation_history are unique per run).
     */
    bool apply_release_outcome(persistence::sqlite::SqliteConnection& conn, std::int64_t run_id, const std::string& verdict,
                               std::int64_t today, ReleaseOutcome& out, std::string* error_message);

    /** Registers the outcome rule version (new and upgraded saves). Call inside a transaction. */
    bool ensure_outcome_rules(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
