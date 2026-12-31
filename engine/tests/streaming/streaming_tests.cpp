// T6.2 streaming licence tests (OT-001 ..): platforms and their subscribers,
// negotiations made of immutable offers, rights that can never overlap when one
// of them is exclusive, fees fixed at signing, theatrical windows, viewing
// reports, bonuses, expiry and renewal, and NPC studios using the same commands.
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally an id filter as argv[2].

#include "../../src/application/career/awards.h"
#include "../../src/application/career/career_service.h"
#include "../../src/application/career/career_world_builder.h"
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

    // =====================================================================
    // Streaming helpers
    // =====================================================================

    /** Rules that must hold for streaming licences at every committed boundary. */
    bool check_streaming_invariants(SqliteConnection& c, std::string& why)
    {
        CHECK(scalar(c, "SELECT count(*) FROM rights_grant g JOIN rights_grant h ON h.movie_id=g.movie_id AND h.id>g.id AND h.rights_kind=g.rights_kind "
                        "AND h.starts_at<g.ends_at AND g.starts_at<h.ends_at AND (g.exclusive=1 OR h.exclusive=1 OR g.grantee_id=h.grantee_id) "
                        "WHERE EXISTS(SELECT 1 FROM rights_market a JOIN rights_market b ON b.market_id=a.market_id WHERE a.grant_id=g.id AND b.grant_id=h.id) "
                        "AND EXISTS(SELECT 1 FROM rights_language a JOIN rights_language b ON b.language_code=a.language_code WHERE a.grant_id=g.id AND b.grant_id=h.id);") == 0,
              "exclusive rights never overlap");
        CHECK(scalar(c, "SELECT count(*) FROM rights_grant WHERE state='draft';") == 0, "no half-written grants");
        CHECK(scalar(c, "SELECT count(*) FROM rights_grant g JOIN movie m ON m.id=g.movie_id JOIN project p ON p.id=m.project_id WHERE p.lead_company_id<>g.grantor_id;") == 0,
              "producers license their own films and still own them");
        CHECK(scalar(c, "SELECT count(*) FROM rights_grant g JOIN license_offer o ON o.id=g.offer_id JOIN license_negotiation k ON k.id=g.negotiation_id WHERE "
                        "o.negotiation_id<>k.id OR k.status<>'signed' OR o.revision<>(SELECT max(x.revision) FROM license_offer x WHERE x.negotiation_id=k.id) OR "
                        "g.fee_minor<>o.fee_minor OR g.starts_at<>o.starts_at OR g.exclusive<>o.exclusive OR g.payment_plan<>o.payment_plan OR g.premiere<>o.premiere OR "
                        "g.bonus_target<>o.bonus_target OR g.bonus_minor<>o.fee_minor*o.bonus_bp/10000 OR g.currency_code<>o.currency_code;") == 0,
              "a grant is exactly the last offer");
        CHECK(scalar(c, "SELECT count(*) FROM license_negotiation k WHERE (k.status='signed')<>EXISTS(SELECT 1 FROM rights_grant g WHERE g.negotiation_id=k.id);") == 0,
              "signed talks have one grant");
        CHECK(scalar(c, "SELECT count(*) FROM rights_grant g WHERE (SELECT group_concat(market_id) FROM (SELECT market_id FROM rights_market WHERE grant_id=g.id ORDER BY 1))<>"
                        "(SELECT group_concat(market_id) FROM (SELECT market_id FROM license_offer_market WHERE offer_id=g.offer_id ORDER BY 1)) OR "
                        "(SELECT group_concat(language_code) FROM (SELECT language_code FROM rights_language WHERE grant_id=g.id ORDER BY 1))<>"
                        "(SELECT group_concat(language_code) FROM (SELECT language_code FROM license_offer_language WHERE offer_id=g.offer_id ORDER BY 1));") == 0,
              "territories and languages are the ones offered");
        CHECK(scalar(c, "SELECT count(*) FROM rights_grant g JOIN rights_market m ON m.grant_id=g.id WHERE NOT EXISTS(SELECT 1 FROM platform_market pm WHERE "
                        "pm.platform_id=g.grantee_id AND pm.market_id=m.market_id);") == 0,
              "platforms license only where they operate");
        // Payments: fixed at signing, paid when due, the same on both sides of the ledger.
        CHECK(scalar(c, "SELECT count(*) FROM rights_grant g WHERE g.fee_minor<>(SELECT sum(amount_minor) FROM license_payment p WHERE p.grant_id=g.id AND p.kind='fee') OR "
                        "g.platform_fee_minor<>(SELECT sum(platform_minor) FROM license_payment p WHERE p.grant_id=g.id AND p.kind='fee') OR "
                        "(g.bonus_state='earned')<>EXISTS(SELECT 1 FROM license_payment p WHERE p.grant_id=g.id AND p.kind='bonus' AND p.amount_minor=g.bonus_minor);") == 0,
              "payments add up to the fee, and a bonus is paid only when earned");
        CHECK(scalar(c, "SELECT count(*) FROM license_payment p WHERE (p.state='paid')<>(p.due_at<=(SELECT current_minute FROM career)) OR p.paid_at<>p.due_at;") == 0,
              "payments are made on their day");
        CHECK(scalar(c, "SELECT count(*) FROM license_payment p JOIN rights_grant g ON g.id=p.grant_id WHERE p.state='paid' AND p.paid_at>=(SELECT detail_from FROM archive_rule) AND (p.amount_minor<>COALESCE((SELECT sum(l.credit_minor) "
                        "FROM journal_entry e JOIN journal_line l ON l.entry_id=e.id JOIN account a ON a.id=l.account_id WHERE e.source_key=p.source_key AND "
                        "e.company_id=g.grantor_id AND a.code='4600'),0) OR p.platform_minor<>COALESCE((SELECT sum(l.debit_minor) FROM journal_entry e "
                        "JOIN journal_line l ON l.entry_id=e.id JOIN account a ON a.id=l.account_id WHERE e.source_key=p.source_key||':platform' AND e.company_id=g.grantee_id "
                        "AND a.code='5700'),0));") == 0,
              "both studios' books show every payment once");
        CHECK(scalar(c, "SELECT COALESCE(sum(l.credit_minor),0) FROM journal_line l JOIN account a ON a.id=l.account_id WHERE a.code='4600';") ==
                  scalar(c, "SELECT COALESCE(sum(amount_minor),0) FROM license_payment WHERE state='paid';"),
              "streaming income is exactly the paid licences");
        CHECK(scalar(c, "SELECT count(*) FROM rights_grant g WHERE COALESCE((SELECT sum(remaining_minor) FROM commitment k WHERE k.status='open' AND k.source_key='license:'||g.id),0)<>"
                        "COALESCE((SELECT sum(platform_minor) FROM license_payment p WHERE p.grant_id=g.id AND p.kind='fee' AND p.state='scheduled'),0) OR "
                        "COALESCE((SELECT sum(remaining_minor) FROM commitment k WHERE k.status='open' AND k.source_key='license:'||g.id||':bonus'),0)<>"
                        "CASE g.bonus_state WHEN 'pending' THEN g.platform_bonus_minor ELSE 0 END;") == 0,
              "platforms keep aside exactly what they still owe");
        // Audience.
        CHECK(scalar(c, "SELECT count(*) FROM streaming_title t WHERE t.views<>(SELECT COALESCE(sum(r.views),0) FROM streaming_report r WHERE r.grant_id=t.grant_id AND r.market_id=t.market_id) "
                        "OR t.completions<>(SELECT COALESCE(sum(r.completions),0) FROM streaming_report r WHERE r.grant_id=t.grant_id AND r.market_id=t.market_id) "
                        "OR t.viewing_minutes<>(SELECT COALESCE(sum(r.viewing_minutes),0) FROM streaming_report r WHERE r.grant_id=t.grant_id AND r.market_id=t.market_id);") == 0,
              "totals are the sum of the reports");
        CHECK(scalar(c, "SELECT count(*) FROM streaming_report r JOIN rights_grant g ON g.id=r.grant_id WHERE r.period_start<g.starts_at OR r.period_end>g.ends_at;") == 0,
              "viewing only while the licence runs");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT r.period_start AS a,lag(r.period_end) OVER(PARTITION BY r.grant_id,r.market_id ORDER BY r.period_start) AS b FROM "
                        "streaming_report r) WHERE b IS NOT NULL AND a<>b;") == 0,
              "reports follow each other without gaps");
        CHECK(scalar(c, "SELECT count(*) FROM streaming_title t JOIN rights_grant g ON g.id=t.grant_id WHERE t.views>(SELECT max(s.subscribers) FROM platform_subscribers s "
                        "WHERE s.platform_id=g.grantee_id AND s.market_id=t.market_id);") == 0,
              "no more viewers than subscribers");
        // Life of a grant.
        CHECK(scalar(c, "SELECT count(*) FROM rights_grant g,career k WHERE g.state<>CASE WHEN g.starts_at>k.current_minute THEN 'signed' WHEN g.ends_at>k.current_minute THEN "
                        "'streaming' ELSE 'expired' END;") == 0,
              "licences start and end on their dates");
        CHECK(scalar(c, "SELECT count(*) FROM rights_grant g JOIN rights_market gm ON gm.grant_id=g.id JOIN release_run r ON r.movie_id=g.movie_id AND r.kind='original' JOIN release_market rm ON rm.run_id=r.id "
                        "AND rm.market_id=gm.market_id AND rm.status<>'cancelled' WHERE g.starts_at<r.release_at+" + n(ac::kMinTheatricalWindowDays * kDay) +
                        " AND g.ends_at>r.release_at;") == 0,
              "cinemas keep their window");
        CHECK(scalar(c, "SELECT count(*) FROM rights_grant g JOIN release_run r ON r.movie_id=g.movie_id AND r.status<>'cancelled' WHERE g.premiere=1 AND r.release_at<g.starts_at;") == 0,
              "a streaming premiere really is the first showing");
        CHECK(scalar(c, "SELECT count(*) FROM license_negotiation k WHERE k.status='open' AND NOT EXISTS(SELECT 1 FROM scheduled_event s WHERE s.subject_id=k.id AND "
                        "s.kind IN('license.turn','license.lapse') AND s.state='pending');") == 0,
              "open talks always have a next step");
        CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE kind='streaming.monthly_review' AND state='pending';") == 1, "one platform review ahead");
        CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE kind='streaming.weekly' AND state='pending';") <= 1, "one weekly report ahead");
        return true;
    }

    bool check_all(SqliteConnection& c, std::string& why) { return check_release_invariants(c, why) && check_streaming_invariants(c, why); }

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

    struct Saved
    {
        fs::path root;
        std::string uuid;
        std::int64_t big = 0, small = 0;             // projects: action/high and romance/micro
        std::int64_t big_movie = 0, small_movie = 0;
        std::int64_t platform = 0, other = 0;        // the home platform and another one that also operates at home
    };

    std::int64_t movie_of(SqliteConnection& c, std::int64_t project) { return scalar(c, "SELECT id FROM movie WHERE project_id=" + n(project) + ";"); }

    /** One MVP career with two finished, unreleased player films, made once per process and copied by the cases that need it. */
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
                    s->big_movie = movie_of(c, s->big);
                    s->small_movie = movie_of(c, s->small);
                    const std::string home = n(home_market(svc));
                    // Every platform reaches the home market here, so exclusivity can be tested between them.
                    CHECK(c.execute(("INSERT OR IGNORE INTO platform_market(platform_id,market_id,share_bp) SELECT company_id," + home + ",1500 FROM platform_profile;").c_str()) &&
                              c.execute(("INSERT OR IGNORE INTO platform_subscribers(platform_id,market_id,at_minute,subscribers) SELECT company_id," + home +
                                         ",(SELECT max(at_minute) FROM platform_subscribers),20000000 FROM platform_profile WHERE NOT EXISTS(SELECT 1 FROM platform_subscribers s "
                                         "WHERE s.platform_id=company_id AND s.market_id=" + home + ");").c_str()),
                          "platforms at home: " + c.last_error());
                    s->platform = scalar(c, "SELECT f.company_id FROM platform_profile f JOIN company co ON co.id=f.company_id WHERE co.home_market_id=" + home + ";");
                    s->other = scalar(c, "SELECT f.company_id FROM platform_profile f WHERE f.company_id<>" + n(s->platform) + " ORDER BY (SELECT count(*) FROM platform_market pm "
                                         "WHERE pm.platform_id=f.company_id) DESC,f.company_id LIMIT 1;");
                    CHECK(s->platform > 0 && s->other > 0, "two platforms");
                    return true;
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

    std::string code(const ac::CommandResult& r) { return r.ok ? std::string("ok") : r.error_code; }

    std::string home_language(ac::CareerService& svc) { return text_scalar(svc.writer(), "SELECT language_code FROM market WHERE id=" + n(home_market(svc)) + ";"); }

    std::string film_language(SqliteConnection& c, std::int64_t movie) { return text_scalar(c, "SELECT language_code FROM movie WHERE id=" + n(movie) + ";"); }

    std::int64_t today(ac::CareerService& svc) { return cal::start_of_day(state_of(svc).current_minute); }

    /** Exclusive home-market rights for two years; the fee is filled in by the caller. */
    ac::StudioArgs terms(ac::CareerService& svc, std::int64_t movie, std::int64_t platform, std::int64_t start_in_days = 30)
    {
        ac::StudioArgs a;
        a.movie_id = movie;
        a.platform_id = platform;
        a.markets = {home_market(svc)};
        a.languages = {film_language(svc.writer(), movie)};
        a.starts_at = today(svc) + start_in_days * kDay;
        a.months = 24;
        a.exclusive = true;
        a.payment_plan = "split";
        return a;
    }

    ac::LicenseQuote quote_of(ac::CareerService& svc, const ac::StudioArgs& a)
    {
        ac::LicenseQuote q;
        std::string e;
        if (!ac::license_quote(svc.writer(), player_of(svc), a.movie_id, a.platform_id, ac::license_terms_from(a), state_of(svc).current_minute, q, &e)) q.problem = "error: " + e;
        return q;
    }

    ac::CommandResult offer_license(ac::CareerService& svc, const ac::StudioArgs& a) { return studio(svc, ac::StudioAction::OfferLicense, a); }

    ac::CommandResult on_negotiation(ac::CareerService& svc, ac::StudioAction action, std::int64_t negotiation)
    {
        ac::StudioArgs a;
        a.negotiation_id = negotiation;
        return studio(svc, action, a);
    }

    std::string status_of(SqliteConnection& c, std::int64_t negotiation) { return text_scalar(c, "SELECT status FROM license_negotiation WHERE id=" + n(negotiation) + ";"); }
    std::string awaiting(SqliteConnection& c, std::int64_t negotiation)
    {
        return text_scalar(c, "SELECT COALESCE(awaiting,'') FROM license_negotiation WHERE id=" + n(negotiation) + ";");
    }
    std::int64_t revisions(SqliteConnection& c, std::int64_t negotiation) { return scalar(c, "SELECT count(*) FROM license_offer WHERE negotiation_id=" + n(negotiation) + ";"); }

    /** Asks for a fee no platform refuses and waits for the signature. Returns the grant (0: failed, see `why`). */
    std::int64_t sign(ac::CareerService& svc, ac::StudioArgs a, std::string& why)
    {
        SqliteConnection& c = svc.writer();
        const ac::LicenseQuote q = quote_of(svc, a);
        if (!q.problem.empty() || q.low_minor <= 0)
        {
            why = "quote: " + q.problem + " low " + n(q.low_minor);
            return 0;
        }
        a.amount_minor = q.low_minor * 9 / 10;
        const ac::CommandResult r = offer_license(svc, a);
        if (!r.ok)
        {
            why = "offer_license: " + r.error_code + " " + r.error;
            return 0;
        }
        if (!advance_until(svc, [&] { return status_of(c, r.entity_id) != "open"; }, 8, why)) return 0;
        const std::int64_t grant = scalar(c, "SELECT id FROM rights_grant WHERE negotiation_id=" + n(r.entity_id) + ";");
        if (grant <= 0) why = "not signed: " + status_of(c, r.entity_id) + " " + text_scalar(c, "SELECT reason FROM license_negotiation WHERE id=" + n(r.entity_id) + ";");
        return std::max<std::int64_t>(0, grant);
    }

    std::int64_t grant_int(SqliteConnection& c, std::int64_t grant, const std::string& column)
    {
        return scalar(c, "SELECT " + column + " FROM rights_grant WHERE id=" + n(grant) + ";");
    }
    std::string grant_text(SqliteConnection& c, std::int64_t grant, const std::string& column)
    {
        return text_scalar(c, "SELECT " + column + " FROM rights_grant WHERE id=" + n(grant) + ";");
    }

    /** Keeps the platforms from coming to the player's films, so a case controls every offer. */
    bool quiet_platforms(ac::CareerService& svc, std::string& why)
    {
        CHECK(svc.writer().execute("UPDATE scheduled_event SET due_minute=due_minute+400*1440 WHERE kind='streaming.monthly_review' AND state='pending';"), "quiet platforms");
        return true;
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

    bool ot001_bootstrap(std::string& why)
    {
        CHECK(pc::latest_career_schema_version() == 30, "migration 030 is the latest");
        const fs::path root = fresh_dir("ot001");
        std::string uuid, before;
        const std::string digest = "SELECT (SELECT group_concat(platform_id||':'||market_id||':'||share_bp) FROM platform_market)||(SELECT group_concat(subscribers) FROM platform_subscribers)"
                                   "||(SELECT group_concat(executive||genre1||genre2) FROM platform_profile)||(SELECT group_concat(adoption_bp) FROM market_streaming);";
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
            uuid = svc.open_uuid();
            SqliteConnection& c = svc.writer();
            CHECK(text_scalar(c, "SELECT version||'/'||status FROM rule_version WHERE id=21;") == "t6-streaming-1/provisional", "rules registered as provisional");
            CHECK(scalar(c, "SELECT count(*) FROM platform_profile;") == scalar(c, "SELECT count(*) FROM company_role WHERE role='ott';") &&
                      scalar(c, "SELECT count(*) FROM platform_profile;") == 5,
                  "every streaming company has a profile");
            CHECK(scalar(c, "SELECT count(*) FROM market_streaming;") == scalar(c, "SELECT count(*) FROM market;"), "every market has an adoption level");
            CHECK(scalar(c, "SELECT count(*) FROM platform_profile f JOIN company co ON co.id=f.company_id WHERE NOT EXISTS(SELECT 1 FROM platform_market pm WHERE "
                            "pm.platform_id=f.company_id AND pm.market_id=co.home_market_id);") == 0,
                  "platforms operate at home");
            CHECK(scalar(c, "SELECT count(*) FROM (SELECT sum(share_bp) AS s FROM platform_market GROUP BY market_id) WHERE s>10000 OR s<9900;") == 0, "shares of a market add up");
            CHECK(scalar(c, "SELECT count(*) FROM platform_subscribers s JOIN market_snapshot m ON m.market_id=s.market_id WHERE s.subscribers<=0 OR s.subscribers*2>m.population;") == 0,
                  "subscribers are a plausible share of the people");
            CHECK(scalar(c, "SELECT count(*) FROM license_negotiation;") == 0, "no talks on the first day");
            CHECK(inbox_count(c, "streaming.launch") == 0, "streaming is not news in 2026");
            REQUIRE(check_streaming_invariants(c, why));
            before = text_scalar(c, digest);
        }
        ac::CareerService again(root);
        std::string e;
        CHECK(again.open_career(uuid, &e), "reopen: " + e);
        SqliteConnection& c = again.writer();
        CHECK(!before.empty() && text_scalar(c, digest) == before, "reopening changes nothing");
        REQUIRE(check_streaming_invariants(c, why));
        return true;
    }

    bool ot002_rules(std::string& why)
    {
        for (std::int64_t m = ac::kMinLicenseMonths; m < ac::kMaxLicenseMonths; ++m)
        {
            CHECK(ac::license_term_bp(m + 1) >= ac::license_term_bp(m), "longer licences are worth at least as much: " + n(m));
            CHECK(ac::license_term_bp(m + 1) * m <= ac::license_term_bp(m) * (m + 1), "but less per month: " + n(m));
        }
        CHECK(ac::license_term_bp(12) == 10'000, "a year is the reference");
        for (std::int64_t d = 0; d < 1500; ++d) CHECK(ac::license_freshness_bp(d + 1) <= ac::license_freshness_bp(d), "older films are never worth more");
        CHECK(ac::license_freshness_bp(0) > 10'000 && ac::license_freshness_bp(5000) == 2'500, "library films keep a quarter");
        CHECK(ac::completion_for(10'000) <= 9'000 && ac::completion_for(0) >= 3'000 && ac::completion_for(8'000) > ac::completion_for(4'000), "better films are finished more often");
        const std::int64_t opens = 1'000 * kDay;
        CHECK(ac::cinema_after_streaming_bp(opens, 0, opens) == 10'000, "no streaming, no effect");
        CHECK(ac::cinema_after_streaming_bp(opens, opens + 56 * kDay, opens + 10 * kDay) == 10'000, "the standard window costs cinemas nothing");
        CHECK(ac::cinema_after_streaming_bp(opens, opens + 28 * kDay, opens + 10 * kDay) == 8'600, "a short window costs some audience");
        CHECK(ac::cinema_after_streaming_bp(opens, opens + 56 * kDay, opens + 56 * kDay) == 4'000, "most stay home once it streams");
        CHECK(ac::streaming_adoption_bp(5'000, 2006) == 0 && ac::streaming_adoption_bp(5'000, 1970) == 0, "nobody streams before 2007");
        for (std::int32_t y = 2006; y < 2060; ++y) CHECK(ac::streaming_adoption_bp(5'000, y + 1) >= ac::streaming_adoption_bp(5'000, y), "adoption does not fall");
        CHECK(ac::streaming_adoption_bp(5'000, 2007) > 0 && ac::streaming_adoption_bp(5'000, 2040) == 5'000, "from launch to mature");
        CHECK(ac::kPremiereBp > 10'000 && ac::kNonExclusiveBp < 10'000 && ac::kUnseenBp < 10'000, "exclusivity and certainty have a price");
        return true;
    }

    /** Copies a career without streaming activity into a file with the schema 8 (T6.1) tables. */
    bool downgrade_to_8(const fs::path& from, const fs::path& to, std::string& why)
    {
        std::string e;
        SqliteConnection c;
        CHECK(c.open(plat::utf8_from_path(to)), "open target");
        persistence::sqlite::apply_sqlite_configuration(c, persistence::sqlite::SqliteDatabaseConfig::delete_full(), nullptr, &e);
        std::vector<pc::Migration> t61(pc::career_migrations().begin(), pc::career_migrations().begin() + 8);
        CHECK(pc::migrate_career_database(c, t61, std::string(), nullptr, &e), "migrate to 8: " + e);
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
        const std::string buyers = "(SELECT company_id FROM src.ancillary_buyer)"; // T6.2 networks, labels and goods companies
        const std::map<std::string, std::string> where = {
            {"company", "id NOT IN " + buyers},
            {"company_role", "company_id NOT IN " + buyers},
            {"account", "company_id NOT IN " + buyers + " AND code NOT IN('4600','4700','5700','5800','4810','4820','4830','4840','4850','4900','5900','5950')"},
            {"journal_entry", "company_id NOT IN " + buyers},
            {"journal_line", "entry_id NOT IN(SELECT id FROM src.journal_entry WHERE company_id IN " + buyers + ")"},
            {"rule_version", "id NOT IN(21,22,23)"},
            {"scheduled_event", "kind NOT LIKE 'license.%' AND kind NOT LIKE 'streaming.%' AND kind NOT LIKE 'ancillary.%' AND kind NOT LIKE 'franchise.%'"},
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
        CHECK(scalar(c, "SELECT count(*) FROM pragma_foreign_key_check;") == 0, "the schema 8 save is consistent");
        CHECK(scalar(c, "PRAGMA user_version;") == 8, "schema 8 file");
        return true;
    }

    bool ot003_upgrade_mid_run(std::string& why)
    {
        const fs::path root9 = fresh_dir("ot003_src");
        std::string uuid;
        std::int64_t run = 0, project = 0;
        {
            ac::CareerService svc(root9);
            REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
            uuid = svc.open_uuid();
            SqliteConnection& c = svc.writer();
            // Nobody streams, as in a T6.1 game.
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
            CHECK(run_status(c, run) == "playing" && scalar(c, "SELECT count(*) FROM license_negotiation;") == 0, "a cinema run and no streaming");
        }
        const fs::path root8 = fresh_dir("ot003_t61");
        fs::create_directories(root8 / uuid);
        REQUIRE(downgrade_to_8(root9 / uuid / "career.sqlite3", root8 / uuid / "career.sqlite3", why));
        std::string digest; // the upgrade adds companies that buy other rights, and their opening capital: only what was there counts
        std::string before;
        {
            SqliteConnection c;
            CHECK(c.open(plat::utf8_from_path(root8 / uuid / "career.sqlite3")), "open schema 8");
            digest = "SELECT (SELECT count(*)||':'||sum(gross_minor)||':'||sum(sold) FROM show_day)||'/'||(SELECT count(*)||':'||sum(debit_minor) FROM journal_line WHERE company_id<=" +
                     n(scalar(c, "SELECT max(id) FROM company;")) + ")||'/'||(SELECT count(*) FROM movie)||'/'||(SELECT count(*) FROM inbox_item);";
            before = text_scalar(c, digest);
            CHECK(!before.empty(), "digest");
        }
        ac::CareerService svc(root8);
        std::string e;
        CHECK(svc.open_career(uuid, &e), "open T6.1 save: " + e);
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "PRAGMA user_version;") == 30, "upgraded to schema 30");
        CHECK(text_scalar(c, digest) == before, "nothing is lost");
        CHECK(scalar(c, "SELECT count(*) FROM platform_profile;") > 0 && scalar(c, "SELECT count(*) FROM platform_subscribers;") > 0, "platforms arrive with subscribers");
        REQUIRE(check_all(c, why));
        // The film finishes its run and can be licensed.
        REQUIRE(advance_until(svc, [&] { return run_status(c, run) == "completed"; }, 120, why));
        REQUIRE(quiet_platforms(svc, why));
        const std::int64_t movie = movie_of(c, project);
        const std::int64_t platform = scalar(c, "SELECT platform_id FROM platform_market WHERE market_id=" + n(home_market(svc)) + " ORDER BY share_bp DESC LIMIT 1;");
        if (scalar(c, "SELECT count(*) FROM rights_grant WHERE movie_id=" + n(movie) + ";") == 0)
        {
            const std::int64_t open = scalar(c, "SELECT COALESCE(max(id),0) FROM license_negotiation WHERE status='open' AND movie_id=" + n(movie) + ";");
            if (open > 0) CHECK(on_negotiation(svc, ac::StudioAction::DeclineLicense, open).ok, "clear the table");
            const std::int64_t busy = scalar(c, "SELECT count(*) FROM license_negotiation k WHERE movie_id=" + n(movie) + " AND platform_id=" + n(platform) + ";");
            if (busy > 0) REQUIRE(advance_days(svc, 31, why));
            CHECK(sign(svc, terms(svc, movie, platform), why) > 0, why);
        }
        REQUIRE(advance_days(svc, 60, why));
        REQUIRE(check_all(c, why));
        return true;
    }

    bool ot004_offer_validation(std::string& why)
    {
        const Saved* s = saved_films(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "ot004", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::uint64_t untouched = fingerprint_of(*svc);
        const ac::StudioArgs good = [&] {
            ac::StudioArgs a = terms(*svc, s->big_movie, s->platform);
            a.amount_minor = 1'000'000;
            return a;
        }();
        auto refused = [&](const std::function<void(ac::StudioArgs&)>& change, const std::string& want) {
            ac::StudioArgs a = good;
            change(a);
            const std::string got = code(offer_license(*svc, a));
            if (got != want) why = "expected " + want + ", got " + got;
            return got == want;
        };
        const std::string bad = "invalid_command";
        CHECK(refused([](auto& a) { a.movie_id = 999'999; }, "not_found"), "unknown film: " + why);
        const std::int64_t rival = scalar(c, "SELECT mv.id FROM movie mv JOIN project p ON p.id=mv.project_id WHERE p.lead_company_id<>" + kPlayer + " ORDER BY mv.id LIMIT 1;");
        CHECK(rival > 0 && refused([&](auto& a) { a.movie_id = rival; }, "not_owner"), "another studio's film: " + why);
        CHECK(refused([&](auto& a) { a.platform_id = player_of(*svc); }, bad), "a studio is not a platform: " + why);
        CHECK(refused([](auto& a) { a.amount_minor = 0; }, bad) && refused([](auto& a) { a.amount_minor = -5; }, bad), "a fee is needed: " + why);
        CHECK(refused([](auto& a) { a.markets.clear(); }, bad) && refused([](auto& a) { a.markets.push_back(a.markets[0]); }, bad) &&
                  refused([](auto& a) { a.markets = {999}; }, bad),
              "markets: " + why);
        const std::int64_t closed = scalar(c, "SELECT m.id FROM market m WHERE NOT EXISTS(SELECT 1 FROM platform_market pm WHERE pm.market_id=m.id AND pm.platform_id=" + n(s->platform) + ") LIMIT 1;");
        if (closed > 0) CHECK(refused([&](auto& a) { a.markets = {closed}; }, bad), "a market without the service: " + why);
        CHECK(refused([](auto& a) { a.languages.clear(); }, bad) && refused([](auto& a) { a.languages.push_back(a.languages[0]); }, bad) &&
                  refused([](auto& a) { a.languages = {"zz"}; }, bad),
              "languages: " + why);
        CHECK(refused([](auto& a) { a.months = 5; }, bad) && refused([](auto& a) { a.months = 61; }, bad), "length: " + why);
        CHECK(refused([&](auto& a) { a.starts_at = today(*svc) + 13 * kDay; }, bad) && refused([&](auto& a) { a.starts_at = today(*svc) + 541 * kDay; }, bad) &&
                  refused([](auto& a) { a.starts_at += 60; }, bad),
              "start date: " + why);
        CHECK(refused([](auto& a) { a.payment_plan = "later"; }, bad) && refused([](auto& a) { a.bonus_bp = 3'001; }, bad) && refused([](auto& a) { a.bonus_bp = -1; }, bad),
              "payment: " + why);
        CHECK(code(on_negotiation(*svc, ac::StudioAction::AcceptLicense, 999'999)) == "not_found" && code(on_negotiation(*svc, ac::StudioAction::DeclineLicense, 999'999)) == "not_found",
              "unknown talks");
        const std::int64_t theirs = scalar(c, "SELECT COALESCE(max(id),0) FROM license_negotiation WHERE producer_id<>" + kPlayer + " AND status='open';");
        if (theirs > 0)
        {
            CHECK(code(on_negotiation(*svc, ac::StudioAction::AcceptLicense, theirs)) == "not_owner" && code(on_negotiation(*svc, ac::StudioAction::DeclineLicense, theirs)) == "not_owner",
                  "another studio's talks");
        }
        CHECK(fingerprint_of(*svc) == untouched && inbox_count(c, "license.offer") + inbox_count(c, "license.declined") == 0, "refused commands change nothing");

        // The film a platform may not judge yet: a private screening passes on only the studio's own estimate.
        const ac::LicenseQuote blind = quote_of(*svc, good);
        CHECK(blind.problem.empty() && blind.screening_useful && !blind.screened && blind.low_minor > 0 && blind.low_minor < blind.high_minor, "a likely fee range: " + blind.problem);
        ac::StudioArgs show;
        show.movie_id = s->big_movie;
        show.platform_id = s->platform;
        const std::int64_t cash = scalar(c, "SELECT sum(debit_minor-credit_minor) FROM journal_line l JOIN account a ON a.id=l.account_id WHERE a.company_id=" + kPlayer + " AND a.code='1000';");
        const ac::CommandResult seen = studio(*svc, ac::StudioAction::LicenseScreening, show);
        CHECK(seen.ok, "screening: " + seen.error_code + " " + seen.error);
        CHECK(cash - scalar(c, "SELECT sum(debit_minor-credit_minor) FROM journal_line l JOIN account a ON a.id=l.account_id WHERE a.company_id=" + kPlayer + " AND a.code='1000';") ==
                  blind.screening_minor,
              "the screening costs what was quoted");
        CHECK(scalar(c, "SELECT impression FROM license_screening WHERE movie_id=" + n(s->big_movie) + ";") ==
                  scalar(c, "SELECT (estimate_low+estimate_high)/2 FROM screening_report WHERE movie_id=" + n(s->big_movie) + ";"),
              "the platform learns the test-screening result, not the hidden quality");
        CHECK(code(studio(*svc, ac::StudioAction::LicenseScreening, show)) == "invalid_stage", "once per platform");
        CHECK(quote_of(*svc, good).screened, "the quote knows about it");
        show.movie_id = rival;
        CHECK(code(studio(*svc, ac::StudioAction::LicenseScreening, show)) == "not_owner", "only the studio's own films");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool ot005_negotiation(std::string& why)
    {
        const Saved* s = saved_films(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "ot005", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        REQUIRE(quiet_platforms(*svc, why));
        ac::StudioArgs a = terms(*svc, s->big_movie, s->platform, 90);
        const ac::LicenseQuote q = quote_of(*svc, a);
        CHECK(q.problem.empty(), q.problem);
        // Asking a little too much, three times: counter, counter, final.
        a.amount_minor = q.high_minor * 14 / 10;
        const ac::CommandResult first = offer_license(*svc, a);
        CHECK(first.ok, "first offer: " + first.error);
        const std::int64_t talks = first.entity_id;
        CHECK(code(offer_license(*svc, a)) == "invalid_stage", "wait for the answer");
        CHECK(code(on_negotiation(*svc, ac::StudioAction::AcceptLicense, talks)) == "invalid_stage", "nobody can accept their own offer");
        std::int64_t last_fee = 0;
        for (int round = 1; round <= 3; ++round)
        {
            REQUIRE(advance_until(*svc, [&] { return awaiting(c, talks) != "platform"; }, 8, why));
            CHECK(status_of(c, talks) == "open", "round " + n(round) + ": " + text_scalar(c, "SELECT reason FROM license_negotiation WHERE id=" + n(talks) + ";"));
            const std::int64_t fee = scalar(c, "SELECT fee_minor FROM license_offer WHERE negotiation_id=" + n(talks) + " ORDER BY revision DESC LIMIT 1;");
            CHECK(fee > last_fee && fee < a.amount_minor, "each counter-offer is better, but below the asking price");
            CHECK(scalar(c, "SELECT is_final FROM license_offer WHERE negotiation_id=" + n(talks) + " ORDER BY revision DESC LIMIT 1;") == (round == 3 ? 1 : 0), "the third answer is final");
            last_fee = fee;
            if (round < 3) CHECK(offer_license(*svc, a).ok, "ask again");
        }
        CHECK(revisions(c, talks) == 6 && inbox_count(c, "license.offer") == 3, "six immutable revisions, three letters");
        CHECK(code(offer_license(*svc, a)) == "invalid_stage", "no fourth round");
        CHECK(!c.execute(("UPDATE license_offer SET fee_minor=fee_minor*2 WHERE negotiation_id=" + n(talks) + ";").c_str()) &&
                  !c.execute(("DELETE FROM license_offer WHERE negotiation_id=" + n(talks) + ";").c_str()),
              "offers cannot be rewritten");
        const ac::CommandResult signed_now = on_negotiation(*svc, ac::StudioAction::AcceptLicense, talks);
        CHECK(signed_now.ok, "accept the final offer: " + signed_now.error);
        CHECK(status_of(c, talks) == "signed" && grant_int(c, signed_now.entity_id, "fee_minor") == last_fee && inbox_count(c, "license.signed") == 1, "signed at the offered fee");
        CHECK(code(on_negotiation(*svc, ac::StudioAction::AcceptLicense, talks)) == "invalid_stage" && code(on_negotiation(*svc, ac::StudioAction::DeclineLicense, talks)) == "invalid_stage",
              "done is done");

        // An absurd fee ends the talks, and the studio has to wait before asking again.
        ac::StudioArgs b = terms(*svc, s->small_movie, s->platform, 90);
        b.amount_minor = quote_of(*svc, b).high_minor * 10;
        const ac::CommandResult absurd = offer_license(*svc, b);
        CHECK(absurd.ok, "absurd offer: " + absurd.error);
        REQUIRE(advance_until(*svc, [&] { return status_of(c, absurd.entity_id) != "open"; }, 8, why));
        CHECK(status_of(c, absurd.entity_id) == "declined" && inbox_count(c, "license.declined") == 1, "declined with a letter");
        const ac::CommandResult early = offer_license(*svc, b);
        CHECK(code(early) == "invalid_stage", "not again this week");
        CHECK(quote_of(*svc, b).problem == early.error, "the quote says so before anything is sent: " + quote_of(*svc, b).problem);
        REQUIRE(advance_days(*svc, ac::kReopenDays, why));
        b = terms(*svc, s->small_movie, s->platform, 90);
        CHECK(quote_of(*svc, b).problem.empty(), "free to ask again: " + quote_of(*svc, b).problem);
        b.amount_minor = quote_of(*svc, b).high_minor * 14 / 10;
        const ac::CommandResult again = offer_license(*svc, b);
        CHECK(again.ok, "a month later: " + again.error);
        // An unanswered counter-offer lapses.
        REQUIRE(advance_until(*svc, [&] { return awaiting(c, again.entity_id) != "platform"; }, 8, why));
        CHECK(status_of(c, again.entity_id) == "open", "a counter-offer");
        REQUIRE(advance_days(*svc, ac::kOfferValidDays + 1, why));
        CHECK(status_of(c, again.entity_id) == "expired" && inbox_count(c, "license.lapsed") == 1, "lapsed after three weeks");
        // The studio can take back its own offer.
        const ac::StudioArgs other = [&] {
            ac::StudioArgs x = terms(*svc, s->small_movie, s->other, 90);
            x.amount_minor = 5'000'000;
            return x;
        }();
        const ac::CommandResult mine = offer_license(*svc, other);
        CHECK(mine.ok && on_negotiation(*svc, ac::StudioAction::DeclineLicense, mine.entity_id).ok && status_of(c, mine.entity_id) == "withdrawn", "withdrawn: " + mine.error);
        REQUIRE(advance_days(*svc, 10, why));
        CHECK(revisions(c, mine.entity_id) == 1, "nobody answers a withdrawn offer");
        REQUIRE(check_all(c, why));
        return true;
    }

    /** Writes a grant straight into the tables, bypassing the engine. Returns whether signing it succeeded. */
    bool raw_grant(SqliteConnection& c, std::int64_t like, std::int64_t platform, bool exclusive, std::int64_t shift_days, std::int64_t market, const std::string& language)
    {
        c.execute("SAVEPOINT raw;");
        const std::string at = "(SELECT current_minute FROM career)";
        bool ok = c.execute(("INSERT INTO license_negotiation(movie_id,platform_id,producer_id,kind,opened_by,opened_at,mood_bp,status,closed_at) SELECT movie_id," + n(platform) +
                             ",grantor_id,'new','producer'," + at + ",10000,'signed'," + at + " FROM rights_grant WHERE id=" + n(like) + ";").c_str());
        const std::int64_t k = scalar(c, "SELECT last_insert_rowid();");
        ok = ok && c.execute(("INSERT INTO license_offer(negotiation_id,revision,from_side,fee_minor,currency_code,exclusive,starts_at,months,payment_plan,bonus_bp,created_at,expires_at) SELECT " +
                              n(k) + ",1,'producer',100,currency_code," + (exclusive ? "1" : "0") + ",starts_at,24,'split',0," + at + "," + at + " FROM rights_grant WHERE id=" + n(like) + ";").c_str());
        const std::int64_t o = scalar(c, "SELECT last_insert_rowid();");
        ok = ok && c.execute(("INSERT INTO rights_grant(negotiation_id,offer_id,movie_id,grantor_id,grantee_id,rights_kind,exclusive,premiere,starts_at,ends_at,signed_at,currency_code,fee_minor,"
                              "platform_currency,platform_fee_minor,payment_plan,bonus_state,expected_views,state,agreement_version,rule_version_id) SELECT " + n(k) + "," + n(o) +
                              ",movie_id,grantor_id," + n(platform) + ",'streaming'," + (exclusive ? "1" : "0") + ",0,starts_at+" + n(shift_days * kDay) + ",ends_at+" + n(shift_days * kDay) +
                              ",signed_at,currency_code,100,platform_currency,100,'split','none',1,'draft','raw',21 FROM rights_grant WHERE id=" + n(like) + ";").c_str());
        const std::int64_t g = scalar(c, "SELECT last_insert_rowid();");
        ok = ok && c.execute(("INSERT INTO rights_market VALUES(" + n(g) + "," + n(market) + ");").c_str()) &&
             c.execute(("INSERT INTO rights_language VALUES(" + n(g) + ",'" + language + "');").c_str());
        const bool written = ok;
        const bool signed_ok = ok && c.execute(("UPDATE rights_grant SET state='signed' WHERE id=" + n(g) + ";").c_str());
        c.execute("ROLLBACK TO raw;");
        c.execute("RELEASE raw;");
        return written && signed_ok;
    }

    bool ot006_exclusivity(std::string& why)
    {
        const Saved* s = saved_films(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "ot006", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        REQUIRE(quiet_platforms(*svc, why));
        const std::int64_t home = home_market(*svc);
        const std::string spoken = film_language(c, s->big_movie);
        const std::string foreign = text_scalar(c, "SELECT language_code FROM market WHERE language_code<>'" + spoken + "' ORDER BY id LIMIT 1;");
        const std::int64_t abroad = scalar(c, "SELECT market_id FROM platform_market WHERE platform_id=" + n(s->other) + " AND market_id<>" + n(home) + " ORDER BY market_id LIMIT 1;");
        CHECK(!foreign.empty() && abroad > 0, "a second language and market");

        // Rival talks about the same rights are still open when the exclusive licence is signed.
        ac::StudioArgs rival = terms(*svc, s->big_movie, s->other, 60);
        rival.amount_minor = quote_of(*svc, rival).high_minor * 14 / 10;
        const ac::CommandResult talks = offer_license(*svc, rival);
        CHECK(talks.ok, "rival talks: " + talks.error);
        const std::int64_t grant = sign(*svc, terms(*svc, s->big_movie, s->platform, 60), why);
        CHECK(grant > 0, why);
        REQUIRE(advance_days(*svc, 7, why));
        CHECK(status_of(c, talks.entity_id) == "withdrawn" || status_of(c, talks.entity_id) == "declined", "talks about sold rights end: " + status_of(c, talks.entity_id));

        const std::int64_t starts = grant_int(c, grant, "starts_at"), ends = grant_int(c, grant, "ends_at");
        auto ask = [&](std::int64_t platform, const std::function<void(ac::StudioArgs&)>& change) {
            ac::StudioArgs a = terms(*svc, s->big_movie, platform, 60);
            a.starts_at = starts;
            a.amount_minor = 1'000'000;
            change(a);
            std::string reason, e;
            ac::check_license_terms(c, a.movie_id, a.platform_id, ac::license_terms_from(a), state_of(*svc).current_minute, reason, &e);
            return reason + e;
        };
        auto none = [](ac::StudioArgs&) {};
        CHECK(ask(s->other, none).find("exclusive streaming rights") != std::string::npos, "the same rights: " + ask(s->other, none));
        CHECK(!ask(s->other, [](auto& a) { a.exclusive = false; }).empty(), "not even shared rights");
        CHECK(!ask(s->platform, none).empty(), "not twice to the same platform");
        CHECK(!ask(s->other, [&](auto& a) { a.markets.push_back(abroad); }).empty(), "not as part of a bigger territory");
        CHECK(!ask(s->other, [&](auto& a) { a.languages.push_back(foreign); }).empty(), "not as part of more languages");
        CHECK(ask(s->other, [&](auto& a) { a.markets = {abroad}; }).empty(), "another market is free: " + ask(s->other, [&](auto& a) { a.markets = {abroad}; }));
        CHECK(ask(s->other, [&](auto& a) { a.languages = {foreign}; }).empty(), "another language is free: " + ask(s->other, [&](auto& a) { a.languages = {foreign}; }));
        const ac::LicenseQuote q = quote_of(*svc, [&] { ac::StudioArgs a = terms(*svc, s->big_movie, s->other, 60); return a; }());
        const auto blocked = std::find_if(q.markets.begin(), q.markets.end(), [&](const ac::LicenseMarketOption& o) { return o.market_id == home; });
        CHECK(blocked != q.markets.end() && !blocked->blocked.empty() && !q.problem.empty(), "the dialog explains it");

        // The database refuses what the engine would refuse, whoever writes it.
        CHECK(!raw_grant(c, grant, s->other, true, 0, home, spoken), "exclusive against exclusive");
        CHECK(!raw_grant(c, grant, s->other, false, 0, home, spoken), "shared against exclusive");
        CHECK(!raw_grant(c, grant, s->other, true, (ends - starts) / kDay - 1, home, spoken), "one day of overlap");
        CHECK(raw_grant(c, grant, s->other, true, (ends - starts) / kDay, home, spoken), "the day it ends is free: " + c.last_error());
        CHECK(raw_grant(c, grant, s->other, true, 0, abroad, spoken), "another market: " + c.last_error());
        CHECK(raw_grant(c, grant, s->other, true, 0, home, foreign), "another language: " + c.last_error());
        for (const char* change : {"fee_minor=fee_minor+1", "ends_at=ends_at+1440", "starts_at=starts_at-1440", "exclusive=0", "bonus_minor=5", "grantee_id=grantor_id", "agreement_version='x'",
                                   "state='expired'", "state='draft'"})
        {
            CHECK(!c.execute(("UPDATE rights_grant SET " + std::string(change) + " WHERE id=" + n(grant) + ";").c_str()), std::string("signed terms are frozen: ") + change);
        }
        CHECK(!c.execute(("DELETE FROM rights_grant WHERE id=" + n(grant) + ";").c_str()) && !c.execute(("DELETE FROM rights_market WHERE grant_id=" + n(grant) + ";").c_str()) &&
                  !c.execute(("INSERT INTO rights_market VALUES(" + n(grant) + "," + n(abroad) + ");").c_str()) &&
                  !c.execute(("INSERT INTO rights_language VALUES(" + n(grant) + ",'" + foreign + "');").c_str()),
              "nor is the scope");

        // Shared rights: two platforms at once, but no exclusive licence on top.
        CHECK(c.execute(("UPDATE platform_subscribers SET subscribers=90000000 WHERE platform_id=" + n(s->other) + " AND market_id=" + n(home) + ";").c_str()), "a big second platform");
        ac::StudioArgs shared = terms(*svc, s->small_movie, s->platform, 40);
        shared.exclusive = false;
        const std::int64_t one = sign(*svc, shared, why);
        CHECK(one > 0, "first shared licence: " + why);
        shared.platform_id = s->other;
        const std::int64_t two = sign(*svc, shared, why);
        CHECK(two > 0, "second shared licence: " + why);
        const std::int64_t third = scalar(c, "SELECT company_id FROM platform_profile WHERE company_id NOT IN(" + n(s->platform) + "," + n(s->other) + ") ORDER BY company_id LIMIT 1;");
        ac::StudioArgs sole = terms(*svc, s->small_movie, third, 40);
        sole.amount_minor = 1'000'000;
        const ac::CommandResult late = offer_license(*svc, sole);
        CHECK(!late.ok && late.error.find("shared") != std::string::npos, "exclusive rights cannot be promised any more: " + late.error);
        CHECK(!raw_grant(c, one, third, true, 0, home, film_language(c, s->small_movie)), "nor written");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool ot007_payments(std::string& why)
    {
        const Saved* s = saved_films(why);
        if (s == nullptr) return false;
        for (const std::string plan : {"signing", "split", "instalments"})
        {
            auto svc = fork(*s, "ot007_" + plan, why);
            if (!svc) return false;
            SqliteConnection& c = svc->writer();
            REQUIRE(quiet_platforms(*svc, why));
            ac::StudioArgs a = terms(*svc, s->big_movie, s->platform);
            a.payment_plan = plan;
            const std::int64_t grant = sign(*svc, a, why);
            CHECK(grant > 0, plan + ": " + why);
            const std::int64_t fee = grant_int(c, grant, "fee_minor"), start = grant_int(c, grant, "starts_at"), at = grant_int(c, grant, "signed_at");
            const std::string pay = "FROM license_payment WHERE grant_id=" + n(grant);
            const std::int64_t parts = scalar(c, "SELECT count(*) " + pay + ";"), paid = scalar(c, "SELECT COALESCE(sum(amount_minor),0) " + pay + " AND state='paid';");
            if (plan == "signing") CHECK(parts == 1 && paid == fee, "all at once");
            if (plan == "split") CHECK(parts == 2 && paid == fee / 2 && scalar(c, "SELECT max(due_at) " + pay + ";") == start, "half and half");
            if (plan == "instalments") CHECK(parts == 4 && paid == 0 && scalar(c, "SELECT min(due_at) " + pay + ";") == start, "four from the start");
            CHECK(at < start, "signed before it starts");
            const std::string reserve = "SELECT COALESCE(sum(remaining_minor),0) FROM commitment WHERE status='open' AND source_key='license:" + n(grant) + "';";
            CHECK(scalar(c, reserve) == scalar(c, "SELECT COALESCE(sum(platform_minor),0) " + pay + " AND state='scheduled';"),
                  plan + ": the platform sets the rest aside, " + n(scalar(c, reserve)) + " of " + n(grant_int(c, grant, "platform_fee_minor")));
            CHECK(!c.execute(("UPDATE license_payment SET amount_minor=amount_minor+1 WHERE grant_id=" + n(grant) + ";").c_str()) &&
                      !c.execute(("DELETE FROM license_payment WHERE grant_id=" + n(grant) + ";").c_str()),
                  "the schedule is fixed");
            const std::string terms_now = text_scalar(c, "SELECT fee_minor||'/'||platform_fee_minor||'/'||starts_at||'/'||ends_at||'/'||expected_views FROM rights_grant WHERE id=" + n(grant) + ";");
            // Whatever the film does, the price stays: a year of enormous viewing changes nothing.
            REQUIRE(advance_to(*svc, start + kDay, why));
            CHECK(grant_text(c, grant, "state") == "streaming", "streaming on the day");
            CHECK(c.execute(("UPDATE streaming_title SET awareness=10000,interest_ppm=900000 WHERE grant_id=" + n(grant) + ";").c_str()), "a sensation");
            REQUIRE(advance_to(*svc, start + (plan == "instalments" ? 275 : 90) * kDay, why)); // the last instalment falls due after 270 days
            CHECK(scalar(c, "SELECT sum(views) FROM streaming_title WHERE grant_id=" + n(grant) + ";") > grant_int(c, grant, "expected_views") * 2, "a sensation indeed");
            CHECK(text_scalar(c, "SELECT fee_minor||'/'||platform_fee_minor||'/'||starts_at||'/'||ends_at||'/'||expected_views FROM rights_grant WHERE id=" + n(grant) + ";") == terms_now,
                  "no repricing after signing");
            CHECK(scalar(c, "SELECT sum(amount_minor) " + pay + " AND state='paid';") == fee && scalar(c, "SELECT count(*) " + pay + " AND kind='bonus';") == 0, "exactly the fee was paid");
            CHECK(scalar(c, "SELECT count(*) FROM journal_entry e JOIN journal_line l ON l.entry_id=e.id JOIN account x ON x.id=l.account_id WHERE x.code='4600' AND e.company_id=" + kPlayer +
                                " AND e.business_group='project:" + n(s->big) + "' AND l.credit_minor>0;") == parts,
                  "the film's own accounts show it");
            CHECK(scalar(c, "SELECT count(*) FROM scheduled_event s JOIN license_payment p ON p.id=s.subject_id WHERE s.kind='license.payment' AND s.state='pending' AND p.grant_id=" + n(grant) + ";") == 0,
                  "nothing left to pay");
            CHECK(scalar(c, reserve) == 0, "nor set aside");
            REQUIRE(check_all(c, why));
        }
        return true;
    }

    bool ot008_audience_and_bonus(std::string& why)
    {
        const Saved* s = saved_films(why);
        if (s == nullptr) return false;
        std::int64_t loved_views = 0, disliked_views = 0, loved_completion = 0, disliked_completion = 0;
        for (const bool loved : {true, false})
        {
            auto svc = fork(*s, loved ? "ot008_hit" : "ot008_miss", why);
            if (!svc) return false;
            SqliteConnection& c = svc->writer();
            REQUIRE(quiet_platforms(*svc, why));
            // The platform sees the same film twice; only what is on the screen differs.
            c.execute("DROP TRIGGER IF EXISTS quality_assessment_immutable;");
            const std::string change = "UPDATE quality_assessment SET overall_score=" + std::string(loved ? "9500" : "1200") + " WHERE movie_id=" + n(s->big_movie) + ";";
            if (!c.execute(change.c_str()))
            {
                const std::string trigger = text_scalar(c, "SELECT name FROM sqlite_master WHERE type='trigger' AND tbl_name='quality_assessment' AND sql LIKE '%UPDATE%' LIMIT 1;");
                CHECK(!trigger.empty() && c.execute(("DROP TRIGGER " + trigger + ";").c_str()) && c.execute(change.c_str()), "set quality: " + c.last_error());
            }
            ac::StudioArgs a = terms(*svc, s->big_movie, s->platform);
            a.bonus_bp = 2'000;
            const std::int64_t grant = sign(*svc, a, why);
            CHECK(grant > 0, why);
            const std::int64_t start = grant_int(c, grant, "starts_at"), fee = grant_int(c, grant, "fee_minor");
            CHECK(grant_int(c, grant, "bonus_minor") == fee / 5 && grant_int(c, grant, "bonus_target") > grant_int(c, grant, "expected_views"), "the target is above the forecast");
            REQUIRE(advance_to(*svc, start + ac::kReviewDays * kDay - 1, why));
            CHECK(grant_text(c, grant, "bonus_state") == "pending", "not decided yet");
            REQUIRE(advance_days(*svc, 1, why));
            const std::int64_t views = scalar(c, "SELECT sum(views) FROM streaming_title WHERE grant_id=" + n(grant) + ";");
            const bool earned = views >= grant_int(c, grant, "bonus_target");
            CHECK(grant_text(c, grant, "bonus_state") == (earned ? "earned" : "missed") && earned == loved, std::string(loved ? "loved" : "disliked") + " film: " + n(views) + " of " +
                                                                                                                n(grant_int(c, grant, "bonus_target")));
            CHECK(scalar(c, "SELECT COALESCE(sum(amount_minor),0) FROM license_payment WHERE kind='bonus' AND grant_id=" + n(grant) + ";") == (earned ? fee / 5 : 0), "the bonus");
            CHECK(inbox_count(c, "license.premiere") == 1 && inbox_count(c, "license.review") == 1, "news of the start and the first 12 weeks");
            CHECK(!c.execute(("UPDATE rights_grant SET bonus_state='" + std::string(earned ? "missed" : "earned") + "' WHERE id=" + n(grant) + ";").c_str()), "the decision stands");
            CHECK(!c.execute("UPDATE streaming_report SET views=views+1;") && !c.execute("DELETE FROM streaming_report;"), "reports are immutable");
            const std::int64_t w1 = scalar(c, "SELECT count(DISTINCT period_end) FROM streaming_report WHERE grant_id=" + n(grant) + ";");
            CHECK(w1 >= 12 && w1 <= 14, "weekly reports: " + n(w1));
            (loved ? loved_views : disliked_views) = scalar(c, "SELECT sum(views) FROM streaming_title WHERE grant_id=" + n(grant) + ";");
            (loved ? loved_completion : disliked_completion) = scalar(c, "SELECT 100*sum(completions)/sum(views) FROM streaming_title WHERE grant_id=" + n(grant) + ";");
            if (loved)
            {
                REQUIRE(advance_to(*svc, start + 300 * kDay, why));
                const std::int64_t late = scalar(c, "SELECT count(DISTINCT period_end) FROM streaming_report WHERE grant_id=" + n(grant) + " AND period_end>" + n(start + 190 * kDay) + ";");
                CHECK(late >= 3 && late <= 4, "weekly for half a year, then monthly: " + n(late));
            }
            REQUIRE(check_all(c, why));
        }
        CHECK(loved_views * 2 > disliked_views * 3 && loved_completion > disliked_completion + 20,
              "viewers follow the film itself: " + n(loved_views) + "/" + n(disliked_views) + " views, " + n(loved_completion) + "%/" + n(disliked_completion) + "% finish it");
        return true;
    }

    bool ot009_cinemas_and_premieres(std::string& why)
    {
        const Saved* s = saved_films(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "ot009", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        REQUIRE(quiet_platforms(*svc, why));
        const std::int64_t home = home_market(*svc);
        const std::int64_t release = friday_after(*svc, 35);
        // Cinemas first: streaming waits for the window.
        REQUIRE(release_at_home(*svc, s->big, release, why));
        ac::StudioArgs a = terms(*svc, s->big_movie, s->platform);
        a.starts_at = release + (ac::kMinTheatricalWindowDays - 1) * kDay;
        a.amount_minor = 1'000'000;
        ac::CommandResult r = offer_license(*svc, a);
        CHECK(!r.ok && r.error.find("Cinemas in") != std::string::npos, "inside the window: " + r.error);
        CHECK(quote_of(*svc, a).earliest_start == release + ac::kMinTheatricalWindowDays * kDay, "the dialog knows the first possible day");
        a.starts_at = release + ac::kMinTheatricalWindowDays * kDay;
        const std::int64_t early = sign(*svc, a, why);
        CHECK(early > 0 && grant_int(c, early, "premiere") == 0, "the shortest window: " + why);

        // Streaming first: a paid first showing keeps the film out of cinemas until it starts.
        ac::StudioArgs first = terms(*svc, s->small_movie, s->platform, 60);
        CHECK(quote_of(*svc, first).premiere, "an unseen film with no cinema plans is a premiere");
        ac::StudioArgs shared = first;
        shared.exclusive = false;
        CHECK(!quote_of(*svc, shared).premiere && quote_of(*svc, shared).low_minor < quote_of(*svc, first).low_minor, "which is worth more than shared rights");
        // A film can premiere at a festival or on a platform, not both.
        auto listed = [&](std::int64_t festival) {
            ac::AwardEntryOptions o;
            std::string e;
            ac::award_entry_options(c, player_of(*svc), state_of(*svc).current_minute, festival, o, &e);
            return std::any_of(o.films.begin(), o.films.end(), [&](const ac::AwardEntryOption& f) { return f.movie_id == s->small_movie; });
        };
        const std::string festivals = "SELECT COALESCE(min(e.id),0) FROM award_event e JOIN award_body b ON b.id=e.body_id WHERE b.scope='festival' AND e.status='open' AND e.opens_at>" +
                                      n(first.starts_at + kDay) + " AND e.eligible_from<=(SELECT created_at FROM movie WHERE id=" + n(s->small_movie) + ");";
        const std::int64_t festival = scalar(c, festivals);
        CHECK(festival > 0 && listed(festival), "a festival would take the film today: " + n(festival));
        const std::int64_t premiere = sign(*svc, first, why);
        CHECK(premiere > 0 && grant_int(c, premiere, "premiere") == 1, "premiere: " + why);
        CHECK(!listed(festival), "a film that streams first cannot premiere at a festival");
        const std::int64_t starts = grant_int(c, premiere, "starts_at");
        const std::int64_t d = accepting_distributor(*svc, s->small, home);
        if (d > 0)
        {
            r = plan_release(*svc, s->small, friday_after(*svc, 30), {{home, d}});
            CHECK(!r.ok && r.error.find("first showing") != std::string::npos, "no cinema before the premiere: " + r.error);
            r = plan_release(*svc, s->small, friday_after(*svc, 70), {{home, d}});
            CHECK(!r.ok, "nor at home while it streams there");
        }
        CHECK(stage_of(c, s->small) == "release_ready", "still waiting");
        // Its day is on the release calendar and on its own page: it opens on the platform, not in cinemas.
        auto coming = [&]() -> pc::QueryPage { return query(*svc, "coming_films", 0, "mine"); };
        const pc::QueryPage ahead = coming();
        const auto online = std::find_if(ahead.rows.begin(), ahead.rows.end(), [&](const pc::QueryRow& row) { return int_of(row, "movie_id") == s->small_movie; });
        CHECK(online != ahead.rows.end() && text_of(*online, "run_kind") == "streaming" && int_of(*online, "opens_at") == starts && int_of(*online, "grant_id") == premiere && text_of(*online, "platform_name") != "" && int_of(*online, "countries") >= 1,
              "the calendar shows a streaming premiere");
        CHECK(std::count_if(ahead.rows.begin(), ahead.rows.end(), [&](const pc::QueryRow& row) { return int_of(row, "movie_id") == s->big_movie; }) == 1, "a film with a cinema run is there once, whatever it has licensed");
        const pc::QueryPage profile = query(*svc, "movie_profile", s->small_movie);
        CHECK(profile.rows.size() == 1U && int_of(profile.rows[0], "streams_at") == starts && text_of(profile.rows[0], "streams_on") == text_of(*online, "platform_name"), "and so does its profile");
        REQUIRE(advance_to(*svc, starts + 600, why));
        const pc::QueryPage after = coming();
        CHECK(std::none_of(after.rows.begin(), after.rows.end(), [&](const pc::QueryRow& row) { return int_of(row, "movie_id") == s->small_movie; }), "once it streams it is no longer coming");
        CHECK(stage_of(c, s->small) == "catalogue" && grant_text(c, premiere, "state") == "streaming", "a finished release without cinemas");
        ac::StudioArgs show;
        show.movie_id = s->small_movie;
        show.platform_id = s->other;
        CHECK(code(studio(*svc, ac::StudioAction::LicenseScreening, show)) == "invalid_stage", "no secret left to show");
        REQUIRE(advance_to(*svc, release + 60 * kDay, why));
        REQUIRE(check_all(c, why));
        const std::int64_t short_window = scalar(c, "SELECT sum(sold) FROM show_day WHERE run_id=" + n(run_of(c, s->big)) + ";");

        // The same release with the standard window sells more tickets.
        auto patient = fork(*s, "ot009_std", why);
        if (!patient) return false;
        SqliteConnection& p = patient->writer();
        REQUIRE(quiet_platforms(*patient, why));
        REQUIRE(release_at_home(*patient, s->big, release, why));
        a.starts_at = release + ac::kStandardTheatricalWindowDays * kDay;
        CHECK(sign(*patient, a, why) > 0, why);
        REQUIRE(advance_to(*patient, release + 60 * kDay, why));
        const std::int64_t standard = scalar(p, "SELECT sum(sold) FROM show_day WHERE run_id=" + n(run_of(p, s->big)) + ";");
        CHECK(short_window > 0 && standard > short_window, "a short window costs tickets: " + n(short_window) + " vs " + n(standard));
        CHECK(short_window * 100 >= standard * 60, "but not most of them: " + n(short_window) + " vs " + n(standard));
        REQUIRE(check_all(p, why));
        return true;
    }

    bool ot010_expiry_and_renewal(std::string& why)
    {
        const Saved* s = saved_films(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "ot010", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        REQUIRE(quiet_platforms(*svc, why));
        ac::StudioArgs a = terms(*svc, s->big_movie, s->platform);
        a.months = 6;
        const std::int64_t grant = sign(*svc, a, why);
        CHECK(grant > 0, why);
        const std::int64_t ends = grant_int(c, grant, "ends_at");
        // The next licence can be agreed while this one still runs; it begins the minute this one ends.
        REQUIRE(advance_to(*svc, ends - 60 * kDay, why));
        a = terms(*svc, s->big_movie, s->platform);
        a.starts_at = ends;
        a.months = 12;
        const std::int64_t renewed = sign(*svc, a, why);
        CHECK(renewed > 0, "renewal: " + why);
        CHECK(text_scalar(c, "SELECT k.kind FROM license_negotiation k JOIN rights_grant g ON g.negotiation_id=k.id WHERE g.id=" + n(renewed) + ";") == "renewal", "counted as a renewal");
        CHECK(grant_int(c, renewed, "fee_minor") < grant_int(c, grant, "fee_minor") * 3, "an older film is not suddenly dear");
        REQUIRE(advance_to(*svc, ends - 1, why));
        CHECK(grant_text(c, grant, "state") == "streaming" && grant_text(c, renewed, "state") == "signed", "the last minute");
        REQUIRE(advance_to(*svc, ends, why));
        CHECK(grant_text(c, grant, "state") == "expired" && grant_text(c, renewed, "state") == "streaming", "one ends, the other begins");
        const std::int64_t total = scalar(c, "SELECT sum(views) FROM streaming_title WHERE grant_id=" + n(grant) + ";");
        CHECK(inbox_count(c, "license.ended") == 1 && total > 0, "a farewell letter with the total");
        REQUIRE(advance_days(*svc, 60, why));
        CHECK(scalar(c, "SELECT sum(views) FROM streaming_title WHERE grant_id=" + n(grant) + ";") == total && scalar(c, "SELECT sum(views) FROM streaming_title WHERE grant_id=" + n(renewed) + ";") > 0,
              "no viewing after the end; the new licence counts its own");
        // After everything has ended, the rights are the studio's again.
        REQUIRE(advance_to(*svc, grant_int(c, renewed, "ends_at") + kDay, why));
        CHECK(sign(*svc, terms(*svc, s->big_movie, s->other), why) > 0, "another platform takes over: " + why);
        CHECK(scalar(c, "SELECT lead_company_id FROM project WHERE id=" + n(s->big) + ";") == player_of(*svc), "ownership never moved");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool ot011_read_models(std::string& why)
    {
        const Saved* s = saved_films(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "ot011", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        REQUIRE(quiet_platforms(*svc, why));
        const std::int64_t home = home_market(*svc);
        CHECK(query(*svc, "platforms").total == 5 && query(*svc, "platform_markets", s->platform).total == scalar(c, "SELECT count(*) FROM platform_market WHERE platform_id=" + n(s->platform) + ";"),
              "platforms and their markets");
        CHECK(query(*svc, "license_films").total == 2, "the studio's two films");
        const std::int64_t grant = sign(*svc, terms(*svc, s->big_movie, s->platform), why);
        CHECK(grant > 0, why);
        ac::StudioArgs b = terms(*svc, s->small_movie, s->other);
        b.amount_minor = quote_of(*svc, b).high_minor * 14 / 10;
        const ac::CommandResult talks = offer_license(*svc, b);
        CHECK(talks.ok, talks.error);
        REQUIRE(advance_until(*svc, [&] { return awaiting(c, talks.entity_id) == "producer"; }, 8, why));
        const pc::QueryPage waiting = query(*svc, "license_negotiations", 0, "waiting");
        CHECK(waiting.total == 1 && int_of(waiting.rows[0], "id") == talks.entity_id && text_of(waiting.rows[0], "state") == "producer", "one offer to answer");
        CHECK(query(*svc, "license_negotiations", 0, "closed").total == 1 && query(*svc, "license_offers", talks.entity_id).total == 2, "history of the talks");
        // The calendar shows the player's own licence dates (premiere, 12-week review, end, second payment, the open offer) and nobody else's.
        std::int64_t dates = 0;
        for (const auto& row : query(*svc, "events").rows) dates += text_of(row, "kind").rfind("license.", 0) == 0 ? 1 : 0;
        CHECK(dates == 5 && scalar(c, "SELECT count(*) FROM scheduled_event WHERE state='pending' AND kind LIKE 'license.%';") > 20, "five dates of the player's own: " + n(dates));
        const pc::QueryPage calendar = query(*svc, "events");
        pc::CareerSummary header;
        CHECK(svc->summary(header, &why) && header.next_event_minute == int_of(calendar.rows[0], "due_minute") && header.next_event_kind == text_of(calendar.rows[0], "kind"),
              "the header names the calendar's next event");
        REQUIRE(advance_to(*svc, grant_int(c, grant, "starts_at") + 40 * kDay, why));
        const pc::QueryPage mine = query(*svc, "rights_grants", 0, "mine");
        CHECK(mine.total == 1 && int_of(mine.rows[0], "fee_minor") == grant_int(c, grant, "fee_minor") && int_of(mine.rows[0], "is_mine") == 1 && int_of(mine.rows[0], "views") > 0, "the studio's licence");
        const pc::QueryPage reports = query(*svc, "streaming_reports", grant);
        const std::int64_t weeks = scalar(c, "SELECT count(DISTINCT period_end) FROM streaming_report WHERE grant_id=" + n(grant) + ";");
        std::int64_t sum = 0;
        for (const auto& row : reports.rows) sum += int_of(row, "views");
        CHECK(reports.total == weeks && static_cast<std::int64_t>(reports.rows.size()) == weeks && sum == int_of(mine.rows[0], "views"),
              "one row a week that adds up: " + n(reports.total) + " of " + n(weeks));
        CHECK(query(*svc, "license_payments", grant).total == 2 && query(*svc, "movie_streaming", s->big_movie).total == 1 && query(*svc, "platform_titles", s->platform).total >= 1, "payments and titles");
        const pc::QueryPage chart = query(*svc, "streaming_chart"), local = query(*svc, "streaming_chart", 0, "", home);
        CHECK(chart.total >= 1 && local.total >= 1, "a weekly chart");
        std::int64_t last = INT64_MAX;
        for (std::size_t i = 0; i < chart.rows.size(); ++i)
        {
            CHECK(int_of(chart.rows[i], "views") <= last && int_of(chart.rows[i], "place") <= static_cast<std::int64_t>(i) + 1, "in order");
            last = int_of(chart.rows[i], "views");
        }
        // Weekly reports only: a title past its first half year reports four weeks at once.
        const std::string week = "period_end=(SELECT current_minute-current_minute%10080 FROM career) AND period_start>=period_end-10080";
        CHECK(int_of(chart.rows[0], "views") == scalar(c, "SELECT max(v) FROM (SELECT sum(views) AS v FROM streaming_report WHERE " + week + " GROUP BY grant_id);"), "the week's best");

        // What a rival or a platform keeps to itself stays hidden.
        const std::int64_t rivals = scalar(c, "SELECT count(*) FROM rights_grant WHERE grantor_id<>" + kPlayer + ";");
        const std::int64_t theirs = scalar(c, "SELECT COALESCE(max(id),0) FROM rights_grant WHERE grantor_id<>" + kPlayer + ";");
        CHECK(rivals > 0, "NPC studios license films too");
        const pc::QueryPage foreign = query(*svc, "rights_grants", theirs);
        CHECK(foreign.rows.size() == 1U, "their licences are public");
        for (const char* key : {"fee_minor", "paid_minor", "payment_plan", "bonus_minor", "bonus_target", "bonus_state", "completion_pct"})
        {
            const pc::QueryValue* v = field(foreign.rows[0], key);
            CHECK(v != nullptr && v->kind == pc::QueryValue::Kind::Null, std::string("a rival's ") + key + " is private");
        }
        CHECK(query(*svc, "streaming_reports", theirs).total == 0 && query(*svc, "license_payments", theirs).total == 0, "nor their reports and payments");
        for (const char* kind : {"platforms", "platform_markets", "license_films", "license_negotiations", "rights_grants", "streaming_chart", "license_payments"})
        {
            for (const auto& row : query(*svc, kind).rows)
            {
                for (const auto& kv : row)
                {
                    for (const char* hidden : {"mood", "expected", "satisfaction", "awareness", "interest", "quality", "platform_minor", "platform_fee"})
                    {
                        CHECK(kv.first.find(hidden) == std::string::npos, std::string(kind) + " leaks " + kv.first);
                    }
                }
            }
        }
        const std::uint64_t before = fingerprint_of(*svc);
        (void)quote_of(*svc, terms(*svc, s->small_movie, s->platform));
        CHECK(fingerprint_of(*svc) == before, "asking for a quote changes nothing");
        return true;
    }

    bool ot012_determinism(std::string& why)
    {
        const Saved* s = saved_films(why);
        if (s == nullptr) return false;
        std::vector<std::uint64_t> prints;
        for (int variant = 0; variant < 3; ++variant)
        {
            const std::string name = "ot012_" + n(variant);
            std::int64_t target = 0;
            {
                auto svc = fork(*s, name, why);
                if (!svc) return false;
                ac::StudioArgs a = terms(*svc, s->big_movie, s->platform);
                a.amount_minor = quote_of(*svc, a).low_minor * 9 / 10;
                CHECK(offer_license(*svc, a).ok, "offer");
                target = today(*svc) + 75 * kDay;
                if (variant == 0)
                {
                    while (state_of(*svc).current_minute < target) REQUIRE(advance_to(*svc, std::min(target, state_of(*svc).current_minute + kDay), why));
                }
                else
                {
                    REQUIRE(advance_to(*svc, variant == 1 ? target : target - 40 * kDay + 700, why));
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
                CHECK(scalar(svc.writer(), "SELECT count(*) FROM streaming_report;") > 0, "with viewing in between");
            }
        }
        CHECK(prints[0] != 0ULL && prints[0] == prints[1], "daily steps and one jump end in the same world");
        CHECK(prints[0] == prints[2], "save, close and reopen changes nothing");
        return true;
    }

    bool ot013_era(std::string& why)
    {
        ac::CareerService svc(fresh_dir("ot013"));
        dc::CareerSetup s = setup(dc::WorldSize::Tiny, dc::CapitalTier::Established);
        s.start_year = 2006;
        REQUIRE(create(svc, s, why));
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "SELECT count(*) FROM platform_subscribers;") == 0 && query(svc, "platforms").total == 0, "no streaming in 2006");
        REQUIRE(advance_to(svc, cal::minute_from_date(cal::CivilDate{2006, 12U, 31U}), why));
        CHECK(scalar(c, "SELECT count(*) FROM license_negotiation;") == 0 && inbox_count(c, "streaming.launch") == 0, "nor talks");
        REQUIRE(advance_to(svc, cal::minute_from_date(cal::CivilDate{2007, 1U, 2U}), why));
        CHECK(inbox_count(c, "streaming.launch") == 1 && query(svc, "platforms").total > 0, "platforms open in 2007");
        const std::int64_t first = scalar(c, "SELECT sum(subscribers) FROM platform_subscribers;");
        REQUIRE(advance_to(svc, cal::minute_from_date(cal::CivilDate{2008, 7U, 2U}), why));
        CHECK(inbox_count(c, "streaming.launch") == 1, "announced once");
        CHECK(first > 0 && scalar(c, "SELECT sum(subscribers) FROM platform_subscribers WHERE at_minute=(SELECT max(at_minute) FROM platform_subscribers);") > first * 2, "and grow quickly");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool npc_world(std::string& why, const std::string& name, std::uint32_t seed)
    {
        ac::CareerService svc(fresh_dir(name));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established, seed), why));
        SqliteConnection& c = svc.writer();
        const auto t0 = std::chrono::steady_clock::now();
        for (int month = 0; month < 26; ++month) REQUIRE(advance_days(svc, 30, why));
        const double ms = elapsed_ms(t0);
        REQUIRE(check_all(c, why));
        const std::int64_t signed_n = scalar(c, "SELECT count(*) FROM rights_grant;");
        CHECK(signed_n >= 60 && scalar(c, "SELECT count(DISTINCT grantor_id) FROM rights_grant;") >= 10, "many studios license films: " + n(signed_n));
        CHECK(scalar(c, "SELECT count(DISTINCT grantee_id) FROM rights_grant;") == 5, "every platform buys");
        CHECK(scalar(c, "SELECT count(*) FROM license_negotiation WHERE opened_by='producer';") >= 10 && scalar(c, "SELECT count(*) FROM license_negotiation WHERE kind='renewal';") >= 1, "both sides start talks, and some renew");
        CHECK(scalar(c, "SELECT count(*) FROM rights_grant WHERE state='expired';") >= 1, "licences end");
        CHECK(scalar(c, "SELECT count(*) FROM company co JOIN platform_profile f ON f.company_id=co.id WHERE co.status<>'active';") == 0, "no platform ruins itself");
        CHECK(scalar(c, "SELECT count(*) FROM license_negotiation k WHERE k.producer_id=" + kPlayer + ";") == 0 && inbox_count(c, "license.offer") == 0, "a studio without films hears nothing");
        const std::string budget = "FROM rights_grant g JOIN movie m ON m.id=g.movie_id JOIN project p ON p.id=m.project_id AND p.origin='career' JOIN project_plan pp ON pp.project_id=p.id";
        // The middle one: a handful of tiny films that became hits earn many times their budget and carry any average.
        const std::int64_t licences = scalar(c, "SELECT count(*) " + budget + ";"), average = scalar(c, "SELECT sum(g.fee_minor*1.0/pp.production_budget_minor)*100/count(*) " + budget + ";");
        CHECK(licences > 0, "licences of new films");
        const std::int64_t share = scalar(c, "SELECT g.fee_minor*100/pp.production_budget_minor " + budget + " ORDER BY g.fee_minor*1.0/pp.production_budget_minor,g.id LIMIT 1 OFFSET " + n(licences / 2) + ";");
        std::printf("       %lld licences of new films: %lld%% of the budget in the middle, %lld%% on average\n", (long long)licences, (long long)share, (long long)average);
        CHECK(share >= 5 && share <= 90, "a licence is worth a plausible part of a film's budget: " + n(share) + "%");
        // Against all a film cost, its people included. Single small films may do well; making films for the premiere fee alone must not pay.
        const std::string cost = "(pp.production_budget_minor+COALESCE((SELECT sum(k.fee_minor) FROM talent_contract k WHERE k.project_id=p.id),0))";
        const std::int64_t premieres = scalar(c, "SELECT count(*) " + budget + " AND g.premiere=1;");
        const std::int64_t paid_pct = scalar(c, "SELECT COALESCE(sum(g.fee_minor*1.0/" + cost + ")*100/count(*),0) " + budget + " AND g.premiere=1;");
        const std::int64_t best_pct = scalar(c, "SELECT COALESCE(max(g.fee_minor*1.0/" + cost + ")*100,0) " + budget + " AND g.premiere=1;");
        std::printf("       %lld streaming premieres: fees are %lld%% of a film's costs, %lld%% at best\n", (long long)premieres, (long long)paid_pct, (long long)best_pct);
        CHECK(paid_pct < 100 && best_pct <= 160, "a streaming premiere is no money machine");
        std::printf("       26 months in %.0f ms: %lld licences by %lld studios, average fee %lld%% of the budget, %lld bonuses earned, %lld missed, %lld premieres\n", ms, (long long)signed_n,
                    (long long)scalar(c, "SELECT count(DISTINCT grantor_id) FROM rights_grant;"), (long long)share, (long long)scalar(c, "SELECT count(*) FROM rights_grant WHERE bonus_state='earned';"),
                    (long long)scalar(c, "SELECT count(*) FROM rights_grant WHERE bonus_state='missed';"), (long long)scalar(c, "SELECT count(*) FROM rights_grant WHERE premiere=1;"));
        return true;
    }
    bool ot014_npc_world(std::string& why) { return npc_world(why, "ot014", 4242U); }
    bool ot015_npc_world_two(std::string& why) { return npc_world(why, "ot015", 77U); }

    // ------------------------------------------------------------------ runner

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)(std::string&);
    };

    const TestCase kTests[] = {
        {"OT-001", "platforms, markets and subscribers; reopening adds nothing", ot001_bootstrap},
        {"OT-002", "length, age, window and adoption rules", ot002_rules},
        {"OT-003", "a schema 8 save upgrades in the middle of a release, finishes and licenses the film", ot003_upgrade_mid_run},
        {"OT-004", "offers are checked: owner, film, market, language, dates, payment; private screenings", ot004_offer_validation},
        {"OT-005", "three rounds, a final offer, refusal, lapse, withdrawal and the wait before asking again", ot005_negotiation},
        {"OT-006", "exclusive rights never overlap by market, language or date, in the engine and in the database", ot006_exclusivity},
        {"OT-007", "payment plans; the fee is fixed at signing whatever the film does", ot007_payments},
        {"OT-008", "weekly and monthly reports, viewers follow the film, bonus earned or missed", ot008_audience_and_bonus},
        {"OT-009", "the theatrical window, its price, and streaming premieres", ot009_cinemas_and_premieres},
        {"OT-010", "licences end, are renewed and can go to another platform", ot010_expiry_and_renewal},
        {"OT-011", "read models: totals, chart, privacy and no hidden figures", ot011_read_models},
        {"OT-012", "daily steps, one jump and reopen give the same world with streaming", ot012_determinism},
        {"OT-013", "platforms open in 2007 and grow", ot013_era},
        {"OT-014", "NPC studios and platforms trade for 26 months", ot014_npc_world},
        {"OT-015", "and in a second world", ot015_npc_world_two},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_streaming_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
    if (argc > 1 && argv[1][0] != '\0') g_test_dir = plat::path_from_utf8(argv[1]);
    if (argc > 2) g_only = argv[2];
    fs::remove_all(g_test_dir, ec);
    fs::create_directories(g_test_dir, ec);

    int failures = 0;
    int ran = 0;
    for (const TestCase& t : kTests)
    {
        // The filter may name several ids, e.g. "OT-001,OT-002".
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
    std::printf("\n%d/%d streaming tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
