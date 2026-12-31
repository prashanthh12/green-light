// T4 distribution, exhibition, CineBook and box office tests (RL-001 ..):
// cinema circuits, release planning through the shared studio command path,
// daily bookings within capacity, once-only recognition, weekly settlement
// under signed (TEST-ONLY) terms, balanced theatrical journals with FX, and
// NPC studios releasing their films under the same rules as the player.
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally an id filter as argv[2].

#include "../../src/application/career/career_outcomes.h"
#include "../../src/application/career/career_service.h"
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

    // =====================================================================
    // Tests
    // =====================================================================

    bool rl001_bootstrap(std::string& why)
    {
        const fs::path root = fresh_dir("rl001");
        std::string uuid;
        std::int64_t circuits = 0;
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
            uuid = svc.open_uuid();
            SqliteConnection& c = svc.writer();
            CHECK(pc::latest_career_schema_version() == 31, "migration 031 is the latest");
            CHECK(scalar(c, "SELECT count(*) FROM rule_version WHERE id IN(14,15,17,42);") == 4, "four T4 rule versions");
            CHECK(text_scalar(c, "SELECT status FROM rule_version WHERE id=42;") == "approved", "the owner approved how the ticket money is split");
            CHECK(scalar(c, "SELECT count(*) FROM rule_version WHERE id IN(14,15,17) AND status='provisional';") == 3, "other T4 rules provisional");
            CHECK(scalar(c, "SELECT count(*) FROM market m WHERE NOT EXISTS(SELECT 1 FROM market_exhibition x WHERE x.market_id=m.id);") == 0,
                  "every market has exhibition parameters");
            CHECK(scalar(c, "SELECT count(*) FROM market_genre_affinity;") == scalar(c, "SELECT count(*) FROM market;") * scalar(c, "SELECT count(*) FROM genre;"),
                  "every market has a taste for every genre");
            CHECK(scalar(c, "SELECT count(*) FROM company c JOIN company_role r ON r.company_id=c.id AND r.role='exhibitor' WHERE NOT EXISTS("
                            "SELECT 1 FROM cinema_circuit ci WHERE ci.exhibitor_id=c.id AND ci.market_id=c.home_market_id);") == 0,
                  "every exhibitor runs a circuit in its home market");
            CHECK(scalar(c, "SELECT count(*) FROM cinema_circuit WHERE screens<venues OR avg_seats NOT BETWEEN 110 AND 280;") == 0, "circuit sizes in range");
            CHECK(text_scalar(c, "SELECT ticket_tax_bp FROM market_exhibition x JOIN market m ON m.id=x.market_id WHERE m.code='IND';") == "1800",
                  "curated ticket tax");
            const std::int64_t india = scalar(c, "SELECT sum(screens) FROM cinema_circuit ci JOIN market m ON m.id=ci.market_id WHERE m.code='IND';");
            const std::int64_t japan = scalar(c, "SELECT sum(screens) FROM cinema_circuit ci JOIN market m ON m.id=ci.market_id WHERE m.code='JPN';");
            std::printf("       screens: IND %lld, JPN %lld; circuits %lld\n", (long long)india, (long long)japan,
                        (long long)scalar(c, "SELECT count(*) FROM cinema_circuit;"));
            CHECK(india > japan && japan > 0, "bigger markets have more screens");
            CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE kind='release.daily';") == 0, "no theatrical tick without releases");
            circuits = scalar(c, "SELECT count(*) FROM cinema_circuit;");
        }
        ac::CareerService again(root);
        std::string e;
        CHECK(again.open_career(uuid, &e), "reopen: " + e);
        CHECK(scalar(again.writer(), "SELECT count(*) FROM cinema_circuit;") == circuits, "reopen adds no circuits");
        CHECK(scalar(again.writer(), "SELECT count(*) FROM rule_version WHERE id IN(14,15,17,42);") == 4, "rules not duplicated");

        // A T3 save (migrations 001-004) gains the theatrical world when opened.
        const fs::path root3 = fresh_dir("rl001_t3");
        const std::string uuid3 = ac::CareerService::generate_uuid();
        fs::create_directories(root3 / uuid3);
        {
            const ac::WorldBuildResult built = ac::build_career_world(setup(dc::WorldSize::Tiny, dc::CapitalTier::Established));
            CHECK(built.ok, "build: " + built.error);
            SqliteConnection c;
            CHECK(c.open(plat::utf8_from_path(root3 / uuid3 / "career.sqlite3")), "open db");
            persistence::sqlite::apply_sqlite_configuration(c, persistence::sqlite::SqliteDatabaseConfig::delete_full(), nullptr, &e);
            std::vector<pc::Migration> t3(pc::career_migrations().begin(), pc::career_migrations().begin() + 4);
            CHECK(pc::migrate_career_database(c, t3, std::string(), nullptr, &e), "migrate to 4: " + e);
            CHECK(older_saves::write_world_without_rates(c, built.world, uuid3, "2026-12-17T00:00:00Z", &e), "write world: " + e);
            CHECK(ac::ensure_studio_operations(c, &e), "T3 bootstrap: " + e);
        }
        ac::CareerService svc3(root3);
        CHECK(svc3.open_career(uuid3, &e), "open T3 save: " + e);
        CHECK(scalar(svc3.writer(), "PRAGMA user_version;") == 31, "upgraded to schema 31");
        CHECK(scalar(svc3.writer(), "SELECT count(*) FROM cinema_circuit;") > 0, "circuits added on upgrade");
        return true;
    }

    bool rl002_plan_validation(std::string& why)
    {
        ac::CareerService svc(fresh_dir("rl002"));
        Fixture f;
        REQUIRE(film_fixture(svc, f, why));
        SqliteConnection& c = svc.writer();
        const std::int64_t m = f.markets.front();
        const std::int64_t d = accepting_distributor(svc, f.project, m);
        CHECK(d != 0, "a distributor accepts the film");
        const std::int64_t good = friday_after(svc, 21);
        const std::uint64_t before = fingerprint_of(svc);
        auto rejected = [&](const ac::CommandResult& r, const std::string& code, const std::string& what) -> bool
        {
            CHECK(!r.ok && r.error_code == code, what + " rejected with " + code + " (got " + r.error_code + ": " + r.error + ")");
            CHECK(fingerprint_of(svc) == before, what + ": rejection changed nothing");
            return true;
        };
        REQUIRE(rejected(plan_release(svc, f.project, good + kDay, {{m, d}}), "invalid_command", "non-Friday release"));
        REQUIRE(rejected(plan_release(svc, f.project, good + 60, {{m, d}}), "invalid_command", "release not at midnight"));
        REQUIRE(rejected(plan_release(svc, f.project, friday_after(svc, 1), {{m, d}}), "invalid_command", "release under 14 days ahead"));
        REQUIRE(rejected(plan_release(svc, f.project, friday_after(svc, 400), {{m, d}}), "invalid_command", "release over a year ahead"));
        REQUIRE(rejected(plan_release(svc, f.project, good, {}), "invalid_command", "no markets"));
        REQUIRE(rejected(plan_release(svc, f.project, good, {{m, d}, {m, d}}), "invalid_command", "duplicate market"));
        REQUIRE(rejected(plan_release(svc, f.project, good, {{m, player_of(svc)}}), "invalid_command", "self-distribution"));
        REQUIRE(rejected(plan_release(svc, f.project, good, {{9999, d}}), "invalid_command", "unknown market"));
        const std::int64_t foreign_dist = scalar(c, "SELECT co.id FROM company co JOIN company_role r ON r.company_id=co.id AND r.role='distributor' "
                                                    "WHERE co.home_market_id<>" + n(m) + " LIMIT 1;");
        if (foreign_dist > 0) REQUIRE(rejected(plan_release(svc, f.project, good, {{m, foreign_dist}}), "invalid_command", "distributor from another market"));
        const std::int64_t exhibitor = scalar(c, "SELECT exhibitor_id FROM cinema_circuit LIMIT 1;");
        REQUIRE(rejected(plan_release(svc, f.project, good, {{m, exhibitor}}), "invalid_command", "a company that is not a distributor"));

        // Same command path for NPC studios: an NPC cannot release the player's film.
        const std::int64_t npc = scalar(c, "SELECT c.id FROM company c JOIN company_role r ON r.company_id=c.id AND r.role='studio' WHERE c.is_player=0 LIMIT 1;");
        ac::StudioArgs a;
        a.project_id = f.project;
        a.release_at = good;
        a.assignments = {{m, d}};
        const ac::OpResult as_npc = svc.apply_studio_as(npc, ac::StudioAction::PlanRelease, a);
        CHECK(!as_npc.ok && as_npc.code == "not_owner", "NPC rejected as not_owner (" + as_npc.code + ")");

        // A film still in development cannot be released.
        const std::int64_t dev = create_project(svc, "Unfinished Business", "comedy", "micro", why);
        REQUIRE(dev != 0);
        const std::uint64_t before_dev = fingerprint_of(svc);
        const ac::CommandResult r_dev = plan_release(svc, dev, good, {{m, d}});
        CHECK(!r_dev.ok && r_dev.error_code == "invalid_stage", "development project rejected (" + r_dev.error_code + ")");
        CHECK(fingerprint_of(svc) == before_dev, "rejected plan changed nothing");

        // A prestigious distributor turns down a film nobody is waiting for.
        CHECK(c.execute(("UPDATE company SET reputation=10000 WHERE id=" + n(d) + ";").c_str()), "raise reputation");
        CHECK(force_audience(c, f.project, m, 0, 0, state_of(svc).current_minute), "no anticipation");
        ac::DistributionQuote q;
        CHECK(ac::quote_distribution(c, f.project, m, d, q, nullptr) && q.eligible, "quote");
        std::printf("       unawaited film: forecast share %lld bp vs %lld bp required\n", (long long)q.forecast_share_bp, (long long)q.required_share_bp);
        CHECK(!q.accepts, "a top distributor declines a film with no anticipation");
        const ac::CommandResult refused = plan_release(svc, f.project, good, {{m, d}});
        CHECK(!refused.ok && refused.error_code == "refused", "distributor refusal surfaces as refused (" + refused.error_code + ")");
        CHECK(c.execute(("UPDATE company SET reputation=3000 WHERE id=" + n(d) + ";").c_str()), "lower reputation");
        CHECK(force_audience(c, f.project, m, 3000, 5000, state_of(svc).current_minute), "restore interest");

        const ac::CommandResult ok = plan_release(svc, f.project, good, {{m, d}});
        CHECK(ok.ok, "valid plan accepted: " + ok.error_code + " " + ok.error);
        const ac::CommandResult again = plan_release(svc, f.project, good, {{m, d}});
        CHECK(!again.ok && again.error_code == "invalid_stage", "second plan for the same film rejected");
        CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE kind='release.daily' AND state='pending';") == 1, "one theatrical tick pending");
        CHECK(inbox_count(c, "release.planned") == 1, "player told the release is planned");
        REQUIRE(check_release_invariants(c, why));
        return true;
    }

    bool rl003_lifecycle(std::string& why)
    {
        ac::CareerService svc(fresh_dir("rl003"));
        Fixture f;
        REQUIRE(film_fixture(svc, f, why));
        SqliteConnection& c = svc.writer();
        const std::int64_t m = f.markets.front();
        const std::int64_t d = accepting_distributor(svc, f.project, m);
        CHECK(d != 0, "a distributor accepts");
        const std::int64_t release = friday_after(svc, 21);
        const ac::CommandResult r = plan_release(svc, f.project, release, {{m, d}});
        CHECK(r.ok, "plan: " + r.error_code + " " + r.error);
        const std::int64_t run = run_of(c, f.project);
        CHECK(run_status(c, run) == "planned", "run planned");
        CHECK(scalar(c, "SELECT booking_opens_at FROM release_run WHERE id=" + n(run) + ";") == release - 7 * kDay, "bookings open a week ahead");
        CHECK(scalar(c, "SELECT count(*) FROM distribution_terms t JOIN distribution_contract k ON k.id=t.contract_id WHERE k.run_id=" + n(run) +
                        " AND t.revision=1 AND t.test_only=0 AND t.effective_from=" + n(release) + ";") == 1,
              "signed terms revision 1, the approved ones, from release day");

        REQUIRE(advance_to(svc, release - 7 * kDay + 60, why));
        CHECK(run_status(c, run) == "booking", "bookings open");
        CHECK(inbox_count(c, "release.bookings_open") == 1, "player told bookings opened");
        CHECK(scalar(c, "SELECT count(*) FROM show_day WHERE run_id=" + n(run) + " AND day>=" + n(release) + " AND day<" + n(release + 7 * kDay) +
                        " AND capacity>0;") == 7,
              "opening week programmed");
        CHECK(scalar(c, "SELECT count(*) FROM programme_week p JOIN exhibition_agreement a ON a.id=p.agreement_id WHERE a.run_id=" + n(run) +
                        " AND p.week_start=" + n(release) + " AND p.screens>0;") > 0,
              "circuits signed for the opening week");
        CHECK(stage_of(c, f.project) == "release_ready", "still release_ready before opening");

        REQUIRE(advance_to(svc, release + 60, why));
        CHECK(run_status(c, run) == "playing", "playing on release day");
        CHECK(stage_of(c, f.project) == "released", "project released");
        CHECK(inbox_count(c, "release.opened") == 1, "player told the film opened");
        CHECK(scalar(c, "SELECT count(*) FROM booking_hour WHERE run_id=" + n(run) + ";") > 0, "hourly CineBook tracking while live");
        CHECK(scalar(c, "SELECT sold FROM show_day WHERE run_id=" + n(run) + " AND day=" + n(release) + ";") > 0, "opening day pre-sold");
        CHECK(scalar(c, "SELECT sum(sold)-sum(cancelled) FROM booking_day WHERE run_id=" + n(run) + ";") ==
                  scalar(c, "SELECT sum(sold) FROM show_day WHERE run_id=" + n(run) + ";"),
              "daily booking log matches tickets held");

        REQUIRE(advance_to(svc, release + 3 * kDay + 60, why));
        CHECK(inbox_count(c, "release.opening_weekend") == 1, "opening weekend report");
        CHECK(run_admissions(c, run, release, release + 3 * kDay) > 0, "opening weekend admissions recognised");

        const std::string cur = text_scalar(c, "SELECT operating_currency FROM company WHERE id=" + n(player_of(svc)) + ";");
        REQUIRE(advance_until(svc, [&] { return run_status(c, run) == "completed"; }, 150, why));
        CHECK(stage_of(c, f.project) == "catalogue", "film moves to the catalogue");
        CHECK(!text_scalar(c, "SELECT verdict FROM release_run WHERE id=" + n(run) + ";").empty(), "verdict recorded");
        CHECK(inbox_count(c, "release.completed") == 1, "player told the run is over");
        const std::int64_t receipts = scalar(c, "SELECT producer_receipts_minor FROM release_run WHERE id=" + n(run) + ";");
        CHECK(receipts > 0, "producer receipts");
        CHECK(scalar(c, "SELECT count(*) FROM settlement s JOIN distribution_contract k ON k.id=s.contract_id WHERE k.run_id=" + n(run) + ";") >= 2,
              "weekly settlements");
        CHECK(scalar(c, "SELECT count(*) FROM show_day WHERE run_id=" + n(run) + " AND settlement_id IS NULL AND sold>0;") == 0, "every sold day settled");
        CHECK(scalar(c, "SELECT count(*) FROM booking_hour WHERE run_id=" + n(run) + ";") == 0, "hourly detail rolled up after two weeks");
        std::int64_t revenue = 0;
        pc::account_balance(c, player_of(svc), cur, pc::kAccountTheatricalRevenue, revenue, nullptr);
        CHECK(-revenue == receipts, "theatrical revenue equals receipts (single-currency release)");
        const std::int64_t days = scalar(c, "SELECT count(*) FROM show_day WHERE run_id=" + n(run) + " AND shows>0;");
        std::printf("       %s: %lld days in cinemas, %lld admissions, receipts %lld vs costs %lld\n",
                    text_scalar(c, "SELECT verdict FROM release_run WHERE id=" + n(run) + ";").c_str(), (long long)days,
                    (long long)scalar(c, "SELECT admissions_total FROM release_market WHERE run_id=" + n(run) + ";"), (long long)receipts,
                    (long long)scalar(c, "SELECT costs_minor FROM release_run WHERE id=" + n(run) + ";"));
        CHECK(days <= ac::kMaxRunWeeks * 7, "run within the maximum length");
        REQUIRE(check_release_invariants(c, why));
        return true;
    }

    bool rl004_frozen_records(std::string& why)
    {
        ac::CareerService svc(fresh_dir("rl004"));
        Fixture f;
        REQUIRE(film_fixture(svc, f, why));
        SqliteConnection& c = svc.writer();
        const std::int64_t m = f.markets.front();
        const std::int64_t release = friday_after(svc, 21);
        const ac::CommandResult r = plan_release(svc, f.project, release, {{m, accepting_distributor(svc, f.project, m)}});
        CHECK(r.ok, "plan: " + r.error);
        REQUIRE(advance_to(svc, release + 15 * kDay, why));
        const std::int64_t run = run_of(c, f.project);
        CHECK(scalar(c, "SELECT count(*) FROM show_day WHERE run_id=" + n(run) + " AND recognized_at IS NOT NULL;") >= 14, "two weeks recognised");
        CHECK(scalar(c, "SELECT count(*) FROM settlement s JOIN distribution_contract k ON k.id=s.contract_id WHERE k.run_id=" + n(run) + ";") >= 1,
              "a settlement exists");
        const std::uint64_t before = fingerprint_of(svc);
        CHECK(!c.execute(("UPDATE show_day SET sold=sold+1,gross_minor=gross_minor+price_minor WHERE run_id=" + n(run) + " AND recognized_at IS NOT NULL;").c_str()),
              "recognised show days cannot be re-sold");
        CHECK(!c.execute(("UPDATE show_day SET admissions=admissions+1 WHERE run_id=" + n(run) + " AND recognized_at IS NOT NULL;").c_str()),
              "recognised admissions are frozen");
        CHECK(!c.execute(("UPDATE show_day SET settlement_id=NULL WHERE run_id=" + n(run) + " AND settlement_id IS NOT NULL;").c_str()),
              "a settled day cannot be unsettled");
        CHECK(!c.execute(("DELETE FROM show_day WHERE run_id=" + n(run) + " AND sold>0;").c_str()), "sold show days cannot be deleted");
        CHECK(!c.execute("UPDATE settlement SET producer_minor=producer_minor+1;"), "settlements are immutable");
        CHECK(!c.execute("DELETE FROM settlement_line;"), "settlement lines cannot be deleted");
        CHECK(!c.execute("UPDATE distribution_terms SET exhibitor_bp=0;"), "signed terms are immutable");
        CHECK(!c.execute("DELETE FROM distribution_terms;"), "signed terms cannot be deleted");
        CHECK(fingerprint_of(svc) == before, "failed tampering changed nothing");
        // Recognition happens exactly once: admissions totals equal the recognised days.
        CHECK(scalar(c, "SELECT admissions_total FROM release_market WHERE run_id=" + n(run) + ";") ==
                  scalar(c, "SELECT sum(admissions) FROM show_day WHERE run_id=" + n(run) + " AND recognized_at IS NOT NULL;"),
              "admissions counted once");
        CHECK(scalar(c, "SELECT count(*) FROM show_day WHERE run_id=" + n(run) + " AND recognized_at IS NOT NULL AND admissions<>sold-sold*200/10000;") == 0,
              "admissions are paid tickets less no-shows");
        CHECK(scalar(c, "SELECT count(*) FROM show_day d JOIN market_exhibition x ON x.market_id=d.market_id WHERE d.run_id=" + n(run) +
                        " AND d.recognized_at IS NOT NULL AND d.tax_minor<>d.gross_minor*x.ticket_tax_bp/10000;") == 0,
              "ticket tax at the market rate");
        REQUIRE(check_release_invariants(c, why));
        return true;
    }

    bool rl005_multi_market_fx(std::string& why)
    {
        ac::CareerService svc(fresh_dir("rl005"));
        Fixture f;
        REQUIRE(film_fixture(svc, f, why, "mid"));
        SqliteConnection& c = svc.writer();
        CHECK(f.markets.size() >= 2, "at least two release markets in the Tiny world");
        CHECK(force_quality(c, f.project, 8000), "a good film travels");
        // Large distributors abroad want more from a middling film in another language; a small one takes it.
        CHECK(c.execute(("UPDATE company SET reputation=3000 WHERE home_market_id<>" + n(f.markets.front()) + " AND id IN(SELECT company_id FROM company_role WHERE role='distributor');").c_str()), "small distributors abroad");
        std::vector<std::pair<std::int64_t, std::int64_t>> plan;
        for (std::int64_t m : f.markets)
        {
            CHECK(force_audience(c, f.project, m, 5000, 6000, state_of(svc).current_minute), "interest");
            const std::int64_t d = accepting_distributor(svc, f.project, m);
            if (d != 0) plan.emplace_back(m, d);
        }
        CHECK(plan.size() >= 2, "partners in two markets");
        const std::int64_t release = friday_after(svc, 21);
        const ac::CommandResult r = plan_release(svc, f.project, release, plan);
        CHECK(r.ok, "plan: " + r.error_code + " " + r.error);
        const std::int64_t run = run_of(c, f.project);
        CHECK(scalar(c, "SELECT count(*) FROM distribution_contract WHERE run_id=" + n(run) + ";") == static_cast<std::int64_t>(plan.size()),
              "one contract per market");
        REQUIRE(advance_until(svc, [&] { return run_status(c, run) == "completed"; }, 170, why));
        const std::string home_cur = text_scalar(c, "SELECT operating_currency FROM company WHERE id=" + n(player_of(svc)) + ";");
        const std::int64_t foreign = scalar(c, "SELECT count(*) FROM settlement s JOIN distribution_contract k ON k.id=s.contract_id WHERE k.run_id=" + n(run) +
                                                   " AND s.currency_code<>'" + home_cur + "';");
        std::printf("       %zu markets; %lld foreign-currency settlements\n", plan.size(), (long long)foreign);
        CHECK(scalar(c, "SELECT count(*) FROM distribution_contract k WHERE k.run_id=" + n(run) +
                        " AND NOT EXISTS(SELECT 1 FROM settlement s WHERE s.contract_id=k.id);") == 0,
              "every contract settled");
        CHECK(foreign > 0, "a foreign market settled in its own currency");
        // Each is converted by the exact fraction it records, and that is the published rate of the day (ADR 0018).
        const std::string abroad = " FROM settlement s JOIN distribution_contract k ON k.id=s.contract_id WHERE k.run_id=" + n(run) + " AND s.currency_code<>s.producer_currency";
        for (std::int64_t i = 0; i < foreign; ++i)
        {
            const std::int64_t id = scalar(c, "SELECT s.id" + abroad + " ORDER BY s.id LIMIT 1 OFFSET " + n(i) + ";");
            auto of = [&](const char* column) { return scalar(c, std::string("SELECT ") + column + " FROM settlement WHERE id=" + n(id) + ";"); };
            const ac::ExchangeQuote recorded{of("fx_numerator"), of("fx_denominator")};
            std::int64_t home = 0;
            CHECK(recorded.convert(of("producer_minor"), home) && home == of("producer_home_minor"), "foreign receipts converted at the recorded rate");
        }
        REQUIRE(exchange_checks::all_at_real_rates(c, why));
        CHECK(scalar(c, "SELECT count(*) FROM journal_entry WHERE business_group='release:" + n(run) + "' AND memo LIKE '%converted at 1 % = %';") > 0, "the books name the rate");
        CHECK(scalar(c, "SELECT count(*) FROM journal_entry e WHERE e.company_id=" + n(player_of(svc)) + " AND e.business_group='release:" + n(run) +
                        "' AND e.currency_code<>'" + home_cur + "';") > 0,
              "foreign receipts booked in the market currency first");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT e.currency_code,sum(l.debit_minor)-sum(l.credit_minor) b FROM journal_line l JOIN journal_entry e ON e.id=l.entry_id "
                        "JOIN account a ON a.id=l.account_id WHERE a.code='1900' AND e.company_id=" + n(player_of(svc)) + " GROUP BY e.currency_code) WHERE "
                        "(currency_code='" + home_cur + "' AND b>0) OR (currency_code<>'" + home_cur + "' AND b<0);") == 0,
              "FX clearing: foreign receipts in, home cash out");
        for (const auto& [m, d] : plan)
        {
            const std::string cur = text_scalar(c, "SELECT currency_code FROM market WHERE id=" + n(m) + ";");
            std::int64_t commission = 0;
            pc::account_balance(c, d, cur, pc::kAccountDistributionRevenue, commission, nullptr);
            CHECK(-commission >= scalar(c, "SELECT COALESCE(sum(s.distributor_minor),0) FROM settlement s JOIN distribution_contract k ON k.id=s.contract_id "
                                           "WHERE k.run_id=" + n(run) + " AND k.distributor_id=" + n(d) + ";"),
                  "each distributor's commission booked in its currency");
        }
        REQUIRE(check_release_invariants(c, why));
        return true;
    }

    bool rl006_hit_and_flop(std::string& why)
    {
        ac::CareerService svc(fresh_dir("rl006"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        std::int64_t hit = 0, flop = 0;
        REQUIRE(make_two_films(svc, hit, flop, why));
        const std::int64_t m = release_markets(svc).front();
        const std::int64_t now = state_of(svc).current_minute;
        CHECK(force_quality(c, hit, 9200) && force_audience(c, hit, m, 6000, 7000, now), "loved and awaited");
        CHECK(force_quality(c, flop, 1500) && force_audience(c, flop, m, 6000, 7000, now), "just as awaited, but poor");
        // Two weeks apart so they do not compete head to head.
        const std::int64_t r1 = friday_after(svc, 21), r2 = r1 + 14 * kDay;
        CHECK(plan_release(svc, hit, r1, {{m, accepting_distributor(svc, hit, m)}}).ok, "plan hit");
        CHECK(plan_release(svc, flop, r2, {{m, accepting_distributor(svc, flop, m)}}).ok, "plan flop");
        const std::int64_t run_hit = run_of(c, hit), run_flop = run_of(c, flop);
        REQUIRE(advance_until(svc, [&] { return run_status(c, run_hit) == "completed" && run_status(c, run_flop) == "completed"; }, 200, why));
        const std::int64_t rec_hit = scalar(c, "SELECT producer_receipts_minor FROM release_run WHERE id=" + n(run_hit) + ";");
        const std::int64_t rec_flop = scalar(c, "SELECT producer_receipts_minor FROM release_run WHERE id=" + n(run_flop) + ";");
        const std::int64_t wom_hit = scalar(c, "SELECT wom FROM release_market WHERE run_id=" + n(run_hit) + ";");
        const std::int64_t wom_flop = scalar(c, "SELECT wom FROM release_market WHERE run_id=" + n(run_flop) + ";");
        const std::int64_t days_hit = scalar(c, "SELECT count(*) FROM show_day WHERE run_id=" + n(run_hit) + " AND shows>0;");
        const std::int64_t days_flop = scalar(c, "SELECT count(*) FROM show_day WHERE run_id=" + n(run_flop) + " AND shows>0;");
        const std::int64_t w1_hit = run_admissions(c, run_hit, r1, r1 + 7 * kDay), w3_hit = run_admissions(c, run_hit, r1 + 14 * kDay, r1 + 21 * kDay);
        const std::int64_t w1_flop = run_admissions(c, run_flop, r2, r2 + 7 * kDay), w3_flop = run_admissions(c, run_flop, r2 + 14 * kDay, r2 + 21 * kDay);
        const std::int64_t hold_hit = w1_hit > 0 ? w3_hit * 100 / w1_hit : 0, hold_flop = w1_flop > 0 ? w3_flop * 100 / w1_flop : 0;
        std::printf("       hit: %s receipts %lld wom %lld, %lld days, wk3/wk1 %lld%%; flop: %s receipts %lld wom %lld, %lld days, wk3/wk1 %lld%%\n",
                    text_scalar(c, "SELECT verdict FROM release_run WHERE id=" + n(run_hit) + ";").c_str(), (long long)rec_hit, (long long)wom_hit,
                    (long long)days_hit, (long long)hold_hit, text_scalar(c, "SELECT verdict FROM release_run WHERE id=" + n(run_flop) + ";").c_str(),
                    (long long)rec_flop, (long long)wom_flop, (long long)days_flop, (long long)hold_flop);
        CHECK(rec_hit > rec_flop * 2, "the loved film earns well over twice the poor one");
        CHECK(wom_hit > wom_flop + 3000, "word of mouth follows quality");
        CHECK(days_hit > days_flop, "the hit stays in cinemas longer");
        CHECK(hold_flop < hold_hit, "the poor film falls faster");
        REQUIRE(check_release_invariants(c, why));
        return true;
    }

    bool rl007_sleeper(std::string& why)
    {
        ac::CareerService svc(fresh_dir("rl007"));
        Fixture f;
        REQUIRE(film_fixture(svc, f, why));
        SqliteConnection& c = svc.writer();
        const std::int64_t m = f.markets.front();
        CHECK(force_quality(c, f.project, 9600) && force_audience(c, f.project, m, 0, 1500, state_of(svc).current_minute), "unknown but wonderful");
        CHECK(c.execute("UPDATE company SET reputation=0 WHERE id IN(SELECT company_id FROM company_role WHERE role='distributor');"), "a small distributor's push");
        const std::int64_t release = friday_after(svc, 21);
        CHECK(plan_release(svc, f.project, release, {{m, accepting_distributor(svc, f.project, m)}}).ok, "plan");
        const std::int64_t run = run_of(c, f.project);
        REQUIRE(advance_to(svc, release + kDay + 60, why));
        const std::int64_t opening_awareness = scalar(c, "SELECT awareness FROM release_market WHERE run_id=" + n(run) + ";");
        REQUIRE(advance_to(svc, release + 29 * kDay, why));
        std::vector<std::int64_t> weeks;
        for (int w = 0; w < 4; ++w) weeks.push_back(run_admissions(c, run, release + w * 7 * kDay, release + (w + 1) * 7 * kDay));
        const std::int64_t awareness = scalar(c, "SELECT awareness FROM release_market WHERE run_id=" + n(run) + ";");
        std::printf("       sleeper weekly admissions: %lld, %lld, %lld, %lld; awareness %lld -> %lld\n", (long long)weeks[0], (long long)weeks[1],
                    (long long)weeks[2], (long long)weeks[3], (long long)opening_awareness, (long long)awareness);
        CHECK(weeks[1] >= weeks[0] * 9 / 10, "word of mouth holds the second week up");
        // The people who saw it are counted against the whole population, here 1.46 billion.
        CHECK(awareness > opening_awareness + 300, "delighted audiences spread the word");
        REQUIRE(check_release_invariants(c, why));
        return true;
    }

    bool rl008_clash(std::string& why)
    {
        // Two copies of one career: film A opens alone in one, against film B in the other.
        const fs::path root_a = fresh_dir("rl008a"), root_b = fresh_dir("rl008b");
        std::string uuid;
        std::int64_t film_a = 0, film_b = 0, m = 0, release = 0, d_a = 0, d_b = 0;
        {
            ac::CareerService svc(root_a);
            REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
            SqliteConnection& c = svc.writer();
            REQUIRE(make_two_films(svc, film_a, film_b, why));
            m = release_markets(svc).front();
            const std::int64_t now = state_of(svc).current_minute;
            CHECK(force_quality(c, film_a, 7000) && force_audience(c, film_a, m, 6000, 7000, now), "film A");
            CHECK(force_quality(c, film_b, 8000) && force_audience(c, film_b, m, 7000, 8000, now), "film B");
            d_a = accepting_distributor(svc, film_a, m);
            d_b = accepting_distributor(svc, film_b, m);
            release = friday_after(svc, 21);
            uuid = svc.open_uuid();
            std::string e;
            CHECK(svc.export_career(plat::utf8_from_path(root_a / "copy.sqlite3"), &e), "export: " + e);
        }
        ac::CareerService solo(root_a);
        std::string e;
        CHECK(solo.open_career(uuid, &e), "open solo: " + e);
        ac::CareerService clash(root_b);
        const ac::ImportResult imp = clash.import_career(plat::utf8_from_path(root_a / "copy.sqlite3"), false);
        CHECK(imp.ok, "import: " + imp.error);
        CHECK(clash.open_career(imp.uuid, &e), "open clash: " + e);
        CHECK(plan_release(solo, film_a, release, {{m, d_a}}).ok, "solo plan");
        CHECK(plan_release(clash, film_a, release, {{m, d_a}}).ok, "clash plan A");
        CHECK(plan_release(clash, film_b, release, {{m, d_b}}).ok, "clash plan B");
        REQUIRE(advance_to(solo, release + 15 * kDay, why));
        REQUIRE(advance_to(clash, release + 15 * kDay, why));
        const std::int64_t alone = run_admissions(solo.writer(), run_of(solo.writer(), film_a), release, release + 14 * kDay);
        const std::int64_t contested = run_admissions(clash.writer(), run_of(clash.writer(), film_a), release, release + 14 * kDay);
        const std::int64_t rival = run_admissions(clash.writer(), run_of(clash.writer(), film_b), release, release + 14 * kDay);
        std::printf("       film A alone %lld vs against film B %lld (B: %lld)\n", (long long)alone, (long long)contested, (long long)rival);
        CHECK(contested < alone, "a same-day rival takes audiences away");
        CHECK(contested > alone / 4, "but does not wipe the film out");
        REQUIRE(check_release_invariants(clash.writer(), why));
        return true;
    }

    bool rl009_refunds_and_withdrawal(std::string& why)
    {
        ac::CareerService svc(fresh_dir("rl009"));
        Fixture f;
        REQUIRE(film_fixture(svc, f, why));
        SqliteConnection& c = svc.writer();
        const std::int64_t m = f.markets.front();
        const std::int64_t d = accepting_distributor(svc, f.project, m);
        const std::int64_t release = friday_after(svc, 21);
        CHECK(plan_release(svc, f.project, release, {{m, d}}).ok, "plan");
        const std::int64_t first = run_of(c, f.project);
        const ac::CommandResult w = studio(svc, ac::StudioAction::CancelRelease, project_args(f.project));
        CHECK(w.ok, "withdraw a planned release: " + w.error);
        CHECK(run_status(c, first) == "cancelled", "run cancelled");
        CHECK(stage_of(c, f.project) == "release_ready", "film still release_ready");
        CHECK(scalar(c, "SELECT count(*) FROM show_day WHERE run_id=" + n(first) + ";") == 0, "nothing was programmed");
        const std::int64_t second_release = release + 7 * kDay;
        CHECK(plan_release(svc, f.project, second_release, {{m, d}}).ok, "re-plan a week later");
        const std::int64_t run = run_of(c, f.project);
        CHECK(run != first, "a new run");
        REQUIRE(advance_to(svc, second_release - 7 * kDay + 60, why));
        const ac::CommandResult late = studio(svc, ac::StudioAction::CancelRelease, project_args(f.project));
        CHECK(!late.ok && late.error_code == "invalid_stage", "cannot withdraw once bookings opened");
        REQUIRE(advance_to(svc, second_release + 10 * kDay, why));
        CHECK(scalar(c, "SELECT sum(cancelled) FROM show_day WHERE run_id=" + n(run) + ";") > 0, "some bookings cancelled");
        CHECK(scalar(c, "SELECT sum(refunded_minor) FROM show_day WHERE run_id=" + n(run) + ";") ==
                  scalar(c, "SELECT sum(cancelled*price_minor) FROM show_day WHERE run_id=" + n(run) + ";"),
              "every cancellation refunded at its price");
        CHECK(scalar(c, "SELECT sum(refunded_minor) FROM booking_day WHERE run_id=" + n(run) + ";") ==
                  scalar(c, "SELECT sum(refunded_minor) FROM show_day WHERE run_id=" + n(run) + ";"),
              "refunds logged by booking day");
        REQUIRE(check_release_invariants(c, why));
        return true;
    }

    bool rl010_capacity(std::string& why)
    {
        ac::CareerService svc(fresh_dir("rl010"));
        Fixture f;
        REQUIRE(film_fixture(svc, f, why));
        SqliteConnection& c = svc.writer();
        const std::int64_t m = f.markets.front();
        CHECK(force_quality(c, f.project, 9800) && force_audience(c, f.project, m, 10000, 10000, state_of(svc).current_minute), "a phenomenon");
        // A market with very few seats: demand outruns capacity.
        CHECK(c.execute(("UPDATE cinema_circuit SET screens=venues,avg_seats=110 WHERE market_id=" + n(m) + ";").c_str()), "few screens");
        const std::int64_t release = friday_after(svc, 21);
        CHECK(plan_release(svc, f.project, release, {{m, accepting_distributor(svc, f.project, m)}}).ok, "plan");
        const std::int64_t run = run_of(c, f.project);
        REQUIRE(advance_to(svc, release + 10 * kDay, why));
        const std::int64_t full = scalar(c, "SELECT count(*) FROM show_day WHERE run_id=" + n(run) + " AND sold=capacity AND capacity>0;");
        std::printf("       sold-out days %lld; peak demand %lld vs capacity %lld\n", (long long)full,
                    (long long)scalar(c, "SELECT max(demand) FROM show_day WHERE run_id=" + n(run) + ";"),
                    (long long)scalar(c, "SELECT max(capacity) FROM show_day WHERE run_id=" + n(run) + ";"));
        CHECK(full > 0, "demand above capacity sells out");
        CHECK(scalar(c, "SELECT count(*) FROM show_day WHERE run_id=" + n(run) + " AND sold=capacity AND capacity>0 AND sold_out_shows<>shows;") == 0,
              "sold-out days report every show full");
        CHECK(scalar(c, "SELECT count(*) FROM show_day WHERE sold>capacity;") == 0, "never oversold");
        REQUIRE(check_release_invariants(c, why));
        return true;
    }

    bool rl011_amendment(std::string& why)
    {
        ac::CareerService svc(fresh_dir("rl011"));
        Fixture f;
        REQUIRE(film_fixture(svc, f, why));
        SqliteConnection& c = svc.writer();
        const std::int64_t m = f.markets.front();
        CHECK(force_quality(c, f.project, 7500) && force_audience(c, f.project, m, 5000, 6000, state_of(svc).current_minute), "a solid film");
        const std::int64_t release = friday_after(svc, 21);
        CHECK(plan_release(svc, f.project, release, {{m, accepting_distributor(svc, f.project, m)}}).ok, "plan");
        const std::int64_t run = run_of(c, f.project);
        const std::int64_t contract = scalar(c, "SELECT id FROM distribution_contract WHERE run_id=" + n(run) + ";");
        REQUIRE(advance_to(svc, release + 8 * kDay + 60, why)); // past the first Thursday settlement
        CHECK(scalar(c, "SELECT count(*) FROM settlement WHERE contract_id=" + n(contract) + ";") >= 1, "first settlement done");
        const std::int64_t now = state_of(svc).current_minute;
        std::int64_t terms = 0;
        std::string e;
        CHECK(!ac::amend_distribution_terms(c, contract, cal::start_of_day(now) - kDay, "test_fixed_40_10_50", true, 4000, 1000, now, terms, &e),
              "a past effective date is refused");
        CHECK(!ac::amend_distribution_terms(c, contract, release, "test_fixed_40_10_50", true, 4000, 1000, now, terms, &e),
              "settled days cannot be re-priced");
        CHECK(!ac::amend_distribution_terms(c, contract, cal::start_of_day(now) + 3 * kDay, "test_bad", true, 6000, 5000, now, terms, &e),
              "shares above net receipts refused");
        const std::int64_t from = cal::start_of_day(now) + 3 * kDay;
        CHECK(ac::amend_distribution_terms(c, contract, from, "test_fixed_40_10_50", true, 4000, 1000, now, terms, &e), "prospective amendment: " + e);
        CHECK(scalar(c, "SELECT revision FROM distribution_terms WHERE id=" + n(terms) + ";") == 2, "revision 2");
        const std::int64_t settled_before = scalar(c, "SELECT count(*) FROM settlement WHERE contract_id=" + n(contract) + ";");
        REQUIRE(advance_to(svc, from + 14 * kDay, why));
        CHECK(scalar(c, "SELECT count(*) FROM settlement WHERE contract_id=" + n(contract) + " AND period_from<" + n(from) + " AND terms_id=" + n(terms) + ";") == 0,
              "days before the amendment keep the original terms");
        CHECK(scalar(c, "SELECT count(*) FROM settlement WHERE contract_id=" + n(contract) + " AND period_from>=" + n(from) + " AND terms_id<>" + n(terms) + ";") == 0,
              "days from the amendment use the new terms");
        CHECK(scalar(c, "SELECT count(*) FROM settlement WHERE contract_id=" + n(contract) + " AND terms_id=" + n(terms) + ";") > 0, "new terms applied");
        CHECK(scalar(c, "SELECT count(*) FROM settlement WHERE terms_id=" + n(terms) + " AND exhibitor_minor<>net_minor*4000/10000;") == 0,
              "new exhibitor share applied");
        CHECK(scalar(c, "SELECT count(*) FROM settlement WHERE contract_id=" + n(contract) + ";") > settled_before, "settlement continued");
        REQUIRE(check_release_invariants(c, why));
        return true;
    }

    bool rl012_determinism(std::string& why)
    {
        // Same career, same commands: daily steps, one jump, and a jump interrupted by close/reopen end identically.
        std::vector<std::uint64_t> prints;
        for (int variant = 0; variant < 3; ++variant)
        {
            const fs::path root = fresh_dir("rl012_" + n(variant));
            std::string uuid;
            std::int64_t target = 0;
            {
                ac::CareerService svc(root);
                Fixture f;
                REQUIRE(film_fixture(svc, f, why));
                const std::int64_t m = f.markets.front();
                const std::int64_t release = friday_after(svc, 21);
                CHECK(plan_release(svc, f.project, release, {{m, accepting_distributor(svc, f.project, m)}}).ok, "plan");
                target = release + 40 * kDay;
                uuid = svc.open_uuid();
                if (variant == 0)
                {
                    while (state_of(svc).current_minute < target) REQUIRE(advance_to(svc, std::min(target, state_of(svc).current_minute + kDay), why));
                }
                else if (variant == 1)
                {
                    REQUIRE(advance_to(svc, target, why));
                }
                else
                {
                    REQUIRE(advance_to(svc, release + 2 * kDay + 600, why)); // mid opening weekend
                }
                if (variant != 2) prints.push_back(fingerprint_of(svc));
            }
            if (variant == 2)
            {
                ac::CareerService svc(root);
                std::string e;
                CHECK(svc.open_career(uuid, &e), "reopen: " + e);
                REQUIRE(advance_to(svc, target, why));
                prints.push_back(fingerprint_of(svc));
            }
        }
        CHECK(prints[0] != 0ULL && prints[0] == prints[1], "daily steps and one jump end in the same world");
        CHECK(prints[0] == prints[2], "save, close and reopen mid-release changes nothing");
        return true;
    }

    bool rl013_wide_arithmetic(std::string& why)
    {
        std::int64_t out = 0;
        CHECK(core::math::mul_div_floor(1000000000000LL, 1000000000000LL, 10000000LL, out) && out == 100000000000000000LL, "1e12*1e12/1e7");
        CHECK(core::math::mul_div_floor(9223372036854775807LL, 9223372036854775807LL, 9223372036854775807LL, out) && out == 9223372036854775807LL,
              "max*max/max");
        CHECK(core::math::mul_div_floor(9223372036854775807LL, 3LL, 4LL, out) && out == 6917529027641081855LL, "max*3/4");
        CHECK(core::math::mul_div_floor(123456789012LL, 987654321098LL, 1000003LL, out) && out == 121932265339789866LL, "odd divisor");
        CHECK(core::math::mul_mod(123456789012LL, 987654321098LL, 1000003LL) == 805578LL, "exact remainder");
        CHECK(!core::math::mul_div_floor(9223372036854775807LL, 2LL, 1LL, out), "overflow reported");
        CHECK(!core::math::mul_div_floor(-1, 2, 3, out), "negative input refused");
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

    std::string text_of(const pc::QueryRow& row, const std::string& name)
    {
        const pc::QueryValue* v = field(row, name);
        return v != nullptr && v->kind == pc::QueryValue::Kind::Text ? v->s : std::string();
    }

    bool rl023_coming_films(std::string& why)
    {
        ac::CareerService svc(fresh_dir("rl023"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t mine = create_project(svc, "Paper Harbour", "drama", "low", why);
        CHECK(mine > 0, why);
        auto page = [&](const std::string& kind, const std::string& role = std::string(), std::int64_t entity = 0, std::int64_t market = 0, const std::string& text = std::string()) {
            pc::PageRequest req;
            req.kind = kind;
            req.limit = 500;
            req.role = role;
            req.entity_id = entity;
            req.market_id = market;
            req.text = text;
            return pc::query_page(c, req);
        };
        auto number = [&](const pc::QueryRow& row, const std::string& name) -> std::int64_t {
            const pc::QueryValue* v = field(row, name);
            return v == nullptr ? -2 : (v->kind == pc::QueryValue::Kind::Int ? v->i : -1); // -1: empty, -2: no such column
        };
        pc::QueryPage p = page("projects", "unopened");
        CHECK(p.ok && p.rows.size() == 1U && number(p.rows[0], "finishes_at") == -1 && number(p.rows[0], "opens_at") == -1, "a film in development has neither a last day nor an opening: " + p.error);
        REQUIRE(staff_core(svc, mine, free_person(c, "director", 0), free_person(c, "writer", 0), free_person(c, "actor", 0), why));
        for (int week = 0; week < 60 && stage_of(c, mine) != "shooting"; ++week) (void)produce(svc, mine, why, 7);
        why.clear();
        p = page("projects", "unopened", mine);
        CHECK(p.rows.size() == 1U && text_of(p.rows[0], "stage") == "shooting" && number(p.rows[0], "finishes_at") > state_of(svc).current_minute && number(p.rows[0], "opens_at") == -1, "a film on set knows about when it is finished");
        const std::int64_t expected = number(p.rows[0], "finishes_at");
        const std::string running = " WHERE project_id=" + n(mine) + " AND state='active';";
        CHECK(c.execute(("UPDATE production_task SET planned_end=planned_end+" + n(20 * kDay) + running).c_str()), "a delay of twenty days");
        CHECK(number(page("projects", "unopened", mine).rows.at(0), "finishes_at") == expected + 20 * kDay, "moves the day it is finished");
        CHECK(c.execute(("UPDATE production_task SET planned_end=planned_end-" + n(20 * kDay) + running).c_str()), "without the delay");
        REQUIRE(produce(svc, mine, why));
        CHECK(state_of(svc).current_minute >= expected - kDay && state_of(svc).current_minute < expected + 90 * kDay && number(page("projects", "unopened", mine).rows.at(0), "finishes_at") == -1, "and is not finished before that");
        CHECK(stage_of(c, mine) == "release_ready", "finished: " + stage_of(c, mine));
        std::int64_t movie = scalar(c, "SELECT id FROM movie WHERE project_id=" + n(mine) + ";");
        p = page("movie_profile", "", movie);
        CHECK(p.ok && p.rows.size() == 1U && number(p.rows[0], "opens_at") == -1 && number(p.rows[0], "streams_at") == -1, "finished, no day yet: " + p.error);
        CHECK(page("coming_films").ok && page("coming_films", "mine").rows.empty(), "nothing of ours is coming");

        const std::vector<std::int64_t> markets = release_markets(svc);
        CHECK(markets.size() >= 2U, "two countries");
        std::vector<std::pair<std::int64_t, std::int64_t>> where; // country, distributor
        for (const std::int64_t m : markets)
        {
            const std::int64_t d = accepting_distributor(svc, mine, m);
            if (d > 0 && where.size() < 2U) where.push_back({m, d});
        }
        CHECK(!where.empty(), "somebody distributes it");
        const std::int64_t day = friday_after(svc, 21);
        const ac::CommandResult planned = plan_release(svc, mine, day, where);
        CHECK(planned.ok, "plan: " + planned.error);
        const std::int64_t run = run_of(c, mine);
        const auto count = static_cast<std::int64_t>(where.size());

        // Every page that shows the film says the same day.
        p = page("projects", "unopened", mine);
        CHECK(p.rows.size() == 1U && number(p.rows[0], "opens_at") == day && number(p.rows[0], "opens_run_id") == run && text_of(p.rows[0], "opens_kind") == "original" && number(p.rows[0], "opens_countries") == count &&
                  number(p.rows[0], "opens_booking_at") == day - 7 * kDay && number(p.rows[0], "streams_at") == -1,
              "the production knows its day");
        CHECK(page("projects", "active").rows.empty(), "a finished film is no work in progress");
        p = page("movie_profile", "", movie);
        CHECK(p.rows.size() == 1U && number(p.rows[0], "opens_at") == day && number(p.rows[0], "opens_countries") == count && text_of(p.rows[0], "opens_kind") == "original", "so does the film's profile");
        p = page("coming_films", "mine");
        CHECK(p.ok && p.rows.size() == 1U, "and the release calendar: " + p.error);
        const pc::QueryRow row = p.rows[0];
        CHECK(number(row, "opens_at") == day && number(row, "run_id") == run && number(row, "movie_id") == movie && number(row, "project_id") == mine && number(row, "countries") == count && number(row, "is_mine") == 1 &&
                  text_of(row, "title") == "Paper Harbour" && text_of(row, "run_kind") == "original" && text_of(row, "status") == "planned" && text_of(row, "first_country") != "",
              "with everything a card shows");
        CHECK(field(row, "distributor_name")->kind == pc::QueryValue::Kind::Null, "a distributor belongs to one country");
        p = page("coming_films", "", 0, where[0].first);
        CHECK(p.rows.size() == 1U && text_of(p.rows[0], "distributor_name") != "", "one country names it");
        CHECK(page("coming_films", "rivals", 0, where[0].first).rows.empty() && page("coming_films", "", 0, 0, "Harbour").rows.size() == 1U && page("coming_films", "", 0, 0, "Mountain").rows.empty(), "the filters");
        for (const std::int64_t m : markets)
        {
            const bool there = std::any_of(where.begin(), where.end(), [&](const std::pair<std::int64_t, std::int64_t>& x) { return x.first == m; });
            CHECK(page("coming_films", "mine", 0, m).rows.empty() != there, "only the countries it opens in");
        }

        // The Fridays of the year ahead: each once, in order, and ours stands on the right one.
        auto friday = [&](std::int64_t at, std::int64_t market = 0) {
            const pc::QueryPage weeks = page("coming_fridays", "", 0, market);
            for (const pc::QueryRow& r : weeks.rows)
            {
                if (number(r, "opens_at") == at) return r;
            }
            return pc::QueryRow{};
        };
        p = page("coming_fridays");
        CHECK(p.ok && p.rows.size() == 52U, "a year of Fridays: " + p.error);
        std::int64_t next = cal::start_of_day(state_of(svc).current_minute) + kDay;
        while (cal::weekday_from_minute(next) != ac::kWeekdayFriday) next += kDay;
        for (std::size_t i = 0; i < p.rows.size(); ++i)
        {
            const std::int64_t at = number(p.rows[i], "opens_at");
            CHECK(at == next + static_cast<std::int64_t>(i) * 7 * kDay, "every Friday from the next one on");
            CHECK(number(p.rows[i], "films") == scalar(c, "SELECT count(*) FROM release_run WHERE status IN('planned','booking') AND release_at=" + n(at) + ";"), "with the number of its films");
        }
        const pc::QueryRow chosen = friday(day);
        CHECK(number(chosen, "my_films") == 1 && number(chosen, "new_films") >= 1 && text_of(chosen, "titles").rfind("Paper Harbour", 0) == 0 && text_of(chosen, "genres").find("Drama") != std::string::npos, "ours is named first");
        for (const std::int64_t m : markets)
        {
            const bool there = std::any_of(where.begin(), where.end(), [&](const std::pair<std::int64_t, std::int64_t>& x) { return x.first == m; });
            CHECK((number(friday(day, m), "my_films") == 1) == there, "the Fridays of one country");
        }

        // A withdrawn release is no day; a new plan is the new day, once.
        CHECK(studio(svc, ac::StudioAction::CancelRelease, project_args(mine)).ok, "withdraw");
        CHECK(page("coming_films", "mine").rows.empty() && number(page("projects", "unopened", mine).rows.at(0), "opens_at") == -1 && number(page("movie_profile", "", movie).rows.at(0), "opens_at") == -1, "no day any more");
        CHECK(number(friday(day), "my_films") == 0 && text_of(friday(day), "titles").find("Paper Harbour") == std::string::npos, "and its Friday is free again");
        CHECK(plan_release(svc, mine, day + 7 * kDay, where).ok, "a week later");
        CHECK(page("coming_films", "mine").rows.size() == 1U && number(page("coming_films", "mine").rows[0], "opens_at") == day + 7 * kDay && number(page("movie_profile", "", movie).rows.at(0), "opens_at") == day + 7 * kDay, "the new day");
        REQUIRE(advance_to(svc, day + 2 * kDay, why));
        p = page("coming_films", "mine");
        CHECK(p.rows.size() == 1U && text_of(p.rows[0], "status") == "booking", "still coming while CineBook sells");
        REQUIRE(advance_to(svc, day + 8 * kDay, why));
        CHECK(page("coming_films", "mine").rows.empty() && page("projects", "unopened").rows.empty() && number(page("movie_profile", "", movie).rows.at(0), "opens_at") == -1, "a film in cinemas is no longer coming");

        // Rivals say their day about four weeks before: the list shows every one of them, soonest first, and nothing that is private.
        std::size_t rivals = 0;
        for (int i = 0; i < 26 && rivals < 2U; ++i)
        {
            REQUIRE(advance_to(svc, state_of(svc).current_minute + 14 * kDay, why));
            p = page("coming_films", "rivals");
            rivals = p.rows.size();
        }
        CHECK(rivals >= 1U, "a rival's film is coming within a year");
        CHECK(static_cast<std::int64_t>(rivals) == scalar(c, "SELECT count(*) FROM release_run o JOIN company co ON co.id=o.producer_id WHERE o.status IN('planned','booking') AND co.is_player=0;") +
                                                      scalar(c, "SELECT count(*) FROM rights_grant g JOIN company co ON co.id=g.grantor_id WHERE g.state='signed' AND co.is_player=0 AND g.starts_at>(SELECT current_minute FROM career WHERE id=1) AND NOT EXISTS(SELECT 1 "
                                                                "FROM release_run o WHERE o.movie_id=g.movie_id AND o.status<>'cancelled') AND NOT EXISTS(SELECT 1 FROM historical_release h WHERE h.movie_id=g.movie_id);"),
              "all of them: " + n(static_cast<std::int64_t>(rivals)));
        for (std::size_t i = 0; i < p.rows.size(); ++i)
        {
            CHECK(number(p.rows[i], "opens_at") > state_of(svc).current_minute && number(p.rows[i], "is_mine") == 0 && number(p.rows[i], "countries") >= 1 && (i == 0 || number(p.rows[i], "opens_at") >= number(p.rows[i - 1], "opens_at")), "in order of their day");
            for (const auto& [k, v] : p.rows[i])
            {
                for (const char* f : {"quality", "overall", "wom", "satisfaction", "hidden", "craft", "minor", "awareness", "anticipation", "interest"}) CHECK(k.find(f) == std::string::npos, "coming_films exposes " + k);
            }
        }
        p = page("industry_projects");
        for (const pc::QueryRow& r : p.rows)
        {
            const std::int64_t at = scalar(c, "SELECT COALESCE((SELECT release_at FROM release_run WHERE project_id=" + n(number(r, "id")) + " AND status IN('planned','booking')),-1);");
            CHECK(number(r, "opens_at") == at, "the list of rival films knows the same days");
        }
        // Those without a day, whether finished or being edited, and nobody else.
        const pc::QueryPage undated = page("industry_projects", "undated");
        std::size_t without = 0;
        for (const pc::QueryRow& r : p.rows) without += (text_of(r, "stage") == "release_ready" || text_of(r, "stage") == "postproduction") && number(r, "opens_at") == -1 && number(r, "streams_at") == -1 ? 1U : 0U;
        CHECK(undated.ok && undated.rows.size() == without, "films without a day: " + n(static_cast<std::int64_t>(undated.rows.size())) + " of " + n(static_cast<std::int64_t>(without)) + " " + undated.error);
        for (const pc::QueryRow& r : undated.rows) CHECK(number(r, "opens_at") == -1 && number(r, "streams_at") == -1 && (text_of(r, "stage") == "release_ready" || text_of(r, "stage") == "postproduction"), "none of them has one");
        return true;
    }

    bool rl014_read_models(std::string& why)
    {
        ac::CareerService svc(fresh_dir("rl014"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        std::int64_t mine = 0, rival = 0;
        REQUIRE(make_two_films(svc, mine, rival, why));
        // Hand the second film to an NPC studio so the world has a rival release (test fixture).
        const std::int64_t npc = scalar(c, "SELECT c.id FROM company c JOIN company_role r ON r.company_id=c.id AND r.role='studio' WHERE c.is_player=0 ORDER BY c.id LIMIT 1;");
        CHECK(c.execute(("UPDATE project SET lead_company_id=" + n(npc) + " WHERE id=" + n(rival) + ";").c_str()), "transfer rival film");
        const std::int64_t m = release_markets(svc).front();
        const std::int64_t release = friday_after(svc, 21);
        CHECK(plan_release(svc, mine, release, {{m, accepting_distributor(svc, mine, m)}}).ok, "plan mine");
        ac::StudioArgs a;
        a.project_id = rival;
        a.release_at = release;
        a.assignments = {{m, accepting_distributor(svc, rival, m)}};
        const ac::OpResult rr = svc.apply_studio_as(npc, ac::StudioAction::PlanRelease, a);
        CHECK(rr.ok, "NPC plans its release through the same path: " + rr.code + " " + rr.message);
        REQUIRE(advance_to(svc, release - 2 * kDay, why));
        const std::int64_t run_mine = run_of(c, mine), run_rival = run_of(c, rival);

        auto page = [&](const std::string& kind, std::int64_t entity = 0, std::int64_t market = 0, const std::string& role = std::string()) {
            pc::PageRequest req;
            req.kind = kind;
            req.limit = 500;
            req.entity_id = entity;
            req.market_id = market;
            req.role = role;
            return pc::query_page(c, req);
        };
        const char* forbidden[] = {"quality", "overall", "wom", "satisfaction", "hidden", "craft"};
        auto clean = [&](const pc::QueryPage& p, const std::string& kind) -> bool {
            CHECK(p.ok, kind + ": " + p.error);
            for (const pc::QueryRow& row : p.rows)
            {
                for (const auto& [k, v] : row)
                {
                    for (const char* f : forbidden) CHECK(k.find(f) == std::string::npos, kind + " exposes " + k);
                }
            }
            return true;
        };
        // CineBook while bookings are open.
        const pc::QueryPage cine = page("cinebook", run_mine);
        REQUIRE(clean(cine, "cinebook"));
        CHECK(cine.rows.size() >= 7U, "CineBook lists the opening week");
        const pc::QueryPage hourly = page("cinebook_hourly", run_mine);
        REQUIRE(clean(hourly, "cinebook_hourly"));
        CHECK(!hourly.rows.empty(), "hourly bookings while live");
        const pc::QueryPage cal_page = page("release_calendar", 0, m);
        REQUIRE(clean(cal_page, "release_calendar"));
        CHECK(cal_page.rows.size() >= 2U, "both releases on the calendar");

        REQUIRE(advance_to(svc, release + 9 * kDay, why)); // past the first Thursday settlement
        const pc::QueryPage runs = page("releases");
        REQUIRE(clean(runs, "releases"));
        CHECK(runs.rows.size() >= 2U, "both runs listed");
        for (const pc::QueryRow& row : runs.rows)
        {
            const bool is_mine = field(row, "is_mine")->i == 1;
            for (const char* priv : {"receipts_minor", "costs_minor", "verdict"})
            {
                const pc::QueryValue* v = field(row, priv);
                CHECK(v != nullptr, std::string("column ") + priv);
                if (!is_mine) CHECK(v->kind == pc::QueryValue::Kind::Null, std::string("rival ") + priv + " hidden");
            }
        }
        const pc::QueryPage mine_markets = page("release_markets", run_mine);
        REQUIRE(clean(mine_markets, "release_markets"));
        CHECK(mine_markets.rows.size() == 1U && field(mine_markets.rows[0], "awareness")->kind == pc::QueryValue::Kind::Int, "own interest shown");
        CHECK(field(mine_markets.rows[0], "exhibitor_bp")->i == 4'500 && field(mine_markets.rows[0], "distributor_bp")->i == 500, "own terms: 45 percent for cinemas, 5 for the distributor");
        CHECK(field(mine_markets.rows[0], "audience_score")->kind == pc::QueryValue::Kind::Int, "audience score after release");
        const pc::QueryPage rival_markets = page("release_markets", run_rival);
        REQUIRE(clean(rival_markets, "release_markets"));
        for (const char* priv : {"awareness", "anticipation", "exhibitor_bp", "distributor_bp"})
        {
            CHECK(field(rival_markets.rows[0], priv)->kind == pc::QueryValue::Kind::Null, std::string("rival ") + priv + " hidden");
        }
        const pc::QueryPage daily = page("box_office_daily", run_rival, 0, "final");
        REQUIRE(clean(daily, "box_office_daily"));
        CHECK(daily.rows.size() >= 7U, "rival daily box office is public");
        const pc::QueryPage chart = page("box_office_chart", 0, m);
        REQUIRE(clean(chart, "box_office_chart"));
        CHECK(chart.rows.size() >= 2U, "weekly chart ranks both films");
        CHECK(field(chart.rows[0], "week_gross_minor")->i >= field(chart.rows[1], "week_gross_minor")->i, "chart sorted by weekly gross");
        const pc::QueryPage settle = page("settlements");
        REQUIRE(clean(settle, "settlements"));
        CHECK(!settle.rows.empty(), "own settlements listed");
        for (const pc::QueryRow& row : settle.rows)
        {
            CHECK(field(row, "run_id")->i == run_mine, "only the player's settlements");
            const std::int64_t net = field(row, "net_minor")->i;
            CHECK(std::llabs(field(row, "exhibitor_minor")->i - net * 45 / 100) <= 1 && std::llabs(field(row, "distributor_minor")->i - net * 5 / 100) <= 1, "45 percent for cinemas, 5 for the distributor, the rest for the studio");
        }
        for (const std::string kind : {"circuits", "distributors"}) REQUIRE(clean(page(kind, 0, m), kind));
        CHECK(!page("circuits", 0, m).rows.empty() && !page("distributors", 0, m).rows.empty(), "cinemas and distributors listed");
        const pc::QueryPage prog = page("programme", run_mine);
        REQUIRE(clean(prog, "programme"));
        CHECK(!prog.rows.empty(), "programme listed");
        CHECK(field(prog.rows[0], "week_from_date") != nullptr, "dates formatted");
        REQUIRE(check_release_invariants(c, why));
        return true;
    }

    bool rl015_outcomes(std::string& why)
    {
        ac::CareerService svc(fresh_dir("rl015"));
        Fixture f;
        REQUIRE(film_fixture(svc, f, why));
        SqliteConnection& c = svc.writer();
        const std::int64_t player = player_of(svc);
        const std::int64_t home = scalar(c, "SELECT home_market_id FROM company WHERE id=" + n(player) + ";");
        const std::int64_t movie = scalar(c, "SELECT id FROM movie WHERE project_id=" + n(f.project) + ";");
        const std::int64_t director = scalar(c, "SELECT person_id FROM movie_credit WHERE movie_id=" + n(movie) + " AND role_kind='director';");
        const std::int64_t lead = scalar(c, "SELECT person_id FROM movie_credit WHERE movie_id=" + n(movie) + " AND role_kind='lead_actor' AND billing_order=1;");
        std::int64_t track_before = 0;
        CHECK(ac::public_track_record(c, lead, track_before, nullptr), "track record before");
        const std::int64_t credits_before = scalar(c, "SELECT count(*) FROM movie_credit mc JOIN public_release p ON p.movie_id=mc.movie_id WHERE mc.person_id=" + n(lead) + ";");
        const std::int64_t rep_before = scalar(c, "SELECT reputation FROM company WHERE id=" + n(player) + ";");
        const std::int64_t pop_before = scalar(c, "SELECT rating FROM person_popularity WHERE person_id=" + n(lead) + " AND market_id=" + n(home) +
                                                      " ORDER BY at_minute DESC LIMIT 1;");
        // Force a loved film so reputation and popularity rise (deterministic fixture).
        CHECK(force_quality(c, f.project, 9200), "a loved film");
        CHECK(force_audience(c, f.project, home, 4500, 7000, state_of(svc).current_minute), "interest");
        const std::int64_t release = friday_after(svc, 21);
        CHECK(plan_release(svc, f.project, release, {{home, accepting_distributor(svc, f.project, home)}}).ok, "plan");
        const std::int64_t run = run_of(c, f.project);
        REQUIRE(advance_until(svc, [&] { return run_status(c, run) == "completed"; }, 160, why));

        CHECK(scalar(c, "SELECT count(*) FROM film_result WHERE run_id=" + n(run) + " AND movie_id=" + n(movie) + " AND market_id=" + n(home) + ";") == 1,
              "public result recorded in the home market");
        const std::int64_t score = scalar(c, "SELECT audience_score FROM film_result WHERE run_id=" + n(run) + ";");
        CHECK(score == scalar(c, "SELECT wom/100 FROM release_market WHERE run_id=" + n(run) + ";"), "audience score is word of mouth / 100");
        CHECK(scalar(c, "SELECT admissions FROM film_result WHERE run_id=" + n(run) + ";") ==
                  scalar(c, "SELECT admissions_total FROM release_market WHERE run_id=" + n(run) + ";"),
              "public admissions match the run");
        CHECK(!c.execute(("UPDATE film_result SET admissions=0 WHERE run_id=" + n(run) + ";").c_str()), "film results are immutable");
        CHECK(!c.execute(("DELETE FROM film_result WHERE run_id=" + n(run) + ";").c_str()), "film results cannot be deleted");

        const std::string verdict = text_scalar(c, "SELECT verdict FROM release_run WHERE id=" + n(run) + ";");
        const std::int64_t rep_after = scalar(c, "SELECT reputation FROM company WHERE id=" + n(player) + ";");
        const std::int64_t expect = std::clamp<std::int64_t>(rep_before + ac::reputation_verdict_delta(verdict) + ac::reputation_points(score, true) * ac::kReputationPerScorePoint,
                                                             std::min(rep_before, ac::kReputationFloor), 10000);
        CHECK(rep_after == expect, "reputation follows t5-outcome-1 on the scale of t6-ratings-1: " + n(rep_before) + " -> " + n(rep_after) + " expected " + n(expect));
        CHECK(scalar(c, "SELECT count(*) FROM reputation_history WHERE company_id=" + n(player) + " AND run_id=" + n(run) + " AND before_rating=" +
                        n(rep_before) + " AND after_rating=" + n(rep_after) + ";") == 1,
              "reputation change logged");
        const std::int64_t pop_after = scalar(c, "SELECT rating FROM person_popularity WHERE person_id=" + n(lead) + " AND market_id=" + n(home) +
                                                     " ORDER BY at_minute DESC LIMIT 1;");
        CHECK(score > 50 ? pop_after > pop_before : pop_after <= pop_before, "lead's popularity follows reception: " + n(pop_before) + " -> " + n(pop_after));
        CHECK(scalar(c, "SELECT count(*) FROM person_popularity WHERE person_id=" + n(director) + " AND market_id=" + n(home) + " AND at_minute=" +
                        text_scalar(c, "SELECT completed_at FROM film_result WHERE run_id=" + n(run) + ";") + ";") == 1,
              "director's popularity recorded at completion");
        CHECK(scalar(c, "SELECT count(*) FROM person_popularity WHERE person_id=" + n(lead) + " AND market_id<>" + n(home) + " AND at_minute=" +
                        text_scalar(c, "SELECT completed_at FROM film_result WHERE run_id=" + n(run) + ";") + ";") == 0,
              "popularity moves only where the film played");

        // The public record feeds track records (fees, NPC casting) and the film library.
        const std::int64_t credits_after = scalar(c, "SELECT count(*) FROM movie_credit mc JOIN public_release p ON p.movie_id=mc.movie_id WHERE mc.person_id=" + n(lead) + ";");
        CHECK(credits_after == credits_before + 1, "the film counts as a released credit");
        std::int64_t track_after = 0;
        CHECK(ac::public_track_record(c, lead, track_after, nullptr), "track record after");
        CHECK(score > 50 ? track_after >= track_before : true, "track record reflects the new credit: " + n(track_before) + " -> " + n(track_after));
        pc::PageRequest lib;
        lib.kind = "movies";
        lib.text = text_scalar(c, "SELECT title FROM movie WHERE id=" + n(movie) + ";");
        lib.limit = 5;
        const pc::QueryPage page = pc::query_page(c, lib);
        bool found = false;
        for (const pc::QueryRow& row : page.rows)
        {
            if (field(row, "id")->i == movie)
            {
                found = field(row, "admissions")->kind == pc::QueryValue::Kind::Int && field(row, "admissions")->i > 0 &&
                        field(row, "audience_score")->i == score;
            }
        }
        CHECK(page.ok && found, "film library shows the release's public figures: " + page.error);

        // Movie and talent profiles: public facts only, consistent with the record.
        auto profile = [&](const std::string& kind, std::int64_t entity) {
            pc::PageRequest req;
            req.kind = kind;
            req.entity_id = entity;
            req.limit = 100;
            pc::QueryPage p = pc::query_page(c, req);
            for (const pc::QueryRow& row : p.rows)
            {
                for (const auto& [k, v] : row)
                {
                    for (const char* bad : {"quality", "overall", "wom", "satisfaction", "hidden", "craft", "receipts", "costs", "verdict"})
                    {
                        if (k.find(bad) != std::string::npos) p.error = kind + " exposes " + k;
                    }
                }
            }
            return p;
        };
        const pc::QueryPage mp = profile("movie_profile", movie);
        CHECK(mp.ok && mp.error.empty() && mp.rows.size() == 1U, "movie profile: " + mp.error);
        CHECK(text_of(mp.rows[0], "origin") == "release" && field(mp.rows[0], "is_mine")->i == 1, "profile marks a simulated release of the player");
        CHECK(field(mp.rows[0], "audience_score")->i == score && field(mp.rows[0], "result_markets")->i == 1 &&
                  text_of(mp.rows[0], "run_status") == "completed",
              "profile carries the public result");
        const pc::QueryPage credits = profile("movie_credits", movie);
        CHECK(credits.ok && credits.error.empty() &&
                  static_cast<std::int64_t>(credits.rows.size()) == scalar(c, "SELECT count(*) FROM movie_credit WHERE movie_id=" + n(movie) + ";"),
              "credits listed: " + credits.error);
        CHECK(text_of(credits.rows[0], "role_kind") == "director", "director billed first");
        const pc::QueryPage mm = profile("movie_markets", movie);
        CHECK(mm.ok && mm.error.empty() && mm.rows.size() == 1U &&
                  field(mm.rows[0], "admissions_total")->i == scalar(c, "SELECT admissions FROM film_result WHERE run_id=" + n(run) + ";"),
              "box office by market: " + mm.error);
        const pc::QueryPage pp = profile("person_profile", lead);
        CHECK(pp.ok && pp.error.empty() && pp.rows.size() == 1U, "person profile: " + pp.error);
        CHECK(field(pp.rows[0], "released_films")->i == credits_after && field(pp.rows[0], "popularity")->i == pop_after,
              "person profile counts released films and current popularity");
        const pc::QueryPage pop = profile("person_popularity", lead);
        bool home_row = false;
        for (const pc::QueryRow& row : pop.rows)
        {
            if (field(row, "market_id")->i == home)
            {
                home_row = field(row, "rating")->i == pop_after && field(row, "change")->i == pop_after - pop_before;
            }
        }
        CHECK(pop.ok && pop.error.empty() && home_row, "popularity by market shows the latest change: " + pop.error);
        const std::int64_t old_movie = scalar(c, "SELECT movie_id FROM historical_release ORDER BY movie_id LIMIT 1;");
        const pc::QueryPage hist = profile("movie_profile", old_movie);
        CHECK(hist.ok && hist.rows.size() == 1U && text_of(hist.rows[0], "origin") == "history" &&
                  field(hist.rows[0], "run_id")->kind == pc::QueryValue::Kind::Null,
              "generated history has a profile without a run");
        CHECK(profile("movie_markets", old_movie).rows.empty(), "generated history has no market breakdown");
        CHECK(!profile("movie_profile", 0).ok && !profile("person_profile", 0).ok, "profiles require an id");

        // Idempotent: re-applying the outcome changes nothing.
        ac::ReleaseOutcome again;
        std::string e;
        CHECK(ac::apply_release_outcome(c, run, verdict, state_of(svc).current_minute, again, &e), "reapply: " + e);
        CHECK(scalar(c, "SELECT reputation FROM company WHERE id=" + n(player) + ";") == rep_after && again.talent.empty(), "second application is a no-op");
        CHECK(inbox_count(c, "release.completed") == 1, "completion mail");
        CHECK(text_scalar(c, "SELECT body FROM inbox_item WHERE kind='release.completed';").find("Studio reputation") != std::string::npos,
              "completion mail reports the reputation change");
        std::printf("       %s, score %lld: reputation %lld -> %lld, lead popularity %lld -> %lld\n", verdict.c_str(), (long long)score,
                    (long long)rep_before, (long long)rep_after, (long long)pop_before, (long long)pop_after);
        REQUIRE(check_release_invariants(c, why));
        return true;
    }

    /** What cinemas took for a run everywhere, in US dollars. */
    std::int64_t gross_in_dollars(SqliteConnection& c, std::int64_t run)
    {
        const std::string from = " FROM movie_market_run x JOIN market m ON m.id=x.market_id WHERE x.run_id=" + n(run);
        std::int64_t sum = 0;
        for (std::int64_t k = 0; k < scalar(c, "SELECT count(*)" + from + ";"); ++k)
        {
            const std::string row = from + " ORDER BY m.id LIMIT 1 OFFSET " + n(k) + ";";
            ac::ExchangeQuote to_dollars;
            std::int64_t cents = 0;
            if (!ac::exchange_quote(c, text_scalar(c, "SELECT m.currency_code" + row), "USD", to_dollars, nullptr) ||
                !to_dollars.convert(scalar(c, "SELECT x.gross_minor" + row), cents))
            {
                return -1;
            }
            sum += cents / 100;
        }
        return sum;
    }

    bool rl019_event_film(std::string& why)
    {
        ac::CareerService svc(fresh_dir("rl019"));
        dc::CareerSetup s = setup(dc::WorldSize::Mvp, dc::CapitalTier::Custom);
        s.custom_capital_tickets_worth = 200'000'000;
        s.home_market_code = "USA";
        REQUIRE(create(svc, s, why));
        SqliteConnection& c = svc.writer();
        const std::int64_t player = player_of(svc);
        std::string e;
        std::int64_t mega_cost = 0, mid_cost = 0;
        CHECK(ac::cost_worth(c, player, ac::tier_tickets(ac::BudgetTier::Mega), mega_cost, &e) && ac::cost_worth(c, player, ac::tier_tickets(ac::BudgetTier::Mid), mid_cost, &e), e);
        CHECK(mega_cost == 300'000'000'00 && mid_cost == 28'125'000'00, "300 million dollars for a mega film, 28 for a mid one: " + n(mega_cost) + ", " + n(mid_cost));

        const std::int64_t project = make_film(svc, "The Long Horizon", "science_fiction", "mega", why);
        CHECK(project != 0, "a mega film is made: " + why);
        CHECK(scalar(c, "SELECT count(*) FROM project_plan WHERE budget_tier='mega' AND project_id=" + n(project) + ";") == 1, "kept as mega");
        const std::vector<std::int64_t> markets = release_markets(svc);
        CHECK(markets.size() == 5U, "five countries with cinemas");
        CHECK(force_quality(c, project, 9500), "loved");
        std::vector<std::pair<std::int64_t, std::int64_t>> partners;
        for (std::int64_t m : markets)
        {
            CHECK(force_audience(c, project, m, 9000, 9000, state_of(svc).current_minute), "known and awaited");
            partners.emplace_back(m, accepting_distributor(svc, project, m));
        }
        const ac::CommandResult planned = plan_release(svc, project, friday_after(svc, 21), partners);
        CHECK(planned.ok, "opens everywhere: " + planned.error);
        const std::int64_t run = run_of(c, project);
        REQUIRE(advance_until(svc, [&] { return run_status(c, run) == "completed"; }, 200, why));
        const std::int64_t gross = gross_in_dollars(c, run);
        const std::int64_t at_home = scalar(c, "SELECT admissions FROM movie_market_run WHERE run_id=" + n(run) + " AND market_id=" + n(markets.front()) + ";");
        const std::int64_t people = scalar(c, "SELECT population FROM market_snapshot WHERE market_id=" + n(markets.front()) + " ORDER BY at_minute DESC LIMIT 1;");
        std::printf("       a loved mega film: %lld million dollars, %lld million tickets at home\n", (long long)(gross / 1'000'000), (long long)(at_home / 1'000'000));
        CHECK(gross > 1'000'000'000, "a loved mega film passes a billion dollars: " + n(gross));
        CHECK(gross < 3'500'000'000, "and stays within reach of real records: " + n(gross));
        CHECK(at_home < people / 100 * ac::kMostPeoplePct, "nobody goes again and again");
        REQUIRE(check_release_invariants(c, why));
        return true;
    }

    /** The size of a film counts for as much as its budget is worth in each country. */
    bool rl021_size_of_films(std::string& why)
    {
        ac::CareerService svc(fresh_dir("rl021"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major), why)); // an Indian studio
        SqliteConnection& c = svc.writer();
        const std::int64_t project = make_film(svc, "Paper Lanterns", "drama", "low", why);
        CHECK(project != 0, "film produced: " + why);
        const std::int64_t home = home_market(svc), usa = scalar(c, "SELECT id FROM market WHERE code='USA';");
        for (std::int64_t m : {home, usa}) CHECK(force_audience(c, project, m, 6000, 6000, state_of(svc).current_minute), "the same interest");
        auto share = [&](const char* tier, std::int64_t market) -> std::int64_t
        {
            ac::DistributionQuote q;
            const bool ok = c.execute(("UPDATE project_plan SET budget_tier='" + std::string(tier) + "' WHERE project_id=" + n(project) + ";").c_str()) &&
                            ac::quote_distribution(c, project, market, distributor_in(c, market, true), q, nullptr) && q.eligible;
            return ok ? q.forecast_share_bp : -1;
        };
        std::int64_t before = 0;
        for (const char* tier : {"micro", "low", "mid", "high", "tentpole", "mega"})
        {
            const std::int64_t s = share(tier, home);
            CHECK(s > before, std::string("a larger film wins a larger share at home: ") + tier + " " + n(s));
            before = s;
        }
        const std::int64_t low_home = share("low", home), mid_home = share("mid", home), high_home = share("high", home), mega_home = share("mega", home);
        // $47 million and $26 million are both mid budgets there, $12 million a low one and $4 million a micro one.
        const std::int64_t mega_usa = share("mega", usa), high_usa = share("high", usa), mid_usa = share("mid", usa);
        CHECK(mega_usa == share("tentpole", usa) && mega_usa > high_usa && high_usa > mid_usa && mid_usa == share("micro", usa) && mid_usa > 0,
              "Indian budgets in the United States: " + n(mega_usa) + ", " + n(high_usa) + ", " + n(mid_usa));

        // The same country with a tenth of the people: its own films count as one class larger, but never as more than high.
        CHECK(c.execute(("INSERT INTO market_snapshot(market_id,at_minute,population,admissions_per_capita_milli,avg_ticket_price_minor,inflation_bp,demand_index) "
                         "SELECT market_id,at_minute+1,population/10,admissions_per_capita_milli,avg_ticket_price_minor,inflation_bp,demand_index FROM market_snapshot WHERE market_id=" +
                         n(home) + " ORDER BY at_minute DESC LIMIT 1;").c_str()), "a small country: " + c.last_error());
        CHECK(share("low", home) == mid_home && share("low", home) > low_home, "low counts as mid");
        CHECK(share("high", home) == high_home && share("mega", home) == mega_home, "large films stay what they are");

        // Well-known distributors ask for more.
        CHECK(ac::distributor_min_share_bp(10'000) == 175 && ac::distributor_min_share_bp(10'000, true) == 175 * ac::kRealisticMinShare && ac::distributor_min_share_bp(3'000, true) == 0, "what distributors ask");
        return true;
    }

    /** Careers from before schema 15 keep the amounts and the audience rule they were played with. */
    bool rl020_older_economy(std::string& why)
    {
        std::string e;
        const fs::path root = fresh_dir("rl020");
        const std::string uuid = ac::CareerService::generate_uuid();
        fs::create_directories(root / uuid);
        {
            const ac::WorldBuildResult built = ac::build_career_world(setup(dc::WorldSize::Tiny, dc::CapitalTier::Established));
            CHECK(built.ok, "build: " + built.error);
            SqliteConnection c;
            CHECK(c.open(plat::utf8_from_path(root / uuid / "career.sqlite3")), "open db");
            persistence::sqlite::apply_sqlite_configuration(c, persistence::sqlite::SqliteDatabaseConfig::delete_full(), nullptr, &e);
            std::vector<pc::Migration> older(pc::career_migrations().begin(), pc::career_migrations().begin() + 4);
            CHECK(pc::migrate_career_database(c, older, std::string(), nullptr, &e), "migrate to 4: " + e);
            CHECK(older_saves::write_world_without_rates(c, built.world, uuid, "2026-12-17T00:00:00Z", &e), "write world: " + e);
            CHECK(ac::ensure_studio_operations(c, &e), "T3 bootstrap: " + e);
        }
        ac::CareerService old_svc(root);
        CHECK(old_svc.open_career(uuid, &e), "open: " + e);
        SqliteConnection& c = old_svc.writer();
        std::int64_t scale = 0, ticket = 0, mid = 0;
        CHECK(ac::money_scale(c, scale, &e) && scale == ac::kOldMoneyScale, "the old size of money");
        const std::int64_t player = player_of(old_svc);
        CHECK(ac::tickets_worth(c, player, 1, ticket, &e) && ac::cost_worth(c, player, ac::tier_tickets(ac::BudgetTier::Mid), mid, &e) && mid == 150'000 * ticket, "the old budgets");
        CHECK(scalar(c, "SELECT count(*) FROM market_exhibition WHERE rule_version_id<>" + n(ac::kRuleDemand) + ";") == 0, "the old audience rule");
        CHECK(create_project(old_svc, "Too Large", "drama", "mega", why) == 0, "no mega budgets");
        CHECK(create_project(old_svc, "As Before", "drama", "mid", why) != 0, "the other budgets as before: " + why);

        // A new career next to it: the same studio, fifteen times the money, and the new rule.
        ac::CareerService svc(fresh_dir("rl020_new"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Established), why));
        std::int64_t now_mid = 0;
        CHECK(ac::money_scale(svc.writer(), scale, &e) && scale == ac::kMoneyScale, "the new size of money");
        CHECK(ac::cost_worth(svc.writer(), player_of(svc), ac::tier_tickets(ac::BudgetTier::Mid), now_mid, &e) && now_mid == mid * ac::kMoneyScale, "fifteen times the budget");
        CHECK(scalar(svc.writer(), "SELECT count(*) FROM market_exhibition WHERE rule_version_id<>" + n(ac::kRuleEvents) + ";") == 0, "the new audience rule");
        return true;
    }

    bool rl022_fewer_shows_on_a_full_day(std::string& why)
    {
        // A day that is sold out in advance can still lose shows when the week gets its final programme on Thursday.
        ac::CareerService svc(fresh_dir("rl022"));
        Fixture f;
        REQUIRE(film_fixture(svc, f, why));
        SqliteConnection& c = svc.writer();
        const std::int64_t m = f.markets.front();
        CHECK(force_quality(c, f.project, 7000) && force_audience(c, f.project, m, 9000, 9000, state_of(svc).current_minute), "people wait for it");
        const std::int64_t release = friday_after(svc, 21);
        CHECK(plan_release(svc, f.project, release, {{m, accepting_distributor(svc, f.project, m)}}).ok, "plan");
        const std::int64_t run = run_of(c, f.project);
        REQUIRE(advance_to(svc, release - 2 * kDay, why)); // Wednesday: a week on sale, the final programme comes tomorrow
        const std::string days = " FROM show_day WHERE run_id=" + n(run) + " AND day BETWEEN " + n(release) + " AND " + n(release + 6 * kDay) + " AND sold>0";
        const std::int64_t on_sale = scalar(c, "SELECT count(*)" + days + ";"), shows = scalar(c, "SELECT sum(shows)" + days + ";");
        CHECK(on_sale > 0 && shows > 0, "tickets sold in advance");
        CHECK(c.execute(("UPDATE show_day SET shows=shows*4,capacity=sold,sold_out_shows=shows*4 WHERE run_id=" + n(run) + " AND day BETWEEN " + n(release) + " AND " + n(release + 6 * kDay) + " AND sold>0;").c_str()),
              "every show of these days is full: " + c.last_error());
        REQUIRE(advance_to(svc, release - kDay + 60, why)); // failed here before 2026-12-25: more full shows than shows
        CHECK(scalar(c, "SELECT sum(shows)" + days + ";") < shows * 4, "fewer shows than were sold out");
        CHECK(scalar(c, "SELECT count(*) FROM show_day WHERE sold_out_shows>shows;") == 0 && scalar(c, "SELECT count(*) FROM show_day WHERE sold>capacity;") == 0, "never more full shows than shows");
        REQUIRE(advance_to(svc, release + 10 * kDay, why));
        CHECK(run_status(c, run) == "playing", "the release goes on");
        REQUIRE(check_release_invariants(c, why));
        return true;
    }

    bool rl018_seeds_and_worlds(std::string& why)
    {
        // Different seeds, world sizes, capital tiers and home markets: every world keeps releasing,
        // judging and reconciling films for two years, and no two seeds produce the same world.
        struct Config
        {
            dc::WorldSize size;
            dc::CapitalTier capital;
            std::uint32_t seed;
            const char* home;
        };
        const Config configs[] = {
            {dc::WorldSize::Tiny, dc::CapitalTier::Indie, 7U, "USA"},
            {dc::WorldSize::Mvp, dc::CapitalTier::Major, 99U, "JPN"},
            {dc::WorldSize::Mvp, dc::CapitalTier::Established, 31337U, "IND"},
        };
        std::vector<std::uint64_t> prints;
        std::int64_t completed_all = 0;
        int index = 0;
        for (const Config& cfg : configs)
        {
            ac::CareerService svc(fresh_dir("rl018_" + n(index++)));
            dc::CareerSetup s = setup(cfg.size, cfg.capital, cfg.seed);
            s.home_market_code = cfg.home;
            REQUIRE(create(svc, s, why));
            SqliteConnection& c = svc.writer();
            const auto t0 = std::chrono::steady_clock::now();
            for (int month = 0; month < 24; ++month) REQUIRE(advance_days(svc, 30, why));
            const double ms = elapsed_ms(t0);
            REQUIRE(check_release_invariants(c, why));
            const std::int64_t completed = scalar(c, "SELECT count(*) FROM release_run WHERE status='completed' AND kind='original';");
            const std::int64_t results = scalar(c, "SELECT count(*) FROM film_result;");
            const std::int64_t rep_rows = scalar(c, "SELECT count(*) FROM reputation_history h JOIN release_run r ON r.id=h.run_id AND r.producer_id=h.company_id WHERE h.reason='release_verdict';"); // a partner's row is its own
            const std::int64_t runs = scalar(c, "SELECT count(*) FROM release_run;");
            CHECK(results == completed && rep_rows == completed, "seed " + n(cfg.seed) + ": every completed run judged once (" + n(completed) + "/" +
                                                                      n(results) + "/" + n(rep_rows) + ")");
            CHECK(runs > 0, "seed " + n(cfg.seed) + ": NPC studios planned releases");
            CHECK(scalar(c, "SELECT count(*) FROM company WHERE reputation<0 OR reputation>10000;") == 0, "reputation in range");
            CHECK(scalar(c, "SELECT count(*) FROM person_popularity WHERE rating<0 OR rating>10000;") == 0, "popularity in range");
            completed_all += completed;
            const std::uint64_t fp = fingerprint_of(svc);
            CHECK(fp != 0ULL, "fingerprint");
            for (std::uint64_t other : prints) CHECK(other != fp, "different seeds give different worlds");
            prints.push_back(fp);
            std::printf("       seed %-5u %-4s %s: %lld runs, %lld completed, 24 months in %.0f ms\n", cfg.seed, cfg.home,
                        cfg.size == dc::WorldSize::Tiny ? "tiny" : "mvp ", (long long)runs, (long long)completed, ms);
        }
        CHECK(completed_all >= 10, "films complete their runs across the seeds: " + n(completed_all));
        return true;
    }

    bool rl017_npc_two_years(std::string& why)
    {
        ac::CareerService svc(fresh_dir("rl017"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        double advance_ms = 0, invariant_ms = 0;
        for (int month = 0; month < 24; ++month)
        {
            auto t0 = std::chrono::steady_clock::now();
            REQUIRE(advance_days(svc, 30, why));
            advance_ms += elapsed_ms(t0);
            t0 = std::chrono::steady_clock::now();
            if (month % 6 == 5) REQUIRE(check_release_invariants(c, why));
            invariant_ms += elapsed_ms(t0);
        }
        std::printf("       advancing 24 months %.0f ms; invariant checks %.0f ms\n", advance_ms, invariant_ms);
        std::printf("       runs: %lld planned, %lld booking, %lld playing, %lld completed, %lld cancelled; foreign markets %lld\n",
                    (long long)scalar(c, "SELECT count(*) FROM release_run WHERE status='planned';"),
                    (long long)scalar(c, "SELECT count(*) FROM release_run WHERE status='booking';"),
                    (long long)scalar(c, "SELECT count(*) FROM release_run WHERE status='playing';"),
                    (long long)scalar(c, "SELECT count(*) FROM release_run WHERE status='completed';"),
                    (long long)scalar(c, "SELECT count(*) FROM release_run WHERE status='cancelled';"),
                    (long long)scalar(c, "SELECT count(*) FROM release_market m JOIN release_run r ON r.id=m.run_id JOIN company co ON co.id=r.producer_id WHERE m.market_id<>co.home_market_id;"));
        for (const char* v : {"blockbuster", "hit", "average", "flop", "disaster"})
        {
            std::printf("       %-11s %lld\n", v, (long long)scalar(c, std::string("SELECT count(*) FROM release_run WHERE verdict='") + v + "';"));
        }
        if (std::getenv("GREENLIGHT_RELEASE_DETAIL") != nullptr)
        {
            const std::string detail = text_scalar(c,
                "SELECT group_concat(line, char(10)) FROM (SELECT p.budget_tier||' '||r.verdict||' ratio='||(r.producer_receipts_minor*100/max(1,r.costs_minor))||"
                "' adm='||(SELECT sum(admissions_total) FROM release_market m WHERE m.run_id=r.id)||"
                "' mk='||(SELECT count(*) FROM release_market m WHERE m.run_id=r.id)||"
                "' q='||(SELECT overall_score FROM quality_assessment q WHERE q.movie_id=r.movie_id ORDER BY assessed_at DESC LIMIT 1)||"
                "' days='||(SELECT count(DISTINCT day) FROM show_day d WHERE d.run_id=r.id)||"
                "' wom='||COALESCE((SELECT max(wom) FROM release_market m WHERE m.run_id=r.id),-1)||"
                "' aw='||(SELECT max(awareness) FROM release_market m WHERE m.run_id=r.id)||"
                "' star='||(SELECT max(star_power) FROM release_market m WHERE m.run_id=r.id)||"
                "' ant='||(SELECT max(anticipation) FROM release_market m WHERE m.run_id=r.id)||"
                "' open='||(SELECT COALESCE(sum(admissions),0) FROM show_day d WHERE d.run_id=r.id AND d.day<r.release_at+3*1440)||"
                "' rec='||r.producer_receipts_minor||' cost='||r.costs_minor AS line "
                "FROM release_run r JOIN project p ON p.id=r.project_id WHERE r.status='completed' ORDER BY p.budget_tier,r.producer_receipts_minor*100/max(1,r.costs_minor));");
            std::printf("%s\n", detail.c_str());
        }
        const std::int64_t completed = scalar(c, "SELECT count(*) FROM release_run WHERE status='completed';");
        CHECK(completed >= 10, "NPC studios completed theatrical runs");
        REQUIRE(check_release_invariants(c, why));
        return true;
    }

    struct TestCase
    {
        const char* id;
        const char* name;
        std::function<bool(std::string&)> fn;
    };

    const TestCase kTests[] = {
        {"RL-001", "T4 bootstrap: rules, exhibition parameters, circuits, upgrade", rl001_bootstrap},
        {"RL-002", "release plan validation and the shared command path", rl002_plan_validation},
        {"RL-003", "a release from planning to the catalogue", rl003_lifecycle},
        {"RL-004", "recognised days, settlements and terms are frozen", rl004_frozen_records},
        {"RL-005", "several markets and distributors with FX settlement", rl005_multi_market_fx},
        {"RL-006", "a loved film outearns a poor one", rl006_hit_and_flop},
        {"RL-007", "word of mouth carries a sleeper", rl007_sleeper},
        {"RL-008", "a same-day release clash splits audiences", rl008_clash},
        {"RL-009", "cancellations, refunds and withdrawing a release", rl009_refunds_and_withdrawal},
        {"RL-010", "demand beyond capacity sells out without overselling", rl010_capacity},
        {"RL-011", "terms amendments are prospective only", rl011_amendment},
        {"RL-012", "daily steps, one jump and reopen give the same world", rl012_determinism},
        {"RL-013", "exact 128-bit multiply-divide", rl013_wide_arithmetic},
        {"RL-014", "box office read models: public figures only, never hidden quality", rl014_read_models},
        {"RL-015", "a finished run updates the public record, reputation and talent popularity", rl015_outcomes},
        {"RL-017", "NPC studios release films for two years: outcomes and reconciliation", rl017_npc_two_years},
        {"RL-019", "a loved mega film passes a billion dollars", rl019_event_film},
        {"RL-020", "older careers keep their amounts and audience rule", rl020_older_economy},
        {"RL-021", "films count for what their budget is worth in each country", rl021_size_of_films},
        {"RL-022", "a sold-out day can lose shows in the final programme", rl022_fewer_shows_on_a_full_day},
        {"RL-023", "the release calendar: one day for a film on every page, withdrawn and planned anew, and every rival's day", rl023_coming_films},
        {"RL-018", "different seeds, world sizes and home markets stay consistent for two years", rl018_seeds_and_worlds},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_release_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
    if (argc > 1 && argv[1][0] != '\0') g_test_dir = plat::path_from_utf8(argv[1]);
    if (argc > 2) g_only = argv[2];
    fs::remove_all(g_test_dir, ec);
    fs::create_directories(g_test_dir, ec);

    int failures = 0;
    int ran = 0;
    for (const TestCase& t : kTests)
    {
        if (!g_only.empty() && g_only != t.id) continue;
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
    std::printf("\n%d/%d release tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
