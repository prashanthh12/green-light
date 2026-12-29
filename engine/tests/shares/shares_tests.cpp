// T7.7 film shares (FS-001 ..): what a share is worth, who can have one, asking
// for other terms, paying week by week, rival studios, updated saves and the pages.
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally ids (FS-001,FS-004) as argv[2].

#include "../../src/application/career/career_outcomes.h"
#include "../../src/application/career/career_service.h"
#include "../../src/application/career/cast_size.h"
#include "../../src/application/career/film_shares.h"
#include "../../src/application/career/finance_reports.h"
#include "../../src/application/career/franchises.h"
#include "../../src/application/career/career_world_builder.h"
#include "../../src/application/career/crew.h"
#include "../../src/application/career/publicity.h"
#include "../../src/application/career/studio_economy.h"
#include "../../src/application/career/career_runtime.h"
#include "../../src/application/career/ancillary_rights.h"
#include "../../src/application/career/media.h"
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
#include "../support/older_saves.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <thread>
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

    std::int64_t home_market(ac::CareerService& svc)
    {
        return scalar(svc.writer(), "SELECT home_market_id FROM company WHERE id=" + n(player_of(svc)) + ";");
    }

    std::int64_t inbox_count(SqliteConnection& c, const std::string& kind)
    {
        return scalar(c, "SELECT count(*) FROM inbox_item WHERE kind='" + kind + "' AND company_id=(SELECT player_company_id FROM career);");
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
    // Helpers
    // =====================================================================

    ac::CommandResult add_part(ac::CareerService& svc, std::int64_t project, const std::string& kind)
    {
        ac::StudioArgs a = project_args(project);
        a.role_kind = kind;
        return studio(svc, ac::StudioAction::AddPart, a);
    }

    ac::CommandResult drop_part(ac::CareerService& svc, std::int64_t role)
    {
        ac::StudioArgs a;
        a.role_id = role;
        return studio(svc, ac::StudioAction::DropPart, a);
    }

    std::int64_t parts(SqliteConnection& c, std::int64_t project, const std::string& kind)
    {
        std::int64_t count = -1;
        ac::count_parts(c, project, kind, count, nullptr);
        return count;
    }

    /** People of a profession who are free and ask little, the cheapest first. */
    std::int64_t cheap_person(ac::CareerService& svc, const std::string& profession, int skip = 0)
    {
        return scalar(svc.writer(),
            "SELECT p.id FROM person p JOIN person_profession f ON f.person_id=p.id AND f.profession='" + profession + "' "
            "WHERE p.status='active' AND p.stops_at IS NULL AND NOT EXISTS(SELECT 1 FROM resource_reservation r WHERE r.person_id=p.id AND r.state='active') "
            "AND NOT EXISTS(SELECT 1 FROM talent_offer o WHERE o.person_id=p.id AND o.status='pending') "
            "ORDER BY (SELECT x.rating FROM person_popularity x WHERE x.person_id=p.id AND x.market_id=" + n(home_market(svc)) + " ORDER BY x.at_minute DESC LIMIT 1),p.id LIMIT 1 OFFSET " + n(skip) + ";");
    }

    bool set_fame(SqliteConnection& c, std::int64_t person, std::int64_t market, std::int64_t rating)
    {
        return c.execute(("INSERT INTO person_popularity(person_id,market_id,at_minute,rating) SELECT " + n(person) + "," + n(market) + ",max(at_minute)+1," + n(rating) +
                          " FROM person_popularity WHERE person_id=" + n(person) + " AND market_id=" + n(market) + ";").c_str());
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

    /** The first Friday at least `days` days after now (00:00). */
    std::int64_t friday_after(ac::CareerService& svc, std::int64_t days)
    {
        std::int64_t d = cal::start_of_day(state_of(svc).current_minute) + days * kDay;
        while (cal::weekday_from_minute(d) != ac::kWeekdayFriday) d += kDay;
        return d;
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

    ac::CommandResult plan_release(ac::CareerService& svc, std::int64_t project, std::int64_t release_at,
                                   const std::vector<std::pair<std::int64_t, std::int64_t>>& assignments)
    {
        ac::StudioArgs a;
        a.project_id = project;
        a.release_at = release_at;
        a.assignments = assignments;
        return studio(svc, ac::StudioAction::PlanRelease, a);
    }

    // =====================================================================
    // Helpers for shares
    // =====================================================================

    std::int64_t money_of(std::int64_t v, std::int64_t bp) { return v / 10'000 * bp + v % 10'000 * bp / 10'000; }

    /** Offers a fee in percent of what the person asks, and a share. */
    ac::CommandResult offer_share(ac::CareerService& svc, std::int64_t project, const std::string& kind, int billing, std::int64_t person, std::int64_t pct, std::int64_t bp, const std::string& from = "costs")
    {
        ac::StudioArgs a;
        a.role_id = role_of(svc.writer(), project, kind, billing);
        a.person_id = person;
        a.amount_minor = quote(svc, person, player_of(svc), kind) * pct / 100;
        a.share_bp = bp;
        a.share_from = from;
        return studio(svc, ac::StudioAction::MakeOffer, a);
    }

    ac::CommandResult answer(ac::CareerService& svc, std::int64_t offer_id, const std::string& what, std::int64_t fee = 0, std::int64_t bp = 0, const std::string& from = std::string())
    {
        ac::StudioArgs a;
        a.offer_id = offer_id;
        a.answer = what;
        a.amount_minor = fee;
        a.share_bp = bp;
        a.share_from = from;
        return studio(svc, ac::StudioAction::AnswerCounter, a);
    }

    /** Somebody asks for a share: their terms are written down as if they had just answered. */
    bool asks_for(ac::CareerService& svc, std::int64_t offer_id, std::int64_t fee, std::int64_t bp, const std::string& from = "costs")
    {
        const std::int64_t now = state_of(svc).current_minute;
        return svc.writer().execute(("INSERT INTO offer_counter(offer_id,round,fee_minor,share_bp,share_from,offered_fee_minor,offered_share_bp,offered_from,takes_offer,made_at,valid_until) SELECT id,round," + n(fee) + "," +
                                     n(bp) + ",'" + from + "',fee_minor,share_bp,share_from,0," + n(now) + "," + n(now + 10 * kDay) + " FROM talent_offer WHERE id=" + n(offer_id) + " AND status='pending';").c_str());
    }

    /** Makes a film go on from an earlier one: only then somebody asks for a share (T7.10). */
    bool make_sequel(ac::CareerService& svc, std::int64_t project)
    {
        SqliteConnection& c = svc.writer();
        const std::string now = n(state_of(svc).current_minute), genre = text_scalar(c, "SELECT genre_code FROM project WHERE id=" + n(project) + ";");
        const bool one = c.execute(("INSERT INTO franchise(name,owner_id,origin,created_at,rule_version_id) VALUES('Series " + n(project) + "'," + n(player_of(svc)) + ",'career'," + now + "," + n(ac::kRuleFranchise) + ");").c_str());
        const std::string series = n(scalar(c, "SELECT max(id) FROM franchise;"));
        const bool two = c.execute(("INSERT INTO franchise_film(franchise_id,relation,continuity,story_order,title,genre_code,created_at) VALUES(" + series + ",'original',1,1,'The first one','" + genre + "'," + now + ");").c_str());
        const std::string film = n(scalar(c, "SELECT max(id) FROM franchise_film;"));
        return one && two && c.execute(("INSERT INTO franchise_film(franchise_id,relation,follows_id,continuity,story_order,title,genre_code,created_at,project_id) VALUES(" + series + ",'sequel'," + film + ",1,2,'The next one','" + genre + "'," + now + "," + n(project) + ");").c_str());
    }

    /** The studio offers a fee, they ask for the same fee and a share, and the studio agrees. */
    ac::CommandResult agree_share(ac::CareerService& svc, std::int64_t project, const std::string& kind, int billing, std::int64_t person, std::int64_t pct, std::int64_t bp, const std::string& from = "costs")
    {
        ac::CommandResult r = offer_share(svc, project, kind, billing, person, pct, 0);
        if (!r.ok) return r;
        if (!asks_for(svc, r.entity_id, scalar(svc.writer(), "SELECT fee_minor FROM talent_offer WHERE id=" + n(r.entity_id) + ";"), bp, from))
        {
            r.ok = false;
            r.error = svc.writer().last_error();
            return r;
        }
        return answer(svc, r.entity_id, "accept");
    }

    /** What holds for all shares of all films at any moment. */
    bool check_shares(SqliteConnection& c, std::string& why)
    {
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT sum(s.share_bp) AS x FROM film_share s JOIN talent_contract k ON k.id=s.contract_id WHERE k.status<>'terminated' GROUP BY s.project_id) WHERE x>500;") == 0, "no film gives away more than 5%");
        CHECK(scalar(c, "SELECT count(*) FROM film_share s JOIN talent_contract k ON k.id=s.contract_id JOIN project_role r ON r.id=k.project_role_id WHERE r.role_kind NOT IN('director','lead_actor') OR s.share_bp%50<>0 "
                        "OR s.project_id<>k.project_id OR s.person_id<>k.person_id OR s.company_id<>k.company_id;") == 0, "directors and leads, in steps of half a percent");
        CHECK(scalar(c, "SELECT count(*) FROM film_share s JOIN talent_contract k ON k.id=s.contract_id JOIN talent_offer o ON o.id=k.offer_id WHERE o.share_bp<>s.share_bp OR o.share_from<>s.share_from OR o.fee_minor<>k.fee_minor;") == 0, "as it was agreed");
        CHECK(scalar(c, "SELECT count(*) FROM talent_offer o WHERE o.share_bp>0 AND o.status='accepted' AND NOT EXISTS(SELECT 1 FROM talent_contract k JOIN film_share s ON s.contract_id=k.id WHERE k.offer_id=o.id);") == 0, "every agreed share is written down");
        CHECK(scalar(c, "SELECT count(*) FROM offer_counter n JOIN talent_offer o ON o.id=n.offer_id WHERE n.answer IS NULL AND o.status<>'pending';") == 0, "nobody waits for an answer to an offer that is over");
        CHECK(scalar(c, "SELECT (SELECT count(*) FROM talent_offer WHERE round=1 AND share_bp>0 AND status<>'accepted')+(SELECT count(*) FROM offer_counter WHERE round=1 AND offered_share_bp>0);") == 0, "no studio offers a share by itself");
        CHECK(scalar(c, "SELECT count(*) FROM film_share s JOIN company co ON co.id=s.company_id AND co.is_player=0 WHERE NOT EXISTS(SELECT 1 FROM franchise_film x WHERE x.project_id=s.project_id AND x.relation<>'original');") == 0, "rivals give shares only in films that go on from another");
        CHECK(scalar(c, "SELECT count(*) FROM film_share s JOIN company co ON co.id=s.company_id AND co.is_player=1 JOIN talent_contract k ON k.id=s.contract_id WHERE NOT EXISTS(SELECT 1 FROM offer_counter n WHERE n.offer_id=k.offer_id "
                        "AND n.share_bp>=s.share_bp AND (n.share_from='first_day' OR s.share_from='costs'));") == 0, "and nobody has more than they asked for");
        CHECK(scalar(c, "SELECT count(*) FROM film_share s WHERE s.paid_minor<>COALESCE((SELECT sum(l.debit_minor) FROM journal_entry e JOIN journal_line l ON l.entry_id=e.id JOIN account a ON a.id=l.account_id AND a.code='5150' "
                        "WHERE e.source_key LIKE 'share:'||s.contract_id||':%' AND e.company_id=s.company_id),0);") == 0, "the books know every payment");
        CHECK(scalar(c, "SELECT COALESCE(sum(paid_minor),0) FROM film_share;") == scalar(c, "SELECT COALESCE(sum(l.debit_minor-l.credit_minor),0) FROM journal_line l JOIN account a ON a.id=l.account_id WHERE a.code='5150';"), "and no others");
        const std::int64_t shares = scalar(c, "SELECT count(*) FROM film_share;");
        std::int64_t last_film = 0;
        ac::FilmMoney film;
        for (std::int64_t i = 0; i < shares; ++i)
        {
            const std::string of = " FROM film_share ORDER BY project_id,contract_id LIMIT 1 OFFSET " + n(i) + ";";
            const std::int64_t project = scalar(c, "SELECT project_id" + of), bp = scalar(c, "SELECT share_bp" + of), earned = scalar(c, "SELECT earned_minor" + of), paid = scalar(c, "SELECT paid_minor" + of);
            if (project != last_film && !ac::film_money(c, project, film, &why)) return false;
            last_film = project;
            const std::int64_t counts = text_scalar(c, "SELECT share_from" + of) == "first_day" ? film.income_minor : std::max<std::int64_t>(0, film.income_minor - film.costs_minor);
            CHECK(earned >= money_of(counts, bp) && earned <= money_of(film.income_minor, bp) && paid <= earned, "share " + n(i) + " of film " + n(project) + ": " + n(earned) + " of " + n(counts) + " at " + n(bp));
        }
        CHECK(scalar(c, "SELECT count(*) FROM company co WHERE (SELECT COALESCE(sum(l.debit_minor)-sum(l.credit_minor),0) FROM journal_line l JOIN account a ON a.id=l.account_id WHERE a.company_id=co.id AND a.code='1000') < "
                        "(SELECT COALESCE(sum(remaining_minor),0) FROM commitment m WHERE m.company_id=co.id AND m.status='open');") == 0, "no studio has promised more than it has");
        CHECK(scalar(c, "SELECT count(*) FROM pragma_foreign_key_check;") == 0, "foreign keys valid");
        return true;
    }

    /** Actors whom a cheap film can pay, all made as famous and as ambitious as wanted. */
    std::int64_t star(ac::CareerService& svc, const std::string& profession, int skip, std::int64_t fame, std::int64_t ambition)
    {
        SqliteConnection& c = svc.writer();
        const std::int64_t person = free_person(c, profession, skip);
        return person > 0 && set_fame(c, person, home_market(svc), fame) && set_attr(c, person, "ambition", ambition) ? person : 0;
    }

    /** The waiting counter of an offer, or a fee of 0. */
    ac::ShareTerms counter_of(SqliteConnection& c, std::int64_t offer_id)
    {
        ac::ShareTerms t;
        const std::string of = " FROM offer_counter WHERE offer_id=" + n(offer_id) + " AND answer IS NULL;";
        if (scalar(c, "SELECT count(*)" + of) == 0) return t;
        t.fee_minor = scalar(c, "SELECT fee_minor" + of);
        t.share_bp = scalar(c, "SELECT share_bp" + of);
        ac::parse_share_from(text_scalar(c, "SELECT share_from" + of), t.from);
        return t;
    }

    // =====================================================================
    // Tests
    // =====================================================================

    bool fs001_worth(std::string& why)
    {
        using T = ac::BudgetTier;
        using F = ac::ShareFrom;
        CHECK(ac::kMostSharesBp == 500, "the owner's limit: 5% of a film for everybody together");
        CHECK(ac::usual_share_bp(6'999, F::Costs) == 0 && ac::usual_share_bp(7'000, F::Costs) == 150 && ac::usual_share_bp(8'000, F::Costs) == 200 && ac::usual_share_bp(9'500, F::Costs) == 300, "more fame, more of the film");
        CHECK(ac::usual_share_bp(8'499, F::FirstDay) == 0 && ac::usual_share_bp(8'500, F::FirstDay) == 100, "only the greatest get theirs from the first day");
        const std::int64_t budget = 10'000'000'00;
        std::int64_t last = 0;
        for (std::int64_t bp = 50; bp <= 500; bp += 50)
        {
            const std::int64_t w = ac::share_worth(T::Mid, budget, bp, F::Costs);
            CHECK(w > last && w < ac::share_worth(T::Mid, budget, bp, F::FirstDay), "a larger share is worth more, and one from the first day more still");
            last = w;
        }
        CHECK(ac::share_worth(T::Mid, budget, 100, F::Costs) == budget / 100 * 160 / 100 * 55 / 100 * 1 && ac::share_worth(T::Low, budget, 100, F::Costs) < ac::share_worth(T::Mid, budget, 100, F::Costs), "1% of what is hoped for: " + n(ac::share_worth(T::Mid, budget, 100, F::Costs)));

        // What somebody asks for instead.
        ac::Thoughts t;
        t.asking = 1'000'000'00;
        t.fame = 7'500;
        t.room_bp = 500;
        t.tier = T::Mid;
        t.production_budget = budget;
        t.names_terms = true;
        t.series = true;
        t.ambition = 10'000;
        ac::ShareTerms offer{t.asking, 0, F::Costs};
        const std::int64_t worth = ac::share_worth(T::Mid, budget, 150, F::Costs);
        auto x = ac::counter_to(t, offer, 500, 0);
        CHECK(x.has_value() && x->share_bp == 150 && x->from == F::Costs && x->fee_minor == t.asking - worth, "a good fee: some would rather have less of it and a share");
        CHECK(!ac::counter_to(t, offer, 500, ac::kAskShareBasePct + ac::kAskShareAmbitionPct).has_value() && ac::counter_to(t, offer, 500, ac::kAskShareBasePct + ac::kAskShareAmbitionPct - 1).has_value(), "seven in ten of the most ambitious ask");
        t.ambition = 0;
        CHECK(!ac::counter_to(t, offer, 500, ac::kAskShareBasePct).has_value() && ac::counter_to(t, offer, 500, ac::kAskShareBasePct - 1).has_value(), "and three in ten of the others");
        t.returning = true;
        CHECK(ac::counter_to(t, offer, 500, ac::kAskShareBasePct + ac::kAskShareReturningPct - 1).has_value() && !ac::counter_to(t, offer, 500, ac::kAskShareBasePct + ac::kAskShareReturningPct).has_value(), "more of those who were in the series before");
        t.returning = false;
        // The owner's rule (2026-12-27): in a first film nobody asks for a share. Who is offered too little names another fee.
        t.series = false;
        t.ambition = 10'000;
        CHECK(!ac::counter_to(t, offer, 500, 0).has_value(), "a first film and a good fee: they sign");
        x = ac::counter_to(t, offer, -1'000, 0);
        CHECK(x.has_value() && x->share_bp == 0 && x->from == F::Costs && x->fee_minor == t.asking * 11 / 10, "a first film and too little: they name a fee and no share");
        t.series = true;
        t.fame = 6'500;
        CHECK(!ac::counter_to(t, offer, 500, 0).has_value() && ac::counter_to(t, offer, -1'000, 0)->share_bp == 0, "nor do people ask in a sequel who are known, but no big stars");
        t.fame = 7'500;
        t.ambition = 0;
        x = ac::counter_to(t, offer, -1'000, 0);
        CHECK(x.has_value() && x->fee_minor + worth == t.asking * 11 / 10, "too little: they say what would have been enough");
        CHECK(!ac::counter_to(t, offer, -1'000, ac::kAskAfterNoPct).has_value(), "a quarter just say no");
        offer.fee_minor = t.asking * 49 / 100;
        CHECK(!ac::counter_to(t, offer, -5'000, 0).has_value(), "nobody talks about half of what they ask");
        offer = {t.asking * 80 / 100, 50, F::Costs};
        t.round = 2; // only after they have asked for one
        x = ac::counter_to(t, offer, -1'000, 0);
        CHECK(x.has_value() && x->share_bp == 50 && x->fee_minor > offer.fee_minor, "whoever is offered a share asks for a better fee beside it");
        CHECK(!ac::counter_to(t, offer, 500, 0).has_value(), "and takes it when it is fine");
        t.round = 1;
        t.room_bp = 100;
        CHECK(ac::counter_to(t, {t.asking, 0, F::Costs}, 500, 0)->share_bp == 100, "nobody asks for more than the film can give");
        t.room_bp = 0;
        CHECK(!ac::counter_to(t, {t.asking, 0, F::Costs}, 500, 0).has_value() && ac::counter_to(t, {t.asking, 0, F::Costs}, -500, 0)->share_bp == 0, "with nothing left to give away it is about the fee");
        t.room_bp = 500;
        t.round = ac::kMostRounds;
        CHECK(!ac::counter_to(t, offer, -1'000, 0).has_value(), "the third offer is yes or no");
        t.round = 1;
        t.fame = 9'500;
        t.ambition = 8'000;
        x = ac::counter_to(t, {t.asking, 0, F::Costs}, 500, 0);
        CHECK(x.has_value() && x->from == F::FirstDay && x->share_bp == 100, "the greatest want theirs from the first day");
        t.fame = 5'999;
        CHECK(!ac::counter_to(t, offer, -1'000, 0).has_value(), "others just say no");
        t.fame = 9'500;
        t.names_terms = false;
        CHECK(!ac::counter_to(t, offer, -1'000, 0).has_value(), "nor does the crew");
        for (std::int64_t wants = -9'000; wants <= 3'000; wants += 250)
        {
            t.names_terms = true;
            t.fame = 8'000;
            const auto y = ac::counter_to(t, {t.asking * 70 / 100, 0, F::Costs}, wants, 0);
            CHECK(!y.has_value() || (y->fee_minor >= t.asking * ac::kLeastFeePct / 100 && y->share_bp <= 500), "never below 60% of the fee");
        }
        CHECK(ac::share_text(150, F::Costs) == "1.5% of what the film earns in cinemas above its costs" && ac::share_text(200, F::FirstDay) == "2% of what the film earns in cinemas from the first day", "in words: " + ac::share_text(150, F::Costs));
        return true;
    }

    bool fs002_limits(std::string& why)
    {
        ac::CareerService svc(fresh_dir("fs002"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        CHECK(pc::latest_career_schema_version() == 30 && scalar(c, "PRAGMA user_version;") == 30 && scalar(c, "SELECT count(*) FROM rule_version WHERE id=36 AND status='provisional';") == 1, "migration 030 is the latest");
        const std::int64_t film = create_project(svc, "Five of a Hundred", "drama", "mid", why), player = player_of(svc);
        REQUIRE(film != 0);
        for (int i = 0; i < 2; ++i) CHECK(add_part(svc, film, "lead_actor").ok, "leads");
        const std::int64_t great = star(svc, "director", 0, 9'500, 0), famous = star(svc, "actor", 0, 7'500, 0), third = star(svc, "actor", 1, 7'200, 0), unknown = star(svc, "actor", 2, 4'000, 0);
        CHECK(great > 0 && famous > 0 && third > 0 && unknown > 0, "four people");
        CHECK(c.execute(("DELETE FROM person_popularity WHERE person_id=" + n(unknown) + " AND market_id<>" + n(home_market(svc)) + ";").c_str()), "known at home only");
        const auto no = [&](const ac::CommandResult& r, const std::string& words) { return !r.ok && r.error_code == "invalid_command" && r.error.find(words) != std::string::npos; };
        ac::ShareQuote q;
        std::string e;
        CHECK(ac::share_quote(c, player, role_of(c, film, "director", 1), great, q, &e) && !q.possible && q.usual_bp == 0 && q.why_not.find("first film") != std::string::npos, "in a first film not even the greatest asks: " + q.why_not);
        CHECK(make_sequel(svc, film), std::string("a sequel: ") + c.last_error());
        CHECK(ac::share_quote(c, player, role_of(c, film, "director", 1), great, q, &e) && q.possible && q.fame == 9'500 && q.room_bp == 500 && q.usual_bp == 300, "who may ask, and for how much: " + e);
        CHECK(ac::share_quote(c, player, role_of(c, film, "lead_actor", 1), unknown, q, &e) && !q.possible && !q.why_not.empty() && q.asking_minor > 0, "not everybody");
        CHECK(ac::share_quote(c, player, role_of(c, film, "supporting_actor", 1), famous, q, &e) && !q.possible && q.why_not.find("directors and leads") != std::string::npos, "not for a supporting part");
        CHECK(!ac::share_quote(c, player + 1, role_of(c, film, "lead_actor", 1), famous, q, &e), "nobody else's film");

        // The owner's rule: a studio never offers a share by itself.
        CHECK(no(offer_share(svc, film, "director", 1, great, 150, 300), "asks for it") && no(offer_share(svc, film, "director", 1, great, 150, 100, "first_day"), "asks for it") && no(offer_share(svc, film, "lead_actor", 1, famous, 60, 50), "asks for it") &&
                  no(offer_share(svc, film, "writer", 1, free_person(c, "writer"), 100, 100), "asks for it"), "a first offer is a fee");
        CHECK(scalar(c, "SELECT count(*) FROM talent_offer o JOIN project_role r ON r.id=o.project_role_id WHERE r.project_id=" + n(film) + ";") == 0, "nothing was offered");
        const ac::CommandResult first = offer_share(svc, film, "lead_actor", 1, famous, 150, 0);
        const std::int64_t fee = quote(svc, famous, player, "lead_actor");
        CHECK(first.ok && answer(svc, first.entity_id, "terms", fee, 100, "costs").error_code == "invalid_stage", "nor before they have answered");

        // They ask for 1.5% after costs. That is the most the studio can give.
        CHECK(asks_for(svc, first.entity_id, fee, 150), "they ask");
        CHECK(ac::share_quote(c, player, role_of(c, film, "director", 1), great, q, &e) && q.room_bp == 350, "what somebody asks for is kept free: " + n(q.room_bp));
        CHECK(no(answer(svc, first.entity_id, "terms", fee, 200, "costs"), "asked for 1.5%") && no(answer(svc, first.entity_id, "terms", fee, 100, "first_day"), "not from the first day"), "no more than they asked for");
        CHECK(no(answer(svc, first.entity_id, "terms", fee, 70, "costs"), "half a percent") && no(answer(svc, first.entity_id, "terms", fee, 550, "costs"), "at most 5%") && no(answer(svc, first.entity_id, "terms", fee, -50, "costs"), "at most 5%"), "steps and limits");
        CHECK(no(answer(svc, first.entity_id, "terms", fee, 100, "tomorrow"), "first day or after"), "two kinds");
        CHECK(answer(svc, first.entity_id, "accept").ok, "1.5% for the lead");
        CHECK(agree_share(svc, film, "director", 1, great, 150, 300).ok, "3% for the director");
        const ac::CommandResult last = offer_share(svc, film, "lead_actor", 2, third, 150, 0);
        const std::int64_t third_fee = quote(svc, third, player, "lead_actor");
        CHECK(last.ok && asks_for(svc, last.entity_id, third_fee, 0) && no(answer(svc, last.entity_id, "terms", third_fee, 50, "costs"), "Nobody asked"), "who asks for money gets money");
        CHECK(c.execute(("UPDATE offer_counter SET share_bp=100 WHERE offer_id=" + n(last.entity_id) + ";").c_str()) && no(answer(svc, last.entity_id, "terms", third_fee, 100, "costs"), "still give away 0.5%"), "half a percent is left");
        CHECK(c.execute(("UPDATE offer_counter SET share_bp=50 WHERE offer_id=" + n(last.entity_id) + ";").c_str()) && answer(svc, last.entity_id, "accept").ok, "which the third one gets");
        const std::int64_t fourth = star(svc, "actor", 5, 9'000, 10'000);
        CHECK(ac::share_quote(c, player, role_of(c, film, "lead_actor", 3), fourth, q, &e) && !q.possible && q.why_not.find("given away its 5%") != std::string::npos && q.usual_bp == 0, "the next one cannot ask");
        CHECK(offer(svc, film, "lead_actor", 3, fourth).ok, "and is offered a fee");
        REQUIRE(advance_days(svc, 8, why));
        CHECK(scalar(c, "SELECT count(*) FROM film_share WHERE project_id=" + n(film) + ";") == 3 && scalar(c, "SELECT sum(share_bp) FROM film_share WHERE project_id=" + n(film) + ";") == 500, "all three signed");
        CHECK(scalar(c, "SELECT count(*) FROM talent_offer o JOIN offer_counter n ON n.offer_id=o.id WHERE o.person_id=" + n(fourth) + " AND n.share_bp>0;") == 0, "nor does the fourth ask for a share");
        const std::int64_t contract = scalar(c, "SELECT max(contract_id) FROM film_share;");
        CHECK(!c.execute(("UPDATE film_share SET share_bp=100 WHERE contract_id=" + n(contract) + ";").c_str()) && !c.execute(("UPDATE film_share SET earned_minor=5,paid_minor=5,first_paid_at=1,share_from='first_day' WHERE contract_id=" + n(contract) + ";").c_str()), "terms stay as they were signed");
        // Without the film nobody has a share of it.
        CHECK(studio(svc, ac::StudioAction::CancelProject, project_args(film)).ok, "cancel");
        std::int64_t room = 0;
        CHECK(ac::share_room(c, film, 0, room, &e) && room == 500 && ac::share_quote(c, player, role_of(c, film, "lead_actor", 4), famous, q, &e), "nothing is promised any more");
        REQUIRE(advance_days(svc, 30, why));
        return check_shares(c, why);
    }

    bool fs003_answers(std::string& why)
    {
        ac::CareerService svc(fresh_dir("fs003"));
        dc::CareerSetup s = setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 7U);
        REQUIRE(create(svc, s, why));
        SqliteConnection& c = svc.writer();
        const std::int64_t player = player_of(svc);
        std::map<std::string, int> seen;
        std::string e;
        int skip = 0;
        ac::ShareQuote any;
        const auto status = [&](std::int64_t offer_id) { return text_scalar(c, "SELECT status||COALESCE(':'||response_reason,'') FROM talent_offer WHERE id=" + n(offer_id) + ";"); };
        for (int round = 0; round < 14 && (seen["accept"] < 1 || seen["refuse_yes"] < 1 || seen["refuse_no"] < 1 || seen["lapse"] < 1 || seen["withdraw"] < 1 || seen["terms_yes"] < 1 || seen["terms_other"] < 1 || seen["green"] < 1); ++round)
        {
            const std::int64_t film = create_project(svc, "Talks " + n(round), "drama", "mid", why);
            REQUIRE(film != 0);
            CHECK(make_sequel(svc, film), std::string("a sequel: ") + c.last_error());
            for (int i = 0; i < 2; ++i) CHECK(add_part(svc, film, "lead_actor").ok, "leads");
            std::map<std::int64_t, std::int64_t> pct; // offer -> percent of the asking fee
            for (int billing = 1; billing <= 4; ++billing)
            {
                const std::int64_t who = star(svc, "actor", skip++, billing % 2 == 0 ? 9'000 : 7'000, 10'000), p = billing <= 2 ? 120 : 80;
                const ac::CommandResult r = offer_share(svc, film, "lead_actor", billing, who, p, 0);
                CHECK(r.ok, "offer: " + r.error);
                pct[r.entity_id] = p;
            }
            CHECK(answer(svc, pct.begin()->first, "accept").error_code == "invalid_stage", "nobody has named other terms yet");
            REQUIRE(advance_days(svc, 8, why));
            for (const auto& [id, p] : pct)
            {
                const ac::ShareTerms t = counter_of(c, id);
                if (t.fee_minor == 0)
                {
                    CHECK(status(id) == "accepted" || status(id) == "declined:terms" || status(id) == "declined:schedule_conflict" || status(id) == "declined:no_answer", "a plain answer: " + status(id));
                    continue;
                }
                const std::int64_t person = scalar(c, "SELECT person_id FROM talent_offer WHERE id=" + n(id) + ";"), asked = quote(svc, person, player, "lead_actor"), given = scalar(c, "SELECT fee_minor FROM talent_offer WHERE id=" + n(id) + ";");
                const bool signs = scalar(c, "SELECT takes_offer FROM offer_counter WHERE offer_id=" + n(id) + ";") == 1;
                CHECK(status(id) == "pending" && t.share_bp <= 300 && t.fee_minor >= asked / 100 * ac::kLeastFeePct / 101 * 100, "their terms are sensible: " + n(t.fee_minor) + " of " + n(asked));
                CHECK(!signs || (t.fee_minor < given && t.share_bp > 0), "who would sign anyway asks for less money and a share");
                CHECK(scalar(c, "SELECT count(*) FROM inbox_item WHERE kind='offer_counter' AND payload_json LIKE '%\"offer_id\":" + n(id) + ",%';") == 1, "the studio gets a letter");
                CHECK(ac::share_quote(c, player, scalar(c, "SELECT project_role_id FROM talent_offer WHERE id=" + n(id) + ";"), person, any, &e), e);
                const auto signed_for = [&] { return scalar(c, "SELECT fee_minor FROM talent_contract WHERE offer_id=" + n(id) + ";"); };
                CHECK(answer(svc, id, "maybe").error_code == "invalid_command" && answer(svc, id, "terms", 0).error_code == "invalid_command" && answer(svc, id, "terms", asked, 550, "costs").error_code == "invalid_command" && answer(svc, id, "terms", asked, t.share_bp + 50, "costs").error_code == "invalid_command" && counter_of(c, id).fee_minor == t.fee_minor, "nonsense changes nothing");
                if (seen["accept"] == 0)
                {
                    const ac::CommandResult r = answer(svc, id, "accept");
                    CHECK(r.ok && status(id) == "accepted" && signed_for() == t.fee_minor && scalar(c, "SELECT COALESCE((SELECT share_bp FROM film_share s JOIN talent_contract k ON k.id=s.contract_id WHERE k.offer_id=" + n(id) + "),0);") == t.share_bp, "accepted as asked: " + r.error);
                    CHECK(!answer(svc, id, "accept").ok, "once");
                    ++seen["accept"];
                }
                else if (signs && seen["refuse_yes"] == 0)
                {
                    CHECK(answer(svc, id, "refuse").ok && status(id) == "accepted" && signed_for() == given && scalar(c, "SELECT count(*) FROM film_share s JOIN talent_contract k ON k.id=s.contract_id WHERE k.offer_id=" + n(id) + ";") == 0, "refused: they take the first offer");
                    ++seen["refuse_yes"];
                }
                else if (!signs && seen["refuse_no"] == 0)
                {
                    CHECK(answer(svc, id, "refuse").ok && status(id) == "declined:terms", "refused: they do not");
                    ++seen["refuse_no"];
                }
                else if (seen["withdraw"] == 0)
                {
                    ac::StudioArgs a;
                    a.offer_id = id;
                    CHECK(studio(svc, ac::StudioAction::WithdrawOffer, a).ok && status(id) == "withdrawn:withdrawn" && text_scalar(c, "SELECT answer FROM offer_counter WHERE offer_id=" + n(id) + ";") == "withdrawn", "taken back: the talks are over");
                    ++seen["withdraw"];
                }
                else if (seen["terms_yes"] == 0)
                {
                    // A little more than they asked for.
                    const ac::CommandResult r = answer(svc, id, "terms", t.fee_minor * 105 / 100, t.share_bp, ac::share_from_code(t.from));
                    CHECK(r.ok && status(id) == "pending" && counter_of(c, id).fee_minor == 0, "new terms: " + r.error);
                    REQUIRE(advance_days(svc, 4, why));
                    CHECK(status(id) == "accepted" && signed_for() == t.fee_minor * 105 / 100, "more than they asked for is a yes: " + status(id));
                    ++seen["terms_yes"];
                }
                else if (seen["terms_other"] == 0 && !signs)
                {
                    // Much less, twice: they name something in between, and then it is yes or no.
                    CHECK(answer(svc, id, "terms", asked * 62 / 100, 0).ok, "a poor offer");
                    REQUIRE(advance_days(svc, 4, why));
                    const ac::ShareTerms half = counter_of(c, id);
                    CHECK(half.fee_minor > 0 && half.fee_minor <= t.fee_minor && status(id) == "pending" && scalar(c, "SELECT count(*) FROM offer_counter WHERE offer_id=" + n(id) + ";") == 2, "they come a step closer: " + n(half.fee_minor) + " after " + n(t.fee_minor) + " " + status(id));
                    CHECK(answer(svc, id, "terms", asked * 62 / 100, 0).ok, "the same again");
                    REQUIRE(advance_days(svc, 4, why));
                    CHECK(status(id) == "declined:terms" && counter_of(c, id).fee_minor == 0, "the third time it is no: " + status(id));
                    ++seen["terms_other"];
                }
                else if (seen["lapse"] == 0)
                {
                    REQUIRE(advance_days(svc, 12, why));
                    CHECK(status(id) == "declined:no_answer" && text_scalar(c, "SELECT answer FROM offer_counter WHERE offer_id=" + n(id) + ";") == "lapsed", "nobody waits for ever: " + status(id));
                    ++seen["lapse"];
                }
                else if (seen["green"] == 0)
                {
                    // Talks about a part that is no longer needed.
                    CHECK(studio(svc, ac::StudioAction::CancelProject, project_args(film)).ok && status(id) == "withdrawn:project_cancelled" && text_scalar(c, "SELECT answer FROM offer_counter WHERE offer_id=" + n(id) + ";") == "withdrawn", "without a film there is nothing to talk about");
                    ++seen["green"];
                    break;
                }
                REQUIRE(check_shares(c, why));
            }
            if (stage_of(c, film) == "development") CHECK(studio(svc, ac::StudioAction::CancelProject, project_args(film)).ok, "make room for the next film");
        }
        std::string got;
        for (const auto& [k, v] : seen) got += k + " " + n(v) + " ";
        std::printf("       answers seen: %s\n", got.c_str());
        CHECK(seen["accept"] && seen["refuse_yes"] && seen["refuse_no"] && seen["lapse"] && seen["withdraw"] && seen["terms_yes"] && seen["terms_other"] && seen["green"], "every kind of answer: " + got);
        REQUIRE(advance_days(svc, 40, why));
        CHECK(scalar(c, "SELECT count(*) FROM offer_counter WHERE answer IS NULL;") == 0, "nothing is left open");
        return check_shares(c, why);
    }

    bool fs004_payments(std::string& why)
    {
        ac::CareerService svc(fresh_dir("fs004"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t film = create_project(svc, "Paper Crown", "drama", "low", why), player = player_of(svc);
        REQUIRE(film != 0);
        CHECK(agree_share(svc, film, "director", 1, star(svc, "director", 0, 9'500, 0), 150, 200).ok && offer(svc, film, "writer", 1, cheap_person(svc, "writer")).ok &&
                  agree_share(svc, film, "lead_actor", 1, star(svc, "actor", 0, 9'500, 0), 150, 100, "first_day").ok, "offers");
        REQUIRE(advance_days(svc, 8, why));
        CHECK(scalar(c, "SELECT count(*) FROM film_share WHERE project_id=" + n(film) + ";") == 2, "two shares");
        const std::int64_t after = scalar(c, "SELECT contract_id FROM film_share WHERE share_from='costs' AND project_id=" + n(film) + ";"), first = scalar(c, "SELECT contract_id FROM film_share WHERE share_from='first_day' AND project_id=" + n(film) + ";");
        REQUIRE(produce(svc, film, why));
        CHECK(scalar(c, "SELECT sum(paid_minor) FROM film_share WHERE project_id=" + n(film) + ";") == 0, "nothing before the first ticket");
        std::vector<std::pair<std::int64_t, std::int64_t>> partners;
        for (const std::int64_t m : release_markets(svc))
        {
            const std::int64_t d = accepting_distributor(svc, film, m);
            if (d > 0) partners.emplace_back(m, d);
        }
        CHECK(!partners.empty() && force_quality(c, film, 9'000), "a good film");
        const std::int64_t release = friday_after(svc, 35);
        CHECK(plan_release(svc, film, release, partners).ok, "plan");
        for (const auto& [m, d] : partners) CHECK(force_audience(c, film, m, 7'000, 8'000, state_of(svc).current_minute + 1), "audience");
        const auto paid = [&](std::int64_t contract) { return scalar(c, "SELECT paid_minor FROM film_share WHERE contract_id=" + n(contract) + ";"); };
        std::int64_t last_after = 0, last_first = 0, below = 0, above = 0;
        ac::FilmMoney m;
        ac::FinanceBooks books;
        ac::FinanceForecast forecast;
        std::string e;
        for (int week = 0; week < 30; ++week)
        {
            REQUIRE(advance_to(svc, release + week * 7 * kDay + 6 * kDay, why));
            CHECK(ac::film_money(c, film, m, &e), e);
            const std::int64_t a = paid(after), f = paid(first);
            CHECK(f == money_of(m.income_minor, 100), "1% from the first day: " + n(f) + " of " + n(m.income_minor));
            if (m.income_minor <= m.costs_minor && last_after == 0)
            {
                CHECK(a == 0, "nothing before the costs are earned back");
                ++below;
            }
            else
            {
                CHECK(a == std::max(last_after, money_of(std::max<std::int64_t>(0, m.income_minor - m.costs_minor), 200)), "2% of what is above the costs: " + n(a) + " of " + n(m.income_minor - m.costs_minor));
                ++above;
            }
            CHECK(a >= last_after && f >= last_first, "nothing is taken back");
            last_after = a;
            last_first = f;
            if (week == 2)
            {
                CHECK(books.update(c, player, &e) && books.forecast(c, state_of(svc).current_minute, forecast, &e) && forecast.films.size() == 1U, e);
                CHECK(forecast.films[0].shares_minor > 0 && forecast.films[0].shares_minor * 100 <= (forecast.films[0].expected_minor + forecast.films[0].shares_minor) * 3 + 100, "the forecast leaves the shares out: " + n(forecast.films[0].shares_minor) + " of " + n(forecast.films[0].expected_minor));
            }
        }
        std::printf("       income %lld, costs %lld: %lld after costs and %lld from the first day (%lld weeks below the costs, %lld above)\n", (long long)m.income_minor, (long long)m.costs_minor, (long long)last_after, (long long)last_first, (long long)below, (long long)above);
        CHECK(below > 0 && above > 0 && last_after > 0, "both sides were seen");
        const std::int64_t run = scalar(c, "SELECT id FROM release_run WHERE project_id=" + n(film) + ";");
        CHECK(text_scalar(c, "SELECT status FROM release_run WHERE id=" + n(run) + ";") == "completed" && scalar(c, "SELECT costs_minor FROM release_run WHERE id=" + n(run) + ";") == m.costs_minor &&
                  m.costs_minor == scalar(c, "SELECT sum(l.credit_minor) FROM journal_entry e JOIN journal_line l ON l.entry_id=e.id JOIN account a ON a.id=l.account_id AND a.code='1000' WHERE e.business_group='project:" + n(film) + "' AND e.at_minute<=(SELECT ended_at FROM release_run WHERE id=" + n(run) + ");"),
              "shares are no part of the costs a film is judged by");
        CHECK(inbox_count(c, "film_share") >= 1, "a letter with the first payment");
        CHECK(books.update(c, player, &e), e);
        ac::FilmFinanceDetail x;
        CHECK(books.film(c, film, state_of(svc).current_minute, x, &e), e);
        std::int64_t line = 0;
        for (std::size_t i = 0; i < x.lines.size(); ++i)
        {
            if (std::string(x.lines[i].line->code) == "film_shares") line = x.lines[i].result_minor;
        }
        CHECK(-line == last_after + last_first, "its finances show them: " + n(line));
        CHECK(x.film.profit_minor() == x.film.income_minor - x.film.cost_minor && x.film.cost_minor >= m.costs_minor + last_after + last_first, "and its profit is what is left");
        return check_shares(c, why);
    }

    bool fs005_rules_of_paying(std::string& why)
    {
        ac::CareerService svc(fresh_dir("fs005"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t film = create_project(svc, "Small Change", "comedy", "micro", why), player = player_of(svc);
        REQUIRE(film != 0);
        CHECK(agree_share(svc, film, "director", 1, star(svc, "director", 0, 9'500, 0), 150, 300).ok && offer(svc, film, "writer", 1, cheap_person(svc, "writer")).ok &&
                  agree_share(svc, film, "lead_actor", 1, star(svc, "actor", 0, 9'500, 0), 150, 200, "first_day").ok, "offers");
        REQUIRE(advance_days(svc, 8, why));
        CHECK(scalar(c, "SELECT count(*) FROM film_share;") >= 2, "two shares");
        REQUIRE(produce(svc, film, why));
        std::vector<std::pair<std::int64_t, std::int64_t>> partners{{home_market(svc), accepting_distributor(svc, film, home_market(svc))}};
        CHECK(partners[0].second > 0 && plan_release(svc, film, friday_after(svc, 35), partners).ok, "a day in cinemas");
        // From here on by hand: what cinemas paid is written into the run, and the shares are paid on it.
        const std::int64_t run = scalar(c, "SELECT id FROM release_run WHERE project_id=" + n(film) + ";");
        const std::string currency = text_scalar(c, "SELECT operating_currency FROM company WHERE id=" + n(player) + ";");
        const std::int64_t after = scalar(c, "SELECT contract_id FROM film_share WHERE share_from='costs' AND project_id=" + n(film) + ";"), first = scalar(c, "SELECT contract_id FROM film_share WHERE share_from='first_day' AND project_id=" + n(film) + ";");
        std::string e;
        ac::FilmMoney m;
        std::vector<ac::SharePaid> paid;
        std::int64_t now = state_of(svc).current_minute;
        const auto earn = [&](std::int64_t income) {
            return c.execute(("UPDATE release_run SET producer_receipts_minor=" + n(income) + " WHERE id=" + n(run) + ";").c_str()) && c.execute("BEGIN IMMEDIATE;") && ac::pay_shares(c, {run}, ++now, paid, &e) && c.execute("COMMIT;");
        };
        const auto got = [&](std::int64_t contract, const char* what) { return scalar(c, std::string("SELECT ") + what + " FROM film_share WHERE contract_id=" + n(contract) + ";"); };
        CHECK(ac::film_money(c, film, m, &e) && m.costs_minor > 0 && m.income_minor == 0, "its costs");
        CHECK(earn(0) && paid.empty(), "no income, no payment: " + e);
        CHECK(earn(m.costs_minor) && paid.size() == 1U && paid[0].first && got(first, "paid_minor") == money_of(m.costs_minor, 200) && got(after, "earned_minor") == 0, "exactly the costs: only the share from the first day");
        CHECK(earn(m.costs_minor + 1'000'000) && paid.size() == 2U && got(after, "paid_minor") == 30'000 && got(first, "paid_minor") == money_of(m.costs_minor + 1'000'000, 200), "3% of what is above");
        CHECK(earn(m.costs_minor + 1'000'000) && paid.empty(), "nobody is paid twice");
        CHECK(pc::pay_expense(c, player, currency, pc::kAccountMarketing, 500'000, "late:bill", "project:" + n(film), "A late bill", ++now, std::nullopt, nullptr, &e), "a late bill: " + e);
        CHECK(earn(m.costs_minor + 1'200'000) && got(after, "earned_minor") == 30'000 && got(after, "paid_minor") == 30'000, "later costs take nothing back");
        CHECK(earn(m.costs_minor + 2'500'000) && got(after, "earned_minor") == 60'000 && got(after, "paid_minor") == 60'000, "and count from then on");
        // A studio without money owes it, and pays as soon as there is some.
        std::int64_t available = 0;
        CHECK(pc::available_cash(c, player, currency, available, &e) && available > 100'000 && pc::pay_expense(c, player, currency, pc::kAccountDevelopment, available - 10'000, "all:gone", "test:cash", "All but a little", ++now, std::nullopt, nullptr, &e), "spend it: " + e);
        CHECK(earn(m.costs_minor + 12'500'000) && got(after, "earned_minor") == 360'000 && got(after, "paid_minor") + got(first, "paid_minor") == 60'000 + money_of(m.costs_minor + 2'500'000, 200) + 10'000, "it pays what it has: " + e);
        CHECK(pc::available_cash(c, player, currency, available, &e) && available == 0, "and never more");
        std::vector<ac::FinanceDue> dues;
        CHECK(ac::finance_dues(c, player, now, dues, &e), e);
        std::int64_t owed = 0;
        for (const ac::FinanceDue& d : dues) owed += d.kind == "share" ? d.amount_minor : 0;
        CHECK(owed == got(after, "earned_minor-paid_minor") + got(first, "earned_minor-paid_minor") && owed > 0, "the finances show what it owes: " + n(owed));
        pc::LedgerPosting help;
        help.company_id = player;
        help.currency_code = currency;
        help.source_key = "owner:helps";
        help.business_group = "test:cash";
        help.memo = "Money from the owners";
        help.at_minute = ++now;
        help.lines = {{pc::kAccountCash, 50'000'000, 0}, {pc::kAccountEquity, 0, 50'000'000}};
        CHECK(pc::post_entry(c, help, nullptr, &e), "money comes in: " + e);
        // By now the film is planned to come back, so it has two runs. Each share is paid once all the same.
        const std::string copy = "INSERT INTO release_run(project_id,movie_id,version_id,producer_id,kind,release_at,booking_opens_at,planned_at,status) SELECT project_id,movie_id,version_id,producer_id,'re_release',"
                                 "release_at+525600,booking_opens_at+525600,planned_at,'planned' FROM release_run WHERE id=" + n(run) + ";";
        ac::FilmMoney whole;
        CHECK(ac::film_money(c, film, whole, &e) && whole.costs_minor > m.costs_minor, "with the late bill: " + e);
        CHECK(c.execute(("UPDATE release_run SET status='completed',ended_at=" + n(now) + ",verdict='hit',costs_minor=" + n(whole.costs_minor) + " WHERE id=" + n(run) + ";").c_str()) && c.execute(copy.c_str()), "a second run: " + std::string(c.last_error()));
        CHECK(c.execute("BEGIN IMMEDIATE;") && ac::pay_shares(c, {run}, ++now, paid, &e) && c.execute("COMMIT;") && paid.size() >= 1U && got(after, "earned_minor-paid_minor") == 0 && got(first, "earned_minor-paid_minor") == 0, "whoever waited is paid, even without new tickets: " + e);
        CHECK(got(after, "paid_minor") == 360'000 && got(first, "paid_minor") == money_of(m.costs_minor + 12'500'000, 200), "to the last coin");
        // The run has ended: what the film cost is final.
        CHECK(ac::film_money(c, film, m, &e) && m.costs_minor == scalar(c, "SELECT costs_minor FROM release_run WHERE id=" + n(run) + ";"), "costs are those the film was judged by");
        CHECK(!c.execute(("UPDATE film_share SET paid_minor=0,first_paid_at=NULL WHERE contract_id=" + n(after) + ";").c_str()), "the save itself refuses to take money back");
        return true;
    }

    bool fs006_rivals(std::string& why)
    {
        ac::CareerService svc(fresh_dir("fs006"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established, 11U), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t begun = state_of(svc).current_minute;
        for (int i = 0; i < 6; ++i)
        {
            REQUIRE(advance_days(svc, 150, why));
            REQUIRE(check_shares(c, why));
        }
        const std::string famous = "FROM talent_contract k JOIN project_role r ON r.id=k.project_role_id WHERE k.signed_at>" + n(begun) + " AND r.role_kind IN('director','lead_actor') AND "
                                   "(SELECT max(x.rating) FROM person_popularity x JOIN person p ON p.id=x.person_id WHERE x.person_id=k.person_id AND x.market_id=p.home_market_id AND x.at_minute<=k.signed_at)>=7000";
        const std::string follows = " AND EXISTS(SELECT 1 FROM franchise_film f WHERE f.project_id=k.project_id AND f.relation<>'original')";
        const std::int64_t others = scalar(c, "SELECT count(*) " + famous + ";"), all = scalar(c, "SELECT count(*) " + famous + follows + ";"), with = scalar(c, "SELECT count(*) " + famous + " AND EXISTS(SELECT 1 FROM film_share s WHERE s.contract_id=k.id);"), shares = scalar(c, "SELECT count(*) FROM film_share;");
        const std::int64_t paying = scalar(c, "SELECT count(*) FROM film_share WHERE paid_minor>0;"), done = scalar(c, "SELECT count(*) FROM film_share s JOIN release_run r ON r.project_id=s.project_id AND r.kind='original' AND r.status='completed';");
        std::printf("       %lld big stars signed as directors and leads, %lld of them for a film that goes on from another, %lld of these with a share; %lld shares in all, %lld of films whose run is over, %lld paid something\n", (long long)others, (long long)all, (long long)with, (long long)shares, (long long)done, (long long)paying);
        CHECK(shares >= 5 && with * 100 >= all * 15 && with * 100 <= all * 90, "in a sequel some big stars take a share, some do not");
        CHECK(others > all, "and in all other films none of them does");
        CHECK(done > 0 && paying > 0 && scalar(c, "SELECT count(*) FROM film_share s JOIN release_run r ON r.project_id=s.project_id AND r.kind='original' AND r.status='completed' WHERE s.share_from='costs' AND s.paid_minor=0;") > 0, "some films pay, others do not earn enough");
        CHECK(scalar(c, "SELECT count(*) FROM offer_counter;") == 0, "rivals say yes or no at once");
        // Of films whose whole books are still there (those of rivals are condensed after some time). Bills of the minute a run ends in may be booked before or after it.
        const std::string whole = "(SELECT count(*) FROM talent_contract k WHERE k.project_id=r.project_id)=(SELECT count(*) FROM journal_entry e WHERE e.business_group='project:'||r.project_id AND e.source_key LIKE 'fee:%:signing')";
        CHECK(scalar(c, "SELECT count(*) FROM release_run r JOIN film_share s ON s.project_id=r.project_id WHERE r.status='completed' AND r.kind='original' AND " + whole + ";") > 0, "films to look at");
        const auto spent = [](const std::string& until) {
            return "(SELECT COALESCE(sum(l.credit_minor),0) FROM journal_entry e JOIN journal_line l ON l.entry_id=e.id JOIN account a ON a.id=l.account_id AND a.code='1000' JOIN company co ON co.id=e.company_id "
                   "AND co.operating_currency=e.currency_code WHERE e.business_group='project:'||r.project_id AND e.company_id=r.producer_id AND e.at_minute" + until + "r.ended_at)";
        };
        CHECK(scalar(c, "SELECT count(*) FROM release_run r WHERE r.status='completed' AND r.kind='original' AND " + whole + " AND (r.costs_minor<" + spent("<") + " OR r.costs_minor>" + spent("<=") + ");") == 0, "films are judged without the shares");
        return true;
    }

    bool fs007_older_save(std::string& why)
    {
        const fs::path root = fresh_dir("fs007");
        std::string uuid, e;
        std::int64_t film = 0, contracts = 0, waiting = 0;
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
            uuid = svc.open_uuid();
            film = create_project(svc, "Before the Shares", "drama", "low", why);
            REQUIRE(film != 0);
            REQUIRE(advance_days(svc, 400, why));
            // Only stars in follow-ups have shares, so in some worlds the first one takes longer.
            for (int month = 0; month < 24 && scalar(svc.writer(), "SELECT count(*) FROM film_share;") == 0; ++month) REQUIRE(advance_days(svc, 30, why));
            CHECK(offer(svc, film, "director", 1, cheap_person(svc, "director")).ok, "an offer that waits");
            CHECK(scalar(svc.writer(), "SELECT count(*) FROM film_share;") > 0, "shares to take away");
        }
        {
            SqliteConnection c;
            CHECK(c.open(plat::utf8_from_path(root / plat::path_from_utf8(uuid) / "career.sqlite3")), "open the file");
            REQUIRE(older_saves::remove_film_shares(c, &why));
            CHECK(scalar(c, "PRAGMA user_version;") == 23, "a file of schema 23");
            contracts = scalar(c, "SELECT count(*) FROM talent_contract;");
            waiting = scalar(c, "SELECT count(*) FROM talent_offer WHERE status='pending';");
        }
        ac::CareerService svc(root);
        CHECK(svc.open_career(uuid, &e), "open the older save: " + e);
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "PRAGMA user_version;") == 30 && scalar(c, "SELECT count(*) FROM rule_version WHERE id=36;") == 1, "upgraded to schema 30");
        CHECK(scalar(c, "SELECT count(*) FROM talent_contract;") == contracts && scalar(c, "SELECT count(*) FROM talent_offer WHERE status='pending' AND share_bp=0 AND round=1;") == waiting && waiting > 0 && scalar(c, "SELECT count(*) FROM film_share;") == 0, "contracts and offers stay, for a fee only");
        REQUIRE(advance_days(svc, 8, why));
        CHECK(scalar(c, "SELECT count(*) FROM talent_contract WHERE project_id=" + n(film) + ";") == 1, "the offer that waited is answered");
        CHECK(agree_share(svc, film, "lead_actor", 1, star(svc, "actor", 0, 9'000, 0), 150, 100).ok, "and people can ask for a share");
        REQUIRE(advance_days(svc, 200, why));
        const std::string rivals = "SELECT count(*) FROM film_share s JOIN company co ON co.id=s.company_id AND co.is_player=0;";
        for (int month = 0; month < 24 && scalar(c, rivals) == 0; ++month) REQUIRE(advance_days(svc, 30, why));
        CHECK(scalar(c, rivals) > 0, "of rivals too");
        svc.close_career();
        CHECK(svc.open_career(uuid, &e) && scalar(svc.writer(), "SELECT count(*) FROM rule_version WHERE id=36;") == 1, "and it opens again");
        return check_shares(svc.writer(), why);
    }

    bool fs008_repeatable(std::string& why)
    {
        std::vector<std::uint64_t> prints;
        for (const std::int64_t step : {std::int64_t{60}, std::int64_t{7}})
        {
            ac::CareerService svc(fresh_dir("fs008_" + n(step)));
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 21U), why));
            SqliteConnection& c = svc.writer();
            const std::int64_t film = create_project(svc, "Same Again", "horror", "mid", why);
            REQUIRE(film != 0);
            std::int64_t talks = 0;
            for (int billing = 1; billing <= 2; ++billing) CHECK(offer_share(svc, film, "lead_actor", billing, star(svc, "actor", billing, 9'000, 10'000), 80, 0).ok, "offers");
            REQUIRE(advance_days(svc, 8, why));
            talks = scalar(c, "SELECT COALESCE(min(offer_id),0) FROM offer_counter WHERE answer IS NULL;");
            CHECK(talks > 0, "somebody names other terms");
            ac::CareerCommand twice;
            twice.command_id = "twice";
            twice.kind = ac::CommandKind::Studio;
            twice.studio_action = ac::StudioAction::AnswerCounter;
            twice.studio.offer_id = talks;
            twice.studio.answer = "accept";
            const ac::CommandResult one = svc.execute(twice), again = svc.execute(twice);
            CHECK(one.ok && !one.duplicate && again.ok && again.duplicate && again.result_json == one.result_json, "an answer that arrives twice counts once: " + one.error);
            twice.studio.answer = "refuse";
            const std::string taken = svc.execute(twice).error_code;
            CHECK(!taken.empty() && taken != one.error_code, "and its number belongs to that answer alone: " + taken);
            ac::CareerCommand share;
            share.command_id = "share";
            share.kind = ac::CommandKind::Studio;
            share.studio_action = ac::StudioAction::MakeOffer;
            share.studio.role_id = role_of(c, film, "director", 1);
            share.studio.person_id = star(svc, "director", 0, 9'000, 0);
            share.studio.amount_minor = quote(svc, share.studio.person_id, player_of(svc), "director") * 150 / 100;
            CHECK(svc.execute(share).ok, "an offer");
            share.studio.share_bp = 150;
            CHECK(svc.execute(share).error_code == taken, "the share is part of the order");
            const std::uint64_t now = fingerprint_of(svc);
            const std::string uuid = svc.open_uuid();
            std::string e;
            svc.close_career();
            CHECK(svc.open_career(uuid, &e) && fingerprint_of(svc) == now, "closed and opened, all is as it was: " + e);
            for (std::int64_t d = 0; d < 420; d += step) REQUIRE(advance_days(svc, std::min<std::int64_t>(step, 420 - d), why));
            prints.push_back(fingerprint_of(svc));
        }
        CHECK(prints[0] == prints[1], "it does not matter how one gets there");
        return true;
    }

    bool fs009_pages(std::string& why)
    {
        ac::CareerService svc(fresh_dir("fs009"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 7U), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t film = create_project(svc, "On Paper", "comedy", "mid", why);
        REQUIRE(film != 0);
        CHECK(make_sequel(svc, film), std::string("a sequel: ") + c.last_error());
        for (int i = 0; i < 2; ++i) CHECK(add_part(svc, film, "lead_actor").ok, "leads");
        const std::int64_t director = star(svc, "director", 0, 9'000, 0);
        const ac::CommandResult asked = offer_share(svc, film, "director", 1, director, 150, 0);
        const std::int64_t fee = quote(svc, director, player_of(svc), "director");
        CHECK(asked.ok && asks_for(svc, asked.entity_id, fee, 300) && answer(svc, asked.entity_id, "terms", fee * 150 / 100, 250, "costs").ok, "the director asked for 3% and is offered 2.5%");
        for (int billing = 1; billing <= 4; ++billing) CHECK(offer_share(svc, film, "lead_actor", billing, star(svc, "actor", billing, 7'000, 10'000), 80, 0).ok, "offers");
        const auto row_of = [&](const pc::QueryPage& page, const std::string& key, std::int64_t value) {
            for (const pc::QueryRow& row : page.rows)
            {
                if (int_of(row, key) == value) return row;
            }
            return pc::QueryRow{};
        };
        pc::QueryPage page = pc::query_page(c, request("project_roles", film));
        CHECK(page.ok && int_of(row_of(page, "offer_person_id", director), "offer_share_bp") == 250 && text_of(row_of(page, "offer_person_id", director), "offer_share_from") == "costs", "the offer with its share: " + page.error);
        REQUIRE(advance_days(svc, 8, why));
        page = pc::query_page(c, request("project_roles", film));
        const pc::QueryRow signed_row = row_of(page, "person_id", director);
        CHECK(page.ok && int_of(signed_row, "share_bp") == 250 && text_of(signed_row, "share_from") == "costs" && int_of(signed_row, "share_paid_minor") == 0, "the contract with its share: " + page.error);
        std::int64_t waiting = 0;
        for (const pc::QueryRow& row : page.rows)
        {
            if (is_null(row, "counter_round")) continue;
            ++waiting;
            CHECK(int_of(row, "counter_fee_minor") > 0 && int_of(row, "counter_until") > state_of(svc).current_minute && !is_null(row, "takes_offer"), "what they ask for");
        }
        CHECK(waiting > 0, "somebody names other terms");
        pc::PageRequest own = request("projects");
        page = pc::query_page(c, own);
        const pc::QueryRow project = row_of(page, "id", film);
        CHECK(page.ok && int_of(project, "counters_waiting") == waiting && int_of(project, "counter_until") > state_of(svc).current_minute, "Home knows who waits: " + page.error);
        page = pc::query_page(c, request("film_shares", film));
        CHECK(page.ok && page.total == 1 && int_of(page.rows[0], "share_bp") == 250 && text_of(page.rows[0], "share_text") == "2.5% after costs" && text_of(page.rows[0], "project_title") == "On Paper" && int_of(page.rows[0], "person_id") == director, "the shares of the film: " + page.error);
        CHECK(pc::query_page(c, request("film_shares")).total == 1, "only the studio's own");
        for (const char* sort : {"signed", "film", "share", "paid"})
        {
            pc::PageRequest q = request("film_shares");
            q.sort = sort;
            CHECK(pc::query_page(c, q).ok, std::string("sorted by ") + sort);
        }
        page = pc::query_page(c, request("offers", film));
        std::int64_t open = 0;
        for (const pc::QueryRow& row : page.rows) open += int_of(row, "counter_waiting");
        CHECK(page.ok && open == waiting, "the list of offers: " + page.error);
        return check_shares(c, why);
    }

    // =====================================================================
    // Runner
    // =====================================================================

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)(std::string&);
    };

    const TestCase kTests[] = {
        {"FS-001", "what a share is worth, and what somebody asks for instead of an offer", fs001_worth},
        {"FS-002", "a studio never offers a share by itself, and gives no more than was asked for and 5% of a film", fs002_limits},
        {"FS-003", "other terms: accepted, refused, answered with new ones, forgotten", fs003_answers},
        {"FS-004", "a film pays its shares week by week, after its costs or from the first day", fs004_payments},
        {"FS-005", "nothing twice, nothing back, and what a poor studio owes", fs005_rules_of_paying},
        {"FS-006", "rival studios give shares by the same rules, only to those who ask", fs006_rivals},
        {"FS-007", "a schema 23 save upgrades and can use shares", fs007_older_save},
        {"FS-008", "the same orders give the same world, and an answer counts once", fs008_repeatable},
        {"FS-009", "the pages: offers, other terms, contracts and shares", fs009_pages},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_shares_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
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
    std::printf("\n%d/%d film share tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
