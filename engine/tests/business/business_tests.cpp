// T7.4 owned businesses (BZ-001 ..): what companies are worth, founding and
// selling them, monthly statements that add up to the books, what an owner's films
// get, rivals under the same rules, the finance pages, and older saves.
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally ids (BZ-001,BZ-004) as argv[2].

#include "../../src/application/career/career_outcomes.h"
#include "../../src/application/career/career_service.h"
#include "../../src/application/career/businesses.h"
#include "../../src/application/career/finance_reports.h"
#include "../../src/application/career/career_world_builder.h"
#include "../../src/application/career/crew.h"
#include "../../src/application/career/publicity.h"
#include "../../src/application/career/studio_economy.h"
#include "../../src/application/career/career_runtime.h"
#include "../../src/application/career/ancillary_rights.h"
#include "../../src/application/career/media.h"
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
#include <set>
#include <string>
#include <thread>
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
    // Money
    // =====================================================================

    const std::string kPlayer = "(SELECT player_company_id FROM career)";

    std::int64_t month_start(std::int32_t year, std::uint32_t month) { return cal::minute_from_date(cal::CivilDate{year, month, 1U}); }

    ac::StudioMoney money_of(ac::CareerService& svc, std::int64_t company = 0, std::int64_t amount = 0)
    {
        ac::StudioMoney m;
        std::string e;
        if (!ac::studio_money(svc.writer(), company == 0 ? player_of(svc) : company, state_of(svc).current_minute, amount, m, &e)) m.owners_problem = "failed: " + e;
        return m;
    }

    std::int64_t balance(SqliteConnection& c, std::int64_t company, const std::string& code)
    {
        return scalar(c, "SELECT COALESCE(sum(l.debit_minor-l.credit_minor),0) FROM journal_line l JOIN account a ON a.id=l.account_id JOIN journal_entry e ON e.id=l.entry_id AND e.state='posted' WHERE a.company_id=" + n(company) +
                             " AND a.code='" + code + "';");
    }

    /** Money from outside (or out of the studio when negative), so that a case can start with any amount. */
    bool give(ac::CareerService& svc, std::int64_t company, std::int64_t amount, std::string& why)
    {
        static int count = 0;
        pc::LedgerPosting p;
        p.company_id = company;
        p.currency_code = text_scalar(svc.writer(), "SELECT operating_currency FROM company WHERE id=" + n(company) + ";");
        p.source_key = "test:" + n(++count);
        p.business_group = "test";
        p.memo = "Test money";
        p.at_minute = state_of(svc).current_minute;
        p.lines = {{pc::kAccountCash, std::max<std::int64_t>(0, amount), std::max<std::int64_t>(0, -amount)}, {pc::kAccountEquity, std::max<std::int64_t>(0, -amount), std::max<std::int64_t>(0, amount)}};
        std::string e;
        CHECK(svc.writer().execute("BEGIN;") && pc::post_entry(svc.writer(), p, nullptr, &e) && svc.writer().execute("COMMIT;"), "test money: " + e);
        return true;
    }

    /** Leaves the studio with exactly this much money that is not set aside. */
    bool leave(ac::CareerService& svc, std::int64_t company, std::int64_t amount, std::string& why)
    {
        std::int64_t available = 0;
        std::string e;
        CHECK(pc::available_cash(svc.writer(), company, text_scalar(svc.writer(), "SELECT operating_currency FROM company WHERE id=" + n(company) + ";"), available, &e), e);
        return available == amount || give(svc, company, amount - available, why);
    }

    ac::CommandResult borrow(ac::CareerService& svc, std::int64_t amount, std::int64_t months)
    {
        ac::StudioArgs a;
        a.amount_minor = amount;
        a.months = months;
        return studio(svc, ac::StudioAction::TakeLoan, a);
    }

    ac::CommandResult repay(ac::CareerService& svc, std::int64_t loan, std::int64_t amount)
    {
        ac::StudioArgs a;
        a.loan_id = loan;
        a.amount_minor = amount;
        return studio(svc, ac::StudioAction::RepayLoan, a);
    }

    ac::CommandResult pay_owners(ac::CareerService& svc, std::int64_t amount)
    {
        ac::StudioArgs a;
        a.amount_minor = amount;
        return studio(svc, ac::StudioAction::PayOwners, a);
    }

    /** What must hold for every studio at every committed boundary. */
    bool check_money(SqliteConnection& c, std::string& why)
    {
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT entry_id FROM journal_line GROUP BY entry_id HAVING sum(debit_minor)<>sum(credit_minor));") == 0, "every entry balances");
        CHECK(scalar(c, "SELECT count(*) FROM company co WHERE COALESCE((SELECT sum(l.credit_minor-l.debit_minor) FROM journal_line l JOIN account a ON a.id=l.account_id WHERE a.company_id=co.id AND a.code='2100'),0)<>"
                        "COALESCE((SELECT sum(balance_minor) FROM loan n WHERE n.company_id=co.id AND n.status='open'),0);") == 0,
              "the books show exactly what is owed to the bank");
        CHECK(scalar(c, "SELECT count(*) FROM company co WHERE COALESCE((SELECT sum(l.credit_minor-l.debit_minor) FROM journal_line l JOIN account a ON a.id=l.account_id WHERE a.company_id=co.id AND a.code='2200'),0)<>"
                        "COALESCE((SELECT unpaid_minor FROM studio_finance f WHERE f.company_id=co.id),0)+COALESCE((SELECT unpaid_minor FROM ownership o WHERE o.company_id=co.id AND o.ended_at IS NULL),0);") == 0,
              "and exactly the open bills");
        CHECK(scalar(c, "SELECT count(*) FROM company co WHERE NOT EXISTS(SELECT 1 FROM ownership o WHERE o.company_id=co.id) AND COALESCE((SELECT sum(l.debit_minor-l.credit_minor) FROM journal_line l JOIN account a ON a.id=l.account_id WHERE a.company_id=co.id AND a.code='3100'),0)<>"
                        "COALESCE((SELECT sum(amount_minor) FROM owner_payment p WHERE p.company_id=co.id),0);") == 0,
              "and what the owners took");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT a.id FROM account a JOIN journal_line l ON l.account_id=a.id WHERE a.code='1000' GROUP BY a.id HAVING sum(l.debit_minor-l.credit_minor)<0);") == 0, "nobody has less than nothing");
        CHECK(scalar(c, "SELECT count(*) FROM loan WHERE status='open' AND balance_minor>amount_minor*2;") == 0, "no loan grows beyond twice what was borrowed");
        CHECK(scalar(c, "SELECT count(*) FROM loan n JOIN company co ON co.id=n.company_id WHERE n.status='open' AND co.status<>'active';") == 0, "a studio that closed owes nothing any more");
        CHECK(scalar(c, "SELECT count(*) FROM studio_finance f JOIN company co ON co.id=f.company_id WHERE f.unpaid_minor>0 AND co.status<>'active';") == 0, "nor any bills");
        CHECK(scalar(c, "SELECT status='active' FROM company WHERE id=" + kPlayer + ";") == 1, "the player's studio never closes");
        return true;
    }

    /** A player film taken from nothing to release_ready through the real T3 path. */
    std::int64_t make_film(ac::CareerService& svc, const std::string& title, const std::string& genre, const std::string& tier,
                           std::string& why, int skip = 0)
    {
        SqliteConnection& c = svc.writer();
        const std::int64_t project = create_project(svc, title, genre, tier, why);
        if (project == 0) return 0;
        if (!staff_core(svc, project, free_person(c, "director", skip), free_person(c, "writer", skip), free_person(c, "actor", skip), why))
        {
            return 0;
        }
        if (!produce(svc, project, why)) return 0;
        return project;
    }

    /** The highest-reputation distributor homed in a market that is not the player. */
    std::int64_t distributor_in(SqliteConnection& c, std::int64_t market, bool lowest_reputation = false)
    {
        return scalar(c,
            "SELECT co.id FROM company co JOIN company_role r ON r.company_id=co.id AND r.role='distributor' WHERE co.home_market_id=" + n(market) +
            " AND co.status='active' AND co.is_player=0 ORDER BY co.reputation " + std::string(lowest_reputation ? "ASC" : "DESC") +
            ",co.id LIMIT 1;");
    }

    ac::CommandResult plan_release(ac::CareerService& svc, std::int64_t project, std::int64_t release_at,
                                   const std::vector<std::pair<std::int64_t, std::int64_t>>& assignments)
    {
        ac::StudioArgs a;
        a.project_id = project;
        a.release_at = release_at;
        a.assignments = assignments;
        return studio(svc, ac::StudioAction::PlanRelease, a);
    }

    std::int64_t run_of(SqliteConnection& c, std::int64_t project)
    {
        return scalar(c, "SELECT id FROM release_run WHERE project_id=" + n(project) + " ORDER BY id DESC LIMIT 1;");
    }

    /** Overrides a film's hidden quality (tests only: a later assessment supersedes the first). */
    bool force_quality(SqliteConnection& c, std::int64_t project, std::int64_t score)
    {
        const std::string sql =
            "INSERT INTO quality_assessment(movie_id,rule_version_id,assessed_at,overall_score,visibility) "
            "SELECT m.id,qa.rule_version_id,qa.assessed_at+1+(SELECT count(*) FROM quality_assessment x WHERE x.movie_id=m.id)," + n(score) +
            ",'hidden' FROM movie m JOIN quality_assessment qa ON qa.movie_id=m.id WHERE m.project_id=" + n(project) +
            " ORDER BY qa.assessed_at DESC LIMIT 1;";
        return c.execute(sql.c_str());
    }

    /** Sets public audience interest in a market (tests only). */
    bool force_audience(SqliteConnection& c, std::int64_t project, std::int64_t market, std::int64_t awareness, std::int64_t anticipation,
                        std::int64_t at)
    {
        const std::string sql = "INSERT INTO audience_snapshot(project_id,market_id,at_minute,awareness,anticipation,source) VALUES(" + n(project) +
                                "," + n(market) + "," + n(at) + "," + n(awareness) + "," + n(anticipation) + ",'campaign');";
        return c.execute(sql.c_str());
    }

    /** Markets with cinemas and at least one non-player distributor, the player's home market first. */
    std::vector<std::int64_t> release_markets(ac::CareerService& svc)
    {
        SqliteConnection& c = svc.writer();
        std::vector<std::int64_t> out;
        const std::int64_t home = home_market(svc);
        const std::int64_t count = scalar(c, "SELECT count(*) FROM market;");
        for (std::int64_t k = 0; k < count; ++k)
        {
            const std::int64_t m = scalar(c,
                "SELECT m.id FROM market m WHERE EXISTS(SELECT 1 FROM cinema_circuit ci WHERE ci.market_id=m.id) AND EXISTS(SELECT 1 FROM company co "
                "JOIN company_role r ON r.company_id=co.id AND r.role='distributor' WHERE co.home_market_id=m.id AND co.is_player=0) "
                "ORDER BY (m.id<>" + n(home) + "),m.id LIMIT 1 OFFSET " + n(k) + ";");
            if (m > 0) out.push_back(m);
        }
        return out;
    }

    /** The first Friday at least `days` days after now (00:00). */
    std::int64_t friday_after(ac::CareerService& svc, std::int64_t days)
    {
        std::int64_t d = cal::start_of_day(state_of(svc).current_minute) + days * kDay;
        while (cal::weekday_from_minute(d) != ac::kWeekdayFriday) d += kDay;
        return d;
    }

    /** The highest-reputation distributor in the market that accepts the film (0 if none). */
    std::int64_t accepting_distributor(ac::CareerService& svc, std::int64_t project, std::int64_t market)
    {
        SqliteConnection& c = svc.writer();
        const std::int64_t count = scalar(c, "SELECT count(*) FROM company co JOIN company_role r ON r.company_id=co.id AND r.role='distributor' "
                                             "WHERE co.home_market_id=" + n(market) + ";");
        for (std::int64_t k = 0; k < count; ++k)
        {
            const std::int64_t d = scalar(c,
                "SELECT co.id FROM company co JOIN company_role r ON r.company_id=co.id AND r.role='distributor' WHERE co.home_market_id=" + n(market) +
                " AND co.is_player=0 ORDER BY co.reputation DESC,co.id LIMIT 1 OFFSET " + n(k) + ";");
            if (d <= 0) break;
            ac::DistributionQuote q;
            if (ac::quote_distribution(c, project, market, d, q, nullptr) && q.accepts) return d;
        }
        return 0;
    }

    // =====================================================================
    // Companies
    // =====================================================================

    std::vector<ac::Business> companies(ac::CareerService& svc)
    {
        std::vector<ac::Business> all;
        std::string e;
        if (!ac::load_businesses(svc.writer(), state_of(svc).current_minute, all, &e)) std::printf("       load_businesses: %s\n", e.c_str());
        return all;
    }

    ac::Business company(ac::CareerService& svc, std::int64_t id)
    {
        for (const ac::Business& b : companies(svc))
        {
            if (b.id == id) return b;
        }
        return {};
    }

    /** A company of a kind in a country (0: any), the n-th by id, that nobody owns. */
    ac::Business pick(ac::CareerService& svc, ac::BusinessKind kind, std::int64_t market = 0, int skip = 0)
    {
        for (const ac::Business& b : companies(svc))
        {
            if (b.kind == kind && b.owner_id == 0 && (market == 0 || b.home == market) && skip-- == 0) return b;
        }
        return {};
    }

    ac::CommandResult act(ac::CareerService& svc, ac::StudioAction action, std::int64_t company_id)
    {
        ac::StudioArgs a;
        a.business_id = company_id;
        return studio(svc, action, a);
    }

    std::string currency_of(SqliteConnection& c, std::int64_t id) { return text_scalar(c, "SELECT operating_currency FROM company WHERE id=" + n(id) + ";"); }

    std::int64_t cash_of(ac::CareerService& svc, std::int64_t id) { return balance(svc.writer(), id, "1000"); }

    /** An amount of tickets in the money of a country, and that in the money of another company. */
    std::int64_t local_money(const ac::Business& b, std::int64_t tickets) { return tickets * b.ticket_minor; }
    std::int64_t home_money(ac::CareerService& svc, const ac::Business& b, std::int64_t local, std::int64_t owner = 0)
    {
        ac::ExchangeQuote q;
        std::int64_t out = -1;
        if (!ac::exchange_quote(svc.writer(), b.currency, currency_of(svc.writer(), owner == 0 ? player_of(svc) : owner), q, nullptr)) return -1;
        q.convert(local < 0 ? -local : local, out);
        return local < 0 ? -out : out;
    }

    constexpr ac::BusinessKind kAllKinds[] = {ac::BusinessKind::Effects, ac::BusinessKind::Cinemas, ac::BusinessKind::Music, ac::BusinessKind::Streaming};

    const char* role_name(ac::BusinessKind kind) { return ac::business_rules(kind).role; }

    ac::FoundingQuote quote_new(ac::CareerService& svc, ac::BusinessKind kind, std::int64_t market = 0, std::int64_t size = 0)
    {
        ac::FoundingQuote q;
        std::string e;
        if (!ac::founding_quote(svc.writer(), player_of(svc), state_of(svc).current_minute, kind, market, size, q, &e)) q.problem = "failed: " + e;
        return q;
    }

    ac::CommandResult found(ac::CareerService& svc, const std::string& role, const std::string& name, std::int64_t market, std::int64_t size)
    {
        ac::StudioArgs a;
        a.business_role = role;
        a.title = name;
        a.market_id = market;
        a.business_size = size;
        return studio(svc, ac::StudioAction::FoundBusiness, a);
    }

    /** Founds a company with money from outside; the studio has `left` afterwards. Market 0: at home; size 0: the smallest. */
    bool found_for(ac::CareerService& svc, ac::BusinessKind kind, std::int64_t market, std::int64_t size, std::int64_t left, ac::Business& out, std::string& why)
    {
        const ac::FoundingQuote q = quote_new(svc, kind, market, size);
        CHECK(q.cost_minor > 0, "a price: " + q.problem);
        REQUIRE(leave(svc, player_of(svc), q.cost_minor + left, why));
        const ac::CommandResult r = found(svc, role_name(kind), q.name, q.market_id, q.size);
        CHECK(r.ok, "found " + q.name + ": " + r.error);
        out = company(svc, r.entity_id);
        CHECK(out.id == r.entity_id && out.name == q.name && out.size == q.size && out.home == q.market_id && out.kind == kind, "it is what was asked for");
        return true;
    }

    std::int64_t ownership_of(SqliteConnection& c, std::int64_t id) { return scalar(c, "SELECT id FROM ownership WHERE company_id=" + n(id) + " ORDER BY id DESC LIMIT 1;"); }

    /** What must hold for every owned company at every committed boundary. */
    bool check_businesses(SqliteConnection& c, std::string& why)
    {
        CHECK(scalar(c, "SELECT count(*) FROM company co WHERE COALESCE((SELECT sum(l.debit_minor-l.credit_minor) FROM journal_line l JOIN account a ON a.id=l.account_id WHERE a.company_id=co.id AND a.code='1500'),0)<>"
                        "COALESCE((SELECT sum(cost_minor+invested_minor) FROM ownership o WHERE o.owner_id=co.id AND o.ended_at IS NULL),0);") == 0,
              "the books of every studio show what its companies cost");
        CHECK(scalar(c, "SELECT count(*) FROM ownership o WHERE o.ended_at IS NULL AND o.unpaid_minor<>COALESCE((SELECT sum(l.credit_minor-l.debit_minor) FROM journal_line l JOIN account a ON a.id=l.account_id "
                        "WHERE a.company_id=o.company_id AND a.code='2200'),0);") == 0,
              "and theirs the open bills");
        CHECK(scalar(c, "SELECT count(*) FROM ownership o WHERE o.owner_id=" + kPlayer + " AND (o.received_minor<>COALESCE((SELECT sum(sent_home_minor) FROM business_month m WHERE m.ownership_id=o.id),0) "
                        "OR o.covered_minor<>COALESCE((SELECT sum(covered_home_minor) FROM business_month m WHERE m.ownership_id=o.id),0));") == 0,
              "the statements add up");
        CHECK(-balance(c, scalar(c, "SELECT player_company_id FROM career;"), "4750") == scalar(c, "SELECT COALESCE(sum(received_minor),0) FROM ownership WHERE owner_id=" + kPlayer + ";") &&
                  balance(c, scalar(c, "SELECT player_company_id FROM career;"), "5980") == scalar(c, "SELECT COALESCE(sum(covered_minor),0) FROM ownership WHERE owner_id=" + kPlayer + ";"),
              "and are what the studio booked");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT o.owner_id,o.kind,CASE WHEN o.kind='exhibitor' THEN c.home_market_id ELSE 0 END AS place FROM ownership o JOIN company c ON c.id=o.company_id WHERE o.ended_at IS NULL "
                        "GROUP BY 1,2,3 HAVING count(*)>CASE o.kind WHEN 'effects' THEN 3 ELSE 1 END);") == 0,
              "nobody owns more than a studio may");
        CHECK(scalar(c, "SELECT count(*) FROM ownership o JOIN company w ON w.id=o.owner_id JOIN company c ON c.id=o.company_id WHERE o.ended_at IS NULL AND (w.status<>'active' OR c.status<>'active');") == 0, "owners and companies are open");
        CHECK(scalar(c, "SELECT count(*) FROM ownership o WHERE o.ended_at IS NULL AND o.settled_at<(SELECT current_minute FROM career)-32*1440;") == 0, "every company has its statement every month");
        CHECK(scalar(c, "SELECT count(*) FROM ownership o WHERE o.ended_at IS NULL AND COALESCE((SELECT sum(remaining_minor) FROM commitment m WHERE m.company_id=o.company_id AND m.status='open'),0)>"
                        "COALESCE((SELECT sum(l.debit_minor-l.credit_minor) FROM journal_line l JOIN account a ON a.id=l.account_id WHERE a.company_id=o.company_id AND a.code='1000'),0);") == 0,
              "no company sends money away that it has promised for a film");
        return check_money(c, why);
    }

    // =====================================================================
    // Tests
    // =====================================================================

    bool bz001_bootstrap(std::string& why)
    {
        ac::CareerService svc(fresh_dir("bz001"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        CHECK(pc::latest_career_schema_version() == 24 && scalar(c, "PRAGMA user_version;") == 24, "migration 024 is the latest");
        CHECK(text_scalar(c, "SELECT module||'/'||version||'/'||status FROM rule_version WHERE id=34;") == "businesses/t7-business-1/provisional", "the rule is there and provisional");
        CHECK(scalar(c, "SELECT (SELECT count(*) FROM ownership)+(SELECT count(*) FROM business_year)+(SELECT count(*) FROM business_month)+(SELECT count(*) FROM music_label);") == 0, "nobody owns anything on the first day");
        const std::vector<ac::Business> all = companies(svc);
        int kinds[4] = {0, 0, 0, 0};
        for (const ac::Business& b : all)
        {
            ++kinds[static_cast<int>(b.kind)];
            CHECK(b.worth > 0 && b.sale() <= b.worth && b.founding() >= b.worth && b.size > 0 && b.fixed > 0 && b.work >= 0 && b.known_years == 0 && b.owner_id == 0, b.name + " has a price on the first day");
        }
        CHECK(kinds[0] >= 4 && kinds[1] >= 10 && kinds[2] == 0 && kinds[3] == 0, "companies of every kind: " + n(kinds[0]) + ", " + n(kinds[1]) + ", " + n(kinds[2]));
        CHECK(static_cast<std::int64_t>(all.size()) == scalar(c, "SELECT count(*) FROM company co WHERE co.status='active' AND (SELECT count(*) FROM company_role r WHERE r.company_id=co.id)=1 "
                                                                "AND EXISTS(SELECT 1 FROM company_role r WHERE r.company_id=co.id AND r.role IN('effects','exhibitor'));"),
              "every such company, and no studio; the labels of the world belong to nobody a studio could be");
        const std::uint64_t before = fingerprint_of(svc);
        const std::string uuid = svc.open_uuid();
        std::string e;
        svc.close_career();
        CHECK(svc.open_career(uuid, &e) && fingerprint_of(svc) == before, "opening it again changes nothing: " + e);
        return check_businesses(svc.writer(), why);
    }

    bool bz002_worth(std::string& why)
    {
        ac::CareerService svc(fresh_dir("bz002"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established, 5U), why));
        SqliteConnection& c = svc.writer();
        std::map<std::int64_t, std::int64_t> cinemas;
        for (const ac::Business& b : companies(svc))
        {
            CHECK(b.running == (b.work + b.extra) * ac::business_rules(b.kind).running_pct / 100, "running costs of " + b.name);
            CHECK(b.worth >= b.profit() * ac::business_rules(b.kind).years, "worth of " + b.name);
            CHECK(b.kind == ac::BusinessKind::Cinemas ? b.extra == b.work * 30 / 100 : b.extra == 0, "only cinemas sell snacks");
            if (b.kind == ac::BusinessKind::Cinemas) cinemas[b.home] += b.work;
            if (b.kind == ac::BusinessKind::Cinemas)
            {
                // A normal chain keeps about 15 of every 100 it takes.
                CHECK(b.profit() * 100 > (b.work + b.extra) * 14 && b.profit() * 100 < (b.work + b.extra) * 16, "a normal chain: " + n(b.profit()) + " of " + n(b.work + b.extra));
            }
            // A new team or screen never adds more than it costs.
            if (b.step > 0) CHECK(b.step_cost * b.size >= b.worth * b.step * 124 / 100, "growing " + b.name + " costs more than it adds");
        }
        for (const auto& [market, tickets] : cinemas)
        {
            // On the first day 30% of all possible visits, after the tax: 45% for cinemas.
            const std::int64_t net = scalar(c, "SELECT s.population/1000*s.admissions_per_capita_milli/10000*s.demand_index/100*30/10000*(10000-x.ticket_tax_bp) FROM market_snapshot s JOIN market_exhibition x ON x.market_id=s.market_id WHERE s.market_id=" +
                                                   n(market) + " ORDER BY s.at_minute DESC LIMIT 1;");
            CHECK(tickets > net * 44 / 100 && tickets <= net * 46 / 100, "cinemas of country " + n(market) + ": " + n(tickets) + " of " + n(net));
        }
        // A young world still grows, and prices know it; fifteen years later they do not expect anything any more.
        std::vector<ac::Business> later;
        std::string problem;
        CHECK(ac::load_businesses(c, state_of(svc).current_minute + 15 * 366 * kDay, later, &problem) && !later.empty(), problem);
        for (const ac::Business& b : later) CHECK(b.growth_pct == 100 && (b.profit() <= 0 || b.worth >= b.profit() * ac::business_rules(b.kind).years), "a grown world: " + b.name);
        for (const ac::Business& b : companies(svc))
        {
            CHECK(b.growth_pct == 233, b.name + ", from 30 visits of 100 to 70: " + n(b.growth_pct));
            if (b.kind == ac::BusinessKind::Cinemas) CHECK(b.worth >= b.profit() * 18 && b.worth <= b.profit() * 19 + 19, "eight years of the profit of a grown world: " + n(b.worth) + " / " + n(b.profit()));
        }
        // Real years take the place of normal ones, one by one.
        REQUIRE(advance_to(svc, month_start(2028, 1U) + kDay, why));
        std::map<std::int64_t, std::int64_t> known;
        for (const ac::Business& b : companies(svc)) ++known[b.known_years];
        CHECK(known[1] > 10 && known[2] == 0 && known[0] <= 2, "after two years, the first of them does not count: " + n(known[0]) + " / " + n(known[1]) + " / " + n(known[2]));
        const std::int64_t chain = pick(svc, ac::BusinessKind::Cinemas).id;
        const std::int64_t booked = -scalar(c, "SELECT sum(l.debit_minor-l.credit_minor) FROM journal_line l JOIN account a ON a.id=l.account_id JOIN journal_entry je ON je.id=l.entry_id WHERE a.company_id=" + n(chain) +
                                                   " AND a.code='4300' AND je.business_group<>'archive' AND je.at_minute>=" + n(month_start(2027, 1U)) + " AND je.at_minute<" + n(month_start(2028, 1U)) + ";");
        const std::int64_t price = scalar(c, "SELECT CAST(avg(avg_ticket_price_minor) AS INTEGER) FROM market_snapshot WHERE market_id=(SELECT home_market_id FROM company WHERE id=" + n(chain) + ") AND at_minute>=" + n(month_start(2027, 1U)) +
                                                 " AND at_minute<" + n(month_start(2028, 1U)) + ";");
        CHECK(scalar(c, "SELECT income_tickets FROM business_year WHERE company_id=" + n(chain) + " AND year=2027;") == booked / price, "a year is what the books say, in tickets of that year");
        return check_businesses(c, why);
    }

    bool bz003_founding(std::string& why)
    {
        ac::CareerService svc(fresh_dir("bz003"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc), home = home_market(svc);
        REQUIRE(advance_to(svc, month_start(2026, 6U) + 9 * kDay, why));
        const std::int64_t screens = scalar(c, "SELECT sum(ci.screens) FROM cinema_circuit ci JOIN company co ON co.id=ci.exhibitor_id WHERE co.status='active' AND ci.market_id=" + n(home) + ";");
        const std::int64_t companies_before = scalar(c, "SELECT count(*) FROM company;");
        int kinds = 0;
        for (const ac::BusinessKind kind : kAllKinds)
        {
            const std::string role = role_name(kind);
            const ac::FoundingQuote small = quote_new(svc, kind), again = quote_new(svc, kind), large = quote_new(svc, kind, home, small.size_most);
            CHECK(small.size == small.size_least && small.size_least >= 1 && small.size_most > small.size_least && small.market_id == home && !small.name.empty() && small.name == again.name, role + ": the smallest at home, with a name");
            CHECK(large.cost_minor > small.cost_minor && large.month_minor > small.month_minor && small.till_minor > 0 && small.till_minor < small.cost_minor, role + ": a larger one costs more; its first money is part of it");
            CHECK(scalar(c, "SELECT count(*) FROM company;") == companies_before + kinds, "asking what it costs founds nothing");
            if (kind == ac::BusinessKind::Cinemas) CHECK(small.country_size == screens && small.size_most == screens / 100 * 10 / 10 * 10 + (screens % 100) / 10 / 10 * 10 && small.size_step == 10, "at most a tenth of the screens there are: " + n(small.size_most) + " of " + n(screens));
            CHECK(!quote_new(svc, kind, home, small.size_most + 1).problem.empty() && quote_new(svc, kind, home, small.size_most + 1).problem.find("has ") != std::string::npos, "not larger than that");
            // To the last coin.
            REQUIRE(leave(svc, me, small.cost_minor - 1, why));
            ac::CommandResult r = found(svc, role, "First Light " + role, home, small.size);
            CHECK(!r.ok && r.error_code == "insufficient_funds" && r.error.find("costs") != std::string::npos, "one coin is missing: " + r.error);
            CHECK(quote_new(svc, kind).problem == r.error, "the page says the same");
            REQUIRE(give(svc, me, 1, why));
            for (const std::string& bad : {std::string(), std::string(" x"), std::string("x "), std::string(49, 'x'), std::string("a\nb"), text_scalar(c, "SELECT upper(name) FROM company ORDER BY id LIMIT 1;")})
            {
                r = found(svc, role, bad, home, small.size);
                CHECK(!r.ok && r.error_code == "invalid_command", "no company is called '" + bad + "': " + r.error_code + " " + r.error);
            }
            CHECK(!found(svc, "distributor", "Good Name", home, 1).ok && !found(svc, "studio", "Good Name", home, 1).ok && !found(svc, "", "Good Name", home, 1).ok, "nothing else can be founded");
            CHECK(!found(svc, role, "Good Name", 999'999, small.size).ok && !found(svc, role, "Good Name", home, 0).ok && !found(svc, role, "Good Name", home, -5).ok, "in a country, of some size");
            const std::int64_t before = cash_of(svc, me), book = balance(c, me, "1500");
            r = found(svc, role, "First Light " + role, home, small.size);
            CHECK(r.ok, "founded: " + r.error);
            ++kinds;
            const ac::Business b = company(svc, r.entity_id);
            CHECK(cash_of(svc, me) == before - small.cost_minor && balance(c, me, "1500") == book + small.cost_minor, "the studio paid exactly what was said");
            CHECK(cash_of(svc, b.id) == local_money(b, b.fixed) * ac::business_rules(kind).reserve_months / 12 && cash_of(svc, b.id) == -balance(c, b.id, "3000") && home_money(svc, b, cash_of(svc, b.id)) == small.till_minor, "and it starts with money for its first months");
            CHECK(b.owner_id == me && b.owner_name == "Lantern Hall Pictures" && b.founded_at == state_of(svc).current_minute && b.reputation == 4'000 && (b.known_years == 0 || kind == ac::BusinessKind::Streaming), "it belongs to the studio");
            CHECK(home_money(svc, b, local_money(b, b.sale())) * 100 / small.cost_minor <= 73, "whoever sells it at once loses a quarter: " + n(home_money(svc, b, local_money(b, b.sale())) * 100 / small.cost_minor));
            CHECK(!found(svc, role, "First Light " + role, home, small.size).ok, "nobody else is called like that");
            if (kind == ac::BusinessKind::Effects) CHECK(scalar(c, "SELECT teams*100000000+skill*10000+reliability FROM effects_house WHERE company_id=" + n(b.id) + ";") == 200'000'000LL + 60'006'000LL, "two teams that know their work");
            if (kind == ac::BusinessKind::Cinemas) CHECK(scalar(c, "SELECT sum(ci.screens) FROM cinema_circuit ci JOIN company co ON co.id=ci.exhibitor_id WHERE co.status='active' AND ci.market_id=" + n(home) + ";") == screens + 10, "ten new screens in the country");
            if (kind == ac::BusinessKind::Music) CHECK(scalar(c, "SELECT strength_bp FROM ancillary_buyer WHERE kind='music' AND market_id IS NULL AND genre1<>genre2 AND company_id=" + n(b.id) + ";") == 4'000, "a small label for the whole world");
        }
        REQUIRE(check_businesses(c, why));
        // How many: three effects companies, one chain in a country, one label, one platform.
        REQUIRE(give(svc, me, 4'000'000'000'000, why));
        CHECK(found(svc, "effects", "Second Sight", home, 2).ok && found(svc, "effects", "Third Eye", home, 3).ok, "three effects companies");
        ac::CommandResult r = found(svc, "effects", "Fourth Wall", home, 1);
        CHECK(!r.ok && r.error.find("3 effects companies at most") != std::string::npos && quote_new(svc, ac::BusinessKind::Effects).problem == r.error, "and no fourth: " + r.error);
        r = found(svc, "exhibitor", "Second Row", home, 10);
        CHECK(!r.ok && r.error.find("one cinema chain in a country") != std::string::npos, "one chain in a country: " + r.error);
        r = found(svc, "music", "Second Verse", scalar(c, "SELECT max(id) FROM market;"), 2);
        CHECK(!r.ok && r.error.find("one music label") != std::string::npos, "one label: " + r.error);
        const std::int64_t abroad = scalar(c, "SELECT id FROM market WHERE id<>" + n(home) + " ORDER BY id LIMIT 1;");
        CHECK(found(svc, "exhibitor", "Far Row", abroad, 20).ok, "a chain in another country");
        // Companies that exist already belong to others: nobody can buy, enlarge or sell them.
        for (const ac::BusinessKind kind : {ac::BusinessKind::Effects, ac::BusinessKind::Cinemas})
        {
            const std::int64_t other = pick(svc, kind).id;
            CHECK(other > 0 && act(svc, ac::StudioAction::SellBusiness, other).error_code == "not_owner" && act(svc, ac::StudioAction::GrowBusiness, other).error_code == "not_owner" && act(svc, ac::StudioAction::TrainBusiness, other).error_code == "not_owner",
                  "nobody sells or enlarges what is not theirs");
        }
        for (const std::int64_t id : {me, std::int64_t{0}, std::int64_t{999'999}}) CHECK(act(svc, ac::StudioAction::SellBusiness, id).error_code == "not_owner", "studios and unknown companies are nothing to sell");
        CHECK(!c.execute("UPDATE ownership SET cost_minor=2;") && !c.execute("DELETE FROM ownership;"), "who owned a company stays on record");
        return check_businesses(c, why);
    }

    bool bz004_without_work(std::string& why)
    {
        ac::CareerService svc(fresh_dir("bz004"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc);
        REQUIRE(advance_to(svc, month_start(2026, 3U) + 10 * kDay, why));
        ac::Business b;
        REQUIRE(found_for(svc, ac::BusinessKind::Effects, 0, 2, 0, b, why));
        REQUIRE(leave(svc, me, home_money(svc, b, local_money(b, b.fixed)) * 3 + money_of(svc).costs.total() * 9, why));
        // Nobody asks it: nothing but costs. First it lives on its savings, then its owner pays.
        CHECK(c.execute(("UPDATE company SET reputation=0 WHERE id=" + n(b.id) + ";").c_str()), "unknown");
        CHECK(c.execute(("UPDATE effects_contract SET status='cancelled',ended_at=signed_at WHERE house_id=" + n(b.id) + " AND status IN('signed','working');").c_str()), "without work");
        std::int64_t months = 0, covered = 0, cash = cash_of(svc, b.id);
        for (std::uint32_t m = 4U; m <= 9U; ++m)
        {
            const std::int64_t from = state_of(svc).current_minute, mine = cash_of(svc, me), running = balance(c, me, "5970"), before = balance(c, me, "5980");
            REQUIRE(advance_to(svc, month_start(2026, m), why));
            const std::int64_t own = ownership_of(c, b.id);
            const std::string last = " FROM business_month WHERE ownership_id=" + n(own) + " AND until_minute=" + n(month_start(2026, m)) + ";";
            const std::int64_t fixed = scalar(c, "SELECT fixed_minor" + last), work = scalar(c, "SELECT work_minor" + last), paid = scalar(c, "SELECT covered_minor" + last);
            const std::int64_t want = local_money(company(svc, b.id), b.fixed) * (state_of(svc).current_minute - from) / (365 * kDay);
            CHECK(fixed >= want - 1 && fixed <= want + 1, "the costs of the days since: " + n(fixed) + " / " + n(want));
            CHECK(work == 0, "no work");
            CHECK(paid == std::max<std::int64_t>(0, fixed - cash), "the owner pays what is missing: " + n(paid));
            cash = std::max<std::int64_t>(0, cash - fixed);
            CHECK(cash_of(svc, b.id) == cash, "and the company has " + n(cash));
            const std::int64_t home = balance(c, me, "5980") - before;
            CHECK(home == home_money(svc, b, paid) && cash_of(svc, me) == mine - home - (balance(c, me, "5970") - running), "in the money of the studio");
            covered += home;
            ++months;
        }
        CHECK(covered > 0 && scalar(c, "SELECT covered_minor FROM ownership;") == covered && scalar(c, "SELECT received_minor FROM ownership;") == 0, "in all: " + n(covered));
        CHECK(inbox_count(c, "business.losses") == 1, "one letter about it, not one every month: " + n(inbox_count(c, "business.losses")));
        CHECK(scalar(c, "SELECT count(*) FROM business_month;") == months, "a statement for every month");
        CHECK(!c.execute("DELETE FROM business_month;") && !c.execute("UPDATE business_month SET size=size+1;"), "which nobody changes");
        return check_businesses(c, why);
    }

    bool bz005_chain_and_label(std::string& why)
    {
        ac::CareerService svc(fresh_dir("bz005"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established, 11U), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc);
        REQUIRE(advance_to(svc, month_start(2026, 9U) + 3 * kDay, why));
        const std::int64_t abroad = scalar(c, "SELECT id FROM market WHERE id<>" + n(home_market(svc)) + " ORDER BY id LIMIT 1;");
        ac::Business b, d;
        REQUIRE(found_for(svc, ac::BusinessKind::Cinemas, abroad, quote_new(svc, ac::BusinessKind::Cinemas, abroad).size_most, 0, b, why));
        REQUIRE(found_for(svc, ac::BusinessKind::Music, 0, 8, 900'000'000'000, d, why));
        const std::int64_t start = state_of(svc).current_minute;
        for (int k = 0; k < 28; ++k)
        {
            REQUIRE(advance_to(svc, cal::start_of_next_month(state_of(svc).current_minute), why));
            REQUIRE(check_businesses(c, why));
            if (k == 13)
            {
                CHECK(inbox_count(c, "business.year") == 1, "in January a letter tells what they earned");
                CHECK(text_scalar(c, "SELECT body FROM inbox_item WHERE kind='business.year';").find("Together:") != std::string::npos, "for both together");
                for (const auto& [id, code] : {std::pair<std::int64_t, std::string>{b.id, "4300"}, {d.id, "4900"}})
                {
                    const std::string mine = " FROM business_month m JOIN ownership o ON o.id=m.ownership_id WHERE o.company_id=" + n(id) + ";";
                    const std::string booked_from = "SELECT COALESCE(sum(l.credit_minor-l.debit_minor),0) FROM journal_line l JOIN account a ON a.id=l.account_id JOIN journal_entry je ON je.id=l.entry_id WHERE a.company_id=" + n(id) + " AND a.code='" + code + "' AND je.business_group<>'archive'";
                    const std::int64_t booked = scalar(c, booked_from + " AND je.at_minute>=" + n(start) + ";"), waiting = scalar(c, booked_from + " AND je.id>(SELECT settled_entry FROM ownership WHERE company_id=" + n(id) + ");");
                    CHECK(booked >= 0 && scalar(c, "SELECT sum(m.work_minor)" + mine) == booked - waiting, "the statements have everything that was booked: " + n(booked));
                    CHECK(code != "4300" || booked > 0, "people go to the new cinemas");
                    CHECK(scalar(c, "SELECT count(*)" + mine) == 14 && scalar(c, "SELECT sum(m.own_minor)" + mine) == 0, "fourteen months, no film of the owner");
                    CHECK(-balance(c, id, "4310") == scalar(c, "SELECT sum(m.extra_minor)" + mine) && -balance(c, id, "4310") > 0, "what comes on top is in the books: snacks, or records");
                    const std::int64_t income = scalar(c, "SELECT sum(m.work_minor+m.extra_minor)" + mine), profit = scalar(c, "SELECT sum(m.work_minor+m.extra_minor-m.fixed_minor-m.running_minor)" + mine);
                    const ac::Business& x = id == b.id ? b : d;
                    std::printf("       a new %s in %s: takes %lld%% of a usual year in twelve months, keeps %lld%% of it\n", code == "4300" ? "chain" : "label", x.market_code.c_str(),
                                (long long)(income / 100 * 12 / 14 / std::max<std::int64_t>(1, local_money(x, x.work + x.extra) / 10'000)), (long long)(profit * 100 / income));
                }
            }
        }
        CHECK(scalar(c, "SELECT count(*) FROM business_month m JOIN ownership o ON o.id=m.ownership_id WHERE o.kind='exhibitor' AND m.extra_minor<>m.work_minor*30/100;") == 0, "snacks are thirty of every hundred the tickets bring");
        CHECK(scalar(c, "SELECT count(DISTINCT m.extra_minor*1000/m.fixed_minor) FROM business_month m JOIN ownership o ON o.id=m.ownership_id WHERE o.kind='music';") > 12, "some months have a hit, others do not");
        // The year they were founded in is not a full one.
        CHECK(scalar(c, "SELECT count(*) FROM business_year WHERE company_id IN(" + n(b.id) + "," + n(d.id) + ") AND year=2026;") == 0 && scalar(c, "SELECT count(*) FROM business_year WHERE company_id IN(" + n(b.id) + "," + n(d.id) + ") AND year=2027;") == 2, "their first full year is the next one");
        const std::int64_t work = scalar(c, "SELECT count(*) FROM ancillary_grant WHERE grantee_id=" + n(d.id) + ";"), paid = scalar(c, "SELECT COALESCE(sum(l.debit_minor-l.credit_minor),0) FROM journal_line l JOIN account a ON a.id=l.account_id WHERE a.company_id=" + n(d.id) + " AND a.code='5900';");
        std::printf("       the label signed the music of %lld films of others and paid %lld for it\n", (long long)work, (long long)paid);
        CHECK(scalar(c, "SELECT received_minor FROM ownership WHERE company_id=" + n(b.id) + ";") > 0 && -balance(c, me, "4750") > 0, "the chain sends its profit home");
        return true;
    }

    bool bz006_no_money(std::string& why)
    {
        ac::CareerService svc(fresh_dir("bz006"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc);
        REQUIRE(advance_to(svc, month_start(2026, 3U) + 10 * kDay, why));
        ac::Business b;
        REQUIRE(found_for(svc, ac::BusinessKind::Effects, 0, 3, 0, b, why));
        CHECK(c.execute(("UPDATE company SET reputation=0 WHERE id=" + n(b.id) + ";").c_str()) &&
                  c.execute(("UPDATE effects_contract SET status='cancelled',ended_at=signed_at WHERE house_id=" + n(b.id) + " AND status IN('signed','working');").c_str()),
              "without work");
        CHECK(cash_of(svc, b.id) == 0 || give(svc, b.id, -cash_of(svc, b.id), why), "without savings");
        REQUIRE(advance_to(svc, month_start(2026, 4U), why));
        const std::int64_t first = scalar(c, "SELECT unpaid_minor FROM ownership;");
        CHECK(first > 0 && scalar(c, "SELECT unpaid_since FROM ownership;") == month_start(2026, 4U) && inbox_count(c, "business.bills") == 1, "the bills wait, and a letter says so");
        CHECK(-balance(c, b.id, "2200") == first && balance(c, me, "5980") == 0, "nothing was paid");
        ac::BusinessesView v;
        std::string e;
        CHECK(ac::businesses_view(c, me, state_of(svc).current_minute, v, &e) && v.owned.size() == 1U && v.owned[0].unpaid_local_minor == first && v.owned[0].lost_at == month_start(2026, 4U) + 360 * kDay, "the page tells until when: " + e);
        REQUIRE(advance_to(svc, month_start(2026, 5U), why));
        CHECK(scalar(c, "SELECT unpaid_minor FROM ownership;") > first && scalar(c, "SELECT unpaid_since FROM ownership;") == month_start(2026, 4U), "more bills, the first one is still the oldest");
        REQUIRE(check_businesses(c, why));
        // Money comes back: everything is paid at once.
        const std::int64_t open = scalar(c, "SELECT unpaid_minor FROM ownership;");
        REQUIRE(leave(svc, me, home_money(svc, b, open) * 3 + money_of(svc).costs.total() * 2, why));
        REQUIRE(advance_to(svc, month_start(2026, 6U), why));
        CHECK(scalar(c, "SELECT unpaid_minor FROM ownership;") == 0 && scalar(c, "SELECT unpaid_since IS NULL FROM ownership;") == 1 && balance(c, b.id, "2200") == 0, "the bills are paid");
        // And now a whole year without any.
        REQUIRE(leave(svc, me, 0, why));
        CHECK(cash_of(svc, b.id) == 0 || give(svc, b.id, -cash_of(svc, b.id), why), "without savings");
        for (int k = 0; k < 14 && scalar(c, "SELECT ended_at IS NULL FROM ownership;") == 1; ++k)
        {
            REQUIRE(advance_to(svc, cal::start_of_next_month(state_of(svc).current_minute) - 1, why));
            REQUIRE(leave(svc, me, 0, why));
            REQUIRE(advance_to(svc, state_of(svc).current_minute + 1, why));
        }
        CHECK(text_scalar(c, "SELECT end_reason FROM ownership;") == "lost" && inbox_count(c, "business.lost") == 1, "its creditors took it");
        const std::int64_t months = (scalar(c, "SELECT ended_at FROM ownership;") - month_start(2026, 7U)) / kDay;
        CHECK(months >= 360 && months <= 395, "after a year: " + n(months) + " days");
        CHECK(balance(c, me, "1500") == 0 && balance(c, me, "5990") == scalar(c, "SELECT cost_minor FROM ownership;") && balance(c, b.id, "2200") == 0, "the studio lost what it paid, and owes nothing for it");
        CHECK(company(svc, b.id).id == b.id && company(svc, b.id).owner_id == 0, "the company goes on");
        return check_businesses(c, why);
    }

    bool bz007_selling(std::string& why)
    {
        ac::CareerService svc(fresh_dir("bz007"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established, 3U), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc);
        REQUIRE(advance_to(svc, month_start(2026, 5U) + 4 * kDay, why));
        ac::Business b;
        REQUIRE(found_for(svc, ac::BusinessKind::Cinemas, 0, 200, 1'000'000, b, why));
        std::int64_t paid = balance(c, me, "1500");
        const std::int64_t start = cash_of(svc, me);
        // Founded and sold on the same day: more than a quarter of the money is gone, nothing else happens.
        CHECK(act(svc, ac::StudioAction::SellBusiness, b.id).ok, "sold the same day");
        const std::int64_t back = cash_of(svc, me) - start;
        CHECK(back == home_money(svc, b, local_money(b, b.sale())) && back * 100 / paid >= 71 && back * 100 / paid <= 72, "90 for what cost 125: " + n(back) + " of " + n(paid));
        CHECK(balance(c, me, "1500") == 0 && balance(c, me, "5990") == paid - back && scalar(c, "SELECT count(*) FROM business_month m JOIN ownership o ON o.id=m.ownership_id WHERE o.owner_id=" + kPlayer + ";") == 0, "the books say so");
        CHECK(!act(svc, ac::StudioAction::SellBusiness, b.id).ok, "only once");
        CHECK(company(svc, b.id).id == b.id && company(svc, b.id).owner_id == 0, "the company goes on without the studio");
        CHECK(!found(svc, "exhibitor", b.name, b.home, 10).ok, "and keeps its name");
        const std::int64_t first = b.id;
        // Another one, for a year and a bit; the days since the last statement count as well.
        REQUIRE(found_for(svc, ac::BusinessKind::Cinemas, 0, 200, paid * 3, b, why));
        CHECK(b.id != first, "a new company");
        REQUIRE(advance_to(svc, month_start(2027, 8U) + 16 * kDay, why));
        const std::int64_t cash = cash_of(svc, me), received = -balance(c, me, "4750"), covered = balance(c, me, "5980"), months = scalar(c, "SELECT count(*) FROM business_month m JOIN ownership o ON o.id=m.ownership_id WHERE o.owner_id=" + kPlayer + ";");
        const ac::Business later = company(svc, b.id);
        CHECK(act(svc, ac::StudioAction::SellBusiness, b.id).ok, "sold in the middle of a month");
        CHECK(scalar(c, "SELECT count(*) FROM business_month m JOIN ownership o ON o.id=m.ownership_id WHERE o.owner_id=" + kPlayer + ";") == months + 1, "with a last statement");
        const std::int64_t sold = scalar(c, "SELECT sold_minor FROM ownership WHERE owner_id=" + kPlayer + " ORDER BY id DESC LIMIT 1;"), days = scalar(c, "SELECT fixed_minor FROM business_month m JOIN ownership o ON o.id=m.ownership_id WHERE o.owner_id=" + kPlayer + " ORDER BY until_minute DESC LIMIT 1;") * 365 / local_money(later, later.fixed);
        CHECK(days >= 15 && days <= 16, "for sixteen days: " + n(days));
        CHECK(cash_of(svc, me) == cash + sold + (-balance(c, me, "4750") - received) - (balance(c, me, "5980") - covered), "the price and the last profit");
        CHECK(sold == home_money(svc, later, local_money(later, later.sale())), "the price of that day");
        CHECK(balance(c, me, "5990") - (paid - back) + balance(c, me, "4760") == scalar(c, "SELECT cost_minor FROM ownership WHERE owner_id=" + kPlayer + " ORDER BY id DESC LIMIT 1;") - sold, "a loss or a gain against what it had cost");
        const std::int64_t left = cash_of(svc, b.id);
        REQUIRE(advance_to(svc, month_start(2027, 10U), why));
        CHECK(cash_of(svc, b.id) >= left, "it keeps what it earns: " + n(left) + " / " + n(cash_of(svc, b.id)));
        CHECK(balance(c, me, "1500") == 0 && scalar(c, "SELECT count(*) FROM ownership WHERE owner_id=" + kPlayer + ";") == 2, "it goes on alone, and its owners stay on record");
        return check_businesses(c, why);
    }

    bool bz008_growing(std::string& why)
    {
        ac::CareerService svc(fresh_dir("bz008"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established, 21U), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc);
        REQUIRE(advance_to(svc, month_start(2026, 2U) + 4 * kDay, why));
        ac::Business fx, chain, label;
        REQUIRE(found_for(svc, ac::BusinessKind::Effects, 0, 2, 0, fx, why));
        REQUIRE(found_for(svc, ac::BusinessKind::Cinemas, 0, 100, 0, chain, why));
        REQUIRE(found_for(svc, ac::BusinessKind::Music, 0, 4, 0, label, why));
        for (const ac::Business& b : {fx, chain, label})
        {
            REQUIRE(leave(svc, me, home_money(svc, b, local_money(b, b.step_cost + b.train_cost + b.fixed)) * 4 + 1000, why));
            const std::int64_t cost = home_money(svc, b, local_money(b, b.step_cost)), cash = cash_of(svc, me), book = balance(c, me, "1500");
            const ac::CommandResult r = act(svc, ac::StudioAction::GrowBusiness, b.id);
            CHECK(r.ok, "grow " + b.name + ": " + r.error);
            const ac::Business after = company(svc, b.id);
            CHECK(cost > 0 && cash_of(svc, me) == cash - cost && balance(c, me, "1500") == book + cost, "it costs what was said");
            CHECK(after.size == b.size + (b.kind == ac::BusinessKind::Cinemas ? 25 : 1), "one more team or artist, a quarter more screens: " + n(after.size));
            CHECK(home_money(svc, b, local_money(b, after.sale() - b.sale())) < cost, "nobody gets rich by building and selling");
            if (b.kind != ac::BusinessKind::Cinemas) CHECK(after.train_cost > 0 && after.step_cost > 0, "and so does the next one");
            CHECK(act(svc, ac::StudioAction::GrowBusiness, b.id).error.find("Possible again from") != std::string::npos, "not twice in a row");
        }
        CHECK(scalar(c, "SELECT strength_bp FROM ancillary_buyer WHERE company_id=" + n(label.id) + ";") == ac::label_strength_bp(5) && scalar(c, "SELECT artists FROM music_label WHERE company_id=" + n(label.id) + ";") == 5, "a label with more artists sells more");
        const ac::Business grown = company(svc, fx.id);
        CHECK(act(svc, ac::StudioAction::TrainBusiness, fx.id).ok, "training");
        const ac::Business trained = company(svc, fx.id);
        CHECK(trained.sale() - grown.sale() < grown.train_cost, "training costs more than it adds to the price of the company");
        CHECK(trained.skill == 6'600 && trained.reliability == 6'300 && trained.reputation == 4'300, "better work, fewer delays, a better name");
        CHECK(act(svc, ac::StudioAction::TrainBusiness, label.id).ok && company(svc, label.id).reputation == 4'600, "a label makes itself known");
        CHECK(company(svc, label.id).extra > label.extra * 5 / 4, "and sells more records");
        CHECK(!act(svc, ac::StudioAction::TrainBusiness, fx.id).ok && !act(svc, ac::StudioAction::TrainBusiness, label.id).ok && !act(svc, ac::StudioAction::TrainBusiness, chain.id).ok, "once a year, and not for cinemas");
        REQUIRE(advance_days(svc, 181, why));
        REQUIRE(leave(svc, me, 0, why));
        CHECK(act(svc, ac::StudioAction::GrowBusiness, fx.id).error_code == "insufficient_funds", "without money there is no new team");
        CHECK(c.execute(("UPDATE effects_house SET teams=12 WHERE company_id=" + n(fx.id) + ";").c_str()) && act(svc, ac::StudioAction::GrowBusiness, fx.id).error.find("as many teams") != std::string::npos, "twelve teams are enough");
        CHECK(c.execute(("UPDATE music_label SET artists=20 WHERE company_id=" + n(label.id) + ";").c_str()) && act(svc, ac::StudioAction::GrowBusiness, label.id).error.find("as many artists") != std::string::npos, "and twenty artists");
        const std::int64_t others = scalar(c, "SELECT sum(screens) FROM cinema_circuit WHERE exhibitor_id<>" + n(chain.id) + " AND market_id=" + n(chain.home) + ";") / 3;
        CHECK(c.execute(("UPDATE cinema_circuit SET screens=" + n(others) + ",venues=1 WHERE exhibitor_id=" + n(chain.id) + ";").c_str()) && act(svc, ac::StudioAction::GrowBusiness, chain.id).error.find("a quarter of all screens") != std::string::npos, "and a quarter of a country's screens");
        // Its owner decides how large it is: a year without work changes nothing.
        CHECK(c.execute(("UPDATE company SET reputation=0 WHERE id=" + n(fx.id) + ";").c_str()), "unknown");
        REQUIRE(give(svc, me, home_money(svc, fx, local_money(fx, fx.fixed)) * 400 + home_money(svc, chain, local_money(chain, chain.fixed)) * others / 25, why));
        REQUIRE(advance_to(svc, month_start(2027, 1U) + kDay, why));
        CHECK(company(svc, fx.id).size == 12 && company(svc, chain.id).size == others, "teams are not sent away and halls not closed without asking");
        return check_businesses(c, why);
    }

    bool bz009_own_films(std::string& why)
    {
        ac::CareerService a(fresh_dir("bz009a"));
        REQUIRE(create(a, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        const std::int64_t film = make_film(a, "Paper Lanterns", "drama", "low", why);
        REQUIRE(film != 0);
        CHECK(force_quality(a.writer(), film, 8600), "quality");
        // The same chain in both worlds; in the first one the studio has sold it.
        ac::Business chain;
        const std::int64_t home = home_market(a), me = player_of(a);
        REQUIRE(found_for(a, ac::BusinessKind::Cinemas, 0, quote_new(a, ac::BusinessKind::Cinemas).size_most, 900'000'000'000, chain, why));
        REQUIRE(advance_to(a, month_start(cal::date_from_minute(state_of(a).current_minute).year + 1, 1U) + 4 * kDay, why)); // so that the film opens in the first full year
        ac::CareerService b(fresh_dir("bz009b"));
        REQUIRE(twin(a, g_test_dir / "bz009a", b, why));
        CHECK(act(a, ac::StudioAction::SellBusiness, chain.id).ok, "sold in one of them");
        const std::int64_t release = friday_after(a, 35), partner = accepting_distributor(a, film, home);
        CHECK(partner > 0 && plan_release(a, film, release, {{home, partner}}).ok && plan_release(b, film, release, {{home, partner}}).ok, "the same plan in both worlds");
        for (ac::CareerService* s : {&a, &b}) CHECK(force_audience(s->writer(), film, home, 5200, 6000, state_of(*s).current_minute + 1), "audience");
        std::int64_t more = 0, weeks = 0;
        for (int w = 0; w < 12; ++w)
        {
            const std::int64_t day = release + w * 7 * kDay;
            REQUIRE(advance_to(a, day + kDay, why) && advance_to(b, day + kDay, why));
            const std::string screens = "SELECT COALESCE(sum(p.screens),0) FROM programme_week p JOIN exhibition_agreement x ON x.id=p.agreement_id JOIN cinema_circuit ci ON ci.id=x.circuit_id WHERE ci.exhibitor_id=" + n(chain.id) +
                                        " AND x.run_id=(SELECT id FROM release_run WHERE project_id=" + n(film) + ") AND p.week_start=" + n(day) + ";";
            const std::int64_t without = scalar(a.writer(), screens), with = scalar(b.writer(), screens);
            CHECK(with * 2 <= chain.size + 1, "never more than half of its screens");
            CHECK(with >= without, "never fewer than others would give it: " + n(with) + " / " + n(without));
            more += with - without;
            if (with > 0) ++weeks;
        }
        CHECK(more > 0 && weeks > 0, "its own cinemas give it more screens: " + n(more) + " in all weeks");
        std::printf("       own cinemas: %lld more screens in twelve weeks, shown for %lld weeks\n", (long long)more, (long long)weeks);
        REQUIRE(advance_to(b, release + 130 * kDay, why));
        const std::int64_t gross_a = scalar(a.writer(), "SELECT sum(admissions_total) FROM release_market;"), gross_b = scalar(b.writer(), "SELECT sum(admissions_total) FROM release_market;");
        CHECK(gross_a > 0 && gross_b > 0, "both were seen");
        const std::string mine = "SELECT COALESCE(sum(m.own_minor),0) FROM business_month m JOIN ownership o ON o.id=m.ownership_id WHERE o.company_id=";
        CHECK(scalar(b.writer(), mine + n(chain.id) + ";") > 0, "the statements know which money came from the studio's own film");
        CHECK(scalar(b.writer(), "SELECT count(*) FROM business_month WHERE own_minor>work_minor;") == 0, "never more than all of it");
        // Nobody pays for work a company did for its owner.
        REQUIRE(advance_to(b, month_start(cal::date_from_minute(state_of(b).current_minute).year + 1, 1U) + kDay, why));
        const std::int64_t year = cal::date_from_minute(state_of(b).current_minute).year - 1;
        const std::string from = n(month_start(static_cast<std::int32_t>(year), 1U)), to = n(month_start(static_cast<std::int32_t>(year + 1), 1U));
        const std::int64_t all = scalar(b.writer(), "SELECT COALESCE(sum(l.credit_minor-l.debit_minor),0) FROM journal_line l JOIN account x ON x.id=l.account_id JOIN journal_entry je ON je.id=l.entry_id WHERE x.company_id=" + n(chain.id) +
                                                        " AND x.code='4300' AND je.business_group<>'archive' AND je.at_minute>=" + from + " AND je.at_minute<" + to + ";");
        const std::int64_t own = scalar(b.writer(), "SELECT COALESCE(sum(l.credit_minor-l.debit_minor),0) FROM journal_line l JOIN account x ON x.id=l.account_id JOIN journal_entry je ON je.id=l.entry_id JOIN release_run r ON je.business_group='release:'||r.id "
                                                        "WHERE r.producer_id=" + n(me) + " AND x.company_id=" + n(chain.id) + " AND x.code='4300' AND je.at_minute>=" + from + " AND je.at_minute<" + to + ";");
        const std::int64_t price = scalar(b.writer(), "SELECT CAST(avg(avg_ticket_price_minor) AS INTEGER) FROM market_snapshot WHERE market_id=" + n(home) + " AND at_minute>=" + from + " AND at_minute<" + to + ";");
        CHECK(own > 0 && scalar(b.writer(), "SELECT income_tickets FROM business_year WHERE company_id=" + n(chain.id) + " AND year=" + n(year) + ";") == (all - own) / price, "a buyer pays for what it earned from others: " + n(own) + " of " + n(all));
        return check_businesses(b.writer(), why);
    }

    bool bz010_own_effects(std::string& why)
    {
        ac::CareerService svc(fresh_dir("bz010"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc);
        // One nobody would think of first.
        ac::Business own_house;
        REQUIRE(found_for(svc, ac::BusinessKind::Effects, scalar(c, "SELECT max(id) FROM market WHERE id<>" + n(home_market(svc)) + ";"), 4, 900'000'000'000, own_house, why));
        const std::int64_t id = own_house.id;
        CHECK(c.execute(("UPDATE company SET reputation=0 WHERE id=" + n(id) + ";").c_str()) && c.execute("UPDATE effects_house SET teams=12;"), "unknown, with teams free");
        std::int64_t bid = 0, others = 0;
        for (int k = 0; k < 4; ++k)
        {
            const std::int64_t film = create_project(svc, "Glass Harbour " + n(k + 1), "science_fiction", "mid", why);
            REQUIRE(film != 0);
            ac::StudioArgs a = project_args(film);
            a.level = 1;
            const ac::CommandResult r = studio(svc, ac::StudioAction::AskEffects, a);
            CHECK(r.ok, "ask: " + r.error);
            REQUIRE(advance_days(svc, ac::kBidDaysHi + 1, why));
            bid = scalar(c, "SELECT b.id FROM effects_bid b JOIN effects_request x ON x.id=b.request_id WHERE x.project_id=" + n(film) + " AND b.house_id=" + n(id) + ";");
            CHECK(bid > 0, "its own company always names a price");
            if (k == 0) others = scalar(c, "SELECT min(b.id) FROM effects_bid b JOIN effects_request x ON x.id=b.request_id WHERE x.project_id=" + n(film) + " AND b.house_id<>" + n(id) + ";");
            if (k == 0)
            {
                // The studio is free to give the work to somebody else.
                ac::StudioArgs t;
                t.bid_id = others;
                const ac::CommandResult given = studio(svc, ac::StudioAction::AcceptEffects, t);
                CHECK(others > 0 && given.ok && scalar(c, "SELECT count(*) FROM effects_contract WHERE house_id<>" + n(id) + " AND status IN('signed','working') AND project_id=" + n(film) + ";") == 1, "another company does the first film: " + given.error);
            }
            CHECK(scalar(c, "SELECT count(*) FROM effects_bid b JOIN effects_request x ON x.id=b.request_id WHERE x.project_id=" + n(film) + ";") > 1, "and others do as well");
        }
        ac::StudioArgs a;
        a.bid_id = bid;
        a.amount_minor = scalar(c, "SELECT price_minor*9/10 FROM effects_bid WHERE id=" + n(bid) + ";");
        ac::CommandResult r = studio(svc, ac::StudioAction::BargainEffects, a);
        CHECK(!r.ok && r.error.find("belongs to your studio") != std::string::npos, "no bargaining with oneself: " + r.error);
        a.amount_minor = 0;
        r = studio(svc, ac::StudioAction::AcceptEffects, a);
        CHECK(r.ok, "accept: " + r.error);
        const std::int64_t paid = scalar(c, "SELECT sum(paid_minor) FROM effects_contract WHERE house_id=" + n(id) + " AND status IN('signed','working');");
        REQUIRE(advance_to(svc, cal::start_of_next_month(state_of(svc).current_minute), why));
        const std::int64_t work = scalar(c, "SELECT work_minor FROM business_month ORDER BY until_minute DESC LIMIT 1;"), own = scalar(c, "SELECT own_minor FROM business_month ORDER BY until_minute DESC LIMIT 1;");
        CHECK(paid > 0 && own > 0 && own <= work && std::llabs(home_money(svc, company(svc, id), own) - paid) <= paid / 50 + 2, "what the film paid arrives there: " + n(own) + " / " + n(paid));
        const pc::QueryPage bids = pc::query_page(c, request("effects_bids", scalar(c, "SELECT x.project_id FROM effects_bid b JOIN effects_request x ON x.id=b.request_id WHERE b.id=" + n(bid) + ";")));
        std::int64_t marked = 0;
        for (const pc::QueryRow& row : bids.rows) marked += int_of(row, "house_mine");
        CHECK(bids.ok && marked == 1, "the table marks it: " + bids.error);
        return check_businesses(c, why);
    }

    /** Rivals with a lot of money found nothing, in a world where the player does. */
    bool bz011_only_the_player(std::string& why)
    {
        ac::CareerService svc(fresh_dir("bz011"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc);
        const std::string studios = "SELECT company_id FROM studio_profile WHERE company_id<>" + kPlayer + " ORDER BY company_id";
        const std::int64_t count = scalar(c, "SELECT count(*) FROM (" + studios + ");");
        for (std::int64_t k = 0; k < count; ++k)
        {
            const std::int64_t id = scalar(c, studios + " LIMIT 1 OFFSET " + n(k) + ";");
            REQUIRE(give(svc, id, cash_of(svc, id) * 40, why));
        }
        const std::string others = "SELECT count(DISTINCT r.role) FROM company co JOIN company_role r ON r.company_id=co.id WHERE co.status='active' AND r.role IN('effects','exhibitor','music','ott') AND NOT EXISTS(SELECT 1 FROM ownership o WHERE o.company_id=co.id);";
        std::int64_t mine = 0;
        for (const ac::BusinessKind kind : kAllKinds)
        {
            ac::Business b;
            REQUIRE(found_for(svc, kind, 0, 0, 50'000'000'000, b, why));
            ++mine;
        }
        for (int y = 1; y <= 3; ++y)
        {
            REQUIRE(advance_to(svc, month_start(2026 + y, 1U) + kDay, why));
            REQUIRE(check_businesses(c, why));
        }
        CHECK(scalar(c, "SELECT count(*) FROM ownership;") == mine && scalar(c, "SELECT count(*) FROM ownership WHERE owner_id=" + n(me) + ";") == mine, "nobody but the player owns a company");
        CHECK(scalar(c, others) == 4, "there are companies of every kind that belong to nobody");
        for (int k = 0; k < 40; ++k)
        {
            const std::string gone = text_scalar(c, "SELECT co.name||' '||r.role||' '||co.status FROM company co JOIN company_role r ON r.company_id=co.id WHERE co.status<>'active' AND r.role<>'studio' ORDER BY co.id LIMIT 1 OFFSET " + n(k) + ";");
            if (gone.empty()) break;
            std::printf("       closed: %s\n", gone.c_str());
        }
        CHECK(scalar(c, "SELECT count(*) FROM effects_contract k JOIN effects_house h ON h.company_id=k.house_id WHERE NOT EXISTS(SELECT 1 FROM ownership o WHERE o.company_id=k.house_id);") > 0, "and they work for the films of rivals");
        std::printf("       work of the player's own companies for rivals in three years: %lld effects contracts, %lld soundtracks, %lld films on the platform\n",
                    (long long)scalar(c, "SELECT count(*) FROM effects_contract k JOIN ownership o ON o.company_id=k.house_id;"), (long long)scalar(c, "SELECT count(*) FROM ancillary_grant g JOIN ownership o ON o.company_id=g.grantee_id;"),
                    (long long)scalar(c, "SELECT count(*) FROM rights_grant g JOIN ownership o ON o.company_id=g.grantee_id WHERE g.state<>'draft';"));
        return true;
    }

    /** A platform of the studio's own: its members, its films, what it costs, and the choice between it and others. */
    bool bz012_own_platform(std::string& why)
    {
        ac::CareerService svc(fresh_dir("bz012"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc), home = home_market(svc);
        REQUIRE(advance_to(svc, month_start(2026, 2U) + 4 * kDay, why));
        const ac::FoundingQuote one = quote_new(svc, ac::BusinessKind::Streaming), four = quote_new(svc, ac::BusinessKind::Streaming, home, 4);
        CHECK(one.size == 1 && one.size_least == 1 && one.size_most == 4 && !one.countries.empty() && one.countries.find(" and ") == std::string::npos && four.countries.find(" and ") != std::string::npos, "one to four countries: " + four.countries);
        CHECK(four.cost_minor > one.cost_minor && four.month_minor > one.month_minor && four.income_minor > one.income_minor, "more countries cost and bring more");
        ac::Business b;
        REQUIRE(found_for(svc, ac::BusinessKind::Streaming, 0, 2, 0, b, why));
        REQUIRE(give(svc, me, 900'000'000'000, why));
        const std::string members = "SELECT COALESCE(sum((SELECT s.subscribers FROM platform_subscribers s WHERE s.platform_id=pm.platform_id AND s.market_id=pm.market_id ORDER BY s.at_minute DESC LIMIT 1)),0) FROM platform_market pm WHERE pm.platform_id";
        const std::int64_t first = scalar(c, members + "=" + n(b.id) + ";"), all_before = scalar(c, members + "<>" + n(b.id) + " AND pm.market_id IN(SELECT market_id FROM platform_market WHERE platform_id=" + n(b.id) + ");");
        CHECK(first > 0 && first == b.members && first * 100 < all_before * 4 && first * 100 > all_before * 2, "three of a hundred members try it: " + n(first) + " of " + n(all_before));
        CHECK(b.work == 0 && b.extra > 0 && b.markets.size() == 2U && b.next_market > 0 && !b.next_country.empty() && b.titles == 0, "a platform in two countries, without films");
        ac::CommandResult r = found(svc, "ott", "Second Screen", home, 1);
        CHECK(!r.ok && r.error.find("one streaming platform") != std::string::npos, "a studio has one: " + r.error);

        // Members pay, and its people ask for the films of others.
        REQUIRE(advance_to(svc, month_start(2026, 3U), why));
        const std::int64_t paid = -balance(c, b.id, "4700"), until = scalar(c, "SELECT until_minute FROM business_month;");
        const std::int64_t want = local_money(b, b.extra) / 365 * (until - b.founded_at) / kDay;
        CHECK(std::llabs(paid - want) <= want / 100 && scalar(c, "SELECT extra_minor FROM business_month;") == paid && scalar(c, "SELECT work_minor+own_minor FROM business_month;") == 0, "what members paid: " + n(paid) + " / " + n(want));
        REQUIRE(advance_to(svc, month_start(2026, 12U) + 3 * kDay, why));
        REQUIRE(check_businesses(c, why));
        const std::string of_platform = " FROM rights_grant g WHERE g.state<>'draft' AND g.grantee_id=" + n(b.id);
        const std::int64_t others = scalar(c, "SELECT count(*)" + of_platform + ";"), fees = scalar(c, "SELECT COALESCE(sum(platform_minor),0) FROM license_payment p JOIN rights_grant g ON g.id=p.grant_id WHERE p.state='paid' AND g.grantee_id=" + n(b.id) + ";");
        CHECK(others >= 3 && scalar(c, "SELECT count(*)" + of_platform + " AND g.grantor_id=" + n(me) + ";") == 0, "it has films of other studios: " + n(others));
        CHECK(fees == balance(c, b.id, "5700") && balance(c, b.id, "5800") == 0, "and paid for them");
        CHECK(scalar(c, "SELECT sum(running_minor) FROM business_month;") >= fees * 9 / 10, "its statements know that");

        // A film of its owner: signed at once, for what the owner asks, as long as the platform has it.
        const std::int64_t film = make_film(svc, "Home Harbour", "thriller", "mid", why);
        REQUIRE(film != 0);
        const std::int64_t movie = scalar(c, "SELECT id FROM movie WHERE project_id=" + n(film) + ";");
        ac::StudioArgs a;
        a.movie_id = movie;
        a.platform_id = b.id;
        a.markets = company(svc, b.id).markets;
        a.languages = {text_scalar(c, "SELECT mk.language_code FROM market mk WHERE mk.id=" + n(home) + ";")};
        a.starts_at = cal::start_of_day(state_of(svc).current_minute) + 20 * kDay;
        a.months = 24;
        a.exclusive = false;
        a.payment_plan = "signing";
        a.amount_minor = 0;
        const auto quoted = [&](const ac::StudioArgs& args) {
            ac::LicenseQuote q;
            std::string e;
            if (!ac::license_quote(c, me, args.movie_id, args.platform_id, ac::license_terms_from(args), state_of(svc).current_minute, q, &e)) q.problem = "failed: " + e;
            return q;
        };
        ac::LicenseQuote q = quoted(a);
        CHECK(q.own && q.problem.empty() && q.can_pay_minor > 0, "its own platform: " + q.problem);
        a.amount_minor = q.can_pay_minor + q.can_pay_minor / 100 + 100;
        CHECK(quoted(a).problem.find("has only") != std::string::npos, "it cannot pay more than it has");
        r = studio(svc, ac::StudioAction::OfferLicense, a);
        CHECK(!r.ok && r.error_code == "insufficient_funds" && scalar(c, "SELECT count(*) FROM license_negotiation WHERE platform_id=" + n(b.id) + " AND producer_id=" + n(me) + ";") == 0, "and says so: " + r.error_code + " " + r.error);
        a.amount_minor = std::max<std::int64_t>(1'000, q.can_pay_minor / 4);
        const std::int64_t mine = cash_of(svc, me), theirs = cash_of(svc, b.id);
        r = studio(svc, ac::StudioAction::OfferLicense, a);
        CHECK(r.ok && scalar(c, "SELECT count(*)" + of_platform + " AND g.movie_id=" + n(movie) + ";") == 1, "signed the same minute: " + r.error);
        CHECK(cash_of(svc, me) == mine + a.amount_minor && std::llabs(home_money(svc, b, theirs - cash_of(svc, b.id)) - a.amount_minor) <= a.amount_minor / 100 + 2, "and paid");
        // Nobody is bound to it: another platform can have the same film as well.
        const std::int64_t other = scalar(c, "SELECT f.company_id FROM platform_profile f JOIN company co ON co.id=f.company_id WHERE co.status='active' AND f.company_id<>" + n(b.id) +
                                                 " AND EXISTS(SELECT 1 FROM platform_market pm WHERE pm.platform_id=f.company_id AND pm.market_id=" + n(home) + ") ORDER BY 1 LIMIT 1;");
        ac::StudioArgs o = a;
        o.platform_id = other;
        o.markets = {home};
        q = quoted(o);
        CHECK(other > 0 && !q.own && q.problem.empty() && q.high_minor > 0, "others name what they would pay: " + q.problem);
        o.amount_minor = std::max<std::int64_t>(1, q.low_minor);
        r = studio(svc, ac::StudioAction::OfferLicense, o);
        CHECK(r.ok && scalar(c, "SELECT status='open' AND awaiting='platform' FROM license_negotiation WHERE platform_id=" + n(other) + " AND movie_id=" + n(movie) + ";") == 1, "which has to think about it: " + r.error);
        const pc::QueryPage list = pc::query_page(c, request("platforms"));
        std::int64_t marked = 0;
        for (const pc::QueryRow& row : list.rows) marked += int_of(row, "is_mine") == 1 && int_of(row, "id") == b.id ? 1 : 0;
        CHECK(list.ok && marked == 1 && list.rows.size() >= 2U, "the list of platforms marks it: " + list.error);

        // Films bring members, and those are missing elsewhere.
        {
            const ac::Business now = company(svc, b.id);
            REQUIRE(leave(svc, me, home_money(svc, now, local_money(now, now.step_cost + now.train_cost)) * 2, why));
        }
        r = act(svc, ac::StudioAction::GrowBusiness, b.id);
        CHECK(r.ok, "one more country: " + r.error);
        r = act(svc, ac::StudioAction::TrainBusiness, b.id);
        CHECK(r.ok, "and a campaign: " + r.error);
        const ac::Business larger = company(svc, b.id);
        CHECK(larger.size == 3 && larger.markets.size() == 3U && std::find(larger.markets.begin(), larger.markets.end(), b.next_market) != larger.markets.end() && larger.next_market != b.next_market && larger.reputation == 4'600, "in the country that was announced");
        REQUIRE(advance_to(svc, month_start(2028, 1U) + kDay, why));
        REQUIRE(check_businesses(c, why));
        const ac::Business later = company(svc, b.id);
        const std::string share = "SELECT share_bp FROM platform_market WHERE platform_id=" + n(b.id) + " AND market_id=" + n(home) + ";";
        CHECK(later.titles >= 5 && later.own_titles == 1 && later.members > first * 3 / 2 && scalar(c, share) > ac::kPlatformFirstShareBp, "with films it grows: " + n(later.titles) + " films, " + n(first) + " -> " + n(later.members) + " members, share " + n(scalar(c, share)));
        CHECK(scalar(c, "SELECT max(x) FROM (SELECT sum(share_bp) AS x FROM platform_market WHERE platform_id=" + n(b.id) + " GROUP BY market_id);") <= ac::kPlatformMostShareBp, "never beyond the most it can have");
        std::printf("       own platform: %lld films after two years (%lld of others in the first), share at home %lld of 10000, a year brings it %lld and leaves %lld of 100\n", (long long)later.titles, (long long)others, (long long)scalar(c, share),
                    (long long)home_money(svc, later, local_money(later, later.extra)), (long long)(later.profit() * 100 / std::max<std::int64_t>(1, later.extra)));

        // Without films people leave again.
        CHECK(c.execute("UPDATE streaming_title SET awareness=0 WHERE grant_id IN(SELECT id FROM rights_grant WHERE grantee_id IN(SELECT company_id FROM ownership));"), "nobody knows its films");
        CHECK(c.execute(("UPDATE company SET reputation=0 WHERE id=" + n(b.id) + ";").c_str()), "or the platform");
        REQUIRE(advance_to(svc, month_start(2028, 4U) + kDay, why));
        CHECK(company(svc, b.id).members < later.members, "members leave a platform nobody hears of");
        // Sold, it is one of the platforms of the world.
        REQUIRE(give(svc, b.id, 1, why));
        r = act(svc, ac::StudioAction::SellBusiness, b.id);
        CHECK(r.ok, "sold: " + r.error);
        const std::int64_t kept = scalar(c, share);
        REQUIRE(advance_to(svc, month_start(2028, 8U) + kDay, why));
        CHECK(scalar(c, share) == kept && scalar(c, members + "=" + n(b.id) + ";") > 0 && balance(c, b.id, "5800") > 0, "it goes on without the studio");
        CHECK(quote_new(svc, ac::BusinessKind::Streaming).problem.find("yours has one") == std::string::npos, "and the studio could found another one");
        return check_businesses(c, why);
    }

    bool bz013_the_pages(std::string& why)
    {
        const fs::path root = fresh_dir("bz013");
        std::string uuid, e;
        std::int64_t fx = 0, chain = 0, rival = 0, chain_ownership = 0;
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established, 9U), why));
            uuid = svc.open_uuid();
            SqliteConnection& c = svc.writer();
            const std::int64_t me = player_of(svc);
            REQUIRE(advance_to(svc, month_start(2026, 4U) + 9 * kDay, why));
            ac::Business x, y;
            REQUIRE(found_for(svc, ac::BusinessKind::Effects, 0, 2, 0, x, why));
            REQUIRE(found_for(svc, ac::BusinessKind::Cinemas, 0, 200, 0, y, why));
            fx = x.id;
            chain = y.id;
            chain_ownership = ownership_of(c, chain);
            REQUIRE(give(svc, me, home_money(svc, y, local_money(y, y.founding())) * 2, why));
            CHECK(act(svc, ac::StudioAction::GrowBusiness, chain).ok, "with new screens");
            REQUIRE(advance_to(svc, month_start(2027, 3U) + 9 * kDay, why));
            CHECK(act(svc, ac::StudioAction::SellBusiness, fx).ok, "and one sold again");
            const std::int64_t now = state_of(svc).current_minute;

            // Every booking has its line, and the lines add up to the books.
            ac::FinanceBooks books;
            ac::FinanceReport r;
            CHECK(books.update(c, me, &e) && books.report(c, now, "all", r, &e), e);
            std::map<std::string, ac::FinanceAmount> lines;
            for (const ac::FinanceAmount& a : r.lines) lines[a.line->code] = a;
            CHECK(lines["companies_profit"].result_minor == -balance(c, me, "4750") && lines["companies_losses"].result_minor == -balance(c, me, "5980"), "profit and losses of companies");
            CHECK(lines["companies_gain"].result_minor - lines["companies_loss"].result_minor * -1 == -balance(c, me, "4760") - balance(c, me, "5990"), "gain or loss of the sale");
            const std::int64_t price = scalar(c, "SELECT sum(cost_minor) FROM ownership WHERE owner_id=" + kPlayer + ";"), invested = scalar(c, "SELECT sum(invested_minor) FROM ownership WHERE owner_id=" + kPlayer + ";");
            CHECK(lines["companies_founded"].cash_out_minor == price && lines["companies_grown"].cash_out_minor == invested && lines["companies_founded"].result_minor == 0, "what was founded is no cost, but the money is gone");
            CHECK(r.cash_end_minor == cash_of(svc, me) && r.income_minor - r.expense_minor == -scalar(c, "SELECT sum(l.debit_minor-l.credit_minor) FROM journal_line l JOIN account a ON a.id=l.account_id WHERE a.company_id=" + n(me) +
                                                                                                      " AND (a.code LIKE '4%' OR a.code LIKE '5%' OR a.code='1900');"),
                  "all together");
            ac::FinanceForecast f;
            std::int64_t monthly = 0;
            CHECK(books.forecast(c, now, f, &e) && ac::businesses_monthly(c, me, now, monthly, &e), e);
            const std::int64_t want = scalar(c, "SELECT sum(sent_home_minor-covered_home_minor)/count(*) FROM business_month m JOIN ownership o ON o.id=m.ownership_id WHERE o.company_id=" + n(chain) + " AND m.until_minute>" + n(cal::add_months(now, -12)) + ";");
            CHECK(monthly == want && f.months[0].businesses_minor == 0 && f.months[1].businesses_minor == want && f.months[11].businesses_minor == want, "the forecast goes on with an average month: " + n(monthly) + " / " + n(want));
            CHECK(f.months[1].balance_expected_minor - f.months[0].balance_expected_minor - (f.months[1].balance_agreed_minor - f.months[0].balance_agreed_minor) == f.months[1].cinemas_minor + f.months[1].royalties_minor + want, "in what is expected, not in what is agreed");

            ac::BusinessesView v;
            CHECK(ac::businesses_view(c, me, now, v, &e), e);
            CHECK(v.owned.size() == 1U && v.owned[0].company.id == chain && v.past.size() == 1U && v.past[0].company_id == fx && v.past[0].sold_minor > 0 && v.months.size() == 25U, "one company now, one before");
            const ac::OwnedBusiness& o = v.owned[0];
            CHECK(o.invested_minor == invested && !o.grow_problem.empty() == (now < month_start(2026, 4U) + 189 * kDay) && !o.train_problem.empty(), "what can be done now");
            CHECK(o.twelve_sent_minor == scalar(c, "SELECT sum(sent_home_minor) FROM business_month m JOIN ownership w ON w.id=m.ownership_id WHERE w.company_id=" + n(chain) + " AND m.until_minute>" + n(cal::add_months(now, -12)) + ";"), "its last twelve months");
            std::int64_t sent = 0, covered = 0;
            for (const ac::BusinessMonth& m : v.months)
            {
                sent += m.sent_minor;
                covered += m.covered_minor;
            }
            CHECK(sent == -balance(c, me, "4750") && covered == balance(c, me, "5980"), "the chart has every statement: " + n(sent));
            rival = scalar(c, "SELECT company_id FROM studio_profile WHERE company_id<>" + n(me) + " ORDER BY company_id LIMIT 1;");
            CHECK(ac::businesses_view(c, rival, now, v, &e) && v.owned.empty() && v.past.empty() && v.months.empty(), "a rival without companies: " + e);
        }
        ac::CareerRuntime rt(root);
        std::string error;
        ac::BusinessesView view;
        CHECK(!rt.businesses_for_player(view, error), "nothing without an open career");
        ac::CareerJob job;
        job.kind = ac::CareerJobKind::Open;
        job.uuid = uuid;
        rt.submit(job);
        for (int k = 0; k < 400 && !rt.businesses_for_player(view, error); ++k) std::this_thread::sleep_for(std::chrono::milliseconds(25));
        CHECK(view.owned.size() == 1U && view.owned[0].company.id == chain, "the runtime gives the player's own: " + error);
        CHECK(!rt.page(request("businesses")).ok, "there is no shop for companies any more");
        ac::FoundingQuote quote;
        CHECK(rt.founding_for_player(ac::BusinessKind::Music, 0, 5, quote, error) && quote.role == "music" && quote.size == 5 && quote.cost_minor > 0 && !quote.name.empty() && quote.problem.empty(), "what a label would cost: " + error + quote.problem);
        CHECK(rt.founding_for_player(ac::BusinessKind::Cinemas, 0, 0, quote, error) && quote.problem.find("one cinema chain in a country") != std::string::npos, "no second chain at home: " + quote.problem);
        CHECK(!rt.founding_for_player(ac::BusinessKind::Cinemas, 999'999, 0, quote, error), "nor one in no country");
        // Statements only of what the player owns; a profile tells everybody who owns a company, not what it earns.
        pc::PageRequest months = request("business_months", chain_ownership);
        const pc::QueryPage own = rt.page(months);
        CHECK(own.ok && own.total >= 10, "statements of the chain: " + own.error);
        const pc::QueryPage profile = rt.page(request("company_profile", chain));
        CHECK(profile.ok && text_of(profile.rows[0], "owner_name") == "Lantern Hall Pictures" && field(profile.rows[0], "price_minor") == nullptr, "the profile names the owner: " + profile.error);
        const pc::QueryPage studio_page = rt.page(request("company_profile", int_of(profile.rows[0], "owner_id")));
        CHECK(studio_page.ok && !text_of(studio_page.rows[0], "owns").empty(), "and what a studio owns");
        rt.shutdown();
        ac::CareerService svc(root);
        CHECK(svc.open_career(uuid, &e), e);
        CHECK(svc.writer().execute(("INSERT INTO ownership(company_id,owner_id,kind,founded_at,currency_code,cost_minor,settled_at,settled_entry,rule_version_id) SELECT " + n(fx) + "," + n(rival) + ",'effects',current_minute,'" +
                                    currency_of(svc.writer(), rival) + "',7,current_minute,0,34 FROM career;").c_str()),
              "a rival owns the other one");
        const std::int64_t theirs_id = ownership_of(svc.writer(), fx);
        CHECK(svc.writer().execute(("INSERT INTO business_month VALUES(" + n(theirs_id) + ",99999999,1,1,0,0,0,0,0,0,0,0,0);").c_str()), "and has a statement");
        const pc::QueryPage theirs = pc::query_page(svc.writer(), request("business_months", theirs_id));
        CHECK(theirs.ok && theirs.total == 0, "which is nobody else's business");
        return true;
    }

    bool bz014_older_save(std::string& why)
    {
        const fs::path root = fresh_dir("bz014");
        std::string uuid, e;
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established, 9U), why));
            uuid = svc.open_uuid();
            REQUIRE(advance_to(svc, month_start(2028, 2U) + 9 * kDay, why));
        }
        const std::string path = plat::utf8_from_path(root / plat::path_from_utf8(uuid) / "career.sqlite3");
        {
            SqliteConnection c;
            CHECK(c.open(path), "open the file");
            REQUIRE(older_saves::remove_businesses(c, &why));
            CHECK(scalar(c, "PRAGMA user_version;") == 21, "a file of schema 21");
        }
        ac::CareerService svc(root);
        CHECK(svc.open_career(uuid, &e), "open the older save: " + e);
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "PRAGMA user_version;") == 24 && scalar(c, "SELECT count(*) FROM rule_version WHERE id=34;") == 1, "upgraded to schema 24");
        CHECK(scalar(c, "SELECT count(*) FROM business_year WHERE year=2027;") >= 14 && scalar(c, "SELECT count(*) FROM business_year WHERE year<>2027;") == 0, "the last full year is known from the books");
        CHECK(scalar(c, "SELECT count(*) FROM business_year WHERE income_tickets>0;") >= 10, "and not empty");
        const std::int64_t rows = scalar(c, "SELECT count(*) FROM business_year;");
        svc.close_career();
        CHECK(svc.open_career(uuid, &e) && scalar(svc.writer(), "SELECT count(*) FROM business_year;") == rows, "only once");
        CHECK(pick(svc, ac::BusinessKind::Cinemas).known_years == 1, "one full year is known");
        ac::Business b;
        REQUIRE(found_for(svc, ac::BusinessKind::Music, 0, 3, 1'000'000'000, b, why));
        REQUIRE(advance_to(svc, month_start(2028, 4U), why));
        return check_businesses(svc.writer(), why);
    }

    bool bz016_promised(std::string& why)
    {
        ac::CareerService svc(fresh_dir("bz016"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        REQUIRE(advance_to(svc, month_start(2026, 2U) + 9 * kDay, why));
        ac::Business b;
        REQUIRE(found_for(svc, ac::BusinessKind::Music, 0, 4, 0, b, why));
        const std::int64_t promised = local_money(b, b.fixed) * 4, now = state_of(svc).current_minute;
        REQUIRE(give(svc, b.id, promised, why));
        std::string e;
        std::int64_t id = 0;
        CHECK(pc::create_commitment(c, b.id, std::nullopt, "test:advance", b.currency, promised, now, id, &e), "set aside: " + e);
        REQUIRE(leave(svc, player_of(svc), home_money(svc, b, local_money(b, b.fixed)) * 2 + money_of(svc).costs.total() * 9, why));
        CHECK(cash_of(svc, b.id) >= promised, "it is there: " + n(cash_of(svc, b.id)) + " / " + n(promised));
        for (std::uint32_t m = 3U; m <= 8U; ++m)
        {
            REQUIRE(advance_to(svc, month_start(2026, m), why));
            CHECK(cash_of(svc, b.id) >= promised, "neither the owner nor the rent takes it: " + n(cash_of(svc, b.id)) + " / " + n(promised));
            REQUIRE(check_businesses(c, why));
        }
        CHECK(c.execute("BEGIN;") && pc::pay_expense(c, b.id, b.currency, pc::kAccountRightsPurchases, promised, "test:advance:paid", "rights:999999", "An advance", state_of(svc).current_minute, id, nullptr, &e) &&
                  pc::close_commitment(c, id, true, state_of(svc).current_minute, &e) && c.execute("COMMIT;"),
              "and the advance is paid: " + e);
        const std::int64_t before = scalar(c, "SELECT running_minor FROM business_month ORDER BY until_minute DESC LIMIT 1;");
        REQUIRE(advance_to(svc, month_start(2026, 9U), why));
        CHECK(scalar(c, "SELECT running_minor FROM business_month ORDER BY until_minute DESC LIMIT 1;") >= promised, "the next statement counts them: " + n(before));
        return check_businesses(c, why);
    }

    bool bz015_determinism(std::string& why)
    {
        const auto digest = [](SqliteConnection& c) {
            return text_scalar(c, "SELECT (SELECT count(*)||'/'||COALESCE(sum(cost_minor%1000003+received_minor%1000003+covered_minor%1000003+COALESCE(ended_at,0)%1000003),0) FROM ownership)||':'||(SELECT count(*)||'/'||COALESCE(sum(income_tickets),0) FROM business_year)||':'||"
                                  "(SELECT count(*)||'/'||COALESCE(sum(profit_home_minor),0) FROM business_month)||':'||(SELECT count(*)||'/'||sum(debit_minor) FROM journal_line);");
        };
        ac::CareerService a(fresh_dir("bz015a"));
        REQUIRE(create(a, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established, 31U), why));
        SqliteConnection& c = a.writer();
        for (std::int64_t k = 0; k < scalar(c, "SELECT count(*) FROM studio_profile;"); ++k)
        {
            const std::int64_t id = scalar(c, "SELECT company_id FROM studio_profile ORDER BY company_id LIMIT 1 OFFSET " + n(k) + ";");
            REQUIRE(give(a, id, cash_of(a, id) * 40, why));
        }
        REQUIRE(advance_to(a, month_start(2026, 3U), why));
        for (const ac::BusinessKind kind : {ac::BusinessKind::Cinemas, ac::BusinessKind::Effects, ac::BusinessKind::Music})
        {
            ac::Business b;
            REQUIRE(found_for(a, kind, 0, 0, 5'000'000'000, b, why));
        }
        ac::CareerService b(fresh_dir("bz015b"));
        REQUIRE(twin(a, g_test_dir / "bz015a", b, why));
        const std::int64_t target = month_start(2028, 2U) + 3 * kDay;
        REQUIRE(advance_to(a, target, why));
        bool reopened = false;
        while (state_of(b).current_minute < target)
        {
            REQUIRE(advance_to(b, std::min(target, state_of(b).current_minute + 9 * kDay + 61), why));
            if (state_of(b).current_minute > month_start(2027, 1U) && !reopened)
            {
                reopened = true;
                const std::string uuid = b.open_uuid();
                std::string e;
                b.close_career();
                CHECK(b.open_career(uuid, &e), "reopen: " + e);
            }
        }
        CHECK(digest(a.writer()) == digest(b.writer()), "one jump or many steps: " + digest(a.writer()) + " / " + digest(b.writer()));
        return check_businesses(a.writer(), why) && check_businesses(b.writer(), why);
    }

    ac::RightsQuote music_quote(ac::CareerService& svc, const ac::StudioArgs& a)
    {
        ac::RightsQuote q;
        std::string e;
        if (!ac::rights_quote(svc.writer(), player_of(svc), ac::RightsKind::Music, a.movie_id, a.buyer_id, ac::rights_terms_from(a), state_of(svc).current_minute, q, &e)) q.problem = "error: " + e;
        return q;
    }

    bool bz017_own_label(std::string& why)
    {
        ac::CareerService a(fresh_dir("bz017a"));
        REQUIRE(create(a, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major), why));
        const std::int64_t me = player_of(a), home = home_market(a);
        REQUIRE(give(a, me, 900'000'000'000, why));
        const std::int64_t film = make_film(a, "River of Songs", "musical", "mid", why);
        REQUIRE(film != 0);
        CHECK(force_quality(a.writer(), film, 7800), "quality");
        ac::Business label;
        REQUIRE(found_for(a, ac::BusinessKind::Music, 0, 8, 900'000'000'000, label, why));
        ac::CareerService b(fresh_dir("bz017b"));
        REQUIRE(twin(a, g_test_dir / "bz017a", b, why));
        SqliteConnection& c = a.writer();
        const std::int64_t movie = scalar(c, "SELECT id FROM movie WHERE project_id=" + n(film) + ";"), other = scalar(c, "SELECT b.company_id FROM ancillary_buyer b WHERE b.kind='music' AND b.company_id<>" + n(label.id) + " ORDER BY b.strength_bp DESC LIMIT 1;");
        ac::StudioArgs t;
        t.rights_kind = "music";
        t.movie_id = movie;
        t.buyer_id = label.id;
        t.months = 84;
        t.royalty_bp = 3'000;
        t.starts_at = state_of(a).current_minute + 21 * kDay;
        const ac::RightsQuote q = music_quote(a, t);
        CHECK(q.own && q.can_pay_minor == home_money(a, label, cash_of(a, label.id)) && q.problem.empty(), "the page knows that it is one's own, and what it can pay: " + q.problem);
        t.amount_minor = q.can_pay_minor + 1000;
        ac::CommandResult r = studio(a, ac::StudioAction::OfferRights, t);
        CHECK(!r.ok && scalar(c, "SELECT count(*) FROM ancillary_grant WHERE movie_id=" + n(movie) + ";") == 0 && scalar(c, "SELECT count(*) FROM ancillary_talk WHERE movie_id=" + n(movie) + " AND status='open';") == 0, "more than it has cannot be asked, and leaves nothing behind: " + r.error);
        const std::int64_t price = q.can_pay_minor / 4, cash = cash_of(a, me), theirs = cash_of(a, label.id);
        t.amount_minor = price;
        r = studio(a, ac::StudioAction::OfferRights, t);
        CHECK(r.ok && scalar(c, "SELECT count(*) FROM ancillary_grant WHERE grantee_id=" + n(label.id) + " AND movie_id=" + n(movie) + " AND state='signed' AND royalty_bp=3000 AND fee_minor=" + n(price) + ";") == 1, "it signs at once, for the price of its owner: " + r.error);
        CHECK(cash_of(a, me) == cash + price / 2 && theirs - cash_of(a, label.id) > 0, "and pays half of the advance now");
        t.buyer_id = other;
        CHECK(!studio(a, ac::StudioAction::OfferRights, t).ok, "music is sold once");

        // In the other world the studio gives the same music to a label it does not own.
        const ac::RightsQuote strange = music_quote(b, t);
        CHECK(!strange.own && strange.problem.empty() && strange.high_minor > 0, "others name what they would pay: " + strange.problem);
        t.royalty_bp = 2'000;
        t.amount_minor = std::max<std::int64_t>(2, music_quote(b, t).low_minor / 50 + 2);
        r = studio(b, ac::StudioAction::OfferRights, t);
        CHECK(r.ok && scalar(b.writer(), "SELECT count(*) FROM ancillary_grant WHERE movie_id=" + n(movie) + ";") == 0, "which has to think about it: " + r.error);
        REQUIRE(advance_days(b, 20, why));
        CHECK(scalar(b.writer(), "SELECT count(*) FROM ancillary_grant WHERE grantee_id=" + n(other) + " AND movie_id=" + n(movie) + ";") == 1, "and signs");

        const std::int64_t release = friday_after(a, 35), partner = accepting_distributor(a, film, home);
        CHECK(partner > 0 && plan_release(a, film, release, {{home, partner}}).ok, "a release");
        REQUIRE(force_audience(c, film, home, 5200, 6000, state_of(a).current_minute + 1));
        for (int k = 0; k < 9; ++k)
        {
            REQUIRE(advance_to(a, cal::start_of_next_month(state_of(a).current_minute), why));
            REQUIRE(check_businesses(c, why));
        }
        const std::string mine = " FROM business_month m JOIN ownership o ON o.id=m.ownership_id WHERE o.company_id=" + n(label.id) + ";";
        const std::int64_t own = scalar(c, "SELECT sum(m.own_minor)" + mine), work = scalar(c, "SELECT sum(m.work_minor)" + mine);
        const std::int64_t receipts = scalar(c, "SELECT COALESCE(sum(l.credit_minor-l.debit_minor),0) FROM journal_line l JOIN account x ON x.id=l.account_id JOIN journal_entry je ON je.id=l.entry_id WHERE x.company_id=" + n(label.id) + " AND x.code='4900' AND je.business_group='rights:own' AND je.id<=(SELECT settled_entry FROM ownership WHERE company_id=" + n(label.id) + ");");
        CHECK(own > 0 && own <= work && own == receipts, "its statements know the music of the studio's own films: " + n(own) + " / " + n(work) + " / " + n(receipts));
        std::printf("       own label: the soundtrack brought it %lld and the studio %lld\n", (long long)own, (long long)scalar(c, "SELECT p.paid_minor FROM ancillary_performance p JOIN ancillary_grant g ON g.id=p.grant_id WHERE g.movie_id=" + n(movie) + ";"));
        const pc::QueryPage buyers = pc::query_page(c, request("rights_buyers", 0, 0, "music"));
        std::int64_t marked = 0;
        for (const pc::QueryRow& row : buyers.rows) marked += int_of(row, "is_mine") == 1 && int_of(row, "id") == label.id ? 1 : 0;
        CHECK(buyers.ok && marked == 1 && buyers.rows.size() >= 3U, "the list of labels marks it: " + buyers.error);

        // Songs reach a quarter more people when the studio has a label.
        std::int64_t heard[2] = {0, 0}, two_rivers = 0;
        ac::CareerService x(fresh_dir("bz017x")), y(fresh_dir("bz017y"));
        REQUIRE(create(x, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
        REQUIRE(give(x, player_of(x), 900'000'000'000, why));
        REQUIRE(found_for(x, ac::BusinessKind::Music, 0, 4, 900'000'000'000, label, why));
        two_rivers = create_project(x, "Two Rivers", "romance", "mid", why);
        REQUIRE(two_rivers != 0);
        REQUIRE(staff_core(x, two_rivers, free_person(x.writer(), "director"), free_person(x.writer(), "writer"), free_person(x.writer(), "actor"), why));
        const std::int64_t composer = free_person(x.writer(), "composer");
        CHECK(offer(x, two_rivers, "composer", 1, composer).ok, "a music director");
        for (int d = 0; d < 700; d += 7)
        {
            ac::StudioArgs song = project_args(two_rivers);
            song.material = "song";
            const std::string stage = stage_of(x.writer(), two_rivers);
            if (stage == "development" && scalar(x.writer(), "SELECT count(*) FROM script_revision WHERE project_id=" + n(two_rivers) + ";") > 0 && scalar(x.writer(), "SELECT draft_due FROM project_plan WHERE project_id=" + n(two_rivers) + ";") != 1) studio(x, ac::StudioAction::Greenlight, project_args(two_rivers));
            if (stage == "preproduction") studio(x, ac::StudioAction::Announce, project_args(two_rivers)); // only once; songs come out of announced films
            ac::PublicityOptions shown;
            std::string e;
            CHECK(ac::publicity_options(x.writer(), player_of(x), two_rivers, state_of(x).current_minute, shown, &e), e);
            if (std::any_of(shown.items.begin(), shown.items.end(), [](const ac::PublicityOption& o) { return o.kind == "song" && o.status == "open"; }))
            {
                REQUIRE(twin(x, g_test_dir / "bz017x", y, why));
                // Straight in the save: selling it would use random numbers, and then two songs could not be compared.
                CHECK(y.writer().execute("UPDATE ownership SET ended_at=(SELECT current_minute FROM career),end_reason='lost',unpaid_minor=0,unpaid_since=NULL;"), "no label in the other world");
                int k = 0;
                for (ac::CareerService* w : {&x, &y})
                {
                    CHECK(studio(*w, ac::StudioAction::PlanPublicity, song).ok, "a song");
                    REQUIRE(advance_days(*w, 2, why));
                    heard[k++] = scalar(w->writer(), "SELECT COALESCE(max(listeners),0) FROM publicity_item WHERE kind='song' AND project_id=" + n(two_rivers) + ";");
                }
                break;
            }
            REQUIRE(advance_days(x, 7, why));
        }
        CHECK(heard[1] > 0 && heard[0] == heard[1] * 125 / 100, "a quarter more listeners: " + n(heard[0]) + " / " + n(heard[1]));
        return true;
    }

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)(std::string&);
    };

    const TestCase kTests[] = {
        {"BZ-001", "every company has a price on the first day, and opening a career changes nothing", bz001_bootstrap},
        {"BZ-002", "what a company is worth: a usual year, its costs, and real years instead of normal ones", bz002_worth},
        {"BZ-003", "founding: the money, the names, the sizes, the limits, and nothing to buy", bz003_founding},
        {"BZ-004", "a company without work costs its owner money", bz004_without_work},
        {"BZ-005", "a chain abroad and a label: every month adds up to their books", bz005_chain_and_label},
        {"BZ-006", "bills nobody pays: after a year the creditors take the company", bz006_no_money},
        {"BZ-007", "selling, the same day and in the middle of a month", bz007_selling},
        {"BZ-008", "teams, screens, artists, names and training", bz008_growing},
        {"BZ-009", "films of the owner: more screens, never more than half", bz009_own_films},
        {"BZ-010", "its own effects company always names a price, and others can do the work as well", bz010_own_effects},
        {"BZ-011", "only the player founds companies; the others of the world go on working for everybody", bz011_only_the_player},
        {"BZ-012", "its own platform: members, films of others, its owner's films at once, and other platforms as before", bz012_own_platform},
        {"BZ-013", "the reports, the forecast, the tables, and who may see what", bz013_the_pages},
        {"BZ-014", "a schema 21 save upgrades and knows its last year", bz014_older_save},
        {"BZ-016", "a label keeps what it has promised for the music of a film", bz016_promised},
        {"BZ-015", "one jump, many steps and a reopened career give the same", bz015_determinism},
        {"BZ-017", "its own label signs at once, others can have the music as well, and songs reach more people", bz017_own_label},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_business_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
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
    std::printf("\n%d/%d business tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
