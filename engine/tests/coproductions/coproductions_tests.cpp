// T7.19 films two studios make together (CP-001 ..).
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally ids (CP-001,CP-004) as argv[2].

#include "../../src/application/career/career_outcomes.h"
#include "../../src/application/career/career_service.h"
#include "../../src/application/career/coproductions.h"
#include "../../src/application/career/finance_reports.h"
#include "../../src/application/career/franchises.h"
#include "../../src/application/career/long_term.h"
#include "../../src/application/career/career_world_builder.h"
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

    dc::CareerSetup setup(dc::WorldSize size, dc::CapitalTier capital, std::uint32_t seed = 2026U, const std::string& home = "IND")
    {
        dc::CareerSetup s;
        s.studio_name = "Lantern Hall Pictures";
        s.founder_name = "Avel Moreno";
        s.home_market_code = home;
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


    std::int64_t player_of(ac::CareerService& svc) { return state_of(svc).player_company_id; }

    /** The first Friday at least `days` days after now (00:00). */
    std::int64_t friday_after(ac::CareerService& svc, std::int64_t days)
    {
        std::int64_t d = cal::start_of_day(state_of(svc).current_minute) + days * kDay;
        while (cal::weekday_from_minute(d) != ac::kWeekdayFriday) d += kDay;
        return d;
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

    std::int64_t home_market(ac::CareerService& svc)
    {
        return scalar(svc.writer(), "SELECT home_market_id FROM company WHERE id=" + n(player_of(svc)) + ";");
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
    // Partners
    // =====================================================================

    std::string code(const ac::CommandResult& r) { return r.ok ? std::string("ok") : r.error_code; }

    std::int64_t market_of(SqliteConnection& c, const std::string& code) { return scalar(c, "SELECT id FROM market WHERE code='" + code + "';"); }

    std::int64_t cash_of(ac::CareerService& svc, std::int64_t company)
    {
        std::int64_t cash = 0;
        pc::cash_balance(svc.writer(), company, text_scalar(svc.writer(), "SELECT operating_currency FROM company WHERE id=" + n(company) + ";"), cash, nullptr);
        return cash;
    }

    struct Saved
    {
        fs::path root;
        std::string uuid;
        std::int64_t project = 0;
    };

    std::unique_ptr<ac::CareerService> fork(const Saved& s, const std::string& name, std::string& why)
    {
        const fs::path root = fresh_dir(name);
        std::error_code ec;
        fs::copy(s.root, root, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
        auto svc = std::make_unique<ac::CareerService>(root);
        std::string e;
        if (!ec && svc->open_career(s.uuid, &e)) return svc;
        why = "copy a career: " + ec.message() + " " + e;
        return nullptr;
    }

    /** Opens a film at home and in `abroad`; every partner has to accept. */
    bool open_in(ac::CareerService& svc, std::int64_t project, const std::vector<std::int64_t>& abroad, std::int64_t opens, std::string& why)
    {
        std::vector<std::pair<std::int64_t, std::int64_t>> plan;
        std::vector<std::int64_t> all = {home_market(svc)};
        all.insert(all.end(), abroad.begin(), abroad.end());
        for (const std::int64_t m : all)
        {
            const std::int64_t d = accepting_distributor(svc, project, m);
            CHECK(d != 0, "a partner in " + text_scalar(svc.writer(), "SELECT name FROM market WHERE id=" + n(m) + ";"));
            plan.emplace_back(m, d);
        }
        const ac::CommandResult r = plan_release(svc, project, opens, plan);
        CHECK(r.ok, "plan: " + r.error_code + " " + r.error);
        return true;
    }


    ac::CommandResult ask(ac::CareerService& svc, std::int64_t project, std::int64_t studio_id, std::int64_t cost_bp, std::int64_t income_bp)
    {
        ac::StudioArgs a;
        a.project_id = project;
        a.studio_id = studio_id;
        a.cost_bp = cost_bp;
        a.share_bp = income_bp;
        return studio(svc, ac::StudioAction::OfferPartnership, a);
    }

    ac::CommandResult name_terms(ac::CareerService& svc, std::int64_t talk, std::int64_t cost_bp, std::int64_t income_bp)
    {
        ac::StudioArgs a;
        a.negotiation_id = talk;
        a.cost_bp = cost_bp;
        a.share_bp = income_bp;
        return studio(svc, ac::StudioAction::OfferPartnership, a);
    }

    ac::CommandResult answer(ac::CareerService& svc, ac::StudioAction action, std::int64_t talk)
    {
        ac::StudioArgs a;
        a.negotiation_id = talk;
        return studio(svc, action, a);
    }

    /** What a rival does, for tests that cannot wait for it. */
    ac::OpResult as_rival(ac::CareerService& svc, std::int64_t company, ac::StudioAction action, const ac::StudioArgs& args)
    {
        return svc.with_studio_context("test.rival", [&](ac::StudioContext& ctx) { return ac::apply_studio_action(ctx, company, action, args); });
    }

    /** Both studios sign at once, without waiting for the other's answer. */
    ac::OpResult sign(ac::CareerService& svc, std::int64_t project, std::int64_t lead, std::int64_t partner, std::int64_t cost_bp, std::int64_t income_bp)
    {
        return svc.with_studio_context("test.sign", [&](ac::StudioContext& ctx) {
            const ac::OpResult r = ac::op_offer_partnership(ctx, lead, project, partner, 0, ac::PartnerTerms{cost_bp, income_bp});
            return r.ok ? ac::op_accept_partnership(ctx, partner, r.entity_id) : r;
        });
    }

    std::int64_t money_in(SqliteConnection& c, std::int64_t company, const std::string& code)
    {
        return scalar(c, "SELECT COALESCE(sum(l.credit_minor-l.debit_minor),0) FROM journal_line l JOIN account a ON a.id=l.account_id WHERE a.company_id=" + n(company) + " AND a.code='" + code + "';");
    }

    std::int64_t deal_value(SqliteConnection& c, std::int64_t project, const std::string& column) { return scalar(c, "SELECT COALESCE(" + column + ",-1) FROM coproduction WHERE project_id=" + n(project) + ";"); }
    std::string deal_status(SqliteConnection& c, std::int64_t project) { return text_scalar(c, "SELECT status||'/'||end_reason FROM coproduction WHERE project_id=" + n(project) + ";"); }

    /** A studio with a great deal of money, not the player. */
    std::int64_t rich_rival(SqliteConnection& c, int skip = 0)
    {
        return scalar(c, "SELECT co.id FROM company co JOIN company_role r ON r.company_id=co.id AND r.role='studio' WHERE co.is_player=0 AND co.status='active' ORDER BY co.reputation DESC,co.id LIMIT 1 OFFSET " + n(skip) + ";");
    }

    /** Money from its owners, so that a test does not depend on how a rival is doing. */
    bool give(ac::CareerService& svc, std::int64_t company, std::int64_t amount)
    {
        SqliteConnection& c = svc.writer();
        pc::LedgerPosting p;
        p.company_id = company;
        p.currency_code = text_scalar(c, "SELECT operating_currency FROM company WHERE id=" + n(company) + ";");
        p.source_key = "test:give:" + n(company) + ":" + n(++g_command_counter);
        p.business_group = "opening";
        p.memo = "test";
        p.at_minute = state_of(svc).current_minute;
        p.lines = {{amount > 0 ? pc::kAccountCash : pc::kAccountEquity, amount > 0 ? amount : -amount, 0}, {amount > 0 ? pc::kAccountEquity : pc::kAccountCash, 0, amount > 0 ? amount : -amount}};
        return c.execute("BEGIN IMMEDIATE;") && pc::post_entry(c, p, nullptr, nullptr) && c.execute("COMMIT;");
    }

    /** What must be true of every deal in every career. */
    bool check_partners(SqliteConnection& c, std::string& why)
    {
        CHECK(scalar(c, "SELECT count(*) FROM coproduction x JOIN project p ON p.id=x.project_id WHERE p.lead_company_id<>x.lead_id;") == 0, "the lead makes the film");
        CHECK(scalar(c, "SELECT count(*) FROM coproduction x JOIN partner_talk t ON t.id=x.talk_id WHERE t.status<>'signed' OR t.project_id<>x.project_id OR t.lead_id<>x.lead_id OR t.partner_id<>x.partner_id;") == 0 &&
                  scalar(c, "SELECT (SELECT count(*) FROM partner_talk WHERE status='signed')-(SELECT count(*) FROM coproduction);") == 0, "every deal was agreed in talks, and every agreement is a deal");
        CHECK(scalar(c, "SELECT count(*) FROM coproduction x JOIN partner_offer o ON o.talk_id=x.talk_id AND o.revision=(SELECT max(z.revision) FROM partner_offer z WHERE z.talk_id=x.talk_id) WHERE o.cost_bp<>x.cost_bp OR o.income_bp<>x.income_bp;") == 0, "on the last terms");
        CHECK(scalar(c, "SELECT count(*) FROM partner_offer WHERE cost_bp%500<>0 OR income_bp%500<>0 OR cost_bp NOT BETWEEN 1000 AND 5000 OR income_bp NOT BETWEEN 500 AND 5000 OR abs(cost_bp-income_bp)>1000;") == 0, "all offers are within the rules");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT talk_id FROM partner_offer GROUP BY talk_id,from_side HAVING count(*)>3);") == 0, "at most three offers from each side");
        CHECK(scalar(c, "SELECT count(*) FROM coproduction WHERE paid_minor>most_minor;") == 0, "nobody pays more than the limit");
        CHECK(scalar(c, "SELECT count(*) FROM coproduction x JOIN project p ON p.id=x.project_id WHERE x.status='signed' AND p.stage<>'development';") == 0, "a deal runs from the green light on");
        CHECK(scalar(c, "SELECT count(*) FROM coproduction x JOIN project p ON p.id=x.project_id WHERE x.status IN('signed','running') AND p.stage='cancelled';") == 0, "and ends with a cancelled film");
        CHECK(scalar(c, "SELECT count(*) FROM coproduction x JOIN company l ON l.id=x.lead_id JOIN company o ON o.id=x.partner_id WHERE x.status<>'ended' AND (l.status<>'active' OR o.status<>'active');") == 0, "no deal with a closed studio");
        CHECK(scalar(c, "SELECT count(*) FROM partner_talk t JOIN company l ON l.id=t.lead_id JOIN company o ON o.id=t.partner_id WHERE t.status='open' AND (l.status<>'active' OR o.status<>'active');") == 0, "nor talks");
        // Both books say the same as the deal, as long as nothing was condensed.
        for (const auto& [side, account, sign, sum] : {std::tuple<const char*, const char*, const char*, const char*>{"lead_id", "4870", "", "paid_minor"}, {"lead_id", "5160", "-", "received_minor"}, {"partner_id", "5170", "-", "paid_partner_minor"},
                                                       {"partner_id", "4880", "", "received_partner_minor"}})
        {
            CHECK(scalar(c, std::string("SELECT count(*) FROM coproduction x WHERE NOT EXISTS(SELECT 1 FROM journal_entry a WHERE a.source_key GLOB 'archive:*' AND a.company_id=x.") + side + ") AND x." + sum + "<>" + sign +
                                "(SELECT COALESCE(sum(l.credit_minor-l.debit_minor),0) FROM journal_entry e JOIN journal_line l ON l.entry_id=e.id JOIN account a ON a.id=l.account_id WHERE e.business_group='partners:'||x.id AND e.company_id=x." + side +
                                " AND a.code='" + account + "');") == 0,
                  std::string("the books say what the deal says: ") + sum);
        }
        CHECK(scalar(c, "SELECT count(*) FROM commitment k JOIN coproduction x ON k.source_key='partners:'||x.id WHERE k.company_id<>x.partner_id OR k.project_id IS NOT NULL OR (x.status='ended' AND k.status='open');") == 0, "money is set aside by the partner, and freed at the end");
        CHECK(scalar(c, "SELECT count(*) FROM pragma_foreign_key_check;") == 0, "foreign keys valid");
        return true;
    }

    /** "Two Rivers": a mid-size Hindi film with its team and a script, but no green light yet. */
    const Saved* planned_film(std::string& why)
    {
        static std::unique_ptr<Saved> kept;
        if (kept) return kept.get();
        auto s = std::make_unique<Saved>();
        s->root = fresh_dir("planned");
        const bool ok = [&]() -> bool {
            ac::CareerService svc(s->root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major), why));
            SqliteConnection& c = svc.writer();
            s->uuid = svc.open_uuid();
            s->project = create_project(svc, "Two Rivers", "drama", "mid", why);
            CHECK(s->project != 0, why);
            REQUIRE(staff_core(svc, s->project, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
            REQUIRE(advance_until(svc, [&] { return scalar(c, "SELECT count(*) FROM script_revision WHERE project_id=" + n(s->project) + ";") > 0 && scalar(c, "SELECT draft_due FROM project_plan WHERE project_id=" + n(s->project) + ";") == 0; }, 300, why));
            CHECK(stage_of(c, s->project) == "development", "not begun");
            // The best known studios can pay for anything, so that the tests are about the terms.
            for (int k = 0; k < 3; ++k) CHECK(give(svc, rich_rival(c, k), 100'000'000'000'000), "a rich rival");
            return true;
        }();
        if (!ok) return nullptr;
        kept = std::move(s);
        return kept.get();
    }

    /** The same film with a partner for 30% of the costs and income, finished. */
    const Saved* shared_film(std::string& why)
    {
        static std::unique_ptr<Saved> kept;
        if (kept) return kept.get();
        const Saved* from = planned_film(why);
        if (from == nullptr) return nullptr;
        auto s = std::make_unique<Saved>(*from);
        s->root = g_test_dir / "shared";
        const bool ok = [&]() -> bool {
            auto svc = fork(*from, "shared", why);
            if (!svc) return false;
            SqliteConnection& c = svc->writer();
            const ac::OpResult r = sign(*svc, s->project, player_of(*svc), rich_rival(c), 3'000, 3'000);
            CHECK(r.ok, "signed: " + r.message);
            REQUIRE(produce(*svc, s->project, why));
            CHECK(force_quality(c, s->project, 7'000), "a good film");
            for (const std::int64_t m : release_markets(*svc)) CHECK(force_audience(c, s->project, m, 5'000, 6'000, state_of(*svc).current_minute), "interest");
            CHECK(c.execute("UPDATE company SET reputation=3000 WHERE id IN(SELECT company_id FROM company_role WHERE role='distributor') AND is_player=0;"), "small distributors");
            return check_partners(c, why);
        }();
        if (!ok) return nullptr;
        kept = std::move(s);
        return kept.get();
    }

    // =====================================================================
    // Tests
    // =====================================================================

    bool cp001_rules(std::string& why)
    {
        CHECK(ac::partner_taste(10'000) == 10'000 && ac::partner_taste(4'000) == 4'600 && ac::partner_taste(0) == 1'000, "a tenth of the way to a film of their own");
        const Saved* s = planned_film(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "cp001", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        CHECK(pc::latest_career_schema_version() == 31 && scalar(c, "PRAGMA user_version;") == 31, "migration 031 is the latest");
        CHECK(text_scalar(c, "SELECT module||'/'||version||'/'||status FROM rule_version WHERE id=43;") == "coproductions/t7-partners-1/provisional", "the rules are registered as provisional");
        const std::int64_t rival = rich_rival(c), me = player_of(*svc);
        for (const auto& [cost, income] : {std::pair<std::int64_t, std::int64_t>{500, 500}, {5'500, 5'000}, {3'000, 4'500}, {3'000, 1'500}, {3'100, 3'000}, {3'000, 3'050}, {0, 0}, {-3'000, -3'000}})
        {
            const ac::CommandResult r = ask(*svc, s->project, rival, cost, income);
            CHECK(!r.ok && r.error_code == "invalid_command", "no such terms: " + n(cost) + "/" + n(income) + " " + code(r));
        }
        CHECK(code(ask(*svc, s->project, me, 3'000, 3'000)) == "invalid_stage", "not with oneself");
        CHECK(code(ask(*svc, s->project, 999'999, 3'000, 3'000)) == "not_found", "nobody");
        const std::int64_t cinemas = scalar(c, "SELECT min(r.company_id) FROM company_role r WHERE r.role='exhibitor' AND NOT EXISTS(SELECT 1 FROM company_role z WHERE z.company_id=r.company_id AND z.role='studio');");
        CHECK(code(ask(*svc, s->project, cinemas, 3'000, 3'000)) == "invalid_stage", "only studios make films");
        const std::int64_t bare = create_project(*svc, "No Script Yet", "drama", "low", why);
        CHECK(code(ask(*svc, bare, rival, 3'000, 3'000)) == "invalid_stage", "others want to read the script");
        const std::int64_t theirs = scalar(c, "SELECT COALESCE(min(id),0) FROM project WHERE lead_company_id<>" + n(me) + " AND stage='development';");
        CHECK(theirs == 0 || code(ask(*svc, theirs, rival, 3'000, 3'000)) == "not_owner", "nor for the film of somebody else");
        CHECK(scalar(c, "SELECT count(*) FROM partner_talk WHERE lead_id=" + n(me) + ";") == 0, "nothing was written");
        // The first offer, and what the page says about it.
        ac::PartnerQuote q;
        std::string e;
        const std::int64_t now = state_of(*svc).current_minute, budget = scalar(c, "SELECT production_budget_minor FROM project_plan WHERE project_id=" + n(s->project) + ";");
        CHECK(ac::partner_quote(c, me, s->project, rival, ac::PartnerTerms{3'000, 3'000}, now, q, &e) && q.problem.empty() && q.side == "lead", "terms: " + e + q.problem);
        CHECK(q.budget_minor == budget && q.expected_costs_minor == budget / 100 * 160 && q.partner_pays_minor == q.expected_costs_minor * 3 / 10 && q.most_minor > q.partner_pays_minor && q.set_aside_minor == 0, "what it comes to");
        CHECK(q.earns_back_minor == q.expected_costs_minor, "the same part of both: back when the film has earned its costs");
        CHECK(!ac::partner_quote(c, me, theirs > 0 ? theirs : 1, me, ac::PartnerTerms{3'000, 3'000}, now, q, &e), "the budgets of others are private");
        const ac::CommandResult first = ask(*svc, s->project, rival, 3'000, 3'000);
        CHECK(first.ok, "asked: " + first.error);
        CHECK(code(ask(*svc, s->project, rich_rival(c, 1), 3'000, 3'000)) == "invalid_stage", "one talk at a time");
        CHECK(code(name_terms(*svc, first.entity_id, 3'000, 3'500)) == "invalid_stage", "it is their turn");
        CHECK(code(answer(*svc, ac::StudioAction::AcceptPartnership, first.entity_id)) == "invalid_stage", "nobody accepts an own offer");
        CHECK(!c.execute("UPDATE partner_offer SET cost_bp=2000;") && !c.execute("DELETE FROM partner_offer;"), "offers are kept as they were made");
        return check_partners(c, why);
    }

    bool cp002_talks(std::string& why)
    {
        const Saved* s = planned_film(why);
        if (s == nullptr) return false;
        int agreed = 0, refused = 0, bargained = 0;
        for (const auto& [cost, income] : {std::pair<std::int64_t, std::int64_t>{3'000, 4'000}, {4'000, 3'000}, {2'000, 2'000}})
        {
            auto svc = fork(*s, "cp002_" + n(cost), why);
            if (!svc) return false;
            SqliteConnection& c = svc->writer();
            const std::int64_t rival = rich_rival(c);
            const ac::CommandResult r = ask(*svc, s->project, rival, cost, income);
            CHECK(r.ok, "asked: " + r.error);
            const std::string talk = " FROM partner_talk WHERE id=" + n(r.entity_id) + ";";
            const std::int64_t asked_at = state_of(*svc).current_minute;
            REQUIRE(advance_until(*svc, [&] { return text_scalar(c, "SELECT status||COALESCE(awaiting,'')" + talk) != "openpartner"; }, 5, why));
            CHECK(state_of(*svc).current_minute - asked_at <= 5 * kDay, "rivals answer within days");
            if (text_scalar(c, "SELECT status" + talk) == "open")
            {
                ++bargained;
                CHECK(inbox_count(c, "partner.offer") == 1, "a letter with their terms");
                const std::int64_t their_cost = scalar(c, "SELECT cost_bp FROM partner_offer WHERE talk_id=" + n(r.entity_id) + " AND revision=2;"), their_income = scalar(c, "SELECT income_bp FROM partner_offer WHERE talk_id=" + n(r.entity_id) + " AND revision=2;");
                CHECK(their_cost <= cost && their_income * cost > income * their_cost, "better ones for them: " + n(their_cost) + "/" + n(their_income));
                CHECK(code(name_terms(*svc, r.entity_id, their_cost, their_income)) == "invalid_command", "their own terms are for accepting");
                CHECK(answer(*svc, ac::StudioAction::AcceptPartnership, r.entity_id).ok, "accepted");
                CHECK(scalar(c, "SELECT count(*) FROM coproduction WHERE cost_bp=" + n(their_cost) + " AND income_bp=" + n(their_income) + ";") == 1, "on their terms");
            }
            if (text_scalar(c, "SELECT status" + talk) == "declined")
            {
                ++refused;
                CHECK(inbox_count(c, "partner.declined") == 1 && code(ask(*svc, s->project, rival, cost, income)) == "invalid_stage", "they do not want to hear of it for a while");
                CHECK(ask(*svc, s->project, rich_rival(c, 1), cost, income).ok, "but another studio can be asked");
            }
            if (text_scalar(c, "SELECT status" + talk) == "signed") ++agreed;
            REQUIRE(check_partners(c, why));
        }
        CHECK(agreed > 0 && bargained + refused > 0, "good terms are taken, poor ones are not: " + n(agreed) + " signed, " + n(bargained) + " bargained, " + n(refused) + " refused");
        return true;
    }

    bool cp003_green_light(std::string& why)
    {
        const Saved* s = planned_film(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "cp003", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t me = player_of(*svc), rival = rich_rival(c), budget = scalar(c, "SELECT production_budget_minor FROM project_plan WHERE project_id=" + n(s->project) + ";");
        // The studio has four fifths of the budget left: not enough alone, enough with a partner.
        std::int64_t available = 0;
        CHECK(pc::available_cash(c, me, text_scalar(c, "SELECT operating_currency FROM company WHERE id=" + n(me) + ";"), available, nullptr), "cash");
        CHECK(give(*svc, me, budget * 8 / 10 - available), "less money");
        CHECK(code(studio(*svc, ac::StudioAction::Greenlight, project_args(s->project))) == "insufficient_funds", "too large for one studio");
        const ac::OpResult r = sign(*svc, s->project, me, rival, 4'000, 4'000);
        CHECK(r.ok, "signed: " + r.message);
        CHECK(deal_status(c, s->project) == "signed/" && inbox_count(c, "partner.signed") == 1, "a deal and a letter");
        const std::int64_t reserve = scalar(c, "SELECT remaining_minor FROM commitment WHERE source_key='partners:" + n(r.entity_id) + "' AND company_id=" + n(rival) + " AND status='open';");
        CHECK(reserve > 0 && scalar(c, "SELECT count(*) FROM journal_entry WHERE business_group='partners:" + n(r.entity_id) + "';") == 0, "money is set aside, and none has moved");
        const std::int64_t spent = scalar(c, "SELECT COALESCE(sum(l.credit_minor),0) FROM journal_entry e JOIN journal_line l ON l.entry_id=e.id JOIN account a ON a.id=l.account_id WHERE e.business_group='project:" + n(s->project) + "' AND a.code='1000';");
        const std::int64_t open = scalar(c, "SELECT COALESCE(sum(remaining_minor),0) FROM commitment WHERE project_id=" + n(s->project) + " AND status='open';");
        const ac::CommandResult go = studio(*svc, ac::StudioAction::Greenlight, project_args(s->project));
        CHECK(go.ok, "with a partner it can begin: " + go.error);
        const std::int64_t now_budget = scalar(c, "SELECT production_budget_minor FROM project_plan WHERE project_id=" + n(s->project) + ";");
        const std::int64_t paid = deal_value(c, s->project, "paid_minor");
        CHECK(std::llabs(paid - (spent + open + now_budget) * 4 / 10) <= 1, "its part of what was spent, promised and planned: " + n(paid) + " of " + n(spent + open + now_budget));
        CHECK(money_in(c, me, "4870") == paid && money_in(c, rival, "5170") == -deal_value(c, s->project, "paid_partner_minor"), "in both books");
        CHECK(deal_status(c, s->project) == "running/" && inbox_count(c, "partner.paid") == 1, "running, with a letter");
        CHECK(code(ask(*svc, s->project, rich_rival(c, 1), 2'000, 2'000)) == "invalid_stage", "one partner is enough");
        CHECK(!c.execute("UPDATE coproduction SET cost_bp=1000;") && !c.execute("DELETE FROM coproduction;"), "a signed deal cannot be changed");
        return check_partners(c, why);
    }

    bool cp004_months(std::string& why)
    {
        const Saved* s = shared_film(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "cp004", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t me = player_of(*svc), id = deal_value(c, s->project, "id"), rival = deal_value(c, s->project, "partner_id"), rival_home = scalar(c, "SELECT home_market_id FROM company WHERE id=" + n(rival) + ";");
        std::int64_t home = 0;
        CHECK(ac::partner_home(c, s->project, home, nullptr) && home == rival_home, "the partner's country counts");
        const std::int64_t mine_before = scalar(c, "SELECT reputation FROM company WHERE id=" + n(me) + ";"), theirs_before = scalar(c, "SELECT reputation FROM company WHERE id=" + n(rival) + ";");
        REQUIRE(open_in(*svc, s->project, {market_of(c, "USA")}, friday_after(*svc, 28), why));
        const std::int64_t run = run_of(c, s->project);
        const auto month_begins = [&] { return state_of(*svc).current_minute == cal::start_of_day(state_of(*svc).current_minute) && cal::date_from_minute(state_of(*svc).current_minute).day == 1U; };
        const auto compare = [&](const std::string& when) -> bool {
            // What the books of the film say, against what the partner paid and got.
            const std::string from = " FROM journal_entry e JOIN journal_line l ON l.entry_id=e.id JOIN account a ON a.id=l.account_id WHERE e.company_id=" + n(me) + " AND e.currency_code=(SELECT operating_currency FROM company WHERE id=" + n(me) +
                                     ") AND (e.business_group='project:" + n(s->project) + "' OR e.business_group='release:" + n(run) + "')";
            const std::int64_t costs = scalar(c, "SELECT COALESCE(sum(l.debit_minor-l.credit_minor),0)" + from + " AND a.code GLOB '5*' AND a.code<>'5150';");
            const std::int64_t income = scalar(c, "SELECT COALESCE(sum(l.credit_minor-l.debit_minor),0)" + from + " AND (a.code GLOB '4*' OR a.code='1900');"), stars = scalar(c, "SELECT COALESCE(sum(l.debit_minor),0)" + from + " AND a.code='5150';");
            const std::int64_t open = scalar(c, "SELECT COALESCE(sum(remaining_minor),0) FROM commitment WHERE project_id=" + n(s->project) + " AND status='open';");
            CHECK(std::llabs(deal_value(c, s->project, "paid_minor") - (costs + open) * 3 / 10) <= 1, when + ": 30% of the costs, " + n(deal_value(c, s->project, "paid_minor")) + " of " + n(costs + open));
            CHECK(std::llabs(deal_value(c, s->project, "received_minor") - (income - stars) * 3 / 10) <= 1, when + ": 30% of the income, " + n(deal_value(c, s->project, "received_minor")) + " of " + n(income - stars));
            return true;
        };
        int months = 0;
        while (months < 6)
        {
            REQUIRE(advance_days(*svc, 1, why));
            if (!month_begins()) continue;
            ++months;
            REQUIRE(compare("month " + n(months)));
            REQUIRE(check_partners(c, why));
        }
        CHECK(run_status(c, run) == "completed" && deal_value(c, s->project, "received_minor") > 0, "the film has earned money: " + run_status(c, run));
        CHECK(scalar(c, "SELECT count(*) FROM commitment WHERE source_key='partners:" + n(id) + "' AND status='open';") == 0, "nothing is set aside after its time in cinemas");
        const std::int64_t mine = scalar(c, "SELECT after_rating-before_rating FROM reputation_history WHERE company_id=" + n(me) + " AND run_id=" + n(run) + ";"), theirs = scalar(c, "SELECT after_rating-before_rating FROM reputation_history WHERE company_id=" + n(rival) + " AND run_id=" + n(run) + ";");
        CHECK(mine != 0 && std::llabs(theirs * 2 - mine) <= 1, "half as much for the name of the partner: " + n(mine) + " and " + n(theirs) + " (" + n(mine_before) + ", " + n(theirs_before) + ")");
        CHECK(deal_value(c, s->project, "ends_at") == cal::add_months(cal::start_of_day(scalar(c, "SELECT release_at FROM release_run WHERE id=" + n(run) + ";")), 120), "for ten years");
        // The end of those years.
        CHECK(c.execute(("UPDATE coproduction SET ends_at=" + n(state_of(*svc).current_minute + 5 * kDay) + " WHERE id=" + n(id) + ";").c_str()), "sooner, for this test");
        REQUIRE(advance_days(*svc, 35, why));
        CHECK(deal_status(c, s->project) == "ended/time" && inbox_count(c, "partner.ended") == 1, "over: " + deal_status(c, s->project));
        const std::int64_t received = deal_value(c, s->project, "received_minor");
        REQUIRE(advance_days(*svc, 70, why));
        CHECK(deal_value(c, s->project, "received_minor") == received, "nothing more afterwards");
        REQUIRE(check_partners(c, why));
        return check_release_invariants(c, why);
    }

    bool cp005_as_partner(std::string& why)
    {
        ac::CareerService svc(fresh_dir("cp005"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc);
        const std::string ready = "SELECT COALESCE(min(p.id),0) FROM project p JOIN project_plan l ON l.project_id=p.id WHERE p.lead_company_id<>" + n(me) + " AND p.stage='development' AND l.draft_due=0 AND EXISTS(SELECT 1 FROM script_revision s WHERE s.project_id=p.id) "
                                  "AND NOT EXISTS(SELECT 1 FROM partner_talk t WHERE t.project_id=p.id)";
        REQUIRE(advance_until(svc, [&] { return scalar(c, ready + ";") != 0; }, 300, why));
        const std::int64_t film = scalar(c, ready + ";"), lead = scalar(c, "SELECT lead_company_id FROM project WHERE id=" + n(film) + ";");
        CHECK(give(svc, me, 10'000'000'000'000), "money");
        ac::PartnerQuote q;
        std::string e;
        CHECK(!ac::partner_quote(c, me, film, me, ac::PartnerTerms{3'000, 3'000}, state_of(svc).current_minute, q, &e), "nobody sees the budget of a rival");
        ac::StudioArgs a;
        a.project_id = film;
        a.studio_id = me;
        a.cost_bp = 3'000;
        a.share_bp = 3'000;
        const ac::OpResult r = as_rival(svc, lead, ac::StudioAction::OfferPartnership, a);
        CHECK(r.ok && inbox_count(c, "partner.offer") == 1, "a rival asks the player: " + r.message);
        CHECK(ac::partner_quote(c, me, film, me, ac::PartnerTerms{3'000, 3'000}, state_of(svc).current_minute, q, &e) && q.side == "partner" && q.set_aside_minor > 0 && q.budget_minor > 0, "unless it is offered a part: " + e);
        const ac::OpResult early = as_rival(svc, lead, ac::StudioAction::Greenlight, project_args(film));
        CHECK(!early.ok && early.code == "invalid_stage", "the film waits for the answer: " + early.code + " " + early.message);
        // Better terms, which the rival thinks about.
        CHECK(name_terms(svc, r.entity_id, 3'000, 4'000).ok, "other terms");
        REQUIRE(advance_until(svc, [&] { return text_scalar(c, "SELECT status||COALESCE(awaiting,'') FROM partner_talk WHERE id=" + n(r.entity_id) + ";") != "openlead"; }, 5, why));
        if (text_scalar(c, "SELECT status FROM partner_talk WHERE id=" + n(r.entity_id) + ";") == "open") CHECK(answer(svc, ac::StudioAction::AcceptPartnership, r.entity_id).ok, "accepted");
        CHECK(deal_status(c, film) == "signed/" || deal_status(c, film) == "running/", "signed: " + deal_status(c, film));
        const std::int64_t income_bp = deal_value(c, film, "income_bp");
        CHECK(income_bp >= 3'000, "bargaining never made it worse");
        std::int64_t set_aside = scalar(c, "SELECT COALESCE(sum(remaining_minor),0) FROM commitment WHERE company_id=" + n(me) + " AND status='open';");
        CHECK(set_aside > 0 || deal_status(c, film) == "running/", "money is set aside");
        // The rival makes the film; the player only watches, pays and gets its part.
        REQUIRE(advance_until(svc, [&] { return deal_status(c, film) != "signed/" && deal_status(c, film) != "running/"; }, 0, why) || advance_until(svc, [&] { return scalar(c, "SELECT count(*) FROM release_run WHERE status='completed' AND project_id=" + n(film) + ";") > 0 || deal_status(c, film).starts_with("ended"); }, 1'100, why));
        REQUIRE(advance_days(svc, 32, why));
        REQUIRE(check_partners(c, why));
        std::printf("       a rival's film with the player as its partner: %s, paid %lld, got %lld\n", deal_status(c, film).c_str(), (long long)deal_value(c, film, "paid_partner_minor"), (long long)deal_value(c, film, "received_partner_minor"));
        if (deal_status(c, film) == "running/")
        {
            CHECK(deal_value(c, film, "paid_partner_minor") > 0 && deal_value(c, film, "received_partner_minor") > 0, "paid and earned");
            CHECK(money_in(c, me, "5170") == -deal_value(c, film, "paid_partner_minor") && money_in(c, me, "4880") == deal_value(c, film, "received_partner_minor"), "in the player's books");
            CHECK(inbox_count(c, "partner.begins") == 1 && inbox_count(c, "partner.income") == 1 && inbox_count(c, "partner.verdict") == 1, "letters when it begins, earns and is judged");
        }
        ac::FinanceBooks books;
        ac::FinanceReport report;
        CHECK(books.update(c, me, &e) && books.report(c, state_of(svc).current_minute, "all", report, &e), "the finance pages: " + e);
        std::int64_t costs = 0, income = 0;
        for (const ac::FinanceAmount& x : report.lines)
        {
            if (std::string(x.line->code) == "partner_costs") costs -= x.result_minor;
            if (std::string(x.line->code) == "partner_income") income += x.result_minor;
        }
        CHECK(costs == deal_value(c, film, "paid_partner_minor") && income == deal_value(c, film, "received_partner_minor") && report.cash_end_minor == cash_of(svc, me), "every coin has its line there");
        return true;
    }

    bool cp006_waiting(std::string& why)
    {
        const Saved* s = planned_film(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "cp006", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t me = player_of(*svc), rival = rich_rival(c);
        const ac::CommandResult first = ask(*svc, s->project, rival, 2'000, 2'000);
        CHECK(first.ok, "asked");
        const ac::CommandResult early = studio(*svc, ac::StudioAction::Greenlight, project_args(s->project));
        CHECK(!early.ok && early.error_code == "invalid_stage" && early.error.find("still talking") != std::string::npos, "not while a studio thinks about it: " + early.error);
        CHECK(answer(*svc, ac::StudioAction::DeclinePartnership, first.entity_id).ok && text_scalar(c, "SELECT status FROM partner_talk WHERE id=" + n(first.entity_id) + ";") == "withdrawn", "the talks can be ended");
        CHECK(code(answer(*svc, ac::StudioAction::DeclinePartnership, first.entity_id)) == "invalid_stage", "once");
        REQUIRE(advance_days(*svc, 5, why));
        CHECK(scalar(c, "SELECT count(*) FROM partner_offer WHERE talk_id=" + n(first.entity_id) + ";") == 1, "nobody answers after that");
        // An offer the player leaves lying lapses after two weeks.
        const ac::OpResult theirs = svc->with_studio_context("test.talk", [&](ac::StudioContext& ctx) {
            const ac::OpResult r = ac::op_offer_partnership(ctx, me, s->project, rich_rival(ctx.conn(), 1), 0, ac::PartnerTerms{3'000, 2'000});
            return r.ok ? ac::op_offer_partnership(ctx, rich_rival(ctx.conn(), 1), 0, 0, r.entity_id, ac::PartnerTerms{3'000, 4'000}) : r;
        });
        CHECK(theirs.ok, "they name terms: " + theirs.message);
        REQUIRE(advance_days(*svc, 13, why));
        CHECK(text_scalar(c, "SELECT status FROM partner_talk WHERE id=" + n(theirs.entity_id) + ";") == "open", "thirteen days");
        REQUIRE(advance_days(*svc, 2, why));
        CHECK(text_scalar(c, "SELECT status FROM partner_talk WHERE id=" + n(theirs.entity_id) + ";") == "expired" && inbox_count(c, "partner.lapsed") == 1, "over, with a letter");
        CHECK(code(answer(*svc, ac::StudioAction::AcceptPartnership, theirs.entity_id)) == "invalid_stage", "too late");
        CHECK(ask(*svc, s->project, rich_rival(c, 2), 2'000, 2'000).ok, "a third studio");
        // Three offers from each side, the last one final.
        // To say the same again is a last word; so is a third offer.
        const auto word = [&](std::int64_t who, std::int64_t talk, std::int64_t cost, std::int64_t income) {
            return svc->with_studio_context("test.word", [&](ac::StudioContext& ctx) { return ac::op_offer_partnership(ctx, who, 0, 0, talk, ac::PartnerTerms{cost, income}); });
        };
        const ac::OpResult final_one = svc->with_studio_context("test.rounds", [&](ac::StudioContext& ctx) {
            const std::int64_t other = rich_rival(ctx.conn(), 2), talk = scalar(ctx.conn(), "SELECT id FROM partner_talk WHERE status='open' AND lead_id=" + n(me) + ";");
            ac::OpResult r = ac::OpResult::success(0);
            for (const auto& [who, cost, income] : {std::tuple<std::int64_t, std::int64_t, std::int64_t>{other, 2'000, 3'000}, {me, 2'500, 2'500}, {other, 2'500, 3'500}, {me, 3'000, 3'000}})
            {
                r = ac::op_offer_partnership(ctx, who, 0, 0, talk, ac::PartnerTerms{cost, income});
                if (!r.ok) return r;
            }
            return r;
        });
        CHECK(final_one.ok && scalar(c, "SELECT is_final FROM partner_offer WHERE talk_id=" + n(final_one.entity_id) + " ORDER BY revision DESC LIMIT 1;") == 1, "a third offer is final: " + final_one.message);
        CHECK(word(rich_rival(c, 2), final_one.entity_id, 3'000, 4'000).code == "invalid_stage", "no more bargaining");
        const ac::OpResult yes = svc->with_studio_context("test.yes", [&](ac::StudioContext& ctx) { return ac::op_accept_partnership(ctx, rich_rival(ctx.conn(), 2), final_one.entity_id); });
        CHECK(yes.ok, "yes or no: " + yes.message);
        {
            auto again = fork(*s, "cp006_again", why);
            if (!again) return false;
            svc.swap(again);
            const ac::CommandResult one = ask(*svc, s->project, rich_rival(svc->writer()), 3'000, 2'000);
            CHECK(one.ok && word(rich_rival(svc->writer()), one.entity_id, 3'000, 4'000).ok && name_terms(*svc, one.entity_id, 3'000, 2'000).ok, "the same terms again");
            CHECK(scalar(svc->writer(), "SELECT is_final FROM partner_offer ORDER BY id DESC LIMIT 1;") == 1, "are a last word");
            REQUIRE(advance_days(*svc, 5, why));
            CHECK(text_scalar(svc->writer(), "SELECT status FROM partner_talk WHERE id=" + n(one.entity_id) + ";") != "open", "which is answered with yes or no");
            svc.swap(again);
        }
        // A film that is never begun loses its partner after a year.
        REQUIRE(advance_days(*svc, 330, why));
        CHECK(deal_status(c, s->project) == "signed/", "they wait");
        REQUIRE(advance_days(*svc, 70, why));
        CHECK(deal_status(c, s->project) == "ended/not_made" && inbox_count(c, "partner.ended") == 1 && scalar(c, "SELECT count(*) FROM journal_entry WHERE business_group='partners:" + n(deal_value(c, s->project, "id")) + "';") == 0, "but not for ever: " + deal_status(c, s->project));
        return check_partners(c, why);
    }

    bool cp007_cancelled(std::string& why)
    {
        const Saved* s = planned_film(why);
        if (s == nullptr) return false;
        for (const bool begun : {false, true})
        {
            auto svc = fork(*s, begun ? "cp007_begun" : "cp007_planned", why);
            if (!svc) return false;
            SqliteConnection& c = svc->writer();
            const std::int64_t me = player_of(*svc), rival = rich_rival(c);
            CHECK(sign(*svc, s->project, me, rival, 5'000, 5'000).ok, "half and half");
            if (begun)
            {
                REQUIRE(advance_until(*svc, [&] { return studio(*svc, ac::StudioAction::Greenlight, project_args(s->project)).ok; }, 60, why));
                REQUIRE(advance_days(*svc, 20, why));
            }
            const std::int64_t before = begun ? deal_value(c, s->project, "paid_minor") : 0;
            CHECK(studio(*svc, ac::StudioAction::CancelProject, project_args(s->project)).ok, "given up");
            CHECK(deal_status(c, s->project) == "ended/cancelled", "over: " + deal_status(c, s->project));
            const std::int64_t costs = scalar(c, "SELECT COALESCE(sum(l.debit_minor-l.credit_minor),0) FROM journal_entry e JOIN journal_line l ON l.entry_id=e.id JOIN account a ON a.id=l.account_id WHERE e.business_group='project:" + n(s->project) + "' AND a.code GLOB '5*';");
            CHECK(deal_value(c, s->project, "paid_minor") == (begun ? costs / 2 : 0), "the partner pays half of what was spent: " + n(deal_value(c, s->project, "paid_minor")) + " of " + n(costs));
            CHECK(!begun || before > deal_value(c, s->project, "paid_minor"), "and gets the rest of the budget back");
            CHECK(inbox_count(c, "partner.ended") == (begun ? 1 : 0), "with a letter when money moved");
            REQUIRE(check_partners(c, why));
        }
        // Talks end with the film as well.
        auto svc = fork(*s, "cp007_talks", why);
        if (!svc) return false;
        const ac::CommandResult r = ask(*svc, s->project, rich_rival(svc->writer()), 3'000, 3'000);
        CHECK(r.ok && studio(*svc, ac::StudioAction::CancelProject, project_args(s->project)).ok, "given up while they talk");
        CHECK(text_scalar(svc->writer(), "SELECT status FROM partner_talk WHERE id=" + n(r.entity_id) + ";") == "withdrawn", "no more talks");
        return advance_days(*svc, 5, why) && check_partners(svc->writer(), why);
    }

    bool cp008_short_of_money(std::string& why)
    {
        const Saved* s = planned_film(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "cp008", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t me = player_of(*svc), rival = rich_rival(c);
        const std::string currency = text_scalar(c, "SELECT operating_currency FROM company WHERE id=" + n(rival) + ";");
        std::int64_t available = 0;
        // Nobody signs without the money for it.
        CHECK(pc::available_cash(c, rival, currency, available, nullptr) && give(*svc, rival, -(available - 1'000)), "a poor studio");
        const ac::OpResult poor = sign(*svc, s->project, me, rival, 3'000, 3'000);
        CHECK(!poor.ok && poor.code == "insufficient_funds", "no money, no part: " + poor.code);
        CHECK(give(*svc, rival, 100'000'000'000'000), "rich again");
        const ac::OpResult deal = sign(*svc, s->project, me, rival, 3'000, 3'000);
        CHECK(deal.ok, "signed: " + deal.message);
        // The money that was set aside is gone, and so is the rest: the partner owes its part.
        CHECK(pc::available_cash(c, rival, currency, available, nullptr) && give(*svc, rival, -available), "broke");
        std::optional<std::int64_t> commitment;
        CHECK(c.execute("BEGIN IMMEDIATE;") && pc::find_commitment(c, "partners:" + n(deal.entity_id), commitment, nullptr, nullptr) && commitment.has_value() && pc::close_commitment(c, *commitment, false, state_of(*svc).current_minute, nullptr) && c.execute("COMMIT;"), "nothing set aside");
        CHECK(pc::available_cash(c, rival, currency, available, nullptr) && give(*svc, rival, 5'000 - available), "a little cash");
        REQUIRE(advance_until(*svc, [&] { return studio(*svc, ac::StudioAction::Greenlight, project_args(s->project)).ok; }, 60, why));
        const std::int64_t owed = deal_value(c, s->project, "owed_to_lead_minor");
        CHECK(owed > 0 && cash_of(*svc, rival) >= 0, "what is missing stays owed: " + n(owed));
        REQUIRE(check_partners(c, why));
        CHECK(give(*svc, rival, 100'000'000'000'000), "money again");
        const std::int64_t before = deal_value(c, s->project, "paid_minor");
        REQUIRE(advance_days(*svc, 32, why));
        CHECK(deal_value(c, s->project, "owed_to_lead_minor") == 0 && deal_value(c, s->project, "paid_minor") > before, "and is paid in the next month");
        return check_partners(c, why);
    }

    bool cp009_closing(std::string& why)
    {
        const Saved* s = shared_film(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "cp009", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t rival = deal_value(c, s->project, "partner_id");
        const ac::OpResult r = svc->with_studio_context("test.close", [&](ac::StudioContext& ctx) {
            std::string e;
            return ac::partners_studio_closes(ctx, rival, &e) ? ac::OpResult::success(1) : ac::OpResult::error("failed", e);
        });
        CHECK(r.ok && deal_status(c, s->project) == "ended/partner_closed", "the partner closes: " + r.message + " " + deal_status(c, s->project));
        CHECK(inbox_count(c, "partner.ended") == 1, "a letter");
        const std::int64_t received = deal_value(c, s->project, "received_minor");
        REQUIRE(open_in(*svc, s->project, {}, friday_after(*svc, 28), why));
        REQUIRE(advance_days(*svc, 70, why));
        CHECK(deal_value(c, s->project, "received_minor") == received && money_in(c, player_of(*svc), "4100") > 0, "the whole income stays with the lead");
        std::int64_t home = 0;
        CHECK(ac::partner_home(c, s->project, home, nullptr) && home != 0, "people there still know who paid for it");
        return check_partners(c, why);
    }

    bool cp010_rivals(std::string& why)
    {
        ac::CareerService svc(fresh_dir("cp010"));
        REQUIRE(create(svc, setup(dc::WorldSize::Standard, dc::CapitalTier::Major, 7U), why));
        SqliteConnection& c = svc.writer();
        REQUIRE(advance_to(svc, cal::add_months(state_of(svc).current_minute, 30), why));
        const std::int64_t deals = scalar(c, "SELECT count(*) FROM coproduction;"), talks = scalar(c, "SELECT count(*) FROM partner_talk;"), begun = scalar(c, "SELECT count(*) FROM coproduction WHERE started_at IS NOT NULL;");
        const std::int64_t films = scalar(c, "SELECT count(*) FROM project_plan l JOIN project p ON p.id=l.project_id WHERE l.greenlit_at IS NOT NULL AND p.origin='career' AND l.budget_tier NOT IN('micro','low');");
        const std::int64_t to_player = scalar(c, "SELECT count(*) FROM partner_talk WHERE partner_id=" + n(player_of(svc)) + ";"), abroad = scalar(c, "SELECT count(*) FROM coproduction x JOIN company l ON l.id=x.lead_id JOIN company o ON o.id=x.partner_id WHERE l.home_market_id<>o.home_market_id;");
        std::printf("       thirty months: %lld talks, %lld deals (%lld begun, %lld with a studio abroad) for %lld larger films; %lld offers to the player\n", (long long)talks, (long long)deals, (long long)begun, (long long)abroad, (long long)films, (long long)to_player);
        CHECK(begun >= 3 && begun * 2 < films, "some of the larger films have two studios, most have one");
        CHECK(to_player >= 1 && to_player <= 6, "rivals ask the player now and then");
        CHECK(inbox_count(c, "partner.offer") == to_player && inbox_count(c, "partner.signed") == 0, "with a letter each, and none about deals of others");
        CHECK(scalar(c, "SELECT count(*) FROM partner_talk WHERE status='open' AND partner_id<>" + n(player_of(svc)) + " AND lead_id<>" + n(player_of(svc)) + ";") == 0, "rivals settle it at once among themselves");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT partner_id FROM coproduction WHERE status IN('signed','running') AND ends_at IS NULL GROUP BY partner_id HAVING count(*)>2);") == 0, "nobody pays for more than two films of others at a time");
        CHECK(scalar(c, "SELECT count(*) FROM coproduction x JOIN project_plan l ON l.project_id=x.project_id WHERE l.budget_tier IN('micro','low');") == 0, "small films need no partner");
        CHECK(scalar(c, "SELECT count(*) FROM news_item WHERE template_key='deal.partners';") >= 1, "the press writes about it");
        REQUIRE(check_partners(c, why));
        return check_release_invariants(c, why);
    }

    bool cp011_same_world(std::string& why)
    {
        const Saved* s = planned_film(why);
        if (s == nullptr) return false;
        std::vector<std::uint64_t> prints;
        for (const int step : {1, 13, 250})
        {
            auto svc = fork(*s, "cp011_" + n(step), why);
            if (!svc) return false;
            g_command_counter = 900'000;
            CHECK(ask(*svc, s->project, rich_rival(svc->writer()), 3'000, 4'000).ok, "asked");
            const std::int64_t until = state_of(*svc).current_minute + 250 * kDay;
            while (state_of(*svc).current_minute < until) REQUIRE(advance_to(*svc, std::min(until, state_of(*svc).current_minute + step * kDay), why));
            if (step == 13)
            {
                const std::string uuid = svc->open_uuid();
                std::string e;
                svc->close_career();
                CHECK(svc->open_career(uuid, &e), "reopen: " + e);
            }
            REQUIRE(check_partners(svc->writer(), why));
            prints.push_back(fingerprint_of(*svc));
        }
        CHECK(prints[0] == prints[1] && prints[1] == prints[2], "day by day, in larger steps or at once: the same world");
        return true;
    }

    bool cp012_older_save(std::string& why)
    {
        const Saved* s = shared_film(why);
        if (s == nullptr) return false;
        std::int64_t cash = 0;
        {
            auto svc = fork(*s, "cp012", why);
            if (!svc) return false;
            cash = cash_of(*svc, player_of(*svc));
        }
        const fs::path root = g_test_dir / "cp012";
        {
            SqliteConnection c;
            CHECK(c.open(plat::utf8_from_path(root / plat::path_from_utf8(s->uuid) / "career.sqlite3")), "open the file");
            REQUIRE(older_saves::remove_partners(c, &why));
            CHECK(scalar(c, "PRAGMA user_version;") == 30 && scalar(c, "SELECT count(*) FROM sqlite_master WHERE name GLOB 'partner_*' OR name GLOB 'coproduction*';") == 0, "a file of schema 30");
        }
        ac::CareerService svc(root);
        std::string e;
        CHECK(svc.open_career(s->uuid, &e), "open the older save: " + e);
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "PRAGMA user_version;") == 31 && scalar(c, "SELECT count(*) FROM rule_version WHERE id=43;") == 1, "upgraded to schema 31");
        CHECK(cash_of(svc, player_of(svc)) == cash && scalar(c, "SELECT count(*) FROM coproduction;") == 0, "no partners, the same money");
        const std::int64_t next = create_project(svc, "After the Upgrade", "drama", "mid", why);
        CHECK(next != 0, why);
        REQUIRE(staff_core(svc, next, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
        REQUIRE(advance_until(svc, [&] { return scalar(c, "SELECT count(*) FROM script_revision WHERE project_id=" + n(next) + ";") > 0; }, 300, why));
        const ac::OpResult r = sign(svc, next, player_of(svc), rich_rival(c), 2'000, 2'000);
        CHECK(r.ok, "and can look for partners: " + r.message);
        return check_partners(c, why);
    }

    bool cp013_money_pages(std::string& why)
    {
        const Saved* s = shared_film(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "cp013", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t me = player_of(*svc);
        const auto film_of = [&](ac::FilmFinanceDetail& out) -> bool {
            ac::FinanceBooks books;
            std::string e;
            CHECK(books.update(c, me, &e) && books.film(c, s->project, state_of(*svc).current_minute, out, &e), "the film's money: " + e);
            return true;
        };
        const auto line = [](const ac::FilmFinanceDetail& d, const std::string& code) {
            for (const ac::FinanceAmount& x : d.lines)
            {
                if (x.line->code == code) return x.result_minor;
            }
            return std::int64_t{0};
        };
        ac::FilmFinanceDetail before, after;
        REQUIRE(film_of(before));
        CHECK(line(before, "partners_paid") == deal_value(c, s->project, "paid_minor") && line(before, "partners_part") == 0, "what the partner paid");
        CHECK(!before.film.even_at.has_value(), "a film nobody has seen has not earned its costs back");
        REQUIRE(open_in(*svc, s->project, {}, friday_after(*svc, 28), why));
        REQUIRE(advance_days(*svc, 15, why));
        ac::FinanceBooks books;
        ac::FinanceForecast forecast;
        std::string e;
        CHECK(books.update(c, me, &e) && books.forecast(c, state_of(*svc).current_minute, forecast, &e), "a forecast: " + e);
        const auto f = std::find_if(forecast.films.begin(), forecast.films.end(), [&](const ac::ForecastFilm& x) { return x.project_id == s->project; });
        CHECK(f != forecast.films.end() && f->partner_minor > 0 && std::llabs(f->partner_minor * 7 - f->expected_minor * 3) <= 200, "three tenths of what cinemas may bring go to the partner");
        REQUIRE(advance_days(*svc, 130, why));
        REQUIRE(film_of(after));
        CHECK(line(after, "partners_part") == -deal_value(c, s->project, "received_minor") && deal_value(c, s->project, "received_minor") > 0, "and what it got");
        std::int64_t sum = 0;
        for (const ac::FinanceAmount& x : after.lines) sum += x.result_minor;
        CHECK(sum == after.film.profit_minor(), "the lines add up to the result");
        std::vector<ac::FinanceDue> dues;
        CHECK(ac::finance_dues(c, me, state_of(*svc).current_minute, dues, &e), "dues: " + e);
        return check_partners(c, why);
    }

    bool cp014_two_countries(std::string& why)
    {
        // The same film, made alone and made with an American studio: in the USA more people care for it, elsewhere nothing changes.
        const Saved* s = planned_film(why);
        if (s == nullptr) return false;
        std::map<std::string, std::int64_t> alone, together;
        for (const bool shared : {false, true})
        {
            auto svc = fork(*s, shared ? "cp014_shared" : "cp014_alone", why);
            if (!svc) return false;
            SqliteConnection& c = svc->writer();
            const std::int64_t american = scalar(c, "SELECT co.id FROM company co JOIN company_role r ON r.company_id=co.id AND r.role='studio' WHERE co.is_player=0 AND co.status='active' AND co.home_market_id=" + n(market_of(c, "USA")) + " ORDER BY co.id LIMIT 1;");
            CHECK(american > 0 && give(*svc, american, 1'000'000'000'000), "an American studio");
            if (shared)
            {
                const ac::OpResult r = sign(*svc, s->project, player_of(*svc), american, 2'000, 2'000);
                CHECK(r.ok, "signed: " + r.message);
            }
            REQUIRE(produce(*svc, s->project, why));
            for (const char* code : {"USA", "DEU", "BRA", "IND"})
            {
                ac::DistributionQuote q;
                const std::int64_t m = market_of(c, code);
                CHECK(ac::quote_distribution(c, s->project, m, distributor_in(c, m), q, nullptr), "a quote");
            }
            CHECK(c.execute("UPDATE company SET reputation=3000 WHERE id IN(SELECT company_id FROM company_role WHERE role='distributor') AND is_player=0;"), "small distributors");
            for (const std::int64_t m : release_markets(*svc)) CHECK(force_audience(c, s->project, m, 6'000, 7'000, state_of(*svc).current_minute), "interest");
            REQUIRE(open_in(*svc, s->project, {market_of(c, "USA"), market_of(c, "DEU")}, friday_after(*svc, 35), why));
            for (const char* code : {"USA", "DEU", "IND"}) (shared ? together : alone)[code] = scalar(c, "SELECT language_bp FROM release_market WHERE run_id=" + n(run_of(c, s->project)) + " AND market_id=" + n(market_of(c, code)) + ";");
        }
        CHECK(together["USA"] > alone["USA"] && together["DEU"] == alone["DEU"] && together["IND"] == alone["IND"], "USA " + n(alone["USA"]) + " -> " + n(together["USA"]) + ", Germany " + n(alone["DEU"]) + " -> " + n(together["DEU"]));
        return true;
    }

    struct TestCase
    {
        const char* id;
        const char* name;
        std::function<bool(std::string&)> fn;
    };

    const TestCase kTests[] = {
        {"CP-001", "what can be agreed, with whom and for which film", cp001_rules},
        {"CP-002", "rivals take good terms, bargain about others or say no", cp002_talks},
        {"CP-003", "at the green light the partner pays its part, and a film too large for one studio can begin", cp003_green_light},
        {"CP-004", "every month costs and income are shared as the books say, for ten years", cp004_months},
        {"CP-005", "a rival offers the player a part of its film", cp005_as_partner},
        {"CP-006", "a film waits for an answer; offers lapse, talks end, partners do not wait for ever", cp006_waiting},
        {"CP-007", "a cancelled film: what was not spent goes back", cp007_cancelled},
        {"CP-008", "nobody pays with money it does not have; the rest waits", cp008_short_of_money},
        {"CP-009", "a partner that closes leaves the film to its lead", cp009_closing},
        {"CP-010", "rivals make films together by the same rules", cp010_rivals},
        {"CP-011", "daily steps, one jump and reopening give the same world", cp011_same_world},
        {"CP-012", "careers from before go on and can look for partners", cp012_older_save},
        {"CP-013", "the finance pages know what partners pay and get", cp013_money_pages},
        {"CP-014", "the partner's country cares more for the film", cp014_two_countries},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_coproductions_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
    if (argc > 1 && argv[1][0] != '\0') g_test_dir = plat::path_from_utf8(argv[1]);
    if (argc > 2) g_only = argv[2];
    fs::remove_all(g_test_dir, ec);
    fs::create_directories(g_test_dir, ec);

    int failures = 0;
    int ran = 0;
    for (const TestCase& t : kTests)
    {
        if (!g_only.empty() && ("," + g_only + ",").find("," + std::string(t.id) + ",") == std::string::npos) continue;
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
    std::printf("\n%d/%d co-production tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
