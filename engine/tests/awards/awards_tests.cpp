// T6.4 awards and festivals acceptance suite (AW-001 .. AW-010): national,
// international and festival bodies and their editions, entries and campaigns
// through the studio command path, eligibility (festivals: the premiere rule),
// jury nominations and lineups, ceremonies that store one winner per category
// with its prize money, immutable results (a replayed ceremony cannot reroll a
// winner or pay twice), budget-blind juries, too-few-films years, determinism,
// upgrades of T5 saves, ledger reconciliation and public read models that never
// expose jury scores.
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally an id filter as argv[2].

#include "../../src/application/career/awards.h"
#include "../../src/application/career/exchange_rates.h"
#include "../../src/application/career/career_service.h"
#include "../../src/application/career/career_world_builder.h"
#include "../../src/application/career/release_operations.h"
#include "../../src/application/career/studio_operations.h"
#include "../../src/core/calendar/civil_calendar.h"
#include "../../src/core/platform/utf8_path.h"
#include "../../src/persistence/career/career_ledger.h"
#include "../../src/persistence/career/career_queries.h"
#include "../../src/persistence/career/career_repository.h"
#include "../../src/persistence/career/career_schema.h"
#include "../../src/persistence/sqlite/sqlite_configuration.h"
#include "../../src/persistence/sqlite/sqlite_connection.h"
#include "../support/exchange_checks.h"
#include "../support/older_saves.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace greenlight;
namespace fs = std::filesystem;
namespace cal = core::calendar;
namespace dc = domain::career;
namespace ac = application::career;
namespace pc = persistence::career;
namespace plat = core::platform;
using persistence::sqlite::SqliteConnection;

namespace
{
    fs::path g_test_dir;
    std::string g_only;
    int g_command_counter = 0;

    constexpr std::int64_t kDay = cal::kCalMinutesPerDay;

#define CHECK(cond, msg)                                                                                     \
    do                                                                                                       \
    {                                                                                                        \
        if (!(cond))                                                                                         \
        {                                                                                                    \
            why = std::string(msg) + " [" #cond "]";                                                         \
            return false;                                                                                    \
        }                                                                                                    \
    } while (false)

#define REQUIRE(expr)                                                                                        \
    do                                                                                                       \
    {                                                                                                        \
        if (!(expr)) return false;                                                                           \
    } while (false)

