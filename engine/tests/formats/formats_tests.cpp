// T6.1 premium format tests (PF-001 ..): fictional technology partners, screen
// networks that grow with the years, native cameras, licences and masters, and
// a theatrical market where every seat, ticket and receipt belongs to exactly
// one format, so premium tickets change the price paid and never the count.
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally an id filter as argv[2].

#include "../../src/application/career/career_service.h"
#include "../../src/application/career/career_world_builder.h"
#include "../../src/application/career/premium_formats.h"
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

    std::string run_status(SqliteConnection& c, std::int64_t run) { return text_scalar(c, "SELECT status FROM release_run WHERE id=" + n(run) + ";"); }


    // =====================================================================
    // Premium format helpers
    // =====================================================================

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

    ac::CommandResult order(ac::CareerService& svc, ac::StudioAction action, std::int64_t project, const std::string& format)
    {
        ac::StudioArgs a;
        a.project_id = project;
        a.format = format;
        return studio(svc, action, a);
    }
    ac::CommandResult master(ac::CareerService& svc, std::int64_t project, const std::string& format)
    {
        return order(svc, ac::StudioAction::OrderMastering, project, format);
    }
    ac::CommandResult capture(ac::CareerService& svc, std::int64_t project, const std::string& format)
    {
        return order(svc, ac::StudioAction::OrderCapture, project, format);
    }

    ac::FormatOptions options_of(ac::CareerService& svc, std::int64_t project)
    {
        ac::FormatOptions o;
        ac::format_options(svc.writer(), player_of(svc), project, state_of(svc).current_minute, o, nullptr);
        return o;
    }
    ac::FormatOption option(ac::CareerService& svc, std::int64_t project, const std::string& format)
    {
        for (const ac::FormatOption& f : options_of(svc, project).formats)
        {
            if (f.index == ac::format_index(format)) return f;
        }
        return ac::FormatOption{};
    }

    std::int64_t format_spend(SqliteConnection& c, std::int64_t company, std::int64_t project)
    {
        return scalar(c, "SELECT COALESCE(sum(l.debit_minor-l.credit_minor),0) FROM journal_line l JOIN journal_entry e ON e.id=l.entry_id "
                         "JOIN account a ON a.id=l.account_id WHERE a.code='5600' AND e.company_id=" + n(company) + " AND e.business_group='project:" + n(project) + "';");
    }

    /** Rules that must hold for premium formats at every committed boundary. */
    bool check_format_invariants(SqliteConnection& c, std::string& why)
    {
        CHECK(scalar(c, "SELECT count(*) FROM show_day d JOIN release_run r ON r.id=d.run_id WHERE d.format<>'2d' AND NOT EXISTS("
                        "SELECT 1 FROM movie_version v WHERE v.movie_id=r.movie_id AND v.format=d.format AND v.approved_at<=d.day);") == 0,
              "premium shows only with a master approved beforehand");
        CHECK(scalar(c, "SELECT count(*) FROM programme_week p JOIN exhibition_agreement a ON a.id=p.agreement_id WHERE p.format<>'2d' AND p.screens>("
                        "SELECT cf.screens FROM circuit_format cf WHERE cf.circuit_id=a.circuit_id AND cf.format_code=p.format AND cf.effective_from<=p.week_start "
                        "ORDER BY cf.effective_from DESC LIMIT 1);") == 0,
              "one film never has more premium screens than the circuit owns");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT a.circuit_id AS k,p.week_start AS w,p.format AS f,sum(p.screens) AS s FROM programme_week p "
                        "JOIN exhibition_agreement a ON a.id=p.agreement_id WHERE p.format<>'2d' GROUP BY 1,2,3) x WHERE x.s>(SELECT cf.screens FROM circuit_format cf "
                        "WHERE cf.circuit_id=x.k AND cf.format_code=x.f AND cf.effective_from<=x.w ORDER BY cf.effective_from DESC LIMIT 1);") == 0,
              "all films together never use more premium screens than the circuit owns");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT a.circuit_id AS k,p.week_start AS w,sum(p.screens) AS s FROM programme_week p JOIN exhibition_agreement a "
                        "ON a.id=p.agreement_id GROUP BY 1,2) x JOIN cinema_circuit ci ON ci.id=x.k WHERE x.s>ci.screens;") == 0,
              "premium and standard screens fit inside the circuit");
        CHECK(scalar(c, "SELECT count(*) FROM settlement s WHERE s.gross_minor<>(SELECT COALESCE(sum(f.gross_minor),0) FROM settlement_format f WHERE f.settlement_id=s.id) "
                        "OR s.net_minor<>(SELECT COALESCE(sum(f.net_minor),0) FROM settlement_format f WHERE f.settlement_id=s.id) "
                        "OR s.tax_minor<>(SELECT COALESCE(sum(f.tax_minor),0) FROM settlement_format f WHERE f.settlement_id=s.id) "
                        "OR s.admissions<>(SELECT COALESCE(sum(f.admissions),0) FROM settlement_format f WHERE f.settlement_id=s.id);") == 0,
              "format lines add up to their settlement");
        CHECK(scalar(c, "SELECT count(*) FROM settlement_format f WHERE f.gross_minor<>(SELECT COALESCE(sum(d.gross_minor),0) FROM show_day d "
                        "WHERE d.settlement_id=f.settlement_id AND d.format=f.format);") == 0,
              "format lines equal the show days they cover");
        CHECK(scalar(c, "SELECT count(*) FROM release_market m WHERE m.gross_total_minor<>(SELECT COALESCE(sum(d.gross_minor),0) FROM show_day d WHERE d.run_id=m.run_id "
                        "AND d.market_id=m.market_id AND d.recognized_at IS NOT NULL);") == 0,
              "a film's gross is the sum of its formats");
        CHECK(scalar(c, "SELECT count(*) FROM technology_agreement a WHERE NOT EXISTS(SELECT 1 FROM mastering_job j WHERE j.agreement_id=a.id AND "
                        "j.project_id=a.project_id AND j.format_code=a.format_code AND j.partner_id=a.partner_id);") == 0,
              "every licence has its mastering job");
        CHECK(scalar(c, "SELECT count(*) FROM movie_version v WHERE v.format<>'2d' AND NOT EXISTS(SELECT 1 FROM mastering_job j WHERE j.output_version_id=v.id "
                        "AND j.state='approved' AND j.movie_id=v.movie_id AND j.format_code=v.format AND j.method=v.method AND j.due_at=v.approved_at);") == 0,
              "every premium master came from an approved job");
        CHECK(scalar(c, "SELECT count(*) FROM mastering_job j WHERE (SELECT count(*) FROM scheduled_event s WHERE s.kind='format.mastering_due' AND s.subject_id=j.id "
                        "AND s.state='pending' AND s.due_minute=j.due_at)<>(j.state='active');") == 0,
              "exactly one delivery is pending for every open job");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT j.id,j.starts_at,j.due_at FROM mastering_job j) WHERE due_at<=starts_at;") == 0, "work takes time");
        // Money: what studios paid for formats is what their agreements, jobs and rentals say.
        CHECK(scalar(c, "SELECT COALESCE(sum(l.debit_minor),0) FROM journal_line l JOIN account a ON a.id=l.account_id WHERE a.code='5600';") ==
                  scalar(c, "SELECT (SELECT COALESCE(sum(licence_minor),0) FROM technology_agreement)+(SELECT COALESCE(sum(cost_minor),0) FROM mastering_job)+"
                            "(SELECT COALESCE(sum(rental_minor),0) FROM capture_plan);"),
              "format costs equal licences, masters and rentals");
        CHECK(scalar(c, "SELECT count(*) FROM journal_line l JOIN account a ON a.id=l.account_id WHERE a.code='4500' AND l.credit_minor>0;") ==
                  scalar(c, "SELECT 2*(SELECT count(*) FROM technology_agreement)+(SELECT count(*) FROM capture_plan);"),
              "partners book every payment once");
        CHECK(scalar(c, "SELECT count(*) FROM technology_agreement a JOIN project p ON p.id=a.project_id WHERE p.lead_company_id<>a.licensee_id;") == 0,
              "producers license their own films");
        return true;
    }

    bool check_all(SqliteConnection& c, std::string& why) { return check_release_invariants(c, why) && check_format_invariants(c, why); }

    struct Saved
    {
        fs::path root;
        std::string uuid;
        std::int64_t big = 0;   // action, high budget, shot with 3D cameras
        std::int64_t small = 0; // romance, micro budget
        std::int64_t market = 0;
        std::int64_t capture_minor = 0;
    };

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

    /** One MVP career with two finished, unreleased player films, made once and copied by the cases that need it. */
    std::unique_ptr<Saved> g_saved;
    const Saved* saved_films(std::string& why)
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
            s->big = create_project(svc, "Copper Comet", "action", "high", why);
            s->small = create_project(svc, "Quiet Orchard", "romance", "micro", why);
            CHECK(s->big != 0 && s->small != 0, "projects: " + why);
            const ac::FormatOption before = option(svc, s->big, "3d");
            CHECK(before.can_capture && before.method == "conversion", "3D cameras can be rented in development: " + before.capture_reason);
            const std::int64_t cash_before = options_of(svc, s->big).available_minor;
            const ac::CommandResult cap = capture(svc, s->big, "3d");
            CHECK(cap.ok, "rent 3D cameras: " + cap.error_code + " " + cap.error);
            s->capture_minor = before.capture_minor;
            CHECK(options_of(svc, s->big).available_minor == cash_before - before.capture_minor, "the quoted rental is what is paid");
            for (const std::int64_t project : {s->big, s->small})
            {
                for (const char* kind : {"director", "writer", "lead_actor"})
                {
                    const std::string profession = std::string(kind) == "lead_actor" ? "actor" : kind;
                    const ac::CommandResult r = offer(svc, project, kind, 1, free_person(c, profession));
                    CHECK(r.ok, std::string("offer ") + kind + ": " + r.error_code + " " + r.error);
                }
            }
            REQUIRE(advance_days(svc, 8, why));
            CHECK(scalar(c, "SELECT count(*) FROM talent_contract WHERE status='active' AND project_id IN(" + n(s->big) + "," + n(s->small) + ");") == 6, "teams signed");
            for (std::int64_t d = 0; d < 1100; d += 7)
            {
                bool done = true;
                for (const std::int64_t project : {s->big, s->small})
                {
                    const std::string stage = stage_of(c, project);
                    if (stage == "release_ready") continue;
                    done = false;
                    CHECK(stage != "cancelled" && stage != "suspended", "production stopped at " + stage);
                    const bool script = scalar(c, "SELECT count(*) FROM script_revision WHERE project_id=" + n(project) + ";") > 0;
                    const bool drafting = scalar(c, "SELECT draft_due FROM project_plan WHERE project_id=" + n(project) + ";") == 1;
                    if (stage == "development" && script && !drafting)
                    {
                        const ac::CommandResult r = studio(svc, ac::StudioAction::Greenlight, project_args(project));
                        CHECK(r.ok, "greenlight: " + r.error_code + " " + r.error);
                    }
                }
                if (done)
                {
                    s->market = home_market(svc);
                    // Fix the running time: these cases are about formats, not script length.
                    return c.execute(("UPDATE movie_version SET runtime_minutes=118 WHERE movie_id IN(SELECT id FROM movie WHERE project_id IN(" + n(s->big) + "," +
                                      n(s->small) + "));").c_str()) &&
                           c.execute(("UPDATE movie SET runtime_minutes=118 WHERE project_id IN(" + n(s->big) + "," + n(s->small) + ");").c_str());
                }
                REQUIRE(advance_days(svc, 7, why));
            }
            why = "films did not finish";
            return false;
        }();
        if (!ok) return nullptr;
        g_saved = std::move(s);
        return g_saved.get();
    }

    /** Opens a private copy of a saved career. */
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

    bool release_at_home(ac::CareerService& svc, std::int64_t project, std::int64_t release, std::string& why)
    {
        const std::int64_t m = home_market(svc);
        const std::int64_t d = accepting_distributor(svc, project, m);
        CHECK(d > 0, "a distributor accepts the film");
        const ac::CommandResult r = plan_release(svc, project, release, {{m, d}});
        CHECK(r.ok, "plan release: " + r.error_code + " " + r.error);
        return true;
    }

    // =====================================================================
    // Tests
    // =====================================================================

    bool pf001_bootstrap(std::string& why)
    {
        CHECK(pc::latest_career_schema_version() == 31, "migration 031 is the latest");
        const fs::path root = fresh_dir("pf001");
        std::string uuid;
        std::string networks;
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
            uuid = svc.open_uuid();
            SqliteConnection& c = svc.writer();
            CHECK(text_scalar(c, "SELECT version||'/'||status FROM rule_version WHERE id=20;") == "t6-formats-1/provisional", "rules registered as provisional");
            CHECK(scalar(c, "SELECT count(*) FROM format_partner;") == 6 && scalar(c, "SELECT count(DISTINCT company_id) FROM format_partner;") == 6,
                  "one technology company per premium format");
            CHECK(scalar(c, "SELECT count(*) FROM company_role WHERE role='technology';") == 6, "technology is a company role");
            const std::int64_t markets = scalar(c, "SELECT count(*) FROM market;");
            CHECK(scalar(c, "SELECT count(*) FROM market_format;") == markets * 6, "every market has a price and an appetite for every format");
            CHECK(scalar(c, "SELECT count(*) FROM market_format WHERE price_bp<=10000;") == 0, "premium tickets cost more than standard ones");
            CHECK(scalar(c, "SELECT count(DISTINCT price_bp) FROM market_format WHERE format_code='3d';") > 1, "prices differ by market");
            CHECK(scalar(c, "SELECT count(*) FROM circuit_format;") > 0, "cinemas open with premium screens");
            CHECK(scalar(c, "SELECT count(*) FROM (SELECT circuit_id,sum(screens) AS s FROM circuit_format GROUP BY circuit_id) x JOIN cinema_circuit ci "
                            "ON ci.id=x.circuit_id WHERE x.s*2>ci.screens;") == 0, "at most half of a circuit's screens are premium");
            CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE kind='format.network_review' AND state='pending';") == 1, "one yearly review");
            networks = text_scalar(c, "SELECT group_concat(circuit_id||format_code||screens||'@'||effective_from) FROM circuit_format;");
            REQUIRE(check_format_invariants(c, why));
        }
        ac::CareerService again(root);
        std::string e;
        CHECK(again.open_career(uuid, &e), "reopen: " + e);
        SqliteConnection& c = again.writer();
        CHECK(text_scalar(c, "SELECT group_concat(circuit_id||format_code||screens||'@'||effective_from) FROM circuit_format;") == networks, "reopening changes nothing");
        CHECK(scalar(c, "SELECT count(*) FROM format_partner;") == 6 &&
                  scalar(c, "SELECT count(*) FROM scheduled_event WHERE kind='format.network_review' AND state='pending';") == 1,
              "partners and review are not duplicated");
        CHECK(!c.execute("UPDATE circuit_format SET screens=screens+1;"), "past networks cannot be rewritten");
        return true;
    }

    bool pf002_rules(std::string& why)
    {
        CHECK(ac::format_index("2d") == ac::kStandardFormat && ac::format_index("4dx") == ac::kFormatCount && ac::format_index("") == ac::kFormatCount,
              "format codes");
        for (std::size_t f = 1; f < ac::kFormatCount; ++f)
        {
            const ac::FormatRule& r = ac::format_rule(f);
            CHECK(ac::format_index(r.code) == f, std::string("round trip ") + r.code);
            CHECK(r.native_days <= r.convert_days && r.native_tickets <= r.convert_tickets, std::string("native work is never slower or dearer: ") + r.code);
        }
        CHECK(ac::kNativeRating > ac::kConversionRating, "native masters look better");
        CHECK(ac::licence_terms_bp(0) == 12'000 && ac::licence_terms_bp(10'000) == 8'000, "respected studios pay less");

        ac::MarketFormats market{};
        for (std::size_t f = 1; f < ac::kFormatCount; ++f) market[f] = ac::MarketFormat{13'000, 10'000};
        ac::FormatAmounts none{}, all{};
        const ac::FormatAmounts p0 = ac::premium_preferences("action", none, market);
        for (std::size_t f = 0; f < ac::kFormatCount; ++f) CHECK(p0[f] == 0, "no master, no premium audience");
        all.fill(10'000);
        const ac::FormatAmounts p1 = ac::premium_preferences("action", all, market);
        std::int64_t sum = 0;
        for (std::int64_t v : p1) sum += v;
        CHECK(p1[ac::kStandardFormat] == 0 && sum > 0 && sum <= ac::kMaxPremiumShareBp, "premium first choices stay under the cap: " + n(sum));
        for (std::size_t f = 1; f < ac::kFormatCount; ++f) market[f].appetite_bp = 20'000;
        const ac::FormatAmounts p2 = ac::premium_preferences("action", all, market);
        sum = 0;
        for (std::int64_t v : p2) sum += v;
        CHECK(sum <= ac::kMaxPremiumShareBp && sum > ac::kMaxPremiumShareBp - 10, "the cap binds when everything is wanted: " + n(sum));
        ac::FormatAmounts three_d{}, film{};
        three_d[ac::format_index("3d")] = 8'000;
        film[ac::format_index("film70")] = 8'000;
        const std::size_t i3 = ac::format_index("3d"), i70 = ac::format_index("film70");
        CHECK(ac::premium_preferences("action", three_d, market)[i3] > ac::premium_preferences("drama", three_d, market)[i3], "3D suits spectacle");
        CHECK(ac::premium_preferences("drama", film, market)[i70] > ac::premium_preferences("action", film, market)[i70], "large film stock suits drama");
        ac::FormatAmounts poor = three_d;
        poor[i3] = 3'000;
        CHECK(ac::premium_preferences("action", poor, market)[i3] < ac::premium_preferences("action", three_d, market)[i3], "a poor master draws fewer people");

        // Networks: nothing before launch, growing afterwards, never shrinking.
        for (std::int64_t circuit = 1; circuit <= 40; ++circuit)
        {
            for (std::size_t f = 1; f < ac::kFormatCount; ++f)
            {
                const ac::FormatRule& r = ac::format_rule(f);
                CHECK(ac::network_screens(7U, circuit, 300, f, r.launch_year - 1) == 0, "no screens before launch");
                std::int64_t last = 0;
                for (std::int64_t y = r.launch_year; y < r.launch_year + 25; ++y)
                {
                    const std::int64_t s = ac::network_screens(7U, circuit, 300, f, y);
                    CHECK(s >= last, "networks do not shrink");
                    last = s;
                }
                CHECK(ac::network_screens(7U, circuit, ac::kMinScreensForPremium - 1, f, 2026) == 0, "tiny circuits have no premium halls");
            }
        }
        return true;
    }

    /** Copies a career without premium films into a file with the schema 7 (T6.4) tables. */
    bool downgrade_to_7(const fs::path& from, const fs::path& to, std::string& why)
    {
        std::string e;
        SqliteConnection c;
        CHECK(c.open(plat::utf8_from_path(to)), "open target");
        persistence::sqlite::apply_sqlite_configuration(c, persistence::sqlite::SqliteDatabaseConfig::delete_full(), nullptr, &e);
        std::vector<pc::Migration> t64(pc::career_migrations().begin(), pc::career_migrations().begin() + 7);
        CHECK(pc::migrate_career_database(c, t64, std::string(), nullptr, &e), "migrate to 7: " + e);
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
        const std::string partners = "(SELECT company_id FROM src.format_partner UNION SELECT company_id FROM src.ancillary_buyer)";
        const std::map<std::string, std::string> where = {
            {"company", "id NOT IN " + partners},
            {"company_role", "company_id NOT IN " + partners},
            {"account", "company_id NOT IN " + partners + " AND code NOT IN('4600','4700','5700','5800','4810','4820','4830','4840','4850','4900','5900','5950')"},
            {"journal_entry", "company_id NOT IN " + partners},
            {"journal_line", "entry_id NOT IN(SELECT id FROM src.journal_entry WHERE company_id IN " + partners + ")"},
            {"rule_version", "id NOT IN(20,21,22,23)"},
            {"scheduled_event", "kind<>'format.network_review' AND kind NOT LIKE 'license.%' AND kind NOT LIKE 'streaming.%' AND kind NOT LIKE 'ancillary.%' AND kind NOT LIKE 'franchise.%'"},
        };
        const std::int64_t tables = scalar(c, "SELECT count(*) FROM main.sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%' AND name<>'migration_history';");
        for (std::int64_t i = 0; i < tables; ++i)
        {
            const std::string t = text_scalar(c, "SELECT name FROM main.sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%' AND name<>'migration_history' "
                                                 "ORDER BY name LIMIT 1 OFFSET " + n(i) + ";");
            const std::string cols = text_scalar(c, "SELECT group_concat(name,',') FROM (SELECT name FROM pragma_table_info('" + t + "') ORDER BY cid);");
            const auto w = where.find(t);
            const std::string filter = older_saves::without_returns(t, w == where.end() ? std::string() : w->second);
            std::string from_cols = older_saves::without_mega(cols); // T6.3: a film of a series is an ordinary film in an older game
            const std::string series = t == "project_plan" ? "origin_kind" : (t == "audience_snapshot" ? "source" : "");
            if (!series.empty())
            {
                from_cols.replace(from_cols.find(series), series.size(), "CASE " + series + " WHEN 'franchise' THEN '" + (t == "project_plan" ? "studio_concept" : "announcement") + "' ELSE " + series + " END");
            }
            CHECK(c.execute(("DELETE FROM main." + t + ";").c_str()) &&
                      c.execute(("INSERT INTO main." + t + "(" + cols + ") SELECT " + from_cols + " FROM src." + t + filter + ";").c_str()),
                  "copy " + t + ": " + c.last_error());
        }
        for (const std::string& sql : triggers) CHECK(c.execute(sql.c_str()), "trigger: " + c.last_error());
        CHECK(c.execute("COMMIT;"), "commit: " + c.last_error());
        CHECK(scalar(c, "SELECT count(*) FROM pragma_foreign_key_check;") == 0, "the schema 7 save is consistent");
        CHECK(scalar(c, "PRAGMA user_version;") == 7, "schema 7 file");
        return true;
    }

    bool pf003_upgrade_mid_run(std::string& why)
    {
        const fs::path root8 = fresh_dir("pf003_src");
        std::string uuid;
        std::int64_t run = 0, project = 0;
        {
            ac::CareerService svc(root8);
            REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
            uuid = svc.open_uuid();
            SqliteConnection& c = svc.writer();
            // Nobody can use premium formats, as in a T6.4 game.
            CHECK(c.execute("UPDATE format_partner SET available_from=available_from+1000000000;"), "no formats");
            CHECK(c.execute("UPDATE platform_profile SET launched_at=launched_at+1000000000;") && c.execute("DELETE FROM platform_subscribers;"), "no streaming");
            CHECK(c.execute("UPDATE company SET status='inactive' WHERE id IN(SELECT company_id FROM ancillary_buyer);"), "and nobody trades other rights");
            CHECK(c.execute("UPDATE historical_release SET audience_score=min(audience_score,30);"), "and nobody asks for old films in cinemas");
            project = create_project(svc, "Paper Lanterns", "action", "low", why);
            CHECK(project != 0, why);
            REQUIRE(staff_core(svc, project, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
            REQUIRE(produce(svc, project, why));
            const std::int64_t release = friday_after(svc, 21);
            REQUIRE(release_at_home(svc, project, release, why));
            run = run_of(c, project);
            REQUIRE(advance_to(svc, release + 9 * kDay + 600, why));
            CHECK(run_status(c, run) == "playing" && scalar(c, "SELECT count(*) FROM movie_version WHERE format<>'2d';") == 0, "a standard film mid-run");
        }
        const fs::path root7 = fresh_dir("pf003_t64");
        fs::create_directories(root7 / uuid);
        REQUIRE(downgrade_to_7(root8 / uuid / "career.sqlite3", root7 / uuid / "career.sqlite3", why));
        std::string before;
        const std::string digest =
            "SELECT (SELECT count(*)||':'||sum(gross_minor)||':'||sum(sold)||':'||sum(capacity) FROM show_day)||'/'||(SELECT count(*)||':'||sum(gross_minor) FROM booking_hour)"
            "||'/'||(SELECT count(*)||':'||sum(gross_minor) FROM booking_day)||'/'||(SELECT count(*)||':'||sum(screens) FROM programme_week)||'/'||"
            "(SELECT count(*)||':'||sum(runtime_minutes)||':'||sum(id) FROM movie_version)||'/'||(SELECT count(*)||':'||COALESCE(sum(gross_minor),0) FROM settlement);";
        {
            SqliteConnection c;
            CHECK(c.open(plat::utf8_from_path(root7 / uuid / "career.sqlite3")), "open schema 7");
            before = text_scalar(c, digest);
            CHECK(!before.empty(), "digest");
        }
        ac::CareerService svc(root7);
        std::string e;
        CHECK(svc.open_career(uuid, &e), "open T6.4 save: " + e);
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "PRAGMA user_version;") == 31, "upgraded to schema 31");
        CHECK(text_scalar(c, digest) == before, "no show day, booking, programme or version is lost: " + before + " vs " + text_scalar(c, digest));
        CHECK(scalar(c, "SELECT (SELECT count(*) FROM show_day WHERE format<>'2d')+(SELECT count(*) FROM booking_day WHERE format<>'2d')+"
                        "(SELECT count(*) FROM programme_week WHERE format<>'2d')+(SELECT count(*) FROM movie_version WHERE method<>'original');") == 0,
              "history becomes standard format");
        CHECK(scalar(c, "SELECT count(*) FROM format_partner;") == 6 && scalar(c, "SELECT count(*) FROM circuit_format;") > 0, "formats arrive");
        CHECK(!c.execute(("UPDATE show_day SET sold=sold+1 WHERE run_id=" + n(run) + " AND recognized_at IS NOT NULL;").c_str()), "recognised days are still frozen");
        REQUIRE(check_all(c, why));
        // The film picks up a master in the middle of its run and finishes normally.
        const ac::CommandResult r = master(svc, project, "premium_av");
        CHECK(r.ok, "order a master on the upgraded save: " + r.error_code + " " + r.error);
        REQUIRE(advance_until(svc, [&] { return run_status(c, run) == "completed"; }, 120, why));
        REQUIRE(check_all(c, why));
        return true;
    }

    bool pf004_order_validation(std::string& why)
    {
        const Saved* s = saved_films(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "pf004", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t player = player_of(*svc);
        const std::uint64_t untouched = fingerprint_of(*svc);
        auto code = [](const ac::CommandResult& r) { return r.ok ? std::string("ok") : r.error_code; };

        CHECK(code(master(*svc, s->big, "4dx")) == "invalid_command" && code(master(*svc, s->big, "2d")) == "invalid_command" &&
                  code(master(*svc, s->big, "")) == "invalid_command",
              "unknown and standard formats are refused");
        CHECK(code(master(*svc, 999999, "3d")) == "not_found", "unknown project");
        const std::int64_t npc = scalar(c, "SELECT id FROM project WHERE lead_company_id<>" + n(player) + " AND stage NOT IN('cancelled','catalogue') ORDER BY id LIMIT 1;");
        CHECK(npc > 0 && code(master(*svc, npc, "3d")) == "not_owner" && code(capture(*svc, npc, "3d")) == "not_owner", "another studio's film");
        CHECK(code(capture(*svc, s->big, "large")) == "invalid_stage", "cameras cannot be rented after the shoot");
        CHECK(code(capture(*svc, s->big, "3d")) == "invalid_command", "cameras cannot be rented twice");
        CHECK(code(capture(*svc, s->big, "premium_av")) == "invalid_command", "formats without cameras");
        CHECK(fingerprint_of(*svc) == untouched, "refused orders change nothing");

        const std::int64_t fresh = create_project(*svc, "Salt and Iron", "fantasy", "low", why);
        CHECK(fresh != 0 && code(master(*svc, fresh, "3d")) == "invalid_stage", "no master before the film is finished");

        // Length: 185 minutes suits 3D (200) and Premium Hall (205) but not Giant Screen, Motion Seats, Panoramic or 70mm.
        CHECK(c.execute(("UPDATE movie_version SET runtime_minutes=185 WHERE format='2d' AND movie_id=(SELECT id FROM movie WHERE project_id=" + n(s->small) + ");").c_str()),
              "long film");
        CHECK(c.execute(("UPDATE movie SET runtime_minutes=185 WHERE project_id=" + n(s->small) + ";").c_str()), "and its own record says so");
        for (const char* f : {"large", "motion", "panoramic", "film70"})
        {
            const ac::CommandResult r = master(*svc, s->small, f);
            CHECK(!r.ok && r.error.find("185 minutes") != std::string::npos, std::string(f) + " refuses a 185-minute film: " + r.error);
        }
        CHECK(option(*svc, s->small, "premium_av").can_order, "Premium Hall takes it");

        // The quote is the price, booked under the project and never twice.
        const ac::FormatOption q = option(*svc, s->big, "3d");
        const std::int64_t cash = options_of(*svc, s->big).available_minor;
        CHECK(q.can_order && q.method == "native" && q.capture_ordered, "the 3D shoot leads to a native master");
        const ac::CommandResult ok = master(*svc, s->big, "3d");
        CHECK(ok.ok, "order: " + ok.error_code + " " + ok.error);
        CHECK(options_of(*svc, s->big).available_minor == cash - q.licence_minor - q.mastering_minor, "the quoted price is what is paid");
        CHECK(format_spend(c, player, s->big) == s->capture_minor + q.licence_minor + q.mastering_minor, "all format costs belong to the film");
        CHECK(code(master(*svc, s->big, "3d")) == "invalid_command", "one master per format");
        CHECK(scalar(c, "SELECT due_at FROM mastering_job WHERE id=" + n(ok.entity_id) + ";") == q.ready_at, "delivered when quoted");
        const ac::FormatOption converted = option(*svc, s->small, "3d");
        CHECK(converted.method == "conversion" && converted.ready_at > q.ready_at, "a conversion takes longer");
        CHECK(!c.execute("UPDATE technology_agreement SET licence_minor=1;") && !c.execute("DELETE FROM technology_agreement;"), "signed licences are immutable");

        // Money: with one unit less than the price nothing is signed.
        const ac::FormatOption dear = option(*svc, s->big, "large");
        const std::int64_t available = options_of(*svc, s->big).available_minor;
        std::string e;
        CHECK(pc::pay_expense(c, player, options_of(*svc, s->big).currency, pc::kAccountMarketing, available - dear.licence_minor - dear.mastering_minor + 1, "test:drain",
                              "test", "Test spending", state_of(*svc).current_minute, std::nullopt, nullptr, &e), "drain: " + e);
        const std::uint64_t poor = fingerprint_of(*svc);
        CHECK(code(master(*svc, s->big, "large")) == "insufficient_funds", "a studio cannot order what it cannot pay for");
        CHECK(fingerprint_of(*svc) == poor && scalar(c, "SELECT count(*) FROM technology_agreement WHERE project_id=" + n(s->big) + ";") == 1,
              "the licence is not signed when the master cannot be paid");
        REQUIRE(check_format_invariants(c, why));
        return true;
    }

    bool pf005_jobs_and_queue(std::string& why)
    {
        const Saved* s = saved_films(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "pf005", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t now = state_of(*svc).current_minute;
        std::map<std::string, std::int64_t> promised;
        for (std::size_t f = 1; f < ac::kFormatCount; ++f)
        {
            const std::string code = ac::format_rule(f).code;
            const ac::FormatOption o = option(*svc, s->big, code);
            const ac::CommandResult r = master(*svc, s->big, code);
            CHECK(r.ok, "order " + code + ": " + r.error_code + " " + r.error);
            promised[code] = o.ready_at;
        }
        REQUIRE(check_format_invariants(c, why));
        REQUIRE(advance_days(*svc, 120, why));
        std::int64_t reworked = 0;
        for (const auto& [code, due] : promised)
        {
            const std::string where = " FROM mastering_job WHERE project_id=" + n(s->big) + " AND format_code='" + code + "';";
            const std::int64_t reworks = scalar(c, "SELECT reworks" + where);
            CHECK(text_scalar(c, "SELECT state" + where) == "approved" && reworks >= 0 && reworks <= 1, code + " approved after at most one rework");
            CHECK(scalar(c, "SELECT due_at" + where) == due + reworks * ac::kReworkDays * kDay, code + " arrives on time, or ten days later after a rework");
            reworked += reworks;
            const std::int64_t rating = scalar(c, "SELECT v.presentation FROM movie_version v JOIN mastering_job j ON j.output_version_id=v.id WHERE j.project_id=" +
                                                      n(s->big) + " AND j.format_code='" + code + "';");
            CHECK(rating > 0 && rating <= 10'000, code + " rated");
            if (code == "3d") CHECK(rating >= ac::kNativeRating - ac::kNativeSpread, "native 3D is rated highly");
        }
        CHECK(inbox_count(c, "format.approved") == 6 && inbox_count(c, "format.rework") == reworked, "the producer hears about every delivery and rework");
        CHECK(text_scalar(c, "SELECT group_concat(DISTINCT method) FROM (SELECT method FROM movie_version WHERE movie_id=(SELECT id FROM movie WHERE project_id=" + n(s->big) +
                                 ") ORDER BY method);") == "conversion,mastering,native,original",
              "each master records how it was made");
        REQUIRE(check_format_invariants(c, why));

        // A partner with every team busy starts later. Fixture jobs stand in for other studios' films.
        auto busy = fork(*s, "pf005_queue", why);
        if (!busy) return false;
        SqliteConnection& b = busy->writer();
        const ac::FormatOption idle = option(*busy, s->big, "large");
        CHECK(idle.starts_at == now, "an idle partner starts at once");
        CHECK(b.execute("PRAGMA foreign_keys=OFF;"), "fixture");
        const std::int64_t teams = ac::format_rule(ac::format_index("large")).partner_teams;
        std::int64_t first_free = 0;
        for (std::int64_t i = 0; i < teams; ++i)
        {
            const std::int64_t due = now + (20 + 5 * i) * kDay;
            if (i == 0) first_free = due;
            CHECK(option(*busy, s->big, "large").starts_at == now, "a free team is left");
            CHECK(b.execute(("INSERT INTO mastering_job(agreement_id,project_id,movie_id,partner_id,format_code,method,source_version_id,cost_minor,currency_code,ordered_at,"
                             "starts_at,due_at,state) SELECT 900001+" + n(i) + ",900001+" + n(i) + ",1,company_id,'large','conversion',1,1,'XXX'," + n(now) + "," + n(now) +
                             "," + n(due) + ",'active' FROM format_partner WHERE format_code='large';").c_str()),
                  "busy team: " + b.last_error());
        }
        const ac::FormatOption queued = option(*busy, s->big, "large");
        CHECK(queued.starts_at == first_free && queued.ready_at == idle.ready_at + 20 * kDay, "the film waits for the first team to finish");
        return true;
    }

    bool pf006_theatrical(std::string& why)
    {
        const Saved* s = saved_films(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "pf006", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::vector<std::string> formats = {"3d", "large", "premium_av", "motion"};
        for (const std::string& f : formats) CHECK(master(*svc, s->big, f).ok, "order " + f);
        REQUIRE(advance_until(*svc, [&] { return scalar(c, "SELECT count(*) FROM mastering_job WHERE project_id=" + n(s->big) + " AND state='active';") == 0; }, 90, why));
        const std::int64_t release = friday_after(*svc, 21);
        REQUIRE(release_at_home(*svc, s->big, release, why));
        const std::int64_t run = run_of(c, s->big);
        const std::string mine = " run_id=" + n(run) + " ";
        std::int64_t checks = 0;
        for (std::int64_t day = 0; day < 200 && run_status(c, run) != "completed"; day += 3)
        {
            REQUIRE(advance_days(*svc, 3, why));
            REQUIRE(check_format_invariants(c, why));
            ++checks;
        }
        CHECK(run_status(c, run) == "completed" && checks > 5, "the run completes");
        REQUIRE(check_all(c, why));
        for (const std::string& f : formats)
        {
            const std::int64_t screens = scalar(c, "SELECT COALESCE(sum(cf.screens),0) FROM circuit_format cf JOIN cinema_circuit ci ON ci.id=cf.circuit_id WHERE ci.market_id=" +
                                                       n(s->market) + " AND cf.format_code='" + f + "';");
            const std::int64_t gross = scalar(c, "SELECT COALESCE(sum(gross_minor),0) FROM show_day WHERE" + mine + "AND format='" + f + "';");
            if (screens > 0) CHECK(gross > 0, f + " screens sell tickets");
            else CHECK(gross == 0, f + " has no screens at home");
        }
        // Price: the market's standard price times the market's premium, on the same days.
        CHECK(scalar(c, "SELECT count(*) FROM show_day p JOIN show_day d ON d.run_id=p.run_id AND d.market_id=p.market_id AND d.day=p.day AND d.format='2d' JOIN market_format mf "
                        "ON mf.market_id=p.market_id AND mf.format_code=p.format WHERE p.format<>'2d' AND p.run_id=" + n(run) + " AND p.price_minor<>d.price_minor*mf.price_bp/10000;") == 0,
              "premium prices follow the market's premium");
        const std::int64_t premium = scalar(c, "SELECT sum(gross_minor) FROM show_day WHERE" + mine + "AND format<>'2d';");
        const std::int64_t total = scalar(c, "SELECT sum(gross_minor) FROM show_day WHERE" + mine + ";");
        CHECK(premium * 100 > total * 5 && premium * 100 < total * 90, "premium is a visible part of the gross: " + n(premium * 100 / total) + "%");
        CHECK(scalar(c, "SELECT costs_minor FROM release_run WHERE id=" + n(run) + ";") >= format_spend(c, player_of(*svc), s->big), "the verdict counts format costs");
        std::printf("       premium share of gross %lld%%, admissions %lld%%\n", (long long)(premium * 100 / total),
                    (long long)(scalar(c, "SELECT sum(CASE WHEN format<>'2d' THEN admissions ELSE 0 END)*100/sum(admissions) FROM show_day WHERE" + mine + ";")));
        return true;
    }

    struct Outcome
    {
        std::int64_t opening_demand = 0, demand = 0, admissions = 0, gross = 0, receipts = 0, spend = 0;
    };

    /**
     * Two copies of the same career order the same masters and release on the same day. In one of them the
     * masters are withdrawn before release, so the only difference is what the cinemas can show.
     */
    bool compare(const Saved& s, std::int64_t project, const std::string& name, const std::vector<std::string>& formats, Outcome& with, Outcome& without, std::string& why)
    {
        for (int variant = 0; variant < 2; ++variant)
        {
            auto svc = fork(s, name + n(variant), why);
            if (!svc) return false;
            SqliteConnection& c = svc->writer();
            const std::int64_t before = format_spend(c, player_of(*svc), project);
            for (const std::string& f : formats) CHECK(master(*svc, project, f).ok, "order " + f);
            REQUIRE(advance_days(*svc, 60, why));
            CHECK(scalar(c, "SELECT count(*) FROM mastering_job WHERE project_id=" + n(project) + " AND state='active';") == 0, "masters delivered");
            if (variant == 1)
            {
                CHECK(c.execute("PRAGMA foreign_keys=OFF;") &&
                          c.execute(("DELETE FROM movie_version WHERE format<>'2d' AND movie_id=(SELECT id FROM movie WHERE project_id=" + n(project) + ");").c_str()),
                      "withdraw masters");
            }
            const std::int64_t release = friday_after(*svc, 21);
            REQUIRE(release_at_home(*svc, project, release, why));
            const std::int64_t run = run_of(c, project);
            REQUIRE(advance_until(*svc, [&] { return run_status(c, run) == "completed"; }, 200, why));
            Outcome& o = variant == 0 ? with : without;
            const std::string where = " FROM show_day WHERE run_id=" + n(run);
            o.opening_demand = scalar(c, "SELECT sum(demand)" + where + " AND day=" + n(release) + ";");
            o.demand = scalar(c, "SELECT sum(demand)" + where + ";");
            o.admissions = scalar(c, "SELECT sum(admissions)" + where + ";");
            o.gross = scalar(c, "SELECT sum(gross_minor)" + where + ";");
            o.receipts = scalar(c, "SELECT producer_receipts_minor FROM release_run WHERE id=" + n(run) + ";");
            o.spend = format_spend(c, player_of(*svc), project) - before;
        }
        std::printf("       %s: opening demand %lld/%lld, admissions %lld/%lld, gross %lld/%lld, receipts %lld/%lld, formats cost %lld\n", name.c_str(),
                    (long long)with.opening_demand, (long long)without.opening_demand, (long long)with.admissions, (long long)without.admissions, (long long)with.gross,
                    (long long)without.gross, (long long)with.receipts, (long long)without.receipts, (long long)with.spend);
        return true;
    }

    bool pf007_value(std::string& why)
    {
        const Saved* s = saved_films(why);
        if (s == nullptr) return false;
        Outcome with, without;
        REQUIRE(compare(*s, s->big, "pf007_big", {"3d", "premium_av"}, with, without, why));
        CHECK(std::llabs(with.admissions - without.admissions) * 100 <= without.admissions * 10, "formats do not multiply the audience");
        CHECK(with.gross > without.gross, "the same audience pays more");
        // How many have to come is what the rules say; how many came depends on the films of that month.
        const std::int64_t needed = with.receipts > without.receipts ? with.admissions * with.spend / (with.receipts - without.receipts) : 0;
        std::printf("       formats pay off from %lld people on\n", (long long)needed);
        CHECK(needed > 2'000'000 && needed < 6'000'000, "premium formats pay off for a spectacle with an audience: " + n(needed));
        Outcome small_with, small_without;
        REQUIRE(compare(*s, s->small, "pf007_small", {"3d", "large"}, small_with, small_without, why));
        CHECK(small_with.receipts - small_with.spend < small_without.receipts, "a small romance does not earn back a conversion");
        return true;
    }

    bool pf008_late_master(std::string& why)
    {
        const Saved* s = saved_films(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "pf008", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t release = friday_after(*svc, 21);
        REQUIRE(release_at_home(*svc, s->big, release, why));
        const std::int64_t run = run_of(c, s->big);
        REQUIRE(advance_to(*svc, release + 2 * kDay + 600, why));
        CHECK(scalar(c, "SELECT count(*) FROM show_day WHERE run_id=" + n(run) + " AND format<>'2d';") == 0, "no premium shows without a master");
        CHECK(master(*svc, s->big, "premium_av").ok, "order while the film plays");
        REQUIRE(advance_until(*svc, [&] { return run_status(c, run) == "completed"; }, 200, why));
        const std::int64_t approved = scalar(c, "SELECT approved_at FROM movie_version WHERE format='premium_av' AND movie_id=(SELECT id FROM movie WHERE project_id=" + n(s->big) + ");");
        const std::int64_t first = scalar(c, "SELECT min(day) FROM show_day WHERE run_id=" + n(run) + " AND format='premium_av';");
        CHECK(approved > release && first > approved && first - approved <= 14 * kDay, "the film enters premium halls in a later programme week");
        CHECK(cal::weekday_from_minute(first) == ac::kWeekdayFriday, "programme weeks start on Friday");
        CHECK(master(*svc, s->big, "large").ok, "a finished film can still be mastered, for a return to cinemas");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool pf009_determinism(std::string& why)
    {
        const Saved* s = saved_films(why);
        if (s == nullptr) return false;
        std::vector<std::uint64_t> prints;
        for (int variant = 0; variant < 3; ++variant)
        {
            const std::string name = "pf009_" + n(variant);
            std::int64_t target = 0;
            {
                auto svc = fork(*s, name, why);
                if (!svc) return false;
                const std::int64_t release = friday_after(*svc, 35);
                for (const char* f : {"3d", "large", "motion"}) CHECK(master(*svc, s->big, f).ok, "order");
                REQUIRE(release_at_home(*svc, s->big, release, why));
                target = release + 30 * kDay;
                if (variant == 0)
                {
                    while (state_of(*svc).current_minute < target) REQUIRE(advance_to(*svc, std::min(target, state_of(*svc).current_minute + kDay), why));
                }
                else
                {
                    REQUIRE(advance_to(*svc, variant == 1 ? target : release + kDay + 700, why));
                }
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
        CHECK(prints[0] == prints[2], "save, close and reopen in the opening weekend changes nothing");
        return true;
    }

    bool pf010_read_models(std::string& why)
    {
        const Saved* s = saved_films(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "pf010", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t release = friday_after(*svc, 42);
        for (const char* f : {"3d", "premium_av"}) CHECK(master(*svc, s->big, f).ok, "order");
        CHECK(master(*svc, s->small, "premium_av").ok, "order for the small film");
        const pc::QueryPage open_jobs = query(*svc, "mastering_jobs", 0, "active");
        CHECK(open_jobs.ok && open_jobs.total == 3, "open jobs listed: " + open_jobs.error);
        REQUIRE(release_at_home(*svc, s->big, release, why));
        const std::int64_t run = run_of(c, s->big);
        REQUIRE(advance_to(*svc, release + 12 * kDay + 60, why));

        const pc::QueryPage formats = query(*svc, "formats");
        CHECK(formats.ok && formats.total == 6 && text_of(formats.rows[0], "code") == "3d" && int_of(formats.rows[0], "launched") == 1 &&
                  int_of(formats.rows[0], "screens") > 0 && int_of(formats.rows[0], "partner_id") > 0,
              "format catalogue: " + formats.error);
        const pc::QueryPage nets = query(*svc, "format_networks", 0, "", s->market);
        CHECK(nets.ok && nets.total == 6 && int_of(nets.rows[0], "ticket_price_minor") > 0, "home networks: " + nets.error);
        CHECK(query(*svc, "format_networks", 0, "3d").total == scalar(c, "SELECT count(*) FROM market;"), "one network per market");
        std::int64_t world = 0;
        for (const pc::QueryRow& r : query(*svc, "format_networks", 0, "3d").rows) world += int_of(r, "screens");
        CHECK(world == int_of(formats.rows[0], "screens"), "networks add up to the catalogue");
        std::int64_t premium_screens = 0, by_format = 0;
        for (const pc::QueryRow& r : query(*svc, "circuits", 0, "", s->market).rows) premium_screens += int_of(r, "premium_screens");
        for (const pc::QueryRow& r : nets.rows) by_format += int_of(r, "screens");
        CHECK(premium_screens == by_format && by_format > 0, "circuits show their premium screens");

        const pc::QueryPage split = query(*svc, "box_office_formats", run);
        std::int64_t gross = 0, admissions = 0;
        for (const pc::QueryRow& r : split.rows)
        {
            gross += int_of(r, "gross_minor");
            admissions += int_of(r, "admissions");
        }
        CHECK(split.ok && split.total == 3 && text_of(split.rows[0], "code") == "2d", "box office by format: " + split.error + " rows " + n(split.total));
        CHECK(gross == scalar(c, "SELECT sum(gross_total_minor) FROM release_market WHERE run_id=" + n(run) + ";") &&
                  admissions == scalar(c, "SELECT sum(admissions_total) FROM release_market WHERE run_id=" + n(run) + ";"),
              "formats add up to the film's box office");
        const pc::QueryPage chart = query(*svc, "box_office_formats", 0, "premium", s->market);
        CHECK(chart.ok && chart.total >= 2, "premium chart");
        for (const pc::QueryRow& r : chart.rows) CHECK(text_of(r, "code") != "2d", "the premium chart leaves out standard shows");

        const pc::QueryPage daily = query(*svc, "box_office_daily", run, "final");
        CHECK(daily.ok && daily.total == scalar(c, "SELECT count(*) FROM (SELECT DISTINCT market_id,day FROM show_day WHERE run_id=" + n(run) + " AND recognized_at IS NOT NULL);"),
              "one box office row per finished day: " + n(daily.total));
        std::int64_t day_gross = 0, day_premium = 0;
        for (const pc::QueryRow& r : daily.rows)
        {
            day_gross += int_of(r, "gross_minor");
            day_premium += int_of(r, "premium_gross_minor");
        }
        CHECK(day_gross == gross && day_premium > 0 && day_premium < day_gross, "daily rows sum over formats");
        const pc::QueryPage book = query(*svc, "cinebook", run);
        CHECK(book.ok && book.total > 0, "bookings: " + book.error);
        std::map<std::int64_t, int> seen;
        for (const pc::QueryRow& r : book.rows) CHECK(++seen[int_of(r, "played_at")] == 1, "one booking row per day");
        const pc::QueryPage programme = query(*svc, "programme", run);
        bool premium_row = false;
        for (const pc::QueryRow& r : programme.rows) premium_row = premium_row || text_of(r, "format") == "3d";
        CHECK(programme.ok && premium_row, "the programme names the format: " + programme.error);
        const std::int64_t movie = scalar(c, "SELECT id FROM movie WHERE project_id=" + n(s->big) + ";");
        const pc::QueryPage versions = query(*svc, "movie_versions", movie);
        CHECK(versions.ok && versions.total == 3 && int_of(versions.rows[1], "rating") > 0, "approved versions: " + versions.error);

        // Rivals' costs and plans stay private; no hidden figure leaks into a public list.
        CHECK(query(*svc, "mastering_jobs").total == 3, "only the player's own jobs");
        const std::int64_t npc = scalar(c, "SELECT id FROM project WHERE lead_company_id<>" + n(player_of(*svc)) + " ORDER BY id LIMIT 1;");
        ac::FormatOptions o;
        CHECK(ac::format_options(c, player_of(*svc), npc, state_of(*svc).current_minute, o, nullptr) && o.project_id == 0 && o.formats.empty(),
              "no options for another studio's film");
        for (const char* kind : {"formats", "format_networks", "box_office_formats", "movie_versions"})
        {
            const pc::QueryPage p = query(*svc, kind);
            CHECK(p.ok && !p.rows.empty(), std::string(kind) + ": " + p.error);
            for (const auto& kv : p.rows[0])
            {
                for (const char* secret : {"quality", "hidden", "satisfaction", "demand", "cost", "licence", "budget", "wom"})
                {
                    CHECK(kv.first.find(secret) == std::string::npos, std::string(kind) + " exposes " + kv.first);
                }
            }
        }
        return true;
    }

    bool pf011_era(std::string& why)
    {
        // A career that starts before two of the technologies exist.
        ac::CareerService svc(fresh_dir("pf011"));
        dc::CareerSetup st = setup(dc::WorldSize::Tiny, dc::CapitalTier::Major);
        st.start_year = 2009;
        REQUIRE(create(svc, st, why));
        SqliteConnection& c = svc.writer();
        CHECK(c.execute("UPDATE archive_rule SET keep_years=0 WHERE id=1;"), "every payment of these years stays, to be checked"); // the world is the same (LC-002)
        const std::int64_t project = create_project(svc, "Tin Horizon", "science_fiction", "mid", why);
        CHECK(project != 0, why);
        CHECK(!option(svc, project, "motion").launched && !option(svc, project, "panoramic").launched && option(svc, project, "3d").launched, "launch years apply");
        const ac::CommandResult early = capture(svc, project, "panoramic");
        CHECK(!early.ok && early.error.find("not launched") != std::string::npos, "a technology cannot be used before it exists: " + early.error);
        CHECK(scalar(c, "SELECT count(*) FROM circuit_format WHERE format_code IN('motion','panoramic');") == 0, "no screens before launch");
        const std::int64_t screens_2009 = scalar(c, "SELECT sum(screens) FROM circuit_format;");
        REQUIRE(advance_to(svc, cal::minute_from_date(cal::CivilDate{2010, 1U, 3U}), why));
        CHECK(option(svc, project, "motion").launched && !option(svc, project, "panoramic").launched, "Motion Seats launch in 2010");
        CHECK(inbox_count(c, "format.launched") == 1, "the launch is announced once");
        REQUIRE(advance_to(svc, cal::minute_from_date(cal::CivilDate{2012, 1U, 3U}), why));
        const std::string current = "SELECT sum(cf.screens) FROM circuit_format cf WHERE cf.effective_from=(SELECT max(x.effective_from) FROM circuit_format x WHERE "
                                    "x.circuit_id=cf.circuit_id AND x.format_code=cf.format_code)";
        CHECK(scalar(c, current + ";") >= screens_2009, "networks grow");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT cf.circuit_id AS k,sum(cf.screens) AS s FROM circuit_format cf WHERE cf.effective_from=(SELECT max(x.effective_from) "
                        "FROM circuit_format x WHERE x.circuit_id=cf.circuit_id AND x.format_code=cf.format_code) GROUP BY 1) y JOIN cinema_circuit ci ON ci.id=y.k "
                        "WHERE y.s*2>ci.screens;") == 0,
              "still at most half of a circuit's screens");
        CHECK(inbox_count(c, "format.launched") == 1, "no repeated announcements");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool pf012_npc_world(std::string& why)
    {
        ac::CareerService svc(fresh_dir("pf012"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established, 4242U), why));
        SqliteConnection& c = svc.writer();
        CHECK(c.execute("UPDATE archive_rule SET keep_years=0 WHERE id=1;"), "every payment of these years stays, to be checked"); // the world is the same (LC-002)
        const auto t0 = std::chrono::steady_clock::now();
        for (int month = 0; month < 30; ++month) REQUIRE(advance_days(svc, 30, why));
        const double ms = elapsed_ms(t0);
        REQUIRE(check_all(c, why));
        const std::int64_t licences = scalar(c, "SELECT count(*) FROM technology_agreement;");
        const std::int64_t rentals = scalar(c, "SELECT count(*) FROM capture_plan;");
        const std::int64_t reworks = scalar(c, "SELECT sum(reworks) FROM mastering_job;");
        CHECK(licences >= 5 && rentals >= 1, "NPC studios use premium formats: " + n(licences) + " licences, " + n(rentals) + " rentals");
        CHECK(scalar(c, "SELECT count(DISTINCT licensee_id) FROM technology_agreement;") >= 3, "several studios do");
        CHECK(scalar(c, "SELECT count(*) FROM technology_agreement a JOIN project p ON p.id=a.project_id JOIN project_plan pp ON pp.project_id=p.id WHERE pp.budget_tier IN('micro','low');") == 0,
              "NPC studios do not convert small films");
        const std::int64_t share = scalar(c, "SELECT sum(CASE WHEN format<>'2d' THEN gross_minor ELSE 0 END)*100/sum(gross_minor) FROM show_day WHERE recognized_at IS NOT NULL "
                                             "AND run_id IN(SELECT r.id FROM release_run r JOIN technology_agreement a ON a.project_id=r.project_id);");
        CHECK(share >= 5 && share <= 75, "premium is a plausible share of those films' gross: " + n(share) + "%");
        CHECK(scalar(c, "SELECT count(*) FROM inbox_item WHERE kind IN('format.rework','format.approved') AND company_id=" + kPlayer + ";") == 0,
              "the player hears nothing about rivals' masters");
        std::printf("       30 months in %.0f ms: %lld licences, %lld native shoots, %lld reworks, %lld%% of licensed films' gross is premium\n", ms, (long long)licences,
                    (long long)rentals, (long long)reworks, (long long)share);
        return true;
    }

    // ------------------------------------------------------------------ runner

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)(std::string&);
    };

    const TestCase kTests[] = {
        {"PF-001", "partners, prices, premium screens and the yearly review; reopening adds nothing", pf001_bootstrap},
        {"PF-002", "preference, licence and network rules", pf002_rules},
        {"PF-003", "a schema 7 save upgrades in the middle of a release and finishes", pf003_upgrade_mid_run},
        {"PF-004", "camera and master orders: owner, stage, length, price, funds and duplicates", pf004_order_validation},
        {"PF-005", "masters are delivered, reworked at most once and queued behind busy teams", pf005_jobs_and_queue},
        {"PF-006", "a release in five formats: screens, prices, receipts and settlements add up", pf006_theatrical},
        {"PF-007", "formats raise the price paid, not the audience; small films lose money on them", pf007_value},
        {"PF-008", "a master finished during the run joins a later programme week", pf008_late_master},
        {"PF-009", "daily steps, one jump and reopen give the same world with premium formats", pf009_determinism},
        {"PF-010", "format read models: sums, privacy and no hidden figures", pf010_read_models},
        {"PF-011", "technologies launch in their year and networks grow", pf011_era},
        {"PF-012", "NPC studios shoot for, license and release premium formats for 30 months", pf012_npc_world},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_formats_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
    if (argc > 1 && argv[1][0] != '\0') g_test_dir = plat::path_from_utf8(argv[1]);
    if (argc > 2) g_only = argv[2];
    fs::remove_all(g_test_dir, ec);
    fs::create_directories(g_test_dir, ec);

    int failures = 0;
    int ran = 0;
    for (const TestCase& t : kTests)
    {
        // The filter may name several ids, e.g. "PF-001,PF-002".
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
    std::printf("\n%d/%d formats tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
