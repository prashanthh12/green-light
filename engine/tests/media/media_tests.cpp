// T6.6 news, rumours, talk and showcases (MD-001 ..): every story comes from a
// record, rumours are settled by public facts only, what is private stays
// private, talk is kept apart from awareness and hopes, showcases are held once
// and only read again, records and milestones, and rival studios under the same
// rules.
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally an id filter as argv[2].

#include "../../src/application/career/ancillary_rights.h"
#include "../../src/application/career/awards.h"
#include "../../src/application/career/career_service.h"
#include "../../src/application/career/career_world_builder.h"
#include "../../src/application/career/franchises.h"
#include "../../src/application/career/media.h"
#include "../../src/application/career/premium_formats.h"
#include "../../src/application/career/rereleases.h"
#include "../../src/application/career/streaming_rights.h"
#include "../../src/application/career/release_operations.h"
#include "../../src/application/career/release_rules.h"
#include "../../src/application/career/studio_operations.h"
#include "../../src/application/career/studio_rules.h"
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
#include <functional>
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
        CHECK(scalar(c, "SELECT count(*) FROM distribution_terms WHERE test_only<>1 OR substr(policy_code,1,5)<>'test_';") == 0,
              "every signed term is a labelled test-only policy");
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

    /** Advances one day at a time until `done` holds (true) or `max_days` pass (false). */
    bool advance_until(ac::CareerService& svc, const std::function<bool()>& done, std::int64_t max_days, std::string& why)
    {
        for (std::int64_t d = 0; d < max_days; ++d)
        {
            if (done()) return true;
            REQUIRE(advance_days(svc, 1, why));
        }
        if (done()) return true;
        why = "condition not reached within " + n(max_days) + " days";
        return false;
    }

    std::int64_t inbox_count(SqliteConnection& c, const std::string& kind)
    {
        return scalar(c, "SELECT count(*) FROM inbox_item WHERE kind='" + kind + "' AND company_id=(SELECT player_company_id FROM career);");
    }

    /** Letters to the player about one negotiation. */
    std::int64_t letters(SqliteConnection& c, const std::string& kind, std::int64_t talk)
    {
        return scalar(c, "SELECT count(*) FROM inbox_item WHERE kind='" + kind + "' AND company_id=(SELECT player_company_id FROM career) AND json_extract(payload_json,'$.talk_id')=" + n(talk) + ";");
    }

    std::string run_status(SqliteConnection& c, std::int64_t run) { return text_scalar(c, "SELECT status FROM release_run WHERE id=" + n(run) + ";"); }


    const std::string kPlayer = "(SELECT player_company_id FROM career)";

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
        return v != nullptr ? v->i : -999999;
    }
    std::string text_of(const pc::QueryRow& row, const std::string& key)
    {
        const pc::QueryValue* v = field(row, key);
        return v != nullptr ? v->s : std::string("<missing>");
    }

    pc::QueryPage query(ac::CareerService& svc, const std::string& kind, std::int64_t entity = 0, const std::string& role = "", std::int64_t market = 0)
    {
        pc::PageRequest r;
        r.kind = kind;
        r.entity_id = entity;
        r.role = role;
        r.market_id = market;
        r.limit = 500;
        return svc.page(r);
    }

    /** Test money, posted as a balanced equity entry, so budgets are not what these cases test. */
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

    std::int64_t movie_of(SqliteConnection& c, std::int64_t project) { return scalar(c, "SELECT id FROM movie WHERE project_id=" + n(project) + ";"); }
    std::string code(const ac::CommandResult& r) { return r.ok ? std::string("ok") : r.error_code; }
    std::int64_t today(ac::CareerService& svc) { return cal::start_of_day(state_of(svc).current_minute); }

    bool release_at_home(ac::CareerService& svc, std::int64_t project, std::int64_t release, std::string& why)
    {
        const std::int64_t m = home_market(svc);
        const std::int64_t d = accepting_distributor(svc, project, m);
        CHECK(d > 0, "a distributor accepts the film");
        const ac::CommandResult r = plan_release(svc, project, release, {{m, d}});
        CHECK(r.ok, "plan release: " + r.error_code + " " + r.error);
        return true;
    }


    /** The player buys nothing here: a test hands it the best film before the career that matches (h, mv, p in scope). */
    std::int64_t adopt(SqliteConnection& c, const std::string& where, const std::string& order = "h.audience_score DESC,mv.id")
    {
        const std::int64_t movie = scalar(c, "SELECT mv.id FROM historical_release h JOIN movie mv ON mv.id=h.movie_id JOIN project p ON p.id=mv.project_id WHERE p.lead_company_id<>" + kPlayer +
                                                 " AND NOT EXISTS(SELECT 1 FROM release_run r WHERE r.movie_id=mv.id) AND NOT EXISTS(SELECT 1 FROM franchise_film x WHERE x.project_id=p.id) AND NOT EXISTS(SELECT 1 FROM "
                                                 "rights_grant g WHERE g.movie_id=mv.id) AND NOT EXISTS(SELECT 1 FROM rerelease_proposal o WHERE o.movie_id=mv.id) AND " + where + " ORDER BY " + order + " LIMIT 1;");
        if (movie <= 0) return 0;
        return c.execute(("UPDATE project SET stage='catalogue',lead_company_id=" + kPlayer + " WHERE id=(SELECT project_id FROM movie WHERE id=" + n(movie) + ");").c_str()) ? movie : 0;
    }
    std::string years_ago(ac::CareerService& svc, int from, int to)
    {
        const std::int64_t now = state_of(svc).current_minute;
        return "h.released_at BETWEEN " + n(cal::add_months(now, -12 * to)) + " AND " + n(cal::add_months(now, -12 * from));
    }

    std::string home_code(SqliteConnection& c) { return "h.market_id=(SELECT home_market_id FROM company WHERE id=" + kPlayer + ")"; }
    std::int64_t free_cash(ac::CareerService& svc)
    {
        std::int64_t cash = 0;
        pc::available_cash(svc.writer(), player_of(svc), text_scalar(svc.writer(), "SELECT operating_currency FROM company WHERE id=" + kPlayer + ";"), cash, nullptr);
        return cash;
    }

    // =====================================================================
    // Helpers for the press
    // =====================================================================

    /** The public knows of project `p` (joined with its plan `pl`) at minute `at`. */
    std::string public_at(const std::string& at) { return "(COALESCE(pl.announced_at,9e18)<=" + at + " OR COALESCE(pl.greenlit_at,9e18)<=" + at + ")"; }

    /** Rules that must hold for news, rumours and showcases at every committed boundary. */
    bool check_media(SqliteConnection& c, std::string& why)
    {
        // 1. Every story names a record that exists.
        static const std::map<std::string, std::string> kSources = {
            {"project_plan", "SELECT project_id FROM project_plan"}, {"campaign", "SELECT id FROM campaign"}, {"talent_contract", "SELECT id FROM talent_contract"}, {"release_run", "SELECT id FROM release_run"},
            {"marathon", "SELECT id FROM marathon"}, {"industry_record", "SELECT id FROM industry_record"}, {"milestone", "SELECT id FROM milestone"}, {"award_event", "SELECT id FROM award_event"},
            {"rights_grant", "SELECT id FROM rights_grant"}, {"ancillary_grant", "SELECT id FROM ancillary_grant"}, {"franchise_film", "SELECT id FROM franchise_film"}, {"franchise_phase", "SELECT id FROM franchise_phase WHERE announced_at IS NOT NULL"}, {"publicity_item", "SELECT id FROM publicity_item WHERE status='released'"}, {"viral_moment", "SELECT id FROM viral_moment"},
            {"showcase", "SELECT id FROM showcase"}, {"showcase_item", "SELECT id FROM showcase_item"}, {"press_review", "SELECT id FROM press_review"}, {"rumour", "SELECT id FROM rumour"},
            {"social_summary", "SELECT week_start FROM social_summary"}, {"industry_change", "SELECT id FROM industry_change"}, {"market_year", "SELECT market_id*10000+year FROM market_year"},
        };
        std::string known;
        for (const auto& [kind, ids] : kSources)
        {
            known += (known.empty() ? "'" : ",'") + kind + "'";
            CHECK(scalar(c, "SELECT count(*) FROM news_item WHERE source_kind='" + kind + "' AND source_id NOT IN(" + ids + ");") == 0, "news without a record: " + kind);
        }
        CHECK(scalar(c, "SELECT count(*) FROM news_item WHERE source_kind NOT IN(" + known + ");") == 0, "every source is a known table");
        // 2. A rumour is marked as one, and nothing else is.
        CHECK(scalar(c, "SELECT count(*) FROM news_item WHERE (reliability='rumour')<>(template_key='rumour.started');") == 0, "rumours are told apart from facts");
        // 3. No story and no rumour names a project the public did not know of.
        const std::string secret = text_scalar(c, "SELECT n.headline FROM news_item n JOIN project p ON p.id=n.project_id JOIN project_plan pl ON pl.project_id=p.id WHERE NOT " + public_at("n.published_at") + " LIMIT 1;");
        CHECK(secret.empty(), "a story about a secret project: " + secret);
        CHECK(scalar(c, "SELECT count(*) FROM rumour u JOIN project_plan pl ON pl.project_id=u.project_id WHERE NOT " + public_at("u.started_at") + ";") == 0, "a rumour links a secret project");
        const std::string named = text_scalar(c, "SELECT u.text FROM rumour u JOIN project p ON p.lead_company_id=u.company_id JOIN project_plan pl ON pl.project_id=p.id WHERE instr(u.text,'\"'||p.working_title||'\"')>0 AND NOT " +
                                                     public_at("u.started_at") + " AND NOT EXISTS(SELECT 1 FROM movie m WHERE m.title=p.working_title) LIMIT 1;");
        CHECK(named.empty(), "a rumour names a secret project: " + named);
        // 4. Reviews come before the opening, once, from outlets that are read there.
        CHECK(scalar(c, "SELECT count(*) FROM press_review v WHERE NOT EXISTS(SELECT 1 FROM release_run r WHERE r.movie_id=v.movie_id AND r.kind='original' AND r.release_at>v.published_at AND r.release_at<=v.published_at+3*1440);") == 0,
              "reviews appear shortly before the opening");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT 1 FROM press_review GROUP BY movie_id HAVING count(DISTINCT published_at)<>1);") == 0, "all on one day");
        // 5. Rumours end by their last day.
        CHECK(scalar(c, "SELECT count(*) FROM rumour,career WHERE status='open' AND expires_at<=current_minute-1440;") == 0, "nobody talks for ever");
        // 6. Showcases are paid once and held with nothing left open.
        CHECK(scalar(c, "SELECT count(*) FROM showcase s WHERE s.booked_at>=(SELECT detail_from FROM archive_rule) AND s.cost_minor<>(SELECT COALESCE(sum(l.debit_minor),0) FROM journal_entry e JOIN journal_line l ON l.entry_id=e.id WHERE e.source_key='showcase:'||s.id);") == 0, "a showcase is paid once");
        CHECK(scalar(c, "SELECT count(*) FROM showcase s JOIN showcase_item i ON i.showcase_id=s.id WHERE (s.status='planned')<>(i.outcome='pending');") == 0, "every item has its outcome");
        CHECK(scalar(c, "SELECT count(*) FROM showcase s WHERE s.status='planned' AND NOT EXISTS(SELECT 1 FROM scheduled_event e WHERE e.kind='media.showcase' AND e.subject_id=s.id AND e.state='pending' AND e.due_minute=s.held_at);") == 0,
              "a planned showcase will be held");
        CHECK(scalar(c, "SELECT count(*) FROM showcase_effect f JOIN showcase_item i ON i.id=f.item_id WHERE i.outcome<>'shown';") == 0, "only what was shown has an effect");
        CHECK(scalar(c, "SELECT count(*) FROM showcase_item i JOIN showcase s ON s.id=i.showcase_id JOIN project p ON p.id=i.project_id WHERE p.lead_company_id<>s.company_id;") == 0, "studios show their own films");
        // 7. Records only ever grow, milestones are reached once.
        CHECK(scalar(c, "SELECT count(*) FROM industry_record x JOIN industry_record b ON b.id=x.previous_id WHERE x.admissions<=b.admissions OR x.market_id<>b.market_id OR x.kind<>b.kind;") == 0, "a record beats the one before");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT 1 FROM industry_record WHERE previous_id IS NULL GROUP BY market_id,kind HAVING count(*)>1);") == 0, "one line of records for each market and kind");
        // 8. The desk is always at work.
        CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE kind='media.daily' AND state='pending';") == 1, "one news desk");
        CHECK(scalar(c, "SELECT count(*) FROM inbox_item WHERE kind LIKE 'media.%' AND company_id<>" + kPlayer + ";") == 0, "letters go to the player");
        return true;
    }
    bool check_all(SqliteConnection& c, std::string& why) { return check_release_invariants(c, why) && check_media(c, why); }

    std::int64_t news(SqliteConnection& c, const std::string& where) { return scalar(c, "SELECT count(*) FROM news_item WHERE " + where + ";"); }
    std::string headline(SqliteConnection& c, const std::string& where) { return text_scalar(c, "SELECT headline FROM news_item WHERE " + where + " ORDER BY id DESC LIMIT 1;"); }

    struct Audience
    {
        std::int64_t awareness = 0, anticipation = 0;
        std::string source;
    };
    Audience audience(SqliteConnection& c, std::int64_t project, std::int64_t market)
    {
        const std::string at = " FROM audience_snapshot WHERE project_id=" + n(project) + " AND market_id=" + n(market) + " ORDER BY id DESC LIMIT 1;";
        Audience a;
        a.source = text_scalar(c, "SELECT source" + at);
        if (a.source.empty()) return a;
        a.awareness = scalar(c, "SELECT awareness" + at);
        a.anticipation = scalar(c, "SELECT anticipation" + at);
        return a;
    }
    /** The change one source made to a film's audience, 0 if it never did. */
    Audience change_by(SqliteConnection& c, std::int64_t project, std::int64_t market, const std::string& source)
    {
        const std::string row = "(SELECT max(id) FROM audience_snapshot WHERE project_id=" + n(project) + " AND market_id=" + n(market) + " AND source='" + source + "')";
        const std::string before = "(SELECT max(id) FROM audience_snapshot WHERE project_id=" + n(project) + " AND market_id=" + n(market) + " AND id<" + row + ")";
        Audience a;
        if (scalar(c, "SELECT COALESCE(" + row + ",0);") == 0) return a;
        a.source = source;
        a.awareness = scalar(c, "SELECT (SELECT awareness FROM audience_snapshot WHERE id=" + row + ")-COALESCE((SELECT awareness FROM audience_snapshot WHERE id=" + before + "),0);");
        a.anticipation = scalar(c, "SELECT (SELECT anticipation FROM audience_snapshot WHERE id=" + row + ")-COALESCE((SELECT anticipation FROM audience_snapshot WHERE id=" + before + "),0);");
        return a;
    }

    /** Test talk: `what` is claim-specific, e.g. "genre_code" -> "'horror'". */
    std::int64_t say(ac::CareerService& svc, const std::string& claim, std::int64_t company, const std::map<std::string, std::string>& what, std::int64_t days = 200, const std::string& started = "")
    {
        SqliteConnection& c = svc.writer();
        const std::int64_t now = state_of(svc).current_minute;
        std::string cols, vals;
        for (const auto& [k, v] : what)
        {
            cols += "," + k;
            vals += "," + v;
        }
        const std::string start = started.empty() ? n(now) : started;
        if (!c.execute(("INSERT INTO rumour(claim,company_id,text,basis,started_at,expires_at,status,rule_version_id" + cols + ") VALUES('" + claim + "'," + n(company) + ",'something is going on','guess'," + start + "," +
                        n(now + days * kDay) + ",'open',25" + vals + ");").c_str()))
        {
            std::printf("       say: %s\n", c.last_error().c_str());
            return 0;
        }
        return scalar(c, "SELECT max(id) FROM rumour;");
    }
    std::string rumour_status(SqliteConnection& c, std::int64_t id) { return text_scalar(c, "SELECT status FROM rumour WHERE id=" + n(id) + ";"); }
    ac::CommandResult deny(ac::CareerService& svc, std::int64_t rumour)
    {
        ac::StudioArgs a;
        a.rumour_id = rumour;
        return studio(svc, ac::StudioAction::DenyRumour, a);
    }

    using Items = std::vector<std::pair<std::string, std::int64_t>>;
    ac::CommandResult plan_show(ac::CareerService& svc, const std::string& name, const std::string& scale, std::int64_t held, const Items& items)
    {
        ac::StudioArgs a;
        a.title = name;
        a.scale = scale;
        a.release_at = held;
        a.items = items;
        return studio(svc, ac::StudioAction::PlanShowcase, a);
    }
    const ac::ShowcaseOption* option_in(const ac::ShowcaseOptions& o, const std::string& kind, std::int64_t id)
    {
        for (const auto& x : o.items)
        {
            if (x.kind == kind && x.id == id) return &x;
        }
        return nullptr;
    }
    bool options_of(ac::CareerService& svc, ac::ShowcaseOptions& o, std::string& why)
    {
        std::string e;
        CHECK(ac::showcase_options(svc.writer(), player_of(svc), state_of(svc).current_minute, o, &e), "options: " + e);
        return true;
    }

    struct Saved
    {
        fs::path root;
        std::string uuid;
        std::int64_t project = 0, movie = 0; // "Copper Comet": adventure, finished, not announced, no trailer
        std::int64_t plan = 0;               // "The Tide Returns": a planned film of a series, still a secret
        std::int64_t old = 0;                // the film the series began with, from before the career
        std::int64_t next = 0;               // "Paper Lanterns": a drama in development nobody knows of
    };

    std::unique_ptr<ac::CareerService> fork(const Saved& s, const std::string& name, std::string& why)
    {
        const fs::path root = fresh_dir(name);
        std::error_code ec;
        fs::copy(s.root, root, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
        if (ec)
        {
            why = "copy save: " + ec.message();
            return nullptr;
        }
        auto svc = std::make_unique<ac::CareerService>(root);
        std::string e;
        if (!svc->open_career(s.uuid, &e))
        {
            why = "open copy: " + e;
            return nullptr;
        }
        return svc;
    }

    /** One MVP career with a finished film, a series and a secret project, made once per process and copied by the cases that need it. */
    std::unique_ptr<Saved> g_saved;
    const Saved* saved_studio(std::string& why)
    {
        if (g_saved) return g_saved.get();
        auto s = std::make_unique<Saved>();
        s->root = fresh_dir("base");
        const bool ok = [&]() -> bool {
            ac::CareerService svc(s->root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major), why));
            REQUIRE(fund(svc, 5'000'000, why));
            s->uuid = svc.open_uuid();
            SqliteConnection& c = svc.writer();
            s->old = adopt(c, home_code(c) + " AND " + years_ago(svc, 2, 12));
            CHECK(s->old > 0, "an old film to adopt");
            s->project = create_project(svc, "Copper Comet", "adventure", "mid", why);
            CHECK(s->project != 0, "project: " + why);
            REQUIRE(staff_core(svc, s->project, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
            REQUIRE(produce(svc, s->project, why));
            s->movie = movie_of(c, s->project);
            ac::StudioArgs f;
            f.title = "The Tide";
            f.movie_id = s->old;
            f.hero = "Mara Quill";
            const ac::CommandResult series = studio(svc, ac::StudioAction::CreateFranchise, f);
            CHECK(series.ok, "franchise: " + series.error);
            ac::StudioArgs p;
            p.franchise_id = series.entity_id;
            p.title = "The Tide Returns";
            p.relation = "sequel";
            p.follows_id = scalar(c, "SELECT id FROM franchise_film WHERE franchise_id=" + n(series.entity_id) + ";");
            const ac::CommandResult plan = studio(svc, ac::StudioAction::PlanFilm, p);
            CHECK(plan.ok, "plan: " + plan.error);
            s->plan = plan.entity_id;
            s->next = create_project(svc, "Paper Lanterns", "drama", "low", why);
            CHECK(s->next != 0, "next: " + why);
            REQUIRE(advance_days(svc, 3, why));
            REQUIRE(check_all(c, why));
            return true;
        }();
        if (!ok) return nullptr;
        g_saved = std::move(s);
        return g_saved.get();
    }

    // =====================================================================
    // Tests
    // =====================================================================

    bool md001_bootstrap(std::string& why)
    {
        CHECK(pc::latest_career_schema_version() == 28, "migration 028 is the latest");
        const fs::path root = fresh_dir("md001");
        std::string uuid, outlets;
        std::uint64_t print = 0;
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Indie), why));
            uuid = svc.open_uuid();
            SqliteConnection& c = svc.writer();
            const std::int64_t markets = scalar(c, "SELECT count(*) FROM market;");
            CHECK(scalar(c, "SELECT count(*) FROM press_outlet WHERE market_id IS NULL;") == 3 && scalar(c, "SELECT count(DISTINCT market_id) FROM press_outlet;") == markets && scalar(c, "SELECT count(*) FROM press_outlet;") == markets + 3,
                  "three outlets for the world and one for each market");
            for (const char* t : {"news_item", "rumour", "showcase", "social_summary", "milestone", "press_review"}) CHECK(scalar(c, std::string("SELECT count(*) FROM ") + t + ";") == 0, std::string("nothing on the first day: ") + t);
            CHECK(scalar(c, "SELECT count(*) FROM industry_record WHERE kind<>'first_run' OR previous_id IS NOT NULL;") == 0 && scalar(c, "SELECT count(*) FROM industry_record;") > 0, "only the best film of each market so far");
            CHECK(scalar(c, "SELECT count(*) FROM industry_record x JOIN historical_release h ON h.market_id=x.market_id WHERE h.admissions>x.admissions;") == 0, "nobody sold more before the career");
            CHECK(text_scalar(c, "SELECT status FROM rule_version WHERE id=25;") == "provisional", "the rules are provisional");
            REQUIRE(check_all(c, why));
            outlets = text_scalar(c, "SELECT group_concat(name||focus||strictness,'|') FROM (SELECT * FROM press_outlet ORDER BY id);");
            print = fingerprint_of(svc);
        }
        {
            ac::CareerService svc(root);
            std::string e;
            CHECK(svc.open_career(uuid, &e), "reopen: " + e);
            CHECK(fingerprint_of(svc) == print, "reopening adds nothing");
            REQUIRE(advance_days(svc, 2, why));
            CHECK(scalar(svc.writer(), "SELECT count(*) FROM scheduled_event WHERE kind='media.daily' AND state='processed';") >= 1, "the desk works");
        }
        ac::CareerService twin(fresh_dir("md001_twin"));
        REQUIRE(create(twin, setup(dc::WorldSize::Mvp, dc::CapitalTier::Indie), why));
        CHECK(text_scalar(twin.writer(), "SELECT group_concat(name||focus||strictness,'|') FROM (SELECT * FROM press_outlet ORDER BY id);") == outlets, "the same seed has the same critics");
        ac::CareerService other(fresh_dir("md001_other"));
        REQUIRE(create(other, setup(dc::WorldSize::Mvp, dc::CapitalTier::Indie, 7U), why));
        CHECK(text_scalar(other.writer(), "SELECT group_concat(name||focus||strictness,'|') FROM (SELECT * FROM press_outlet ORDER BY id);") != outlets, "another seed has others");
        return true;
    }

    bool md002_rules(std::string& why)
    {
        CHECK(ac::review_score(5'000, 5'000, 0, 0) == 50 && ac::review_score(10'000, 10'000, -2'000, 900) == 100 && ac::review_score(0, 0, 2'000, -900) == 0, "scores from 0 to 100");
        CHECK(ac::review_score(5'000, 8'000, 0, 0) == 63 && ac::review_score(8'000, 5'000, 0, 0) == 66, "the outlet's interest counts for less than the whole film");
        CHECK(ac::review_score(6'000, 6'000, 500, 0) == 55, "strict critics give less");
        CHECK(ac::review_effect(50) == 0 && ac::review_effect(62) == 200 && ac::review_effect(38) == -200 && ac::review_effect(100) == 500 && ac::review_effect(0) == -500, "good reviews raise hopes, bad ones lower them, within limits");
        ac::ShowcaseScale s{};
        CHECK(ac::parse_showcase_scale("stream", s) && s == ac::ShowcaseScale::Stream && ac::parse_showcase_scale("arena", s) && s == ac::ShowcaseScale::Arena && !ac::parse_showcase_scale("stadium", s) && !ac::parse_showcase_scale("", s), "scales");
        CHECK(ac::showcase_share_bp(1) == 10'000 && ac::showcase_share_bp(0) == 0, "one film has all the attention");
        for (std::int64_t i = 1; i < ac::kMaxShowcaseItems; ++i)
        {
            CHECK(ac::showcase_share_bp(i + 1) < ac::showcase_share_bp(i), "more films share it");
            CHECK(ac::showcase_share_bp(i + 1) * (i + 1) > ac::showcase_share_bp(i) * i, "but together they get more");
        }
        CHECK(ac::showcase_position_bp(1, 1) == 10'000 && ac::showcase_position_bp(2, 2) == ac::kClosingBp && ac::showcase_position_bp(1, 2) == 10'000 && ac::showcase_position_bp(1, 5) == ac::kOpeningBp &&
                  ac::showcase_position_bp(3, 5) == 10'000 && ac::showcase_position_bp(5, 5) == ac::kClosingBp,
              "the last film, then the first");
        CHECK(ac::showcase_rest_bp(std::nullopt) == 10'000 && ac::showcase_rest_bp(365) == 10'000 && ac::showcase_rest_bp(0) == 4'000 && ac::showcase_rest_bp(73) == 5'200, "people tire of a studio that calls again too soon");
        std::int64_t cost = 0, reach = 0;
        for (const auto& r : ac::kShowcaseScales)
        {
            CHECK(r.cost_tickets > cost && r.awareness > reach && r.min_items >= 1 && r.min_items <= ac::kMaxShowcaseItems, "a larger stage costs more and reaches more");
            cost = r.cost_tickets;
            reach = r.awareness;
        }
        ac::StudioArgs a, b;
        a.items = {{"reveal", 1}, {"trailer", 2}};
        b.items = {{"trailer", 2}, {"reveal", 1}};
        CHECK(ac::studio_action_canonical(ac::StudioAction::PlanShowcase, a) != ac::studio_action_canonical(ac::StudioAction::PlanShowcase, b), "the order of a line-up is part of the command");
        for (const char* name : {"plan_showcase", "cancel_showcase", "deny_rumour"})
        {
            ac::StudioAction x{};
            CHECK(ac::parse_studio_action(name, x) && std::string(ac::studio_action_name(x)) == name, name);
        }
        return true;
    }

    bool downgrade_to_12(const fs::path& from, const fs::path& to, std::string& why)
    {
        std::string e;
        SqliteConnection c;
        CHECK(c.open(plat::utf8_from_path(to)), "open target");
        persistence::sqlite::apply_sqlite_configuration(c, persistence::sqlite::SqliteDatabaseConfig::delete_full(), nullptr, &e);
        std::vector<pc::Migration> t65(pc::career_migrations().begin(), pc::career_migrations().begin() + 12);
        CHECK(pc::migrate_career_database(c, t65, std::string(), nullptr, &e), "migrate to 12: " + e);
        std::string path = plat::utf8_from_path(from);
        for (std::size_t i = path.find('\''); i != std::string::npos; i = path.find('\'', i + 2)) path.insert(i, "'");
        REQUIRE(older_saves::remove_crew_from<SqliteConnection>(path, &why));
        CHECK(c.execute("PRAGMA foreign_keys=OFF;") && c.execute(("ATTACH '" + path + "' AS src;").c_str()), "attach: " + c.last_error());
        CHECK(c.execute("BEGIN;"), "begin");
        std::vector<std::string> triggers;
        for (;;)
        {
            const std::string name = text_scalar(c, "SELECT name FROM main.sqlite_master WHERE type='trigger' ORDER BY name LIMIT 1;");
            if (name.empty()) break;
            triggers.push_back(text_scalar(c, "SELECT sql FROM main.sqlite_master WHERE type='trigger' AND name='" + name + "';"));
            CHECK(c.execute(("DROP TRIGGER main." + name + ";").c_str()), "drop trigger " + name);
        }
        const std::int64_t tables = scalar(c, "SELECT count(*) FROM main.sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%' AND name<>'migration_history';");
        for (std::int64_t i = 0; i < tables; ++i)
        {
            const std::string t = text_scalar(c, "SELECT name FROM main.sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%' AND name<>'migration_history' ORDER BY name LIMIT 1 OFFSET " + n(i) + ";");
            const std::string cols = text_scalar(c, "SELECT group_concat(name,',') FROM (SELECT name FROM pragma_table_info('" + t + "') ORDER BY cid);");
            CHECK(c.execute(("DELETE FROM main." + t + ";").c_str()) && c.execute(("INSERT INTO main." + t + "(" + cols + ") SELECT " + older_saves::without_mega(cols) + " FROM src." + t + older_saves::without_media(t) + ";").c_str()), "copy " + t + ": " + c.last_error());
        }
        for (const std::string& sql : triggers) CHECK(c.execute(sql.c_str()), "trigger: " + c.last_error());
        CHECK(c.execute("COMMIT;"), "commit: " + c.last_error());
        CHECK(scalar(c, "SELECT count(*) FROM pragma_foreign_key_check;") == 0, "the schema 12 save is consistent: " + text_scalar(c, "SELECT group_concat(DISTINCT \"table\"||'>'||parent) FROM pragma_foreign_key_check;"));
        CHECK(scalar(c, "PRAGMA user_version;") == 12, "schema 12 file");
        return true;
    }

    bool md003_upgrade(std::string& why)
    {
        const Saved* s = saved_studio(why);
        if (s == nullptr) return false;
        const fs::path root = fresh_dir("md003");
        fs::create_directories(root / s->uuid);
        REQUIRE(downgrade_to_12(s->root / s->uuid / "career.sqlite3", root / s->uuid / "career.sqlite3", why));
        const std::string digest = "SELECT (SELECT count(*)||':'||sum(id)||':'||sum(awareness)||':'||sum(anticipation)||':'||sum(COALESCE(campaign_id,0)) FROM audience_snapshot)||'/'||(SELECT count(*)||':'||sum(debit_minor) FROM " + std::string(older_saves::kLines) + ")||'/'||"
                                   "(SELECT count(*)||':'||sum(greenlit_at) FROM project_plan)||'/'||(SELECT count(*) FROM release_run)||'/'||(SELECT count(*)||':'||sum(due_minute) FROM scheduled_event)||'/'||(SELECT count(*) FROM inbox_item);";
        std::string before;
        {
            SqliteConnection c;
            CHECK(c.open(plat::utf8_from_path(root / s->uuid / "career.sqlite3")), "open schema 12");
            CHECK(scalar(c, "SELECT count(*) FROM sqlite_master WHERE name='news_item';") == 0, "no press in the older game");
            before = text_scalar(c, digest);
            CHECK(!before.empty(), "digest");
        }
        ac::CareerService svc(root);
        std::string e;
        CHECK(svc.open_career(s->uuid, &e), "open older save: " + e);
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "PRAGMA user_version;") == 28, "upgraded to schema 28");
        CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE kind='media.daily' AND state='pending';") == 1 && c.execute("SAVEPOINT x;") && c.execute("DELETE FROM scheduled_event WHERE kind IN('media.daily','industry.generations','industry.screens','effects.year');"), "the press starts work");
        CHECK(text_scalar(c, digest) == before, "every snapshot, entry, plan, run, event and letter is as it was");
        CHECK(c.execute("ROLLBACK TO x;") && c.execute("RELEASE x;"), "put back");
        CHECK(news(c, "1") == 0, "it does not write about the past");
        CHECK(scalar(c, "SELECT count(*) FROM industry_record x JOIN movie_market_run r ON r.market_id=x.market_id AND r.kind='original' AND r.status='completed' WHERE r.admissions>x.admissions;") == 0, "records know the films so far");
        const std::int64_t first = state_of(svc).current_minute;
        CHECK(studio(svc, ac::StudioAction::Announce, project_args(s->project)).ok, "announce");
        REQUIRE(advance_days(svc, 60, why));
        CHECK(news(c, "template_key='project.announced' AND project_id=" + n(s->project)) == 1 && news(c, "published_at<" + n(first)) == 0 && news(c, "1") > 10, "it writes about what happens from now on");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool md004_facts(std::string& why)
    {
        const Saved* s = saved_studio(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "md004", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::string film = "project_id=" + n(s->project), next = "project_id=" + n(s->next);
        CHECK(news(c, film + " AND template_key='project.greenlit' AND reliability='official'") == 1, "the green light was news");
        CHECK(news(c, next) == 0 && news(c, "headline LIKE '%Paper Lanterns%' OR body LIKE '%Paper Lanterns%'") == 0, "nobody knows of the next film");
        CHECK(news(c, "source_kind='franchise_film' AND source_id=" + n(s->plan)) == 0, "nor of the plan");
        CHECK(studio(*svc, ac::StudioAction::Announce, project_args(s->next)).ok && studio(*svc, ac::StudioAction::Announce, project_args(s->project)).ok, "announce both");
        CHECK(news(c, "template_key='project.announced' AND " + next) == 0, "papers appear the next day");
        REQUIRE(advance_days(*svc, 1, why));
        CHECK(news(c, "template_key='project.announced' AND reliability='official' AND source_kind='campaign' AND " + next) == 1 && headline(c, next).find("Paper Lanterns") != std::string::npos, "announced: " + headline(c, next));
        CHECK(studio(*svc, ac::StudioAction::ReleaseTrailer, project_args(s->project)).ok, "trailer");
        ac::StudioArgs plan;
        plan.film_id = s->plan;
        CHECK(studio(*svc, ac::StudioAction::AnnounceFilm, plan).ok, "announce the plan");
        REQUIRE(advance_days(*svc, 1, why));
        const std::int64_t moved = change_by(c, s->project, home_market(*svc), "trailer").anticipation;
        const std::string about = headline(c, "template_key='project.trailer' AND " + film);
        CHECK(!about.empty() && (moved >= 300) == (about.find("excites") != std::string::npos) && (moved <= -300) == (about.find("cold") != std::string::npos), "what the trailer did (" + n(moved) + "): " + about);
        CHECK(headline(c, "template_key='franchise.promised' AND source_id=" + n(s->plan)).find("The Tide Returns") != std::string::npos, "the promise");
        CHECK(studio(*svc, ac::StudioAction::DropFilm, plan).ok && studio(*svc, ac::StudioAction::CancelProject, project_args(s->next)).ok, "change of mind");
        // Rivals mostly sign their stars before anybody knows of the film. Here the public knows of all of them.
        CHECK(c.execute(("UPDATE project_plan SET announced_at=" + n(state_of(*svc).current_minute) + " WHERE announced_at IS NULL AND greenlit_at IS NULL AND cancelled_at IS NULL AND project_id IN(SELECT id FROM project WHERE stage='development' AND lead_company_id<>" +
                         kPlayer + ");").c_str()), "known films: " + c.last_error());
        const std::int64_t opening = friday_after(*svc, 30);
        REQUIRE(release_at_home(*svc, s->project, opening, why));
        REQUIRE(advance_days(*svc, 1, why));
        CHECK(news(c, "template_key='franchise.dropped' AND source_id=" + n(s->plan)) == 1 && news(c, "template_key='project.cancelled' AND " + next) == 1, "what was promised and dropped");
        CHECK(headline(c, "template_key='release.dated' AND " + film).find(cal::format_date(cal::date_from_minute(opening))) != std::string::npos || news(c, "template_key='release.dated' AND " + film) == 1, "the opening day");
        const std::int64_t run = run_of(c, s->project);
        REQUIRE(advance_to(*svc, opening + 3 * kDay, why));
        CHECK(news(c, "template_key='box_office.opening' AND reliability='reported' AND source_id=" + n(run)) == 1, "the opening weekend");
        const std::string sold = text_scalar(c, "SELECT body FROM news_item WHERE template_key='box_office.opening' AND source_id=" + n(run) + ";");
        std::string total = n(scalar(c, "SELECT sum(admissions_total) FROM release_market WHERE run_id=" + n(run) + ";")), bare;
        for (char ch : sold) bare += ch >= '0' && ch <= '9' ? std::string(1, ch) : (ch == ',' || ch == '.' || ch == ' ' ? std::string() : std::string("x"));
        CHECK(bare.rfind(total, 0) == 0, "with the tickets sold, " + total + ": " + sold);
        REQUIRE(advance_until(*svc, [&] { return run_status(c, run) == "completed"; }, 200, why));
        CHECK(news(c, "template_key='box_office.final' AND source_id=" + n(run)) == 1, "the end of the run");
        CHECK(news(c, "body LIKE '%flop%' OR body LIKE '%disaster%' OR body LIKE '%receipts%' OR headline LIKE '%flop%'") == 0, "nobody writes what a film earned its studio");
        const std::int64_t all = news(c, "1");
        CHECK(!c.execute("UPDATE news_item SET headline='x' WHERE id=1;") && !c.execute("DELETE FROM news_item WHERE id=1;") && news(c, "1") == all, "news never changes");
        for (const char* topic : {"project", "casting", "release", "box_office", "reviews", "talk"}) CHECK(news(c, std::string("topic='") + topic + "' AND company_id<>" + kPlayer) > 0, std::string("rivals make news too: ") + topic);
        REQUIRE(check_all(c, why));
        return true;
    }

    bool md005_reviews(std::string& why)
    {
        const Saved* s = saved_studio(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "md005", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t home = home_market(*svc), opening = friday_after(*svc, 30), started = state_of(*svc).current_minute;
        const std::string film = "movie_id=" + n(s->movie);
        CHECK(studio(*svc, ac::StudioAction::Announce, project_args(s->project)).ok, "announce");
        REQUIRE(release_at_home(*svc, s->project, opening, why));
        const std::int64_t run = run_of(c, s->project);
        REQUIRE(advance_to(*svc, opening - 3 * kDay, why));
        CHECK(scalar(c, "SELECT count(*) FROM press_review WHERE " + film + ";") == 0, "nobody has seen it yet");
        REQUIRE(advance_to(*svc, opening - 2 * kDay, why));
        CHECK(scalar(c, "SELECT count(*) FROM press_review WHERE " + film + ";") == 4, "three outlets for the world and the local one");
        const std::int64_t average = scalar(c, "SELECT sum(score)/count(*) FROM press_review WHERE " + film + ";"), quality = scalar(c, "SELECT overall_score FROM quality_assessment WHERE " + film + " ORDER BY id DESC LIMIT 1;");
        CHECK(std::abs(average * 100 - quality) < 2'600, "critics judge the film: " + n(average) + " for " + n(quality));
        const Audience moved = change_by(c, s->project, home, "reviews");
        CHECK(moved.source == "reviews" && moved.anticipation == ac::review_effect(average), "hopes follow the reviews: " + n(moved.anticipation) + " at " + n(average));
        CHECK(news(c, "template_key='reviews.published' AND reliability='reported' AND " + film) == 1 && inbox_count(c, "media.reviews") == 1, "a story and a letter");
        const Audience known = audience(c, s->project, home);
        REQUIRE(advance_to(*svc, opening, why));
        const std::int64_t aware = scalar(c, "SELECT awareness FROM release_market WHERE run_id=" + n(run) + " AND market_id=" + n(home) + ";");
        CHECK(aware >= known.awareness - 200, "people who read them know the film on the first day: " + n(aware) + " of " + n(known.awareness));
        CHECK(!c.execute(("UPDATE press_review SET score=100 WHERE " + film + ";").c_str()), "reviews never change");
        REQUIRE(advance_days(*svc, 20, why));
        CHECK(scalar(c, "SELECT count(*) FROM press_review WHERE " + film + ";") == 4, "and are written once");
        // A film judged by its story is not judged the same by everybody.
        REQUIRE(advance_days(*svc, 75, why));
        CHECK(scalar(c, "SELECT count(DISTINCT score) FROM press_review;") > 5, "critics differ");
        const std::string rivals = "release_run r JOIN movie m ON m.id=r.movie_id JOIN project p ON p.id=m.project_id WHERE p.lead_company_id<>" + kPlayer +
                                   " AND r.kind='original' AND r.status<>'cancelled' AND r.release_at BETWEEN " + n(started + 4 * kDay) + " AND " + n(state_of(*svc).current_minute);
        const std::int64_t opened = scalar(c, "SELECT count(*) FROM " + rivals + ";");
        CHECK(opened > 0 && scalar(c, "SELECT count(*) FROM " + rivals + " AND NOT EXISTS(SELECT 1 FROM press_review v WHERE v.movie_id=r.movie_id);") == 0,
              "films of rivals are reviewed too, every one of " + n(opened));
        CHECK(scalar(c, "SELECT count(*) FROM release_run r WHERE r.kind='re_release' AND EXISTS(SELECT 1 FROM press_review v WHERE v.movie_id=r.movie_id AND v.published_at>=r.planned_at);") == 0, "old films are not reviewed again");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool md006_rumours(std::string& why)
    {
        const Saved* s = saved_studio(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "md006", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t me = player_of(*svc), home = home_market(*svc);
        // Four things people say about the player, and what becomes of them.
        const std::int64_t drama = say(*svc, "project", me, {{"genre_code", "'drama'"}}), sequel = say(*svc, "sequel", me, {{"movie_id", n(s->old)}});
        const std::int64_t star = free_person(c, "actor", 3), wrong = say(*svc, "casting", me, {{"person_id", n(star)}, {"project_id", n(s->project)}});
        const std::int64_t fading = say(*svc, "project", me, {{"genre_code", "'horror'"}}, 2);
        CHECK(drama > 0 && sequel > 0 && wrong > 0 && fading > 0, "rumours");
        CHECK(studio(*svc, ac::StudioAction::Announce, project_args(s->project)).ok, "announce the finished film");
        CHECK(rumour_status(c, wrong) == "open", "the desk checks at the end of the day");
        REQUIRE(advance_days(*svc, 1, why));
        CHECK(rumour_status(c, wrong) == "wrong" && news(c, "template_key='rumour.wrong' AND rumour_id=" + n(wrong)) == 1, "the film is finished without that person");
        CHECK(change_by(c, s->project, home, "rumour").anticipation == -ac::kRumourLetdown, "some are let down");
        CHECK(rumour_status(c, drama) == "open" && rumour_status(c, sequel) == "open", "a secret film proves nothing in public");
        REQUIRE(advance_days(*svc, 2, why));
        CHECK(rumour_status(c, fading) == "faded" && news(c, "rumour_id=" + n(fading)) == 0, "people stop talking");
        // Denied, and true all the same.
        CHECK(deny(*svc, drama).ok, "deny");
        CHECK(news(c, "template_key='rumour.denied' AND reliability='official' AND rumour_id=" + n(drama)) == 1, "the denial is in the papers");
        CHECK(code(deny(*svc, drama)) == "invalid_command" && code(deny(*svc, wrong)) == "invalid_stage" && code(deny(*svc, 999'999)) == "not_found", "denied once, and only while people talk");
        CHECK(studio(*svc, ac::StudioAction::Announce, project_args(s->next)).ok, "announce the drama");
        ac::StudioArgs plan;
        plan.film_id = s->plan;
        CHECK(studio(*svc, ac::StudioAction::AnnounceFilm, plan).ok, "announce the sequel");
        REQUIRE(advance_days(*svc, 1, why));
        CHECK(rumour_status(c, drama) == "confirmed" && change_by(c, s->next, home, "rumour").anticipation == -ac::kRumourDenialCost, "people remember a denial: " + n(change_by(c, s->next, home, "rumour").anticipation));
        CHECK(rumour_status(c, sequel) == "confirmed" && news(c, "template_key='rumour.confirmed' AND reliability='reported' AND rumour_id=" + n(sequel)) == 1, "the sequel is a fact now");
        // True and never denied: more people have heard of it.
        const std::int64_t comedy = say(*svc, "project", me, {{"genre_code", "'comedy'"}});
        const std::int64_t third = create_project(*svc, "Two Left Shoes", "comedy", "low", why);
        CHECK(third > 0 && studio(*svc, ac::StudioAction::Announce, project_args(third)).ok, "a comedy");
        REQUIRE(advance_days(*svc, 1, why));
        const Audience heard = change_by(c, third, home, "rumour");
        CHECK(rumour_status(c, comedy) == "confirmed" && heard.awareness == ac::kRumourHeard && heard.anticipation == 0, "it helps: " + n(heard.awareness));
        // Licences, settled by the agreement itself.
        const std::int64_t grant = scalar(c, "SELECT id FROM rights_grant WHERE state<>'draft' ORDER BY signed_at DESC,id DESC LIMIT 1;");
        if (grant > 0)
        {
            const auto of = [&](const char* col) { return scalar(c, std::string("SELECT ") + col + " FROM rights_grant WHERE id=" + n(grant) + ";"); };
            const std::int64_t other = scalar(c, "SELECT company_id FROM platform_profile WHERE company_id NOT IN(SELECT grantee_id FROM rights_grant WHERE movie_id=" + n(of("movie_id")) + ") LIMIT 1;");
            const std::string from = n(of("signed_at") - 1);
            const std::int64_t right = say(*svc, "licence", of("grantor_id"), {{"movie_id", n(of("movie_id"))}, {"platform_id", n(of("grantee_id"))}}, 100, from);
            const std::int64_t elsewhere = say(*svc, "licence", of("grantor_id"), {{"movie_id", n(of("movie_id"))}, {"platform_id", n(other)}}, 100, from);
            CHECK(right > 0 && elsewhere > 0, "talk of a licence");
            CHECK(code(deny(*svc, right)) == "not_owner", "nobody answers for another studio");
            REQUIRE(advance_days(*svc, 1, why));
            CHECK(rumour_status(c, right) == "confirmed" && rumour_status(c, elsewhere) == "wrong", "the agreement settles both");
        }
        CHECK(!c.execute(("UPDATE rumour SET text='other' WHERE id=" + n(drama) + ";").c_str()) && !c.execute(("DELETE FROM rumour WHERE id=" + n(drama) + ";").c_str()), "what was said stays said");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool md007_secrets(std::string& why)
    {
        // Rivals and the player keep secrets for a year; the press may guess but never knows.
        const Saved* s = saved_studio(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "md007", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        for (int month = 0; month < 12; ++month)
        {
            REQUIRE(advance_days(*svc, 30, why));
            REQUIRE(check_media(c, why));
        }
        CHECK(news(c, "headline LIKE '%Paper Lanterns%' OR body LIKE '%Paper Lanterns%' OR headline LIKE '%Tide Returns%' OR body LIKE '%Tide Returns%'") == 0, "a secret stays one");
        CHECK(scalar(c, "SELECT count(*) FROM rumour WHERE text LIKE '%Paper Lanterns%' OR text LIKE '%Tide Returns%';") == 0, "even in rumours");
        const std::int64_t all = scalar(c, "SELECT count(*) FROM rumour;");
        CHECK(all >= 15 && all == news(c, "template_key='rumour.started'"), "each rumour is one story: " + n(all));
        CHECK(scalar(c, "SELECT count(DISTINCT basis) FROM rumour;") == 2 && scalar(c, "SELECT count(DISTINCT claim) FROM rumour;") >= 3, "leaks and guesses of several kinds");
        for (const char* kind : {"news", "rumours"})
        {
            for (const auto& row : query(*svc, kind).rows) CHECK(field(row, "basis") == nullptr && field(row, "strictness") == nullptr, "nobody is told which is which");
        }
        return true;
    }

    bool md008_talk(std::string& why)
    {
        const Saved* s = saved_studio(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "md008", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t home = home_market(*svc);
        CHECK(studio(*svc, ac::StudioAction::Announce, project_args(s->next)).ok, "announce a film that will take long");
        const Audience start = audience(c, s->next, home);
        REQUIRE(advance_days(*svc, 14, why));
        const std::string mine = "project_id=" + n(s->next);
        CHECK(scalar(c, "SELECT count(*) FROM social_summary WHERE " + mine + " AND phase='waiting' AND market_id=" + n(home) + ";") >= 1 && scalar(c, "SELECT count(*) FROM social_summary WHERE " + mine + " AND market_id<>" + n(home) + ";") == 0,
              "people wait for it where it was announced");
        CHECK(scalar(c, "SELECT count(*) FROM social_summary WHERE (week_start/1440)%7<>(SELECT min(week_start/1440)%7 FROM social_summary);") == 0, "one summary a week");
        REQUIRE(advance_days(*svc, 42, why));
        const Audience fresh = audience(c, s->next, home);
        CHECK(fresh.awareness > start.awareness && fresh.source == "talk", "fresh news travels: " + n(start.awareness) + " to " + n(fresh.awareness));
        CHECK(fresh.anticipation == start.anticipation, "talk alone does not raise hopes");
        // Long silence.
        REQUIRE(advance_days(*svc, 200, why));
        const Audience quiet = audience(c, s->next, home);
        const std::int64_t stories = news(c, mine + " AND published_at>" + n(state_of(*svc).current_minute - 200 * kDay));
        CHECK(stories > 0 || quiet.anticipation < fresh.anticipation || fresh.anticipation <= ac::kSilenceFloor, "silence cools the hopes: " + n(fresh.anticipation) + " to " + n(quiet.anticipation));
        CHECK(quiet.anticipation >= std::min(fresh.anticipation, ac::kSilenceFloor), "but never below the floor");
        const std::int64_t weeks = scalar(c, "SELECT count(*) FROM social_summary WHERE " + mine + ";");
        CHECK(weeks >= 34, "every week has its summary: " + n(weeks));
        // Films in cinemas are talked about where they play, for six weeks.
        CHECK(scalar(c, "SELECT count(*) FROM social_summary WHERE phase='playing';") > 10, "films in cinemas");
        CHECK(scalar(c, "SELECT count(*) FROM social_summary t WHERE t.phase='playing' AND NOT EXISTS(SELECT 1 FROM release_run r JOIN release_market m ON m.run_id=r.id WHERE r.project_id=t.project_id AND m.market_id=t.market_id "
                        "AND t.week_start BETWEEN r.release_at-7*1440 AND r.release_at+6*7*1440);") == 0,
              "where and while they play");
        CHECK(!c.execute("UPDATE social_summary SET mentions=0;"), "last week is over");
        const pc::QueryPage page = query(*svc, "talk");
        CHECK(!page.rows.empty() && int_of(page.rows[0], "mood") >= 0 && int_of(page.rows[0], "mood") <= 100, "what people talk about");
        for (std::size_t i = 1; i < page.rows.size(); ++i) CHECK(int_of(page.rows[i], "mentions") <= int_of(page.rows[i - 1], "mentions"), "most first");
        CHECK(static_cast<std::int64_t>(query(*svc, "talk_history", s->next).rows.size()) == weeks, "week by week");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool md009_planning(std::string& why)
    {
        const Saved* s = saved_studio(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "md009", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        ac::ShowcaseOptions o;
        REQUIRE(options_of(*svc, o, why));
        CHECK(o.problem.empty() && o.scales.size() == 3U && o.rest_bp == 10'000, "nothing in the way: " + o.problem);
        CHECK(option_in(o, "reveal", s->next) != nullptr && option_in(o, "reveal", s->project) != nullptr && option_in(o, "trailer", s->project) != nullptr && option_in(o, "film_plan", s->plan) != nullptr, "what the studio could show");
        CHECK(option_in(o, "trailer", s->next) == nullptr && option_in(o, "first_look", s->next) == nullptr, "there is nothing to see of a script");
        CHECK(o.scales[0].viewers < o.scales[1].viewers && o.scales[1].viewers < o.scales[2].viewers && o.scales[0].cost_minor < o.scales[1].cost_minor, "larger stages");
        const std::int64_t day = today(*svc), held = day + 30 * kDay, cash = free_cash(*svc);
        const Items good = {{"reveal", s->next}, {"film_plan", s->plan}, {"trailer", s->project}};
        const std::uint64_t before = fingerprint_of(*svc);
        CHECK(code(plan_show(*svc, "Li", "theatre", held, good)) == "invalid_command" && code(plan_show(*svc, std::string(49, 'x'), "theatre", held, good)) == "invalid_command", "a name");
        CHECK(code(plan_show(*svc, "Lantern Night", "stadium", held, good)) == "invalid_command", "a stage");
        CHECK(code(plan_show(*svc, "Lantern Night", "theatre", day + 20 * kDay, good)) == "invalid_command" && code(plan_show(*svc, "Lantern Night", "theatre", day + 181 * kDay, good)) == "invalid_command" &&
                  code(plan_show(*svc, "Lantern Night", "theatre", held + 60, good)) == "invalid_command",
              "a day that gives people time");
        CHECK(code(plan_show(*svc, "Lantern Night", "theatre", held, {})) == "invalid_command" && code(plan_show(*svc, "Lantern Night", "theatre", held, {{"reveal", s->next}})) == "invalid_command" &&
                  code(plan_show(*svc, "Lantern Night", "arena", held, {{"reveal", s->next}, {"film_plan", s->plan}})) == "invalid_command",
              "enough for the stage");
        CHECK(code(plan_show(*svc, "Lantern Night", "theatre", held, {{"reveal", s->project}, {"trailer", s->project}})) == "invalid_command", "a film has one place");
        CHECK(code(plan_show(*svc, "Lantern Night", "theatre", held, {{"first_look", s->next}, {"trailer", s->project}})) == "invalid_command", "only what can be shown");
        const std::int64_t rivals = scalar(c, "SELECT p.id FROM project p WHERE p.lead_company_id<>" + kPlayer + " AND p.stage='development' LIMIT 1;");
        CHECK(code(plan_show(*svc, "Lantern Night", "theatre", held, {{"reveal", rivals}, {"trailer", s->project}})) == "invalid_command", "and only our own");
        CHECK(fingerprint_of(*svc) == before && free_cash(*svc) == cash, "a refusal changes nothing");
        const ac::CommandResult r = plan_show(*svc, "  Lantern Night ", "theatre", held, good);
        CHECK(r.ok, "plan: " + r.error);
        CHECK(text_scalar(c, "SELECT name||scale||status FROM showcase WHERE id=" + n(r.entity_id) + ";") == "Lantern Nighttheatreplanned", "booked");
        CHECK(free_cash(*svc) == cash - o.scales[1].cost_minor, "paid at once");
        CHECK(code(plan_show(*svc, "Another Night", "theatre", held + kDay, good)) == "invalid_stage", "one at a time");
        REQUIRE(options_of(*svc, o, why));
        CHECK(!o.problem.empty(), "and the page says so");
        REQUIRE(advance_days(*svc, 1, why));
        CHECK(news(c, "template_key='showcase.booked' AND source_id=" + n(r.entity_id)) == 1 && news(c, "project_id=" + n(s->next)) == 0, "everybody is invited, nobody is told why");
        bool reserved = false;
        CHECK(ac::reserved_for_showcase(c, s->next, reserved, nullptr) && reserved, "kept for the day");
        ac::StudioArgs a;
        a.showcase_id = r.entity_id;
        const ac::OpResult other = svc->apply_studio_as(scalar(c, "SELECT id FROM company WHERE id<>" + kPlayer + " AND status='active' ORDER BY id LIMIT 1;"), ac::StudioAction::CancelShowcase, a);
        CHECK(!other.ok && other.code == "not_owner", "nobody else calls it off");
        const std::int64_t left = free_cash(*svc);
        CHECK(studio(*svc, ac::StudioAction::CancelShowcase, a).ok && code(studio(*svc, ac::StudioAction::CancelShowcase, a)) == "invalid_stage", "called off once");
        CHECK(free_cash(*svc) == left && scalar(c, "SELECT count(*) FROM showcase_item WHERE outcome='dropped' AND showcase_id=" + n(r.entity_id) + ";") == 3, "the money is spent");
        REQUIRE(advance_to(*svc, held + kDay, why));
        CHECK(text_scalar(c, "SELECT status FROM showcase WHERE id=" + n(r.entity_id) + ";") == "cancelled" && news(c, "template_key='showcase.cancelled'") == 1 && news(c, "project_id=" + n(s->next)) == 0, "and nothing is shown");
        // Too poor for an arena.
        const std::int64_t spend = free_cash(*svc) - 1;
        std::string e;
        const std::string currency = text_scalar(c, "SELECT operating_currency FROM company WHERE id=" + kPlayer + ";");
        CHECK(spend > 0 && pc::pay_expense(c, player_of(*svc), currency, pc::kAccountMarketing, spend, "test:spend", "test", "Spent", state_of(*svc).current_minute, std::nullopt, nullptr, &e), "spend: " + e);
        CHECK(code(plan_show(*svc, "Lantern Night", "theatre", today(*svc) + 30 * kDay, good)) == "insufficient_funds", "no money, no show");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool md010_showcase(std::string& why)
    {
        const Saved* s = saved_studio(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "md010", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t home = home_market(*svc);
        const std::int64_t extra = create_project(*svc, "Two Left Shoes", "comedy", "low", why);
        CHECK(extra > 0, why);
        const std::int64_t held = today(*svc) + 30 * kDay;
        const ac::CommandResult r = plan_show(*svc, "Lantern Night", "arena", held, {{"reveal", s->next}, {"reveal", extra}, {"film_plan", s->plan}, {"trailer", s->project}});
        CHECK(r.ok, "plan: " + r.error);
        const std::string show = "showcase_id=" + n(r.entity_id);
        REQUIRE(advance_days(*svc, 10, why));
        CHECK(studio(*svc, ac::StudioAction::Announce, project_args(extra)).ok, "one film is announced before the day");
        REQUIRE(advance_to(*svc, held - 1, why));
        CHECK(scalar(c, "SELECT count(*) FROM project_plan WHERE project_id IN(" + n(s->next) + "," + n(s->project) + ") AND announced_at IS NOT NULL;") == 0, "the others wait");
        REQUIRE(advance_to(*svc, held, why));
        CHECK(text_scalar(c, "SELECT group_concat(outcome,',') FROM (SELECT outcome FROM showcase_item WHERE " + show + " ORDER BY position);") == "shown,dropped,shown,shown", "three of four are shown");
        CHECK(!text_scalar(c, "SELECT note FROM showcase_item WHERE outcome='dropped' AND " + show + ";").empty(), "and the page says why");
        CHECK(scalar(c, "SELECT count(*) FROM project_plan WHERE project_id IN(" + n(s->next) + "," + n(s->project) + ") AND announced_at=" + n(held) + ";") == 2 && scalar(c, "SELECT trailer_at FROM project_plan WHERE project_id=" + n(s->project) + ";") == held &&
                  scalar(c, "SELECT announced_at FROM franchise_film WHERE id=" + n(s->plan) + ";") == held,
              "through the ordinary announcement rules");
        const std::int64_t markets = scalar(c, "SELECT count(*) FROM market;");
        CHECK(scalar(c, "SELECT count(*) FROM showcase_effect f JOIN showcase_item i ON i.id=f.item_id WHERE " + show + ";") == 2 * markets, "the whole world watches an arena");
        for (const std::int64_t project : {s->next, s->project})
        {
            const Audience moved = change_by(c, project, home, "showcase");
            const std::string row = " FROM showcase_effect f JOIN showcase_item i ON i.id=f.item_id WHERE " + show + " AND i.project_id=" + n(project) + " AND f.market_id=" + n(home) + ";";
            CHECK(moved.awareness > 0 && moved.awareness == scalar(c, "SELECT awareness_gain" + row) && moved.anticipation == scalar(c, "SELECT anticipation_gain" + row), "what it did is written down");
            CHECK(scalar(c, "SELECT max(awareness_gain) FROM showcase_effect f JOIN showcase_item i ON i.id=f.item_id WHERE " + show + " AND i.project_id=" + n(project) + " AND f.market_id<>" + n(home) + ";") < moved.awareness + 400, "less reaches other countries");
        }
        CHECK(scalar(c, "SELECT viewers FROM showcase WHERE id=" + n(r.entity_id) + ";") > 0 && scalar(c, "SELECT reception FROM showcase WHERE id=" + n(r.entity_id) + ";") > 0, "people watched");
        CHECK(news(c, "template_key='showcase.held' AND source_id=" + n(r.entity_id)) == 1 && news(c, "template_key='showcase.item' AND company_id=" + kPlayer) == 3, "one story for the show and one for each film");
        CHECK(news(c, "template_key IN('project.announced','project.trailer','franchise.promised') AND (project_id IN(" + n(s->next) + "," + n(s->project) + ") OR source_id=" + n(s->plan) + " AND source_kind='franchise_film')") == 0, "not told twice");
        CHECK(inbox_count(c, "media.showcase") == 1, "a letter");
        // It is held once; looking at it again changes nothing.
        const std::uint64_t print = fingerprint_of(*svc);
        const pc::QueryPage items = query(*svc, "showcase_items", r.entity_id);
        CHECK(items.rows.size() == 4U && int_of(items.rows[0], "reaction") > 0 && int_of(query(*svc, "showcases", r.entity_id).rows.at(0), "films") == 3, "the replay");
        CHECK(!c.execute(("UPDATE showcase SET viewers=1 WHERE id=" + n(r.entity_id) + ";").c_str()) && !c.execute(("UPDATE showcase_item SET reaction=10000 WHERE outcome='shown' AND " + show + ";").c_str()) &&
                  !c.execute("UPDATE showcase_effect SET awareness_gain=0;"),
              "nothing is rewritten");
        CHECK(fingerprint_of(*svc) == print, "replays change nothing");
        // A film in production can still give a first look, once.
        const std::int64_t first = held + 60 * kDay;
        CHECK(code(plan_show(*svc, "Second Night", "stream", first, {{"reveal", s->next}})) == "invalid_command", "a reveal happens once");
        CHECK(code(plan_show(*svc, "Second Night", "stream", first, {{"first_look", s->project}})) == "invalid_command", "a finished film shows its trailer, not a first look");
        REQUIRE(advance_days(*svc, 30, why));
        REQUIRE(check_all(c, why));
        return true;
    }

    bool md011_surprise(std::string& why)
    {
        const Saved* s = saved_studio(why);
        if (s == nullptr) return false;
        // The same evening in four worlds: a secret, a rumour, a denied rumour, and an audience that was called a month ago.
        std::int64_t reaction[3] = {0, 0, 0}, awareness[3] = {0, 0, 0};
        for (int v = 0; v < 3; ++v)
        {
            auto svc = fork(*s, "md011_" + n(v), why);
            if (!svc) return false;
            SqliteConnection& c = svc->writer();
            const std::int64_t held = today(*svc) + 25 * kDay;
            std::int64_t talk = 0;
            if (v > 0) CHECK((talk = say(*svc, "project", player_of(*svc), {{"genre_code", "'drama'"}})) > 0, "talk");
            ac::ShowcaseOptions o;
            REQUIRE(options_of(*svc, o, why));
            CHECK(option_in(o, "reveal", s->next)->rumoured == (v > 0), "the page knows what people say");
            const ac::CommandResult r = plan_show(*svc, "Lantern Night", "stream", held, {{"reveal", s->next}});
            CHECK(r.ok, r.error);
            if (v == 2) CHECK(c.execute(("UPDATE rumour SET denied_at=" + n(state_of(*svc).current_minute) + " WHERE id=" + n(talk) + ";").c_str()), "denied");
            REQUIRE(advance_to(*svc, held - kDay, why));
            if (v == 0)
            {
                // In three weeks somebody may well guess it by chance. In the world of the secret such a guess names another studio.
                const std::string rival = "(SELECT min(s.company_id) FROM studio_profile s JOIN company o ON o.id=s.company_id WHERE o.status='active' AND s.company_id<>" + kPlayer + ")";
                const std::string fixed = text_scalar(c, "SELECT sql FROM sqlite_master WHERE type='trigger' AND name='rumour_fixed';");
                CHECK(!fixed.empty() && c.execute("DROP TRIGGER rumour_fixed;"), "the test may change what was said");
                CHECK(c.execute(("UPDATE rumour SET company_id=" + rival + " WHERE status='open' AND claim='project' AND company_id=" + kPlayer + ";").c_str()), "guesses: " + c.last_error());
                CHECK(c.execute((fixed + ";").c_str()), "from here on nobody may");
                CHECK(scalar(c, "SELECT count(*) FROM rumour WHERE status='open' AND claim='project' AND company_id=" + kPlayer + ";") == 0, "nobody knows on the eve");
            }
            REQUIRE(advance_to(*svc, held, why));
            reaction[v] = scalar(c, "SELECT reaction FROM showcase_item WHERE showcase_id=" + n(r.entity_id) + ";");
            awareness[v] = change_by(c, s->next, home_market(*svc), "showcase").awareness;
            if (v > 0) CHECK(rumour_status(c, talk) == "confirmed", "the show settles it");
            REQUIRE(check_all(c, why));
        }
        std::printf("       a secret %lld, a rumour %lld, a denied rumour %lld\n", (long long)reaction[0], (long long)reaction[1], (long long)reaction[2]);
        CHECK(reaction[0] == reaction[1] + ac::kSurprise && reaction[2] == reaction[0], "a rumour spoils the surprise, a denial keeps it");
        CHECK(awareness[0] > awareness[1], "and more people hear of it");
        // The same line-up a month after another show draws fewer people.
        std::int64_t viewers[2] = {0, 0};
        for (int v = 0; v < 2; ++v)
        {
            auto svc = fork(*s, "md011_rest_" + n(v), why);
            if (!svc) return false;
            SqliteConnection& c = svc->writer();
            const std::int64_t held = today(*svc) + 60 * kDay;
            if (v == 1)
            {
                CHECK(plan_show(*svc, "First Night", "stream", today(*svc) + 21 * kDay, {{"film_plan", s->plan}}).ok, "first");
                REQUIRE(advance_days(*svc, 25, why));
                ac::ShowcaseOptions o;
                REQUIRE(options_of(*svc, o, why));
                CHECK(o.rest_bp < 5'000, "people have only just been called: " + n(o.rest_bp));
            }
            const ac::CommandResult r = plan_show(*svc, "Second Night", "stream", held, {{"reveal", s->next}});
            CHECK(r.ok, r.error);
            REQUIRE(advance_to(*svc, held, why));
            viewers[v] = scalar(c, "SELECT viewers FROM showcase WHERE id=" + n(r.entity_id) + ";");
        }
        CHECK(viewers[1] * 10 < viewers[0] * 6, "fewer come: " + n(viewers[1]) + " instead of " + n(viewers[0]));
        return true;
    }

    bool md012_records(std::string& why)
    {
        const Saved* s = saved_studio(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "md012", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t home = home_market(*svc), now = state_of(*svc).current_minute, opening = friday_after(*svc, 30);
        // A market with a modest record that has stood for years, and a film everybody waits for.
        CHECK(c.execute("DROP TRIGGER industry_record_no_delete;") && c.execute(("DELETE FROM industry_record WHERE kind='opening_weekend' AND market_id=" + n(home) + ";").c_str()) &&
                  c.execute(("INSERT INTO industry_record(kind,market_id,movie_id,admissions,gross_minor,currency_code,set_at,recorded_at,rule_version_id) SELECT 'opening_weekend'," + n(home) + "," + n(s->old) + ",10,100,currency_code," +
                             n(now - 900 * kDay) + "," + n(now - 900 * kDay) + ",25 FROM market WHERE id=" + n(home) + ";").c_str()),
              "an old record: " + c.last_error());
        CHECK(studio(*svc, ac::StudioAction::Announce, project_args(s->project)).ok, "announce");
        REQUIRE(release_at_home(*svc, s->project, opening, why));
        CHECK(c.execute(("INSERT INTO audience_snapshot(project_id,market_id,at_minute,awareness,anticipation,source) VALUES(" + n(s->project) + "," + n(home) + "," + n(now) + ",9500,9500,'campaign');").c_str()), "everybody waits: " + c.last_error());
        const std::int64_t run = run_of(c, s->project);
        const std::string mine = "movie_id=" + n(s->movie);
        // Keep the record low until our film opens: other openings before it may not count here.
        CHECK(c.execute("CREATE TEMP TABLE keep(x);"), "temp");
        REQUIRE(advance_to(*svc, opening + 3 * kDay, why));
        const std::int64_t weekend = scalar(c, "SELECT sum(admissions) FROM show_day WHERE run_id=" + n(run) + " AND market_id=" + n(home) + " AND day<" + n(opening + 3 * kDay) + " AND recognized_at IS NOT NULL;");
        const std::int64_t held = scalar(c, "SELECT admissions FROM industry_record WHERE kind='opening_weekend' AND market_id=" + n(home) + " ORDER BY id DESC LIMIT 1;");
        CHECK(scalar(c, "SELECT count(*) FROM industry_record WHERE kind='opening_weekend' AND market_id=" + n(home) + ";") >= 2 && held >= weekend && held > 10, "the old record falls: " + n(held));
        CHECK(news(c, "template_key='record.broken' AND market_id=" + n(home)) >= 1, "and everybody writes about it");
        const std::int64_t ours = scalar(c, "SELECT count(*) FROM industry_record WHERE kind='opening_weekend' AND market_id=" + n(home) + " AND " + mine + ";");
        CHECK(inbox_count(c, "media.record") == (news(c, "template_key='record.broken' AND company_id=" + kPlayer) > 0 ? 1 : 0), "a letter if it is ours (" + n(ours) + ")");
        std::printf("       our weekend %lld, record %lld (%s)\n", (long long)weekend, (long long)held, ours > 0 ? "ours" : "a rival's");
        // The end of the first run: the studio's first film.
        REQUIRE(advance_until(*svc, [&] { return run_status(c, run) == "completed"; }, 200, why));
        const std::int64_t total = scalar(c, "SELECT sum(admissions_total) FROM release_market WHERE run_id=" + n(run) + ";");
        CHECK(scalar(c, "SELECT count(*) FROM milestone WHERE company_id=" + kPlayer + " AND kind='studio_films';") == 0, "with an older film in the catalogue this is not the first");
        const std::int64_t step = scalar(c, "SELECT COALESCE(max(value),0) FROM milestone WHERE kind='film_audience' AND " + mine + ";");
        CHECK(step <= total && (total < 5'000'000) == (step == 0), "people who saw it: " + n(total) + ", milestone " + n(step));
        CHECK(scalar(c, "SELECT count(*) FROM milestone m WHERE m.kind='studio_films' AND m.value>(SELECT count(*) FROM project p JOIN movie mv ON mv.project_id=p.id JOIN public_release h ON h.movie_id=mv.id WHERE p.lead_company_id=m.company_id);") == 0,
              "studios have made as many films as the papers say");
        CHECK(scalar(c, "SELECT count(*) FROM milestone;") == news(c, "template_key='milestone.reached'"), "each milestone is one story");
        CHECK(!c.execute("UPDATE industry_record SET admissions=1;"), "records are not rewritten");
        REQUIRE(check_release_invariants(c, why));
        return true;
    }

    bool md013_first_steps(std::string& why)
    {
        // A studio that starts from nothing: its first film is a milestone.
        ac::CareerService svc(fresh_dir("md013"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 99U), why));
        REQUIRE(fund(svc, 2'000'000, why));
        SqliteConnection& c = svc.writer();
        const std::int64_t project = create_project(svc, "Salt and Silver", "drama", "low", why);
        CHECK(project > 0, why);
        REQUIRE(staff_core(svc, project, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
        REQUIRE(produce(svc, project, why));
        CHECK(studio(svc, ac::StudioAction::Announce, project_args(project)).ok, "announce");
        // A film nobody has heard of finds no distributor in every world: this one is awaited.
        CHECK(c.execute(("INSERT INTO audience_snapshot(project_id,market_id,at_minute,awareness,anticipation,source) VALUES(" + n(project) + "," + n(home_market(svc)) + "," +
                         n(state_of(svc).current_minute) + ",6000,7000,'campaign');").c_str()), "expectations: " + c.last_error());
        REQUIRE(release_at_home(svc, project, friday_after(svc, 21), why));
        const std::int64_t run = run_of(c, project);
        REQUIRE(advance_until(svc, [&] { return run_status(c, run) == "completed"; }, 200, why));
        CHECK(scalar(c, "SELECT count(*) FROM milestone WHERE kind='studio_films' AND value=1 AND company_id=" + kPlayer + " AND movie_id=" + n(movie_of(c, project)) + ";") == 1, "the first film");
        CHECK(inbox_count(c, "media.milestone") == 1 && news(c, "template_key='milestone.reached' AND company_id=" + kPlayer) >= 1, "with a letter and a story");
        CHECK(!c.execute("UPDATE milestone SET value=2;") && !c.execute("DELETE FROM milestone;"), "milestones are not rewritten");
        CHECK(scalar(c, "SELECT count(*) FROM milestone WHERE kind='studio_films' AND value=1 AND company_id<>" + kPlayer + " AND EXISTS(SELECT 1 FROM project p JOIN movie m ON m.project_id=p.id JOIN historical_release h ON h.movie_id=m.id "
                        "WHERE p.lead_company_id=milestone.company_id);") == 0,
              "studios with a past are not beginners");
        const pc::QueryPage page = query(svc, "milestones", 0, "mine");
        CHECK(!page.rows.empty() && int_of(page.rows[0], "is_mine") == 1, "on the page");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool md014_read_models(std::string& why)
    {
        const Saved* s = saved_studio(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "md014", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        // A rival books a showcase of its own secret projects.
        const std::int64_t rival = scalar(c, "SELECT p.lead_company_id FROM project p JOIN project_plan pl ON pl.project_id=p.id JOIN company co ON co.id=p.lead_company_id AND co.status='active' WHERE p.lead_company_id<>" + kPlayer +
                                                 " AND pl.announced_at IS NULL AND p.stage IN('development','preproduction','shooting') AND NOT EXISTS(SELECT 1 FROM showcase s WHERE s.company_id=co.id AND s.status='planned') GROUP BY p.lead_company_id ORDER BY count(*) DESC,p.lead_company_id LIMIT 1;");
        CHECK(rival > 0, "a rival with a secret");
        ac::ShowcaseOptions theirs;
        std::string e;
        CHECK(ac::showcase_options(c, rival, state_of(*svc).current_minute, theirs, &e) && !theirs.items.empty(), "their options: " + e);
        const ac::ShowcaseOption* reveal = nullptr;
        for (const auto& x : theirs.items) reveal = reveal == nullptr && x.kind == "reveal" ? &x : reveal;
        CHECK(reveal != nullptr, "something to reveal");
        ac::StudioArgs a;
        a.title = "Rival Night";
        a.scale = "stream";
        a.release_at = today(*svc) + 30 * kDay;
        a.items = {{"reveal", reveal->id}};
        CHECK(svc->with_studio_context("test.money", [&](ac::StudioContext& ctx) {
                      pc::LedgerPosting p;
                      p.company_id = rival;
                      p.currency_code = theirs.currency;
                      p.source_key = "test:rival";
                      p.business_group = "test";
                      p.memo = "Test capital";
                      p.at_minute = ctx.now();
                      p.lines = {{pc::kAccountCash, theirs.scales[0].cost_minor, 0}, {pc::kAccountEquity, 0, theirs.scales[0].cost_minor}};
                      std::string x;
                      return pc::post_entry(ctx.conn(), p, nullptr, &x) ? ac::OpResult::success(0) : ac::OpResult::error("failed", x);
                  }).ok,
              "money");
        const ac::OpResult booked = svc->apply_studio_as(rival, ac::StudioAction::PlanShowcase, a);
        CHECK(booked.ok, "their show: " + booked.message);
        CHECK(plan_show(*svc, "Lantern Night", "theatre", today(*svc) + 40 * kDay, {{"reveal", s->next}, {"film_plan", s->plan}}).ok, "our show");
        REQUIRE(release_at_home(*svc, s->project, friday_after(*svc, 16), why));
        const pc::QueryPage shows = query(*svc, "showcases", 0, "planned");
        CHECK(shows.rows.size() >= 2U, "both are public");
        for (const auto& row : shows.rows)
        {
            const bool mine = int_of(row, "is_mine") == 1;
            CHECK((field(row, "cost_minor")->kind == pc::QueryValue::Kind::Int) == mine && (field(row, "films")->kind == pc::QueryValue::Kind::Int) == mine, "cost and line-up are not");
            CHECK(query(*svc, "showcase_items", int_of(row, "id")).rows.empty() != mine, "nor what they will show");
        }
        bool ours = false;
        for (const auto& row : query(*svc, "events").rows)
        {
            const std::string kind = text_of(row, "kind");
            CHECK(kind != "media.daily", "the desk is nothing to wait for");
            ours = ours || (kind == "media.showcase" && text_of(row, "detail").find("Lantern Night") != std::string::npos);
        }
        CHECK(ours, "a showcase is");
        REQUIRE(advance_days(*svc, 45, why));
        CHECK(query(*svc, "showcase_items", booked.entity_id).rows.size() == 1U, "after the show everybody has seen it");
        for (const auto& row : query(*svc, "showcase_items", booked.entity_id).rows) CHECK(text_of(row, "title") == reveal->title, "their film");
        // Filters of the news.
        CHECK(!query(*svc, "news").rows.empty() && !query(*svc, "news", 0, "mine").rows.empty() && !query(*svc, "news", 0, "official").rows.empty() && !query(*svc, "news", 0, "box_office").rows.empty(), "news");
        for (const auto& row : query(*svc, "news", 0, "mine").rows) CHECK(int_of(row, "is_mine") == 1, "ours");
        for (const auto& row : query(*svc, "news", 0, "rumour").rows) CHECK(text_of(row, "reliability") == "rumour" && int_of(row, "rumour_id") > 0, "rumours");
        for (const auto& row : query(*svc, "news", s->movie, "movie").rows) CHECK(int_of(row, "movie_id") == s->movie, "one film");
        CHECK(!query(*svc, "news", s->movie, "movie").rows.empty(), "of ours");
        const std::int64_t reviewed = scalar(c, "SELECT movie_id FROM press_review LIMIT 1;");
        CHECK(reviewed > 0 && query(*svc, "movie_reviews", reviewed).rows.size() >= 4U, "reviews");
        CHECK(int_of(query(*svc, "movie_profile", reviewed).rows.at(0), "reviews") >= 4, "and on the film's page");
        CHECK(!query(*svc, "records").rows.empty() && query(*svc, "records").rows.size() <= query(*svc, "records", 0, "history").rows.size(), "records");
        for (const auto& row : query(*svc, "rumours").rows) CHECK((int_of(row, "can_deny") == 1) == (int_of(row, "is_mine") == 1 && text_of(row, "status") == "open" && field(row, "denied_at")->kind == pc::QueryValue::Kind::Null), "who may answer");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool md015_determinism(std::string& why)
    {
        const Saved* s = saved_studio(why);
        if (s == nullptr) return false;
        std::vector<std::uint64_t> prints;
        for (int variant = 0; variant < 3; ++variant)
        {
            const std::string name = "md015_" + n(variant);
            std::int64_t target = 0;
            {
                auto svc = fork(*s, name, why);
                if (!svc) return false;
                CHECK(plan_show(*svc, "Lantern Night", "theatre", today(*svc) + 30 * kDay, {{"reveal", s->next}, {"film_plan", s->plan}, {"trailer", s->project}}).ok, "show");
                REQUIRE(release_at_home(*svc, s->project, friday_after(*svc, 45), why));
                target = today(*svc) + 95 * kDay;
                if (variant == 0)
                {
                    while (state_of(*svc).current_minute < target) REQUIRE(advance_to(*svc, std::min(target, state_of(*svc).current_minute + kDay), why));
                }
                else REQUIRE(advance_to(*svc, variant == 1 ? target : target - 50 * kDay + 700, why));
                if (variant != 2) prints.push_back(fingerprint_of(*svc));
            }
            if (variant == 2)
            {
                ac::CareerService svc(g_test_dir / name);
                std::string e;
                CHECK(svc.open_career(s->uuid, &e), "reopen: " + e);
                REQUIRE(advance_to(svc, target, why));
                prints.push_back(fingerprint_of(svc));
            }
        }
        CHECK(prints[0] != 0ULL && prints[0] == prints[1], "daily steps and one jump end in the same world");
        CHECK(prints[0] == prints[2], "save, close and reopen changes nothing");
        return true;
    }

    bool npc_world(std::string& why, const std::string& name, std::uint32_t seed)
    {
        ac::CareerService svc(fresh_dir(name));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established, seed), why));
        SqliteConnection& c = svc.writer();
        const auto t0 = std::chrono::steady_clock::now();
        for (int month = 0; month < 42; ++month)
        {
            REQUIRE(advance_days(svc, 30, why));
            if (month % 6 == 5) REQUIRE(check_media(c, why));
        }
        const double ms = elapsed_ms(t0);
        REQUIRE(check_all(c, why));
        const auto say_counts = [&](const char* label, const std::string& sql) { std::printf("       %s: %s\n", label, text_scalar(c, sql).c_str()); };
        std::printf("       42 months in %.0f ms: %lld stories, %lld on the front page\n", ms, (long long)news(c, "1"), (long long)news(c, "weight>=35"));
        say_counts("topics", "SELECT group_concat(topic||' '||k,', ') FROM (SELECT topic,count(*) AS k FROM news_item GROUP BY topic ORDER BY k DESC);");
        say_counts("rumours", "SELECT group_concat(claim||' '||basis||' '||status||' '||k,', ') FROM (SELECT claim,basis,status,count(*) AS k FROM rumour GROUP BY claim,basis,status);");
        say_counts("showcases", "SELECT group_concat(scale||' '||status||' '||k||' (reception '||COALESCE(r,'-')||', viewers '||COALESCE(v,'-')||')',', ') FROM (SELECT scale,status,count(*) AS k,avg(reception)/100 AS r,CAST(avg(viewers) AS INTEGER) AS v FROM showcase GROUP BY scale,status);");
        say_counts("items", "SELECT group_concat(kind||' '||outcome||' '||k||' '||COALESCE(r,'-'),', ') FROM (SELECT kind,outcome,count(*) AS k,CAST(avg(reaction) AS INTEGER) AS r FROM showcase_item GROUP BY kind,outcome);");
        say_counts("dropped", "SELECT group_concat(DISTINCT note) FROM showcase_item WHERE outcome='dropped';");
        say_counts("reviews", "SELECT 'avg '||CAST(avg(a) AS INTEGER)||' from '||min(a)||' to '||max(a)||' for '||count(*)||' films' FROM (SELECT CAST(avg(score) AS INTEGER) AS a FROM press_review GROUP BY movie_id);");
        say_counts("records", "SELECT group_concat(kind||' '||k,', ') FROM (SELECT kind,count(*) AS k FROM industry_record WHERE previous_id IS NOT NULL GROUP BY kind);");
        say_counts("milestones", "SELECT group_concat(kind||' '||k,', ') FROM (SELECT kind,count(*) AS k FROM milestone GROUP BY kind);");
        say_counts("latest", "SELECT group_concat(headline,' / ') FROM (SELECT headline FROM news_item WHERE weight>=60 ORDER BY id DESC LIMIT 6);");
        const std::int64_t stories = news(c, "1"), rumours = scalar(c, "SELECT count(*) FROM rumour;"), confirmed = scalar(c, "SELECT count(*) FROM rumour WHERE status='confirmed';"), closed = scalar(c, "SELECT count(*) FROM rumour WHERE status<>'open';");
        CHECK(stories > 1'500 && news(c, "weight>=35") < stories, "a lively press");
        for (const char* topic : {"project", "trailer", "release", "box_office", "reviews", "awards", "deal", "showcase", "milestone", "record", "talk", "rumour"}) CHECK(news(c, std::string("topic='") + topic + "'") > 0, std::string("topic ") + topic);
        // A signing is news when the film is public and the name is known. That is rare, but never missed.
        const std::int64_t unreported = scalar(c, "SELECT count(*) FROM talent_contract k JOIN project p ON p.id=k.project_id JOIN project_plan pl ON pl.project_id=p.id JOIN project_role ro ON ro.id=k.project_role_id "
                                                  "JOIN company co ON co.id=p.lead_company_id WHERE k.status<>'terminated' AND ro.role_kind IN('director','lead_actor') "
                                                  "AND min(COALESCE(pl.announced_at,pl.greenlit_at),COALESCE(pl.greenlit_at,pl.announced_at))<=k.signed_at "
                                                  "AND (SELECT x.rating FROM person_popularity x WHERE x.person_id=k.person_id AND x.market_id=co.home_market_id AND x.at_minute<=k.signed_at ORDER BY x.at_minute DESC LIMIT 1)>=" +
                                                      n(ac::kRumourMinPopularity) + " AND NOT EXISTS(SELECT 1 FROM news_item w WHERE w.topic='casting' AND w.project_id=p.id AND w.person_id=k.person_id);");
        CHECK(unreported == 0, "every signing worth a story has one: " + n(unreported));
        CHECK(rumours > 60 && confirmed * 100 > closed * 15 && confirmed * 100 < closed * 85, "some rumours are true and some are not: " + n(confirmed) + " of " + n(closed));
        CHECK(scalar(c, "SELECT count(*) FROM showcase WHERE status='held';") >= 3 && scalar(c, "SELECT count(*) FROM showcase_item WHERE outcome='shown';") > scalar(c, "SELECT count(*) FROM showcase_item WHERE outcome='dropped';"), "rivals hold showcases");
        CHECK(scalar(c, "SELECT count(*) FROM rumour WHERE denied_at IS NOT NULL;") > 0, "and answer rumours");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT 1 FROM press_review GROUP BY movie_id HAVING count(*)<4);") == 0, "every reviewed film has its critics");
        CHECK(scalar(c, "SELECT count(*) FROM release_run r WHERE r.kind='original' AND r.status='completed' AND NOT EXISTS(SELECT 1 FROM press_review v WHERE v.movie_id=r.movie_id);") == 0, "every new film was reviewed");
        // Hopes stay in a sensible range with all this going on.
        const std::int64_t hopes = scalar(c, "SELECT CAST(avg(anticipation) AS INTEGER) FROM release_market m JOIN release_run r ON r.id=m.run_id WHERE r.kind='original' AND r.status='completed';");
        std::printf("       hopes for films at their opening: %lld\n", (long long)hopes);
        CHECK(hopes > 1'500 && hopes < 8'000, "neither everything nor nothing is awaited: " + n(hopes));
        return true;
    }
    bool md016_npc_world(std::string& why) { return npc_world(why, "md016", 4242U); }
    bool md017_npc_world_two(std::string& why) { return npc_world(why, "md017", 77U); }

    // ------------------------------------------------------------------ runner

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)(std::string&);
    };

    const TestCase kTests[] = {
        {"MD-001", "no news on the first day; the same critics for the same seed; reopening adds nothing", md001_bootstrap},
        {"MD-002", "rules for reviews, stages, attention and rest", md002_rules},
        {"MD-003", "a schema 12 save upgrades with everything kept", md003_upgrade},
        {"MD-004", "every story comes from a record, once, and secrets stay out", md004_facts},
        {"MD-005", "critics write before the opening and move the hopes for a film", md005_reviews},
        {"MD-006", "rumours are settled by public facts; denials have a price", md006_rumours},
        {"MD-007", "a year of rumours gives no secret away", md007_secrets},
        {"MD-008", "weekly talk: fresh news travels, silence cools", md008_talk},
        {"MD-009", "planning a showcase: checks, payment, calling it off, refusals", md009_planning},
        {"MD-010", "a showcase is held once, through the ordinary rules, and only read again", md010_showcase},
        {"MD-011", "surprise, spoiled secrets and tired audiences", md011_surprise},
        {"MD-012", "records fall and are kept", md012_records},
        {"MD-013", "the first film of a new studio", md013_first_steps},
        {"MD-014", "read models and what rivals keep to themselves", md014_read_models},
        {"MD-015", "daily steps, one jump and reopen give the same world", md015_determinism},
        {"MD-016", "three and a half years of news from rival studios", md016_npc_world},
        {"MD-017", "and in a second world", md017_npc_world_two},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_media_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
    if (argc > 1 && argv[1][0] != '\0') g_test_dir = plat::path_from_utf8(argv[1]);
    if (argc > 2) g_only = argv[2];
    fs::remove_all(g_test_dir, ec);
    fs::create_directories(g_test_dir, ec);

    int failures = 0;
    int ran = 0;
    for (const TestCase& t : kTests)
    {
        // The filter may name several ids, e.g. "MD-001,MD-002".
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
    std::printf("\n%d/%d media tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
