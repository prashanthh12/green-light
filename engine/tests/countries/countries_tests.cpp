// Tests of the countries and their cinemas (CO-001 ..): nineteen countries in the
// standard world, the real number of screens in each, a home anywhere, chains
// that follow the visitors from there, special halls that follow them too, and
// older careers that keep the network they were made with (ADR 0023).
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally ids (CO-001,CO-004) as argv[2].

#include "../../src/application/career/career_service.h"
#include "../../src/application/career/dubbing.h"
#include "../../src/application/career/career_world_builder.h"
#include "../../src/application/career/exchange_rates.h"
#include "../../src/application/career/long_term.h"
#include "../../src/application/career/premium_formats.h"
#include "../../src/application/career/release_operations.h"
#include "../../src/application/career/release_rules.h"
#include "../../src/application/career/studio_operations.h"
#include "../../src/application/career/studio_rules.h"
#include "../../src/application/career/world_data_pack.h"
#include "../../src/core/calendar/civil_calendar.h"
#include "../../src/core/platform/utf8_path.h"
#include "../../src/persistence/career/career_queries.h"
#include "../../src/persistence/career/career_repository.h"
#include "../../src/persistence/career/career_schema.h"
#include "../../src/persistence/sqlite/sqlite_configuration.h"
#include "../../src/persistence/sqlite/sqlite_connection.h"
#include "../support/archive_checks.h"
#include "../support/exchange_checks.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <map>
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

    dc::CareerSetup setup(dc::WorldSize size, dc::CapitalTier capital, const std::string& home = "IND", std::uint32_t seed = 2026U)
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

    std::string run_status(SqliteConnection& c, std::int64_t run) { return text_scalar(c, "SELECT status FROM release_run WHERE id=" + n(run) + ";"); }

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

    std::int64_t market_of(SqliteConnection& c, const std::string& code) { return scalar(c, "SELECT COALESCE((SELECT id FROM market WHERE code='" + code + "'),0);"); }

    std::int64_t screens_in(SqliteConnection& c, std::int64_t market) { return scalar(c, "SELECT COALESCE(sum(screens),0) FROM cinema_circuit WHERE market_id=" + n(market) + ";"); }

    std::int64_t date(std::int32_t y, unsigned m, unsigned d) { return cal::minute_from_date(cal::CivilDate{y, m, d}); }

    std::size_t count_in(SqliteConnection& c, std::int64_t market, const std::string& role)
    {
        return static_cast<std::size_t>(scalar(c, "SELECT count(*) FROM company co JOIN company_role r ON r.company_id=co.id AND r.role='" + role + "' WHERE co.home_market_id=" + n(market) + " AND co.is_player=0;"));
    }

    /** No chain ever gives out more screens than it has, and no film more than half of a chain's standard ones. */
    bool check_screens(SqliteConnection& c, std::string& why)
    {
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT a.circuit_id AS k,p.week_start,sum(p.screens) AS s FROM programme_week p JOIN exhibition_agreement a ON a.id=p.agreement_id GROUP BY 1,2) x "
                        "JOIN cinema_circuit ci ON ci.id=x.k WHERE x.s>ci.screens+ci.screens*" + n(ac::kScreensStepPct) + "/100+1;") == 0, "a chain gives out more screens than it has");
        CHECK(scalar(c, "SELECT count(*) FROM programme_week p JOIN exhibition_agreement a ON a.id=p.agreement_id JOIN cinema_circuit ci ON ci.id=a.circuit_id WHERE p.format='2d' AND p.week_start>=(SELECT max(week_start) FROM programme_week) "
                        "AND p.screens>max(1,ci.screens/2) AND p.seats_per_day>0 AND NOT EXISTS(SELECT 1 FROM show_day s WHERE s.run_id=a.run_id AND s.contract_id=a.contract_id AND s.day>=p.week_start AND s.sold*2>s.capacity);") == 0,
              "one film has more than half of a chain without having sold the seats");
        return true;
    }

    // =====================================================================
    // Tests
    // =====================================================================

    bool co001_standard_world(std::string& why)
    {
        ac::CareerService svc(fresh_dir("co001"));
        REQUIRE(create(svc, setup(dc::WorldSize::Standard, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        const dc::WorldCounts counts = dc::WorldCounts::for_size(dc::WorldSize::Standard);
        CHECK(counts.markets == ac::curated_market_templates().size() && scalar(c, "SELECT count(*) FROM market;") == 19, "nineteen countries");
        CHECK(scalar(c, "SELECT count(*) FROM currency;") == 16 && scalar(c, "SELECT count(*) FROM language;") == 14 && scalar(c, "SELECT count(*) FROM market WHERE currency_code='EUR';") == 4, "currencies and languages, some of them shared");
        CHECK(scalar(c, "SELECT count(*) FROM studio_profile;") == counts.npc_studios + 1 || scalar(c, "SELECT count(*) FROM studio_profile;") == counts.npc_studios, "the studios of the world");
        std::int64_t all = 0;
        for (const ac::MarketTemplate& t : ac::curated_market_templates())
        {
            const std::int64_t m = market_of(c, t.code), screens = screens_in(c, m);
            CHECK(m > 0 && screens == t.screens, std::string(t.name) + " has " + n(screens) + " screens, not " + n(t.screens));
            CHECK(count_in(c, m, "distributor") >= 2U && count_in(c, m, "exhibitor") >= 2U && count_in(c, m, "studio") >= 1U, std::string("companies in ") + t.name);
            CHECK(scalar(c, "SELECT count(DISTINCT f.profession) FROM person p JOIN person_profession f ON f.person_id=p.id AND f.is_primary=1 WHERE p.home_market_id=" + n(m) + ";") == 6, std::string("six professions in ") + t.name);
            CHECK(scalar(c, "SELECT count(*) FROM market_genre_affinity WHERE market_id=" + n(m) + ";") > 0 && scalar(c, "SELECT count(*) FROM market_exhibition WHERE market_id=" + n(m) + ";") == 1, std::string("taste and taxes in ") + t.name);
            CHECK(std::string(t.currency_code) == "USD" || scalar(c, "SELECT count(*) FROM exchange_rate WHERE currency_code='" + std::string(t.currency_code) + "';") > 0, std::string("a rate for ") + t.currency_code);
            // Special halls follow the visitors: about as many as busy cinemas would have, and none where there is no chain large enough.
            const std::int64_t special = scalar(c, "SELECT COALESCE(sum(f.screens),0) FROM circuit_format f JOIN cinema_circuit ci ON ci.id=f.circuit_id WHERE ci.market_id=" + n(m) + ";");
            CHECK(special <= ac::busy_screens(t.screens, t) * 60 / 100 + 7 * scalar(c, "SELECT count(*) FROM cinema_circuit WHERE market_id=" + n(m) + ";"), std::string(t.name) + " has " + n(special) + " special halls");
            all += screens;
        }
        CHECK(screens_in(c, market_of(c, "CHN")) == 93'187 && screens_in(c, market_of(c, "USA")) == 38'000, "China and the United States");
        CHECK(all == 198'168 && all == scalar(c, "SELECT sum(screens) FROM cinema_circuit;"), "all screens: " + n(all));
        CHECK(text_scalar(c, "SELECT version||'/'||status FROM rule_version WHERE id=" + n(ac::kRuleCountries) + ";") == std::string(ac::kCountriesVersion) + "/provisional" &&
                  scalar(c, "SELECT json_extract(config_json,'$.screens.CHN') FROM rule_version WHERE id=" + n(ac::kRuleCountries) + ";") == 93'187, "the numbers are recorded with the career");
        CHECK(scalar(c, "SELECT count(*) FROM pragma_foreign_key_check;") == 0, "foreign keys valid");
        return true;
    }

    bool co002_homes(std::string& why)
    {
        const auto& templates = ac::curated_market_templates();
        for (const dc::WorldSize size : {dc::WorldSize::Mvp, dc::WorldSize::Standard})
        {
            for (std::size_t i = 0; i < templates.size(); ++i)
            {
                const ac::MarketTemplate& t = templates[i];
                const ac::WorldBuildResult r = ac::build_career_world(setup(size, dc::CapitalTier::Indie, t.code));
                std::string e;
                CHECK(r.ok && ac::validate_career_world(r.world, &e), std::string("at home in ") + t.name + ": " + r.error + e);
                const ac::CareerWorld& w = r.world;
                const std::size_t place = size == dc::WorldSize::Standard || i < 5U ? i : 4U;
                CHECK(w.player_market_id == static_cast<std::int64_t>(place) + 1 && w.markets[place].code == t.code && w.companies[0].currency_code == t.currency_code, std::string("the place of ") + t.name);
                for (std::size_t k = 0; k < w.markets.size(); ++k) CHECK(k == place || w.markets[k].code == templates[k].code, "the other countries stay where they are");
            }
        }
        // A studio in a country that a small world would not have: it works like any other.
        ac::CareerService svc(fresh_dir("co002"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Established, "MEX"), why));
        SqliteConnection& c = svc.writer();
        CHECK(home_market(svc) == 5 && screens_in(c, 5) == ac::find_market_template("MEX")->screens && market_of(c, "BRA") == 0, "Mexico takes the last place");
        REQUIRE(advance_days(svc, 60, why));
        REQUIRE(check_release_invariants(c, why));
        return true;
    }

    bool co003_rules(std::string& why)
    {
        const auto codes = [](std::size_t count, const std::string& home) {
            std::string out;
            for (const ac::MarketTemplate* t : ac::world_countries(count, home)) out += (out.empty() ? "" : " ") + std::string(t->code);
            return out;
        };
        CHECK(codes(5U, "IND") == "IND USA JPN DEU BRA" && codes(5U, "BRA") == "IND USA JPN DEU BRA", "the first five");
        CHECK(codes(5U, "CHN") == "IND USA JPN DEU CHN" && codes(1U, "KOR") == "KOR", "a home takes the last place");
        CHECK(codes(19U, "TUR") == "IND USA JPN DEU BRA NGA AUS CHN KOR GBR MEX EGY FRA ITA ESP RUS IDN TUR CAN" && codes(5U, "XXX") == "IND USA JPN DEU BRA", "all of them, and nothing for an unknown home");

        std::int64_t all = 0;
        for (const ac::MarketTemplate& t : ac::curated_market_templates())
        {
            const std::int64_t busy = ac::busy_screens(t.screens, t);
            CHECK(t.screens > 0 && busy > 0 && busy <= t.screens, std::string("busy screens of ") + t.name + ": " + n(busy));
            CHECK(ac::screens_for_visits(t.code, true, 5'000'000, 5'000'000) == t.screens, "the real number at the start");
            CHECK(ac::screens_for_visits(t.code, true, 6'000'000, 5'000'000) == t.screens * 6 / 5 && ac::screens_for_visits(t.code, true, 2'500'000, 5'000'000) == t.screens / 2, "more and fewer with the visits");
            CHECK(ac::name_style_of(t.code, 1) == t.name_style && ac::name_style_of(t.code, 9) == t.name_style, "names go with the country, not with its place");
            all += t.screens;
        }
        CHECK(all == 198'168, "screens of the nineteen: " + n(all));
        // The United States and China have many more screens than their visitors fill, India and Nigeria do not.
        const ac::MarketTemplate &usa = *ac::find_market_template("USA"), &china = *ac::find_market_template("CHN"), &india = *ac::find_market_template("IND");
        CHECK(ac::busy_screens(usa.screens, usa) * 4 < usa.screens && ac::busy_screens(china.screens, china) * 6 < china.screens && ac::busy_screens(india.screens, india) == india.screens, "where screens are empty and where not");
        CHECK(usa.screens >= 34'000 && usa.screens <= 40'000, "the owner's range for the United States");
        CHECK(ac::screens_for_visits("USA", false, 750'000'000, 1) == 750'000'000 / ac::kAdmissionsPerScreenYear && ac::screens_for_visits("VRD", true, 750'000'000, 1) == 7'500, "without the rule, and for an invented country, by visits");
        CHECK(ac::name_style_of("VRD", 2) == ac::curated_market_templates()[1].name_style, "invented countries take turns");
        // Pay follows the size of the film industry at home: the square root of the tickets a year, full from 600 million.
        CHECK(ac::pay_level_bp(600'000'000) == 10'000 && ac::pay_level_bp(5'000'000'000) == 10'000 && ac::pay_level_bp(150'000'000) == 5'000 && ac::pay_level_bp(6'000'000) == 1'000 && ac::pay_level_bp(0) == 0,
              "pay by the size of a country");
        // What published figures say: films from elsewhere have a small share of the tickets in Egypt, Japan, South Korea, India and China.
        for (const ac::MarketTemplate& t : ac::curated_market_templates())
        {
            CHECK(t.foreign_films_bp > 0 && t.foreign_films_bp <= ac::foreign_films_before(t) && t.same_language_bp > 0 && t.same_language_bp <= 10'000, std::string("taste for films from elsewhere in ") + t.name);
        }
        const auto before = [](const char* code) { return ac::foreign_films_before(*ac::find_market_template(code)); };
        CHECK(ac::language_travels_bp("zho") == 1'500 && ac::language_travels_bp("hin") == ac::kNotEnglishBp && ac::language_travels_bp("kor") == ac::kNotEnglishBp && ac::language_travels_bp("xxx") == ac::kNotEnglishBp,
              "Chinese films hardly travel, others as before");
        CHECK(ac::language_travels_bp("rus") == 2'000 && ac::language_travels_bp("ind") == 2'500 && ac::language_travels_bp("tur") == 3'000 && ac::language_travels_bp("fra") == 5'000 && ac::language_travels_bp("spa") == 5'000, "and of the new languages");
        CHECK(before("JPN") == 8'000 && before("KOR") == 7'000 && before("NGA") == 7'000 && before("EGY") == 7'000 && before("GBR") == ac::find_market_template("GBR")->foreign_films_bp, "older careers keep the old taste");
        return true;
    }

    bool co004_older_careers(std::string& why)
    {
        // A world of the game before real screens: the same countries, without the rule.
        const fs::path root = fresh_dir("co004");
        ac::WorldBuildResult built = ac::build_career_world(setup(dc::WorldSize::Tiny, dc::CapitalTier::Established, "USA"));
        CHECK(built.ok, "build: " + built.error);
        std::erase_if(built.world.rules, [](const auto& r) { return r.id == ac::kRuleCountries; });
        const std::string uuid = "0a0a0a0a-0000-4000-8000-000000000004";
        fs::create_directories(root / uuid);
        std::string e;
        {
            SqliteConnection t;
            CHECK(t.open(plat::utf8_from_path(root / uuid / "career.sqlite3")), "open");
            persistence::sqlite::apply_sqlite_configuration(t, persistence::sqlite::SqliteDatabaseConfig::delete_full(), nullptr, &e);
            CHECK(pc::migrate_career_database(t, pc::career_migrations(), std::string(), nullptr, &e) && pc::write_new_world(t, built.world, uuid, "2026-12-24T00:00:00Z", &e), "write: " + e);
        }
        ac::CareerService svc(root);
        CHECK(svc.open_career(uuid, &e), "open: " + e);
        SqliteConnection& c = svc.writer();
        bool real = true;
        CHECK(ac::real_countries(c, real, &e) && !real, "no rule about real screens");
        std::map<std::int64_t, std::int64_t> had;
        for (std::int64_t m = 1; m <= 5; ++m)
        {
            const std::int64_t visits = scalar(c, "SELECT population/1000*admissions_per_capita_milli/10000*demand_index FROM market_snapshot WHERE market_id=" + n(m) + " ORDER BY at_minute LIMIT 1;");
            had[m] = screens_in(c, m);
            CHECK(std::abs(had[m] - visits / ac::kAdmissionsPerScreenYear) <= 4, "a network sized by visits in " + n(m) + ": " + n(had[m]) + " for " + n(visits));
        }
        CHECK(had[2] < 10'000, "the United States before real screens");
        svc.close_career();
        CHECK(svc.open_career(uuid, &e) && scalar(c, "SELECT count(*) FROM rule_version WHERE id=" + n(ac::kRuleCountries) + ";") == 0, "reopening adds no rule: " + e);
        REQUIRE(advance_to(svc, date(2027, 1U, 9U), why));
        for (std::int64_t m = 1; m <= 5; ++m)
        {
            const std::int64_t now = screens_in(svc.writer(), m);
            CHECK(std::abs(now - had[m]) <= had[m] * ac::kScreensStepPct / 100 + 4, "a year later the network has about its old size: " + n(had[m]) + " to " + n(now));
        }
        REQUIRE(check_release_invariants(svc.writer(), why));
        return true;
    }

    bool co005_follow_visits(std::string& why)
    {
        ac::CareerService svc(fresh_dir("co005"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Indie, "CHN"), why));
        SqliteConnection& c = svc.writer();
        CHECK(c.execute("UPDATE scheduled_event SET state='cancelled' WHERE state='pending' AND kind NOT IN('market.monthly_review','world.year_start','industry.generations','industry.screens');"), "only time passes");
        CHECK(c.execute("DROP TRIGGER market_course_immutable;") &&
                  c.execute("UPDATE market_course SET until_minute=until_minute+525600*30,yearly_bp=CASE market_id WHEN 2 THEN 400 WHEN 5 THEN -400 ELSE 0 END,course=CASE market_id WHEN 2 THEN 'growing' WHEN 5 THEN 'shrinking' ELSE 'steady' END;"),
              "Americans go more often, Chinese less, the others as before");
        std::map<std::int64_t, std::int64_t> start, last;
        for (std::int64_t m = 1; m <= 5; ++m) start[m] = last[m] = screens_in(c, m);
        CHECK(start[2] == 38'000 && start[5] == 93'187, "real numbers at the start");
        for (std::int32_t year = 2027; year <= 2036; ++year)
        {
            REQUIRE(advance_to(svc, date(year, 1U, 9U), why));
            for (std::int64_t m = 1; m <= 5; ++m)
            {
                const std::int64_t now = screens_in(c, m), chains = scalar(c, "SELECT count(*) FROM cinema_circuit WHERE market_id=" + n(m) + ";");
                CHECK(std::abs(now - last[m]) <= last[m] * ac::kScreensStepPct / 100 + chains, "at most a few in a hundred in one year: " + n(last[m]) + " to " + n(now));
                last[m] = now;
            }
        }
        std::printf("       ten years: United States %lld to %lld, China %lld to %lld, India %lld to %lld\n", (long long)start[2], (long long)last[2], (long long)start[5], (long long)last[5], (long long)start[1], (long long)last[1]);
        CHECK(last[2] > start[2] * 115 / 100 && last[2] < start[2] * 170 / 100, "cinemas open where more people go");
        CHECK(last[5] < start[5] * 85 / 100 && last[5] > start[5] * 45 / 100, "and close where fewer do");
        CHECK(std::abs(last[1] - start[1]) < start[1] * 25 / 100, "elsewhere there are about as many as before");
        return true;
    }

    bool co006_china(std::string& why)
    {
        ac::CareerService svc(fresh_dir("co006"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major, "CHN"), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t project = make_film(svc, "Paper Lanterns", "drama", "low", why);
        CHECK(project != 0, "film: " + why);
        const std::int64_t china = home_market(svc);
        CHECK(text_scalar(c, "SELECT code||':'||currency_code FROM market WHERE id=" + n(china) + ";") == "CHN:CNY", "at home in China");
        std::vector<std::pair<std::int64_t, std::int64_t>> plan;
        for (const std::int64_t m : release_markets(svc))
        {
            CHECK(force_audience(c, project, m, 10'000, 10'000, state_of(svc).current_minute), "everybody waits for it");
            if (const std::int64_t d = accepting_distributor(svc, project, m); d != 0) plan.emplace_back(m, d);
        }
        CHECK(plan.size() >= 2U && plan.front().first == china && force_quality(c, project, 9'500), "distributors at home and abroad");
        const std::int64_t release = friday_after(svc, 21);
        const ac::CommandResult r = plan_release(svc, project, release, plan);
        CHECK(r.ok, "plan: " + r.error_code + " " + r.error);
        const std::int64_t run = run_of(c, project);
        REQUIRE(advance_to(svc, release + kDay, why));
        const auto opening = [&](std::int64_t market) {
            return scalar(c, "SELECT COALESCE(sum(p.screens),0) FROM programme_week p JOIN exhibition_agreement a ON a.id=p.agreement_id JOIN cinema_circuit ci ON ci.id=a.circuit_id WHERE a.run_id=" + n(run) +
                                 " AND ci.market_id=" + n(market) + " AND p.week_start=" + n(release) + ";");
        };
        const std::int64_t home = opening(china);
        std::printf("       opens on %lld of %lld screens in China\n", (long long)home, (long long)screens_in(c, china));
        CHECK(home > 20'000 && home <= screens_in(c, china) / 2 + 1'000, "thousands of screens at home, never more than about half");
        for (const auto& [m, d] : plan)
        {
            if (m == china) continue;
            std::printf("       and on %lld of %lld in %s\n", (long long)opening(m), (long long)screens_in(c, m), text_scalar(c, "SELECT name FROM market WHERE id=" + n(m) + ";").c_str());
            CHECK(opening(m) > 0 && opening(m) < home / 5, "and on far fewer in countries that seldom watch films in Chinese");
        }
        REQUIRE(check_screens(c, why));
        REQUIRE(advance_to(svc, release + 40 * kDay, why));
        CHECK(scalar(c, "SELECT count(*) FROM settlement s JOIN distribution_contract k ON k.id=s.contract_id WHERE k.run_id=" + n(run) + " AND k.market_id=" + n(china) + " AND s.currency_code='CNY' AND s.gross_minor>0;") >= 4, "paid every week in yuan");
        REQUIRE(check_release_invariants(c, why));
        REQUIRE(check_screens(c, why));
        return true;
    }

    bool co009_pay_and_taste(std::string& why)
    {
        // The same world at home in Egypt twice: with the rule about countries, and as the game made it before.
        ac::CareerService now(fresh_dir("co009a"));
        REQUIRE(create(now, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major, "EGY"), why));
        const fs::path root = fresh_dir("co009b");
        ac::WorldBuildResult built = ac::build_career_world(setup(dc::WorldSize::Tiny, dc::CapitalTier::Major, "EGY"));
        CHECK(built.ok, "build: " + built.error);
        std::erase_if(built.world.rules, [](const auto& r) { return r.id == ac::kRuleCountries; });
        const std::string uuid = "0a0a0a0a-0000-4000-8000-000000000009";
        fs::create_directories(root / uuid);
        std::string e;
        {
            SqliteConnection t;
            CHECK(t.open(plat::utf8_from_path(root / uuid / "career.sqlite3")), "open");
            persistence::sqlite::apply_sqlite_configuration(t, persistence::sqlite::SqliteDatabaseConfig::delete_full(), nullptr, &e);
            CHECK(pc::migrate_career_database(t, pc::career_migrations(), std::string(), nullptr, &e) && pc::write_new_world(t, built.world, uuid, "2026-12-24T00:00:00Z", &e), "write: " + e);
        }
        ac::CareerService older(root);
        CHECK(older.open_career(uuid, &e), "open: " + e);
        SqliteConnection &c = now.writer(), &o = older.writer();
        const std::int64_t egypt = home_market(now), usa = market_of(c, "USA");
        CHECK(egypt == 5 && egypt == home_market(older) && usa == 2, "the same places");

        std::int64_t in_egypt = 0, in_usa = 0, was = 0;
        CHECK(ac::pay_level(c, egypt, in_egypt, &e) && ac::pay_level(c, usa, in_usa, &e) && ac::pay_level(o, egypt, was, &e), "levels: " + e);
        const std::int64_t tickets = scalar(c, "SELECT population/1000*admissions_per_capita_milli/10000*demand_index FROM market_snapshot WHERE market_id=5 ORDER BY at_minute DESC LIMIT 1;");
        CHECK(in_usa == 10'000 && was == 10'000 && in_egypt == ac::pay_level_bp(tickets) && in_egypt > 1'500 && in_egypt < 3'500, "about a quarter of American pay in Egypt: " + n(in_egypt));
        // Egyptian people ask an Egyptian studio for that much of what they asked before; Americans ask it for what they can earn at home.
        const std::int64_t player = player_of(now);
        std::int64_t at_home = 0, from_usa = 0;
        for (std::int64_t i = 0; i < scalar(c, "SELECT count(*) FROM person_profession f JOIN person p ON p.id=f.person_id WHERE f.is_primary=1 AND f.profession='director' AND p.home_market_id IN(2,5);"); ++i)
        {
            const std::int64_t person = scalar(c, "SELECT f.person_id FROM person_profession f JOIN person p ON p.id=f.person_id WHERE f.is_primary=1 AND f.profession='director' AND p.home_market_id IN(2,5) ORDER BY f.person_id LIMIT 1 OFFSET " + n(i) + ";");
            std::int64_t fee = 0, before = 0;
            CHECK(ac::talent_quote(c, person, player, "director", fee, &e) && ac::talent_quote(o, person, player, "director", before, &e) && fee > 0 && before > 0, "quotes: " + e);
            if (scalar(c, "SELECT home_market_id FROM person WHERE id=" + n(person) + ";") == egypt)
            {
                CHECK(std::abs(fee - before * in_egypt / 10'000) <= before / 1'000 + 1, "an Egyptian director: " + n(fee) + " instead of " + n(before));
                ++at_home;
            }
            else
            {
                CHECK(fee * 100 >= before * 99 && fee <= before, "an American director asks for as much as at home: " + n(fee) + " and " + n(before));
                ++from_usa;
            }
        }
        CHECK(at_home > 0 && from_usa > 0, "people of both countries");

        // Films from elsewhere: Egyptians see mostly Egyptian ones, and in older careers they care for foreign films as before.
        for (ac::CareerService* svc : {&now, &older})
        {
            SqliteConnection& w = svc->writer();
            const std::int64_t project = make_film(*svc, "Lamps on the Nile", "drama", "low", why);
            CHECK(project != 0, "film: " + why);
            std::vector<std::pair<std::int64_t, std::int64_t>> plan;
            for (const std::int64_t m : {egypt, usa}) plan.emplace_back(m, accepting_distributor(*svc, project, m));
            CHECK(plan[0].second != 0, "a distributor at home");
            if (plan[1].second == 0) plan.pop_back();
            const ac::CommandResult r = plan_release(*svc, project, friday_after(*svc, 21), plan);
            CHECK(r.ok, "plan: " + r.error);
            CHECK(scalar(w, "SELECT language_bp FROM release_market WHERE run_id=" + n(run_of(w, project)) + " AND market_id=" + n(egypt) + ";") == 10'000, "at home everybody understands it");
            REQUIRE(advance_days(*svc, 150, why));
            // Subtitled or dubbed, in English or in another language: each foreign film meets the taste of the country.
            const std::string foreign = " FROM release_market rm JOIN release_run r ON r.id=rm.run_id JOIN movie_version v ON v.id=r.version_id JOIN company co ON co.id=r.producer_id WHERE rm.market_id=" + n(egypt) +
                                        " AND r.kind='original' AND v.language_code<>'ara' AND co.home_market_id<>" + n(egypt);
            // In a world of four countries a few months can pass without one, so it waits for up to a year more.
            for (int month = 0; month < 12 && scalar(w, "SELECT count(*)" + foreign + ";") == 0; ++month) REQUIRE(advance_days(*svc, 30, why));
            const std::int64_t films = scalar(w, "SELECT count(*)" + foreign + ";");
            const auto taste_for = [&](const std::string& language) {
                const std::int64_t taste = svc == &now ? 3'500 : 7'000;
                return language == "eng" ? taste : taste * (svc == &now ? ac::language_travels_bp(language) : ac::kNotEnglishBp) / 10'000;
            };
            for (std::int64_t i = 0; i < films; ++i)
            {
                const std::string row = foreign + " ORDER BY r.id LIMIT 1 OFFSET " + n(i) + ";";
                const std::int64_t bp = scalar(w, "SELECT rm.language_bp" + row), own = taste_for(text_scalar(w, "SELECT v.language_code" + row));
                CHECK(bp == ac::kForeignLanguageBp * own / 10'000 || bp == ac::kForeignEventBp * own / 10'000 || bp == ac::dubbed_audience_bp("EGY") * own / 10'000, "taste for a film from elsewhere: " + n(bp) + " of " + n(own));
            }
            CHECK(films > 0, "films from elsewhere open in Egypt");
            REQUIRE(check_release_invariants(w, why));
        }
        return true;
    }

    bool co007_year(std::string& why)
    {
        std::uint64_t first = 0ULL;
        for (const bool monthly : {false, true})
        {
            ac::CareerService svc(fresh_dir(monthly ? "co007b" : "co007a"));
            REQUIRE(create(svc, setup(dc::WorldSize::Standard, dc::CapitalTier::Established, "DEU"), why));
            const auto started = std::chrono::steady_clock::now();
            if (monthly)
            {
                for (unsigned m = 2; m <= 12; ++m) REQUIRE(advance_to(svc, date(2026, m, 1U), why));
                const std::string uuid = svc.open_uuid();
                std::string e;
                svc.close_career();
                CHECK(svc.open_career(uuid, &e), "reopen: " + e);
            }
            REQUIRE(advance_to(svc, date(2027, 1U, 1U), why));
            const double ms = elapsed_ms(started);
            SqliteConnection& c = svc.writer();
            std::printf("       a year with %s: %.0f ms, %lld films in cinemas\n", monthly ? "a stop every month" : "no stop", ms, (long long)scalar(c, "SELECT count(*) FROM release_run WHERE release_at<=(SELECT current_minute FROM career);"));
            REQUIRE(check_release_invariants(c, why));
            REQUIRE(check_screens(c, why));
            CHECK(ms < 60'000.0, "a year takes " + n(static_cast<std::int64_t>(ms)) + " ms");
            // Large films really open in many countries.
            if (!monthly) CHECK(scalar(c, "SELECT COALESCE(max(k),0) FROM (SELECT count(*) AS k FROM release_market GROUP BY run_id);") >= 3, "films travel");
            const std::uint64_t now = fingerprint_of(svc);
            if (!monthly) first = now;
            else CHECK(now != 0ULL, "a world to compare");
            const std::string sums = text_scalar(c, "SELECT (SELECT count(*)||':'||sum(sold)||':'||sum(gross_minor) FROM show_day)||'/'||(SELECT count(*)||':'||sum(producer_minor) FROM settlement)||'/'||(SELECT count(*)||':'||sum(debit_minor) FROM journal_line)||'/'||(SELECT sum(reputation) FROM company);");
            static std::string before;
            if (!monthly) before = sums;
            else CHECK(sums == before && !sums.empty(), "the same year either way: " + before + " and " + sums);
        }
        CHECK(first != 0ULL, "a fingerprint");
        return true;
    }

    bool co008_pages(std::string& why)
    {
        ac::CareerService svc(fresh_dir("co008"));
        REQUIRE(create(svc, setup(dc::WorldSize::Standard, dc::CapitalTier::Major, "KOR"), why));
        SqliteConnection& c = svc.writer();
        pc::PageRequest q = request("markets");
        const pc::QueryPage page = svc.page(q);
        CHECK(page.ok && page.rows.size() == 19U, "all countries on one page: " + page.error);
        for (const pc::QueryRow& row : page.rows)
        {
            const ac::MarketTemplate* t = nullptr;
            for (const ac::MarketTemplate& x : ac::curated_market_templates()) if (text_of(row, "name") == x.name) t = &x;
            CHECK(t != nullptr && int_of(row, "screens") == t->screens && text_of(row, "continent") == t->continent, "a country with its screens: " + text_of(row, "name"));
        }
        // Names follow the country wherever it stands.
        for (const ac::MarketTemplate& t : ac::curated_market_templates()) CHECK(ac::name_style_of_market(c, market_of(c, t.code)) == t.name_style, std::string("names in ") + t.name);
        const auto choices = ac::list_home_market_choices(2026);
        CHECK(choices.size() == 19U, "nineteen homes to choose from");
        for (std::size_t i = 0; i < choices.size(); ++i)
        {
            const ac::MarketTemplate& t = ac::curated_market_templates()[i];
            CHECK(choices[i].code == t.code && choices[i].screens == t.screens && choices[i].capital_presets.size() == 3U, "a choice with its screens");
        }
        REQUIRE(advance_days(svc, 40, why));
        CHECK(svc.page(request("cinebook_markets")).ok || svc.page(request("circuits", 0, home_market(svc))).ok, "cinemas of a country");
        const pc::QueryPage chains = svc.page(request("circuits", 0, home_market(svc)));
        std::int64_t screens = 0;
        for (const pc::QueryRow& row : chains.rows) screens += int_of(row, "screens");
        CHECK(chains.ok && screens == ac::find_market_template("KOR")->screens, "the chains add up to their country: " + n(screens));
        return true;
    }

    bool co010_euro(std::string& why)
    {
        // A small world with Germany, at home in France: two countries, one currency, two prices.
        ac::CareerService svc(fresh_dir("co010"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major, "FRA"), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t france = market_of(c, "FRA"), germany = market_of(c, "DEU");
        CHECK(scalar(c, "SELECT count(*) FROM currency;") == 4 && scalar(c, "SELECT count(*) FROM exchange_rate WHERE currency_code='EUR';") == 1, "one euro with one rate");
        ac::MoneyByMarket money;
        std::string e;
        CHECK(ac::load_market_money(c, money, &e) && money.at(france).per_dollar_micro == money.at(germany).per_dollar_micro && money.at(france).ticket_minor == 750 && money.at(germany).ticket_minor == 1'000, "and two prices: " + e);
        CHECK(ac::tickets_counted_in(3'000, money.at(germany), money.at(france)) == 4'000 && ac::tickets_counted_in(3'000, money.at(france), money.at(france)) == 3'000 &&
                  ac::tickets_paid_in(3, money.at(germany), money.at(france)) == 3'000 && ac::quote_between(money.at(germany), money.at(france))(12'345) == 12'345, "tickets are compared by their price, money is not changed");
        const std::int64_t project = make_film(svc, "The Lighthouse Keepers", "drama", "mid", why);
        CHECK(project != 0, "film: " + why);
        std::vector<std::pair<std::int64_t, std::int64_t>> plan;
        for (const std::int64_t m : {france, germany})
        {
            CHECK(force_audience(c, project, m, 10'000, 10'000, state_of(svc).current_minute), "everybody waits for it");
            if (const std::int64_t d = accepting_distributor(svc, project, m); d != 0) plan.emplace_back(m, d);
        }
        CHECK(plan.size() == 2U && force_quality(c, project, 9'000), "a distributor in both");
        const std::int64_t release = friday_after(svc, 21);
        const ac::CommandResult r = plan_release(svc, project, release, plan);
        CHECK(r.ok, "plan: " + r.error_code + " " + r.error);
        const std::int64_t run = run_of(c, project);
        REQUIRE(advance_to(svc, release + 45 * kDay, why));
        const std::string paid = "SELECT count(*) FROM settlement s JOIN distribution_contract k ON k.id=s.contract_id WHERE k.run_id=" + n(run) + " AND k.market_id=" + n(germany) + " AND s.producer_minor>0 AND ";
        CHECK(scalar(c, paid + "s.currency_code='EUR' AND s.producer_currency='EUR' AND s.producer_home_minor=s.producer_minor;") >= 4 && scalar(c, paid + "s.producer_home_minor<>s.producer_minor;") == 0, "euros from Germany are euros in France");
        // The rate moves with the prices of all countries that share it.
        const std::int64_t months = scalar(c, "SELECT count(*) FROM market_snapshot WHERE market_id=" + n(france) + ";");
        CHECK(months >= 4 && scalar(c, "SELECT count(*) FROM exchange_rate;") == 4 * months && scalar(c, "SELECT count(*) FROM exchange_rate WHERE currency_code='EUR';") == months, "one rate a month for every currency");
        CHECK(ac::load_market_money(c, money, &e) && money.at(france).per_dollar_micro == money.at(germany).per_dollar_micro, "still one euro");
        CHECK(svc.page(request("markets")).rows.size() == 5U && svc.page(request("settlements", run)).ok, "the pages count every country once");
        REQUIRE(check_release_invariants(c, why));
        REQUIRE(check_screens(c, why));
        return true;
    }

    bool co011_new_homes(std::string& why)
    {
        // Large numbers without decimals in Indonesia, a high inflation in Turkey, and names with an ending for women in Russia.
        for (const char* code : {"IDN", "TUR", "RUS"})
        {
            const ac::MarketTemplate& t = *ac::find_market_template(code);
            ac::CareerService svc(fresh_dir(std::string("co011_") + code));
            REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major, code), why));
            SqliteConnection& c = svc.writer();
            const std::int64_t home = home_market(svc);
            CHECK(scalar(c, "SELECT minor_scale FROM currency WHERE code='" + std::string(t.currency_code) + "';") == static_cast<std::int64_t>(t.minor_scale), std::string("decimals in ") + t.name);
            const std::int64_t project = make_film(svc, "A House by the Water", "drama", "low", why);
            CHECK(project != 0, "film: " + why);
            CHECK(force_audience(c, project, home, 10'000, 10'000, state_of(svc).current_minute), "everybody waits for it");
            const std::int64_t d = accepting_distributor(svc, project, home);
            CHECK(d != 0, std::string("a distributor in ") + t.name);
            const std::int64_t release = friday_after(svc, 21);
            const ac::CommandResult r = plan_release(svc, project, release, {{home, d}});
            CHECK(r.ok, "plan: " + r.error_code + " " + r.error);
            REQUIRE(advance_to(svc, release + 30 * kDay, why));
            const std::int64_t gross = scalar(c, "SELECT sum(gross_total_minor) FROM release_market WHERE run_id=" + n(run_of(c, project)) + ";"), people = scalar(c, "SELECT sum(admissions_total) FROM release_market WHERE run_id=" + n(run_of(c, project)) + ";");
            CHECK(people > 100'000 && gross / people >= t.avg_ticket_price_minor * 9 / 10 && gross / people <= t.avg_ticket_price_minor * 14 / 10, std::string("a ticket in ") + t.name + " costs " + n(gross / std::max<std::int64_t>(1, people)));
            if (std::string(code) == "RUS")
            {
                CHECK(scalar(c, "SELECT count(*) FROM person WHERE home_market_id=" + n(home) + " AND name LIKE '%a %' AND name NOT LIKE '%a';") == 0 && scalar(c, "SELECT count(*) FROM person WHERE home_market_id=" + n(home) + " AND name NOT LIKE '%a %' AND name LIKE '%a';") == 0,
                      "family names have an ending for women");
                CHECK(scalar(c, "SELECT ticket_tax_bp FROM market_exhibition WHERE market_id=" + n(home) + ";") == 0, "no tax on tickets");
            }
            REQUIRE(check_release_invariants(c, why));
            REQUIRE(check_screens(c, why));
        }
        return true;
    }

    bool co012_days_of_all_countries(std::string& why)
    {
        // A film in nineteen countries has nineteen rows a day, too many for one page; whole days have one, in the player's money.
        ac::CareerService svc(fresh_dir("co012"));
        REQUIRE(create(svc, setup(dc::WorldSize::Standard, dc::CapitalTier::Major, "JPN"), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t home = home_market(svc);
        const std::int64_t project = make_film(svc, "Nineteen Harbours", "adventure", "mid", why);
        CHECK(project != 0, "film: " + why);
        std::vector<std::pair<std::int64_t, std::int64_t>> plan;
        for (const std::int64_t m : release_markets(svc))
        {
            CHECK(force_audience(c, project, m, 9'000, 9'000, state_of(svc).current_minute), "everybody waits for it");
            if (const std::int64_t d = accepting_distributor(svc, project, m); d != 0) plan.emplace_back(m, d);
        }
        CHECK(plan.size() >= 15U && force_quality(c, project, 8'500), "distributors in " + n(static_cast<std::int64_t>(plan.size())) + " countries");
        const std::int64_t release = friday_after(svc, 21), countries = static_cast<std::int64_t>(plan.size());
        const ac::CommandResult r = plan_release(svc, project, release, plan);
        CHECK(r.ok, "plan: " + r.error_code + " " + r.error);
        const std::int64_t run = run_of(c, project);
        REQUIRE(advance_to(svc, release + 9 * kDay + 15 * 60, why));

        // What a unit of a country's money was worth at home on the opening day.
        auto worth = [&](std::int64_t market) {
            const std::string at = " AND at_minute<=" + n(release) + " ORDER BY at_minute DESC LIMIT 1;";
            auto per_dollar = [&](std::int64_t m) {
                double units = 1.0;
                for (std::int64_t i = scalar(c, "SELECT minor_scale FROM currency WHERE code=(SELECT currency_code FROM market WHERE id=" + n(m) + ");"); i > 0; --i) units *= 10.0;
                return static_cast<double>(scalar(c, "SELECT per_dollar_micro FROM exchange_rate WHERE currency_code=(SELECT currency_code FROM market WHERE id=" + n(m) + ")" + at)) * units;
            };
            return per_dollar(home) / per_dollar(market);
        };
        auto adds_up = [&](const std::string& kind, const std::string& days) {
            pc::PageRequest ask = request(kind, run, 0, "all"), parts = request(kind, run, 0, kind == "cinebook" ? "" : "final");
            ask.limit = parts.limit = 500;
            const pc::QueryPage all = svc.page(ask), each = svc.page(parts);
            CHECK(all.ok && each.ok, kind + ": " + all.error + each.error);
            CHECK(all.total == scalar(c, "SELECT count(DISTINCT day) FROM show_day WHERE run_id=" + n(run) + " AND " + days + ";") && all.rows.size() >= 7U && each.total > all.total * 2, kind + ": one row a day");
            for (const pc::QueryRow& day : all.rows)
            {
                std::map<std::string, std::int64_t> sum;
                double gross = 0.0, premium = 0.0;
                std::int64_t places = 0;
                for (const pc::QueryRow& row : each.rows)
                {
                    if (int_of(row, "played_at") != int_of(day, "played_at")) continue;
                    ++places;
                    for (const char* f : {"shows", "capacity", "sold", "cancelled", "seats_left", "sold_out_shows"}) sum[f] += int_of(row, f);
                    if (kind == "box_office_daily") sum["admissions"] += int_of(row, "admissions"); // not known while a day is on sale
                    gross += static_cast<double>(int_of(row, "gross_minor")) * worth(int_of(row, "market_id"));
                    premium += static_cast<double>(int_of(row, "premium_gross_minor")) * worth(int_of(row, "market_id"));
                }
                for (const auto& [f, v] : sum) CHECK(int_of(day, f) == v, kind + ": " + f + " " + n(int_of(day, f)) + " but the countries have " + n(v));
                CHECK(int_of(day, "countries") == places && text_of(day, "market_code") == (places == 1 ? text_scalar(c, "SELECT code FROM market WHERE id=" + n(home) + ";") : "All"), kind + ": countries of a day");
                CHECK(text_of(day, "currency_code") == "JPY" && std::abs(static_cast<double>(int_of(day, "gross_minor")) - gross) <= 2.0 && std::abs(static_cast<double>(int_of(day, "premium_gross_minor")) - premium) <= 2.0,
                      kind + ": " + n(int_of(day, "gross_minor")) + " yen, but the countries add up to " + n(static_cast<std::int64_t>(gross)));
            }
            return true;
        };
        REQUIRE(adds_up("box_office_daily", "recognized_at IS NOT NULL"));
        REQUIRE(adds_up("cinebook", "recognized_at IS NULL"));
        CHECK(int_of(svc.page(request("box_office_daily", run, 0, "all")).rows.back(), "countries") == countries, "all countries opened on the first day");

        // One country alone, a run that does not exist, and no run at all.
        const pc::QueryPage alone = svc.page(request("box_office_daily", run, home, "all"));
        CHECK(alone.ok && !alone.rows.empty() && text_of(alone.rows[0], "market_code") == "JPN" && int_of(alone.rows[0], "countries") == 1, "one country by itself");
        const pc::QueryPage none = svc.page(request("cinebook", 999'999, 0, "all")), nothing = svc.page(request("box_office_daily", 0, 0, "all"));
        CHECK(none.ok && none.total == 0 && none.rows.empty() && !nothing.ok && nothing.error.find("entity_id") != std::string::npos, "no such run");

        // A day that is over keeps its figure, whatever the rates do afterwards.
        const std::int64_t opening = int_of(svc.page(request("box_office_daily", run, 0, "all")).rows.back(), "gross_minor");
        REQUIRE(advance_to(svc, release + 70 * kDay, why));
        pc::PageRequest later = request("box_office_daily", run, 0, "all");
        later.limit = 500;
        const pc::QueryPage days = svc.page(later);
        CHECK(svc.page(request("box_office_daily", run, 0, "final")).total > 500 && svc.page(request("box_office_formats", run)).total >= countries, "more rows than a page can hold");
        CHECK(days.ok && days.rows.size() >= 42U && days.total == static_cast<std::int64_t>(days.rows.size()) && int_of(days.rows.back(), "gross_minor") == opening && int_of(days.rows.back(), "day_of_release") == 1, "the opening day keeps its figure");
        CHECK(scalar(c, "SELECT count(DISTINCT per_dollar_micro) FROM exchange_rate WHERE currency_code='EUR';") >= 3, "the rates have moved meanwhile");
        REQUIRE(check_release_invariants(c, why));
        REQUIRE(check_screens(c, why));
        return true;
    }
    struct TestCase
    {
        const char* id;
        const char* name;
        std::function<bool(std::string&)> fn;
    };

    const TestCase kTests[] = {
        {"CO-001", "the standard world: nineteen countries, their real screens, companies and people in each", co001_standard_world},
        {"CO-002", "a home in any of the nineteen countries, in a world of any size", co002_homes},
        {"CO-003", "the rules: countries of a world, busy screens, screens that follow visits, names", co003_rules},
        {"CO-004", "careers made before keep the network they have", co004_older_careers},
        {"CO-005", "cinemas follow the visitors from the real number on", co005_follow_visits},
        {"CO-006", "a film at home in China: thousands of screens, never more than half of a chain", co006_china},
        {"CO-007", "a year in the standard world: the books balance, and it does not matter how one gets there", co007_year},
        {"CO-008", "names, places and pages of nineteen countries", co008_pages},
        {"CO-009", "pay and the taste for films from elsewhere go with the country; older careers keep theirs", co009_pay_and_taste},
        {"CO-010", "one euro for several countries: one rate, a price in each, and nothing to exchange between them", co010_euro},
        {"CO-011", "at home in Indonesia, Turkey and Russia: money without decimals, high inflation, names", co011_new_homes},
        {"CO-012", "a film in many countries: one row a day for all of them, in the money of the player", co012_days_of_all_countries},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_cinebook_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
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
    std::printf("\n%d/%d Country tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
