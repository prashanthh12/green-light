// T7.2 the economy of a studio (EC-001 ..): offices and staff every month, a
// bank that lends and takes interest and parts, bills that wait for money, the
// owners' profit, rivals that borrow, mix the sizes of their films and close,
// older saves, and careers from when films could be remade.
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally ids (EC-001,EC-004) as argv[2].

#include "../../src/application/career/career_outcomes.h"
#include "../../src/application/career/career_service.h"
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

    std::string digest(SqliteConnection& c)
    {
        return text_scalar(c, "SELECT (SELECT count(*)||'/'||COALESCE(sum(balance_minor),0)||'/'||COALESCE(sum(interest_minor),0)||'/'||COALESCE(sum(rate_bp),0) FROM loan)||':'||(SELECT count(*)||'/'||COALESCE(sum(unpaid_minor),0) FROM studio_finance)||':'||"
                              "(SELECT count(*)||'/'||COALESCE(sum(amount_minor),0) FROM owner_payment)||':'||(SELECT count(*)||'/'||sum(debit_minor) FROM journal_line)||':'||(SELECT count(*)||'/'||sum(length(title)) FROM project);");
    }

    // =====================================================================
    // Tests
    // =====================================================================

    bool ec001_bootstrap(std::string& why)
    {
        ac::CareerService svc(fresh_dir("ec001"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        CHECK(pc::latest_career_schema_version() == 24 && scalar(c, "PRAGMA user_version;") == 24, "migration 024 is the latest");
        CHECK(text_scalar(c, "SELECT module||'/'||version||'/'||status FROM rule_version WHERE id=33;") == "studio_economy/t7-economy-1/provisional", "the rule is there and provisional");
        CHECK(scalar(c, "SELECT (SELECT count(*) FROM loan)+(SELECT count(*) FROM studio_finance)+(SELECT count(*) FROM owner_payment);") == 0, "nobody owes anything on the first day");
        const std::uint64_t before = fingerprint_of(svc);
        const std::string uuid = svc.open_uuid();
        svc.close_career();
        std::string e;
        CHECK(svc.open_career(uuid, &e) && fingerprint_of(svc) == before, "reopening changes nothing " + e);
        return true;
    }

    bool ec002_rules(std::string& why)
    {
        // The rate: inflation, a margin, more for a weak name and for much debt.
        CHECK(ac::loan_rate_bp(300, 10'000, 0, 1'000) == 500 && ac::loan_rate_bp(300, 0, 0, 1'000) == 900 && ac::loan_rate_bp(300, 0, 1'000, 1'000) == 1'300, "the rate");
        CHECK(ac::loan_rate_bp(9'000, 0, 1'000, 1'000) == ac::kHighestRateBp && ac::loan_rate_bp(-500, 10'000, 0, 1'000) == ac::kMarginBp && ac::loan_rate_bp(0, 5'000, 5, 0) > 0, "within limits");
        for (std::int64_t name = 0; name < 10'000; name += 500)
        {
            CHECK(ac::loan_rate_bp(400, name, 100, 1'000) >= ac::loan_rate_bp(400, name + 500, 100, 1'000) && ac::loan_rate_bp(400, name, 100, 1'000) <= ac::loan_rate_bp(400, name, 700, 1'000), "a better name pays less, more debt costs more");
        }
        // The plan: equal parts to exactly nothing.
        for (const std::int64_t amount : {1LL, 999LL, 1'000'003LL, 4'000'000'000'000'000'000LL})
        {
            std::int64_t last = amount;
            for (std::int64_t k = 0; k <= 48; ++k)
            {
                const std::int64_t left = ac::loan_planned_balance(amount, 48, k);
                CHECK(left <= last && left >= 0 && (k > 0 || left == amount) && (k < 48 || left == 0), "the plan falls to nothing: " + n(amount) + " after " + n(k));
                last = left;
            }
        }
        // The quote is what the loan costs month by month.
        ac::BankView bank;
        bank.limit_minor = 10'000'000'000;
        bank.free_minor = bank.limit_minor;
        bank.reputation = 5'000;
        bank.inflation_bp = 400;
        const std::int64_t now = month_start(2026, 1U);
        for (const std::int64_t months : ac::kLoanMonths)
        {
            const std::int64_t amount = 1'000'000'000;
            const ac::LoanQuote q = ac::loan_quote(bank, now, amount, months);
            std::int64_t sum = 0;
            for (std::int64_t m = 1; m <= months; ++m) sum += ac::loan_planned_balance(amount, months - 12, std::max<std::int64_t>(0, m - 1 - 12)) * q.rate_bp / 120'000;
            CHECK(std::llabs(sum - q.interest_total_minor) * 100 <= sum * 2, "interest in all for " + n(months) + " months: " + n(sum) + " against " + n(q.interest_total_minor));
            CHECK(q.interest_month_minor == amount * q.rate_bp / 120'000 && q.part_minor == amount / (months - 12), "a month of it");
            CHECK(q.first_part_at == month_start(2027, 2U) && q.ends_at == cal::add_months(q.first_part_at, static_cast<std::int32_t>(months - 13)), "its dates");
        }
        for (const auto& mix : ac::kSizeMixPct) CHECK(mix[0] + mix[1] + mix[2] + mix[3] == 100 && mix[0] >= mix[1] && mix[1] >= mix[2] && mix[2] >= mix[3], "how rivals mix the sizes of their films");
        return true;
    }

    bool ec003_running_costs(std::string& why)
    {
        ac::CareerService svc(fresh_dir("ec003"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc);
        const ac::StudioMoney first = money_of(svc);
        CHECK(first.costs.office_minor > 0 && first.costs.staff_minor == 0, "an office, and nobody works on a film yet");
        const std::int64_t cash = balance(c, me, "1000");
        REQUIRE(advance_to(svc, month_start(2026, 2U) - 1, why));
        CHECK(balance(c, me, "1000") == cash, "nothing before the first");
        REQUIRE(advance_to(svc, month_start(2026, 2U), why));
        { const std::int64_t office = money_of(svc).costs.office_minor; CHECK(balance(c, me, "5970") == office && balance(c, me, "1000") == cash - office && std::llabs(office - first.costs.office_minor) * 50 < office, "the first month is paid, at the prices of that day"); }
        CHECK(scalar(c, "SELECT count(*) FROM company co JOIN company_role r ON r.company_id=co.id AND r.role='studio' WHERE co.status='active' AND NOT EXISTS(SELECT 1 FROM journal_entry e WHERE e.company_id=co.id AND "
                        "e.source_key='running:'||co.id||':2026-2');") == 0,
              "every studio pays");
        CHECK(scalar(c, "SELECT count(*) FROM journal_entry e JOIN company co ON co.id=e.company_id WHERE e.source_key LIKE 'running:%' AND NOT EXISTS(SELECT 1 FROM company_role r WHERE r.company_id=co.id AND r.role='studio');") == 0, "and nobody else");
        // A film brings people who are paid all year round, and leaves the average after three years.
        const std::int64_t film = create_project(svc, "Paper Lanterns", "drama", "mid", why);
        CHECK(film > 0, why);
        REQUIRE(staff_core(svc, film, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
        REQUIRE(produce(svc, film, why));
        const ac::StudioMoney busy = money_of(svc);
        const std::int64_t budget = scalar(c, "SELECT production_budget_minor FROM project_plan WHERE project_id=" + n(film) + ";");
        CHECK(busy.costs.films_a_year_minor == budget / 3 && busy.costs.staff_minor == budget / 3 / 100, "staff follows the budgets of three years: " + n(busy.costs.staff_minor));
        REQUIRE(advance_to(svc, cal::add_months(scalar(c, "SELECT greenlit_at FROM project_plan WHERE project_id=" + n(film) + ";"), 36) + kDay, why));
        CHECK(money_of(svc).costs.staff_minor == 0, "nobody is kept for a film of three years ago");
        CHECK(scalar(c, "SELECT count(*) FROM journal_entry WHERE company_id=" + n(me) + " AND source_key LIKE 'running:%';") >= 36, "every month");
        return check_money(c, why);
    }

    bool ec004_asking_the_bank(std::string& why)
    {
        ac::CareerService svc(fresh_dir("ec004"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc);
        const ac::StudioMoney m = money_of(svc, 0, 0);
        CHECK(m.bank.problem.empty() && m.bank.free_minor == m.bank.limit_minor && m.bank.free_minor > m.bank.least_minor && m.bank.owed_minor == 0 && m.quotes.empty(), "the bank would lend: " + m.bank.problem);
        const std::uint64_t untouched = fingerprint_of(svc);
        CHECK(borrow(svc, m.bank.free_minor, 18).error_code == "invalid_command" && borrow(svc, m.bank.free_minor, 0).error_code == "invalid_command", "for two, three or five years");
        CHECK(borrow(svc, 0, 36).error_code == "invalid_command" && borrow(svc, -5, 36).error_code == "invalid_command", "an amount");
        CHECK(borrow(svc, m.bank.least_minor - 1, 36).error_code == "invalid_command" && borrow(svc, m.bank.free_minor + 1, 36).error_code == "invalid_command", "neither too little nor too much");
        CHECK(repay(svc, 1, 0).error_code == "not_found" && pay_owners(svc, 0).error_code == "invalid_command" && fingerprint_of(svc) == untouched, "refusals change nothing");
        // Half of what is possible, then the rest at a higher price.
        const std::int64_t cash = balance(c, me, "1000"), half = m.bank.free_minor / 2;
        const std::vector<ac::LoanQuote> quotes = money_of(svc, 0, half).quotes;
        CHECK(quotes.size() == ac::kLoanMonths.size() && quotes[1].months == 36 && quotes[0].part_minor > quotes[2].part_minor && quotes[0].interest_total_minor < quotes[2].interest_total_minor, "a quote for each length");
        const ac::CommandResult one = borrow(svc, half, 36);
        CHECK(one.ok, one.error);
        CHECK(balance(c, me, "1000") == cash + half && balance(c, me, "2100") == -half, "the money is there, and owed");
        CHECK(scalar(c, "SELECT rate_bp FROM loan WHERE id=" + n(one.entity_id) + ";") == quotes[1].rate_bp && scalar(c, "SELECT ends_at FROM loan WHERE id=" + n(one.entity_id) + ";") == quotes[1].ends_at, "as quoted");
        const ac::StudioMoney after = money_of(svc);
        CHECK(after.bank.free_minor == m.bank.limit_minor - half && after.bank.limit_minor == m.bank.limit_minor && after.loans.size() == 1U && after.loans[0].next_minor > 0, "it would lend the rest");
        const ac::CommandResult two = borrow(svc, after.bank.free_minor, 60);
        CHECK(two.ok && scalar(c, "SELECT rate_bp FROM loan WHERE id=" + n(two.entity_id) + ";") > quotes[2].rate_bp, "at a higher rate " + two.error);
        CHECK(money_of(svc).bank.problem.find("as much as") != std::string::npos && borrow(svc, m.bank.least_minor, 24).error_code == "invalid_stage", "and then nothing more");
        CHECK(!c.execute(("UPDATE loan SET rate_bp=1 WHERE id=" + n(one.entity_id) + ";").c_str()) && !c.execute("DELETE FROM loan;"), "the terms are final");
        // The same command twice is one loan.
        ac::CareerCommand again;
        again.command_id = "twice";
        again.kind = ac::CommandKind::Studio;
        again.studio_action = ac::StudioAction::RepayLoan;
        again.studio.loan_id = two.entity_id;
        const ac::CommandResult r1 = svc.execute(again), r2 = svc.execute(again);
        CHECK(r1.ok && r2.ok && scalar(c, "SELECT payments FROM loan WHERE id=" + n(two.entity_id) + ";") == 1, "a repeated command does nothing: " + r1.error + r2.error);
        ac::StudioArgs a, b;
        a.amount_minor = b.amount_minor = 5;
        a.months = 24;
        b.months = 36;
        CHECK(ac::studio_action_canonical(ac::StudioAction::TakeLoan, a) != ac::studio_action_canonical(ac::StudioAction::TakeLoan, b), "the length is part of a command");
        return check_money(c, why);
    }

    bool ec005_life_of_a_loan(std::string& why)
    {
        ac::CareerService svc(fresh_dir("ec005"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t amount = money_of(svc).bank.free_minor / 2;
        const ac::LoanQuote q = money_of(svc, 0, amount).quotes.at(0);
        const ac::CommandResult r = borrow(svc, amount, 24);
        CHECK(r.ok, r.error);
        const std::string loan = " FROM loan WHERE id=" + n(r.entity_id) + ";";
        std::int64_t expected = 0;
        for (std::int32_t m = 1; m <= 24; ++m)
        {
            const auto spent = [&] { return balance(c, player_of(svc), "5960") + balance(c, player_of(svc), "2100"); }; // interest, and less debt
            const std::int64_t promised = money_of(svc).loans.at(0).next_minor, before = spent();
            REQUIRE(advance_to(svc, cal::add_months(month_start(2026, 1U), m), why));
            expected += promised;
            const std::int64_t left = scalar(c, "SELECT balance_minor" + loan);
            CHECK(spent() - before == promised, "month " + n(m) + " costs what the page said: " + n(promised));
            CHECK(m <= 12 ? left == amount : left == ac::loan_planned_balance(amount, 12, m - 12), "after month " + n(m) + ": " + n(left));
        }
        CHECK(text_scalar(c, "SELECT status" + loan) == "repaid" && scalar(c, "SELECT closed_at" + loan) == q.ends_at, "paid back on its last day");
        const std::int64_t interest = scalar(c, "SELECT interest_minor" + loan);
        CHECK(interest == balance(c, player_of(svc), "5960") && std::llabs(interest - q.interest_total_minor) * 100 <= interest * 2, "it cost what the bank said: " + n(interest) + " against " + n(q.interest_total_minor));
        CHECK(expected == amount + interest, "every month cost what the page had said the month before");
        CHECK(inbox_count(c, "money.loan_repaid") == 1 && inbox_count(c, "money.loan_late") == 0 && balance(c, player_of(svc), "2100") == 0, "a letter from the bank");
        REQUIRE(advance_days(svc, 40, why));
        CHECK(scalar(c, "SELECT interest_minor" + loan) == interest && money_of(svc).loans.at(0).next_minor == 0, "and then nothing more");
        return check_money(c, why);
    }

    bool ec006_paying_back_early(std::string& why)
    {
        ac::CareerService svc(fresh_dir("ec006"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t amount = money_of(svc).bank.free_minor / 2;
        const std::int64_t id = borrow(svc, amount, 60).entity_id;
        REQUIRE(advance_days(svc, 20, why));
        const std::uint64_t untouched = fingerprint_of(svc);
        CHECK(repay(svc, id, 1).error_code == "invalid_command" && repay(svc, id, amount * 2).error_code == "invalid_command" && repay(svc, id, -1).error_code == "invalid_command" && fingerprint_of(svc) == untouched,
              "less than the interest, or more than is owed");
        const ac::CommandResult part = repay(svc, id, amount / 2);
        const std::int64_t left = scalar(c, "SELECT balance_minor FROM loan WHERE id=" + n(id) + ";");
        CHECK(part.ok && left > amount / 2 && left < amount / 2 + amount / 50, "interest first, then the loan: " + n(left));
        // Paid ahead of the plan, the bank asks for less later: only interest until the plan is lower than the debt.
        REQUIRE(advance_to(svc, month_start(2028, 1U), why));
        CHECK(scalar(c, "SELECT balance_minor FROM loan WHERE id=" + n(id) + ";") == left, "no part is due for a while");
        REQUIRE(leave(svc, player_of(svc), 1'000, why));
        CHECK(repay(svc, id, 0).error_code == "insufficient_funds", "not without the money");
        REQUIRE(give(svc, player_of(svc), amount * 2, why));
        CHECK(repay(svc, id, 0).ok && text_scalar(c, "SELECT status FROM loan WHERE id=" + n(id) + ";") == "repaid" && repay(svc, id, 0).error_code == "not_found", "all of it, once");
        return check_money(c, why);
    }

    bool ec007_no_money(std::string& why)
    {
        ac::CareerService svc(fresh_dir("ec007"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc), amount = money_of(svc).bank.free_minor / 2;
        const std::int64_t id = borrow(svc, amount, 24).entity_id;
        REQUIRE(leave(svc, me, 0, why));
        REQUIRE(advance_to(svc, month_start(2026, 2U), why));
        ac::StudioMoney m = money_of(svc);
        CHECK(m.unpaid_minor == m.costs.total() && m.unpaid_since == month_start(2026, 2U) && m.loans.at(0).overdue_minor > 0, "the month is owed: " + n(m.unpaid_minor));
        CHECK(!m.bank.problem.empty() && borrow(svc, m.bank.least_minor, 24).error_code == "invalid_stage", "the bank lends nothing more");
        CHECK(pay_owners(svc, 1).error_code == "invalid_stage", "nor do the owners get anything");
        REQUIRE(advance_to(svc, month_start(2026, 5U), why));
        CHECK(inbox_count(c, "money.bills_open") == 1 && inbox_count(c, "money.loan_late") == 1, "one letter about each, not one a month");
        CHECK(money_of(svc).unpaid_since == month_start(2026, 2U), "since then");
        // A little money pays the oldest bill, a lot pays everything.
        const std::int64_t month = money_of(svc).costs.total();
        REQUIRE(give(svc, me, month * 5 / 2, why));
        REQUIRE(advance_to(svc, month_start(2026, 6U), why));
        m = money_of(svc);
        CHECK(m.available_minor == 0 && m.unpaid_minor > month * 2 && m.unpaid_minor < month * 3, "four open months and a new one, two and a half paid: " + n(m.unpaid_minor));
        REQUIRE(give(svc, me, amount * 3, why));
        REQUIRE(advance_to(svc, month_start(2026, 7U), why));
        m = money_of(svc);
        CHECK(m.unpaid_minor == 0 && !m.unpaid_since.has_value() && m.loans.at(0).overdue_minor == 0 && m.loans.at(0).balance_minor == amount && m.bank.problem.empty(), "all is well again");
        // Whoever never pays owes at most twice as much, however long it takes.
        REQUIRE(leave(svc, me, 0, why));
        REQUIRE(advance_to(svc, month_start(2040, 1U), why));
        CHECK(scalar(c, "SELECT balance_minor FROM loan WHERE id=" + n(id) + ";") == amount * 2 && scalar(c, "SELECT overdue_minor FROM loan WHERE id=" + n(id) + ";") == amount * 2, "no debt without end");
        CHECK(money_of(svc).unpaid_minor > month * 12 && inbox_count(c, "money.loan_late") == 2, "the studio stays open");
        return check_money(c, why);
    }

    bool ec017_two_loans(std::string& why)
    {
        ac::CareerService svc(fresh_dir("ec017"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc), free = money_of(svc).bank.free_minor;
        const ac::CommandResult a = borrow(svc, free / 4, 24), b = borrow(svc, free / 3, 24);
        CHECK(a.ok && b.ok && a.entity_id != b.entity_id, a.error + b.error);
        REQUIRE(leave(svc, me, 0, why));
        REQUIRE(advance_to(svc, month_start(2026, 3U), why)); // the calendar goes on
        const std::string late = text_scalar(c, "SELECT body FROM inbox_item WHERE kind='money.loan_late';");
        const auto times = [](const std::string& text, const std::string& part) {
            int found = 0;
            for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) ++found;
            return found;
        };
        CHECK(inbox_count(c, "money.loan_late") == 1 && times(late, "is late now") == 2, "one letter about both: " + late);
        CHECK(scalar(c, "SELECT count(*) FROM loan WHERE overdue_minor>0;") == 2, "both are late");
        REQUIRE(give(svc, me, free * 4, why));
        REQUIRE(advance_to(svc, month_start(2028, 2U), why));
        const std::string paid = text_scalar(c, "SELECT body FROM inbox_item WHERE kind='money.loan_repaid';");
        CHECK(scalar(c, "SELECT count(*) FROM loan WHERE status='repaid';") == 2 && inbox_count(c, "money.loan_repaid") == 1 && times(paid, "paid back in full") == 2, "both end on the same day: " + paid);
        return check_money(c, why);
    }

    bool ec008_owners(std::string& why)
    {
        ac::CareerService svc(fresh_dir("ec008"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc);
        const ac::StudioMoney m = money_of(svc);
        CHECK(m.owners_problem.empty() && m.owners_most_minor == m.available_minor && m.owners_minor == 0, "all that is free");
        CHECK(pay_owners(svc, m.available_minor + 1).error_code == "insufficient_funds", "not more");
        const std::int64_t cash = balance(c, me, "1000");
        CHECK(pay_owners(svc, 5'000'000).ok && pay_owners(svc, 5'000'000).ok && balance(c, me, "1000") == cash - 10'000'000 && money_of(svc).owners_minor == 10'000'000, "paid out");
        CHECK(!c.execute("DELETE FROM owner_payment;") && !c.execute("UPDATE owner_payment SET amount_minor=1;"), "which is final");
        const std::int64_t id = borrow(svc, m.bank.least_minor, 24).entity_id;
        CHECK(pay_owners(svc, 1).error_code == "invalid_stage" && money_of(svc).owners_most_minor == 0, "not with a loan");
        CHECK(repay(svc, id, 0).ok && pay_owners(svc, 1).ok, "and again without one");
        return check_money(c, why);
    }

    /** A rival that only makes films, has nothing in the works and has shown at least one film. */
    std::int64_t idle_rival(SqliteConnection& c, int skip = 0)
    {
        return scalar(c, "SELECT c.id FROM company c JOIN studio_profile s ON s.company_id=c.id WHERE c.status='active' AND c.is_player=0 AND (SELECT count(*) FROM company_role r WHERE r.company_id=c.id)=1 "
                         "AND NOT EXISTS(SELECT 1 FROM project p WHERE p.lead_company_id=c.id AND p.origin='career' AND p.stage NOT IN('catalogue','cancelled')) ORDER BY c.id LIMIT 1 OFFSET " + n(skip) + ";");
    }

    bool ec009_a_rival_closes(std::string& why)
    {
        ac::CareerService svc(fresh_dir("ec009"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t rival = idle_rival(c);
        CHECK(rival > 0, "a rival");
        // It borrowed, lost everything and is too careful to begin again.
        const std::string at = n(state_of(svc).current_minute), currency = text_scalar(c, "SELECT operating_currency FROM company WHERE id=" + n(rival) + ";");
        const std::int64_t amount = money_of(svc, rival).bank.least_minor * 3;
        CHECK(c.execute(("INSERT INTO loan(company_id,currency_code,amount_minor,balance_minor,rate_bp,taken_at,first_part_at,ends_at,parts,interest_until,status,rule_version_id) VALUES(" + n(rival) + ",'" + currency + "'," + n(amount) + "," +
                         n(amount) + ",900," + at + "," + n(month_start(2027, 2U)) + "," + n(month_start(2029, 1U)) + ",24," + at + ",'open',33);").c_str()), c.last_error());
        pc::LedgerPosting p;
        p.company_id = rival;
        p.currency_code = currency;
        p.source_key = "loan:1";
        p.business_group = "money:" + n(rival);
        p.memo = "Bank loan";
        p.at_minute = state_of(svc).current_minute;
        p.lines = {{pc::kAccountCash, amount, 0}, {pc::kAccountBankLoans, 0, amount}};
        std::string e;
        CHECK(c.execute("BEGIN;") && pc::post_entry(c, p, nullptr, &e) && c.execute("COMMIT;"), e);
        const auto without_money = [&](std::uint32_t month) { return advance_to(svc, month_start(2026, month) - 1, why) && leave(svc, rival, 0, why) && advance_to(svc, month_start(2026, month), why); };
        for (std::uint32_t month = 2U; month <= 7U; ++month) REQUIRE(without_money(month));
        CHECK(text_scalar(c, "SELECT status FROM company WHERE id=" + n(rival) + ";") == "active", "patience for half a year");
        for (std::uint32_t month = 8U; month <= 9U; ++month) REQUIRE(without_money(month));
        CHECK(text_scalar(c, "SELECT status FROM company WHERE id=" + n(rival) + ";") == "failed" && scalar(c, "SELECT closed_at FROM company WHERE id=" + n(rival) + ";") >= month_start(2026, 8U), "then it closes");
        CHECK(scalar(c, "SELECT status='written_off' AND written_off_minor>=amount_minor AND balance_minor=0 FROM loan WHERE company_id=" + n(rival) + ";") == 1, "the bank loses its money");
        CHECK(balance(c, rival, "2100") == 0 && balance(c, rival, "2200") == 0 && scalar(c, "SELECT count(*) FROM industry_change WHERE kind='studio_closed' AND company_id=" + n(rival) + ";") == 1, "its books are settled");
        REQUIRE(advance_days(svc, 3, why));
        CHECK(scalar(c, "SELECT count(*) FROM news_item WHERE template_key='industry.studio_closed';") >= 1, "the press writes about it");
        // No more bills; what its films still earn by signed contracts goes on.
        REQUIRE(advance_days(svc, 70, why));
        CHECK(scalar(c, "SELECT count(*) FROM journal_entry e JOIN company co ON co.id=e.company_id WHERE e.company_id=" + n(rival) + " AND e.at_minute>co.closed_at AND (e.source_key LIKE 'running:%' OR e.source_key LIKE 'loan:%');") == 0,
              "no more bills");
        return check_money(c, why);
    }

    bool ec010_owners_of_rivals(std::string& why)
    {
        ac::CareerService svc(fresh_dir("ec010"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t rich = idle_rival(c), poor = idle_rival(c, 1);
        const std::int64_t gift = balance(c, rich, "1000") * 50;
        REQUIRE(advance_to(svc, month_start(2027, 1U) - 1, why));
        REQUIRE(give(svc, rich, gift, why));
        REQUIRE(leave(svc, poor, 100, why));
        const std::int64_t mine = balance(c, player_of(svc), "3100");
        REQUIRE(advance_to(svc, month_start(2027, 1U), why));
        const std::int64_t taken = balance(c, rich, "3100");
        CHECK(taken > gift / 100 * 30 && taken < gift / 100 * 62, "the owners take most of what is not needed: " + n(taken) + " of " + n(gift));
        CHECK(balance(c, poor, "3100") == 0 && balance(c, player_of(svc), "3100") == mine, "nothing where nothing is left, and the player decides alone");
        CHECK(scalar(c, "SELECT count(*) FROM owner_payment WHERE at_minute<>" + n(month_start(2027, 1U)) + ";") == 0, "in January");
        return check_money(c, why);
    }

    bool npc_world(std::string& why, const std::string& name, std::uint32_t seed)
    {
        ac::CareerService svc(fresh_dir(name));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established, seed), why));
        SqliteConnection& c = svc.writer();
        for (std::int32_t y = 2027; y <= 2032; ++y)
        {
            REQUIRE(advance_to(svc, month_start(y, 1U), why));
            REQUIRE(check_money(c, why));
            CHECK(scalar(c, "SELECT count(*) FROM (SELECT p.lead_company_id FROM project p JOIN project_plan l ON l.project_id=p.id WHERE p.origin='career' AND p.lead_company_id<>" + kPlayer +
                                " AND p.stage NOT IN('released','catalogue','cancelled') AND l.budget_tier IN('tentpole','mega') GROUP BY 1 HAVING count(*)>" + n(ac::kLargeInWorks) + " OR sum(l.budget_tier='mega')>" + n(ac::kMegasInWorks) + ");") == 0,
                  "no rival has too many large films in the works");
        }
        const std::string films = "FROM project_plan l JOIN project p ON p.id=l.project_id WHERE p.origin='career' AND l.greenlit_at IS NOT NULL AND p.lead_company_id<>" + kPlayer;
        const std::int64_t all = scalar(c, "SELECT count(*) " + films + ";");
        std::string sizes;
        int kinds = 0;
        for (const ac::BudgetTier t : ac::kAllTiers)
        {
            const std::int64_t k = scalar(c, "SELECT count(*) " + films + " AND l.budget_tier='" + ac::budget_tier_name(t) + "';");
            sizes += std::string(sizes.empty() ? "" : ", ") + ac::budget_tier_name(t) + " " + n(100 * k / std::max<std::int64_t>(1, all)) + "%";
            if (k * 100 >= all * 3) ++kinds;
        }
        CHECK(kinds >= 5, "films of all sizes: " + sizes);
        const std::string busy_ones = "SELECT count(*) FROM (SELECT p.lead_company_id " + films + " GROUP BY 1 HAVING count(*)>=6";
        const std::int64_t busy = scalar(c, busy_ones + ");"), one_size = scalar(c, busy_ones + " AND count(DISTINCT l.budget_tier)=1);");
        CHECK(one_size * 5 <= busy, "hardly any busy studio makes only one size: " + n(one_size) + " of " + n(busy)); // small ones can; 5 of 114 in five worlds
        const std::int64_t loans = scalar(c, "SELECT count(*) FROM loan;");
        CHECK(loans >= 3 && scalar(c, "SELECT count(*) FROM (SELECT company_id FROM loan WHERE status='open' GROUP BY 1 HAVING count(*)>2);") == 0, "rivals borrow, two loans at most: " + n(loans));
        CHECK(scalar(c, "SELECT count(*) FROM loan WHERE status='repaid';") >= 1 && scalar(c, "SELECT count(*) FROM owner_payment;") >= 3, "and pay back, and pay their owners");
        CHECK(scalar(c, "SELECT count(*) FROM loan WHERE company_id=" + kPlayer + ";") == 0, "nobody borrows in the player's name");
        std::printf("       six years: %lld films (%s); %lld loans, %lld paid back, %lld lost; %lld payments to owners; %lld studios closed\n", (long long)all, sizes.c_str(), (long long)loans,
                    (long long)scalar(c, "SELECT count(*) FROM loan WHERE status='repaid';"), (long long)scalar(c, "SELECT count(*) FROM loan WHERE status='written_off';"), (long long)scalar(c, "SELECT count(*) FROM owner_payment;"),
                    (long long)scalar(c, "SELECT count(*) FROM industry_change WHERE kind='studio_closed';"));
        return true;
    }
    bool ec011_npc_world(std::string& why) { return npc_world(why, "ec011", 4242U); }
    bool ec012_npc_world_two(std::string& why) { return npc_world(why, "ec012", 77U); }

    bool ec013_older_save(std::string& why)
    {
        const fs::path root = fresh_dir("ec013");
        std::string uuid, e;
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established, 9U), why));
            uuid = svc.open_uuid();
            REQUIRE(advance_to(svc, month_start(2027, 3U) + 9 * kDay, why));
        }
        const std::string path = plat::utf8_from_path(root / plat::path_from_utf8(uuid) / "career.sqlite3");
        {
            SqliteConnection c;
            CHECK(c.open(path), "open the file");
            REQUIRE(older_saves::remove_economy(c, &why));
            for (const char* sql : {"DROP INDEX pitch_by_previous;", "DROP INDEX offer_by_role;", "DROP INDEX award_result_by_day;", "DROP TABLE loan;", "DROP TABLE studio_finance;", "DROP TABLE owner_payment;", "DELETE FROM migration_history WHERE version=21;", "PRAGMA user_version=20;"}) CHECK(c.execute(sql), std::string(sql) + " " + c.last_error());
        }
        ac::CareerService svc(root);
        CHECK(svc.open_career(uuid, &e), "open the older save: " + e);
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "PRAGMA user_version;") == 24 && scalar(c, "SELECT count(*) FROM rule_version WHERE id=33;") == 1, "upgraded to schema 24");
        const std::int64_t me = player_of(svc), cash = balance(c, me, "1000");
        CHECK(money_of(svc).costs.total() > 0 && balance(c, me, "5970") == 0 && money_of(svc).bank.problem.empty(), "nothing is charged for the past");
        REQUIRE(advance_to(svc, month_start(2027, 4U), why));
        const std::int64_t month = money_of(svc).costs.total(); // at the prices of that day
        CHECK(balance(c, me, "1000") == cash - month && balance(c, me, "5970") == month, "the next first of a month is the first one");
        REQUIRE(advance_to(svc, month_start(2028, 2U), why));
        return check_money(c, why);
    }

    bool ec014_determinism(std::string& why)
    {
        std::string reopened;
        ac::CareerService a(fresh_dir("ec014a"));
        REQUIRE(create(a, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 31U), why));
        REQUIRE(advance_to(a, month_start(2026, 3U), why));
        CHECK(borrow(a, money_of(a).bank.free_minor / 2, 24).ok, "a loan");
        ac::CareerService b(fresh_dir("ec014b"));
        REQUIRE(twin(a, g_test_dir / "ec014a", b, why));
        const std::int64_t target = month_start(2028, 2U) + 3 * kDay;
        REQUIRE(advance_to(a, target, why));
        while (state_of(b).current_minute < target)
        {
            REQUIRE(advance_to(b, std::min(target, state_of(b).current_minute + 9 * kDay + 61), why));
            if (state_of(b).current_minute > month_start(2027, 1U) && reopened.empty())
            {
                reopened = b.open_uuid();
                b.close_career();
                std::string e;
                CHECK(b.open_career(reopened, &e), "reopen: " + e);
            }
        }
        CHECK(digest(a.writer()) == digest(b.writer()), "one jump or many steps: " + digest(a.writer()) + " / " + digest(b.writer()));
        return check_money(a.writer(), why) && check_money(b.writer(), why);
    }

    bool ec015_what_others_see(std::string& why)
    {
        // The page gets its figures from the runtime, only for the player; nothing public tells what a rival owes.
        ac::CareerService svc(fresh_dir("ec015"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t rival = idle_rival(c);
        REQUIRE(advance_to(svc, month_start(2026, 3U) - 1, why));
        REQUIRE(leave(svc, rival, 0, why));
        REQUIRE(advance_to(svc, month_start(2026, 3U), why));
        CHECK(money_of(svc, rival).unpaid_minor > 0, "a rival owes money");
        for (const char* kind : {"companies", "company_profile"})
        {
            const pc::PageRequest q = request(kind, rival);
            const pc::QueryPage page = pc::query_page(svc.writer(), q);
            CHECK(page.ok, std::string(kind) + ": " + page.error);
            for (const auto& row : page.rows)
            {
                for (const auto& kv : row)
                {
                    for (const char* hidden : {"unpaid", "loan", "overdue", "owed", "trouble"}) CHECK(kv.first.find(hidden) == std::string::npos, std::string(kind) + " shows " + kv.first);
                }
            }
        }
        const pc::PageRequest books = request("accounts", rival);
        const pc::QueryPage page = pc::query_page(svc.writer(), books);
        CHECK(page.ok, page.error);
        for (const auto& row : page.rows) CHECK(text_of(row, "code") != "2200", "only one's own books");
        return true;
    }

    bool ec016_owners_give_up(std::string& why)
    {
        ac::CareerService svc(fresh_dir("ec016"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established, 5U), why));
        SqliteConnection& c = svc.writer();
        REQUIRE(advance_to(svc, month_start(2027, 2U) + 3 * kDay, why));
        // A rival with one film being made and another still on paper.
        const std::string of = "(SELECT count(*) FROM project p WHERE p.lead_company_id=c.id AND p.origin='career' AND p.stage";
        const std::int64_t rival = scalar(c, "SELECT c.id FROM company c JOIN studio_profile s ON s.company_id=c.id WHERE c.status='active' AND (SELECT count(*) FROM company_role r WHERE r.company_id=c.id)=1 AND " + of +
                                                 " IN('preproduction','shooting','postproduction'))>0 AND " + of + "='development')>0 ORDER BY c.id LIMIT 1;");
        CHECK(rival > 0, "a busy rival");
        const std::string id = n(rival), now = n(state_of(svc).current_minute);
        CHECK(c.execute(("INSERT INTO studio_finance(company_id,closing_since) VALUES(" + id + "," + now + ") ON CONFLICT(company_id) DO UPDATE SET closing_since=excluded.closing_since;").c_str()), c.last_error());
        const std::int64_t making = scalar(c, "SELECT count(*) FROM project WHERE lead_company_id=" + id + " AND stage IN('preproduction','shooting','postproduction','release_ready');");
        const std::int64_t shown = scalar(c, "SELECT count(*) FROM release_run WHERE producer_id=" + id + " AND kind='original' AND status<>'cancelled';");
        const std::string status = "SELECT status FROM company WHERE id=" + id + ";";
        REQUIRE(advance_days(svc, 32, why));
        CHECK(text_scalar(c, status) == "active" && scalar(c, "SELECT count(*) FROM project WHERE lead_company_id=" + id + " AND stage='development';") == 0, "films on paper are given up, films in production are not");
        for (int month = 0; month < 60 && text_scalar(c, status) == "active"; ++month) REQUIRE(advance_days(svc, 31, why));
        CHECK(text_scalar(c, status) == "failed", "it closes when its last film is done");
        CHECK(scalar(c, "SELECT count(*) FROM project WHERE lead_company_id=" + id + " AND created_at>" + now + ";") == 0, "nothing new was begun");
        CHECK(scalar(c, "SELECT count(*) FROM release_run WHERE producer_id=" + id + " AND kind='original' AND status='completed';") >= shown + making - 1, "its films were shown");
        const std::int64_t closed = scalar(c, "SELECT closed_at FROM company WHERE id=" + id + ";");
        CHECK(text_scalar(c, "SELECT detail FROM industry_change WHERE kind='studio_closed' AND company_id=" + id + ";") == "owners", "for the right reason");
        CHECK(scalar(c, "SELECT count(*) FROM owner_payment WHERE company_id=" + id + " AND at_minute=" + n(closed) + ";") == 1, "the owners take what is left");
        REQUIRE(advance_days(svc, 3, why));
        CHECK(scalar(c, "SELECT count(*) FROM news_item WHERE template_key='industry.studio_closed' AND body LIKE '%owners give up%';") == 1, "and the press says so");
        return check_money(c, why);
    }

    // ------------------------------------------------------------------ runner

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)(std::string&);
    };

    const TestCase kTests[] = {
        {"EC-001", "the rule is there once, and nobody owes anything on the first day", ec001_bootstrap},
        {"EC-002", "interest, equal parts, quotes and the sizes rivals choose", ec002_rules},
        {"EC-003", "offices and staff on the first of every month, for every studio", ec003_running_costs},
        {"EC-004", "the bank's limit, its rates, and what it refuses", ec004_asking_the_bank},
        {"EC-005", "a loan from the first day to the last", ec005_life_of_a_loan},
        {"EC-006", "paying back a part or all of it early", ec006_paying_back_early},
        {"EC-007", "without money bills wait, payments are late, and a debt has an end", ec007_no_money},
        {"EC-008", "profit for the owners, not with debts", ec008_owners},
        {"EC-009", "a rival that cannot pay closes, and the bank loses its money", ec009_a_rival_closes},
        {"EC-010", "the owners of rivals take what is not needed, in January", ec010_owners_of_rivals},
        {"EC-011", "six years of rivals: all sizes of films, loans, owners", ec011_npc_world},
        {"EC-012", "and in a second world", ec012_npc_world_two},
        {"EC-013", "a schema 20 save upgrades and pays from the next month on", ec013_older_save},
        {"EC-014", "one jump, many steps and a reopened career give the same books", ec014_determinism},
        {"EC-016", "owners give up on a studio: it finishes its films, then closes", ec016_owners_give_up},
        {"EC-015", "what a rival owes stays private", ec015_what_others_see},
        {"EC-017", "two loans late, and paid back, on one day: one letter about both", ec017_two_loans},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_economy_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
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
    std::printf("\n%d/%d economy tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
