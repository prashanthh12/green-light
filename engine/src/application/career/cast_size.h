#ifndef GREENLIGHT_APPLICATION_CAREER_CAST_SIZE_H
#define GREENLIGHT_APPLICATION_CAREER_CAST_SIZE_H

#include "studio_operations.h"
#include "studio_rules.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

/**
 * T7.6 how many people direct and act in a film (ADR 0031). Every value here is PROVISIONAL.
 *
 * - A film starts with one director, two leads and two supporting parts. Until
 *   the greenlight its studio may add parts or drop those nobody has signed for.
 * - Quality follows how good people are, never how many there are.
 * - Each known face beyond the first director and the first two leads makes a
 *   few more people hear about the film, the most famous first.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRuleCastSize = 35;
    inline constexpr const char* kCastSizeVersion = "t7-cast-1";

    struct PartRange
    {
        const char* role_kind;
        std::int64_t least; // these cannot be dropped
        std::int64_t usual; // what a new film starts with
        std::int64_t most;
    };
    inline constexpr std::array<PartRange, 3> kPartRanges{{{"director", 1, 1, 2}, {"lead_actor", 1, 2, 4}, {"supporting_actor", 0, 2, 8}}};
    /** Null for a role that every film has once. */
    const PartRange* part_range(const std::string& role_kind) noexcept;

    // ------------------------------------------------------------ fame
    inline constexpr std::int64_t kMainLeads = 2;                                     // with the first director, their average counts in full
    inline constexpr std::array<std::int64_t, 6> kMoreStarsPct{12, 7, 4, 3, 2, 1};    // of the fame of each further star; the last for all others
    inline constexpr std::int64_t kSupportingFamePct = 40;                            // a supporting actor against a lead
    inline constexpr std::size_t kQuietSupporting = 2;                                // the two most famous supporting actors add nothing, as ever

    struct Face
    {
        std::string role_kind;
        std::int64_t billing = 0;
        std::int64_t fame = 0; // 0..10000 in one country
    };
    /** How much the names of a team pull in a country (0..10000). */
    struct TeamFame
    {
        std::int64_t main = 0; // the average of the first director and the first two leads
        std::int64_t more = 0; // what every other star adds
        bool anybody = false;  // whether there is a director or a lead at all
        std::int64_t total() const noexcept { return clamp_i64(main + more, 0, 10'000); }
    };
    TeamFame fame_of(const std::vector<Face>& faces);
    /** The people signed for a project. */
    bool project_fame(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t market_id, TeamFame& out, std::string* error_message);
    /** The people credited in a finished film. */
    bool movie_fame(persistence::sqlite::SqliteConnection& conn, std::int64_t movie_id, std::int64_t market_id, TeamFame& out, std::string* error_message);

    // ------------------------------------------------------------ rival studios
    /** How many leads a rival's film has, by its size: chances of 1, 2, 3 and 4 in percent. */
    inline constexpr std::array<std::array<std::int64_t, 4>, 6> kRivalLeadsPct{{{30, 55, 12, 3}, {28, 55, 13, 4}, {18, 57, 18, 7}, {10, 55, 24, 11}, {6, 46, 30, 18}, {4, 40, 32, 24}}};
    /** The fewest and the most supporting parts, by size. */
    inline constexpr std::array<std::array<std::int64_t, 2>, 6> kRivalSupporting{{{0, 3}, {1, 3}, {1, 4}, {2, 5}, {2, 6}, {3, 8}}};
    inline constexpr std::int64_t kRivalSecondDirectorPct = 4;

    /** Chooses the parts of a rival's new film. */
    bool choose_rival_cast(StudioContext& ctx, std::int64_t project_id, BudgetTier tier, std::string* error_message);

    /** How many parts of a kind a film has now. */
    bool count_parts(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, const std::string& role_kind, std::int64_t& out, std::string* error_message);

    // ------------------------------------------------------------ operations
    /** One more part, up to the most a film can have; the entity is the part. */
    OpResult op_add_part(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, const std::string& role_kind);
    /** A part nobody has signed for, or has an offer for. */
    OpResult op_drop_part(StudioContext& ctx, std::int64_t actor, std::int64_t role_id);

    namespace studio_detail
    {
        /** Makes sure that the part with this number exists; nothing happens for numbers a film cannot have. */
        bool open_part(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, const std::string& role_kind, std::int64_t billing, std::string* error_message);
    }

    /** Registers the rules (new and updated careers). Call inside a transaction, or on its own. */
    bool ensure_cast_size(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
