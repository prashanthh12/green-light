// T6.5 re-releases and legacy (RR-001 ..): separate runs whose figures never
// mix, lifetime totals that are always the sum of the runs, reasons that add up
// to the interest, new editions, marathons, proposals from distributors, and NPC
// studios using the same commands.
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally an id filter as argv[2].

#include "../../src/application/career/ancillary_rights.h"
#include "../../src/application/career/awards.h"
#include "../../src/application/career/career_service.h"
#include "../../src/application/career/dubbing.h"
#include "../../src/application/career/career_world_builder.h"
#include "../../src/application/career/franchises.h"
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


    /** Rules that must hold for returns at every committed boundary. */
    bool check_returns(SqliteConnection& c, std::string& why)
    {
        CHECK(scalar(c, "SELECT count(*) FROM release_run WHERE kind='re_release' AND (verdict IS NOT NULL OR print_rating IS NULL);") == 0, "a return is not judged and has a print");
        CHECK(scalar(c, "SELECT count(*) FROM film_result f JOIN release_run r ON r.id=f.run_id WHERE r.kind<>'original';") == 0, "only first runs have a public result");
        CHECK(scalar(c, "SELECT count(*) FROM reputation_history h JOIN release_run r ON r.id=h.run_id WHERE r.kind<>'original';") == 0, "a return moves no reputation");
        CHECK(scalar(c, "SELECT count(*) FROM release_run r WHERE r.kind='re_release' AND r.status<>'cancelled' AND NOT EXISTS(SELECT 1 FROM historical_release h WHERE h.movie_id=r.movie_id AND h.released_at<r.release_at) "
                        "AND NOT EXISTS(SELECT 1 FROM release_run o WHERE o.movie_id=r.movie_id AND o.kind='original' AND o.status='completed' AND o.ended_at<=r.planned_at);") == 0,
              "a film returns after its first run");
        CHECK(scalar(c, "SELECT count(*) FROM release_market rm JOIN release_run r ON r.id=rm.run_id WHERE (r.kind='original' AND rm.interest_bp<>10000) OR (r.kind='re_release' AND rm.interest_bp<>"
                        "(SELECT COALESCE(sum(x.interest_bp),-1) FROM rerelease_reason x WHERE x.run_id=r.id AND x.market_id=rm.market_id));") == 0,
              "the reasons add up to the interest");
        CHECK(scalar(c, "SELECT count(*) FROM release_run r WHERE r.kind='re_release' AND (SELECT count(*) FROM commitment k WHERE k.source_key='rerelease:'||r.id AND "
                        "k.status=CASE r.status WHEN 'planned' THEN 'open' WHEN 'cancelled' THEN 'released' ELSE 'settled' END)<>1;") == 0,
              "money is set aside, spent or freed with the run");
        CHECK(scalar(c, "SELECT count(*) FROM rerelease_proposal p JOIN release_run r ON r.id=p.run_id WHERE r.movie_id<>p.movie_id OR r.producer_id<>p.owner_id OR r.release_at<>p.release_at;") == 0, "an accepted proposal is that run");
        CHECK(scalar(c, "SELECT count(*) FROM rerelease_proposal p WHERE p.status='open' AND NOT EXISTS(SELECT 1 FROM scheduled_event e WHERE e.kind='legacy.proposal_lapse' AND e.subject_id=p.id AND e.state='pending');") == 0,
              "open proposals end some day");
        CHECK(scalar(c, "SELECT count(*) FROM edition_job j WHERE j.state='active' AND NOT EXISTS(SELECT 1 FROM scheduled_event e WHERE e.kind='legacy.edition_due' AND e.subject_id=j.id AND e.state='pending');") == 0,
              "work in progress will be finished");
        CHECK(scalar(c, "SELECT count(*) FROM edition_job j WHERE j.ordered_at>=(SELECT detail_from FROM archive_rule) AND j.cost_minor<>(SELECT COALESCE(sum(l.debit_minor),0) FROM journal_entry e JOIN journal_line l ON l.entry_id=e.id JOIN account a ON a.id=l.account_id "
                        "WHERE e.source_key='edition:'||j.id AND a.code='5650');") == 0,
              "editions are paid once");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT 1 FROM release_run WHERE marathon_id IS NOT NULL GROUP BY marathon_id HAVING count(DISTINCT release_at)<>1 OR count(*)<2);") == 0, "films of a marathon open together");
        return true;
    }
    bool check_all(SqliteConnection& c, std::string& why) { return check_release_invariants(c, why) && check_returns(c, why); }

    // =====================================================================
    // Helpers for returns
    // =====================================================================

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

    /** Old films of other studios stay on the shelf, so a case controls every return. */
    bool quiet_archives(SqliteConnection& c, std::string& why)
    {
        CHECK(c.execute(("UPDATE project SET stage='cancelled' WHERE origin='generated_history' AND stage='catalogue' AND lead_company_id<>" + kPlayer + ";").c_str()), "quiet archives: " + c.last_error());
        return true;
    }

    bool look(ac::CareerService& svc, const ac::ReturnRequest& r, ac::RereleaseOutlook& o, std::string& why)
    {
        std::string e;
        CHECK(ac::rerelease_outlook(svc.writer(), player_of(svc), r, state_of(svc).current_minute, o, &e), "outlook: " + e);
        for (const auto& m : o.markets)
        {
            std::int64_t sum = 0;
            for (const auto& x : m.reasons) sum += x.interest_bp;
            CHECK(sum == m.interest_bp && m.interest_bp >= ac::kInterestMin && m.interest_bp <= ac::kInterestMax, "reasons add up in " + m.name + ": " + n(sum) + " and " + n(m.interest_bp));
        }
        return true;
    }
    ac::ReturnRequest request(std::int64_t movie, std::int64_t at, std::int64_t version = 0, std::vector<std::int64_t> marathon = {})
    {
        ac::ReturnRequest r;
        r.movie_id = movie;
        r.version_id = version;
        r.release_at = at;
        r.marathon = std::move(marathon);
        return r;
    }
    const ac::RereleaseOutlook::Market* market_in(const ac::RereleaseOutlook& o, std::int64_t market)
    {
        for (const auto& m : o.markets)
        {
            if (m.market_id == market) return &m;
        }
        return nullptr;
    }
    std::int64_t reason_in(const ac::RereleaseOutlook::Market& m, const std::string& code)
    {
        for (const auto& r : m.reasons)
        {
            if (r.code == code) return r.interest_bp;
        }
        return 0;
    }
    std::int64_t partner_in(const ac::RereleaseOutlook::Market& m)
    {
        for (const auto& d : m.distributors)
        {
            if (d.accepts) return d.id;
        }
        return 0;
    }

    ac::RereleaseOutlook::Distributor partner_named(const ac::RereleaseOutlook::Market& m, std::int64_t id)
    {
        for (const auto& d : m.distributors)
        {
            if (d.id == id) return d;
        }
        return {};
    }

    bool everyone_talks(ac::CareerService& svc, std::int64_t movie, std::string& why)
    {
        SqliteConnection& c = svc.writer();
        CHECK(c.execute(("INSERT INTO viral_moment(movie_id,at_minute,strength,cause,rule_version_id) VALUES(" + n(movie) + "," + n(state_of(svc).current_minute) + ",2000,'A scene from the film is shared everywhere.',24);").c_str()), c.last_error());
        return true;
    }

    ac::CommandResult plan_return(ac::CareerService& svc, std::int64_t movie, std::int64_t at, const std::vector<std::pair<std::int64_t, std::int64_t>>& where, std::int64_t version = 0)
    {
        ac::StudioArgs a;
        a.movie_id = movie;
        a.version_id = version;
        a.release_at = at;
        a.assignments = where;
        return studio(svc, ac::StudioAction::PlanRerelease, a);
    }
    ac::CommandResult order_edition(ac::CareerService& svc, std::int64_t movie, const std::string& edition, const std::string& language = "")
    {
        ac::StudioArgs a;
        a.movie_id = movie;
        a.edition = edition;
        if (!language.empty()) a.languages = {language};
        return studio(svc, ac::StudioAction::OrderEdition, a);
    }
    ac::CommandResult answer(ac::CareerService& svc, ac::StudioAction action, std::int64_t proposal)
    {
        ac::StudioArgs a;
        a.proposal_id = proposal;
        return studio(svc, action, a);
    }

    std::int64_t cash_of(ac::CareerService& svc, std::int64_t company)
    {
        std::int64_t cash = 0;
        pc::cash_balance(svc.writer(), company, text_scalar(svc.writer(), "SELECT operating_currency FROM company WHERE id=" + n(company) + ";"), cash, nullptr);
        return cash;
    }
    std::int64_t project_of(SqliteConnection& c, std::int64_t movie) { return scalar(c, "SELECT project_id FROM movie WHERE id=" + n(movie) + ";"); }
    std::int64_t home_market_of(SqliteConnection& c, std::int64_t movie) { return scalar(c, "SELECT market_id FROM historical_release WHERE movie_id=" + n(movie) + ";"); }
    std::string home_code(SqliteConnection& c) { return "h.market_id=(SELECT home_market_id FROM company WHERE id=" + kPlayer + ")"; }
    std::int64_t lifetime(SqliteConnection& c, std::int64_t movie) { return scalar(c, "SELECT COALESCE(sum(admissions),0) FROM movie_market_run WHERE movie_id=" + n(movie) + ";"); }
    std::int64_t free_cash(ac::CareerService& svc)
    {
        std::int64_t cash = 0;
        pc::available_cash(svc.writer(), player_of(svc), text_scalar(svc.writer(), "SELECT operating_currency FROM company WHERE id=" + kPlayer + ";"), cash, nullptr);
        return cash;
    }

    /** Everything a finished run is: its rows, tickets, settlements, result and reputation. */
    std::string run_digest(SqliteConnection& c, std::int64_t run)
    {
        const std::string id = n(run);
        return text_scalar(c, "SELECT (SELECT group_concat(status||'/'||release_at||'/'||COALESCE(ended_at,'')||'/'||producer_receipts_minor||'/'||costs_minor||'/'||COALESCE(verdict,'')) FROM release_run WHERE id=" + id +
                                  ")||'|'||(SELECT group_concat(market_id||':'||status||':'||admissions_total||':'||gross_total_minor||':'||COALESCE(wom,'')||':'||awareness) FROM release_market WHERE run_id=" + id +
                                  ")||'|'||(SELECT count(*)||':'||sum(sold)||':'||sum(gross_minor)||':'||sum(admissions) FROM show_day WHERE run_id=" + id +
                                  ")||'|'||(SELECT count(*)||':'||sum(gross_minor)||':'||sum(producer_home_minor) FROM settlement s JOIN distribution_contract k ON k.id=s.contract_id WHERE k.run_id=" + id +
                                  ")||'|'||(SELECT count(*)||':'||sum(gross_minor)||':'||sum(admissions)||':'||sum(audience_score)||':'||sum(total_admissions) FROM film_result WHERE run_id=" + id +
                                  ")||'|'||(SELECT count(*)||':'||sum(after_rating) FROM reputation_history WHERE run_id=" + id + ");");
    }

    struct Saved
    {
        fs::path root;
        std::string uuid;
        std::int64_t project = 0, movie = 0, run = 0; // "Copper Comet": adventure, its first run at home is over
        std::int64_t old = 0;                         // a film before the career, at least 21 years old, from the player's home market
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

    /** One MVP career with a film whose first run is over, made once per process and copied by the cases that need it. */
    std::unique_ptr<Saved> g_saved;
    const Saved* saved_return(std::string& why)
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
            s->old = adopt(c, home_code(c) + " AND " + years_ago(svc, 21, 60));
            CHECK(s->old > 0, "an old film to adopt");
            REQUIRE(quiet_archives(c, why));
            s->project = create_project(svc, "Copper Comet", "adventure", "mid", why);
            CHECK(s->project != 0, "project: " + why);
            REQUIRE(staff_core(svc, s->project, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
            REQUIRE(produce(svc, s->project, why));
            s->movie = movie_of(c, s->project);
            REQUIRE(release_at_home(svc, s->project, friday_after(svc, 21), why));
            s->run = run_of(c, s->project);
            REQUIRE(advance_until(svc, [&] { return run_status(c, s->run) == "completed"; }, 200, why));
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

    bool rr001_bootstrap(std::string& why)
    {
        CHECK(pc::latest_career_schema_version() == 30, "migration 030 is the latest");
        const fs::path root = fresh_dir("rr001");
        std::string uuid;
        std::uint64_t print = 0;
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
            uuid = svc.open_uuid();
            SqliteConnection& c = svc.writer();
            CHECK(text_scalar(c, "SELECT version||'/'||status FROM rule_version WHERE id=24;") == "t6-rereleases-1/provisional", "rules registered as provisional");
            CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE kind='legacy.monthly' AND state='pending';") == 1, "one monthly look at old films");
            CHECK(scalar(c, "SELECT count(*) FROM release_run;") == 0 && scalar(c, "SELECT count(*) FROM rerelease_proposal;") == 0 && scalar(c, "SELECT count(*) FROM edition_job;") == 0, "nothing returns on the first day");
            CHECK(scalar(c, "SELECT count(*) FROM movie_market_run;") == scalar(c, "SELECT count(*) FROM historical_release;"), "every old film has its first run on record");
            REQUIRE(check_all(c, why));
            print = fingerprint_of(svc);
        }
        ac::CareerService again(root);
        std::string e;
        CHECK(again.open_career(uuid, &e), "reopen: " + e);
        CHECK(fingerprint_of(again) == print, "reopening adds nothing");
        return true;
    }

    bool rr002_rules(std::string& why)
    {
        CHECK(ac::liking_bp(4'500) == 0 && ac::liking_bp(8'500) == 10'000 && ac::liking_bp(6'500) == 5'000 && ac::liking_bp(0) == 0 && ac::liking_bp(10'000) == 10'000, "how warmly a film is remembered");
        CHECK(ac::print_rating_after(0) == 6'500 && ac::print_rating_after(10) == 6'500 && ac::print_rating_after(20) == 5'500 && ac::print_rating_after(90) == 3'500, "prints fade from their tenth year");
        const std::int64_t friday = cal::minute_from_date({2027, 1U, 1U});
        CHECK(cal::weekday_from_minute(friday) == ac::kWeekdayFriday, "a Friday");
        CHECK(ac::return_novelty_bp(friday, friday) == 10'000 && ac::return_novelty_bp(friday, friday + 7 * kDay) == 10'000 - ac::kReturnDecayBp, "curiosity falls by the same share every week");
        for (int d = 1; d < 60; ++d) CHECK(ac::return_novelty_bp(friday, friday + d * kDay) < ac::return_novelty_bp(friday, friday + (d - 1) * kDay), "day by day");
        CHECK(ac::return_push_awareness(6'000) == ac::release_push_awareness(6'000) / 2 && ac::return_min_share_bp(6'000) == ac::distributor_min_share_bp(6'000) / 5, "partners do and expect less than for a premiere");
        for (ac::EditionKind k : ac::kAllEditions)
        {
            ac::EditionKind back = ac::EditionKind::Dub;
            CHECK(ac::parse_edition(ac::edition_code(k), back) && back == k, "names of editions");
        }
        ac::EditionKind none = ac::EditionKind::Dub;
        CHECK(!ac::parse_edition("colourised", none), "an unknown edition");
        const std::int64_t now = friday - 30 * kDay + 600;
        CHECK(ac::check_opening_day(friday, now).ok && !ac::check_opening_day(friday + kDay, now).ok && !ac::check_opening_day(friday + 60, now).ok && !ac::check_opening_day(friday, friday - 13 * kDay).ok &&
                  !ac::check_opening_day(friday + 371 * kDay, now).ok,
              "Fridays two weeks to a year ahead");
        CHECK(ac::kInterestMax < 10'000, "no return draws like a new film");
        return true;
    }

    /** Copies a career into a file with the schema 11 (franchises) tables, without returns. */
    bool downgrade_to_11(const fs::path& from, const fs::path& to, std::string& why)
    {
        std::string e;
        SqliteConnection c;
        CHECK(c.open(plat::utf8_from_path(to)), "open target");
        persistence::sqlite::apply_sqlite_configuration(c, persistence::sqlite::SqliteDatabaseConfig::delete_full(), nullptr, &e);
        std::vector<pc::Migration> t63(pc::career_migrations().begin(), pc::career_migrations().begin() + 11);
        CHECK(pc::migrate_career_database(c, t63, std::string(), nullptr, &e), "migrate to 11: " + e);
        std::string path = plat::utf8_from_path(from);
        for (std::size_t i = path.find('\''); i != std::string::npos; i = path.find('\'', i + 2)) path.insert(i, "'");
        REQUIRE(older_saves::remove_crew_from<SqliteConnection>(path, &why));
        CHECK(c.execute("PRAGMA foreign_keys=OFF;") && c.execute(("ATTACH '" + path + "' AS src;").c_str()), "attach: " + c.last_error());
        CHECK(scalar(c, older_saves::kOpenedReturns) == 0, "no return has opened its bookings yet");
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
            CHECK(c.execute(("DELETE FROM main." + t + ";").c_str()) &&
                      c.execute(("INSERT INTO main." + t + "(" + cols + ") SELECT " + older_saves::without_mega(cols) + " FROM src." + t + older_saves::without_returns(t, t == "account" ? "code<>'5650'" : "") + ";").c_str()),
                  "copy " + t + ": " + c.last_error());
        }
        for (const std::string& sql : triggers) CHECK(c.execute(sql.c_str()), "trigger: " + c.last_error());
        CHECK(c.execute("COMMIT;"), "commit: " + c.last_error());
        CHECK(scalar(c, "SELECT count(*) FROM pragma_foreign_key_check;") == 0, "the schema 11 save is consistent: " + text_scalar(c, "SELECT group_concat(DISTINCT \"table\"||'>'||parent) FROM pragma_foreign_key_check;"));
        CHECK(scalar(c, "PRAGMA user_version;") == 11, "schema 11 file");
        return true;
    }

    bool rr003_upgrade(std::string& why)
    {
        const Saved* s = saved_return(why);
        if (s == nullptr) return false;
        const fs::path root = fresh_dir("rr003");
        fs::create_directories(root / s->uuid);
        REQUIRE(downgrade_to_11(s->root / s->uuid / "career.sqlite3", root / s->uuid / "career.sqlite3", why));
        const std::string digest =
            "SELECT (SELECT group_concat(id||status||kind||producer_receipts_minor||COALESCE(verdict,''),'|') FROM (SELECT * FROM release_run ORDER BY id))||'/'||(SELECT count(*)||':'||sum(admissions_total)||':'||sum(gross_total_minor) "
            "FROM release_market)||'/'||(SELECT group_concat(id||format||method||COALESCE(presentation,''),'|') FROM (SELECT * FROM movie_version ORDER BY id))||'/'||(SELECT count(*)||':'||sum(awareness)||':'||sum(anticipation) FROM audience_snapshot)||'/'||"
            "(SELECT count(*)||':'||sum(debit_minor) FROM " + std::string(older_saves::kLines) + ");";
        std::string before, first;
        {
            SqliteConnection c;
            CHECK(c.open(plat::utf8_from_path(root / s->uuid / "career.sqlite3")), "open schema 11");
            CHECK(scalar(c, "SELECT count(*) FROM sqlite_master WHERE name='rerelease_proposal';") == 0, "no returns in the older game");
            before = text_scalar(c, digest);
            CHECK(!before.empty(), "digest");
            first = run_digest(c, s->run);
        }
        ac::CareerService svc(root);
        std::string e;
        CHECK(svc.open_career(s->uuid, &e), "open older save: " + e);
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "PRAGMA user_version;") == 30, "upgraded to schema 30");
        CHECK(text_scalar(c, digest) == before && run_digest(c, s->run) == first && !first.empty(), "every run, version, snapshot and entry is as it was");
        CHECK(scalar(c, "SELECT count(*) FROM release_run WHERE kind<>'original' OR marathon_id IS NOT NULL;") == 0 && scalar(c, "SELECT count(*) FROM release_market WHERE interest_bp<>10000;") == 0, "all of them first runs");
        CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE kind='legacy.monthly' AND state='pending';") == 1, "old films are looked at from now on");
        REQUIRE(check_all(c, why));
        const std::int64_t at = friday_after(svc, 40), home = home_market(svc);
        ac::RereleaseOutlook o;
        REQUIRE(look(svc, request(s->old, at), o, why));
        CHECK(o.problem.empty(), o.problem);
        const auto* m = market_in(o, home);
        CHECK(m != nullptr && m->problem.empty(), "home is open");
        const std::int64_t d = partner_in(*m) > 0 ? partner_in(*m) : 0;
        CHECK(d > 0, "a partner");
        const ac::CommandResult r = plan_return(svc, s->old, at, {{home, d}});
        CHECK(r.ok, "and can return: " + r.error);
        REQUIRE(advance_days(svc, 60, why));
        REQUIRE(check_all(c, why));
        return true;
    }

    bool rr004_interest(std::string& why)
    {
        ac::CareerService svc(fresh_dir("rr004"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t now = state_of(svc).current_minute;
        // A film whose 20th anniversary comes in the second half of the year.
        const std::int64_t movie = adopt(c, home_code(c) + " AND h.released_at BETWEEN " + n(cal::add_months(now, -280)) + " AND " + n(cal::add_months(now, -200)));
        CHECK(movie > 0 && c.execute(("UPDATE historical_release SET released_at=" + n(cal::start_of_day(cal::add_months(now + 250 * kDay, -240))) + " WHERE movie_id=" + n(movie) + ";").c_str()), "a film with an anniversary: " + c.last_error());
        const std::int64_t opened = scalar(c, "SELECT released_at FROM historical_release WHERE movie_id=" + n(movie) + ";"), home = home_market(svc);
        const std::int64_t party = cal::add_months(opened, 240);
        std::int64_t day = cal::start_of_day(party);
        while (cal::weekday_from_minute(day) != ac::kWeekdayFriday) day -= kDay;
        ac::RereleaseOutlook plain, jubilee;
        REQUIRE(look(svc, request(movie, friday_after(svc, 60)), plain, why));
        REQUIRE(look(svc, request(movie, day), jubilee, why));
        const auto *a = market_in(plain, home), *b = market_in(jubilee, home);
        CHECK(plain.problem.empty() && a != nullptr && b != nullptr && a->shown_before && a->problem.empty(), "it opened at home: " + plain.problem);
        CHECK(reason_in(*a, "anniversary") == 0 && reason_in(*b, "anniversary") > 0 && b->interest_bp >= a->interest_bp + reason_in(*b, "anniversary"), "an anniversary draws people");
        CHECK(reason_in(*a, "nostalgia") > 0 && reason_in(*a, "classic") == ac::kInterestClassic, "and so do memories");
        for (const auto& m : plain.markets)
        {
            if (m.market_id == home) continue;
            CHECK(!m.shown_before && reason_in(m, "nostalgia") == 0 && reason_in(m, "new_here") >= ac::kInterestNewHereMin, "a market that never showed it has no memories");
        }
        // The forecast follows the interest, and nobody is asked twice.
        CHECK(!a->distributors.empty() && b->distributors.front().admissions > a->distributors.front().admissions, "more people are expected");
        CHECK(a->distributors.front().cost_minor > 0 && b->distributors.front().cost_minor >= a->distributors.front().cost_minor && b->distributors.front().earns_minor > a->distributors.front().earns_minor,
              "more people need more prints, up to what fills the market, and bring in more");
        // Everybody talks about it: strong now, forgotten after four months.
        CHECK(c.execute(("INSERT INTO viral_moment(movie_id,at_minute,strength,cause,rule_version_id) VALUES(" + n(movie) + "," + n(now) + ",1800,'A scene from the film is shared everywhere.',24);").c_str()), c.last_error());
        ac::RereleaseOutlook soon, late;
        REQUIRE(look(svc, request(movie, friday_after(svc, 15)), soon, why));
        REQUIRE(look(svc, request(movie, friday_after(svc, 125)), late, why));
        CHECK(reason_in(*market_in(soon, home), "viral") > 1'200 && reason_in(*market_in(soon, home), "viral") < 1'800 && reason_in(*market_in(late, home), "viral") == 0, "talk fades");
        for (const auto& m : soon.markets) CHECK(reason_in(m, "viral") > 0, "everywhere");
        // An award in the last twelve months.
        const std::string cat = "(SELECT id FROM award_category WHERE name='Test Prize')";
        CHECK(c.execute("INSERT INTO award_category(award_event_id,code,name,subject_kind,display_order) VALUES((SELECT min(e.id) FROM award_event e WHERE NOT EXISTS(SELECT 1 FROM award_category x WHERE x.award_event_id=e.id "
                        "AND x.code='jury_prize')),'jury_prize','Test Prize','movie',99);") &&
                  c.execute(("INSERT INTO award_nomination(category_id,movie_id,company_id,jury_score,nominated_at) VALUES(" + cat + "," + n(movie) + "," + kPlayer + ",5000," + n(now) + ");").c_str()) &&
                  c.execute(("INSERT INTO award_result(category_id,nomination_id,final_score,finalized_at,rule_version_id) VALUES(" + cat + ",(SELECT id FROM award_nomination WHERE category_id=" + cat + "),5000," + n(now) + ",19);").c_str()),
              "an award: " + c.last_error());
        ac::RereleaseOutlook won;
        REQUIRE(look(svc, request(movie, friday_after(svc, 15)), won, why));
        CHECK(reason_in(*market_in(won, home), "award") > 0 && market_in(won, home)->interest_bp > market_in(soon, home)->interest_bp, "a prize makes people curious");
        std::string text;
        for (const auto& r : market_in(won, home)->reasons) text += "       " + r.code + " " + n(r.interest_bp) + ": " + r.detail + "\n";
        std::printf("%s", text.c_str());
        // The same film on the same day: fewer people miss it if few of them liked it.
        std::int64_t interest[2] = {0, 0};
        for (const int loved : {0, 1})
        {
            CHECK(c.execute(("UPDATE historical_release SET audience_score=" + n(loved == 1 ? 85 : 35) + " WHERE movie_id=" + n(movie) + ";").c_str()), c.last_error());
            ac::RereleaseOutlook o;
            REQUIRE(look(svc, request(movie, friday_after(svc, 60)), o, why));
            interest[loved] = market_in(o, home)->interest_bp;
        }
        CHECK(interest[0] < interest[1], "a film few people liked is missed less: " + n(interest[0]) + " against " + n(interest[1]));
        // However loved it is: where it has been shown, at most as many people come again as came the first time (t6-ratings-1).
        std::int64_t expected[2] = {0, 0};
        const std::int64_t crowds[2] = {60'000'000, 40'000};
        for (const int small : {0, 1})
        {
            CHECK(c.execute(("UPDATE historical_release SET audience_score=98,admissions=" + n(crowds[small]) + " WHERE movie_id=" + n(movie) + ";").c_str()), c.last_error());
            ac::RereleaseOutlook o;
            REQUIRE(look(svc, request(movie, friday_after(svc, 60)), o, why));
            for (const auto& d : market_in(o, home)->distributors) expected[small] = std::max(expected[small], d.admissions);
            CHECK(market_in(o, home)->interest_bp >= interest[1], "just as curious");
        }
        std::printf("       a loved film: %lld people expected after a first run of %lld, %lld after %lld\n", (long long)expected[0], (long long)crowds[0], (long long)expected[1], (long long)crowds[1]);
        CHECK(expected[0] > 100'000 && expected[0] < crowds[0] && expected[1] <= crowds[1], "a return lives from those who saw it the first time");
        return true;
    }

    bool rr005_planning(std::string& why)
    {
        const Saved* s = saved_return(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "rr005", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t home = home_market(*svc), at = friday_after(*svc, 40);
        ac::RereleaseOutlook o;
        REQUIRE(look(*svc, request(s->old, at), o, why));
        CHECK(o.problem.empty() && o.edition == "original" && o.version_id == 0 && o.weeks == ac::kReturnWeeks, "the old film can return: " + o.problem);
        const auto* m = market_in(o, home);
        const std::int64_t d = partner_in(*m);
        CHECK(d > 0, "somebody shows it");
        std::int64_t abroad = 0;
        for (const auto& x : o.markets)
        {
            if (x.market_id != home && !x.distributors.empty()) abroad = x.market_id;
        }
        const std::int64_t rival = scalar(c, "SELECT mv.id FROM movie mv JOIN project p ON p.id=mv.project_id WHERE p.lead_company_id<>" + kPlayer + " ORDER BY mv.id LIMIT 1;");
        const std::uint64_t print = fingerprint_of(*svc);
        CHECK(code(plan_return(*svc, 999'999, at, {{home, d}})) == "not_found" && code(plan_return(*svc, rival, at, {{home, d}})) == "not_owner", "one's own films");
        CHECK(code(plan_return(*svc, s->old, at, {{home, d}}, 999'999)) == "invalid_command", "a version of the film");
        CHECK(code(plan_return(*svc, s->old, at + kDay, {{home, d}})) == "invalid_command" && code(plan_return(*svc, s->old, at - 35 * kDay, {{home, d}})) == "invalid_command", "a Friday, two weeks ahead");
        CHECK(code(plan_return(*svc, s->old, at, {})) == "invalid_command" && code(plan_return(*svc, s->old, at, {{home, d}, {home, d}})) == "invalid_command", "each market once");
        CHECK(code(plan_return(*svc, s->old, at, {{abroad, d}})) == "invalid_command" && code(plan_return(*svc, s->old, at, {{home, player_of(*svc)}})) == "invalid_command", "a partner who works there");
        CHECK(code(plan_return(*svc, s->movie, at, {{home, d}})) == "invalid_command", "not right after its first run");
        CHECK(fingerprint_of(*svc) == print, "refusals change nothing");

        const std::int64_t cash = cash_of(*svc, player_of(*svc)), before = free_cash(*svc), mails = inbox_count(c, "release.planned");
        const ac::CommandResult r = plan_return(*svc, s->old, at, {{home, d}});
        CHECK(r.ok, "plan: " + r.error);
        const std::int64_t run = r.entity_id;
        CHECK(cash_of(*svc, player_of(*svc)) == cash && free_cash(*svc) == before - partner_named(*m, d).cost_minor, "the money is set aside, not spent");
        CHECK(text_scalar(c, "SELECT kind||'/'||status||'/'||print_rating||'/'||(marathon_id IS NULL) FROM release_run WHERE id=" + n(run) + ";") == "re_release/planned/" + n(o.print_rating) + "/1", "a run of its own");
        CHECK(scalar(c, "SELECT count(*) FROM movie_version WHERE movie_id=" + n(s->old) + " AND method='original';") == 1, "with the version it was first shown in");
        CHECK(scalar(c, "SELECT count(*) FROM rerelease_reason WHERE run_id=" + n(run) + ";") == static_cast<std::int64_t>(m->reasons.size()), "and the reasons on record");
        CHECK(inbox_count(c, "release.planned") == mails + 1, "confirmed by mail");
        CHECK(code(plan_return(*svc, s->old, at + 70 * kDay, {{home, d}})) == "invalid_stage", "one return at a time");
        ac::StudioArgs ads;
        ads.project_id = project_of(c, s->old);
        ads.market_id = home;
        ads.weeks = 2;
        ads.amount_minor = partner_named(*m, d).cost_minor;
        CHECK(studio(*svc, ac::StudioAction::StartCampaign, ads).ok, "an old film can be advertised before it returns");
        ads.project_id = s->project;
        CHECK(code(studio(*svc, ac::StudioAction::StartCampaign, ads)) == "invalid_stage", "a film on the shelf cannot");
        REQUIRE(check_all(c, why));
        ac::StudioArgs a;
        a.project_id = project_of(c, s->old);
        const ac::CommandResult off = studio(*svc, ac::StudioAction::CancelRelease, a);
        CHECK(off.ok, "cancel: " + off.error);
        CHECK(run_status(c, run) == "cancelled" && free_cash(*svc) == before - ads.amount_minor && stage_of(c, a.project_id) == "catalogue", "withdrawn, and the money is free again");
        REQUIRE(check_all(c, why));
        // The best film nobody remembers: some partner says no.
        bool refused = false;
        CHECK(c.execute(("UPDATE company SET reputation=9800 WHERE id=" + n(d) + ";").c_str()), "a proud partner");
        CHECK(c.execute(("UPDATE project SET stage='catalogue',lead_company_id=" + kPlayer + " WHERE id IN(SELECT mv.project_id FROM historical_release h JOIN movie mv ON mv.id=h.movie_id WHERE h.market_id=" + n(home) +
                         " ORDER BY h.audience_score,h.admissions LIMIT 6);").c_str()), "weak films");
        for (std::int64_t i = 0; i < 6 && !refused; ++i)
        {
            const std::int64_t weak = scalar(c, "SELECT h.movie_id FROM historical_release h WHERE h.market_id=" + n(home) + " ORDER BY h.audience_score,h.admissions LIMIT 1 OFFSET " + n(i) + ";");
            const ac::CommandResult no = plan_return(*svc, weak, at, {{home, d}});
            refused = code(no) == "refused" && no.error.find("too few people") != std::string::npos;
        }
        CHECK(refused, "a proud partner turns a weak film down");
        // Too little money.
        ac::CareerService poor(fresh_dir("rr005_poor"));
        REQUIRE(create(poor, setup(dc::WorldSize::Mvp, dc::CapitalTier::Indie), why));
        SqliteConnection& p = poor.writer();
        const std::int64_t film = adopt(p, home_code(p) + " AND " + years_ago(poor, 12, 40));
        const std::int64_t project = create_project(poor, "Dear Money", "drama", "low", why);
        CHECK(film > 0 && project > 0, why);
        const std::int64_t all = free_cash(poor);
        std::string e;
        std::int64_t reserve = 0;
        CHECK(pc::create_commitment(p, player_of(poor), project, "test:reserve", text_scalar(p, "SELECT operating_currency FROM company WHERE id=" + kPlayer + ";"), all - 10, state_of(poor).current_minute, reserve, &e), e);
        ac::RereleaseOutlook q;
        REQUIRE(look(poor, request(film, friday_after(poor, 40)), q, why));
        const std::uint64_t still = fingerprint_of(poor);
        const ac::CommandResult broke = plan_return(poor, film, friday_after(poor, 40), {{home_market(poor), partner_in(*market_in(q, home_market(poor)))}});
        CHECK(code(broke) == "insufficient_funds" && fingerprint_of(poor) == still, "nothing on credit: " + broke.error);
        return true;
    }

    bool rr006_separate_runs(std::string& why)
    {
        const Saved* s = saved_return(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "rr006", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::string first = run_digest(c, s->run);
        const std::int64_t ended = scalar(c, "SELECT ended_at FROM release_run WHERE id=" + n(s->run) + ";"), home = home_market(*svc), seen = lifetime(c, s->movie);
        const std::string verdict = text_scalar(c, "SELECT verdict FROM release_run WHERE id=" + n(s->run) + ";");
        CHECK(!first.empty() && seen > 0 && !verdict.empty(), "the first run is on record");
        ac::RereleaseOutlook soon, later;
        REQUIRE(look(*svc, request(s->movie, friday_after(*svc, 30)), soon, why));
        CHECK(market_in(soon, home)->problem.find("can return there from") != std::string::npos, "cinemas need a rest: " + market_in(soon, home)->problem);
        std::int64_t at = cal::start_of_day(ended) + (ac::kRestDays + 10) * kDay;
        while (cal::weekday_from_minute(at) != ac::kWeekdayFriday) at += kDay;
        REQUIRE(look(*svc, request(s->movie, at), later, why));
        const auto* m = market_in(later, home);
        CHECK(m->problem.empty() && reason_in(*m, "too_soon") < 0 && m->shown_before, "possible after half a year, and it feels recent");
        REQUIRE(advance_to(*svc, at - 60 * kDay, why));
        REQUIRE(everyone_talks(*svc, s->movie, why));
        REQUIRE(look(*svc, request(s->movie, at), later, why));
        m = market_in(later, home);
        const std::int64_t d = partner_in(*m);
        CHECK(d > 0, "a film everybody talks about finds a partner");
        const ac::CommandResult r = plan_return(*svc, s->movie, at, {{home, d}});
        CHECK(r.ok, "plan: " + r.error);
        const std::int64_t run = r.entity_id, reputation = scalar(c, "SELECT reputation FROM company WHERE id=" + kPlayer + ";");
        const std::string popularity = text_scalar(c, "SELECT count(*)||':'||sum(rating) FROM person_popularity;");
        // Advertising helps a return as it helps a premiere.
        REQUIRE(advance_to(*svc, at - 28 * kDay, why));
        const std::int64_t known = scalar(c, "SELECT awareness FROM release_market WHERE run_id=" + n(run) + ";");
        ac::StudioArgs campaign;
        campaign.project_id = s->project;
        campaign.market_id = home;
        campaign.weeks = 3;
        std::string e;
        CHECK(ac::cost_worth(c, player_of(*svc), 60'000, campaign.amount_minor, &e), e);
        const ac::CommandResult ads = studio(*svc, ac::StudioAction::StartCampaign, campaign);
        CHECK(ads.ok, "campaign: " + ads.error);
        REQUIRE(advance_until(*svc, [&] { return run_status(c, run) == "playing"; }, 60, why));
        CHECK(scalar(c, "SELECT awareness FROM release_market WHERE run_id=" + n(run) + ";") > known, "more people know it is back");
        CHECK(stage_of(c, s->project) == "released", "in cinemas again");
        REQUIRE(advance_until(*svc, [&] { return run_status(c, run) == "completed"; }, 80, why));
        REQUIRE(check_all(c, why));
        CHECK(run_digest(c, s->run) == first, "nothing about the first run changed");
        CHECK(stage_of(c, s->project) == "catalogue", "back on the shelf");
        CHECK(scalar(c, "SELECT count(*) FROM release_run WHERE id=" + n(run) + " AND verdict IS NULL;") == 1 && scalar(c, "SELECT reputation FROM company WHERE id=" + kPlayer + ";") == reputation, "not judged again");
        CHECK(text_scalar(c, "SELECT count(*)||':'||sum(rating) FROM person_popularity;") == popularity || scalar(c, "SELECT count(*) FROM film_result WHERE completed_at>" + n(at) + ";") > 0, "nobody becomes famous twice for the same film");
        const std::int64_t back = scalar(c, "SELECT admissions_total FROM release_market WHERE run_id=" + n(run) + ";");
        CHECK(back > 0 && back * 4 < seen && lifetime(c, s->movie) == seen + back, "a lifetime is the sum of its runs: " + n(seen) + " + " + n(back));
        const std::int64_t weeks = (scalar(c, "SELECT max(day) FROM show_day WHERE run_id=" + n(run) + ";") - at) / kDay / 7 + 1;
        CHECK(weeks <= ac::kReturnWeeks, "for a few weeks");
        CHECK(scalar(c, "SELECT costs_minor FROM release_run WHERE id=" + n(run) + ";") == partner_named(*m, d).cost_minor + campaign.amount_minor, "costs of this return only: " + n(scalar(c, "SELECT costs_minor FROM release_run WHERE id=" + n(run) + ";")) + " against " + n(partner_named(*m, d).cost_minor + campaign.amount_minor));
        // Read models agree.
        const pc::QueryPage life = query(*svc, "movie_lifetime", s->movie);
        CHECK(life.rows.size() == 1U && int_of(life.rows[0], "lifetime_admissions") == seen + back && int_of(life.rows[0], "first_admissions") == seen && int_of(life.rows[0], "return_admissions") == back, "lifetime by market");
        CHECK(int_of(life.rows[0], "lifetime_gross_minor") == scalar(c, "SELECT sum(gross_total_minor) FROM release_market WHERE run_id IN(" + n(s->run) + "," + n(run) + ");"), "and its money");
        CHECK(query(*svc, "movie_runs", s->movie).rows.size() == 2U, "two runs");
        // Finished runs are final.
        CHECK(!c.execute(("UPDATE release_run SET producer_receipts_minor=producer_receipts_minor+1 WHERE id=" + n(s->run) + ";").c_str()) &&
                  !c.execute(("UPDATE release_market SET admissions_total=admissions_total+1 WHERE run_id=" + n(s->run) + ";").c_str()) && !c.execute(("DELETE FROM release_run WHERE id=" + n(run) + ";").c_str()),
              "nobody can rewrite them");
        std::printf("       first run %lld people, return %lld (interest %lld, expected %lld); costs %lld, receipts %lld\n", (long long)seen, (long long)back, (long long)m->interest_bp, (long long)m->distributors.front().admissions,
                    (long long)scalar(c, "SELECT costs_minor/100 FROM release_run WHERE id=" + n(run) + ";"), (long long)scalar(c, "SELECT producer_receipts_minor/100 FROM release_run WHERE id=" + n(run) + ";"));
        // And again: tired audiences.
        ac::RereleaseOutlook again;
        REQUIRE(look(*svc, request(s->movie, friday_after(*svc, 220)), again, why));
        CHECK(reason_in(*market_in(again, home), "seen_again") < 0 && market_in(again, home)->interest_bp < m->interest_bp + 900, "it was here only recently");
        CHECK(inbox_count(c, "release.completed") == 2, "two reports, one for each run");
        return true;
    }

    bool rr007_editions(std::string& why)
    {
        const Saved* s = saved_return(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "rr007", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t home = home_market(*svc), project = project_of(c, s->old), at = friday_after(*svc, 130);
        std::string e;
        auto options = [&](std::int64_t movie) {
            ac::EditionOptions o;
            ac::edition_options(c, player_of(*svc), movie, state_of(*svc).current_minute, o, &e);
            return o;
        };
        auto formats = [&](std::int64_t p) {
            ac::FormatOptions f;
            ac::format_options(c, player_of(*svc), p, state_of(*svc).current_minute, f, &e);
            return f;
        };
        const ac::EditionOptions menu = options(s->old);
        CHECK(menu.editions.size() >= 4U && menu.editions[0].can_order && menu.editions[0].cost_minor > 0, "an old print can be restored: " + e + (menu.editions.empty() ? "" : menu.editions[0].reason));
        CHECK(!options(s->movie).editions[0].can_order && options(s->movie).editions[0].reason.find("still looks good") != std::string::npos, "a new one need not be");
        ac::FormatOptions f = formats(project);
        CHECK(!f.formats.empty(), "premium masters of old films: " + e);
        for (const auto& x : f.formats) CHECK(!x.can_order && (!x.launched || x.order_reason.find("Restore it first") != std::string::npos), "not from a worn print: " + x.order_reason);
        const std::uint64_t print = fingerprint_of(*svc);
        CHECK(code(order_edition(*svc, s->old, "colourised")) == "invalid_command" && code(order_edition(*svc, s->old, "dub")) == "invalid_command" &&
                  code(order_edition(*svc, s->old, "dub", text_scalar(c, "SELECT language_code FROM movie WHERE id=" + n(s->old) + ";"))) == "invalid_command" && code(order_edition(*svc, s->movie, "restoration")) == "invalid_stage" &&
                  code(order_edition(*svc, 999'999, "restoration")) == "not_found",
              "what cannot be made");
        CHECK(fingerprint_of(*svc) == print, "refusals change nothing");

        ac::RereleaseOutlook worn;
        REQUIRE(look(*svc, request(s->old, at), worn, why));
        const std::int64_t cash = cash_of(*svc, player_of(*svc));
        const ac::CommandResult restore = order_edition(*svc, s->old, "restoration");
        CHECK(restore.ok, "restore: " + restore.error);
        CHECK(cash_of(*svc, player_of(*svc)) == cash - menu.editions[0].cost_minor && code(order_edition(*svc, s->old, "restoration")) == "invalid_stage", "paid once");
        const std::string foreign = text_scalar(c, "SELECT m.language_code FROM market m JOIN cinema_circuit ci ON ci.market_id=m.id WHERE m.language_code<>(SELECT language_code FROM movie WHERE id=" + n(s->old) + ") ORDER BY m.id LIMIT 1;");
        CHECK(order_edition(*svc, s->old, "dub", foreign).ok, "a dub");
        const std::int64_t quality = scalar(c, "SELECT overall_score FROM quality_assessment WHERE movie_id=" + n(s->movie) + ";");
        const ac::CommandResult cut = order_edition(*svc, s->movie, "directors_cut");
        CHECK(cut.ok, "a director's cut: " + cut.error);
        REQUIRE(advance_days(*svc, 62, why));
        CHECK(scalar(c, "SELECT count(*) FROM edition_job WHERE state='done';") == 3 && inbox_count(c, "legacy.edition") == 3, "all three are finished");
        CHECK(scalar(c, "SELECT count(*) FROM movie_version WHERE movie_id=" + n(s->old) + ";") == 3, "original, restored print and dub");
        REQUIRE(check_all(c, why));

        ac::RereleaseOutlook fresh;
        REQUIRE(look(*svc, request(s->old, at), fresh, why));
        CHECK(fresh.edition == "restored" && fresh.print_rating > worn.print_rating + 1'500 && reason_in(*market_in(fresh, home), "restored") > 0, "cinemas get the best print");
        ac::RereleaseOutlook old_print;
        REQUIRE(look(*svc, request(s->old, at, scalar(c, "SELECT id FROM movie_version WHERE movie_id=" + n(s->old) + " AND method='original';")), old_print, why));
        CHECK(old_print.edition == "original" && old_print.print_rating == worn.print_rating && reason_in(*market_in(old_print, home), "restored") == 0, "unless told otherwise");
        for (const auto& m : fresh.markets)
        {
            const bool speaks = text_scalar(c, "SELECT language_code FROM market WHERE id=" + n(m.market_id) + ";") == foreign;
            CHECK(m.dubbed == speaks, "dubbed where people speak it");
            // How many more follow a dub depends on what the country is used to (ADR 0038).
            const std::int64_t follow = ac::dubbed_audience_bp(text_scalar(c, "SELECT code FROM market WHERE id=" + n(m.market_id) + ";"));
            if (speaks && !m.distributors.empty()) CHECK(follow > ac::kForeignLanguageBp && m.distributors[0].admissions * ac::kForeignLanguageBp * 100 >= market_in(worn, m.market_id)->distributors[0].admissions * follow * 95, "and more of them come");
        }
        // Premium screens, from the restored print.
        f = formats(project);
        std::string format;
        for (const auto& x : f.formats)
        {
            if (x.can_order && format.empty()) format = ac::format_rule(x.index).code;
        }
        CHECK(!format.empty(), "now it can go to premium screens");
        ac::StudioArgs master;
        master.project_id = project;
        master.format = format;
        const ac::CommandResult ordered = studio(*svc, ac::StudioAction::OrderMastering, master);
        CHECK(ordered.ok, "master: " + ordered.error);
        CHECK(text_scalar(c, "SELECT v.edition FROM mastering_job j JOIN movie_version v ON v.id=j.source_version_id WHERE j.id=" + n(ordered.entity_id) + ";") == "restored", "made from the restored print");

        // The director's cut: longer, judged by audiences afresh, never on premium screens.
        const std::int64_t version = scalar(c, "SELECT id FROM movie_version WHERE movie_id=" + n(s->movie) + " AND edition='directors_cut';");
        std::size_t cuts = 0;
        for (const auto& row : query(*svc, "movie_versions", s->movie).rows)
        {
            const bool is_cut = int_of(row, "id") == version;
            cuts += is_cut ? 1U : 0U;
            if (is_cut) CHECK(field(row, "rating")->kind == pc::QueryValue::Kind::Null, "nobody knows yet what people will think of the cut");
        }
        CHECK(cuts == 1U, "the cut is listed among the versions");
        for (const auto& row : query(*svc, "edition_jobs").rows)
        {
            if (int_of(row, "movie_id") == s->movie) CHECK(field(row, "rating")->kind == pc::QueryValue::Kind::Null, "nor does its order say");
        }
        const std::int64_t runtime = scalar(c, "SELECT runtime_minutes FROM movie_version WHERE id=" + n(version) + ";"), before = scalar(c, "SELECT runtime_minutes FROM movie WHERE id=" + n(s->movie) + ";");
        const std::int64_t opinion = scalar(c, "SELECT presentation FROM movie_version WHERE id=" + n(version) + ";");
        CHECK(runtime > before && runtime <= ac::kMaxRuntimeMinutes && opinion >= quality + ac::kCutChangeLo && opinion <= quality + ac::kCutChangeHi, "a longer film");
        const std::int64_t rested = friday_after(*svc, 190 - (state_of(*svc).current_minute - scalar(c, "SELECT ended_at FROM release_run WHERE id=" + n(s->run) + ";")) / kDay);
        REQUIRE(advance_to(*svc, rested - 60 * kDay, why));
        REQUIRE(everyone_talks(*svc, s->movie, why));
        ac::RereleaseOutlook theirs;
        REQUIRE(look(*svc, request(s->movie, rested, version), theirs, why));
        CHECK(theirs.edition == "directors_cut" && theirs.runtime == runtime && reason_in(*market_in(theirs, home), "directors_cut") > 0, "a reason to see it again");
        REQUIRE(look(*svc, request(s->movie, rested), theirs, why));
        CHECK(theirs.edition == "original", "but not what cinemas get by default");
        REQUIRE(look(*svc, request(s->movie, rested, version), theirs, why));
        const std::int64_t d = partner_in(*market_in(theirs, home));
        CHECK(d > 0, "a partner for the cut");
        const ac::CommandResult r = plan_return(*svc, s->movie, rested, {{home, d}}, version);
        CHECK(r.ok, "the cut in cinemas: " + r.error);
        CHECK(c.execute(("INSERT INTO movie_version(movie_id,language_code,runtime_minutes,format,state,approved_at,method,source_version_id,presentation) SELECT movie_id,language_code,runtime_minutes,'large','approved',1,'mastering',id,7000 "
                         "FROM movie_version WHERE movie_id=" + n(s->movie) + " AND method='original';").c_str()),
              c.last_error());
        std::map<std::int64_t, ac::FormatAmounts> masters;
        CHECK(ac::load_run_masters(c, masters, &e) && masters.count(r.entity_id) == 0U, "a master of the first version is not the cut");
        REQUIRE(advance_until(*svc, [&] { return run_status(c, r.entity_id) == "completed"; }, 260, why));
        CHECK(scalar(c, "SELECT count(*) FROM show_day WHERE run_id=" + n(r.entity_id) + " AND format<>'2d';") == 0, "standard screens only");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool rr008_marathon(std::string& why)
    {
        ac::CareerService svc(fresh_dir("rr008"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major), why));
        REQUIRE(fund(svc, 2'000'000, why));
        SqliteConnection& c = svc.writer();
        const std::int64_t series = scalar(c, "SELECT x.franchise_id FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id JOIN movie mv ON mv.project_id=x.project_id JOIN historical_release h ON h.movie_id=mv.id "
                                              "GROUP BY x.franchise_id ORDER BY (max(h.released_at)>" + n(state_of(svc).current_minute - 700 * kDay) + "),count(*) DESC,x.franchise_id LIMIT 1;");
        CHECK(c.execute(("UPDATE franchise SET owner_id=" + kPlayer + " WHERE id=" + n(series) + ";").c_str()) &&
                  c.execute(("UPDATE project SET lead_company_id=" + kPlayer + " WHERE id IN(SELECT project_id FROM franchise_film WHERE franchise_id=" + n(series) + ");").c_str()),
              c.last_error());
        const std::int64_t alone = adopt(c, home_code(c) + " AND " + years_ago(svc, 12, 40));
        REQUIRE(quiet_archives(c, why));
        std::vector<std::int64_t> films;
        for (std::int64_t i = 0; i < 2; ++i) films.push_back(scalar(c, "SELECT mv.id FROM franchise_film x JOIN movie mv ON mv.project_id=x.project_id WHERE x.franchise_id=" + n(series) + " ORDER BY x.story_order LIMIT 1 OFFSET " + n(i) + ";"));
        const std::int64_t where = home_market_of(c, films[0]), at = friday_after(svc, 40);
        ac::RereleaseOutlook one, both;
        REQUIRE(look(svc, request(films[0], at), one, why));
        REQUIRE(look(svc, request(films[0], at, 0, films), both, why));
        const auto *a = market_in(one, where), *b = market_in(both, where);
        CHECK(both.problem.empty() && b->problem.empty() && both.weeks == ac::kMarathonWeeks, both.problem + b->problem);
        const auto &by_itself = a->distributors.back(), &together = b->distributors.back();
        std::printf("       by itself %lld people in %lld weeks, cost %lld, brings %lld; in a marathon %lld people in %lld weeks, cost %lld, brings %lld (interest %lld and %lld)\n", (long long)by_itself.admissions, (long long)one.weeks,
                    (long long)by_itself.cost_minor, (long long)by_itself.earns_minor, (long long)together.admissions, (long long)both.weeks, (long long)together.cost_minor, (long long)together.earns_minor, (long long)a->interest_bp, (long long)b->interest_bp);
        const auto worth = [](const ac::RereleaseOutlook::Distributor& d) { return static_cast<double>(d.earns_minor) / static_cast<double>(std::max<std::int64_t>(1, d.cost_minor)); };
        CHECK(reason_in(*b, "marathon") > 0 && b->interest_bp > a->interest_bp && together.cost_minor > 0 && together.cost_minor < by_itself.cost_minor && worth(together) > worth(by_itself),
              "together they draw more and cost less each");
        const std::int64_t d = b->distributors.back().id;
        auto marathon = [&](const std::vector<std::int64_t>& movies, const std::string& name) {
            ac::StudioArgs m;
            m.title = name;
            m.movies = movies;
            m.release_at = at;
            m.assignments = {{where, d}};
            return studio(svc, ac::StudioAction::PlanMarathon, m);
        };
        const std::uint64_t print = fingerprint_of(svc);
        CHECK(code(marathon({films[0]}, "One")) == "invalid_command" && code(marathon({films[0], films[0]}, "Twice")) == "invalid_command" && code(marathon({films[0], alone}, "Strangers")) == "invalid_command" &&
                  code(marathon(films, std::string(61, 'x'))) == "invalid_command",
              "two to four films of one series");
        CHECK(fingerprint_of(svc) == print, "refusals change nothing");
        const std::int64_t before = free_cash(svc);
        const ac::CommandResult first = marathon(films, "");
        CHECK(first.ok, "marathon: " + first.error);
        CHECK(text_scalar(c, "SELECT name FROM marathon WHERE id=" + n(first.entity_id) + ";") == text_scalar(c, "SELECT name FROM franchise WHERE id=" + n(series) + ";") + " Marathon", "it has a name");
        CHECK(scalar(c, "SELECT count(*) FROM release_run WHERE marathon_id=" + n(first.entity_id) + ";") == 2, "each film has a run of its own");
        REQUIRE(check_all(c, why));
        ac::StudioArgs off;
        off.project_id = project_of(c, films[1]);
        const ac::CommandResult gone = studio(svc, ac::StudioAction::CancelRelease, off);
        CHECK(gone.ok, "withdraw: " + gone.error);
        CHECK(scalar(c, "SELECT count(*) FROM release_run WHERE status='cancelled';") == 2 && free_cash(svc) == before, "all of it");
        const ac::CommandResult second = marathon(films, "  Long Night  ");
        CHECK(second.ok && text_scalar(c, "SELECT name FROM marathon WHERE id=" + n(second.entity_id) + ";") == "Long Night", "again: " + second.error);
        REQUIRE(advance_until(svc, [&] { return scalar(c, "SELECT count(*) FROM release_run WHERE marathon_id=" + n(second.entity_id) + " AND status='completed';") == 2; }, 120, why));
        CHECK(scalar(c, "SELECT count(*) FROM release_market rm JOIN release_run r ON r.id=rm.run_id WHERE r.marathon_id=" + n(second.entity_id) + " AND rm.admissions_total>0;") == 2, "every film sold its own tickets");
        CHECK(scalar(c, "SELECT max(day)-min(day) FROM show_day d JOIN release_run r ON r.id=d.run_id WHERE r.marathon_id=" + n(second.entity_id) + ";") < ac::kMarathonWeeks * 7 * kDay, "for two weeks");
        CHECK(scalar(c, "SELECT count(*) FROM franchise_standing WHERE at_minute>=" + n(at) + " AND franchise_id=" + n(series) + ";") == 0, "the series is not judged again");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool rr009_proposals(std::string& why)
    {
        ac::CareerService svc(fresh_dir("rr009"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major), why));
        REQUIRE(fund(svc, 1'000'000, why));
        SqliteConnection& c = svc.writer();
        CHECK(c.execute(("UPDATE project SET lead_company_id=" + kPlayer + " WHERE id IN(SELECT mv.project_id FROM historical_release h JOIN movie mv ON mv.id=h.movie_id WHERE h.audience_score>=60);").c_str()), "a great library");
        REQUIRE(quiet_archives(c, why));
        std::map<std::string, std::int64_t> done;
        auto open_one = [&](std::int64_t& id) {
            return advance_until(svc, [&] { return (id = scalar(c, "SELECT COALESCE(min(id),0) FROM rerelease_proposal WHERE status='open';")) > 0; }, 400, why);
        };
        std::int64_t id = 0;
        REQUIRE(open_one(id));
        CHECK(inbox_count(c, "legacy.proposal") >= 1, "a letter");
        std::printf("       %s\n", text_scalar(c, "SELECT body FROM inbox_item WHERE kind='legacy.proposal' ORDER BY id LIMIT 1;").c_str());
        CHECK(code(answer(svc, ac::StudioAction::AcceptRerelease, 999'999)) == "not_found", "no such proposal");
        const std::int64_t movie = scalar(c, "SELECT movie_id FROM rerelease_proposal WHERE id=" + n(id) + ";"), partner = scalar(c, "SELECT distributor_id FROM rerelease_proposal WHERE id=" + n(id) + ";");
        const std::int64_t support = scalar(c, "SELECT support_minor FROM rerelease_proposal WHERE id=" + n(id) + ";"), advance = scalar(c, "SELECT advance_minor FROM rerelease_proposal WHERE id=" + n(id) + ";");
        const std::int64_t cash = free_cash(svc);
        const ac::CommandResult yes = answer(svc, ac::StudioAction::AcceptRerelease, id);
        CHECK(yes.ok, "accept: " + yes.error);
        CHECK(free_cash(svc) == cash && scalar(c, "SELECT amount_minor FROM commitment WHERE company_id=" + n(partner) + " AND source_key='rerelease:" + n(yes.entity_id) + "';") == support, "the partner advances the money");
        CHECK(code(answer(svc, ac::StudioAction::AcceptRerelease, id)) == "invalid_stage" && code(answer(svc, ac::StudioAction::DeclineRerelease, id)) == "invalid_stage", "answered once");
        CHECK(scalar(c, "SELECT count(*) FROM release_run WHERE id=" + n(yes.entity_id) + " AND movie_id=" + n(movie) + " AND kind='re_release';") == 1, "the film returns");
        REQUIRE(check_all(c, why));
        // No, and no answer.
        REQUIRE(open_one(id));
        CHECK(answer(svc, ac::StudioAction::DeclineRerelease, id).ok && text_scalar(c, "SELECT status FROM rerelease_proposal WHERE id=" + n(id) + ";") == "declined", "declined");
        REQUIRE(open_one(id));
        const std::int64_t expires = scalar(c, "SELECT expires_at FROM rerelease_proposal WHERE id=" + n(id) + ";");
        REQUIRE(advance_to(svc, expires + 60, why));
        CHECK(text_scalar(c, "SELECT status FROM rerelease_proposal WHERE id=" + n(id) + ";") == "expired", "silence ends it");
        CHECK(!c.execute(("UPDATE rerelease_proposal SET status='open',closed_at=NULL WHERE id=" + n(id) + ";").c_str()), "for good");
        // The advance comes back out of the receipts, and the owner never pays more than those.
        REQUIRE(advance_until(svc, [&] { return run_status(c, yes.entity_id) == "completed"; }, 400, why));
        const std::int64_t receipts = scalar(c, "SELECT producer_receipts_minor FROM release_run WHERE id=" + n(yes.entity_id) + ";"), repaid = scalar(c, "SELECT repaid_minor FROM rerelease_proposal WHERE run_id=" + n(yes.entity_id) + ";");
        CHECK(repaid == std::min(advance, receipts) && scalar(c, "SELECT costs_minor FROM release_run WHERE id=" + n(yes.entity_id) + ";") == repaid, "paid back as far as the receipts reach: " + n(repaid) + " of " + n(advance) + ", receipts " + n(receipts));
        const std::int64_t back = scalar(c, "SELECT COALESCE(sum(l.credit_minor),0) FROM journal_entry e JOIN journal_line l ON l.entry_id=e.id JOIN account a ON a.id=l.account_id WHERE e.company_id=" + n(partner) +
                                                " AND e.business_group='release:" + n(yes.entity_id) + "' AND a.code='5300';");
        CHECK(repaid == advance ? back == support : (back < support && back > 0), "in the partner's own money: " + n(back) + " of " + n(support));
        REQUIRE(check_all(c, why));
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT 1 FROM rerelease_proposal GROUP BY movie_id,market_id HAVING count(*)>1 AND max(created_at)-min(created_at)<" + n(ac::kProposalRestDays * kDay) + ");") == 0, "nobody keeps asking for the same film");
        return true;
    }

    bool rr010_other_screens(std::string& why)
    {
        const Saved* s = saved_return(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "rr010", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t home = home_market(*svc);
        CHECK(c.execute("UPDATE scheduled_event SET due_minute=due_minute+400*1440 WHERE kind IN('streaming.monthly_review','ancillary.monthly') AND state='pending';"), "quiet platforms");
        ac::RereleaseOutlook without;
        REQUIRE(look(*svc, request(s->old, friday_after(*svc, 100)), without, why));
        ac::StudioArgs a;
        a.movie_id = s->old;
        a.platform_id = scalar(c, "SELECT platform_id FROM platform_market WHERE market_id=" + n(home) + " ORDER BY share_bp DESC LIMIT 1;");
        a.markets = {home};
        a.languages = {text_scalar(c, "SELECT language_code FROM movie WHERE id=" + n(s->old) + ";")};
        a.starts_at = today(*svc) + 60 * kDay;
        a.months = 24;
        a.exclusive = true;
        a.payment_plan = "signing";
        ac::LicenseTerms terms;
        ac::LicenseQuote q;
        std::string e;
        terms.starts_at = a.starts_at;
        terms.months = a.months;
        terms.markets = a.markets;
        terms.languages = a.languages;
        terms.exclusive = true;
        terms.payment_plan = a.payment_plan;
        CHECK(ac::license_quote(c, player_of(*svc), s->old, a.platform_id, terms, state_of(*svc).current_minute, q, &e) && q.problem.empty() && q.low_minor > 0, "quote: " + e + q.problem);
        a.amount_minor = q.low_minor * 8 / 10;
        const ac::CommandResult offer = studio(*svc, ac::StudioAction::OfferLicense, a);
        CHECK(offer.ok, "offer: " + offer.error);
        REQUIRE(advance_until(*svc, [&] { return scalar(c, "SELECT count(*) FROM rights_grant WHERE movie_id=" + n(s->old) + " AND state<>'draft';") > 0; }, 10, why));
        ac::RereleaseOutlook early, late;
        REQUIRE(look(*svc, request(s->old, friday_after(*svc, 35)), early, why));
        CHECK(market_in(early, home)->problem.find("streams the film") != std::string::npos, "not just before it streams: " + market_in(early, home)->problem);
        REQUIRE(look(*svc, request(s->old, friday_after(*svc, 90)), late, why));
        CHECK(market_in(late, home)->problem.empty(), "but while it does: " + market_in(late, home)->problem);
        CHECK(market_in(late, home)->distributors[0].admissions * 2 < market_in(without, home)->distributors[0].admissions, "though most people stay at home");
        std::string reason;
        CHECK(ac::streaming_blocks_release(c, s->old, home, friday_after(*svc, 90), false, reason, &e) && !reason.empty(), "a first run would still be refused");
        return true;
    }

    bool rr011_read_models(std::string& why)
    {
        const Saved* s = saved_return(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "rr011", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t home = home_market(*svc);
        // A rival brings a film back too, through the same command.
        const std::int64_t rival = scalar(c, "SELECT p.lead_company_id FROM project p JOIN company co ON co.id=p.lead_company_id JOIN movie mv ON mv.project_id=p.id JOIN historical_release h ON h.movie_id=mv.id WHERE co.is_player=0 AND "
                                             "co.status='active' AND h.market_id=" + n(home) + " AND h.released_at<" + n(state_of(*svc).current_minute - 1'000 * kDay) + " ORDER BY h.audience_score DESC,p.id LIMIT 1;");
        const std::int64_t theirs = scalar(c, "SELECT mv.id FROM project p JOIN movie mv ON mv.project_id=p.id JOIN historical_release h ON h.movie_id=mv.id WHERE p.lead_company_id=" + n(rival) + " AND h.market_id=" + n(home) +
                                                  " AND h.released_at<" + n(state_of(*svc).current_minute - 1'000 * kDay) + " ORDER BY h.audience_score DESC,p.id LIMIT 1;");
        CHECK(theirs > 0 && c.execute(("UPDATE project SET stage='catalogue' WHERE id=" + n(project_of(c, theirs)) + ";").c_str()), "a rival's film");
        const std::int64_t at = friday_after(*svc, 30);
        ac::RereleaseOutlook o;
        REQUIRE(look(*svc, request(s->old, at), o, why));
        const std::int64_t d = partner_in(*market_in(o, home));
        CHECK(plan_return(*svc, s->old, at, {{home, d}}).ok, "ours");
        const ac::OpResult other = svc->with_studio_context("test.rival", [&](ac::StudioContext& ctx) { return ac::op_plan_rerelease(ctx, rival, theirs, 0, at, {ac::DistributionAssignment{home, d}}); });
        CHECK(other.ok, "theirs: " + other.message);
        CHECK(order_edition(*svc, s->movie, "directors_cut").ok, "work in progress");
        const pc::QueryPage shelf = query(*svc, "library");
        CHECK(shelf.rows.size() == 2U, "two films of our own: " + n(static_cast<std::int64_t>(shelf.rows.size())));
        for (const auto& row : shelf.rows)
        {
            const bool old = int_of(row, "movie_id") == s->old;
            CHECK(int_of(row, "lifetime_admissions") == lifetime(c, int_of(row, "movie_id")) && (old ? text_of(row, "active_status") == "planned" : int_of(row, "editions_due") == 1), "with their lifetime and plans");
        }
        const pc::QueryPage back = query(*svc, "rereleases", 0, "active");
        CHECK(back.rows.size() == 2U, "both returns are public");
        for (const auto& row : back.rows)
        {
            const bool mine = int_of(row, "is_mine") == 1;
            CHECK(field(row, "prepared_minor")->kind == (mine ? pc::QueryValue::Kind::Int : pc::QueryValue::Kind::Null) && field(row, "receipts_minor")->kind == (mine ? pc::QueryValue::Kind::Int : pc::QueryValue::Kind::Null), "money is not");
            CHECK(query(*svc, "rerelease_reasons", int_of(row, "run_id")).rows.empty() != mine, "nor are the reasons");
            const pc::QueryPage markets = query(*svc, "release_markets", int_of(row, "run_id"));
            CHECK(markets.rows.size() == 1U && field(markets.rows[0], "interest_bp")->kind == (mine ? pc::QueryValue::Kind::Int : pc::QueryValue::Kind::Null), "nor is the interest");
        }
        CHECK(query(*svc, "edition_jobs").rows.size() == 1U && query(*svc, "movie_versions", s->old).rows.size() == 1U, "editions");
        CHECK(text_of(query(*svc, "release_calendar", 0, "", home).rows.at(0), "run_kind") != "<missing>", "the calendar tells returns apart");
        // The release calendar and the film's own page speak of a return, not of an opening.
        const pc::QueryPage coming = query(*svc, "coming_films", 0, "mine");
        CHECK(coming.rows.size() == 1U && text_of(coming.rows[0], "run_kind") == "re_release" && int_of(coming.rows[0], "opens_at") == at && int_of(coming.rows[0], "movie_id") == s->old, "our film returns");
        const pc::QueryPage profile = query(*svc, "movie_profile", s->old);
        CHECK(profile.rows.size() == 1U && text_of(profile.rows[0], "opens_kind") == "re_release" && int_of(profile.rows[0], "opens_at") == at, "its profile says the same day");
        CHECK(query(*svc, "movie_markets", s->old, "coming").rows.size() == 1U && query(*svc, "movie_markets", s->old, "shown").rows.empty() && query(*svc, "movie_markets", s->old).rows.size() == 1U, "and where it returns");
        const pc::QueryPage records = query(*svc, "all_time", 0, "", home);
        CHECK(records.rows.size() >= 20U, "records of the market");
        for (std::size_t i = 1; i < records.rows.size(); ++i) CHECK(int_of(records.rows[i], "lifetime_admissions") <= int_of(records.rows[i - 1], "lifetime_admissions"), "best first");
        for (const auto& row : query(*svc, "events").rows)
        {
            const std::string kind = text_of(row, "kind");
            CHECK(kind != "legacy.monthly" && kind != "legacy.proposal_lapse", "quiet plans stay quiet");
        }
        REQUIRE(check_all(c, why));
        return true;
    }

    bool rr012_determinism(std::string& why)
    {
        const Saved* s = saved_return(why);
        if (s == nullptr) return false;
        std::vector<std::uint64_t> prints;
        for (int variant = 0; variant < 3; ++variant)
        {
            const std::string name = "rr012_" + n(variant);
            std::int64_t target = 0;
            {
                auto svc = fork(*s, name, why);
                if (!svc) return false;
                SqliteConnection& c = svc->writer();
                CHECK(c.execute(("UPDATE project SET stage='catalogue' WHERE stage='cancelled' AND origin='generated_history';")), "rivals may act");
                const std::int64_t at = friday_after(*svc, 30), home = home_market(*svc);
                ac::RereleaseOutlook o;
                REQUIRE(look(*svc, request(s->old, at), o, why));
                CHECK(plan_return(*svc, s->old, at, {{home, partner_in(*market_in(o, home))}}).ok, "plan");
                CHECK(order_edition(*svc, s->movie, "directors_cut").ok, "cut");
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
        const std::string history = "SELECT count(*)||':'||sum(admissions)||':'||sum(gross_minor)||':'||sum(audience_score) FROM historical_release;";
        const std::string before = text_scalar(c, history);
        const auto t0 = std::chrono::steady_clock::now();
        for (int month = 0; month < 42; ++month) REQUIRE(advance_days(svc, 30, why));
        const double ms = elapsed_ms(t0);
        REQUIRE(check_all(c, why));
        const std::int64_t all = scalar(c, "SELECT count(*) FROM release_run WHERE kind='re_release' AND status<>'cancelled';"), over = scalar(c, "SELECT count(*) FROM release_run WHERE kind='re_release' AND status='completed';");
        const std::int64_t first = scalar(c, "SELECT count(*) FROM release_run WHERE kind='original' AND status<>'cancelled';");
        const std::int64_t paid = scalar(c, "SELECT count(*) FROM release_run r JOIN commitment k ON k.source_key='rerelease:'||r.id WHERE r.kind='re_release' AND r.status='completed' AND k.company_id=r.producer_id AND r.producer_receipts_minor>=r.costs_minor;");
        const std::int64_t own = scalar(c, "SELECT count(*) FROM release_run r JOIN commitment k ON k.source_key='rerelease:'||r.id WHERE r.kind='re_release' AND r.status='completed' AND k.company_id=r.producer_id;");
        const std::int64_t asked = scalar(c, "SELECT count(*) FROM rerelease_proposal;"), agreed = scalar(c, "SELECT count(*) FROM rerelease_proposal WHERE status='accepted';");
        std::printf("       42 months in %.0f ms: %lld returns next to %lld new films, %lld of %lld planned by studios paid off, %lld proposals (%lld accepted), %lld marathons, %lld editions, %lld viral moments\n", ms, (long long)all,
                    (long long)first, (long long)paid, (long long)own, (long long)asked, (long long)agreed, (long long)scalar(c, "SELECT count(*) FROM marathon;"), (long long)scalar(c, "SELECT count(*) FROM edition_job;"),
                    (long long)scalar(c, "SELECT count(*) FROM viral_moment;"));
        std::printf("       most seen again: %s\n", text_scalar(c, "SELECT mv.title||', '||sum(rm.admissions_total)||' after '||(SELECT admissions FROM public_release h WHERE h.movie_id=mv.id) FROM release_run r JOIN release_market rm ON rm.run_id=r.id JOIN movie mv "
                                                                  "ON mv.id=r.movie_id WHERE r.kind='re_release' GROUP BY r.id ORDER BY sum(rm.admissions_total) DESC LIMIT 1;").c_str());
        CHECK(over >= 6 && all * 100 <= first * 45, "old films are a part of the programme, not most of it");
        // A studio brings back few films, and one of them can always fail; five or more earn together what they cost.
        const std::int64_t earned = scalar(c, "SELECT CAST(COALESCE(avg(100.0*r.producer_receipts_minor/r.costs_minor),0) AS INTEGER) FROM release_run r JOIN commitment k ON k.source_key='rerelease:'||r.id WHERE r.kind='re_release' AND r.status='completed' AND k.company_id=r.producer_id;");
        CHECK(own >= 2 && paid >= 1 && (own < 5 || earned >= 90), "studios bring back what people want to see: " + n(earned) + "% of the costs came back");
        CHECK(agreed >= 2 && scalar(c, "SELECT count(*) FROM viral_moment;") >= 3 && scalar(c, "SELECT count(*) FROM edition_job;") >= 1, "partners ask, people talk, prints are restored");
        CHECK(text_scalar(c, history) == before, "history stays what it was");
        CHECK(scalar(c, "SELECT count(*) FROM release_run r JOIN release_market rm ON rm.run_id=r.id WHERE r.kind='re_release' AND EXISTS(SELECT 1 FROM movie_market_run h WHERE h.movie_id=r.movie_id AND "
                        "h.market_id=rm.market_id AND h.kind='original' AND h.admissions<rm.admissions_total);") == 0,
              "a return is never seen by more people than the first run in the same country");
        CHECK(scalar(c, "SELECT count(*) FROM award_entry x JOIN award_event v ON v.id=x.award_event_id JOIN award_body b ON b.id=v.body_id WHERE b.scope<>'festival' AND NOT EXISTS(SELECT 1 FROM release_run r WHERE r.movie_id=x.movie_id AND "
                        "r.kind='original' AND r.release_at>=v.eligible_from AND r.release_at<v.eligible_until);") == 0,
              "only new films enter awards");
        CHECK(scalar(c, "SELECT count(*) FROM release_run WHERE producer_id=" + kPlayer + ";") == 0, "nobody plans for the player");
        return true;
    }
    bool rr013_npc_world(std::string& why) { return npc_world(why, "rr013", 4242U); }
    bool rr014_npc_world_two(std::string& why) { return npc_world(why, "rr014", 77U); }

    // ------------------------------------------------------------------ runner

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)(std::string&);
    };

    const TestCase kTests[] = {
        {"RR-001", "nothing returns on the first day; reopening adds nothing", rr001_bootstrap},
        {"RR-002", "rules for memories, prints, curiosity, partners and opening days", rr002_rules},
        {"RR-003", "a schema 11 save upgrades with every run and version kept", rr003_upgrade},
        {"RR-004", "why people come again: reasons that add up", rr004_interest},
        {"RR-005", "planning a return: checks, money set aside, withdrawal, refusals", rr005_planning},
        {"RR-006", "a return is its own run; the first one never changes and lifetime is the sum", rr006_separate_runs},
        {"RR-007", "restored prints, dubs, director's cuts and premium masters of old films", rr007_editions},
        {"RR-008", "a marathon: one plan, separate runs, withdrawn together", rr008_marathon},
        {"RR-009", "distributors propose returns and get their advance back out of the receipts", rr009_proposals},
        {"RR-010", "returning while a platform streams the film", rr010_other_screens},
        {"RR-011", "read models and what rivals keep to themselves", rr011_read_models},
        {"RR-012", "daily steps, one jump and reopen give the same world", rr012_determinism},
        {"RR-013", "NPC studios bring old films back for three and a half years", rr013_npc_world},
        {"RR-014", "and in a second world", rr014_npc_world_two},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_rerelease_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
    if (argc > 1 && argv[1][0] != '\0') g_test_dir = plat::path_from_utf8(argv[1]);
    if (argc > 2) g_only = argv[2];
    fs::remove_all(g_test_dir, ec);
    fs::create_directories(g_test_dir, ec);

    int failures = 0;
    int ran = 0;
    for (const TestCase& t : kTests)
    {
        // The filter may name several ids, e.g. "RR-001,RR-002".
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
    std::printf("\n%d/%d re-release tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
