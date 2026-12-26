// T6.8 CineBook tests (CB-001 ..): asking cinemas for extra shows, what the
// chains answer and what it does to seats, bookings and settlements, the
// advance sale and its round numbers, figures that follow the hour of the day,
// the clash forecast, and rival studios under the same rules.
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally ids (CB-001,CB-004) as argv[2].

#include "../../src/application/career/career_outcomes.h"
#include "../../src/application/career/career_service.h"
#include "../../src/application/career/career_world_builder.h"
#include "../../src/application/career/cinebook.h"
#include "../../src/application/career/cinebook_rules.h"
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

    /** Two player films developed side by side (the Tiny world has few free directors once NPCs hire). */
    bool make_two_films(ac::CareerService& svc, std::int64_t& a, std::int64_t& b, std::string& why)
    {
        SqliteConnection& c = svc.writer();
        a = create_project(svc, "Northern Signal", "action", "low", why);
        b = create_project(svc, "Grey Afternoon", "drama", "low", why);
        CHECK(a != 0 && b != 0, "projects created: " + why);
        for (const std::int64_t project : {a, b})
        {
            for (const char* kind : {"director", "writer", "lead_actor"})
            {
                const std::string profession = std::string(kind) == "lead_actor" ? "actor" : kind;
                const ac::CommandResult r = offer(svc, project, kind, 1, free_person(c, profession));
                CHECK(r.ok, std::string("offer ") + kind + ": " + r.error_code + " " + r.error);
            }
        }
        REQUIRE(advance_days(svc, 8, why));
        CHECK(scalar(c, "SELECT count(*) FROM talent_contract WHERE status='active' AND project_id IN(" + n(a) + "," + n(b) + ");") == 6, "both teams signed");
        for (std::int64_t d = 0; d < 900; d += 7)
        {
            bool done = true;
            for (const std::int64_t project : {a, b})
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
            if (done) return true;
            REQUIRE(advance_days(svc, 7, why));
        }
        why = "films did not finish";
        return false;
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

    std::int64_t run_admissions(SqliteConnection& c, std::int64_t run, std::int64_t from_day, std::int64_t to_day)
    {
        return scalar(c, "SELECT COALESCE(sum(admissions),0) FROM show_day WHERE run_id=" + n(run) + " AND day>=" + n(from_day) + " AND day<" + n(to_day) +
                             " AND recognized_at IS NOT NULL;");
    }

    std::string run_status(SqliteConnection& c, std::int64_t run) { return text_scalar(c, "SELECT status FROM release_run WHERE id=" + n(run) + ";"); }

    /** A release_ready player film in a Tiny world plus the markets it can be released in. */
    struct Fixture
    {
        std::int64_t project = 0;
        std::vector<std::int64_t> markets;
    };

    bool film_fixture(ac::CareerService& svc, Fixture& f, std::string& why, const std::string& tier = "low", std::uint32_t seed = 2026U)
    {
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major, seed), why));
        f.project = make_film(svc, "Paper Lanterns", "drama", tier, why);
        CHECK(f.project != 0, "film produced: " + why);
        f.markets = release_markets(svc);
        CHECK(!f.markets.empty(), "a market with cinemas and a distributor");
        return true;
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

    /** A film with its release planned in one country, everybody waiting for it, in few and small cinemas when `scarce`. */
    struct Opening
    {
        std::int64_t project = 0, market = 0, run = 0, release = 0;
        std::vector<std::int64_t> markets;
    };
    bool opening_fixture(ac::CareerService& svc, Opening& o, bool scarce, std::int64_t awareness, std::int64_t anticipation, std::string& why, std::size_t countries = 1)
    {
        Fixture f;
        REQUIRE(film_fixture(svc, f, why));
        SqliteConnection& c = svc.writer();
        o.project = f.project;
        o.market = f.markets.front();
        o.release = friday_after(svc, 21);
        std::vector<std::pair<std::int64_t, std::int64_t>> plan;
        for (std::size_t i = 0; i < std::min(countries, f.markets.size()); ++i)
        {
            const std::int64_t m = f.markets[i];
            CHECK(force_audience(c, f.project, m, awareness, anticipation, state_of(svc).current_minute), "interest");
            if (scarce) CHECK(c.execute(("UPDATE cinema_circuit SET screens=max(venues,8),avg_seats=110 WHERE market_id=" + n(m) + ";").c_str()), "few screens");
            const std::int64_t d = accepting_distributor(svc, f.project, m);
            CHECK(d != 0, "a distributor");
            plan.emplace_back(m, d);
            o.markets.push_back(m);
        }
        CHECK(force_quality(c, f.project, 7500), "a good film");
        const ac::CommandResult r = plan_release(svc, f.project, o.release, plan);
        CHECK(r.ok, "plan: " + r.error_code + " " + r.error);
        o.run = run_of(c, f.project);
        return true;
    }

    ac::CommandResult ask(ac::CareerService& svc, std::int64_t project, std::int64_t market)
    {
        ac::StudioArgs a;
        a.project_id = project;
        a.market_id = market;
        return studio(svc, ac::StudioAction::AskExtraShows, a);
    }

    /** What must hold for extra shows and advance sales at every committed boundary, on top of the box office's own rules. */
    bool check_cinebook(SqliteConnection& c, std::string& why)
    {
        REQUIRE(check_release_invariants(c, why));
        CHECK(scalar(c, "SELECT count(*) FROM show_day WHERE extra_shows>shows OR extra_seats>capacity OR (extra_shows=0)<>(extra_seats=0);") == 0, "extras are part of their day");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT x.day,a.circuit_id,sum(x.halls) AS halls,(SELECT max(1,ci.screens*" + n(ac::kExtraHallsPct) + "/100) FROM cinema_circuit ci WHERE ci.id=a.circuit_id) AS most "
                        "FROM extra_show x JOIN exhibition_agreement a ON a.id=x.agreement_id GROUP BY x.day,a.circuit_id) WHERE halls>most;") == 0, "no chain opens more than half its halls early or late");
        CHECK(scalar(c, "SELECT count(*) FROM extra_show WHERE per_hall NOT BETWEEN 1 AND 2;") == 0, "one early and one late show at most");
        CHECK(scalar(c, "SELECT count(*) FROM show_day s WHERE s.recognized_at IS NULL AND s.extra_shows<>COALESCE((SELECT sum(min(x.halls,p.screens)*x.per_hall) FROM exhibition_agreement a JOIN extra_show x ON x.agreement_id=a.id "
                        "JOIN programme_week p ON p.agreement_id=a.id AND p.format=x.format AND p.week_start=(SELECT max(w.week_start) FROM programme_week w WHERE w.agreement_id=a.id AND w.week_start<=x.day) "
                        "WHERE a.run_id=s.run_id AND a.contract_id=s.contract_id AND x.day=s.day AND x.format=s.format),0);") == 0, "the days on sale show exactly the extras their chains agreed to");
        CHECK(scalar(c, "SELECT count(*) FROM extra_show_request r WHERE r.status<>'asked' AND (r.shows_added<>(SELECT COALESCE(sum(shows),0) FROM extra_show_answer x WHERE x.request_id=r.id) "
                        "OR r.seats_added<>(SELECT COALESCE(sum(seats),0) FROM extra_show_answer x WHERE x.request_id=r.id));") == 0, "a request adds up to its answers");
        CHECK(scalar(c, "SELECT count(*) FROM extra_show_request r JOIN release_run u ON u.id=r.run_id WHERE u.producer_id<>r.company_id;") == 0, "studios ask for their own films only");
        CHECK(scalar(c, "SELECT count(*) FROM extra_show_request r WHERE r.status<>'asked' AND r.answered_at<>r.asked_at-r.asked_at%1440+1440;") == 0, "answers come the next morning");
        CHECK(scalar(c, "SELECT count(*) FROM release_market rm JOIN release_run r ON r.id=rm.run_id WHERE rm.booked_total<>(SELECT COALESCE(sum(b.sold-b.cancelled),0) FROM booking_day b WHERE b.run_id=rm.run_id AND b.market_id=rm.market_id) "
                        "OR rm.booked_gross_minor<>(SELECT COALESCE(sum(b.gross_minor-b.refunded_minor),0) FROM booking_day b WHERE b.run_id=rm.run_id AND b.market_id=rm.market_id);") == 0, "tickets held equal the bookings of every day");
        CHECK(scalar(c, "SELECT count(*) FROM release_market rm JOIN release_run r ON r.id=rm.run_id WHERE rm.advance_sold<>(SELECT COALESCE(sum(b.sold-b.cancelled),0) FROM booking_day b WHERE b.run_id=rm.run_id AND b.market_id=rm.market_id AND b.day<r.release_at);") == 0,
              "the advance sale ends the day before the first show");
        CHECK(scalar(c, "SELECT count(*) FROM booking_milestone m JOIN release_run r ON r.id=m.run_id WHERE m.reached_at>=r.release_at OR m.reached_at<r.booking_opens_at;") == 0, "round numbers belong to the advance sale");
        return true;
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
    // Tests
    // =====================================================================

    bool cb001_setup_and_upgrade(std::string& why)
    {
        const fs::path root = fresh_dir("cb001");
        ac::CareerService svc(root);
        Opening o;
        REQUIRE(opening_fixture(svc, o, false, 4000, 5000, why));
        SqliteConnection& c = svc.writer();
        CHECK(pc::latest_career_schema_version() == 24 && scalar(c, "PRAGMA user_version;") == 24, "schema 24");
        CHECK(text_scalar(c, "SELECT version||'/'||status FROM rule_version WHERE id=29;") == "t6-cinebook-1/provisional", "the rules are recorded as provisional");
        REQUIRE(advance_to(svc, o.release + 12 * kDay, why));
        REQUIRE(check_cinebook(c, why));
        const std::string sums = "SELECT group_concat(run_id||':'||market_id||':'||booked_total||':'||booked_gross_minor||':'||advance_sold||':'||advance_gross_minor,'/') FROM (SELECT * FROM release_market ORDER BY run_id,market_id);";
        const std::string expected = text_scalar(c, sums);
        const std::string uuid = svc.open_uuid();
        const std::int64_t now = state_of(svc).current_minute;
        svc.close_career();

        // The same career in the tables of schema 16: the new counters are filled from the bookings themselves.
        const fs::path old_root = fresh_dir("cb001_16");
        fs::create_directories(old_root / uuid);
        std::string e;
        {
            SqliteConnection t;
            CHECK(t.open(plat::utf8_from_path(old_root / uuid / "career.sqlite3")), "open target");
            persistence::sqlite::apply_sqlite_configuration(t, persistence::sqlite::SqliteDatabaseConfig::delete_full(), nullptr, &e);
            std::vector<pc::Migration> before(pc::career_migrations().begin(), pc::career_migrations().begin() + 16);
            CHECK(pc::migrate_career_database(t, before, std::string(), nullptr, &e), "migrate to 16: " + e);
            std::string path = plat::utf8_from_path(root / uuid / "career.sqlite3");
            for (std::size_t i = path.find('\''); i != std::string::npos; i = path.find('\'', i + 2)) path.insert(i, "'");
            REQUIRE(older_saves::remove_crew_from<SqliteConnection>(path, &why));
            CHECK(t.execute("PRAGMA foreign_keys=OFF;") && t.execute(("ATTACH '" + path + "' AS src;").c_str()) && t.execute("BEGIN;"), "attach: " + t.last_error());
            std::vector<std::string> triggers;
            for (;;)
            {
                const std::string name = text_scalar(t, "SELECT name FROM main.sqlite_master WHERE type='trigger' ORDER BY name LIMIT 1;");
                if (name.empty()) break;
                triggers.push_back(text_scalar(t, "SELECT sql FROM main.sqlite_master WHERE type='trigger' AND name='" + name + "';"));
                CHECK(t.execute(("DROP TRIGGER main." + name + ";").c_str()), "drop trigger " + name);
            }
            const std::int64_t tables = scalar(t, "SELECT count(*) FROM main.sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%' AND name<>'migration_history';");
            for (std::int64_t i = 0; i < tables; ++i)
            {
                const std::string name = text_scalar(t, "SELECT name FROM main.sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%' AND name<>'migration_history' ORDER BY name LIMIT 1 OFFSET " + n(i) + ";");
                const std::string cols = text_scalar(t, "SELECT group_concat(name,',') FROM (SELECT name FROM pragma_table_info('" + name + "') ORDER BY cid);");
                const std::string where = name == "rule_version" ? " WHERE id NOT IN(29,30)" : (name == "inbox_item" ? " WHERE kind NOT IN('release.advance_milestone','release.seats_short','release.extra_shows')" : "");
                CHECK(t.execute(("DELETE FROM main." + name + ";").c_str()) && t.execute(("INSERT INTO main." + name + "(" + cols + ") SELECT " + cols + " FROM src." + name + where + ";").c_str()), "copy " + name + ": " + t.last_error());
            }
            for (const std::string& sql : triggers) CHECK(t.execute(sql.c_str()), "trigger: " + t.last_error());
            CHECK(t.execute("COMMIT;") && scalar(t, "SELECT count(*) FROM pragma_foreign_key_check;") == 0 && scalar(t, "PRAGMA user_version;") == 16, "a consistent schema 16 save");
        }
        ac::CareerService old(old_root);
        CHECK(old.open_career(uuid, &e), "open older save: " + e);
        SqliteConnection& k = old.writer();
        CHECK(scalar(k, "PRAGMA user_version;") == 24 && scalar(k, "SELECT count(*) FROM rule_version WHERE id=29;") == 1, "upgraded");
        CHECK(text_scalar(k, sums) == expected && !expected.empty(), "counters filled from the bookings: " + expected + " / " + text_scalar(k, sums));
        CHECK(state_of(old).current_minute == now && scalar(k, "SELECT count(*) FROM extra_show_request;") == 0, "nothing made up about the past");
        REQUIRE(advance_days(old, 10, why));
        REQUIRE(check_cinebook(k, why));
        return true;
    }

    bool cb002_rules(std::string& why)
    {
        CHECK(ac::extra_shows_wanted_bp(0, 5000) == 9000, "nine seats in ten");
        CHECK(ac::extra_shows_wanted_bp(0, 9000) < 9000 && ac::extra_shows_wanted_bp(0, 1000) > 9000, "a well-known distributor persuades more easily");
        CHECK(ac::extra_shows_wanted_bp(ac::kChainMoodBp, 5000) > ac::extra_shows_wanted_bp(-ac::kChainMoodBp, 5000), "chains differ");
        CHECK(ac::extra_per_hall(8999, 9000) == 0 && ac::extra_per_hall(9000, 9000) == 1 && ac::extra_per_hall(12499, 9000) == 1 && ac::extra_per_hall(12500, 9000) == 2, "one show, then two");
        CHECK(ac::on_course_bp(50, 100, 1) == 10000 && ac::on_course_bp(100, 100, 0) == 10000 && ac::on_course_bp(3, 100, 7) == 10000, "half the seats a day before means a full house");
        CHECK(ac::on_course_bp(10, 0, 1) == 0 && ac::on_course_bp(10, 100, 8) == 0 && ac::on_course_bp(10, 100, -1) == 0, "no seats, no forecast");
        std::int64_t last = 0, day = 0;
        for (std::int64_t m : ac::kBookingMilestones)
        {
            CHECK(m > last, "round numbers grow");
            last = m;
        }
        for (std::int64_t h : ac::kHourBp) day += h;
        CHECK(day == 10000, "a day of bookings is whole");
        return true;
    }

    bool cb003_asking(std::string& why)
    {
        ac::CareerService svc(fresh_dir("cb003"));
        Opening o;
        REQUIRE(opening_fixture(svc, o, true, 10000, 10000, why));
        SqliteConnection& c = svc.writer();
        auto refused = [&](std::int64_t project, std::int64_t market, const std::string& code, const std::string& part) -> bool {
            const std::uint64_t before = fingerprint_of(svc);
            const ac::CommandResult r = ask(svc, project, market);
            CHECK(!r.ok && r.error_code == code && r.error.find(part) != std::string::npos, "refused with " + code + " (got " + r.error_code + ": " + r.error + ")");
            CHECK(fingerprint_of(svc) == before, "a refusal changes nothing");
            return true;
        };
        REQUIRE(refused(o.project, o.market, "invalid_stage", "not on sale"));
        REQUIRE(refused(999999, 0, "not_found", ""));
        REQUIRE(advance_to(svc, o.release - 5 * kDay + 600, why));
        {
            const std::int64_t npc = scalar(c, "SELECT c.id FROM company c JOIN company_role r ON r.company_id=c.id AND r.role='studio' WHERE c.is_player=0 ORDER BY c.id LIMIT 1;");
            ac::StudioArgs a;
            a.project_id = o.project;
            const ac::OpResult r = svc.apply_studio_as(npc, ac::StudioAction::AskExtraShows, a);
            CHECK(!r.ok && r.code == "not_owner", "only the studio that made the film may ask: " + r.code);
        }
        REQUIRE(refused(o.project, 999999, "not_found", "in that country"));
        const ac::CommandResult asked = ask(svc, o.project, 0);
        CHECK(asked.ok && asked.entity_id == o.run, "ask everywhere: " + asked.error);
        CHECK(scalar(c, "SELECT count(*) FROM extra_show_request WHERE status='asked' AND run_id=" + n(o.run) + " AND market_id=" + n(o.market) + ";") == 1, "one request for the one country");
        REQUIRE(refused(o.project, o.market, "invalid_command", "answer tomorrow morning"));
        REQUIRE(advance_days(svc, 1, why));
        CHECK(scalar(c, "SELECT count(*) FROM extra_show_request WHERE status='asked';") == 0, "answered in the morning");
        CHECK(inbox_count(c, "release.extra_shows") == 1, "one letter with the answers");
        REQUIRE(refused(o.project, o.market, "invalid_command", "Ask again from"));
        CHECK(!c.execute(("UPDATE extra_show_request SET shows_added=shows_added+1 WHERE run_id=" + n(o.run) + ";").c_str()), "an answer stays as it was given");
        REQUIRE(advance_days(svc, 1, why));
        CHECK(ask(svc, o.project, o.market).ok, "two days later the studio may ask again");
        REQUIRE(advance_days(svc, 1, why));
        REQUIRE(check_cinebook(c, why));
        REQUIRE(advance_days(svc, 2, why));
        // Asked on the eve of the last Thursday: the run has ended by the morning, so the request lapses instead of adding shows.
        std::string last;
        for (int k = 0; k < 200 && run_status(c, o.run) != "completed"; ++k)
        {
            if (cal::weekday_from_minute(cal::start_of_day(state_of(svc).current_minute)) == ac::kWeekdayFriday - 2U)
            {
                const ac::CommandResult wednesday = ask(svc, o.project, 0);
                // A country is done some days before the books of the run are closed.
                const bool selling = scalar(c, "SELECT count(*) FROM release_market WHERE status='playing' AND run_id=" + n(o.run) + ";") > 0;
                CHECK(wednesday.ok == selling && (selling || wednesday.error_code == "invalid_stage"), "ask on a Wednesday (day " + n(k) + "): " + wednesday.error);
            }
            REQUIRE(advance_days(svc, 1, why));
        }
        last = text_scalar(c, "SELECT status FROM extra_show_request WHERE run_id=" + n(o.run) + " ORDER BY id DESC LIMIT 1;");
        CHECK(run_status(c, o.run) == "completed" && last == "lapsed", "no shows for a film that has left the cinemas: " + last);
        CHECK(text_scalar(c, "SELECT body FROM inbox_item WHERE kind='release.extra_shows' ORDER BY id DESC LIMIT 1;").find("no longer on sale") != std::string::npos, "and the letter says why");
        REQUIRE(refused(o.project, 0, "invalid_stage", "not on sale"));
        REQUIRE(check_cinebook(c, why));
        REQUIRE(check_release_invariants(c, why));
        return true;
    }

    bool cb004_full_houses(std::string& why)
    {
        const fs::path root = fresh_dir("cb004a");
        ac::CareerService quiet(root);
        Opening o;
        REQUIRE(opening_fixture(quiet, o, true, 10000, 10000, why));
        REQUIRE(advance_to(quiet, o.release - 4 * kDay + 600, why));
        SqliteConnection& q = quiet.writer();
        CHECK(scalar(q, "SELECT count(*) FROM release_run WHERE id=" + n(o.run) + " AND seats_short_at IS NOT NULL;") == 1 && inbox_count(q, "release.seats_short") == 1, "the studio is told once that seats run out");
        ac::CareerService svc(fresh_dir("cb004b"));
        REQUIRE(twin(quiet, root, svc, why));
        SqliteConnection& c = svc.writer();
        const std::int64_t seats = scalar(c, "SELECT sum(capacity) FROM show_day WHERE run_id=" + n(o.run) + ";");
        CHECK(ask(svc, o.project, o.market).ok, "ask");
        REQUIRE(advance_days(svc, 1, why));
        REQUIRE(advance_days(quiet, 1, why));
        const std::string status = text_scalar(c, "SELECT status FROM extra_show_request WHERE run_id=" + n(o.run) + " ORDER BY id LIMIT 1;");
        const std::int64_t added = scalar(c, "SELECT seats_added FROM extra_show_request WHERE run_id=" + n(o.run) + " ORDER BY id LIMIT 1;"), shows = scalar(c, "SELECT shows_added FROM extra_show_request WHERE run_id=" + n(o.run) + " ORDER BY id LIMIT 1;");
        CHECK((status == "granted" || status == "partly") && added > 0 && shows > 0, "cinemas open early and late: " + status);
        CHECK(scalar(c, "SELECT sum(capacity) FROM show_day WHERE run_id=" + n(o.run) + " AND extra_shows>0;") > 0 && scalar(c, "SELECT sum(extra_seats) FROM show_day WHERE run_id=" + n(o.run) + ";") == added, "the seats are on sale at once");
        CHECK(scalar(c, "SELECT sum(capacity) FROM show_day WHERE run_id=" + n(o.run) + ";") >= seats + added - scalar(c, "SELECT sum(sold) FROM show_day WHERE run_id=" + n(o.run) + ";"), "on top of the seats there were");
        CHECK(scalar(c, "SELECT sum(shows_per_day) FROM programme_week;") == scalar(q, "SELECT sum(shows_per_day) FROM programme_week;"), "no other film loses a screen");
        REQUIRE(check_cinebook(c, why));
        const std::string letter = text_scalar(c, "SELECT body FROM inbox_item WHERE kind='release.extra_shows' LIMIT 1;");
        CHECK(letter.find("more shows with") != std::string::npos, "the letter counts them: " + letter);
        // Ask again whenever it is allowed; every week is programmed anew around the extras.
        for (int k = 0; k < 6; ++k)
        {
            REQUIRE(advance_days(svc, 2, why));
            ask(svc, o.project, o.market);
            REQUIRE(check_cinebook(c, why));
        }
        REQUIRE(advance_to(svc, o.release + 21 * kDay, why));
        REQUIRE(advance_to(quiet, o.release + 21 * kDay, why));
        const std::int64_t with = run_admissions(c, o.run, o.release, o.release + 14 * kDay), without = run_admissions(q, o.run, o.release, o.release + 14 * kDay);
        std::printf("       first request %s: %lld shows, %lld seats; two weeks %lld admissions with extra shows, %lld without\n", status.c_str(), (long long)shows, (long long)added, (long long)with, (long long)without);
        CHECK(with > without, "more people see the film");
        CHECK(scalar(c, "SELECT count(*) FROM settlement s JOIN settlement_line l ON l.settlement_id=s.id;") > 0, "settled");
        REQUIRE(check_cinebook(c, why));
        REQUIRE(check_cinebook(q, why));
        return true;
    }

    bool cb005_quiet_film(std::string& why)
    {
        ac::CareerService svc(fresh_dir("cb005"));
        Opening o;
        REQUIRE(opening_fixture(svc, o, false, 1500, 2000, why));
        SqliteConnection& c = svc.writer();
        REQUIRE(advance_to(svc, o.release - 3 * kDay + 600, why));
        CHECK(ask(svc, o.project, 0).ok, "asking is free");
        const std::int64_t cash = scalar(c, "SELECT count(*) FROM journal_entry;");
        REQUIRE(advance_days(svc, 1, why));
        CHECK(text_scalar(c, "SELECT status FROM extra_show_request;") == "declined" && scalar(c, "SELECT count(*) FROM extra_show;") == 0, "nobody opens early for empty halls");
        CHECK(scalar(c, "SELECT count(*) FROM extra_show_answer WHERE answer='not_full';") > 0 && scalar(c, "SELECT count(*) FROM extra_show_answer WHERE answer<>'not_full';") == 0, "every chain says why");
        CHECK(text_scalar(c, "SELECT title FROM inbox_item WHERE kind='release.extra_shows';").rfind("No extra shows for", 0) == 0, "the letter says so");
        CHECK(inbox_count(c, "release.seats_short") == 0, "and nobody warned of full houses");
        CHECK(scalar(c, "SELECT count(*) FROM journal_entry WHERE source_key LIKE 'extra%';") == 0 && cash > 0, "no money changes hands");
        REQUIRE(check_cinebook(c, why));
        return true;
    }

    bool cb006_advance_sale(std::string& why)
    {
        ac::CareerService svc(fresh_dir("cb006"));
        Opening o;
        REQUIRE(opening_fixture(svc, o, false, 9000, 9500, why, 3));
        SqliteConnection& c = svc.writer();
        REQUIRE(advance_to(svc, o.release + 2 * kDay + 600, why));
        const std::int64_t advance = scalar(c, "SELECT sum(advance_sold) FROM release_market WHERE run_id=" + n(o.run) + ";");
        std::int64_t expected = 0;
        for (std::int64_t m : ac::kBookingMilestones) expected += m <= advance ? 1 : 0;
        std::printf("       %lld tickets in advance in %lld countries, %lld round numbers\n", (long long)advance, (long long)o.markets.size(), (long long)scalar(c, "SELECT count(*) FROM booking_milestone;"));
        CHECK(expected > 0 && scalar(c, "SELECT count(*) FROM booking_milestone WHERE run_id=" + n(o.run) + ";") == expected, "every round number once, over all countries");
        CHECK(scalar(c, "SELECT count(*) FROM booking_milestone m WHERE run_id=" + n(o.run) + " AND ((SELECT sum(sold-cancelled) FROM booking_hour h WHERE h.run_id=m.run_id AND h.hour_at<=m.reached_at)<m.tickets "
                        "OR (SELECT COALESCE(sum(sold-cancelled),0) FROM booking_hour h WHERE h.run_id=m.run_id AND h.hour_at<m.reached_at)>=m.tickets);") == 0, "with the hour it was passed");
        CHECK(inbox_count(c, "release.advance_milestone") > 0 && inbox_count(c, "release.advance_milestone") <= expected, "and a letter");
        REQUIRE(advance_days(svc, 10, why));
        CHECK(scalar(c, "SELECT sum(advance_sold) FROM release_market WHERE run_id=" + n(o.run) + ";") == advance && scalar(c, "SELECT count(*) FROM booking_milestone WHERE run_id=" + n(o.run) + ";") == expected, "closed once the film opened");
        REQUIRE(check_cinebook(c, why));

        const pc::QueryPage records = pc::query_page(c, request("cinebook_records"));
        CHECK(records.ok && !records.rows.empty(), "records: " + records.error);
        CHECK(int_of(records.rows[0], "advance_sold") >= advance, "the best advance sale first");
        const pc::QueryPage here = pc::query_page(c, request("cinebook_records", 0, o.market, "mine"));
        CHECK(here.ok && here.rows.size() == 1U && int_of(here.rows[0], "advance_sold") == scalar(c, "SELECT advance_sold FROM release_market WHERE run_id=" + n(o.run) + " AND market_id=" + n(o.market) + ";"), "and for one country: " + here.error);
        const pc::QueryPage passed = pc::query_page(c, request("cinebook_milestones", o.run));
        CHECK(passed.ok && passed.rows.size() == static_cast<std::size_t>(expected) && int_of(passed.rows[0], "days_before") >= 1, "milestones: " + passed.error);
        return true;
    }

    bool cb007_hour_by_hour(std::string& why)
    {
        ac::CareerService svc(fresh_dir("cb007"));
        Opening o;
        REQUIRE(opening_fixture(svc, o, false, 7000, 8000, why, 2));
        SqliteConnection& c = svc.writer();
        const std::int64_t day = o.release - 2 * kDay;
        std::int64_t last_total = -1, last_ahead = -1, last_course = 0;
        for (std::int64_t hour : {0, 1, 6, 12, 18, 23, 24})
        {
            REQUIRE(advance_to(svc, day + hour * 60, why));
            const std::int64_t now = state_of(svc).current_minute;
            const pc::QueryPage film = pc::query_page(c, request("cinebook_films", o.run));
            CHECK(film.ok && film.rows.size() == 1U, "film: " + film.error);
            const std::int64_t total = int_of(film.rows[0], "sold_total"), ahead = int_of(film.rows[0], "ahead_sold");
            const std::int64_t known = scalar(c, "SELECT sum(sold-cancelled) FROM booking_hour WHERE run_id=" + n(o.run) + " AND hour_at<" + n(now) + ";");
            CHECK(total >= last_total && ahead >= last_ahead, "tickets only come in: " + n(total));
            CHECK(std::abs(total - known) * 1000 <= known + 40000, "what is shown is what was sold by " + n(hour) + ":00 (" + n(total) + " / " + n(known) + ")");
            CHECK(int_of(film.rows[0], "advance_sold") == total, "all of it in advance");
            std::int64_t next = 0;
            for (std::int64_t m : ac::kBookingMilestones) if (next == 0 && m > total) next = m;
            CHECK(now >= o.release || int_of(film.rows[0], "next_milestone") == next, "the next round number is " + n(next));
            // All countries together: one row an hour, and nothing of an hour that has not passed.
            for (std::int64_t market : {std::int64_t{0}, o.market})
            {
                const std::string sales = " FROM booking_hour WHERE run_id=" + n(o.run) + (market > 0 ? " AND market_id=" + n(market) : "");
                const pc::QueryPage hours = pc::query_page(c, request("cinebook_hourly", o.run, market, "all"));
                CHECK(hours.ok && !hours.rows.empty(), "hours: " + hours.error);
                CHECK(hours.total == scalar(c, "SELECT count(DISTINCT hour_at)" + sales + " AND hour_at<" + n(now) + ";"), "one row an hour: " + n(hours.total));
                CHECK(int_of(hours.rows[0], "sold") == scalar(c, "SELECT sum(sold)" + sales + " AND hour_at=" + n(int_of(hours.rows[0], "hour_at")) + ";"), "all tickets of an hour");
            }
            const std::int64_t hour_sold = scalar(c, "SELECT COALESCE(sum(sold),0) FROM booking_hour WHERE run_id=" + n(o.run) + " AND hour_at=" + n(now - 60) + ";");
            CHECK(int_of(film.rows[0], "last_hour") == hour_sold, "the last hour");
            CHECK(int_of(film.rows[0], "last_day") == scalar(c, "SELECT COALESCE(sum(sold),0) FROM booking_hour WHERE run_id=" + n(o.run) + " AND hour_at>=" + n(now - kDay) + " AND hour_at<" + n(now) + ";"), "the last 24 hours");
            const pc::QueryPage days = pc::query_page(c, request("cinebook_days", o.run, o.market));
            CHECK(days.ok && !days.rows.empty(), "days: " + days.error);
            std::int64_t sum = 0;
            for (const pc::QueryRow& row : days.rows)
            {
                sum += int_of(row, "sold");
                CHECK(int_of(row, "sold") + int_of(row, "seats_left") == int_of(row, "capacity"), "seats add up");
            }
            const pc::QueryPage places = pc::query_page(c, request("cinebook_countries", o.run));
            CHECK(places.ok && places.rows.size() == o.markets.size(), "countries: " + places.error);
            std::int64_t all = 0;
            for (const pc::QueryRow& row : places.rows)
            {
                all += int_of(row, "sold_total");
                if (int_of(row, "market_id") == o.market) CHECK(int_of(row, "ahead_sold") == sum, "the days add up to the country");
            }
            CHECK(all == total, "the countries add up to the film");
            const pc::QueryPage daily = pc::query_page(c, request("cinebook_daily", o.run));
            CHECK(daily.ok && !daily.rows.empty(), "daily: " + daily.error);
            // The pace of opening day must not jump when a day of bookings is only partly in.
            for (const pc::QueryRow& row : days.rows)
            {
                if (int_of(row, "played_at") != o.release || text_of(row, "format") != "2d") continue;
                const std::int64_t course = int_of(row, "course_bp");
                CHECK(last_course == 0 || std::abs(course - last_course) * 5 <= last_course, "a steady forecast: " + n(last_course) + " then " + n(course));
                last_course = course;
            }
            last_total = total;
            last_ahead = ahead;
        }
        return true;
    }

    bool cb008_read_models(std::string& why)
    {
        ac::CareerService svc(fresh_dir("cb008"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        std::int64_t mine = 0, rival = 0;
        REQUIRE(make_two_films(svc, mine, rival, why));
        const std::int64_t npc = scalar(c, "SELECT c.id FROM company c JOIN company_role r ON r.company_id=c.id AND r.role='studio' WHERE c.is_player=0 ORDER BY c.id LIMIT 1;");
        CHECK(c.execute(("UPDATE project SET lead_company_id=" + n(npc) + " WHERE id=" + n(rival) + ";").c_str()), "transfer rival film");
        const std::int64_t m = release_markets(svc).front(), now = state_of(svc).current_minute;
        CHECK(force_audience(c, mine, m, 9000, 9000, now) && force_audience(c, rival, m, 9500, 9500, now), "interest");
        CHECK(c.execute(("UPDATE cinema_circuit SET screens=max(venues,8),avg_seats=110 WHERE market_id=" + n(m) + ";").c_str()), "few screens");
        const std::int64_t release = friday_after(svc, 21);
        CHECK(plan_release(svc, mine, release, {{m, accepting_distributor(svc, mine, m)}}).ok, "plan mine");
        ac::StudioArgs a;
        a.project_id = rival;
        a.release_at = release;
        a.assignments = {{m, accepting_distributor(svc, rival, m)}};
        CHECK(svc.apply_studio_as(npc, ac::StudioAction::PlanRelease, a).ok, "rival plans");
        const std::int64_t run_mine = run_of(c, mine), run_rival = run_of(c, rival);

        auto films = [&](const std::string& role, std::int64_t market, const std::string& format, const std::string& language) {
            pc::PageRequest q = request("cinebook_films", 0, market, role);
            q.format = format;
            q.language = language;
            return pc::query_page(c, q);
        };
        // Before tickets go on sale people can only be interested.
        const pc::QueryPage coming = films("planned", m, "", "");
        CHECK(coming.ok && coming.rows.size() >= 2U, "coming films: " + coming.error);
        for (const pc::QueryRow& row : coming.rows) CHECK(int_of(row, "interested") > 0 && int_of(row, "sold_total") == 0 && is_null(row, "next_show_at"), "interest but no tickets");

        REQUIRE(advance_to(svc, release - 3 * kDay + 900, why));
        CHECK(ask(svc, mine, 0).ok, "ask");
        REQUIRE(advance_days(svc, 1, why));
        const char* forbidden[] = {"quality", "overall", "wom", "satisfaction", "hidden", "awareness", "anticipation", "mood", "demand"};
        pc::PageRequest by_format = request("cinebook_films", 0, m);
        by_format.format = "2d";
        std::vector<pc::PageRequest> kinds = {request("cinebook_films"), request("cinebook_films", 0, m), by_format, request("cinebook_countries", run_rival), request("cinebook_days", run_rival), request("cinebook_chains", run_rival),
                                              request("cinebook_chains", run_mine), request("cinebook_requests"), request("cinebook_daily", run_rival), request("cinebook_hourly", run_rival), request("cinebook", run_rival)};
        for (const pc::PageRequest& q : kinds)
        {
            const pc::QueryPage p = pc::query_page(c, q);
            CHECK(p.ok && !p.rows.empty(), q.kind + ": " + p.error);
            for (const auto& [k, v] : p.rows[0])
            {
                for (const char* f : forbidden) CHECK(k.find(f) == std::string::npos, q.kind + " exposes " + k);
            }
        }
        // Rankings, filters and money.
        for (const char* sort : {"last_day", "last_hour", "interested", "advance", "sold", "ahead", "occupancy", "sold_out", "gross", "release", "title"})
        {
            pc::PageRequest q = request("cinebook_films");
            q.sort = sort;
            const pc::QueryPage p = pc::query_page(c, q);
            CHECK(p.ok && p.rows.size() >= 2U, std::string("sort by ") + sort + ": " + p.error);
        }
        const pc::QueryPage own = films("mine", 0, "", ""), here = films("on_sale", m, "", "");
        CHECK(own.rows.size() == 1U && int_of(own.rows[0], "run_id") == run_mine && int_of(own.rows[0], "is_mine") == 1, "only my films");
        CHECK(here.rows.size() >= 2U && int_of(here.rows[0], "last_day") >= int_of(here.rows[1], "last_day"), "best seller first");
        const std::string language = text_of(own.rows[0], "language_code");
        CHECK(!language.empty() && films("", 0, "", language).rows.size() >= 1U && films("", 0, "", "zz").rows.empty(), "by language");
        CHECK(films("", 0, "2d", "").rows.size() >= 2U && films("", 0, "large", "").rows.empty(), "by format");
        CHECK(!films("", 0, "2d'--", "").ok, "a format is a plain code");
        CHECK(text_of(here.rows[0], "currency_code") == text_scalar(c, "SELECT currency_code FROM market WHERE id=" + n(m) + ";"), "local money in one country");
        CHECK(text_of(own.rows[0], "currency_code") == text_scalar(c, "SELECT operating_currency FROM company WHERE is_player=1;"), "my own money over all countries");
        const pc::QueryPage plain = films("mine", m, "2d", "");
        CHECK(plain.ok && int_of(plain.rows[0], "sold_total") == int_of(films("mine", m, "", "").rows[0], "sold_total"), "a film in one format sells all its tickets there");
        // Extra shows are public, who asked and what was said is not.
        const pc::QueryPage chains_mine = pc::query_page(c, request("cinebook_chains", run_mine)), chains_rival = pc::query_page(c, request("cinebook_chains", run_rival));
        for (const pc::QueryRow& row : chains_mine.rows) CHECK(!is_null(row, "answer"), "my answers");
        for (const pc::QueryRow& row : chains_rival.rows) CHECK(is_null(row, "answer") && is_null(row, "answered_at") && int_of(row, "extra_shows") >= 0, "not my rival's");
        const pc::QueryPage asked = pc::query_page(c, request("cinebook_requests"));
        CHECK(asked.rows.size() == 1U && int_of(asked.rows[0], "run_id") == run_mine, "my own requests only");
        CHECK(!pc::query_page(c, request("cinebook_hourly", 0, 0, "all")).ok, "hours of all countries need a film");
        CHECK(!pc::query_page(c, request("cinebook_days")).ok && !pc::query_page(c, request("cinebook_chains")).ok, "a film is needed");
        return true;
    }

    bool cb009_clash_outlook(std::string& why)
    {
        const fs::path root = fresh_dir("cb009a");
        ac::CareerService svc(root);
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        std::int64_t mine = 0, rival = 0;
        REQUIRE(make_two_films(svc, mine, rival, why));
        const std::int64_t npc = scalar(c, "SELECT c.id FROM company c JOIN company_role r ON r.company_id=c.id AND r.role='studio' WHERE c.is_player=0 ORDER BY c.id LIMIT 1;");
        CHECK(c.execute(("UPDATE project SET lead_company_id=" + n(npc) + " WHERE id=" + n(rival) + ";").c_str()), "transfer rival film");
        const std::int64_t m = release_markets(svc).front(), now = state_of(svc).current_minute, player = player_of(svc);
        CHECK(force_quality(c, mine, 6500) && force_audience(c, mine, m, 5000, 6000, now) && force_quality(c, rival, 7500) && force_audience(c, rival, m, 7000, 8000, now), "interest");
        const std::int64_t release = friday_after(svc, 21);
        CHECK(plan_release(svc, mine, release, {{m, accepting_distributor(svc, mine, m)}}).ok, "plan mine");
        ac::CareerService alone(fresh_dir("cb009b"));
        REQUIRE(twin(svc, root, alone, why));
        ac::StudioArgs a;
        a.project_id = rival;
        a.release_at = release;
        a.assignments = {{m, accepting_distributor(svc, rival, m)}};
        CHECK(svc.apply_studio_as(npc, ac::StudioAction::PlanRelease, a).ok, "rival plans");

        auto outlook = [&](ac::CareerService& s, std::int64_t market, std::int64_t week, ac::ClashOutlook& o) {
            std::string e;
            const bool ok = ac::clash_outlook(s.writer(), player, market, week, state_of(s).current_minute, o, &e);
            if (!ok) why = "outlook: " + e;
            return ok;
        };
        auto find = [](const ac::ClashOutlook& o, std::int64_t project) -> const ac::ClashFilm* {
            for (const ac::ClashFilm& f : o.films) if (f.project_id == project) return &f;
            return nullptr;
        };
        ac::ClashOutlook o, solo, bad;
        const std::uint64_t before = fingerprint_of(svc);
        REQUIRE(outlook(svc, m, release, o));
        CHECK(fingerprint_of(svc) == before, "looking changes nothing");
        REQUIRE(outlook(alone, m, release, solo));
        REQUIRE(outlook(svc, m, release + kDay, bad));
        CHECK(!bad.problem.empty() && bad.films.empty(), "a week starts on a Friday");
        REQUIRE(outlook(svc, 999999, release, bad));
        CHECK(!bad.problem.empty(), "an unknown country");
        const ac::ClashFilm *f = find(o, mine), *r = find(o, rival), *s = find(solo, mine);
        CHECK(f != nullptr && r != nullptr && s != nullptr && o.problem.empty(), "both films side by side");
        CHECK(f->is_mine && !r->is_mine && f->opens_here && r->opens_here && o.visits > 0 && o.screens > 0, "who and where");
        CHECK(f->tickets_low < f->tickets_high && f->tickets_high <= f->alone_high && r->costs_mine_pct > 0 && f->lost_pct > 0 && f->costs_mine_pct == 0, "a clash costs tickets");
        CHECK(s->tickets_high > f->tickets_high, "alone it would sell more: " + n(s->tickets_high) + " / " + n(f->tickets_high));

        // How close the forecast comes the evening before the films open.
        REQUIRE(advance_to(svc, release - kDay + 1200, why));
        REQUIRE(outlook(svc, m, release, o));
        f = find(o, mine);
        r = find(o, rival);
        CHECK(f != nullptr && r != nullptr && f->screens > 0 && f->seats > 0 && f->advance.size() == 6U && f->advance.front() > 0, "screens, seats and the advance trend");
        const ac::ClashFilm forecast = *f;
        REQUIRE(advance_to(svc, release + 7 * kDay + 60, why));
        const std::int64_t took = run_admissions(c, run_of(c, mine), release, release + 7 * kDay);
        std::printf("       forecast %lld to %lld, sold %lld (alone: up to %lld; the rival costs %lld%%)\n", (long long)forecast.tickets_low, (long long)forecast.tickets_high, (long long)took, (long long)forecast.alone_high, (long long)r->costs_mine_pct);
        CHECK(took * 10 >= forecast.tickets_low * 8 && took * 8 <= forecast.tickets_high * 10, "the week comes close to the forecast");
        // A week later the film is still playing and still counted.
        REQUIRE(outlook(svc, m, release + 7 * kDay, o));
        f = find(o, mine);
        CHECK(f != nullptr && !f->opens_here && f->advance.size() == 7U, "still playing the week after");
        return true;
    }

    bool cb010_rivals_and_years(std::string& why)
    {
        std::int64_t asked = 0, granted = 0;
        for (const std::uint32_t seed : {2026U, 7U})
        {
            ac::CareerService svc(fresh_dir("cb010_" + n(seed)));
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established, seed), why));
            SqliteConnection& c = svc.writer();
            for (int month = 0; month < 18; ++month)
            {
                REQUIRE(advance_days(svc, 30, why));
                if (month % 3 == 2) REQUIRE(check_cinebook(c, why));
            }
            const std::int64_t player = player_of(svc);
            const std::int64_t requests = scalar(c, "SELECT count(*) FROM extra_show_request;"), yes = scalar(c, "SELECT count(*) FROM extra_show_request WHERE status IN('granted','partly');");
            CHECK(scalar(c, "SELECT count(*) FROM extra_show_request WHERE company_id=" + n(player) + ";") == 0, "nobody asks for the player");
            CHECK(scalar(c, "SELECT count(*) FROM (SELECT asked_at-lag(asked_at) OVER(PARTITION BY run_id,market_id ORDER BY asked_at) AS gap FROM extra_show_request) WHERE gap<" + n(ac::kAskAgainDays * kDay) + ";") == 0, "rivals wait two days like the player");
            const std::int64_t extra = scalar(c, "SELECT COALESCE(sum(extra_seats),0) FROM show_day WHERE recognized_at IS NOT NULL;"), seats = scalar(c, "SELECT sum(capacity) FROM show_day WHERE recognized_at IS NOT NULL;");
            std::printf("       seed %u: %lld requests, %lld with shows; %.2f%% of all seats were extra; %lld films passed a round number\n", seed, (long long)requests, (long long)yes, 100.0 * double(extra) / double(std::max<std::int64_t>(1, seats)),
                        (long long)scalar(c, "SELECT count(DISTINCT run_id) FROM booking_milestone;"));
            asked += requests;
            granted += yes;
            CHECK(extra * 20 < seats, "extra shows stay the exception");
        }
        CHECK(asked > 0 && granted > 0, "rival studios use it");
        return true;
    }

    bool cb011_same_world(std::string& why)
    {
        const fs::path root = fresh_dir("cb011a");
        ac::CareerService daily(root);
        Opening o;
        REQUIRE(opening_fixture(daily, o, true, 10000, 10000, why, 2));
        REQUIRE(advance_to(daily, o.release - 4 * kDay + 600, why));
        CHECK(ask(daily, o.project, 0).ok, "ask");
        ac::CareerService jump(fresh_dir("cb011b"));
        REQUIRE(twin(daily, root, jump, why));
        for (int d = 0; d < 15; ++d) REQUIRE(advance_days(daily, 1, why));
        const std::string uuid = daily.open_uuid();
        std::string e;
        daily.close_career();
        CHECK(daily.open_career(uuid, &e), "reopen: " + e);
        for (int d = 0; d < 25; ++d) REQUIRE(advance_days(daily, 1, why));
        REQUIRE(advance_days(jump, 40, why));
        const char* tables[] = {"extra_show_request", "extra_show_answer", "extra_show", "booking_milestone", "show_day", "settlement", "release_market"};
        const char* sums[] = {"count(*)||':'||sum(shows_added)||':'||sum(answered_at)", "count(*)||':'||sum(seats)", "count(*)||':'||sum(halls*per_hall)", "count(*)||':'||sum(reached_at)", "count(*)||':'||sum(sold)||':'||sum(capacity)||':'||sum(extra_seats)",
                              "count(*)||':'||sum(producer_minor)", "count(*)||':'||sum(booked_total)||':'||sum(advance_sold)"};
        for (std::size_t i = 0; i < 7U; ++i)
        {
            const std::string sql = std::string("SELECT ") + sums[i] + " FROM " + tables[i] + ";", x = text_scalar(daily.writer(), sql), y = text_scalar(jump.writer(), sql);
            CHECK(!x.empty() && x == y, std::string(tables[i]) + " is the same day by day and in one jump: " + x + " / " + y);
        }
        REQUIRE(check_cinebook(jump.writer(), why));
        return true;
    }

    struct TestCase
    {
        const char* id;
        const char* name;
        std::function<bool(std::string&)> fn;
    };

    const TestCase kTests[] = {
        {"CB-001", "setup, and a schema 16 save gains its counters from its own bookings", cb001_setup_and_upgrade},
        {"CB-002", "the rules for extra shows and round numbers", cb002_rules},
        {"CB-003", "who may ask for extra shows, where and how often", cb003_asking},
        {"CB-004", "full houses: cinemas open early and late and more people come", cb004_full_houses},
        {"CB-005", "no extra shows for a film nobody books", cb005_quiet_film},
        {"CB-006", "the advance sale, its round numbers and records", cb006_advance_sale},
        {"CB-007", "every figure follows the hour of the day and adds up", cb007_hour_by_hour},
        {"CB-008", "read models: rankings, filters, and nothing private or hidden", cb008_read_models},
        {"CB-009", "the clash forecast, and how close it comes", cb009_clash_outlook},
        {"CB-010", "rival studios ask by the same rules for eighteen months", cb010_rivals_and_years},
        {"CB-011", "day by day, one jump and reopening give the same world", cb011_same_world},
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
    std::printf("\n%d/%d CineBook tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
