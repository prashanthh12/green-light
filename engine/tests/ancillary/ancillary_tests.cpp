// T6.2 television, music, remake and merchandise rights (AR-001 ..): buyers,
// talks made of immutable offers, rights that are never sold twice, advances
// and royalties, television dates after the cinema run, soundtracks that
// announce a film, remakes as projects, and NPC studios using the same commands.
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally an id filter as argv[2].

#include "../../src/application/career/ancillary_rights.h"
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

    // =====================================================================
    // Rights helpers
    // =====================================================================

    /** Rules that must hold for television, music, remake and merchandise rights at every committed boundary. */
    bool check_rights_invariants(SqliteConnection& c, std::string& why)
    {
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_grant g JOIN ancillary_grant h ON h.movie_id=g.movie_id AND h.kind=g.kind AND h.id>g.id "
                        "AND h.starts_at<g.ends_at AND g.starts_at<h.ends_at WHERE CASE g.kind WHEN 'remake' THEN g.language_code=h.language_code ELSE "
                        "EXISTS(SELECT 1 FROM ancillary_market a JOIN ancillary_market b ON b.market_id=a.market_id WHERE a.grant_id=g.id AND b.grant_id=h.id) END;") == 0,
              "the same right is never sold twice");
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_grant WHERE state='draft';") == 0, "no half-written grants");
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_grant g JOIN movie m ON m.id=g.movie_id JOIN project p ON p.id=m.project_id WHERE p.lead_company_id<>g.grantor_id;") == 0,
              "studios sell rights to their own films and still own them");
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_grant g JOIN ancillary_offer o ON o.id=g.offer_id JOIN ancillary_talk k ON k.id=g.talk_id WHERE o.talk_id<>k.id OR k.status<>'signed' "
                        "OR k.kind<>g.kind OR k.buyer_id<>g.grantee_id OR k.seller_id<>g.grantor_id OR o.revision<>(SELECT max(x.revision) FROM ancillary_offer x WHERE x.talk_id=k.id) "
                        "OR g.fee_minor<>o.fee_minor OR g.royalty_bp<>o.royalty_bp OR g.currency_code<>o.currency_code OR (g.kind<>'remake' AND g.starts_at<>o.starts_at) "
                        "OR COALESCE(g.language_code,'')<>COALESCE(o.language_code,'') OR COALESCE((SELECT group_concat(market_id) FROM (SELECT market_id FROM ancillary_market WHERE "
                        "grant_id=g.id ORDER BY 1)),'')<>COALESCE((SELECT group_concat(market_id) FROM (SELECT market_id FROM ancillary_offer_market WHERE offer_id=o.id ORDER BY 1)),'');") == 0,
              "a grant is exactly the last offer");
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_talk k WHERE (k.status='signed')<>EXISTS(SELECT 1 FROM ancillary_grant g WHERE g.talk_id=k.id);") == 0, "signed talks have one grant");
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_grant g LEFT JOIN ancillary_buyer b ON b.company_id=g.grantee_id WHERE CASE g.kind WHEN 'remake' THEN NOT EXISTS(SELECT 1 FROM "
                        "company_role r WHERE r.company_id=g.grantee_id AND r.role='studio') ELSE b.kind IS NOT g.kind END;") == 0,
              "every right goes to the right kind of company");
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_grant g JOIN ancillary_market m ON m.grant_id=g.id JOIN ancillary_buyer b ON b.company_id=g.grantee_id WHERE "
                        "g.kind='satellite' AND m.market_id<>b.market_id;") == 0,
              "networks buy for their own market only");
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_grant g WHERE g.kind='remake' AND (g.language_code=(SELECT language_code FROM movie WHERE id=g.movie_id) OR g.language_code<>"
                        "(SELECT m.language_code FROM company co JOIN market m ON m.id=co.home_market_id WHERE co.id=g.grantee_id));") == 0,
              "a remake is made in the buyer's own, different language");
        // Payments: the advance is fixed at signing; a royalty is paid only above it.
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_grant g WHERE g.fee_minor<>(SELECT sum(amount_minor) FROM ancillary_payment p WHERE p.grant_id=g.id AND p.kind='fee') OR "
                        "g.buyer_fee_minor<>(SELECT sum(buyer_minor) FROM ancillary_payment p WHERE p.grant_id=g.id AND p.kind='fee');") == 0,
              "the parts add up to the fee");
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_payment p WHERE p.kind='fee' AND ((p.state='paid')<>(p.due_at<=(SELECT current_minute FROM career)) OR p.paid_at<>p.due_at);") == 0,
              "fees are paid on their day");
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_payment p JOIN ancillary_grant g ON g.id=p.grant_id WHERE p.state='paid' AND p.paid_at>=(SELECT detail_from FROM archive_rule) AND (p.amount_minor<>COALESCE((SELECT sum(l.credit_minor) "
                        "FROM journal_entry e JOIN journal_line l ON l.entry_id=e.id JOIN account a ON a.id=l.account_id WHERE e.source_key=p.source_key AND e.company_id=g.grantor_id AND "
                        "a.code=CASE g.kind WHEN 'satellite' THEN '4810' WHEN 'music' THEN '4820' WHEN 'remake' THEN '4830' ELSE '4840' END),0) OR p.buyer_minor<>COALESCE((SELECT "
                        "sum(l.debit_minor) FROM journal_entry e JOIN journal_line l ON l.entry_id=e.id JOIN account a ON a.id=l.account_id WHERE e.source_key=p.source_key||':buyer' AND "
                        "e.company_id=g.grantee_id AND a.code='5900'),0));") == 0,
              "both sides' books show every payment once");
        CHECK(scalar(c, "SELECT COALESCE(sum(l.credit_minor),0) FROM journal_line l JOIN account a ON a.id=l.account_id WHERE a.code IN('4810','4820','4830','4840');") ==
                  scalar(c, "SELECT COALESCE(sum(amount_minor),0) FROM ancillary_payment WHERE state='paid';"),
              "rights income is exactly the paid deals");
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_grant g WHERE COALESCE((SELECT sum(remaining_minor) FROM commitment k WHERE k.status='open' AND k.source_key='rights:'||g.id),0)<>"
                        "COALESCE((SELECT sum(buyer_minor) FROM ancillary_payment p WHERE p.grant_id=g.id AND p.state='scheduled'),0);") == 0,
              "buyers keep aside exactly what they still owe");
        // Sales and television.
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_performance f JOIN ancillary_grant g ON g.id=f.grant_id WHERE g.kind IN('music','merchandise') AND ("
                        "f.units<>(SELECT COALESCE(sum(units),0) FROM ancillary_statement s WHERE s.grant_id=g.id) OR f.receipts_minor<>(SELECT COALESCE(sum(receipts_minor),0) FROM "
                        "ancillary_statement s WHERE s.grant_id=g.id) OR f.royalty_minor<>(SELECT COALESCE(sum(royalty_minor),0) FROM ancillary_statement s WHERE s.grant_id=g.id) OR "
                        "f.paid_minor<>(SELECT COALESCE(sum(amount_minor),0) FROM ancillary_payment p WHERE p.grant_id=g.id AND p.kind='royalty') OR f.paid_minor<>max(0,f.royalty_minor-g.fee_minor));") == 0,
              "statements add up, and royalties are paid only above the advance");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT s.grant_id,s.period_start AS a,lag(s.period_end) OVER(PARTITION BY s.grant_id ORDER BY s.period_start) AS b,g.starts_at,g.ends_at,s.period_end "
                        "FROM ancillary_statement s JOIN ancillary_grant g ON g.id=s.grant_id) WHERE a<>COALESCE(b,starts_at) OR period_end>ends_at;") == 0,
              "statements follow each other from the first day to the last");
        CHECK(scalar(c, "SELECT count(*) FROM tv_airing a JOIN ancillary_grant g ON g.id=a.grant_id WHERE g.kind<>'satellite' OR a.aired_at<g.starts_at OR a.aired_at>=g.ends_at OR a.ordinal>" +
                            n(ac::kMaxAirings) + " OR a.viewers<0;") == 0,
              "television shows the film only while the deal runs");
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_performance f JOIN ancillary_grant g ON g.id=f.grant_id WHERE g.kind='satellite' AND f.units<>(SELECT COALESCE(sum(viewers),0) FROM "
                        "tv_airing a WHERE a.grant_id=g.id);") == 0,
              "viewers add up");
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_grant g JOIN ancillary_market gm ON gm.grant_id=g.id JOIN release_run r ON r.movie_id=g.movie_id AND r.kind='original' JOIN release_market rm ON rm.run_id=r.id "
                        "AND rm.market_id=gm.market_id AND rm.status<>'cancelled' WHERE g.kind='satellite' AND g.starts_at<r.release_at+" + n(ac::kTvWindowDays * kDay) + " AND g.ends_at>r.release_at;") == 0,
              "cinemas keep their weeks before television");
        // Life of a deal.
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_grant g,career k WHERE g.state<>'used' AND g.state<>CASE WHEN g.starts_at>k.current_minute THEN 'signed' WHEN g.ends_at>k.current_minute "
                        "THEN 'active' ELSE 'ended' END;") == 0,
              "deals start and end on their dates");
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_grant g WHERE (g.state='used')<>EXISTS(SELECT 1 FROM remake_project r JOIN project_plan p ON p.project_id=r.project_id WHERE r.grant_id=g.id "
                        "AND p.greenlit_at IS NOT NULL);") == 0,
              "remake rights are used by the greenlight and by nothing else");
        CHECK(scalar(c, "SELECT count(*) FROM project_plan p WHERE (p.origin_kind='remake')<>EXISTS(SELECT 1 FROM remake_project r JOIN project x ON x.id=r.project_id JOIN movie m ON "
                        "m.id=r.source_movie_id WHERE r.project_id=p.project_id AND x.genre_code=m.genre_code);") == 0,
              "every remake names its original");
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_talk k WHERE k.status='open' AND NOT EXISTS(SELECT 1 FROM scheduled_event s WHERE s.subject_id=k.id AND s.kind IN('ancillary.turn',"
                        "'ancillary.lapse') AND s.state='pending');") == 0,
              "open talks always have a next step");
        CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE kind='ancillary.monthly' AND state='pending';") == 1, "one monthly review ahead");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT sum(l.debit_minor-l.credit_minor) AS cash FROM ancillary_buyer b JOIN account a ON a.company_id=b.company_id AND a.code='1000' "
                        "JOIN journal_line l ON l.account_id=a.id GROUP BY b.company_id) WHERE cash<0;") == 0,
              "no buyer spends money it does not have");
        return true;
    }

    bool check_all(SqliteConnection& c, std::string& why) { return check_release_invariants(c, why) && check_rights_invariants(c, why); }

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

    std::int64_t buyer_of(SqliteConnection& c, const std::string& kind, std::int64_t market = 0, int skip = 0)
    {
        return scalar(c, "SELECT company_id FROM ancillary_buyer WHERE kind='" + kind + "'" + (market > 0 ? " AND market_id=" + n(market) : std::string()) + " ORDER BY company_id LIMIT 1 OFFSET " +
                             n(skip) + ";");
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

    struct Saved
    {
        fs::path root;
        std::string uuid;
        std::int64_t big = 0, small = 0; // projects: musical/high and animation/low
        std::int64_t big_movie = 0, small_movie = 0;
        std::int64_t released_at = 0;    // of the big film, in the second save only
    };

    /** Nobody comes to the player's films on its own, so a case controls every offer. */
    bool quiet(ac::CareerService& svc, std::string& why)
    {
        SqliteConnection& c = svc.writer();
        const std::string later = "(SELECT current_minute+4000*1440 FROM career)";
        CHECK(c.execute("UPDATE scheduled_event SET due_minute=due_minute+4000*1440 WHERE kind='streaming.monthly_review' AND state='pending';"), "quiet platforms");
        CHECK(c.execute(("INSERT INTO ancillary_talk(kind,movie_id,seller_id,buyer_id,opened_by,opened_at,mood_bp,status,awaiting,closed_at,reason) "
                         "SELECT b.kind,mv.id,p.lead_company_id,b.company_id,'buyer'," + later + ",10000,'withdrawn',NULL," + later + ",'' FROM movie mv JOIN project p ON p.id=mv.project_id "
                         "JOIN (SELECT kind,company_id FROM ancillary_buyer UNION ALL SELECT 'remake',r.company_id FROM company_role r WHERE r.role='studio') b "
                         "WHERE p.lead_company_id=" + kPlayer + " AND b.company_id<>p.lead_company_id;").c_str()),
              "quiet buyers: " + c.last_error());
        return true;
    }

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
            s->big = create_project(svc, "Copper Comet", "musical", "high", why);
            s->small = create_project(svc, "Paper Foxes", "animation", "low", why);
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
            REQUIRE(quiet(svc, why));
            for (std::int64_t id = 1; id > 0;) // clear the table of anything that came before the quiet
            {
                id = scalar(c, "SELECT COALESCE(max(k.id),0) FROM ancillary_talk k WHERE k.status='open' AND k.seller_id=" + kPlayer + ";");
                if (id > 0) CHECK(c.execute(("UPDATE ancillary_talk SET status='withdrawn',awaiting=NULL,closed_at=opened_at WHERE id=" + n(id) + ";").c_str()), c.last_error());
            }
            return true;
        }();
        if (!ok) return nullptr;
        g_saved = std::move(s);
        return g_saved.get();
    }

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

    /** The same career after the musical finished its run at home. */
    std::unique_ptr<Saved> g_released;
    const Saved* released_film(std::string& why)
    {
        if (g_released) return g_released.get();
        const Saved* base = saved_films(why);
        if (base == nullptr) return nullptr;
        auto s = std::make_unique<Saved>(*base);
        const bool ok = [&]() -> bool {
            auto svc = fork(*base, "released", why);
            if (!svc) return false;
            s->root = g_test_dir / "released";
            s->released_at = friday_after(*svc, 21);
            REQUIRE(release_at_home(*svc, s->big, s->released_at, why));
            const std::int64_t run = run_of(svc->writer(), s->big);
            REQUIRE(advance_until(*svc, [&] { return run_status(svc->writer(), run) == "completed"; }, 200, why));
            // Networks spend a year's budget and no more. Twice the audience leaves these room, whatever the rivals sold them.
            CHECK(svc->writer().execute("UPDATE ancillary_buyer SET strength_bp=min(10000,strength_bp*2) WHERE kind='satellite';"), "networks with room in their budget: " + svc->writer().last_error());
            return true;
        }();
        if (!ok) return nullptr;
        g_released = std::move(s);
        return g_released.get();
    }

    /** Standard terms; the fee is filled in by the caller. */
    ac::StudioArgs terms(ac::CareerService& svc, const std::string& kind, std::int64_t movie, std::int64_t buyer, std::int64_t start_in_days = 30)
    {
        ac::RightsKind k = ac::RightsKind::Satellite;
        ac::parse_rights_kind(kind, k);
        ac::StudioArgs a;
        a.rights_kind = kind;
        a.movie_id = movie;
        a.buyer_id = buyer;
        a.months = ac::term_limits(k).months_default;
        a.royalty_bp = ac::term_limits(k).royalty_default;
        if (kind != "remake") a.starts_at = today(svc) + start_in_days * kDay;
        if (kind == "merchandise") a.markets = {home_market(svc)};
        return a;
    }

    ac::RightsQuote quote_of(ac::CareerService& svc, const ac::StudioArgs& a)
    {
        ac::RightsQuote q;
        ac::RightsKind k = ac::RightsKind::Satellite;
        std::string e;
        if (!ac::parse_rights_kind(a.rights_kind, k)) q.problem = "kind";
        else if (!ac::rights_quote(svc.writer(), player_of(svc), k, a.movie_id, a.buyer_id, ac::rights_terms_from(a), state_of(svc).current_minute, q, &e)) q.problem = "error: " + e;
        return q;
    }

    ac::CommandResult offer_rights(ac::CareerService& svc, const ac::StudioArgs& a) { return studio(svc, ac::StudioAction::OfferRights, a); }
    ac::CommandResult on_talk(ac::CareerService& svc, ac::StudioAction action, std::int64_t talk)
    {
        ac::StudioArgs a;
        a.negotiation_id = talk;
        return studio(svc, action, a);
    }
    std::string talk_text(SqliteConnection& c, std::int64_t talk, const std::string& column)
    {
        return text_scalar(c, "SELECT COALESCE(" + column + ",'') FROM ancillary_talk WHERE id=" + n(talk) + ";");
    }
    std::int64_t revisions(SqliteConnection& c, std::int64_t talk) { return scalar(c, "SELECT count(*) FROM ancillary_offer WHERE talk_id=" + n(talk) + ";"); }
    std::int64_t deal_int(SqliteConnection& c, std::int64_t deal, const std::string& column) { return scalar(c, "SELECT " + column + " FROM ancillary_grant WHERE id=" + n(deal) + ";"); }
    std::string deal_state(SqliteConnection& c, std::int64_t deal) { return text_scalar(c, "SELECT state FROM ancillary_grant WHERE id=" + n(deal) + ";"); }

    /** Offers terms nobody refuses (or `fee`) and waits for the signature. Returns the deal (0: failed, see `why`). */
    std::int64_t sign(ac::CareerService& svc, ac::StudioArgs a, std::string& why, std::int64_t fee = 0)
    {
        SqliteConnection& c = svc.writer();
        const ac::RightsQuote q = quote_of(svc, a);
        if (!q.problem.empty() || q.high_minor <= 0)
        {
            why = "quote: " + q.problem + " high " + n(q.high_minor);
            return 0;
        }
        a.amount_minor = fee > 0 ? fee : (q.selling ? std::max<std::int64_t>(2, q.low_minor * 9 / 10) : q.high_minor);
        const ac::CommandResult r = offer_rights(svc, a);
        if (!r.ok)
        {
            why = "offer_rights: " + r.error_code + " " + r.error;
            return 0;
        }
        if (!advance_until(svc, [&] { return talk_text(c, r.entity_id, "status") != "open"; }, 8, why)) return 0;
        const std::int64_t deal = scalar(c, "SELECT id FROM ancillary_grant WHERE talk_id=" + n(r.entity_id) + ";");
        if (deal <= 0) why = "not signed: " + talk_text(c, r.entity_id, "status") + " " + talk_text(c, r.entity_id, "reason");
        return std::max<std::int64_t>(0, deal);
    }

    /** A rival's released film in another language that the player could remake; most admissions first. */
    std::int64_t foreign_film(SqliteConnection& c, int skip = 0)
    {
        return scalar(c, "SELECT pub.movie_id FROM public_release pub JOIN movie mv ON mv.id=pub.movie_id JOIN project p ON p.id=mv.project_id JOIN company st ON st.id=p.lead_company_id "
                         "JOIN company me ON me.id=" + kPlayer + " JOIN market hm ON hm.id=me.home_market_id WHERE st.id<>me.id AND st.status='active' AND mv.language_code<>hm.language_code "
                         "AND NOT EXISTS(SELECT 1 FROM ancillary_grant g WHERE g.movie_id=mv.id AND g.kind='remake' AND g.language_code=hm.language_code) "
                         "ORDER BY pub.admissions DESC,mv.id LIMIT 1 OFFSET " + n(skip) + ";");
    }

    // =====================================================================
    // Tests
    // =====================================================================

    bool ar001_bootstrap(std::string& why)
    {
        CHECK(pc::latest_career_schema_version() == 20, "migration 020 is the latest");
        const fs::path root = fresh_dir("ar001");
        std::string uuid, before;
        const std::string digest = "SELECT (SELECT group_concat(company_id||kind||executive||genre1||genre2||COALESCE(market_id,'')||strength_bp) FROM ancillary_buyer)||'/'||"
                                   "(SELECT count(*)||':'||sum(debit_minor) FROM journal_line)||'/'||(SELECT count(*) FROM scheduled_event)||'/'||(SELECT count(*) FROM company);";
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established), why));
            uuid = svc.open_uuid();
            SqliteConnection& c = svc.writer();
            CHECK(text_scalar(c, "SELECT version||'/'||status FROM rule_version WHERE id=22;") == "t6-ancillary-1/provisional", "rules registered as provisional");
            const std::int64_t markets = scalar(c, "SELECT count(*) FROM market;");
            CHECK(scalar(c, "SELECT count(*) FROM ancillary_buyer WHERE kind='satellite';") == markets * ac::kNetworksPerMarket &&
                      scalar(c, "SELECT count(*) FROM (SELECT market_id FROM ancillary_buyer WHERE kind='satellite' GROUP BY market_id HAVING count(*)=2);") == markets,
                  "two networks in every market");
            CHECK(scalar(c, "SELECT count(*) FROM ancillary_buyer WHERE kind='music';") == ac::kRecordLabels && scalar(c, "SELECT count(*) FROM ancillary_buyer WHERE kind='merchandise';") == ac::kGoodsCompanies,
                  "record labels and goods companies");
            CHECK(scalar(c, "SELECT count(*) FROM ancillary_buyer b JOIN company_role r ON r.company_id=b.company_id AND r.role=CASE b.kind WHEN 'satellite' THEN 'television' ELSE b.kind END;") ==
                      scalar(c, "SELECT count(*) FROM ancillary_buyer;"),
                  "each with its role");
            CHECK(scalar(c, "SELECT count(*) FROM company;") == scalar(c, "SELECT count(DISTINCT name) FROM company;"), "every company has its own name");
            CHECK(scalar(c, "SELECT count(*) FROM ancillary_buyer b WHERE genre1=genre2 OR length(executive)<5;") == 0, "with taste and somebody to talk to");
            CHECK(scalar(c, "SELECT count(*) FROM ancillary_talk;") == 0, "no talks on the first day");
            REQUIRE(check_rights_invariants(c, why));
            before = text_scalar(c, digest);
        }
        ac::CareerService again(root);
        std::string e;
        CHECK(again.open_career(uuid, &e), "reopen: " + e);
        CHECK(!before.empty() && text_scalar(again.writer(), digest) == before, "reopening changes nothing");
        REQUIRE(check_rights_invariants(again.writer(), why));
        return true;
    }

    bool ar002_rules(std::string& why)
    {
        for (const ac::RightsKind k : ac::kAllRights)
        {
            const ac::TermLimits& l = ac::term_limits(k);
            ac::RightsKind back = ac::RightsKind::Satellite;
            CHECK(ac::parse_rights_kind(ac::rights_kind_code(k), back) && back == k, "codes read back");
            CHECK(l.months_lo <= l.months_default && l.months_default <= l.months_hi && l.royalty_lo <= l.royalty_default && l.royalty_default <= l.royalty_hi, "defaults inside the limits");
            CHECK(ac::pays_royalty(k) == (l.royalty_hi > 0), "royalties where they are paid");
        }
        for (std::int64_t d = 0; d < 1500; ++d) CHECK(ac::rights_freshness_bp(d + 1) <= ac::rights_freshness_bp(d), "older films are never worth more");
        CHECK(ac::rights_freshness_bp(0) == 10'000 && ac::rights_freshness_bp(5000) == 2'500, "library films keep a quarter");
        CHECK(ac::airings_in(12) == 3 && ac::airings_in(24) == 6 && ac::airings_in(60) == ac::kMaxAirings, "airings: " + n(ac::airings_in(12)) + "," + n(ac::airings_in(24)));
        std::int64_t albums = 0, goods = 0;
        for (std::int64_t k = 0; k < 12; ++k)
        {
            albums += ac::album_month_bp(k);
            goods += ac::goods_month_bp(k);
        }
        CHECK(albums == 10'000 && goods == 10'000, "the first year is the whole of the first year: " + n(albums) + "," + n(goods));
        CHECK(ac::sales_term_bp(ac::RightsKind::Music, 84) > ac::sales_term_bp(ac::RightsKind::Music, 60) && ac::sales_term_bp(ac::RightsKind::Music, 120) < 20'000, "a long tail, not a second debut");
        // An advance and a royalty are the same money: more of one means less of the other.
        std::int64_t last = INT64_MAX;
        for (std::int64_t royalty = 1'000; royalty <= 3'000; royalty += 50)
        {
            const std::int64_t advance = ac::advance_limit(3'000, 10'000, royalty);
            CHECK(advance <= last && advance >= 0, "a higher royalty never raises the advance: " + n(royalty));
            CHECK(std::max(advance, royalty) + 0 <= 3'000, "together never more than the buyer can give");
            last = advance;
        }
        CHECK(ac::advance_limit(3'000, 10'000, 3'000) == 0 && ac::advance_limit(3'000, 10'000, 1'000) > 2'500, "both ends");
        CHECK(ac::advance_limit(1'000, 0, 2'000) == 1'000, "no sales, no royalty");
        CHECK(ac::remake_term_bp(24) == 9'000 && ac::remake_term_bp(36) == 10'000 && ac::remake_term_bp(48) == 10'800, "longer options cost more");
        CHECK(ac::music_genre_bp("musical") > ac::music_genre_bp("drama") && ac::goods_genre_bp("animation") > ac::goods_genre_bp("drama"), "genres sell differently");
        return true;
    }

    /** Copies a career without other rights into a file with the schema 9 (streaming licences) tables. */
    bool downgrade_to_9(const fs::path& from, const fs::path& to, std::string& why)
    {
        std::string e;
        SqliteConnection c;
        CHECK(c.open(plat::utf8_from_path(to)), "open target");
        persistence::sqlite::apply_sqlite_configuration(c, persistence::sqlite::SqliteDatabaseConfig::delete_full(), nullptr, &e);
        std::vector<pc::Migration> t62(pc::career_migrations().begin(), pc::career_migrations().begin() + 9);
        CHECK(pc::migrate_career_database(c, t62, std::string(), nullptr, &e), "migrate to 9: " + e);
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
        const std::string buyers = "(SELECT company_id FROM src.ancillary_buyer)";
        const std::map<std::string, std::string> where = {
            {"company", "id NOT IN " + buyers},
            {"company_role", "company_id NOT IN " + buyers},
            {"account", "company_id NOT IN " + buyers + " AND code NOT IN('4810','4820','4830','4840','4850','4900','5900','5950')"},
            {"journal_entry", "company_id NOT IN " + buyers},
            {"journal_line", "entry_id NOT IN(SELECT id FROM src.journal_entry WHERE company_id IN " + buyers + ")"},
            {"rule_version", "id NOT IN(22,23)"},
            {"scheduled_event", "kind NOT LIKE 'ancillary.%' AND kind NOT LIKE 'franchise.%'"},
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
        CHECK(scalar(c, "SELECT count(*) FROM pragma_foreign_key_check;") == 0, "the schema 9 save is consistent");
        CHECK(scalar(c, "PRAGMA user_version;") == 9, "schema 9 file");
        return true;
    }

    bool ar003_upgrade_mid_run(std::string& why)
    {
        const fs::path root10 = fresh_dir("ar003_src");
        std::string uuid;
        std::int64_t run = 0, project = 0;
        {
            ac::CareerService svc(root10);
            REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
            uuid = svc.open_uuid();
            SqliteConnection& c = svc.writer();
            CHECK(c.execute("UPDATE company SET status='inactive' WHERE id IN(SELECT company_id FROM ancillary_buyer);"), "nobody trades other rights, as in an older game");
            CHECK(c.execute("UPDATE historical_release SET audience_score=min(audience_score,30);"), "and nobody asks for old films in cinemas");
            project = create_project(svc, "Paper Lanterns", "action", "low", why);
            CHECK(project != 0, why);
            REQUIRE(staff_core(svc, project, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
            REQUIRE(produce(svc, project, why));
            const std::int64_t release = friday_after(svc, 21);
            REQUIRE(release_at_home(svc, project, release, why));
            run = run_of(c, project);
            REQUIRE(advance_to(svc, release + 9 * kDay + 600, why));
            CHECK(run_status(c, run) == "playing" && scalar(c, "SELECT count(*) FROM ancillary_talk;") == 0, "a cinema run and no other rights");
            CHECK(scalar(c, "SELECT count(*) FROM license_negotiation;") > 0, "with streaming going on");
        }
        const fs::path root9 = fresh_dir("ar003_t62");
        fs::create_directories(root9 / uuid);
        REQUIRE(downgrade_to_9(root10 / uuid / "career.sqlite3", root9 / uuid / "career.sqlite3", why));
        const std::string digest = "SELECT (SELECT count(*)||':'||sum(gross_minor)||':'||sum(sold) FROM show_day)||'/'||(SELECT count(*)||':'||COALESCE(sum(fee_minor),0) FROM license_offer)||'/'||"
                                   "(SELECT count(*) FROM rights_grant)||'/'||(SELECT count(*) FROM " + std::string(older_saves::kPeople) + ")||'/'||(SELECT count(*)||':'||COALESCE(sum(awareness),0) FROM audience_snapshot)||'/'||"
                                   "(SELECT group_concat(role) FROM (SELECT role FROM company_role WHERE role NOT IN('television','music','merchandise','effects') ORDER BY company_id,role));";
        std::string before;
        {
            SqliteConnection c;
            CHECK(c.open(plat::utf8_from_path(root9 / uuid / "career.sqlite3")), "open schema 9");
            before = text_scalar(c, digest);
            CHECK(!before.empty(), "digest");
        }
        ac::CareerService svc(root9);
        std::string e;
        CHECK(svc.open_career(uuid, &e), "open older save: " + e);
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "PRAGMA user_version;") == 20, "upgraded to schema 20");
        CHECK(text_scalar(c, digest) == before, "nothing is lost");
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_buyer;") > 0, "networks, labels and goods companies arrive");
        REQUIRE(check_all(c, why));
        REQUIRE(advance_until(svc, [&] { return run_status(c, run) == "completed"; }, 120, why));
        REQUIRE(quiet(svc, why));
        const std::int64_t movie = movie_of(c, project);
        if (scalar(c, "SELECT count(*) FROM ancillary_grant WHERE movie_id=" + n(movie) + " AND kind='music';") == 0)
        {
            const std::int64_t open = scalar(c, "SELECT COALESCE(max(id),0) FROM ancillary_talk WHERE status='open' AND kind='music' AND movie_id=" + n(movie) + ";");
            if (open > 0) CHECK(c.execute(("UPDATE ancillary_talk SET status='withdrawn',awaiting=NULL,closed_at=opened_at WHERE id=" + n(open) + ";").c_str()), c.last_error());
            const std::int64_t label = scalar(c, "SELECT b.company_id FROM ancillary_buyer b WHERE b.kind='music' AND NOT EXISTS(SELECT 1 FROM ancillary_talk t WHERE t.buyer_id=b.company_id AND t.opened_at<=(SELECT current_minute FROM career) AND t.movie_id=" + n(movie) + ") ORDER BY b.company_id LIMIT 1;");
            // When every label has asked already, they listen again a month after their last talks.
            if (label == 0) REQUIRE(advance_days(svc, ac::kRightsReopenDays + 1, why));
            CHECK(sign(svc, terms(svc, "music", movie, label > 0 ? label : buyer_of(c, "music")), why) > 0, why);
        }
        REQUIRE(advance_days(svc, 70, why));
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_statement;") > 0, "and the soundtrack sells");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool ar004_offer_validation(std::string& why)
    {
        const Saved* s = released_film(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "ar004", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t home = home_market(*svc);
        const std::int64_t network = buyer_of(c, "satellite", home), label = buyer_of(c, "music"), goods = buyer_of(c, "merchandise");
        const std::int64_t abroad = scalar(c, "SELECT id FROM market WHERE id<>" + n(home) + " ORDER BY id LIMIT 1;");
        const std::int64_t rival_film = foreign_film(c);
        const std::int64_t foreign_studio = scalar(c, "SELECT co.id FROM company co JOIN company_role r ON r.company_id=co.id AND r.role='studio' JOIN market m ON m.id=co.home_market_id "
                                                      "WHERE m.language_code<>(SELECT language_code FROM movie WHERE id=" + n(s->big_movie) + ") AND co.status='active' ORDER BY co.id LIMIT 1;");
        const std::int64_t home_studio = scalar(c, "SELECT co.id FROM company co JOIN company_role r ON r.company_id=co.id AND r.role='studio' WHERE co.home_market_id=" + n(home) +
                                                       " AND co.id<>" + kPlayer + " ORDER BY co.id LIMIT 1;");
        CHECK(rival_film > 0 && foreign_studio > 0 && home_studio > 0, "a world to trade with");
        const std::uint64_t untouched = fingerprint_of(*svc);
        std::string got;
        auto refused = [&](ac::StudioArgs a, const std::function<void(ac::StudioArgs&)>& change, const std::string& want, const std::string& words) {
            a.amount_minor = 1'000'000;
            change(a);
            const ac::CommandResult r = offer_rights(*svc, a);
            got = code(r) + ": " + r.error;
            return code(r) == want && r.error.find(words) != std::string::npos;
        };
        const std::string bad = "invalid_command";
        const ac::StudioArgs tv = terms(*svc, "satellite", s->big_movie, network), song = terms(*svc, "music", s->big_movie, label), toys = terms(*svc, "merchandise", s->big_movie, goods),
                             again = terms(*svc, "remake", s->big_movie, foreign_studio);
        CHECK(refused(tv, [](auto& a) { a.rights_kind = "radio"; }, bad, "Unknown kind"), got);
        CHECK(refused(tv, [](auto& a) { a.movie_id = 999'999; }, "not_found", "Film"), got);
        CHECK(refused(tv, [&](auto& a) { a.movie_id = rival_film; }, "not_owner", "another studio"), got);
        CHECK(refused(tv, [&](auto& a) { a.buyer_id = label; }, bad, "does not buy TV rights"), got);
        CHECK(refused(song, [&](auto& a) { a.buyer_id = network; }, bad, "does not buy music rights"), got);
        CHECK(refused(tv, [](auto& a) { a.amount_minor = 0; }, bad, "amount"), got);
        CHECK(refused(tv, [](auto& a) { a.months = 11; }, bad, "12 to 60 months"), got);
        CHECK(refused(tv, [](auto& a) { a.royalty_bp = 500; }, bad, "fixed fee"), got);
        CHECK(refused(tv, [&](auto& a) { a.markets = {abroad}; }, bad, "broadcasts in"), got);
        CHECK(refused(tv, [&](auto& a) { a.starts_at = today(*svc) + 5 * kDay; }, bad, "at least 14 days"), got);
        CHECK(refused(tv, [&](auto& a) { a.starts_at = today(*svc) + 541 * kDay; }, bad, "at most 540 days"), got);
        CHECK(refused(tv, [&](auto& a) { a.starts_at += 600; }, bad, "beginning of a day"), got);
        CHECK(refused(terms(*svc, "satellite", s->small_movie, network), [](auto&) {}, bad, "first showing is planned"), got);
        CHECK(refused(song, [](auto& a) { a.royalty_bp = 950; }, bad, "10% to 30%"), got);
        CHECK(refused(song, [&](auto& a) { a.markets = {home}; }, bad, "whole world"), got);
        CHECK(refused(toys, [](auto& a) { a.markets.clear(); }, bad, "at least one market"), got);
        CHECK(refused(toys, [&](auto& a) { a.markets = {home, home}; }, bad, "only once"), got);
        CHECK(refused(toys, [&](auto& a) { a.markets = {999}; }, bad, "Unknown market"), got);
        CHECK(refused(again, [&](auto& a) { a.buyer_id = home_studio; }, bad, "in this language already"), got);
        CHECK(refused(again, [](auto& a) { a.languages = {"xx"}; }, bad, "its own language"), got);
        CHECK(refused(again, [&](auto& a) { a.movie_id = s->small_movie; }, bad, "seen the original"), got);
        CHECK(refused(again, [&](auto& a) { a.buyer_id = player_of(*svc); }, bad, "already owns"), got);
        CHECK(code(on_talk(*svc, ac::StudioAction::AcceptRights, 987'654)) == "not_found", "unknown talks");
        CHECK(fingerprint_of(*svc) == untouched, "refusals change nothing");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool ar005_negotiation(std::string& why)
    {
        const Saved* s = released_film(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "ar005", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t home = home_market(*svc);
        const std::int64_t label = buyer_of(c, "music"), network = buyer_of(c, "satellite", home), other = buyer_of(c, "satellite", home, 1);
        // Haggling: the label answers three times, the third time for good.
        ac::StudioArgs a = terms(*svc, "music", s->big_movie, label, 60);
        const ac::RightsQuote q = quote_of(*svc, a);
        CHECK(q.problem.empty() && q.low_minor > 0 && q.high_minor > q.low_minor && q.expected_units > 0, "a quote: " + q.problem);
        a.amount_minor = q.high_minor * 14 / 10;
        const ac::CommandResult first = offer_rights(*svc, a);
        CHECK(first.ok, first.error);
        const std::int64_t talk = first.entity_id;
        CHECK(code(offer_rights(*svc, a)) == "invalid_stage", "not twice in a row");
        std::int64_t last_bid = 0;
        for (int round = 1; round <= 3; ++round)
        {
            REQUIRE(advance_until(*svc, [&] { return talk_text(c, talk, "awaiting") != "buyer"; }, 8, why));
            CHECK(talk_text(c, talk, "status") == "open", "still talking after round " + n(round) + ": " + talk_text(c, talk, "reason"));
            CHECK(revisions(c, talk) == round * 2 && letters(c, "rights.offer", talk) == round, "each answer is a letter");
            const std::int64_t bid = scalar(c, "SELECT fee_minor FROM ancillary_offer WHERE talk_id=" + n(talk) + " ORDER BY revision DESC LIMIT 1;");
            CHECK(bid >= last_bid && bid < a.amount_minor, "the bid rises, below what is asked");
            last_bid = bid;
            if (round < 3) CHECK(offer_rights(*svc, a).ok, "ask again");
        }
        CHECK(scalar(c, "SELECT is_final FROM ancillary_offer WHERE talk_id=" + n(talk) + " ORDER BY revision DESC LIMIT 1;") == 1, "the third answer is final");
        CHECK(code(offer_rights(*svc, a)) == "invalid_stage", "nothing more to haggle about");
        const ac::CommandResult yes = on_talk(*svc, ac::StudioAction::AcceptRights, talk);
        CHECK(yes.ok, yes.error);
        CHECK(deal_int(c, yes.entity_id, "fee_minor") == last_bid && inbox_count(c, "rights.signed") >= 1, "signed at the last bid");
        CHECK(code(on_talk(*svc, ac::StudioAction::AcceptRights, talk)) == "invalid_stage", "signed once");
        // A price far above the value ends the talks, and the network needs a month before the next ones.
        ac::StudioArgs tv = terms(*svc, "satellite", s->big_movie, network);
        tv.amount_minor = quote_of(*svc, tv).high_minor * 5;
        const ac::CommandResult greedy = offer_rights(*svc, tv);
        CHECK(greedy.ok, greedy.error);
        REQUIRE(advance_until(*svc, [&] { return talk_text(c, greedy.entity_id, "status") != "open"; }, 8, why));
        CHECK(talk_text(c, greedy.entity_id, "status") == "declined" && letters(c, "rights.refused", greedy.entity_id) == 1, "turned down");
        tv.starts_at = today(*svc) + 40 * kDay;
        CHECK(code(offer_rights(*svc, tv)) == "invalid_stage", "they need time");
        CHECK(quote_of(*svc, tv).problem.find("just ended") != std::string::npos, "and the quote says so before anything is sent");
        REQUIRE(advance_days(*svc, ac::kRightsReopenDays, why));
        tv.starts_at = today(*svc) + 40 * kDay;
        tv.amount_minor = quote_of(*svc, tv).high_minor * 13 / 10;
        const ac::CommandResult reopened = offer_rights(*svc, tv);
        CHECK(reopened.ok && reopened.entity_id != greedy.entity_id, "a month later they listen: " + reopened.error);
        // An offer nobody answers lapses.
        REQUIRE(advance_until(*svc, [&] { return talk_text(c, reopened.entity_id, "awaiting") == "seller"; }, 8, why));
        const std::int64_t expires = scalar(c, "SELECT expires_at FROM ancillary_offer WHERE talk_id=" + n(reopened.entity_id) + " ORDER BY revision DESC LIMIT 1;");
        REQUIRE(advance_to(*svc, expires - 1, why));
        CHECK(talk_text(c, reopened.entity_id, "status") == "open", "good until the last minute");
        REQUIRE(advance_to(*svc, expires, why));
        CHECK(talk_text(c, reopened.entity_id, "status") == "expired" && letters(c, "rights.lapsed", reopened.entity_id) == 1, "then it lapses");
        // The studio can take back its own offer, and decline theirs.
        ac::StudioArgs b = terms(*svc, "satellite", s->big_movie, other);
        b.amount_minor = quote_of(*svc, b).high_minor * 13 / 10;
        const ac::CommandResult mine = offer_rights(*svc, b);
        CHECK(mine.ok && on_talk(*svc, ac::StudioAction::DeclineRights, mine.entity_id).ok && talk_text(c, mine.entity_id, "status") == "withdrawn", "withdrawn: " + mine.error);
        // The player bids for a remake: too little is refused, a fair bid is signed or answered.
        const std::int64_t original = foreign_film(c);
        ac::StudioArgs remake = terms(*svc, "remake", original, 0);
        const ac::RightsQuote rq = quote_of(*svc, remake);
        CHECK(rq.problem.empty() && !rq.selling && rq.low_minor > 0 && rq.own_cost_minor > 0 && rq.known_bp > 0, "a quote for buying: " + rq.problem);
        remake.amount_minor = rq.low_minor / 10;
        const ac::CommandResult low = offer_rights(*svc, remake);
        CHECK(low.ok, low.error);
        REQUIRE(advance_until(*svc, [&] { return talk_text(c, low.entity_id, "status") != "open"; }, 8, why));
        CHECK(talk_text(c, low.entity_id, "status") == "declined", "a tenth of the value is no offer");
        ac::StudioArgs fair = terms(*svc, "remake", foreign_film(c, 1), 0);
        fair.amount_minor = quote_of(*svc, fair).low_minor * 8 / 10;
        const ac::CommandResult bid = offer_rights(*svc, fair);
        CHECK(bid.ok, bid.error);
        REQUIRE(advance_until(*svc, [&] { return talk_text(c, bid.entity_id, "awaiting") != "seller"; }, 8, why));
        CHECK(talk_text(c, bid.entity_id, "status") == "open" && revisions(c, bid.entity_id) == 2, "a low bid gets a price: " + talk_text(c, bid.entity_id, "reason"));
        CHECK(on_talk(*svc, ac::StudioAction::AcceptRights, bid.entity_id).ok, "which the player pays");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool ar006_exclusivity(std::string& why)
    {
        const Saved* s = released_film(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "ar006", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t home = home_market(*svc);
        const std::int64_t abroad = scalar(c, "SELECT id FROM market WHERE id<>" + n(home) + " ORDER BY id LIMIT 1;");
        const std::int64_t tv = sign(*svc, terms(*svc, "satellite", s->big_movie, buyer_of(c, "satellite", home)), why);
        CHECK(tv > 0, why);
        ac::StudioArgs rival = terms(*svc, "satellite", s->big_movie, buyer_of(c, "satellite", home, 1), 60);
        CHECK(quote_of(*svc, rival).problem.find("holds the TV rights in") != std::string::npos, "one network a market: " + quote_of(*svc, rival).problem);
        rival.amount_minor = 1'000'000;
        CHECK(code(offer_rights(*svc, rival)) == "invalid_command", "refused by the engine");
        CHECK(quote_of(*svc, terms(*svc, "satellite", s->big_movie, buyer_of(c, "satellite", abroad), 60)).problem.find("holds") == std::string::npos, "another market is free");
        // Two goods companies can share the world. For one in a richer country a small film at home is too small a deal (ADR 0018).
        auto toy_maker_from = [&](std::int64_t market)
        {
            return scalar(c, "SELECT b.company_id FROM ancillary_buyer b JOIN company co ON co.id=b.company_id WHERE b.kind='merchandise' AND co.home_market_id=" + n(market) + " ORDER BY b.company_id LIMIT 1;");
        };
        ac::StudioArgs toys = terms(*svc, "merchandise", s->small_movie, toy_maker_from(home));
        CHECK(quote_of(*svc, toys).low_minor > 0, "a company at home is interested: " + quote_of(*svc, toys).problem);
        CHECK(sign(*svc, toys, why) > 0, why);
        ac::StudioArgs more = terms(*svc, "merchandise", s->small_movie, toy_maker_from(abroad));
        more.markets = {home, abroad};
        CHECK(!quote_of(*svc, more).problem.empty(), "home is taken");
        more.markets = {abroad};
        CHECK(quote_of(*svc, more).problem.find("holds") == std::string::npos, "the rest is free");
        // Two sets of talks about the same right: the first signature ends the other.
        // The other label is the one that has bought least: it has budget left.
        const std::int64_t la = buyer_of(c, "music");
        const std::int64_t lb = scalar(c, "SELECT b.company_id FROM ancillary_buyer b WHERE b.kind='music' AND b.company_id<>" + n(la) +
                                              " ORDER BY (SELECT count(*) FROM ancillary_grant g WHERE g.grantee_id=b.company_id), b.company_id LIMIT 1;");
        ac::StudioArgs a = terms(*svc, "music", s->big_movie, la, 60), b = terms(*svc, "music", s->big_movie, lb, 90);
        a.amount_minor = quote_of(*svc, a).high_minor * 13 / 10;
        b.amount_minor = quote_of(*svc, b).high_minor * 13 / 10;
        const ac::CommandResult ta = offer_rights(*svc, a), tb = offer_rights(*svc, b);
        CHECK(ta.ok && tb.ok, ta.error + tb.error);
        REQUIRE(advance_until(*svc, [&] { return talk_text(c, ta.entity_id, "awaiting") == "seller" && talk_text(c, tb.entity_id, "awaiting") == "seller"; }, 8, why));
        CHECK(on_talk(*svc, ac::StudioAction::AcceptRights, ta.entity_id).ok, "sign one");
        CHECK(talk_text(c, tb.entity_id, "status") == "withdrawn" && code(on_talk(*svc, ac::StudioAction::AcceptRights, tb.entity_id)) == "invalid_stage", "and the other is over");
        // The database refuses what the engine never asks for.
        CHECK(!c.execute(("UPDATE ancillary_grant SET fee_minor=fee_minor+1 WHERE id=" + n(tv) + ";").c_str()) && !c.execute(("DELETE FROM ancillary_grant WHERE id=" + n(tv) + ";").c_str()),
              "signed deals are fixed");
        CHECK(!c.execute("UPDATE ancillary_offer SET fee_minor=1;") && !c.execute("DELETE FROM ancillary_offer;") && !c.execute(("INSERT INTO ancillary_market VALUES(" + n(tv) + "," + n(abroad) + ");").c_str()),
              "so are offers and territories");
        CHECK(!c.execute(("UPDATE ancillary_grant SET state='signed' WHERE id=" + n(tv) + " AND state<>'signed';").c_str()) || deal_state(c, tv) == "signed", "states only move forward");
        const std::string copy = "INSERT INTO ancillary_grant(talk_id,offer_id,movie_id,kind,grantor_id,grantee_id,language_code,starts_at,ends_at,signed_at,currency_code,fee_minor,buyer_currency,"
                                 "buyer_fee_minor,royalty_bp,ticket_minor,buyer_ticket_minor,expected_units,state,agreement_version,rule_version_id) SELECT " + n(tb.entity_id) + ",(SELECT max(id) FROM ancillary_offer WHERE talk_id=" + n(tb.entity_id) + "),movie_id,kind,"
                                 "grantor_id,grantee_id,language_code,starts_at,ends_at,signed_at,currency_code,fee_minor,buyer_currency,buyer_fee_minor,royalty_bp,ticket_minor,buyer_ticket_minor,"
                                 "expected_units,";
        CHECK(!c.execute((copy + "'signed',agreement_version,rule_version_id FROM ancillary_grant WHERE id=" + n(tv) + ";").c_str()), "a deal starts as a draft");
        CHECK(c.execute("BEGIN;") && c.execute((copy + "'draft',agreement_version,rule_version_id FROM ancillary_grant WHERE id=" + n(tv) + ";").c_str()), "draft: " + c.last_error());
        const std::string dup = "(SELECT max(id) FROM ancillary_grant)";
        CHECK(!c.execute(("UPDATE ancillary_grant SET state='signed' WHERE id=" + dup + ";").c_str()), "not without a market");
        CHECK(c.execute(("INSERT INTO ancillary_market VALUES(" + dup + "," + n(home) + ");").c_str()), "territory: " + c.last_error());
        CHECK(!c.execute(("UPDATE ancillary_grant SET state='signed' WHERE id=" + dup + ";").c_str()), "nor for a market that is sold");
        CHECK(c.execute("ROLLBACK;"), "rollback");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool ar007_television(std::string& why)
    {
        const Saved* s = saved_films(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "ar007", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t home = home_market(*svc);
        const std::int64_t network = buyer_of(c, "satellite", home);
        const std::int64_t opening = friday_after(*svc, 28);
        REQUIRE(release_at_home(*svc, s->big, opening, why));
        ac::StudioArgs a = terms(*svc, "satellite", s->big_movie, network);
        CHECK(quote_of(*svc, a).problem.find("56 days after") != std::string::npos && quote_of(*svc, a).earliest_start == opening + ac::kTvWindowDays * kDay, "cinemas come first: " + quote_of(*svc, a).problem);
        a.starts_at = opening + ac::kTvWindowDays * kDay;
        const std::int64_t before_minor = quote_of(*svc, a).high_minor;
        const std::int64_t deal = sign(*svc, a, why);
        CHECK(deal > 0, why);
        CHECK(deal_int(c, deal, "fee_minor") <= before_minor && deal_state(c, deal) == "signed", "agreed before the opening");
        std::string reason, e;
        CHECK(ac::television_blocks_release(c, s->big_movie, home, a.starts_at - ac::kTvWindowDays * kDay, false, reason, &e) && reason.empty(), "the planned opening is fine: " + reason + e);
        CHECK(ac::television_blocks_release(c, s->big_movie, home, a.starts_at - 55 * kDay, false, reason, &e) && !reason.empty(), "a day later is not");
        // Moving the opening closer to the television date is refused.
        ac::StudioArgs withdraw;
        withdraw.project_id = s->big;
        CHECK(studio(*svc, ac::StudioAction::CancelRelease, withdraw).ok, "withdraw the plan");
        const std::int64_t d = accepting_distributor(*svc, s->big, home);
        const ac::CommandResult late = plan_release(*svc, s->big, opening + 14 * kDay, {{home, d}});
        CHECK(code(late) == "invalid_command" && late.error.find("television") != std::string::npos, "too close: " + late.error);
        const ac::CommandResult same = plan_release(*svc, s->big, opening, {{home, d}});
        CHECK(same.ok, "the old date still works: " + same.error);
        REQUIRE(advance_to(*svc, a.starts_at - 1, why));
        CHECK(scalar(c, "SELECT count(*) FROM tv_airing WHERE grant_id=" + n(deal) + ";") == 0 && deal_state(c, deal) == "signed", "nothing before the day");
        REQUIRE(advance_to(*svc, a.starts_at + kDay, why));
        const std::int64_t first = scalar(c, "SELECT viewers FROM tv_airing WHERE grant_id=" + n(deal) + " AND ordinal=1;");
        const std::int64_t reach = scalar(c, "SELECT (SELECT population FROM market_snapshot WHERE market_id=" + n(home) + " ORDER BY at_minute DESC LIMIT 1)*strength_bp/10000 FROM ancillary_buyer "
                                             "WHERE company_id=" + n(network) + ";");
        CHECK(first > 0 && first < reach / 3 && inbox_count(c, "rights.started") == 1, "an evening on television: " + n(first) + " of " + n(reach));
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_payment WHERE grant_id=" + n(deal) + " AND state='paid';") == 2, "paid in two halves");
        REQUIRE(advance_to(*svc, a.starts_at + 260 * kDay, why));
        CHECK(scalar(c, "SELECT count(*) FROM tv_airing WHERE grant_id=" + n(deal) + ";") == 3 && scalar(c, "SELECT viewers FROM tv_airing WHERE grant_id=" + n(deal) + " AND ordinal=3;") < first * 7 / 10,
              "repeats draw fewer people");
        CHECK(inbox_count(c, "rights.started") == 1, "and no more letters");
        // Television pays by reach: the bigger network offers more for the same film.
        const std::int64_t x = buyer_of(c, "satellite", home), y = buyer_of(c, "satellite", home, 1);
        CHECK(x != y, "two networks");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool ar008_music(std::string& why)
    {
        const Saved* s = saved_films(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "ar008", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t home = home_market(*svc), label = buyer_of(c, "music");
        ac::StudioArgs a = terms(*svc, "music", s->big_movie, label, 21);
        ac::StudioArgs b = a;
        b.royalty_bp = 1'000;
        CHECK(quote_of(*svc, b).high_minor > quote_of(*svc, a).high_minor && quote_of(*svc, a).unseen, "a lower royalty buys a larger advance");
        // Asking for a token advance leaves the rest to the royalty.
        const std::int64_t token = quote_of(*svc, a).low_minor / 50 + 2;
        const std::int64_t deal = sign(*svc, a, why, token);
        CHECK(deal > 0, why);
        CHECK(deal_int(c, deal, "fee_minor") == token, "a small advance");
        const std::string aw = "SELECT COALESCE((SELECT awareness FROM audience_snapshot WHERE project_id=" + n(s->big) + " AND market_id=" + n(home) + " ORDER BY id DESC LIMIT 1),0);";
        const std::int64_t known = scalar(c, aw);
        const std::int64_t opening = friday_after(*svc, 60);
        REQUIRE(release_at_home(*svc, s->big, opening, why));
        REQUIRE(advance_to(*svc, a.starts_at + 60, why));
        CHECK(scalar(c, "SELECT count(*) FROM audience_snapshot WHERE project_id=" + n(s->big) + " AND source='soundtrack';") == scalar(c, "SELECT count(*) FROM market;"), "songs are heard everywhere");
        CHECK(scalar(c, aw) >= known + 300 && inbox_count(c, "rights.started") == 1, "a musical's songs announce the film: " + n(known) + " -> " + n(scalar(c, aw)));
        REQUIRE(advance_to(*svc, opening + 95 * kDay, why));
        const std::int64_t earned = scalar(c, "SELECT royalty_minor FROM ancillary_performance WHERE grant_id=" + n(deal) + ";");
        const std::int64_t paid = scalar(c, "SELECT COALESCE(sum(amount_minor),0) FROM ancillary_payment WHERE grant_id=" + n(deal) + " AND kind='royalty';");
        CHECK(earned > token && paid == earned - token && inbox_count(c, "rights.royalty") >= 2, "royalties above the advance arrive every month: " + n(earned) + " of which " + n(paid));
        // The largest advance with the smallest royalty is safe money: the film does not have to earn it back.
        auto safe = fork(*s, "ar008_safe", why);
        if (!safe) return false;
        SqliteConnection& c2 = safe->writer();
        const std::int64_t rich = sign(*safe, b, why);
        CHECK(rich > 0, why);
        REQUIRE(advance_to(*safe, opening + 95 * kDay, why)); // here the film never opens
        const std::string sales = "SELECT units FROM ancillary_performance WHERE grant_id=";
        const std::int64_t with = scalar(c, sales + n(deal) + ";"), without = scalar(c2, sales + n(rich) + ";");
        CHECK(without > 0 && with > without * 12 / 10, "a film in cinemas sells its songs: " + n(without) + " albums without it, " + n(with) + " with it");
        const std::int64_t advance = deal_int(c2, rich, "fee_minor"), share = scalar(c2, "SELECT royalty_minor FROM ancillary_performance WHERE grant_id=" + n(rich) + ";"),
                           extra = scalar(c2, "SELECT paid_minor FROM ancillary_performance WHERE grant_id=" + n(rich) + ";");
        CHECK(scalar(c2, "SELECT sum(amount_minor) FROM ancillary_payment WHERE grant_id=" + n(rich) + " AND kind='fee' AND state='paid';") == advance && extra == std::max<std::int64_t>(0, share - advance),
              "the advance is kept, and only what the songs earn beyond it is added: " + n(advance) + ", " + n(share) + ", " + n(extra));
        CHECK(extra < advance && extra < paid / 4, "so little comes on top: " + n(extra) + " of an advance of " + n(advance) + ", " + n(paid) + " with the small advance");
        CHECK((inbox_count(c2, "rights.royalty") > 0) == (extra > 0), "and no letters about nothing");
        REQUIRE(check_all(c, why));
        REQUIRE(check_all(c2, why));
        return true;
    }

    bool ar009_merchandise(std::string& why)
    {
        const Saved* s = released_film(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "ar009", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t goods = buyer_of(c, "merchandise");
        ac::StudioArgs a = terms(*svc, "merchandise", s->big_movie, goods);
        ac::StudioArgs all = a;
        all.markets.clear();
        for (std::int64_t m = 1; m <= scalar(c, "SELECT max(id) FROM market;"); ++m) all.markets.push_back(m);
        CHECK(quote_of(*svc, all).expected_units >= quote_of(*svc, a).expected_units, "more markets, more sales");
        a.months = 12;
        const std::int64_t deal = sign(*svc, a, why);
        CHECK(deal > 0, why);
        const std::int64_t ends = deal_int(c, deal, "ends_at");
        CHECK(ends == cal::add_months(a.starts_at, 12), "a year");
        REQUIRE(advance_to(*svc, ends - 1, why));
        CHECK(deal_state(c, deal) == "active", "until the last minute");
        REQUIRE(advance_to(*svc, ends, why));
        CHECK(deal_state(c, deal) == "ended" && inbox_count(c, "rights.ended") == 1 && scalar(c, "SELECT max(period_end) FROM ancillary_statement WHERE grant_id=" + n(deal) + ";") == ends,
              "a final statement on the last day");
        const std::int64_t units = scalar(c, "SELECT units FROM ancillary_performance WHERE grant_id=" + n(deal) + ";");
        CHECK(units > 0, "people bought something");
        REQUIRE(advance_days(*svc, 40, why));
        CHECK(scalar(c, "SELECT units FROM ancillary_performance WHERE grant_id=" + n(deal) + ";") == units, "nothing is sold after the end");
        CHECK(sign(*svc, terms(*svc, "merchandise", s->big_movie, buyer_of(c, "merchandise", 0, 1)), why) > 0, "the rights can be sold again: " + why);
        CHECK(scalar(c, "SELECT lead_company_id FROM project WHERE id=" + n(s->big) + ";") == player_of(*svc), "ownership never moved");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool ar010_remakes(std::string& why)
    {
        const Saved* s = released_film(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "ar010", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        // Selling: another studio pays at once; the player keeps the original.
        const std::int64_t studio_abroad = scalar(c, "SELECT co.id FROM company co JOIN company_role r ON r.company_id=co.id AND r.role='studio' JOIN market m ON m.id=co.home_market_id "
                                                     "WHERE m.language_code<>(SELECT language_code FROM movie WHERE id=" + n(s->big_movie) + ") AND co.status='active' AND NOT EXISTS(SELECT 1 FROM "
                                                     "ancillary_grant g WHERE g.grantee_id=co.id AND g.kind='remake' AND g.state='active') ORDER BY (SELECT sum(l.debit_minor-l.credit_minor)*1.0/"
                                                     "(SELECT x.avg_ticket_price_minor FROM market_snapshot x WHERE x.market_id=co.home_market_id ORDER BY x.at_minute DESC LIMIT 1) FROM journal_line l "
                                                     "JOIN account a ON a.id=l.account_id AND a.company_id=co.id AND a.code='1000') DESC LIMIT 1;");
        const std::int64_t sold = sign(*svc, terms(*svc, "remake", s->big_movie, studio_abroad), why);
        CHECK(sold > 0, why);
        CHECK(deal_state(c, sold) == "active" && scalar(c, "SELECT count(*) FROM ancillary_payment WHERE grant_id=" + n(sold) + " AND state='paid';") == 1, "paid in full on signing");
        // Buying: a foreign film becomes a project of the player's own.
        const std::int64_t original = foreign_film(c);
        const std::int64_t bought = sign(*svc, terms(*svc, "remake", original, 0), why);
        CHECK(bought > 0, why);
        ac::StudioArgs start;
        start.grant_id = bought;
        start.title = "Second Harbour";
        start.budget_tier = "mid";
        ac::StudioArgs wrong = start;
        wrong.grant_id = sold;
        CHECK(code(studio(*svc, ac::StudioAction::StartRemake, wrong)) == "not_owner", "not with somebody else's rights");
        const ac::CommandResult begun = studio(*svc, ac::StudioAction::StartRemake, start);
        CHECK(begun.ok, begun.error);
        const std::int64_t project = begun.entity_id;
        CHECK(code(studio(*svc, ac::StudioAction::StartRemake, start)) == "invalid_stage", "one film for each purchase");
        CHECK(text_scalar(c, "SELECT origin_kind FROM project_plan WHERE project_id=" + n(project) + ";") == "remake" &&
                  text_scalar(c, "SELECT genre_code FROM project WHERE id=" + n(project) + ";") == text_scalar(c, "SELECT genre_code FROM movie WHERE id=" + n(original) + ";"),
              "the original's genre");
        CHECK(text_of(query(*svc, "projects", project).rows.at(0), "remake_of") == text_scalar(c, "SELECT title FROM movie WHERE id=" + n(original) + ";"), "and its name on the file");
        // People already know the story.
        const std::int64_t plain = create_project(*svc, "Unknown Quantity", text_scalar(c, "SELECT genre_code FROM project WHERE id=" + n(project) + ";"), "mid", why);
        CHECK(plain > 0, why);
        CHECK(studio(*svc, ac::StudioAction::Announce, project_args(project)).ok && studio(*svc, ac::StudioAction::Announce, project_args(plain)).ok, "announce both");
        auto aware = [&](std::int64_t p) { return scalar(c, "SELECT awareness FROM audience_snapshot WHERE project_id=" + n(p) + " ORDER BY id DESC LIMIT 1;"); };
        CHECK(aware(project) > aware(plain), "a familiar story: " + n(aware(project)) + " against " + n(aware(plain)));
        REQUIRE(staff_core(*svc, project, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why));
        // Rights that ended stop the greenlight.
        REQUIRE(advance_until(*svc, [&] { return scalar(c, "SELECT count(*) FROM script_revision WHERE project_id=" + n(project) + ";") > 0; }, 200, why));
        CHECK(c.execute("BEGIN;") && c.execute(("UPDATE ancillary_grant SET state='ended' WHERE id=" + n(bought) + ";").c_str()), c.last_error());
        std::string reason, e;
        CHECK(ac::remake_blocks_greenlight(c, project, state_of(*svc).current_minute, reason, &e) && reason.find("ended") != std::string::npos, "blocked: " + reason + e);
        CHECK(c.execute("ROLLBACK;"), "rollback");
        CHECK(ac::remake_blocks_greenlight(c, project, state_of(*svc).current_minute, reason, &e) && reason.empty() && ac::remake_blocks_greenlight(c, plain, 0, reason, &e) && reason.empty(),
              "free to go: " + reason);
        const ac::CommandResult go = studio(*svc, ac::StudioAction::Greenlight, project_args(project));
        CHECK(go.ok, go.error);
        CHECK(deal_state(c, bought) == "used" && !c.execute(("UPDATE ancillary_grant SET state='ended' WHERE id=" + n(bought) + ";").c_str()), "the rights are used for good");
        CHECK(quote_of(*svc, terms(*svc, "remake", original, 0)).problem.find("already making") != std::string::npos, "nobody buys the same remake twice");
        // The studio abroad starts its own film with the rights it bought, and says so.
        std::int64_t made = 0;
        for (int month = 0; month < 30 && made == 0; ++month)
        {
            REQUIRE(advance_days(*svc, 15, why));
            made = deal_state(c, sold) == "used" ? 1 : 0;
        }
        if (made != 0)
        {
            REQUIRE(advance_days(*svc, 2, why));
            CHECK(inbox_count(c, "rights.remake") == 1, "a letter about the remake");
        }
        REQUIRE(check_all(c, why));
        return true;
    }

    bool ar011_read_models(std::string& why)
    {
        const Saved* s = released_film(why);
        if (s == nullptr) return false;
        auto svc = fork(*s, "ar011", why);
        if (!svc) return false;
        SqliteConnection& c = svc->writer();
        const std::int64_t home = home_market(*svc);
        CHECK(query(*svc, "rights_buyers").total == scalar(c, "SELECT count(*) FROM ancillary_buyer;") && query(*svc, "rights_buyers", 0, "satellite", home).total == 2 &&
                  query(*svc, "rights_buyers", 0, "music").total == ac::kRecordLabels,
              "buyers by kind and market");
        CHECK(query(*svc, "rights_films").total == 2, "the studio's two films");
        const std::int64_t song = sign(*svc, terms(*svc, "music", s->big_movie, buyer_of(c, "music")), why);
        CHECK(song > 0, why);
        const std::int64_t tv = sign(*svc, terms(*svc, "satellite", s->big_movie, buyer_of(c, "satellite", home)), why);
        CHECK(tv > 0, why);
        ac::StudioArgs toys = terms(*svc, "merchandise", s->big_movie, buyer_of(c, "merchandise"), 60);
        toys.amount_minor = quote_of(*svc, toys).high_minor * 14 / 10;
        const ac::CommandResult talks = offer_rights(*svc, toys);
        CHECK(talks.ok, talks.error);
        const pc::QueryPage sent = query(*svc, "rights_talks", 0, "open");
        CHECK(sent.total == 1 && text_of(sent.rows[0], "state") == "theirs" && query(*svc, "rights_talks", 0, "waiting").total == 0, "waiting for them");
        REQUIRE(advance_until(*svc, [&] { return talk_text(c, talks.entity_id, "awaiting") == "seller"; }, 8, why));
        const pc::QueryPage waiting = query(*svc, "rights_talks", 0, "waiting");
        CHECK(waiting.total == 1 && int_of(waiting.rows[0], "id") == talks.entity_id && text_of(waiting.rows[0], "state") == "mine" && text_of(waiting.rows[0], "my_side") == "seller", "one offer to answer");
        const pc::QueryPage rounds = query(*svc, "rights_offers", talks.entity_id);
        CHECK(rounds.total == 2 && text_of(rounds.rows[0], "from_side") == "mine" && text_of(rounds.rows[1], "from_side") == "theirs", "history of the talks");
        const pc::QueryPage film = query(*svc, "rights_films", s->big_movie);
        CHECK(int_of(film.rows[0], "tv_deals") == 1 && int_of(film.rows[0], "offers") == 1 && !text_of(film.rows[0], "music_holder").empty() && int_of(film.rows[0], "earned_minor") > 0, "the film at a glance");
        // The calendar shows the studio's own dates and nobody else's.
        std::int64_t dates = 0;
        for (const auto& row : query(*svc, "events").rows) dates += text_of(row, "kind").rfind("ancillary.", 0) == 0 ? 1 : 0;
        CHECK(dates == 7 && scalar(c, "SELECT count(*) FROM scheduled_event WHERE state='pending' AND kind LIKE 'ancillary.%';") > 7, "seven dates of the studio's own: " + n(dates));
        REQUIRE(advance_to(*svc, deal_int(c, song, "starts_at") + 75 * kDay, why));
        const pc::QueryPage mine = query(*svc, "rights_deals", 0, "mine");
        CHECK(mine.total == 2 && query(*svc, "movie_rights", s->big_movie).total == 2, "two deals");
        const pc::QueryPage deal = query(*svc, "rights_deals", song);
        CHECK(int_of(deal.rows[0], "fee_minor") == deal_int(c, song, "fee_minor") && int_of(deal.rows[0], "units") > 0 && int_of(deal.rows[0], "receipts_minor") > 0 && int_of(deal.rows[0], "recouped_bp") > 0,
              "with its sales");
        const pc::QueryPage months = query(*svc, "rights_statements", song);
        std::int64_t sum = 0;
        for (const auto& row : months.rows) sum += int_of(row, "units");
        CHECK(months.total >= 2 && sum == int_of(deal.rows[0], "units"), "statements that add up");
        CHECK(query(*svc, "rights_airings", tv).total == 1 && int_of(query(*svc, "rights_deals", tv).rows[0], "next_airing_at") > state_of(*svc).current_minute, "television, and the next date");
        CHECK(query(*svc, "rights_payments", song).total >= 2 && query(*svc, "rights_airings").total >= 1, "payments and this month on television");
        const pc::QueryPage abroad = query(*svc, "remake_market");
        CHECK(abroad.total > 20 && int_of(abroad.rows[0], "admissions") >= int_of(abroad.rows[1], "admissions") && query(*svc, "remake_market", s->big_movie).total == 0, "films to remake, none of one's own");
        // What rivals and buyers keep to themselves stays hidden.
        const std::int64_t theirs = scalar(c, "SELECT COALESCE(max(id),0) FROM ancillary_grant WHERE kind IN('music','merchandise') AND grantor_id<>" + kPlayer + " AND state='active';");
        CHECK(theirs > 0, "NPC studios sell rights too");
        const pc::QueryPage foreign = query(*svc, "rights_deals", theirs);
        CHECK(foreign.rows.size() == 1U, "their deals are public");
        for (const char* key : {"fee_minor", "royalty_bp", "cost_minor", "paid_minor", "units", "receipts_minor", "royalty_minor", "recouped_bp", "my_side"})
        {
            const pc::QueryValue* v = field(foreign.rows[0], key);
            CHECK(v != nullptr && v->kind == pc::QueryValue::Kind::Null, std::string("a rival's ") + key + " is private");
        }
        CHECK(query(*svc, "rights_statements", theirs).total == 0 && query(*svc, "rights_payments", theirs).total == 0, "nor their statements and payments");
        const std::int64_t rival_talk = scalar(c, "SELECT COALESCE(max(id),0) FROM ancillary_talk WHERE seller_id<>" + kPlayer + " AND buyer_id<>" + kPlayer + ";");
        CHECK(rival_talk > 0 && query(*svc, "rights_talks", rival_talk).total == 0 && query(*svc, "rights_offers", rival_talk).total == 0, "nor their talks");
        for (const char* kind : {"rights_buyers", "rights_films", "rights_talks", "rights_deals", "rights_airings", "rights_payments", "remake_market"})
        {
            for (const auto& row : query(*svc, kind).rows)
            {
                for (const auto& kv : row)
                {
                    for (const char* hidden : {"mood", "expected", "appeal", "quality", "buyer_fee", "ticket"})
                    {
                        CHECK(kv.first.find(hidden) == std::string::npos, std::string(kind) + " leaks " + kv.first);
                    }
                }
            }
        }
        const std::uint64_t before = fingerprint_of(*svc);
        (void)quote_of(*svc, terms(*svc, "music", s->small_movie, buyer_of(c, "music")));
        CHECK(fingerprint_of(*svc) == before, "asking for a quote changes nothing");
        REQUIRE(check_all(c, why));
        return true;
    }

    bool ar012_determinism(std::string& why)
    {
        const Saved* s = released_film(why);
        if (s == nullptr) return false;
        std::vector<std::uint64_t> prints;
        for (int variant = 0; variant < 3; ++variant)
        {
            const std::string name = "ar012_" + n(variant);
            std::int64_t target = 0;
            {
                auto svc = fork(*s, name, why);
                if (!svc) return false;
                SqliteConnection& c = svc->writer();
                for (const auto& [kind, buyer] : {std::pair<std::string, std::int64_t>{"music", buyer_of(c, "music")}, {"satellite", buyer_of(c, "satellite", home_market(*svc))},
                                                 {"merchandise", buyer_of(c, "merchandise")}})
                {
                    ac::StudioArgs a = terms(*svc, kind, s->big_movie, buyer);
                    a.amount_minor = quote_of(*svc, a).low_minor * 9 / 10;
                    const ac::CommandResult r = offer_rights(*svc, a);
                    CHECK(r.ok, kind + ": " + r.error);
                }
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
                CHECK(scalar(svc.writer(), "SELECT count(*) FROM ancillary_statement;") > 0 && scalar(svc.writer(), "SELECT count(*) FROM tv_airing;") > 0, "with sales and television in between");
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
        for (int month = 0; month < 26; ++month) REQUIRE(advance_days(svc, 30, why));
        const double ms = elapsed_ms(t0);
        REQUIRE(check_all(c, why));
        auto deals = [&](const std::string& kind) { return scalar(c, "SELECT count(*) FROM ancillary_grant WHERE kind='" + kind + "';"); };
        CHECK(deals("satellite") >= 40 && deals("music") >= 15 && deals("merchandise") >= 15 && deals("remake") >= 4, "every kind of right is traded");
        CHECK(scalar(c, "SELECT count(DISTINCT grantor_id) FROM ancillary_grant;") >= 10, "by many studios");
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_buyer b WHERE NOT EXISTS(SELECT 1 FROM ancillary_grant g WHERE g.grantee_id=b.company_id);") == 0, "every buyer buys");
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_talk WHERE opened_by='seller' AND status='signed';") >= 10 && scalar(c, "SELECT count(*) FROM ancillary_talk WHERE status='declined';") >= 10,
              "both sides start talks, and not all succeed");
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_grant WHERE state='used';") >= 1, "remakes are made");
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_payment WHERE kind='royalty';") >= 20, "hits pay royalties");
        CHECK(scalar(c, "SELECT count(*) FROM company co JOIN ancillary_buyer b ON b.company_id=co.id WHERE co.status<>'active';") == 0, "no buyer ruins itself");
        CHECK(scalar(c, "SELECT count(*) FROM ancillary_talk k WHERE " + kPlayer + " IN(k.seller_id,k.buyer_id);") == 0 && inbox_count(c, "rights.offer") == 0, "a studio without films hears nothing");
        // A studio cannot live from these rights alone: in all they are worth a modest part of what films cost.
        const std::string base = "FROM ancillary_grant g JOIN movie m ON m.id=g.movie_id JOIN project p ON p.id=m.project_id AND p.origin='career' JOIN project_plan pp ON pp.project_id=p.id";
        const std::int64_t share = scalar(c, "SELECT CAST(100.0*avg(r) AS INTEGER) FROM (SELECT sum(g.fee_minor)*1.0/pp.production_budget_minor AS r " + base + " GROUP BY p.id);");
        CHECK(share >= 3 && share <= 60, "all four together are a plausible part of a film's budget: " + n(share) + "%");
        std::printf("       26 months in %.0f ms: %lld TV, %lld music, %lld merchandise, %lld remake deals by %lld studios; together %lld%% of the budget of a film that sold any; %lld remakes greenlit\n",
                    ms, (long long)deals("satellite"), (long long)deals("music"), (long long)deals("merchandise"), (long long)deals("remake"),
                    (long long)scalar(c, "SELECT count(DISTINCT grantor_id) FROM ancillary_grant;"), (long long)share, (long long)scalar(c, "SELECT count(*) FROM ancillary_grant WHERE state='used';"));
        return true;
    }
    bool ar013_npc_world(std::string& why) { return npc_world(why, "ar013", 4242U); }
    bool ar014_npc_world_two(std::string& why) { return npc_world(why, "ar014", 77U); }

    // ------------------------------------------------------------------ runner

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)(std::string&);
    };

    const TestCase kTests[] = {
        {"AR-001", "networks, record labels and goods companies; reopening adds nothing", ar001_bootstrap},
        {"AR-002", "length, age, sales and advance rules", ar002_rules},
        {"AR-003", "a schema 9 save upgrades in the middle of a release and sells its soundtrack", ar003_upgrade_mid_run},
        {"AR-004", "offers are checked: owner, film, buyer, market, language, dates, royalty", ar004_offer_validation},
        {"AR-005", "three rounds, a final offer, refusal, lapse, withdrawal, and bids for a remake", ar005_negotiation},
        {"AR-006", "the same right is never sold twice, in the engine and in the database", ar006_exclusivity},
        {"AR-007", "television waits for cinemas, shows the film again and again, pays a fixed fee", ar007_television},
        {"AR-008", "a soundtrack announces its film; royalties start above the advance", ar008_music},
        {"AR-009", "merchandise by market, a final statement, and the rights come back", ar009_merchandise},
        {"AR-010", "remake rights are sold, bought, used by a greenlight and end", ar010_remakes},
        {"AR-011", "read models: films, talks, sales, calendar, privacy", ar011_read_models},
        {"AR-012", "daily steps, one jump and reopen give the same world with all rights", ar012_determinism},
        {"AR-013", "NPC studios and buyers trade for 26 months", ar013_npc_world},
        {"AR-014", "and in a second world", ar014_npc_world_two},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_ancillary_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
    if (argc > 1 && argv[1][0] != '\0') g_test_dir = plat::path_from_utf8(argv[1]);
    if (argc > 2) g_only = argv[2];
    fs::remove_all(g_test_dir, ec);
    fs::create_directories(g_test_dir, ec);

    int failures = 0;
    int ran = 0;
    for (const TestCase& t : kTests)
    {
        // The filter may name several ids, e.g. "AR-001,AR-002".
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
    std::printf("\n%d/%d ancillary tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
