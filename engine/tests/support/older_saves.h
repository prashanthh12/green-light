#ifndef GREENLIGHT_TESTS_SUPPORT_OLDER_SAVES_H
#define GREENLIGHT_TESTS_SUPPORT_OLDER_SAVES_H

#include <map>
#include <string>
#include <vector>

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
 * And before T6.10 nobody stood behind the camera and no company made visual
 * effects: remove_crew takes them out of a closed career before it is copied.
 * And before T6.11 a film had one trailer and nothing else to show:
 * remove_publicity takes the rest out. What it cost stays paid, and people
 * who know a film because of it still know it.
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

    /** Takes all triggers away and gives them back, for changes to rows that are otherwise final. */
    template <class Connection>
    bool take_triggers(Connection& c, std::vector<std::string>& out)
    {
        for (;;)
        {
            std::string name, sql;
            c.query_text("SELECT name FROM sqlite_master WHERE type='trigger' LIMIT 1;", name);
            if (name.empty()) return true;
            c.query_text(("SELECT sql FROM sqlite_master WHERE type='trigger' AND name='" + name + "';").c_str(), sql);
            out.push_back(sql);
            if (!c.execute(("DROP TRIGGER " + name + ";").c_str())) return false;
        }
    }

    /** Takes posters, teasers, songs and planned trailers out of a closed career. */
    template <class Connection>
    bool remove_publicity(Connection& c, std::string* why)
    {
        std::vector<std::string> steps = {
            "PRAGMA foreign_keys=OFF;", "BEGIN IMMEDIATE;",
            "DELETE FROM publicity_item;",
            "UPDATE journal_entry SET source_key='gone:'||source_key WHERE source_key LIKE 'publicity:%';", // numbers of items are used again
            "DELETE FROM audience_snapshot WHERE source IN('poster','teaser','song');",
            "DELETE FROM news_item WHERE template_key LIKE 'publicity.%';",
            "DELETE FROM inbox_item WHERE kind LIKE 'publicity.%';",
            "DELETE FROM scheduled_event WHERE kind LIKE 'publicity.%';",
            "DELETE FROM rule_version WHERE id=32;",
        };
        std::vector<std::string> triggers;
        const auto run = [&](const std::string& sql) {
            if (c.execute(sql.c_str())) return true;
            *why = "remove publicity: " + std::string(c.last_error()) + " in " + sql;
            return false;
        };
        if (!take_triggers(c, triggers)) { *why = "remove publicity: triggers"; return false; }
        steps.insert(steps.end(), triggers.begin(), triggers.end());
        steps.insert(steps.end(), {"COMMIT;", "PRAGMA foreign_keys=ON;"});
        for (const std::string& sql : steps)
        {
            if (!run(sql)) return false;
        }
        std::int64_t lost = -1;
        c.query_int64("SELECT count(*) FROM pragma_foreign_key_check;", lost);
        if (lost != 0) *why = "remove publicity: " + std::to_string(lost) + " rows still point at it";
        return lost == 0;
    }

    /** The same for the file of a closed career. */
    template <class Connection>
    bool remove_publicity_from(const std::string& path, std::string* why)
    {
        Connection c;
        if (!c.open(path))
        {
            *why = "remove publicity: cannot open " + path;
            return false;
        }
        return remove_publicity(c, why);
    }

    /**
     * Takes the people behind the camera and the effects companies out of a
     * closed career, with everything that refers to them. What studios paid
     * them stays paid.
     */
    template <class Connection>
    bool remove_crew(Connection& c, std::string* why)
    {
        const auto text = [&](const std::string& sql) { std::string v; c.query_text(sql.c_str(), v); return v; };
        const auto number = [&](const std::string& sql) { std::int64_t v = -1; c.query_int64(sql.c_str(), v); return v; };
        const auto run = [&](const std::string& sql) {
            if (c.execute(sql.c_str())) return true;
            *why = "remove crew: " + std::string(c.last_error()) + " in " + sql;
            return false;
        };
        if (!remove_publicity(c, why)) return false;
        if (!run("PRAGMA foreign_keys=OFF;") || !run("BEGIN IMMEDIATE;")) return false;
        std::vector<std::string> triggers;
        if (!take_triggers(c, triggers)) return false;
        const char* first[] = {
            "DELETE FROM commitment WHERE status='open' AND source_key LIKE 'effects:%';",
            "DELETE FROM person WHERE id IN(SELECT person_id FROM person_profession WHERE is_primary=1 AND profession IN('cinematographer','composer','editor'));",
            "DELETE FROM person_profession WHERE profession IN('cinematographer','composer','editor');",
            "DELETE FROM company WHERE id IN(SELECT company_id FROM effects_house);",
            "DELETE FROM project_role WHERE role_kind IN('cinematographer','composer','editor');",
            "DELETE FROM movie_credit WHERE role_kind IN('cinematographer','composer','editor');",
            "DELETE FROM award_category WHERE code IN('best_cinematography','best_music','best_editing','best_effects');",
            "DELETE FROM quality_component WHERE component IN('cinematography','music','editing','effects');",
            "DELETE FROM industry_base WHERE kind IN('cinematographer','composer','editor');",
            "DELETE FROM industry_change WHERE kind LIKE 'effects%';",
            "DELETE FROM inbox_item WHERE kind LIKE 'effects%';",
            "DELETE FROM scheduled_event WHERE kind LIKE 'effects.%';",
            "UPDATE quality_assessment SET rule_version_id=11 WHERE rule_version_id=31;",
            "DELETE FROM rule_version WHERE id=31;",
        };
        for (const char* sql : first)
        {
            if (!run(sql)) return false;
        }
        // Then whatever pointed at something that is gone, until nothing does.
        const std::string links = "FROM sqlite_master m JOIN pragma_foreign_key_list(m.name) f WHERE m.type='table'";
        const std::int64_t count = number("SELECT count(*) " + links + ";");
        for (int round = 0; round < 12 && number("SELECT count(*) FROM pragma_foreign_key_check;") != 0; ++round)
        {
            for (std::int64_t i = 0; i < count; ++i)
            {
                const std::string sql = text("SELECT 'DELETE FROM '||m.name||' WHERE '||f.\"from\"||' IS NOT NULL AND '||f.\"from\"||' NOT IN(SELECT '||COALESCE(f.\"to\",'id')||' FROM '||f.\"table\"||');' " + links +
                                             " ORDER BY m.name,f.id,f.seq LIMIT 1 OFFSET " + std::to_string(i) + ";");
                if (!run(sql)) return false;
            }
        }
        // Numbers of contracts are used again, so what was set aside for the lost ones may not stay behind.
        if (!run("DELETE FROM commitment WHERE source_key LIKE 'contract:%' AND CAST(substr(source_key,10) AS INTEGER) NOT IN(SELECT id FROM talent_contract);") ||
            !run("UPDATE journal_entry SET source_key='gone:'||source_key WHERE source_key LIKE 'fee:%' AND CAST(substr(source_key,5) AS INTEGER) NOT IN(SELECT id FROM talent_contract);")) return false;
        for (const std::string& sql : triggers)
        {
            if (!run(sql)) return false;
        }
        if (number("SELECT count(*) FROM pragma_foreign_key_check;") != 0)
        {
            *why = "remove crew: something still points at it";
            return false;
        }
        return run("COMMIT;") && run("PRAGMA foreign_keys=ON;");
    }

    /** The same for the file of a closed career. */
    template <class Connection>
    bool remove_crew_from(const std::string& path, std::string* why)
    {
        Connection c;
        if (!c.open(path))
        {
            *why = "remove crew: cannot open " + path;
            return false;
        }
        return remove_crew(c, why);
    }

    /** What an upgrade adds in T6.10: people behind the camera, effects companies and the money these open with. A comparison of before and after leaves them out. */
    inline constexpr const char* kPeople = "(SELECT * FROM person WHERE id NOT IN(SELECT person_id FROM person_profession WHERE is_primary=1 AND profession IN('cinematographer','composer','editor')))";
    inline constexpr const char* kCompanies = "(SELECT * FROM company WHERE id NOT IN(SELECT company_id FROM company_role WHERE role='effects'))";
    inline constexpr const char* kLines = "(SELECT * FROM journal_line WHERE entry_id NOT IN(SELECT id FROM journal_entry WHERE source_key IN(SELECT 'opening:'||company_id FROM company_role WHERE role='effects')))";

    /** Must be 0 before copying: money that a return already moved cannot be left out. */
    inline constexpr const char* kOpenedReturns = "SELECT count(*) FROM src.release_run WHERE kind='re_release' AND status NOT IN('planned','cancelled');";
}

#endif
