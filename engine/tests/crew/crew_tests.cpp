// T6.10 crew and visual effects tests (CW-001 ..): people behind the camera and
// when they can be hired, what they give a film, prices and contracts of
// effects companies, late work, awards, older saves, and rival studios under
// the same rules.
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally ids (CW-001,CW-004) as argv[2].

#include "../../src/application/career/career_outcomes.h"
#include "../../src/application/career/career_service.h"
#include "../../src/application/career/career_world_builder.h"
#include "../../src/application/career/crew.h"
#include "../../src/application/career/exchange_rates.h"
#include "../../src/application/career/release_operations.h"
#include "../../src/application/career/release_rules.h"
#include "../../src/application/career/studio_operations.h"
#include "../../src/application/career/studio_rules.h"
#include "../../src/core/calendar/civil_calendar.h"
#include "../../src/core/math/wide_arithmetic.h"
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
#include <map>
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


    std::int64_t player_of(ac::CareerService& svc) { return state_of(svc).player_company_id; }

    std::int64_t home_market(ac::CareerService& svc)
    {
        return scalar(svc.writer(), "SELECT home_market_id FROM company WHERE id=" + n(player_of(svc)) + ";");
    }

    std::int64_t inbox_count(SqliteConnection& c, const std::string& kind)
    {
        return scalar(c, "SELECT count(*) FROM inbox_item WHERE kind='" + kind + "' AND company_id=(SELECT player_company_id FROM career);");
    }

    const pc::QueryValue* field(const pc::QueryRow& row, const std::string& name)
    {
        for (const auto& [k, v] : row)
        {
            if (k == name) return &v;
        }
        return nullptr;
    }
    std::int64_t int_of(const pc::QueryRow& row, const std::string& name)
    {
        const pc::QueryValue* v = field(row, name);
        return v != nullptr && v->kind == pc::QueryValue::Kind::Int ? v->i : -1;
    }
    std::string text_of(const pc::QueryRow& row, const std::string& name)
    {
        const pc::QueryValue* v = field(row, name);
        return v != nullptr && v->kind == pc::QueryValue::Kind::Text ? v->s : std::string();
    }
    bool is_null(const pc::QueryRow& row, const std::string& name)
    {
        const pc::QueryValue* v = field(row, name);
        return v != nullptr && v->kind == pc::QueryValue::Kind::Null;
    }

    pc::PageRequest request(const std::string& kind, std::int64_t entity = 0, std::int64_t market = 0, const std::string& role = std::string())
    {
        pc::PageRequest q;
        q.kind = kind;
        q.limit = 500;
        q.entity_id = entity;
        q.market_id = market;
        q.role = role;
        return q;
    }

    /** Copies one career so that two futures can be compared. */
    bool twin(ac::CareerService& from, const fs::path& root, ac::CareerService& to, std::string& why)
    {
        std::string e;
        const std::string file = plat::utf8_from_path(root / "copy.sqlite3");
        CHECK(from.export_career(file, &e), "export: " + e);
        const ac::ImportResult imp = to.import_career(file, false);
        CHECK(imp.ok, "import: " + imp.error);
        CHECK(to.open_career(imp.uuid, &e), "open twin: " + e);
        return true;
    }

    // =====================================================================
    // Crew and effects helpers
    // =====================================================================

    const char* const kCrew[] = {"cinematographer", "composer", "editor"};

    /** Offers a role at 150% of the fee and waits for the signature. */
    bool hire(ac::CareerService& svc, std::int64_t project, const std::string& kind, std::int64_t person, std::string& why)
    {
        const ac::CommandResult r = offer(svc, project, kind, 1, person);
        CHECK(r.ok, "offer " + kind + ": " + r.error_code + " " + r.error);
        REQUIRE(advance_days(svc, 8, why));
        CHECK(scalar(svc.writer(), "SELECT count(*) FROM talent_contract WHERE project_id=" + n(project) + " AND person_id=" + n(person) + " AND status='active';") == 1, kind + " signed");
        return true;
    }

    ac::CommandResult ask_effects(ac::CareerService& svc, std::int64_t project, std::int64_t level)
    {
        ac::StudioArgs a;
        a.project_id = project;
        a.level = level;
        return studio(svc, ac::StudioAction::AskEffects, a);
    }

    ac::CommandResult accept_effects(ac::CareerService& svc, std::int64_t bid)
    {
        ac::StudioArgs a;
        a.bid_id = bid;
        return studio(svc, ac::StudioAction::AcceptEffects, a);
    }

    ac::CommandResult bargain(ac::CareerService& svc, std::int64_t bid, std::int64_t amount)
    {
        ac::StudioArgs a;
        a.bid_id = bid;
        a.amount_minor = amount;
        return studio(svc, ac::StudioAction::BargainEffects, a);
    }

    std::vector<std::int64_t> ids(SqliteConnection& c, const std::string& sql)
    {
        std::vector<std::int64_t> out;
        const std::int64_t count = scalar(c, "SELECT count(*) FROM (" + sql + ");");
        for (std::int64_t i = 0; i < count; ++i) out.push_back(scalar(c, sql + " LIMIT 1 OFFSET " + n(i) + ";"));
        return out;
    }

    std::vector<std::int64_t> open_bids(SqliteConnection& c, std::int64_t project)
    {
        return ids(c, "SELECT b.id FROM effects_bid b JOIN effects_request r ON r.id=b.request_id WHERE r.project_id=" + n(project) + " AND b.status='open' ORDER BY b.price_minor,b.id");
    }

    /** Asks for prices and waits for them. */
    bool prices(ac::CareerService& svc, std::int64_t project, std::int64_t level, std::string& why)
    {
        const ac::CommandResult r = ask_effects(svc, project, level);
        CHECK(r.ok, "ask for effects: " + r.error_code + " " + r.error);
        REQUIRE(advance_days(svc, ac::kBidDaysHi + 1, why));
        CHECK(!open_bids(svc.writer(), project).empty(), "at least one company answers");
        return true;
    }

    /** Greenlights a film as soon as it has a script. */
    bool to_stage(ac::CareerService& svc, std::int64_t project, const std::string& wanted, std::string& why)
    {
        SqliteConnection& c = svc.writer();
        for (int d = 0; d < 700; ++d)
        {
            const std::string stage = stage_of(c, project);
            if (stage == wanted) return true;
            CHECK(stage != "cancelled" && stage != "suspended", "production stopped at " + stage);
            if (stage == "development" && scalar(c, "SELECT count(*) FROM script_revision WHERE project_id=" + n(project) + ";") > 0)
            {
                const ac::CommandResult r = studio(svc, ac::StudioAction::Greenlight, project_args(project));
                CHECK(r.ok || r.error_code == "schedule_conflict", "greenlight: " + r.error_code + " " + r.error);
            }
            REQUIRE(advance_days(svc, 1, why));
        }
        why = "never came to " + wanted;
        return false;
    }

    /** A film with director, writer and lead under contract. */
    bool staffed(ac::CareerService& svc, const std::string& genre, const std::string& tier, std::int64_t& project, std::string& why, std::uint32_t seed = 2026U, const std::string& home = "IND")
    {
        dc::CareerSetup s = setup(dc::WorldSize::Tiny, dc::CapitalTier::Major, seed);
        s.home_market_code = home;
        REQUIRE(create(svc, s, why));
        project = create_project(svc, "Copper Horizon", genre, tier, why);
        if (project == 0) return false;
        SqliteConnection& c = svc.writer();
        return staff_core(svc, project, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why);
    }

    std::int64_t component(SqliteConnection& c, std::int64_t project, const std::string& name)
    {
        return scalar(c, "SELECT q.score FROM quality_component q JOIN quality_assessment a ON a.id=q.assessment_id JOIN movie m ON m.id=a.movie_id WHERE m.project_id=" + n(project) + " AND q.component='" + name +
                             "' ORDER BY a.id LIMIT 1;");
    }

    pc::QueryPage page(SqliteConnection& c, const std::string& kind, std::int64_t entity = 0, const std::string& role = std::string())
    {
        return pc::query_page(c, request(kind, entity, 0, role));
    }

    /** What must hold for crew and effects in every world at every moment. */
    bool check_crew(SqliteConnection& c, std::string& why)
    {
        CHECK(scalar(c,
                  "SELECT count(*) FROM effects_house h WHERE h.teams<(SELECT COALESCE(sum(CASE k.level WHEN 1 THEN 1 WHEN 2 THEN 2 ELSE 4 END),0) FROM effects_contract k WHERE k.house_id=h.company_id "
                  "AND k.status IN('signed','working'));") == 0, "no company promises more teams than it has");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT 1 FROM effects_contract WHERE status<>'cancelled' GROUP BY project_id HAVING count(*)>1);") == 0, "one company for a film");
        CHECK(scalar(c, "SELECT count(*) FROM effects_contract WHERE status='delivered' AND paid_minor+penalty_minor<>price_minor;") == 0, "a finished work is paid, less what came late");
        CHECK(scalar(c, "SELECT count(*) FROM effects_contract WHERE penalty_minor>price_minor*" + n(ac::kPenaltyMostPct) + "/100 OR (late_days=0 AND penalty_minor>0);") == 0, "a penalty only for days late, and never a large one");
        CHECK(scalar(c,
                  "SELECT count(*) FROM effects_contract k WHERE k.paid_minor<>(SELECT COALESCE(sum(l.debit_minor),0) FROM journal_entry e JOIN journal_line l ON l.entry_id=e.id JOIN account a ON a.id=l.account_id "
                  "WHERE a.code='5250' AND e.company_id=k.company_id AND e.source_key LIKE 'effects:'||k.id||':%');") == 0, "every payment is in the studio's books");
        CHECK(scalar(c,
                  "SELECT count(*) FROM effects_contract k WHERE k.paid_minor>0 AND NOT EXISTS(SELECT 1 FROM journal_entry e JOIN journal_line l ON l.entry_id=e.id JOIN account a ON a.id=l.account_id "
                  "WHERE a.code='4550' AND e.company_id=k.house_id AND e.source_key LIKE 'effects:'||k.id||':%');") == 0, "and in the books of the company");
        CHECK(scalar(c,
                  "SELECT count(*) FROM effects_contract k WHERE (k.status IN('signed','working'))<>EXISTS(SELECT 1 FROM commitment m WHERE m.source_key='effects:'||k.id AND m.status='open');") == 0,
              "money is set aside exactly as long as work is owed");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT entry_id FROM journal_line GROUP BY entry_id HAVING sum(debit_minor)<>sum(credit_minor));") == 0, "every journal entry balanced");
        CHECK(scalar(c,
                  "SELECT count(*) FROM effects_contract k JOIN project p ON p.id=k.project_id WHERE k.status IN('signed','working') AND p.stage IN('release_ready','released','catalogue','cancelled');") == 0,
              "no film is finished or given up while somebody still works on its effects");
        CHECK(scalar(c,
                  "SELECT count(*) FROM (SELECT count(*) AS films FROM talent_contract k JOIN project_role r ON r.id=k.project_role_id WHERE k.status='active' AND r.role_kind='composer' GROUP BY k.person_id) WHERE films>" +
                      n(ac::kComposerFilms) + ";") == 0, "a composer has only so many films at a time");
        CHECK(scalar(c,
                  "SELECT count(*) FROM talent_contract k JOIN project_role r ON r.id=k.project_role_id WHERE r.role_kind IN('cinematographer','composer','editor') "
                  "AND NOT EXISTS(SELECT 1 FROM person_profession f WHERE f.person_id=k.person_id AND f.profession=r.role_kind);") == 0, "everybody does the job they have learned");
        CHECK(scalar(c,
                  "SELECT count(*) FROM project p JOIN movie m ON m.project_id=p.id JOIN talent_contract k ON k.project_id=p.id AND k.status<>'terminated' JOIN project_role r ON r.id=k.project_role_id "
                  "WHERE r.role_kind IN('cinematographer','composer','editor') AND NOT EXISTS(SELECT 1 FROM movie_credit x WHERE x.movie_id=m.id AND x.person_id=k.person_id AND x.role_kind=r.role_kind);") == 0,
              "everybody is named in the credits");
        CHECK(scalar(c,
                  "SELECT count(*) FROM (SELECT a.id,sum(q.weight_pct) AS w FROM quality_assessment a JOIN quality_component q ON q.assessment_id=a.id GROUP BY a.id) WHERE w<>100;") == 0, "the parts of a film are the whole film");
        CHECK(scalar(c, "SELECT count(*) FROM pragma_foreign_key_check;") == 0, "nothing points nowhere");
        return true;
    }

    // =====================================================================
    // Tests
    // =====================================================================

    bool cw001_setup(std::string& why)
    {
        const fs::path root = fresh_dir("cw001");
        ac::CareerService svc(root);
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Indie), why));
        SqliteConnection& c = svc.writer();
        CHECK(pc::latest_career_schema_version() == 30 && scalar(c, "PRAGMA user_version;") == 30, "schema 30");
        CHECK(text_scalar(c, "SELECT version||'/'||status FROM rule_version WHERE id=31;") == "t6-crew-1/provisional", "the rules are recorded as provisional");
        const std::pair<const char*, std::int64_t> share[] = {{"cinematographer", ac::kCinematographersPct}, {"composer", ac::kComposersPct}, {"editor", ac::kEditorsPct}};
        for (const auto& [kind, pct] : share)
        {
            CHECK(scalar(c, std::string("SELECT count(*) FROM market m WHERE (SELECT count(*) FROM person p JOIN person_profession f ON f.person_id=p.id WHERE p.home_market_id=m.id AND f.profession='") + kind +
                                 "')<>max(1,((SELECT count(*) FROM person p JOIN person_profession f ON f.person_id=p.id AND f.is_primary=1 WHERE p.home_market_id=m.id AND f.profession='director')*" + n(pct) + "+50)/100);") == 0,
                  std::string("every country has its share: ") + kind);
            CHECK(scalar(c, std::string("SELECT count(*) FROM movie_credit WHERE role_kind='") + kind + "';") * 100 >= scalar(c, "SELECT count(*) FROM historical_release;") * 95, std::string("old films have their names too: ") + kind);
            CHECK(scalar(c, std::string("SELECT count(*) FROM industry_base WHERE kind='") + kind + "';") == scalar(c, "SELECT count(*) FROM market;"), std::string("counted: ") + kind);
        }
        CHECK(scalar(c, "SELECT count(*) FROM person p JOIN movie_credit x ON x.person_id=p.id JOIN historical_release h ON h.movie_id=x.movie_id WHERE x.role_kind IN('cinematographer','composer','editor') AND h.released_at<p.born_at+20*525949;") == 0, "nobody worked as a child");
        CHECK(scalar(c, "SELECT count(*) FROM person GROUP BY name HAVING count(*)>1;") <= 0, "every name once");
        CHECK(scalar(c, "SELECT count(*) FROM person_attribute WHERE rule_version_id=31 AND visibility<>'hidden';") == 0, "how good they are stays hidden");
        CHECK(scalar(c, "SELECT count(*) FROM project p WHERE p.stage='development' AND (SELECT count(*) FROM project_role r WHERE r.project_id=p.id AND r.role_kind IN('cinematographer','composer','editor') AND r.required=0)<>3;") == 0, "films in planning can hire them");
        const std::int64_t studios = scalar(c, "SELECT count(*) FROM company_role WHERE role='studio';"), houses = scalar(c, "SELECT count(*) FROM effects_house;");
        CHECK(houses == std::max(ac::kFewestHouses, studios / ac::kStudiosPerHouse), "a company for every three studios: " + n(houses));
        CHECK(scalar(c, "SELECT count(*) FROM effects_house h JOIN company co ON co.id=h.company_id WHERE co.reputation>=6500;") >= 2, "two are known everywhere");
        CHECK(scalar(c, "SELECT count(*) FROM effects_house h WHERE NOT EXISTS(SELECT 1 FROM company_role r WHERE r.company_id=h.company_id AND r.role='effects') OR h.teams NOT BETWEEN " + n(ac::kHouseTeamsLo) + " AND " + n(ac::kHouseTeamsHi) + ";") == 0, "each has its role and teams");
        REQUIRE(check_crew(c, why));

        ac::CareerService same(fresh_dir("cw001b"));
        REQUIRE(create(same, setup(dc::WorldSize::Mvp, dc::CapitalTier::Indie), why));
        const std::string who = "SELECT group_concat(p.name||p.born_at||f.profession,'/') FROM person p JOIN person_profession f ON f.person_id=p.id WHERE f.profession IN('cinematographer','composer','editor');",
                          what = "SELECT group_concat(co.name||h.teams||h.skill,'/') FROM effects_house h JOIN company co ON co.id=h.company_id;";
        CHECK(text_scalar(c, who) == text_scalar(same.writer(), who) && text_scalar(c, what) == text_scalar(same.writer(), what), "the same seed, the same people and companies");
        const std::string uuid = svc.open_uuid(), before = text_scalar(c, who);
        const std::uint64_t print = fingerprint_of(svc);
        std::string e;
        svc.close_career();
        CHECK(svc.open_career(uuid, &e), "reopen: " + e);
        CHECK(fingerprint_of(svc) == print && text_scalar(svc.writer(), who) == before && scalar(svc.writer(), "SELECT count(*) FROM effects_house;") == houses, "reopening adds nothing");
        return true;
    }

    bool cw002_older_save(std::string& why)
    {
        // A career played for a year, without anything of T6.10, in the tables of schema 17.
        const fs::path root = fresh_dir("cw002");
        ac::CareerService svc(root);
        std::int64_t project = 0;
        REQUIRE(staffed(svc, "drama", "low", project, why));
        REQUIRE(to_stage(svc, project, "shooting", why));
        const std::int64_t planned = create_project(svc, "Paper Lantern", "action", "low", why);
        CHECK(planned != 0, why);
        const std::string uuid = svc.open_uuid();
        const std::int64_t now = state_of(svc).current_minute;
        svc.close_career();
        std::string path = plat::utf8_from_path(root / uuid / "career.sqlite3"), e;
        REQUIRE(older_saves::remove_crew_from<SqliteConnection>(path, &why));

        const fs::path old_root = fresh_dir("cw002_17");
        fs::create_directories(old_root / uuid);
        {
            SqliteConnection t;
            CHECK(t.open(plat::utf8_from_path(old_root / uuid / "career.sqlite3")), "open target");
            persistence::sqlite::apply_sqlite_configuration(t, persistence::sqlite::SqliteDatabaseConfig::delete_full(), nullptr, &e);
            std::vector<pc::Migration> before(pc::career_migrations().begin(), pc::career_migrations().begin() + 17);
            CHECK(pc::migrate_career_database(t, before, std::string(), nullptr, &e), "migrate to 17: " + e);
            CHECK(t.execute("PRAGMA foreign_keys=OFF;") && t.execute(("ATTACH '" + path + "' AS src;").c_str()) && t.execute("BEGIN;"), "attach: " + t.last_error());
            std::vector<std::string> triggers;
            for (;;)
            {
                const std::string name = text_scalar(t, "SELECT name FROM main.sqlite_master WHERE type='trigger' ORDER BY name LIMIT 1;");
                if (name.empty()) break;
                triggers.push_back(text_scalar(t, "SELECT sql FROM main.sqlite_master WHERE type='trigger' AND name='" + name + "';"));
                CHECK(t.execute(("DROP TRIGGER main." + name + ";").c_str()), "drop trigger " + name);
            }
            const std::int64_t tables = scalar(t, "SELECT count(*) FROM main.sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%' AND name<>'migration_history';");
            for (std::int64_t i = 0; i < tables; ++i)
            {
                const std::string name = text_scalar(t, "SELECT name FROM main.sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%' AND name<>'migration_history' ORDER BY name LIMIT 1 OFFSET " + n(i) + ";");
                const std::string cols = text_scalar(t, "SELECT group_concat(name,',') FROM (SELECT name FROM pragma_table_info('" + name + "') ORDER BY cid);");
                CHECK(t.execute(("DELETE FROM main." + name + ";").c_str()) && t.execute(("INSERT INTO main." + name + "(" + cols + ") SELECT " + cols + " FROM src." + name + ";").c_str()), "copy " + name + ": " + t.last_error());
            }
            for (const std::string& sql : triggers) CHECK(t.execute(sql.c_str()), "trigger: " + t.last_error());
            CHECK(t.execute("COMMIT;") && scalar(t, "SELECT count(*) FROM pragma_foreign_key_check;") == 0 && scalar(t, "PRAGMA user_version;") == 17, "a consistent schema 17 save");
        }
        SqliteConnection source;
        CHECK(source.open(path), "source");
        const std::string expected = text_scalar(source, "SELECT (SELECT count(*) FROM talent_contract)||':'||(SELECT count(*) FROM talent_offer)||':'||(SELECT count(*) FROM project);");
        const std::string roles = text_scalar(source, "SELECT group_concat(id||role_kind||required,',') FROM (SELECT * FROM project_role ORDER BY id);");
        source.close();

        ac::CareerService old(old_root);
        CHECK(old.open_career(uuid, &e), "open older save: " + e);
        SqliteConnection& c = old.writer();
        CHECK(scalar(c, "PRAGMA user_version;") == 30 && state_of(old).current_minute == now, "upgraded, at the same minute");
        CHECK(text_scalar(c, "SELECT (SELECT count(*) FROM talent_contract)||':'||(SELECT count(*) FROM talent_offer)||':'||(SELECT count(*) FROM project);") == expected, "everything kept");
        CHECK(text_scalar(c, "SELECT group_concat(id||role_kind||required,',') FROM (SELECT * FROM project_role WHERE role_kind NOT IN('cinematographer','composer','editor') ORDER BY id);") == roles, "the roles are as they were");
        CHECK(scalar(c, "SELECT count(*) FROM person_profession WHERE profession='composer';") > 0 && scalar(c, "SELECT count(*) FROM effects_house;") >= ac::kFewestHouses, "people and companies have joined");
        CHECK(scalar(c, "SELECT count(*) FROM project_role WHERE project_id=" + n(project) + " AND role_kind IN('cinematographer','composer','editor');") == 0, "a film that is being shot stays as it was planned");
        CHECK(scalar(c, "SELECT count(*) FROM project_role WHERE project_id=" + n(planned) + " AND role_kind IN('cinematographer','composer','editor');") == 3, "a film in planning can hire them");
        REQUIRE(produce(old, project, why));
        CHECK(component(c, project, "music") == -999999 && component(c, project, "technical") >= 0, "and is judged by the rules it began with");
        CHECK(scalar(c, "SELECT rule_version_id FROM quality_assessment a JOIN movie m ON m.id=a.movie_id WHERE m.project_id=" + n(project) + ";") != 31, "the older rule");
        REQUIRE(advance_days(old, 400, why));
        return check_crew(c, why);
    }

    bool cw003_rules(std::string& why)
    {
        const char* genres[] = {"action", "adventure", "animation", "comedy", "drama", "family", "fantasy", "historical", "horror", "musical", "romance", "science_fiction", "thriller"};
        for (const char* g : genres)
        {
            for (int t = 0; t < 7; ++t)
            {
                const auto tier = static_cast<ac::BudgetTier>(t);
                const std::int64_t expected = ac::effects_expected(g, tier);
                CHECK(expected >= 0 && expected <= 3, "0 to 3");
                CHECK(t == 0 || expected >= ac::effects_expected(g, static_cast<ac::BudgetTier>(t - 1)), "more money, more is expected");
                for (std::int64_t level = 0; level <= 3; ++level) CHECK(ac::quality_weights(g, tier, level).total() == 100, std::string("the parts are the whole: ") + g);
            }
        }
        CHECK(ac::effects_expected("science_fiction", ac::BudgetTier::Tentpole) == 3 && ac::effects_expected("drama", ac::BudgetTier::Mid) == 0, "space needs effects, a family dinner none");
        CHECK(ac::quality_weights("musical", ac::BudgetTier::Mid, 0).music > ac::quality_weights("drama", ac::BudgetTier::Mid, 0).music, "music counts most in a musical");

        ac::QualityInputs in;
        in.screenplay = in.director_craft = 6'000;
        in.genre_norm_minor = in.budget_minor = 1'000'000;
        ac::CrewWork nobody, good;
        nobody.applies = good.applies = true;
        good.cinematography = good.music = good.editing = 9'000;
        const auto score = [&](const ac::CrewWork& w, const char* g, ac::BudgetTier t) { return ac::compute_crew_quality(in, w, g, t); };
        const ac::CrewQuality plain = score(nobody, "drama", ac::BudgetTier::Mid), better = score(good, "drama", ac::BudgetTier::Mid);
        CHECK(better.film.overall >= plain.film.overall + 600 && better.film.overall <= plain.film.overall + 1'200, "a great crew lifts a film, but does not make it alone: " + n(plain.film.overall) + " / " + n(better.film.overall));
        CHECK(better.film.screenplay == plain.film.screenplay && better.film.direction == plain.film.direction && better.film.acting == plain.film.acting, "the rest is judged as before");
        CHECK(better.cinematography > plain.cinematography && better.music > plain.music && better.editing > plain.editing, "each does their own part");
        ac::CrewWork fx[4] = {good, good, good, good};
        for (std::int64_t level = 1; level <= 3; ++level)
        {
            fx[level].effects_level = level;
            fx[level].effects_work = 7'000;
        }
        const auto effects = [&](std::int64_t level) { return score(fx[level], "science_fiction", ac::BudgetTier::Tentpole).effects; };
        CHECK(effects(0) < effects(1) && effects(1) < effects(2) && effects(2) < effects(3), "a film that needs effects suffers for every step less");
        CHECK(score(fx[1], "drama", ac::BudgetTier::Mid).weights.effects > 0 && plain.weights.effects == 0, "effects count where there are some");

        // Every country the music rule names exists (the rule compares codes).
        std::int64_t special = 0;
        ac::CareerService svc(fresh_dir("cw003"));
        REQUIRE(create(svc, setup(dc::WorldSize::Standard, dc::CapitalTier::Indie), why));
        for (const std::int64_t m : ids(svc.writer(), "SELECT id FROM market ORDER BY id")) special += ac::music_matters_bp(text_scalar(svc.writer(), "SELECT code FROM market WHERE id=" + n(m) + ";")) > ac::music_matters_bp("USA") ? 1 : 0;
        CHECK(special >= 7 && ac::music_matters_bp("IND") > ac::music_matters_bp("NGA") && ac::music_matters_bp("IND") >= 4 * ac::music_matters_bp("USA"), "songs sell a film in India above all: " + n(special));

        CHECK(ac::role_can_be_filled("development", "lead_actor") && !ac::role_can_be_filled("preproduction", "lead_actor"), "the cast signs first");
        CHECK(ac::role_can_be_filled("preproduction", "cinematographer") && !ac::role_can_be_filled("shooting", "cinematographer"), "the camera has to be there on the first day");
        CHECK(ac::role_can_be_filled("shooting", "composer") && ac::role_can_be_filled("shooting", "editor") && !ac::role_can_be_filled("postproduction", "editor"), "music and editing begin later");
        return true;
    }

    bool cw004_hiring(std::string& why)
    {
        const fs::path root = fresh_dir("cw004");
        ac::CareerService svc(root);
        std::int64_t project = 0;
        REQUIRE(staffed(svc, "drama", "mid", project, why));
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "SELECT count(*) FROM project_role WHERE project_id=" + n(project) + " AND role_kind IN('cinematographer','composer','editor') AND required=0;") == 3, "three more roles, none required");
        // Fame has its price; the same person asks every studio for about the same.
        const auto fame = [&](const std::string& f, const char* order) {
            return scalar(c, "SELECT p.id FROM person p JOIN person_profession f ON f.person_id=p.id AND f.profession='" + f + "' JOIN person_popularity x ON x.person_id=p.id AND x.market_id=p.home_market_id "
                             "WHERE p.home_market_id=" + n(home_market(svc)) + " GROUP BY p.id ORDER BY max(x.rating) " + order + ",p.id LIMIT 1;");
        };
        for (const char* kind : kCrew)
        {
            const std::int64_t star = quote(svc, fame(kind, "DESC"), player_of(svc), kind), fresh = quote(svc, fame(kind, "ASC"), player_of(svc), kind);
            CHECK(star > fresh && fresh > 0, std::string("the known ask for more: ") + kind);
        }
        const std::int64_t actor = free_person(c, "actor", 3), dop = free_person(c, "cinematographer"), music = free_person(c, "composer");
        CHECK(!offer(svc, project, "cinematographer", 1, actor).ok, "an actor cannot run the camera");
        CHECK(!offer(svc, project, "lead_actor", 1, dop).ok, "and nobody behind the camera is cast");
        ac::StudioArgs try_out;
        try_out.role_id = role_of(c, project, "composer", 1);
        try_out.person_id = music;
        CHECK(!studio(svc, ac::StudioAction::Audition, try_out).ok, "nobody auditions behind the camera");

        CHECK(ac::kComposerFilms > 1 && set_attr(c, dop, "craft", 9'000) && set_attr(c, music, "craft", 8'500), "craft");
        ac::CareerService alone(fresh_dir("cw004b"));
        REQUIRE(twin(svc, root, alone, why));
        REQUIRE(hire(svc, project, "cinematographer", dop, why));
        REQUIRE(to_stage(svc, project, "preproduction", why));
        CHECK(scalar(c, "SELECT count(*) FROM talent_contract WHERE project_id=" + n(project) + " AND person_id=" + n(dop) + " AND status='active';") == 1, "the greenlight keeps the crew");
        REQUIRE(hire(svc, project, "composer", music, why)); // after the greenlight
        CHECK(!offer(svc, project, "lead_actor", 1, actor).ok, "the cast is closed now");
        REQUIRE(to_stage(svc, project, "shooting", why));
        const ac::CommandResult late = offer(svc, project, "cinematographer", 1, free_person(c, "cinematographer", 1));
        CHECK(!late.ok, "nobody takes over the camera once it runs");
        const std::int64_t cut = free_person(c, "editor"); // rivals hire too, so whoever is free now
        CHECK(set_attr(c, cut, "craft", 8'800), "craft");
        REQUIRE(hire(svc, project, "editor", cut, why)); // during shooting
        CHECK(scalar(c, "SELECT count(*) FROM resource_reservation WHERE project_id=" + n(project) + " AND person_id IN(" + n(dop) + "," + n(cut) + ") AND state='active';") >= 1, "their days are booked");
        REQUIRE(to_stage(svc, project, "release_ready", why));
        REQUIRE(to_stage(alone, project, "release_ready", why));

        SqliteConnection& a = alone.writer();
        for (const auto& [part, expected] : {std::pair<const char*, std::int64_t>{"cinematography", 9'000}, {"music", 8'500}, {"editing", 8'800}})
        {
            CHECK(component(c, project, part) > component(a, project, part) + 2'000, std::string("their work shows: ") + part + " " + n(component(c, project, part)) + " / " + n(component(a, project, part)));
            CHECK(component(c, project, part) <= ac::wide_rating(expected + 600), std::string("and is their own: ") + part + " " + n(component(c, project, part)));
        }
        CHECK(component(a, project, "music") == ac::wide_rating(ac::kUnnamedCrew), "without a composer it is the studio's own music");
        CHECK(scalar(c, "SELECT count(*) FROM movie_credit x JOIN movie m ON m.id=x.movie_id WHERE m.project_id=" + n(project) + " AND x.person_id IN(" + n(dop) + "," + n(music) + "," + n(cut) + ");") == 3, "three names in the credits");
        CHECK(scalar(c, "SELECT count(*) FROM talent_contract WHERE project_id=" + n(project) + " AND status='active';") == 0, "everybody is free again");
        const std::int64_t fees = scalar(c, "SELECT sum(fee_minor) FROM talent_contract WHERE project_id=" + n(project) + ";"),
                           paid = scalar(c, "SELECT sum(l.debit_minor) FROM journal_entry e JOIN journal_line l ON l.entry_id=e.id JOIN account x ON x.id=l.account_id WHERE x.code='" + std::string(pc::kAccountTalentFees) +
                                                "' AND e.company_id=" + n(player_of(svc)) + " AND e.business_group='project:" + n(project) + "';");
        CHECK(fees == paid, "every fee is paid in full: " + n(fees) + " / " + n(paid));
        CHECK(scalar(c, "SELECT count(*) FROM commitment m WHERE m.project_id=" + n(project) + " AND m.status='open';") == 0, "nothing is owed any more");
        REQUIRE(check_crew(c, why));
        return check_crew(a, why);
    }

    bool cw005_composer_full(std::string& why)
    {
        ac::CareerService svc(fresh_dir("cw005"));
        dc::CareerSetup s = setup(dc::WorldSize::Tiny, dc::CapitalTier::Major);
        REQUIRE(create(svc, s, why));
        SqliteConnection& c = svc.writer();
        const std::int64_t music = free_person(c, "composer"), cut = free_person(c, "editor"), dop = free_person(c, "cinematographer");
        std::vector<std::int64_t> films;
        for (std::int64_t i = 0; i <= ac::kComposerFilms; ++i)
        {
            films.push_back(create_project(svc, "Reel " + n(i + 1), "drama", "low", why));
            CHECK(films.back() != 0, why);
        }
        for (std::int64_t i = 0; i < ac::kComposerFilms; ++i) REQUIRE(hire(svc, films[static_cast<std::size_t>(i)], "composer", music, why));
        const ac::CommandResult more = offer(svc, films.back(), "composer", 1, music);
        CHECK(!more.ok && more.error_code == "schedule_conflict", "a composer with four films takes no fifth: " + more.error_code + " " + more.error);
        // An editor and a director of photography work on one film at a time. They can sign for a second one, which then waits for them (ADR 0039).
        for (const auto& [kind, person] : {std::pair<const char*, std::int64_t>{"editor", cut}, {"cinematographer", dop}})
        {
            REQUIRE(hire(svc, films[0], kind, person, why));
            REQUIRE(hire(svc, films[1], kind, person, why));
            CHECK(scalar(c, "SELECT count(*) FROM talent_contract WHERE status='active' AND person_id=" + n(person) + ";") == 2, std::string("signs for two: ") + kind);
            CHECK(scalar(c, "SELECT count(*) FROM resource_reservation a JOIN resource_reservation b ON b.person_id=a.person_id AND b.id>a.id AND b.starts_at<a.ends_at AND a.starts_at<b.ends_at "
                            "WHERE a.person_id=" + n(person) + " AND a.state='active' AND b.state='active';") == 0, std::string("one film at a time: ") + kind);
        }
        return check_crew(c, why);
    }

    bool cw006_prices(std::string& why)
    {
        ac::CareerService svc(fresh_dir("cw006"));
        std::int64_t project = 0;
        REQUIRE(staffed(svc, "science_fiction", "mid", project, why));
        SqliteConnection& c = svc.writer();
        ac::EffectsOptions o;
        std::string e;
        CHECK(ac::effects_options(c, player_of(svc), project, o, &e) && o.expected == 2 && o.chosen == 0 && o.problem.empty() && o.choices.size() == 3U, "what can be ordered: " + e);
        CHECK(o.choices[0].low_minor < o.choices[1].low_minor && o.choices[1].low_minor < o.choices[2].low_minor && o.choices[0].days < o.choices[2].days && o.choices[0].houses >= o.choices[2].houses, "more costs more and takes longer");
        CHECK(!ac::effects_options(c, player_of(svc), scalar(c, "SELECT id FROM project WHERE lead_company_id<>" + n(player_of(svc)) + " LIMIT 1;"), o, &e), "not for a rival's film");
        CHECK(!ask_effects(svc, project, 4).ok && !ask_effects(svc, project, -1).ok, "0 to 3");
        const ac::CommandResult first = ask_effects(svc, project, 2);
        CHECK(first.ok, first.error);
        CHECK(!ask_effects(svc, project, 2).ok && open_bids(c, project).empty(), "they need some days");
        REQUIRE(advance_days(svc, ac::kBidDaysHi + 1, why));
        const std::vector<std::int64_t> bids = open_bids(c, project);
        CHECK(!bids.empty() && static_cast<std::int64_t>(bids.size()) <= ac::kMostBids && inbox_count(c, "effects_bids") == 1, "companies have named their prices: " + n(static_cast<std::int64_t>(bids.size())));
        CHECK(ac::effects_options(c, player_of(svc), project, o, &e), e);
        for (const std::int64_t b : bids)
        {
            const std::int64_t price = scalar(c, "SELECT price_minor FROM effects_bid WHERE id=" + n(b) + ";"), days = scalar(c, "SELECT work_days FROM effects_bid WHERE id=" + n(b) + ";");
            CHECK(price * 10 >= o.choices[1].low_minor * 7 && price * 10 <= o.choices[1].high_minor * 13, "near what was said before: " + n(price));
            CHECK(days >= ac::kEffectsLevels[2].days * 7 / 10 && days <= ac::kEffectsLevels[2].days * 13 / 10, "and near the usual time");
        }
        CHECK(!ask_effects(svc, project, 2).ok, "the same question again only after two weeks");

        // Bargaining: once for each price.
        const std::int64_t price = scalar(c, "SELECT price_minor FROM effects_bid WHERE id=" + n(bids[0]) + ";");
        CHECK(!bargain(svc, bids[0], price).ok && !bargain(svc, bids[0], 0).ok, "only a lower price is a question");
        CHECK(bargain(svc, bids[0], price * 99 / 100).ok && !bargain(svc, bids[0], price * 98 / 100).ok, "one question");
        if (bids.size() > 1U) CHECK(bargain(svc, bids[1], scalar(c, "SELECT price_minor FROM effects_bid WHERE id=" + n(bids[1]) + ";") / 2).ok, "ask for half");
        REQUIRE(advance_days(svc, ac::kEffectsReplyDaysHi + 1, why));
        CHECK(text_scalar(c, "SELECT reply FROM effects_bid WHERE id=" + n(bids[0]) + ";") == "agreed" && scalar(c, "SELECT price_minor FROM effects_bid WHERE id=" + n(bids[0]) + ";") == price * 99 / 100, "one percent is nothing");
        CHECK(!bargain(svc, bids[0], price / 2).ok, "the price is final");
        if (bids.size() > 1U) CHECK(text_scalar(c, "SELECT reply||status FROM effects_bid WHERE id=" + n(bids[1]) + ";") == "refusedwithdrawn" && !accept_effects(svc, bids[1]).ok, "half the price is an insult");
        CHECK(inbox_count(c, "effects_reply") >= 1, "the answer is in the inbox");

        // Other answers, over many bids in the same world.
        for (int round = 0; round < 8; ++round)
        {
            REQUIRE(advance_days(svc, ac::kEffectsAskAgainDays, why));
            REQUIRE(prices(svc, project, 1 + round % 2, why));
            for (const std::int64_t b : open_bids(c, project))
            {
                const std::int64_t p = scalar(c, "SELECT price_minor FROM effects_bid WHERE id=" + n(b) + ";");
                CHECK(bargain(svc, b, p * (76 + 3 * (b % 6)) / 100).ok, "bargain");
            }
            REQUIRE(advance_days(svc, ac::kEffectsReplyDaysHi + 1, why));
        }
        CHECK(scalar(c, "SELECT count(*) FROM effects_bid WHERE price_minor>first_price_minor OR (reply='agreed' AND price_minor<>asked_minor) OR (reply='best_price' AND price_minor<=asked_minor) OR (reply='refused' AND price_minor<>first_price_minor);") == 0, "every answer means what it says");
        const std::int64_t agreed = scalar(c, "SELECT count(*) FROM effects_bid WHERE reply='agreed';"), met = scalar(c, "SELECT count(*) FROM effects_bid WHERE reply='best_price';"),
                           refused = scalar(c, "SELECT count(*) FROM effects_bid WHERE reply='refused';");
        CHECK(agreed > 2 && met > 2 && refused >= 1, "all answers happen: " + n(agreed) + "/" + n(met) + "/" + n(refused));

        // A price stands for thirty days.
        REQUIRE(advance_days(svc, ac::kEffectsAskAgainDays, why));
        REQUIRE(prices(svc, project, 1, why));
        const std::int64_t old_price = open_bids(c, project).front();
        REQUIRE(advance_days(svc, ac::kBidValidDays + 1, why));
        const ac::CommandResult expired = accept_effects(svc, old_price);
        CHECK(!expired.ok && expired.error_code == "invalid_stage", "after that it is gone: " + expired.error_code);
        CHECK(ask_effects(svc, project, 0).ok && scalar(c, "SELECT effects_level FROM project_plan WHERE project_id=" + n(project) + ";") == 0 && open_bids(c, project).empty(), "a studio can do without");
        return check_crew(c, why);
    }

    bool cw007_contract(std::string& why)
    {
        const fs::path root = fresh_dir("cw007");
        ac::CareerService svc(root);
        std::int64_t project = 0;
        REQUIRE(staffed(svc, "science_fiction", "mid", project, why));
        SqliteConnection& c = svc.writer();
        REQUIRE(prices(svc, project, 2, why));
        const std::int64_t bid = open_bids(c, project).front(), price = scalar(c, "SELECT price_minor FROM effects_bid WHERE id=" + n(bid) + ";"), house = scalar(c, "SELECT house_id FROM effects_bid WHERE id=" + n(bid) + ";");
        ac::CareerService other(fresh_dir("cw007b"));
        REQUIRE(twin(svc, root, other, why));
        std::string e;
        std::int64_t before = 0, after = 0, busy = 0;
        const std::string currency = text_scalar(c, "SELECT currency_code FROM effects_bid WHERE id=" + n(bid) + ";");
        CHECK(pc::available_cash(c, player_of(svc), currency, before, &e), e);
        const ac::CommandResult yes = accept_effects(svc, bid);
        CHECK(yes.ok, "sign: " + yes.error_code + " " + yes.error);
        CHECK(pc::available_cash(c, player_of(svc), currency, after, &e) && before - after == price, "the whole price is set aside at once: " + n(before - after) + " / " + n(price));
        const std::string own = " FROM effects_contract WHERE project_id=" + n(project) + ";";
        CHECK(scalar(c, "SELECT paid_minor" + own) == price * ac::kHousePaySigningPct / 100 && text_scalar(c, "SELECT status" + own) == "signed", "a first part is paid");
        CHECK(ac::effects_teams_busy(c, house, busy, &e) && busy == 2, "two teams are promised");
        CHECK(!accept_effects(svc, bid).ok && !ask_effects(svc, project, 1).ok && open_bids(c, project).empty(), "one company for a film");
        REQUIRE(to_stage(svc, project, "shooting", why));
        CHECK(text_scalar(c, "SELECT status" + own) == "working" && scalar(c, "SELECT due_at-started_at-work_days*1440" + own) == 0 &&
                  scalar(c, "SELECT paid_minor" + own) == price * ac::kHousePaySigningPct / 100 + price * ac::kHousePayStartPct / 100, "it starts with the cameras");
        // It will be late, and the film waits.
        CHECK(c.execute(("UPDATE effects_house SET reliability=0,skill=9000 WHERE company_id=" + n(house) + ";").c_str()), "an unreliable company");
        std::int64_t waited = 0;
        for (int d = 0; d < 500 && stage_of(c, project) != "release_ready"; ++d)
        {
            REQUIRE(advance_days(svc, 1, why));
            const std::string status = text_scalar(c, "SELECT status" + own);
            if (stage_of(c, project) == "release_ready") CHECK(status == "delivered", "no film without its effects: " + status);
            waited += status == "working" ? 1 : 0;
        }
        CHECK(stage_of(c, project) == "release_ready" && waited > 30, "finished");
        CHECK(scalar(c, "SELECT count(*) FROM effects_contract WHERE project_id=" + n(project) + " AND abs(work_score-9000)<=" + n(ac::kWorkNoise) + ";") == 1, "the work is as good as the company");
        CHECK(component(c, project, "effects") >= 9'000 - ac::kWorkNoise, "and the film shows it: " + n(component(c, project, "effects")));
        CHECK(!c.execute(("UPDATE effects_contract SET work_score=1 WHERE project_id=" + n(project) + ";").c_str()) && !c.execute(("DELETE FROM effects_contract WHERE project_id=" + n(project) + ";").c_str()), "finished work never changes");
        CHECK(scalar(c, "SELECT count(*) FROM effects_contract WHERE project_id=" + n(project) + " AND status IN('signed','working');") == 0, "the teams are free");
        CHECK(inbox_count(c, "effects_delivered") == 1, "a letter says so");
        REQUIRE(check_crew(c, why));

        // The same film without a company: the studio's own people try.
        CHECK(ask_effects(other, project, 0).ok, "do without");
        REQUIRE(produce(other, project, why));
        CHECK(component(other.writer(), project, "effects") < component(c, project, "effects") - 3'000, "it shows: " + n(component(other.writer(), project, "effects")));
        return check_crew(other.writer(), why);
    }

    bool cw008_late(std::string& why)
    {
        // Signed in the last week of shooting with an unreliable company: the film has to wait, and gets money back.
        std::int64_t late_films = 0, on_time = 0;
        for (std::uint32_t seed = 1; seed <= 6U; ++seed)
        {
            ac::CareerService svc(fresh_dir("cw008_" + n(seed)));
            std::int64_t project = 0;
            REQUIRE(staffed(svc, "action", "low", project, why, seed));
            SqliteConnection& c = svc.writer();
            REQUIRE(to_stage(svc, project, "shooting", why));
            REQUIRE(prices(svc, project, 1, why));
            CHECK(c.execute("UPDATE effects_house SET reliability=0;"), "unreliable");
            const std::vector<std::int64_t> bids = open_bids(c, project);
            const ac::CommandResult yes = accept_effects(svc, bids.front());
            CHECK(yes.ok, "sign while the cameras run: " + yes.error);
            CHECK(text_scalar(c, "SELECT status FROM effects_contract;") == "working" || scalar(c, "SELECT count(*) FROM effects_contract WHERE project_id=" + n(project) + " AND status='working';") == 1, "it begins at once");
            REQUIRE(to_stage(svc, project, "release_ready", why));
            const std::string own = " FROM effects_contract WHERE project_id=" + n(project) + ";";
            const std::int64_t late = scalar(c, "SELECT late_days" + own), price = scalar(c, "SELECT price_minor" + own), penalty = scalar(c, "SELECT penalty_minor" + own);
            CHECK(late == 0 || (late >= ac::kLateDaysLo + ac::kLateDaysPerLevel && late <= ac::kLateDaysHi + ac::kLateDaysPerLevel), "so many days: " + n(late));
            CHECK(penalty == price / 100 * std::min(ac::kPenaltyMostPct, late * ac::kPenaltyPctPerDay), "what comes back: " + n(penalty));
            CHECK(inbox_count(c, "effects_late") == (late > 0 ? 1 : 0), "a letter when it is late");
            CHECK(scalar(c, "SELECT ended_at-started_at-(work_days+late_days)*1440" + own) == 0, "it takes exactly as long as it says");
            (late > 0 ? late_films : on_time) += 1;
            REQUIRE(check_crew(c, why));
        }
        CHECK(late_films >= 1 && on_time >= 1, "sometimes late, sometimes not: " + n(late_films) + "/" + n(on_time));
        return true;
    }

    bool cw009_cancel_and_capacity(std::string& why)
    {
        ac::CareerService svc(fresh_dir("cw009"));
        std::int64_t project = 0;
        REQUIRE(staffed(svc, "action", "mid", project, why));
        SqliteConnection& c = svc.writer();
        REQUIRE(prices(svc, project, 1, why));
        const std::vector<std::int64_t> bids = open_bids(c, project);
        const std::int64_t house = scalar(c, "SELECT house_id FROM effects_bid WHERE id=" + n(bids[0]) + ";"), teams = scalar(c, "SELECT teams FROM effects_house WHERE company_id=" + n(house) + ";");
        // Somebody else takes its last team first: the price stands, the time does not.
        std::int64_t busy = 0;
        std::string e;
        const std::int64_t second = create_project(svc, "Second Reel", "action", "mid", why);
        CHECK(second != 0 && ac::effects_teams_busy(c, house, busy, &e), why + e);
        CHECK(c.execute("PRAGMA ignore_check_constraints=ON;") && c.execute(("UPDATE effects_house SET teams=" + n(busy) + " WHERE company_id=" + n(house) + ";").c_str()) && c.execute("PRAGMA ignore_check_constraints=OFF;"), "no free team");
        const ac::CommandResult full = accept_effects(svc, bids[0]);
        CHECK(!full.ok && full.error_code == "schedule_conflict", "it has no team left: " + full.error_code);
        CHECK(c.execute(("UPDATE effects_house SET teams=" + n(teams) + " WHERE company_id=" + n(house) + ";").c_str()), "teams");
        CHECK(accept_effects(svc, bids[0]).ok, "now it has");
        CHECK(ac::effects_teams_busy(c, house, busy, &e) && busy >= 1, "busy");
        const std::int64_t held = busy, paid = scalar(c, "SELECT paid_minor FROM effects_contract WHERE project_id=" + n(project) + ";");
        CHECK(studio(svc, ac::StudioAction::CancelProject, project_args(project)).ok, "cancel the film");
        CHECK(text_scalar(c, "SELECT status FROM effects_contract WHERE project_id=" + n(project) + ";") == "cancelled" && scalar(c, "SELECT paid_minor FROM effects_contract WHERE project_id=" + n(project) + ";") == paid && paid > 0, "what was paid is gone, the rest is not owed");
        CHECK(ac::effects_teams_busy(c, house, busy, &e) && busy == held - 1, "the team is free");
        REQUIRE(check_crew(c, why));

        // Nobody can answer when every company is full.
        CHECK(c.execute("UPDATE company SET status='failed',closed_at=1 WHERE id IN(SELECT company_id FROM effects_house);"), "all closed");
        CHECK(ask_effects(svc, second, 1).ok, "ask");
        REQUIRE(advance_days(svc, ac::kBidDaysHi + 1, why));
        CHECK(open_bids(c, second).empty() && text_scalar(c, "SELECT title FROM inbox_item WHERE kind='effects_bids' ORDER BY id DESC LIMIT 1;").rfind("Nobody has a team free", 0) == 0, "and the letter says so");
        return true;
    }

    bool cw010_music(std::string& why)
    {
        // The same film in India with a famous composer, an unknown one and none.
        const fs::path root = fresh_dir("cw010");
        ac::CareerService known(root);
        std::int64_t project = 0;
        REQUIRE(staffed(known, "musical", "low", project, why));
        SqliteConnection& c = known.writer();
        const std::int64_t music = free_person(c, "composer"), home = home_market(known);
        ac::CareerService none(fresh_dir("cw010b"));
        REQUIRE(twin(known, root, none, why));
        CHECK(c.execute(("INSERT INTO person_popularity(person_id,market_id,at_minute,rating) VALUES(" + n(music) + "," + n(home) + "," + n(state_of(known).current_minute) + "+1,9000);").c_str()), "a famous composer");
        REQUIRE(hire(known, project, "composer", music, why));
        REQUIRE(advance_days(none, 8, why));
        ac::CareerService* both[] = {&known, &none};
        std::int64_t waiting[2] = {0, 0};
        for (int i = 0; i < 2; ++i)
        {
            REQUIRE(to_stage(*both[i], project, "preproduction", why));
            const ac::CommandResult r = studio(*both[i], ac::StudioAction::Announce, project_args(project));
            CHECK(r.ok, "announce: " + r.error_code + " " + r.error);
            waiting[i] = scalar(both[i]->writer(), "SELECT anticipation FROM audience_snapshot WHERE project_id=" + n(project) + " AND market_id=" + n(home) + " ORDER BY id DESC LIMIT 1;");
        }
        const std::int64_t extra = 9'000 * ac::music_matters_bp("IND") / 10'000 / ac::kComposerBuzzDivisor;
        CHECK(waiting[0] > waiting[1] && waiting[0] <= waiting[1] + extra * 2 + 1, "a famous name makes people wait for the film: " + n(waiting[0]) + " / " + n(waiting[1]) + " (+" + n(extra) + ")");
        return check_crew(c, why);
    }

    bool cw011_read_models(std::string& why)
    {
        ac::CareerService svc(fresh_dir("cw011"));
        std::int64_t project = 0;
        REQUIRE(staffed(svc, "science_fiction", "mid", project, why, 11U));
        SqliteConnection& c = svc.writer();
        REQUIRE(prices(svc, project, 2, why));
        const pc::QueryPage offers = page(c, "effects_bids", project);
        CHECK(offers.ok && offers.rows.size() == open_bids(c, project).size(), "the prices: " + offers.error);
        CHECK(!text_of(offers.rows[0], "house_name").empty() && int_of(offers.rows[0], "stands") == 1 && int_of(offers.rows[0], "price_minor") <= int_of(offers.rows.back(), "price_minor"), "cheapest first");
        CHECK(!page(c, "effects_bids").ok && !page(c, "effects_films").ok, "of one film, of one company");
        const pc::QueryPage mine = page(c, "projects");
        CHECK(mine.ok && int_of(mine.rows[0], "effects_offers") == static_cast<std::int64_t>(offers.rows.size()) && int_of(mine.rows[0], "effects_level") == 2 && is_null(mine.rows[0], "effects_status"), "the film shows that prices are in");
        CHECK(accept_effects(svc, int_of(offers.rows[0], "id")).ok, "sign");
        const std::int64_t house = int_of(offers.rows[0], "house_id");
        const pc::QueryPage signed_page = page(c, "effects_contracts", project);
        CHECK(signed_page.ok && signed_page.rows.size() == 1U && int_of(signed_page.rows[0], "house_id") == house && text_of(signed_page.rows[0], "status") == "signed", "the contract: " + signed_page.error);
        const pc::QueryPage profile = page(c, "company_profile", house);
        CHECK(profile.ok && profile.rows.size() == 1U && int_of(profile.rows[0], "effects_teams") >= 2 && int_of(profile.rows[0], "effects_busy") >= 2, "its page: " + profile.error);
        CHECK(page(c, "companies", 0, "effects").rows.size() == static_cast<std::size_t>(scalar(c, "SELECT count(*) FROM effects_house;")), "they are in the list of companies");
        for (const char* kind : kCrew) CHECK(!page(c, "people", 0, kind).rows.empty(), std::string("and the people in theirs: ") + kind);

        REQUIRE(advance_days(svc, 700, why));
        // Rival studios' bids and contracts are their own business, and nobody reads how good somebody is.
        const std::int64_t rival = scalar(c, "SELECT r.project_id FROM effects_request r JOIN effects_bid b ON b.request_id=r.id WHERE r.company_id<>" + n(player_of(svc)) + " LIMIT 1;");
        CHECK(rival > 0 && page(c, "effects_bids", rival).rows.empty() && page(c, "effects_contracts", rival).rows.empty(), "a rival's prices stay private");
        for (const pc::QueryRow& r : page(c, "effects_contracts").rows) CHECK(scalar(c, "SELECT lead_company_id FROM project WHERE id=" + n(int_of(r, "project_id")) + ";") == player_of(svc), "only my own");
        bool shown = false;
        for (const std::int64_t h : ids(c, "SELECT company_id FROM effects_house"))
        {
            const pc::QueryPage films = page(c, "effects_films", h);
            CHECK(films.ok, films.error);
            CHECK(static_cast<std::int64_t>(films.rows.size()) == scalar(c, "SELECT count(*) FROM effects_contract k JOIN project p ON p.id=k.project_id JOIN movie m ON m.project_id=p.id WHERE k.house_id=" + n(h) +
                      " AND k.status='delivered' AND (p.lead_company_id=" + n(player_of(svc)) + " OR EXISTS(SELECT 1 FROM public_release x WHERE x.movie_id=m.id));"), "films that are out");
            shown = shown || !films.rows.empty();
        }
        CHECK(shown, "somebody has worked");
        const std::pair<const char*, std::int64_t> all[] = {{"effects_bids", project}, {"effects_contracts", 0}, {"effects_films", house}, {"company_profile", house}, {"companies", 0}, {"projects", 0}, {"people", 0}};
        for (const auto& [kind, entity] : all)
        {
            const pc::QueryPage p = page(c, kind, entity);
            CHECK(p.ok, std::string(kind) + ": " + p.error);
            for (const pc::QueryRow& r : p.rows)
            {
                for (const char* hidden : {"skill", "reliability", "work_score", "craft", "overall_score"}) CHECK(field(r, hidden) == nullptr, std::string(kind) + " shows " + hidden);
            }
        }
        return check_crew(c, why);
    }

    bool world(std::string& why, const char* dir, std::uint32_t seed, int years)
    {
        ac::CareerService svc(fresh_dir(dir));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Indie, seed), why));
        SqliteConnection& c = svc.writer();
        CHECK(c.execute("UPDATE archive_rule SET keep_years=0 WHERE id=1;"), "every payment of these years stays, to be checked"); // the world is the same (LC-002)
        double worst = 0.0;
        for (int quarter = 0; quarter < years * 4; ++quarter)
        {
            for (int month = 0; month < 3; ++month)
            {
                const auto t = std::chrono::steady_clock::now();
                REQUIRE(advance_to(svc, cal::add_months(state_of(svc).current_minute, 1), why));
                worst = std::max(worst, elapsed_ms(t));
            }
            REQUIRE(check_crew(c, why));
        }
        const std::string made = "FROM project p JOIN project_plan l ON l.project_id=p.id JOIN movie m ON m.project_id=p.id WHERE p.origin='career' AND EXISTS(SELECT 1 FROM project_role r WHERE r.project_id=p.id AND r.role_kind='editor')";
        const std::int64_t films = scalar(c, "SELECT count(*) " + made + ";");
        CHECK(films > 40, "rivals make films: " + n(films));
        for (const char* kind : kCrew)
        {
            const std::int64_t filled = scalar(c, "SELECT count(*) " + made + " AND EXISTS(SELECT 1 FROM talent_contract k JOIN project_role r ON r.id=k.project_role_id WHERE k.project_id=p.id AND r.role_kind='" + kind + "' AND k.status<>'terminated');");
            CHECK(filled * 100 >= films * 80, std::string("most films have one: ") + kind + " " + n(filled) + "/" + n(films));
        }
        const std::int64_t need = scalar(c, "SELECT count(*) " + made + " AND EXISTS(SELECT 1 FROM quality_component q JOIN quality_assessment a ON a.id=q.assessment_id WHERE a.movie_id=m.id AND q.component='effects');"),
                           bought = scalar(c, "SELECT count(*) " + made + " AND EXISTS(SELECT 1 FROM effects_contract k WHERE k.project_id=p.id AND k.status='delivered');");
        CHECK(need > 8 && bought * 100 >= need * 65, "and most that need effects buy them: " + n(bought) + "/" + n(need));
        // Nobody pays more than the rules allow.
        CHECK(scalar(c, "SELECT count(*) FROM talent_contract k JOIN project_role r ON r.id=k.project_role_id JOIN project_plan l ON l.project_id=k.project_id JOIN project p ON p.id=k.project_id JOIN company co ON co.id=p.lead_company_id "
                        "WHERE co.is_player=0 AND r.role_kind IN('cinematographer','composer','editor') AND k.fee_minor*100>l.production_budget_minor*" + n(ac::kNpcCrewPayPct + 1) + ";") == 0, "crew stays within the budget");
        CHECK(scalar(c, "SELECT count(*) FROM effects_contract k JOIN project_plan l ON l.project_id=k.project_id JOIN company co ON co.id=k.company_id WHERE co.is_player=0 AND k.price_minor*100>l.production_budget_minor*(CASE k.level WHEN 1 THEN 13 WHEN 2 THEN 21 ELSE 33 END);") == 0,
              "and so do the effects");
        // Awards: the right people, and effects only for films that had some.
        for (const auto& [code, kind] : {std::pair<const char*, const char*>{"best_cinematography", "cinematographer"}, {"best_music", "composer"}, {"best_editing", "editor"}})
        {
            CHECK(scalar(c, std::string("SELECT count(*) FROM award_result r JOIN award_category x ON x.id=r.category_id WHERE x.code='") + code + "';") > 0, std::string("handed out: ") + code);
            CHECK(scalar(c, std::string("SELECT count(*) FROM award_nomination o JOIN award_category x ON x.id=o.category_id WHERE x.code='") + code + "' AND NOT EXISTS(SELECT 1 FROM movie_credit m WHERE m.movie_id=o.movie_id AND m.person_id=o.person_id AND m.role_kind='" + kind + "');") == 0,
                  std::string("for their own work: ") + code);
        }
        CHECK(scalar(c, "SELECT count(*) FROM award_result r JOIN award_category x ON x.id=r.category_id WHERE x.code='best_effects';") > 0, "the award for effects");
        CHECK(scalar(c, "SELECT count(*) FROM award_nomination o JOIN award_category x ON x.id=o.category_id JOIN movie m ON m.id=o.movie_id WHERE x.code='best_effects' AND NOT EXISTS(SELECT 1 FROM effects_contract k WHERE k.project_id=m.project_id AND k.status='delivered');") == 0, "only for films with effects");
        // Careers behind the camera.
        CHECK(years < 6 || (scalar(c, "SELECT count(*) FROM person p JOIN person_profession f ON f.person_id=p.id AND f.is_primary=1 WHERE f.profession IN('cinematographer','composer','editor') AND p.status='retired';") > 0 &&
                            scalar(c, "SELECT count(*) FROM industry_change i JOIN person_profession f ON f.person_id=i.person_id WHERE i.kind='newcomer' AND f.profession IN('cinematographer','composer','editor');") > 0), "some retire, others begin");
        CHECK(scalar(c, "SELECT count(DISTINCT reputation) FROM company co JOIN effects_house h ON h.company_id=co.id;") > 2, "companies differ");
        CHECK(scalar(c, "SELECT count(*) FROM effects_house h JOIN company co ON co.id=h.company_id WHERE co.status='active';") >= ac::kFewestHouses - 1, "and there are enough of them");
        std::printf("       seed %u: %lld films, %lld of %lld with bought effects, %lld late; quality %lld; companies opened %lld, closed %lld; worst month %.0f ms\n", seed, (long long)films, (long long)bought, (long long)need,
                    (long long)scalar(c, "SELECT count(*) FROM effects_contract WHERE late_days>0;"), (long long)scalar(c, "SELECT CAST(avg(a.overall_score) AS INTEGER) FROM quality_assessment a JOIN movie m ON m.id=a.movie_id JOIN project p ON p.id=m.project_id WHERE p.origin='career';"),
                    (long long)scalar(c, "SELECT count(*) FROM industry_change WHERE kind='effects_founded';"), (long long)scalar(c, "SELECT count(*) FROM industry_change WHERE kind='effects_closed';"), worst);
        return true;
    }

    bool cw012_rivals(std::string& why) { return world(why, "cw012", 2026U, 4); }
    bool cw013_rivals_long(std::string& why) { return world(why, "cw013", 77U, 7); }

    bool cw014_same_world(std::string& why)
    {
        const fs::path root = fresh_dir("cw014a");
        ac::CareerService daily(root);
        std::int64_t project = 0;
        REQUIRE(staffed(daily, "science_fiction", "mid", project, why));
        REQUIRE(prices(daily, project, 2, why));
        CHECK(accept_effects(daily, open_bids(daily.writer(), project).front()).ok, "sign");
        REQUIRE(to_stage(daily, project, "shooting", why));
        ac::CareerService jump(fresh_dir("cw014b"));
        REQUIRE(twin(daily, root, jump, why));
        for (int d = 0; d < 60; ++d) REQUIRE(advance_days(daily, 1, why));
        const std::string uuid = daily.open_uuid();
        std::string e;
        daily.close_career();
        CHECK(daily.open_career(uuid, &e), "reopen: " + e);
        for (int d = 0; d < 100; ++d) REQUIRE(advance_days(daily, 1, why));
        REQUIRE(advance_days(jump, 160, why));
        for (const char* sql : {"SELECT count(*)||':'||sum(price_minor)||':'||sum(paid_minor)||':'||sum(late_days)||':'||COALESCE(sum(work_score),0) FROM effects_contract;", "SELECT count(*)||':'||sum(price_minor) FROM effects_bid;",
                                "SELECT count(*)||':'||sum(fee_minor) FROM talent_contract;", "SELECT count(*)||':'||sum(overall_score) FROM quality_assessment;", "SELECT sum(teams)||':'||sum(skill) FROM effects_house;"})
        {
            const std::string x = text_scalar(daily.writer(), sql), y = text_scalar(jump.writer(), sql);
            CHECK(!x.empty() && x == y, "the same day by day and in one jump: " + x + " / " + y);
        }
        return check_crew(jump.writer(), why);
    }

    struct TestCase
    {
        const char* id;
        const char* name;
        std::function<bool(std::string&)> fn;
    };

    const TestCase kTests[] = {
        {"CW-001", "crew and effects companies in a new world; the same seed, the same people", cw001_setup},
        {"CW-002", "a schema 17 save upgrades, and a film in the making keeps its rules", cw002_older_save},
        {"CW-003", "the rules for quality, effects, music and when a role can be filled", cw003_rules},
        {"CW-004", "hiring a DOP, a music director and an editor, and what they give a film", cw004_hiring},
        {"CW-005", "how many films somebody works on at a time", cw005_composer_full},
        {"CW-006", "asking effects companies for prices, and bargaining", cw006_prices},
        {"CW-007", "a contract for effects from the signature to the finished film", cw007_contract},
        {"CW-008", "late effects: the film waits and money comes back", cw008_late},
        {"CW-009", "a cancelled film, a company without a free team, nobody to ask", cw009_cancel_and_capacity},
        {"CW-010", "a famous music director makes people wait for a film", cw010_music},
        {"CW-011", "read models: prices, contracts, companies, and nothing private or hidden", cw011_read_models},
        {"CW-012", "rival studios hire crew and effects for four years", cw012_rivals},
        {"CW-013", "seven years in a second world: careers, companies and awards", cw013_rivals_long},
        {"CW-014", "day by day, one jump and reopening give the same world", cw014_same_world},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_crew_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
    if (argc > 1 && argv[1][0] != '\0') g_test_dir = plat::path_from_utf8(argv[1]);
    if (argc > 2) g_only = argv[2];
    fs::remove_all(g_test_dir, ec);
    fs::create_directories(g_test_dir, ec);

    int failures = 0;
    int ran = 0;
    for (const TestCase& t : kTests)
    {
        if (!g_only.empty() && ("," + g_only + ",").find(std::string(",") + t.id + ",") == std::string::npos) continue;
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
    std::printf("\n%d/%d crew tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
