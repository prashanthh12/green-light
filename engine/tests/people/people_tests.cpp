// T7.11 women and men, whom parts are written for, and the kinds of film people are at home in (PT-001 ..),
// and T7.16 what they earned, what an audition shows and the place of a film (PT-010 ..).
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally ids (PT-001,PT-004) as argv[2].

#include "../../src/application/career/career_outcomes.h"
#include "../../src/application/career/career_service.h"
#include "../../src/application/career/cast_size.h"
#include "../../src/application/career/casting_desk.h"
#include "../../src/application/career/film_plan.h"
#include "../../src/application/career/film_shares.h"
#include "../../src/application/career/premium_formats.h"
#include "../../src/application/career/world_data_pack.h"
#include "../../src/core/random/random_engine.h"
#include "../../src/application/career/finance_reports.h"
#include "../../src/application/career/film_collections.h"
#include "../../src/application/career/franchise_phases.h"
#include "../../src/application/career/franchises.h"
#include "../../src/application/career/talent_earnings.h"
#include "../../src/application/career/talent_wishes.h"
#include "../../src/application/career/people_traits.h"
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
#include <array>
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
    /** Actors whom a cheap film can pay, all made as famous and as ambitious as wanted. */
    std::int64_t star(ac::CareerService& svc, const std::string& profession, int skip, std::int64_t fame, std::int64_t ambition)
    {
        SqliteConnection& c = svc.writer();
        const std::int64_t person = free_person(c, profession, skip);
        return person > 0 && set_fame(c, person, home_market(svc), fame) && set_attr(c, person, "ambition", ambition) ? person : 0;
    }

    bool no(const ac::CommandResult& r, const std::string& words) { return !r.ok && r.error.find(words) != std::string::npos; }

    ac::CommandResult plan_shoot(ac::CareerService& svc, std::int64_t project, std::int64_t crew, std::int64_t sets, std::int64_t places, std::int64_t days)
    {
        ac::StudioArgs a = project_args(project);
        a.crew_level = crew;
        a.sets_level = sets;
        a.places_level = places;
        a.days = days;
        return studio(svc, ac::StudioAction::PlanShoot, a);
    }

    ac::CommandResult name_part(ac::CareerService& svc, std::int64_t role, const std::string& name)
    {
        ac::StudioArgs a;
        a.role_id = role;
        a.title = name;
        return studio(svc, ac::StudioAction::NameCharacter, a);
    }

    std::string characters_of(SqliteConnection& c, std::int64_t project)
    {
        return text_scalar(c, "SELECT group_concat(COALESCE(character_name,'-'),'|') FROM (SELECT character_name FROM project_role WHERE project_id=" + n(project) +
                                  " AND role_kind IN('lead_actor','supporting_actor') AND dropped_at IS NULL ORDER BY role_kind,billing_order);");
    }

    pc::QueryRow row_of(const pc::QueryPage& page, const std::string& name, std::int64_t value)
    {
        for (const pc::QueryRow& row : page.rows)
        {
            if (int_of(row, name) == value) return row;
        }
        return {};
    }

    ac::CommandResult wish(ac::CareerService& svc, std::int64_t person, bool add = true)
    {
        ac::StudioArgs a;
        a.person_id = person;
        return studio(svc, add ? ac::StudioAction::AddWish : ac::StudioAction::RemoveWish, a);
    }

    ac::CommandResult found(ac::CareerService& svc, const std::string& name, std::int64_t movie = 0)
    {
        ac::StudioArgs a;
        a.title = name;
        a.movie_id = movie;
        a.hero = movie != 0 ? "Ilya Brand" : "";
        return studio(svc, ac::StudioAction::CreateFranchise, a);
    }

    ac::CommandResult add_phase(ac::CareerService& svc, std::int64_t franchise, const std::string& name)
    {
        ac::StudioArgs a;
        a.franchise_id = franchise;
        a.title = name;
        return studio(svc, ac::StudioAction::AddPhase, a);
    }

    ac::CommandResult plan_film(ac::CareerService& svc, std::int64_t franchise, const std::string& title, const std::string& relation, std::int64_t phase = 0, const std::string& genre = "", const std::string& second = "",
                                std::int64_t follows = 0)
    {
        ac::StudioArgs a;
        a.franchise_id = franchise;
        a.title = title;
        a.relation = relation;
        a.phase_id = phase;
        a.genre = genre;
        a.second_genre = second;
        a.follows_id = follows;
        return studio(svc, ac::StudioAction::PlanFilm, a);
    }

    ac::CommandResult on_film(ac::CareerService& svc, ac::StudioAction action, std::int64_t film)
    {
        ac::StudioArgs a;
        a.film_id = film;
        return studio(svc, action, a);
    }

    using Films = std::vector<std::pair<std::int64_t, std::int64_t>>;
    ac::CommandResult announce_phase(ac::CareerService& svc, std::int64_t phase, const Films& films)
    {
        ac::StudioArgs a;
        a.phase_id = phase;
        a.assignments = films;
        return studio(svc, ac::StudioAction::AnnouncePhase, a);
    }

    ac::CommandResult change_plan(ac::CareerService& svc, std::int64_t film, const std::string& title, const std::string& genre, const std::string& second, std::int64_t phase)
    {
        ac::StudioArgs a;
        a.film_id = film;
        a.title = title;
        a.genre = genre;
        a.second_genre = second;
        a.phase_id = phase;
        return studio(svc, ac::StudioAction::ChangePlan, a);
    }

    std::int64_t movie_of(SqliteConnection& c, std::int64_t project) { return scalar(c, "SELECT id FROM movie WHERE project_id=" + n(project) + ";"); }

    /** Opens a film in up to `countries` countries and waits until its run is over. */
    bool show(ac::CareerService& svc, std::int64_t project, std::size_t countries, std::string& why, std::int64_t opens = 0)
    {
        std::vector<std::pair<std::int64_t, std::int64_t>> partners;
        for (const std::int64_t m : release_markets(svc))
        {
            const std::int64_t d = partners.size() < countries ? accepting_distributor(svc, project, m) : 0;
            if (d > 0) partners.emplace_back(m, d);
        }
        CHECK(!partners.empty(), "somebody shows the film");
        if (opens == 0) opens = friday_after(svc, 28);
        while (cal::weekday_from_minute(opens) != ac::kWeekdayFriday) opens += kDay;
        const ac::CommandResult r = plan_release(svc, project, opens, partners);
        CHECK(r.ok, "release: " + r.error);
        return true;
    }

    bool finish_run(ac::CareerService& svc, std::int64_t project, std::string& why)
    {
        for (int week = 0; week < 80; ++week)
        {
            if (text_scalar(svc.writer(), "SELECT status FROM release_run WHERE project_id=" + n(project) + " AND kind='original' AND status<>'cancelled';") == "completed") return true;
            REQUIRE(advance_days(svc, 7, why));
        }
        why = "the run never ended";
        return false;
    }

    /** What holds for every total collection at any moment. */
    bool check_totals(SqliteConnection& c, std::string& why)
    {
        CHECK(scalar(c, "SELECT count(*) FROM release_run r WHERE (r.status='completed')<>EXISTS(SELECT 1 FROM run_collection k WHERE k.run_id=r.id);") == 0, "every run that is over is counted once, and no other");
        CHECK(scalar(c, "SELECT count(*) FROM historical_release h WHERE (SELECT count(*) FROM run_collection k WHERE k.movie_id=h.movie_id AND k.run_id IS NULL)<>1;") == 0, "so is every film from before");
        CHECK(scalar(c, "SELECT count(*) FROM run_collection k WHERE k.run_id IS NOT NULL AND (k.admissions<>(SELECT sum(m.admissions_total) FROM release_market m WHERE m.run_id=k.run_id) OR k.countries>(SELECT count(*) FROM release_market m WHERE m.run_id=k.run_id) OR "
                        "k.kind<>(SELECT r.kind FROM release_run r WHERE r.id=k.run_id) OR k.movie_id<>(SELECT r.movie_id FROM release_run r WHERE r.id=k.run_id) OR k.counted_at<>(SELECT r.ended_at FROM release_run r WHERE r.id=k.run_id));") == 0, "of all its countries");
        CHECK(scalar(c, "SELECT count(DISTINCT currency_code) FROM run_collection;") <= 1, "in one kind of money");
        // A film shown only in the player's country, in its own money, has nothing to convert.
        CHECK(scalar(c, "SELECT count(*) FROM run_collection k JOIN career e ON e.id=1 JOIN company me ON me.id=e.player_company_id WHERE k.run_id IS NOT NULL AND (SELECT count(*) FROM release_market m WHERE m.run_id=k.run_id AND m.gross_total_minor>0)=1 AND "
                        "k.total_minor<>(SELECT m.gross_total_minor FROM release_market m WHERE m.run_id=k.run_id AND m.gross_total_minor>0) AND (SELECT m.market_id FROM release_market m WHERE m.run_id=k.run_id AND m.gross_total_minor>0)=me.home_market_id;") == 0, "at home nothing is converted");
        CHECK(scalar(c, "SELECT count(*) FROM pragma_foreign_key_check;") == 0, "foreign keys valid");
        return true;
    }

    /** What holds for every phase at any moment. */
    bool check_phases(SqliteConnection& c, std::string& why)
    {
        CHECK(scalar(c, "SELECT count(*) FROM franchise_phase h WHERE h.announced_at IS NOT NULL AND (SELECT count(*) FROM franchise_film x WHERE x.phase_id=h.id AND x.planned_for IS NOT NULL) NOT BETWEEN 2 AND 8;") == 0, "two to eight films");
        CHECK(scalar(c, "SELECT count(*) FROM franchise_film x JOIN franchise_phase h ON h.id=x.phase_id WHERE h.announced_at IS NOT NULL AND (x.planned_for IS NULL OR x.announced_at IS NULL OR x.announced_at>h.announced_at);") == 0, "all of them promised and known to the public");
        CHECK(scalar(c, "SELECT count(*) FROM franchise_film x WHERE x.planned_for IS NOT NULL AND NOT EXISTS(SELECT 1 FROM franchise_phase h WHERE h.id=x.phase_id AND h.announced_at IS NOT NULL);") == 0, "no promise without a phase");
        CHECK(scalar(c, "SELECT count(*) FROM franchise_phase h WHERE h.announced_at IS NOT NULL AND (h.ended_at IS NULL)<>EXISTS(SELECT 1 FROM franchise_film x LEFT JOIN movie m ON m.project_id=x.project_id WHERE x.phase_id=h.id AND x.dropped_at IS NULL "
                        "AND NOT EXISTS(SELECT 1 FROM public_release p WHERE p.movie_id=m.id));") == 0, "a phase is over when nothing is open");
        CHECK(scalar(c, "SELECT count(*) FROM franchise_phase h WHERE (h.ended_at IS NULL)<>(h.outcome IS NULL);") == 0, "and then it has an outcome");
        CHECK(scalar(c, "SELECT count(*) FROM franchise_phase h WHERE h.outcome='kept' AND EXISTS(SELECT 1 FROM franchise_film x WHERE x.phase_id=h.id AND x.dropped_at IS NOT NULL);") == 0, "a dropped film is no kept promise");
        CHECK(scalar(c, "SELECT count(*) FROM franchise_standing s WHERE s.reason='phase_kept';") == scalar(c, "SELECT count(*) FROM franchise_phase WHERE outcome='kept';"), "each kept phase counts once");
        CHECK(scalar(c, "SELECT count(*) FROM franchise f WHERE f.standing IS NOT (SELECT s.after_standing FROM franchise_standing s WHERE s.franchise_id=f.id ORDER BY s.id DESC LIMIT 1);") == 0, "the standing is that of the last record");
        return true;
    }

    /** Somebody who can be hired for a small film: working, free, and not about to stop. */
    std::int64_t able(ac::CareerService& svc, const std::string& profession, const std::string& not_in = "0")
    {
        return scalar(svc.writer(), "SELECT p.id FROM person p JOIN person_profession f ON f.person_id=p.id AND f.profession='" + profession + "' WHERE p.status='active' AND p.stops_at IS NULL "
                                    "AND NOT EXISTS(SELECT 1 FROM talent_contract k WHERE k.person_id=p.id AND k.status='active') AND NOT EXISTS(SELECT 1 FROM talent_offer o WHERE o.person_id=p.id AND o.status='pending') "
                                    "AND p.id NOT IN(" + not_in + ") "
                                    "ORDER BY (SELECT max(x.rating) FROM person_popularity x WHERE x.person_id=p.id),p.id LIMIT 1;");
    }

    /** Signs a director, a writer and a lead: three different people whom a small studio can pay. */
    bool staff_small(ac::CareerService& svc, std::int64_t film, std::string& why)
    {
        const std::int64_t director = able(svc, "director"), writer = able(svc, "writer", n(director)), lead = able(svc, "actor", n(director) + "," + n(writer));
        return staff_core(svc, film, director, writer, lead, why);
    }

    ac::CommandResult part_for(ac::CareerService& svc, std::int64_t role, const std::string& gender)
    {
        ac::StudioArgs a;
        a.role_id = role;
        a.genders = {gender};
        return studio(svc, ac::StudioAction::SetPartGender, a);
    }

    std::string part_of(SqliteConnection& c, std::int64_t role) { return text_scalar(c, "SELECT COALESCE(part_gender,'') FROM project_role WHERE id=" + n(role) + ";"); }

    /** Somebody free and cheap of this gender. */
    std::int64_t one_of(ac::CareerService& svc, const std::string& gender, const std::string& not_in = "0")
    {
        return able(svc, "actor", not_in + ") AND p.id IN(SELECT id FROM person WHERE gender='" + gender + "'");
    }

    /** Makes somebody at home in exactly these genres (tests only). */
    bool known_for(SqliteConnection& c, std::int64_t person, const std::vector<std::string>& genres)
    {
        if (!c.execute(("DELETE FROM person_speciality WHERE person_id=" + n(person) + ";").c_str())) return false;
        for (std::size_t i = 0; i < genres.size(); ++i)
        {
            if (!c.execute(("INSERT INTO person_speciality(person_id,genre_code,place,since) VALUES(" + n(person) + ",'" + genres[i] + "'," + n(static_cast<std::int64_t>(i) + 1) + ",0);").c_str())) return false;
        }
        return true;
    }

    std::string known(SqliteConnection& c, std::int64_t person) { return text_scalar(c, "SELECT group_concat(genre_code,',' ORDER BY place) FROM person_speciality WHERE person_id=" + n(person) + ";"); }

    constexpr const char* kActing = "('lead_actor','supporting_actor')";

    /** What must always be true of people and parts. */
    bool check_people(SqliteConnection& c, std::string& why)
    {
        CHECK(scalar(c, "SELECT count(*) FROM person WHERE gender IS NULL;") == 0, "everybody is a woman or a man");
        CHECK(scalar(c, "SELECT count(*) FROM person p WHERE NOT EXISTS(SELECT 1 FROM person_speciality s WHERE s.person_id=p.id AND s.place=1);") == 0, "everybody is at home somewhere");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT person_id,count(*) AS n,max(place) AS last FROM person_speciality GROUP BY person_id) WHERE n<>last OR n>3;") == 0, "in at most three kinds of film, in order");
        CHECK(scalar(c, std::string("SELECT count(*) FROM project_role WHERE part_gender IS NOT NULL AND role_kind NOT IN") + kActing + ";") == 0, "only parts in front of the camera are for somebody");
        CHECK(scalar(c, "SELECT count(*) FROM talent_contract k JOIN project_role r ON r.id=k.project_role_id JOIN person p ON p.id=k.person_id WHERE r.part_gender<>p.gender;") == 0, "nobody has signed for a part that was written for somebody else");
        CHECK(scalar(c, "SELECT count(*) FROM talent_offer o JOIN project_role r ON r.id=o.project_role_id JOIN person p ON p.id=o.person_id WHERE o.status='pending' AND r.part_gender<>p.gender;") == 0, "nor was offered one");
        CHECK(scalar(c, "SELECT count(*) FROM story_character s WHERE s.gender IS NULL AND EXISTS(SELECT 1 FROM character_appearance a WHERE a.character_id=s.id) AND "
                        "(SELECT count(DISTINCT p.gender) FROM character_appearance a JOIN person p ON p.id=a.person_id WHERE a.character_id=s.id)<2;") == 0, "whoever has played a character decides who it is");
        return true;
    }

    /** Names say who somebody is: nobody is called like the other half of the world. */
    bool check_names(SqliteConnection& c, std::string& why)
    {
        const std::int64_t last = scalar(c, "SELECT max(id) FROM person;");
        std::int64_t women = 0, men = 0;
        for (std::int64_t id = 1; id <= last; ++id)
        {
            const std::string name = text_scalar(c, "SELECT name FROM person WHERE id=" + n(id) + ";"), gender = text_scalar(c, "SELECT gender FROM person WHERE id=" + n(id) + ";");
            if (name.empty()) continue;
            const std::uint32_t style = ac::name_style_of_market(c, scalar(c, "SELECT home_market_id FROM person WHERE id=" + n(id) + ";"));
            const ac::Gender says = ac::name_gender(name, style);
            CHECK(says == ac::Gender::Any || gender == ac::gender_code(says), name + " is said to be " + gender);
            ++(gender == "female" ? women : men);
        }
        CHECK(women * 100 / (women + men) >= 38 && women * 100 / (women + men) <= 62, "about as many women as men: " + n(women) + " and " + n(men));
        return true;
    }

    // =====================================================================
    // PT-001
    // =====================================================================

    bool pt001_names(std::string& why)
    {
        for (std::uint32_t style = 0; style < 15U; ++style)
        {
            core::random::RandomEngine rng(91U + style);
            std::int64_t women = 0, men = 0, both = 0;
            for (int k = 0; k < 3'000; ++k)
            {
                const ac::Gender g = ac::name_gender(ac::make_person_name(rng, style), style);
                ++(g == ac::Gender::Female ? women : (g == ac::Gender::Male ? men : both));
            }
            CHECK(women >= 900 && men >= 900 && both <= 900, "country " + n(style) + ": " + n(women) + " women, " + n(men) + " men, " + n(both) + " either");
            for (const ac::Gender wanted : {ac::Gender::Female, ac::Gender::Male})
            {
                for (int k = 0; k < 300; ++k)
                {
                    const std::string name = ac::make_person_name(rng, style, wanted);
                    const ac::Gender says = ac::name_gender(name, style);
                    CHECK(says == wanted || says == ac::Gender::Any, name + " is no name for that");
                }
            }
            core::random::RandomEngine one(7U), two(7U);
            CHECK(ac::make_person_name(one, style) == ac::make_person_name(two, style, ac::Gender::Any), "a name for anybody is the name there always was");
            // Ideas for characters: never without a gender, and only of one when asked.
            for (const ac::CharacterIdea& i : ac::character_ideas(5U + style, style, 24U))
            {
                const bool title = i.name.find("Aunt ") == 0U || i.name.find("Uncle ") == 0U;
                CHECK(i.gender != ac::Gender::Any && (!title || (i.name[0] == 'A') == (i.gender == ac::Gender::Female)), "an idea: " + i.name);
            }
            for (const ac::CharacterIdea& i : ac::character_ideas(5U + style, style, 24U, ac::Gender::Female)) CHECK(i.gender == ac::Gender::Female && i.name.find("Uncle") != 0U, "a woman: " + i.name);
        }
        CHECK(ac::name_gender("Zzyx Vale", 0U) == ac::Gender::Any && ac::name_gender("", 3U) == ac::Gender::Any && ac::name_gender("Priya", 0U) == ac::name_gender("Priya Sen", 0U), "a name from elsewhere says nothing");
        CHECK(ac::gender_of(5U, 10, "Zzyx Vale", 0U) == ac::gender_of(5U, 10, "Zzyx Vale", 0U) && ac::gender_of(5U, 10, "Zzyx Vale", 0U) != ac::Gender::Any, "then a dice decides, always the same way");
        ac::Gender g = ac::Gender::Male;
        CHECK(ac::parse_gender("female", g) && g == ac::Gender::Female && ac::parse_gender("", g) && g == ac::Gender::Any && !ac::parse_gender("woman", g), "written as female and male");
        // At home in a film, and what it is worth.
        CHECK(ac::at_home_bp({"drama", "crime"}, "drama", "") == 10'000 && ac::at_home_bp({"drama"}, "crime", "") == 0 && ac::at_home_bp({"drama"}, "drama", "crime") == 6'667 && ac::at_home_bp({"drama"}, "crime", "drama") == 3'333 &&
              ac::at_home_bp({"drama", "crime"}, "crime", "drama") == 10'000 && ac::at_home_bp({}, "crime", "drama") == 0, "the first genre of a film counts twice");
        CHECK(ac::craft_in_film(5'000, 10'000) == 5'000 + ac::kAtHomeCraft && ac::craft_in_film(5'000, 0) == 5'000 - ac::kElsewhereCraft && ac::craft_in_film(100, 0) == 0 && ac::craft_in_film(9'900, 10'000) == 10'000, "a little better at home, a little worse elsewhere");
        CHECK(ac::part_problem(ac::Gender::Any, ac::Gender::Male).empty() && ac::part_problem(ac::Gender::Female, ac::Gender::Female).empty() && ac::part_problem(ac::Gender::Female, ac::Gender::Male).find("woman") != std::string::npos, "whom a part is for");
        // Orders that say nothing new keep their form.
        ac::StudioArgs a, b;
        a.title = b.title = "Rain";
        CHECK(ac::studio_action_canonical(ac::StudioAction::CreateProject, a).find("|g") == std::string::npos, "an order of before");
        b.genders = {"", "female"};
        a.genders = {"female", ""};
        CHECK(ac::studio_action_canonical(ac::StudioAction::CreateProject, a) != ac::studio_action_canonical(ac::StudioAction::CreateProject, b), "other parts are another order");
        ac::StudioAction action{};
        CHECK(ac::parse_studio_action("set_part_gender", action) && action == ac::StudioAction::SetPartGender, "known by name");
        return true;
    }

    // =====================================================================
    // PT-002
    // =====================================================================

    bool pt002_new_world(std::string& why)
    {
        ac::CareerService svc(fresh_dir("pt002")), again(fresh_dir("pt002_again"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
        REQUIRE(create(again, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
        SqliteConnection& c = svc.writer();
        CHECK(pc::latest_career_schema_version() == 31 && scalar(c, "PRAGMA user_version;") == 31 && scalar(c, "SELECT count(*) FROM rule_version WHERE id=39 AND status='provisional';") == 1, "migration 027 is the latest");
        REQUIRE(check_people(c, why));
        REQUIRE(check_names(c, why));
        CHECK(scalar(c, "SELECT count(*) FROM person_speciality s JOIN person_profession f ON f.person_id=s.person_id AND f.is_primary=1 AND f.profession='actor' WHERE s.genre_code='documentary' AND NOT EXISTS(SELECT 1 FROM movie_credit mc JOIN movie m "
                        "ON m.id=mc.movie_id WHERE mc.person_id=s.person_id AND 'documentary' IN(m.genre_code,m.second_genre_code));") == 0, "nobody acts in documentaries only");
        const std::int64_t people = scalar(c, "SELECT count(*) FROM person;"), two = scalar(c, "SELECT count(*) FROM person_speciality WHERE place=2;"), three = scalar(c, "SELECT count(*) FROM person_speciality WHERE place=3;");
        CHECK(two * 100 / people >= 50 && two * 100 / people <= 70 && three == 0, "about six in ten begin with two: " + n(two) + " of " + n(people));
        CHECK(scalar(c, "SELECT count(DISTINCT genre_code) FROM person_speciality;") >= 10, "every kind of film has its people");
        // Somebody's films decide: whoever made four in one genre, and no such number in another, is known for it.
        const std::string counted = "WITH made AS (SELECT mc.person_id AS p,m.genre_code AS g,count(DISTINCT m.id) AS n FROM movie_credit mc JOIN movie m ON m.id=mc.movie_id JOIN public_release h ON h.movie_id=m.id GROUP BY 1,2) "
                                    "SELECT count(*) FROM made a WHERE a.n>=3 AND a.n>=2*COALESCE((SELECT sum(b.n) FROM made b WHERE b.p=a.p AND b.g<>a.g),0)";
        const std::int64_t clear = scalar(c, counted + ";"), at_home = scalar(c, counted + " AND EXISTS(SELECT 1 FROM person_speciality s WHERE s.person_id=a.p AND s.genre_code=a.g);");
        CHECK(clear > 0 && at_home == clear, "films decide: " + n(at_home) + " of " + n(clear));
        CHECK(fingerprint_of(svc) == fingerprint_of(again), "the same world twice");
        // Nobody is more famous, more skilled or dearer for being one or the other.
        const std::int64_t someone = free_person(c, "actor"), player = player_of(svc), fee = quote(svc, someone, player, "lead_actor");
        CHECK(fee > 0 && c.execute(("UPDATE person SET gender=CASE gender WHEN 'female' THEN 'male' ELSE 'female' END WHERE id=" + n(someone) + ";").c_str()) && quote(svc, someone, player, "lead_actor") == fee, "it changes no fee");
        // For the pages.
        pc::PageRequest q = request("people");
        q.gender = "female";
        q.genre = "drama";
        pc::QueryPage page = pc::query_page(c, q);
        const std::int64_t want = scalar(c, "SELECT count(*) FROM person p JOIN person_speciality s ON s.person_id=p.id AND s.genre_code='drama' WHERE p.gender='female';");
        CHECK(page.ok && page.total == want && want > 0 && !page.rows.empty(), "women who are at home in dramas: " + n(page.total) + " of " + n(want) + " " + page.error);
        for (const pc::QueryRow& row : page.rows) CHECK(text_of(row, "gender") == "female" && text_of(row, "specialities").find("Drama") != std::string::npos, "each of them: " + text_of(row, "specialities"));
        const std::int64_t first = int_of(page.rows[0], "id");
        page = pc::query_page(c, request("person_profile", first));
        CHECK(page.ok && page.rows.size() == 1U && text_of(page.rows[0], "gender") == "female" && !text_of(page.rows[0], "specialities").empty(), "a profile: " + page.error);
        page = pc::query_page(c, request("person_specialities", first));
        CHECK(page.ok && !page.rows.empty() && int_of(page.rows[0], "place") == 1 && int_of(page.rows[0], "films") >= 0 && !text_of(page.rows[0], "genre_name").empty(), "with the films of each kind: " + page.error);
        return true;
    }

    // =====================================================================
    // PT-003
    // =====================================================================

    bool pt003_parts(std::string& why)
    {
        ac::CareerService svc(fresh_dir("pt003"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t player = player_of(svc);
        std::string e;
        ac::StudioArgs a;
        a.title = "The Long Monsoon";
        a.genre = "drama";
        a.leads = 2;
        a.supporting = 1;
        a.characters = {"Asha Devi", "Inspector Rao"};
        a.genders = {"female", "", "male", "female"};
        CHECK(no(studio(svc, ac::StudioAction::CreateProject, a), "more characters than parts"), "no more genders than parts");
        a.genders = {"female", "somebody"};
        CHECK(no(studio(svc, ac::StudioAction::CreateProject, a), "for a woman, for a man") && scalar(c, "SELECT count(*) FROM project WHERE lead_company_id=" + n(player) + ";") == 0, "nothing is left of an order that fails");
        a.genders = {"female", "", "male"};
        const ac::CommandResult made = studio(svc, ac::StudioAction::CreateProject, a);
        CHECK(made.ok, "a film: " + made.error);
        const std::int64_t film = made.entity_id, first = role_of(c, film, "lead_actor", 1), second = role_of(c, film, "lead_actor", 2), side = role_of(c, film, "supporting_actor", 1);
        CHECK(part_of(c, first) == "female" && part_of(c, second).empty() && part_of(c, side) == "male", "as it was written");
        // Whom one can ask.
        const std::int64_t woman = one_of(svc, "female"), man = one_of(svc, "male");
        CHECK(woman > 0 && man > 0, "two actors");
        CHECK(no(offer(svc, film, "lead_actor", 1, man), "written for a woman") && no(offer(svc, film, "supporting_actor", 1, woman), "written for a man"), "not somebody it is not written for");
        ac::StudioArgs t;
        t.role_id = first;
        t.person_id = man;
        const std::int64_t cash = scalar(c, "SELECT count(*) FROM journal_entry;");
        CHECK(no(studio(svc, ac::StudioAction::Audition, t), "written for a woman") && scalar(c, "SELECT count(*) FROM journal_entry;") == cash, "nor an audition, and it costs nothing");
        // The casting page lists whoever can play it, and says why the others cannot.
        ac::CastingSearch s;
        ac::CastingDesk desk;
        const std::int64_t now = state_of(svc).current_minute;
        s.role_id = first;
        s.count = 60;
        CHECK(ac::casting_desk(c, player, now, s, desk, &e) && desk.part == ac::Gender::Female && desk.people.size() >= 10U, "for a woman: " + e);
        for (const ac::Candidate& x : desk.people) CHECK(x.gender == ac::Gender::Female && x.problem.empty() && !x.specialities.empty(), x.name);
        s.name = text_scalar(c, "SELECT name FROM person WHERE id=" + n(man) + ";");
        CHECK(ac::casting_desk(c, player, now, s, desk, &e) && !desk.people.empty() && desk.people[0].problem == "This part is written for a woman", "looked for by name: " + e);
        s.name.clear();
        s.role_id = second;
        CHECK(ac::casting_desk(c, player, now, s, desk, &e) && desk.part == ac::Gender::Any && std::any_of(desk.people.begin(), desk.people.end(), [](const ac::Candidate& x) { return x.gender == ac::Gender::Male; }) &&
              std::any_of(desk.people.begin(), desk.people.end(), [](const ac::Candidate& x) { return x.gender == ac::Gender::Female; }), "a part for anybody: " + e);
        s.gender = ac::Gender::Male;
        s.only_at_home = true;
        CHECK(ac::casting_desk(c, player, now, s, desk, &e) && !desk.people.empty() && std::all_of(desk.people.begin(), desk.people.end(), [](const ac::Candidate& x) { return x.gender == ac::Gender::Male && x.home_bp == 10'000; }), "only men who are at home in dramas: " + e);
        s.gender = ac::Gender::Any;
        s.only_at_home = false;
        s.order = ac::CastingOrder::KnowsTheKind;
        CHECK(ac::casting_desk(c, player, now, s, desk, &e) && !desk.people.empty() && desk.people[0].home_bp == 10'000, "whoever knows the kind comes first: " + e);
        // The wishlist says the same.
        CHECK(wish(svc, man).ok, "a wish");
        std::vector<ac::WishPart> parts_now;
        CHECK(ac::wish_parts(c, player, now, man, parts_now, &e) && parts_now.size() == 3U && parts_now[0].problem.empty() && parts_now[1].problem.empty() && parts_now[2].role_id == first && parts_now[2].problem == "This part is written for a woman", "their parts: " + e);
        std::vector<ac::Wish> list;
        CHECK(ac::wish_list(c, player, now, list, &e) && list.size() == 1U && list[0].parts == 2 && list[0].gender == ac::Gender::Male && list[0].genres == known(c, man) && !list[0].specialities.empty(), "and counts them: " + e);
        // Written anew, until somebody was asked.
        CHECK(part_for(svc, first, "male").ok && part_of(c, first) == "male" && part_for(svc, first, "").ok && part_of(c, first).empty() && part_for(svc, first, "male").ok, "written anew");
        CHECK(no(part_for(svc, role_of(c, film, "director", 1), "female"), "in front of the camera") && no(part_for(svc, first, "x"), "for a woman, for a man") && no(part_for(svc, 9'999'999, "male"), "does not exist"), "only parts of actors");
        const std::int64_t theirs = scalar(c, "SELECT r.id FROM project_role r JOIN project p ON p.id=r.project_id WHERE p.lead_company_id<>" + n(player) + " AND r.role_kind='lead_actor' LIMIT 1;");
        CHECK(theirs <= 0 || no(part_for(svc, theirs, "male"), "another studio"), "and only one's own");
        CHECK(offer(svc, film, "lead_actor", 1, man).ok && no(part_for(svc, first, "female"), "Withdraw the offer"), "not while somebody thinks about it");
        REQUIRE(advance_days(svc, 8, why));
        CHECK(scalar(c, "SELECT count(*) FROM talent_contract WHERE project_role_id=" + n(first) + ";") == 1 && no(part_for(svc, first, "female"), "has signed"), "and not once somebody has signed");
        pc::QueryPage page = pc::query_page(c, request("project_roles", film));
        CHECK(page.ok && text_of(row_of(page, "id", first), "part_gender") == "male" && is_null(row_of(page, "id", second), "part_gender"), "on the page of the film: " + page.error);
        // A part that is dropped and opened again.
        CHECK(drop_part(svc, side).ok && add_part(svc, film, "supporting_actor").ok && part_for(svc, side, "female").ok, "opened again");
        CHECK(studio(svc, ac::StudioAction::CancelProject, project_args(film)).ok && no(part_for(svc, second, "male"), "green light"), "and nothing after the end");
        return check_people(c, why);
    }

    // =====================================================================
    // PT-004
    // =====================================================================

    bool pt004_at_home(std::string& why)
    {
        ac::CareerService svc(fresh_dir("pt004")), other(fresh_dir("pt004_twin"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t film = create_project(svc, "Paper Moon Hotel", "drama", "low", why), player = player_of(svc);
        REQUIRE(film != 0);
        std::string e;
        // The same audition of somebody who is at home in dramas, and who is not.
        const std::int64_t tried = one_of(svc, "female");
        CHECK(set_attr(c, tried, "craft", 5'000) && set_attr(c, tried, "screen_presence", 5'000) && known_for(c, tried, {"horror"}), "somebody of middling skill");
        REQUIRE(twin(svc, g_test_dir / "pt004_twin", other, why));
        CHECK(known_for(other.writer(), tried, {"drama"}), "and at home there");
        const auto audition = [&](ac::CareerService& s) {
            ac::StudioArgs a;
            a.role_id = role_of(s.writer(), film, "lead_actor", 1);
            a.person_id = tried;
            return studio(s, ac::StudioAction::Audition, a).ok ? scalar(s.writer(), "SELECT estimate_low+estimate_high FROM audition;") / 2 : -1;
        };
        const std::int64_t away = audition(svc), home = audition(other), gain = (ac::kAtHomeCraft + ac::kElsewhereCraft) * 60 / 100;
        CHECK(away > 0 && home - away >= gain - 2 && home - away <= gain + 2, "it shows in an audition: " + n(away) + " and " + n(home));
        // The same team, at home or not: the script, the direction, the acting and the picture.
        const std::int64_t director = able(svc, "director"), writer = able(svc, "writer", n(director)), lead = one_of(svc, "male", n(director) + "," + n(writer));
        REQUIRE(staff_core(svc, film, director, writer, lead, why));
        for (int d = 0; d < 200 && scalar(c, "SELECT count(*) FROM script_revision WHERE project_id=" + n(film) + ";") == 0; d += 5) REQUIRE(advance_days(svc, 5, why));
        CHECK(scalar(c, "SELECT count(*) FROM script_revision WHERE project_id=" + n(film) + ";") == 1, "a script");
        ac::studio_detail::ProjectInfo p;
        const auto judged = [&]() {
            std::int64_t v = -1;
            ac::studio_detail::film_so_far(c, p, v, &e);
            return v;
        };
        CHECK(ac::studio_detail::load_project(c, film, p, &e) && known_for(c, director, {"horror"}) && known_for(c, lead, {"horror"}), "strangers to dramas: " + e);
        const std::int64_t none = judged();
        CHECK(known_for(c, director, {"crime", "drama"}), "the director");
        const std::int64_t one = judged();
        CHECK(known_for(c, lead, {"drama"}), "and the lead");
        const std::int64_t both = judged();
        CHECK(none > 0 && one > none + 100 && both > one + 50 && both - none < 600, "a little better with each of them: " + n(none) + ", " + n(one) + ", " + n(both) + " " + e);
        // Of a mix half of it counts, or two thirds.
        p.second_genre = "comedy";
        const std::int64_t mixed = judged();
        CHECK(known_for(c, lead, {"comedy"}) && known_for(c, director, {"comedy"}), "of the second genre");
        const std::int64_t less = judged();
        CHECK(less < mixed, "the first genre is worth more: " + n(less) + " and " + n(mixed));
        // Behind the camera.
        const std::int64_t camera = able(svc, "cinematographer"), craft = scalar(c, "SELECT value FROM person_attribute WHERE person_id=" + n(camera) + " AND attribute_key='craft' ORDER BY at_minute DESC LIMIT 1;");
        CHECK(offer(svc, film, "cinematographer", 1, camera).ok, "a director of photography");
        REQUIRE(advance_days(svc, 8, why));
        ac::CrewWork crew;
        CHECK(known_for(c, camera, {"drama"}) && ac::load_crew_work(c, film, crew, &e) && crew.cinematography == ac::craft_in_film(craft, 10'000), "at home: " + n(crew.cinematography) + " of " + n(craft) + " " + e);
        CHECK(known_for(c, camera, {"horror"}) && ac::load_crew_work(c, film, crew, &e) && crew.cinematography == ac::craft_in_film(craft, 0), "elsewhere: " + n(crew.cinematography));
        return player > 0;
    }

    // =====================================================================
    // PT-005
    // =====================================================================

    bool pt005_learning(std::string& why)
    {
        ac::CareerService svc(fresh_dir("pt005"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t player = player_of(svc), now = state_of(svc).current_minute;
        std::string e;
        const auto somebody = [&](const std::string& liked) {
            return "SELECT %1 FROM movie_credit mc JOIN movie m ON m.id=mc.movie_id JOIN public_release h ON h.movie_id=m.id JOIN person p ON p.id=mc.person_id WHERE p.status='active' "
                   "GROUP BY mc.person_id,m.genre_code HAVING count(DISTINCT m.id)>=3 AND avg(h.audience_score)" + liked + " ORDER BY mc.person_id,m.genre_code LIMIT 1;";
        };
        const auto pick = [&](const std::string& what, const std::string& liked) {
            std::string sql = somebody(liked);
            sql.replace(sql.find("%1"), 2, what);
            return sql;
        };
        const std::int64_t person = scalar(c, pick("mc.person_id", ">=60")), movie = scalar(c, pick("max(m.id)", ">=60"));
        const std::string genre = text_scalar(c, pick("m.genre_code", ">=60")), away = genre == "horror" ? "comedy" : "horror", far = genre == "fantasy" ? "family" : "fantasy";
        CHECK(person > 0 && movie > 0 && !genre.empty(), "somebody with three good films of a kind");
        const std::int64_t others = scalar(c, "SELECT count(*) FROM person_speciality;");
        std::vector<ac::Learned> learned;
        CHECK(known_for(c, person, {away}) && wish(svc, person).ok && ac::learn_from_film(c, movie, now, player, learned, &e), "a run ends: " + e);
        const auto mine = [&]() { return std::find_if(learned.begin(), learned.end(), [&](const ac::Learned& l) { return l.person_id == person; }); };
        CHECK(known(c, person) == away + "," + genre && mine() != learned.end() && mine()->wished && !mine()->name.empty() && !mine()->genre_name.empty(), "now at home there too: " + known(c, person));
        CHECK(scalar(c, "SELECT since FROM person_speciality WHERE person_id=" + n(person) + " AND place=2;") == now && scalar(c, "SELECT count(*) FROM person_speciality;") >= others - 1, "from today on");
        CHECK(ac::learn_from_film(c, movie, now, player, learned, &e) && mine() == learned.end(), "once: " + e);
        const std::vector<std::string> full = {away, far, genre == "musical" ? "science_fiction" : "musical"};
        CHECK(known_for(c, person, full) && ac::learn_from_film(c, movie, now, player, learned, &e) && mine() == learned.end() && scalar(c, "SELECT count(*) FROM person_speciality WHERE person_id=" + n(person) + ";") == 3, "nobody is at home everywhere: " + e);
        // Films that nobody liked teach nothing.
        const std::int64_t weak = scalar(c, pick("mc.person_id", "<60")), weak_movie = scalar(c, pick("max(m.id)", "<60"));
        if (weak > 0)
        {
            const std::string kind = text_scalar(c, pick("m.genre_code", "<60")), none = kind == "horror" ? "comedy" : "horror";
            CHECK(known_for(c, weak, {none}) && ac::learn_from_film(c, weak_movie, now, player, learned, &e) && known(c, weak).find(kind) == std::string::npos, "but films nobody liked teach nothing: " + known(c, weak) + " " + e);
        }
        return check_people(c, why);
    }

    // =====================================================================
    // PT-006
    // =====================================================================

    bool pt006_rivals(std::string& why)
    {
        ac::CareerService svc(fresh_dir("pt006"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 7U), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t start = state_of(svc).current_minute, player = player_of(svc);
        // The hundred people with the most good films: whoever of them learns something new, a letter says so.
        const std::string most = "SELECT p.id FROM person p JOIN movie_credit mc ON mc.person_id=p.id WHERE p.status='active' GROUP BY p.id ORDER BY count(*) DESC,p.id LIMIT 1 OFFSET ";
        for (int k = 0; k < 100; ++k) CHECK(wish(svc, scalar(c, most + n(k) + ";")).ok, "a wish");
        for (int year = 0; year < 3; ++year)
        {
            REQUIRE(advance_days(svc, 365, why));
            REQUIRE(check_people(c, why));
        }
        REQUIRE(check_names(c, why));
        const std::string rival = " FROM project_role r JOIN project p ON p.id=r.project_id WHERE p.lead_company_id<>" + n(player) + " AND p.origin='career' AND r.dropped_at IS NULL AND r.role_kind IN" + kActing;
        const std::int64_t parts_all = scalar(c, "SELECT count(*)" + rival + ";"), women = scalar(c, "SELECT count(*)" + rival + " AND r.part_gender='female';"), men = scalar(c, "SELECT count(*)" + rival + " AND r.part_gender='male';");
        CHECK(parts_all >= 60 && women * 100 / parts_all >= 30 && men * 100 / parts_all >= 30 && women + men >= parts_all * 95 / 100, "parts for women and for men: " + n(women) + " and " + n(men) + " of " + n(parts_all));
        CHECK(scalar(c, "SELECT count(*)" + rival + " AND r.part_gender IS NULL AND NOT EXISTS(SELECT 1 FROM project_character x WHERE x.project_role_id=r.id);") == 0, "every new character is somebody");
        CHECK(scalar(c, "SELECT count(*)" + rival + " AND NOT EXISTS(SELECT 1 FROM project_character x WHERE x.project_role_id=r.id) AND (r.character_name LIKE 'Aunt %' AND r.part_gender='male' OR r.character_name LIKE 'Uncle %' AND r.part_gender='female');") == 0, "aunts are women, uncles are men");
        CHECK(scalar(c, "SELECT count(*) FROM project_character x JOIN project_role r ON r.id=x.project_role_id JOIN story_character s ON s.id=x.character_id WHERE s.gender IS NOT NULL AND r.part_gender IS NOT NULL AND s.gender<>r.part_gender;") == 0, "a known character stays who it is");
        const std::int64_t made = scalar(c, "SELECT count(*) FROM project p WHERE p.lead_company_id<>" + n(player) + " AND p.origin='career' AND EXISTS(SELECT 1 FROM project_plan x WHERE x.project_id=p.id AND x.greenlit_at IS NOT NULL);"), begun = scalar(c, "SELECT count(*) FROM project p WHERE p.lead_company_id<>" + n(player) + " AND p.origin='career';");
        CHECK(made >= 12 && made * 100 / begun >= 60, "their films find a cast: " + n(made) + " of " + n(begun));
        // They like people who are at home in their film.
        const std::string team = "SELECT count(*) FROM talent_contract k JOIN project p ON p.id=k.project_id WHERE p.lead_company_id<>" + n(player) + " AND p.origin='career' AND k.status<>'terminated'";
        const std::int64_t signed_all = scalar(c, team + ";"), at_home = scalar(c, team + " AND EXISTS(SELECT 1 FROM person_speciality s WHERE s.person_id=k.person_id AND s.genre_code IN(p.genre_code,p.second_genre_code));");
        CHECK(signed_all >= 60 && at_home * 100 / signed_all >= 20 && at_home * 100 / signed_all <= 75, "many of their people are at home in their films: " + n(at_home) + " of " + n(signed_all));
        // Somebody has learned something, and always for good films.
        const std::int64_t learned = scalar(c, "SELECT count(*) FROM person_speciality WHERE place>1 AND since>" + n(start) + " AND EXISTS(SELECT 1 FROM person p WHERE p.id=person_id AND (p.debut_at IS NULL OR p.debut_at<" + n(start) + "));");
        const std::string lessons = " FROM person_speciality s JOIN talent_wish w ON w.person_id=s.person_id JOIN person p ON p.id=s.person_id JOIN genre g ON g.code=s.genre_code WHERE s.since>" + n(start);
        const std::int64_t wished = scalar(c, "SELECT count(*)" + lessons + ";"), dates = scalar(c, "SELECT count(DISTINCT s.since)" + lessons + ";"), letters = inbox_count(c, "wish.speciality");
        CHECK(learned > 0 && wished > 0 && letters == dates, "learned " + n(learned) + ", of the wishlist " + n(wished) + " on " + n(dates) + " days, letters " + n(letters));
        CHECK(scalar(c, "SELECT count(*)" + lessons + " AND NOT EXISTS(SELECT 1 FROM inbox_item i WHERE i.kind='wish.speciality' AND i.body LIKE '%several '||g.name||' films with '||p.name||',%');") == 0, "a letter names everybody and what they learned");
        CHECK(scalar(c, "SELECT count(*) FROM inbox_item WHERE kind='wish.speciality' AND title LIKE '%releases%';") == 0, "a letter about several people is not about releases");
        return true;
    }

    // =====================================================================
    // PT-007
    // =====================================================================

    bool pt007_series(std::string& why)
    {
        ac::CareerService svc(fresh_dir("pt007"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t series = found(svc, "Quiet Stars").entity_id, plan = plan_film(svc, series, "Quiet Stars", "original", 0, "drama").entity_id;
        CHECK(series > 0 && plan > 0, "a series");
        const ac::CommandResult begun = on_film(svc, ac::StudioAction::StartFilm, plan);
        CHECK(begun.ok, "its first film: " + begun.error);
        const std::int64_t film = scalar(c, "SELECT project_id FROM franchise_film WHERE id=" + n(plan) + ";"), first = role_of(c, film, "lead_actor", 1), second = role_of(c, film, "lead_actor", 2);
        const auto character = [&](std::int64_t role) { return scalar(c, "SELECT character_id FROM project_character WHERE project_role_id=" + n(role) + ";"); };
        const auto who = [&](std::int64_t id) { return text_scalar(c, "SELECT COALESCE(gender,'') FROM story_character WHERE id=" + n(id) + ";"); };
        CHECK(part_for(svc, first, "female").ok && name_part(svc, first, "Asha Devi").ok && who(character(first)) == "female", "a new character is whoever its part is for");
        const std::int64_t asha = character(first);
        CHECK(part_for(svc, first, "male").ok && who(asha) == "male" && part_for(svc, first, "").ok && who(asha).empty() && part_for(svc, first, "female").ok && who(asha) == "female", "and can be thought of anew");
        // Once somebody has been the character, it stays.
        const std::string hers = "SELECT %1 FROM movie_credit mc JOIN person p ON p.id=mc.person_id WHERE mc.role_kind='lead_actor' AND mc.billing_order=1 AND p.gender='female' ORDER BY mc.id LIMIT 1;";
        std::string movie = hers, actress = hers;
        movie.replace(movie.find("%1"), 2, "mc.movie_id");
        actress.replace(actress.find("%1"), 2, "mc.person_id");
        CHECK(c.execute(("INSERT INTO character_appearance(movie_id,character_id,person_id,role_kind,billing_order) VALUES(" + n(scalar(c, movie)) + "," + n(asha) + "," + n(scalar(c, actress)) + ",'lead_actor',1);").c_str()), "she was seen");
        CHECK(no(part_for(svc, first, "male"), "Asha Devi is a woman in this series") && no(part_for(svc, first, ""), "is a woman") && part_for(svc, first, "female").ok, "she stays a woman");
        // Another part becomes hers: only if whoever has it can be her.
        const std::int64_t man = one_of(svc, "male");
        CHECK(offer(svc, film, "lead_actor", 2, man).ok, "somebody for the second part");
        ac::StudioArgs move;
        move.role_id = second;
        move.character_id = asha;
        CHECK(no(studio(svc, ac::StudioAction::CastCharacter, move), "Asha Devi is a woman in this series, and this part is"), "not him");
        CHECK(studio(svc, ac::StudioAction::WithdrawOffer, [&] { ac::StudioArgs a; a.offer_id = scalar(c, "SELECT max(id) FROM talent_offer;"); return a; }()).ok, "the offer is withdrawn");
        CHECK(part_for(svc, second, "male").ok && studio(svc, ac::StudioAction::CastCharacter, move).ok && part_of(c, second) == "female" && character(first) < 0, "now the part is for a woman");
        CHECK(no(offer(svc, film, "lead_actor", 2, man), "written for a woman") && offer(svc, film, "lead_actor", 2, one_of(svc, "female")).ok, "and so is the offer");
        pc::QueryPage page = pc::query_page(c, request("franchise_characters", series));
        CHECK(page.ok && text_of(row_of(page, "id", asha), "gender") == "female", "on the page of the series: " + page.error);
        // The heroes of the world's older series are played by people who can be them.
        CHECK(scalar(c, "SELECT count(*) FROM story_character s JOIN character_appearance a ON a.character_id=s.id JOIN person p ON p.id=a.person_id WHERE s.id<>" + n(asha) + " AND (s.gender IS NULL OR s.gender<>p.gender);") == 0, "older heroes");
        const std::int64_t heroes = scalar(c, "SELECT max(id) FROM story_character;");
        std::int64_t looked = 0;
        for (std::int64_t id = 1; id <= heroes; ++id)
        {
            const std::string name = text_scalar(c, "SELECT s.name FROM story_character s JOIN franchise f ON f.id=s.franchise_id WHERE f.origin='generated_history' AND s.id=" + n(id) + ";");
            if (name.empty()) continue;
            const std::int64_t owner = scalar(c, "SELECT o.home_market_id FROM story_character s JOIN franchise f ON f.id=s.franchise_id JOIN company o ON o.id=f.owner_id WHERE s.id=" + n(id) + ";");
            const ac::Gender says = ac::name_gender(name, ac::name_style_of_market(c, owner));
            CHECK(says == ac::Gender::Any || who(id) == ac::gender_code(says), name + " is " + who(id));
            ++looked;
        }
        CHECK(looked > 0, "there are older series");
        return check_people(c, why);
    }

    // =====================================================================
    // PT-008
    // =====================================================================

    bool pt008_older_save(std::string& why)
    {
        const fs::path root = fresh_dir("pt008");
        std::string uuid, e;
        const std::string genders = "SELECT group_concat(id||gender,',' ORDER BY id) FROM person;", heroes = "SELECT group_concat(id||COALESCE(gender,'-'),',' ORDER BY id) FROM story_character;",
                          homes = "SELECT group_concat(person_id||genre_code||place,',' ORDER BY person_id,place) FROM person_speciality;";
        // A career on its first day gets exactly what a new one has.
        std::string g, h, s;
        std::uint64_t print = 0;
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
            uuid = svc.open_uuid();
            g = text_scalar(svc.writer(), genders);
            h = text_scalar(svc.writer(), heroes);
            s = text_scalar(svc.writer(), homes);
            print = fingerprint_of(svc);
        }
        const auto older = [&]() {
            SqliteConnection c;
            CHECK(c.open(plat::utf8_from_path(root / plat::path_from_utf8(uuid) / "career.sqlite3")), "open the file");
            REQUIRE(older_saves::remove_people_traits(c, &why));
            CHECK(scalar(c, "PRAGMA user_version;") == 26, "a file of schema 26");
            return true;
        };
        REQUIRE(older());
        {
            ac::CareerService svc(root);
            CHECK(svc.open_career(uuid, &e), "open the older save: " + e);
            SqliteConnection& c = svc.writer();
            CHECK(scalar(c, "PRAGMA user_version;") == 31 && scalar(c, "SELECT count(*) FROM rule_version WHERE id=39;") == 1, "upgraded to schema 27");
            CHECK(g.size() > 1'000U && text_scalar(c, genders) == g && text_scalar(c, heroes) == h && text_scalar(c, homes) == s, "the same people as in a new career");
            CHECK(older_saves::forget_test_terms(c) && fingerprint_of(svc) == print, "and the same world, but for the split of tickets that was a test then");
            const std::int64_t film = create_project(svc, "Old Friends", "drama", "low", why);
            REQUIRE(film != 0);
            REQUIRE(staff_small(svc, film, why));
            REQUIRE(advance_days(svc, 400, why));
            g = text_scalar(c, genders);
        }
        // One in the middle of everything: parts that nobody has are for anybody, and it goes on.
        REQUIRE(older());
        ac::CareerService svc(root);
        CHECK(svc.open_career(uuid, &e), "open it again: " + e);
        SqliteConnection& c = svc.writer();
        CHECK(text_scalar(c, genders) == g && scalar(c, "SELECT count(*) FROM project_role WHERE part_gender IS NOT NULL;") == 0, "nobody changes, and every part is open");
        REQUIRE(check_people(c, why));
        REQUIRE(advance_days(svc, 200, why));
        REQUIRE(check_people(c, why));
        svc.close_career();
        CHECK(svc.open_career(uuid, &e) && scalar(svc.writer(), "SELECT count(*) FROM rule_version WHERE id=39;") == 1, "and it opens again: " + e);
        return true;
    }

    // =====================================================================
    // PT-009
    // =====================================================================

    bool pt009_repeatable(std::string& why)
    {
        std::vector<std::uint64_t> prints;
        for (const std::int64_t step : {std::int64_t{90}, std::int64_t{7}})
        {
            ac::CareerService svc(fresh_dir("pt009_" + n(step)));
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 21U), why));
            SqliteConnection& c = svc.writer();
            ac::StudioArgs a;
            a.title = "Two Rivers";
            a.genre = "drama";
            a.second_genre = "romance";
            a.characters = {"Mira", "Tarun"};
            a.genders = {"female", "male"};
            const ac::CommandResult made = studio(svc, ac::StudioAction::CreateProject, a);
            CHECK(made.ok, "a film: " + made.error);
            ac::CareerCommand twice;
            twice.command_id = "part-once";
            twice.kind = ac::CommandKind::Studio;
            twice.studio_action = ac::StudioAction::SetPartGender;
            twice.studio.role_id = role_of(c, made.entity_id, "supporting_actor", 1);
            twice.studio.genders = {"female"};
            const ac::CommandResult first = svc.execute(twice), again = svc.execute(twice);
            CHECK(first.ok && !first.duplicate && again.ok && again.duplicate && again.result_json == first.result_json, "an order that arrives twice counts once: " + first.error);
            for (std::int64_t d = 0; d < 630; d += step) REQUIRE(advance_days(svc, std::min<std::int64_t>(step, 630 - d), why));
            const std::uint64_t print = fingerprint_of(svc);
            const std::string uuid = svc.open_uuid();
            std::string e;
            svc.close_career();
            CHECK(svc.open_career(uuid, &e) && fingerprint_of(svc) == print, "closed and opened, all is as it was: " + e);
            REQUIRE(check_people(svc.writer(), why));
            prints.push_back(print);
        }
        CHECK(prints[0] == prints[1], "it does not matter how one gets there");
        return true;
    }

    // =====================================================================
    // PT-010 .. PT-014: T7.16 what people earned, what an audition shows, and the place of a film
    // =====================================================================

    std::vector<std::string> split(const std::string& text, char at)
    {
        std::vector<std::string> out(1);
        for (const char x : text)
        {
            if (x == at) out.emplace_back();
            else out.back().push_back(x);
        }
        return out;
    }

    std::string home_money(SqliteConnection& c)
    {
        return text_scalar(c, "SELECT m.currency_code FROM career k JOIN company o ON o.id=k.player_company_id JOIN market m ON m.id=o.home_market_id WHERE k.id=1;");
    }

    /** What every career keeps to: earlier films by the table, later ones by what was really paid. */
    bool check_earnings(SqliteConnection& c, std::string& why)
    {
        const std::string home = home_money(c);
        CHECK(scalar(c, "SELECT count(*) FROM person_earning WHERE currency_code<>'" + home + "' OR rule_version_id<>41;") == 0, "in the money of the player's country");
        // Whoever was only ever paid in that money earned exactly what the bills and the shares say.
        const std::string foreign = "(SELECT k.person_id FROM talent_contract k WHERE k.currency_code<>'" + home + "')";
        const std::string paid = "COALESCE((SELECT sum(o.amount_minor) FROM payment_obligation o JOIN talent_contract k ON k.id=o.contract_id WHERE k.person_id=p.id AND o.status='paid'),0)"
                                 "+COALESCE((SELECT sum(s.paid_minor) FROM film_share s WHERE s.person_id=p.id),0)";
        CHECK(scalar(c, "SELECT count(*) FROM person p WHERE p.id NOT IN" + foreign + " AND COALESCE((SELECT e.earned_minor FROM person_earning e WHERE e.person_id=p.id),0)<>" + paid + ";") == 0, "every fee and every share counts once");
        CHECK(scalar(c, "SELECT count(*) FROM person p WHERE " + paid + ">0 AND NOT EXISTS(SELECT 1 FROM person_earning e WHERE e.person_id=p.id AND e.earned_minor>0);") == 0, "whoever was paid has earned something");
        std::map<std::int64_t, std::int64_t> before;
        std::int64_t rows = 0;
        const std::int64_t credits = scalar(c, "SELECT count(*) FROM run_collection x JOIN movie_credit mc ON mc.movie_id=x.movie_id WHERE x.run_id IS NULL;");
        for (const std::string& line : split(text_scalar(c, "SELECT group_concat(mc.person_id||':'||mc.role_kind||':'||mc.billing_order||':'||x.total_minor,';') FROM run_collection x JOIN movie_credit mc ON mc.movie_id=x.movie_id WHERE x.run_id IS NULL;"), ';'))
        {
            const std::vector<std::string> x = split(line, ':');
            std::int64_t part = 0;
            CHECK(x.size() == 4U && core::math::mul_div_floor(std::stoll(x[3]), ac::earlier_pay_bp(x[1], std::stoll(x[2])), 10'000, part), "a credit: " + line);
            before[std::stoll(x[0])] += part;
            ++rows;
        }
        CHECK(rows == credits && credits > 100, "credits from before: " + n(rows));
        std::int64_t sum = 0;
        for (const auto& [person, amount] : before)
        {
            sum += amount;
            CHECK(scalar(c, "SELECT COALESCE((SELECT before_minor FROM person_earning WHERE person_id=" + n(person) + "),0);") == amount, "earlier films of " + n(person));
        }
        CHECK(sum > 0 && scalar(c, "SELECT sum(before_minor) FROM person_earning;") == sum, "and nobody else has any");
        return true;
    }

    bool pt010_earnings(std::string& why)
    {
        for (const std::int64_t v : {std::int64_t{10'000'000}, std::int64_t{13'900'000}}) CHECK(ac::round_amount(v) == 10'000'000, "ten: " + n(ac::round_amount(v)));
        CHECK(ac::round_amount(14'000'000) == 20'000'000 && ac::round_amount(31'900'000) == 20'000'000 && ac::round_amount(32'000'000) == 50'000'000 && ac::round_amount(71'000'000) == 100'000'000 && ac::round_amount(7) == 5, "the nearest round amount");
        CHECK(ac::earlier_pay_bp("director", 1) > ac::earlier_pay_bp("lead_actor", 1) && ac::earlier_pay_bp("lead_actor", 1) > ac::earlier_pay_bp("lead_actor", 2) && ac::earlier_pay_bp("lead_actor", 2) > ac::earlier_pay_bp("supporting_actor", 1) &&
                  ac::earlier_pay_bp("editor", 1) > 0 && ac::earlier_pay_bp("nobody", 1) == 0, "what a job paid before");
        ac::CareerService svc(fresh_dir("pt010")), other(fresh_dir("pt010_twin"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "SELECT count(*) FROM person_earning WHERE earned_minor>0;") == 0, "nobody was paid before the first day");
        REQUIRE(check_earnings(c, why));
        std::string e;
        std::array<std::int64_t, 3> steps{};
        CHECK(ac::earning_steps(c, steps, &e) && steps[0] > 0 && steps[0] < steps[1] && steps[1] < steps[2], "three amounts: " + e);
        for (const std::int64_t s : steps) CHECK(ac::round_amount(s) == s, "a round one: " + n(s));
        // A film whose lead also gets a share of the first day: a fee when they sign, one when the film is ready, and the share.
        const std::int64_t film = create_project(svc, "Paper Lanterns", "drama", "low", why), player = player_of(svc);
        REQUIRE(film != 0);
        const std::int64_t director = able(svc, "director"), writer = able(svc, "writer", n(director)), lead = able(svc, "actor", n(director) + "," + n(writer));
        const auto earned = [&](std::int64_t person) { return scalar(c, "SELECT COALESCE((SELECT earned_minor FROM person_earning WHERE person_id=" + n(person) + "),0);"); };
        REQUIRE(staff_core(svc, film, director, writer, lead, why));
        REQUIRE(check_earnings(c, why));
        const std::int64_t signing = earned(lead), fee = scalar(c, "SELECT fee_minor FROM talent_contract WHERE project_id=" + n(film) + " AND person_id=" + n(lead) + ";");
        CHECK(signing > 0 && signing < fee, "the first part of a fee counts at once: " + n(signing) + " of " + n(fee));
        CHECK(c.execute(("INSERT INTO film_share(contract_id,project_id,person_id,company_id,share_bp,share_from,currency_code) SELECT id,project_id,person_id," + n(player) +
                         ",200,'first_day',currency_code FROM talent_contract WHERE project_id=" + n(film) + " AND person_id=" + n(lead) + ";").c_str()), "a share: " + c.last_error());
        REQUIRE(produce(svc, film, why));
        REQUIRE(check_earnings(c, why));
        const std::int64_t by_film = scalar(c, "SELECT sum(o.amount_minor) FROM payment_obligation o JOIN talent_contract k ON k.id=o.contract_id WHERE k.project_id=" + n(film) + " AND k.person_id=" + n(lead) + " AND o.status='paid';");
        CHECK(by_film == fee && earned(lead) >= fee && earned(director) > 0, "the whole fee once the film is made: " + n(by_film) + " of " + n(fee)); // they may have worked for others since
        REQUIRE(show(svc, film, 2U, why));
        REQUIRE(finish_run(svc, film, why));
        const std::int64_t share = scalar(c, "SELECT paid_minor FROM film_share WHERE project_id=" + n(film) + ";");
        const std::int64_t since = earned(lead);
        CHECK(share > 0 && since >= fee + share, "and the share: " + n(share));
        REQUIRE(check_earnings(c, why));
        // The profile, the list of people and the casting page say the same.
        const std::int64_t all = since + scalar(c, "SELECT before_minor FROM person_earning WHERE person_id=" + n(lead) + ";");
        const pc::QueryPage profile = pc::query_page(c, request("person_profile", lead));
        CHECK(profile.ok && int_of(profile.rows[0], "earned_minor") == all && int_of(profile.rows[0], "earned_since_minor") == since && text_of(profile.rows[0], "earned_currency") == home_money(c), "on their profile: " + profile.error);
        const pc::QueryPage people = pc::query_page(c, request("people"));
        CHECK(people.ok && int_of(row_of(people, "id", lead), "earned_minor") == all, "and in the list of people");
        // An older career counts it all again, and gets the same for everybody who was paid in one money.
        REQUIRE(twin(svc, g_test_dir / "pt010_twin", other, why));
        SqliteConnection& o = other.writer();
        const std::string sums = "SELECT group_concat(person_id||':'||before_minor||':'||earned_minor,',' ORDER BY person_id) FROM person_earning WHERE person_id NOT IN(SELECT person_id FROM talent_contract WHERE currency_code<>'" + home_money(c) + "');";
        const std::string kept = text_scalar(o, sums);
        const std::int64_t together = scalar(o, "SELECT sum(earned_minor) FROM person_earning;");
        CHECK(o.execute("DELETE FROM person_earning;") && o.execute("DELETE FROM rule_version WHERE id=41;") && ac::ensure_talent_earnings(o, &e), "counted again: " + e);
        CHECK(!kept.empty() && text_scalar(o, sums) == kept, "the same for each");
        const std::int64_t again = scalar(o, "SELECT sum(earned_minor) FROM person_earning;");
        CHECK(together > 0 && std::llabs(again - together) <= together / 100, "and nearly the same with other money: " + n(together) + " and " + n(again)); // a share is paid week by week, and counted at one rate
        CHECK(ac::ensure_talent_earnings(o, &e) && scalar(o, "SELECT sum(earned_minor) FROM person_earning;") == again, "only once");
        CHECK(player > 0 && scalar(c, "SELECT count(*) FROM pragma_foreign_key_check;") == 0, "foreign keys valid");
        return true;
    }

    bool pt011_filters(std::string& why)
    {
        ac::CareerService svc(fresh_dir("pt011"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t film = create_project(svc, "The Long Table", "drama", "low", why), player = player_of(svc);
        REQUIRE(film != 0);
        std::string e;
        std::array<std::int64_t, 3> steps{};
        CHECK(ac::earning_steps(c, steps, &e), "amounts: " + e);
        const auto many = [&](const pc::PageRequest& q, auto fits, const std::string& what) {
            const pc::QueryPage page = pc::query_page(c, q);
            CHECK(page.ok && page.total == static_cast<std::int64_t>(page.rows.size()), what + ": " + page.error);
            for (const pc::QueryRow& row : page.rows) CHECK(fits(row), what + ": " + text_of(row, "name") + ", " + n(int_of(row, "age")) + ", " + n(int_of(row, "earned_minor")));
            return true;
        };
        // Every span of ages, and every span of earnings, together hold everybody exactly once.
        const auto parts_of = [&](const std::vector<std::pair<std::int64_t, std::int64_t>>& spans, bool ages, std::int64_t& found) {
            found = 0;
            for (const auto& [from, to] : spans)
            {
                pc::PageRequest q = request("people", 0, 0, "actor");
                (ages ? q.from_age : q.least_earned_minor) = from;
                (ages ? q.to_age : q.most_earned_minor) = to;
                REQUIRE(many(q, [&, f = from, t = to](const pc::QueryRow& row) {
                    const std::int64_t v = int_of(row, ages ? "age" : "earned_minor");
                    return v >= f && (t == 0 || (ages ? v <= t : v < t));
                }, ages ? "ages" : "earnings"));
                found += pc::query_page(c, q).total;
            }
            return true;
        };
        const std::int64_t actors = pc::query_page(c, request("people", 0, 0, "actor")).total;
        std::int64_t found = 0;
        REQUIRE(parts_of({{0, 24}, {25, 34}, {35, 44}, {45, 59}, {60, 0}}, true, found));
        CHECK(found == actors && actors > 100, "all ages: " + n(found) + " of " + n(actors));
        REQUIRE(parts_of({{0, steps[0]}, {steps[0], steps[1]}, {steps[1], steps[2]}, {steps[2], 0}}, false, found));
        CHECK(found == actors, "all earnings: " + n(found) + " of " + n(actors));
        pc::PageRequest best = request("people");
        best.sort = "earned";
        best.ascending = false;
        const pc::QueryPage page = pc::query_page(c, best);
        CHECK(page.ok && page.rows.size() > 50U, "by earnings: " + page.error);
        for (std::size_t i = 1; i < page.rows.size(); ++i) CHECK(int_of(page.rows[i - 1], "earned_minor") >= int_of(page.rows[i], "earned_minor"), "the highest first");
        // The casting page filters and orders alike.
        ac::CastingSearch s;
        ac::CastingDesk desk;
        const std::int64_t now = state_of(svc).current_minute;
        s.role_id = role_of(c, film, "lead_actor", 1);
        s.count = 100;
        s.from_age = 35;
        s.to_age = 44;
        CHECK(ac::casting_desk(c, player, now, s, desk, &e) && desk.people.size() >= 5U, "from 35 to 44: " + e);
        for (const ac::Candidate& x : desk.people) CHECK(x.age >= 35 && x.age <= 44, x.name + " is " + n(x.age));
        s.from_age = s.to_age = 0;
        s.least_earned_minor = steps[0];
        s.most_earned_minor = steps[1];
        CHECK(ac::casting_desk(c, player, now, s, desk, &e) && !desk.people.empty(), "earned from " + n(steps[0]) + " to " + n(steps[1]) + ": " + e);
        for (const ac::Candidate& x : desk.people)
        {
            CHECK(x.earned_minor >= steps[0] && x.earned_minor < steps[1], x.name + " earned " + n(x.earned_minor));
            CHECK(x.earned_minor == scalar(c, "SELECT before_minor+earned_minor FROM person_earning WHERE person_id=" + n(x.person_id) + ";"), "what the career says");
        }
        s.least_earned_minor = s.most_earned_minor = 0;
        s.order = ac::CastingOrder::TopEarner;
        ac::CastingOrder parsed = ac::CastingOrder::BestFit;
        CHECK(ac::casting_desk(c, player, now, s, desk, &e) && desk.people.size() > 20U && ac::parse_casting_order(ac::casting_order_code(s.order), parsed) && parsed == s.order, "top earners: " + e);
        for (std::size_t i = 1; i < desk.people.size(); ++i) CHECK(desk.people[i - 1].earned_minor >= desk.people[i].earned_minor, "whoever earned the most comes first");
        // On the wishlist too.
        const std::int64_t rich = desk.people[0].person_id;
        CHECK(wish(svc, rich).ok, "a wish");
        std::vector<ac::Wish> list;
        CHECK(ac::wish_list(c, player, now, list, &e) && list.size() == 1U && list[0].earned_minor == desk.people[0].earned_minor, "the same amount there: " + e);
        return true;
    }

    bool pt012_auditions(std::string& why)
    {
        ac::CareerService svc(fresh_dir("pt012")), other(fresh_dir("pt012_twin"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t film = create_project(svc, "Glass Harbour", "drama", "low", why), player = player_of(svc);
        REQUIRE(film != 0);
        const std::int64_t lead = role_of(c, film, "lead_actor", 1), side = role_of(c, film, "supporting_actor", 1);
        // Somebody who acts well and does not fill the screen: worth more in a supporting part.
        const std::int64_t tried = one_of(svc, "female");
        CHECK(set_attr(c, tried, "craft", 7'000) && set_attr(c, tried, "screen_presence", 3'000) && known_for(c, tried, {"drama"}), "an actor");
        REQUIRE(twin(svc, g_test_dir / "pt012_twin", other, why));
        // The page says what an audition costs, and that only actors hold one.
        ac::CastingSearch s;
        ac::CastingDesk desk;
        std::string e;
        const std::int64_t now = state_of(svc).current_minute;
        s.role_id = role_of(c, film, "director", 1);
        CHECK(ac::casting_desk(c, player, now, s, desk, &e) && desk.audition_minor == 0, "a director does not audition: " + e);
        s.role_id = lead;
        CHECK(ac::casting_desk(c, player, now, s, desk, &e) && desk.audition_minor > 0, "a lead does: " + e);
        const auto audition = [&](ac::CareerService& where, std::int64_t role, std::int64_t person) {
            ac::StudioArgs a;
            a.role_id = role;
            a.person_id = person;
            return studio(where, ac::StudioAction::Audition, a);
        };
        CHECK(no(audition(svc, role_of(c, film, "director", 1), tried), "Only acting roles"), "not even when asked");
        CHECK(audition(svc, lead, tried).ok && audition(svc, side, tried).ok && no(audition(svc, lead, tried), "already auditioned"), "once for each part");
        const pc::QueryPage page = pc::query_page(c, request("auditions", film));
        CHECK(page.ok && page.rows.size() == 2U, "both are kept: " + page.error);
        std::map<std::string, pc::QueryRow> by;
        for (const pc::QueryRow& row : page.rows) by[text_of(row, "role_kind")] = row;
        const auto middle = [&](const std::string& kind) { return (int_of(by[kind], "estimate_low") + int_of(by[kind], "estimate_high")) / 2; };
        for (const auto& [kind, row] : by)
        {
            CHECK(int_of(row, "cost_minor") == desk.audition_minor && int_of(row, "saw_kind") == 10'000, "what it cost, and that they are at home in dramas");
            const std::int64_t acting = int_of(row, "saw_acting"), presence = int_of(row, "saw_presence");
            CHECK(acting > presence, kind + ": they act better than they shine: " + n(acting) + " and " + n(presence));
            const std::int64_t whole = kind == "lead_actor" ? (acting * ac::kLeadActingPct + presence * (100 - ac::kLeadActingPct)) / 100 : acting;
            CHECK(std::llabs(whole - middle(kind)) <= 2, kind + ": the parts agree with the whole: " + n(whole) + " and " + n(middle(kind)));
        }
        // What they can really do: at home they act a little better. The reading may be off by its noise.
        const std::int64_t acting = ac::craft_in_film(7'000, 10'000);
        CHECK(std::llabs(middle("supporting_actor") - acting) <= ac::kAuditionReadNoise + 2 && std::llabs(middle("lead_actor") - (acting * ac::kLeadActingPct + 3'000 * (100 - ac::kLeadActingPct)) / 100) <= ac::kAuditionReadNoise + 2, "what counts in the finished film");
        // The same order gives the same result, and the world goes on alike.
        CHECK(audition(other, lead, tried).ok && audition(other, side, tried).ok, "the same in another copy");
        const std::string seen = "SELECT group_concat(estimate_low||':'||estimate_high||':'||saw_acting||':'||saw_presence||':'||saw_kind,',' ORDER BY id) FROM audition;";
        CHECK(text_scalar(c, seen) == text_scalar(other.writer(), seen) && fingerprint_of(svc) == fingerprint_of(other), "the same result");
        CHECK(!c.execute("UPDATE audition SET saw_acting=10001;"), "never more than everything");
        return true;
    }

    bool pt013_older_terms(std::string& why)
    {
        const fs::path root = fresh_dir("pt013");
        std::string uuid, e, kept;
        std::int64_t film = 0, run = 0, first_terms = 0, collected = 0, spent = 0;
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
            uuid = svc.open_uuid();
            SqliteConnection& c = svc.writer();
            film = create_project(svc, "River of Glass", "drama", "low", why);
            REQUIRE(film != 0);
            const std::int64_t tried = one_of(svc, "male");
            ac::StudioArgs a;
            a.role_id = role_of(c, film, "supporting_actor", 1);
            a.person_id = tried;
            CHECK(studio(svc, ac::StudioAction::Audition, a).ok, "an audition");
            REQUIRE(staff_small(svc, film, why));
            REQUIRE(produce(svc, film, why));
            REQUIRE(show(svc, film, 2U, why));
            run = scalar(c, "SELECT id FROM release_run WHERE project_id=" + n(film) + " AND status<>'cancelled';");
            for (int d = 0; d < 80 && scalar(c, "SELECT count(*) FROM settlement s JOIN distribution_contract k ON k.id=s.contract_id WHERE k.run_id=" + n(run) + ";") < 2; d += 7) REQUIRE(advance_days(svc, 7, why));
            CHECK(text_scalar(c, "SELECT version||'/'||status FROM rule_version WHERE id=42;") == "fixed_45_5_50/approved" && scalar(c, "SELECT count(*) FROM rule_version WHERE id=16;") == 0, "a new career has only the approved split");
            CHECK(scalar(c, std::string(older_saves::kOtherSplits)) == 0 && scalar(c, "SELECT count(*) FROM distribution_terms WHERE test_only=1;") == 0, "and signs nothing else");
            CHECK(scalar(c, "SELECT count(*) FROM inbox_item WHERE body LIKE '%TEST%';") == 0, "no message speaks of a test");
            kept = text_scalar(c, "SELECT sum(before_minor)||':'||count(*) FROM person_earning WHERE before_minor>0;");
            first_terms = scalar(c, "SELECT count(*) FROM distribution_terms;");
            collected = scalar(c, "SELECT sum(gross_total_minor) FROM release_market WHERE run_id=" + n(run) + ";");
            spent = scalar(c, "SELECT sum(producer_minor) FROM settlement;");
        }
        {
            SqliteConnection c;
            CHECK(c.open(plat::utf8_from_path(root / plat::path_from_utf8(uuid) / "career.sqlite3")), "open the file");
            REQUIRE(older_saves::remove_earnings(c, &why));
            CHECK(scalar(c, "PRAGMA user_version;") == 29 && scalar(c, "SELECT count(*) FROM distribution_terms WHERE test_only=1;") == first_terms, "a file of schema 29");
            CHECK(c.execute("INSERT INTO inbox_item(company_id,kind,title,body,created_at,payload_version,payload_json) SELECT player_company_id,'release.completed','An old message','The run is over. Settlement terms were TEST-ONLY.',current_minute,1,'{}' FROM career;"), "a message of that time: " + c.last_error());
            CHECK(c.execute("INSERT INTO inbox_item(company_id,kind,title,body,created_at,payload_version,payload_json) SELECT player_company_id,'release.planned','Another','The film opens soon. Settlement terms are TEST-ONLY until the real policy is approved.',current_minute,1,'{}' FROM career;"), "another");
        }
        ac::CareerService svc(root);
        CHECK(svc.open_career(uuid, &e), "open the older save: " + e);
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "PRAGMA user_version;") == 31 && scalar(c, "SELECT count(*) FROM rule_version WHERE id IN(16,41,42);") == 3, "upgraded to schema 30, and the old rule is still known");
        CHECK(scalar(c, "SELECT count(*) FROM inbox_item WHERE body LIKE '%TEST%';") == 0 && text_scalar(c, "SELECT body FROM inbox_item WHERE title='An old message';") == "The run is over." &&
                  text_scalar(c, "SELECT body FROM inbox_item WHERE title='Another';") == "The film opens soon.", "messages no longer speak of a test: " + text_scalar(c, "SELECT body FROM inbox_item WHERE title='Another';"));
        CHECK(scalar(c, "SELECT count(*) FROM distribution_terms WHERE test_only=1;") == first_terms && scalar(c, std::string(older_saves::kOtherSplits)) == 0, "what was signed stays as it was signed, with the same shares");
        CHECK(text_scalar(c, "SELECT sum(before_minor)||':'||count(*) FROM person_earning WHERE before_minor>0;") == kept, "the same earlier films");
        REQUIRE(check_earnings(c, why));
        CHECK(scalar(c, "SELECT count(*) FROM audition WHERE saw_acting IS NULL AND saw_presence IS NULL AND saw_kind IS NULL AND estimate_high>0;") == 1, "an audition of that time has its estimate and no more");
        CHECK(scalar(c, "SELECT sum(gross_total_minor) FROM release_market WHERE run_id=" + n(run) + ";") == collected && scalar(c, "SELECT sum(producer_minor) FROM settlement;") == spent, "no money changed");
        // The run goes on under the old terms, and the next film signs the approved ones.
        REQUIRE(finish_run(svc, film, why));
        REQUIRE(advance_days(svc, 14, why));
        CHECK(scalar(c, "SELECT count(*) FROM settlement s JOIN distribution_contract k ON k.id=s.contract_id WHERE k.run_id=" + n(run) + " AND (abs(s.exhibitor_minor-s.net_minor*45/100)>1 OR abs(s.distributor_minor-s.net_minor*5/100)>1);") == 0, "45, 5 and the rest");
        REQUIRE(advance_days(svc, 200, why));
        CHECK(scalar(c, "SELECT count(*) FROM distribution_terms WHERE rule_version_id=42 AND test_only=0;") > 0 && scalar(c, std::string(older_saves::kOtherSplits)) == 0, "later films sign the approved split");
        REQUIRE(check_earnings(c, why));
        return true;
    }

    bool pt014_place(std::string& why)
    {
        ac::CareerService svc(fresh_dir("pt014"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t film = create_project(svc, "Seven Doors", "drama", "low", why), player = player_of(svc);
        REQUIRE(film != 0);
        REQUIRE(staff_small(svc, film, why));
        REQUIRE(produce(svc, film, why));
        const std::int64_t mine = movie_of(c, film);
        pc::QueryPage own = pc::query_page(c, request("movie_profile", mine));
        CHECK(own.ok && int_of(own.rows[0], "project_id") == film && int_of(own.rows[0], "greenlit_at") > 0 && int_of(own.rows[0], "finished_at") > int_of(own.rows[0], "greenlit_at") &&
                  int_of(own.rows[0], "finished_at") <= state_of(svc).current_minute, "the days of one's own film: " + own.error);
        pc::QueryPage place = pc::query_page(c, request("movie_standing", mine));
        CHECK(place.ok && place.rows.size() == 1U && int_of(place.rows[0], "counted") == 0, "it has no place before anybody saw it: " + place.error);
        REQUIRE(show(svc, film, 3U, why));
        REQUIRE(finish_run(svc, film, why));
        // Every film's place, counted here one by one.
        struct Film
        {
            std::int64_t id = 0, total = 0, studio = 0, year = 0;
            std::string genre;
        };
        std::vector<Film> films;
        for (const std::string& id : split(text_scalar(c, "SELECT group_concat(id) FROM (SELECT DISTINCT movie_id AS id FROM run_collection UNION SELECT movie_id FROM release_run WHERE status='playing');"), ','))
        {
            const pc::QueryPage p = pc::query_page(c, request("movie_profile", std::stoll(id)));
            CHECK(p.ok && p.rows.size() == 1U, "profile of " + id + ": " + p.error);
            const std::int64_t opened = scalar(c, "SELECT COALESCE((SELECT release_at FROM release_run WHERE movie_id=" + id + " AND kind='original' AND status<>'cancelled'),(SELECT min(released_at) FROM historical_release WHERE movie_id=" + id + "));");
            films.push_back(Film{std::stoll(id), int_of(p.rows[0], "total_minor"), int_of(p.rows[0], "studio_id"), cal::date_from_minute(opened).year, text_of(p.rows[0], "genre")});
            const bool old = scalar(c, "SELECT count(*) FROM historical_release WHERE movie_id=" + id + ";") > 0;
            CHECK(is_null(p.rows[0], "finished_at") == old, "when a film from before was finished is not known");
            CHECK(is_null(p.rows[0], "project_id") == (films.back().studio != player), "only one's own films lead to their finances");
        }
        CHECK(films.size() > 50U, "films: " + n(static_cast<std::int64_t>(films.size())));
        for (std::size_t i = 0; i < films.size(); i += (films[i].id == mine ? 1 : films.size() / 40 + 1))
        {
            const Film& f = films[i];
            std::array<std::int64_t, 8> want{1, 0, 1, 0, 1, 0, 1, 0};
            for (const Film& x : films)
            {
                const std::array<bool, 4> among{true, x.year == f.year, x.genre == f.genre, x.studio == f.studio};
                for (std::size_t k = 0; k < among.size(); ++k)
                {
                    if (!among[k]) continue;
                    ++want[k * 2 + 1];
                    if (x.total > f.total) ++want[k * 2];
                }
            }
            place = pc::query_page(c, request("movie_standing", f.id));
            CHECK(place.ok && place.rows.size() == 1U, "place of " + n(f.id) + ": " + place.error);
            const char* names[] = {"ever_place", "ever_films", "year_place", "year_films", "kind_place", "kind_films", "studio_place", "studio_films"};
            for (std::size_t k = 0; k < want.size(); ++k) CHECK(int_of(place.rows[0], names[k]) == want[k], std::string(names[k]) + " of " + n(f.id) + " is " + n(int_of(place.rows[0], names[k])) + ", not " + n(want[k]));
        }
        place = pc::query_page(c, request("movie_standing", mine));
        CHECK(int_of(place.rows[0], "counted") == 1 && int_of(place.rows[0], "studio_films") == 1 && int_of(place.rows[0], "studio_place") == 1, "one's first film is one's best");
        CHECK(!pc::query_page(c, request("movie_standing")).ok, "of one film only");
        return true;
    }

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)(std::string&);
    };

    const TestCase kTests[] = {
        {"PT-001", "names say who somebody is, ideas for characters, and what being at home is worth", pt001_names},
        {"PT-002", "everybody in a new world is somebody, and at home somewhere", pt002_new_world},
        {"PT-003", "parts for women, for men and for anybody", pt003_parts},
        {"PT-004", "people work a little better in films of their kind", pt004_at_home},
        {"PT-005", "good films of a kind make somebody at home in it", pt005_learning},
        {"PT-006", "rival studios follow the same rules, and people learn", pt006_rivals},
        {"PT-007", "the characters of a series stay who they are", pt007_series},
        {"PT-008", "a schema 26 save upgrades to the same people", pt008_older_save},
        {"PT-009", "the same orders give the same world", pt009_repeatable},
        {"PT-010", "what people earned: earlier films, every fee and every share", pt010_earnings},
        {"PT-011", "people by age and by what they earned", pt011_filters},
        {"PT-012", "an audition says how well somebody fits, and what was seen", pt012_auditions},
        {"PT-013", "a schema 29 save: the split of tickets is approved, nothing signed changes", pt013_older_terms},
        {"PT-014", "the place of a film among all, of its year, its kind and its studio", pt014_place},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_people_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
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
    std::printf("\n%d/%d people tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
