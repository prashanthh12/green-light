// T6.7 the industry over many years (LT-001 ..): people learn, age and stop,
// newcomers follow them, studios close and are founded, countries follow their
// own course between fixed limits, and the books of every year agree with what
// happened. The player's studio lives by the same rules but is never closed.
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally an id filter as argv[2].

#include "../../src/application/career/career_service.h"
#include "../../src/application/career/long_term.h"
#include "../../src/application/career/premium_formats.h"
#include "../../src/application/career/release_operations.h"
#include "../../src/application/career/release_rules.h"
#include "../../src/application/career/studio_economy.h"
#include "../../src/application/career/studio_operations.h"
#include "../../src/application/career/studio_rules.h"
#include "../../src/application/career/world_data_pack.h"
#include "../../src/core/calendar/civil_calendar.h"
#include "../../src/core/platform/utf8_path.h"
#include "../../src/persistence/career/career_ledger.h"
#include "../../src/persistence/career/career_queries.h"
#include "../../src/persistence/career/career_repository.h"
#include "../../src/persistence/career/career_schema.h"
#include "../../src/persistence/sqlite/sqlite_configuration.h"
#include "../../src/persistence/sqlite/sqlite_connection.h"
#include "../support/exchange_checks.h"
#include "../support/archive_checks.h"
#include "../support/older_saves.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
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

    /** The first Friday at least `days` days after now (00:00). */
    std::int64_t friday_after(ac::CareerService& svc, std::int64_t days)
    {
        std::int64_t d = cal::start_of_day(state_of(svc).current_minute) + days * kDay;
        while (cal::weekday_from_minute(d) != ac::kWeekdayFriday) d += kDay;
        return d;
    }

    std::int64_t home_market(ac::CareerService& svc)
    {
        return scalar(svc.writer(), "SELECT home_market_id FROM company WHERE id=" + n(player_of(svc)) + ";");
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

    /** Theatrical invariants that must hold at every committed boundary. */
    bool check_release_invariants(SqliteConnection& c, std::string& why)
    {
        CHECK(scalar(c,
                  "SELECT count(*) FROM release_run r WHERE r.status='completed' AND r.kind='original' AND EXISTS(SELECT 1 FROM release_market m WHERE m.run_id=r.id "
                  "AND m.status<>'cancelled') AND (NOT EXISTS(SELECT 1 FROM film_result f WHERE f.run_id=r.id) "
                  "OR NOT EXISTS(SELECT 1 FROM reputation_history h WHERE h.run_id=r.id));") == 0,
              "every completed run has a public result and a reputation change (t5-outcome-1)");
        CHECK(scalar(c, "SELECT count(*) FROM film_result f JOIN release_run r ON r.id=f.run_id WHERE r.status<>'completed';") == 0,
              "results only for completed runs");
        CHECK(scalar(c, "SELECT count(*) FROM company WHERE reputation<0 OR reputation>10000;") == 0, "reputation within range");
        CHECK(scalar(c,
                  "SELECT count(*) FROM reputation_history h JOIN release_run r ON r.id=h.run_id WHERE r.verdict IN('flop','disaster') "
                  "AND h.after_rating>h.before_rating AND (SELECT audience_score FROM film_result f WHERE f.run_id=r.id)<=50;") == 0,
              "a poorly received flop never raises reputation");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT entry_id FROM journal_line GROUP BY entry_id HAVING sum(debit_minor)<>sum(credit_minor));") == 0,
              "every journal entry balanced");
        CHECK(scalar(c, "SELECT count(*) FROM show_day WHERE sold>capacity OR sold<0 OR cancelled<0;") == 0, "no show day oversold");
        CHECK(scalar(c, "SELECT count(*) FROM show_day WHERE gross_minor<>sold*price_minor OR refunded_minor<>cancelled*price_minor;") == 0,
              "gross and refunds match tickets");
        CHECK(scalar(c, "SELECT count(*) FROM settlement WHERE gross_minor<>tax_minor+net_minor OR net_minor<>exhibitor_minor+distributor_minor+producer_minor;") == 0,
              "every settlement adds up");
        CHECK(scalar(c,
                  "SELECT count(*) FROM settlement s WHERE NOT EXISTS(SELECT 1 FROM distribution_contract k JOIN archived_run a ON a.run_id=k.run_id WHERE k.id=s.contract_id) AND (s.gross_minor<>(SELECT COALESCE(sum(d.gross_minor),0) FROM show_day d WHERE d.settlement_id=s.id) "
                  "OR s.admissions<>(SELECT COALESCE(sum(d.admissions),0) FROM show_day d WHERE d.settlement_id=s.id) "
                  "OR s.tax_minor<>(SELECT COALESCE(sum(d.tax_minor),0) FROM show_day d WHERE d.settlement_id=s.id));") == 0,
              "settlements equal the show days they cover");
        CHECK(scalar(c,
                  "SELECT count(*) FROM settlement s WHERE NOT EXISTS(SELECT 1 FROM distribution_contract k JOIN archived_run a ON a.run_id=k.run_id WHERE k.id=s.contract_id) AND (s.exhibitor_minor<>(SELECT COALESCE(sum(amount_minor),0) FROM settlement_line l WHERE l.settlement_id=s.id AND l.kind='exhibitor') "
                  "OR s.gross_minor<>(SELECT COALESCE(sum(gross_minor),0) FROM settlement_line l WHERE l.settlement_id=s.id AND l.kind='exhibitor') "
                  "OR s.tax_minor<>(SELECT COALESCE(sum(amount_minor),0) FROM settlement_line l WHERE l.settlement_id=s.id AND l.kind='tax') "
                  "OR s.distributor_minor<>(SELECT COALESCE(sum(amount_minor),0) FROM settlement_line l WHERE l.settlement_id=s.id AND l.kind='distributor') "
                  "OR s.producer_minor<>(SELECT COALESCE(sum(amount_minor),0) FROM settlement_line l WHERE l.settlement_id=s.id AND l.kind='producer'));") == 0,
              "settlement lines add up to their settlement");
        CHECK(scalar(c,
                  "SELECT count(*) FROM settlement_line l JOIN settlement s ON s.id=l.settlement_id WHERE l.kind='exhibitor' AND s.settled_at>=(SELECT detail_from FROM archive_rule) AND l.amount_minor<>"
                  "(SELECT COALESCE(sum(jl.credit_minor),0) FROM journal_entry e JOIN journal_line jl ON jl.entry_id=e.id JOIN account a ON a.id=jl.account_id "
                  "WHERE e.source_key='settle:'||s.id||':exh:'||l.circuit_id AND a.code='4300');") == 0,
              "each exhibitor's share is booked as exhibition revenue");
        CHECK(scalar(c,
                  "SELECT count(*) FROM settlement s WHERE s.settled_at>=(SELECT detail_from FROM archive_rule) AND s.distributor_minor<>"
                  "(SELECT COALESCE(sum(jl.credit_minor),0) FROM journal_entry e JOIN journal_line jl ON jl.entry_id=e.id JOIN account a ON a.id=jl.account_id "
                  "WHERE e.source_key='settle:'||s.id||':dist' AND a.code='4200');") == 0,
              "each distributor commission is booked");
        const std::string condensed = archive_checks::problem(c);
        CHECK(condensed.empty(), "what was condensed adds up: " + condensed);
        CHECK(scalar(c,
                  "SELECT count(*) FROM release_run r WHERE r.producer_receipts_minor<>(SELECT COALESCE(sum(s.producer_home_minor),0) FROM settlement s "
                  "JOIN distribution_contract k ON k.id=s.contract_id WHERE k.run_id=r.id);") == 0,
              "producer receipts equal settled producer shares");
        CHECK(scalar(c,
                  "SELECT count(*) FROM release_run r WHERE r.release_at>=(SELECT detail_from FROM archive_rule) AND r.producer_receipts_minor<>(SELECT COALESCE(sum(l.debit_minor),0) FROM journal_line l "
                  "JOIN journal_entry e ON e.id=l.entry_id JOIN account a ON a.id=l.account_id JOIN company co ON co.id=r.producer_id "
                  "WHERE e.business_group='release:'||r.id AND e.company_id=r.producer_id AND a.code='1000' AND e.currency_code=co.operating_currency);") == 0,
              "producer cash received equals receipts");
        CHECK(scalar(c,
                  "SELECT count(*) FROM settlement s JOIN distribution_contract k ON k.id=s.contract_id WHERE "
                  "abs(s.producer_home_minor-s.producer_minor*1.0*s.fx_numerator/s.fx_denominator)>1;") == 0,
              "FX conversions follow the recorded rate");
        REQUIRE(exchange_checks::all_at_real_rates(c, why));
        CHECK(scalar(c, "SELECT count(*) FROM show_day WHERE settlement_id IS NOT NULL AND recognized_at IS NULL;") == 0, "only recognised days are settled");
        CHECK(scalar(c, older_saves::kOtherSplits) == 0,
              "every signed term is the approved split");
        CHECK(scalar(c,
                  "SELECT count(*) FROM release_run r WHERE r.status IN('planned','booking','playing') AND "
                  "(SELECT count(*) FROM release_run x WHERE x.project_id=r.project_id AND x.status IN('planned','booking','playing'))>1;") == 0,
              "one active release per film");
        CHECK(scalar(c, "SELECT count(*) FROM release_run r JOIN project p ON p.id=r.project_id WHERE r.status='playing' AND p.stage<>'released';") == 0,
              "playing films are in the released stage");
        CHECK(scalar(c, "SELECT count(*) FROM release_run r JOIN project p ON p.id=r.project_id WHERE r.status='completed' AND p.stage<>'catalogue' AND NOT EXISTS(SELECT 1 FROM release_run x WHERE x.project_id=p.id AND x.status='playing');") == 0,
              "completed runs move films to the catalogue");
        CHECK(scalar(c, "SELECT count(*) FROM pragma_foreign_key_check;") == 0, "foreign keys valid");
        return true;
    }

    bool fund(ac::CareerService& svc, std::int64_t tickets, std::string& why)
    {
        const pc::CareerState st = state_of(svc);
        pc::LedgerPosting p;
        p.company_id = st.player_company_id;
        p.currency_code = text_scalar(svc.writer(), "SELECT operating_currency FROM company WHERE id=" + n(st.player_company_id) + ";");
        p.source_key = "test:capital";
        p.business_group = "test";
        p.memo = "Test capital";
        p.at_minute = st.current_minute;
        std::int64_t amount = 0;
        std::string e;
        CHECK(ac::cost_worth(svc.writer(), st.player_company_id, tickets, amount, &e), e);
        p.lines = {{pc::kAccountCash, amount, 0}, {pc::kAccountEquity, 0, amount}};
        CHECK(pc::post_entry(svc.writer(), p, nullptr, &e), "fund: " + e);
        return true;
    }

    constexpr const char* kPlayer = "(SELECT player_company_id FROM career)";

    std::int64_t today(ac::CareerService& svc) { return state_of(svc).current_minute; }
    std::int64_t date(std::int32_t year, std::uint32_t month, std::uint32_t day) { return cal::minute_from_date(cal::CivilDate{year, month, day}); }

    /** Money in or out of a studio, as one balanced entry. */
    bool move_cash(ac::CareerService& svc, std::int64_t company, std::int64_t amount, std::string& why)
    {
        if (amount == 0) return true;
        static int counter = 0;
        pc::LedgerPosting p;
        p.company_id = company;
        p.currency_code = text_scalar(svc.writer(), "SELECT operating_currency FROM company WHERE id=" + n(company) + ";");
        p.source_key = "test:cash:" + n(++counter);
        p.business_group = "test";
        p.memo = "Test money";
        p.at_minute = today(svc);
        if (amount > 0) p.lines = {{pc::kAccountCash, amount, 0}, {pc::kAccountEquity, 0, amount}};
        else p.lines = {{pc::kAccountEquity, -amount, 0}, {pc::kAccountCash, 0, -amount}};
        std::string e;
        CHECK(pc::post_entry(svc.writer(), p, nullptr, &e), "money: " + e);
        return true;
    }

    std::int64_t available(ac::CareerService& svc, std::int64_t company)
    {
        std::int64_t v = 0;
        pc::available_cash(svc.writer(), company, text_scalar(svc.writer(), "SELECT operating_currency FROM company WHERE id=" + n(company) + ";"), v, nullptr);
        return v;
    }

    bool drain(ac::CareerService& svc, std::int64_t company, std::string& why) { return move_cash(svc, company, -std::max<std::int64_t>(0, available(svc, company)), why); }

    std::string status_of(SqliteConnection& c, const std::string& table, std::int64_t id) { return text_scalar(c, "SELECT status FROM " + table + " WHERE id=" + n(id) + ";"); }
    std::int64_t changes(SqliteConnection& c, const std::string& where) { return scalar(c, "SELECT count(*) FROM industry_change WHERE " + where + ";"); }

    pc::QueryPage page(SqliteConnection& c, const std::string& kind, std::int64_t entity = 0, const std::string& role = "", const std::string& state = "")
    {
        pc::PageRequest r;
        r.kind = kind;
        r.entity_id = entity;
        r.role = role;
        r.state = state;
        r.limit = 500;
        r.ascending = kind == "studio_ranking";
        return pc::query_page(c, r);
    }

    std::int64_t cell(const pc::QueryRow& row, const std::string& key)
    {
        for (const auto& [k, v] : row)
        {
            if (k == key) return v.kind == pc::QueryValue::Kind::Null ? -1 : v.i;
        }
        return -999999;
    }

    std::string words(const pc::QueryRow& row, const std::string& key)
    {
        for (const auto& [k, v] : row)
        {
            if (k == key) return v.s;
        }
        return "?";
    }

    /** What must hold for people, studios, countries and the yearly books at every committed boundary. */
    bool check_industry(SqliteConnection& c, std::string& why)
    {
        // People.
        CHECK(scalar(c, "SELECT count(*) FROM person WHERE (status='retired')<>(retired_at IS NOT NULL) OR retired_at<stops_at OR (retired_at IS NOT NULL AND stops_at IS NULL);") == 0, "who is retired has a day for it");
        CHECK(scalar(c, "SELECT count(*) FROM person p WHERE (p.status='retired')<>EXISTS(SELECT 1 FROM industry_change i WHERE i.person_id=p.id AND i.kind='retired' AND i.at_minute=p.retired_at);") == 0, "every retirement is on record");
        CHECK(scalar(c, "SELECT count(*) FROM person p JOIN talent_contract k ON k.person_id=p.id AND k.status='active' WHERE p.status<>'active';") == 0, "nobody leaves a film they signed for");
        CHECK(scalar(c, "SELECT count(*) FROM person p JOIN talent_offer o ON o.person_id=p.id WHERE o.created_at>=p.stops_at;") == 0, "nobody is asked after the day they stop");
        CHECK(scalar(c, "SELECT count(*) FROM person p JOIN project_pitch t ON p.id IN(t.director_person_id,t.writer_person_id) WHERE t.status='pending' AND p.status<>'active';") == 0, "no idea waits for somebody who has left");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT name FROM person GROUP BY name HAVING count(*)>1);") == 0, "every name belongs to one person");
        CHECK(scalar(c, "SELECT count(*) FROM industry_change i JOIN person p ON p.id=i.person_id WHERE i.kind='newcomer' AND ((SELECT count(*) FROM person_profession f WHERE f.person_id=p.id AND f.is_primary=1)<>1 OR "
                        "(SELECT count(*) FROM person_attribute a WHERE a.person_id=p.id AND a.at_minute=i.at_minute) NOT IN(5,6) OR (i.at_minute-p.born_at)/525949 NOT BETWEEN 18 AND 40 OR p.debut_at<i.at_minute);") == 0,
              "newcomers are complete and of a sensible age");
        CHECK(scalar(c, "SELECT count(*) FROM person_attribute WHERE value NOT BETWEEN 0 AND 10000 OR visibility<>'hidden';") == 0, "abilities stay within bounds and hidden");
        CHECK(scalar(c, "SELECT count(*) FROM person p WHERE p.debut_at IS NULL AND EXISTS(SELECT 1 FROM movie_credit k JOIN public_release h ON h.movie_id=k.movie_id WHERE k.person_id=p.id AND h.released_at<(SELECT max(processed_at) FROM scheduled_event WHERE kind='industry.generations')) "
                        "AND p.status='active';") == 0, "a first film is a debut");
        // Studios.
        CHECK(scalar(c, "SELECT count(*) FROM company WHERE (status='failed')<>(closed_at IS NOT NULL);") == 0 && status_of(c, "company", scalar(c, std::string("SELECT ") + kPlayer + ";")) == "active", "the player's studio never closes");
        CHECK(scalar(c, "SELECT count(*) FROM company c WHERE (c.status='failed')<>EXISTS(SELECT 1 FROM industry_change i WHERE i.company_id=c.id AND i.kind IN('studio_closed','effects_closed') AND i.at_minute=c.closed_at);") == 0, "every closing is on record");
        CHECK(scalar(c, "SELECT count(*) FROM company c JOIN project p ON p.lead_company_id=c.id WHERE c.status='failed' AND (p.stage NOT IN('released','catalogue','cancelled') OR p.created_at>c.closed_at);") == 0, "a closed studio leaves nothing half done");
        CHECK(scalar(c, "SELECT count(*) FROM company c WHERE c.status='failed' AND (EXISTS(SELECT 1 FROM project_pitch t WHERE t.to_company_id=c.id AND t.status='pending') OR EXISTS(SELECT 1 FROM license_negotiation x WHERE x.producer_id=c.id AND x.status='open') OR "
                        "EXISTS(SELECT 1 FROM ancillary_talk x WHERE x.status='open' AND c.id IN(x.seller_id,x.buyer_id)) OR EXISTS(SELECT 1 FROM release_run r WHERE r.producer_id=c.id AND r.status IN('planned','booking','playing')));") == 0,
              "nobody deals with a closed studio");
        CHECK(scalar(c, "SELECT count(*) FROM industry_change i WHERE i.kind='studio_founded' AND NOT(EXISTS(SELECT 1 FROM studio_profile s WHERE s.company_id=i.company_id) AND EXISTS(SELECT 1 FROM company_role r WHERE r.company_id=i.company_id AND r.role='studio') AND "
                        "EXISTS(SELECT 1 FROM journal_entry e WHERE e.company_id=i.company_id AND (e.source_key='opening:'||i.company_id OR e.source_key LIKE 'archive:'||i.company_id||':%') AND e.state='posted'));") == 0, "a new studio has a character, a business and money");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT name FROM company GROUP BY name HAVING count(*)>1);") == 0, "every company has its own name");
        CHECK(scalar(c, "SELECT count(*) FROM studio_profile WHERE slate_target NOT BETWEEN 1 AND " + n(ac::kMostSlate) + " OR risk_appetite NOT BETWEEN 0 AND 10000;") == 0, "plans stay within bounds");
        // Countries.
        CHECK(scalar(c, "SELECT count(*) FROM market_snapshot s JOIN market_snapshot f ON f.market_id=s.market_id AND f.at_minute=(SELECT min(x.at_minute) FROM market_snapshot x WHERE x.market_id=s.market_id) WHERE "
                        "s.admissions_per_capita_milli*100 NOT BETWEEN f.admissions_per_capita_milli*" + n(ac::kLeastAdmissionsPct - 1) + " AND f.admissions_per_capita_milli*" + n(ac::kMostAdmissionsPct + 1) + " OR s.demand_index NOT BETWEEN 1000 AND 10000 OR s.inflation_bp NOT BETWEEN 0 AND 2500;") == 0,
              "countries stay within their limits");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT m.id FROM market m LEFT JOIN market_course x ON x.market_id=m.id AND x.from_minute<=(SELECT current_minute FROM career) AND x.until_minute>(SELECT max(at_minute) FROM market_snapshot) GROUP BY m.id HAVING count(x.market_id)<>1);") == 0,
              "every country is on one course at a time");
        CHECK(scalar(c, "SELECT count(*) FROM cinema_circuit k WHERE k.screens<4 OR k.venues NOT BETWEEN 1 AND k.screens OR k.screens*" + n(ac::kMaxPremiumScreensPct) + "<100*COALESCE((SELECT sum(f.screens) FROM circuit_format f WHERE f.circuit_id=k.id AND f.effective_from="
                        "(SELECT max(x.effective_from) FROM circuit_format x WHERE x.circuit_id=f.circuit_id AND x.format_code=f.format_code)),0);") == 0, "chains keep their halls and at most half of them premium");
        // Money.
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT account_id,sum(debit_minor)-sum(credit_minor) AS total FROM journal_line GROUP BY account_id) l LEFT JOIN account_total t ON t.account_id=l.account_id WHERE t.balance_minor IS NOT l.total;") == 0 &&
                  scalar(c, "SELECT count(*) FROM account_total t WHERE t.balance_minor<>0 AND NOT EXISTS(SELECT 1 FROM journal_line l WHERE l.account_id=t.account_id);") == 0, "every balance is the sum of its ledger");
        // The books.
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT year FROM studio_year GROUP BY year HAVING min(place)<>1 OR max(place)<>count(*) OR count(DISTINCT place)<>count(*));") == 0, "every studio has its place");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT year,sum(admissions) AS a FROM studio_year GROUP BY year) s JOIN (SELECT year,sum(admissions) AS a FROM market_year GROUP BY year) m ON m.year=s.year WHERE m.a<>s.a "
                        "AND NOT EXISTS(SELECT 1 FROM company x WHERE x.status='failed');") == 0, "studios and countries counted the same tickets");
        CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE kind='industry.generations' AND state='pending';") == 1 && scalar(c, "SELECT count(*) FROM scheduled_event WHERE kind='industry.screens' AND state='pending';") == 1, "the next look is planned");
        REQUIRE(check_release_invariants(c, why));
        return true;
    }

    /** One small world, saved on a day of its first year, for the cases that need a January. */
    struct Saved
    {
        fs::path root;
        std::string uuid;
    };
    std::map<std::int64_t, Saved> g_saved;
    const Saved* saved_on(std::int64_t day, std::string& why)
    {
        const auto it = g_saved.find(day);
        if (it != g_saved.end()) return &it->second;
        Saved s;
        s.root = fresh_dir("base" + n(day));
        {
            ac::CareerService svc(s.root);
            if (!create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Established), why) || !advance_to(svc, day, why)) return nullptr;
            s.uuid = svc.open_uuid();
        }
        return &g_saved.emplace(day, std::move(s)).first->second;
    }

    std::unique_ptr<ac::CareerService> fork(std::int64_t day, const std::string& name, std::string& why)
    {
        const Saved* s = saved_on(day, why);
        if (s == nullptr) return nullptr;
        const fs::path root = fresh_dir(name);
        std::error_code ec;
        fs::copy(s->root, root, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
        auto svc = std::make_unique<ac::CareerService>(root);
        std::string e;
        if (ec || !svc->open_career(s->uuid, &e))
        {
            why = "open copy: " + ec.message() + " " + e;
            return nullptr;
        }
        return svc;
    }

    const std::int64_t kNovember = date(2026, 11U, 2U);

    // =====================================================================
    // Tests
    // =====================================================================

    bool lt001_bootstrap(std::string& why)
    {
        CHECK(pc::latest_career_schema_version() == 31, "migration 031 is the latest");
        const fs::path root = fresh_dir("lt001");
        std::string uuid, courses;
        std::uint64_t print = 0;
        const std::string all = "SELECT group_concat(market_id||course||yearly_bp||':'||until_minute,'|') FROM (SELECT * FROM market_course ORDER BY market_id);";
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Indie), why));
            uuid = svc.open_uuid();
            SqliteConnection& c = svc.writer();
            const std::int64_t markets = scalar(c, "SELECT count(*) FROM market;");
            CHECK(scalar(c, "SELECT count(*) FROM industry_base;") == 7 * markets && scalar(c, "SELECT sum(number) FROM industry_base WHERE kind='actor';") == 200 && scalar(c, "SELECT sum(number) FROM industry_base WHERE kind='director';") == 50 &&
                      scalar(c, "SELECT sum(number) FROM industry_base WHERE kind='writer';") == 75 && scalar(c, "SELECT sum(number) FROM industry_base WHERE kind='studio';") == 25, "everybody is counted once, the player's studio not at all");
            CHECK(scalar(c, "SELECT count(*) FROM market_course WHERE from_minute=(SELECT start_minute FROM career) AND from_admissions_milli=(SELECT admissions_per_capita_milli FROM market_snapshot s WHERE s.market_id=market_course.market_id);") == markets, "every country starts on a course");
            for (const char* t : {"industry_change", "market_year", "studio_year"}) CHECK(scalar(c, std::string("SELECT count(*) FROM ") + t + ";") == 0, std::string("nothing has changed yet: ") + t);
            CHECK(scalar(c, "SELECT count(*) FROM person WHERE status<>'active' OR stops_at IS NOT NULL;") == 0 && text_scalar(c, "SELECT status FROM rule_version WHERE id=28;") == "provisional", "everybody works, by provisional rules");
            CHECK(scalar(c, "SELECT due_minute FROM scheduled_event WHERE kind='industry.generations' AND state='pending';") == date(2026, 2U, 1U) && scalar(c, "SELECT due_minute FROM scheduled_event WHERE kind='industry.screens' AND state='pending';") == date(2027, 1U, 1U),
                  "the first of February, and the first Friday of 2027");
            CHECK(!c.execute("UPDATE market_course SET yearly_bp=0;") && !c.execute("DELETE FROM market_course;"), "a course stays on record");
            REQUIRE(check_industry(c, why));
            courses = text_scalar(c, all);
            print = fingerprint_of(svc);
        }
        ac::CareerService again(root);
        std::string e;
        CHECK(again.open_career(uuid, &e), "reopen: " + e);
        CHECK(fingerprint_of(again) == print, "reopening adds nothing");
        ac::CareerService twin(fresh_dir("lt001_twin")), other(fresh_dir("lt001_other"));
        REQUIRE(create(twin, setup(dc::WorldSize::Mvp, dc::CapitalTier::Indie), why));
        REQUIRE(create(other, setup(dc::WorldSize::Mvp, dc::CapitalTier::Indie, 7U), why));
        CHECK(text_scalar(twin.writer(), all) == courses && text_scalar(other.writer(), all) != courses, "the seed decides the courses");
        return true;
    }

    bool lt002_rules(std::string& why)
    {
        using ac::Craft;
        CHECK(ac::craft_after_year(Craft::Actor, 4000, 8000, 25, 2) > ac::craft_after_year(Craft::Actor, 4000, 8000, 25, 0) && ac::craft_after_year(Craft::Actor, 4000, 8000, 25, 0) > ac::craft_after_year(Craft::Actor, 4000, 8000, 50, 0) &&
                  ac::craft_after_year(Craft::Actor, 4000, 8000, 50, 0) > 4000, "work and youth teach faster");
        CHECK(ac::craft_after_year(Craft::Actor, 4000, 8000, 40, 9) == ac::craft_after_year(Craft::Actor, 4000, 8000, 40, 2), "more than two films a year teach nothing more");
        CHECK(ac::craft_after_year(Craft::Director, 7000, 7000, 66, 1) == 7000 && ac::craft_after_year(Craft::Director, 7000, 7000, 75, 1) < 7000 && ac::craft_after_year(Craft::Director, 7000, 7000, 87, 0) == 7000 - ac::kCraftLossMost, "a craft fades late and slowly");
        for (const Craft craft : ac::kAllCrafts)
        {
            std::int64_t skill = 2'000, top = 0;
            for (std::int64_t age = 20; age <= 88; ++age)
            {
                skill = ac::craft_after_year(craft, skill, 9'000, age, 1);
                CHECK(skill >= 0 && skill <= 9'000, "never past the potential");
                top = std::max(top, skill);
            }
            CHECK(top > 6'500 && skill < top, std::string("a full life as ") + ac::craft_name(craft) + ": best " + n(top) + ", at the end " + n(skill));
        }
        CHECK(ac::presence_after_year(5000, 30, 2) > 5000 && ac::presence_after_year(5000, 30, 0) == 5000 && ac::presence_after_year(5000, 60, 2) < 5000 && ac::presence_after_year(10, 80, 0) == 0, "presence");
        CHECK(ac::fame_after_year(9000, 0) > ac::fame_after_year(9000, 1) && ac::fame_after_year(9000, 2) > ac::fame_after_year(9000, 3), "who is not seen is forgotten faster");
        CHECK(9000 - ac::fame_after_year(9000, 0) > 2 * (4500 - ac::fame_after_year(4500, 0)) && ac::fame_after_year(ac::kFameFloor, 9) == ac::kFameFloor && ac::fame_after_year(520, 9) >= ac::kFameFloor, "who has most loses most, and nobody loses the last bit");
        CHECK(ac::retire_chance_bp(Craft::Actor, 40, 0, 3000) == 0 && ac::retire_chance_bp(Craft::Actor, 40, 5, 3000) == ac::kIdleLeaveBp && ac::retire_chance_bp(Craft::Actor, 40, 9, 3000) == ac::kLongIdleLeaveBp && ac::retire_chance_bp(Craft::Actor, 40, 9, 8000) == 0,
              "the young stop only when nobody calls, and the famous wait longer");
        CHECK(ac::retire_chance_bp(Craft::Actor, 70, 0, 0) > ac::retire_chance_bp(Craft::Actor, 63, 0, 0) && ac::retire_chance_bp(Craft::Writer, 63, 0, 0) == 0 && ac::retire_chance_bp(Craft::Writer, 88, 0, 9900) == 10'000, "age decides in the end");
        CHECK(ac::reputation_after_year(8000, false) == 8000 - 6400 * ac::kPassingYearPct / 100 && ac::reputation_after_year(8000, true) == 8000 - 6400 * ac::kQuietYearPct / 100 && ac::reputation_after_year(ac::kReputationKept, true) == ac::kReputationKept &&
                  ac::reputation_after_year(600, true) == 600 && ac::reputation_after_year(1005, true) == ac::kReputationKept, "a passing year and a quiet one");
        const ac::CourseWeights low = ac::course_weights(65, 1000), usual = ac::course_weights(100, 1000), high = ac::course_weights(155, 1000);
        CHECK(low.growing > usual.growing && high.growing < usual.growing && low.shrinking < usual.shrinking && high.shrinking > usual.shrinking && low.shrinking > 0 && high.growing > 0, "far from its start a country tends to come back");
        CHECK(ac::course_weights(100, 1000).growing > ac::course_weights(100, 3000).growing, "more room where people seldom go");
        CHECK(ac::population_growth_bp("IND", 2026) > ac::population_growth_bp("IND", 2046) && ac::population_growth_bp("IND", 2099) == 0 && ac::population_growth_bp("JPN", 2030) < 0 && ac::population_growth_bp("XXX", 2026) == ac::kUnknownCountryGrowthBp, "population");
        CHECK(ac::screens_after_year(1000, 5000) == 1000 + 10 * ac::kScreensStepPct && ac::screens_after_year(1000, 100) == 1000 - 10 * ac::kScreensStepPct && ac::screens_after_year(1000, 1003) == 1003 && ac::screens_after_year(5, 9) == 6, "screens move step by step");
        CHECK(ac::usual_inflation_bp(1'200, 0) == 1'200 && ac::usual_inflation_bp(1'200, 10) == 750 && ac::usual_inflation_bp(1'200, 30) == 525 && ac::usual_inflation_bp(100, 10) == 200 && ac::usual_inflation_bp(300, 77) == 300 && ac::usual_inflation_bp(1'200, -3) == 1'200,
              "a country's usual inflation nears the normal one: half of the way in ten years");
        for (const ac::MarketTemplate& t : ac::curated_market_templates()) CHECK(t.population_growth_bp >= -100 && t.population_growth_bp <= 300 && t.population_growth_bp != 0, std::string("a growth rate for ") + t.name);
        return true;
    }

    bool lt003_upgrade(std::string& why)
    {
        const Saved* s = saved_on(kNovember, why);
        if (s == nullptr) return false;
        const fs::path root = fresh_dir("lt003");
        fs::create_directories(root / s->uuid);
        {
            // The same career in the tables of schema 15, without anything this module added.
            std::string e;
            SqliteConnection c;
            CHECK(c.open(plat::utf8_from_path(root / s->uuid / "career.sqlite3")), "open target");
            persistence::sqlite::apply_sqlite_configuration(c, persistence::sqlite::SqliteDatabaseConfig::delete_full(), nullptr, &e);
            std::vector<pc::Migration> before(pc::career_migrations().begin(), pc::career_migrations().begin() + 15);
            CHECK(pc::migrate_career_database(c, before, std::string(), nullptr, &e), "migrate to 15: " + e);
            std::string path = plat::utf8_from_path(s->root / s->uuid / "career.sqlite3");
            for (std::size_t i = path.find('\''); i != std::string::npos; i = path.find('\'', i + 2)) path.insert(i, "'");
            REQUIRE(older_saves::remove_crew_from<SqliteConnection>(path, &why));
            CHECK(c.execute("PRAGMA foreign_keys=OFF;") && c.execute(("ATTACH '" + path + "' AS src;").c_str()) && c.execute("BEGIN;"), "attach: " + c.last_error());
            CHECK(scalar(c, "SELECT count(*) FROM src.industry_change;") == scalar(c, "SELECT count(*) FROM src.industry_change WHERE kind='newcomer';"), "only newcomers so far");
            std::vector<std::string> triggers;
            for (;;)
            {
                const std::string name = text_scalar(c, "SELECT name FROM main.sqlite_master WHERE type='trigger' ORDER BY name LIMIT 1;");
                if (name.empty()) break;
                triggers.push_back(text_scalar(c, "SELECT sql FROM main.sqlite_master WHERE type='trigger' AND name='" + name + "';"));
                CHECK(c.execute(("DROP TRIGGER main." + name + ";").c_str()), "drop trigger " + name);
            }
            static const std::map<std::string, std::string> kLeftOut = {
                {"scheduled_event", " WHERE kind NOT IN('industry.generations','industry.screens','industry.year')"}, {"rule_version", " WHERE id NOT IN(28,29,30)"}, {"person_attribute", " WHERE rule_version_id<>28"}, {"news_item", " WHERE topic<>'industry'"}};
            const std::int64_t tables = scalar(c, "SELECT count(*) FROM main.sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%' AND name<>'migration_history';");
            for (std::int64_t i = 0; i < tables; ++i)
            {
                const std::string t = text_scalar(c, "SELECT name FROM main.sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%' AND name<>'migration_history' ORDER BY name LIMIT 1 OFFSET " + n(i) + ";");
                const std::string cols = text_scalar(c, "SELECT group_concat(name,',') FROM (SELECT name FROM pragma_table_info('" + t + "') ORDER BY cid);");
                const auto it = kLeftOut.find(t);
                CHECK(c.execute(("DELETE FROM main." + t + ";").c_str()) && c.execute(("INSERT INTO main." + t + "(" + cols + ") SELECT " + cols + " FROM src." + t + (it == kLeftOut.end() ? "" : it->second) + ";").c_str()), "copy " + t + ": " + c.last_error());
            }
            for (const std::string& sql : triggers) CHECK(c.execute(sql.c_str()), "trigger: " + c.last_error());
            CHECK(c.execute("COMMIT;") && scalar(c, "SELECT count(*) FROM pragma_foreign_key_check;") == 0 && scalar(c, "PRAGMA user_version;") == 15, "a consistent schema 15 save");
        }
        const std::string digest = "SELECT (SELECT count(*)||':'||sum(born_at)||':'||count(debut_at) FROM " + std::string(older_saves::kPeople) + ")||'/'||(SELECT count(*)||':'||sum(value) FROM person_attribute WHERE person_id IN(SELECT id FROM " + std::string(older_saves::kPeople) + "))||'/'||(SELECT count(*)||':'||sum(rating) FROM person_popularity WHERE person_id IN(SELECT id FROM " + std::string(older_saves::kPeople) + "))||'/'||"
                                   "(SELECT count(*)||':'||sum(reputation) FROM " + std::string(older_saves::kCompanies) + ")||'/'||(SELECT count(*)||':'||sum(debit_minor) FROM " + std::string(older_saves::kLines) + ")||'/'||(SELECT count(*)||':'||sum(population) FROM market_snapshot)||'/'||(SELECT sum(screens) FROM cinema_circuit)||'/'||"
                                   "(SELECT count(*)||':'||total(after_rating) FROM reputation_history)||'/'||(SELECT count(*)||':'||total(weight)||':'||total(id) FROM news_item)||'/'||(SELECT count(*) FROM inbox_item);";
        std::string kept;
        {
            SqliteConnection c;
            CHECK(c.open(plat::utf8_from_path(root / s->uuid / "career.sqlite3")), "open schema 15");
            kept = text_scalar(c, digest);
            CHECK(!kept.empty() && scalar(c, "SELECT count(*) FROM sqlite_master WHERE name='industry_change';") == 0, "an older game");
        }
        ac::CareerService svc(root);
        std::string e;
        CHECK(svc.open_career(s->uuid, &e), "open older save: " + e);
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "PRAGMA user_version;") == 31 && text_scalar(c, digest) == kept, "everything is as it was: " + kept + " / " + text_scalar(c, digest));
        CHECK(scalar(c, "SELECT count(*) FROM market_course WHERE from_minute=(SELECT max(at_minute) FROM market_snapshot);") == scalar(c, "SELECT count(*) FROM market;") && changes(c, "1") == 0, "countries take a course from today's figures; nothing is made up about the past");
        REQUIRE(advance_to(svc, date(2027, 2U, 2U), why));
        CHECK(scalar(c, "SELECT count(*) FROM market_year WHERE year=2026;") == scalar(c, "SELECT count(*) FROM market;") && scalar(c, "SELECT count(*) FROM inbox_item WHERE title='Industry outlook 2027';") == 1, "its first January");
        REQUIRE(check_industry(c, why));
        return true;
    }

    bool lt004_stopping(std::string& why)
    {
        ac::CareerService svc(fresh_dir("lt004"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        REQUIRE(fund(svc, 5'000'000, why));
        const std::int64_t project = create_project(svc, "The Last Reel", "drama", "low", why);
        CHECK(project != 0, "project: " + why);
        const std::int64_t director = free_person(c, "director"), writer = free_person(c, "writer"), lead = free_person(c, "actor"), idle = free_person(c, "actor", 1), waiting = free_person(c, "actor", 2);
        REQUIRE(staff_core(svc, project, director, writer, lead, why));
        CHECK(offer(svc, project, "supporting_actor", 1, waiting).ok, "an offer on the table");
        REQUIRE(advance_to(svc, today(svc) + 1, why));
        // Three people decide to stop today: one free, one with an offer, one with a film to make.
        CHECK(c.execute(("UPDATE person SET stops_at=" + n(today(svc)) + " WHERE id IN(" + n(director) + "," + n(idle) + "," + n(waiting) + ");").c_str()), "stop: " + c.last_error());
        const std::int64_t second = create_project(svc, "One More", "drama", "low", why);
        const ac::CommandResult late = offer(svc, second, "director", 1, director);
        CHECK(!late.ok && late.error.find("takes no new work") != std::string::npos, "no new film for somebody who stops: " + late.error);
        ac::StudioArgs a;
        a.role_id = role_of(c, second, "lead_actor", 1);
        a.person_id = idle;
        const ac::CommandResult audition = studio(svc, ac::StudioAction::Audition, a);
        CHECK(!audition.ok && audition.error.find("takes no new work") != std::string::npos, "nor an audition: " + audition.error);
        REQUIRE(advance_to(svc, cal::start_of_next_month(today(svc)) + kDay, why));
        CHECK(status_of(c, "person", idle) == "retired" && status_of(c, "person", director) == "active", "the free one leaves, the director has a film to finish");
        CHECK(changes(c, "kind='retired' AND person_id=" + n(idle)) == 1 && !c.execute(("UPDATE person SET status='active' WHERE id=" + n(idle) + ";").c_str()), "for good");
        CHECK(scalar(c, "SELECT count(*) FROM talent_contract WHERE status='active' AND person_id=" + n(waiting) + ";") == (status_of(c, "person", waiting) == "active" ? 1 : 0), "an answer given is kept");
        REQUIRE(produce(svc, project, why));
        CHECK(status_of(c, "person", director) == "active" || scalar(c, "SELECT retired_at FROM person WHERE id=" + n(director) + ";") > 0, "still there at the end of the shoot");
        CHECK(scalar(c, "SELECT count(*) FROM movie_credit k JOIN movie m ON m.id=k.movie_id WHERE m.project_id=" + n(project) + " AND k.role_kind='director' AND k.person_id=" + n(director) + ";") == 1, "the film is theirs");
        REQUIRE(advance_to(svc, cal::start_of_next_month(today(svc)) + kDay, why));
        CHECK(status_of(c, "person", director) == "retired", "then the director retires too");
        REQUIRE(check_industry(c, why));
        return true;
    }

    bool lt005_farewell(std::string& why)
    {
        auto svc = fork(kNovember, "lt005", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        // Two writers too old to go on: one everybody knows, one hardly anybody. (In November every actor of the small world is making a film.)
        const std::int64_t star = free_person(c, "writer"), quiet = free_person(c, "writer", 1), now = today(*svc);
        CHECK(star > 0 && quiet > 0 && quiet != star, "two writers with time");
        CHECK(c.execute(("UPDATE person SET born_at=" + n(date(1937, 3U, 3U)) + " WHERE id IN(" + n(star) + "," + n(quiet) + ");").c_str()), "age: " + c.last_error());
        for (const auto& [person, fame] : {std::pair<std::int64_t, std::int64_t>{star, 9'000}, {quiet, 1'500}})
        {
            CHECK(c.execute(("INSERT INTO person_popularity(person_id,market_id,at_minute,rating) SELECT id,home_market_id," + n(now) + "," + n(fame) + " FROM person WHERE id=" + n(person) + ";").c_str()), "fame: " + c.last_error());
        }
        const std::int64_t january = date(2027, 1U, 1U);
        REQUIRE(advance_to(*svc, january + kDay, why));
        CHECK(scalar(c, "SELECT stops_at FROM person WHERE id=" + n(star) + ";") == date(2028, 1U, 1U) && status_of(c, "person", star) == "active" && changes(c, "kind='retiring' AND person_id=" + n(star) + " AND value=" + n(date(2028, 1U, 1U))) == 1, "a star says goodbye a year ahead");
        CHECK(scalar(c, "SELECT count(*) FROM person WHERE id=" + n(quiet) + " AND stops_at=" + n(january) + ";") == 1 && changes(c, "kind='retiring' AND person_id=" + n(quiet)) == 0, "somebody few know just stops");
        CHECK(scalar(c, "SELECT count(*) FROM news_item WHERE template_key='industry.retiring' AND person_id=" + n(star) + " AND reliability='official';") == 1, "it is news");
        const auto in_state = [&](const std::string& state, std::int64_t person) {
            const pc::QueryPage p = page(c, "people", 0, "writer", state);
            return std::any_of(p.rows.begin(), p.rows.end(), [&](const pc::QueryRow& r) { return cell(r, "id") == person; });
        };
        CHECK(in_state("working", star) && in_state("leaving", star) && !in_state("retired", star) && !in_state("working", quiet), "who can be asked");
        REQUIRE(fund(*svc, 3'000'000, why));
        const std::int64_t project = create_project(*svc, "Curtain", "drama", "low", why);
        const ac::CommandResult r = offer(*svc, project, "writer", 1, star);
        CHECK(r.ok, "there is time for one more film: " + r.error);
        REQUIRE(advance_to(*svc, date(2027, 1U, 20U), why));
        CHECK(studio(*svc, ac::StudioAction::CancelProject, project_args(project)).ok, "it comes to nothing");
        REQUIRE(advance_to(*svc, date(2028, 1U, 2U), why));
        const auto has_film = [&] { return scalar(c, "SELECT count(*) FROM talent_contract WHERE person_id=" + n(star) + " AND status='active';") > 0; };
        CHECK(status_of(c, "person", star) == (has_film() ? "active" : "retired"), "a year later, unless a film they signed for in that year is not finished");
        for (int month = 0; month < 36 && status_of(c, "person", star) == "active"; ++month) REQUIRE(advance_to(*svc, cal::start_of_next_month(today(*svc)) + kDay, why));
        CHECK(!has_film() && status_of(c, "person", star) == "retired" && in_state("retired", star) && !in_state("working", star), "then the career is over");
        CHECK(scalar(c, "SELECT count(*) FROM news_item WHERE template_key='industry.retired' AND person_id=" + n(star) + ";") == 1, "that is news too");
        const pc::QueryPage profile = page(c, "person_profile", star);
        const std::int64_t left = scalar(c, "SELECT retired_at FROM person WHERE id=" + n(star) + ";");
        const cal::CivilDate day = cal::date_from_minute(left);
        const std::int64_t age = day.year - 1937 - (day.month < 3U || (day.month == 3U && day.day < 3U) ? 1 : 0);
        CHECK(profile.ok && profile.rows.size() == 1U && left >= date(2028, 1U, 1U) && cell(profile.rows[0], "age") == age && cell(profile.rows[0], "retired_at") == left, "the profile keeps the age at the end of the career");
        REQUIRE(check_industry(c, why));
        return true;
    }

    bool lt006_newcomers(std::string& why)
    {
        ac::CareerService svc(fresh_dir("lt006"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Indie), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t before = scalar(c, "SELECT max(id) FROM person;"), base = scalar(c, "SELECT number FROM industry_base WHERE kind='actor' AND market_id=1;");
        CHECK(c.execute(("UPDATE person SET stops_at=" + n(today(svc)) + " WHERE id IN(SELECT p.id FROM person p JOIN person_profession f ON f.person_id=p.id AND f.profession='actor' AND f.is_primary=1 WHERE p.home_market_id=1 ORDER BY p.id LIMIT 24);").c_str()), "a generation leaves");
        const std::string working = "SELECT count(*) FROM person p JOIN person_profession f ON f.person_id=p.id AND f.profession='actor' AND f.is_primary=1 WHERE p.home_market_id=1 AND p.status='active' AND p.stops_at IS NULL;";
        CHECK(scalar(c, working) == base - 24, "gone at once");
        REQUIRE(advance_to(svc, date(2026, 3U, 2U), why));
        const std::int64_t early = scalar(c, working);
        CHECK(early > base - 24 && early < base - 8, "the first ones follow within weeks, not all at once: " + n(early) + " of " + n(base));
        REQUIRE(advance_to(svc, date(2026, 12U, 2U), why));
        const std::int64_t late = scalar(c, working);
        CHECK(late >= base - 2 && late <= base + 3, "after a year the country has its actors again: " + n(late) + " of " + n(base));
        CHECK(scalar(c, "SELECT count(*) FROM person WHERE id>" + n(before) + ";") == changes(c, "kind='newcomer'") && scalar(c, "SELECT count(DISTINCT detail) FROM industry_change WHERE kind='newcomer';") >= 3, "each with a past of their own");
        CHECK(scalar(c, "SELECT count(*) FROM person_popularity x JOIN person p ON p.id=x.person_id JOIN industry_change i ON i.person_id=p.id AND i.kind='newcomer' WHERE x.at_minute=i.at_minute AND (x.market_id<>p.home_market_id OR x.rating>4500);") == 0, "known at home at most");
        CHECK(scalar(c, "SELECT count(*) FROM person_attribute a JOIN person_attribute b ON b.person_id=a.person_id AND b.attribute_key='potential' AND b.at_minute=a.at_minute JOIN industry_change i ON i.person_id=a.person_id AND i.kind='newcomer' "
                        "WHERE a.attribute_key='craft' AND a.at_minute=i.at_minute AND a.value>b.value;") == 0, "with something left to learn");
        const pc::QueryPage arriving = page(c, "industry_changes", 0, "arriving");
        CHECK(arriving.ok && arriving.total == changes(c, "kind IN('newcomer','new_profession')"), "and listed");
        REQUIRE(check_industry(c, why));
        return true;
    }

    bool lt007_closing(std::string& why)
    {
        ac::CareerService svc(fresh_dir("lt007"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Indie), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t player = player_of(svc), poor = scalar(c, "SELECT c.id FROM company c JOIN studio_profile s ON s.company_id=c.id WHERE (SELECT count(*) FROM company_role r WHERE r.company_id=c.id)=1 ORDER BY c.id LIMIT 1;");
        CHECK(poor > 0 && poor != player, "a rival studio");
        const std::int64_t films = scalar(c, "SELECT count(*) FROM project WHERE lead_company_id=" + n(poor) + ";"), market = scalar(c, "SELECT home_market_id FROM company WHERE id=" + n(poor) + ";");
        const std::string name = text_scalar(c, "SELECT name FROM company WHERE id=" + n(poor) + ";");
        std::int64_t noticed = 0;
        // T7.2: it can just pay its offices and staff, and no bank lends enough for a film to a studio nobody knows. (Without even that it closes sooner: EC-009.)
        CHECK(c.execute(("UPDATE company SET reputation=0 WHERE id=" + n(poor) + ";").c_str()), "nobody knows it");
        for (int month = 0; month < 30 && status_of(c, "company", poor) == "active"; ++month)
        {
            // Old films still bring in a little during the month; it is gone by the first.
            const std::int64_t next = cal::start_of_next_month(today(svc));
            REQUIRE(advance_to(svc, next - 1, why));
            REQUIRE(drain(svc, poor, why));
            REQUIRE(drain(svc, player, why));
            ac::RunningCosts costs;
            CHECK(ac::running_costs(c, poor, today(svc), costs, &why), why);
            REQUIRE(move_cash(svc, poor, costs.total() * 2, why));
            REQUIRE(advance_to(svc, next, why));
            const std::int64_t since = scalar(c, "SELECT COALESCE(trouble_since,0) FROM studio_profile WHERE company_id=" + n(poor) + ";");
            if (noticed == 0) noticed = since;
            CHECK(since == noticed, "the count goes on from the first month: " + n(since) + " / " + n(noticed) + " in month " + n(month));
        }
        CHECK(noticed > 0 && scalar(c, "SELECT closed_at FROM company WHERE id=" + n(poor) + ";") - noticed >= ac::kTroubleDays * kDay && scalar(c, "SELECT closed_at FROM company WHERE id=" + n(poor) + ";") - noticed <= (ac::kTroubleDays + 31) * kDay, "a year without money, then it is over: from " + n(noticed));
        CHECK(status_of(c, "company", player) == "active" && scalar(c, "SELECT count(*) FROM studio_profile WHERE company_id=" + n(player) + ";") == 0, "the player goes on without money");
        CHECK(scalar(c, "SELECT count(*) FROM project WHERE lead_company_id=" + n(poor) + ";") == films && changes(c, "kind='studio_closed' AND company_id=" + n(poor)) == 1, "its films stay its own");
        CHECK(!c.execute(("UPDATE company SET status='active' WHERE id=" + n(poor) + ";").c_str()), "closed for good");
        REQUIRE(advance_days(svc, 2, why));
        CHECK(scalar(c, "SELECT count(*) FROM news_item WHERE template_key='industry.studio_closed' AND company_id=" + n(poor) + " AND headline='" + name + " closes';") == 1, "the papers report it");
        const pc::QueryPage active = page(c, "companies", 0, "studio", "active"), closed = page(c, "companies", 0, "studio", "closed");
        CHECK(active.ok && closed.ok && closed.total == 1 && cell(closed.rows[0], "id") == poor && std::none_of(active.rows.begin(), active.rows.end(), [&](const pc::QueryRow& r) { return cell(r, "id") == poor; }), "listed as closed");
        // Sooner or later somebody opens a new one there.
        std::int64_t fresh = 0;
        for (int month = 0; month < 60 && fresh <= 0; ++month)
        {
            REQUIRE(advance_to(svc, cal::start_of_next_month(today(svc)), why));
            fresh = scalar(c, "SELECT COALESCE(max(company_id),0) FROM industry_change WHERE kind='studio_founded' AND market_id=" + n(market) + ";");
        }
        CHECK(fresh > 0, "a new studio within five years");
        CHECK(scalar(c, "SELECT sum(l.debit_minor) FROM journal_line l JOIN journal_entry e ON e.id=l.entry_id WHERE e.source_key='opening:" + n(fresh) + "';") > 0 && scalar(c, "SELECT count(*) FROM company WHERE id=" + n(fresh) + " AND founded_at=(SELECT max(at_minute) FROM industry_change WHERE kind='studio_founded' AND company_id=" + n(fresh) + ");") == 1, "with money of its own");
        REQUIRE(advance_days(svc, 800, why));
        CHECK(scalar(c, "SELECT count(*) FROM project WHERE lead_company_id=" + n(fresh) + ";") > 0, "it makes films like the others");
        CHECK(scalar(c, "SELECT count(*) FROM project WHERE lead_company_id=" + n(poor) + ";") == films, "and the closed one does not");
        const pc::QueryPage profile = page(c, "company_profile", fresh);
        CHECK(profile.ok && profile.rows.size() == 1U && words(profile.rows[0], "status") == "active" && cell(profile.rows[0], "founded_at") > 0, "it can be looked up");
        REQUIRE(check_industry(c, why));
        return true;
    }

    bool lt008_quiet_year(std::string& why)
    {
        auto svc = fork(kNovember, "lt008", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        REQUIRE(advance_to(*svc, date(2026, 12U, 31U), why));
        CHECK(c.execute((std::string("UPDATE company SET reputation=4000 WHERE id=") + kPlayer + ";").c_str()), "a name to lose");
        std::map<std::int64_t, std::int64_t> before;
        std::set<std::int64_t> seen;
        for (const pc::QueryRow& r : page(c, "companies", 0, "studio").rows) before[cell(r, "id")] = cell(r, "reputation");
        REQUIRE(advance_to(*svc, date(2027, 1U, 1U), why));
        for (const auto& [id, reputation] : before)
        {
            // A film that opens on the first of January itself counts too: cinemas open before the year is judged.
            if (scalar(c, "SELECT count(*) FROM release_run WHERE producer_id=" + n(id) + " AND status IN('playing','completed');") > 0) seen.insert(id);
        }
        for (const auto& [id, reputation] : before)
        {
            const bool quiet = seen.count(id) == 0U;
            const std::string own = std::string("reason='") + (quiet ? "quiet_year" : "passing_year") + "' AND company_id=" + n(id);
            const std::int64_t rows = scalar(c, "SELECT count(*) FROM reputation_history WHERE reason IN('passing_year','quiet_year') AND company_id=" + n(id) + ";");
            const std::int64_t after = ac::reputation_after_year(reputation, quiet);
            CHECK(rows == (after != reputation ? 1 : 0) && scalar(c, "SELECT count(*) FROM reputation_history WHERE " + own + ";") == rows, "each studio once, by what it showed: " + n(id));
            if (rows == 1) CHECK(scalar(c, "SELECT after_rating FROM reputation_history WHERE " + own + ";") == after && scalar(c, "SELECT reputation FROM company WHERE id=" + n(id) + ";") == after, "by the rule");
        }
        CHECK(seen.count(player_of(*svc)) == 0U, "the player released nothing");
        const pc::QueryPage history = page(c, "reputation_history", player_of(*svc));
        CHECK(history.ok && history.total == 1 && words(history.rows[0], "reason") == "quiet_year", "the player can see why");
        REQUIRE(check_industry(c, why));
        return true;
    }

    bool lt009_plans(std::string& why)
    {
        auto svc = fork(kNovember, "lt009", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        // From the start of the year nobody decides anything, so that only the yearly plans change.
        CHECK(c.execute("UPDATE scheduled_event SET state='cancelled' WHERE state='pending' AND kind='industry.monthly_review';"), "quiet");
        const std::vector<std::int64_t> free = [&] {
            std::vector<std::int64_t> out;
            for (std::int64_t i = 0;; ++i)
            {
                const std::int64_t id = scalar(c, "SELECT company_id FROM studio_profile ORDER BY company_id LIMIT 1 OFFSET " + n(i) + ";");
                if (id <= 0) return out;
                out.push_back(id);
            }
        }();
        CHECK(free.size() >= 5U, "rival studios");
        const std::int64_t rich = free[0], poor = free[1], last = free[2], idle = free[3];
        CHECK(c.execute(("UPDATE studio_profile SET slate_target=CASE company_id WHEN " + n(rich) + " THEN 1 WHEN " + n(poor) + " THEN 3 WHEN " + n(last) + " THEN 1 ELSE slate_target END,risk_appetite=5000;").c_str()), "plans");
        std::int64_t large = 0;
        std::string e;
        for (const std::int64_t id : {rich, idle})
        {
            CHECK(ac::cost_worth(c, id, 2'000'000'000, large, &e), e);
            REQUIRE(move_cash(*svc, id, large, why));
        }
        CHECK(c.execute(("UPDATE project SET stage='cancelled' WHERE lead_company_id=" + n(idle) + " AND origin='career';").c_str()) && c.execute(("UPDATE project SET created_at=created_at-900000 WHERE lead_company_id=" + n(idle) + " AND origin='career';").c_str()), "one did nothing for a year");
        REQUIRE(advance_to(*svc, date(2026, 12U, 31U), why));
        REQUIRE(drain(*svc, poor, why));
        REQUIRE(drain(*svc, last, why));
        const std::int64_t busy = scalar(c, "SELECT count(*) FROM project WHERE lead_company_id=" + n(rich) + " AND origin='career';");
        REQUIRE(advance_to(*svc, date(2027, 1U, 1U), why));
        const auto slate = [&](std::int64_t id) { return scalar(c, "SELECT slate_target FROM studio_profile WHERE company_id=" + n(id) + ";"); };
        const auto risk = [&](std::int64_t id) { return scalar(c, "SELECT risk_appetite FROM studio_profile WHERE company_id=" + n(id) + ";"); };
        CHECK(slate(rich) == (busy > 0 ? 2 : 1) && (busy == 0 || changes(c, "kind='studio_growing' AND value=2 AND company_id=" + n(rich)) == 1), "with money and work a studio plans more");
        CHECK(slate(poor) == 2 && slate(last) == 1 && changes(c, "kind='studio_shrinking' AND company_id=" + n(poor)) == 1, "without money it plans less, but never nothing");
        CHECK(risk(idle) == 5000 + ac::kBolder && risk(poor) == 5000, "who had the money and did nothing gets bolder");
        const pc::QueryPage told = page(c, "industry_changes");
        CHECK(told.ok && std::none_of(told.rows.begin(), told.rows.end(), [](const pc::QueryRow& r) { return words(r, "kind").find("growing") != std::string::npos || words(r, "kind").find("shrinking") != std::string::npos; }), "a rival's plans are its own business");
        return true;
    }

    bool lt010_sixty_years(std::string& why)
    {
        // Sixty years of countries, cinemas and people; nobody makes films here, so it is quick.
        for (const std::uint32_t seed : {2026U, 77U, 512U})
        {
            ac::CareerService svc(fresh_dir("lt010_" + n(seed)));
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Indie, seed), why));
            SqliteConnection& c = svc.writer();
            CHECK(c.execute("UPDATE scheduled_event SET state='cancelled' WHERE state='pending' AND kind NOT IN('market.monthly_review','world.year_start','industry.generations','industry.screens');"), "only time passes");
            std::map<std::int64_t, std::int64_t> screens;
            const auto count = [&] {
                std::map<std::int64_t, std::int64_t> out;
                for (std::int64_t id = scalar(c, "SELECT min(id) FROM cinema_circuit;"); id > 0; id = scalar(c, "SELECT min(id) FROM cinema_circuit WHERE id>" + n(id) + ";")) out[id] = scalar(c, "SELECT screens FROM cinema_circuit WHERE id=" + n(id) + ";");
                return out;
            };
            screens = count();
            std::int64_t least = 999, most = 0;
            for (std::int32_t year = 2027; year <= 2086; ++year)
            {
                REQUIRE(advance_to(svc, date(year, 1U, 9U), why));
                const std::map<std::int64_t, std::int64_t> now = count();
                for (const auto& [id, had] : screens) CHECK(std::abs(now.at(id) - had) <= std::max<std::int64_t>(1, had * ac::kScreensStepPct / 100), "a chain changed by " + n(now.at(id) - had) + " of " + n(had) + " screens in a year");
                screens = now;
                const std::int64_t actors = scalar(c, "SELECT count(*) FROM person p JOIN person_profession f ON f.person_id=p.id AND f.is_primary=1 AND f.profession='actor' WHERE p.status='active';");
                least = std::min(least, actors);
                most = std::max(most, actors);
                if (year % 10 == 6) REQUIRE(check_industry(c, why));
            }
            CHECK(least >= 150 && most <= 280, "always enough actors, never too many: " + n(least) + " to " + n(most));
            CHECK(scalar(c, "SELECT count(*) FROM person WHERE status='active' AND ((SELECT current_minute FROM career)-born_at)/525949>=90;") == 0, "nobody works for ever");
            const std::int64_t age = scalar(c, "SELECT avg(((SELECT current_minute FROM career)-born_at)/525949) FROM person p JOIN person_profession f ON f.person_id=p.id AND f.is_primary=1 AND f.profession='actor' WHERE p.status='active';");
            CHECK(age >= 25 && age <= 45, "the generations follow each other: " + n(age));
            CHECK(scalar(c, "SELECT count(DISTINCT course) FROM market_course;") == 3 && scalar(c, "SELECT count(*) FROM market_course;") >= 5 * 9, "countries changed course many times");
            CHECK(scalar(c, "SELECT count(*) FROM market_course a JOIN market_course b ON b.market_id=a.market_id AND b.from_minute>a.from_minute AND b.from_minute<a.until_minute;") == 0, "one after the other");
            CHECK(scalar(c, "SELECT count(*) FROM market_year;") == 60 * 5 && scalar(c, "SELECT count(*) FROM inbox_item WHERE kind='industry_outlook';") == 60, "sixty years of books and letters");
            CHECK(scalar(c, "SELECT count(*) FROM market_snapshot s JOIN market_snapshot f ON f.market_id=s.market_id AND f.at_minute=(SELECT min(x.at_minute) FROM market_snapshot x WHERE x.market_id=s.market_id) WHERE s.inflation_bp>max(f.inflation_bp,300)+400 OR s.inflation_bp<min(f.inflation_bp,300)-400;") == 0, "prices never run away");
            CHECK(scalar(c, "SELECT avg(inflation_bp) FROM market_snapshot s JOIN market m ON m.id=s.market_id WHERE m.code='BRA' AND s.at_minute>(SELECT current_minute FROM career)-20*525949;") < 420, "and rise more calmly after decades (T7.1)");
            const std::int64_t population = scalar(c, "SELECT population/1000000 FROM market_snapshot WHERE market_id=1 ORDER BY at_minute DESC LIMIT 1;");
            CHECK(population > 1'500 && population < 2'100, "India has " + n(population) + " million people in 2086");
        }
        return true;
    }

    bool lt011_courses(std::string& why)
    {
        ac::CareerService svc(fresh_dir("lt011"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Indie), why));
        SqliteConnection& c = svc.writer();
        CHECK(c.execute("DROP TRIGGER market_course_immutable;") && c.execute("UPDATE market_course SET yearly_bp=CASE market_id WHEN 1 THEN 300 WHEN 2 THEN -300 ELSE 0 END,course=CASE market_id WHEN 1 THEN 'growing' WHEN 2 THEN 'shrinking' ELSE 'steady' END;"), "three courses");
        const auto visits = [&](std::int64_t market) { return scalar(c, "SELECT admissions_per_capita_milli FROM market_snapshot WHERE market_id=" + n(market) + " ORDER BY at_minute DESC LIMIT 1;"); };
        const std::int64_t first[] = {visits(1), visits(2), visits(3)};
        REQUIRE(advance_to(svc, date(2027, 1U, 1U), why));
        CHECK(visits(1) == first[0] + first[0] * 300 / 10'000 && visits(2) == first[1] - first[1] * 300 / 10'000 && visits(3) == first[2], "a year of each");
        REQUIRE(advance_to(svc, date(2028, 1U, 2U), why));
        CHECK(scalar(c, "SELECT count(*) FROM news_item WHERE template_key='industry.cinema_going' AND market_id=1 AND headline LIKE '%more often';") == 1 && scalar(c, "SELECT count(*) FROM news_item WHERE template_key='industry.cinema_going' AND market_id=2 AND headline LIKE '%less often';") == 1 &&
                  scalar(c, "SELECT count(*) FROM news_item WHERE template_key='industry.cinema_going' AND market_id=3;") == 0, "people read about it when it has happened");
        const pc::QueryPage markets = page(c, "markets");
        CHECK(markets.ok && words(markets.rows[0], "course") != "?" && cell(markets.rows[0], "screens") > 0, "and see it in the list of countries");
        return true;
    }

    /** Adds up what cinemas recorded and compares it with the books of a year. */
    bool check_books(SqliteConnection& c, std::int32_t year, std::string& why)
    {
        const std::string in_year = "s.day>=" + n(date(year, 1U, 1U)) + " AND s.day<" + n(date(year + 1, 1U, 1U));
        CHECK(scalar(c, "SELECT count(*) FROM market_year y WHERE y.year=" + n(year) + " AND (y.admissions<>(SELECT COALESCE(sum(s.admissions),0) FROM show_day s WHERE s.market_id=y.market_id AND " + in_year +
                            ") OR y.gross_minor<>(SELECT COALESCE(sum(s.gross_minor),0) FROM show_day s WHERE s.market_id=y.market_id AND " + in_year + "));") == 0, "a country's year is the sum of its days, " + n(year));
        CHECK(scalar(c, "SELECT count(*) FROM studio_year y WHERE y.year=" + n(year) + " AND y.admissions<>(SELECT COALESCE(sum(s.admissions),0) FROM show_day s JOIN release_run r ON r.id=s.run_id WHERE r.producer_id=y.company_id AND " + in_year + ");") == 0,
              "a studio's too, " + n(year));
        CHECK(scalar(c, "SELECT count(*) FROM studio_year y WHERE y.year=" + n(year) + " AND y.films<>(SELECT count(*) FROM release_run r WHERE r.producer_id=y.company_id AND r.kind='original' AND r.status IN('playing','completed') AND r.release_at>=" + n(date(year, 1U, 1U)) + " AND r.release_at<" +
                            n(date(year + 1, 1U, 1U)) + ");") == 0, "and its films, " + n(year));
        CHECK(scalar(c, "SELECT count(*) FROM studio_year a JOIN studio_year b ON b.year=a.year AND b.place=a.place+1 WHERE a.year=" + n(year) + " AND a.admissions=0 AND b.admissions>0;") == 0, "nobody without a ticket is ahead of one with, " + n(year));
        CHECK(scalar(c, "SELECT count(*) FROM market_year y WHERE y.year=" + n(year) + " AND y.best_movie_id IS NOT NULL AND y.best_admissions<(SELECT max(a) FROM (SELECT sum(s.admissions) AS a FROM show_day s JOIN release_run r ON r.id=s.run_id WHERE s.market_id=y.market_id AND " + in_year +
                            " GROUP BY r.movie_id));") == 0, "the best film is the best, " + n(year));
        return true;
    }

    bool lt012_books(std::string& why)
    {
        ac::CareerService svc(fresh_dir("lt012"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        for (const std::int32_t year : {2026, 2027}) // each before the archive condenses its first films
        {
            REQUIRE(advance_to(svc, date(year + 1, 1U, 2U), why));
            REQUIRE(check_books(c, year, why));
        }
        CHECK(scalar(c, "SELECT sum(films) FROM studio_year WHERE year=2027;") > 20, "a full year");
        CHECK(!c.execute("UPDATE studio_year SET place=1;") && !c.execute("DELETE FROM market_year;"), "closed books stay closed");
        const pc::QueryPage ranking = page(c, "studio_ranking", 2027), latest = page(c, "studio_ranking"), years = page(c, "industry_years");
        CHECK(ranking.ok && latest.ok && years.ok && ranking.total == scalar(c, "SELECT count(*) FROM studio_year WHERE year=2027;") && latest.total == ranking.total && years.total == 2, "both years can be read: " + ranking.error + years.error);
        std::int64_t place = 0, last = INT64_MAX / 2;
        for (const pc::QueryRow& r : ranking.rows)
        {
            CHECK(cell(r, "place") == ++place && cell(r, "gross_minor") <= last + last / 1'000'000 + 2, "in order of what cinemas took, in one currency: place " + n(place));
            last = cell(r, "gross_minor");
            CHECK(words(r, "currency_code") == "INR", "in the player's money");
        }
        const std::int64_t first = cell(ranking.rows[0], "studio_id");
        const pc::QueryPage history = page(c, "studio_years", first);
        CHECK(history.ok && history.total == 2 && cell(history.rows[0], "year") == 2027 && cell(history.rows[0], "place") == 1 && cell(history.rows[0], "place_before") == cell(history.rows[1], "place"), "a studio's years, and its place the year before");
        const std::string letter = text_scalar(c, "SELECT body FROM inbox_item WHERE title='Industry outlook 2028';");
        CHECK(letter.find("The books of 2027 are closed.") == 0 && letter.find(text_scalar(c, "SELECT name FROM company WHERE id=" + n(first) + ";")) != std::string::npos && letter.find("started in film") != std::string::npos && letter.find("- India: ticket prices") != std::string::npos, "the letter: " + letter);
        CHECK(scalar(c, "SELECT count(*) FROM inbox_item WHERE kind='industry_outlook';") == 2, "one a year");
        REQUIRE(check_industry(c, why));
        return true;
    }

    bool lt013_read_models(std::string& why)
    {
        ac::CareerService svc(fresh_dir("lt013"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
        REQUIRE(advance_to(svc, date(2027, 4U, 2U), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t rival = scalar(c, "SELECT min(company_id) FROM studio_profile;"), newcomer = scalar(c, "SELECT min(person_id) FROM industry_change WHERE kind='newcomer';");
        static const std::set<std::string> kSecret = {"craft", "potential", "professionalism", "ambition", "reliability", "screen_presence", "risk_appetite", "quality_focus", "slate_target", "trouble_since", "yearly_bp", "until_minute", "cash", "hidden_quality", "available"};
        const std::pair<const char*, std::int64_t> kinds[] = {{"company_profile", rival}, {"studio_years", rival}, {"studio_ranking", 0}, {"industry_years", 0}, {"industry_changes", 0}, {"market_years", 1}, {"markets", 0}, {"people", 0}, {"companies", 0}, {"person_profile", std::max<std::int64_t>(1, newcomer)}};
        for (const auto& [kind, id] : kinds)
        {
            const pc::QueryPage p = page(c, kind, id);
            CHECK(p.ok && !p.rows.empty(), std::string(kind) + ": " + p.error);
            for (const auto& [key, value] : p.rows[0]) CHECK(kSecret.count(key) == 0U, std::string(kind) + " tells " + key);
        }
        CHECK(!page(c, "company_profile").ok && !page(c, "studio_years").ok && !page(c, "market_years").ok, "a profile needs somebody");
        const std::int64_t all = page(c, "people").total;
        CHECK(page(c, "people", 0, "", "working").total + page(c, "people", 0, "", "retired").total + scalar(c, "SELECT count(*) FROM person WHERE status='active' AND stops_at<=(SELECT current_minute FROM career);") == all, "everybody is in one of the lists");
        if (newcomer > 0)
        {
            const pc::QueryPage p = page(c, "person_profile", newcomer);
            CHECK(!words(p.rows[0], "came_from").empty() && cell(p.rows[0], "came_at") > 0, "where somebody new comes from");
        }
        CHECK(scalar(c, "SELECT count(*) FROM news_item WHERE topic='industry' AND (body LIKE '%craft%' OR body LIKE '%potential%');") == 0, "the press knows no abilities");
        return true;
    }

    bool lt014_determinism(std::string& why)
    {
        const std::int64_t target = date(2027, 2U, 12U) + 700;
        std::vector<std::uint64_t> prints;
        for (int variant = 0; variant < 3; ++variant)
        {
            const std::string name = "lt014_" + n(variant);
            {
                auto svc = fork(kNovember, name, why);
                if (!svc) return false;
                if (variant == 0)
                {
                    while (today(*svc) < target) REQUIRE(advance_to(*svc, std::min(target, today(*svc) + kDay), why));
                }
                else REQUIRE(advance_to(*svc, variant == 1 ? target : date(2027, 1U, 1U), why));
                if (variant != 2) prints.push_back(fingerprint_of(*svc));
            }
            if (variant == 2)
            {
                ac::CareerService svc(g_test_dir / name);
                std::string e;
                CHECK(svc.open_career(saved_on(kNovember, why)->uuid, &e), "reopen: " + e);
                REQUIRE(advance_to(svc, target, why));
                prints.push_back(fingerprint_of(svc));
            }
        }
        CHECK(prints[0] != 0ULL && prints[0] == prints[1], "daily steps and one jump end in the same world");
        CHECK(prints[0] == prints[2], "save, close and reopen on New Year's Day changes nothing");
        return true;
    }

    bool decade(std::string& why, const std::string& name, std::uint32_t seed)
    {
        ac::CareerService svc(fresh_dir(name));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Established, seed), why));
        SqliteConnection& c = svc.writer();
        double played = 0.0, checked = 0.0;
        const std::int64_t studios = scalar(c, "SELECT sum(number) FROM industry_base WHERE kind='studio';");
        std::int64_t early = 0, late = 0;
        for (std::int32_t year = 2027; year <= 2036; ++year)
        {
            const auto t0 = std::chrono::steady_clock::now();
            REQUIRE(advance_to(svc, date(year, 1U, 10U), why));
            played += elapsed_ms(t0);
            const auto t1 = std::chrono::steady_clock::now();
            REQUIRE(check_industry(c, why));
            REQUIRE(check_books(c, year - 1, why));
            checked += elapsed_ms(t1);
            const std::int64_t films = scalar(c, "SELECT sum(films) FROM studio_year WHERE year=" + n(year - 1) + ";");
            if (year >= 2028 && year <= 2031) early += films;
            if (year >= 2033) late += films;
            const std::int64_t active = scalar(c, "SELECT count(*) FROM studio_profile s JOIN company x ON x.id=s.company_id WHERE x.status='active';");
            CHECK(active >= std::max<std::int64_t>(1, studios / 2) && active <= studios * 2, "the number of studios stays sensible: " + n(active) + " of " + n(studios));
        }
        std::printf("       ten years: %lld films in 2027-30, %lld in 2032-35, %lld newcomers, %lld retired, %lld studios opened and %lld closed (%.0f s played, %.0f s checked)\n", (long long)early, (long long)late, (long long)changes(c, "kind='newcomer'"),
                    (long long)changes(c, "kind='retired'"), (long long)changes(c, "kind='studio_founded'"), (long long)changes(c, "kind='studio_closed'"), played / 1000.0, checked / 1000.0);
        CHECK(early > 0 && late * 3 >= early, "films are still made after ten years");
        CHECK(changes(c, "kind='newcomer'") > 0 && changes(c, "kind='retired'") > 0, "people came and went");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT person_id,market_id,rating,max(at_minute) FROM person_popularity GROUP BY person_id,market_id) x JOIN person p ON p.id=x.person_id AND p.status='active' AND p.home_market_id=x.market_id WHERE x.rating>=9500;") * 4 <=
                  scalar(c, "SELECT count(*) FROM person WHERE status='active';"), "not everybody is a legend");
        return true;
    }
    bool lt015_decade(std::string& why) { return decade(why, "lt015", 2026U); }
    bool lt016_decade_two(std::string& why) { return decade(why, "lt016", 77U); }

    // ------------------------------------------------------------------ runner

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)(std::string&);
    };

    const TestCase kTests[] = {
        {"LT-001", "everybody is counted, every country has a course, reopening adds nothing", lt001_bootstrap},
        {"LT-002", "rules for learning, fame, stopping, quiet years, courses and screens", lt002_rules},
        {"LT-003", "a schema 15 save upgrades with everything kept", lt003_upgrade},
        {"LT-004", "who stops takes no new work and finishes what is signed", lt004_stopping},
        {"LT-005", "a star says goodbye a year ahead", lt005_farewell},
        {"LT-006", "newcomers take the places of those who left", lt006_newcomers},
        {"LT-007", "a studio without money closes, a new one opens, the player goes on", lt007_closing},
        {"LT-008", "every year takes a little reputation, a quiet one more, the player's too", lt008_quiet_year},
        {"LT-009", "a studio's plans follow its money", lt009_plans},
        {"LT-010", "sixty years of countries, cinemas and generations stay within bounds", lt010_sixty_years},
        {"LT-011", "a course moves cinema-going step by step and is told afterwards", lt011_courses},
        {"LT-012", "the books of a year agree with every day of it", lt012_books},
        {"LT-013", "read models, and what stays hidden", lt013_read_models},
        {"LT-014", "daily steps, one jump and reopen give the same world", lt014_determinism},
        {"LT-015", "ten years with everything at work", lt015_decade},
        {"LT-016", "and in a second world", lt016_decade_two},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_longterm_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
    if (argc > 1 && argv[1][0] != '\0') g_test_dir = plat::path_from_utf8(argv[1]);
    if (argc > 2) g_only = argv[2];
    fs::remove_all(g_test_dir, ec);
    fs::create_directories(g_test_dir, ec);

    int failures = 0;
    int ran = 0;
    for (const TestCase& t : kTests)
    {
        // The filter may name several ids, e.g. "LT-001,LT-002".
        if (!g_only.empty() && g_only.find(t.id) == std::string::npos) continue;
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
    std::printf("\n%d/%d long-term tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
