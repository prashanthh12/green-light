// T7.9 planning a film (FP-001 ..): what it costs and how large it is by how it is made,
// two genres, names for the characters, and the people of the casting page.
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally ids (FP-001,FP-004) as argv[2].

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

    // =====================================================================
    // FP-001
    // =====================================================================

    bool fp001_arithmetic(std::string& why)
    {
        std::int64_t shares = 0;
        for (const std::int64_t s : ac::kPlanSharePct) shares += s;
        CHECK(shares == 100, "the parts are the whole");
        for (const ac::BudgetTier t : ac::kAllTiers)
        {
            const std::int64_t l = ac::tier_index(t);
            const ac::ShootPlan even = ac::even_plan(t);
            CHECK(ac::plan_tickets(even) == ac::tier_tickets(t), "a film made alike in everything costs what its size says: " + n(l));
            CHECK(ac::size_of_cost(ac::tier_tickets(t)) == t && ac::size_of_cost(ac::tier_tickets(t) * 95 / 100) == t, "and has that size");
            CHECK(l == 0 || ac::tier_index(ac::size_of_cost(ac::tier_tickets(t) * 94 / 100)) == l - 1, "well below it is the next smaller one");
            CHECK(ac::haste_bp(even) == 0 && ac::fewest_days(l) < even.days && ac::most_days(l) > even.days, "in the usual time");
            ac::ShootPlan hurry = even, patient = even;
            hurry.days = ac::fewest_days(l);
            patient.days = ac::most_days(l);
            CHECK(ac::plan_tickets(hurry) < ac::plan_tickets(even) && ac::plan_tickets(patient) > ac::plan_tickets(even), "days cost money");
            CHECK(ac::haste_bp(hurry) >= 900 && ac::haste_bp(patient) <= -400, "haste makes accidents, time prevents them: " + n(ac::haste_bp(hurry)) + " " + n(ac::haste_bp(patient)));
            for (const ac::GenreInfo& g : ac::genre_catalogue())
            {
                // The look of an even plan is what the older rules gave for the same money.
                const std::int64_t norm = ac::kGenreNormTickets * ac::norm_bp(g.code, "") / 10'000, b = ac::tier_tickets(t);
                const std::int64_t before = 10'000 * b / (b + norm), look = ac::look_of_plan(even, g.code, "");
                CHECK(look >= before - 1 && look <= before + 1, std::string("the same look for ") + g.code + ": " + n(look) + " " + n(before));
                CHECK(ac::look_of_plan(patient, g.code, "") > look && ac::look_of_plan(hurry, g.code, "") < look, "time shows");
            }
        }
        for (const ac::GenreInfo& a : ac::genre_catalogue())
        {
            const auto w = ac::part_weights(a.code, "");
            CHECK(w[0] + w[1] + w[2] == 100 && w[0] > 0 && w[1] > 0 && w[2] > 0, std::string("needs of ") + a.code);
            CHECK(!ac::goes_well_with(a.code).empty(), std::string("ideas for ") + a.code);
            for (const std::string& other : ac::goes_well_with(a.code))
            {
                bool known = false;
                for (const ac::GenreInfo& g : ac::genre_catalogue()) known = known || other == g.code;
                CHECK(known && other != a.code, a.code + std::string(" goes with ") + other);
            }
            for (const ac::GenreInfo& b : ac::genre_catalogue())
            {
                if (std::string(a.code) == b.code) continue;
                const auto m = ac::part_weights(a.code, b.code);
                CHECK(m[0] + m[1] + m[2] == 100 && m[0] > 0 && m[1] > 0 && m[2] > 0, "needs of a mix");
                const std::int64_t na = ac::norm_bp(a.code, ""), nb = ac::norm_bp(b.code, ""), nm = ac::norm_bp(a.code, b.code);
                CHECK(nm >= std::min(na, nb) && nm <= std::max(na, nb), "a mix needs something between");
                for (const ac::BudgetTier t : ac::kAllTiers)
                {
                    const std::int64_t ea = ac::effects_expected(a.code, t), eb = ac::effects_expected(b.code, t), em = ac::effects_expected(a.code, t, b.code);
                    CHECK(em >= std::min(ea, eb) && em <= std::max(ea, eb), "effects of a mix");
                    for (std::int64_t level = 0; level <= 3; ++level)
                    {
                        const ac::QualityWeights q = ac::quality_weights(a.code, t, level, b.code);
                        CHECK(q.total() == 100 && q.screenplay > 0 && q.direction > 0 && q.acting > 0 && q.technical > 0 && q.music > 0, "the parts of a mix are the whole: " + n(q.total()));
                    }
                }
            }
        }
        // Money where it shows: a fantasy lives from its sets, a thriller from its camera.
        const ac::ShootPlan sets{{2, 4, 2}, ac::usual_days(2)}, camera{{4, 2, 2}, ac::usual_days(4)};
        const auto gain = [](const ac::ShootPlan& plan, const char* genre) { return ac::look_of_plan(plan, genre, "") - ac::look_of_plan(ac::even_plan(ac::BudgetTier::Mid), genre, ""); };
        CHECK(gain(sets, "fantasy") > 1'000 && gain(sets, "fantasy") > gain(sets, "documentary") * 3, "sets for a fantasy, not for a documentary: " + n(gain(sets, "fantasy")) + " " + n(gain(sets, "documentary")));
        CHECK(ac::look_of_plan(camera, "thriller", "") > ac::look_of_plan(ac::ShootPlan{{2, 4, 2}, ac::usual_days(2)}, "thriller", ""), "the camera for a thriller");
        // Tastes: between the two, and more only where both are liked.
        CHECK(ac::mixed_taste(9'000, 3'000) == 7'000 && ac::mixed_taste(3'000, 9'000) == 5'000, "the main genre counts twice");
        CHECK(ac::mixed_taste(9'000, 9'000) > 9'000 && ac::mixed_taste(10'000, 10'000) == 10'000 && ac::mixed_taste(6'000, 6'000) == 6'000, "a little more where both are liked");
        std::int64_t one = 0, two = 0, better = 0, count = 0;
        for (std::int64_t a = 3'000; a <= 10'000; a += 100)
        {
            for (std::int64_t b = 3'000; b <= 10'000; b += 100)
            {
                one += a;
                two += ac::mixed_taste(a, b);
                better += ac::mixed_taste(a, b) > a ? 1 : 0;
                ++count;
            }
        }
        CHECK(two >= one && two - one < one / 100 && better * 100 / count >= 45 && better * 100 / count <= 60, "a mix is no trick: " + n(one / count) + " " + n(two / count) + ", better in " + n(better * 100 / count) + "%");
        std::int64_t last = -1;
        for (std::int64_t bp = 6'000; bp <= 16'000; bp += 50)
        {
            const std::int64_t chance = ac::chance_of_yes_bp(bp, 5'000);
            CHECK(chance >= last && chance >= 0 && chance <= 10'000, "more money, better chances");
            last = chance;
        }
        CHECK(ac::chance_of_yes_bp(10'000, 5'000) > 8'000 && ac::chance_of_yes_bp(6'000, 5'000) == 0 && ac::chance_of_yes_bp(15'000, 5'000) == 10'000 && ac::chance_of_yes_bp(9'000, 5'000) == 5'000, "in words a page can use");
        return true;
    }

    // =====================================================================
    // FP-002
    // =====================================================================

    bool fp002_new_film(std::string& why)
    {
        ac::CareerService svc(fresh_dir("fp002"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc);
        ac::StudioArgs a;
        a.title = "The Salt Bridge";
        a.genre = "action";
        a.second_genre = "comedy";
        a.directors = 2;
        a.leads = 3;
        a.supporting = 5;
        a.characters = {"Captain Rao", "", "Mira", "Aunt Leela", "  Old Tom "};
        const ac::CommandResult r = studio(svc, ac::StudioAction::CreateProject, a);
        CHECK(r.ok, "a new film without a budget: " + r.error);
        const std::int64_t film = r.entity_id;
        CHECK(parts(c, film, "director") == 2 && parts(c, film, "lead_actor") == 3 && parts(c, film, "supporting_actor") == 5 && scalar(c, "SELECT count(*) FROM project_role WHERE project_id=" + n(film) + ";") == 14, "the cast it was given");
        CHECK(characters_of(c, film) == "Captain Rao|-|Mira|Aunt Leela|Old Tom|-|-|-", "the leads first: " + characters_of(c, film));
        CHECK(text_scalar(c, "SELECT genre_code||'/'||second_genre_code FROM project WHERE id=" + n(film) + ";") == "action/comedy", "two genres");
        // The size is a suggestion: usual for the kind of film, and small enough for the studio.
        ac::GenreOutlook o;
        std::string e;
        CHECK(ac::genre_outlook(c, me, "action", "comedy", o, &e), e);
        ac::BudgetTier size = ac::BudgetTier::Mega;
        CHECK(ac::parse_budget_tier(text_scalar(c, "SELECT budget_tier FROM project_plan WHERE project_id=" + n(film) + ";"), size) && size == o.suggested && ac::tier_index(size) <= ac::tier_index(o.usual), "as suggested");
        CHECK(o.low_minor < o.high_minor && o.goes_well.size() >= 3U && o.taste > 0 && o.taste <= 10'000, "an outlook on such films");
        std::int64_t cost = 0;
        CHECK(ac::cost_worth(c, me, ac::tier_tickets(size), cost, &e) && scalar(c, "SELECT production_budget_minor FROM project_plan WHERE project_id=" + n(film) + ";") == cost, "with its cost");
        CHECK(scalar(c, "SELECT count(*) FROM shoot_plan WHERE project_id=" + n(film) + " AND planned_at IS NULL AND crew_level=" + n(ac::tier_index(size)) + ";") == 1, "a plan the player has not looked at yet");
        // What cannot be.
        const auto with = [&](const std::function<void(ac::StudioArgs&)>& change)
        {
            ac::StudioArgs b;
            b.title = "Not This One";
            b.genre = "drama";
            change(b);
            return studio(svc, ac::StudioAction::CreateProject, b);
        };
        CHECK(no(with([](ac::StudioArgs& b) { b.second_genre = "drama"; }), "two different genres"), "the same genre twice");
        CHECK(no(with([](ac::StudioArgs& b) { b.second_genre = "western"; }), "Unknown genre"), "an unknown second genre");
        for (const auto& [d, l, s] : {std::tuple<std::int64_t, std::int64_t, std::int64_t>{0, 1, 1}, {3, 1, 1}, {1, 0, 1}, {1, 5, 1}, {1, 1, 9}})
        {
            CHECK(no(with([&, d = d, l = l, s = s](ac::StudioArgs& b) { b.directors = d; b.leads = l; b.supporting = s; }), "1 to 2 directors"), "a cast of " + n(d) + "/" + n(l) + "/" + n(s));
        }
        CHECK(no(with([](ac::StudioArgs& b) { b.leads = 1; b.supporting = 0; b.characters = {"One", "Two"}; }), "more characters than parts"), "more characters than parts");
        CHECK(no(with([](ac::StudioArgs& b) { b.characters = {"Mira", "mira"}; }), "already called"), "two of the same name");
        CHECK(no(with([](ac::StudioArgs& b) { b.characters = {std::string(49, 'x')}; }), "at most 48"), "a name that is too long");
        CHECK(scalar(c, "SELECT count(*) FROM project WHERE working_title='Not This One';") == 0, "nothing of them is left");
        // The usual cast, and the smallest.
        const ac::CommandResult plain = with([](ac::StudioArgs&) {}), small = with([](ac::StudioArgs& b) { b.leads = 1; b.supporting = 0; });
        CHECK(plain.ok && small.ok && parts(c, plain.entity_id, "lead_actor") == 2 && parts(c, plain.entity_id, "supporting_actor") == 2 && parts(c, small.entity_id, "lead_actor") == 1 && parts(c, small.entity_id, "supporting_actor") == 0,
              "one lead and nobody else");
        CHECK(text_scalar(c, "SELECT COALESCE(second_genre_code,'none') FROM project WHERE id=" + n(plain.entity_id) + ";") == "none", "one genre is enough");
        // A studio with little money is told so by the size, not by a refusal.
        ac::BudgetTier poor = ac::BudgetTier::Mega;
        CHECK(c.execute("SAVEPOINT little;") && c.execute(("UPDATE account_total SET balance_minor=balance_minor/400 WHERE account_id IN(SELECT id FROM account WHERE company_id=" + n(me) + " AND code='1000');").c_str()) &&
                  ac::suggested_size(c, me, "fantasy", "", poor, &e) && c.execute("ROLLBACK TO little;") && c.execute("RELEASE little;"), "with little money: " + e);
        CHECK(ac::tier_index(poor) < ac::tier_index(ac::BudgetTier::High), "a small film for little money: " + n(ac::tier_index(poor)));
        pc::QueryPage page = pc::query_page(c, request("projects"));
        const pc::QueryRow row = row_of(page, "id", film);
        CHECK(page.ok && text_of(row, "genre_name") == "Action, Comedy" && text_of(row, "second_genre") == "comedy" && int_of(row, "roles_total") == 14 && int_of(row, "shoot_planned") == 0, "the page: " + page.error + text_of(row, "genre_name"));
        page = pc::query_page(c, request("project_roles", film));
        CHECK(page.ok && text_of(row_of(page, "id", role_of(c, film, "lead_actor", 1)), "character_name") == "Captain Rao", "with the characters");
        return true;
    }

    // =====================================================================
    // FP-003
    // =====================================================================

    bool fp003_plan(std::string& why)
    {
        ac::CareerService svc(fresh_dir("fp003"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc);
        std::string e;
        ac::StudioArgs a;
        a.title = "Lantern Street";
        a.genre = "action";
        ac::CommandResult r = studio(svc, ac::StudioAction::CreateProject, a);
        CHECK(r.ok, r.error);
        const std::int64_t film = r.entity_id;
        const auto plan_value = [&](const std::string& column) { return scalar(c, "SELECT " + column + " FROM project_plan WHERE project_id=" + n(film) + ";"); };
        CHECK(plan_shoot(svc, film, 1, 2, 0, ac::usual_days(1)).ok, "a small crew with good sets at one place");
        const ac::ShootPlan mine{{1, 2, 0}, ac::usual_days(1)};
        std::int64_t cost = 0;
        CHECK(ac::cost_worth(c, me, ac::plan_tickets(mine), cost, &e) && plan_value("production_budget_minor") == cost && scalar(c, "SELECT budget_minor FROM project WHERE id=" + n(film) + ";") == cost, "the cost follows from the making");
        CHECK(text_scalar(c, "SELECT budget_tier FROM project_plan WHERE project_id=" + n(film) + ";") == ac::budget_tier_name(ac::size_of_cost(ac::plan_tickets(mine))) && plan_value("shooting_days") == mine.days, "so do its size and its dates");
        ac::PlanView v;
        ac::PlanQuote q;
        CHECK(ac::plan_view(c, me, film, v, &e) && v.chosen && v.plan.level == mine.level && v.plan.days == mine.days && v.fees_minor == 0 && !v.effects_signed, "what the page reads: " + e);
        CHECK(ac::quote_plan(c, me, film, mine, q, &e) && q.total_minor == cost && std::abs(q.part_minor[0] + q.part_minor[1] + q.part_minor[2] - cost) <= 3 && q.problem.empty() && q.next.has_value() && q.more_minor > 0, "the parts are the whole: " + e);
        // How much more it takes to the next size.
        std::int64_t next_size = 0;
        CHECK(ac::cost_worth(c, me, ac::tier_tickets(*q.next) * ac::kSizeReachedPct / 100, next_size, &e) && std::abs(q.total_minor + q.more_minor - next_size) <= 2, "to the next size");
        CHECK(no(plan_shoot(svc, film, 1, 1, 1, ac::fewest_days(1) - 1), "days") && no(plan_shoot(svc, film, 1, 1, 1, ac::most_days(1) + 1), "days") && no(plan_shoot(svc, film, 6, 1, 1, 60), "Unknown size") &&
                  no(plan_shoot(svc, film, 1, -1, 1, 60), "Unknown size"), "limits");
        CHECK(ac::quote_plan(c, me, film, ac::ShootPlan{{1, 1, 1}, 3}, q, &e) && !q.problem.empty() && q.total_minor > 0, "a plan that cannot be says why");
        const std::int64_t rival = scalar(c, "SELECT p.id FROM project p JOIN company o ON o.id=p.lead_company_id WHERE o.is_player=0 AND p.stage='development' LIMIT 1;");
        REQUIRE(advance_days(svc, 40, why));
        std::int64_t later = 0;
        CHECK(ac::cost_worth(c, me, ac::plan_tickets(mine), later, &e) && later > cost && plan_value("production_budget_minor") == later && scalar(c, "SELECT budget_minor FROM project WHERE id=" + n(film) + ";") == later,
              "prices rise, and the cost of the film with them: " + n(cost) + " " + n(later));
        const std::int64_t theirs = rival > 0 ? rival : scalar(c, "SELECT p.id FROM project p JOIN company o ON o.id=p.lead_company_id WHERE o.is_player=0 AND p.origin='career' LIMIT 1;");
        CHECK(theirs > 0 && !plan_shoot(svc, theirs, 1, 1, 1, ac::usual_days(1)).ok && !ac::plan_view(c, me, theirs, v, &e), "nobody plans the film of another studio");
        CHECK(scalar(c, "SELECT count(*) FROM shoot_plan s JOIN project p ON p.id=s.project_id JOIN company o ON o.id=p.lead_company_id WHERE o.is_player=0;") == 0, "rivals make their films alike in everything");

        // A share is a promise about the size.
        CHECK(agree_share(svc, film, "director", 1, star(svc, "director", 0, 9'500, 0), 150, 200).ok, "a director with a share");
        CHECK(scalar(c, "SELECT least_tickets FROM shoot_plan WHERE project_id=" + n(film) + ";") == ac::plan_tickets(mine), "the size is promised");
        CHECK(no(plan_shoot(svc, film, 0, 0, 0, ac::usual_days(0)), "promised its size"), "it does not become smaller");
        CHECK(plan_shoot(svc, film, 2, 2, 2, ac::usual_days(2)).ok && plan_shoot(svc, film, 1, 2, 0, mine.days).ok, "it may grow, and shrink to where it was");
        const ac::CommandResult asked = offer_share(svc, film, "lead_actor", 1, star(svc, "actor", 0, 9'500, 0), 150, 0);
        CHECK(asked.ok && plan_shoot(svc, film, 2, 2, 2, ac::usual_days(2)).ok && asks_for(svc, asked.entity_id, 1'000'000, 100) && no(plan_shoot(svc, film, 2, 2, 1, ac::usual_days(2)), "Answer them"), "not while somebody asks for a share of it");
        CHECK(answer(svc, asked.entity_id, "accept").ok, "a lead with a share");
        CHECK(no(plan_shoot(svc, film, 2, 2, 1, ac::usual_days(2)), "promised its size"), "and that size is promised too");
        CHECK(offer(svc, film, "writer", 1, cheap_person(svc, "writer")).ok, "a writer");

        // Prices for effects belong to one size of the film.
        a = project_args(film);
        a.level = 2;
        CHECK(studio(svc, ac::StudioAction::AskEffects, a).ok, "ask for effects");
        REQUIRE(advance_days(svc, ac::kBidDaysHi + 1, why));
        const std::string open_bids = "SELECT sum(price_minor) FROM effects_bid WHERE status='open' AND request_id IN(SELECT id FROM effects_request WHERE project_id=" + n(film) + ");";
        const std::int64_t asked_for = scalar(c, open_bids), cost_then = plan_value("production_budget_minor");
        CHECK(asked_for > 0 && plan_shoot(svc, film, 2, 2, 3, ac::usual_days(2)).ok, "a larger film");
        const std::int64_t larger = scalar(c, open_bids), cost_now = plan_value("production_budget_minor");
        // Small films pay at least what the work costs, so that prices rise more slowly than the film.
        CHECK(cost_now > cost_then && larger > asked_for && 1.0 * larger / asked_for <= 1.0 * cost_now / cost_then, "the prices follow the film: " + n(asked_for) + " " + n(larger));
        CHECK(plan_shoot(svc, film, 2, 2, 2, ac::usual_days(2)).ok && std::abs(scalar(c, open_bids) - asked_for) <= 20 && plan_shoot(svc, film, 2, 2, 3, ac::usual_days(2)).ok, "and back again");
        ac::StudioArgs bid;
        bid.bid_id = scalar(c, "SELECT id FROM effects_bid WHERE status='open' AND request_id IN(SELECT id FROM effects_request WHERE project_id=" + n(film) + ") ORDER BY price_minor,id LIMIT 1;");
        r = studio(svc, ac::StudioAction::AcceptEffects, bid);
        CHECK(r.ok, "a company for the effects: " + r.error);
        CHECK(no(plan_shoot(svc, film, 3, 3, 3, ac::usual_days(3)), "effects are priced"), "the film does not outgrow its effects");
        CHECK(ac::plan_view(c, me, film, v, &e) && v.effects_signed && v.effects_minor > 0 && v.fees_minor > 0, "the page knows");

        // The green light spends what the plan says.
        CHECK(plan_shoot(svc, film, 2, 2, 3, ac::fewest_days(2)).ok || plan_shoot(svc, film, 2, 2, 3, ac::usual_days(2)).ok, "the last plan");
        const ac::ShootPlan last{{2, 2, 3}, plan_value("shooting_days")};
        for (int week = 0; week < 40 && stage_of(c, film) == "development"; ++week)
        {
            if (scalar(c, "SELECT count(*) FROM script_revision WHERE project_id=" + n(film) + ";") > 0) (void)studio(svc, ac::StudioAction::Greenlight, project_args(film));
            if (stage_of(c, film) == "development") REQUIRE(advance_days(svc, 7, why));
        }
        CHECK(stage_of(c, film) == "preproduction", "greenlit");
        CHECK(ac::cost_worth(c, me, ac::plan_tickets(last), cost, &e) && plan_value("production_budget_minor") == cost, "at today's prices");
        CHECK(scalar(c, "SELECT sum(budget_minor) FROM production_task WHERE project_id=" + n(film) + ";") + plan_value("contingency_minor") == cost, "every part of it is planned");
        CHECK(scalar(c, "SELECT (planned_end-planned_start)/1440 FROM production_task WHERE kind='shooting' AND project_id=" + n(film) + ";") == last.days, "for as many days as planned");
        CHECK(no(plan_shoot(svc, film, 2, 2, 2, ac::usual_days(2)), "green light"), "then it is settled");
        return true;
    }

    // =====================================================================
    // FP-004
    // =====================================================================

    bool fp004_making_shows(std::string& why)
    {
        // The same film with the same people, made in two ways: twins of one career.
        const fs::path root = fresh_dir("fp004");
        ac::CareerService svc(root / "a");
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 7U), why));
        ac::StudioArgs a;
        a.title = "Glass Harbour";
        a.genre = "fantasy";
        const ac::CommandResult r = studio(svc, ac::StudioAction::CreateProject, a);
        CHECK(r.ok, r.error);
        const std::int64_t film = r.entity_id;
        REQUIRE(staff_core(svc, film, cheap_person(svc, "director"), cheap_person(svc, "writer"), cheap_person(svc, "actor"), why));
        ac::CareerService other(root / "b");
        REQUIRE(twin(svc, root, other, why));
        CHECK(plan_shoot(svc, film, 2, 4, 2, ac::usual_days(2)).ok, "sets for a fantasy");
        CHECK(plan_shoot(other, film, 2, 2, 4, ac::usual_days(2)).ok, "the same crew at far places");
        std::int64_t look[2]{};
        int i = 0;
        for (ac::CareerService* s : {&svc, &other})
        {
            REQUIRE(produce(*s, film, why));
            look[i++] = scalar(s->writer(), "SELECT q.score FROM quality_component q JOIN quality_assessment x ON x.id=q.assessment_id JOIN movie m ON m.id=x.movie_id WHERE m.project_id=" + n(film) + " AND q.component='technical';");
        }
        CHECK(look[0] > look[1] + 200, "a fantasy looks better with sets than with journeys: " + n(look[0]) + " " + n(look[1]));

        // Haste: the chance of accidents is what the plan says, for the same director.
        const ac::ShootPlan hurry{{2, 2, 2}, ac::fewest_days(2)}, usual = ac::even_plan(ac::BudgetTier::Mid), patient{{2, 2, 2}, ac::most_days(2)};
        CHECK(ac::haste_bp(hurry) > ac::haste_bp(usual) && ac::haste_bp(patient) < 0, "days against accidents");
        ac::QualityInputs in;
        in.screenplay = in.director_craft = in.director_reliability = 6'000;
        in.budget_minor = 150'000;
        in.genre_norm_minor = 150'000;
        const std::int64_t before = ac::compute_quality(in).technical;
        in.look_bp = ac::look_of_plan(usual, "drama", "");
        CHECK(std::abs(ac::compute_quality(in).technical - before) <= 1, "an even plan is judged as films always were");
        in.look_bp = 9'000;
        CHECK(ac::compute_quality(in).technical > before && ac::compute_crew_quality(in, ac::CrewWork{true}, "drama", ac::BudgetTier::Mid).film.technical > before, "a better plan looks better");
        return true;
    }

    // =====================================================================
    // FP-005
    // =====================================================================

    bool fp005_characters(std::string& why)
    {
        ac::CareerService svc(fresh_dir("fp005"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
        SqliteConnection& c = svc.writer();
        ac::StudioArgs a;
        a.title = "Copper Kites";
        a.genre = "drama";
        a.second_genre = "romance";
        a.supporting = 2;
        a.characters = {"Asha", "", "Doctor Menon"};
        const ac::CommandResult made = studio(svc, ac::StudioAction::CreateProject, a);
        CHECK(made.ok, made.error);
        const std::int64_t film = made.entity_id, lead = role_of(c, film, "lead_actor", 1), second = role_of(c, film, "lead_actor", 2), third = role_of(c, film, "supporting_actor", 1);
        CHECK(name_part(svc, second, " Vikram ").ok && characters_of(c, film) == "Asha|Vikram|Doctor Menon|-", "a name for the second lead: " + characters_of(c, film));
        CHECK(no(name_part(svc, third, "ASHA"), "already called") && no(name_part(svc, role_of(c, film, "director", 1), "Nobody"), "Only actors") && no(name_part(svc, lead, std::string(49, 'a')), "at most 48"), "what is no name");
        CHECK(name_part(svc, third, "").ok && characters_of(c, film) == "Asha|Vikram|-|-" && name_part(svc, third, "Doctor Menon").ok, "a name can be taken away");
        const std::int64_t actor = cheap_person(svc, "actor", 3);
        REQUIRE(staff_core(svc, film, cheap_person(svc, "director"), cheap_person(svc, "writer"), actor, why));
        const std::int64_t doctor = cheap_person(svc, "actor", 5);
        CHECK(offer(svc, film, "supporting_actor", 1, doctor).ok, "somebody for the doctor");
        REQUIRE(advance_days(svc, 8, why));
        CHECK(name_part(svc, lead, "Asha Devi").ok, "a new name while the film is being made");
        REQUIRE(produce(svc, film, why));
        CHECK(no(name_part(svc, lead, "Too Late"), "keep their names"), "a finished film keeps them");
        const std::int64_t movie = scalar(c, "SELECT id FROM movie WHERE project_id=" + n(film) + ";");
        CHECK(text_scalar(c, "SELECT character_name FROM movie_credit WHERE movie_id=" + n(movie) + " AND person_id=" + n(actor) + ";") == "Asha Devi", "on the credits");
        CHECK(text_scalar(c, "SELECT genre_code||second_genre_code FROM movie WHERE id=" + n(movie) + ";") == "dramaromance", "with both genres");
        pc::QueryPage page = pc::query_page(c, request("movie_credits", movie));
        CHECK(page.ok && text_of(row_of(page, "person_id", actor), "character_name") == "Asha Devi" && text_of(row_of(page, "person_id", doctor), "character_name") == "Doctor Menon", "on the page of the film: " + page.error);
        page = pc::query_page(c, request("filmography", doctor));
        CHECK(page.ok && text_of(row_of(page, "id", movie), "character_name") == "Doctor Menon", "and of the person");

        // A series that grows out of the film knows its people already.
        a = {};
        a.movie_id = movie;
        a.title = "The Copper Kites Saga";
        const ac::CommandResult series = studio(svc, ac::StudioAction::CreateFranchise, a);
        CHECK(series.ok, "a franchise: " + series.error);
        CHECK(scalar(c, "SELECT count(*) FROM story_character WHERE franchise_id=" + n(series.entity_id) + ";") == 2 &&
                  scalar(c, "SELECT count(*) FROM character_appearance x JOIN story_character s ON s.id=x.character_id WHERE s.name='Doctor Menon' AND x.person_id=" + n(doctor) + ";") == 1, "whoever was played by somebody");
        a = {};
        a.franchise_id = series.entity_id;
        a.relation = "sequel";
        a.title = "Copper Kites 2";
        const ac::CommandResult next = studio(svc, ac::StudioAction::PlanFilm, a);
        CHECK(next.ok && text_scalar(c, "SELECT genre_code||second_genre_code FROM franchise_film WHERE id=" + n(next.entity_id) + ";") == "dramaromance", "a sequel keeps the mix: " + next.error);
        a = {};
        a.film_id = next.entity_id;
        const ac::CommandResult started = studio(svc, ac::StudioAction::StartFilm, a);
        CHECK(started.ok, "it starts without a budget: " + started.error);
        const std::int64_t sequel = started.entity_id, side = role_of(c, sequel, "supporting_actor", 2);
        page = pc::query_page(c, request("project_roles", sequel));
        CHECK(text_of(row_of(page, "id", role_of(c, sequel, "lead_actor", 1)), "character_name") == "Asha Devi" && int_of(row_of(page, "id", role_of(c, sequel, "lead_actor", 1)), "performer_id") == actor, "the hero returns, and whoever played them is known");
        CHECK(name_part(svc, side, "Little Bird").ok && scalar(c, "SELECT count(*) FROM story_character WHERE name='Little Bird' AND franchise_id=" + n(series.entity_id) + ";") == 1 &&
                  scalar(c, "SELECT count(*) FROM project_character WHERE project_role_id=" + n(side) + ";") == 1, "a new name is a new character of the series");
        CHECK(name_part(svc, side, "doctor menon").ok && scalar(c, "SELECT count(*) FROM story_character WHERE franchise_id=" + n(series.entity_id) + ";") == 3, "a known name is the known character");
        CHECK(name_part(svc, side, "").ok && scalar(c, "SELECT count(*) FROM project_character WHERE project_role_id=" + n(side) + ";") == 0, "nobody in particular");
        ac::CastingDesk desk;
        ac::CastingSearch s;
        std::string e;
        s.role_id = role_of(c, sequel, "lead_actor", 1);
        CHECK(ac::casting_desk(c, player_of(svc), state_of(svc).current_minute, s, desk, &e) && !desk.people.empty() && desk.character == "Asha Devi", "casting the hero: " + e);
        CHECK(std::any_of(desk.people.begin(), desk.people.end(), [&](const ac::Candidate& x) { return x.person_id == actor && x.returning && x.with_you == 1; }), "the actor of the first film is on the list");

        // Ideas for names, and the names rivals give.
        const auto names_of = [](const std::vector<ac::CharacterIdea>& all) {
            std::vector<std::string> out;
            for (const ac::CharacterIdea& i : all) out.push_back(i.name);
            return out;
        };
        const std::vector<std::string> ideas = names_of(ac::character_ideas(12U, 0U, 12U));
        CHECK(ideas.size() == 12U && std::set<std::string>(ideas.begin(), ideas.end()).size() == 12U && ideas == names_of(ac::character_ideas(12U, 0U, 12U)) && ideas != names_of(ac::character_ideas(13U, 0U, 12U)), "twelve different names");
        CHECK(scalar(c, "SELECT count(*) FROM project_role r JOIN project p ON p.id=r.project_id JOIN company o ON o.id=p.lead_company_id WHERE o.is_player=0 AND p.origin='career' AND r.dropped_at IS NULL AND r.character_name IS NULL AND "
                        "r.role_kind IN('lead_actor','supporting_actor');") == 0, "every part of a rival's film has a name");
        const std::string credits = "SELECT count(*) FROM movie_credit mc JOIN movie m ON m.id=mc.movie_id JOIN project p ON p.id=m.project_id JOIN company o ON o.id=p.lead_company_id WHERE o.is_player=0 AND p.origin='career' AND "
                                    "mc.role_kind IN('lead_actor','supporting_actor')";
        REQUIRE(advance_days(svc, 300, why));
        const std::int64_t played = scalar(c, credits + ";"), named = scalar(c, credits + " AND mc.character_name IS NOT NULL;");
        CHECK(played > 0 && named == played, "and keeps it in the credits: " + n(named) + " of " + n(played));
        return true;
    }

    // =====================================================================
    // FP-006
    // =====================================================================

    bool fp006_mixes(std::string& why)
    {
        ac::CareerService svc(fresh_dir("fp006"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 11U), why));
        SqliteConnection& c = svc.writer();
        REQUIRE(advance_days(svc, 990, why));
        const std::string rivals = "FROM project p JOIN company o ON o.id=p.lead_company_id WHERE o.is_player=0 AND p.origin='career'";
        const std::int64_t films = scalar(c, "SELECT count(*) " + rivals + ";"), mixes = scalar(c, "SELECT count(p.second_genre_code) " + rivals + ";");
        CHECK(films > 60 && mixes * 100 / films >= 10 && mixes * 100 / films <= 45, "rivals mix now and then: " + n(mixes) + " of " + n(films));
        {
            // Nobody mixes in what people like less, so that mixing does not make the largest films smaller.
            core::random::RandomEngine rng(7U);
            const auto liked = [&](const std::string& main, const std::string& second) {
                return scalar(c, "SELECT sum(min(10000,(2*a.affinity+b.affinity)/3+max(0,min(a.affinity,b.affinity)-" + n(ac::kBothLikedFrom) + ")*" + n(ac::kBothLikedPct) + "/100)-a.affinity) FROM market_genre_affinity a "
                                 "JOIN market_genre_affinity b ON b.market_id=a.market_id WHERE a.genre_code='" + main + "' AND b.genre_code='" + second + "';") >= 0;
            };
            std::int64_t taken = 0, left = 0;
            std::string e, second;
            for (const ac::GenreInfo& g : ac::genre_catalogue())
            {
                for (int i = 0; i < 40; ++i)
                {
                    CHECK(ac::choose_second_genre(c, rng, g.code, "drama", second, &e) && second != g.code && (second.empty() || liked(g.code, second)), std::string("a mix people like: ") + g.code + " " + second + e);
                    ++(second.empty() ? left : taken);
                }
            }
            CHECK(taken > 60 && left > 300, "some are taken and more are left: " + n(taken) + " " + n(left));
        }
        const std::int64_t pitches = scalar(c, "SELECT count(*) FROM project_pitch;"), mixed = scalar(c, "SELECT count(second_genre_code) FROM project_pitch;");
        CHECK(pitches > 20 && mixed * 100 / pitches >= 8 && mixed * 100 / pitches <= 50, "so do the ideas of directors: " + n(mixed) + " of " + n(pitches));
        CHECK(scalar(c, "SELECT count(*) FROM movie m JOIN project p ON p.id=m.project_id WHERE COALESCE(m.second_genre_code,'')<>COALESCE(p.second_genre_code,'');") == 0, "a film keeps the mix of its project");
        CHECK(scalar(c, "SELECT count(*) FROM project_pitch i JOIN project p ON p.id=i.project_id WHERE COALESCE(i.second_genre_code,'')<>COALESCE(p.second_genre_code,'');") == 0, "and of the idea it came from");
        // The taste of a country for each film that opened there.
        std::string e;
        std::int64_t checked = 0, two = 0;
        for (std::int64_t at = 0; checked < 60; ++at)
        {
            const std::string row = " FROM release_market rm JOIN release_run r ON r.id=rm.run_id JOIN movie m ON m.id=r.movie_id WHERE r.kind='original' ORDER BY m.second_genre_code IS NULL,rm.run_id,rm.market_id LIMIT 1 OFFSET " + n(at * 3) + ";";
            const std::string genre = text_scalar(c, "SELECT m.genre_code" + row), second = text_scalar(c, "SELECT COALESCE(m.second_genre_code,'')" + row);
            if (genre.empty()) break;
            std::int64_t fit = 0;
            CHECK(ac::film_genre_fit(c, scalar(c, "SELECT rm.market_id" + row), genre, second, fit, &e) && fit == scalar(c, "SELECT rm.genre_fit" + row), "the audience judges the mix");
            CHECK(fit == scalar(c, "SELECT " + ac::mixed_taste_sql("rm.market_id", "m", 5'000) + row), "and so do juries");
            two += second.empty() ? 0 : 1;
            ++checked;
        }
        CHECK(checked >= 30 && two >= 10, "enough films of both kinds: " + n(checked) + " " + n(two));
        // Songs, toys and large screens.
        CHECK(ac::music_genre_bp("drama", "musical") > ac::music_genre_bp("drama") && ac::music_genre_bp("musical", "drama") < ac::music_genre_bp("musical"), "songs in a drama");
        CHECK(ac::goods_genre_bp("comedy", "animation") > ac::goods_genre_bp("comedy") && ac::songs_of_film("IND", "drama", "musical") == ac::songs_of_film("IND", "musical"), "toys and songs");
        const ac::FormatRule& f = ac::format_rule(1);
        const std::int64_t action = ac::format_fit_bp(f, "action", ""), drama = ac::format_fit_bp(f, "drama", ""), both = ac::format_fit_bp(f, "drama", "action");
        CHECK(both >= std::min(action, drama) && both <= std::max(action, drama), "a format for a mix");
        // The pages name both.
        pc::PageRequest q = request("movies");
        const std::int64_t movie = scalar(c, "SELECT id FROM movie WHERE second_genre_code IS NOT NULL ORDER BY id DESC LIMIT 1;");
        q.role = text_scalar(c, "SELECT second_genre_code FROM movie WHERE id=" + n(movie) + ";");
        pc::QueryPage page = pc::query_page(c, q);
        const std::string names = text_scalar(c, "SELECT a.name||', '||b.name FROM movie m JOIN genre a ON a.code=m.genre_code JOIN genre b ON b.code=m.second_genre_code WHERE m.id=" + n(movie) + ";");
        CHECK(page.ok && text_of(row_of(page, "id", movie), "genre_name") == names, "found by its second genre: " + page.error + " " + names);
        for (const char* kind : {"projects", "industry_projects", "pitches", "releases", "charts", "streaming_catalogue", "franchise_films", "showcase_items"}) (void)kind;
        CHECK(scalar(c, "SELECT count(*) FROM news_item WHERE (headline||COALESCE(body,'')) LIKE '% and % film%';") > 0, "the press says both");
        return true;
    }

    // =====================================================================
    // FP-007
    // =====================================================================

    bool fp007_casting(std::string& why)
    {
        ac::CareerService svc(fresh_dir("fp007"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t me = player_of(svc);
        REQUIRE(advance_days(svc, 200, why));
        ac::StudioArgs a;
        a.title = "Night Orchard";
        a.genre = "thriller";
        a.second_genre = "drama";
        const ac::CommandResult made = studio(svc, ac::StudioAction::CreateProject, a);
        CHECK(made.ok, made.error);
        const std::int64_t film = made.entity_id, lead = role_of(c, film, "lead_actor", 1);
        std::string e;
        const auto look = [&](std::int64_t role, const std::function<void(ac::CastingSearch&)>& change = {})
        {
            ac::CastingSearch s;
            s.role_id = role;
            if (change) change(s);
            ac::CastingDesk d;
            const auto from = std::chrono::steady_clock::now();
            if (!ac::casting_desk(c, me, state_of(svc).current_minute, s, d, &e)) d.role_id = -1;
            if (elapsed_ms(from) > 400) std::printf("  (slow: %.0f ms)\n", elapsed_ms(from));
            return d;
        };
        const ac::CastingDesk best = look(lead);
        CHECK(best.role_id == lead && best.people.size() == 24U && best.more && best.problem.empty() && best.from > state_of(svc).current_minute && best.until > best.from && best.making_minor > 0, "people for a part: " + e);
        for (std::size_t i = 0; i < best.people.size(); ++i)
        {
            const ac::Candidate& x = best.people[i];
            CHECK(x.problem.empty() && x.asks_minor == quote(svc, x.person_id, me, "lead_actor") && (i == 0 || x.fit <= best.people[i - 1].fit), "with their fee, the best first");
            CHECK(x.films == scalar(c, "SELECT count(DISTINCT mc.movie_id) FROM movie_credit mc JOIN public_release h ON h.movie_id=mc.movie_id WHERE mc.person_id=" + n(x.person_id) + ";") && x.kind_films <= x.films && x.age > 10, "with their films");
            bool busy = false;
            CHECK(ac::studio_detail::exclusive_conflict(c, x.person_id, best.from, best.until, film, busy, &e) && busy == (x.busy_until != 0) && busy == (x.later_days > 0), "free on the dates, or the page says until when they are not");
        }
        const ac::CastingDesk famous = look(lead, [](ac::CastingSearch& s) { s.order = ac::CastingOrder::MostFamous; }), cheap = look(lead, [](ac::CastingSearch& s) { s.order = ac::CastingOrder::LowestFee; }),
                              kind = look(lead, [](ac::CastingSearch& s) { s.order = ac::CastingOrder::KnowsTheKind; });
        CHECK(std::is_sorted(famous.people.begin(), famous.people.end(), [](const ac::Candidate& x, const ac::Candidate& y) { return x.fame > y.fame; }) && famous.people.front().fame >= best.people.front().fame, "the famous ones");
        CHECK(std::is_sorted(cheap.people.begin(), cheap.people.end(), [](const ac::Candidate& x, const ac::Candidate& y) { return x.asks_minor < y.asks_minor; }) && cheap.people.front().asks_minor <= best.people.back().asks_minor, "the modest ones");
        CHECK(std::is_sorted(kind.people.begin(), kind.people.end(), [](const ac::Candidate& x, const ac::Candidate& y) { return x.home_bp != y.home_bp ? x.home_bp > y.home_bp : x.kind_films > y.kind_films; }) && kind.people.front().home_bp > 0, "those who are at home in such films, then those who made most of them");
        // The most famous are not the best choice for a small film.
        CHECK(plan_shoot(svc, film, 0, 0, 0, ac::usual_days(0)).ok, "a small film");
        CHECK(look(lead).people.front().asks_minor < famous.people.front().asks_minor, "its best fit asks less than the greatest star");
        const std::int64_t limit = cheap.people.back().asks_minor;
        const ac::CastingDesk within = look(lead, [&](ac::CastingSearch& s) { s.most_fee_minor = limit; });
        CHECK(!within.people.empty() && std::all_of(within.people.begin(), within.people.end(), [&](const ac::Candidate& x) { return x.asks_minor <= limit; }), "within a limit");
        const std::int64_t home = home_market(svc);
        const ac::CastingDesk near = look(lead, [&](ac::CastingSearch& s) { s.market_id = home; });
        CHECK(!near.people.empty() && std::all_of(near.people.begin(), near.people.end(), [&](const ac::Candidate& x) { return x.market_code == near.people.front().market_code; }), "from one country");
        // People who work on another film first are in the list too, with the day the film would begin; a filter leaves them out (T7.14).
        const ac::CastingDesk all = look(lead, [](ac::CastingSearch& s) { s.count = 120; s.order = ac::CastingOrder::MostFamous; });
        const auto busy = std::find_if(all.people.begin(), all.people.end(), [](const ac::Candidate& x) { return x.busy_until != 0; });
        CHECK(busy != all.people.end() && busy->problem.empty() && busy->starts_at > all.starts_at && busy->later_days > 0, "somebody works on another film");
        const ac::CastingDesk at_once = look(lead, [](ac::CastingSearch& s) { s.count = 120; s.order = ac::CastingOrder::MostFamous; s.only_free = true; });
        CHECK(!at_once.people.empty() && std::all_of(at_once.people.begin(), at_once.people.end(), [](const ac::Candidate& x) { return x.busy_until == 0; }), "only who is free");
        ac::CastingDesk named = look(lead, [&](ac::CastingSearch& s) { s.name = busy->name; s.only_free = true; });
        CHECK(named.people.size() >= 1U && named.people.front().name == busy->name && named.people.front().busy_until == busy->busy_until, "found by name");
        CHECK(look(lead, [](ac::CastingSearch& s) { s.name = "50%_\\"; }).people.empty(), "signs in a name are only signs");
        for (const std::string kind_of : {"director", "writer", "cinematographer", "composer", "editor", "supporting_actor"})
        {
            const ac::CastingDesk d = look(role_of(c, film, kind_of, 1));
            CHECK(!d.people.empty() && d.role_kind == kind_of && (kind_of == "director" || std::none_of(d.people.begin(), d.people.end(), [](const ac::Candidate& x) { return x.share_likely; })), "people for a " + kind_of);
        }
        // An offer that waits, and a part that is taken.
        const ac::CommandResult asked = offer(svc, film, "lead_actor", 1, look(lead).people.front().person_id);
        CHECK(asked.ok && look(lead).problem.find("waits") != std::string::npos, "one offer at a time: " + asked.error + look(lead).problem);
        const std::string waiting = text_scalar(c, "SELECT p.name FROM talent_offer o JOIN person p ON p.id=o.person_id WHERE o.id=" + n(asked.entity_id) + ";");
        ac::CastingDesk rest = look(role_of(c, film, "lead_actor", 2), [&](ac::CastingSearch& s) { s.name = waiting; });
        CHECK(!rest.people.empty() && rest.people.front().problem.find("this film") != std::string::npos, "nobody plays two parts");
        CHECK(!ac::casting_desk(c, me, 0, ac::CastingSearch{role_of(c, scalar(c, "SELECT p.id FROM project p JOIN company o ON o.id=p.lead_company_id WHERE o.is_player=0 AND p.origin='career' LIMIT 1;"), "lead_actor", 1)}, rest, &e), "only for own films");
        // The chances that are shown, against the people as they are: ambition is spread evenly enough for them.
        const std::int64_t reputation = scalar(c, "SELECT reputation FROM company WHERE id=" + n(me) + ";");
        std::int64_t yes = 0, count = 0;
        core::random::RandomEngine rng(77U);
        SqliteConnection& db = c;
        std::vector<std::int64_t> ambitions;
        for (std::int64_t k = 0; k < 300; ++k)
        {
            const std::int64_t v = scalar(db, "SELECT value FROM person_attribute WHERE attribute_key='ambition' ORDER BY person_id,at_minute LIMIT 1 OFFSET " + n(k) + ";");
            if (v >= 0) ambitions.push_back(v);
        }
        for (const std::int64_t offered : {9'000, 10'000, 11'500})
        {
            yes = count = 0;
            for (int round = 0; round < 40; ++round)
            {
                for (const std::int64_t ambition : ambitions)
                {
                    const std::int64_t wants = offered - 10'000 + (reputation - 5'000) / 5 + ac::kOfferWillingness - (ambition - 5'000) / 10 + ac::uniform_i64(rng, -ac::kOfferNoise, ac::kOfferNoise);
                    yes += wants >= 0 ? 1 : 0;
                    ++count;
                }
            }
            const std::int64_t real = yes * 10'000 / count, shown = ac::chance_of_yes_bp(offered, reputation);
            CHECK(std::abs(real - shown) < 700, "the chance that is shown at " + n(offered) + ": " + n(shown) + ", really " + n(real));
        }
        return true;
    }

    // =====================================================================
    // FP-008
    // =====================================================================

    bool fp008_older_save(std::string& why)
    {
        const fs::path root = fresh_dir("fp008");
        std::string uuid, e;
        std::int64_t film = 0, made = 0, budget = 0;
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
            uuid = svc.open_uuid();
            made = create_project(svc, "Before the Plans", "drama", "low", why);
            REQUIRE(made != 0);
            REQUIRE(staff_core(svc, made, cheap_person(svc, "director"), cheap_person(svc, "writer"), cheap_person(svc, "actor"), why));
            for (int week = 0; week < 40 && stage_of(svc.writer(), made) == "development"; ++week)
            {
                (void)studio(svc, ac::StudioAction::Greenlight, project_args(made));
                REQUIRE(advance_days(svc, 7, why));
            }
            CHECK(stage_of(svc.writer(), made) != "development", "one film is being made");
            film = create_project(svc, "Still an Idea", "action", "mid", why);
            REQUIRE(film != 0);
            budget = scalar(svc.writer(), "SELECT production_budget_minor FROM project_plan WHERE project_id=" + n(film) + ";");
        }
        {
            SqliteConnection c;
            CHECK(c.open(plat::utf8_from_path(root / plat::path_from_utf8(uuid) / "career.sqlite3")), "open the file");
            REQUIRE(older_saves::remove_film_plan(c, &why));
            CHECK(scalar(c, "PRAGMA user_version;") == 24, "a file of schema 24");
            CHECK(c.execute(("UPDATE project_plan SET shooting_days=shooting_days+3 WHERE project_id=" + n(film) + ";").c_str()), "with the dates of its time");
        }
        ac::CareerService svc(root);
        CHECK(svc.open_career(uuid, &e), "open the older save: " + e);
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "PRAGMA user_version;") == 31 && scalar(c, "SELECT count(*) FROM rule_version WHERE id=37;") == 1, "upgraded to schema 25");
        CHECK(scalar(c, "SELECT count(*) FROM shoot_plan WHERE project_id=" + n(film) + " AND crew_level=2 AND sets_level=2 AND places_level=2 AND planned_at IS NULL;") == 1 && scalar(c, "SELECT count(*) FROM shoot_plan;") == 1,
              "the film that is only an idea has a plan now, the other one stays as it was");
        CHECK(scalar(c, "SELECT production_budget_minor FROM project_plan WHERE project_id=" + n(film) + ";") == budget && scalar(c, "SELECT shooting_days FROM project_plan WHERE project_id=" + n(film) + ";") == ac::usual_days(2), "of the size it had");
        CHECK(name_part(svc, role_of(c, film, "lead_actor", 1), "Captain Rao").ok && plan_shoot(svc, film, 1, 1, 2, ac::usual_days(1)).ok, "and can be planned");
        REQUIRE(produce(svc, made, why));
        CHECK(scalar(c, "SELECT count(*) FROM movie WHERE project_id=" + n(made) + " AND second_genre_code IS NULL;") == 1, "the older film is finished as ever");
        REQUIRE(advance_days(svc, 200, why));
        CHECK(scalar(c, "SELECT count(*) FROM project WHERE second_genre_code IS NOT NULL;") > 0, "rivals begin to mix");
        svc.close_career();
        CHECK(svc.open_career(uuid, &e) && scalar(svc.writer(), "SELECT count(*) FROM rule_version WHERE id=37;") == 1, "and it opens again");
        return true;
    }

    // =====================================================================
    // FP-009
    // =====================================================================

    bool fp009_repeatable(std::string& why)
    {
        const fs::path root = fresh_dir("fp009");
        std::uint64_t prints[2]{};
        for (int k = 0; k < 2; ++k)
        {
            ac::CareerService svc(root / (k == 0 ? "a" : "b"));
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 21U), why));
            ac::StudioArgs a;
            a.title = "Two Moons";
            a.genre = "science_fiction";
            a.second_genre = "horror";
            a.leads = 1;
            a.characters = {"Ripple"};
            const ac::CommandResult r = studio(svc, ac::StudioAction::CreateProject, a);
            CHECK(r.ok && plan_shoot(svc, r.entity_id, 1, 2, 0, ac::usual_days(1) + 5).ok, "a film: " + r.error);
            REQUIRE(staff_core(svc, r.entity_id, cheap_person(svc, "director"), cheap_person(svc, "writer"), cheap_person(svc, "actor"), why));
            REQUIRE(produce(svc, r.entity_id, why));
            prints[k] = fingerprint_of(svc);
            // The same order twice counts once.
            ac::CareerCommand c;
            c.command_id = "plan-once";
            c.kind = ac::CommandKind::Studio;
            c.studio_action = ac::StudioAction::CreateProject;
            c.studio.title = "Only Once";
            c.studio.genre = "drama";
            const ac::CommandResult one = svc.execute(c), two = svc.execute(c);
            CHECK(one.ok && two.ok && two.duplicate && one.result_json == two.result_json && scalar(svc.writer(), "SELECT count(*) FROM project WHERE working_title='Only Once';") == 1, "one order, one film");
        }
        CHECK(prints[0] == prints[1], "the same orders give the same world");
        // Orders that differ only in what is new are different orders; older ones keep their form.
        ac::StudioArgs a, b;
        a.title = b.title = "X";
        CHECK(ac::studio_action_canonical(ac::StudioAction::CreateProject, a).find("|n") == std::string::npos, "an order of older games keeps its form");
        b.second_genre = "comedy";
        CHECK(ac::studio_action_canonical(ac::StudioAction::CreateProject, a) != ac::studio_action_canonical(ac::StudioAction::CreateProject, b), "a second genre is part of the order");
        a.characters = {"ab", "c"};
        b = a;
        b.characters = {"a", "bc"};
        CHECK(ac::studio_action_canonical(ac::StudioAction::CreateProject, a) != ac::studio_action_canonical(ac::StudioAction::CreateProject, b), "so are the names");
        return true;
    }

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)(std::string&);
    };

    const TestCase kTests[] = {
        {"FP-001", "what a film costs, how large it is, what it looks like, and how two genres mix", fp001_arithmetic},
        {"FP-002", "a new film: two genres, its cast and its characters, and no budget", fp002_new_film},
        {"FP-003", "planning the shoot sets cost, size and dates, and keeps what was promised", fp003_plan},
        {"FP-004", "the money shows where the film needs it", fp004_making_shows},
        {"FP-005", "characters: names, credits, series, and the films of rivals", fp005_characters},
        {"FP-006", "mixes in the whole industry: audiences, juries, rights, pages and press", fp006_mixes},
        {"FP-007", "the casting page: who suits, who is free, what they ask and how likely they say yes", fp007_casting},
        {"FP-008", "a schema 24 save upgrades and can be planned", fp008_older_save},
        {"FP-009", "the same orders give the same world", fp009_repeatable},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_planning_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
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
    std::printf("\n%d/%d film planning tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
