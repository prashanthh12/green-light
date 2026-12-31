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
 * And before T7.4 no studio owned another company: remove_businesses.
 * And before T7.6 no part of a film could be dropped: remove_cast_size. Who
 * has signed for a third or fourth lead keeps the part.
 * And before T7.7 nobody had a share of a film: remove_film_shares. What was
 * paid for them stays paid, against the owners' equity.
 * And before T7.9 a film had one genre, characters had names only in franchises
 * and its cost was chosen: remove_film_plan.
 * And before T7.10 nobody had a wishlist, no film a total for all countries and
 * no phase was announced: remove_wishes.
 * And before T7.12 some rows were found by reading whole tables:
 * remove_faster_lookups. Nothing in the world is different.
 * And before T7.13 no film was dubbed before it opened: remove_dubbing. What
 * the dubs cost stays paid, and countries that were promised one still come.
 * And before T7.19 every studio made its films alone: remove_partners. What
 * partners paid each other stays paid, against the owners' equity.
 * And before T7.16 nobody counted what people earned, an audition kept no more
 * than its estimate, and how tickets are split was only a test:
 * remove_earnings. The shares were the same.
 * And before T7.11 nobody was said to be a woman or a man, and nobody was at
 * home in a kind of film: remove_people_traits. What learned people made of
 * their films stays as it was.
 * And before T7.2 studios paid no offices and borrowed nothing: remove_economy
 * gives the owners what is left of it, so that every studio keeps its cash.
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
            {"journal_entry", "source_key NOT LIKE 'showcase:%' AND source_key NOT LIKE 'edition:%' AND source_key NOT LIKE 'gone:dub:%'"},
            {"journal_line", "entry_id NOT IN(SELECT id FROM src.journal_entry WHERE source_key LIKE 'showcase:%' OR source_key LIKE 'edition:%' OR source_key LIKE 'gone:dub:%')"},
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

    /** Whether every signed split of ticket money is the approved one, or the same one of the time when it was a test. */
    inline constexpr const char* kOtherSplits =
        "SELECT count(*) FROM distribution_terms WHERE policy_code<>'test_fixed_40_10_50' AND NOT(exhibitor_bp=4500 AND distributor_bp=500 AND "
        "((rule_version_id=42 AND test_only=0 AND policy_code='fixed_45_5_50') OR (rule_version_id=16 AND test_only=1 AND policy_code='test_fixed_45_5_50')));";

    /** Takes co-productions out of a closed career, which is one of schema 30 then. */
    template <class Connection>
    bool remove_partners(Connection& c, std::string* why)
    {
        std::vector<std::string> triggers;
        const auto run = [&](const std::vector<std::string>& all) {
            for (const std::string& sql : all)
            {
                if (c.execute(sql.c_str())) continue;
                *why = "remove partners: " + std::string(c.last_error()) + " in " + sql;
                return false;
            }
            return true;
        };
        if (!run({"PRAGMA foreign_keys=OFF;", "BEGIN IMMEDIATE;", "DROP TABLE coproduction;", "DROP TABLE partner_offer;", "DROP TABLE partner_talk;"})) return false;
        if (!take_triggers(c, triggers)) { *why = "remove partners: triggers"; return false; }
        const std::string theirs = "('4870','4880','5160','5170')";
        std::vector<std::string> steps = {
            "UPDATE account_total SET balance_minor=balance_minor+COALESCE((SELECT sum(t.balance_minor) FROM account q JOIN account a ON a.company_id=q.company_id AND a.currency_code=q.currency_code "
            "AND a.code IN" + theirs + " JOIN account_total t ON t.account_id=a.id WHERE q.id=account_total.account_id AND q.code='3000'),0);",
            "DELETE FROM account_total WHERE account_id IN(SELECT id FROM account WHERE code IN" + theirs + ");",
            "UPDATE journal_line SET account_id=(SELECT q.id FROM account q JOIN account a ON a.id=journal_line.account_id WHERE q.company_id=a.company_id AND q.currency_code=a.currency_code AND q.code='3000') "
            "WHERE account_id IN(SELECT id FROM account WHERE code IN" + theirs + ");",
            "DELETE FROM account WHERE code IN" + theirs + ";", "UPDATE journal_entry SET source_key='gone:'||source_key WHERE source_key GLOB 'partners:*';", "DELETE FROM commitment WHERE source_key GLOB 'partners:*';",
            "DELETE FROM scheduled_event WHERE kind GLOB 'partners.*';", "DELETE FROM inbox_item WHERE kind GLOB 'partner.*';", "DELETE FROM news_item WHERE template_key='deal.partners';",
            "UPDATE reputation_history SET rule_version_id=(SELECT o.rule_version_id FROM reputation_history o WHERE o.run_id=reputation_history.run_id AND o.rule_version_id<>43 LIMIT 1) WHERE rule_version_id=43;",
            "DELETE FROM rule_version WHERE id=43;", "DELETE FROM migration_history WHERE version=31;", "PRAGMA user_version=30;"};
        steps.insert(steps.end(), triggers.begin(), triggers.end());
        steps.insert(steps.end(), {"COMMIT;", "PRAGMA foreign_keys=ON;"});
        if (!run(steps)) return false;
        std::int64_t lost = -1;
        c.query_int64("SELECT count(*) FROM pragma_foreign_key_check;", lost);
        if (lost != 0) *why = "remove partners: " + std::to_string(lost) + " rows still point at them";
        return lost == 0;
    }

    /** Takes career earnings and what auditions showed out of a closed career, and makes the split of ticket money a test again. It is one of schema 29 then. */
    template <class Connection>
    bool remove_earnings(Connection& c, std::string* why)
    {
        if (!remove_partners(c, why)) return false;
        std::vector<std::string> triggers;
        std::vector<std::string> steps = {
            "PRAGMA foreign_keys=OFF;", "BEGIN IMMEDIATE;", "DROP TABLE person_earning;",
            "ALTER TABLE audition DROP COLUMN saw_acting;", "ALTER TABLE audition DROP COLUMN saw_presence;", "ALTER TABLE audition DROP COLUMN saw_kind;",
            "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(16,'settlement','test_fixed_45_5_50','test_only','0','{\"label\":\"TEST-ONLY\"}');",
        };
        const auto run = [&](const std::vector<std::string>& all) {
            for (const std::string& sql : all)
            {
                if (c.execute(sql.c_str())) continue;
                *why = "remove earnings: " + std::string(c.last_error()) + " in " + sql;
                return false;
            }
            return true;
        };
        if (!run(steps)) return false;
        if (!take_triggers(c, triggers)) { *why = "remove earnings: triggers"; return false; }
        steps = {"UPDATE distribution_terms SET test_only=1,rule_version_id=16,policy_code=CASE WHEN policy_code='fixed_45_5_50' THEN 'test_fixed_45_5_50' ELSE policy_code END;",
                 "DELETE FROM rule_version WHERE id IN(41,42);", "DELETE FROM migration_history WHERE version=30;", "PRAGMA user_version=29;"};
        steps.insert(steps.end(), triggers.begin(), triggers.end());
        steps.insert(steps.end(), {"COMMIT;", "PRAGMA foreign_keys=ON;"});
        if (!run(steps)) return false;
        std::int64_t lost = -1;
        c.query_int64("SELECT count(*) FROM pragma_foreign_key_check;", lost);
        if (lost != 0) *why = "remove earnings: " + std::to_string(lost) + " rows still point at them";
        return lost == 0;
    }

    /** Contracts signed under the test keep their label for good. To compare the rest of a world with a new one, this gives them today's (tests only). */
    template <class Connection>
    bool forget_test_terms(Connection& c)
    {
        std::vector<std::string> triggers;
        if (!c.execute("BEGIN IMMEDIATE;") || !take_triggers(c, triggers)) return false;
        std::vector<std::string> steps = {"UPDATE distribution_terms SET test_only=0,rule_version_id=42,policy_code='fixed_45_5_50' WHERE policy_code='test_fixed_45_5_50';", "DELETE FROM rule_version WHERE id=16;"};
        steps.insert(steps.end(), triggers.begin(), triggers.end());
        steps.push_back("COMMIT;");
        for (const std::string& sql : steps)
        {
            if (!c.execute(sql.c_str())) return false;
        }
        return true;
    }

    /** Takes the dubs of films that had not opened yet out of a closed career, which is one of schema 28 then. */
    template <class Connection>
    bool remove_dubbing(Connection& c, std::string* why)
    {
        if (!remove_earnings(c, why)) return false;
        for (const char* sql : {"PRAGMA foreign_keys=OFF;", "BEGIN IMMEDIATE;", "CREATE TEMP TABLE made AS SELECT output_version_id AS id FROM project_dub WHERE output_version_id IS NOT NULL;", "DROP TABLE project_dub;",
                                "DELETE FROM movie_version WHERE id IN(SELECT id FROM temp.made);", "DROP TABLE temp.made;", "DELETE FROM inbox_item WHERE kind='release.dubs';", "DELETE FROM scheduled_event WHERE kind='film.dubs_due';",
                                "UPDATE edition_job SET rule_version_id=24 WHERE rule_version_id=40;", "ALTER TABLE release_market DROP COLUMN shown_in;", "DELETE FROM rule_version WHERE id=40;", "DELETE FROM migration_history WHERE version=29;",
                                "PRAGMA user_version=28;", "COMMIT;", "PRAGMA foreign_keys=ON;"})
        {
            if (c.execute(sql)) continue;
            *why = "remove dubs: " + std::string(c.last_error()) + " in " + sql;
            return false;
        }
        // The bills stay, under names that new dubs never use.
        std::vector<std::string> steps;
        if (!c.execute("BEGIN IMMEDIATE;") || !take_triggers(c, steps)) { *why = "remove dubs: triggers"; return false; }
        steps.insert(steps.begin(), "UPDATE journal_entry SET source_key='gone:'||source_key WHERE source_key LIKE 'dub:%';");
        steps.push_back("COMMIT;");
        for (const std::string& sql : steps)
        {
            if (c.execute(sql.c_str())) continue;
            *why = "remove dubs: " + std::string(c.last_error()) + " in " + sql;
            return false;
        }
        std::int64_t lost = -1;
        c.query_int64("SELECT count(*) FROM pragma_foreign_key_check;", lost);
        if (lost != 0) *why = "remove dubs: " + std::to_string(lost) + " rows still point at them";
        return lost == 0;
    }

    /** Takes the indexes of T7.12 out of a closed career, which is one of schema 27 then. */
    template <class Connection>
    bool remove_faster_lookups(Connection& c, std::string* why)
    {
        if (!remove_dubbing(c, why)) return false;
        for (const char* sql : {"BEGIN IMMEDIATE;", "DROP INDEX commitment_open_by_project;", "DROP INDEX scheduled_event_by_subject;", "DROP INDEX exhibition_agreement_showing;", "DROP INDEX news_item_front;",
                                "DELETE FROM migration_history WHERE version=28;", "PRAGMA user_version=27;", "COMMIT;"})
        {
            if (c.execute(sql)) continue;
            *why = "remove the lookups of T7.12: " + std::string(c.last_error()) + " in " + sql;
            return false;
        }
        return true;
    }

    /** Takes gender and specialities out of a closed career, which is one of schema 26 then. */
    template <class Connection>
    bool remove_people_traits(Connection& c, std::string* why)
    {
        if (!remove_faster_lookups(c, why)) return false;
        for (const char* sql : {"PRAGMA foreign_keys=OFF;", "BEGIN IMMEDIATE;", "DROP TABLE person_speciality;", "ALTER TABLE person DROP COLUMN gender;", "ALTER TABLE project_role DROP COLUMN part_gender;",
                                "ALTER TABLE story_character DROP COLUMN gender;", "DELETE FROM rule_version WHERE id=39;", "DELETE FROM migration_history WHERE version=27;", "PRAGMA user_version=26;", "COMMIT;", "PRAGMA foreign_keys=ON;"})
        {
            if (c.execute(sql)) continue;
            *why = "remove gender and specialities: " + std::string(c.last_error()) + " in " + sql;
            return false;
        }
        return true;
    }

    /** Takes wishlists, total collections and announced phases out of a closed career, which is one of schema 25 then. */
    template <class Connection>
    bool remove_wishes(Connection& c, std::string* why)
    {
        if (!remove_people_traits(c, why)) return false;
        for (const char* sql : {"PRAGMA foreign_keys=OFF;", "BEGIN IMMEDIATE;", "DROP TABLE talent_wish;", "DROP TABLE run_collection;", "DROP INDEX franchise_phase_announced;", "DROP INDEX franchise_phase_ended;",
                                "DROP INDEX franchise_film_by_phase;", "ALTER TABLE franchise_phase DROP COLUMN outcome;", "ALTER TABLE franchise_phase DROP COLUMN ended_at;", "ALTER TABLE franchise_phase DROP COLUMN announced_at;",
                                "ALTER TABLE franchise_film DROP COLUMN planned_for;", "CREATE TEMP TABLE kept_standing AS SELECT * FROM franchise_standing WHERE reason<>'phase_kept';", "DROP TABLE franchise_standing;",
                                "CREATE TABLE franchise_standing(\n"
                                "  id INTEGER PRIMARY KEY,\n"
                                "  franchise_id INTEGER NOT NULL REFERENCES franchise(id),\n"
                                "  film_id INTEGER NOT NULL REFERENCES franchise_film(id),\n"
                                "  reason TEXT NOT NULL CHECK(reason IN('film','dropped_plan')),\n"
                                "  at_minute INTEGER NOT NULL,\n"
                                "  before_standing INTEGER CHECK(before_standing BETWEEN 0 AND 10000),\n"
                                "  after_standing INTEGER NOT NULL CHECK(after_standing BETWEEN 0 AND 10000),\n"
                                "  UNIQUE(franchise_id,film_id,reason)\n"
                                ");",
                                "INSERT INTO franchise_standing SELECT * FROM temp.kept_standing ORDER BY id;", "DROP TABLE temp.kept_standing;",
                                "CREATE INDEX franchise_standing_by_time ON franchise_standing(franchise_id,at_minute);",
                                "CREATE TRIGGER franchise_standing_immutable BEFORE UPDATE ON franchise_standing\n"
                                "BEGIN SELECT RAISE(ABORT,'franchise standing records are immutable'); END;",
                                "CREATE TRIGGER franchise_standing_no_delete BEFORE DELETE ON franchise_standing\n"
                                "BEGIN SELECT RAISE(ABORT,'franchise standing records are immutable'); END;",
                                "DELETE FROM rule_version WHERE id=38;", "DELETE FROM migration_history WHERE version=26;", "PRAGMA user_version=25;", "COMMIT;", "PRAGMA foreign_keys=ON;"})
        {
            if (c.execute(sql)) continue;
            *why = "remove wishes, totals and phases: " + std::string(c.last_error()) + " in " + sql;
            return false;
        }
        return true;
    }

    /** Takes second genres, names of characters and plans of shoots out of a closed career, which is one of schema 24 then. */
    template <class Connection>
    bool remove_film_plan(Connection& c, std::string* why)
    {
        if (!remove_wishes(c, why)) return false;
        for (const char* sql : {"PRAGMA foreign_keys=OFF;", "BEGIN IMMEDIATE;", "DROP TABLE shoot_plan;", "ALTER TABLE project DROP COLUMN second_genre_code;", "ALTER TABLE movie DROP COLUMN second_genre_code;",
                                "ALTER TABLE project_pitch DROP COLUMN second_genre_code;", "ALTER TABLE franchise_film DROP COLUMN second_genre_code;", "ALTER TABLE project_role DROP COLUMN character_name;",
                                "ALTER TABLE movie_credit DROP COLUMN character_name;", "DELETE FROM rule_version WHERE id=37;", "DELETE FROM migration_history WHERE version=25;", "PRAGMA user_version=24;", "COMMIT;",
                                "PRAGMA foreign_keys=ON;"})
        {
            if (c.execute(sql)) continue;
            *why = "remove film plans: " + std::string(c.last_error()) + " in " + sql;
            return false;
        }
        return true;
    }

    /** Takes film shares out of a closed career, which is one of schema 23 then. Whoever has signed keeps the fee; whoever named other terms has lost interest. */
    template <class Connection>
    bool remove_film_shares(Connection& c, std::string* why)
    {
        if (!remove_film_plan(c, why)) return false;
        std::vector<std::string> triggers;
        std::vector<std::string> steps = {
            "PRAGMA foreign_keys=OFF;", "BEGIN IMMEDIATE;", "DROP TRIGGER offer_counter_ends;",
            "UPDATE talent_offer SET status='declined',response_reason='terms',responded_at=(SELECT current_minute FROM career) WHERE status='pending' AND id IN(SELECT offer_id FROM offer_counter WHERE answer IS NULL);",
            "DROP TABLE offer_counter;", "DROP TABLE film_share;",
            "ALTER TABLE talent_offer DROP COLUMN round;", "ALTER TABLE talent_offer DROP COLUMN share_from;", "ALTER TABLE talent_offer DROP COLUMN share_bp;",
            "DELETE FROM scheduled_event WHERE kind='talent.counter_lapses';", "DELETE FROM inbox_item WHERE kind IN('offer_counter','film_share');",
            "DELETE FROM rule_version WHERE id=36;", "DELETE FROM migration_history WHERE version=24;", "PRAGMA user_version=23;", "COMMIT;",
        };
        const auto run = [&](const std::vector<std::string>& all) {
            for (const std::string& sql : all)
            {
                if (c.execute(sql.c_str())) continue;
                *why = "remove film shares: " + std::string(c.last_error()) + " in " + sql;
                return false;
            }
            return true;
        };
        if (!run(steps) || !c.execute("BEGIN IMMEDIATE;") || !take_triggers(c, triggers)) return false;
        steps = {
            "UPDATE account_total SET balance_minor=balance_minor+COALESCE((SELECT sum(t.balance_minor) FROM account q JOIN account a ON a.company_id=q.company_id AND a.currency_code=q.currency_code "
            "AND a.code='5150' JOIN account_total t ON t.account_id=a.id WHERE q.id=account_total.account_id AND q.code='3000'),0);",
            "DELETE FROM account_total WHERE account_id IN(SELECT id FROM account WHERE code='5150');",
            "UPDATE journal_line SET account_id=(SELECT q.id FROM account q JOIN account a ON a.id=journal_line.account_id WHERE q.company_id=a.company_id AND q.currency_code=a.currency_code AND q.code='3000') "
            "WHERE account_id IN(SELECT id FROM account WHERE code='5150');",
            "DELETE FROM account WHERE code='5150';",
        };
        steps.insert(steps.end(), triggers.begin(), triggers.end());
        steps.insert(steps.end(), {"COMMIT;", "PRAGMA foreign_keys=ON;"});
        return run(steps);
    }

    /** Takes the choice of the cast size out of a closed career, which is one of schema 22 then. Dropped parts are open again. */
    template <class Connection>
    bool remove_cast_size(Connection& c, std::string* why)
    {
        if (!remove_film_shares(c, why)) return false;
        for (const char* sql : {"BEGIN IMMEDIATE;", "ALTER TABLE project_role DROP COLUMN dropped_at;", "DELETE FROM rule_version WHERE id=35;", "DELETE FROM migration_history WHERE version=23;", "PRAGMA user_version=22;", "COMMIT;"})
        {
            if (c.execute(sql)) continue;
            *why = "remove cast size: " + std::string(c.last_error()) + " in " + sql;
            return false;
        }
        return true;
    }

    /** Takes owned businesses out of a closed career, which is one of schema 21 then. What they cost and brought stays, against the owners' equity. */
    template <class Connection>
    bool remove_businesses(Connection& c, std::string* why)
    {
        if (!remove_cast_size(c, why)) return false;
        const std::string own = "('1500','4310','4750','4760','5980','5990')";
        // Companies that are no studios have costs, bills and owners' profit only because somebody owned them.
        const auto gone = [&](const std::string& a) {
            return "(" + a + "code IN" + own + " OR (" + a + "code IN('2200','3100','5970') AND " + a + "company_id NOT IN(SELECT company_id FROM studio_profile)))";
        };
        for (const std::string& sql : std::vector<std::string>{
                 "PRAGMA foreign_keys=OFF;", "BEGIN IMMEDIATE;", "DROP TABLE business_month;", "DROP TABLE ownership;", "DROP TABLE business_year;", "DROP TABLE music_label;", "DELETE FROM rule_version WHERE id=34;",
                 "DELETE FROM migration_history WHERE version=22;", "PRAGMA user_version=21;", "COMMIT;"})
        {
            if (c.execute(sql.c_str())) continue;
            *why = "remove businesses: " + std::string(c.last_error()) + " in " + sql;
            return false;
        }
        std::vector<std::string> triggers;
        if (!c.execute("BEGIN IMMEDIATE;") || !take_triggers(c, triggers)) { *why = "remove businesses: triggers"; return false; }
        std::vector<std::string> steps = {
            // A company that never had an account for its owners' money needs one now.
            "INSERT OR IGNORE INTO account(company_id,currency_code,code,name,kind) SELECT DISTINCT company_id,currency_code,'3000','Owner equity','equity' FROM account WHERE " + gone("") + ";",
            "INSERT OR IGNORE INTO account_total(account_id,balance_minor) SELECT q.id,0 FROM account q JOIN account a ON a.company_id=q.company_id AND a.currency_code=q.currency_code AND " + gone("a.") + " WHERE q.code='3000';",
            "UPDATE account_total SET balance_minor=balance_minor+COALESCE((SELECT sum(t.balance_minor) FROM account q JOIN account a ON a.company_id=q.company_id AND a.currency_code=q.currency_code "
            "AND " + gone("a.") + " JOIN account_total t ON t.account_id=a.id WHERE q.id=account_total.account_id AND q.code='3000'),0);",
            "DELETE FROM account_total WHERE account_id IN(SELECT id FROM account WHERE " + gone("") + ");",
            "UPDATE journal_line SET account_id=(SELECT q.id FROM account q JOIN account a ON a.id=journal_line.account_id WHERE q.company_id=a.company_id AND q.currency_code=a.currency_code AND q.code='3000') "
            "WHERE account_id IN(SELECT id FROM account WHERE " + gone("") + ");",
            "DELETE FROM account WHERE " + gone("") + ";",
            "UPDATE journal_entry SET source_key='gone:'||source_key WHERE business_group LIKE 'business:%';",
            "DELETE FROM inbox_item WHERE kind LIKE 'business.%';",
        };
        steps.insert(steps.end(), triggers.begin(), triggers.end());
        steps.insert(steps.end(), {"COMMIT;", "PRAGMA foreign_keys=ON;"});
        for (const std::string& sql : steps)
        {
            if (c.execute(sql.c_str())) continue;
            *why = "remove businesses: " + std::string(c.last_error()) + " in " + sql;
            return false;
        }
        std::int64_t lost = -1;
        c.query_int64("SELECT count(*) FROM pragma_foreign_key_check;", lost);
        if (lost != 0) *why = "remove businesses: " + std::to_string(lost) + " rows still point at them";
        return lost == 0;
    }

    /** Takes running costs, loans and owners' profit out of a closed career. The entries stay, against the owners' equity. */
    template <class Connection>
    bool remove_economy(Connection& c, std::string* why)
    {
        if (!remove_businesses(c, why)) return false; // whatever has no loans has no companies of its own either
        std::vector<std::string> steps = {
            "PRAGMA foreign_keys=OFF;", "BEGIN IMMEDIATE;",
            "DELETE FROM loan;", "DELETE FROM studio_finance;", "DELETE FROM owner_payment;",
            "UPDATE account_total SET balance_minor=balance_minor+COALESCE((SELECT sum(t.balance_minor) FROM account q JOIN account a ON a.company_id=q.company_id AND a.currency_code=q.currency_code "
            "AND a.code IN('2100','2200','3100','5960','5970') JOIN account_total t ON t.account_id=a.id WHERE q.id=account_total.account_id AND q.code='3000'),0);",
            "DELETE FROM account_total WHERE account_id IN(SELECT id FROM account WHERE code IN('2100','2200','3100','5960','5970'));",
            "UPDATE journal_line SET account_id=(SELECT q.id FROM account q JOIN account a ON a.id=journal_line.account_id WHERE q.company_id=a.company_id AND q.currency_code=a.currency_code AND q.code='3000') "
            "WHERE account_id IN(SELECT id FROM account WHERE code IN('2100','2200','3100','5960','5970'));",
            "DELETE FROM account WHERE code IN('2100','2200','3100','5960','5970');",
            "UPDATE journal_entry SET source_key='gone:'||source_key WHERE business_group LIKE 'money:%';",
            "DELETE FROM inbox_item WHERE kind LIKE 'money.%';",
            "DELETE FROM rule_version WHERE id=33;",
        };
        std::vector<std::string> triggers;
        if (!take_triggers(c, triggers)) { *why = "remove economy: triggers"; return false; }
        steps.insert(steps.end(), triggers.begin(), triggers.end());
        steps.insert(steps.end(), {"COMMIT;", "PRAGMA foreign_keys=ON;"});
        for (const std::string& sql : steps)
        {
            if (c.execute(sql.c_str())) continue;
            *why = "remove economy: " + std::string(c.last_error()) + " in " + sql;
            return false;
        }
        std::int64_t lost = -1;
        c.query_int64("SELECT count(*) FROM pragma_foreign_key_check;", lost);
        if (lost != 0) *why = "remove economy: " + std::to_string(lost) + " rows still point at it";
        return lost == 0;
    }

    /** Takes posters, teasers, songs and planned trailers out of a closed career. */
    template <class Connection>
    bool remove_publicity(Connection& c, std::string* why)
    {
        if (!remove_economy(c, why)) return false; // whatever has no publicity has no loans either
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
