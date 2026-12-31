// T7.3 the Finances pages (FN-001 ..): every booking of every studio belongs to
// a line of the reports, all figures add up to the books, what is agreed is what
// is paid later, the forecast, the tables, and that only one's own books are read.
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally ids (FN-001,FN-004) as argv[2].

#include "../../src/application/career/career_outcomes.h"
#include "../../src/application/career/career_service.h"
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
                        "COALESCE((SELECT unpaid_minor FROM studio_finance f WHERE f.company_id=co.id),0);") == 0,
              "and exactly the open bills");
        CHECK(scalar(c, "SELECT count(*) FROM company co WHERE COALESCE((SELECT sum(l.debit_minor-l.credit_minor) FROM journal_line l JOIN account a ON a.id=l.account_id WHERE a.company_id=co.id AND a.code='3100'),0)<>"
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
    // The reports against the books
    // =====================================================================

    std::string currency_of(SqliteConnection& c, std::int64_t company) { return text_scalar(c, "SELECT operating_currency FROM company WHERE id=" + n(company) + ";"); }

    /** Credits minus debits of accounts in the studio's own currency; `where` narrows the entries. */
    std::int64_t booked(SqliteConnection& c, std::int64_t company, const std::string& codes, const std::string& where = "1")
    {
        return scalar(c, "SELECT COALESCE(sum(l.credit_minor-l.debit_minor),0) FROM journal_entry je JOIN journal_line l ON l.entry_id=je.id JOIN account a ON a.id=l.account_id WHERE je.company_id=" + n(company) +
                             " AND je.state='posted' AND je.currency_code='" + currency_of(c, company) + "' AND (" + codes + ") AND (" + where + ");");
    }

    /** Money received (1) or paid (-1), entry by entry: a distributor passes on the producer's part in the entry that brings the money. */
    std::int64_t cash_moved(SqliteConnection& c, std::int64_t company, int sign)
    {
        return scalar(c, "SELECT COALESCE(sum(max(0,x)),0) FROM (SELECT " + n(sign) + "*sum(l.debit_minor-l.credit_minor) AS x FROM journal_line l JOIN account a ON a.id=l.account_id WHERE a.company_id=" + n(company) +
                             " AND a.code='1000' GROUP BY l.entry_id);");
    }

    struct LineSum
    {
        std::int64_t result = 0, cash = 0;
    };
    LineSum section(const ac::FinanceReport& r, const std::string& name)
    {
        LineSum s;
        for (const ac::FinanceAmount& a : r.lines)
        {
            if (name != a.line->section && name != a.line->code) continue;
            s.result += a.result_minor;
            s.cash += a.cash_in_minor - a.cash_out_minor;
        }
        return s;
    }

    /** Everything the reports say about one studio, checked against its books. */
    bool check_reports(SqliteConnection& c, std::int64_t company, std::int64_t now, const ac::FinanceBooks& books, std::string& why)
    {
        std::string e;
        const std::string who = " (studio " + n(company) + ")";
        ac::FinanceReport all;
        CHECK(books.report(c, now, "all", all, &e), "report: " + e);
        // Money.
        CHECK(all.cash_start_minor == 0 && all.cash_end_minor == -booked(c, company, "a.code='1000'"), "the reports end with the cash of the books" + who);
        CHECK(all.cash_in_minor == cash_moved(c, company, 1), "all money received" + who);
        CHECK(all.cash_out_minor == cash_moved(c, company, -1), "and all money paid" + who);
        // Income and costs, account by account.
        CHECK(all.income_minor == booked(c, company, "a.code LIKE '4%' OR a.code='1900'"), "income" + who);
        CHECK(-all.expense_minor == booked(c, company, "a.code LIKE '5%'"), "expenses" + who);
        const std::pair<const char*, const char*> accounts[] = {{"cinemas", "'4100','1900'"}, {"streaming", "'4600'"}, {"television", "'4810'"}, {"music", "'4820'"}, {"merchandise", "'4840'"}, {"prizes", "'4400'"},
            {"characters", "'4850'"}, {"people", "'5100'"}, {"making", "'5200'"}, {"effects", "'5250'"}, {"marketing", "'5300'"}, {"development", "'5400'"}, {"awards", "'5500'"}, {"formats", "'5600'"}, {"editions", "'5650'"},
            {"rights", "'5900'"}, {"running", "'5970'"}, {"interest", "'5960'"}};
        for (const auto& [name, codes] : accounts) CHECK(section(all, name).result == booked(c, company, std::string("a.code IN(") + codes + ")"), std::string(name) + who);
        CHECK(section(all, "running").cash == booked(c, company, "a.code IN('5970','2200')"), "offices and staff as they were paid" + who);
        CHECK(section(all, "loan_taken").cash + section(all, "loan_repaid").cash + section(all, "interest").cash == booked(c, company, "a.code IN('2100','5960')"), "loans and interest" + who);
        CHECK(section(all, "owners").cash == booked(c, company, "a.code='3100'") && section(all, "capital").cash == booked(c, company, "a.code='3000'"), "the owners" + who);
        CHECK(section(all, "income_other").result == booked(c, company, "a.code IN('4200','4300')"), "nothing is 'other' but what a studio's other businesses earn" + who);
        CHECK(section(all, "costs_other").cash == 0 && section(all, "funding_other").cash == 0, "no cost without a name" + who);
        // Who got which part of the tickets, coin by coin.
        CHECK(all.tickets.gross_minor == all.tickets.tax_minor + all.tickets.cinemas_minor + all.tickets.distributors_minor + all.tickets.studio_minor, "the parts of the tickets add up" + who);
        CHECK(all.tickets.studio_minor == booked(c, company, "a.code IN('4100','1900')", "je.source_key LIKE 'settle:%'") && all.tickets.cinemas_minor >= 0 && all.tickets.distributors_minor >= 0 && all.tickets.tax_minor >= 0, "the studio's part is what cinemas paid it" + who);
        // Month by month since the beginning.
        std::vector<ac::FinanceMonth> months;
        books.months(now, months);
        std::int64_t months_in = 0, months_out = 0;
        for (std::size_t i = 0; i < months.size(); ++i)
        {
            months_in += months[i].income_minor;
            months_out += months[i].expense_minor;
            CHECK(i == 0U || months[i].from_at == cal::add_months(months[i - 1U].from_at, 1), "no month is missing" + who);
        }
        CHECK(!months.empty() && months.back().from_at <= now && months_in == all.income_minor && months_out == all.expense_minor, "all months add up" + who);
        // The parts add up to the whole.
        std::int64_t income = 0, expense = 0, in = 0, out = 0, end = 0;
        for (const ac::FinanceBucket& b : all.buckets)
        {
            income += b.income_minor;
            expense += b.expense_minor;
            in += b.cash_in_minor;
            out += b.cash_out_minor;
            std::int64_t parts = 0;
            for (const auto& [name, amount] : b.sections) parts += amount;
            CHECK(parts == b.income_minor - b.expense_minor, "the sections of a bar add up" + who);
            CHECK(b.cash_end_minor == in - out, "the balance after each bar" + who);
            CHECK(b.from_at < b.to_at && (end == 0 || end == b.from_at), "bars follow each other" + who);
            end = b.to_at;
        }
        CHECK(income == all.income_minor && expense == all.expense_minor && in == all.cash_in_minor && out == all.cash_out_minor, "the bars add up" + who);
        std::int64_t film_income = 0, film_expense = 0, countries = 0;
        for (const ac::FinanceShare& f : all.films)
        {
            film_income += f.income_minor;
            film_expense += f.expense_minor;
            CHECK(f.id == 0 || !f.name.empty(), "films have names" + who);
        }
        for (const ac::FinanceShare& m : all.countries) countries += m.income_minor;
        CHECK(film_income == all.income_minor && film_expense == all.expense_minor, "films, and what belongs to none, add up" + who);
        CHECK(countries == section(all, "cinemas").result, "countries add up to what cinemas paid" + who);
        // Film by film.
        std::vector<ac::FilmFinance> films;
        CHECK(books.films(c, films, &e), "films: " + e);
        for (const ac::FilmFinance& f : films)
        {
            const std::string groups = "je.business_group='project:" + n(f.project_id) + "' OR je.business_group IN(SELECT 'release:'||id FROM release_run WHERE project_id=" + n(f.project_id) +
                ") OR je.business_group IN(SELECT 'partners:'||id FROM coproduction WHERE project_id=" + n(f.project_id) + ")";
            const std::int64_t extra = booked(c, company, "a.code='4400'", "je.source_key IN(SELECT 'award_prize:'||r.category_id FROM award_result r JOIN award_nomination x ON x.id=r.nomination_id JOIN movie m ON m.id=x.movie_id WHERE m.project_id=" + n(f.project_id) + ")") +
                booked(c, company, "a.code='5900'", "je.source_key IN(SELECT 'crossover:'||k.id||':paid' FROM crossover_permit k JOIN franchise_film x ON x.id=k.film_id WHERE x.project_id=" + n(f.project_id) + ")");
            CHECK(f.profit_minor() == booked(c, company, "a.code LIKE '4%' OR a.code LIKE '5%' OR a.code='1900'", groups) + extra, "the profit of " + f.title + who);
            CHECK(f.gross_minor >= f.cinemas_minor && f.cinemas_minor <= f.income_minor, "cinemas keep a part of the tickets: " + f.title + who);
            CHECK(!f.even_at.has_value() || f.profit_minor() >= 0, "only a film that earned its costs back has a day for it: " + f.title + who);
            CHECK(f.cost_minor == 0 || f.profit_minor() < 0 || f.even_at.has_value() || booked(c, company, "a.code LIKE '4%' AND a.code<>'4870'", groups) + extra <= 0, // what a partner pays towards the costs is not earned
                  "and every such film has one: " + f.title + who);
        }
        // What is agreed.
        std::vector<ac::FinanceDue> dues;
        CHECK(ac::finance_dues(c, company, now, dues, &e), "dues: " + e);
        std::int64_t aside = 0, in_due = 0, reserved = 0, loans = 0;
        for (const ac::FinanceDue& d : dues)
        {
            CHECK(d.amount_minor > 0 && (!d.due_at.has_value() || *d.due_at >= now) && d.payments >= 1, d.kind + " has an amount and a day to come" + who);
            CHECK(d.certain || !d.due_at.has_value(), d.kind + ": nobody knows a day for what may never be paid" + who);
            if (d.set_aside) aside += d.amount_minor;
            if (d.incoming && d.certain) in_due += d.amount_minor;
            if (d.kind == "loan" || d.kind == "loan_rest") loans += d.amount_minor;
        }
        CHECK(pc::open_commitments(c, company, currency_of(c, company), reserved, &e), e);
        CHECK(aside == reserved, "what is listed as set aside is what the studio reserved: " + n(aside) + " and " + n(reserved) + who);
        CHECK(in_due == scalar(c, "SELECT (SELECT COALESCE(sum(y.amount_minor),0) FROM license_payment y JOIN rights_grant g ON g.id=y.grant_id WHERE g.grantor_id=" + n(company) + " AND y.state='scheduled')+"
                                  "(SELECT COALESCE(sum(y.amount_minor),0) FROM ancillary_payment y JOIN ancillary_grant g ON g.id=y.grant_id WHERE g.grantor_id=" + n(company) + " AND y.state='scheduled');"), "all payments others have agreed" + who);
        CHECK(loans >= scalar(c, "SELECT COALESCE(sum(balance_minor),0) FROM loan WHERE status='open' AND company_id=" + n(company) + ";"), "loans with their interest" + who);
        // The forecast.
        ac::FinanceForecast f;
        CHECK(books.forecast(c, now, f, &e), "forecast: " + e);
        CHECK(f.months.size() == 12U && f.cash_minor == all.cash_end_minor, "twelve months from today's cash" + who);
        std::int64_t agreed = f.cash_minor, expected = f.cash_minor;
        for (const ac::ForecastMonth& m : f.months)
        {
            CHECK(m.agreed_in_minor >= 0 && m.agreed_out_minor >= 0 && m.running_minor >= 0 && m.loans_minor >= 0 && m.cinemas_minor >= 0 && m.royalties_minor >= 0, "no negative parts" + who);
            agreed += m.agreed_in_minor - m.agreed_out_minor - m.running_minor - m.loans_minor;
            expected += m.agreed_in_minor - m.agreed_out_minor - m.running_minor - m.loans_minor + m.cinemas_minor + m.royalties_minor;
            CHECK(m.balance_agreed_minor == agreed && m.balance_expected_minor == expected, "each month follows from the one before" + who);
        }
        CHECK(f.return_pct >= 0 && f.return_pct <= ac::kReturnMostPct, "the usual return of a film" + who);
        return true;
    }

    bool all_studios(ac::CareerService& svc, std::string& why, int& studios, std::size_t& lines)
    {
        SqliteConnection& c = svc.writer();
        const std::int64_t now = state_of(svc).current_minute;
        studios = 0;
        lines = 0;
        const std::int64_t count = scalar(c, "SELECT count(*) FROM company_role WHERE role='studio';");
        for (std::int64_t k = 0; k < count; ++k)
        {
            const std::int64_t id = scalar(c, "SELECT company_id FROM company_role WHERE role='studio' ORDER BY company_id LIMIT 1 OFFSET " + n(k) + ";");
            ac::FinanceBooks books;
            std::string e;
            CHECK(books.update(c, id, &e), "books of studio " + n(id) + ": " + e);
            if (!check_reports(c, id, now, books, why)) return false;
            ++studios;
            lines += books.size();
        }
        return true;
    }

    // =====================================================================
    // Tests
    // =====================================================================

    bool fn001_lines(std::string& why)
    {
        std::map<std::string, int> codes;
        std::map<std::string, std::string> names;
        for (const ac::FinanceLine& l : ac::kFinanceLineTable)
        {
            CHECK(l.code != nullptr && l.section != nullptr && l.name != nullptr && l.section_name != nullptr, "every line of the table is filled in");
            CHECK(++codes[l.code] == 1, std::string("a line appears once: ") + l.code);
            const auto [it, fresh] = names.emplace(l.section, l.section_name);
            CHECK(fresh || it->second == l.section_name, std::string("a section has one name: ") + l.section);
        }
        std::int64_t weeks = 0;
        for (const std::int64_t w : ac::kReceiptWeekBp) weeks += w;
        CHECK(weeks == 10'000, "the weeks of a film add up to all of it");

        // Every account a studio can have belongs somewhere, by name.
        ac::CareerService svc(fresh_dir("fn001"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc);
        const std::uint64_t before = fingerprint_of(svc);
        const char* const accounts[] = {"4100", "4400", "4600", "4810", "4820", "4840", "4850", "5100", "5200", "5250", "5300", "5400", "5500", "5600", "5650", "5900", "5960", "5970"};
        std::string e;
        ac::FinanceBooks books;
        CHECK(books.update(c, me, &e), e);
        ac::FinanceReport first;
        CHECK(books.report(c, state_of(svc).current_minute, "all", first, &e), e);
        CHECK(first.lines.size() == 1U && std::string(first.lines[0].line->code) == "capital" && first.income_minor == 0 && first.expense_minor == 0, "a new studio has its opening money and nothing else");
        CHECK(first.cash_end_minor == balance(c, me, "1000"), "which is its cash");
        CHECK(fingerprint_of(svc) == before, "reports change nothing");
        std::int64_t k = 0;
        for (const char* code : accounts)
        {
            pc::LedgerPosting p;
            p.company_id = me;
            p.currency_code = currency_of(c, me);
            p.source_key = std::string("probe:") + code;
            p.business_group = "test";
            p.memo = "Probe";
            p.at_minute = state_of(svc).current_minute;
            const std::int64_t amount = 1000 + ++k;
            if (code[0] == '4') p.lines = {{pc::kAccountCash, amount, 0}, {code, 0, amount}};
            else p.lines = {{code, amount, 0}, {pc::kAccountCash, 0, amount}};
            CHECK(c.execute("BEGIN;") && pc::post_entry(c, p, nullptr, &e) && c.execute("COMMIT;"), std::string(code) + ": " + e);
        }
        CHECK(books.update(c, me, &e), e);
        ac::FinanceReport r;
        CHECK(books.report(c, state_of(svc).current_minute, "all", r, &e), e);
        for (const ac::FinanceAmount& a : r.lines) CHECK(std::string(a.line->code).find("other") == std::string::npos, std::string("an account without a line: ") + a.line->name);
        return check_reports(c, me, state_of(svc).current_minute, books, why);
    }

    /** Two years of rivals make every kind of booking there is. */
    bool npc_books(std::string& why, const std::string& name, std::uint32_t seed)
    {
        ac::CareerService svc(fresh_dir(name));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established, seed), why));
        SqliteConnection& c = svc.writer();
        int studios = 0;
        std::size_t lines = 0;
        for (const std::int64_t at : {month_start(2026, 9U) + 12 * kDay + 300, month_start(2027, 11U) + 20 * kDay})
        {
            REQUIRE(advance_to(svc, at, why));
            REQUIRE(all_studios(svc, why, studios, lines));
        }
        std::set<std::string> used;
        const std::int64_t count = scalar(c, "SELECT count(*) FROM company_role WHERE role='studio';");
        for (std::int64_t k = 0; k < count; ++k)
        {
            ac::FinanceBooks books;
            ac::FinanceReport r;
            std::string e;
            CHECK(books.update(c, scalar(c, "SELECT company_id FROM company_role WHERE role='studio' ORDER BY company_id LIMIT 1 OFFSET " + n(k) + ";"), &e) && books.report(c, state_of(svc).current_minute, "all", r, &e), e);
            for (const ac::FinanceAmount& a : r.lines) used.insert(a.line->code);
        }
        for (const char* code : {"cinemas_home", "cinemas_abroad", "streaming_fee", "tv", "music_royalty", "people_direction", "people_cast", "people_writing", "making_before", "making_shooting", "making_after", "effects",
                                 "ads_campaigns", "ads_trailers", "ads_songs", "awards_entries", "formats_masters", "formats_licences", "running", "loan_taken", "interest"})
        {
            CHECK(used.count(code) == 1U, std::string("two years of rivals use the line ") + code);
        }
        std::printf("       %d studios, %zu bookings, %zu of %zu lines in use\n", studios, lines, used.size(), ac::kFinanceLines);
        return true;
    }
    bool fn002_all_studios(std::string& why) { return npc_books(why, "fn002", 2026U); }
    bool fn003_second_world(std::string& why) { return npc_books(why, "fn003", 808U); }

    bool fn004_step_by_step(std::string& why)
    {
        ac::CareerService svc(fresh_dir("fn004"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t rival = scalar(c, "SELECT r.company_id FROM company_role r JOIN company co ON co.id=r.company_id WHERE r.role='studio' AND co.is_player=0 ORDER BY r.company_id LIMIT 1;");
        std::string e;
        ac::FinanceBooks kept;
        for (int m = 0; m < 14; ++m)
        {
            REQUIRE(advance_days(svc, 30, why));
            CHECK(kept.update(c, rival, &e), e);
            const std::size_t size = kept.size();
            CHECK(kept.update(c, rival, &e) && kept.size() == size, "nothing is read twice");
        }
        ac::FinanceBooks fresh;
        CHECK(fresh.update(c, rival, &e) && fresh.size() == kept.size() && fresh.size() > 50U, "read bit by bit or at once: " + n(static_cast<std::int64_t>(kept.size())) + " and " + n(static_cast<std::int64_t>(fresh.size())));
        const std::int64_t now = state_of(svc).current_minute;
        ac::FinanceReport a, b;
        CHECK(kept.report(c, now, "twelve", a, &e) && fresh.report(c, now, "twelve", b, &e), e);
        CHECK(a.income_minor == b.income_minor && a.expense_minor == b.expense_minor && a.cash_end_minor == b.cash_end_minor && a.lines.size() == b.lines.size() && a.films.size() == b.films.size(), "the same reports");
        // Another studio: nothing of the first one stays.
        CHECK(kept.update(c, player_of(svc), &e), e);
        return check_reports(c, player_of(svc), now, kept, why);
    }

    bool fn005_periods(std::string& why)
    {
        ac::CareerService svc(fresh_dir("fn005"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc);
        REQUIRE(advance_to(svc, month_start(2028, 3U) + 14 * kDay + 600, why));
        const std::int64_t now = state_of(svc).current_minute;
        std::string e;
        ac::FinanceBooks books;
        CHECK(books.update(c, me, &e), e);
        std::map<std::string, ac::FinanceReport> r;
        for (const char* p : {"month", "year", "last_year", "twelve", "all"})
        {
            CHECK(books.report(c, now, p, r[p], &e), std::string(p) + ": " + e);
            const ac::FinanceReport& x = r[p];
            const auto within = [&](std::int64_t from, std::int64_t to) { return -booked(c, me, "a.code LIKE '5%'", "je.at_minute>=" + n(from) + " AND je.at_minute<" + n(to)); };
            CHECK(x.expense_minor == within(x.from_at, x.to_at), std::string(p) + ": the costs of these days");
            CHECK(x.expense_before_minor == within(x.before_from_at, x.before_to_at), std::string(p) + ": and of those compared with");
            CHECK(x.cash_start_minor == -booked(c, me, "a.code='1000'", "je.at_minute<" + n(x.from_at)) && x.cash_end_minor == -booked(c, me, "a.code='1000'", "je.at_minute<" + n(x.to_at)), std::string(p) + ": cash before and after");
        }
        CHECK(r["month"].step == "day" && r["month"].buckets.size() == 15U && r["month"].from_at == month_start(2028, 3U), "this month, day by day");
        CHECK(r["month"].before_from_at == month_start(2028, 2U) && r["month"].before_to_at == month_start(2028, 2U) + 15 * kDay, "compared with the same days of the month before");
        CHECK(r["year"].step == "month" && r["year"].buckets.size() == 3U && r["year"].before_to_at == month_start(2027, 3U) + 15 * kDay, "this year, compared with the same part of the last");
        CHECK(r["last_year"].buckets.size() == 12U && r["last_year"].from_at == month_start(2027, 1U) && r["last_year"].to_at == month_start(2028, 1U), "last year");
        CHECK(r["twelve"].buckets.size() == 12U && r["twelve"].from_at == month_start(2027, 4U), "twelve months");
        CHECK(r["all"].buckets.size() == 27U && !r["all"].has_before && r["last_year"].has_before, "all of it, month by month at first");
        CHECK(r["all"].expense_minor == r["year"].expense_minor + r["last_year"].expense_minor + r["last_year"].expense_before_minor, "the years add up");
        ac::FinanceReport x;
        CHECK(!books.report(c, now, "week", x, &e), "an unknown period is refused");
        REQUIRE(advance_to(svc, month_start(2029, 7U), why));
        CHECK(books.update(c, me, &e) && books.report(c, state_of(svc).current_minute, "all", x, &e) && x.step == "year" && x.buckets.size() == 4U && x.from_at == month_start(2026, 1U), "after three years, year by year");
        return true;
    }

    bool fn006_the_bank_keeps_its_plan(std::string& why)
    {
        ac::CareerService svc(fresh_dir("fn006"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc);
        std::string e;
        REQUIRE(advance_days(svc, 40, why));
        const std::int64_t least = money_of(svc).bank.least_minor;
        CHECK(borrow(svc, least * 2, 24).ok && borrow(svc, least, 36).ok, "two loans");
        REQUIRE(give(svc, me, least * 100, why));
        std::vector<ac::LoanPayment> plan;
        const std::int64_t began = state_of(svc).current_minute, until = cal::add_months(began, 40);
        CHECK(ac::loan_payments(c, me, began, until, plan, &e) && plan.size() == 24U + 36U, "a payment every month for each: " + n(static_cast<std::int64_t>(plan.size())) + " " + e);
        ac::FinanceBooks books;
        ac::FinanceForecast f;
        CHECK(books.update(c, me, &e) && books.forecast(c, began, f, &e), e);
        REQUIRE(advance_to(svc, until, why));
        for (const ac::LoanPayment& p : plan)
        {
            const std::string at = "je.at_minute=" + n(p.at) + " AND je.source_key GLOB 'loan:" + n(p.loan_id) + ":*'";
            CHECK(-booked(c, me, "a.code='5960'", at) == p.interest_minor && -booked(c, me, "a.code='2100'", at) == p.part_minor, "loan " + n(p.loan_id) + " on " + cal::format_date(cal::date_from_minute(p.at)));
        }
        CHECK(scalar(c, "SELECT count(*) FROM loan WHERE status='open' AND company_id=" + n(me) + ";") == 0, "both are paid back on the day the plan said");
        // Without films the forecast is all known: offices, staff and the bank. Only prices rise a little.
        for (const ac::ForecastMonth& m : f.months)
        {
            const std::int64_t cash = -booked(c, me, "a.code='1000'", "je.at_minute<" + n(m.to_at));
            const std::int64_t paid = f.cash_minor - cash, said = f.cash_minor - m.balance_agreed_minor;
            CHECK(m.balance_agreed_minor == m.balance_expected_minor && said <= paid + 1 && said >= paid * 90 / 100, "the balance at the end of a month: said " + n(said) + " less, was " + n(paid));
        }
        CHECK(books.update(c, me, &e), e);
        return check_reports(c, me, until, books, why);
    }

    /** What the reports know about one line of a film in some days. */
    std::int64_t paid_between(SqliteConnection& c, std::int64_t company, std::int64_t from, std::int64_t to)
    {
        return -booked(c, company, "a.code IN('5100','5200','5250')", "je.at_minute>=" + n(from) + " AND je.at_minute<" + n(to));
    }

    bool fn007_a_film(std::string& why)
    {
        ac::CareerService svc(fresh_dir("fn007"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc);
        std::string e;
        const std::int64_t film = create_project(svc, "Paper Lanterns", "drama", "low", why);
        REQUIRE(film != 0);
        REQUIRE(staff_core(svc, film, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
        for (int d = 0; d < 400 && stage_of(c, film) == "development"; d += 7)
        {
            const bool script = scalar(c, "SELECT count(*) FROM script_revision WHERE project_id=" + n(film) + ";") > 0 && scalar(c, "SELECT draft_due FROM project_plan WHERE project_id=" + n(film) + ";") == 0;
            if (script) studio(svc, ac::StudioAction::Greenlight, project_args(film));
            if (stage_of(c, film) == "development") REQUIRE(advance_days(svc, 7, why));
        }
        CHECK(stage_of(c, film) == "preproduction", "the film has its green light");
        const std::int64_t began = state_of(svc).current_minute;
        ac::FinanceBooks books;
        CHECK(books.update(c, me, &e), e);
        REQUIRE(check_reports(c, me, began, books, why));
        std::vector<ac::FinanceDue> dues;
        CHECK(ac::finance_dues(c, me, began, dues, &e), e);
        std::map<std::string, int> kinds;
        for (const ac::FinanceDue& d : dues) ++kinds[d.kind];
        CHECK(kinds["fee"] == 6 && kinds["budget"] == 2 && kinds["reserve"] == 1, "three people with two payments each, two stages, and money for problems: " + n(kinds["fee"]) + ", " + n(kinds["budget"]) + ", " + n(kinds["reserve"]));
        ac::FinanceForecast f;
        CHECK(books.forecast(c, began, f, &e), e);
        CHECK(f.undated_films == 1 && f.films.empty() && f.reserve_minor > 0, "a film without a day in cinemas: its costs count, its income does not");
        // Month by month the studio pays what was said, until something goes wrong on set.
        int checked = 0;
        for (const ac::ForecastMonth& m : f.months)
        {
            if (stage_of(c, film) == "release_ready") break;
            REQUIRE(advance_to(svc, m.to_at - 1, why));
            if (scalar(c, "SELECT count(*) FROM production_incident WHERE project_id=" + n(film) + ";") > 0) break;
            CHECK(paid_between(c, me, std::max(began + 1, m.from_at), m.to_at) == m.agreed_out_minor, "costs of the film in the month from " + cal::format_date(cal::date_from_minute(m.from_at)) + ": said " + n(m.agreed_out_minor) + ", paid " +
                                                                                    n(paid_between(c, me, std::max(began + 1, m.from_at), m.to_at)));
            ++checked;
        }
        CHECK(checked >= 2, "several quiet months in this world: " + n(checked));
        REQUIRE(produce(svc, film, why));

        // Into cinemas in every country that takes it.
        std::vector<std::pair<std::int64_t, std::int64_t>> partners;
        for (const std::int64_t m : release_markets(svc))
        {
            const std::int64_t d = accepting_distributor(svc, film, m);
            if (d > 0) partners.emplace_back(m, d);
        }
        CHECK(partners.size() >= 2U && force_quality(c, film, 8600), "at least two countries");
        const std::int64_t release = friday_after(svc, 35);
        const ac::CommandResult planned = plan_release(svc, film, release, partners);
        CHECK(planned.ok, "plan: " + planned.error);
        for (const auto& [m, d] : partners) CHECK(force_audience(c, film, m, 5200, 6000, state_of(svc).current_minute + 1), "audience");
        CHECK(books.update(c, me, &e) && books.forecast(c, state_of(svc).current_minute, f, &e), e);
        CHECK(f.films.size() == 1U && !f.films[0].playing && f.undated_films == 0 && f.return_films == 0 && f.return_pct == ac::kUsualReturnPct, "with a day in cinemas it counts, as a usual film");
        const std::int64_t costs = -booked(c, me, "a.code LIKE '5%'", "je.business_group='project:" + n(film) + "'");
        CHECK(f.films[0].expected_minor > costs * 78 / 100 && f.films[0].expected_minor <= costs * 80 / 100, "80% of its costs: " + n(f.films[0].expected_minor) + " of " + n(costs));
        std::int64_t cinemas = 0;
        for (const ac::ForecastMonth& m : f.months) cinemas += m.cinemas_minor;
        CHECK(cinemas == f.films[0].expected_minor, "spread over its months");

        REQUIRE(advance_to(svc, release + 26 * kDay, why));
        CHECK(books.update(c, me, &e) && books.forecast(c, state_of(svc).current_minute, f, &e), e);
        CHECK(f.films.size() == 1U && f.films[0].playing && f.films[0].expected_minor > 0, "a film in cinemas goes on earning");
        const std::int64_t said = f.films[0].expected_minor;
        ac::FinanceReport early;
        CHECK(books.report(c, state_of(svc).current_minute, "all", early, &e), e);
        const std::int64_t so_far = section(early, "cinemas").result;
        REQUIRE(advance_to(svc, release + 130 * kDay, why));
        const std::int64_t now = state_of(svc).current_minute;
        CHECK(books.update(c, me, &e), e);
        REQUIRE(check_reports(c, me, now, books, why));
        ac::FinanceReport r;
        ac::FilmFinanceDetail x;
        CHECK(books.report(c, now, "all", r, &e) && books.film(c, film, now, x, &e), e);
        const std::int64_t later = section(r, "cinemas").result - so_far;
        std::printf("       after 26 days: %lld so far, the forecast says %lld more, cinemas paid %lld more\n", (long long)so_far, (long long)said, (long long)later);
        CHECK(later > said / 3 && later < said * 3, "the forecast is of the right size");
        CHECK(r.countries.size() >= 2U && section(r, "cinemas_home").result > 0 && section(r, "cinemas_abroad").result > 0, "cinemas at home and abroad");
        CHECK(x.film.released_at == release && !x.film.verdict.empty() && x.film.gross_minor > x.film.cinemas_minor && x.countries.size() == r.countries.size(), "the page of one film");
        CHECK(!x.total.empty() && x.total.back().second == x.film.profit_minor(), "its line ends with its profit");
        std::int64_t sum = 0;
        for (const ac::FinanceAmount& a : x.lines) sum += a.result_minor;
        CHECK(sum == x.film.profit_minor(), "its lines add up to it");
        // Planned and paid: what contracts and budgets said, and what the books say.
        const auto agreed = [&](std::size_t i) { return x.film.planned[i]; };
        const auto paid = [&](std::size_t i) { return x.film.paid[i]; };
        const std::string group = "je.business_group='project:" + n(film) + "'";
        CHECK(agreed(0) == scalar(c, "SELECT sum(fee_minor) FROM talent_contract WHERE project_id=" + n(film) + " AND status<>'terminated';") && paid(0) == agreed(0), "people got what was agreed: " + n(paid(0)));
        for (std::size_t i = 1; i <= 3U; ++i) CHECK(agreed(i) > 0 && paid(i) == agreed(i), "a stage costs its budget: " + n(paid(i)) + " / " + n(agreed(i)));
        CHECK(agreed(1) + agreed(2) + agreed(3) + agreed(4) == x.film.budget_minor && agreed(4) > 0, "stages and the money for problems are the budget");
        CHECK(paid(4) == -booked(c, me, "a.code='5200'", group + " AND je.source_key LIKE 'incident:%'"), "problems cost what they cost: " + n(paid(4)) + " of " + n(agreed(4)));
        CHECK(x.film.paid_minor() <= x.film.cost_minor && x.film.planned_minor() > 0, "in all");
        CHECK(x.tickets.gross_minor == x.film.gross_minor && x.tickets.studio_minor == x.film.cinemas_minor &&
                  x.tickets.gross_minor == x.tickets.tax_minor + x.tickets.cinemas_minor + x.tickets.distributors_minor + x.tickets.studio_minor,
              "its tickets, part by part");
        CHECK(x.tickets.cinemas_minor > x.tickets.distributors_minor && x.tickets.distributors_minor > 0, "cinemas get more than distributors");
        CHECK(std::llabs(x.film.gross_minor - scalar(c, "SELECT CAST(sum(s.gross_minor*1.0*s.fx_numerator/s.fx_denominator) AS INTEGER) FROM settlement s JOIN distribution_contract k ON k.id=s.contract_id WHERE k.producer_id=" + n(me) + ";")) < 200,
              "tickets in the studio's money, at the rate of each week");
        CHECK(!books.film(c, scalar(c, "SELECT id FROM project WHERE lead_company_id<>" + n(me) + " LIMIT 1;"), now, x, &e), "not a rival's film");
        CHECK(books.forecast(c, now, f, &e) && f.films.empty() && f.return_films == 1, "its result now counts for the next one");
        return true;
    }

    /** All rows of a table, page by page. */
    bool rows_of(const ac::FinanceBooks& books, SqliteConnection& c, std::int64_t now, pc::PageRequest q, std::vector<pc::QueryRow>& out, std::string& why)
    {
        out.clear();
        std::string e;
        q.limit = 7;
        for (;;)
        {
            pc::QueryPage page;
            CHECK(books.page(c, now, q, page, &e) && page.ok, q.kind + ": " + e);
            out.insert(out.end(), page.rows.begin(), page.rows.end());
            q.offset += q.limit;
            if (q.offset >= page.total)
            {
                CHECK(page.total == static_cast<std::int64_t>(out.size()), q.kind + ": as many rows as it says");
                return true;
            }
        }
    }

    bool fn008_tables(std::string& why)
    {
        ac::CareerService svc(fresh_dir("fn008"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        REQUIRE(advance_to(svc, month_start(2027, 6U) + 9 * kDay, why));
        const std::int64_t now = state_of(svc).current_minute;
        const std::int64_t busy = scalar(c, "SELECT producer_id FROM release_run r JOIN company co ON co.id=r.producer_id WHERE co.is_player=0 GROUP BY producer_id ORDER BY count(*) DESC,producer_id LIMIT 1;");
        std::string e;
        ac::FinanceBooks books;
        CHECK(books.update(c, busy, &e), e);
        std::vector<pc::QueryRow> rows;
        pc::PageRequest q = request("finance_entries");
        REQUIRE(rows_of(books, c, now, q, rows, why));
        CHECK(rows.size() > 100U && int_of(rows.front(), "balance_minor") == balance(c, busy, "1000"), "the newest first, with the cash of today");
        for (std::size_t i = 1; i < rows.size(); ++i)
        {
            const std::int64_t in = std::max<std::int64_t>(0, int_of(rows[i - 1], "in_minor")), out = std::max<std::int64_t>(0, int_of(rows[i - 1], "out_minor"));
            CHECK(int_of(rows[i - 1], "balance_minor") - in + out == int_of(rows[i], "balance_minor"), "every balance follows from the row below");
        }
        for (const pc::QueryRow& row : rows) CHECK(!text_of(row, "memo").empty() && !text_of(row, "at_date").empty() && !text_of(row, "section_name").empty(), "every row says what it was");
        const std::size_t all = rows.size();
        q.state = "in";
        REQUIRE(rows_of(books, c, now, q, rows, why));
        const std::size_t in = rows.size();
        q.state = "out";
        REQUIRE(rows_of(books, c, now, q, rows, why));
        CHECK(in > 0U && !rows.empty() && in + rows.size() <= all, "money in and money out");
        q = request("finance_entries");
        q.role = "people";
        REQUIRE(rows_of(books, c, now, q, rows, why));
        std::int64_t fees = 0;
        for (const pc::QueryRow& row : rows) fees -= int_of(row, "result_minor");
        CHECK(fees == -booked(c, busy, "a.code='5100'"), "one department");
        const std::int64_t film = int_of(rows.front(), "project_id");
        const std::string title = text_of(rows.front(), "film");
        q = request("finance_entries", film);
        REQUIRE(rows_of(books, c, now, q, rows, why));
        CHECK(!rows.empty() && std::all_of(rows.begin(), rows.end(), [&](const pc::QueryRow& r) { return int_of(r, "project_id") == film; }), "one film");
        const std::size_t of_film = rows.size();
        q = request("finance_entries");
        q.text = title;
        REQUIRE(rows_of(books, c, now, q, rows, why));
        CHECK(rows.size() >= of_film, "found by its title");
        q.text = "100%_no such thing";
        REQUIRE(rows_of(books, c, now, q, rows, why));
        CHECK(rows.empty(), "and nothing where nothing fits");
        q = request("finance_entries");
        q.format = "year";
        q.sort = "out";
        q.ascending = false;
        REQUIRE(rows_of(books, c, now, q, rows, why));
        CHECK(rows.size() > 2U && rows.size() < all && int_of(rows[0], "out_minor") >= int_of(rows[1], "out_minor") && int_of(rows[1], "out_minor") >= int_of(rows[2], "out_minor"), "this year's largest payments first");

        std::vector<ac::FilmFinance> films;
        CHECK(books.films(c, films, &e), e);
        for (const char* sort : {"released", "title", "gross", "income", "cost", "profit", "return"})
        {
            q = request("finance_films");
            q.sort = sort;
            for (const bool up : {true, false})
            {
                q.ascending = up;
                REQUIRE(rows_of(books, c, now, q, rows, why));
                CHECK(rows.size() >= 3U && rows.size() <= films.size(), std::string("films by ") + sort);
                const std::string key = std::string(sort) == "cost" ? "cost_minor" : std::string(sort) + "_minor";
                if (field(rows[0], key) == nullptr) continue;
                for (std::size_t i = 1; i < rows.size(); ++i)
                {
                    const std::int64_t a = field(rows[i - 1], key)->i, b = field(rows[i], key)->i;
                    CHECK(up ? a <= b : a >= b, std::string("in order of ") + sort);
                }
            }
        }
        const std::size_t made = rows.size();
        q = request("finance_films", 0, 0, "released");
        REQUIRE(rows_of(books, c, now, q, rows, why));
        const std::size_t released = rows.size();
        q.role = "making";
        REQUIRE(rows_of(books, c, now, q, rows, why));
        CHECK(released > 0U && released + rows.size() == made, "films in cinemas or later, and films in the works");

        std::vector<ac::FinanceDue> dues;
        CHECK(ac::finance_dues(c, busy, now, dues, &e), e);
        q = request("finance_dues", 0, 0, "out");
        REQUIRE(rows_of(books, c, now, q, rows, why));
        const std::size_t to_pay = rows.size();
        q.role = "in";
        q.sort = "amount";
        REQUIRE(rows_of(books, c, now, q, rows, why));
        CHECK(to_pay > 0U && to_pay + rows.size() == dues.size(), "to pay and to receive");
        for (const char* kind : {"finance_films", "finance_dues", "finance_entries"})
        {
            pc::QueryPage page;
            q = request(kind);
            q.sort = "salary";
            CHECK(!books.page(c, now, q, page, &e) && !page.ok, "an unknown order is refused");
            q.sort.clear();
            q.limit = 0;
            CHECK(!books.page(c, now, q, page, &e), "an empty page is refused");
            CHECK(ac::FinanceBooks::handles(kind) && !pc::query_page(c, request(kind)).ok, "these tables come from the runtime only");
        }
        return true;
    }

    bool wait_for_job(ac::CareerRuntime& rt, std::uint64_t id, ac::CareerJobResult& out, std::string& why)
    {
        CHECK(id != 0ULL, "job queued");
        for (int i = 0; i < 60'000; ++i)
        {
            for (ac::CareerJobResult& r : rt.poll(8))
            {
                if (r.job_id != id) continue;
                out = std::move(r);
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        why = "the job did not finish";
        return false;
    }

    bool fn009_the_players_own(std::string& why)
    {
        ac::CareerRuntime rt(fresh_dir("fn009"));
        ac::FinanceReport r;
        ac::FinanceForecast f;
        std::string e;
        CHECK(!rt.finance_report_for_player("all", r, e) && !e.empty() && !rt.page(request("finance_entries")).ok, "nothing without a career");
        std::string first;
        for (int k = 0; k < 2; ++k)
        {
            ac::CareerJob create;
            create.kind = ac::CareerJobKind::Create;
            create.setup = setup(dc::WorldSize::Tiny, k == 0 ? dc::CapitalTier::Major : dc::CapitalTier::Indie, 2026U + static_cast<std::uint32_t>(k));
            ac::CareerJobResult done;
            REQUIRE(wait_for_job(rt, rt.submit(create), done, why));
            CHECK(done.ok, "create: " + done.error);
            CHECK(rt.finance_report_for_player("all", r, e), e);
            const pc::CareerSummary now = rt.snapshot().summary;
            CHECK(r.cash_end_minor == now.cash_minor && r.currency == now.currency_code, "the money of the career that is open");
            const pc::QueryPage page = rt.page(request("finance_entries"));
            CHECK(page.ok && page.total == 1 && int_of(page.rows[0], "balance_minor") == now.cash_minor, "its first booking");
            if (k == 0) first = done.uuid;
        }
        ac::CareerJob open;
        open.kind = ac::CareerJobKind::Open;
        open.uuid = first;
        ac::CareerJobResult done;
        REQUIRE(wait_for_job(rt, rt.submit(open), done, why));
        ac::CareerJob adv;
        adv.kind = ac::CareerJobKind::Command;
        adv.command.command_id = "fn009";
        adv.command.kind = ac::CommandKind::AdvanceTo;
        adv.command.target_minute = rt.snapshot().summary.current_minute + 70 * kDay;
        REQUIRE(wait_for_job(rt, rt.submit(adv), done, why));
        CHECK(done.ok, done.error);
        const pc::CareerSummary now = rt.snapshot().summary;
        CHECK(rt.finance_report_for_player("all", r, e) && r.cash_end_minor == now.cash_minor && r.expense_minor > 0 && r.income_minor == 0, "back in the first one, two months later: " + e);
        CHECK(rt.finance_forecast_for_player(f, e) && f.cash_minor == now.cash_minor && f.months.back().balance_agreed_minor < now.cash_minor, "and what comes next: " + e);
        // Rivals have films and contracts by now; none of it shows.
        CHECK(rt.page(request("finance_films")).total == 0 && rt.page(request("finance_dues")).total == 0, "nothing of any rival");
        ac::FilmFinanceDetail x;
        CHECK(!rt.film_finance_for_player(1, x, e), "nor one of their films");
        rt.shutdown();
        return true;
    }

    /** As many bookings as a busy studio makes in a hundred years. */
    bool fn010_a_hundred_years_of_books(std::string& why)
    {
        ac::CareerService svc(fresh_dir("fn010"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc), start = state_of(svc).current_minute;
        const char* const codes[] = {"4100", "5100", "4600", "5200", "5300", "4820", "5970", "5400"};
        const std::string currency = currency_of(c, me);
        constexpr std::int64_t kEntries = 130'000;
        const std::int64_t end = cal::add_months(start, 1200);
        std::string e;
        CHECK(c.execute("BEGIN;"), "begin");
        for (std::int64_t i = 0; i < kEntries; ++i)
        {
            const char* code = codes[i % 8];
            pc::LedgerPosting p;
            p.company_id = me;
            p.currency_code = currency;
            p.source_key = "load:" + n(i);
            p.business_group = "test";
            p.memo = "Load " + n(i);
            p.at_minute = start + (end - start) / kEntries * i;
            const std::int64_t amount = 1'000 + i % 977;
            if (code[0] == '4') p.lines = {{pc::kAccountCash, amount, 0}, {code, 0, amount}};
            else p.lines = {{code, amount, 0}, {pc::kAccountCash, 0, amount}};
            CHECK(pc::post_entry(c, p, nullptr, &e), e);
        }
        CHECK(c.execute("COMMIT;"), "commit");
        const auto ms = [](auto since) { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - since).count(); };
        auto t = std::chrono::steady_clock::now();
        ac::FinanceBooks books;
        CHECK(books.update(c, me, &e) && books.size() > static_cast<std::size_t>(kEntries), "read: " + e);
        const long long first = ms(t);
        t = std::chrono::steady_clock::now();
        CHECK(books.update(c, me, &e), e);
        const long long again = ms(t);
        t = std::chrono::steady_clock::now();
        ac::FinanceReport all, twelve;
        CHECK(books.report(c, end, "all", all, &e) && books.report(c, end, "twelve", twelve, &e), e);
        const long long reports = ms(t);
        t = std::chrono::steady_clock::now();
        ac::FinanceForecast f;
        CHECK(books.forecast(c, end, f, &e), e);
        const long long forecast = ms(t);
        t = std::chrono::steady_clock::now();
        pc::QueryPage page;
        pc::PageRequest q = request("finance_entries");
        q.text = "Load 1299";
        CHECK(books.page(c, end, q, page, &e) && page.total == 111, "found: " + n(page.total));
        const long long search = ms(t);
        std::printf("       %lld bookings: first read %lld ms, then %lld ms; two reports %lld ms, forecast %lld ms, search %lld ms\n", (long long)books.size(), first, again, reports, forecast, search);
        CHECK(all.step == "year" && all.buckets.size() == 101U && all.cash_end_minor == balance(c, me, "1000"), "a hundred years and the first days of the next: " + n(static_cast<std::int64_t>(all.buckets.size())));
        CHECK(first < 5'000 && again < 100 && reports < 500 && forecast < 500 && search < 1'000, "quick enough to open a page");
        return true;
    }

    // =====================================================================
    // Runner
    // =====================================================================

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)(std::string&);
    };

    const TestCase kTests[] = {
        {"FN-001", "every account has a line in the reports, and reading them changes nothing", fn001_lines},
        {"FN-002", "two years of every studio: all figures add up to the books", fn002_all_studios},
        {"FN-003", "and in a second world", fn003_second_world},
        {"FN-004", "reading bit by bit gives the same as reading at once", fn004_step_by_step},
        {"FN-005", "this month, this year, last year, twelve months and everything", fn005_periods},
        {"FN-006", "the bank takes to the last coin what the plan said", fn006_the_bank_keeps_its_plan},
        {"FN-007", "one film from the green light to the last ticket: costs, forecast, profit", fn007_a_film},
        {"FN-008", "the tables: pages, order, search and choice", fn008_tables},
        {"FN-009", "only the open career, only the player's studio", fn009_the_players_own},
        {"FN-010", "a hundred years of bookings open as fast as the first", fn010_a_hundred_years_of_books},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_finance_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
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
    std::printf("\n%d/%d finance tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
