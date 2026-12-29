// T7.10 the wishlist, total collections, mixed genres in franchises and phases that are announced (WP-001 ..).
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally ids (WP-001,WP-004) as argv[2].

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
#include "../../src/application/career/talent_wishes.h"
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
    std::int64_t able(ac::CareerService& svc, const std::string& profession, const std::string& not_in = "0", std::int64_t role = 0)
    {
        // A part of a series can be written for a woman or for a man (T7.11).
        return scalar(svc.writer(), "SELECT p.id FROM person p JOIN person_profession f ON f.person_id=p.id AND f.profession='" + profession + "' WHERE p.status='active' AND p.stops_at IS NULL "
                                    "AND NOT EXISTS(SELECT 1 FROM talent_contract k WHERE k.person_id=p.id AND k.status='active') AND NOT EXISTS(SELECT 1 FROM talent_offer o WHERE o.person_id=p.id AND o.status='pending') "
                                    "AND p.id NOT IN(" + not_in + ") AND NOT EXISTS(SELECT 1 FROM project_role r WHERE r.id=" + n(role) + " AND r.part_gender<>p.gender) "
                                    "ORDER BY (SELECT max(x.rating) FROM person_popularity x WHERE x.person_id=p.id),p.id LIMIT 1;");
    }

    /** Signs a director, a writer and a lead: three different people whom a small studio can pay. */
    bool staff_small(ac::CareerService& svc, std::int64_t film, std::string& why)
    {
        const std::int64_t director = able(svc, "director"), writer = able(svc, "writer", n(director)), lead = able(svc, "actor", n(director) + "," + n(writer), role_of(svc.writer(), film, "lead_actor", 1));
        return staff_core(svc, film, director, writer, lead, why);
    }

    // =====================================================================
    // WP-001
    // =====================================================================

    bool wp001_quarters(std::string& why)
    {
        const auto day = [](int y, unsigned m, unsigned d) { return cal::minute_from_date(cal::CivilDate{y, m, d}); };
        CHECK(ac::quarter_of(day(2029, 5U, 17U) + 700) == day(2029, 4U, 1U) && ac::quarter_of(day(2029, 1U, 1U)) == day(2029, 1U, 1U) && ac::quarter_of(day(2028, 12U, 31U)) == day(2028, 10U, 1U), "the first day of a quarter");
        CHECK(ac::next_quarter(day(2028, 11U, 3U)) == day(2029, 1U, 1U) && ac::next_quarter(day(2029, 1U, 1U)) == day(2029, 4U, 1U), "and of the next one");
        CHECK(ac::quarter_text(day(2029, 4U, 1U)) == "April to June 2029" && ac::quarter_text(day(2030, 12U, 1U)) == "October to December 2030", "in words: " + ac::quarter_text(day(2029, 4U, 1U)));
        CHECK(ac::kPhaseHopes < ac::kPlannedHopes && ac::kPhaseLateHopes > ac::kPhaseHopes + ac::kPlannedHopes - 1, "a promise that is broken costs more than it gave");
        // Orders that differ only in what is new are different orders; older ones keep their form.
        ac::StudioArgs a, b;
        a.franchise_id = b.franchise_id = 3;
        CHECK(ac::studio_action_canonical(ac::StudioAction::AnnouncePhase, a) == ac::studio_action_canonical(ac::StudioAction::AnnouncePhase, b), "the same order");
        a = b = ac::StudioArgs{};
        a.phase_id = 1;
        b.phase_id = 2;
        CHECK(ac::studio_action_canonical(ac::StudioAction::AnnouncePhase, a) != ac::studio_action_canonical(ac::StudioAction::AnnouncePhase, b), "another phase is another order");
        b = a;
        b.assignments = {{4, 5}};
        CHECK(ac::studio_action_canonical(ac::StudioAction::AnnouncePhase, a) != ac::studio_action_canonical(ac::StudioAction::AnnouncePhase, b), "so are other films");
        for (const char* name : {"add_wish", "remove_wish", "change_plan", "announce_phase"})
        {
            ac::StudioAction action{};
            CHECK(ac::parse_studio_action(name, action) && std::string(ac::studio_action_name(action)) == name, std::string("known by name: ") + name);
        }
        return true;
    }

    // =====================================================================
    // WP-002
    // =====================================================================

    bool wp002_wishlist(std::string& why)
    {
        ac::CareerService svc(fresh_dir("wp002")), other(fresh_dir("wp002_twin"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
        SqliteConnection& c = svc.writer();
        CHECK(pc::latest_career_schema_version() == 30 && scalar(c, "PRAGMA user_version;") == 30 && scalar(c, "SELECT count(*) FROM rule_version WHERE id=38 AND status='provisional';") == 1, "migration 026 is the latest");
        const std::int64_t film = create_project(svc, "Paper Moon Hotel", "drama", "mid", why), player = player_of(svc), home = home_market(svc);
        REQUIRE(film != 0);
        REQUIRE(twin(svc, g_test_dir / "wp002_twin", other, why));
        std::string e;
        const std::int64_t actor = star(svc, "actor", 0, 7'500, 0), director = free_person(c, "director"), composer = free_person(c, "composer");
        CHECK(actor > 0 && director > 0 && composer > 0 && wish(svc, actor).ok && wish(svc, director).ok && wish(svc, composer).ok, "three people");
        CHECK(no(wish(svc, actor), "already") && no(wish(svc, 99'999'999), "not found") && no(wish(svc, free_person(c, "writer"), false), "not on your wishlist"), "nobody twice, nobody unknown");
        std::vector<ac::Wish> list;
        const auto of = [&](std::int64_t person) {
            for (const ac::Wish& w : list) if (w.person_id == person) return w;
            return ac::Wish{};
        };
        CHECK(ac::wish_list(c, player, state_of(svc).current_minute, list, &e) && list.size() == 3U, "the list: " + e);
        CHECK(of(actor).fame == 7'500 && of(actor).fame_then == 7'500 && of(actor).asks_minor == quote(svc, actor, player, "lead_actor") && of(actor).busy_until == 0 && !of(actor).retired && of(director).professions.find("director") != std::string::npos,
              "what everybody may know: " + n(of(actor).fame) + " " + n(of(actor).fame_then) + " asks " + n(of(actor).asks_minor) + " of " + n(quote(svc, actor, player, "lead_actor")) + ", " + of(actor).professions + ", " + of(director).professions);
        CHECK(set_fame(c, actor, home, 8'200) && ac::wish_list(c, player, state_of(svc).current_minute, list, &e) && of(actor).fame == 8'200 && of(actor).fame_then == 7'500, "how their fame has changed since");
        // The parts they could be asked for are those an offer goes through for.
        std::vector<ac::WishPart> parts_now;
        CHECK(ac::wish_parts(c, player, state_of(svc).current_minute, actor, parts_now, &e) && parts_now.size() >= 2U && static_cast<std::int64_t>(parts_now.size()) == of(actor).parts, "parts for an actor: " + n(static_cast<std::int64_t>(parts_now.size())) + " " + e);
        for (const ac::WishPart& p : parts_now) CHECK((p.role_kind == "lead_actor" || p.role_kind == "supporting_actor") && p.project_id == film && p.problem.empty() && p.from > 0 && p.until > p.from && p.asks_minor == quote(svc, actor, player, p.role_kind) && p.number <= p.of_kind, "of this film: " + p.role_kind + " " + p.problem);
        ac::StudioArgs o;
        o.role_id = parts_now.front().role_id;
        o.person_id = actor;
        o.amount_minor = parts_now.front().asks_minor * 2;
        CHECK(studio(svc, ac::StudioAction::MakeOffer, o).ok, "an offer goes through");
        CHECK(ac::wish_parts(c, player, state_of(svc).current_minute, actor, parts_now, &e) && !parts_now.empty() && parts_now.front().problem.find("Already part") != std::string::npos, "nobody plays two parts: " + e);
        o.role_id = role_of(c, film, "lead_actor", 2) > 0 ? role_of(c, film, "lead_actor", 2) : role_of(c, film, "supporting_actor", 1);
        CHECK(!studio(svc, ac::StudioAction::MakeOffer, o).ok, "and an offer says the same");
        // The casting desk shows the wishlist, also those who cannot come.
        ac::CastingSearch search;
        ac::CastingDesk desk;
        search.role_id = role_of(c, film, "director", 1);
        search.only_wished = true;
        CHECK(ac::casting_desk(c, player, state_of(svc).current_minute, search, desk, &e) && desk.people.size() == 1U && desk.people[0].person_id == director && desk.people[0].wished && !desk.people[0].share_likely, "the wishlist when casting: " + e);
        search.only_wished = false;
        search.name = text_scalar(c, "SELECT name FROM person WHERE id=" + n(director) + ";");
        CHECK(ac::casting_desk(c, player, state_of(svc).current_minute, search, desk, &e) && !desk.people.empty() && desk.people[0].wished && desk.people[0].score == of(director).score, "and a mark in the list of everybody, with the same score: " + e);
        // Busy, free again: one letter.
        REQUIRE(advance_days(svc, 8, why));
        CHECK(scalar(c, "SELECT count(*) FROM talent_contract WHERE project_id=" + n(film) + " AND person_id=" + n(actor) + ";") == 1, "signed");
        CHECK(ac::wish_list(c, player, state_of(svc).current_minute, list, &e) && of(actor).busy_until > state_of(svc).current_minute && scalar(c, "SELECT busy FROM talent_wish WHERE person_id=" + n(actor) + ";") == 1, "busy now");
        CHECK(inbox_count(c, "wish.free") == 0 && studio(svc, ac::StudioAction::CancelProject, project_args(film)).ok, "the film is cancelled");
        REQUIRE(advance_days(svc, 3, why));
        CHECK(inbox_count(c, "wish.free") == 1 && scalar(c, "SELECT busy FROM talent_wish WHERE person_id=" + n(actor) + ";") == 0, "one letter: free again");
        // Somebody says goodbye: one letter, and later no part.
        const std::int64_t last = cal::start_of_day(state_of(svc).current_minute) + 20 * kDay;
        CHECK(c.execute(("UPDATE person SET stops_at=" + n(last) + " WHERE id=" + n(director) + ";").c_str()), "a last day");
        REQUIRE(advance_days(svc, 4, why));
        CHECK(inbox_count(c, "wish.leaving") == 1, "a letter in time");
        const std::int64_t next = create_project(svc, "One More", "drama", "low", why);
        REQUIRE(next != 0);
        CHECK(ac::wish_parts(c, player, state_of(svc).current_minute, director, parts_now, &e) && !parts_now.empty() && parts_now.front().problem.empty(), "until then one more film: " + e);
        CHECK(ac::wish_parts(c, player, last, director, parts_now, &e) && !parts_now.empty() && !parts_now.front().problem.empty(), "from that day on none: " + e);
        REQUIRE(advance_days(svc, 25, why));
        CHECK(inbox_count(c, "wish.leaving") == 1, "and no second letter");
        pc::QueryPage page = pc::query_page(c, request("person_profile", actor));
        CHECK(page.ok && page.rows.size() == 1U && int_of(page.rows[0], "wished") == 1, "their page: " + page.error);
        pc::PageRequest all = request("people");
        all.text = text_scalar(c, "SELECT name FROM person WHERE id=" + n(composer) + ";");
        page = pc::query_page(c, all);
        CHECK(page.ok && int_of(row_of(page, "id", composer), "wished") == 1, "the list of everybody: " + page.error);
        CHECK(wish(svc, composer, false).ok && scalar(c, "SELECT count(*) FROM talent_wish;") == 2, "taken off");
        for (int k = 0; scalar(c, "SELECT count(*) FROM talent_wish;") < ac::kMostWishes; ++k)
        {
            const std::int64_t who = scalar(c, "SELECT p.id FROM person p WHERE p.status='active' AND NOT EXISTS(SELECT 1 FROM talent_wish w WHERE w.person_id=p.id) ORDER BY p.id LIMIT 1;");
            CHECK(wish(svc, who).ok, "up to a hundred");
        }
        CHECK(no(wish(svc, composer), "100 people"), "and no more");
        // A wishlist changes nothing in the world.
        const std::int64_t someone = free_person(other.writer(), "actor");
        ac::CareerService plain(fresh_dir("wp002_plain"));
        REQUIRE(twin(other, g_test_dir / "wp002_plain", plain, why));
        CHECK(wish(other, someone).ok, "one of two equal worlds has a wish");
        REQUIRE(advance_days(other, 60, why) && advance_days(plain, 60, why));
        for (const char* what : {"SELECT count(*) FROM project;", "SELECT count(*) FROM talent_contract;", "SELECT COALESCE(sum(debit_minor),0) FROM journal_line;", "SELECT COALESCE(sum(rating),0) FROM person_popularity;"})
        {
            CHECK(scalar(other.writer(), what) == scalar(plain.writer(), what), std::string("nobody notices: ") + what);
        }
        return true;
    }

    // =====================================================================
    // WP-003
    // =====================================================================

    bool wp003_totals(std::string& why)
    {
        ac::CareerService svc(fresh_dir("wp003"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
        SqliteConnection& c = svc.writer();
        REQUIRE(check_totals(c, why));
        CHECK(scalar(c, "SELECT count(*) FROM run_collection WHERE run_id IS NULL AND total_minor>0 AND dollar_cents>0;") > 100, "films from before the career have a total");
        const std::int64_t film = create_project(svc, "Salt Road", "drama", "mid", why), home = home_market(svc);
        REQUIRE(film != 0);
        REQUIRE(staff_small(svc, film, why));
        REQUIRE(produce(svc, film, why));
        const std::int64_t movie = movie_of(c, film);
        CHECK(force_quality(c, film, 8'000), "a good film");
        REQUIRE(show(svc, film, 5, why));
        const std::int64_t run = scalar(c, "SELECT id FROM release_run WHERE project_id=" + n(film) + ";");
        for (const std::int64_t m : release_markets(svc)) CHECK(force_audience(c, film, m, 5'000, 6'000, state_of(svc).current_minute + 1), "audience");
        const auto figure = [&](const char* kind, std::int64_t entity, const char* key, std::int64_t id, const char* column) {
            pc::PageRequest q = request(kind, entity);
            const pc::QueryPage page = pc::query_page(c, q);
            if (!page.ok) std::printf("       %s: %s\n", kind, page.error.c_str());
            return int_of(row_of(page, key, id), column);
        };
        // The sum over the countries, by the rates of today, as the rules convert money everywhere else.
        const auto by_hand = [&](std::int64_t& total, std::int64_t& at_home) {
            total = at_home = 0;
            ac::MoneyByMarket money;
            if (!ac::load_market_money(c, money, nullptr)) return false;
            for (const std::int64_t m : release_markets(svc))
            {
                const std::int64_t gross = scalar(c, "SELECT COALESCE((SELECT gross_total_minor FROM release_market WHERE run_id=" + n(run) + " AND market_id=" + n(m) + "),0);");
                const std::int64_t worth = ac::quote_between(money.at(m), money.at(home))(gross);
                total += worth;
                if (m == home) at_home = worth;
            }
            return true;
        };
        REQUIRE(advance_to(svc, scalar(c, "SELECT release_at FROM release_run WHERE id=" + n(run) + ";") + 12 * kDay, why));
        std::int64_t total = 0, at_home = 0;
        CHECK(by_hand(total, at_home) && total > at_home && at_home > 0, "sold at home and abroad");
        const std::int64_t live = figure("movie_profile", movie, "id", movie, "total_minor");
        CHECK(std::llabs(live - total) <= total / 100'000 + 10, "while it runs, at the rates of today: " + n(live) + " and " + n(total));
        CHECK(std::llabs(figure("movie_profile", movie, "id", movie, "total_home_minor") - at_home) <= 10, "and how much of it at home");
        for (const auto& [kind, key, id, column] : {std::tuple<const char*, const char*, std::int64_t, const char*>{"collections", "movie_id", movie, "total_minor"}, {"releases", "id", run, "total_minor"}})
        {
            CHECK(figure(kind, 0, key, id, column) == live, std::string("the same on every page: ") + kind + " " + n(figure(kind, 0, key, id, column)));
        }
        pc::PageRequest mine = request("collections", 0, 0, "mine");
        pc::QueryPage page = pc::query_page(c, mine);
        CHECK(page.ok && page.rows.size() == 1U && int_of(page.rows[0], "is_mine") == 1 && int_of(page.rows[0], "playing") == 1 && int_of(page.rows[0], "countries") >= 2, "the studio's own: " + page.error);
        for (const char* role : {"", "playing", "year"})
        {
            page = pc::query_page(c, request("collections", 0, 0, role));
            CHECK(page.ok && !page.rows.empty(), std::string("films ") + role + ": " + page.error);
            for (std::size_t i = 1; i < page.rows.size(); ++i) CHECK(int_of(page.rows[i - 1], "total_minor") >= int_of(page.rows[i], "total_minor"), "the largest first");
        }
        REQUIRE(finish_run(svc, film, why));
        const std::int64_t done = scalar(c, "SELECT total_minor FROM run_collection WHERE run_id=" + n(run) + ";"), cents = scalar(c, "SELECT dollar_cents FROM run_collection WHERE run_id=" + n(run) + ";");
        CHECK(done > live && cents > 0 && figure("movie_profile", movie, "id", movie, "total_minor") == done && figure("movies", 0, "id", movie, "total_cents") == cents, "over: counted once and for all: " + n(done));
        CHECK(text_scalar(c, "SELECT body FROM inbox_item WHERE kind='release.completed' ORDER BY id DESC LIMIT 1;").find("total collection") != std::string::npos, "the letter names it");
        CHECK(!c.execute(("UPDATE run_collection SET total_minor=1 WHERE run_id=" + n(run) + ";").c_str()) && !c.execute(("DELETE FROM run_collection WHERE run_id=" + n(run) + ";").c_str()), "nobody can change it");
        CHECK(ac::record_collection(c, run, state_of(svc).current_minute, nullptr) && scalar(c, "SELECT count(*) FROM run_collection WHERE run_id=" + n(run) + ";") == 1, "nor count it twice");
        REQUIRE(advance_days(svc, 200, why));
        CHECK(scalar(c, "SELECT count(DISTINCT at_minute) FROM exchange_rate;") > 3 && figure("movie_profile", movie, "id", movie, "total_minor") == done, "rates move, the total stays");
        CHECK(figure("library", 0, "movie_id", movie, "total_minor") == done, "in the back catalogue too");
        // A franchise adds up its films.
        const ac::CommandResult f = found(svc, "The Salt Books", movie);
        CHECK(f.ok && figure("franchises", 0, "id", f.entity_id, "total_minor") == done && figure("franchise_films", f.entity_id, "movie_id", movie, "total_minor") == done, "its franchise: " + f.error);
        CHECK(figure("company_profile", player_of(svc), "id", player_of(svc), "total_minor") == done, "and its studio");
        page = pc::query_page(c, request("movie_lifetime", movie));
        std::int64_t worth = 0;
        for (const pc::QueryRow& row : page.rows) worth += int_of(row, "worth_minor");
        CHECK(page.ok && worth > done / 2 && worth < done * 2, "country by country, by the rates of today: " + n(worth) + " " + page.error);
        CHECK(pc::query_page(c, request("release_markets", run)).ok && pc::query_page(c, request("filmography", scalar(c, "SELECT person_id FROM movie_credit WHERE movie_id=" + n(movie) + " LIMIT 1;"))).ok, "the other pages");
        return check_totals(c, why);
    }

    // =====================================================================
    // WP-004
    // =====================================================================

    /** A franchise around a finished film that audiences know, and a phase in it. */
    struct Series
    {
        std::int64_t franchise = 0, phase = 0, first = 0, movie = 0;
    };
    bool make_series(ac::CareerService& svc, Series& s, std::string& why)
    {
        SqliteConnection& c = svc.writer();
        const std::int64_t film = create_project(svc, "Copper Comet", "adventure", "low", why);
        REQUIRE(film != 0);
        REQUIRE(staff_small(svc, film, why));
        REQUIRE(produce(svc, film, why));
        CHECK(force_quality(c, film, 8'000), "a good film");
        REQUIRE(show(svc, film, 2, why) && finish_run(svc, film, why));
        s.movie = movie_of(c, film);
        ac::CommandResult r = found(svc, "Comet Cycle", s.movie);
        CHECK(r.ok, "found: " + r.error);
        s.franchise = r.entity_id;
        s.first = scalar(c, "SELECT id FROM franchise_film WHERE franchise_id=" + n(s.franchise) + ";");
        r = add_phase(svc, s.franchise, "The Long Winter");
        CHECK(r.ok, "a phase: " + r.error);
        s.phase = r.entity_id;
        return true;
    }

    bool wp004_announcing(std::string& why)
    {
        ac::CareerService svc(fresh_dir("wp004"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
        SqliteConnection& c = svc.writer();
        Series s;
        REQUIRE(make_series(svc, s, why));
        // Two genres for a film of a series.
        const ac::CommandResult one = plan_film(svc, s.franchise, "Comet Fall", "sequel", s.phase, "adventure", "comedy"), two = plan_film(svc, s.franchise, "Comet Night", "sequel", s.phase), three = plan_film(svc, s.franchise, "Before the Comet", "prequel", 0, "horror", "", s.first);
        CHECK(one.ok && two.ok && three.ok, "three plans: " + one.error + two.error + three.error);
        CHECK(text_scalar(c, "SELECT genre_code||'+'||second_genre_code FROM franchise_film WHERE id=" + n(two.entity_id) + ";") == "adventure+comedy", "a film keeps the mix of the one it follows");
        CHECK(no(plan_film(svc, s.franchise, "Twice", "sequel", 0, "drama", "drama"), "two different") && no(plan_film(svc, s.franchise, "Nothing", "sequel", 0, "drama", "nothing"), "Unknown genre"), "two genres that exist");
        CHECK(no(change_plan(svc, two.entity_id, "Comet Night", "drama", "drama", s.phase), "two different") && no(change_plan(svc, two.entity_id, " ", "", "", s.phase), "title") && no(change_plan(svc, two.entity_id, "X", "", "", 999'999), "another franchise"), "sensible changes");
        CHECK(change_plan(svc, two.entity_id, "Comet Dark", "science_fiction", "horror", s.phase).ok && text_scalar(c, "SELECT title||genre_code||second_genre_code FROM franchise_film WHERE id=" + n(two.entity_id) + ";") == "Comet Darkscience_fictionhorror", "a plan can change");
        CHECK(change_plan(svc, two.entity_id, "Comet Dark", "science_fiction", "", 0).ok && scalar(c, "SELECT phase_id IS NULL AND second_genre_code IS NULL FROM franchise_film WHERE id=" + n(two.entity_id) + ";") == 1, "to one genre and no phase");
        CHECK(change_plan(svc, two.entity_id, "Comet Dark", "", "", s.phase).ok && text_scalar(c, "SELECT genre_code FROM franchise_film WHERE id=" + n(two.entity_id) + ";") == "science_fiction", "without naming a genre it stays");

        // What can be promised.
        std::string e;
        std::vector<ac::PhaseFilm> choices;
        const std::int64_t now = state_of(svc).current_minute;
        CHECK(ac::phase_choices(c, player_of(svc), now, s.phase, choices, &e) && choices.size() == 3U, "the films to choose from: " + e);
        Films films;
        std::int64_t before = 0;
        for (const ac::PhaseFilm& f : choices)
        {
            CHECK(f.problem.empty() && f.state == "planned" && f.planned_for >= f.soonest && ac::quarter_of(f.planned_for) == f.planned_for && f.planned_for > before && f.in_phase == (f.film_id != three.entity_id), "a quarter for each: " + f.title);
            before = f.planned_for;
            if (f.in_phase) films.emplace_back(f.film_id, f.planned_for);
        }
        const std::int64_t soon = ac::quarter_of(now + ac::kPhaseSoonestDays * kDay), late = ac::quarter_of(now + 3 * 365 * kDay);
        CHECK(no(announce_phase(svc, s.phase, {{one.entity_id, late}}), "2 to 8 films") && no(announce_phase(svc, s.phase, {{one.entity_id, late}, {one.entity_id, late}}), "only once") && no(announce_phase(svc, s.phase, {{one.entity_id, late}, {s.first, late}}), "still to come"), "which films");
        CHECK(no(announce_phase(svc, s.phase, {{one.entity_id, late + kDay}, {two.entity_id, late}}), "quarter of a year") && no(announce_phase(svc, s.phase, {{one.entity_id, ac::quarter_of(soon - 100 * kDay)}, {two.entity_id, late}}), "cannot be ready") &&
                  no(announce_phase(svc, s.phase, {{one.entity_id, late}, {two.entity_id, ac::quarter_of(now + 11 * 365 * kDay)}}), "years ahead") && no(announce_phase(svc, s.phase, {{one.entity_id, late}, {two.entity_id, soon}}), "cannot come before it"), "which quarters");
        CHECK(no(announce_phase(svc, 999'999, films), "not found"), "which phase");
        const std::int64_t rivals = scalar(c, "SELECT COALESCE(min(id),0) FROM franchise_phase WHERE franchise_id<>" + n(s.franchise) + ";"); // a rival may have one by now
        CHECK(rivals == 0 || no(announce_phase(svc, rivals, films), "another studio"), "not a rival's phase");
        CHECK(scalar(c, "SELECT count(*) FROM franchise_film WHERE planned_for IS NOT NULL AND franchise_id=" + n(s.franchise) + ";") == 0, "nothing was promised by any of these");
        const ac::CommandResult told = announce_phase(svc, s.phase, films);
        CHECK(told.ok && scalar(c, "SELECT count(*) FROM franchise_film WHERE phase_id=" + n(s.phase) + " AND announced_at IS NOT NULL AND planned_for IS NOT NULL;") == 2, "announced: " + told.error);
        CHECK(!announce_phase(svc, s.phase, films).ok && no(plan_film(svc, s.franchise, "Too Late", "sequel", s.phase), "public already") && no(change_plan(svc, one.entity_id, "Another Title", "", "", s.phase), "The title stays") &&
                  no(change_plan(svc, one.entity_id, "Comet Fall", "", "", 0), "stays in it") && no(change_plan(svc, three.entity_id, "Before the Comet", "", "", s.phase), "public already"), "a promise is a promise");
        CHECK(change_plan(svc, one.entity_id, "Comet Fall", "adventure", "horror", s.phase).ok, "what kind of film it is was not promised");
        REQUIRE(advance_days(svc, 2, why));
        CHECK(scalar(c, "SELECT count(*) FROM news_item WHERE template_key='franchise.phase' AND source_id=" + n(s.phase) + ";") == 1 && scalar(c, "SELECT count(*) FROM news_item WHERE template_key='franchise.promised' AND company_id=" + n(player_of(svc)) + ";") == 0, "one story for all of it");
        CHECK(inbox_count(c, "franchise.phase") == 1, "and a letter");

        // Both films are waited for a little more than a film announced alone.
        ac::StudioArgs start;
        start.film_id = one.entity_id;
        const ac::CommandResult made = studio(svc, ac::StudioAction::StartFilm, start);
        CHECK(made.ok && text_scalar(c, "SELECT genre_code||second_genre_code FROM project WHERE id=" + n(made.entity_id) + ";") == "adventurehorror", "work begins on a film of two genres: " + made.error);
        std::int64_t hopes = 0;
        CHECK(ac::phase_hopes(c, one.entity_id, hopes, &e) && hopes == ac::kPhaseHopes && ac::phase_hopes(c, three.entity_id, hopes, &e) && hopes == 0, "hopes of a phase: " + e);
        ac::Promise p;
        const std::int64_t quarter = scalar(c, "SELECT planned_for FROM franchise_film WHERE id=" + n(one.entity_id) + ";"), end = ac::next_quarter(quarter);
        CHECK(ac::promise_of(c, one.entity_id, end - 1, p, &e) && p.late_days == 0 && p.loss == 0 && ac::promise_of(c, one.entity_id, quarter - 90 * kDay, p, &e) && p.loss == 0, "in time, or early");
        CHECK(ac::promise_of(c, one.entity_id, end + (ac::kPhaseLateDays - 1) * kDay, p, &e) && p.loss == 0 && p.late_days == ac::kPhaseLateDays && ac::promise_of(c, one.entity_id, end + ac::kPhaseLateDays * kDay, p, &e) && p.loss == ac::kPhaseLateHopes, "half a year late is forgiven, more is not: " + n(p.late_days));
        ac::FranchiseOutlook look;
        CHECK(ac::franchise_outlook(c, made.entity_id, 0, end + 300 * kDay, look, &e) && look.planned_for == quarter && look.late_loss == ac::kPhaseLateHopes && ac::franchise_outlook(c, made.entity_id, 0, quarter, look, &e) && look.late_loss == 0, "the page for the opening day says so: " + e);

        // Dropping a promised film breaks the promise. The phase ends with the last film.
        CHECK(on_film(svc, ac::StudioAction::DropFilm, two.entity_id).ok && scalar(c, "SELECT count(*) FROM franchise_standing WHERE reason='dropped_plan' AND film_id=" + n(two.entity_id) + ";") == 1, "it costs standing");
        CHECK(scalar(c, "SELECT count(*) FROM franchise_phase WHERE ended_at IS NOT NULL AND id=" + n(s.phase) + ";") == 0, "one film is still to come");
        CHECK(studio(svc, ac::StudioAction::CancelProject, project_args(made.entity_id)).ok && on_film(svc, ac::StudioAction::DropFilm, one.entity_id).ok, "that one too");
        CHECK(text_scalar(c, "SELECT outcome FROM franchise_phase WHERE id=" + n(s.phase) + ";") == "given_up", "nothing came of it");
        REQUIRE(advance_days(svc, 2, why));
        CHECK(inbox_count(c, "franchise.phase_over") == 1 && scalar(c, "SELECT count(*) FROM news_item WHERE template_key='franchise.phase_over' AND source_id=" + n(s.phase) + ";") == 1, "the public hears of it");
        return check_phases(c, why);
    }

    // =====================================================================
    // WP-005
    // =====================================================================

    /** A phase of two films, both made and shown; the second opens in time or a year late. */
    bool whole_phase(const std::string& name, bool in_time, std::string& why)
    {
        ac::CareerService svc(fresh_dir(name));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
        SqliteConnection& c = svc.writer();
        Series s;
        REQUIRE(make_series(svc, s, why));
        const std::int64_t one = plan_film(svc, s.franchise, "Comet Fall", "sequel", s.phase).entity_id, two = plan_film(svc, s.franchise, "Comet Night", "sequel", s.phase, "adventure", "comedy").entity_id;
        const std::int64_t base = state_of(svc).current_minute, first_for = ac::quarter_of(base + 800 * kDay), second_for = ac::quarter_of(base + (in_time ? 1'700 : 1'000) * kDay);
        const ac::CommandResult told = announce_phase(svc, s.phase, {{one, first_for}, {two, second_for}});
        CHECK(told.ok, "announce: " + told.error);
        std::int64_t total = 0;
        for (const std::int64_t film : {one, two})
        {
            ac::StudioArgs a;
            a.film_id = film;
            a.budget_tier = "micro";
            const ac::CommandResult r = studio(svc, ac::StudioAction::StartFilm, a);
            CHECK(r.ok, "start: " + r.error);
            REQUIRE(staff_small(svc, r.entity_id, why));
            CHECK(studio(svc, ac::StudioAction::Announce, project_args(r.entity_id)).ok, "tell people about it");
            REQUIRE(produce(svc, r.entity_id, why));
            const std::int64_t wanted = film == one ? first_for : (in_time ? second_for : ac::next_quarter(second_for) + 400 * kDay), now = state_of(svc).current_minute;
            if (wanted > now + 60 * kDay) REQUIRE(advance_to(svc, wanted - 40 * kDay, why));
            REQUIRE(show(svc, r.entity_id, 1, why, std::max(wanted, friday_after(svc, 28))));
            REQUIRE(finish_run(svc, r.entity_id, why));
            if (film == one) CHECK(scalar(c, "SELECT count(*) FROM franchise_phase WHERE ended_at IS NOT NULL AND id=" + n(s.phase) + ";") == 0, "not over before its last film");
            total += scalar(c, "SELECT total_minor FROM run_collection WHERE movie_id=" + n(movie_of(c, r.entity_id)) + ";");
        }
        const std::string outcome = text_scalar(c, "SELECT outcome FROM franchise_phase WHERE id=" + n(s.phase) + ";");
        CHECK(outcome == (in_time ? "kept" : "broken"), "how it ended: " + outcome);
        CHECK(scalar(c, "SELECT count(*) FROM franchise_standing WHERE reason='phase_kept' AND franchise_id=" + n(s.franchise) + ";") == (in_time ? 1 : 0), "a kept promise is worth something");
        if (in_time) CHECK(scalar(c, "SELECT after_standing-before_standing FROM franchise_standing WHERE reason='phase_kept' AND franchise_id=" + n(s.franchise) + ";") == ac::kPhaseKeptStanding, "a little");
        REQUIRE(advance_days(svc, 2, why));
        const std::string letter = text_scalar(c, "SELECT body FROM inbox_item WHERE kind='franchise.phase_over' ORDER BY id DESC LIMIT 1;");
        CHECK(letter.find("in all countries together") != std::string::npos && letter.find(in_time ? "as Lantern Hall Pictures had promised" : "Not every film came") != std::string::npos, "the letter: " + letter);
        const pc::QueryPage page = pc::query_page(c, request("franchise_phases", s.franchise));
        CHECK(page.ok && page.rows.size() == 1U && int_of(page.rows[0], "total_minor") == total && int_of(page.rows[0], "shown") == 2 && text_of(page.rows[0], "outcome") == outcome, "the page of the franchise: " + page.error);
        return check_phases(c, why) && check_totals(c, why);
    }
    bool wp005_kept(std::string& why) { return whole_phase("wp005", true, why); }
    bool wp006_late(std::string& why) { return whole_phase("wp006", false, why); }

    // =====================================================================
    // WP-007
    // =====================================================================

    bool wp007_rivals(std::string& why)
    {
        ac::CareerService svc(fresh_dir("wp007"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established, 11U), why));
        SqliteConnection& c = svc.writer();
        // Series that people love, so that there is something to see in a few years.
        CHECK(c.execute("INSERT INTO franchise_standing(franchise_id,film_id,reason,at_minute,before_standing,after_standing) SELECT f.id,(SELECT x.id FROM franchise_film x WHERE x.franchise_id=f.id ORDER BY x.id LIMIT 1),'dropped_plan',"
                        "(SELECT current_minute FROM career),f.standing,8500 FROM franchise f WHERE EXISTS(SELECT 1 FROM franchise_film x WHERE x.franchise_id=f.id);") &&
                  c.execute("UPDATE franchise SET standing=8500 WHERE EXISTS(SELECT 1 FROM franchise_film x WHERE x.franchise_id=franchise.id);"), "loved series: " + std::string(c.last_error()));
        const std::string phases = "SELECT count(*) FROM franchise_phase WHERE announced_at IS NOT NULL;", works = "SELECT count(*) FROM franchise_film WHERE planned_for IS NOT NULL AND project_id IS NOT NULL;",
                          seen = "SELECT count(*) FROM franchise_film x JOIN movie m ON m.project_id=x.project_id JOIN public_release p ON p.movie_id=m.id WHERE x.planned_for IS NOT NULL;";
        // Six years, because the first quarters that rivals promise lie two to four years ahead; up to nine in a world where few series are loved.
        for (int i = 0; i < 12 || (i < 18 && (scalar(c, phases) < 3 || scalar(c, works) < 3 || scalar(c, seen) < 1)); ++i)
        {
            REQUIRE(advance_days(svc, 180, why));
            REQUIRE(check_phases(c, why));
        }
        const std::int64_t told = scalar(c, phases), begun = scalar(c, works), shown = scalar(c, seen),
                           late = scalar(c, "SELECT count(*) FROM franchise_film x JOIN release_run r ON r.project_id=x.project_id AND r.kind='original' AND r.status<>'cancelled' WHERE x.planned_for IS NOT NULL AND r.release_at>x.planned_for+(92+180)*1440;"),
                           over = scalar(c, "SELECT count(*) FROM franchise_phase WHERE ended_at IS NOT NULL;"), kept = scalar(c, "SELECT count(*) FROM franchise_phase WHERE outcome='kept';");
        std::printf("       %lld phases of rivals: %lld films begun, %lld shown, %lld much too late; %lld phases over, %lld kept\n", (long long)told, (long long)begun, (long long)shown, (long long)late, (long long)over, (long long)kept);
        CHECK(told >= 3 && begun >= 3 && shown >= 1, "rivals announce phases and make their films");
        CHECK(late * 3 <= shown, "and most of them come in time");
        CHECK(scalar(c, "SELECT count(*) FROM franchise_film x JOIN release_run r ON r.project_id=x.project_id AND r.kind='original' AND r.status<>'cancelled' JOIN project p ON p.id=x.project_id WHERE r.release_at<x.planned_for AND p.origin='career';") == 0, "never before their quarter");
        CHECK(scalar(c, "SELECT count(*) FROM franchise_film x JOIN project p ON p.id=x.project_id WHERE x.phase_id IS NOT NULL AND p.created_at<x.planned_for-" + n(ac::kNpcPhaseStartDays) + "*1440;") == 0, "work begins when its quarter comes near");
        // The public knows a rival's phase from the day it was announced, and nothing of plans before that.
        const std::int64_t series = scalar(c, "SELECT franchise_id FROM franchise_phase WHERE announced_at IS NOT NULL ORDER BY id LIMIT 1;");
        const pc::QueryPage page = pc::query_page(c, request("franchise_phases", series));
        CHECK(page.ok && !page.rows.empty() && int_of(page.rows[0], "is_mine") == 0 && int_of(page.rows[0], "announced_at") > 0 && int_of(page.rows[0], "first_for") > 0, "their page: " + page.error);
        CHECK(scalar(c, "SELECT count(*) FROM news_item WHERE template_key='franchise.phase';") == told, "and a story about each");
        return check_totals(c, why);
    }

    // =====================================================================
    // WP-008
    // =====================================================================

    bool wp008_older_save(std::string& why)
    {
        const fs::path root = fresh_dir("wp008");
        std::string uuid, e;
        const std::string all = "SELECT COALESCE(sum(total_minor%1000003*7+dollar_cents%1000003*3+home_minor%1000003+countries*11+admissions%1000003+counted_at%1000003),0) FROM run_collection";
        std::int64_t sum = 0, runs = 0, history = 0;
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
            uuid = svc.open_uuid();
            REQUIRE(advance_days(svc, 500, why));
            REQUIRE(check_totals(svc.writer(), why));
            sum = scalar(svc.writer(), all + ";");
            runs = scalar(svc.writer(), "SELECT count(*) FROM run_collection WHERE run_id IS NOT NULL;");
            history = scalar(svc.writer(), "SELECT count(*) FROM run_collection WHERE run_id IS NULL;");
            CHECK(runs >= 5 && history >= 50, "films to count again: " + n(runs) + " and " + n(history));
        }
        {
            SqliteConnection c;
            CHECK(c.open(plat::utf8_from_path(root / plat::path_from_utf8(uuid) / "career.sqlite3")), "open the file");
            REQUIRE(older_saves::remove_wishes(c, &why));
            CHECK(scalar(c, "PRAGMA user_version;") == 25, "a file of schema 25");
        }
        ac::CareerService svc(root);
        CHECK(svc.open_career(uuid, &e), "open the older save: " + e);
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "PRAGMA user_version;") == 30 && scalar(c, "SELECT count(*) FROM rule_version WHERE id=38;") == 1, "upgraded to schema 26");
        const std::int64_t runs_now = scalar(c, "SELECT count(*) FROM run_collection WHERE run_id IS NOT NULL;"), history_now = scalar(c, "SELECT count(*) FROM run_collection WHERE run_id IS NULL;"), sum_now = scalar(c, all + ";");
        CHECK(runs_now == runs && history_now == history && sum_now == sum, "every film has the total it would have had: " + n(runs_now) + " runs of " + n(runs) + ", " + n(history_now) + " older films of " + n(history) + ", " + n(sum_now) + " for " + n(sum));
        CHECK(wish(svc, free_person(c, "actor")).ok, "and there is a wishlist");
        REQUIRE(advance_days(svc, 90, why));
        svc.close_career();
        CHECK(svc.open_career(uuid, &e) && scalar(svc.writer(), "SELECT count(*) FROM rule_version WHERE id=38;") == 1, "and it opens again");
        return check_totals(svc.writer(), why) && check_phases(svc.writer(), why);
    }

    // =====================================================================
    // WP-009
    // =====================================================================

    bool wp009_repeatable(std::string& why)
    {
        std::vector<std::uint64_t> prints;
        for (const std::int64_t step : {std::int64_t{90}, std::int64_t{7}})
        {
            ac::CareerService svc(fresh_dir("wp009_" + n(step)));
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 21U), why));
            SqliteConnection& c = svc.writer();
            const std::int64_t series = found(svc, "Quiet Stars").entity_id, phase = add_phase(svc, series, "First Light").entity_id;
            const std::int64_t one = plan_film(svc, series, "Quiet Stars", "original", phase, "drama", "romance").entity_id, two = plan_film(svc, series, "Loud Stars", "sequel", phase).entity_id;
            const std::int64_t now = state_of(svc).current_minute;
            CHECK(one > 0 && two > 0 && wish(svc, free_person(c, "actor", 3)).ok, "plans and a wish");
            ac::CareerCommand twice;
            twice.command_id = "phase-once";
            twice.kind = ac::CommandKind::Studio;
            twice.studio_action = ac::StudioAction::AnnouncePhase;
            twice.studio.phase_id = phase;
            twice.studio.assignments = {{one, ac::quarter_of(now + 800 * kDay)}, {two, ac::quarter_of(now + 1'300 * kDay)}};
            const ac::CommandResult first = svc.execute(twice), again = svc.execute(twice);
            CHECK(first.ok && !first.duplicate && again.ok && again.duplicate && again.result_json == first.result_json, "an announcement that arrives twice counts once: " + first.error);
            for (std::int64_t d = 0; d < 630; d += step) REQUIRE(advance_days(svc, std::min<std::int64_t>(step, 630 - d), why));
            const std::uint64_t print = fingerprint_of(svc);
            const std::string uuid = svc.open_uuid();
            std::string e;
            svc.close_career();
            CHECK(svc.open_career(uuid, &e) && fingerprint_of(svc) == print, "closed and opened, all is as it was: " + e);
            prints.push_back(print);
        }
        CHECK(prints[0] == prints[1], "it does not matter how one gets there");
        return true;
    }

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)(std::string&);
    };

    const TestCase kTests[] = {
        {"WP-001", "quarters of a year, and the form of the new orders", wp001_quarters},
        {"WP-002", "a wishlist: who is on it, which parts suit them, letters, and nothing else changes", wp002_wishlist},
        {"WP-003", "the total collection of a film in all countries together, the same on every page", wp003_totals},
        {"WP-004", "films of a series with two genres, and a phase that is announced and given up", wp004_announcing},
        {"WP-005", "a phase whose films come as promised", wp005_kept},
        {"WP-006", "a phase whose last film comes much too late", wp006_late},
        {"WP-007", "rival studios announce phases and keep most of their promises", wp007_rivals},
        {"WP-008", "a schema 25 save upgrades, and every film gets its total", wp008_older_save},
        {"WP-009", "the same orders give the same world", wp009_repeatable},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_phases_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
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
    std::printf("\n%d/%d wishlist, total and phase tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
