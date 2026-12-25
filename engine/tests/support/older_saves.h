#ifndef GREENLIGHT_TESTS_SUPPORT_OLDER_SAVES_H
#define GREENLIGHT_TESTS_SUPPORT_OLDER_SAVES_H

#include <map>
#include <string>

/**
 * Upgrade tests copy a new career into the tables of an older schema. Games
 * before T6.5 had no returns to cinemas, so the copy leaves them out: planned
 * re-releases of rival studios with their contracts and reserved money, new
 * editions of old films, and the monthly event. Games before T6.6 had no
 * press either: what reviews, talk, rumours and showcases did to the audience
 * stays behind, with the news events, their letters and the bills for showcases and editions.
 * And before T6.9 cinemas were sized by visits: the rule about real screens stays behind.
 * And before T6.7 nobody learned, retired or closed: the yearly and monthly
 * events of the industry stay behind, with what they changed in people and names.
 */
namespace older_saves
{
    /** Writes a new world into a file of a version before 14, which has no tables for the exchange rates and the size of money; they are left out. */
    template <class Connection, class World>
    bool write_world_without_rates(Connection& c, const World& world, const std::string& uuid, const std::string& created, std::string* e)
    {
        return c.execute("CREATE TEMP TABLE exchange_rate(currency_code,at_minute,per_dollar_micro);") && c.execute("CREATE TEMP TABLE economy(id,money_scale);") &&
               greenlight::persistence::career::write_new_world(c, world, uuid, created, e) && c.execute("DROP TABLE temp.exchange_rate;") && c.execute("DROP TABLE temp.economy;");
    }

    /** The columns to copy into a schema before 15, which has no mega budgets: such films become tentpoles. */
    inline std::string without_mega(std::string columns)
    {
        static const std::string column = "budget_tier";
        const std::size_t at = columns.find(column);
        if (at != std::string::npos) columns.replace(at, column.size(), "CASE budget_tier WHEN 'mega' THEN 'tentpole' ELSE budget_tier END");
        return columns;
    }

    /** Adds the cinemas of T4 to a file of a version before 15 the way games of that time did: with their audience rule. */
    template <class Connection, class Bootstrap>
    bool with_old_economy(Connection& c, Bootstrap bootstrap)
    {
        return c.execute("CREATE TEMP TABLE economy(id,money_scale);") && bootstrap() && c.execute("DROP TABLE temp.economy;");
    }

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
            {"audience_snapshot", "source NOT IN('re_release','showcase','reviews','talk','rumour')"},
            {"movie_version", "method NOT IN('restoration','recut','dub')"},
            {"scheduled_event", "kind NOT LIKE 'legacy.%' AND kind NOT LIKE 'media.%' AND kind NOT IN('industry.year','industry.generations','industry.screens')"},
            {"rule_version", "id NOT IN(24,25,28,29,30)"},
            {"person_attribute", "rule_version_id<>28"},
            {"reputation_history", "rule_version_id<>28"},
            {"journal_entry", "source_key NOT LIKE 'showcase:%' AND source_key NOT LIKE 'edition:%'"},
            {"journal_line", "entry_id NOT IN(SELECT id FROM src.journal_entry WHERE source_key LIKE 'showcase:%' OR source_key LIKE 'edition:%')"},
            {"inbox_item", "(source_event_id IS NULL OR source_event_id NOT IN(SELECT id FROM src.scheduled_event WHERE kind LIKE 'legacy.%' OR kind LIKE 'media.%' OR kind='industry.year'))"},
        };
        const auto it = kLeftOut.find(table);
        if (it == kLeftOut.end()) return own.empty() ? std::string() : " WHERE " + own;
        return " WHERE " + it->second + (own.empty() ? std::string() : " AND (" + own + ")");
    }

    /** The same for a copy into schema 12, which knows returns but no press. */
    inline std::string without_media(const std::string& table)
    {
        static const std::map<std::string, std::string> kLeftOut = {
            {"audience_snapshot", "source NOT IN('showcase','reviews','talk','rumour')"},
            {"scheduled_event", "kind NOT LIKE 'media.%' AND kind NOT IN('industry.year','industry.generations','industry.screens')"},
            {"rule_version", "id NOT IN(25,28,29,30)"},
            {"person_attribute", "rule_version_id<>28"},
            {"reputation_history", "rule_version_id<>28"},
            {"journal_entry", "source_key NOT LIKE 'showcase:%'"},
            {"journal_line", "entry_id NOT IN(SELECT id FROM src.journal_entry WHERE source_key LIKE 'showcase:%')"},
            {"inbox_item", "(source_event_id IS NULL OR source_event_id NOT IN(SELECT id FROM src.scheduled_event WHERE kind LIKE 'media.%' OR kind='industry.year'))"},
        };
        const auto it = kLeftOut.find(table);
        return it == kLeftOut.end() ? std::string() : " WHERE " + it->second;
    }

    /** Must be 0 before copying: money that a return already moved cannot be left out. */
    inline constexpr const char* kOpenedReturns = "SELECT count(*) FROM src.release_run WHERE kind='re_release' AND status NOT IN('planned','cancelled');";
}

#endif
