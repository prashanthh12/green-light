#ifndef GREENLIGHT_TESTS_SUPPORT_OLDER_SAVES_H
#define GREENLIGHT_TESTS_SUPPORT_OLDER_SAVES_H

#include <map>
#include <string>

/**
 * Upgrade tests copy a new career into the tables of an older schema. Games
 * before T6.5 had no returns to cinemas, so the copy leaves them out: planned
 * re-releases of rival studios with their contracts and reserved money, new
 * editions of old films, and the monthly event.
 */
namespace older_saves
{
    /** The WHERE clause for copying `table`, joined with the test's own condition. */
    inline std::string without_returns(const std::string& table, const std::string& own)
    {
        static const std::string runs = "(SELECT id FROM src.release_run WHERE kind='re_release')";
        static const std::string contracts = "(SELECT id FROM src.distribution_contract WHERE run_id IN" + runs + ")";
        static const std::map<std::string, std::string> kLeftOut = {
            {"release_run", "kind='original'"},
            {"release_market", "run_id NOT IN" + runs},
            {"distribution_contract", "run_id NOT IN" + runs},
            {"distribution_terms", "contract_id NOT IN" + contracts},
            {"commitment", "source_key NOT LIKE 'rerelease:%'"},
            {"audience_snapshot", "source<>'re_release'"},
            {"movie_version", "method NOT IN('restoration','recut','dub')"},
            {"scheduled_event", "kind NOT LIKE 'legacy.%'"},
            {"rule_version", "id<>24"},
            {"inbox_item", "(source_event_id IS NULL OR source_event_id NOT IN(SELECT id FROM src.scheduled_event WHERE kind LIKE 'legacy.%'))"},
        };
        const auto it = kLeftOut.find(table);
        if (it == kLeftOut.end()) return own.empty() ? std::string() : " WHERE " + own;
        return " WHERE " + it->second + (own.empty() ? std::string() : " AND (" + own + ")");
    }

    /** Must be 0 before copying: money that a return already moved cannot be left out. */
    inline constexpr const char* kOpenedReturns = "SELECT count(*) FROM src.release_run WHERE kind='re_release' AND status NOT IN('planned','cancelled');";
}

#endif
