// T6.3 franchises and universes (FR-001 ..): plans that cost nothing, story order
// next to release order, characters apart from the people who play them, what
// audiences bring along from earlier films, crossovers by permission, series
// from before the career, and NPC studios using the same commands.
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally an id filter as argv[2].

#include "../../src/application/career/ancillary_rights.h"
#include "../../src/application/career/awards.h"
#include "../../src/application/career/career_service.h"
#include "../../src/application/career/career_world_builder.h"
#include "../../src/application/career/franchises.h"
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

    /** A free actor who could take over the character this star plays (T7.11: a character stays a woman or a man), but not the star. */
    std::int64_t other_lead(SqliteConnection& conn, std::int64_t star)
    {
        for (int skip = 0; skip < 60; ++skip)
        {
            const std::int64_t who = free_person(conn, "actor", skip);
            if (who <= 0) return 0;
            if (who != star && scalar(conn, "SELECT a.gender=b.gender FROM person a JOIN person b ON b.id=" + n(star) + " WHERE a.id=" + n(who) + ";") == 1) return who;
        }
        return 0;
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

    // =====================================================================
    // Franchise helpers
    // =====================================================================

    /** Rules that must hold for franchises at every committed boundary. */
    bool check_franchise_invariants(SqliteConnection& c, std::string& why)
    {
        CHECK(scalar(c, "SELECT count(*) FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id JOIN project p ON p.id=x.project_id WHERE p.lead_company_id<>f.owner_id;") == 0,
              "a franchise's films are made by its owner");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT 1 FROM franchise_film GROUP BY franchise_id,continuity,story_order HAVING count(*)>1);") == 0, "one place in the story for each film");
        CHECK(scalar(c, "SELECT count(*) FROM franchise_film x JOIN franchise_film b ON b.id=x.follows_id WHERE b.franchise_id<>x.franchise_id;") == 0, "films grow out of their own franchise");
        CHECK(scalar(c, "SELECT count(*) FROM franchise f WHERE f.standing IS NOT (SELECT s.after_standing FROM franchise_standing s WHERE s.franchise_id=f.id ORDER BY s.id DESC LIMIT 1);") == 0,
              "standing is what its history says");
        CHECK(scalar(c, "SELECT count(*) FROM franchise_standing s JOIN franchise_standing z ON z.franchise_id=s.franchise_id AND z.id=(SELECT min(q.id) FROM franchise_standing q "
                        "WHERE q.franchise_id=s.franchise_id AND q.id>s.id) WHERE z.before_standing IS NOT s.after_standing;") == 0,
              "a history without gaps");
        CHECK(scalar(c, "SELECT count(*) FROM franchise_standing s JOIN franchise_film x ON x.id=s.film_id LEFT JOIN movie m ON m.project_id=x.project_id WHERE s.reason='film' AND m.id IS NULL;") == 0,
              "only finished films are judged");
        CHECK(scalar(c, "SELECT count(*) FROM project_character pc JOIN franchise_film x ON x.project_id=pc.project_id JOIN story_character s ON s.id=pc.character_id "
                        "WHERE s.franchise_id<>x.franchise_id AND s.franchise_id<>COALESCE(x.partner_id,0);") == 0,
              "characters come from the franchises of the film");
        CHECK(scalar(c, "SELECT count(*) FROM project_character pc JOIN movie m ON m.project_id=pc.project_id JOIN talent_contract k ON k.project_role_id=pc.project_role_id AND k.status<>'terminated' "
                        "WHERE NOT EXISTS(SELECT 1 FROM character_appearance a WHERE a.movie_id=m.id AND a.character_id=pc.character_id AND a.person_id=k.person_id);") == 0,
              "a finished film records who played whom");
        CHECK(scalar(c, "SELECT count(*) FROM character_appearance a WHERE a.role_kind<>'cameo' AND NOT EXISTS(SELECT 1 FROM movie_credit mc WHERE mc.movie_id=a.movie_id AND mc.person_id=a.person_id "
                        "AND mc.role_kind=a.role_kind);") == 0,
              "and the credits agree");
        CHECK(scalar(c, "SELECT count(*) FROM project_plan pl JOIN project p ON p.id=pl.project_id WHERE pl.origin_kind='franchise' AND p.stage<>'cancelled' "
                        "AND NOT EXISTS(SELECT 1 FROM franchise_film x WHERE x.project_id=p.id);") == 0,
              "every such project has its place");
        CHECK(scalar(c, "SELECT count(*) FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id JOIN franchise o ON o.id=x.partner_id JOIN project_plan pl ON pl.project_id=x.project_id "
                        "WHERE o.owner_id<>f.owner_id AND pl.greenlit_at IS NOT NULL AND NOT EXISTS(SELECT 1 FROM crossover_permit k WHERE k.film_id=x.id AND k.state='used');") == 0,
              "no greenlight with borrowed characters without permission");
        CHECK(scalar(c, "SELECT count(*) FROM crossover_permit k WHERE k.signed_at>=(SELECT detail_from FROM archive_rule) AND (k.fee_minor<>(SELECT COALESCE(sum(l.credit_minor),0) FROM journal_entry e JOIN journal_line l ON l.entry_id=e.id JOIN account a "
                        "ON a.id=l.account_id WHERE e.business_group='crossover:'||k.id AND e.company_id=k.owner_id AND a.code='4850') OR k.holder_fee_minor<>(SELECT COALESCE(sum(l.debit_minor),0) "
                        "FROM journal_entry e JOIN journal_line l ON l.entry_id=e.id JOIN account a ON a.id=l.account_id WHERE e.business_group='crossover:'||k.id AND e.company_id=k.holder_id AND a.code='5900'));") == 0,
              "a signed fee is booked once on each side");
        CHECK(scalar(c, "SELECT count(*) FROM crossover_talk t WHERE t.status='open' AND NOT EXISTS(SELECT 1 FROM scheduled_event e WHERE e.kind='franchise.lapse' AND e.subject_id=t.id AND e.state='pending');") == 0,
              "open talks end some day");
        CHECK(scalar(c, "SELECT count(*) FROM audience_snapshot WHERE awareness NOT BETWEEN 0 AND 10000 OR anticipation NOT BETWEEN 0 AND 10000;") == 0, "interest within range");
        return true;
    }

    bool check_all(SqliteConnection& c, std::string& why) { return check_release_invariants(c, why) && check_franchise_invariants(c, why); }

    std::int64_t film_int(SqliteConnection& c, std::int64_t film, const std::string& column) { return scalar(c, "SELECT COALESCE(" + column + ",0) FROM franchise_film WHERE id=" + n(film) + ";"); }
    std::int64_t standing_of(SqliteConnection& c, std::int64_t franchise) { return scalar(c, "SELECT COALESCE(standing,-1) FROM franchise WHERE id=" + n(franchise) + ";"); }
    std::int64_t cash_of(ac::CareerService& svc, std::int64_t company)
    {
        std::int64_t cash = 0;
        pc::cash_balance(svc.writer(), company, text_scalar(svc.writer(), "SELECT operating_currency FROM company WHERE id=" + n(company) + ";"), cash, nullptr);
        return cash;
    }

    ac::CommandResult found(ac::CareerService& svc, const std::string& name, std::int64_t movie = 0, const std::string& hero = "", const std::string& theme = "")
    {
        ac::StudioArgs a;
        a.title = name;
        a.logline = theme;
        a.movie_id = movie;
        a.hero = hero;
        return studio(svc, ac::StudioAction::CreateFranchise, a);
    }
    ac::StudioArgs film_plan(std::int64_t franchise, const std::string& title, const std::string& relation, std::int64_t follows = 0, const std::string& genre = "")
    {
        ac::StudioArgs a;
        a.franchise_id = franchise;
        a.title = title;
        a.relation = relation;
        a.follows_id = follows;
        a.genre = genre;
        return a;
    }
    ac::CommandResult plan_film(ac::CareerService& svc, const ac::StudioArgs& a) { return studio(svc, ac::StudioAction::PlanFilm, a); }
    ac::CommandResult on_film(ac::CareerService& svc, ac::StudioAction action, std::int64_t film, const std::string& tier = "")
    {
        ac::StudioArgs a;
        a.film_id = film;
        a.budget_tier = tier;
        return studio(svc, action, a);
    }
    ac::CommandResult add_character(ac::CareerService& svc, std::int64_t franchise, const std::string& name, std::int64_t movie = 0, std::int64_t person = 0)
    {
        ac::StudioArgs a;
        a.franchise_id = franchise;
        a.title = name;
        a.movie_id = movie;
        a.person_id = person;
        return studio(svc, ac::StudioAction::AddCharacter, a);
    }
    ac::CommandResult cast_character(ac::CareerService& svc, std::int64_t role, std::int64_t character)
    {
        ac::StudioArgs a;
        a.role_id = role;
        a.character_id = character;
        return studio(svc, ac::StudioAction::CastCharacter, a);
    }
    std::int64_t character_in(SqliteConnection& c, std::int64_t project, const std::string& kind, int billing)
    {
        return scalar(c, "SELECT COALESCE((SELECT character_id FROM project_character WHERE project_role_id=" + n(role_of(c, project, kind, billing)) + "),0);");
    }
    std::int64_t interest(SqliteConnection& c, std::int64_t project, std::int64_t market, const std::string& column)
    {
        return scalar(c, "SELECT COALESCE((SELECT " + column + " FROM audience_snapshot WHERE project_id=" + n(project) + " AND market_id=" + n(market) + " ORDER BY id DESC LIMIT 1),0);");
    }

    struct Saved
    {
        fs::path root;
        std::string uuid;
        std::int64_t big = 0, small = 0; // projects: adventure/high, released at home; drama/low, unreleased
        std::int64_t big_movie = 0, small_movie = 0;
        std::int64_t franchise = 0, first = 0, hero = 0, star = 0; // "Comet Cycle", its first film, its leading character and the actor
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


    /** One MVP career with a finished run and a franchise founded on that film, made once per process and copied by the cases that need it. */
    std::unique_ptr<Saved> g_saved;
    const Saved* saved_franchise(std::string& why)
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
            s->big = create_project(svc, "Copper Comet", "adventure", "high", why);
            s->small = create_project(svc, "Paper Foxes", "drama", "low", why);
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
            REQUIRE(produce(svc, s->big, why) && produce(svc, s->small, why));
            s->big_movie = movie_of(c, s->big);
            s->small_movie = movie_of(c, s->small);
            REQUIRE(release_at_home(svc, s->big, friday_after(svc, 21), why));
            const std::int64_t run = run_of(c, s->big);
            REQUIRE(advance_until(svc, [&] { return run_status(c, run) == "completed"; }, 200, why));
            const ac::CommandResult f = found(svc, "Comet Cycle", s->big_movie, "Ilya Brand", "Small people against the sky");
            CHECK(f.ok, "found: " + f.error);
            s->franchise = f.entity_id;
            s->first = scalar(c, "SELECT id FROM franchise_film WHERE franchise_id=" + n(s->franchise) + ";");
            s->hero = scalar(c, "SELECT id FROM story_character WHERE franchise_id=" + n(s->franchise) + ";");
            s->star = scalar(c, "SELECT person_id FROM movie_credit WHERE movie_id=" + n(s->big_movie) + " AND role_kind='lead_actor';");
            return true;
        }();
        if (!ok) return nullptr;
        g_saved = std::move(s);
        return g_saved.get();
    }

    /** Another studio's best-known franchise. */
    std::int64_t rival_franchise(SqliteConnection& c, int skip = 0)
    {
        return scalar(c, "SELECT f.id FROM franchise f JOIN company co ON co.id=f.owner_id WHERE f.owner_id<>" + kPlayer + " AND co.status='active' ORDER BY f.standing DESC,f.id LIMIT 1 OFFSET " + n(skip) + ";");
    }

    // =====================================================================
    // Tests
    // =====================================================================

    bool fr001_history(std::string& why)
    {
        CHECK(pc::latest_career_schema_version() == 27, "migration 024 is the latest");
        const fs::path root = fresh_dir("fr001");
        std::string uuid;
        std::uint64_t print = 0;
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
            uuid = svc.open_uuid();
            SqliteConnection& c = svc.writer();
            const std::int64_t all = scalar(c, "SELECT count(*) FROM franchise;");
            CHECK(all >= 5 && all <= 10, "a handful of series from before the career: " + n(all));
            CHECK(scalar(c, "SELECT count(*) FROM franchise WHERE origin<>'generated_history' OR standing IS NULL OR owner_id=" + kPlayer + ";") == 0, "none of them the player's");
            CHECK(scalar(c, "SELECT count(*) FROM franchise f WHERE (SELECT count(*) FROM franchise_film x WHERE x.franchise_id=f.id)<2;") == 0, "two films or more");
            CHECK(scalar(c, "SELECT count(*) FROM franchise_film x JOIN franchise_film b ON b.id=x.follows_id JOIN movie m ON m.project_id=x.project_id JOIN movie o ON o.project_id=b.project_id "
                            "JOIN historical_release h ON h.movie_id=m.id JOIN historical_release g ON g.movie_id=o.id WHERE h.released_at<=g.released_at OR x.story_order<=b.story_order;") == 0,
                  "sequels came later");
            CHECK(scalar(c, "SELECT count(*) FROM franchise_film x JOIN movie m ON m.project_id=x.project_id JOIN project p ON p.id=x.project_id JOIN franchise_film b ON b.franchise_id=x.franchise_id AND "
                            "b.relation='original' WHERE m.title<>x.title OR p.working_title<>x.title OR substr(m.title,1,length(b.title))<>b.title;") == 0,
                  "and are named after the first film");
            CHECK(scalar(c, "SELECT count(*) FROM franchise_film x JOIN movie m ON m.project_id=x.project_id WHERE NOT EXISTS(SELECT 1 FROM character_appearance a JOIN movie_credit mc ON mc.movie_id=a.movie_id "
                            "AND mc.person_id=a.person_id AND mc.role_kind='lead_actor' AND mc.billing_order=1 WHERE a.movie_id=m.id) "
                            "AND (SELECT p.gender FROM movie_credit k JOIN person p ON p.id=k.person_id WHERE k.movie_id=m.id AND k.role_kind='lead_actor' AND k.billing_order=1)=(SELECT s.gender FROM story_character s WHERE s.franchise_id=x.franchise_id LIMIT 1);") == 0,
                  "with the lead of each film as the hero");
            CHECK(scalar(c, "SELECT count(*) FROM character_appearance a JOIN story_character s ON s.id=a.character_id JOIN person p ON p.id=a.person_id WHERE s.gender IS NULL OR s.gender<>p.gender;") == 0, "who is always a woman or always a man");
            CHECK(scalar(c, "SELECT count(*) FROM rule_version WHERE id=23 AND status='provisional';") == 1, "a provisional rule version");
            REQUIRE(check_all(c, why));
            const pc::QueryPage page = query(svc, "franchises");
            for (const auto& row : page.rows)
            {
                std::printf("       %-34s %lld films, standing %lld, %s: %s\n", text_of(row, "name").c_str(), (long long)int_of(row, "films"), (long long)int_of(row, "standing"),
                            text_of(row, "owner_name").c_str(), text_scalar(c, "SELECT group_concat(title,' / ') FROM (SELECT title FROM franchise_film WHERE franchise_id=" + n(int_of(row, "id")) + " ORDER BY story_order);").c_str());
            }
            print = fingerprint_of(svc);
        }
        ac::CareerService again(root);
        std::string e;
        CHECK(again.open_career(uuid, &e), "reopen: " + e);
        CHECK(fingerprint_of(again) == print, "reopening adds nothing");
        return true;
    }

    bool fr002_rules(std::string& why)
    {
        using R = ac::FilmRelation;
        for (R r : ac::kAllRelations)
        {
            R back = R::Original;
            CHECK(ac::parse_relation(ac::relation_code(r), back) && back == r, "names of relations");
        }
        R none = R::Sequel;
        CHECK(!ac::parse_relation("remake", none), "a remake is not a relation");
        // Fatigue: fades over two years, less for a loved franchise, a spin-off or a crossover.
        std::int64_t last = 1'000'000;
        for (std::int64_t d = 0; d <= ac::kFatigueDays; d += 30)
        {
            const std::int64_t f = ac::fatigue_from(d, ac::kNeutralStanding, R::Sequel);
            CHECK(f <= last && f >= 0, "fatigue fades");
            last = f;
        }
        CHECK(ac::fatigue_from(0, 5'000, R::Sequel) == ac::kFatigueMax && ac::fatigue_from(ac::kFatigueDays, 5'000, R::Sequel) == 0 && ac::fatigue_from(-1, 5'000, R::Sequel) == 0, "from full to nothing");
        CHECK(ac::fatigue_from(100, 9'000, R::Sequel) < ac::fatigue_from(100, 3'000, R::Sequel) && ac::fatigue_from(100, 5'000, R::SpinOff) < ac::fatigue_from(100, 5'000, R::Sequel), "a loved world tires less");
        // Standing: the first film sets it, later ones move it, a reboot starts nearer the middle.
        CHECK(ac::standing_after(std::nullopt, 7'000, R::Original) == 7'000 && ac::standing_after(6'000, 8'000, R::Sequel) == 7'000 && ac::standing_after(6'000, 8'000, R::SpinOff) == 6'500, "a weighted verdict");
        CHECK(ac::standing_after(2'000, 6'000, R::Reboot) > ac::standing_after(2'000, 6'000, R::Sequel) && ac::standing_after(9'000, 6'000, R::Reboot) < ac::standing_after(9'000, 6'000, R::Sequel), "a reboot forgets");
        CHECK(ac::standing_after(100, -50, R::Sequel) >= 0 && ac::standing_after(9'900, 20'000, R::Sequel) <= 10'000, "within range");
        // Goods, scenes after the credits, and the price of a crossover.
        CHECK(ac::franchise_goods_bp(std::nullopt, 5) == 10'000 && ac::franchise_goods_bp(9'000, 1) == 10'000 && ac::franchise_goods_bp(3'000, 5) == 10'000 && ac::franchise_goods_bp(8'000, 3) == 11'000 &&
                  ac::franchise_goods_bp(10'000, 40) == 13'000,
              "goods of a series sell better, up to a limit");
        CHECK(ac::teaser_buzz(2'000, false) == 0 && ac::teaser_buzz(7'000, true) == ac::teaser_buzz(7'000, false) + ac::kCameoBuzz && ac::teaser_buzz(10'000, true) <= ac::kMaxBuzz, "a tease works after a good film");
        CHECK(ac::crossover_value(0, std::nullopt) == ac::kCrossoverBaseTickets && ac::crossover_value(1'000'000, 8'000) > ac::crossover_value(1'000'000, 4'000) &&
                  ac::crossover_value(1'000'000'000, 9'000) == ac::kCrossoverMaxTickets,
              "famous characters cost more");
        CHECK(ac::crossover_trust_bp(0) == 13'000 && ac::crossover_trust_bp(1'000) == 12'000 && ac::crossover_trust_bp(3'000) == 10'000 && ac::crossover_trust_bp(9'000) == 10'000, "and more for an unknown studio");
        CHECK(ac::relation_pull_pct(R::Original) == 0 && ac::relation_pull_pct(R::SpinOff) < ac::relation_pull_pct(R::Sequel), "the first film brings nobody along");
        return true;
    }

    /** Copies a career into a file with the schema 10 (other rights) tables, without franchises. */
    bool downgrade_to_10(const fs::path& from, const fs::path& to, std::string& why)
    {
        std::string e;
        SqliteConnection c;
        CHECK(c.open(plat::utf8_from_path(to)), "open target");
        persistence::sqlite::apply_sqlite_configuration(c, persistence::sqlite::SqliteDatabaseConfig::delete_full(), nullptr, &e);
        std::vector<pc::Migration> t62(pc::career_migrations().begin(), pc::career_migrations().begin() + 10);
        CHECK(pc::migrate_career_database(c, t62, std::string(), nullptr, &e), "migrate to 10: " + e);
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
        const std::map<std::string, std::string> where = {
            {"account", "code<>'4850'"},
            {"rule_version", "id<>23"},
            {"scheduled_event", "kind NOT LIKE 'franchise.%'"},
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
        CHECK(scalar(c, "SELECT count(*) FROM pragma_foreign_key_check;") == 0, "the schema 10 save is consistent: " + text_scalar(c, "SELECT \"table\"||' to '||parent||', '||count(*) FROM pragma_foreign_key_check;"));
        CHECK(scalar(c, "PRAGMA user_version;") == 10, "schema 10 file");
        return true;
    }


    bool fr003_upgrade(std::string& why)
    {
        const fs::path root11 = fresh_dir("fr003_src");
        std::string uuid;
        std::int64_t project = 0;
        for (std::uint32_t seed = 2026U; project == 0 && seed < 2036U; ++seed)
        {
            ac::CareerService svc(root11);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, seed), why));
            uuid = svc.open_uuid();
            SqliteConnection& c = svc.writer();
            project = create_project(svc, "Paper Lanterns", "action", "low", why);
            CHECK(project != 0, why);
            REQUIRE(staff_core(svc, project, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
            REQUIRE(advance_days(svc, 60, why));
            // A game of that version knew no lent characters and no returns to cinemas: a world in which a rival already has one does not do.
            if (scalar(c, "SELECT (SELECT count(*) FROM journal_line l JOIN account a ON a.id=l.account_id WHERE a.code='4850')+(SELECT count(*) FROM release_run WHERE kind='re_release' AND status NOT IN('planned','cancelled'));") > 0) project = 0;
        }
        CHECK(project != 0, "a world without a crossover and without a return");
        const fs::path root10 = fresh_dir("fr003_t62");
        fs::create_directories(root10 / uuid);
        REQUIRE(downgrade_to_10(root11 / uuid / "career.sqlite3", root10 / uuid / "career.sqlite3", why));
        const std::string digest = "SELECT (SELECT group_concat(title,'|') FROM (SELECT title FROM movie ORDER BY id))||'/'||(SELECT group_concat(working_title,'|') FROM (SELECT working_title FROM project ORDER BY id))||'/'||"
                                   "(SELECT count(*)||':'||sum(debit_minor) FROM " + std::string(older_saves::kLines) + ")||'/'||(SELECT count(*)||':'||COALESCE(sum(awareness),0)||':'||COALESCE(sum(anticipation),0) FROM audience_snapshot)||'/'||"
                                   "(SELECT count(*)||':'||sum(production_budget_minor)||':'||count(greenlit_at) FROM project_plan);";
        std::string before;
        {
            SqliteConnection c;
            CHECK(c.open(plat::utf8_from_path(root10 / uuid / "career.sqlite3")), "open schema 10");
            before = text_scalar(c, digest);
            CHECK(!before.empty(), "digest");
        }
        ac::CareerService svc(root10);
        std::string e;
        CHECK(svc.open_career(uuid, &e), "open older save: " + e);
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "PRAGMA user_version;") == 27, "upgraded to schema 24");
        CHECK(text_scalar(c, digest) == before, "every title, entry, plan and snapshot is as it was");
        CHECK(scalar(c, "SELECT count(*) FROM franchise WHERE origin='generated_history';") >= 5, "series are found among the old films");
        REQUIRE(check_all(c, why));
        REQUIRE(produce(svc, project, why));
        const ac::CommandResult f = found(svc, "Lantern Tales", movie_of(c, project), "Tamsin Vale");
        CHECK(f.ok, f.error);
        CHECK(plan_film(svc, film_plan(f.entity_id, "Paper Lanterns 2", "sequel")).ok, "and the studio can go on from there");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool fr004_founding(std::string& why)
    {
        const Saved* s = saved_franchise(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "fr004", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        CHECK(standing_of(c, s->franchise) == scalar(c, "SELECT audience_score*100 FROM public_release WHERE movie_id=" + n(s->big_movie) + ";"), "standing starts with what audiences said");
        CHECK(scalar(c, "SELECT person_id FROM character_appearance WHERE movie_id=" + n(s->big_movie) + " AND character_id=" + n(s->hero) + ";") == s->star, "the lead played the hero");
        const std::int64_t theirs = scalar(c, "SELECT mv.id FROM movie mv JOIN project p ON p.id=mv.project_id WHERE p.lead_company_id<>" + kPlayer + " ORDER BY mv.id LIMIT 1;");
        const std::uint64_t print = fingerprint_of(*svc);
        CHECK(code(found(*svc, "  ")) == "invalid_command" && code(found(*svc, std::string(61, 'x'))) == "invalid_command" && code(found(*svc, "Night\nBus")) == "invalid_command", "names");
        CHECK(code(found(*svc, "comet cycle")) == "invalid_command", "a name is taken once, whatever its letters");
        CHECK(code(found(*svc, "Foxes", s->small_movie, std::string(49, 'x'))) == "invalid_command" && code(found(*svc, "Foxes", 0, "", std::string(241, 'x'))) == "invalid_command", "characters and themes");
        CHECK(code(found(*svc, "Other", theirs)) == "not_owner" && code(found(*svc, "Other", 999'999)) == "not_found", "one's own films");
        CHECK(code(found(*svc, "Second Cycle", s->big_movie)) == "invalid_command", "a film belongs to one franchise");
        CHECK(fingerprint_of(*svc) == print, "refusals change nothing");
        // An unreleased film can start one; it has no standing yet.
        const ac::CommandResult foxes = found(*svc, "Foxes", s->small_movie, "Old Mara");
        CHECK(foxes.ok && standing_of(c, foxes.entity_id) == -1, foxes.error);
        // Characters: named parts of finished films, one name each.
        const ac::CommandResult kid = add_character(*svc, s->franchise, "Pim");
        CHECK(kid.ok, kid.error);
        CHECK(code(add_character(*svc, s->franchise, "PIM")) == "invalid_command" && code(add_character(*svc, s->franchise, " ")) == "invalid_command", "one name each");
        CHECK(code(add_character(*svc, s->franchise, "Zed", s->big_movie, s->star)) == "invalid_command", "the star already has a part there");
        CHECK(code(add_character(*svc, s->franchise, "Zed", s->small_movie, s->star)) == "invalid_command", "a film of this franchise only");
        CHECK(code(add_character(*svc, rival_franchise(c), "Zed")) == "not_owner", "nobody else's franchise");
        const ac::CommandResult plain = found(*svc, "Quiet Worlds");
        CHECK(plain.ok && scalar(c, "SELECT count(*) FROM franchise_film WHERE franchise_id=" + n(plain.entity_id) + ";") == 0, "a universe can start as an idea");
        for (int i = 0; i < ac::kMaxPhases; ++i)
        {
            ac::StudioArgs a;
            a.franchise_id = plain.entity_id;
            a.title = "Phase " + n(i + 1);
            CHECK(studio(*svc, ac::StudioAction::AddPhase, a).ok, "phase " + n(i + 1));
        }
        ac::StudioArgs more;
        more.franchise_id = plain.entity_id;
        more.title = "One too many";
        CHECK(code(studio(*svc, ac::StudioAction::AddPhase, more)) == "invalid_command", "eight phases");
        CHECK(!c.execute(("DELETE FROM franchise WHERE id=" + n(plain.entity_id) + ";").c_str()), "a franchise is a permanent record");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool fr005_plans(std::string& why)
    {
        const Saved* s = saved_franchise(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "fr005", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t me = player_of(*svc), cash = cash_of(*svc, me);
        const std::int64_t entries = scalar(c, "SELECT count(*) FROM journal_entry WHERE company_id=" + kPlayer + ";"), projects = scalar(c, "SELECT count(*) FROM project WHERE lead_company_id=" + kPlayer + ";");
        ac::StudioArgs phase;
        phase.franchise_id = s->franchise;
        phase.title = "The Long Night";
        const ac::CommandResult p1 = studio(*svc, ac::StudioAction::AddPhase, phase);
        CHECK(p1.ok, p1.error);
        ac::StudioArgs a = film_plan(s->franchise, "Copper Comet 2", "sequel");
        a.phase_id = p1.entity_id;
        const ac::CommandResult two = plan_film(*svc, a);
        CHECK(two.ok, two.error);
        const ac::CommandResult three = plan_film(*svc, film_plan(s->franchise, "Copper Comet 3", "sequel"));
        const ac::CommandResult dawn = plan_film(*svc, film_plan(s->franchise, "Copper Comet: Dawn", "prequel", s->first));
        const ac::CommandResult pim = plan_film(*svc, film_plan(s->franchise, "Pim Alone", "spin_off", two.entity_id, "comedy"));
        const ac::CommandResult again = plan_film(*svc, film_plan(s->franchise, "Copper Comet", "reboot"));
        CHECK(three.ok && dawn.ok && pim.ok && again.ok, three.error + dawn.error + pim.error + again.error);
        const std::string story = "SELECT group_concat(title,' > ') FROM (SELECT title FROM franchise_film WHERE franchise_id=" + n(s->franchise) + " AND continuity=1 ORDER BY story_order);";
        CHECK(text_scalar(c, story) == "Copper Comet: Dawn > Copper Comet > Copper Comet 2 > Pim Alone > Copper Comet 3", "the order of the story: " + text_scalar(c, story));
        CHECK(film_int(c, again.entity_id, "continuity") == 2 && film_int(c, again.entity_id, "story_order") == 1, "a reboot tells it anew");
        CHECK(film_int(c, three.entity_id, "follows_id") == two.entity_id && text_scalar(c, "SELECT genre_code FROM franchise_film WHERE id=" + n(three.entity_id) + ";") == "adventure" &&
                  text_scalar(c, "SELECT genre_code FROM franchise_film WHERE id=" + n(pim.entity_id) + ";") == "comedy",
              "defaults and choices");
        // None of it costs anything or starts a film, however long it takes.
        CHECK(cash_of(*svc, me) == cash && scalar(c, "SELECT count(*) FROM journal_entry WHERE company_id=" + kPlayer + ";") == entries &&
                  scalar(c, "SELECT count(*) FROM project WHERE lead_company_id=" + kPlayer + ";") == projects,
              "plans spend nothing");
        CHECK(on_film(*svc, ac::StudioAction::AnnounceFilm, two.entity_id).ok && code(on_film(*svc, ac::StudioAction::AnnounceFilm, two.entity_id)) == "invalid_command", "announced once");
        REQUIRE(advance_days(*svc, 120, why));
        CHECK(scalar(c, "SELECT count(*) FROM project WHERE lead_company_id=" + kPlayer + ";") == projects &&
                  scalar(c, "SELECT count(*) FROM journal_entry e WHERE e.company_id=" + kPlayer + " AND e.business_group LIKE 'project:%' AND e.at_minute>=(SELECT current_minute-120*1440 FROM career);") == 0,
              "and never start by themselves");
        // Checks.
        CHECK(code(plan_film(*svc, film_plan(s->franchise, "Another First", "original"))) == "invalid_command", "one first film");
        CHECK(code(plan_film(*svc, film_plan(s->franchise, "", "sequel"))) == "invalid_command" && code(plan_film(*svc, film_plan(s->franchise, "X", "sidequel"))) == "invalid_command" &&
                  code(plan_film(*svc, film_plan(s->franchise, "X", "sequel", 0, "opera"))) == "invalid_command",
              "title, relation and genre");
        CHECK(code(plan_film(*svc, film_plan(rival_franchise(c), "X", "sequel"))) == "not_owner", "one's own franchise");
        CHECK(code(plan_film(*svc, film_plan(s->franchise, "X", "sequel", scalar(c, "SELECT id FROM franchise_film WHERE franchise_id=" + n(rival_franchise(c)) + " LIMIT 1;")))) == "invalid_command", "one's own films");
        a = film_plan(s->franchise, "X", "sequel");
        a.partner_id = rival_franchise(c);
        CHECK(code(plan_film(*svc, a)) == "invalid_command", "a second franchise only in a crossover");
        a.relation = "crossover";
        a.partner_id = s->franchise;
        CHECK(code(plan_film(*svc, a)) == "invalid_command", "not with itself");
        const ac::CommandResult idea = found(*svc, "Quiet Worlds");
        CHECK(idea.ok, idea.error);
        a.partner_id = idea.entity_id;
        CHECK(code(plan_film(*svc, a)) == "invalid_command", "nor with a world nobody has seen");
        CHECK(code(plan_film(*svc, film_plan(idea.entity_id, "X", "sequel"))) == "invalid_command", "the first film comes first");
        a = film_plan(idea.entity_id, "Quiet World", "original", 0, "drama");
        a.phase_id = p1.entity_id;
        CHECK(code(plan_film(*svc, a)) == "invalid_command", "phases of one's own franchise");
        // Dropping: what grows out of a film goes first; the public remembers broken promises.
        CHECK(code(on_film(*svc, ac::StudioAction::DropFilm, two.entity_id)) == "invalid_stage", "others grow out of it");
        const std::int64_t before = standing_of(c, s->franchise);
        CHECK(on_film(*svc, ac::StudioAction::DropFilm, three.entity_id).ok && on_film(*svc, ac::StudioAction::DropFilm, pim.entity_id).ok && standing_of(c, s->franchise) == before, "quiet plans go quietly");
        CHECK(on_film(*svc, ac::StudioAction::DropFilm, two.entity_id).ok && standing_of(c, s->franchise) == before - ac::kDroppedPlanCost, "a public plan costs standing");
        CHECK(code(on_film(*svc, ac::StudioAction::DropFilm, two.entity_id)) == "invalid_stage" && code(on_film(*svc, ac::StudioAction::StartFilm, two.entity_id, "low")) == "invalid_stage", "gone is gone");
        CHECK(code(on_film(*svc, ac::StudioAction::DropFilm, s->first)) == "invalid_stage", "a finished film stays");
        CHECK(!c.execute(("DELETE FROM franchise_film WHERE id=" + n(two.entity_id) + ";").c_str()) && !c.execute(("UPDATE franchise_film SET relation='reboot',follows_id=" + n(dawn.entity_id) + " WHERE id=" +
                                                                                                                  n(s->first) + ";").c_str()),
              "the database agrees");
        std::int64_t planned = scalar(c, "SELECT count(*) FROM franchise_film WHERE franchise_id=" + n(s->franchise) + " AND project_id IS NULL AND dropped_at IS NULL;");
        for (; planned < ac::kMaxPlannedFilms; ++planned) CHECK(plan_film(*svc, film_plan(s->franchise, "Part " + n(planned), "sequel")).ok, "plan " + n(planned));
        CHECK(code(plan_film(*svc, film_plan(s->franchise, "Too many", "sequel"))) == "invalid_command", "twelve plans at once");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool fr006_starting(std::string& why)
    {
        const Saved* s = saved_franchise(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "fr006", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const ac::CommandResult pim = add_character(*svc, s->franchise, "Pim");
        const ac::CommandResult two = plan_film(*svc, film_plan(s->franchise, "Copper Comet 2", "sequel"));
        const ac::CommandResult three = plan_film(*svc, film_plan(s->franchise, "Copper Comet 3", "sequel"));
        CHECK(pim.ok && two.ok && three.ok, "plans");
        CHECK(code(on_film(*svc, ac::StudioAction::StartFilm, three.entity_id, "mid")) == "invalid_stage", "the film before comes first");
        CHECK(code(on_film(*svc, ac::StudioAction::StartFilm, two.entity_id, "huge")) == "invalid_command" && film_int(c, two.entity_id, "project_id") == 0, "a real budget");
        const ac::CommandResult begun = on_film(*svc, ac::StudioAction::StartFilm, two.entity_id, "mid");
        CHECK(begun.ok, begun.error);
        const std::int64_t project = begun.entity_id;
        CHECK(film_int(c, two.entity_id, "project_id") == project && stage_of(c, project) == "development" && text_scalar(c, "SELECT origin_kind FROM project_plan WHERE project_id=" + n(project) + ";") == "franchise" &&
                  text_scalar(c, "SELECT logline FROM project_plan WHERE project_id=" + n(project) + ";").find("Copper Comet") != std::string::npos,
              "an ordinary project in development");
        CHECK(code(on_film(*svc, ac::StudioAction::StartFilm, two.entity_id, "mid")) == "invalid_stage" && code(on_film(*svc, ac::StudioAction::DropFilm, two.entity_id)) == "invalid_stage", "started once");
        CHECK(character_in(c, project, "lead_actor", 1) == s->hero, "the hero is in it");
        // Characters move between parts until the greenlight.
        const std::int64_t support = role_of(c, project, "supporting_actor", 1);
        CHECK(cast_character(*svc, support, pim.entity_id).ok && character_in(c, project, "supporting_actor", 1) == pim.entity_id, "Pim comes along");
        CHECK(cast_character(*svc, support, s->hero).ok && character_in(c, project, "supporting_actor", 1) == s->hero && character_in(c, project, "lead_actor", 1) == 0, "a character has one part");
        CHECK(cast_character(*svc, role_of(c, project, "lead_actor", 1), s->hero).ok && character_in(c, project, "supporting_actor", 1) == 0, "back again");
        CHECK(code(cast_character(*svc, role_of(c, project, "director", 1), pim.entity_id)) == "invalid_command" && code(cast_character(*svc, 999'999, pim.entity_id)) == "not_found", "actors only");
        CHECK(code(cast_character(*svc, support, scalar(c, "SELECT id FROM story_character WHERE franchise_id=" + n(rival_franchise(c)) + " LIMIT 1;"))) == "invalid_command", "one's own characters");
        const std::int64_t plain = create_project(*svc, "No Relation", "drama", "low", why);
        CHECK(plain != 0 && code(cast_character(*svc, role_of(c, plain, "lead_actor", 1), pim.entity_id)) == "invalid_command", "in a film of the franchise");
        // A cancelled project gives the plan back; it can start again.
        CHECK(studio(*svc, ac::StudioAction::CancelProject, project_args(project)).ok && film_int(c, two.entity_id, "project_id") == 0 && film_int(c, two.entity_id, "dropped_at") == 0, "back to being a plan");
        const ac::CommandResult second = on_film(*svc, ac::StudioAction::StartFilm, two.entity_id, "low");
        CHECK(second.ok && second.entity_id != project && character_in(c, second.entity_id, "lead_actor", 1) == s->hero, second.error);
        const std::int64_t film = second.entity_id;
        REQUIRE(staff_core(*svc, film, free_person(c, "director"), free_person(c, "writer"), other_lead(c, s->star), why));
        REQUIRE(advance_until(*svc, [&] { return scalar(c, "SELECT count(*) FROM script_revision WHERE project_id=" + n(film) + ";") > 0; }, 200, why));
        const ac::CommandResult go = studio(*svc, ac::StudioAction::Greenlight, project_args(film));
        CHECK(go.ok, go.error);
        CHECK(code(cast_character(*svc, role_of(c, film, "lead_actor", 1), pim.entity_id)) == "invalid_stage", "settled with the greenlight");
        CHECK(on_film(*svc, ac::StudioAction::StartFilm, three.entity_id, "low").ok, "the third can start once the second has");
        REQUIRE(check_all(c, why));
        return true;
    }

    /** Starts "Copper Comet 2" and brings it to the greenlight with the given lead; returns the project or 0. */
    std::int64_t greenlit_sequel(ac::CareerService& svc, const Saved& s, std::int64_t lead, const std::string& tier, std::string& why)
    {
        SqliteConnection& c = svc.writer();
        const ac::CommandResult two = plan_film(svc, film_plan(s.franchise, "Copper Comet 2", "sequel"));
        const ac::CommandResult begun = two.ok ? on_film(svc, ac::StudioAction::StartFilm, two.entity_id, tier) : two;
        if (!begun.ok)
        {
            why = "start: " + begun.error;
            return 0;
        }
        const std::int64_t project = begun.entity_id;
        if (!staff_core(svc, project, free_person(c, "director"), free_person(c, "writer"), lead, why)) return 0;
        if (!advance_until(svc, [&] { return scalar(c, "SELECT count(*) FROM script_revision WHERE project_id=" + n(project) + ";") > 0; }, 200, why)) return 0;
        const ac::CommandResult go = studio(svc, ac::StudioAction::Greenlight, project_args(project));
        if (!go.ok) why = "greenlight: " + go.error;
        return go.ok ? project : 0;
    }

    bool fr007_audience(std::string& why)
    {
        const Saved* s = saved_franchise(why);
        if (s == nullptr) return false;
        std::int64_t hopes[2] = {0, 0};
        for (int recast = 0; recast < 2; ++recast)
        {
            auto svc = fork(*s, "fr007_" + n(recast), why);
            if (!svc) return false;
            SqliteConnection& c = svc->writer();
            const std::int64_t home = home_market(*svc);
            // Rivals like to hire the star of a hit. The star keeps the time after the jobs they have for us, and the sequel waits, on the same date in both tries.
            const std::string jobs = "FROM resource_reservation WHERE state='active' AND person_id=" + n(s->star);
            const std::string first_job = " FROM resource_reservation WHERE person_id=" + n(s->star) + " AND project_id=" + n(s->big);
            const std::int64_t hold = scalar(c, "SELECT id" + first_job + ";"), from = scalar(c, "SELECT starts_at" + first_job + ";"), to = scalar(c, "SELECT ends_at" + first_job + ";");
            CHECK(hold > 0 && text_scalar(c, "SELECT state" + first_job + ";") == "released", "the first film is long finished");
            const std::int64_t free_from = std::max(state_of(*svc).current_minute, scalar(c, "SELECT COALESCE(max(ends_at),0) " + jobs + ";"));
            const auto book = [&](std::int64_t starts, std::int64_t ends, const char* state) {
                return c.execute(("UPDATE resource_reservation SET starts_at=" + n(starts) + ",ends_at=" + n(ends) + ",state='" + state + "' WHERE id=" + n(hold) + ";").c_str());
            };
            CHECK(book(free_from, free_from + 1'000 * kDay, "active"), "hold the star: " + c.last_error());
            REQUIRE(advance_until(*svc, [&] { return scalar(c, "SELECT count(*) " + jobs + " AND id<>" + n(hold) + ";") == 0; }, 700, why));
            CHECK(book(from, to, "released"), "and take the hold off: " + c.last_error());
            std::int64_t other = 0;
            if (recast == 1)
            {
                other = other_lead(c, s->star);
            }
            const std::int64_t project = greenlit_sequel(*svc, *s, recast == 1 ? other : s->star, "mid", why);
            CHECK(project != 0, why);
            CHECK(inbox_count(c, "franchise.cast") == 0, "nobody outside knows the film yet");
            const std::int64_t plain = create_project(*svc, "No Relation", "adventure", "mid", why);
            CHECK(plain != 0, why);
            CHECK(studio(*svc, ac::StudioAction::Announce, project_args(project)).ok && studio(*svc, ac::StudioAction::Announce, project_args(plain)).ok, "announce both");
            const std::int64_t known = interest(c, project, home, "awareness"), before = interest(c, plain, home, "awareness");
            CHECK(known > before + 200, "people know the world already: " + n(known) + " against " + n(before));
            CHECK(film_int(c, film_int(c, s->first, "id") + 0, "cast_counted_at") == 0 && scalar(c, "SELECT cast_counted_at IS NOT NULL AND announced_at IS NOT NULL FROM franchise_film WHERE project_id=" + n(project) + ";") == 1,
                  "the cast is weighed once, when all is public");
            CHECK(inbox_count(c, "franchise.hopes") == 1, "a letter says what people expect");
            const std::string body = text_scalar(c, "SELECT body FROM inbox_item WHERE kind='franchise.hopes';");
            CHECK(body.find(recast == 1 ? "Fans miss " : "Fans are glad ") != std::string::npos, body);
            if (recast == 0) std::printf("       %s\n", body.c_str());
            // What is left once the announcement's own interest is taken off.
            const std::int64_t announcement = scalar(c, "SELECT anticipation FROM audience_snapshot WHERE project_id=" + n(project) + " AND source='announcement';");
            hopes[recast] = interest(c, project, home, "anticipation") - announcement;
            REQUIRE(check_all(c, why));
        }
        CHECK(hopes[0] - hopes[1] == ac::kReturningLead + ac::kRecastLead, "a familiar face is worth something: " + n(hopes[0]) + " against " + n(hopes[1]));
        // Announced as a plan long before: people wait for it. Without a word it brings no such hopes.
        auto svc = fork(*s, "fr007_plan", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        std::int64_t gain[2] = {0, 0};
        for (int early = 0; early < 2; ++early)
        {
            const ac::CommandResult x = plan_film(*svc, film_plan(s->franchise, early == 1 ? "Waited For" : "Out of Nowhere", "sequel", s->first));
            CHECK(x.ok, x.error);
            if (early == 1) CHECK(on_film(*svc, ac::StudioAction::AnnounceFilm, x.entity_id).ok, "announce the plan");
            const ac::CommandResult begun = on_film(*svc, ac::StudioAction::StartFilm, x.entity_id, "low");
            CHECK(begun.ok && studio(*svc, ac::StudioAction::Announce, project_args(begun.entity_id)).ok, begun.error);
            gain[early] = interest(c, begun.entity_id, home_market(*svc), "anticipation");
        }
        CHECK(gain[1] - gain[0] == ac::kPlannedHopes, "a promised film is waited for: " + n(gain[1]) + " against " + n(gain[0]));
        REQUIRE(check_all(c, why));
        return true;
    }

    bool fr008_sequel_in_cinemas(std::string& why)
    {
        const Saved* s = saved_franchise(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "fr008", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t home = home_market(*svc), me = player_of(*svc);
        const std::int64_t other = other_lead(c, s->star);
        const ac::CommandResult mara = add_character(*svc, s->franchise, "Old Mara");
        CHECK(mara.ok, mara.error);
        const std::int64_t project = greenlit_sequel(*svc, *s, other, "low", why);
        CHECK(project != 0, why);
        const std::int64_t film = scalar(c, "SELECT id FROM franchise_film WHERE project_id=" + n(project) + ";");
        const ac::CommandResult three = plan_film(*svc, film_plan(s->franchise, "Copper Comet 3", "sequel"));
        CHECK(three.ok, three.error);
        // A scene after the credits points at the third film.
        ac::StudioArgs tease = project_args(project);
        tease.film_id = film;
        CHECK(code(studio(*svc, ac::StudioAction::TeaseFilm, tease)) == "invalid_command", "not at itself");
        tease.film_id = three.entity_id;
        tease.character_id = s->hero;
        CHECK(code(studio(*svc, ac::StudioAction::TeaseFilm, tease)) == "invalid_command", "the hero is in the film anyway");
        tease.character_id = mara.entity_id;
        CHECK(code(studio(*svc, ac::StudioAction::TeaseFilm, tease)) == "invalid_command", "nobody has played Mara");
        tease.character_id = 0;
        const std::int64_t cash = cash_of(*svc, me);
        const ac::CommandResult scene = studio(*svc, ac::StudioAction::TeaseFilm, tease);
        CHECK(scene.ok, scene.error);
        CHECK(cash - cash_of(*svc, me) == scalar(c, "SELECT cost_minor FROM franchise_teaser WHERE project_id=" + n(project) + ";") && cash > cash_of(*svc, me), "it costs a little");
        CHECK(code(studio(*svc, ac::StudioAction::TeaseFilm, tease)) == "invalid_command", "one scene a film");
        REQUIRE(produce(*svc, project, why));
        const std::int64_t movie = movie_of(c, project);
        CHECK(scalar(c, "SELECT person_id FROM character_appearance WHERE movie_id=" + n(movie) + " AND character_id=" + n(s->hero) + ";") == other, "the new face is on record");
        CHECK(scalar(c, "SELECT person_id FROM character_appearance WHERE movie_id=" + n(s->big_movie) + " AND character_id=" + n(s->hero) + ";") == s->star, "and so is the old one");
        CHECK(!c.execute(("UPDATE character_appearance SET person_id=" + n(s->star) + " WHERE movie_id=" + n(movie) + ";").c_str()) && !c.execute("DELETE FROM character_appearance;"), "for good");
        CHECK(!c.execute(("UPDATE franchise_film SET follows_id=" + n(three.entity_id) + " WHERE id=" + n(film) + ";").c_str()), "its place is fixed");
        // The audience is tired when bookings open, exactly as the release plan said.
        const std::int64_t release = friday_after(*svc, 21);
        ac::FranchiseOutlook look;
        std::string e;
        CHECK(ac::franchise_outlook(c, project, 0, release, look, &e) && look.franchise_id == s->franchise && look.relation == "sequel", "outlook: " + e);
        std::int64_t expected = 0, days = 0;
        for (const auto& m : look.markets)
        {
            if (m.market_id != home) CHECK(m.fatigue == 0, "nobody is tired where the first film never opened");
            else
            {
                expected = m.fatigue;
                days = m.days_since;
                CHECK(m.recent == "Copper Comet", "because of the first film");
            }
        }
        ac::FranchiseOutlook later;
        CHECK(ac::franchise_outlook(c, project, 0, release + 200 * kDay, later, &e), e);
        std::int64_t rested = 0;
        for (const auto& m : later.markets) rested += m.fatigue;
        CHECK(expected > 0 && rested < expected && days < ac::kFatigueDays, "waiting helps: " + n(expected) + " against " + n(rested));
        const std::int64_t had = scalar(c, "SELECT count(*) FROM audience_snapshot WHERE project_id=" + n(project) + " AND market_id=" + n(home) + ";") > 0 ? interest(c, project, home, "anticipation") : 2'500;
        REQUIRE(release_at_home(*svc, project, release, why));
        const std::int64_t run = run_of(c, project);
        REQUIRE(advance_until(*svc, [&] { return run_status(c, run) != "planned"; }, 40, why));
        CHECK(interest(c, project, home, "anticipation") == std::max<std::int64_t>(0, had - expected), "less curiosity: " + n(interest(c, project, home, "anticipation")) + " after " + n(had) + " less " + n(expected));
        CHECK(scalar(c, "SELECT anticipation FROM release_market WHERE run_id=" + n(run) + ";") == std::max<std::int64_t>(0, had - expected), "in the cinemas too");
        const std::int64_t before = standing_of(c, s->franchise);
        REQUIRE(advance_until(*svc, [&] { return run_status(c, run) == "completed"; }, 200, why));
        const std::int64_t score = scalar(c, "SELECT audience_score FROM film_result WHERE run_id=" + n(run) + ";") * 100;
        CHECK(standing_of(c, s->franchise) == ac::standing_after(before, score, ac::FilmRelation::Sequel), "the verdict moves the standing: " + n(before) + " -> " + n(standing_of(c, s->franchise)));
        CHECK(film_int(c, three.entity_id, "buzz") == ac::teaser_buzz(score, false), "and the scene after the credits works on the next film");
        CHECK(text_scalar(c, "SELECT body FROM inbox_item WHERE kind='release.completed' ORDER BY id DESC LIMIT 1;").find("Standing of Comet Cycle") != std::string::npos, "the letter says so");
        CHECK(!c.execute("UPDATE franchise_standing SET after_standing=9999;"), "history is permanent");
        // Goods of a well-liked series are worth more than those of a disliked one.
        std::int64_t fee[2] = {0, 0};
        for (int liked = 0; liked < 2; ++liked)
        {
            CHECK(c.execute("BEGIN;") && c.execute(("UPDATE franchise SET standing=" + n(liked == 1 ? 9'000 : 3'000) + " WHERE id=" + n(s->franchise) + ";").c_str()), c.last_error());
            ac::RightsTerms t;
            t.months = 24;
            t.royalty_bp = 800;
            t.starts_at = today(*svc) + 30 * kDay;
            t.markets = {home};
            ac::RightsQuote q;
            CHECK(ac::rights_quote(c, me, ac::RightsKind::Merchandise, s->big_movie, scalar(c, "SELECT min(company_id) FROM ancillary_buyer WHERE kind='merchandise';"), t, state_of(*svc).current_minute, q, &e), e);
            fee[liked] = q.expected_units;
            CHECK(c.execute("ROLLBACK;"), "rollback");
        }
        CHECK(fee[1] > fee[0] && fee[1] <= fee[0] * 12 / 10, "goods: " + n(fee[1]) + " against " + n(fee[0]));
        // The third film can have the first hero back in a cameo of another film.
        const ac::CommandResult begun = on_film(*svc, ac::StudioAction::StartFilm, three.entity_id, "low");
        CHECK(begun.ok && studio(*svc, ac::StudioAction::Announce, project_args(begun.entity_id)).ok, begun.error);
        REQUIRE(check_all(c, why));
        return true;
    }

    bool fr009_crossovers(std::string& why)
    {
        const Saved* s = saved_franchise(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "fr009", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t me = player_of(*svc), theirs = rival_franchise(c), owner = scalar(c, "SELECT owner_id FROM franchise WHERE id=" + n(theirs) + ";");
        ac::StudioArgs a = film_plan(s->franchise, "Copper Comet Meets the Neighbours", "crossover");
        a.partner_id = theirs;
        const ac::CommandResult film = plan_film(*svc, a);
        CHECK(film.ok, film.error);
        const ac::CommandResult early = on_film(*svc, ac::StudioAction::StartFilm, film.entity_id, "mid");
        CHECK(code(early) == "invalid_stage" && early.error.find("permission") != std::string::npos, "their characters are theirs: " + early.error);
        ac::CrossoverQuote q;
        std::string e;
        const std::uint64_t print = fingerprint_of(*svc);
        CHECK(ac::crossover_quote(c, me, film.entity_id, state_of(*svc).current_minute, q, &e) && q.problem.empty() && !q.own && q.low_minor > 0 && q.high_minor > q.low_minor && q.own_high_minor > 0, "quote: " + e + q.problem);
        CHECK(fingerprint_of(*svc) == print, "asking the price changes nothing");
        auto offer_fee = [&](std::int64_t film_id, std::int64_t talk, std::int64_t fee)
        {
            ac::StudioArgs o;
            o.film_id = film_id;
            o.negotiation_id = talk;
            o.amount_minor = fee;
            return studio(*svc, ac::StudioAction::OfferCrossover, o);
        };
        auto on_talk = [&](ac::StudioAction action, std::int64_t talk)
        {
            ac::StudioArgs o;
            o.negotiation_id = talk;
            return studio(*svc, action, o);
        };
        auto talk_text = [&](std::int64_t talk, const std::string& column) { return text_scalar(c, "SELECT COALESCE(" + column + ",'') FROM crossover_talk WHERE id=" + n(talk) + ";"); };
        CHECK(code(offer_fee(film.entity_id, 0, 0)) == "invalid_command" && code(offer_fee(999'999, 0, 5)) == "not_found", "a real offer");
        const ac::CommandResult two = plan_film(*svc, film_plan(s->franchise, "Copper Comet 2", "sequel", s->first));
        CHECK(two.ok && code(offer_fee(two.entity_id, 0, q.high_minor)) == "invalid_command", "only for a crossover");
        // A low first offer is answered with a price; accepting it signs at once.
        const ac::CommandResult talk = offer_fee(film.entity_id, 0, q.low_minor * 7 / 10);
        CHECK(talk.ok, talk.error);
        CHECK(code(offer_fee(film.entity_id, 0, q.high_minor)) == "invalid_command" && code(offer_fee(0, talk.entity_id, q.high_minor)) == "invalid_stage", "one conversation at a time, and their turn");
        CHECK(code(on_talk(ac::StudioAction::AcceptCrossover, talk.entity_id)) == "invalid_stage", "nobody signs for them");
        REQUIRE(advance_until(*svc, [&] { return talk_text(talk.entity_id, "awaiting") != "owner"; }, 12, why));
        CHECK(talk_text(talk.entity_id, "status") == "open" && inbox_count(c, "franchise.crossover_offer") == 1, "they name a price: " + talk_text(talk.entity_id, "status"));
        CHECK(code(offer_fee(0, talk.entity_id, q.low_minor / 2)) == "invalid_command", "only upwards");
        CHECK(!c.execute("UPDATE crossover_offer SET fee_minor=1;"), "offers are written in stone");
        const std::int64_t cash_me = cash_of(*svc, me), cash_owner = cash_of(*svc, owner);
        const ac::CommandResult deal = on_talk(ac::StudioAction::AcceptCrossover, talk.entity_id);
        CHECK(deal.ok, deal.error);
        CHECK(cash_me - cash_of(*svc, me) == scalar(c, "SELECT holder_fee_minor FROM crossover_permit WHERE id=" + n(deal.entity_id) + ";") &&
                  cash_of(*svc, owner) - cash_owner == scalar(c, "SELECT fee_minor FROM crossover_permit WHERE id=" + n(deal.entity_id) + ";"),
              "paid once, each in its own currency");
        CHECK(code(offer_fee(film.entity_id, 0, q.high_minor)) == "invalid_command", "one permission is enough");
        CHECK(!c.execute(("UPDATE crossover_permit SET fee_minor=1 WHERE id=" + n(deal.entity_id) + ";").c_str()), "signed is signed");
        const ac::CommandResult begun = on_film(*svc, ac::StudioAction::StartFilm, film.entity_id, "mid");
        CHECK(begun.ok, begun.error);
        const std::int64_t project = begun.entity_id, guest = character_in(c, project, "lead_actor", 2);
        CHECK(character_in(c, project, "lead_actor", 1) == s->hero && scalar(c, "SELECT franchise_id FROM story_character WHERE id=" + n(guest) + ";") == theirs, "both heroes are in it");
        CHECK(studio(*svc, ac::StudioAction::Announce, project_args(project)).ok, "announce");
        CHECK(scalar(c, "SELECT count(DISTINCT market_id) FROM audience_snapshot WHERE project_id=" + n(project) + ";") >= 1, "both audiences hear of it");
        REQUIRE(staff_core(*svc, project, free_person(c, "director"), free_person(c, "writer"), other_lead(c, s->star), why));
        REQUIRE(advance_until(*svc, [&] { return scalar(c, "SELECT count(*) FROM script_revision WHERE project_id=" + n(project) + ";") > 0; }, 200, why));
        std::string reason;
        CHECK(c.execute("BEGIN;") && c.execute(("UPDATE crossover_permit SET state='ended' WHERE id=" + n(deal.entity_id) + ";").c_str()), c.last_error());
        CHECK(ac::franchise_blocks_greenlight(c, project, state_of(*svc).current_minute, reason, &e) && reason.find("ended") != std::string::npos, "a late film needs a new permission: " + reason);
        CHECK(c.execute("ROLLBACK;"), "rollback");
        const ac::CommandResult go = studio(*svc, ac::StudioAction::Greenlight, project_args(project));
        CHECK(go.ok && text_scalar(c, "SELECT state FROM crossover_permit WHERE id=" + n(deal.entity_id) + ";") == "used", "used with the greenlight: " + go.error);

        // A talk that nobody answers ends by itself; a refusal is respected for a while.
        const std::int64_t second = rival_franchise(c, 1);
        a = film_plan(s->franchise, "Another Meeting", "crossover", s->first);
        a.partner_id = second;
        const ac::CommandResult next = plan_film(*svc, a);
        CHECK(next.ok && ac::crossover_quote(c, me, next.entity_id, state_of(*svc).current_minute, q, &e), next.error + e);
        const ac::CommandResult cheap = offer_fee(next.entity_id, 0, std::max<std::int64_t>(1, q.low_minor / 20));
        CHECK(cheap.ok, cheap.error);
        REQUIRE(advance_until(*svc, [&] { return talk_text(cheap.entity_id, "status") != "open"; }, 12, why));
        CHECK(talk_text(cheap.entity_id, "status") == "declined" && inbox_count(c, "franchise.crossover_declined") == 1, "an insult ends the talks");
        CHECK(ac::crossover_quote(c, me, next.entity_id, state_of(*svc).current_minute, q, &e) && !q.problem.empty() && code(offer_fee(next.entity_id, 0, q.high_minor)) == "invalid_command", "ask again later");

        // The other way round: a rival asks for the player's characters.
        ac::StudioArgs plan = film_plan(second, "Rivals and Comets", "crossover");
        plan.partner_id = s->franchise;
        const std::int64_t rival = scalar(c, "SELECT owner_id FROM franchise WHERE id=" + n(second) + ";");
        std::vector<std::int64_t> asked;
        const std::int64_t letters = inbox_count(c, "franchise.crossover_offer"), waiting = query(*svc, "crossover_talks", 0, "waiting").total;
        for (int k = 0; k < 2; ++k)
        {
            const ac::OpResult p = svc->apply_studio_as(rival, ac::StudioAction::PlanFilm, plan);
            CHECK(p.ok, p.message);
            ac::StudioArgs o;
            o.film_id = p.entity_id;
            o.amount_minor = 50'000;
            const ac::OpResult t = svc->apply_studio_as(rival, ac::StudioAction::OfferCrossover, o);
            CHECK(t.ok, t.message);
            asked.push_back(t.entity_id);
        }
        CHECK(inbox_count(c, "franchise.crossover_offer") == letters + 2 && query(*svc, "crossover_talks", 0, "waiting").total == waiting + 2,
              "two letters: " + n(letters) + " and " + n(waiting) + " before, now " + n(inbox_count(c, "franchise.crossover_offer")) + " and " + n(query(*svc, "crossover_talks", 0, "waiting").total));
        CHECK(code(offer_fee(0, asked[0], 1)) == "ok", "the player may name a price");
        const std::int64_t mine = cash_of(*svc, me);
        REQUIRE(advance_until(*svc, [&] { return talk_text(asked[0], "status") != "open"; }, 12, why));
        CHECK(talk_text(asked[0], "status") == "signed" && cash_of(*svc, me) > mine - 1'000'000'000LL && scalar(c, "SELECT count(*) FROM crossover_permit WHERE owner_id=" + n(me) + ";") == 1, "a bargain is taken");
        // Other rivals may ask on their own, so only what this talk adds is counted.
        std::int64_t lapsed = 0;
        REQUIRE(advance_until(*svc, [&] {
            const bool open = talk_text(asked[1], "status") == "open";
            if (open) lapsed = inbox_count(c, "franchise.crossover_lapsed");
            return !open;
        }, 25, why));
        CHECK(talk_text(asked[1], "status") == "expired" && inbox_count(c, "franchise.crossover_lapsed") > lapsed,
              "silence ends the other: " + talk_text(asked[1], "status") + ", " + n(lapsed) + " letters before, now " + n(inbox_count(c, "franchise.crossover_lapsed")));
        CHECK(scalar(c, "SELECT dropped_at IS NOT NULL FROM franchise_film WHERE id=(SELECT film_id FROM crossover_talk WHERE id=" + n(asked[1]) + ");") == 1, "and the rival gives up that film");

        // One's own two franchises meet for free.
        const ac::CommandResult foxes = found(*svc, "Foxes", s->small_movie, "Old Mara");
        CHECK(foxes.ok, foxes.error);
        a = film_plan(foxes.entity_id, "Foxes and Comets", "crossover");
        a.partner_id = s->franchise;
        const ac::CommandResult own = plan_film(*svc, a);
        CHECK(own.ok && ac::crossover_quote(c, me, own.entity_id, state_of(*svc).current_minute, q, &e) && q.own && on_film(*svc, ac::StudioAction::StartFilm, own.entity_id, "low").ok, "no permission needed: " + own.error);
        // A permission that is not used runs out.
        CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE kind='franchise.permit_end' AND state='pending';") >= 2, "every permission has a last day");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool fr010_permit_runs_out(std::string& why)
    {
        const Saved* s = saved_franchise(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "fr010", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        ac::StudioArgs a = film_plan(s->franchise, "The Meeting", "crossover");
        a.partner_id = rival_franchise(c);
        const ac::CommandResult film = plan_film(*svc, a);
        CHECK(film.ok, film.error);
        ac::CrossoverQuote q;
        std::string e;
        CHECK(ac::crossover_quote(c, player_of(*svc), film.entity_id, state_of(*svc).current_minute, q, &e), e);
        ac::StudioArgs o;
        o.film_id = film.entity_id;
        o.amount_minor = q.high_minor;
        const ac::CommandResult talk = studio(*svc, ac::StudioAction::OfferCrossover, o);
        CHECK(talk.ok, talk.error);
        REQUIRE(advance_until(*svc, [&] { return scalar(c, "SELECT count(*) FROM crossover_permit WHERE film_id=" + n(film.entity_id) + ";") > 0; }, 12, why));
        CHECK(inbox_count(c, "franchise.crossover_signed") == 1, "a good offer is accepted at once");
        const std::int64_t ends = scalar(c, "SELECT ends_at FROM crossover_permit WHERE film_id=" + n(film.entity_id) + ";");
        std::int64_t dates = 0;
        for (const auto& row : query(*svc, "events").rows) dates += text_of(row, "kind") == "franchise.permit_end" && int_of(row, "due_minute") == ends ? 1 : 0;
        CHECK(dates == 1, "its last day is in the calendar");
        // Three years are long: shorten them for this test the way the calendar would see it.
        CHECK(c.execute(("UPDATE scheduled_event SET due_minute=" + n(today(*svc) + 5 * kDay) + " WHERE kind='franchise.permit_end' AND state='pending';").c_str()), c.last_error());
        REQUIRE(advance_days(*svc, 7, why));
        CHECK(text_scalar(c, "SELECT state FROM crossover_permit WHERE film_id=" + n(film.entity_id) + ";") == "ended" && inbox_count(c, "franchise.permit_ended") == 1, "it ends with a letter");
        CHECK(code(on_film(*svc, ac::StudioAction::StartFilm, film.entity_id, "low")) == "invalid_stage", "and the film cannot start");
        CHECK(studio(*svc, ac::StudioAction::OfferCrossover, o).ok, "but the studio may ask again");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool fr011_read_models(std::string& why)
    {
        const Saved* s = saved_franchise(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "fr011", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t rival = rival_franchise(c);
        const ac::CommandResult two = plan_film(*svc, film_plan(s->franchise, "Copper Comet 2", "sequel"));
        const ac::CommandResult begun = on_film(*svc, ac::StudioAction::StartFilm, two.entity_id, "mid");
        CHECK(two.ok && begun.ok, two.error + begun.error);
        CHECK(query(*svc, "franchises").total == scalar(c, "SELECT count(*) FROM franchise;") && query(*svc, "franchises", 0, "mine").total == 1, "all of them, and one's own");
        const pc::QueryPage own = query(*svc, "franchises", s->franchise);
        CHECK(own.rows.size() == 1U && int_of(own.rows[0], "films") == 1 && int_of(own.rows[0], "upcoming") == 1 && text_of(own.rows[0], "hero") == "Ilya Brand" && int_of(own.rows[0], "is_mine") == 1 &&
                  int_of(own.rows[0], "standing") == standing_of(c, s->franchise) && int_of(own.rows[0], "admissions") > 0 && text_of(own.rows[0], "last_title") == "Copper Comet",
              "a franchise at a glance");
        const pc::QueryPage films = query(*svc, "franchise_films", s->franchise);
        CHECK(films.rows.size() == 2U && text_of(films.rows[0], "state") == "released" && text_of(films.rows[1], "state") == "in_production" && text_of(films.rows[1], "follows_title") == "Copper Comet" &&
                  int_of(films.rows[1], "project_id") == begun.entity_id,
              "its films in the order of the story");
        const pc::QueryPage project = query(*svc, "projects", begun.entity_id);
        CHECK(text_of(project.rows.at(0), "franchise_name") == "Comet Cycle" && text_of(project.rows[0], "relation") == "sequel" && text_of(project.rows[0], "follows_title") == "Copper Comet", "on the project's file");
        std::int64_t heroes = 0;
        for (const auto& row : query(*svc, "project_roles", begun.entity_id).rows) heroes += text_of(row, "character_name") == "Ilya Brand" && int_of(row, "performer_id") == s->star ? 1 : 0;
        CHECK(heroes == 1, "the part, its character and who played it last");
        const pc::QueryPage people = query(*svc, "franchise_characters", s->franchise);
        CHECK(people.rows.size() == 1U && int_of(people.rows[0], "films") == 1 && int_of(people.rows[0], "performer_id") == s->star, "characters");
        CHECK(query(*svc, "character_appearances", s->hero).total == 1 && query(*svc, "franchise_history", s->franchise).total == 1, "appearances and history");
        bool played = false;
        for (const auto& row : query(*svc, "filmography", s->star).rows) played = played || text_of(row, "character_name") == "Ilya Brand";
        CHECK(played, "on the actor's page");
        CHECK(text_of(query(*svc, "movie_profile", s->big_movie).rows.at(0), "franchise_name") == "Comet Cycle", "and on the film's");
        const pc::QueryPage free = query(*svc, "franchise_candidates");
        CHECK(free.rows.size() == 1U && int_of(free.rows[0], "id") == s->small_movie, "films that could start a franchise");
        // A rival's plan is private until the public hears of it.
        ac::StudioArgs secret = film_plan(rival, "Secret Plan", "sequel");
        const std::int64_t visible = query(*svc, "franchise_films", rival).total, awaited = int_of(query(*svc, "franchises", rival).rows.at(0), "upcoming");
        const ac::OpResult hidden = svc->apply_studio_as(scalar(c, "SELECT owner_id FROM franchise WHERE id=" + n(rival) + ";"), ac::StudioAction::PlanFilm, secret);
        CHECK(hidden.ok, hidden.message);
        CHECK(query(*svc, "franchise_films", rival).total == visible && int_of(query(*svc, "franchises", rival).rows.at(0), "upcoming") == awaited, "nobody knows yet");
        ac::StudioArgs tell;
        tell.film_id = hidden.entity_id;
        CHECK(svc->apply_studio_as(scalar(c, "SELECT owner_id FROM franchise WHERE id=" + n(rival) + ";"), ac::StudioAction::AnnounceFilm, tell).ok, "announced");
        CHECK(query(*svc, "franchise_films", rival).total == visible + 1 && int_of(query(*svc, "franchises", rival).rows.at(0), "upcoming") == awaited + 1, "now everybody does");
        for (const auto& row : query(*svc, "franchise_films", rival).rows)
        {
            for (const char* key : {"project_id", "buzz", "permit_ends_at"})
            {
                const pc::QueryValue* v = field(row, key);
                CHECK(v != nullptr && v->kind == pc::QueryValue::Kind::Null, std::string("a rival's ") + key + " is private");
            }
        }
        for (const char* kind : {"franchises", "franchise_films", "crossover_talks", "franchise_candidates"})
        {
            for (const auto& row : query(*svc, kind).rows)
            {
                for (const auto& kv : row)
                {
                    for (const char* secret_word : {"mood", "quality", "fatigue"}) CHECK(kv.first.find(secret_word) == std::string::npos, std::string(kind) + " leaks " + kv.first);
                }
            }
        }
        const std::uint64_t print = fingerprint_of(*svc);
        ac::FranchiseOutlook look;
        std::string e;
        CHECK(ac::franchise_outlook(c, 0, s->franchise, today(*svc) + 30 * kDay, look, &e) && look.markets.size() == static_cast<std::size_t>(scalar(c, "SELECT count(*) FROM market;")), e);
        CHECK(fingerprint_of(*svc) == print, "looking changes nothing");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool fr012_determinism(std::string& why)
    {
        const Saved* s = saved_franchise(why);
        if (s == nullptr) return false;
        std::vector<std::uint64_t> prints;
        for (int variant = 0; variant < 3; ++variant)
        {
            const std::string name = "fr012_" + n(variant);
            std::int64_t target = 0;
            {
                auto svc = fork(*s, name, why);
                if (!svc) return false;
                SqliteConnection& c = svc->writer();
                ac::StudioArgs a = film_plan(s->franchise, "The Meeting", "crossover");
                a.partner_id = rival_franchise(c);
                const ac::CommandResult film = plan_film(*svc, a);
                CHECK(film.ok, film.error);
                ac::CrossoverQuote q;
                std::string e;
                CHECK(ac::crossover_quote(c, player_of(*svc), film.entity_id, state_of(*svc).current_minute, q, &e), e);
                ac::StudioArgs o;
                o.film_id = film.entity_id;
                o.amount_minor = q.low_minor * 8 / 10;
                CHECK(studio(*svc, ac::StudioAction::OfferCrossover, o).ok, "offer");
                const ac::CommandResult two = plan_film(*svc, film_plan(s->franchise, "Copper Comet 2", "sequel", s->first));
                CHECK(two.ok && on_film(*svc, ac::StudioAction::StartFilm, two.entity_id, "low").ok, two.error);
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
        for (int month = 0; month < 42; ++month) REQUIRE(advance_days(svc, 30, why));
        const double ms = elapsed_ms(t0);
        REQUIRE(check_all(c, why));
        const std::int64_t made = scalar(c, "SELECT count(*) FROM franchise_film x JOIN project p ON p.id=x.project_id JOIN movie m ON m.project_id=p.id WHERE p.origin='career' AND x.relation<>'original';");
        const std::int64_t all = scalar(c, "SELECT count(*) FROM movie m JOIN project p ON p.id=m.project_id WHERE p.origin='career';");
        const std::int64_t founded = scalar(c, "SELECT count(*) FROM franchise WHERE origin='career';");
        const std::int64_t judged = scalar(c, "SELECT count(*) FROM franchise_standing s JOIN franchise_film x ON x.id=s.film_id JOIN project p ON p.id=x.project_id WHERE p.origin='career' AND x.relation<>'original';");
        // Counted when the lead has signed, finished film or not: sequels take most of these 42 months to make.
        const std::int64_t returning = scalar(c, "SELECT count(DISTINCT x.project_id) FROM franchise_film x JOIN project p ON p.id=x.project_id AND p.origin='career' JOIN talent_contract k ON k.project_id=p.id "
                                                 "AND k.status<>'terminated' JOIN project_role r ON r.id=k.project_role_id AND r.role_kind='lead_actor' JOIN franchise_film b ON b.id=x.follows_id JOIN movie bm ON bm.project_id=b.project_id "
                                                 "JOIN character_appearance ba ON ba.movie_id=bm.id AND ba.role_kind='lead_actor' AND ba.person_id=k.person_id WHERE x.relation<>'original';");
        const std::int64_t talks = scalar(c, "SELECT count(*) FROM crossover_talk;"), permits = scalar(c, "SELECT count(*) FROM crossover_permit;");
        std::printf("       42 months in %.0f ms: %lld of %lld new films belong to a series, %lld series founded, %lld judged, %lld with the same lead, %lld crossover talks and %lld permissions\n", ms,
                    (long long)made, (long long)all, (long long)founded, (long long)judged, (long long)returning, (long long)talks, (long long)permits);
        CHECK(made >= 8 && made * 100 <= all * 40, "series are a part of the slate, not all of it");
        CHECK(founded >= 2 && judged >= 3, "hits become series, and audiences judge them");
        CHECK(returning >= 2, "faces return");
        CHECK(scalar(c, "SELECT count(*) FROM franchise WHERE owner_id=" + kPlayer + ";") == 0, "nobody founds one for the player");
        CHECK(scalar(c, "SELECT count(*) FROM franchise_film x WHERE x.project_id IS NULL AND x.dropped_at IS NULL AND x.planned_for IS NULL AND NOT EXISTS(SELECT 1 FROM crossover_talk t WHERE t.film_id=x.id AND "
                        "(t.status='open' OR EXISTS(SELECT 1 FROM crossover_permit k WHERE k.film_id=x.id AND k.state='active')));") <= 2,
              "rivals do not collect dead plans; films of an announced phase wait for their quarter");
        return true;
    }
    bool fr013_npc_world(std::string& why) { return npc_world(why, "fr013", 4242U); }
    bool fr014_npc_world_two(std::string& why) { return npc_world(why, "fr014", 77U); }

    // ------------------------------------------------------------------ runner

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)(std::string&);
    };

    const TestCase kTests[] = {
        {"FR-001", "series from before the career, named after their first film; reopening adds nothing", fr001_history},
        {"FR-002", "fatigue, standing, goods, teaser and crossover price rules", fr002_rules},
        {"FR-003", "a schema 10 save upgrades with every title kept and finds its old series", fr003_upgrade},
        {"FR-004", "founding a franchise, characters and phases", fr004_founding},
        {"FR-005", "plans cost nothing, keep the order of the story and can be dropped", fr005_plans},
        {"FR-006", "a plan becomes a project with its characters, and back", fr006_starting},
        {"FR-007", "audiences know the world, miss a recast lead and wait for a promised film", fr007_audience},
        {"FR-008", "a sequel too soon: fatigue, the verdict, permanent credits, a scene after the credits", fr008_sequel_in_cinemas},
        {"FR-009", "crossovers need permission: offers, fees, use, refusal, silence, and rivals who ask", fr009_crossovers},
        {"FR-010", "a permission runs out", fr010_permit_runs_out},
        {"FR-011", "read models and what rivals keep to themselves", fr011_read_models},
        {"FR-012", "daily steps, one jump and reopen give the same world", fr012_determinism},
        {"FR-013", "NPC studios build series for three and a half years", fr013_npc_world},
        {"FR-014", "and in a second world", fr014_npc_world_two},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_franchise_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
    if (argc > 1 && argv[1][0] != '\0') g_test_dir = plat::path_from_utf8(argv[1]);
    if (argc > 2) g_only = argv[2];
    fs::remove_all(g_test_dir, ec);
    fs::create_directories(g_test_dir, ec);

    int failures = 0;
    int ran = 0;
    for (const TestCase& t : kTests)
    {
        // The filter may name several ids, e.g. "FR-001,FR-002".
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
    std::printf("\n%d/%d franchise tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