    double elapsed_ms(std::chrono::steady_clock::time_point since)
    {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - since).count();
    }

    dc::CareerSetup setup(dc::WorldSize size = dc::WorldSize::Mvp, std::uint32_t seed = 2026U)
    {
        dc::CareerSetup s;
        s.studio_name = "Lantern Hall Pictures";
        s.founder_name = "Avel Moreno";
        s.home_market_code = "IND";
        s.capital_tier = dc::CapitalTier::Established;
        s.start_year = 2026;
        s.seed = seed;
        s.world_size = size;
        return s;
    }

    fs::path fresh_dir(const std::string& name)
    {
        const fs::path p = g_test_dir / name;
        std::error_code ec;
        fs::remove_all(p, ec);
        fs::create_directories(p, ec);
        return p;
    }

    std::int64_t scalar(SqliteConnection& conn, const std::string& sql)
    {
        std::int64_t v = -1;
        if (!conn.query_int64(sql.c_str(), v)) return -999999;
        return v;
    }

    std::string text_scalar(SqliteConnection& conn, const std::string& sql)
    {
        std::string v;
        conn.query_text(sql.c_str(), v);
        return v;
    }

    std::string n(std::int64_t v) { return std::to_string(v); }

    pc::CareerState state_of(ac::CareerService& svc)
    {
        pc::CareerState s;
        svc.read_state(s, nullptr);
        return s;
    }

    std::uint64_t fingerprint_of(ac::CareerService& svc)
    {
        std::uint64_t f = 0ULL;
        svc.fingerprint(f, nullptr);
        return f;
    }

    bool create(ac::CareerService& svc, const dc::CareerSetup& s, std::string& why)
    {
        std::string uuid, e;
        if (!svc.create_career(s, uuid, &e))
        {
            why = "create_career failed: " + e;
            return false;
        }
        return true;
    }

    bool advance_to(ac::CareerService& svc, std::int64_t target, std::string& why)
    {
        ac::CareerCommand c;
        c.command_id = "adv-" + n(++g_command_counter);
        c.kind = ac::CommandKind::AdvanceTo;
        c.target_minute = target;
        const ac::CommandResult r = svc.execute(c);
        if (!r.ok || r.status != "completed")
        {
            why = "advance failed: " + r.status + " " + r.error;
            return false;
        }
        return true;
    }

    ac::CommandResult studio(ac::CareerService& svc, ac::StudioAction action, const ac::StudioArgs& args)
    {
        ac::CareerCommand c;
        c.command_id = "st-" + n(++g_command_counter);
        c.kind = ac::CommandKind::Studio;
        c.studio_action = action;
        c.studio = args;
        return svc.execute(c);
    }

    ac::CommandResult enter(ac::CareerService& svc, std::int64_t ev, std::int64_t movie, std::int64_t campaign = 0)
    {
        ac::StudioArgs a;
        a.award_event_id = ev;
        a.movie_id = movie;
        a.amount_minor = campaign;
        return studio(svc, ac::StudioAction::EnterAward, a);
    }

    const pc::QueryValue* field(const pc::QueryRow& row, const std::string& key)
    {
        for (const auto& kv : row)
        {
            if (kv.first == key) return &kv.second;
        }
        return nullptr;
    }

    std::int64_t int_of(const pc::QueryRow& row, const std::string& key)
    {
        const pc::QueryValue* v = field(row, key);
        return v != nullptr ? v->i : -1;
    }

    /** A read model must never carry a jury score or any hidden quality figure. */
    std::string leaked_key(const pc::QueryPage& page)
    {
        for (const pc::QueryRow& row : page.rows)
        {
            for (const auto& kv : row)
            {
                const std::string& k = kv.first;
                if (k.find("jury") != std::string::npos || k.find("final_score") != std::string::npos || k.find("quality") != std::string::npos ||
                    k.find("hidden") != std::string::npos || k == "overall_score" || k == "craft")
                {
                    return k;
                }
            }
        }
        return std::string();
    }

    const std::string kPlayer = "(SELECT player_company_id FROM career)";

    /**
     * A new career's own films mostly reach cinemas in its second year, so the 2027 edition is
     * the first full season. Every 2027 ceremony has taken place by 20 March 2028.
     */
    constexpr std::int32_t kSeason = 2027;
    std::int64_t after_season() { return cal::minute_from_date(cal::CivilDate{kSeason + 1, 3U, 20U}); }

    std::int64_t national_event(SqliteConnection& c, const std::string& market_code, std::int32_t edition)
    {
        return scalar(c, "SELECT e.id FROM award_event e JOIN award_body b ON b.id=e.body_id JOIN market m ON m.id=b.market_id "
                         "WHERE b.scope='national' AND m.code='" + market_code + "' AND e.edition=" + n(edition) + ";");
    }

    std::int64_t event_col(SqliteConnection& c, std::int64_t ev, const std::string& col)
    {
        return scalar(c, "SELECT " + col + " FROM award_event WHERE id=" + n(ev) + ";");
    }

    /** Runs of films that qualify for a market's national edition of the first full season (released there in that year and seen). */
    std::string eligible_runs_sql(const std::string& market)
    {
        return "SELECT r.id FROM release_run r JOIN release_market rm ON rm.run_id=r.id JOIN market m ON m.id=rm.market_id WHERE r.kind='original' AND m.code='" + market +
               "' AND r.release_at>=" + n(ac::award_schedule(kSeason, 0).eligible_from) + " AND r.release_at<" + n(ac::award_schedule(kSeason, 0).eligible_until) +
               " AND rm.status IN('playing','ended') AND rm.admissions_total>0";
    }

    /** Fixture: the runs become the player's. Release runs keep their producer for good, so their triggers step aside once. */
    bool hand_to_player(SqliteConnection& c, const std::string& runs, std::string& why)
    {
        const std::string where = " FROM sqlite_master WHERE type='trigger' AND name=";
        const std::string final_sql = text_scalar(c, "SELECT sql" + where + "'release_run_final';");
        const std::string keeps_sql = text_scalar(c, "SELECT sql" + where + "'release_run_keeps_kind';");
        CHECK(!final_sql.empty() && !keeps_sql.empty(), "fixture: triggers found");
        CHECK(c.execute("DROP TRIGGER release_run_final;") && c.execute("DROP TRIGGER release_run_keeps_kind;"), "fixture: triggers set aside");
        CHECK(c.execute(("UPDATE release_run SET producer_id=" + kPlayer + " WHERE id IN(" + runs + ");").c_str()), "fixture: films handed to the player");
        CHECK(c.execute((final_sql + ";").c_str()) && c.execute((keeps_sql + ";").c_str()), "fixture: triggers back in place");
        return true;
    }

    /** The market with the most qualifying films of the first full season, by code. */
    std::string busiest_market(SqliteConnection& c)
    {
        return text_scalar(c, "SELECT m.code FROM market m ORDER BY (SELECT count(DISTINCT r.movie_id) FROM release_run r JOIN release_market rm ON rm.run_id=r.id "
                              "WHERE r.kind='original' AND rm.market_id=m.id AND r.release_at>=" + n(ac::award_schedule(kSeason, 0).eligible_from) + " AND r.release_at<" +
                              n(ac::award_schedule(kSeason, 0).eligible_until) + " AND rm.status IN('playing','ended') AND rm.admissions_total>0) DESC,m.id LIMIT 1;");
    }

    std::vector<std::int64_t> ids(SqliteConnection& c, const std::string& select_one_column)
    {
        std::vector<std::int64_t> out;
        const std::int64_t count = scalar(c, "SELECT count(*) FROM (" + select_one_column + ");");
        for (std::int64_t i = 0; i < count; ++i) out.push_back(scalar(c, select_one_column + " LIMIT 1 OFFSET " + n(i) + ";"));
        return out;
    }

    // The MVP career taken through the first full award season, shared by several cases.
    std::unique_ptr<ac::CareerService> g_season;
    double g_season_ms = 0;

    ac::CareerService* season(std::string& why)
    {
        if (g_season) return g_season.get();
        auto svc = std::make_unique<ac::CareerService>(fresh_dir("season"));
        if (!create(*svc, setup(), why)) return nullptr;
        const auto t0 = std::chrono::steady_clock::now();
        if (!advance_to(*svc, after_season(), why)) return nullptr;
        g_season_ms = elapsed_ms(t0);
        g_season = std::move(svc);
        return g_season.get();
    }

    /** Canonical text of an edition's nominations and winners (for equality checks). */
    std::string edition_text(SqliteConnection& c, std::int64_t award_event_id, bool with_company)
    {
        return text_scalar(c,
            "SELECT group_concat(line, ';') FROM (SELECT c.code||':'||n.movie_id||':'||COALESCE(n.person_id,0)||':'||n.jury_score||"
            "CASE WHEN ar.nomination_id IS NULL THEN '' ELSE ':WIN:'||ar.prize_minor END" + std::string(with_company ? "||':'||n.company_id" : "") +
            " AS line FROM award_nomination n JOIN award_category c ON c.id=n.category_id LEFT JOIN award_result ar ON ar.nomination_id=n.id "
            "WHERE c.award_event_id=" + n(award_event_id) + " ORDER BY c.display_order,n.id);");
    }

    // ------------------------------------------------------------------ cases

    bool aw001_bootstrap_and_upgrade(std::string& why)
    {
        const fs::path root = fresh_dir("aw001");
        std::string uuid;
        std::int64_t events_before = 0, pending_before = 0;
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(), why));
            uuid = svc.open_uuid();
            SqliteConnection& c = svc.writer();
            const std::int64_t markets = scalar(c, "SELECT count(*) FROM market;");
            CHECK(pc::latest_career_schema_version() == 22, "migration 022 is the latest");
            CHECK(text_scalar(c, "SELECT version||'/'||status FROM rule_version WHERE id=19;") == "t6-awards-1/provisional",
                  "awards rule version registered as provisional");
            CHECK(scalar(c, "SELECT count(*) FROM award_body WHERE scope='national';") == markets, "one national body per market");
            CHECK(scalar(c, "SELECT count(*) FROM award_body WHERE scope='international' AND market_id IS NULL;") == 1, "one international body");
            CHECK(scalar(c, "SELECT count(*) FROM award_body WHERE scope='festival';") == std::min<std::int64_t>(3, markets), "three festivals");
            CHECK(text_scalar(c, "SELECT group_concat(market_id,',') FROM (SELECT market_id FROM award_body WHERE scope='festival' ORDER BY slot);") ==
                      text_scalar(c, "SELECT group_concat(id,',') FROM (SELECT m.id FROM market m ORDER BY (SELECT s.population*s.admissions_per_capita_milli "
                                     "FROM market_snapshot s WHERE s.market_id=m.id ORDER BY s.at_minute DESC LIMIT 1) DESC,m.id LIMIT 3);"),
                  "festivals are hosted by the largest markets");
            CHECK(scalar(c, "SELECT count(*) FROM award_body b WHERE (SELECT count(*) FROM award_event e WHERE e.body_id=b.id AND e.status='open')<>1;") == 0,
                  "every body has exactly one open edition");
            const std::int64_t now = state_of(svc).current_minute;
            for (const char* kind : {"awards.entries", "awards.nominations"})
            {
                CHECK(scalar(c, std::string("SELECT count(*) FROM award_event e WHERE (SELECT count(*) FROM scheduled_event s WHERE s.subject_id=e.id "
                                            "AND s.kind='") + kind + "' AND s.state='pending')<>1;") == 0,
                      std::string("one pending ") + kind + " event per open edition");
            }
            CHECK(scalar(c, "SELECT count(*) FROM award_event e WHERE e.reminder_at>" + n(now) + " AND (SELECT count(*) FROM scheduled_event s WHERE "
                            "s.subject_id=e.id AND s.kind='awards.reminder' AND s.state='pending' AND s.due_minute=e.reminder_at)<>1;") == 0,
                  "an entry reminder for every edition still ahead");
            auto day = [](std::int64_t m) { return cal::format_date(cal::date_from_minute(m)); };
            const ac::AwardSchedule s0 = ac::award_schedule(2026, 0);
            CHECK(day(s0.reminder_at) == "2027-01-02" && day(s0.entries_close_at) == "2027-01-12" && day(s0.nominations_at) == "2027-01-20" &&
                      day(s0.ceremony_at) == "2027-02-21",
                  "national dates: reminder 2 Jan, entries 12 Jan, nominations 20 Jan, ceremony 21 Feb");
            const ac::AwardSchedule s2 = ac::award_schedule(2026, 2);
            CHECK(s2.nominations_at == s0.nominations_at + 4 * kDay && s2.ceremony_at == s0.ceremony_at + 6 * kDay, "national bodies are staggered");
            const ac::AwardSchedule si = ac::international_schedule(2026);
            CHECK(day(si.nominations_at) == "2027-02-06" && day(si.ceremony_at) == "2027-03-18" && si.ceremony_at > ac::award_schedule(2026, 5).ceremony_at,
                  "international ceremony after every national one");
            const ac::AwardSchedule f0 = ac::festival_schedule(2026, 0);
            CHECK(day(f0.opens_at) == "2026-05-14" && day(f0.entries_close_at) == "2026-04-09" && day(f0.nominations_at) == "2026-04-23" &&
                      day(f0.ceremony_at) == "2026-05-23" && f0.reminder_at < f0.entries_close_at,
                  "festival dates: entries 35 days before, lineup 21 days before, prizes after 9 days");
            CHECK(ac::campaign_bonus(0, 1000) == 0 && ac::campaign_bonus(1000, 1000) == ac::kCampaignMaxBonus / 2 &&
                      ac::campaign_bonus(1000000000, 1000) < ac::kCampaignMaxBonus,
                  "a campaign buys a bounded, saturating bonus");
            events_before = scalar(c, "SELECT count(*) FROM award_event;");
            pending_before = scalar(c, "SELECT count(*) FROM scheduled_event WHERE kind LIKE 'awards.%' AND state='pending';");
        }
        {
            ac::CareerService again(root);
            std::string e;
            CHECK(again.open_career(uuid, &e), "reopen: " + e);
            SqliteConnection& c = again.writer();
            CHECK(scalar(c, "SELECT count(*) FROM award_event;") == events_before, "reopen adds no editions");
            CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE kind LIKE 'awards.%' AND state='pending';") == pending_before,
                  "reopen schedules nothing twice");
        }

        // A T5 save (migrations 001-006) keeps its reputation history and buzz, and gains the awards.
        const fs::path root5 = fresh_dir("aw001_t5");
        const std::string uuid5 = ac::CareerService::generate_uuid();
        fs::create_directories(root5 / uuid5);
        {
            const ac::WorldBuildResult built = ac::build_career_world(setup(dc::WorldSize::Tiny));
            CHECK(built.ok, "build: " + built.error);
            SqliteConnection c;
            std::string e;
            CHECK(c.open(plat::utf8_from_path(root5 / uuid5 / "career.sqlite3")), "open db");
            persistence::sqlite::apply_sqlite_configuration(c, persistence::sqlite::SqliteDatabaseConfig::delete_full(), nullptr, &e);
            std::vector<pc::Migration> t5(pc::career_migrations().begin(), pc::career_migrations().begin() + 6);
            CHECK(pc::migrate_career_database(c, t5, std::string(), nullptr, &e), "migrate to 6: " + e);
            CHECK(older_saves::write_world_without_rates(c, built.world, uuid5, "2026-12-17T00:00:00Z", &e), "write world: " + e);
            CHECK(ac::ensure_studio_operations(c, &e), "T3 bootstrap: " + e);
            CHECK(older_saves::with_old_economy(c, [&] { return ac::ensure_release_operations(c, &e); }), "T4 bootstrap: " + e);
            CHECK(scalar(c, "SELECT count(*) FROM sqlite_master WHERE name='award_body';") == 0, "T5 save has no award tables");
            const std::string lang = "(SELECT m.language_code FROM market m JOIN company co ON co.home_market_id=m.id WHERE co.id=" + kPlayer + ")";
            const std::string genre = "(SELECT code FROM genre ORDER BY code LIMIT 1)";
            CHECK(c.execute(("INSERT INTO project(id,lead_company_id,working_title,genre_code,language_code,created_at,stage,budget_minor,currency_code,origin) "
                             "VALUES(9001," + kPlayer + ",'Fixture'," + genre + "," + lang + ",0,'released',1,(SELECT operating_currency FROM company WHERE id=" +
                             kPlayer + "),'career');").c_str()) &&
                      c.execute(("INSERT INTO movie(id,project_id,title,genre_code,language_code,runtime_minutes,created_at) VALUES(9001,9001,'Fixture'," + genre +
                                 "," + lang + ",100,0);").c_str()) &&
                      c.execute(("INSERT INTO movie_version(id,movie_id,language_code,runtime_minutes,format,state,approved_at) VALUES(9001,9001," + lang +
                                 ",100,'2d','approved',0);").c_str()) &&
                      c.execute(("INSERT INTO release_run(id,project_id,movie_id,version_id,producer_id,kind,release_at,booking_opens_at,planned_at,status) "
                                 "VALUES(77,9001,9001,9001," + kPlayer + ",'original',3000,2000,1000,'completed');").c_str()) &&
                      c.execute(("INSERT INTO reputation_history(company_id,at_minute,before_rating,after_rating,reason,run_id,rule_version_id) "
                                 "VALUES(" + kPlayer + ",100,5000,5240,'release_verdict',77,18);").c_str()) &&
                      c.execute(("INSERT INTO audience_snapshot(project_id,market_id,at_minute,awareness,anticipation,campaign_id,source) "
                                 "VALUES(9001,(SELECT home_market_id FROM company WHERE id=" + kPlayer + "),50,1234,2345,NULL,'announcement');").c_str()),
                  "T5 fixtures: " + c.last_error());
        }
        ac::CareerService svc5(root5);
        std::string e;
        CHECK(svc5.open_career(uuid5, &e), "open T5 save: " + e);
        SqliteConnection& c5 = svc5.writer();
        CHECK(scalar(c5, "PRAGMA user_version;") == 22, "upgraded to schema 22");
        CHECK(text_scalar(c5, "SELECT reason||'/'||run_id||'/'||after_rating FROM reputation_history;") == "release_verdict/77/5240",
              "reputation history kept through the table rebuild");
        CHECK(text_scalar(c5, "SELECT awareness||'/'||anticipation||'/'||source FROM audience_snapshot WHERE project_id=9001;") == "1234/2345/announcement",
              "audience buzz kept through the table rebuild");
        const std::int64_t markets5 = scalar(c5, "SELECT count(*) FROM market;");
        CHECK(scalar(c5, "SELECT count(*) FROM award_body WHERE scope='national';") == markets5 &&
                  scalar(c5, "SELECT count(*) FROM award_body WHERE scope='international';") == (markets5 >= 2 ? 1 : 0),
              "bodies added on upgrade (international only with two or more markets)");
        CHECK(scalar(c5, "SELECT count(*) FROM scheduled_event WHERE kind='awards.nominations' AND state='pending';") ==
                  scalar(c5, "SELECT count(*) FROM award_body;"),
              "nominations scheduled on upgrade");
        CHECK(!c5.execute("INSERT INTO reputation_history(company_id,at_minute,before_rating,after_rating,reason,rule_version_id) "
                          "VALUES(1,1,1,1,'award_win',19);"),
              "an award change must name its nomination");
        CHECK(!c5.execute("INSERT INTO reputation_history(company_id,at_minute,before_rating,after_rating,reason,rule_version_id) "
                          "VALUES(1,1,1,1,'festival_selection',19);"),
              "a festival change must name its selection");
        CHECK(!c5.execute("INSERT INTO award_body(market_id,name,short_name,scope,slot,founded_at,rule_version_id) VALUES(NULL,'X','X','international',0,0,19);") ||
                  markets5 < 2,
              "only one international body");
        return true;
    }

    bool aw002_full_season(std::string& why)
    {
        ac::CareerService* svc = season(why);
        REQUIRE(svc != nullptr);
        SqliteConnection& c = svc->writer();
        std::printf("       two award seasons (create to 20 Mar %d) advanced in %.0f ms\n", kSeason + 1, g_season_ms);
        const std::int64_t now = state_of(*svc).current_minute;
        CHECK(scalar(c, "SELECT count(*) FROM award_event e JOIN award_body b ON b.id=e.body_id WHERE b.scope<>'festival' AND e.edition<=" + n(kSeason) +
                        " AND e.status NOT IN('complete','skipped');") == 0,
              "every national and international edition of both years was decided");
        CHECK(scalar(c, "SELECT count(*) FROM award_event WHERE ceremony_at<" + n(now) + " AND status NOT IN('complete','skipped');") == 0,
              "every edition whose date has passed was decided");
        const std::int64_t held_awards = scalar(c, "SELECT count(*) FROM award_event e JOIN award_body b ON b.id=e.body_id WHERE b.scope<>'festival' "
                                                   "AND e.edition=" + n(kSeason) + " AND e.status='complete';");
        const std::int64_t award_bodies = scalar(c, "SELECT count(*) FROM award_body WHERE scope<>'festival';");
        CHECK(held_awards * 2 > award_bodies, "most bodies held their awards in the full season (got " + n(held_awards) + ")");
        CHECK(scalar(c, "SELECT count(*) FROM award_event e JOIN award_body b ON b.id=e.body_id WHERE b.scope='festival' AND e.status='complete';") >= 1,
              "at least one festival held its competition");
        CHECK(scalar(c, "SELECT count(*) FROM award_body b WHERE (SELECT count(*) FROM award_event e WHERE e.body_id=b.id AND e.status='open')<>1;") == 0,
              "every body has its next edition open");
        CHECK(scalar(c, "SELECT count(*) FROM award_event e JOIN award_body b ON b.id=e.body_id WHERE e.status IN('nominated','complete') AND "
                        "(SELECT count(*) FROM award_category c WHERE c.award_event_id=e.id AND c.code NOT IN('best_cinematography','best_music','best_editing','best_effects'))<>CASE b.scope WHEN 'festival' THEN 2 ELSE 5 END;") == 0,
              "five categories per held award, two prizes per held festival");
        CHECK(scalar(c, "SELECT count(*) FROM award_category c JOIN award_event e ON e.id=c.award_event_id WHERE e.status='skipped';") == 0,
              "skipped editions have no categories");
        CHECK(scalar(c, "SELECT count(*) FROM award_category c WHERE (SELECT count(*) FROM award_nomination n WHERE n.category_id=c.id) NOT BETWEEN 1 AND "
                        "CASE WHEN c.code IN('grand_prize','jury_prize') THEN 8 ELSE 5 END;") == 0,
              "one to five nominees per category, up to eight films in a festival lineup");
        CHECK(scalar(c, "SELECT count(*) FROM award_category g JOIN award_category j ON j.award_event_id=g.award_event_id AND j.code='jury_prize' "
                        "WHERE g.code='grand_prize' AND (SELECT group_concat(movie_id) FROM (SELECT movie_id FROM award_nomination WHERE category_id=g.id ORDER BY movie_id)) IS NOT "
                        "(SELECT group_concat(movie_id) FROM (SELECT movie_id FROM award_nomination WHERE category_id=j.id ORDER BY movie_id));") == 0,
              "both festival prizes are contested by the same lineup");
        CHECK(scalar(c, "SELECT count(*) FROM award_category c JOIN award_event e ON e.id=c.award_event_id WHERE e.status='complete' AND c.code<>'jury_prize' "
                        "AND (SELECT count(*) FROM award_result r WHERE r.category_id=c.id)<>1;") == 0,
              "exactly one winner per category (and one Grand Prize)");
        CHECK(scalar(c, "SELECT count(*) FROM award_result g JOIN award_category gc ON gc.id=g.category_id AND gc.code='grand_prize' "
                        "JOIN award_category jc ON jc.award_event_id=gc.award_event_id AND jc.code='jury_prize' JOIN award_result j ON j.category_id=jc.id "
                        "JOIN award_nomination gn ON gn.id=g.nomination_id JOIN award_nomination jn ON jn.id=j.nomination_id WHERE gn.movie_id=jn.movie_id;") == 0,
              "the Jury Prize goes to a different film than the Grand Prize");
        CHECK(scalar(c, "SELECT count(*) FROM award_result r JOIN award_nomination n ON n.id=r.nomination_id WHERE n.category_id<>r.category_id;") == 0,
              "every winner is a nominee of its category");
        CHECK(scalar(c, "SELECT count(*) FROM award_nomination n JOIN award_category c ON c.id=n.category_id WHERE NOT EXISTS(SELECT 1 FROM award_entry x "
                        "WHERE x.award_event_id=c.award_event_id AND x.movie_id=n.movie_id AND x.company_id=n.company_id);") == 0,
              "only entered films are judged, under the studio that entered them");
        CHECK(scalar(c,
                  "SELECT count(*) FROM award_nomination n JOIN award_category c ON c.id=n.category_id JOIN award_event e ON e.id=c.award_event_id "
                  "JOIN award_body b ON b.id=e.body_id WHERE b.scope='national' AND NOT EXISTS(SELECT 1 FROM release_market rm JOIN release_run r ON r.id=rm.run_id "
                  "WHERE r.movie_id=n.movie_id AND rm.market_id=b.market_id AND r.kind='original' AND r.release_at>=e.eligible_from AND r.release_at<e.eligible_until "
                  "AND rm.status IN('playing','ended') AND rm.admissions_total>0);") == 0,
              "national nominees were released in the market during the year and sold tickets there");
        CHECK(scalar(c,
                  "SELECT count(*) FROM award_nomination n JOIN award_category c ON c.id=n.category_id JOIN award_event e ON e.id=c.award_event_id "
                  "JOIN award_body b ON b.id=e.body_id WHERE b.scope='international' AND (SELECT count(DISTINCT rm.market_id) FROM release_market rm "
                  "JOIN release_run r ON r.id=rm.run_id WHERE r.movie_id=n.movie_id AND r.kind='original' AND r.release_at>=e.eligible_from AND r.release_at<e.eligible_until "
                  "AND rm.status IN('playing','ended') AND rm.admissions_total>0)<2;") == 0,
              "international nominees played in at least two markets during the year");
        CHECK(scalar(c,
                  "SELECT count(*) FROM award_result ar JOIN award_nomination n ON n.id=ar.nomination_id JOIN award_category c ON c.id=n.category_id "
                  "JOIN award_event e ON e.id=c.award_event_id JOIN award_body b ON b.id=e.body_id WHERE b.scope='festival' AND EXISTS(SELECT 1 FROM "
                  "release_run r WHERE r.movie_id=n.movie_id AND r.status<>'cancelled' AND r.release_at<e.opens_at);") == 0,
              "festival winners premiered at the festival (no earlier opening anywhere)");
        CHECK(scalar(c,
                  "SELECT count(*) FROM award_nomination n JOIN award_category c ON c.id=n.category_id WHERE c.subject_kind='person' AND NOT EXISTS("
                  "SELECT 1 FROM movie_credit mc WHERE mc.movie_id=n.movie_id AND mc.person_id=n.person_id AND mc.role_kind="
                  "CASE c.code WHEN 'best_director' THEN 'director' WHEN 'best_lead' THEN 'lead_actor' WHEN 'best_supporting' THEN 'supporting_actor' "
                  "WHEN 'best_cinematography' THEN 'cinematographer' WHEN 'best_music' THEN 'composer' WHEN 'best_editing' THEN 'editor' ELSE 'writer' END);") == 0,
              "person nominees hold the judged credit on that film");
        CHECK(scalar(c, "SELECT count(*) FROM award_nomination n JOIN award_category c ON c.id=n.category_id WHERE (c.subject_kind='movie')<>(n.person_id IS NULL);") == 0,
              "film categories nominate films, craft categories people");
        CHECK(scalar(c, "SELECT count(*) FROM award_nomination n JOIN movie mv ON mv.id=n.movie_id JOIN project p ON p.id=mv.project_id "
                        "WHERE n.company_id<>p.lead_company_id;") == 0,
              "a nomination belongs to the film's producer");
        CHECK(scalar(c, "SELECT count(*) FROM award_event WHERE status IN('nominated','complete') AND eligible_films<3;") == 0,
              "held editions had at least three entered films");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT ae.movie_id FROM award_entry ae JOIN award_event e ON e.id=ae.award_event_id JOIN award_body b ON b.id=e.body_id "
                        "WHERE b.scope='festival' GROUP BY ae.movie_id HAVING count(*)>1);") == 0,
              "a film premieres at one festival at most");
        // Effects: one reputation entry per nomination, selection and win, each tied to its nomination.
        const std::string award_scope = "JOIN award_category c ON c.id=n.category_id JOIN award_event e ON e.id=c.award_event_id JOIN award_body b ON b.id=e.body_id";
        // A company that made the visual effects shares in its film's nomination and win (T6.10); its own entries are looked at apart.
        const std::string studios = " AND company_id NOT IN(SELECT company_id FROM effects_house)";
        CHECK(scalar(c, "SELECT count(*) FROM reputation_history WHERE reason='award_nomination'" + studios + ";") ==
                  scalar(c, "SELECT count(*) FROM award_nomination n " + award_scope + " WHERE b.scope<>'festival';"),
              "one reputation entry per award nomination");
        CHECK(scalar(c, "SELECT count(*) FROM reputation_history h WHERE h.reason LIKE 'award%' AND h.company_id IN(SELECT company_id FROM effects_house) AND NOT EXISTS(SELECT 1 FROM award_nomination an "
                        "JOIN award_category k ON k.id=an.category_id AND k.code='best_effects' JOIN movie mv ON mv.id=an.movie_id JOIN effects_contract x ON x.project_id=mv.project_id AND x.status='delivered' "
                        "WHERE an.id=h.award_nomination_id AND x.house_id=h.company_id);") == 0,
              "effects companies gain by the films they worked on");
        CHECK(scalar(c, "SELECT count(*) FROM reputation_history WHERE reason='festival_selection';") ==
                  scalar(c, "SELECT count(*) FROM award_nomination n JOIN award_category c ON c.id=n.category_id WHERE c.code='grand_prize';"),
              "one reputation entry per festival selection");
        CHECK(scalar(c, "SELECT count(*) FROM reputation_history WHERE reason IN('award_win','festival_prize')" + studios + ";") == scalar(c, "SELECT count(*) FROM award_result;"),
              "one reputation entry per win");
        CHECK(scalar(c, "SELECT count(*) FROM reputation_history h JOIN award_nomination an ON an.id=h.award_nomination_id WHERE h.company_id<>an.company_id AND h.company_id NOT IN(SELECT company_id FROM effects_house);") == 0,
              "reputation moves for the nominated studio");
        CHECK(scalar(c, "SELECT count(*) FROM reputation_history h JOIN award_result ar ON ar.nomination_id=h.award_nomination_id "
                        "JOIN award_category ac ON ac.id=ar.category_id JOIN award_event e ON e.id=ac.award_event_id JOIN award_body b ON b.id=e.body_id "
                        "WHERE h.reason IN('award_win','festival_prize') AND h.company_id NOT IN(SELECT company_id FROM effects_house) AND h.after_rating<10000 AND h.after_rating-h.before_rating<>"
                        "CASE WHEN ac.code='grand_prize' THEN 120 WHEN ac.code='jury_prize' THEN 60 WHEN b.scope='international' THEN "
                        "CASE ac.code WHEN 'best_film' THEN 250 ELSE 80 END ELSE CASE ac.code WHEN 'best_film' THEN 150 ELSE 50 END END;") == 0,
              "wins move reputation by their scope and category");
        CHECK(scalar(c, "SELECT count(*) FROM company WHERE reputation NOT BETWEEN 0 AND 10000;") == 0, "reputation in range");
        const std::int64_t markets = scalar(c, "SELECT count(*) FROM market;");
        CHECK(scalar(c, "SELECT count(*) FROM audience_snapshot WHERE source='festival';") ==
                  markets * (scalar(c, "SELECT count(*) FROM award_nomination n JOIN award_category c ON c.id=n.category_id WHERE c.code='grand_prize';") +
                             scalar(c, "SELECT count(*) FROM award_result r JOIN award_category c ON c.id=r.category_id WHERE c.code IN('grand_prize','jury_prize');")),
              "festival buzz in every market for each selection and prize");
        std::printf("       held: awards %lld of %lld bodies in %d, festivals %lld; entries %lld (campaigns %lld); award nominations %lld; lineup films %lld; "
                    "distinct nominated films %lld; studios winning %lld\n",
                    (long long)held_awards, (long long)award_bodies, kSeason,
                    (long long)scalar(c, "SELECT count(*) FROM award_event e JOIN award_body b ON b.id=e.body_id WHERE b.scope='festival' AND e.status='complete';"),
                    (long long)scalar(c, "SELECT count(*) FROM award_entry;"), (long long)scalar(c, "SELECT count(*) FROM award_entry WHERE campaign_minor>0;"),
                    (long long)scalar(c, "SELECT count(*) FROM award_nomination n " + award_scope + " WHERE b.scope<>'festival';"),
                    (long long)scalar(c, "SELECT count(*) FROM award_nomination n JOIN award_category c ON c.id=n.category_id WHERE c.code='grand_prize';"),
                    (long long)scalar(c, "SELECT count(DISTINCT movie_id) FROM award_nomination;"),
                    (long long)scalar(c, "SELECT count(DISTINCT n.company_id) FROM award_result r JOIN award_nomination n ON n.id=r.nomination_id;"));
        std::printf("       editions: %s\n",
                    text_scalar(c, "SELECT group_concat(line, '; ') FROM (SELECT b.short_name||' '||e.edition||'='||COALESCE(e.eligible_films,-1)||'/'||e.status AS line "
                                   "FROM award_event e JOIN award_body b ON b.id=e.body_id WHERE e.status<>'open' ORDER BY e.ceremony_at,b.id);").c_str());
        CHECK(scalar(c, "SELECT count(*) FROM inbox_item WHERE kind='award_nominations' AND company_id=" + kPlayer + ";") >= 1,
              "the player hears about the home and international awards");
        CHECK(scalar(c, "SELECT count(*) FROM inbox_item i WHERE i.kind='award_ceremony' AND (i.body LIKE '%Best %' OR i.body LIKE '%winner%' "
                        "OR i.body LIKE '%Grand Prize%');") == 0,
              "ceremony mail does not spoil the winners");
        CHECK(text_scalar(c, "PRAGMA foreign_key_check;").empty(), "foreign keys hold");
        return true;
    }

    bool aw003_results_are_final(std::string& why)
    {
        ac::CareerService* svc = season(why);
        REQUIRE(svc != nullptr);
        SqliteConnection& c = svc->writer();
        const std::int64_t ev = scalar(c, "SELECT min(e.id) FROM award_event e JOIN award_body b ON b.id=e.body_id WHERE e.status='complete' AND b.scope='national';");
        const std::int64_t fest = scalar(c, "SELECT min(e.id) FROM award_event e JOIN award_body b ON b.id=e.body_id WHERE e.status='complete' AND b.scope='festival';");
        CHECK(ev > 0 && fest > 0, "a held award and a held festival");
        const std::string before = edition_text(c, ev, true);
        const std::string fest_before = edition_text(c, fest, true);
        const std::int64_t category = scalar(c, "SELECT min(id) FROM award_category WHERE award_event_id=" + n(ev) + ";");
        const std::int64_t other = scalar(c, "SELECT n.id FROM award_nomination n LEFT JOIN award_result r ON r.nomination_id=n.id "
                                             "WHERE n.category_id=" + n(category) + " AND r.nomination_id IS NULL LIMIT 1;");
        CHECK(!c.execute(("UPDATE award_result SET nomination_id=" + n(other) + " WHERE category_id=" + n(category) + ";").c_str()),
              "a winner cannot be changed");
        CHECK(!c.execute("UPDATE award_result SET prize_minor=prize_minor+1;"), "a prize cannot be changed");
        CHECK(!c.execute(("DELETE FROM award_result WHERE category_id=" + n(category) + ";").c_str()), "a result cannot be deleted");
        CHECK(!c.execute("UPDATE award_nomination SET jury_score=10000;"), "nominations cannot be changed");
        CHECK(!c.execute("DELETE FROM award_nomination;"), "nominations cannot be deleted");
        CHECK(!c.execute("UPDATE award_entry SET campaign_minor=campaign_minor+1;") && !c.execute("DELETE FROM award_entry;"), "entries are final");
        const std::int64_t other_category = scalar(c, "SELECT max(id) FROM award_category WHERE award_event_id=" + n(ev) + ";");
        CHECK(!c.execute(("INSERT INTO award_result(category_id,nomination_id,final_score,finalized_at,rule_version_id) VALUES(" + n(other_category) +
                          "," + n(other) + ",1,1,19);").c_str()),
              "a winner must come from its own category");

        // Replaying every event of the editions (as a duplicated or re-run event would) changes nothing.
        pc::CareerState st = state_of(*svc);
        const std::int64_t rep_rows = scalar(c, "SELECT count(*) FROM reputation_history;");
        const std::int64_t reputation = scalar(c, "SELECT sum(reputation) FROM company;");
        const std::int64_t journal = scalar(c, "SELECT count(*) FROM journal_entry;");
        const std::int64_t entries = scalar(c, "SELECT count(*) FROM award_entry;");
        const std::int64_t buzz = scalar(c, "SELECT count(*) FROM audience_snapshot;");
        std::string e;
        CHECK(c.execute("BEGIN IMMEDIATE;"), "begin");
        for (std::int64_t id : {ev, fest})
        {
            for (const char* kind : {ac::kEventAwardReminder, ac::kEventAwardEntries, ac::kEventAwardNominations, ac::kEventAwardCeremony})
            {
                CHECK(pc::schedule_event(c, st, st.current_minute, st.current_minute + 60, ac::kPriorityAwards, kind, id, "{}", nullptr, &e),
                      "replay scheduled: " + e);
            }
        }
        CHECK(pc::write_career_progress(c, st, &e), "progress: " + e);
        CHECK(c.execute("COMMIT;"), "commit");
        REQUIRE(advance_to(*svc, st.current_minute + 120, why));
        CHECK(edition_text(c, ev, true) == before && edition_text(c, fest, true) == fest_before, "replayed events change no nominee and no winner");
        CHECK(scalar(c, "SELECT count(*) FROM reputation_history;") == rep_rows, "no second reputation change");
        CHECK(scalar(c, "SELECT sum(reputation) FROM company;") == reputation, "reputation unchanged");
        CHECK(scalar(c, "SELECT count(*) FROM journal_entry;") == journal && scalar(c, "SELECT count(*) FROM award_entry;") == entries &&
                  scalar(c, "SELECT count(*) FROM audience_snapshot;") == buzz,
              "no second prize, fee, entry or buzz");

        // Reading the ceremony again (what the playback does) returns the same winners.
        pc::PageRequest r;
        r.kind = "award_nominations";
        r.entity_id = ev;
        r.limit = 100;
        const pc::QueryPage a = svc->page(r);
        const pc::QueryPage b = svc->page(r);
        CHECK(a.ok && b.ok && a.total == b.total && a.total > 0, "nominations read");
        std::int64_t winners = 0;
        for (std::size_t i = 0; i < a.rows.size(); ++i)
        {
            CHECK(int_of(a.rows[i], "is_winner") == int_of(b.rows[i], "is_winner") && int_of(a.rows[i], "id") == int_of(b.rows[i], "id"),
                  "replayed reads agree");
            winners += int_of(a.rows[i], "is_winner");
        }
        CHECK(winners >= 5 && winners == scalar(svc->writer(), "SELECT count(*) FROM award_category WHERE award_event_id=(SELECT award_event_id FROM award_category c JOIN award_nomination o ON o.category_id=c.id WHERE o.id=" + n(int_of(a.rows[0], "id")) + ");"),
              "a winner shown for every category of a held award");
        return true;
    }

    /** The first season: every 2026 ceremony has taken place by 20 March 2027. */
    std::int64_t after_first_season() { return cal::minute_from_date(cal::CivilDate{2027, 3U, 20U}); }

    bool aw004_determinism(std::string& why)
    {
        ac::CareerService* svc = season(why);
        REQUIRE(svc != nullptr);
        // Month-by-month steps and one jump reach the same first season and the same world.
        ac::CareerService stepped(fresh_dir("aw004"));
        REQUIRE(create(stepped, setup(), why));
        std::int64_t t = state_of(stepped).current_minute;
        while (t < after_first_season())
        {
            t = std::min(after_first_season(), cal::add_months(t, 1));
            REQUIRE(advance_to(stepped, t, why));
        }
        ac::CareerService jump(fresh_dir("aw004b"));
        REQUIRE(create(jump, setup(), why));
        REQUIRE(advance_to(jump, after_first_season(), why));
        CHECK(fingerprint_of(jump) == fingerprint_of(stepped), "stepped and jumped careers have identical fingerprints");
        // The long-running season career decided the first season identically.
        SqliteConnection& a = svc->writer();
        SqliteConnection& b = stepped.writer();
        const std::string first = "SELECT group_concat(e.id||'='||e.status||'/'||COALESCE(e.eligible_films,-1), ';') FROM award_event e "
                                  "WHERE e.ceremony_at<" + n(after_first_season()) + " ORDER BY e.id;";
        CHECK(!text_scalar(b, first).empty() && text_scalar(a, first) == text_scalar(b, first), "same first-season editions and statuses");
        for (std::int64_t ev : ids(b, "SELECT id FROM award_event WHERE ceremony_at<" + n(after_first_season()) + " ORDER BY id"))
        {
            CHECK(edition_text(a, ev, true) == edition_text(b, ev, true), "edition " + n(ev) + " identical");
        }
        const std::string money = "SELECT group_concat(x.movie_id||':'||x.fee_minor||':'||x.campaign_minor, ';') FROM award_entry x JOIN award_event e "
                                  "ON e.id=x.award_event_id WHERE e.ceremony_at<" + n(after_first_season()) + " ORDER BY x.id;";
        CHECK(text_scalar(a, money) == text_scalar(b, money), "same entries, fees and campaigns");
        return true;
    }

    bool aw005_budget_and_campaigns(std::string& why)
    {
        // Two copies of one career reach the entry deadline of the first full season. In both, every qualifying film of the
        // busiest market is handed to the player, who enters them all. In B the films cost ten times
        // as much and one of them runs a campaign of exactly the half-saturation amount. Budget must
        // change nothing; the campaign must add exactly half the maximum bonus to that film's jury
        // scores and nothing to anyone else's.
        const fs::path root_a = fresh_dir("aw005a");
        const fs::path root_b = fresh_dir("aw005b");
        const ac::AwardSchedule s = ac::award_schedule(kSeason, 0);
        std::string uuid, opened;
        {
            ac::CareerService grown(root_a);
            REQUIRE(create(grown, setup(), why));
            REQUIRE(advance_to(grown, s.reminder_at - 60, why));
            uuid = grown.open_uuid();
        }
        std::error_code copied;
        fs::copy(root_a, root_b, fs::copy_options::recursive | fs::copy_options::overwrite_existing, copied);
        CHECK(!copied, "copy the save: " + copied.message());
        ac::CareerService a(root_a);
        ac::CareerService b(root_b);
        CHECK(a.open_career(uuid, &opened) && b.open_career(uuid, &opened), "open both copies: " + opened);
        CHECK(fingerprint_of(a) == fingerprint_of(b), "both copies start out the same");
        SqliteConnection& ca = a.writer();
        SqliteConnection& cb = b.writer();
        const std::string market = busiest_market(ca);
        const std::int64_t ev = national_event(ca, market, kSeason);
        const std::string runs = eligible_runs_sql(market);
        const std::vector<std::int64_t> films = ids(ca, "SELECT DISTINCT movie_id FROM release_run WHERE id IN(" + runs + ") ORDER BY movie_id");
        CHECK(static_cast<std::int64_t>(films.size()) >= ac::kMinEligibleFilms, "enough qualifying films in " + market);
        for (SqliteConnection* c : {&ca, &cb})
        {
            REQUIRE(hand_to_player(*c, runs, why));
        }
        CHECK(cb.execute(("UPDATE project SET budget_minor=budget_minor*10 WHERE id IN(SELECT project_id FROM release_run WHERE id IN(" + runs + "));").c_str()),
              "fixture: ten times the budget in B");
        std::int64_t half = 0;
        std::string e;
        const std::int64_t held_in = scalar(cb, "SELECT COALESCE(b.market_id,0) FROM award_event e JOIN award_body b ON b.id=e.body_id WHERE e.id=" + n(ev) + ";");
        CHECK(ac::cost_worth_in(cb, state_of(b).player_company_id, held_in, ac::kAwardCampaignHalfTickets, half, &e), "half-saturation: " + e);
        const std::int64_t campaigned = films.front();
        for (std::int64_t movie : films)
        {
            const ac::CommandResult ra = enter(a, ev, movie);
            const ac::CommandResult rb = enter(b, ev, movie, movie == campaigned ? half : 0);
            CHECK(ra.ok && rb.ok, "entries accepted: " + ra.error + " / " + rb.error);
        }
        const std::int64_t nominated_at = event_col(ca, ev, "nominations_at");
        REQUIRE(advance_to(a, nominated_at - 1, why));
        auto t0 = std::chrono::steady_clock::now();
        REQUIRE(advance_to(a, nominated_at + 1, why));
        const double nominations_ms = elapsed_ms(t0);
        REQUIRE(advance_to(b, nominated_at + 1, why));
        CHECK(text_scalar(ca, "SELECT status FROM award_event WHERE id=" + n(ev) + ";") == "nominated", "nominations made");
        const std::string q = "SELECT c.code||':'||n.movie_id||':'||COALESCE(n.person_id,0) AS k, n.jury_score AS s FROM award_nomination n "
                              "JOIN award_category c ON c.id=n.category_id WHERE c.award_event_id=" + n(ev);
        std::int64_t compared = 0;
        const std::int64_t count_a = scalar(ca, "SELECT count(*) FROM (" + q + ");");
        for (std::int64_t i = 0; i < count_a; ++i)
        {
            const std::string key = text_scalar(ca, "SELECT k FROM (" + q + " ORDER BY n.id) LIMIT 1 OFFSET " + n(i) + ";");
            const std::int64_t sa = scalar(ca, "SELECT s FROM (" + q + ") WHERE k='" + key + "';");
            const std::int64_t sb = scalar(cb, "SELECT s FROM (" + q + ") WHERE k='" + key + "';");
            if (scalar(cb, "SELECT count(*) FROM (" + q + ") WHERE k='" + key + "';") == 0)
            {
                // Pushed out in B: only the campaigned film can have taken the place.
                const std::string mine = "SELECT count(*) FROM (" + q + ") WHERE k LIKE '" + key.substr(0, key.find(':')) + ":" + n(campaigned) + ":%';";
                CHECK(scalar(cb, mine) > scalar(ca, mine), key + " lost its place to the campaigned film");
                continue;
            }
            const bool is_campaigned = key.find(":" + n(campaigned) + ":") != std::string::npos;
            const std::int64_t expected = is_campaigned ? std::min<std::int64_t>(10000, sa + ac::kCampaignMaxBonus / 2) : sa;
            CHECK(sb == expected, "jury score of " + key + ": " + n(sa) + " vs " + n(sb) + (is_campaigned ? " (campaign)" : ""));
            ++compared;
        }
        CHECK(compared >= 5, "enough shared nominations compared (" + n(compared) + ")");
        CHECK(scalar(cb, "SELECT count(*) FROM award_nomination n JOIN award_category c ON c.id=n.category_id WHERE c.award_event_id=" + n(ev) +
                         " AND n.company_id<>" + kPlayer + ";") == 0,
              "the player holds every nomination of the films it entered");
        CHECK(scalar(cb, "SELECT count(*) FROM inbox_item WHERE kind='award_nominations' AND json_extract(payload_json,'$.award_event_id')=" + n(ev) + ";") == 1,
              "the player is told about the nominations");
        const std::int64_t ceremony = event_col(ca, ev, "ceremony_at");
        REQUIRE(advance_to(a, ceremony - 1, why));
        t0 = std::chrono::steady_clock::now();
        REQUIRE(advance_to(a, ceremony + 1, why));
        const double ceremony_ms = elapsed_ms(t0);
        std::printf("       %s %d: %lld films entered by the player; nominations minute %.2f ms, ceremony minute %.2f ms\n", market.c_str(), static_cast<int>(kSeason),
                    (long long)films.size(), nominations_ms, ceremony_ms);
        CHECK(text_scalar(ca, "SELECT status FROM award_event WHERE id=" + n(ev) + ";") == "complete", "ceremony held");
        CHECK(scalar(ca, "SELECT count(*) FROM award_result r JOIN award_category c ON c.id=r.category_id WHERE c.award_event_id=" + n(ev) +
                         " AND r.prize_minor>0;") == scalar(ca, "SELECT count(*) FROM award_category WHERE award_event_id=" + n(ev) + ";"),
              "every winner paid a prize");
        CHECK(nominations_ms < 2000.0 && ceremony_ms < 2000.0, "award days within budget");
        return true;
    }

    bool aw006_too_few_films(std::string& why)
    {
        // A new world's first year is thin: most markets see fewer than three entered films.
        ac::CareerService* svc = season(why);
        REQUIRE(svc != nullptr);
        SqliteConnection& c = svc->writer();
        const std::int64_t ev = scalar(c, "SELECT min(id) FROM award_event WHERE status='skipped';");
        CHECK(ev > 0, "an edition without enough films");
        CHECK(scalar(c, "SELECT eligible_films FROM award_event WHERE id=" + n(ev) + ";") < ac::kMinEligibleFilms, "fewer than three entered films");
        CHECK(scalar(c, "SELECT count(*) FROM award_category WHERE award_event_id=" + n(ev) + ";") == 0, "no categories");
        CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE kind='awards.ceremony' AND subject_id=" + n(ev) + ";") == 0, "no ceremony");
        CHECK(scalar(c, "SELECT count(*) FROM award_event x JOIN award_event e ON e.body_id=x.body_id AND e.edition=x.edition+1 WHERE x.id=" + n(ev) + ";") == 1,
              "the next edition opened anyway");
        const std::int64_t told = scalar(c,
            "SELECT count(*) FROM award_event e JOIN award_body b ON b.id=e.body_id WHERE e.status='skipped' AND (b.scope='international' "
            "OR (b.scope='national' AND b.market_id=(SELECT home_market_id FROM company WHERE id=" + kPlayer + ")) OR EXISTS(SELECT 1 FROM award_entry x WHERE x.award_event_id=e.id "
            "AND x.company_id=" + kPlayer + "));");
        CHECK(scalar(c, "SELECT count(*) FROM inbox_item WHERE kind='award_nominations' AND (title LIKE '%: no awards this year' "
                        "OR title LIKE '%: no competition this year');") == told,
              "the player is told when home or international awards, or festivals it entered, are not held");
        return true;
    }

    bool aw007_read_models(std::string& why)
    {
        ac::CareerService* svc = season(why);
        REQUIRE(svc != nullptr);
        SqliteConnection& c = svc->writer();
        pc::PageRequest r;
        r.kind = "award_editions";
        r.limit = 200;
        const pc::QueryPage editions = svc->page(r);
        CHECK(editions.ok, "editions: " + editions.error);
        CHECK(editions.total == scalar(c, "SELECT count(*) FROM award_event;"), "every edition listed");
        CHECK(leaked_key(editions).empty(), "editions expose no jury score: " + leaked_key(editions));
        CHECK(field(editions.rows[0], "ceremony_at_date") != nullptr && field(editions.rows[0], "entries_close_at_date") != nullptr &&
                  field(editions.rows[0], "scope") != nullptr,
              "display fields");
        r.role = "complete";
        const pc::QueryPage held = svc->page(r);
        CHECK(held.ok && held.total == scalar(c, "SELECT count(*) FROM award_event WHERE status='complete';"), "status filter");
        CHECK(field(held.rows[0], "best_film") != nullptr && field(held.rows[0], "best_film")->kind == pc::QueryValue::Kind::Text, "top prize named");
        r.role = "festival";
        const pc::QueryPage fests = svc->page(r);
        CHECK(fests.ok && fests.total == scalar(c, "SELECT count(*) FROM award_event e JOIN award_body b ON b.id=e.body_id WHERE b.scope='festival';") &&
                  field(fests.rows[0], "opens_at_date") != nullptr,
              "scope filter: festivals with their opening day");
        r.role = "international";
        const pc::QueryPage intl = svc->page(r);
        CHECK(intl.ok && intl.total >= 2 && field(intl.rows[0], "market_code") != nullptr && field(intl.rows[0], "market_code")->s == "ALL",
              "the international awards span all markets");
        r.role.clear();
        r.market_id = scalar(c, "SELECT id FROM market WHERE code='IND';");
        const pc::QueryPage home = svc->page(r);
        CHECK(home.ok && home.total == scalar(c, "SELECT count(*) FROM award_event e JOIN award_body b ON b.id=e.body_id WHERE b.market_id=" + n(r.market_id) + ";"),
              "market filter");

        // Before the ceremony nobody is shown as the winner.
        const std::int64_t open_ev = scalar(c, "SELECT min(id) FROM award_event WHERE status='open';");
        pc::PageRequest nom;
        nom.kind = "award_nominations";
        nom.entity_id = open_ev;
        CHECK(svc->page(nom).ok && svc->page(nom).total == 0, "an open edition has no nominees yet");
        nom.entity_id = scalar(c, "SELECT min(e.id) FROM award_event e JOIN award_body b ON b.id=e.body_id WHERE e.status='complete' AND b.scope='national';");
        nom.limit = 100;
        const pc::QueryPage noms = svc->page(nom);
        CHECK(noms.ok && noms.total > 0 && leaked_key(noms).empty(), "nominations public, no jury score: " + leaked_key(noms));
        CHECK(field(noms.rows[0], "category_name") != nullptr && field(noms.rows[0], "title") != nullptr && field(noms.rows[0], "studio_name") != nullptr &&
                  field(noms.rows[0], "prize_name") != nullptr,
              "nominee fields");
        // A festival lineup: one row per film; the prize winners carry their prize.
        nom.entity_id = scalar(c, "SELECT min(e.id) FROM award_event e JOIN award_body b ON b.id=e.body_id WHERE e.status='complete' AND b.scope='festival';");
        const pc::QueryPage lineup = svc->page(nom);
        std::int64_t prized = 0;
        for (const pc::QueryRow& row : lineup.rows)
        {
            if (int_of(row, "is_winner") == 1) ++prized;
        }
        CHECK(lineup.ok && lineup.total == scalar(c, "SELECT count(*) FROM award_nomination n JOIN award_category c ON c.id=n.category_id WHERE c.code='grand_prize' "
                                                     "AND c.award_event_id=" + n(nom.entity_id) + ";") &&
                  prized == scalar(c, "SELECT count(*) FROM award_result r JOIN award_category c ON c.id=r.category_id WHERE c.award_event_id=" + n(nom.entity_id) + ";"),
              "festival lineup: one row per film, prizes on the winners");
        nom.entity_id = 0;
        CHECK(!svc->page(nom).ok, "award_nominations requires an award event");

        const std::int64_t person = scalar(c, "SELECT n.person_id FROM award_result r JOIN award_nomination n ON n.id=r.nomination_id WHERE n.person_id IS NOT NULL LIMIT 1;");
        pc::PageRequest pa;
        pa.kind = "person_awards";
        pa.entity_id = person;
        const pc::QueryPage pw = svc->page(pa);
        CHECK(pw.ok && pw.total >= 1 && leaked_key(pw).empty(), "a winner's awards on their profile");
        pa.role = "wins";
        CHECK(svc->page(pa).ok && svc->page(pa).total >= 1, "wins filter");
        pc::PageRequest ma;
        ma.kind = "movie_awards";
        ma.entity_id = scalar(c, "SELECT n.movie_id FROM award_result r JOIN award_nomination n ON n.id=r.nomination_id JOIN award_category c ON c.id=r.category_id "
                                 "WHERE c.code='grand_prize' LIMIT 1;");
        const pc::QueryPage mw = svc->page(ma);
        bool grand = false;
        for (const pc::QueryRow& row : mw.rows)
        {
            const pc::QueryValue* p = field(row, "prize_name");
            if (p != nullptr && p->s == "Grand Prize" && int_of(row, "prize_minor") > 0) grand = true;
        }
        CHECK(mw.ok && mw.total >= 1 && leaked_key(mw).empty() && grand, "a festival winner's profile shows its Grand Prize and the prize money");
        ma.entity_id = 0;
        CHECK(!svc->page(ma).ok, "movie_awards requires a movie");
        pc::PageRequest en;
        en.kind = "award_entries";
        CHECK(svc->page(en).ok && svc->page(en).total == scalar(c, "SELECT count(*) FROM award_entry WHERE company_id=" + kPlayer + ";"),
              "award_entries lists only the player's own entries");

        // Reputation history explains award and festival changes.
        pc::PageRequest rh;
        rh.kind = "reputation_history";
        rh.entity_id = scalar(c, "SELECT n.company_id FROM award_result r JOIN award_nomination n ON n.id=r.nomination_id LIMIT 1;");
        rh.limit = 200;
        const pc::QueryPage hist = svc->page(rh);
        CHECK(hist.ok, "history: " + hist.error);
        bool award_row = false;
        for (const pc::QueryRow& row : hist.rows)
        {
            const pc::QueryValue* reason = field(row, "reason");
            if (reason != nullptr && (reason->s == "award_win" || reason->s == "festival_prize"))
            {
                award_row = field(row, "award_category") != nullptr && !field(row, "award_category")->s.empty() &&
                            field(row, "title") != nullptr && !field(row, "title")->s.empty();
            }
        }
        CHECK(award_row, "a win names the category and the film");
        return true;
    }

    bool aw008_player_entries(std::string& why)
    {
        // The player enters films through the studio command path; fees and campaigns are paid from
        // available cash, entries close on time, and only entered films are judged.
        ac::CareerService svc(fresh_dir("aw008"));
        REQUIRE(create(svc, setup(), why));
        SqliteConnection& c = svc.writer();
        const ac::AwardSchedule s = ac::award_schedule(kSeason, 0);
        REQUIRE(advance_to(svc, s.reminder_at - 60, why));
        const std::string market = busiest_market(c);
        const std::int64_t ev = national_event(c, market, kSeason);
        const std::string runs = eligible_runs_sql(market);
        const std::int64_t player = state_of(svc).player_company_id;
        // A qualifying film of another market stays with its studio (for the ownership check).
        const std::int64_t foreign_ev = scalar(c, "SELECT e.id FROM award_event e JOIN award_body b ON b.id=e.body_id JOIN market m ON m.id=b.market_id "
                                                  "WHERE b.scope='national' AND e.edition=" + n(kSeason) + " AND m.code<>'" + market + "' AND EXISTS(SELECT 1 FROM release_market rm "
                                                  "JOIN release_run r ON r.id=rm.run_id WHERE rm.market_id=b.market_id AND r.kind='original' AND r.release_at>=e.eligible_from AND "
                                                  "r.release_at<e.eligible_until AND rm.status IN('playing','ended') AND rm.admissions_total>0 AND r.id NOT IN(" + runs +
                                                  ")) ORDER BY e.id LIMIT 1;");
        const std::int64_t foreign_movie =
            foreign_ev > 0 ? scalar(c, "SELECT r.movie_id FROM release_market rm JOIN release_run r ON r.id=rm.run_id JOIN award_event e ON e.id=" + n(foreign_ev) +
                                           " JOIN award_body b ON b.id=e.body_id WHERE rm.market_id=b.market_id AND r.kind='original' AND r.release_at>=e.eligible_from AND "
                                           "r.release_at<e.eligible_until AND rm.status IN('playing','ended') AND rm.admissions_total>0 AND r.id NOT IN(" + runs +
                                           ") ORDER BY r.movie_id LIMIT 1;")
                           : 0;
        const std::vector<std::int64_t> films = ids(c, "SELECT DISTINCT movie_id FROM release_run WHERE id IN(" + runs + ") ORDER BY movie_id");
        REQUIRE(hand_to_player(c, runs, why));
        CHECK(films.size() >= 3, "at least three films to enter (got " + n(static_cast<std::int64_t>(films.size())) + ")");
        REQUIRE(advance_to(svc, s.reminder_at + 1, why));
        CHECK(scalar(c, "SELECT count(*) FROM inbox_item WHERE kind='award_entries' AND json_extract(payload_json,'$.award_event_id')=" + n(ev) + ";") == 1,
              "a reminder lists films the player could still enter");

        ac::AwardEntryOptions o;
        std::string e;
        CHECK(ac::award_entry_options(c, player, state_of(svc).current_minute, ev, o, &e), "options: " + e);
        CHECK(o.open && o.fee_minor > 0 && o.campaigns_allowed && o.films.size() == films.size(), "options list the player's qualifying films and the fee");

        const std::string currency = text_scalar(c, "SELECT operating_currency FROM company WHERE id=" + n(player) + ";");
        std::int64_t cash_before = 0;
        CHECK(pc::cash_balance(c, player, currency, cash_before, &e), "cash: " + e);
        if (foreign_movie > 0) CHECK(enter(svc, foreign_ev, foreign_movie).error_code == "not_owner", "a rival's film cannot be entered by the player");
        CHECK(enter(svc, ev, 999999).error_code == "invalid_command", "an unknown or ineligible film is rejected");
        const std::int64_t festival = scalar(c, "SELECT min(e.id) FROM award_event e JOIN award_body b ON b.id=e.body_id WHERE b.scope='festival' AND e.status='open';");
        CHECK(enter(svc, festival, films[0], 1000).error_code == "invalid_command", "festivals take no campaigns");
        // Enter every film but the last (all of them when there are only three); the second runs a campaign.
        const std::size_t to_enter = films.size() > 3 ? films.size() - 1 : films.size();
        const std::int64_t campaign = o.campaign_half_minor;
        for (std::size_t i = 0; i < to_enter; ++i)
        {
            const ac::CommandResult r = enter(svc, ev, films[i], i == 1 ? campaign : 0);
            CHECK(r.ok, "entry " + n(films[i]) + ": " + r.error);
        }
        const std::int64_t entered = static_cast<std::int64_t>(to_enter);
        CHECK(scalar(c, "SELECT count(*) FROM award_entry WHERE award_event_id=" + n(ev) + ";") == entered, "entries stored");
        CHECK(enter(svc, ev, films[0]).error_code == "invalid_command", "a film is entered once");
        std::int64_t cash_after = 0;
        CHECK(pc::cash_balance(c, player, currency, cash_after, &e), "cash: " + e);
        CHECK(cash_before - cash_after == entered * o.fee_minor + campaign, "fees and the campaign were paid from cash");
        CHECK(scalar(c, "SELECT count(*) FROM journal_entry WHERE source_key LIKE 'award_entry:%' AND company_id=" + n(player) + ";") == entered + 1,
              "one journal entry per fee and one for the campaign");
        CHECK(ac::award_entry_options(c, player, state_of(svc).current_minute, ev, o, &e) &&
                  std::count_if(o.films.begin(), o.films.end(), [](const ac::AwardEntryOption& f) { return f.entered; }) == entered,
              "options show what is entered");
        REQUIRE(advance_to(svc, s.entries_close_at + 1, why));
        if (static_cast<std::int64_t>(films.size()) > entered)
        {
            CHECK(enter(svc, ev, films.back()).error_code == "invalid_stage", "entries close on time");
        }
        REQUIRE(advance_to(svc, event_col(c, ev, "nominations_at") + 1, why));
        CHECK(text_scalar(c, "SELECT status FROM award_event WHERE id=" + n(ev) + ";") == "nominated", "the edition was held");
        CHECK(scalar(c, "SELECT count(*) FROM award_nomination n JOIN award_category c ON c.id=n.category_id WHERE c.award_event_id=" + n(ev) +
                        " AND n.movie_id NOT IN(SELECT movie_id FROM award_entry WHERE award_event_id=" + n(ev) + ");") == 0,
              "films not entered were not judged");
        pc::PageRequest en;
        en.kind = "award_entries";
        en.entity_id = ev;
        CHECK(svc.page(en).ok && svc.page(en).total == entered, "the player's entries are listed");
        return true;
    }

    bool aw009_festivals(std::string& why)
    {
        ac::CareerService* svc = season(why);
        REQUIRE(svc != nullptr);
        SqliteConnection& c = svc->writer();
        const std::int64_t fest = scalar(c, "SELECT min(e.id) FROM award_event e JOIN award_body b ON b.id=e.body_id WHERE e.status='complete' AND b.scope='festival';");
        CHECK(fest > 0, "a held festival");
        CHECK(scalar(c, "SELECT count(*) FROM award_entry x JOIN award_event e ON e.id=x.award_event_id JOIN award_body b ON b.id=e.body_id "
                        "WHERE b.scope='festival' AND x.company_id<>" + kPlayer + ";") > 0,
              "NPC studios submit films to festivals");
        CHECK(scalar(c, "SELECT count(*) FROM award_entry x JOIN award_event e ON e.id=x.award_event_id JOIN award_body b ON b.id=e.body_id "
                        "WHERE b.scope='festival' AND x.campaign_minor>0;") == 0,
              "festival submissions carry no campaigns");
        CHECK(scalar(c, "SELECT count(*) FROM award_entry x JOIN award_event e ON e.id=x.award_event_id JOIN award_body b ON b.id=e.body_id "
                        "JOIN movie mv ON mv.id=x.movie_id WHERE b.scope='festival' AND (mv.created_at<e.eligible_from OR mv.created_at>=e.eligible_until);") == 0,
              "submissions were finished within the year before entries closed");
        CHECK(scalar(c, "SELECT count(*) FROM award_nomination n JOIN award_category ca ON ca.id=n.category_id JOIN award_event e ON e.id=ca.award_event_id "
                        "WHERE ca.code='grand_prize' AND EXISTS(SELECT 1 FROM release_run r WHERE r.movie_id=n.movie_id AND r.status<>'cancelled' "
                        "AND r.release_at<e.opens_at AND r.planned_at<e.nominations_at);") == 0,
              "the lineup was chosen from films not booked to open before the festival");
        CHECK(scalar(c, "SELECT count(*) FROM award_result r JOIN award_category ca ON ca.id=r.category_id JOIN award_event e ON e.id=ca.award_event_id "
                        "JOIN award_body b ON b.id=e.body_id JOIN award_nomination n ON n.id=r.nomination_id JOIN movie mv ON mv.id=n.movie_id "
                        "WHERE b.scope='festival' AND NOT EXISTS(SELECT 1 FROM audience_snapshot s WHERE s.project_id=mv.project_id AND s.market_id=b.market_id "
                        "AND s.source='festival' AND s.at_minute=e.ceremony_at);") == 0,
              "festival prizes build buzz for the film in the host market");
        CHECK(scalar(c, "SELECT count(*) FROM award_result r JOIN award_category ca ON ca.id=r.category_id JOIN award_event e ON e.id=ca.award_event_id "
                        "JOIN award_body b ON b.id=e.body_id JOIN award_nomination n ON n.id=r.nomination_id WHERE b.scope='festival' AND NOT EXISTS("
                        "SELECT 1 FROM movie_credit mc JOIN person_popularity pp ON pp.person_id=mc.person_id AND pp.market_id=b.market_id AND pp.at_minute=e.ceremony_at "
                        "WHERE mc.movie_id=n.movie_id AND mc.role_kind='director');") == 0,
              "festival winners' directors gain popularity in the host market");
        std::printf("       festivals: %s\n",
                    text_scalar(c, "SELECT group_concat(line, '; ') FROM (SELECT b.short_name||' '||e.edition||': '||(SELECT count(*) FROM award_entry x WHERE "
                                   "x.award_event_id=e.id)||' submitted, '||(SELECT count(*) FROM award_nomination n JOIN award_category ca ON ca.id=n.category_id "
                                   "WHERE ca.award_event_id=e.id AND ca.code='grand_prize')||' in competition, '||e.status AS line FROM award_event e "
                                   "JOIN award_body b ON b.id=e.body_id WHERE b.scope='festival' AND e.status<>'open' ORDER BY e.ceremony_at);").c_str());
        return true;
    }

    bool aw010_international_prizes_ledger(std::string& why)
    {
        ac::CareerService* svc = season(why);
        REQUIRE(svc != nullptr);
        SqliteConnection& c = svc->writer();
        const std::int64_t intl = scalar(c, "SELECT min(e.id) FROM award_event e JOIN award_body b ON b.id=e.body_id WHERE e.status='complete' AND b.scope='international';");
        CHECK(intl > 0, "the international awards were held");
        CHECK(scalar(c, "SELECT count(*) FROM award_result r JOIN award_nomination n ON n.id=r.nomination_id JOIN award_category ca ON ca.id=r.category_id "
                        "WHERE ca.award_event_id=" + n(intl) + " AND n.person_id IS NOT NULL AND (SELECT count(*) FROM person_popularity pp WHERE "
                        "pp.person_id=n.person_id AND pp.at_minute=r.finalized_at)<2;") == 0,
              "international winners gain popularity in several markets");
        // A prize is worth so many tickets of the country that gives it, in the producer's money at the exchange rate of the day.
        const std::string price = "(SELECT s.avg_ticket_price_minor FROM market_snapshot s WHERE s.market_id=COALESCE(b.market_id,co.home_market_id) "
                                  "AND s.at_minute<=r.finalized_at ORDER BY s.at_minute DESC LIMIT 1)";
        const std::string prizes = " FROM award_result r JOIN award_nomination n ON n.id=r.nomination_id JOIN award_category ca ON ca.id=r.category_id JOIN company co ON co.id=n.company_id "
                                   "JOIN award_event e ON e.id=ca.award_event_id JOIN award_body b ON b.id=e.body_id JOIN market mk ON mk.id=COALESCE(b.market_id,co.home_market_id) ";
        CHECK(scalar(c, "SELECT count(*)" + prizes + "WHERE abs(r.prize_minor-" + price + "*"
                        "CASE ca.code WHEN 'grand_prize' THEN 15000 WHEN 'jury_prize' THEN 6000 WHEN 'best_film' THEN 20000 ELSE 5000 END*"
                        "CASE b.scope WHEN 'international' THEN 2 ELSE 1 END*" + exchange_checks::rate("mk.currency_code", "co.operating_currency", "r.finalized_at", "<=") + ")>1.5;") == 0,
              "prizes match their category, scope and country");
        std::printf("       %lld of %lld prizes came from abroad\n", (long long)scalar(c, "SELECT count(*)" + prizes + "WHERE mk.id<>co.home_market_id;"),
                    (long long)scalar(c, "SELECT count(*)" + prizes + ";"));
        CHECK(scalar(c, "SELECT count(*) FROM award_result r JOIN award_nomination n ON n.id=r.nomination_id WHERE r.prize_currency_code<>"
                        "(SELECT operating_currency FROM company WHERE id=n.company_id);") == 0,
              "prizes are paid in the producer's currency");
        const std::string by_account = "SELECT a.company_id||':'||a.currency_code AS k, sum(l.credit_minor) AS cr, sum(l.debit_minor) AS dr FROM journal_line l "
                                       "JOIN account a ON a.id=l.account_id WHERE a.code=";
        CHECK(text_scalar(c, "SELECT group_concat(k||'='||cr, ';') FROM (" + by_account + "'4400' GROUP BY k ORDER BY k);") ==
                  text_scalar(c, "SELECT group_concat(k||'='||v, ';') FROM (SELECT n.company_id||':'||r.prize_currency_code AS k, sum(r.prize_minor) AS v FROM award_result r "
                                 "JOIN award_nomination n ON n.id=r.nomination_id GROUP BY k ORDER BY k);"),
              "award prize revenue equals the prizes paid, per studio and currency");
        CHECK(text_scalar(c, "SELECT group_concat(k||'='||dr, ';') FROM (" + by_account + "'5500' GROUP BY k ORDER BY k);") ==
                  text_scalar(c, "SELECT group_concat(k||'='||v, ';') FROM (SELECT company_id||':'||currency_code AS k, sum(fee_minor+campaign_minor) AS v "
                                 "FROM award_entry GROUP BY k ORDER BY k);"),
              "award spending equals entry fees plus campaigns, per studio and currency");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT entry_id FROM journal_line GROUP BY entry_id HAVING sum(debit_minor)<>sum(credit_minor));") == 0,
              "every journal entry balances");
        std::printf("       prizes paid %lld (%lld international); entry and campaign payments %lld\n", (long long)scalar(c, "SELECT count(*) FROM award_result;"),
                    (long long)scalar(c, "SELECT count(*) FROM award_result r JOIN award_category ca ON ca.id=r.category_id WHERE ca.award_event_id IN("
                                         "SELECT e.id FROM award_event e JOIN award_body b ON b.id=e.body_id WHERE b.scope='international');"),
                    (long long)scalar(c, "SELECT count(*) FROM journal_entry WHERE source_key LIKE 'award_entry:%';"));
        return true;
    }

    struct TestCase
    {
        const char* id;
        const char* name;
        std::function<bool(std::string&)> fn;
    };

    const TestCase kTests[] = {
        {"AW-001", "award bodies, festivals, open editions and their events; T5 saves upgrade", aw001_bootstrap_and_upgrade},
        {"AW-002", "a full season: entries, eligibility, nominations and lineups, one winner per category, effects", aw002_full_season},
        {"AW-003", "results are final: replayed events cannot reroll a winner or pay twice", aw003_results_are_final},
        {"AW-004", "month steps and one jump give the same first season", aw004_determinism},
        {"AW-005", "budget changes nothing; a campaign adds exactly its bounded bonus; award-day timing", aw005_budget_and_campaigns},
        {"AW-006", "too few entered films: not held that year, the next edition opens", aw006_too_few_films},
        {"AW-007", "award read models: public facts only, winners after the ceremony", aw007_read_models},
        {"AW-008", "the player enters films through commands: fees, campaigns, deadlines", aw008_player_entries},
        {"AW-009", "festivals: submissions, the premiere rule, lineups, buzz", aw009_festivals},
        {"AW-010", "international awards, prize money and ledger reconciliation", aw010_international_prizes_ledger},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_awards_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
    if (argc > 1 && argv[1][0] != '\0') g_test_dir = plat::path_from_utf8(argv[1]);
    if (argc > 2) g_only = argv[2];
    fs::remove_all(g_test_dir, ec);
    fs::create_directories(g_test_dir, ec);

    int failures = 0;
    int ran = 0;
    for (const TestCase& t : kTests)
    {
        if (!g_only.empty() && g_only != t.id) continue;
        ++ran;
        std::string why;
        const auto started = std::chrono::steady_clock::now();
        bool ok = false;
        try
        {
            ok = t.fn(why);
        }
        catch (const std::exception& ex)
        {
            why = std::string("exception: ") + ex.what();
        }
        const double ms = elapsed_ms(started);
        if (ok)
        {
            std::printf("[PASS] %s - %s (%.0f ms)\n", t.id, t.name, ms);
        }
        else
        {
            ++failures;
            std::printf("[FAIL] %s - %s: %s\n", t.id, t.name, why.c_str());
        }
        std::fflush(stdout);
    }
    g_season.reset();
    std::printf("\n%d/%d awards tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
