// T3 studio operations tests (ST-001 ..): development, talent contracts and
// reservations, production, quality, marketing, ledger commitments and NPC
// studios that use the same validated command path as the player.
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.

#include "../../src/application/career/career_service.h"
#include "../../src/application/career/casting_desk.h"
#include "../../src/application/career/film_dates.h"
#include "../../src/application/career/studio_operations.h"
#include "../../src/application/career/studio_rules.h"
#include "../../src/core/calendar/civil_calendar.h"
#include "../../src/core/platform/utf8_path.h"
#include "../../src/persistence/career/career_ledger.h"
#include "../../src/persistence/career/career_repository.h"
#include "../../src/persistence/career/career_schema.h"
#include "../../src/persistence/sqlite/sqlite_configuration.h"
#include "../../src/persistence/sqlite/sqlite_connection.h"
#include "../support/older_saves.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <functional>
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

    dc::CareerSetup setup(dc::WorldSize size, dc::CapitalTier capital, std::uint32_t seed = 2026U)
    {
        dc::CareerSetup s;
        s.studio_name = "Lantern Hall Pictures";
        s.founder_name = "Avel Moreno";
        s.home_market_code = "IND";
        s.capital_tier = capital;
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

    bool advance_days(ac::CareerService& svc, std::int64_t d, std::string& why)
    {
        return advance_to(svc, state_of(svc).current_minute + d * kDay, why);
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

    ac::StudioArgs project_args(std::int64_t project_id)
    {
        ac::StudioArgs a;
        a.project_id = project_id;
        return a;
    }

    std::int64_t create_project(ac::CareerService& svc, const std::string& title, const std::string& genre, const std::string& tier,
                                std::string& why)
    {
        ac::StudioArgs a;
        a.title = title;
        a.genre = genre;
        a.budget_tier = tier;
        const ac::CommandResult r = studio(svc, ac::StudioAction::CreateProject, a);
        if (!r.ok)
        {
            why = "create_project: " + r.error_code + " " + r.error;
            return 0;
        }
        return r.entity_id;
    }

    std::int64_t role_of(SqliteConnection& conn, std::int64_t project, const std::string& kind, int billing)
    {
        return scalar(conn, "SELECT id FROM project_role WHERE project_id=" + n(project) + " AND role_kind='" + kind +
                                "' AND billing_order=" + n(billing) + ";");
    }

    /** The n-th person of a profession with no commitments at all (deterministic: by id). */
    std::int64_t free_person(SqliteConnection& conn, const std::string& profession, int skip = 0)
    {
        return scalar(conn,
            "SELECT p.id FROM person p JOIN person_profession f ON f.person_id=p.id AND f.profession='" + profession + "' "
            "WHERE p.status='active' AND NOT EXISTS(SELECT 1 FROM resource_reservation r WHERE r.person_id=p.id AND r.state='active') "
            "AND NOT EXISTS(SELECT 1 FROM talent_offer o WHERE o.person_id=p.id AND o.status='pending') "
            "ORDER BY p.id LIMIT 1 OFFSET " + n(skip) + ";");
    }

    std::int64_t quote(ac::CareerService& svc, std::int64_t person, std::int64_t company, const std::string& role)
    {
        std::int64_t fee = 0;
        ac::talent_quote(svc.writer(), person, company, role, fee, nullptr);
        return fee;
    }

    /** Offers a role at pct% of the asking fee (150% is always accepted unless dates clash or money is short). */
    ac::CommandResult offer(ac::CareerService& svc, std::int64_t project, const std::string& kind, int billing, std::int64_t person,
                            int pct = 150)
    {
        const pc::CareerState st = state_of(svc);
        ac::StudioArgs a;
        a.role_id = role_of(svc.writer(), project, kind, billing);
        a.person_id = person;
        a.amount_minor = quote(svc, person, st.player_company_id, kind) * pct / 100;
        return studio(svc, ac::StudioAction::MakeOffer, a);
    }

    bool set_attr(SqliteConnection& conn, std::int64_t person, const std::string& key, std::int64_t value)
    {
        const std::int64_t at = scalar(conn, "SELECT max(at_minute) FROM person_attribute WHERE person_id=" + n(person) +
                                                 " AND attribute_key='" + key + "';") + 1;
        const std::string sql = "INSERT INTO person_attribute(person_id,attribute_key,at_minute,value,visibility,rule_version_id) VALUES(" +
                                n(person) + ",'" + key + "'," + n(at) + "," + n(value) + ",'hidden',5);";
        return conn.execute(sql.c_str());
    }

    bool set_talent(SqliteConnection& conn, std::int64_t person, std::int64_t craft, std::int64_t presence, std::int64_t reliability)
    {
        return set_attr(conn, person, "craft", craft) && set_attr(conn, person, "screen_presence", presence) &&
               set_attr(conn, person, "reliability", reliability);
    }

    std::string stage_of(SqliteConnection& conn, std::int64_t project)
    {
        return text_scalar(conn, "SELECT stage FROM project WHERE id=" + n(project) + ";");
    }

    /** Signs director, writer and first lead (150% of asking) and waits until all three answered. */
    bool staff_core(ac::CareerService& svc, std::int64_t project, std::int64_t director, std::int64_t writer, std::int64_t lead,
                    std::string& why)
    {
        for (const auto& [kind, person] : {std::pair<std::string, std::int64_t>{"director", director}, {"writer", writer}, {"lead_actor", lead}})
        {
            const ac::CommandResult r = offer(svc, project, kind, 1, person);
            CHECK(r.ok, "offer " + kind + ": " + r.error_code + " " + r.error);
        }
        REQUIRE(advance_days(svc, 8, why));
        // Whoever would rather have a share signs for the offer when the studio refuses (T7.7).
        while (const std::int64_t waits = scalar(svc.writer(), "SELECT COALESCE(min(t.offer_id),0) FROM offer_counter t JOIN talent_offer o ON o.id=t.offer_id JOIN project_role r ON r.id=o.project_role_id "
                                                              "WHERE t.answer IS NULL AND r.project_id=" + n(project) + ";"))
        {
            ac::StudioArgs a;
            a.offer_id = waits;
            a.answer = "refuse";
            const ac::CommandResult r = studio(svc, ac::StudioAction::AnswerCounter, a);
            CHECK(r.ok, "refuse other terms: " + r.error);
        }
        const std::int64_t signed_n = scalar(svc.writer(), "SELECT count(*) FROM talent_contract WHERE project_id=" + n(project) +
                                                               " AND status='active';");
        CHECK(signed_n == 3, "director, writer and lead signed (got " + n(signed_n) + ")");
        return true;
    }

    /** Advances week by week; greenlights once a script is in; stops when the film is finished. */
    bool produce(ac::CareerService& svc, std::int64_t project, std::string& why, std::int64_t max_days = 900)
    {
        SqliteConnection& c = svc.writer();
        for (std::int64_t d = 0; d < max_days; d += 7)
        {
            const std::string stage = stage_of(c, project);
            if (stage == "release_ready") return true;
            CHECK(stage != "cancelled" && stage != "suspended", "production stopped at " + stage);
            const bool script = scalar(c, "SELECT count(*) FROM script_revision WHERE project_id=" + n(project) + ";") > 0;
            const bool drafting = scalar(c, "SELECT draft_due FROM project_plan WHERE project_id=" + n(project) + ";") == 1;
            if (stage == "development" && script && !drafting)
            {
                const ac::CommandResult r = studio(svc, ac::StudioAction::Greenlight, project_args(project));
                // Rivals may have booked somebody meanwhile; like a player, wait until the dates fit.
                CHECK(r.ok || r.error_code == "schedule_conflict", "greenlight: " + r.error_code + " " + r.error);
            }
            REQUIRE(advance_days(svc, 7, why));
        }
        why = "film did not finish within " + n(max_days) + " days (stage " + stage_of(c, project) + ")";
        return false;
    }

    /** Cross-table invariants that must hold at every committed boundary. */
    bool check_invariants(SqliteConnection& c, std::string& why)
    {
        CHECK(scalar(c, "SELECT count(*) FROM journal_entry WHERE state<>'posted';") == 0, "every journal entry posted");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT entry_id FROM journal_line GROUP BY entry_id HAVING sum(debit_minor)<>sum(credit_minor));") == 0,
              "every journal entry balanced");
        CHECK(scalar(c,
                  "SELECT count(*) FROM resource_reservation a JOIN resource_reservation b ON a.person_id=b.person_id AND a.id<b.id "
                  "WHERE a.state='active' AND b.state='active' AND a.exclusive=1 AND b.exclusive=1 AND a.starts_at<b.ends_at AND b.starts_at<a.ends_at;") == 0,
              "no overlapping exclusive reservations");
        CHECK(scalar(c,
                  "SELECT count(*) FROM company co WHERE "
                  "(SELECT COALESCE(sum(l.debit_minor)-sum(l.credit_minor),0) FROM journal_line l JOIN account a ON a.id=l.account_id "
                  "WHERE a.company_id=co.id AND a.code='1000') < "
                  "(SELECT COALESCE(sum(remaining_minor),0) FROM commitment m WHERE m.company_id=co.id AND m.status='open');") == 0,
              "no company has committed more than its cash");
        CHECK(scalar(c, "SELECT count(*) FROM payment_obligation o LEFT JOIN journal_entry e ON e.id=o.journal_entry_id "
                        "WHERE o.status='paid' AND (e.id IS NULL OR e.business_group<>'project:'||o.project_id);") == 0,
              "every paid instalment has a posted entry in its project group");
        CHECK(scalar(c, "SELECT count(*) FROM talent_contract k WHERE k.fee_minor<>(SELECT sum(amount_minor) FROM payment_obligation o "
                        "WHERE o.contract_id=k.id);") == 0,
              "instalments add up to each fee");
        CHECK(scalar(c, "SELECT count(*) FROM talent_contract k JOIN project_role r ON r.id=k.project_role_id WHERE r.project_id<>k.project_id;") == 0,
              "contracts belong to their project's roles");
        CHECK(scalar(c, "SELECT count(*) FROM talent_contract WHERE status='active' AND project_id IN(SELECT id FROM project WHERE stage IN('cancelled','release_ready','released','catalogue'));") == 0,
              "finished and cancelled projects hold no active contracts");
        CHECK(scalar(c, "SELECT count(*) FROM resource_reservation WHERE state='active' AND project_id IN(SELECT id FROM project WHERE stage IN('cancelled','release_ready','released','catalogue'));") == 0,
              "finished and cancelled projects hold no reservations");
        CHECK(scalar(c, "SELECT count(*) FROM commitment m JOIN project p ON p.id=m.project_id WHERE m.status='open' "
                        "AND p.stage IN('cancelled','release_ready','released','catalogue') AND m.source_key NOT LIKE 'campaign:%' AND m.source_key NOT LIKE 'rerelease:%';") == 0,
              "finished and cancelled projects hold no reserved cash");
        CHECK(scalar(c,
                  "SELECT count(*) FROM project p WHERE p.origin='career' AND p.stage IN('release_ready','released','catalogue') AND NOT ("
                  "EXISTS(SELECT 1 FROM movie m JOIN movie_version v ON v.movie_id=m.id WHERE m.project_id=p.id) AND "
                  "(SELECT count(*) FROM movie_credit mc JOIN movie m ON m.id=mc.movie_id WHERE m.project_id=p.id) >= 3 AND "
                  "(SELECT count(*) FROM quality_component qc JOIN quality_assessment qa ON qa.id=qc.assessment_id JOIN movie m ON m.id=qa.movie_id "
                  " WHERE m.project_id=p.id AND qa.visibility='hidden') >= CASE WHEN EXISTS(SELECT 1 FROM project_role r WHERE r.project_id=p.id AND r.role_kind='editor') THEN 7 ELSE 4 END AND "
                  "EXISTS(SELECT 1 FROM screening_report s JOIN movie m ON m.id=s.movie_id WHERE m.project_id=p.id));") == 0,
              "every finished film has a version, credits, hidden quality components and a screening report");
        CHECK(scalar(c, "SELECT count(*) FROM payment_obligation WHERE status='due' AND project_id IN(SELECT id FROM project WHERE stage IN('cancelled','release_ready','released','catalogue'));") == 0,
              "no fees left due on finished or cancelled projects");
        CHECK(scalar(c, "SELECT count(*) FROM pragma_foreign_key_check;") == 0, "foreign keys valid");
        return true;
    }

    // =====================================================================
    // Tests
    // =====================================================================

    bool st001_bootstrap(std::string& why)
    {
        const fs::path root = fresh_dir("st001");
        std::string uuid;
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Established), why));
            uuid = svc.open_uuid();
            SqliteConnection& c = svc.writer();
            CHECK(pc::latest_career_schema_version() == 31, "migration 031 is the latest");
            CHECK(scalar(c, "SELECT count(*) FROM rule_version WHERE id BETWEEN 7 AND 13 AND status='provisional';") == 7,
                  "seven provisional T3 rule versions");
            CHECK(scalar(c, "SELECT count(*) FROM company c JOIN company_role r ON r.company_id=c.id AND r.role='studio' WHERE c.is_player=0;") ==
                      scalar(c, "SELECT count(*) FROM studio_profile;"),
                  "every NPC studio has a profile");
            CHECK(scalar(c, "SELECT count(*) FROM studio_profile WHERE company_id=(SELECT player_company_id FROM career);") == 0,
                  "the player has no AI profile");
            CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE kind='industry.monthly_review' AND state='pending';") == 1,
                  "one pending industry review");
        }
        ac::CareerService again(root);
        std::string e;
        CHECK(again.open_career(uuid, &e), "reopen: " + e);
        CHECK(scalar(again.writer(), "SELECT count(*) FROM scheduled_event WHERE kind='industry.monthly_review' AND state='pending';") == 1,
              "reopen does not schedule a second review");
        CHECK(scalar(again.writer(), "SELECT count(*) FROM rule_version WHERE id BETWEEN 7 AND 13;") == 7, "rules not duplicated");
        return true;
    }

    bool st002_upgrade_t2_save(std::string& why)
    {
        // Build a save exactly as T2 wrote it (migrations 001-003 only), then open it with T3.
        const fs::path root = fresh_dir("st002");
        const std::string uuid = ac::CareerService::generate_uuid();
        fs::create_directories(root / uuid);
        {
            const ac::WorldBuildResult built = ac::build_career_world(setup(dc::WorldSize::Tiny, dc::CapitalTier::Established));
            CHECK(built.ok, "build: " + built.error);
            SqliteConnection c;
            CHECK(c.open(plat::utf8_from_path(root / uuid / "career.sqlite3")), "open db");
            std::string e;
            persistence::sqlite::apply_sqlite_configuration(c, persistence::sqlite::SqliteDatabaseConfig::delete_full(), nullptr, &e);
            std::vector<pc::Migration> t2(pc::career_migrations().begin(), pc::career_migrations().begin() + 3);
            CHECK(pc::migrate_career_database(c, t2, std::string(), nullptr, &e), "migrate to 3: " + e);
            CHECK(older_saves::write_world_without_rates(c, built.world, uuid, "2026-12-16T00:00:00Z", &e), "write T2 world: " + e);
            CHECK(scalar(c, "SELECT count(*) FROM sqlite_master WHERE name='studio_profile';") == 0, "T2 save has no T3 tables");
        }
        ac::CareerService svc(root);
        std::string e;
        CHECK(svc.open_career(uuid, &e), "open T2 save with T3: " + e);
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "PRAGMA user_version;") == 31, "upgraded to schema 31");
        CHECK(scalar(c, "SELECT count(*) FROM studio_profile;") > 0, "profiles added");
        CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE kind='industry.monthly_review' AND state='pending';") == 1,
              "industry review scheduled");
        bool backup = false;
        for (const auto& entry : fs::directory_iterator(root / uuid / "backups"))
        {
            backup = backup || entry.path().filename().string().rfind("pre_migration_", 0) == 0;
        }
        CHECK(backup, "pre-migration backup kept");
        REQUIRE(advance_days(svc, 62, why));
        REQUIRE(check_invariants(c, why));
        return true;
    }

    bool st003_player_makes_a_movie(std::string& why)
    {
        ac::CareerService svc(fresh_dir("st003"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        const pc::CareerState st = state_of(svc);
        const std::string cur = text_scalar(c, "SELECT operating_currency FROM company WHERE id=" + n(st.player_company_id) + ";");
        std::int64_t cash0 = 0;
        pc::cash_balance(c, st.player_company_id, cur, cash0, nullptr);

        const std::int64_t project = create_project(svc, "The Quiet Harbour", "drama", "micro", why);
        REQUIRE(project != 0);
        CHECK(stage_of(c, project) == "development", "new project in development");
        CHECK(scalar(c, "SELECT count(*) FROM project_role WHERE project_id=" + n(project) + ";") == 9, "nine roles");
        const ac::CommandResult early = studio(svc, ac::StudioAction::Greenlight, project_args(project));
        CHECK(!early.ok && early.error_code == "invalid_stage", "cannot greenlight without a team and script");

        REQUIRE(staff_core(svc, project, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
        CHECK(scalar(c, "SELECT count(*) FROM payment_obligation WHERE project_id=" + n(project) + " AND status='paid' AND milestone='signing';") == 3,
              "signing instalments paid");
        REQUIRE(produce(svc, project, why));

        const std::int64_t movie = scalar(c, "SELECT id FROM movie WHERE project_id=" + n(project) + ";");
        CHECK(movie > 0, "movie record persisted");
        CHECK(scalar(c, "SELECT count(*) FROM movie_credit WHERE movie_id=" + n(movie) + ";") == 3, "three credits");
        CHECK(scalar(c, "SELECT count(*) FROM movie_version WHERE movie_id=" + n(movie) + " AND state='approved';") == 1, "approved version");
        CHECK(scalar(c, "SELECT count(*) FROM production_task WHERE project_id=" + n(project) + " AND state='done';") == 3, "three stages done");
        CHECK(scalar(c, "SELECT count(*) FROM talent_contract WHERE project_id=" + n(project) + " AND status='completed';") == 3, "contracts completed");
        CHECK(scalar(c, "SELECT count(*) FROM payment_obligation WHERE project_id=" + n(project) + " AND status<>'paid';") == 0, "all fees paid");

        // Every unit of money that left the studio is traceable to this project.
        std::int64_t cash1 = 0;
        pc::cash_balance(c, st.player_company_id, cur, cash1, nullptr);
        const std::int64_t project_spend = scalar(c,
            "SELECT COALESCE(sum(l.credit_minor),0) FROM journal_line l JOIN journal_entry e ON e.id=l.entry_id JOIN account a ON a.id=l.account_id "
            "WHERE a.code='1000' AND e.business_group='project:" + n(project) + "';");
        const std::int64_t offices = scalar(c, // T7.2: offices and staff, every month
            "SELECT COALESCE(sum(l.credit_minor),0) FROM journal_line l JOIN journal_entry e ON e.id=l.entry_id JOIN account a ON a.id=l.account_id "
            "WHERE a.code='1000' AND e.business_group='money:" + n(st.player_company_id) + "';");
        CHECK(project_spend > 0 && offices > 0 && cash0 - cash1 == project_spend + offices, "cash spent equals the project's ledger spend and the cost of offices and staff");
        const std::int64_t fees = scalar(c, "SELECT sum(fee_minor) FROM talent_contract WHERE project_id=" + n(project) + ";");
        const std::int64_t prod = scalar(c, "SELECT sum(spent_minor) FROM production_task WHERE project_id=" + n(project) + ";");
        CHECK(project_spend == fees + prod, "spend = fees " + n(fees) + " + production " + n(prod) + " (got " + n(project_spend) + ")");
        CHECK(scalar(c, "SELECT count(*) FROM commitment WHERE project_id=" + n(project) + " AND status='open';") == 0, "no reserved cash left");
        CHECK(scalar(c, "SELECT count(*) FROM inbox_item WHERE kind='movie_completed';") == 1, "player told the film is finished");
        REQUIRE(check_invariants(c, why));
        return true;
    }

    bool st004_npc_parity(std::string& why)
    {
        ac::CareerService svc(fresh_dir("st004"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t player = state_of(svc).player_company_id;
        const std::int64_t npc = scalar(c, "SELECT min(company_id) FROM studio_profile;");
        const std::int64_t distributor = scalar(c, "SELECT min(company_id) FROM company_role WHERE role='distributor';");

        ac::StudioArgs mine;
        mine.title = "Paper Lanterns";
        mine.genre = "drama";
        mine.budget_tier = "micro";
        const ac::OpResult p_player = svc.apply_studio_as(player, ac::StudioAction::CreateProject, mine);
        const ac::OpResult p_npc = svc.apply_studio_as(npc, ac::StudioAction::CreateProject, mine);
        CHECK(p_player.ok && p_npc.ok, "both studios can create projects");

        // The same invalid requests are rejected the same way for both, whichever studio asks.
        struct Case
        {
            const char* what;
            ac::StudioAction action;
            std::function<ac::StudioArgs(std::int64_t own, std::int64_t other)> args;
            const char* code;
        };
        const std::int64_t director = free_person(c, "director");
        const std::int64_t actor_only = scalar(c, "SELECT min(person_id) FROM person_profession f WHERE profession='actor' AND NOT EXISTS("
                                                  "SELECT 1 FROM person_profession g WHERE g.person_id=f.person_id AND g.profession='director');");
        const std::vector<Case> cases = {
            {"greenlight without team", ac::StudioAction::Greenlight, [](std::int64_t own, std::int64_t) { return project_args(own); }, "invalid_stage"},
            {"act on another studio's project", ac::StudioAction::Greenlight, [](std::int64_t, std::int64_t other) { return project_args(other); }, "not_owner"},
            {"unknown genre", ac::StudioAction::CreateProject, [](std::int64_t, std::int64_t) { ac::StudioArgs a; a.title = "X"; a.genre = "opera"; a.budget_tier = "low"; return a; }, "invalid_command"},
            {"fee beyond available cash", ac::StudioAction::MakeOffer,
             [&](std::int64_t own, std::int64_t) { ac::StudioArgs a; a.role_id = role_of(c, own, "director", 1); a.person_id = director; a.amount_minor = 9'000'000'000'000LL; return a; },
             "insufficient_funds"},
            {"actor offered a director role", ac::StudioAction::MakeOffer,
             [&](std::int64_t own, std::int64_t) { ac::StudioArgs a; a.role_id = role_of(c, own, "director", 1); a.person_id = actor_only; a.amount_minor = 100000; return a; },
             "invalid_command"},
            {"trailer before the film exists", ac::StudioAction::ReleaseTrailer, [](std::int64_t own, std::int64_t) { return project_args(own); }, "invalid_stage"},
            {"resume a project that is not suspended", ac::StudioAction::ResumeProject, [](std::int64_t own, std::int64_t) { return project_args(own); }, "invalid_stage"},
        };
        for (const Case& k : cases)
        {
            const std::uint64_t before = fingerprint_of(svc);
            const ac::OpResult a = svc.apply_studio_as(player, k.action, k.args(p_player.entity_id, p_npc.entity_id));
            const ac::OpResult b = svc.apply_studio_as(npc, k.action, k.args(p_npc.entity_id, p_player.entity_id));
            CHECK(!a.ok && !b.ok, std::string(k.what) + ": both rejected");
            CHECK(a.code == k.code && b.code == k.code, std::string(k.what) + ": player " + a.code + ", npc " + b.code + ", expected " + k.code);
            CHECK(fingerprint_of(svc) == before, std::string(k.what) + ": rejection changed nothing");
        }
        const ac::OpResult not_studio = svc.apply_studio_as(distributor, ac::StudioAction::CreateProject, mine);
        CHECK(!not_studio.ok && not_studio.code == "not_owner", "a distributor cannot develop films");

        // The player's own command path gives the same answer as the direct path.
        const ac::CommandResult via_command = studio(svc, ac::StudioAction::Greenlight, project_args(p_npc.entity_id));
        CHECK(!via_command.ok && via_command.error_code == "not_owner", "player command cannot touch an NPC project");
        return true;
    }

    bool st005_npc_studios_finish_movies(std::string& why)
    {
        ac::CareerService svc(fresh_dir("st005"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        for (int month = 0; month < 24; ++month)
        {
            REQUIRE(advance_days(svc, 30, why));
            if (month % 6 == 5) REQUIRE(check_invariants(c, why));
        }
        const std::int64_t finished = scalar(c,
            "SELECT count(*) FROM project p JOIN company co ON co.id=p.lead_company_id WHERE co.is_player=0 AND p.origin='career' AND p.stage IN('release_ready','released','catalogue');");
        const std::int64_t studios = scalar(c,
            "SELECT count(DISTINCT p.lead_company_id) FROM project p JOIN company co ON co.id=p.lead_company_id WHERE co.is_player=0 AND p.origin='career' AND p.stage IN('release_ready','released','catalogue');");
        std::printf("       NPC films finished in 2 years: %lld by %lld studios; in production %lld; cancelled %lld; pitches %lld; incidents %lld\n",
                    static_cast<long long>(finished), static_cast<long long>(studios),
                    static_cast<long long>(scalar(c, "SELECT count(*) FROM project WHERE origin='career' AND stage IN('preproduction','shooting','postproduction');")),
                    static_cast<long long>(scalar(c, "SELECT count(*) FROM project WHERE origin='career' AND stage='cancelled';")),
                    static_cast<long long>(scalar(c, "SELECT count(*) FROM project_pitch;")),
                    static_cast<long long>(scalar(c, "SELECT count(*) FROM production_incident;")));
        std::printf("       NPC cancellations: %lld in development, %lld after greenlight\n",
                    static_cast<long long>(scalar(c, "SELECT count(*) FROM project p JOIN project_plan l ON l.project_id=p.id WHERE p.stage='cancelled' AND l.greenlit_at IS NULL;")),
                    static_cast<long long>(scalar(c, "SELECT count(*) FROM project p JOIN project_plan l ON l.project_id=p.id WHERE p.stage='cancelled' AND l.greenlit_at IS NOT NULL;")));
        std::printf("       offers: %lld accepted, %lld rejected, %lld withdrawn, %lld pending\n",
                    static_cast<long long>(scalar(c, "SELECT count(*) FROM talent_offer WHERE status='accepted';")),
                    static_cast<long long>(scalar(c, "SELECT count(*) FROM talent_offer WHERE status='rejected';")),
                    static_cast<long long>(scalar(c, "SELECT count(*) FROM talent_offer WHERE status='withdrawn';")),
                    static_cast<long long>(scalar(c, "SELECT count(*) FROM talent_offer WHERE status='pending';")));
        CHECK(finished >= 3 && studios >= 2, "several NPC studios finished films on their own");
        CHECK(scalar(c, "SELECT count(*) FROM campaign WHERE kind='campaign' AND company_id<>(SELECT player_company_id FROM career);") > 0,
              "NPC studios market their films");
        // NPC studios never touch the player's data.
        CHECK(scalar(c, "SELECT count(*) FROM project WHERE lead_company_id=(SELECT player_company_id FROM career);") == 0,
              "NPCs did not create player projects");
        REQUIRE(check_invariants(c, why));
        return true;
    }

    bool st006_insufficient_funds(std::string& why)
    {
        ac::CareerService svc(fresh_dir("st006"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Indie), why));
        SqliteConnection& c = svc.writer();
        const pc::CareerState st = state_of(svc);
        const std::string cur = text_scalar(c, "SELECT operating_currency FROM company WHERE id=" + n(st.player_company_id) + ";");
        // Indie capital (2.25 million tickets) cannot carry a tentpole (13.5 million tickets).
        const std::int64_t project = create_project(svc, "Skyward Engine", "science_fiction", "tentpole", why);
        REQUIRE(project != 0);
        REQUIRE(staff_core(svc, project, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
        for (int i = 0; i < 20 && scalar(c, "SELECT count(*) FROM script_revision WHERE project_id=" + n(project) + ";") == 0; ++i)
        {
            REQUIRE(advance_days(svc, 7, why));
        }
        std::int64_t available0 = 0;
        pc::available_cash(c, st.player_company_id, cur, available0, nullptr);
        const std::uint64_t before = fingerprint_of(svc);
        const ac::CommandResult r = studio(svc, ac::StudioAction::Greenlight, project_args(project));
        CHECK(!r.ok && r.error_code == "insufficient_funds", "greenlight beyond available cash rejected (" + r.error_code + ")");
        CHECK(r.error.find("The film needs ") == 0 && r.error.find("free to spend") != std::string::npos, "it says what is missing: " + r.error);
        CHECK(fingerprint_of(svc) == before, "rejected greenlight changed nothing");
        std::int64_t available1 = 0;
        pc::available_cash(c, st.player_company_id, cur, available1, nullptr);
        CHECK(available0 == available1 && available1 >= 0, "available cash untouched and never negative");

        // Commitments count: a fee the studio can pay in cash but has already reserved is refused.
        const std::int64_t project2 = create_project(svc, "Small Hours", "drama", "micro", why);
        REQUIRE(project2 != 0);
        ac::StudioArgs a;
        a.role_id = role_of(c, project2, "writer", 1); // in a tiny world every director can be taken
        a.person_id = free_person(c, "writer");
        a.amount_minor = available1 + 1;
        const ac::CommandResult big = studio(svc, ac::StudioAction::MakeOffer, a);
        CHECK(!big.ok && big.error_code == "insufficient_funds", "offer above available cash rejected");
        REQUIRE(check_invariants(c, why));
        return true;
    }

    bool st007_conflicting_commitments(std::string& why)
    {
        ac::CareerService svc(fresh_dir("st007"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t player = state_of(svc).player_company_id;
        const std::int64_t npc = scalar(c, "SELECT min(company_id) FROM studio_profile;");
        const std::int64_t a = create_project(svc, "North Line", "thriller", "low", why);
        const std::int64_t b = create_project(svc, "South Line", "thriller", "low", why);
        REQUIRE(a != 0 && b != 0);
        const std::int64_t director = free_person(c, "director");
        CHECK(offer(svc, a, "director", 1, director).ok, "first offer");
        REQUIRE(advance_days(svc, 8, why));
        CHECK(scalar(c, "SELECT count(*) FROM talent_contract WHERE person_id=" + n(director) + " AND status='active';") == 1, "director signed");

        // Nobody works on two films at once: the other one is asked to wait, for the player and for an NPC alike (ADR 0039).
        const std::int64_t busy_until = scalar(c, "SELECT ends_at FROM resource_reservation WHERE person_id=" + n(director) + " AND state='active';");
        const ac::CommandResult again = offer(svc, b, "director", 1, director);
        CHECK(again.ok && scalar(c, "SELECT window_start FROM talent_offer WHERE id=" + n(again.entity_id) + ";") >= busy_until, "asked for the days after the first film (" + again.error_code + ")");
        ac::StudioArgs back;
        back.offer_id = again.entity_id;
        CHECK(studio(svc, ac::StudioAction::WithdrawOffer, back).ok, "withdrawn");
        ac::StudioArgs np;
        np.title = "East Line";
        np.genre = "thriller";
        np.budget_tier = "low";
        const ac::OpResult npc_project = svc.apply_studio_as(npc, ac::StudioAction::CreateProject, np);
        CHECK(npc_project.ok, "npc project");
        ac::StudioArgs no;
        no.role_id = role_of(c, npc_project.entity_id, "director", 1);
        no.person_id = director;
        no.amount_minor = quote(svc, director, npc, "director") * 2;
        const ac::OpResult npc_offer = svc.apply_studio_as(npc, ac::StudioAction::MakeOffer, no);
        CHECK(npc_offer.ok && scalar(c, "SELECT window_start FROM talent_offer WHERE id=" + n(npc_offer.entity_id) + ";") >= busy_until, "NPC cannot double-book either (" + npc_offer.code + ")");
        back.offer_id = npc_offer.entity_id;
        CHECK(svc.apply_studio_as(npc, ac::StudioAction::WithdrawOffer, back).ok, "withdrawn too");
        // Booked for more than a year: no film waits that long.
        const std::string stretch = "UPDATE resource_reservation SET ends_at=";
        CHECK(c.execute((stretch + n(state_of(svc).current_minute + 500 * kDay) + " WHERE person_id=" + n(director) + ";").c_str()), "fixture: a very long booking");
        const ac::CommandResult never = offer(svc, b, "director", 1, director);
        CHECK(!never.ok && never.error_code == "schedule_conflict", "a year is the limit (" + never.error_code + ")");
        CHECK(c.execute((stretch + n(busy_until) + " WHERE person_id=" + n(director) + ";").c_str()), "fixture: as before");

        // Two studios court one free actor for overlapping dates: whoever answers first wins, the other is declined.
        // The rival has written its part for a woman or for a man: only they can be asked (T7.11).
        no.role_id = role_of(c, npc_project.entity_id, "lead_actor", 1);
        const std::string written = text_scalar(c, "SELECT COALESCE(part_gender,'') FROM project_role WHERE id=" + n(no.role_id) + ";");
        std::int64_t actor = 0, other = 0;
        for (int skip = 0; skip < 40 && (actor == 0 || other == 0); ++skip)
        {
            const std::int64_t who = free_person(c, "actor", skip);
            if (who <= 0) break;
            const bool fits = written.empty() || text_scalar(c, "SELECT gender FROM person WHERE id=" + n(who) + ";") == written;
            std::int64_t& place = fits ? actor : other;
            if (place == 0) place = who;
        }
        CHECK(actor > 0 && !written.empty() && other > 0, "an actor for the part, and one it is not for");
        no.person_id = other;
        no.amount_minor = quote(svc, other, npc, "lead_actor") * 2;
        CHECK(!svc.apply_studio_as(npc, ac::StudioAction::MakeOffer, no).ok, "a rival cannot ask everybody either");
        CHECK(offer(svc, a, "lead_actor", 1, actor).ok, "player offers the lead");
        no.person_id = actor;
        no.amount_minor = quote(svc, actor, npc, "lead_actor") * 2;
        const ac::OpResult rival = svc.apply_studio_as(npc, ac::StudioAction::MakeOffer, no);
        CHECK(rival.ok, "rival offer accepted for consideration: " + rival.message);
        REQUIRE(advance_days(svc, 8, why));
        const std::int64_t signed_n = scalar(c, "SELECT count(*) FROM talent_contract WHERE person_id=" + n(actor) + " AND status='active';");
        const std::int64_t declined = scalar(c, "SELECT count(*) FROM talent_offer WHERE person_id=" + n(actor) +
                                                    " AND status='declined' AND response_reason='schedule_conflict';");
        CHECK(signed_n == 1 && declined == 1, "exactly one booking (signed " + n(signed_n) + ", declined " + n(declined) + ")");
        REQUIRE(check_invariants(c, why));
        (void)player;
        return true;
    }

    bool st008_replay_determinism(std::string& why)
    {
        auto run = [&](const std::string& dir, bool day_steps, std::uint64_t& out) -> bool
        {
            ac::CareerService svc(fresh_dir(dir));
            REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Established, 77U), why));
            SqliteConnection& c = svc.writer();
            const std::int64_t project = create_project(svc, "Glass Orchard", "romance", "low", why);
            REQUIRE(project != 0);
            CHECK(offer(svc, project, "director", 1, free_person(c, "director")).ok, "offer director");
            CHECK(offer(svc, project, "writer", 1, free_person(c, "writer")).ok, "offer writer");
            CHECK(offer(svc, project, "lead_actor", 1, free_person(c, "actor")).ok, "offer lead");
            const std::int64_t end = state_of(svc).current_minute + 200 * kDay;
            if (day_steps)
            {
                while (state_of(svc).current_minute < end) REQUIRE(advance_days(svc, 1, why));
            }
            else
            {
                REQUIRE(advance_to(svc, end, why));
            }
            out = fingerprint_of(svc);
            return true;
        };
        std::uint64_t a = 0, b = 0, d = 0;
        REQUIRE(run("st008a", false, a));
        REQUIRE(run("st008b", false, b));
        REQUIRE(run("st008c", true, d));
        CHECK(a != 0ULL && a == b, "same seed and commands give the same world");
        CHECK(a == d, "day-by-day and one jump give the same world");
        return true;
    }

    bool st009_quality_model(std::string& why)
    {
        // Pure model: a cheap film with a great team beats an expensive film with a weak one.
        ac::QualityInputs cheap;
        cheap.screenplay = 9000;
        cheap.director_craft = 9000;
        cheap.director_reliability = 9000;
        cheap.lead_weighted_sum = 2 * 9000;
        cheap.lead_weight = 2;
        cheap.budget_minor = 20'000;
        cheap.genre_norm_minor = 150'000;
        ac::QualityInputs costly = cheap;
        costly.screenplay = 1500;
        costly.director_craft = 1500;
        costly.director_reliability = 1500;
        costly.lead_weighted_sum = 2 * 1500;
        costly.budget_minor = 900'000;
        const ac::QualityResult q1 = ac::compute_quality(cheap);
        const ac::QualityResult q2 = ac::compute_quality(costly);
        CHECK(q1.overall > 7000 && q2.overall < 3500, "great-team micro film " + n(q1.overall) + " vs weak-team tentpole " + n(q2.overall));
        CHECK(q2.technical > q1.technical, "budget shows up in technical quality only");
        ac::QualityInputs huge = costly;
        huge.budget_minor = 900'000'000'000'000'000LL;
        CHECK(ac::compute_quality(huge).overall - q2.overall < 1000, "money saturates: no budget buys a good film");
        ac::QualityInputs troubled = cheap;
        troubled.incidents = 3;
        CHECK(ac::compute_quality(troubled).overall == q1.overall - 450, "each incident costs 150 points");

        // In play: the same contrast through the full development and production path.
        ac::CareerService svc(fresh_dir("st009"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t low = create_project(svc, "Kitchen Table", "drama", "micro", why);
        const std::int64_t high = create_project(svc, "Iron Armada", "drama", "tentpole", why);
        REQUIRE(low != 0 && high != 0);
        const std::int64_t d1 = free_person(c, "director"), w1 = free_person(c, "writer"), a1 = free_person(c, "actor");
        const std::int64_t d2 = free_person(c, "director", 1), w2 = free_person(c, "writer", 1), a2 = free_person(c, "actor", 1);
        CHECK(set_talent(c, d1, 9500, 5000, 9800) && set_talent(c, w1, 9500, 5000, 9000) && set_talent(c, a1, 9500, 9500, 9000), "great team");
        CHECK(set_talent(c, d2, 1000, 1000, 9800) && set_talent(c, w2, 1000, 1000, 9000) && set_talent(c, a2, 1000, 1000, 9000), "weak team");
        REQUIRE(staff_core(svc, low, d1, w1, a1, why));
        REQUIRE(staff_core(svc, high, d2, w2, a2, why));
        REQUIRE(produce(svc, low, why));
        REQUIRE(produce(svc, high, why));
        const std::string q = "SELECT qa.overall_score FROM quality_assessment qa JOIN movie m ON m.id=qa.movie_id WHERE m.project_id=";
        const std::string t = "SELECT qc.score FROM quality_component qc JOIN quality_assessment qa ON qa.id=qc.assessment_id JOIN movie m ON m.id=qa.movie_id "
                              "WHERE qc.component='technical' AND m.project_id=";
        const std::int64_t s_low = scalar(c, q + n(low) + ";"), s_high = scalar(c, q + n(high) + ";");
        std::printf("       low-budget/high-quality %lld vs high-budget/low-quality %lld\n", static_cast<long long>(s_low),
                    static_cast<long long>(s_high));
        CHECK(s_low > 6500 && s_high < 4000, "low-budget great film " + n(s_low) + ", high-budget weak film " + n(s_high));
        CHECK(scalar(c, t + n(high) + ";") > scalar(c, t + n(low) + ";"), "the big budget still bought better technical work");
        CHECK(text_scalar(c, "SELECT visibility FROM quality_assessment qa JOIN movie m ON m.id=qa.movie_id WHERE m.project_id=" + n(low) + ";") == "hidden",
              "true quality stays hidden");
        const std::int64_t band_low = scalar(c, "SELECT estimate_low FROM screening_report s JOIN movie m ON m.id=s.movie_id WHERE m.project_id=" + n(low) + ";");
        const std::int64_t band_high = scalar(c, "SELECT estimate_high FROM screening_report s JOIN movie m ON m.id=s.movie_id WHERE m.project_id=" + n(low) + ";");
        CHECK(band_high - band_low <= 2 * ac::kScreeningHalfWidth && band_high >= s_low - 1500 && band_low <= s_low + 1500,
              "the owner sees an honest estimate band, not the score");
        REQUIRE(check_invariants(c, why));
        return true;
    }

    bool st010_cancel_and_pay_or_play(std::string& why)
    {
        ac::CareerService svc(fresh_dir("st010"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const pc::CareerState st = state_of(svc);
        const std::string cur = text_scalar(c, "SELECT operating_currency FROM company WHERE id=" + n(st.player_company_id) + ";");

        // Cancelled in development: unpaid instalments lapse, reservations and reserved cash return.
        const std::int64_t early = create_project(svc, "Paper Moon Road", "comedy", "low", why);
        REQUIRE(early != 0);
        REQUIRE(staff_core(svc, early, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
        std::int64_t avail_before = 0, cash_before = 0;
        pc::available_cash(c, st.player_company_id, cur, avail_before, nullptr);
        pc::cash_balance(c, st.player_company_id, cur, cash_before, nullptr);
        const ac::CommandResult r1 = studio(svc, ac::StudioAction::CancelProject, project_args(early));
        CHECK(r1.ok, "cancel in development: " + r1.error);
        std::int64_t avail_after = 0, cash_after = 0;
        pc::available_cash(c, st.player_company_id, cur, avail_after, nullptr);
        pc::cash_balance(c, st.player_company_id, cur, cash_after, nullptr);
        CHECK(cash_after == cash_before, "no money moves when cancelling before shooting");
        CHECK(avail_after == cash_after && avail_after > avail_before, "reserved fees released");
        CHECK(scalar(c, "SELECT count(*) FROM payment_obligation WHERE project_id=" + n(early) + " AND status='cancelled';") == 6,
              "the six unpaid instalments lapsed");
        CHECK(stage_of(c, early) == "cancelled", "stage cancelled");
        const ac::CommandResult twice = studio(svc, ac::StudioAction::CancelProject, project_args(early));
        CHECK(!twice.ok && twice.error_code == "invalid_stage", "cannot cancel twice");

        // Cancelled while shooting: the cast is paid in full.
        const std::int64_t late = create_project(svc, "Lighthouse Keepers", "drama", "micro", why);
        REQUIRE(late != 0);
        REQUIRE(staff_core(svc, late, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
        for (int i = 0; i < 80 && stage_of(c, late) != "shooting"; ++i)
        {
            const bool script = scalar(c, "SELECT count(*) FROM script_revision WHERE project_id=" + n(late) + ";") > 0;
            if (stage_of(c, late) == "development" && script) CHECK(studio(svc, ac::StudioAction::Greenlight, project_args(late)).ok, "greenlight");
            REQUIRE(advance_days(svc, 3, why));
        }
        CHECK(stage_of(c, late) == "shooting", "reached shooting");
        const std::int64_t due = scalar(c, "SELECT COALESCE(sum(amount_minor),0) FROM payment_obligation WHERE project_id=" + n(late) + " AND status='due';");
        pc::cash_balance(c, st.player_company_id, cur, cash_before, nullptr);
        const ac::CommandResult r2 = studio(svc, ac::StudioAction::CancelProject, project_args(late));
        CHECK(r2.ok, "cancel while shooting: " + r2.error);
        pc::cash_balance(c, st.player_company_id, cur, cash_after, nullptr);
        CHECK(due > 0 && cash_before - cash_after == due, "pay-or-play settled the remaining " + n(due));
        CHECK(scalar(c, "SELECT count(*) FROM payment_obligation WHERE project_id=" + n(late) + " AND status<>'paid';") == 0, "every fee paid");
        CHECK(scalar(c, "SELECT count(*) FROM movie WHERE project_id=" + n(late) + ";") == 0, "no movie from a cancelled production");
        REQUIRE(advance_days(svc, 120, why));
        CHECK(stage_of(c, late) == "cancelled", "stale stage events do nothing after cancellation");
        REQUIRE(check_invariants(c, why));
        return true;
    }

    bool st011_failed_production_suspends(std::string& why)
    {
        ac::CareerService svc(fresh_dir("st011"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Indie), why));
        SqliteConnection& c = svc.writer();
        const pc::CareerState st = state_of(svc);
        const std::string cur = text_scalar(c, "SELECT operating_currency FROM company WHERE id=" + n(st.player_company_id) + ";");
        const std::int64_t project = create_project(svc, "Ember Falls", "drama", "micro", why);
        REQUIRE(project != 0);
        REQUIRE(staff_core(svc, project, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
        for (int i = 0; i < 80 && stage_of(c, project) == "development"; ++i)
        {
            const bool script = scalar(c, "SELECT count(*) FROM script_revision WHERE project_id=" + n(project) + ";") > 0;
            if (script) CHECK(studio(svc, ac::StudioAction::Greenlight, project_args(project)).ok, "greenlight");
            else REQUIRE(advance_days(svc, 3, why));
        }
        CHECK(stage_of(c, project) == "preproduction", "in pre-production");

        // Tie up every free unit of cash in an announced campaign, then hit the stage with a large overrun.
        CHECK(studio(svc, ac::StudioAction::Announce, project_args(project)).ok, "announce");
        std::int64_t available = 0;
        pc::available_cash(c, st.player_company_id, cur, available, nullptr);
        ac::StudioArgs camp = project_args(project);
        camp.market_id = scalar(c, "SELECT home_market_id FROM company WHERE id=" + n(st.player_company_id) + ";");
        camp.amount_minor = available;
        camp.weeks = 12;
        CHECK(studio(svc, ac::StudioAction::StartCampaign, camp).ok, "campaign commits the free cash");
        const std::int64_t task = scalar(c, "SELECT id FROM production_task WHERE project_id=" + n(project) + " AND state='active';");
        const std::int64_t contingency = scalar(c, "SELECT contingency_minor FROM project_plan WHERE project_id=" + n(project) + ";");
        ac::IncidentOutcome outcome = ac::IncidentOutcome::Continue;
        const ac::OpResult hit = svc.with_studio_context("test.incident", [&](ac::StudioContext& ctx)
        {
            std::string e;
            if (!ac::apply_production_incident(ctx, task, 5, contingency + 1000, outcome, &e)) return ac::OpResult::error("failed", e);
            return ac::OpResult::success(task);
        });
        CHECK(hit.ok && outcome == ac::IncidentOutcome::Suspended, "unaffordable overrun suspends production: " + hit.message);
        CHECK(stage_of(c, project) == "suspended", "stage suspended");
        const ac::CommandResult no = studio(svc, ac::StudioAction::ResumeProject, project_args(project));
        CHECK(!no.ok && no.error_code == "insufficient_funds", "resume refused while cash is committed");
        REQUIRE(advance_days(svc, 30, why));
        CHECK(stage_of(c, project) == "suspended", "time passing does not restart a suspended production");

        // Free the cash (cancel the campaign's remaining weeks via project cancellation would end the film), so cancel instead.
        const ac::CommandResult cancel = studio(svc, ac::StudioAction::CancelProject, project_args(project));
        CHECK(cancel.ok, "a failed production can be cancelled: " + cancel.error);
        CHECK(scalar(c, "SELECT count(*) FROM campaign WHERE project_id=" + n(project) + " AND status='active';") == 0, "its campaign stops");
        REQUIRE(check_invariants(c, why));
        return true;
    }

    bool st012_delay_or_overtime(std::string& why)
    {
        ac::CareerService svc(fresh_dir("st012"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t project = create_project(svc, "Tidewater", "drama", "micro", why);
        REQUIRE(project != 0);
        const std::int64_t director = free_person(c, "director");
        REQUIRE(staff_core(svc, project, director, free_person(c, "writer"), free_person(c, "actor"), why));
        for (int i = 0; i < 80 && stage_of(c, project) == "development"; ++i)
        {
            const bool script = scalar(c, "SELECT count(*) FROM script_revision WHERE project_id=" + n(project) + ";") > 0;
            if (script) CHECK(studio(svc, ac::StudioAction::Greenlight, project_args(project)).ok, "greenlight");
            else REQUIRE(advance_days(svc, 3, why));
        }
        const std::int64_t task = scalar(c, "SELECT id FROM production_task WHERE project_id=" + n(project) + " AND state='active';");
        const std::int64_t end0 = scalar(c, "SELECT ends_at FROM resource_reservation r JOIN talent_contract k ON k.id=r.contract_id "
                                            "WHERE k.person_id=" + n(director) + " AND k.project_id=" + n(project) + ";");
        auto incident = [&](std::int64_t days_late, ac::IncidentOutcome& outcome) -> bool
        {
            const ac::OpResult r = svc.with_studio_context("test.incident", [&](ac::StudioContext& ctx)
            {
                std::string e;
                if (!ac::apply_production_incident(ctx, task, days_late, 1000, outcome, &e)) return ac::OpResult::error("failed", e);
                return ac::OpResult::success(task);
            });
            CHECK(r.ok, "incident: " + r.message);
            return true;
        };
        ac::IncidentOutcome o1 = ac::IncidentOutcome::Continue;
        REQUIRE(incident(4, o1));
        const std::int64_t end1 = scalar(c, "SELECT ends_at FROM resource_reservation r JOIN talent_contract k ON k.id=r.contract_id "
                                            "WHERE k.person_id=" + n(director) + " AND k.project_id=" + n(project) + ";");
        CHECK(o1 == ac::IncidentOutcome::Delayed && end1 == end0 + 4 * kDay, "a free schedule absorbs the delay");

        // Book the director elsewhere right after this production: the next delay cannot stretch, so it becomes overtime.
        const std::int64_t other = scalar(c, "SELECT min(id) FROM project WHERE origin='generated_history';");
        CHECK(c.execute(("INSERT INTO talent_offer(project_role_id,person_id,company_id,fee_minor,currency_code,window_start,window_end,status,created_at) "
                         "SELECT r.id," + n(director) + ",co.id,1000,co.operating_currency," + n(end1) + "," + n(end1 + 30 * kDay) +
                         ",'accepted',0 FROM project_role r JOIN project p ON p.id=r.project_id JOIN company co ON co.id=p.lead_company_id "
                         "WHERE r.project_id=" + n(project) + " AND r.role_kind='supporting_actor' AND r.billing_order=2;").c_str()),
              "fixture offer");
        const std::int64_t offer_id = scalar(c, "SELECT max(id) FROM talent_offer;");
        CHECK(c.execute(("INSERT INTO talent_contract(offer_id,project_id,project_role_id,person_id,company_id,fee_minor,currency_code,signed_at,status,terms_version) "
                         "SELECT o.id,r.project_id,r.id,o.person_id,o.company_id,1000,o.currency_code,0,'active','fixture' FROM talent_offer o "
                         "JOIN project_role r ON r.id=o.project_role_id WHERE o.id=" + n(offer_id) + ";").c_str()),
              "fixture contract");
        CHECK(c.execute(("INSERT INTO resource_reservation(person_id,project_id,contract_id,starts_at,ends_at,exclusive,state) VALUES(" +
                         n(director) + "," + n(other) + "," + n(scalar(c, "SELECT max(id) FROM talent_contract;")) + "," + n(end1) + "," +
                         n(end1 + 30 * kDay) + ",1,'active');").c_str()),
              "fixture reservation on another project");
        ac::IncidentOutcome o2 = ac::IncidentOutcome::Continue;
        REQUIRE(incident(6, o2));
        CHECK(o2 == ac::IncidentOutcome::Continue, "clashing delay becomes paid overtime");
        CHECK(text_scalar(c, "SELECT kind FROM production_incident ORDER BY id DESC LIMIT 1;") == "overtime", "recorded as overtime");
        CHECK(scalar(c, "SELECT count(*) FROM resource_reservation a JOIN resource_reservation b ON a.person_id=b.person_id AND a.id<b.id "
                        "WHERE a.state='active' AND b.state='active' AND a.starts_at<b.ends_at AND b.starts_at<a.ends_at AND a.exclusive=1 AND b.exclusive=1;") == 0,
              "still no overlapping reservations");
        return true;
    }

    bool st013_marketing(std::string& why)
    {
        ac::CareerService svc(fresh_dir("st013"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const pc::CareerState st = state_of(svc);
        const std::int64_t home = scalar(c, "SELECT home_market_id FROM company WHERE id=" + n(st.player_company_id) + ";");
        const std::int64_t project = create_project(svc, "Velvet Static", "musical", "micro", why);
        REQUIRE(project != 0);
        ac::StudioArgs camp = project_args(project);
        camp.market_id = home;
        camp.amount_minor = 400000;
        camp.weeks = 4;
        const ac::CommandResult before = studio(svc, ac::StudioAction::StartCampaign, camp);
        CHECK(!before.ok && before.error_code == "invalid_stage", "no campaign before the announcement");
        CHECK(studio(svc, ac::StudioAction::Announce, project_args(project)).ok, "announce");
        CHECK(!studio(svc, ac::StudioAction::Announce, project_args(project)).ok, "announce once");
        const std::int64_t foreign = scalar(c, "SELECT min(id) FROM market WHERE currency_code<>(SELECT currency_code FROM market WHERE id=" + n(home) + ");");
        if (foreign > 0)
        {
            ac::StudioArgs fx = camp;
            fx.market_id = foreign;
            const ac::CommandResult r = studio(svc, ac::StudioAction::StartCampaign, fx);
            CHECK(!r.ok && r.error_code == "invalid_command", "no foreign-currency campaigns in T3");
        }
        const ac::CommandResult ok = studio(svc, ac::StudioAction::StartCampaign, camp);
        CHECK(ok.ok, "campaign: " + ok.error);
        REQUIRE(advance_days(svc, 30, why));
        const std::string snaps = "SELECT count(*) FROM audience_snapshot WHERE project_id=" + n(project) + " AND source='campaign';";
        CHECK(scalar(c, snaps) == 4, "one audience snapshot per campaign week");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT awareness, lag(awareness) OVER (ORDER BY id) AS prev FROM audience_snapshot WHERE project_id=" +
                            n(project) + ") WHERE prev IS NOT NULL AND awareness<prev;") == 0,
              "awareness only grows during the campaign");
        CHECK(scalar(c, "SELECT spent_minor FROM campaign WHERE id=" + n(ok.entity_id) + ";") == 400000, "the whole budget was spent");
        CHECK(text_scalar(c, "SELECT status FROM commitment WHERE source_key='campaign:" + n(ok.entity_id) + "';") == "settled", "commitment settled");
        CHECK(scalar(c, "SELECT count(*) FROM journal_entry WHERE source_key LIKE 'campaign:" + n(ok.entity_id) + ":w%' AND business_group='project:" +
                            n(project) + "';") == 4,
              "four weekly marketing entries on the project");
        CHECK(scalar(c, "SELECT awareness FROM audience_snapshot WHERE project_id=" + n(project) + " ORDER BY id DESC LIMIT 1;") <
                  scalar(c, "SELECT 10000;"),
              "no campaign reaches certainty");
        const ac::CommandResult trailer = studio(svc, ac::StudioAction::ReleaseTrailer, project_args(project));
        CHECK(!trailer.ok && trailer.error_code == "invalid_stage", "a trailer needs the finished film");
        REQUIRE(check_invariants(c, why));
        return true;
    }

    bool st014_pitches(std::string& why)
    {
        ac::CareerService svc(fresh_dir("st014"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t player = state_of(svc).player_company_id;
        const std::int64_t director = free_person(c, "director");
        const std::int64_t writer = free_person(c, "writer");
        auto pitch = [&](std::int64_t to) -> std::int64_t
        {
            const std::string sql = "INSERT INTO project_pitch(director_person_id,writer_person_id,title,genre_code,logline,budget_tier,to_company_id,"
                                    "attempt,status,proposed_at) VALUES(" + n(director) + "," + n(writer) + ",'Northern Lights','drama',"
                                    "'Drama: a fixture pitch.','micro'," + n(to) + ",1,'pending'," + n(state_of(svc).current_minute) + ");";
            return c.execute(sql.c_str()) ? scalar(c, "SELECT max(id) FROM project_pitch;") : 0;
        };
        const std::int64_t p1 = pitch(player);
        ac::StudioArgs a;
        a.pitch_id = p1;
        const ac::CommandResult acc = studio(svc, ac::StudioAction::AcceptPitch, a);
        CHECK(acc.ok, "accept pitch: " + acc.error);
        CHECK(text_scalar(c, "SELECT origin_kind FROM project_plan WHERE project_id=" + n(acc.entity_id) + ";") == "director_pitch", "pitched project");
        CHECK(scalar(c, "SELECT count(*) FROM talent_offer o JOIN project_role r ON r.id=o.project_role_id WHERE r.project_id=" + n(acc.entity_id) +
                        " AND o.status='pending' AND o.person_id IN(" + n(director) + "," + n(writer) + ");") == 2,
              "the pitching director and writer receive offers");
        CHECK(!studio(svc, ac::StudioAction::AcceptPitch, a).ok, "a pitch is accepted once");

        // A declined pitch moves on to another studio at the next review; never back to the same one.
        REQUIRE(advance_days(svc, 8, why));
        const std::int64_t other_director = free_person(c, "director");
        const std::int64_t p2 = pitch(player);
        CHECK(c.execute(("UPDATE project_pitch SET director_person_id=" + n(other_director) + ",writer_person_id=NULL WHERE id=" + n(p2) + ";").c_str()),
              "fixture");
        a.pitch_id = p2;
        CHECK(studio(svc, ac::StudioAction::DeclinePitch, a).ok, "decline pitch");
        REQUIRE(advance_days(svc, 62, why));
        CHECK(scalar(c, "SELECT count(*) FROM project_pitch WHERE previous_pitch_id=" + n(p2) + " AND attempt=2 AND to_company_id<>" + n(player) + ";") == 1,
              "the declined pitch went to another studio");
        CHECK(scalar(c, "SELECT count(*) FROM project_pitch WHERE status='pending' AND proposed_at<" +
                            n(state_of(svc).current_minute - 30 * kDay) + ";") == 0,
              "no pitch stays open beyond 30 days");
        CHECK(scalar(c, "SELECT count(*) FROM project_pitch;") > 2, "the industry generates its own pitches");
        REQUIRE(check_invariants(c, why));
        return true;
    }

    bool st015_read_models_hide_quality(std::string& why)
    {
        ac::CareerService svc(fresh_dir("st015"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Established), why));
        REQUIRE(advance_days(svc, 200, why));
        const char* kinds[] = {"projects", "industry_projects", "project_roles", "offers", "contracts", "tasks", "spend", "pitches",
                               "campaigns", "scripts", "auditions", "incidents"};
        for (const char* kind : kinds)
        {
            pc::PageRequest req;
            req.kind = kind;
            req.limit = 50;
            req.entity_id = scalar(svc.writer(), "SELECT COALESCE(min(id),0) FROM project WHERE origin='career';");
            const pc::QueryPage page = svc.page(req);
            CHECK(page.ok, std::string(kind) + " page: " + page.error);
            for (const pc::QueryRow& row : page.rows)
            {
                for (const auto& kv : row)
                {
                    const std::string& col = kv.first;
                    CHECK(col.find("hidden") == std::string::npos && col != "overall_score" && col != "craft" && col != "potential" &&
                              col != "ambition" && col != "reliability" && col != "screen_presence" && col != "professionalism",
                          std::string(kind) + " exposes " + col);
                }
            }
        }
        return true;
    }

    bool st016_timing(std::string& why)
    {
        // Roadmap budgets (TDD section 20): advance one day p95 and one month, MVP world, no blocking decisions.
#if defined(__ANDROID__)
        constexpr double kDayBudgetMs = 1000.0;
        constexpr double kMonthBudgetMs = 15000.0;
#else
        constexpr double kDayBudgetMs = 500.0;
        constexpr double kMonthBudgetMs = 5000.0;
#endif
        ac::CareerService svc(fresh_dir("st016"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
        std::int64_t events = 0;
        auto timed_advance = [&](std::int64_t d, double& ms) -> bool
        {
            ac::CareerCommand c;
            c.command_id = "t-" + n(++g_command_counter);
            c.kind = ac::CommandKind::AdvanceTo;
            c.target_minute = state_of(svc).current_minute + d * kDay;
            const auto t0 = std::chrono::steady_clock::now();
            const ac::CommandResult r = svc.execute(c);
            ms = elapsed_ms(t0);
            events += r.events_processed;
            CHECK(r.ok && r.status == "completed", "advance: " + r.error);
            return true;
        };
        const auto year_start = std::chrono::steady_clock::now();
        std::vector<double> day_ms;
        for (int d = 0; d < 62; ++d)
        {
            double ms = 0;
            REQUIRE(timed_advance(1, ms));
            day_ms.push_back(ms);
        }
        double worst_month = 0;
        for (int m = 0; m < 10; ++m)
        {
            double ms = 0;
            REQUIRE(timed_advance(30, ms));
            worst_month = std::max(worst_month, ms);
        }
        const double year_ms = elapsed_ms(year_start);
        std::sort(day_ms.begin(), day_ms.end());
        const double p95 = day_ms[static_cast<std::size_t>(day_ms.size() * 95 / 100)];
        std::printf("       MVP with NPC studios: day p95 %.1f ms (max %.1f) | worst month %.1f ms | ~1 year %.1f ms, %lld events\n", p95,
                    day_ms.back(), worst_month, year_ms, static_cast<long long>(events));
        CHECK(p95 <= kDayBudgetMs, "advance one day p95 within budget");
        CHECK(worst_month <= kMonthBudgetMs, "advance one month within budget");
        return true;
    }

    /** Advances a week at a time until the project's script is delivered and no rewrite is pending. */
    bool await_script(ac::CareerService& svc, std::int64_t project, std::string& why)
    {
        SqliteConnection& c = svc.writer();
        for (int w = 0; w < 20; ++w)
        {
            const bool script = scalar(c, "SELECT count(*) FROM script_revision WHERE project_id=" + n(project) + ";") > 0;
            const bool drafting = scalar(c, "SELECT draft_due FROM project_plan WHERE project_id=" + n(project) + ";") == 1;
            if (script && !drafting) return true;
            REQUIRE(advance_days(svc, 7, why));
        }
        why = "no script delivered for project " + n(project);
        return false;
    }

    bool st018_ratings_use_the_whole_scale(std::string& why)
    {
        // The scale: the middle and both ends stay, everything else moves away from the middle, and the order never changes.
        CHECK(ac::wide_rating(5'000) == 5'000 && ac::wide_rating(0) == 0 && ac::wide_rating(10'000) == 10'000, "the middle and the ends");
        CHECK(ac::wide_rating(6'000) == 7'200 && ac::wide_rating(4'000) == 2'800 && ac::wide_rating(7'000) == 9'400, "2.2 times as far from the middle");
        CHECK(ac::wide_rating(-50) == 0 && ac::wide_rating(12'000) == 10'000, "nothing beyond the ends");
        for (std::int64_t raw = 1; raw <= 10'000; ++raw)
        {
            const std::int64_t a = ac::wide_rating(raw - 1), b = ac::wide_rating(raw);
            CHECK(b >= a && b + ac::wide_rating(10'000 - raw) == 10'000 && (raw < 5'000 ? b <= raw : b >= raw), "a better film is never rated lower, at " + n(raw));
        }
        ac::QualityResult film;
        film.screenplay = 9'000, film.direction = 6'000, film.acting = 6'000, film.technical = 5'000, film.overall = 6'800;
        ac::widen(film);
        CHECK(film.overall == 8'960 && film.direction == 7'200 && film.acting == 7'200 && film.technical == 5'000 && film.screenplay == 9'800, "each part by itself");
        CHECK(ac::delight(9'500, 4'000, false) == 800 && ac::delight(9'500, 4'000, true) == 200 && ac::delight(6'000, 1'000, true) == 200, "little room for delight near the top");
        CHECK(ac::reputation_points(94, true) == 20 && ac::reputation_points(94, false) == 44 && ac::reputation_points(28, true) == -10, "names do not rise and fall faster");

        // In play: a great team makes a film for the top of the scale. A career from before this rule keeps the old scale.
        const std::string of = " FROM quality_assessment qa JOIN movie m ON m.id=qa.movie_id WHERE m.project_id=";
        std::int64_t score[2] = {0, 0};
        for (const bool older : {false, true})
        {
            ac::CareerService svc(fresh_dir(older ? "st018_older" : "st018"));
            REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
            SqliteConnection& c = svc.writer();
            if (older) CHECK(c.execute("DELETE FROM economy;"), "a career without the new economy");
            const std::int64_t project = create_project(svc, "Kitchen Table", "drama", "mid", why);
            REQUIRE(project != 0);
            const std::int64_t d = free_person(c, "director"), w = free_person(c, "writer"), a = free_person(c, "actor");
            CHECK(set_talent(c, d, 8500, 5000, 9000) && set_talent(c, w, 8000, 5000, 9000) && set_talent(c, a, 8000, 8000, 9000), "a very good team");
            REQUIRE(staff_core(svc, project, d, w, a, why));
            REQUIRE(produce(svc, project, why));
            score[older ? 1 : 0] = scalar(c, "SELECT qa.overall_score" + of + n(project) + ";");
            CHECK(scalar(c, "SELECT qa.rule_version_id" + of + n(project) + ";") == 31, "the rule it was judged by");
            REQUIRE(check_invariants(c, why));
        }
        std::printf("       the same team: %lld, and %lld on the old scale\n", static_cast<long long>(score[0]), static_cast<long long>(score[1]));
        CHECK(score[0] >= 8'800 && score[0] < 10'000 && score[1] >= 6'500 && score[1] <= 8'800, "new " + n(score[0]) + ", old " + n(score[1]));
        return true;
    }

    bool st017_greenlight_waits_for_team(std::string& why)
    {
        ac::CareerService svc(fresh_dir("st017"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();

        // Project B goes into production first with supporting actor X.
        const std::int64_t b = create_project(svc, "Harbor Line", "drama", "low", why);
        REQUIRE(b != 0);
        REQUIRE(staff_core(svc, b, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
        const std::int64_t x = free_person(c, "actor");
        CHECK(offer(svc, b, "supporting_actor", 1, x).ok, "offer X on B");
        REQUIRE(advance_days(svc, 8, why));
        REQUIRE(await_script(svc, b, why));
        const ac::CommandResult gb = studio(svc, ac::StudioAction::Greenlight, project_args(b));
        CHECK(gb.ok, "greenlight B: " + gb.error_code + " " + gb.error);
        const std::int64_t x_busy_until = scalar(c, "SELECT ends_at FROM resource_reservation WHERE person_id=" + n(x) +
                                                        " AND project_id=" + n(b) + " AND state='active';");
        CHECK(x_busy_until > state_of(svc).current_minute, "X is booked on B");

        // Project A was planned for a later start, so X could sign for it without a clash.
        const std::int64_t a = create_project(svc, "Second Tide", "drama", "low", why);
        REQUIRE(a != 0);
        CHECK(c.execute(("UPDATE project_plan SET planned_preproduction_at=" + n(x_busy_until + 30 * kDay) + " WHERE project_id=" + n(a) + ";").c_str()),
              "fixture: A planned to start after X is free");
        REQUIRE(staff_core(svc, a, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
        CHECK(offer(svc, a, "supporting_actor", 1, x).ok, "offer X on A");
        REQUIRE(advance_days(svc, 8, why));
        CHECK(scalar(c, "SELECT count(*) FROM talent_contract WHERE person_id=" + n(x) + " AND status='active';") == 2, "X signed for both");
        REQUIRE(await_script(svc, a, why));
        const std::int64_t now = state_of(svc).current_minute;
        CHECK(now < x_busy_until, "X is still busy on B when A is ready");

        // Too long a wait: rejected, nothing changes.
        CHECK(c.execute(("UPDATE resource_reservation SET ends_at=" + n(now + 500 * kDay) + " WHERE person_id=" + n(x) + " AND project_id=" + n(b) + ";").c_str()),
              "fixture: stretch X's booking past the wait limit");
        const ac::CommandResult too_long = studio(svc, ac::StudioAction::Greenlight, project_args(a));
        CHECK(!too_long.ok && too_long.error_code == "schedule_conflict", "wait beyond the limit rejected (" + too_long.error_code + ")");
        CHECK(stage_of(c, a) == "development", "A still in development");
        // X stays busy on B past A's pre-production (so the wait is real) but well within the limit.
        const std::int64_t prep_days = scalar(c, "SELECT preproduction_days FROM project_plan WHERE project_id=" + n(a) + ";");
        const std::int64_t x_free = std::max(x_busy_until, now + (prep_days + 20) * kDay);
        CHECK(x_free <= now + 90 * kDay, "fixture: X's booking fits the wait limit");
        CHECK(c.execute(("UPDATE resource_reservation SET ends_at=" + n(x_free) + " WHERE person_id=" + n(x) + " AND project_id=" + n(b) + ";").c_str()),
              "fixture: X busy on B past A's pre-production");

        // Within the limit: greenlit now, production starts once the whole team is free.
        const ac::CommandResult ga = studio(svc, ac::StudioAction::Greenlight, project_args(a));
        CHECK(ga.ok, "greenlight A waits for X: " + ga.error_code + " " + ga.error);
        const std::int64_t start = scalar(c, "SELECT planned_preproduction_at FROM project_plan WHERE project_id=" + n(a) + ";");
        CHECK(start > now && start <= now + ac::kFilmWaitsDays * kDay, "production start pushed out, within the wait limit");
        CHECK(scalar(c, "SELECT count(*) FROM resource_reservation r JOIN resource_reservation s ON s.person_id=r.person_id AND s.id<r.id "
                        "WHERE r.state='active' AND s.state='active' AND r.exclusive=1 AND s.exclusive=1 AND r.starts_at<s.ends_at AND s.starts_at<r.ends_at;") == 0,
              "no overlapping exclusive bookings");
        CHECK(scalar(c, "SELECT starts_at FROM resource_reservation WHERE person_id=" + n(x) + " AND project_id=" + n(a) + ";") >= x_free,
              "X joins A after finishing B");
        CHECK(scalar(c, "SELECT planned_end FROM production_task WHERE project_id=" + n(a) + " AND kind='preproduction';") ==
                  start + scalar(c, "SELECT preproduction_days FROM project_plan WHERE project_id=" + n(a) + ";") * kDay,
              "pre-production runs until the delayed start plus its planned length");
        REQUIRE(check_invariants(c, why));
        REQUIRE(produce(svc, a, why));
        REQUIRE(check_invariants(c, why));
        return true;
    }

    /** Exclusive bookings of one person that overlap, in the whole world. */
    std::int64_t double_bookings(SqliteConnection& c)
    {
        return scalar(c, "SELECT count(*) FROM resource_reservation r JOIN resource_reservation s ON s.person_id=r.person_id AND s.id<r.id "
                         "WHERE r.state='active' AND s.state='active' AND r.exclusive=1 AND s.exclusive=1 AND r.starts_at<s.ends_at AND s.starts_at<r.ends_at;");
    }

    ac::CastingDesk desk_for(ac::CareerService& svc, std::int64_t role, const std::string& name)
    {
        ac::CastingSearch s;
        s.role_id = role;
        s.name = name;
        ac::CastingDesk d;
        ac::casting_desk(svc.writer(), state_of(svc).player_company_id, state_of(svc).current_minute, s, d, nullptr);
        return d;
    }

    bool st019_film_waits_for_a_busy_person(std::string& why)
    {
        ac::CareerService svc(fresh_dir("st018"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t first = create_project(svc, "Harbor Line", "drama", "low", why);
        REQUIRE(first != 0);
        const std::int64_t star = free_person(c, "actor");
        REQUIRE(staff_core(svc, first, free_person(c, "director"), free_person(c, "writer"), star, why));
        const std::int64_t busy_until = scalar(c, "SELECT ends_at FROM resource_reservation WHERE person_id=" + n(star) + " AND state='active';");

        // Another film wants the same star, and its director has signed already.
        const std::int64_t film = create_project(svc, "Second Tide", "drama", "low", why);
        REQUIRE(film != 0);
        const std::int64_t director = free_person(c, "director");
        CHECK(offer(svc, film, "director", 1, director).ok, "offer to the director");
        REQUIRE(advance_days(svc, 8, why));
        const auto planned = [&] { return scalar(c, "SELECT planned_preproduction_at FROM project_plan WHERE project_id=" + n(film) + ";"); };
        const std::int64_t before = planned();
        const ac::CastingDesk desk = desk_for(svc, role_of(c, film, "lead_actor", 1), text_scalar(c, "SELECT name FROM person WHERE id=" + n(star) + ";"));
        const auto seen = std::find_if(desk.people.begin(), desk.people.end(), [&](const ac::Candidate& x) { return x.person_id == star; });
        CHECK(seen != desk.people.end() && seen->problem.empty() && seen->busy_until == busy_until && seen->later_days > 0, "the page says how long the film would wait");
        const ac::CommandResult asked = offer(svc, film, "lead_actor", 1, star);
        CHECK(asked.ok && scalar(c, "SELECT window_start FROM talent_offer WHERE id=" + n(asked.entity_id) + ";") >= busy_until, "asked: " + asked.error);
        CHECK(planned() == before, "an offer moves nothing yet");
        REQUIRE(advance_days(svc, 8, why));
        CHECK(scalar(c, "SELECT count(*) FROM talent_contract WHERE project_id=" + n(film) + " AND person_id=" + n(star) + " AND status='active';") == 1, "signed");
        CHECK(planned() == seen->starts_at, "the film begins on the day the page named");
        CHECK(scalar(c, "SELECT starts_at FROM resource_reservation WHERE project_id=" + n(film) + " AND person_id=" + n(director) + ";") == planned(), "the director's days moved along");
        CHECK(text_scalar(c, "SELECT body FROM inbox_item WHERE kind='offer_accepted' ORDER BY id DESC LIMIT 1;").find("is now planned to start on") != std::string::npos, "the letter says so");
        CHECK(double_bookings(c) == 0, "nobody works on two films at once");
        // The green light can be given long before that day; the preparations last until then.
        CHECK(offer(svc, film, "writer", 1, free_person(c, "writer")).ok, "a writer");
        REQUIRE(advance_days(svc, 8, why));
        REQUIRE(await_script(svc, film, why));
        ac::FilmOutlook out;
        CHECK(ac::film_outlook(c, state_of(svc).player_company_id, film, state_of(svc).current_minute, out, &why) && out.waiting && out.today.at != 0, "the outlook");
        const ac::CommandResult go = studio(svc, ac::StudioAction::Greenlight, project_args(film));
        CHECK(go.ok && planned() == out.today.at && scalar(c, "SELECT planned_start FROM production_task WHERE kind='shooting' AND project_id=" + n(film) + ";") == out.shoot_at, "as the film's page said: " + go.error);
        CHECK(double_bookings(c) == 0, "still nobody");
        REQUIRE(check_invariants(c, why));
        return true;
    }

    bool st020_signed_people_wait(std::string& why)
    {
        ac::CareerService svc(fresh_dir("st019"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t film = create_project(svc, "Late Light", "drama", "low", why);
        REQUIRE(film != 0);
        REQUIRE(staff_core(svc, film, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
        CHECK(offer(svc, film, "supporting_actor", 1, free_person(c, "actor")).ok && offer(svc, film, "editor", 1, free_person(c, "editor")).ok, "two more");
        REQUIRE(advance_days(svc, 8, why));
        const std::string team = "SELECT count(*) FROM resource_reservation x JOIN talent_contract k ON k.id=x.contract_id WHERE k.project_id=" + n(film) + " AND x.exclusive=1 AND x.state='active'";
        const std::int64_t people = scalar(c, team + ";");
        CHECK(people >= 4, "a team of " + n(people));
        // A year and a half without a green light: their days move along, and no rival takes them.
        for (int month = 0; month < 18; ++month)
        {
            REQUIRE(advance_days(svc, 30, why));
            const std::int64_t now = state_of(svc).current_minute, planned = scalar(c, "SELECT planned_preproduction_at FROM project_plan WHERE project_id=" + n(film) + ";");
            CHECK(planned > now - kDay && planned <= now + 90 * kDay, "the start stays ahead: " + n((planned - now) / kDay) + " days, month " + n(month));
            CHECK(scalar(c, team + " AND x.starts_at>=" + n(planned) + ";") == people, "and their days with it");
            CHECK(scalar(c, "SELECT count(*) FROM resource_reservation x WHERE x.state='active' AND x.exclusive=1 AND x.project_id<>" + n(film) + " AND x.ends_at>" + n(now) +
                                " AND x.person_id IN(SELECT person_id FROM talent_contract WHERE project_id=" + n(film) + " AND status='active' AND project_role_id NOT IN(SELECT id FROM project_role WHERE role_kind IN('writer','composer')));") == 0,
                  "nobody has taken other work");
        }
        const std::int64_t now = state_of(svc).current_minute;
        const ac::CommandResult go = studio(svc, ac::StudioAction::Greenlight, project_args(film));
        CHECK(go.ok && scalar(c, "SELECT planned_preproduction_at FROM project_plan WHERE project_id=" + n(film) + ";") == now, "the film begins at once: " + go.error);
        CHECK(double_bookings(c) == 0, "nobody works on two films at once");
        REQUIRE(check_invariants(c, why));
        return true;
    }

    bool st021_stuck_film_begins(std::string& why)
    {
        ac::CareerService svc(fresh_dir("st020"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t film = create_project(svc, "Old Plan", "drama", "low", why), other = create_project(svc, "New Plan", "drama", "low", why);
        REQUIRE(film != 0 && other != 0);
        REQUIRE(staff_core(svc, film, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
        REQUIRE(await_script(svc, film, why));
        // As careers from before have it: the days of a film that did not begin are over, and its lead has signed for another film.
        const std::int64_t now = state_of(svc).current_minute, lead = scalar(c, "SELECT person_id FROM talent_contract WHERE project_id=" + n(film) + " AND project_role_id=" + n(role_of(c, film, "lead_actor", 1)) + ";");
        CHECK(c.execute(("UPDATE project_plan SET planned_preproduction_at=" + n(now - 400 * kDay) + " WHERE project_id=" + n(film) + ";").c_str()) &&
                  c.execute(("UPDATE resource_reservation SET starts_at=starts_at-" + n(400 * kDay) + ",ends_at=ends_at-" + n(400 * kDay) + " WHERE project_id=" + n(film) + ";").c_str()),
              "fixture: an old plan");
        CHECK(offer(svc, other, "lead_actor", 1, lead).ok, "the lead is asked for another film");
        const std::int64_t offer_id = scalar(c, "SELECT max(id) FROM talent_offer;");
        std::int64_t taken = 0;
        for (int day = 0; day < 9 && taken == 0; ++day)
        {
            // Without the daily look at waiting films, as it was.
            CHECK(c.execute(("UPDATE project_plan SET planned_preproduction_at=" + n(now + 30 * kDay) + " WHERE project_id=" + n(film) + ";").c_str()), "fixture");
            REQUIRE(advance_days(svc, 1, why));
            taken = scalar(c, "SELECT count(*) FROM talent_contract WHERE offer_id=" + n(offer_id) + ";");
        }
        CHECK(taken == 1, "and signs");
        const std::int64_t today = state_of(svc).current_minute, busy = scalar(c, "SELECT ends_at FROM resource_reservation WHERE project_id=" + n(other) + " AND person_id=" + n(lead) + ";");
        CHECK(c.execute(("UPDATE project_plan SET planned_preproduction_at=" + n(today - 400 * kDay) + " WHERE project_id=" + n(film) + ";").c_str()), "fixture: the old plan again");
        REQUIRE(advance_days(svc, 1, why));
        const std::int64_t start = scalar(c, "SELECT planned_preproduction_at FROM project_plan WHERE project_id=" + n(film) + ";");
        CHECK(start > today && scalar(c, "SELECT starts_at FROM resource_reservation WHERE project_id=" + n(film) + " AND person_id=" + n(lead) + ";") >= busy, "a new plan for after the other film");
        CHECK(scalar(c, "SELECT count(*) FROM inbox_item WHERE kind='production_update' AND title LIKE '%starts later%';") == 1, "one letter about it");
        REQUIRE(advance_days(svc, 5, why));
        CHECK(scalar(c, "SELECT count(*) FROM inbox_item WHERE kind='production_update' AND title LIKE '%starts later%';") == 1, "and not every day");
        const ac::CommandResult go = studio(svc, ac::StudioAction::Greenlight, project_args(film));
        CHECK(go.ok && double_bookings(c) == 0, "the film can begin: " + go.error);
        REQUIRE(check_invariants(c, why));
        return true;
    }

    bool st022_rivals_and_dates(std::string& why)
    {
        ac::CareerService svc(fresh_dir("st021"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        for (int quarter = 0; quarter < 8; ++quarter)
        {
            REQUIRE(advance_days(svc, 91, why));
            const std::int64_t now = state_of(svc).current_minute;
            CHECK(double_bookings(c) == 0, "nobody works on two films at once");
            CHECK(scalar(c, "SELECT count(*) FROM project p JOIN project_plan l ON l.project_id=p.id WHERE p.stage='development' AND l.planned_preproduction_at<" + n(now - kDay) +
                                " AND EXISTS(SELECT 1 FROM talent_contract k JOIN resource_reservation x ON x.contract_id=k.id WHERE k.project_id=p.id AND k.status='active' AND x.exclusive=1);") == 0,
                  "every film that has people has a day ahead");
        }
        CHECK(scalar(c, "SELECT count(*) FROM project_plan WHERE greenlit_at IS NOT NULL AND planned_preproduction_at>greenlit_at+" + n(ac::kRivalWaitsDays * kDay) + ";") == 0, "rivals wait for nobody longer than they did");
        CHECK(scalar(c, "SELECT count(*) FROM project_plan WHERE greenlit_at IS NOT NULL;") > 20, "and make films");
        REQUIRE(check_invariants(c, why));
        return true;
    }

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)(std::string&);
    };

    const TestCase kTests[] = {
        {"ST-001", "T3 bootstrap: rules, NPC profiles, industry review", st001_bootstrap},
        {"ST-002", "T2 save upgrades in place", st002_upgrade_t2_save},
        {"ST-003", "player develops and finishes a movie with traceable spend", st003_player_makes_a_movie},
        {"ST-004", "NPC parity: same command path, same rejections", st004_npc_parity},
        {"ST-005", "NPC studios develop and finish movies on their own", st005_npc_studios_finish_movies},
        {"ST-006", "insufficient funds and commitments", st006_insufficient_funds},
        {"ST-007", "conflicting commitments and overlapping reservations", st007_conflicting_commitments},
        {"ST-008", "replay determinism with T3 events", st008_replay_determinism},
        {"ST-009", "quality fixtures: low-budget/high-quality vs high-budget/low-quality", st009_quality_model},
        {"ST-010", "cancelled production and pay-or-play", st010_cancel_and_pay_or_play},
        {"ST-011", "failed production suspends instead of overspending", st011_failed_production_suspends},
        {"ST-012", "delays stretch reservations or become overtime", st012_delay_or_overtime},
        {"ST-013", "announcement, campaign and audience history", st013_marketing},
        {"ST-014", "director pitches: accept, decline, re-pitch, expiry", st014_pitches},
        {"ST-015", "T3 read models never expose hidden quality", st015_read_models_hide_quality},
        {"ST-016", "timing: day and month advances with NPC studios (TDD budgets)", st016_timing},
        {"ST-017", "greenlight waits for a busy signed team member", st017_greenlight_waits_for_team},
        {"ST-018", "ratings use the whole scale, in careers made since then", st018_ratings_use_the_whole_scale},
        {"ST-019", "somebody busy can sign, and the film waits for them", st019_film_waits_for_a_busy_person},
        {"ST-020", "people who have signed keep their days free until the green light", st020_signed_people_wait},
        {"ST-021", "a film whose people were taken gets a day when all are free", st021_stuck_film_begins},
        {"ST-022", "rivals: no double bookings, no lost teams, no longer waits", st022_rivals_and_dates},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_studio_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
    if (argc > 1 && argv[1][0] != '\0') g_test_dir = plat::path_from_utf8(argv[1]);
    const std::string only = argc > 2 ? argv[2] : ""; // some tests by id, separated by commas
    fs::remove_all(g_test_dir, ec);
    fs::create_directories(g_test_dir, ec);

    int failures = 0;
    int ran = 0;
    for (const TestCase& t : kTests)
    {
        if (!only.empty() && ("," + only + ",").find("," + std::string(t.id) + ",") == std::string::npos) continue;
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
    std::printf("\n%d/%d studio tests passed\n", ran - failures, ran);
    fs::remove_all(g_test_dir, ec);
    return failures;
}
