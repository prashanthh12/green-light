// T7.13 films that are dubbed before they open (DV-001 ..).
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally ids (DV-001,DV-004) as argv[2].

#include "../../src/application/career/career_outcomes.h"
#include "../../src/application/career/career_service.h"
#include "../../src/application/career/dubbing.h"
#include "../../src/application/career/premium_formats.h"
#include "../../src/application/career/rereleases.h"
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

    std::string run_status(SqliteConnection& c, std::int64_t run) { return text_scalar(c, "SELECT status FROM release_run WHERE id=" + n(run) + ";"); }

    // =====================================================================
    // Dubs
    // =====================================================================

    ac::DubOptions options_for(ac::CareerService& svc, std::int64_t project, const std::set<std::int64_t>& only = {})
    {
        ac::DubOptions o;
        std::string e;
        if (!ac::dub_options(svc.writer(), player_of(svc), project, state_of(svc).current_minute, only, o, &e)) std::printf("       dub options: %s\n", e.c_str());
        return o;
    }

    const ac::DubOption* language_in(const ac::DubOptions& o, const std::string& code)
    {
        for (const ac::DubOption& x : o.languages)
        {
            if (x.language_code == code) return &x;
        }
        return nullptr;
    }

    ac::CommandResult order_dubs(ac::CareerService& svc, std::int64_t project, const std::vector<std::string>& languages)
    {
        ac::StudioArgs a;
        a.project_id = project;
        a.languages = languages;
        return studio(svc, ac::StudioAction::OrderDubs, a);
    }

    std::string code(const ac::CommandResult& r) { return r.ok ? std::string("ok") : r.error_code; }

    std::int64_t market_of(SqliteConnection& c, const std::string& code) { return scalar(c, "SELECT id FROM market WHERE code='" + code + "';"); }

    std::int64_t cash_of(ac::CareerService& svc, std::int64_t company)
    {
        std::int64_t cash = 0;
        pc::cash_balance(svc.writer(), company, text_scalar(svc.writer(), "SELECT operating_currency FROM company WHERE id=" + n(company) + ";"), cash, nullptr);
        return cash;
    }

    /** What must be true of every dub in every career. */
    bool check_dubs(SqliteConnection& c, std::string& why)
    {
        CHECK(scalar(c, "SELECT count(*) FROM project_dub d JOIN project p ON p.id=d.project_id WHERE d.company_id<>p.lead_company_id;") == 0, "a studio dubs its own films");
        CHECK(scalar(c, "SELECT count(*) FROM project_dub d JOIN movie mv ON mv.project_id=d.project_id WHERE d.language_code=mv.language_code;") == 0, "never into the language of the film");
        CHECK(scalar(c, "SELECT count(*) FROM project_dub d WHERE d.state='done' AND NOT EXISTS(SELECT 1 FROM movie_version v JOIN movie mv ON mv.id=v.movie_id WHERE v.id=d.output_version_id AND v.method='dub' AND v.language_code=d.language_code "
                        "AND mv.project_id=d.project_id AND v.approved_at=d.closed_at AND v.presentation BETWEEN 0 AND 10000 AND v.runtime_minutes=mv.runtime_minutes);") == 0, "a finished dub is a version of its film");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT movie_id,language_code FROM movie_version WHERE method='dub' GROUP BY movie_id,language_code HAVING count(*)>1);") == 0, "one for each language");
        CHECK(scalar(c, "SELECT count(*) FROM project_dub d JOIN movie mv ON mv.project_id=d.project_id WHERE d.state='active' AND d.due_at<(SELECT current_minute FROM career);") == 0, "nothing is late once there is a film");
        CHECK(scalar(c, "SELECT count(*) FROM project_dub d JOIN project p ON p.id=d.project_id WHERE (p.stage='cancelled')<>(d.state='cancelled');") == 0, "cancelled together with the film, and only then");
        CHECK(scalar(c, "SELECT count(*) FROM project_dub d WHERE d.ordered_at>=(SELECT detail_from FROM archive_rule) AND d.cost_minor<>(SELECT COALESCE(sum(l.debit_minor),0) FROM journal_entry e JOIN journal_line l ON l.entry_id=e.id JOIN account a ON a.id=l.account_id "
                        "WHERE e.source_key='dub:'||d.id AND e.company_id=d.company_id AND a.code='5650');") == 0, "each is paid once, as work on editions");
        CHECK(scalar(c, "SELECT count(*) FROM release_market WHERE shown_in IS NULL;") == 0, "every country knows how it sees the film");
        CHECK(scalar(c, "SELECT count(*) FROM release_market rm JOIN release_run r ON r.id=rm.run_id JOIN movie mv ON mv.id=r.movie_id JOIN market m ON m.id=rm.market_id WHERE (rm.shown_in='original')<>(m.language_code=mv.language_code);") == 0, "in its own language where people speak it");
        // Shown dubbed means: the studio had it dubbed, or the film is an event there and the distributor did it.
        CHECK(scalar(c, "SELECT count(*) FROM release_market rm JOIN release_run r ON r.id=rm.run_id JOIN movie mv ON mv.id=r.movie_id JOIN market m ON m.id=rm.market_id LEFT JOIN project_plan pl ON pl.project_id=mv.project_id "
                        "WHERE rm.shown_in='dub' AND COALESCE(pl.budget_tier,'')<>'mega' AND NOT EXISTS(SELECT 1 FROM movie_version v WHERE v.movie_id=mv.id AND v.method='dub' AND v.language_code=m.language_code) "
                        "AND NOT EXISTS(SELECT 1 FROM project_dub d WHERE d.project_id=mv.project_id AND d.language_code=m.language_code AND d.state='active' AND d.due_at<=r.release_at);") == 0, "nobody hears a dub that was never made");
        CHECK(scalar(c, "SELECT count(*) FROM release_market rm JOIN release_run r ON r.id=rm.run_id JOIN movie mv ON mv.id=r.movie_id JOIN market m ON m.id=rm.market_id JOIN movie_version v ON v.movie_id=mv.id AND v.method='dub' AND v.language_code=m.language_code "
                        "WHERE rm.shown_in='subtitles' AND rm.status IN('planned','booking','playing');") == 0, "and every dub that is ready is heard");
        CHECK(scalar(c, "SELECT count(*) FROM pragma_foreign_key_check;") == 0, "foreign keys valid");
        return true;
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

    /** "Salt Road": a mid-size Hindi film that is being edited, made once per process. */
    const Saved* edited_film(std::string& why)
    {
        static std::unique_ptr<Saved> kept;
        if (kept) return kept.get();
        auto s = std::make_unique<Saved>();
        s->root = fresh_dir("edited");
        const bool ok = [&]() -> bool {
            ac::CareerService svc(s->root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major), why));
            SqliteConnection& c = svc.writer();
            s->uuid = svc.open_uuid();
            s->project = create_project(svc, "Salt Road", "action", "mid", why);
            CHECK(s->project != 0, why);
            REQUIRE(staff_core(svc, s->project, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
            for (int week = 0; week < 130 && stage_of(c, s->project) != "postproduction"; ++week)
            {
                if (stage_of(c, s->project) == "development" && scalar(c, "SELECT count(*) FROM script_revision WHERE project_id=" + n(s->project) + ";") > 0) (void)studio(svc, ac::StudioAction::Greenlight, project_args(s->project));
                REQUIRE(advance_days(svc, 7, why));
            }
            CHECK(stage_of(c, s->project) == "postproduction", "the film is edited: " + stage_of(c, s->project));
            return check_dubs(c, why);
        }();
        if (!ok) return nullptr;
        kept = std::move(s);
        return kept.get();
    }

    /** The same film when it is finished, and people everywhere have heard of it. */
    const Saved* finished_film(std::string& why)
    {
        static std::unique_ptr<Saved> kept;
        if (kept) return kept.get();
        const Saved* from = edited_film(why);
        if (from == nullptr) return nullptr;
        auto s = std::make_unique<Saved>(*from);
        s->root = g_test_dir / "finished";
        const bool ok = [&]() -> bool {
            auto svc = fork(*from, "finished", why);
            if (!svc) return false;
            REQUIRE(produce(*svc, s->project, why));
            SqliteConnection& c = svc->writer();
            CHECK(force_quality(c, s->project, 6'000), "a decent film");
            for (const std::int64_t m : release_markets(*svc)) CHECK(force_audience(c, s->project, m, 5'000, 6'000, state_of(*svc).current_minute), "interest");
            // Large distributors abroad want more from a middling film in another language; a small one takes it.
            CHECK(c.execute("UPDATE company SET reputation=3000 WHERE id IN(SELECT company_id FROM company_role WHERE role='distributor') AND is_player=0;"), "small distributors");
            return true;
        }();
        if (!ok) return nullptr;
        kept = std::move(s);
        return kept.get();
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

    std::string shown_in(SqliteConnection& c, std::int64_t run, std::int64_t market) { return text_scalar(c, "SELECT shown_in FROM release_market WHERE run_id=" + n(run) + " AND market_id=" + n(market) + ";"); }
    std::int64_t language_bp(SqliteConnection& c, std::int64_t run, std::int64_t market) { return scalar(c, "SELECT language_bp FROM release_market WHERE run_id=" + n(run) + " AND market_id=" + n(market) + ";"); }
    std::int64_t sold_in(SqliteConnection& c, std::int64_t run, std::int64_t market) { return scalar(c, "SELECT admissions_total FROM release_market WHERE run_id=" + n(run) + " AND market_id=" + n(market) + ";"); }

    // =====================================================================
    // Tests
    // =====================================================================

    bool dv001_rules(std::string& why)
    {
        for (const char* code : {"DEU", "FRA", "ITA", "ESP", "RUS", "BRA", "MEX"}) CHECK(ac::dub_habit(code) == ac::DubHabit::Dubbed, std::string(code) + " hears films dubbed");
        for (const char* code : {"USA", "GBR", "CAN", "AUS", "NGA", "KOR", "IDN", "EGY"}) CHECK(ac::dub_habit(code) == ac::DubHabit::Subtitles, std::string(code) + " reads subtitles");
        for (const char* code : {"IND", "JPN", "CHN", "TUR", "QQQ"}) CHECK(ac::dub_habit(code) == ac::DubHabit::Both, std::string(code) + " does both");
        const std::int64_t most = ac::dubbed_audience_bp(ac::DubHabit::Dubbed), some = ac::dubbed_audience_bp(ac::DubHabit::Both), least = ac::dubbed_audience_bp(ac::DubHabit::Subtitles);
        CHECK(ac::kForeignLanguageBp < least && least < some && some < most && most <= ac::kForeignEventBp, "a dub always helps, most where people are used to it, and never more than the one distributors make for an event");

        ac::CareerService svc(fresh_dir("dv001"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        CHECK(pc::latest_career_schema_version() == 29 && scalar(c, "PRAGMA user_version;") == 29, "migration 029 is the latest");
        CHECK(text_scalar(c, "SELECT module||'/'||version||'/'||status FROM rule_version WHERE id=40;") == "dubbing/t7-dubs-1/provisional", "the rules are registered as provisional");
        CHECK(scalar(c, "SELECT count(*) FROM project_dub;") == 0, "nothing is dubbed on the first day");
        std::set<std::int64_t> prices;
        const std::int64_t me = player_of(svc);
        for (const char* language : {"eng", "jpn"})
        {
            std::int64_t two_hours = 0, three_hours = 0;
            std::string e;
            CHECK(ac::dub_price(c, me, language, 120, two_hours, &e) && ac::dub_price(c, me, language, 180, three_hours, &e), "a price: " + e);
            CHECK(two_hours > 0 && three_hours > two_hours * 149 / 100 && three_hours < two_hours * 151 / 100, "longer films cost more");
            prices.insert(two_hours);
        }
        CHECK(prices.size() == 2U, "voices are paid at the prices of the country");
        std::int64_t none = 0;
        CHECK(!ac::dub_price(c, me, "xxx", 120, none, nullptr), "no country speaks this");
        return check_dubs(c, why);
    }

    bool dv002_menu(std::string& why)
    {
        {
            ac::CareerService svc(fresh_dir("dv002"));
            REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
            const std::int64_t project = create_project(svc, "First Draft", "drama", "low", why);
            CHECK(project != 0, why);
            const ac::DubOptions o = options_for(svc, project);
            CHECK(o.project_id == project && o.reason.find("being edited") != std::string::npos, "not before the film is shot: " + o.reason);
            CHECK(code(order_dubs(svc, project, {"eng"})) == "invalid_stage", "and no order either");
            CHECK(options_for(svc, 999'999).project_id == 0, "an unknown film has no menu");
            const std::int64_t rival = scalar(svc.writer(), "SELECT id FROM project WHERE lead_company_id<>" + n(player_of(svc)) + " LIMIT 1;");
            CHECK(rival < 0 || (options_for(svc, rival).project_id == 0 && code(order_dubs(svc, rival, {"eng"})) == "not_owner"), "nor has the film of somebody else");
        }
        const Saved* s = edited_film(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "dv002b", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::uint64_t print = fingerprint_of(*svc);
        const ac::DubOptions o = options_for(*svc, s->project);
        CHECK(o.reason.empty() && o.movie_id == 0 && o.opens_at == 0 && o.stage == "postproduction", "a film that is edited can be dubbed: " + o.reason);
        std::set<std::string> spoken;
        const std::int64_t languages = scalar(c, "SELECT count(DISTINCT language_code) FROM market m WHERE language_code<>'hin' AND EXISTS(SELECT 1 FROM cinema_circuit x WHERE x.market_id=m.id);");
        CHECK(static_cast<std::int64_t>(o.languages.size()) == languages && languages >= 4, "every language of the other countries: " + n(languages));
        const std::int64_t today = cal::start_of_day(state_of(*svc).current_minute);
        std::int64_t before = 0;
        for (std::size_t i = 0; i < o.languages.size(); ++i)
        {
            const ac::DubOption& x = o.languages[i];
            CHECK(x.language_code != "hin" && spoken.insert(x.language_code).second && !x.name.empty() && !x.places.empty(), "languages of other countries, each once");
            CHECK(x.can_order && x.reason.empty() && x.state.empty() && x.cost_minor > 0, "can be ordered: " + x.reason);
            CHECK(x.ready_at >= today + ac::kDubWorkDays * kDay, "the work takes time");
            CHECK(x.worth_it == (x.earns_minor * 10'000 >= x.cost_minor * ac::kDubWorthBp), "worth it when it brings more than it costs");
            if (i > 0) CHECK(x.earns_minor - x.cost_minor <= before, "what pays best comes first");
            before = x.earns_minor - x.cost_minor;
            for (const ac::DubPlace& p : x.places)
            {
                CHECK(text_scalar(c, "SELECT language_code FROM market WHERE id=" + n(p.market_id) + ";") == x.language_code, "countries that speak it");
                CHECK(!p.event && p.subtitled_bp == ac::kForeignLanguageBp && p.dubbed_bp == ac::dubbed_audience_bp(p.habit) && p.extra_tickets >= 0, "with subtitles and with a dub");
            }
            std::printf("       %-12s %9lld more tickets, costs %lld, brings %lld%s\n", x.name.c_str(), (long long)x.extra_tickets, (long long)x.cost_minor, (long long)x.earns_minor, x.worth_it ? " (worth it)" : "");
        }
        CHECK(options_for(*svc, s->project, {market_of(c, "USA")}).languages.size() == 1U, "or only of some countries");
        CHECK(fingerprint_of(*svc) == print, "looking changes nothing");
        return true;
    }

    bool dv003_order(std::string& why)
    {
        const Saved* s = finished_film(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "dv003", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::uint64_t print = fingerprint_of(*svc);
        CHECK(code(order_dubs(*svc, s->project, {})) == "invalid_command" && code(order_dubs(*svc, s->project, {"hin"})) == "invalid_command" && code(order_dubs(*svc, s->project, {"xxx"})) == "invalid_command" &&
                  code(order_dubs(*svc, s->project, {"deu", "deu"})) == "invalid_command" && code(order_dubs(*svc, 999'999, {"deu"})) == "not_found",
              "what cannot be ordered");
        CHECK(fingerprint_of(*svc) == print, "refusals change nothing");
        const ac::DubOptions menu = options_for(*svc, s->project);
        const ac::DubOption* german = language_in(menu, "deu");
        const ac::DubOption* portuguese = language_in(menu, "por");
        CHECK(german != nullptr && portuguese != nullptr && german->can_order && portuguese->can_order, "German and Portuguese");
        const std::int64_t me = player_of(*svc), cash = cash_of(*svc, me), start = cal::start_of_day(state_of(*svc).current_minute);
        ac::CareerCommand command;
        command.command_id = "dubs-once";
        command.kind = ac::CommandKind::Studio;
        command.studio_action = ac::StudioAction::OrderDubs;
        command.studio.project_id = s->project;
        command.studio.languages = {"deu", "por"};
        CHECK(svc->execute(command).ok && svc->execute(command).ok, "ordered; the same command twice counts once");
        CHECK(cash_of(*svc, me) == cash - german->cost_minor - portuguese->cost_minor, "paid at once");
        CHECK(scalar(c, "SELECT count(*) FROM project_dub WHERE state='active' AND rule_version_id=40 AND due_at=" + n(start + ac::kDubWorkDays * kDay) + ";") == 2, "two orders, ready in three weeks");
        command.studio.languages = {"deu"};
        CHECK(!svc->execute(command).ok, "the same id with other languages is no repetition");
        CHECK(code(order_dubs(*svc, s->project, {"deu"})) == "invalid_stage" && code(order_dubs(*svc, s->project, {"rus", "por"})) != "ok", "each language once");
        const ac::DubOptions now = options_for(*svc, s->project);
        CHECK(language_in(now, "deu")->state == "active" && language_in(now, "deu")->cost_minor == german->cost_minor && !language_in(now, "deu")->can_order, "the menu shows what is being made");
        REQUIRE(check_dubs(c, why));
        REQUIRE(advance_to(*svc, start + ac::kDubWorkDays * kDay - 1, why));
        CHECK(scalar(c, "SELECT count(*) FROM movie_version WHERE method='dub' AND movie_id=" + n(menu.movie_id) + ";") == 0, "not a minute early");
        REQUIRE(advance_days(*svc, 1, why));
        CHECK(scalar(c, "SELECT count(*) FROM movie_version WHERE method='dub' AND movie_id=" + n(menu.movie_id) + ";") == 2 && scalar(c, "SELECT count(*) FROM project_dub WHERE state='done' AND project_id=" + n(s->project) + ";") == 2, "both are finished");
        CHECK(inbox_count(c, "release.dubs") == 1, "one letter for both");
        CHECK(!c.execute("UPDATE project_dub SET cost_minor=1;") && !c.execute("DELETE FROM project_dub;"), "a finished dub stays on record");
        REQUIRE(check_dubs(c, why));
        // Without money there is no dub.
        CHECK(language_in(options_for(*svc, s->project), "eng") != nullptr, "English is left");
        const std::int64_t left = cash_of(*svc, me);
        pc::LedgerPosting p;
        p.company_id = me;
        p.currency_code = menu.currency;
        p.source_key = "test:gone";
        p.business_group = "test";
        p.memo = "Money gone";
        p.at_minute = state_of(*svc).current_minute;
        p.lines = {{pc::kAccountEquity, left - 1, 0}, {pc::kAccountCash, 0, left - 1}};
        std::string e;
        CHECK(pc::post_entry(c, p, nullptr, &e), e);
        CHECK(code(order_dubs(*svc, s->project, {"eng"})) == "insufficient_funds", "without money there is no dub");
        return true;
    }

    bool dv004_more_tickets(std::string& why)
    {
        const Saved* s = finished_film(why);
        if (s == nullptr) return false;
        std::map<bool, std::map<std::int64_t, std::int64_t>> sold;
        std::map<bool, std::int64_t> receipts;
        std::vector<std::int64_t> abroad;
        std::int64_t home = 0, cost = 0, expected = 0;
        for (const bool dubbed : {false, true})
        {
            auto svc = fork(*s, dubbed ? "dv004a" : "dv004b", why);
            if (!svc) return false;
            SqliteConnection& c = svc->writer();
            home = home_market(*svc);
            const std::int64_t germany = market_of(c, "DEU"), brazil = market_of(c, "BRA"), usa = market_of(c, "USA");
            abroad = {germany, brazil, usa};
            const std::int64_t opens = friday_after(*svc, 28);
            ac::DistributionQuote before, after;
            const std::int64_t partner = accepting_distributor(*svc, s->project, germany);
            CHECK(ac::quote_distribution(c, s->project, germany, partner, before, nullptr), "a quote");
            CHECK(before.shown_in == "subtitles" && before.dub_ready_at == 0 && before.dubbed_share_bp > before.forecast_share_bp, "with subtitles; a dub would lift it");
            REQUIRE(open_in(*svc, s->project, abroad, opens, why));
            const std::int64_t run = run_of(c, s->project);
            for (const std::int64_t m : abroad) CHECK(shown_in(c, run, m) == "subtitles", "planned with subtitles");
            CHECK(shown_in(c, run, home) == "original" && language_bp(c, run, home) == 10'000, "at home as it was made");
            const std::int64_t subtitled = language_bp(c, run, germany);
            if (dubbed)
            {
                const ac::DubOptions menu = options_for(*svc, s->project);
                CHECK(menu.opens_at == opens, "the menu knows the opening");
                for (const char* language : {"deu", "por"})
                {
                    const ac::DubOption* o = language_in(menu, language);
                    CHECK(o != nullptr && o->can_order && o->places.front().opens && o->extra_tickets > 0, "it would help there");
                    cost += o->cost_minor;
                    expected += o->extra_tickets;
                }
                const ac::DubOption* russian = language_in(menu, "zho") != nullptr ? language_in(menu, "zho") : language_in(menu, "rus");
                CHECK(russian == nullptr || (!russian->can_order && russian->reason.find("does not open") != std::string::npos), "a language nobody would hear is not offered");
                CHECK(order_dubs(*svc, s->project, {"deu", "por"}).ok, "ordered");
                // Ready three weeks from now and the film opens in four, so distributors count on it from today.
                CHECK(shown_in(c, run, germany) == "dub" && shown_in(c, run, brazil) == "dub" && shown_in(c, run, usa) == "subtitles", "heard dubbed from the first day");
                const std::int64_t now = language_bp(c, run, germany);
                CHECK(now > subtitled && std::abs(now * ac::kForeignLanguageBp - subtitled * ac::dubbed_audience_bp("DEU")) <= 10'000, "by the habit of the country: " + n(subtitled) + " to " + n(now));
                CHECK(ac::quote_distribution(c, s->project, germany, partner, after, nullptr) && after.shown_in == "dub" && after.dub_ready_at > 0 && after.forecast_share_bp == after.dubbed_share_bp && after.forecast_share_bp == before.dubbed_share_bp,
                      "the quote says what it will be");
            }
            REQUIRE(advance_until(*svc, [&] { return run_status(c, run) == "completed"; }, 200, why));
            for (const std::int64_t m : {home, germany, brazil, usa}) sold[dubbed][m] = sold_in(c, run, m);
            receipts[dubbed] = scalar(c, "SELECT producer_receipts_minor FROM release_run WHERE id=" + n(run) + ";");
            if (dubbed) CHECK(inbox_count(c, "release.dubs") == 1, "a letter says when they are ready");
            REQUIRE(check_dubs(c, why));
            REQUIRE(check_release_invariants(c, why));
        }
        const std::int64_t germany = abroad[0], brazil = abroad[1], usa = abroad[2];
        const std::int64_t extra = sold[true][germany] - sold[false][germany] + sold[true][brazil] - sold[false][brazil];
        std::printf("       Germany %lld with subtitles, %lld dubbed; Brazil %lld and %lld; USA %lld and %lld; home %lld and %lld\n", (long long)sold[false][germany], (long long)sold[true][germany], (long long)sold[false][brazil], (long long)sold[true][brazil],
                    (long long)sold[false][usa], (long long)sold[true][usa], (long long)sold[false][home], (long long)sold[true][home]);
        std::printf("       %lld tickets more, %lld were expected; receipts %lld and %lld, the dubs cost %lld\n", (long long)extra, (long long)expected, (long long)receipts[false], (long long)receipts[true], (long long)cost);
        CHECK(sold[true][germany] * 10 >= sold[false][germany] * 14 && sold[true][brazil] * 10 >= sold[false][brazil] * 14, "a dubbed film sells far more tickets where people like dubs");
        CHECK(sold[true][usa] * 100 >= sold[false][usa] * 75 && sold[true][usa] * 100 <= sold[false][usa] * 130 && sold[true][home] * 100 >= sold[false][home] * 75 && sold[true][home] * 100 <= sold[false][home] * 130, "elsewhere only chance makes a difference");
        CHECK(extra * 3 >= expected && extra <= expected * 3, "about as many as the menu said");
        CHECK(receipts[true] > receipts[false], "and the studio earns more");
        return true;
    }

    bool dv005_after_the_opening(std::string& why)
    {
        const Saved* s = finished_film(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "dv005", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t germany = market_of(c, "DEU"), opens = friday_after(*svc, 14);
        REQUIRE(open_in(*svc, s->project, {germany}, opens, why));
        const std::int64_t run = run_of(c, s->project);
        REQUIRE(advance_to(*svc, opens - 4 * kDay, why));
        std::int64_t before = 0;
        for (const std::int64_t week : {12, 8, 5, 3, 1, 0})
        {
            std::vector<ac::DubOutlook> look;
            std::string e;
            CHECK(ac::dub_outlook(c, s->project, opens + week * 7 * kDay, state_of(*svc).current_minute, look, &e), e);
            const auto there = std::find_if(look.begin(), look.end(), [&](const ac::DubOutlook& d) { return d.market_id == germany; });
            CHECK(there != look.end() && there->opens && there->extra_tickets >= before, "the sooner the better");
            before = there->extra_tickets;
        }
        CHECK(before > 0, "it would help");
        REQUIRE(advance_to(*svc, opens + 3 * kDay, why));
        const std::int64_t subtitled = language_bp(c, run, germany);
        CHECK(order_dubs(*svc, s->project, {"deu"}).ok, "a film in cinemas can still be dubbed");
        CHECK(shown_in(c, run, germany) == "subtitles" && language_bp(c, run, germany) == subtitled, "nobody hears it before it is made");
        const std::int64_t ready = scalar(c, "SELECT due_at FROM project_dub WHERE project_id=" + n(s->project) + ";");
        ac::DistributionQuote q;
        CHECK(ac::quote_distribution(c, s->project, germany, distributor_in(c, germany), q, nullptr) && q.dub_ready_at == ready, "the quote names the day");
        REQUIRE(advance_to(*svc, ready - kDay, why));
        CHECK(shown_in(c, run, germany) == "subtitles", "with subtitles until then");
        REQUIRE(advance_days(*svc, 2, why));
        CHECK(shown_in(c, run, germany) == "dub" && language_bp(c, run, germany) > subtitled, "then dubbed");
        CHECK(text_scalar(c, "SELECT body FROM inbox_item WHERE kind='release.dubs' ORDER BY id DESC LIMIT 1;").find("from today on") != std::string::npos, "the letter says so");
        REQUIRE(check_dubs(c, why));
        REQUIRE(advance_until(*svc, [&] { return run_status(c, run) == "completed"; }, 200, why));
        const ac::DubOptions over = options_for(*svc, s->project);
        CHECK(over.reason.find("Back Catalogue") != std::string::npos && code(order_dubs(*svc, s->project, {"por"})) == "invalid_stage" && language_in(over, "deu") != nullptr && language_in(over, "deu")->state == "done", "after its run dubs belong to the Back Catalogue");
        REQUIRE(check_dubs(c, why));

        // One that is ready only after the run waits for a return. The same film without a dub says when its run ends.
        std::int64_t end = 0;
        for (const bool late : {false, true})
        {
            auto other = fork(*s, late ? "dv005_late" : "dv005_plain", why);
            if (!other) return false;
            SqliteConnection& d = other->writer();
            REQUIRE(open_in(*other, s->project, {germany}, opens, why));
            const std::int64_t plain = run_of(d, s->project);
            if (late)
            {
                REQUIRE(advance_to(*other, end - 5 * kDay, why));
                const ac::CommandResult last = order_dubs(*other, s->project, {"deu"});
                CHECK(last.ok, "ordered in the last days: " + last.error);
            }
            REQUIRE(advance_until(*other, [&] { return text_scalar(d, "SELECT status FROM release_market WHERE run_id=" + n(plain) + " AND market_id=" + n(germany) + ";") == "ended"; }, 200, why));
            if (!late)
            {
                end = state_of(*other).current_minute; // Germany has stopped, the film runs on at home
                const ac::DubOptions stopped = options_for(*other, s->project);
                CHECK(run_status(d, plain) != "completed" && language_in(stopped, "deu") != nullptr && language_in(stopped, "deu")->reason.find("no cinemas") != std::string::npos, "a dub nobody could hear is refused");
                continue;
            }
            REQUIRE(advance_days(*other, 25, why));
            CHECK(scalar(d, "SELECT count(*) FROM project_dub WHERE state='done' AND project_id=" + n(s->project) + ";") == 1 && shown_in(d, plain, germany) == "subtitles", "a finished run stays as it was");
            CHECK(text_scalar(d, "SELECT body FROM inbox_item WHERE kind='release.dubs' ORDER BY id DESC LIMIT 1;").find("No cinema shows the film there now. The dub counts when it returns") != std::string::npos, "and the letter says what it is good for");
            REQUIRE(check_dubs(d, why));
        }
        return true;
    }

    bool dv006_while_edited(std::string& why)
    {
        const Saved* s = edited_film(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "dv006", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        // Early orders wait for the film; the last ones come after it.
        const ac::DubOption early = *language_in(options_for(*svc, s->project), "deu");
        CHECK(order_dubs(*svc, s->project, {"deu", "por", "jpn"}).ok, "ordered while the film is edited");
        const std::int64_t due = scalar(c, "SELECT max(due_at) FROM project_dub;");
        for (int day = 0; day < 400 && stage_of(c, s->project) == "postproduction"; ++day)
        {
            CHECK(scalar(c, "SELECT count(*) FROM project_dub WHERE state<>'active' AND project_id=" + n(s->project) + ";") == 0, "nothing is finished before the film");
            REQUIRE(advance_days(*svc, 1, why));
        }
        CHECK(stage_of(c, s->project) == "release_ready", "the film is finished");
        const std::int64_t finished = scalar(c, "SELECT created_at FROM movie WHERE project_id=" + n(s->project) + ";");
        CHECK(due < finished, "the voices were recorded long before");
        CHECK(scalar(c, "SELECT count(*) FROM project_dub WHERE state='done' AND closed_at=" + n(finished) + " AND project_id=" + n(s->project) + ";") == 3, "and are ready with the film");
        CHECK(inbox_count(c, "release.dubs") == 1, "one letter for three languages");
        std::printf("       expected ready %s, finished %s\n", cal::format_minute(early.ready_at).c_str(), cal::format_minute(finished).c_str());
        CHECK(std::abs(early.ready_at - finished) <= 60 * kDay, "about when the menu said");
        REQUIRE(check_dubs(c, why));
        // Such a film opens dubbed without anything else to do, and a partner counts it in.
        for (const std::int64_t m : release_markets(*svc)) CHECK(force_audience(c, s->project, m, 5'000, 6'000, state_of(*svc).current_minute), "interest");
        const std::int64_t germany = market_of(c, "DEU");
        ac::DistributionQuote q;
        CHECK(ac::quote_distribution(c, s->project, germany, distributor_in(c, germany, true), q, nullptr) && q.shown_in == "dub" && q.dub_ready_at == finished, "distributors know");
        REQUIRE(open_in(*svc, s->project, {}, friday_after(*svc, 14), why));
        return check_release_invariants(c, why);
    }

    bool dv007_cancelled(std::string& why)
    {
        const Saved* s = edited_film(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "dv007", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        CHECK(order_dubs(*svc, s->project, {"deu"}).ok, "ordered");
        const std::int64_t me = player_of(*svc), cash = cash_of(*svc, me);
        CHECK(studio(*svc, ac::StudioAction::CancelProject, project_args(s->project)).ok, "the film is given up");
        CHECK(text_scalar(c, "SELECT state FROM project_dub;") == "cancelled" && cash_of(*svc, me) <= cash, "and its dub with it; the money is spent");
        REQUIRE(advance_days(*svc, 40, why));
        CHECK(text_scalar(c, "SELECT state FROM project_dub WHERE project_id=" + n(s->project) + ";") == "cancelled" && inbox_count(c, "release.dubs") == 0, "nothing comes of it");
        CHECK(options_for(*svc, s->project).reason == "This film was cancelled.", "nor can more be ordered");
        return check_dubs(c, why);
    }

    bool dv008_events(std::string& why)
    {
        // An American studio: what is mega there is as large as films get everywhere.
        ac::CareerService svc(fresh_dir("dv008"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major, 2026U, "USA"), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t project = create_project(svc, "Ten Thousand Suns", "action", "low", why);
        CHECK(project != 0, why);
        REQUIRE(staff_core(svc, project, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
        REQUIRE(produce(svc, project, why));
        CHECK(options_for(svc, project).languages.size() >= 2U && options_for(svc, project).languages.front().can_order, "a small one can be dubbed");
        CHECK(c.execute(("UPDATE project_plan SET budget_tier='mega' WHERE project_id=" + n(project) + ";").c_str()), "a film as large as they come: " + c.last_error());
        const ac::DubOptions o = options_for(svc, project);
        std::size_t events = 0;
        for (const ac::DubOption& x : o.languages)
        {
            bool all = true;
            for (const ac::DubPlace& p : x.places)
            {
                ac::DistributionQuote q;
                CHECK(ac::quote_distribution(c, project, p.market_id, distributor_in(c, p.market_id), q, nullptr) && (q.shown_in == "dub") == p.event, "distributors dub an event themselves");
                CHECK(!p.event || (p.subtitled_bp == ac::kForeignEventBp && p.dubbed_bp >= p.subtitled_bp), "and most people can follow it");
                all = all && p.event;
                events += p.event ? 1U : 0U;
            }
            CHECK(x.can_order == !all && (!all || x.reason.find("themselves") != std::string::npos), "so there is nothing to order: " + x.reason);
        }
        CHECK(events > 0U, "it is an event somewhere");
        return true;
    }

    bool dv009_back_catalogue(std::string& why)
    {
        const Saved* s = finished_film(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "dv009", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t me = player_of(*svc), germany = market_of(c, "DEU"), brazil = market_of(c, "BRA");
        const std::int64_t price = language_in(options_for(*svc, s->project), "por")->cost_minor;
        CHECK(order_dubs(*svc, s->project, {"deu"}).ok, "a German dub before the opening");
        REQUIRE(open_in(*svc, s->project, {germany}, friday_after(*svc, 28), why));
        const std::int64_t first = run_of(c, s->project), movie = scalar(c, "SELECT id FROM movie WHERE project_id=" + n(s->project) + ";");
        REQUIRE(advance_until(*svc, [&] { return run_status(c, first) == "completed"; }, 200, why));
        ac::EditionOptions menu;
        std::string e;
        CHECK(ac::edition_options(c, me, movie, state_of(*svc).current_minute, menu, &e), e);
        bool german = false, portuguese = false;
        for (const ac::EditionOption& x : menu.editions)
        {
            if (x.kind != ac::EditionKind::Dub) continue;
            if (x.language_code == "deu") german = x.state == "done" && !x.can_order && x.rating > 0;
            if (x.language_code != "por") continue;
            // Prices move with the months; the two menus agree within a tenth.
            portuguese = x.can_order && x.cost_minor * 10 >= price * 9 && x.cost_minor * 10 <= price * 11;
        }
        CHECK(german && portuguese, "the Back Catalogue knows the German dub and asks the same price for others");
        // A return hears both: the old dub, and one that is finished after it was planned.
        ac::StudioArgs a;
        a.movie_id = movie;
        a.edition = "dub";
        a.languages = {"por"};
        REQUIRE(advance_days(*svc, 400, why));
        ac::ReturnRequest request;
        request.movie_id = movie;
        request.release_at = friday_after(*svc, 40);
        ac::RereleaseOutlook look;
        CHECK(ac::rerelease_outlook(c, me, request, state_of(*svc).current_minute, look, &e), "a return: " + e + look.problem);
        std::size_t seen = 0;
        for (const auto& m : look.markets)
        {
            if (m.market_id == germany) seen += m.dubbed ? 1U : 0U;
            if (m.market_id == brazil) seen += m.dubbed ? 0U : 1U;
        }
        CHECK(seen == 2U, "a return is heard in the dub of the first run");
        const ac::CommandResult r = studio(*svc, ac::StudioAction::OrderEdition, a);
        CHECK(r.ok, "a dub for the return: " + r.error);
        CHECK(scalar(c, "SELECT due_at-ordered_at FROM edition_job WHERE id=" + n(r.entity_id) + ";") <= (ac::kDubWorkDays + 1) * kDay && scalar(c, "SELECT rule_version_id FROM edition_job WHERE id=" + n(r.entity_id) + ";") == 40, "made as fast as any other");
        REQUIRE(advance_days(*svc, 25, why));
        std::map<std::string, std::int64_t> dubs;
        CHECK(ac::film_dubs(c, s->project, dubs, &e) && dubs.size() == 2U && dubs.count("deu") == 1U && dubs.count("por") == 1U, "both count");
        return check_dubs(c, why);
    }

    bool dv010_rivals(std::string& why)
    {
        ac::CareerService svc(fresh_dir("dv010"));
        REQUIRE(create(svc, setup(dc::WorldSize::Standard, dc::CapitalTier::Established, 7U), why));
        SqliteConnection& c = svc.writer();
        REQUIRE(advance_to(svc, cal::add_months(state_of(svc).current_minute, 18), why));
        const std::int64_t orders = scalar(c, "SELECT count(*) FROM project_dub;"), films = scalar(c, "SELECT count(DISTINCT project_id) FROM project_dub;");
        const std::int64_t dubbed = scalar(c, "SELECT count(*) FROM release_market WHERE shown_in='dub';"), subtitled = scalar(c, "SELECT count(*) FROM release_market WHERE shown_in='subtitles';");
        std::printf("       rivals ordered %lld dubs for %lld films; %lld countries saw a film dubbed, %lld with subtitles, %lld in its own language\n", (long long)orders, (long long)films, (long long)dubbed, (long long)subtitled,
                    (long long)scalar(c, "SELECT count(*) FROM release_market WHERE shown_in='original';"));
        CHECK(orders >= 10 && films >= 3 && subtitled > 0, "rivals have films dubbed, but not all of them");
        CHECK(scalar(c, "SELECT count(*) FROM project_dub d JOIN release_run r ON r.project_id=d.project_id AND r.kind='original' AND r.status<>'cancelled' WHERE d.due_at>r.release_at;") == 0, "always in time for the opening");
        CHECK(scalar(c, "SELECT count(*) FROM project_dub d WHERE NOT EXISTS(SELECT 1 FROM release_run r JOIN release_market rm ON rm.run_id=r.id JOIN market m ON m.id=rm.market_id WHERE r.project_id=d.project_id AND m.language_code=d.language_code);") == 0, "only for countries where the film opens");
        CHECK(scalar(c, "SELECT count(*) FROM inbox_item WHERE kind='release.dubs';") == 0, "and nobody writes to the player about it");
        REQUIRE(check_dubs(c, why));
        return check_release_invariants(c, why);
    }

    bool dv011_same_world(std::string& why)
    {
        const Saved* s = edited_film(why);
        if (s == nullptr) return false;
        std::vector<std::uint64_t> prints;
        for (const int step : {1, 13, 200})
        {
            auto svc = fork(*s, "dv011_" + n(step), why);
            if (!svc) return false;
            g_command_counter = 900'000;
            CHECK(order_dubs(*svc, s->project, {"deu", "zho"}).ok || order_dubs(*svc, s->project, {"deu", "por"}).ok, "ordered");
            const std::int64_t until = state_of(*svc).current_minute + 200 * kDay;
            while (state_of(*svc).current_minute < until) REQUIRE(advance_to(*svc, std::min(until, state_of(*svc).current_minute + step * kDay), why));
            if (step == 13)
            {
                const std::string uuid = svc->open_uuid();
                std::string e;
                svc->close_career();
                CHECK(svc->open_career(uuid, &e), "reopen: " + e);
            }
            REQUIRE(check_dubs(svc->writer(), why));
            prints.push_back(fingerprint_of(*svc));
        }
        CHECK(prints[0] == prints[1] && prints[1] == prints[2], "day by day, in larger steps or at once: the same world");
        return true;
    }

    bool dv012_older_save(std::string& why)
    {
        const Saved* s = finished_film(why);
        if (s == nullptr) return false;
        std::int64_t run = 0, germany = 0, sold = 0;
        {
            auto svc = fork(*s, "dv012", why);
            if (!svc) return false;
            SqliteConnection& c = svc->writer();
            germany = market_of(c, "DEU");
            CHECK(order_dubs(*svc, s->project, {"deu"}).ok, "a dub");
            REQUIRE(open_in(*svc, s->project, {germany}, friday_after(*svc, 28), why));
            run = run_of(c, s->project);
            REQUIRE(advance_days(*svc, 45, why));
            sold = sold_in(c, run, germany);
        }
        const fs::path root = g_test_dir / "dv012";
        {
            SqliteConnection c;
            CHECK(c.open(plat::utf8_from_path(root / plat::path_from_utf8(s->uuid) / "career.sqlite3")), "open the file");
            REQUIRE(older_saves::remove_dubbing(c, &why));
            CHECK(scalar(c, "PRAGMA user_version;") == 28 && scalar(c, "SELECT count(*) FROM sqlite_master WHERE name='project_dub';") == 0, "a file of schema 28");
        }
        ac::CareerService svc(root);
        std::string e;
        CHECK(svc.open_career(s->uuid, &e), "open the older save: " + e);
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "PRAGMA user_version;") == 29 && scalar(c, "SELECT count(*) FROM rule_version WHERE id=40;") == 1, "upgraded to schema 29");
        CHECK(scalar(c, "SELECT count(*) FROM release_market WHERE shown_in IS NOT NULL;") == 0 && sold_in(c, run, germany) == sold, "how old releases were shown is not known, and nothing else changed");
        const ac::DubOption* german = nullptr;
        const ac::DubOptions menu = options_for(svc, s->project);
        german = language_in(menu, "deu");
        CHECK(german != nullptr && german->can_order, "dubs can be ordered in it");
        const ac::CommandResult again = order_dubs(svc, s->project, {"deu"});
        CHECK(again.ok, "ordered: " + again.error_code + " " + again.error);
        REQUIRE(advance_days(svc, 25, why));
        CHECK(run_status(c, run) != "playing" || shown_in(c, run, germany) == "dub", "and are heard");
        CHECK(scalar(c, "SELECT count(*) FROM project_dub WHERE state='done' AND project_id=" + n(s->project) + ";") == 1, "finished");
        return check_release_invariants(c, why);
    }

    struct TestCase
    {
        const char* id;
        const char* name;
        std::function<bool(std::string&)> fn;
    };

    const TestCase kTests[] = {
        {"DV-001", "what countries are used to, and what a dub costs", dv001_rules},
        {"DV-002", "the menu: when a film can be dubbed and what each language would bring", dv002_menu},
        {"DV-003", "an order is paid once and finished three weeks later", dv003_order},
        {"DV-004", "a film that opens dubbed sells more tickets there and nowhere else", dv004_more_tickets},
        {"DV-005", "a dub that comes after the opening counts from the day it is ready", dv005_after_the_opening},
        {"DV-006", "dubs ordered while the film is edited are ready with it", dv006_while_edited},
        {"DV-007", "a cancelled film takes its dubs along", dv007_cancelled},
        {"DV-008", "distributors dub the largest films themselves", dv008_events},
        {"DV-009", "a dub of the first run is heard when the film returns", dv009_back_catalogue},
        {"DV-010", "rivals have films dubbed where that pays", dv010_rivals},
        {"DV-011", "daily steps, one jump and reopening give the same world", dv011_same_world},
        {"DV-012", "careers from before go on and can order dubs", dv012_older_save},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_dubs_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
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
    std::printf("\n%d/%d dubs tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
