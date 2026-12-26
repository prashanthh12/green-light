// T6.11 posters, teasers, songs and trailers (PB-001 ..): when each can be
// shown and what it costs, choosing, moving and calling off a day, attention on
// a crowded day, forgetting, songs and hits, late effects, older saves, and
// rival studios under the same rules.
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally ids (PB-001,PB-004) as argv[2].

#include "../../src/application/career/career_outcomes.h"
#include "../../src/application/career/career_service.h"
#include "../../src/application/career/career_world_builder.h"
#include "../../src/application/career/crew.h"
#include "../../src/application/career/publicity.h"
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
    // Films and what is shown of them
    // =====================================================================

    /** Offers a role at 150% of the fee and waits for the signature. */
    bool hire(ac::CareerService& svc, std::int64_t project, const std::string& kind, std::int64_t person, std::string& why)
    {
        const ac::CommandResult r = offer(svc, project, kind, 1, person);
        CHECK(r.ok, "offer " + kind + ": " + r.error_code + " " + r.error);
        REQUIRE(advance_days(svc, 8, why));
        CHECK(scalar(svc.writer(), "SELECT count(*) FROM talent_contract WHERE project_id=" + n(project) + " AND person_id=" + n(person) + " AND status='active';") == 1, kind + " signed");
        return true;
    }

    ac::CommandResult ask_effects(ac::CareerService& svc, std::int64_t project, std::int64_t level)
    {
        ac::StudioArgs a;
        a.project_id = project;
        a.level = level;
        return studio(svc, ac::StudioAction::AskEffects, a);
    }

    ac::CommandResult accept_effects(ac::CareerService& svc, std::int64_t bid)
    {
        ac::StudioArgs a;
        a.bid_id = bid;
        return studio(svc, ac::StudioAction::AcceptEffects, a);
    }

    std::vector<std::int64_t> ids(SqliteConnection& c, const std::string& sql)
    {
        std::vector<std::int64_t> out;
        const std::int64_t count = scalar(c, "SELECT count(*) FROM (" + sql + ");");
        for (std::int64_t i = 0; i < count; ++i) out.push_back(scalar(c, sql + " LIMIT 1 OFFSET " + n(i) + ";"));
        return out;
    }

    std::vector<std::int64_t> open_bids(SqliteConnection& c, std::int64_t project)
    {
        return ids(c, "SELECT b.id FROM effects_bid b JOIN effects_request r ON r.id=b.request_id WHERE r.project_id=" + n(project) + " AND b.status='open' ORDER BY b.price_minor,b.id");
    }

    /** Asks for prices and waits for them. */
    bool prices(ac::CareerService& svc, std::int64_t project, std::int64_t level, std::string& why)
    {
        const ac::CommandResult r = ask_effects(svc, project, level);
        CHECK(r.ok, "ask for effects: " + r.error_code + " " + r.error);
        REQUIRE(advance_days(svc, ac::kBidDaysHi + 1, why));
        CHECK(!open_bids(svc.writer(), project).empty(), "at least one company answers");
        return true;
    }

    /** Greenlights a film as soon as it has a script. */
    bool to_stage(ac::CareerService& svc, std::int64_t project, const std::string& wanted, std::string& why)
    {
        SqliteConnection& c = svc.writer();
        for (int d = 0; d < 700; ++d)
        {
            const std::string stage = stage_of(c, project);
            if (stage == wanted) return true;
            CHECK(stage != "cancelled" && stage != "suspended", "production stopped at " + stage);
            if (stage == "development" && scalar(c, "SELECT count(*) FROM script_revision WHERE project_id=" + n(project) + ";") > 0)
            {
                const ac::CommandResult r = studio(svc, ac::StudioAction::Greenlight, project_args(project));
                CHECK(r.ok || r.error_code == "schedule_conflict", "greenlight: " + r.error_code + " " + r.error);
            }
            REQUIRE(advance_days(svc, 1, why));
        }
        why = "never came to " + wanted;
        return false;
    }

    /** A film with director, writer and lead under contract. */
    bool staffed(ac::CareerService& svc, const std::string& genre, const std::string& tier, std::int64_t& project, std::string& why, std::uint32_t seed = 2026U, const std::string& home = "IND")
    {
        dc::CareerSetup s = setup(dc::WorldSize::Tiny, dc::CapitalTier::Major, seed);
        s.home_market_code = home;
        REQUIRE(create(svc, s, why));
        project = create_project(svc, "Copper Horizon", genre, tier, why);
        if (project == 0) return false;
        SqliteConnection& c = svc.writer();
        return staff_core(svc, project, free_person(c, "director"), free_person(c, "writer"), free_person(c, "actor"), why);
    }

    pc::QueryPage page(SqliteConnection& c, const std::string& kind, std::int64_t entity = 0, const std::string& role = std::string())
    {
        return pc::query_page(c, request(kind, entity, 0, role));
    }

    ac::CommandResult plan(ac::CareerService& svc, std::int64_t project, const std::string& kind, std::int64_t at = 0, const std::string& title = std::string(), std::int64_t item = 0)
    {
        ac::StudioArgs a;
        a.project_id = project;
        a.material = kind;
        a.release_at = at;
        a.title = title;
        a.item_id = item;
        return studio(svc, ac::StudioAction::PlanPublicity, a);
    }

    ac::CommandResult call_off(ac::CareerService& svc, std::int64_t item)
    {
        ac::StudioArgs a;
        a.item_id = item;
        return studio(svc, ac::StudioAction::CancelPublicity, a);
    }

    ac::PublicityOptions options(ac::CareerService& svc, std::int64_t project)
    {
        ac::PublicityOptions o;
        ac::publicity_options(svc.writer(), player_of(svc), project, state_of(svc).current_minute, o, nullptr);
        return o;
    }

    ac::PublicityOption option(ac::CareerService& svc, std::int64_t project, const std::string& kind, std::int64_t number = 1)
    {
        for (const ac::PublicityOption& x : options(svc, project).items)
        {
            if (x.kind == kind && x.number == number) return x;
        }
        return ac::PublicityOption{};
    }

    /** One value of the film's item that was not called off. */
    std::int64_t item(SqliteConnection& c, std::int64_t project, const std::string& kind, const std::string& what, std::int64_t number = 1)
    {
        return scalar(c, "SELECT COALESCE(" + what + ",-1) FROM publicity_item WHERE status<>'cancelled' AND project_id=" + n(project) + " AND kind='" + kind + "' AND number=" + n(number) + ";");
    }
    std::string status_of(SqliteConnection& c, std::int64_t project, const std::string& kind, std::int64_t number = 1)
    {
        return text_scalar(c, "SELECT status FROM publicity_item WHERE status<>'cancelled' AND project_id=" + n(project) + " AND kind='" + kind + "' AND number=" + n(number) + ";");
    }

    std::int64_t aware(SqliteConnection& c, std::int64_t project, std::int64_t market)
    {
        return scalar(c, "SELECT awareness FROM audience_snapshot WHERE project_id=" + n(project) + " AND market_id=" + n(market) + " ORDER BY id DESC LIMIT 1;");
    }
    std::int64_t hopes(SqliteConnection& c, std::int64_t project, std::int64_t market)
    {
        return scalar(c, "SELECT anticipation FROM audience_snapshot WHERE project_id=" + n(project) + " AND market_id=" + n(market) + " ORDER BY id DESC LIMIT 1;");
    }
    std::int64_t cash_of(ac::CareerService& svc)
    {
        SqliteConnection& c = svc.writer();
        std::int64_t cash = 0;
        std::string e;
        pc::available_cash(c, player_of(svc), text_scalar(c, "SELECT operating_currency FROM company WHERE id=" + n(player_of(svc)) + ";"), cash, &e);
        return cash;
    }

    /** A film with its team, a green light and an announcement; with a music director when asked. */
    bool announced(ac::CareerService& svc, const std::string& genre, const std::string& tier, std::int64_t& project, std::string& why, std::uint32_t seed = 2026U, const std::string& home = "IND", bool songs = false)
    {
        REQUIRE(staffed(svc, genre, tier, project, why, seed, home));
        if (songs) REQUIRE(hire(svc, project, "composer", free_person(svc.writer(), "composer"), why));
        REQUIRE(to_stage(svc, project, "preproduction", why));
        const ac::CommandResult r = studio(svc, ac::StudioAction::Announce, project_args(project));
        CHECK(r.ok, "announce: " + r.error);
        return true;
    }

    /** Waits until something can be shown at once; an incident during the shoot makes that later than planned. */
    bool until_open(ac::CareerService& svc, std::int64_t project, const std::string& kind, std::string& why)
    {
        for (int d = 0; d < 400; ++d)
        {
            const ac::PublicityOption o = option(svc, project, kind);
            if (o.status == "open" || (o.status == "planned" && o.problem.empty() && o.earliest <= state_of(svc).current_minute)) return true;
            CHECK(o.status == "waiting" || o.status == "planned", kind + " is " + o.status + ": " + o.problem);
            REQUIRE(advance_days(svc, 1, why));
        }
        why = kind + " never came";
        return false;
    }

    std::int64_t friday_after(std::int64_t minute)
    {
        std::int64_t day = cal::start_of_day(minute) + kDay;
        while (cal::weekday_from_minute(day) != 4U) day += kDay;
        return day;
    }

    /** Chooses the first distributor at home who takes the film. */
    ac::CommandResult open_on(ac::CareerService& svc, std::int64_t project, std::int64_t release_at)
    {
        SqliteConnection& c = svc.writer();
        ac::StudioArgs a;
        a.project_id = project;
        a.release_at = release_at;
        ac::CommandResult last;
        for (std::int64_t d : ids(c, "SELECT r.company_id FROM company_role r JOIN company co ON co.id=r.company_id WHERE r.role='distributor' AND co.status='active' ORDER BY r.company_id"))
        {
            a.assignments = {{home_market(svc), d}};
            last = studio(svc, ac::StudioAction::PlanRelease, a);
            if (last.ok) return last;
        }
        return last;
    }

    /** What must hold for everything that was ever shown, in every world at every moment. */
    bool check_publicity(SqliteConnection& c, std::string& why)
    {
        const std::string now = text_scalar(c, "SELECT current_minute FROM career;");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT 1 FROM publicity_item WHERE status<>'cancelled' GROUP BY project_id,kind,number HAVING count(*)>1);") == 0, "everything is shown once");
        CHECK(scalar(c, "SELECT count(*) FROM publicity_item WHERE status='released' AND release_at>" + now + ";") == 0, "nothing came out in the future");
        CHECK(scalar(c, "SELECT count(*) FROM publicity_item WHERE status='planned' AND release_at<" + now + ";") == 0, "no plan is left behind");
        CHECK(scalar(c, "SELECT count(*) FROM publicity_item i WHERE i.status='planned' AND NOT EXISTS(SELECT 1 FROM scheduled_event e WHERE e.kind='publicity.release' AND e.subject_id=i.id AND e.due_minute=i.release_at AND e.state='pending');") == 0,
              "every plan is in the calendar");
        CHECK(scalar(c, "SELECT count(*) FROM publicity_item i JOIN project p ON p.id=i.project_id JOIN company co ON co.id=i.company_id WHERE p.lead_company_id<>i.company_id OR co.home_market_id<>i.market_id;") == 0, "studios show their own films at home");
        CHECK(scalar(c,
                  "SELECT count(*) FROM publicity_item i JOIN project_plan pl ON pl.project_id=i.project_id WHERE i.status='released' AND (pl.announced_at IS NULL OR pl.announced_at>i.release_at);") == 0, "first a film is announced");
        CHECK(scalar(c, "SELECT count(*) FROM publicity_item i JOIN publicity_item x ON x.project_id=i.project_id AND x.status='released' WHERE i.status='released' AND i.release_at>=x.release_at AND i.id<>x.id AND "
                        "(CASE i.kind WHEN 'poster' THEN 1 WHEN 'teaser' THEN 2 WHEN 'trailer' THEN 3 WHEN 'final_trailer' THEN 4 ELSE 9 END)<(CASE x.kind WHEN 'poster' THEN 1 WHEN 'teaser' THEN 2 WHEN 'trailer' THEN 3 WHEN 'final_trailer' THEN 4 ELSE 0 END);") == 0,
              "step by step: poster, teaser, trailer, final trailer");
        CHECK(scalar(c, "SELECT count(*) FROM publicity_item i JOIN production_task t ON t.project_id=i.project_id AND t.kind='shooting' WHERE i.kind='trailer' AND i.status='released' AND (t.state<>'done' OR i.release_at<t.actual_end+" + n(ac::kTrailerCutDays) + "*1440);") == 0,
              "no trailer before the scenes are cut");
        CHECK(scalar(c, "SELECT count(*) FROM publicity_item i JOIN production_task t ON t.project_id=i.project_id AND t.kind='shooting' WHERE i.kind='teaser' AND i.status='released' AND i.release_at<=t.planned_start;") == 0, "no teaser before there are scenes");
        CHECK(scalar(c, "SELECT count(*) FROM publicity_item i JOIN effects_contract k ON k.project_id=i.project_id AND k.status='delivered' WHERE i.kind IN('trailer','final_trailer') AND i.status='released' AND i.release_at<k.ended_at;") == 0,
              "no trailer before its effects");
        CHECK(scalar(c, "SELECT count(*) FROM publicity_item i JOIN release_run r ON r.project_id=i.project_id AND r.kind='original' AND r.status IN('playing','completed') WHERE i.status='released' AND i.release_at>=r.release_at;") == 0, "nothing after the opening");
        CHECK(scalar(c, "SELECT count(*) FROM publicity_item i JOIN release_run r ON r.project_id=i.project_id AND r.kind='original' AND r.status IN('playing','completed') WHERE i.kind='final_trailer' AND i.status='released' AND r.release_at-i.release_at NOT BETWEEN " +
                            n((ac::kFinalTrailerUntil - 1) * kDay) + " AND " + n((ac::kFinalTrailerFrom + 1) * kDay) + ";") == 0, "the final trailer comes out in the last weeks");
        CHECK(scalar(c, "SELECT count(*) FROM publicity_item f JOIN publicity_item t ON t.project_id=f.project_id AND t.kind='trailer' AND t.status='released' WHERE f.kind='final_trailer' AND f.status='released' AND f.release_at<t.release_at+" +
                            n((ac::kBetweenTrailers - 1) * kDay) + ";") == 0, "two weeks between the trailers");
        CHECK(scalar(c, "SELECT count(*) FROM publicity_item i WHERE i.kind='song' AND i.status='released' AND NOT EXISTS(SELECT 1 FROM talent_contract k JOIN project_role r ON r.id=k.project_role_id WHERE r.project_id=i.project_id AND r.role_kind='composer' AND k.person_id=i.person_id);") == 0,
              "songs are written by the film's music director");
        CHECK(scalar(c, "SELECT count(*) FROM publicity_item i JOIN talent_contract k ON k.project_id=i.project_id AND k.person_id=i.person_id JOIN project_role r ON r.id=k.project_role_id AND r.role_kind='composer' JOIN production_task t ON t.project_id=i.project_id AND t.kind='postproduction' "
                        "WHERE i.kind='song' AND i.status='released' AND i.release_at<min(k.signed_at+(" + n(ac::kFirstSongDays) + "+(i.number-1)*" + n(ac::kNextSongDays) + ")*1440,t.planned_end);") == 0, "and take their time");
        CHECK(scalar(c, "SELECT count(*) FROM publicity_item i WHERE i.status='released' AND i.cost_minor<>(SELECT COALESCE(sum(l.debit_minor),0) FROM journal_entry e JOIN journal_line l ON l.entry_id=e.id "
                        "WHERE e.company_id=i.company_id AND e.source_key=CASE i.kind WHEN 'trailer' THEN 'trailer:'||i.project_id ELSE 'publicity:'||i.id END);") == 0, "everything shown was paid, and nothing else");
        CHECK(scalar(c, "SELECT count(*) FROM journal_entry e WHERE e.source_key LIKE 'publicity:%' AND NOT EXISTS(SELECT 1 FROM publicity_item i WHERE i.id=CAST(substr(e.source_key,11) AS INTEGER) AND i.status='released');") == 0, "nobody pays for what was called off");
        CHECK(scalar(c, "SELECT count(*) FROM publicity_item WHERE status='cancelled' AND note='';") == 0, "every change of plans has its reason");
        CHECK(scalar(c, "SELECT count(*) FROM publicity_item WHERE status='released' AND attention_bp NOT BETWEEN " + n(ac::kLeastAttentionBp) + " AND 10000;") == 0, "always some attention");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT entry_id FROM journal_line GROUP BY entry_id HAVING sum(debit_minor)<>sum(credit_minor));") == 0, "every journal entry balanced");
        CHECK(scalar(c, "SELECT count(*) FROM pragma_foreign_key_check;") == 0, "nothing points nowhere");
        return true;
    }

    // =====================================================================
    // Tests
    // =====================================================================

    bool pb001_rules(std::string& why)
    {
        CHECK(pc::latest_career_schema_version() == 24, "migration 024 is the latest");
        // Songs: many where film music is loved, more for a musical.
        CHECK(ac::songs_of_film("IND", "romance") == 5 && ac::songs_of_film("IND", "musical") == 6 && ac::songs_of_film("USA", "drama") == 2, "how many songs a film has: " + n(ac::songs_of_film("USA", "drama")));
        for (const char* market : {"IND", "USA", "GBR", "JPN", "NGA", "FRA", "CHN", "BRA"})
        {
            CHECK(ac::songs_of_film(market, "musical") == ac::songs_of_film(market, "horror") + 1 && ac::songs_of_film(market, "horror") >= 2 && ac::songs_of_film(market, "musical") <= 8, std::string("songs in ") + market);
        }
        const std::int64_t india = ac::music_matters_bp("IND"), usa = ac::music_matters_bp("USA"), love = ac::music_genre_bp("romance"), horror = ac::music_genre_bp("horror");
        std::int64_t before = -1;
        for (std::int64_t r = 0; r <= 10'000; r += 100)
        {
            const std::int64_t gain = ac::song_awareness(r, india, love, 1);
            CHECK(gain >= before && gain <= ac::kSongMostAwareness, "a better song never does less");
            CHECK(ac::song_awareness(r, usa, love, 1) <= gain && ac::song_awareness(r, india, horror, 1) <= gain, "it counts most in India and in a love story");
            for (std::int64_t k = 2; k <= 8; ++k) CHECK(ac::song_awareness(r, india, love, k) <= ac::song_awareness(r, india, love, k - 1), "the first songs are heard most");
            before = gain;
        }
        CHECK(ac::song_awareness(ac::kHitSong, india, love, 1) > ac::song_awareness(ac::kHitSong - 1, india, love, 1) * 3 / 2, "a hit is something else");
        // Attention: nobody else, somebody else, everybody at once.
        CHECK(ac::attention_bp(0, 0) == 10'000 && ac::attention_bp(5'000, 0) == 10'000, "all of it on a quiet day");
        for (std::int64_t own : {0, 1'000, 4'000, 9'000})
        {
            std::int64_t last = 10'000;
            for (std::int64_t crowd = 0; crowd <= 60'000; crowd += 500)
            {
                const std::int64_t left = ac::attention_bp(own, crowd);
                CHECK(left <= last && left >= ac::kLeastAttentionBp && left <= ac::attention_bp(own + 1'000, crowd), "less for a crowd, more for a film people know");
                last = left;
            }
            CHECK(last == ac::kLeastAttentionBp, "but never less than half");
        }
        std::int64_t step = 0;
        for (const char* kind : {"poster", "teaser", "trailer", "final_trailer"})
        {
            const ac::PublicityRule* r = ac::publicity_rule(kind);
            CHECK(r != nullptr && r->step == ++step, std::string("in this order: ") + kind);
        }
        CHECK(ac::publicity_rule("song") != nullptr && ac::publicity_rule("song")->step == 0 && ac::publicity_rule("billboard") == nullptr, "songs whenever they are ready, and nothing else");
        return true;
    }

    bool pb002_older_save(std::string& why)
    {
        // A career with a film being shot, without anything of T6.11, in the tables of schema 18.
        const fs::path root = fresh_dir("pb002");
        ac::CareerService svc(root);
        std::int64_t project = 0;
        REQUIRE(announced(svc, "romance", "mid", project, why, 2026U, "IND", true));
        REQUIRE(to_stage(svc, project, "shooting", why));
        REQUIRE(advance_days(svc, 20, why));
        const std::string uuid = svc.open_uuid();
        const std::int64_t now = state_of(svc).current_minute;
        svc.close_career();
        std::string path = plat::utf8_from_path(root / uuid / "career.sqlite3"), e;
        REQUIRE(older_saves::remove_publicity_from<SqliteConnection>(path, &why));

        const fs::path old_root = fresh_dir("pb002_18");
        fs::create_directories(old_root / uuid);
        {
            SqliteConnection t;
            CHECK(t.open(plat::utf8_from_path(old_root / uuid / "career.sqlite3")), "open target");
            persistence::sqlite::apply_sqlite_configuration(t, persistence::sqlite::SqliteDatabaseConfig::delete_full(), nullptr, &e);
            std::vector<pc::Migration> before(pc::career_migrations().begin(), pc::career_migrations().begin() + 18);
            CHECK(pc::migrate_career_database(t, before, std::string(), nullptr, &e), "migrate to 18: " + e);
            CHECK(t.execute("PRAGMA foreign_keys=OFF;") && t.execute(("ATTACH '" + path + "' AS src;").c_str()) && t.execute("BEGIN;"), "attach: " + t.last_error());
            std::vector<std::string> triggers;
            CHECK(older_saves::take_triggers(t, triggers), "triggers");
            const std::int64_t tables = scalar(t, "SELECT count(*) FROM main.sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%' AND name<>'migration_history';");
            for (std::int64_t i = 0; i < tables; ++i)
            {
                const std::string name = text_scalar(t, "SELECT name FROM main.sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%' AND name<>'migration_history' ORDER BY name LIMIT 1 OFFSET " + n(i) + ";");
                const std::string cols = text_scalar(t, "SELECT group_concat(name,',') FROM (SELECT name FROM pragma_table_info('" + name + "') ORDER BY cid);");
                CHECK(t.execute(("DELETE FROM main." + name + ";").c_str()) && t.execute(("INSERT INTO main." + name + "(" + cols + ") SELECT " + cols + " FROM src." + name + ";").c_str()), "copy " + name + ": " + t.last_error());
            }
            for (const std::string& sql : triggers) CHECK(t.execute(sql.c_str()), "trigger: " + t.last_error());
            CHECK(t.execute("COMMIT;") && scalar(t, "SELECT count(*) FROM pragma_foreign_key_check;") == 0 && scalar(t, "PRAGMA user_version;") == 18, "a consistent schema 18 save");
        }
        SqliteConnection source;
        CHECK(source.open(path), "source");
        const std::string digest = "SELECT (SELECT count(*)||'/'||sum(awareness)||'/'||sum(anticipation) FROM audience_snapshot)||':'||(SELECT count(*)||'/'||sum(spent_minor) FROM campaign)||':'||(SELECT count(*) FROM project)||':'||"
                                   "(SELECT count(*)||'/'||COALESCE(sum(trailer_at),0) FROM project_plan)||':'||(SELECT count(*)||'/'||sum(debit_minor) FROM journal_line);";
        const std::string kept = text_scalar(source, digest);
        const std::int64_t trailers = scalar(source, "SELECT count(*) FROM project_plan WHERE trailer_at IS NOT NULL;");
        source.close();

        ac::CareerService old(old_root);
        CHECK(old.open_career(uuid, &e), "open older save: " + e);
        SqliteConnection& c = old.writer();
        CHECK(scalar(c, "PRAGMA user_version;") == 24 && state_of(old).current_minute == now, "upgraded to schema 24, at the same minute");
        CHECK(text_scalar(c, digest) == kept, "everything is as it was: " + kept + " / " + text_scalar(c, digest));
        CHECK(text_scalar(c, "SELECT version||'/'||status FROM rule_version WHERE id=32;") == "t6-publicity-1/provisional" && scalar(c, "SELECT count(*) FROM publicity_item;") == 0, "the rules are there, and nothing has been shown");
        CHECK(option(old, project, "teaser").status == "open" && option(old, project, "trailer").status == "waiting" && option(old, project, "song").status == "open", "a film in the making can use all of it");
        CHECK(plan(old, project, "teaser").ok && plan(old, project, "song").ok, "and does");
        REQUIRE(advance_days(old, 200, why));
        CHECK(scalar(c, "SELECT count(*) FROM publicity_item WHERE status='released' AND company_id<>" + n(player_of(old)) + ";") > 10, "rival studios have started too");
        // A film whose trailer came out before the upgrade does not get another one.
        CHECK(trailers == 0 || scalar(c, "SELECT count(*) FROM project_plan pl JOIN publicity_item i ON i.project_id=pl.project_id AND i.kind='trailer' AND i.status='released' WHERE pl.trailer_at<" + n(now) + ";") == 0, "one first trailer for a film");
        return check_publicity(c, why);
    }

    bool pb003_when(std::string& why)
    {
        ac::CareerService svc(fresh_dir("pb003"));
        std::int64_t project = 0;
        REQUIRE(staffed(svc, "drama", "mid", project, why));
        SqliteConnection& c = svc.writer();
        for (const char* kind : {"poster", "teaser", "song", "trailer", "final_trailer"}) CHECK(!plan(svc, project, kind).ok, std::string("nothing is shown of a script: ") + kind);
        CHECK(options(svc, project).problem.find("green light") != std::string::npos, "and the page says why");
        REQUIRE(to_stage(svc, project, "preproduction", why));
        CHECK(plan(svc, project, "poster").error_code == "invalid_stage" && options(svc, project).problem.find("Announce") != std::string::npos, "first it is announced");
        CHECK(studio(svc, ac::StudioAction::Announce, project_args(project)).ok, "announce");
        const std::int64_t rival_film = scalar(c, "SELECT id FROM project WHERE lead_company_id<>" + n(player_of(svc)) + " AND stage NOT IN('development','cancelled','released','catalogue') ORDER BY id LIMIT 1;");
        CHECK(rival_film <= 0 || plan(svc, rival_film, "poster").error_code == "not_owner", "only for films of your own");
        CHECK(!plan(svc, project, "billboard").ok && !plan(svc, 999'999, "poster").ok, "nothing unknown");
        CHECK(!plan(svc, project, "song").ok && option(svc, project, "song").status == "blocked", "no songs without a music director");

        // The poster at once: pictures of the stars are enough.
        const std::int64_t home = home_market(svc), known = aware(c, project, home), money = cash_of(svc), price = option(svc, project, "poster").cost_minor;
        const std::int64_t budget = scalar(c, "SELECT production_budget_minor FROM project_plan WHERE project_id=" + n(project) + ";");
        const ac::CommandResult poster = plan(svc, project, "poster");
        CHECK(poster.ok, "poster: " + poster.error);
        CHECK(money - cash_of(svc) == price && price >= budget / 1'000 && item(c, project, "poster", "cost_minor") == price, "the price that was named: " + n(price));
        CHECK(aware(c, project, home) == known + item(c, project, "poster", "awareness_gain") && item(c, project, "poster", "awareness_gain") >= ac::kPosterAwareness, "more people know the film");
        CHECK(text_scalar(c, "SELECT source FROM audience_snapshot WHERE project_id=" + n(project) + " ORDER BY id DESC LIMIT 1;") == "poster", "and it says where from");
        CHECK(!plan(svc, project, "poster").ok, "one poster for a film");

        // Each of the others waits until there is something to show, and comes on the first day it can.
        const ac::PublicityOption teaser = option(svc, project, "teaser"), trailer = option(svc, project, "trailer"), last = option(svc, project, "final_trailer");
        CHECK(teaser.status == "waiting" && trailer.status == "waiting" && last.status == "blocked", "teaser and trailer wait: " + teaser.status + "/" + trailer.status + "/" + last.status);
        CHECK(!plan(svc, project, "teaser").ok && !plan(svc, project, "teaser", teaser.earliest - kDay).ok && !plan(svc, project, "trailer", trailer.earliest - kDay).ok, "not a day before");
        const std::int64_t from = scalar(c, "SELECT planned_start FROM production_task WHERE project_id=" + n(project) + " AND kind='shooting';"), until = scalar(c, "SELECT planned_end FROM production_task WHERE project_id=" + n(project) + " AND kind='shooting';");
        CHECK(teaser.earliest >= from + (until - from) * ac::kTeaserShotPct / 100 && teaser.earliest < from + (until - from) * ac::kTeaserShotPct / 100 + kDay, "a third of the film is shot");
        CHECK(trailer.earliest >= until + ac::kTrailerCutDays * kDay && trailer.earliest < until + (ac::kTrailerCutDays + 1) * kDay, "two weeks after the last day of shooting");
        CHECK(plan(svc, project, "teaser", teaser.earliest).ok && plan(svc, project, "trailer", trailer.earliest).ok, "on that day it can");
        const std::pair<ac::PublicityOption, const char*> plans[] = {{teaser, "shooting"}, {trailer, "postproduction"}};
        for (const auto& [wanted, stage] : plans)
        {
            REQUIRE(advance_to(svc, wanted.earliest + 60, why));
            for (int d = 0; d < 60 && status_of(c, project, wanted.kind) != "released"; ++d) REQUIRE(advance_days(svc, 1, why)); // the shoot can be late
            const std::int64_t came = item(c, project, wanted.kind, "release_at"), late = item(c, project, wanted.kind, "moved_days");
            CHECK(status_of(c, project, wanted.kind) == "released" && stage_of(c, project) == stage, "the " + wanted.kind + " is out during " + stage + ", not " + stage_of(c, project));
            CHECK(came == wanted.earliest + late * kDay && (late == 0 || scalar(c, "SELECT sum(delay_days) FROM production_incident WHERE project_id=" + n(project) + ";") > 0), "on its day, or as much later as the shoot: " + n(late));
        }
        CHECK(scalar(c, "SELECT trailer_at FROM project_plan WHERE project_id=" + n(project) + ";") == item(c, project, "trailer", "release_at"), "the film knows its trailer is out");
        CHECK(inbox_count(c, "publicity.out") == 2, "a letter for each of them");
        CHECK(scalar(c, "SELECT count(*) FROM campaign WHERE project_id=" + n(project) + " AND kind='trailer';") == 1, "the trailer is in the list of campaigns");
        return check_publicity(c, why);
    }

    bool pb004_order(std::string& why)
    {
        ac::CareerService svc(fresh_dir("pb004"));
        std::int64_t project = 0;
        REQUIRE(announced(svc, "action", "low", project, why));
        SqliteConnection& c = svc.writer();
        const std::int64_t teaser = option(svc, project, "teaser").earliest, trailer = option(svc, project, "trailer").earliest;
        CHECK(plan(svc, project, "trailer", trailer + 70 * kDay).ok, "the trailer has its day");
        CHECK(!plan(svc, project, "teaser", trailer + 70 * kDay).ok && !plan(svc, project, "teaser", trailer + 72 * kDay).ok, "no teaser on or after it");
        CHECK(option(svc, project, "teaser").latest.value_or(0) == trailer + 69 * kDay, "the day before is the last one");
        CHECK(plan(svc, project, "teaser", trailer + 69 * kDay).ok, "that one it can be");
        CHECK(!plan(svc, project, "trailer", trailer + 68 * kDay, "", item(c, project, "trailer", "id")).ok && plan(svc, project, "trailer", trailer + 71 * kDay, "", item(c, project, "trailer", "id")).ok, "and the trailer stays behind it");
        CHECK(plan(svc, project, "poster", trailer + 68 * kDay).ok, "the poster before both");
        // The trailer at once: what was planned before it has lost its point.
        ac::CommandResult now;
        for (int d = 0; d < 300 && !now.ok; ++d)
        {
            REQUIRE(advance_days(svc, 1, why));
            now = plan(svc, project, "trailer");
        }
        CHECK(teaser < trailer && now.ok && state_of(svc).current_minute >= cal::start_of_day(trailer) && state_of(svc).current_minute < trailer + 60 * kDay,
              "as soon as there is one: " + n((state_of(svc).current_minute - trailer) / kDay) + " days after the first guess, teaser " + n((teaser - trailer) / kDay) + " " + now.error);
        CHECK(status_of(c, project, "trailer") == "released" && status_of(c, project, "teaser").empty() && status_of(c, project, "poster").empty(), "the teaser and the poster are called off");
        CHECK(scalar(c, "SELECT count(*) FROM publicity_item WHERE project_id=" + n(project) + " AND status='cancelled' AND note LIKE '%trailer came out first%';") == 2, "with the reason");
        CHECK(!plan(svc, project, "teaser").ok && !plan(svc, project, "poster").ok && option(svc, project, "teaser").status == "blocked", "and it is too late for them");
        const std::int64_t money = cash_of(svc);
        REQUIRE(advance_days(svc, 14, why));
        CHECK(scalar(c, "SELECT count(*) FROM journal_entry WHERE company_id=" + n(player_of(svc)) + " AND source_key LIKE 'publicity:%';") == 0 && money > 0, "what was called off costs nothing");
        CHECK(!c.execute(("UPDATE publicity_item SET reaction=9999 WHERE project_id=" + n(project) + " AND status='released';").c_str()) && !c.execute(("DELETE FROM publicity_item WHERE project_id=" + n(project) + ";").c_str()), "what was shown never changes");
        return check_publicity(c, why);
    }

    bool pb005_days(std::string& why)
    {
        ac::CareerService svc(fresh_dir("pb005"));
        std::int64_t project = 0;
        REQUIRE(announced(svc, "comedy", "low", project, why));
        SqliteConnection& c = svc.writer();
        const std::int64_t now = state_of(svc).current_minute;
        CHECK(!plan(svc, project, "poster", now).ok && !plan(svc, project, "poster", now - 3 * kDay).ok && !plan(svc, project, "poster", now + (ac::kPlanAheadDays + 5) * kDay).ok, "from tomorrow on, and not for ever");
        ac::CommandResult r = plan(svc, project, "poster", now + 10 * kDay);
        CHECK(r.ok && item(c, project, "poster", "release_at") == cal::start_of_day(now + 10 * kDay) + ac::kPublicityHour * 60, "in the morning of the day");
        const std::int64_t id = r.entity_id, money = cash_of(svc);
        const auto in_calendar = [&]() { return page(c, "events").rows; };
        const auto count = [&]() { std::int64_t k = 0; for (const pc::QueryRow& x : in_calendar()) k += text_of(x, "kind") == "publicity.release" ? 1 : 0; return k; };
        CHECK(count() == 1, "one entry in the calendar");
        CHECK(plan(svc, project, "poster", now + 5 * kDay, "", id).ok && plan(svc, project, "poster", now + 12 * kDay).ok && plan(svc, project, "poster", now + 7 * kDay, "", id).ok, "moved to and fro");
        CHECK(count() == 1 && item(c, project, "poster", "id") == id, "still one plan and one entry");
        REQUIRE(advance_to(svc, cal::start_of_day(now + 5 * kDay) + 20 * 60, why));
        CHECK(status_of(c, project, "poster") == "planned" && cash_of(svc) == money, "nothing on the day it was moved from");
        CHECK(call_off(svc, id).ok && !call_off(svc, id).ok && !call_off(svc, 999'999).ok && status_of(c, project, "poster").empty(), "called off");
        REQUIRE(advance_days(svc, 10, why));
        CHECK(cash_of(svc) == money && inbox_count(c, "publicity.out") == 0 && count() == 0, "nothing came out and nothing was paid");
        const std::int64_t theirs = scalar(c, "SELECT COALESCE(min(id),0) FROM publicity_item WHERE status='planned' AND company_id<>" + n(player_of(svc)) + ";");
        CHECK(theirs == 0 || call_off(svc, theirs).error_code == "not_owner", "plans of others are theirs");

        // Without the money for it, nothing is shown.
        CHECK(plan(svc, project, "poster", state_of(svc).current_minute + 3 * kDay).ok, "planned again");
        const std::int64_t account = scalar(c, "SELECT id FROM account WHERE company_id=" + n(player_of(svc)) + " AND code='1000';");
        const std::string currency = text_scalar(c, "SELECT operating_currency FROM company WHERE id=" + n(player_of(svc)) + ";");
        std::string e;
        const std::int64_t rest = cash_of(svc) - 1'000;
        CHECK(account > 0 && pc::pay_expense(c, player_of(svc), currency, pc::kAccountMarketing, rest, "test:spend", "test", "Spent elsewhere", state_of(svc).current_minute, std::nullopt, nullptr, &e), "spend it: " + e);
        REQUIRE(advance_days(svc, 5, why));
        CHECK(status_of(c, project, "poster").empty() && inbox_count(c, "publicity.off") == 1 && scalar(c, "SELECT count(*) FROM publicity_item WHERE project_id=" + n(project) + " AND note LIKE '%not enough money%';") == 1, "called off, and a letter says why");
        return check_publicity(c, why);
    }

    bool pb006_songs(std::string& why)
    {
        // The same film with a gifted and with a weak music director, in India and in the United States.
        std::map<std::string, std::int64_t> gain, value, heard;
        for (const char* home : {"IND", "USA"})
        {
            for (std::int64_t craft : {9'500, 500})
            {
                const std::string key = std::string(home) + (craft > 5'000 ? "+" : "-");
                ac::CareerService svc(fresh_dir("pb006" + key));
                std::int64_t project = 0;
                REQUIRE(announced(svc, "romance", "mid", project, why, 2026U, home, true));
                SqliteConnection& c = svc.writer();
                const std::int64_t composer = scalar(c, "SELECT k.person_id FROM talent_contract k JOIN project_role r ON r.id=k.project_role_id WHERE r.project_id=" + n(project) + " AND r.role_kind='composer';");
                CHECK(set_attr(c, composer, "craft", craft), "craft");
                const std::int64_t songs = options(svc, project).songs_total, signed_at = scalar(c, "SELECT signed_at FROM talent_contract WHERE project_id=" + n(project) + " AND person_id=" + n(composer) + ";");
                CHECK(songs == ac::songs_of_film(home, "romance") && !options(svc, project).composer.empty(), "so many songs: " + n(songs));
                std::int64_t out = 0;
                for (int d = 0; d < 400 && out < songs; ++d)
                {
                    const ac::PublicityOption next = option(svc, project, "song", out + 1);
                    CHECK(!next.title.empty(), "every song has a name");
                    if (next.status != "open")
                    {
                        CHECK(next.status == "waiting" && !plan(svc, project, "song").ok && next.waits_for.find("still working") != std::string::npos, "not before it is written: " + next.status);
                        REQUIRE(advance_days(svc, 1, why));
                        continue;
                    }
                    CHECK(state_of(svc).current_minute >= std::min(signed_at + (ac::kFirstSongDays + out * ac::kNextSongDays) * kDay, scalar(c, "SELECT planned_end FROM production_task WHERE project_id=" + n(project) + " AND kind='postproduction';")), "it takes its time");
                    const ac::CommandResult r = plan(svc, project, "song", 0, out == 0 ? "  Ink on the River " : "");
                    CHECK(r.ok, "song: " + r.error);
                    ++out;
                }
                CHECK(out == songs && !plan(svc, project, "song").ok, "all of them, and no more");
                CHECK(text_scalar(c, "SELECT title FROM publicity_item WHERE project_id=" + n(project) + " AND kind='song' AND number=1;") == "Ink on the River" && scalar(c, "SELECT count(DISTINCT title) FROM publicity_item WHERE project_id=" + n(project) + " AND kind='song';") == songs, "names of their own");
                CHECK(!plan(svc, project, "song", 0, std::string(70, 'x')).ok, "no endless name");
                gain[key] = scalar(c, "SELECT sum(awareness_gain) FROM publicity_item WHERE project_id=" + n(project) + " AND kind='song';");
                heard[key] = scalar(c, "SELECT max(listeners)*1000/(SELECT population FROM market_snapshot WHERE market_id=" + n(home_market(svc)) + " ORDER BY at_minute DESC LIMIT 1) FROM publicity_item WHERE project_id=" + n(project) + " AND kind='song';");
                std::string e;
                CHECK(ac::songs_value_bp(c, project, value[key], &e), e);
                std::int64_t unheard = -1;
                CHECK(ac::songs_unheard_bp(c, project, unheard, &e) && unheard == 0, "the whole soundtrack is known");
                const pc::QueryPage by = page(c, "publicity", composer, "person");
                CHECK(by.ok && static_cast<std::int64_t>(by.rows.size()) >= songs && int_of(by.rows.front(), "listeners") > 0, "the music director's page lists them");
                REQUIRE(check_publicity(c, why));
            }
        }
        const std::string seen = "IND " + n(gain["IND+"]) + "/" + n(gain["IND-"]) + " USA " + n(gain["USA+"]) + "/" + n(gain["USA-"]) + " value " + n(value["IND+"]) + "/" + n(value["IND-"]) + " heard " + n(heard["IND+"]) + "/" + n(heard["IND-"]) + "/" + n(heard["USA+"]);
        CHECK(gain["IND+"] > gain["IND-"] * 2 && gain["USA+"] > gain["USA-"], "good songs do more: " + seen);
        CHECK(gain["IND+"] > gain["USA+"] * 3, "songs count most in India: " + seen);
        CHECK(value["IND+"] > 10'000 && value["IND+"] <= 10'000 + ac::kSongsMostValueBp && value["IND-"] < value["IND+"], "hits raise what the music is worth: " + seen);
        CHECK(heard["IND+"] > heard["IND-"] && heard["IND+"] <= 200 && heard["IND+"] > heard["USA+"], "heard by many, not by everybody: " + seen);
        return true;
    }

    bool pb007_effects(std::string& why)
    {
        // A trailer planned for the first possible day, and an effects company that is late.
        std::int64_t moved = 0;
        for (std::uint32_t seed = 1; seed <= 4U; ++seed)
        {
            ac::CareerService svc(fresh_dir("pb007_" + n(seed)));
            std::int64_t project = 0;
            REQUIRE(announced(svc, "action", "low", project, why, seed));
            SqliteConnection& c = svc.writer();
            const std::int64_t without = option(svc, project, "trailer").earliest;
            REQUIRE(prices(svc, project, 1, why));
            CHECK(c.execute("UPDATE effects_house SET reliability=0;") && accept_effects(svc, open_bids(c, project).front()).ok, "sign");
            const ac::PublicityOption o = option(svc, project, "trailer");
            CHECK(o.earliest >= without && (o.earliest == without || o.waits_for.find("effects") != std::string::npos), "the trailer waits for them");
            CHECK(plan(svc, project, "trailer", o.earliest).ok, "planned for the first day");
            REQUIRE(to_stage(svc, project, "release_ready", why));
            REQUIRE(advance_days(svc, 3, why));
            CHECK(status_of(c, project, "trailer") == "released" && item(c, project, "trailer", "release_at") >= scalar(c, "SELECT ended_at FROM effects_contract WHERE project_id=" + n(project) + ";"), "it came out after the effects were done");
            const std::int64_t days_later = item(c, project, "trailer", "moved_days");
            CHECK(inbox_count(c, "publicity.moved") > 0 == (days_later > 0) && (days_later > 0) == (item(c, project, "trailer", "release_at") > o.earliest), "a letter when it has to wait: " + n(days_later));
            moved += days_later > 0 ? 1 : 0;
            REQUIRE(check_publicity(c, why));
        }
        CHECK(moved >= 1, "late effects move a trailer");
        return true;
    }

    bool pb008_final(std::string& why)
    {
        ac::CareerService svc(fresh_dir("pb008"));
        std::int64_t project = 0;
        REQUIRE(announced(svc, "thriller", "mid", project, why));
        SqliteConnection& c = svc.writer();
        REQUIRE(produce(svc, project, why));
        CHECK(!plan(svc, project, "final_trailer").ok && option(svc, project, "final_trailer").problem.find("opening") != std::string::npos, "it needs an opening");
        // The old command still shows the trailer at once.
        const std::int64_t home = home_market(svc), known = aware(c, project, home), looked = hopes(c, project, home);
        const ac::CommandResult old = studio(svc, ac::StudioAction::ReleaseTrailer, project_args(project));
        CHECK(old.ok && old.entity_id == project && status_of(c, project, "trailer") == "released" && old.detail_json.find("\"cost_minor\"") != std::string::npos && old.detail_json.find("\"anticipation_change\"") != std::string::npos, "the trailer at once: " + old.error);
        CHECK(aware(c, project, home) == known + item(c, project, "trailer", "awareness_gain") && hopes(c, project, home) == looked + item(c, project, "trailer", "anticipation_gain"), "people have seen it");
        CHECK(!studio(svc, ac::StudioAction::ReleaseTrailer, project_args(project)).ok && !plan(svc, project, "trailer").ok, "only once");
        const std::int64_t now = state_of(svc).current_minute;
        const ac::CommandResult opening = open_on(svc, project, friday_after(now + 90 * kDay));
        CHECK(opening.ok, "plan the opening: " + opening.error_code + " " + opening.error);
        const std::int64_t at = scalar(c, "SELECT release_at FROM release_run WHERE project_id=" + n(project) + " AND status='planned';");
        const ac::PublicityOption last = option(svc, project, "final_trailer");
        CHECK(last.status == "waiting" && last.earliest >= at - ac::kFinalTrailerFrom * kDay && last.earliest < at - (ac::kFinalTrailerFrom - 1) * kDay && last.latest.value_or(0) == at - ac::kFinalTrailerUntil * kDay, "in the last eight weeks");
        CHECK(last.suggested_at >= last.earliest && last.suggested_at <= *last.latest, "the studio's people would choose a day in between");
        CHECK(!plan(svc, project, "final_trailer", last.earliest - kDay).ok && !plan(svc, project, "final_trailer", at - kDay).ok && plan(svc, project, "final_trailer", last.suggested_at).ok, "not sooner and not later");
        REQUIRE(advance_to(svc, at + 2 * kDay, why));
        CHECK(status_of(c, project, "final_trailer") == "released" && stage_of(c, project) == "released", "it came out, and the film opened");
        CHECK(!plan(svc, project, "song").ok && options(svc, project).problem.find("already opened") != std::string::npos, "after that there is nothing to show");
        CHECK(scalar(c, "SELECT count(*) FROM campaign WHERE project_id=" + n(project) + " AND kind='trailer';") == 2, "two trailers in the list of campaigns");
        return check_publicity(c, why);
    }

    bool pb009_crowd(std::string& why)
    {
        // A rival's trailer on the same day, on the day before, and two days before.
        const fs::path root = fresh_dir("pb009");
        ac::CareerService base(root);
        std::int64_t project = 0;
        REQUIRE(announced(base, "adventure", "mid", project, why));
        REQUIRE(to_stage(base, project, "postproduction", why));
        REQUIRE(until_open(base, project, "trailer", why));
        std::map<int, std::int64_t> left, gain;
        for (int apart : {0, 1, 2})
        {
            const fs::path copy = fresh_dir("pb009_" + n(apart));
            ac::CareerService svc(copy);
            REQUIRE(twin(base, root, svc, why));
            SqliteConnection& c = svc.writer();
            const std::int64_t home = home_market(svc), now = state_of(svc).current_minute, me = player_of(svc);
            CHECK(c.execute("DROP TRIGGER publicity_item_final;"), "for the test");
            CHECK(c.execute(("UPDATE publicity_item SET release_at=release_at-400*1440 WHERE market_id=" + n(home) + " AND status='released';").c_str()) && c.execute(("UPDATE publicity_item SET status='cancelled',note='test' WHERE status='planned' AND market_id=" + n(home) + ";").c_str()), "a quiet month: " + c.last_error());
            const std::int64_t other = scalar(c, "SELECT p.id FROM project p JOIN company co ON co.id=p.lead_company_id WHERE co.home_market_id=" + n(home) + " AND co.id<>" + n(me) + " AND p.stage<>'cancelled' AND NOT EXISTS(SELECT 1 FROM publicity_item i WHERE i.project_id=p.id AND i.kind='trailer' AND i.status<>'cancelled') ORDER BY p.id LIMIT 1;");
            CHECK(other > 0, "a rival film at home");
            CHECK(c.execute(("INSERT INTO audience_snapshot(project_id,market_id,at_minute,awareness,anticipation,source) VALUES(" + n(other) + "," + n(home) + "," + n(now) + ",2000,5000,'talk');").c_str()), "people know it");
            CHECK(c.execute(("INSERT INTO publicity_item(project_id,company_id,market_id,kind,number,status,planned_at,release_at,currency_code,rule_version_id) SELECT id,lead_company_id," + n(home) + ",'trailer',1,'planned'," + n(now) + "," + n(now + apart * kDay) +
                             ",'INR',32 FROM project WHERE id=" + n(other) + ";").c_str()), "its trailer: " + c.last_error());
            const ac::PublicityOptions o = options(svc, project);
            CHECK(o.rivals.size() == 1 && o.rivals.front().kind == "trailer", "the player sees the rival's day");
            std::int64_t told = 10'000;
            for (const auto& [day, share] : o.crowded) told = day == cal::start_of_day(now) ? share : told;
            CHECK(plan(svc, project, "trailer").ok, "show ours");
            left[apart] = item(c, project, "trailer", "attention_bp");
            gain[apart] = item(c, project, "trailer", "awareness_gain");
            CHECK(told == left[apart], "as the page said: " + n(told) + " / " + n(left[apart]));
            CHECK((item(c, project, "trailer", "rival_item_id") > 0) == (apart < 2), "and who took it");
            CHECK(gain[apart] == ac::kTrailerAwareness * left[apart] / 10'000, "less attention, fewer people");
        }
        CHECK(left[0] < left[1] && left[1] < left[2] && left[2] == 10'000 && left[0] >= ac::kLeastAttentionBp, "the same day is worst, two days are enough: " + n(left[0]) + "/" + n(left[1]) + "/" + n(left[2]));
        return true;
    }

    bool pb010_forgetting(std::string& why)
    {
        // Shown early and then silence, against the same film with something new in time.
        const fs::path root = fresh_dir("pb010");
        ac::CareerService quiet(root);
        std::int64_t project = 0;
        REQUIRE(announced(quiet, "romance", "high", project, why, 2026U, "IND", true));
        REQUIRE(to_stage(quiet, project, "shooting", why));
        REQUIRE(until_open(quiet, project, "teaser", why));
        CHECK(plan(quiet, project, "teaser").ok, "teaser");
        const std::int64_t home = home_market(quiet), shown = state_of(quiet).current_minute, until = options(quiet, project).remembered_until.value_or(0);
        CHECK(until == shown + ac::kHypeDays * kDay && !options(quiet, project).forgetting, "people talk for eight weeks");
        REQUIRE(advance_to(quiet, until - kDay, why));
        CHECK(!options(quiet, project).forgetting, "not yet");
        ac::CareerService again(fresh_dir("pb010b"));
        REQUIRE(twin(quiet, root, again, why));
        CHECK(plan(again, project, "song").ok, "a song in time");
        const std::int64_t before = aware(quiet.writer(), project, home), hoped = hopes(quiet.writer(), project, home), other = aware(again.writer(), project, home);
        REQUIRE(advance_days(quiet, 29, why));
        REQUIRE(advance_days(again, 29, why));
        const std::int64_t after = aware(quiet.writer(), project, home);
        CHECK(options(quiet, project).forgetting && after < before && after >= before * 80 / 100 && (hopes(quiet.writer(), project, home) < hoped || hoped <= ac::kForgetHopesFloor), "slowly forgotten: " + n(before) + " to " + n(after) + ", hopes " + n(hoped) + " to " + n(hopes(quiet.writer(), project, home)));
        CHECK(!options(again, project).forgetting && aware(again.writer(), project, home) >= other, "the other film is not: " + n(other) + " to " + n(aware(again.writer(), project, home)));
        // Something new brings it back.
        CHECK(plan(quiet, project, "song").ok && !options(quiet, project).forgetting, "a song wakes them up");
        const std::int64_t woken = aware(quiet.writer(), project, home);
        REQUIRE(advance_days(quiet, 21, why));
        CHECK(aware(quiet.writer(), project, home) >= woken, "and they remember again");
        // A poster alone never makes anybody wait, so nobody can forget.
        ac::CareerService poster(fresh_dir("pb010c"));
        std::int64_t second = 0;
        REQUIRE(announced(poster, "drama", "high", second, why));
        CHECK(plan(poster, second, "poster").ok, "poster");
        const std::int64_t first = aware(poster.writer(), second, home_market(poster));
        REQUIRE(advance_days(poster, 80, why));
        CHECK(!options(poster, second).forgetting && aware(poster.writer(), second, home_market(poster)) >= first, "a poster is not forgotten");
        return check_publicity(quiet.writer(), why);
    }

    bool pb011_read_models(std::string& why)
    {
        ac::CareerService svc(fresh_dir("pb011"));
        std::int64_t project = 0;
        REQUIRE(announced(svc, "romance", "mid", project, why, 7U, "IND", true));
        SqliteConnection& c = svc.writer();
        CHECK(plan(svc, project, "poster").ok && plan(svc, project, "teaser", option(svc, project, "teaser").earliest).ok, "poster and teaser");
        const pc::QueryPage own = page(c, "publicity", project);
        CHECK(own.ok && own.rows.size() == 2 && text_of(own.rows[0], "status") == "released" && text_of(own.rows[1], "status") == "planned" && int_of(own.rows[0], "cost_minor") > 0 && !text_of(own.rows[0], "reception").empty(), "the player's own, with plans and prices");
        REQUIRE(until_open(svc, project, "song", why));
        CHECK(plan(svc, project, "song").ok, "and a song");
        REQUIRE(advance_days(svc, 240, why));
        const std::int64_t theirs = scalar(c, "SELECT project_id FROM publicity_item WHERE status='released' AND company_id<>" + n(player_of(svc)) + " GROUP BY project_id ORDER BY count(*) DESC,project_id LIMIT 1;");
        const pc::QueryPage other = page(c, "publicity", theirs);
        CHECK(other.ok && !other.rows.empty(), "what rivals have shown");
        for (const pc::QueryRow& x : other.rows)
        {
            CHECK(text_of(x, "status") == "released" && !text_of(x, "reception").empty(), "only what is out");
            for (const char* secret : {"cost_minor", "reaction", "attention_bp", "awareness_gain", "anticipation_gain"}) CHECK(is_null(x, secret), std::string("not theirs to tell: ") + secret);
        }
        CHECK(!page(c, "publicity").ok, "a film or a person is needed");
        for (const pc::QueryRow& x : page(c, "events").rows)
        {
            if (text_of(x, "kind") != "publicity.release") continue;
            CHECK(scalar(c, "SELECT count(*) FROM publicity_item i JOIN scheduled_event e ON e.subject_id=i.id WHERE e.id=" + n(int_of(x, "id")) + " AND i.company_id=" + n(player_of(svc)) + ";") == 1, "the calendar keeps rivals' plans to itself");
        }
        ac::PublicityOptions o;
        std::string e;
        CHECK(!ac::publicity_options(c, player_of(svc), theirs, state_of(svc).current_minute, o, &e), "no options for films of others");
        const std::int64_t movie = scalar(c, "SELECT m.id FROM movie m JOIN publicity_item i ON i.project_id=m.project_id AND i.status='released' ORDER BY m.id LIMIT 1;");
        CHECK(movie < 0 || !page(c, "publicity", movie, "movie").rows.empty(), "by film too");
        CHECK(scalar(c, "SELECT count(*) FROM news_item WHERE template_key='publicity.poster';") > 0 && scalar(c, "SELECT count(*) FROM news_item WHERE template_key='publicity.teaser';") > 0 && scalar(c, "SELECT count(*) FROM news_item WHERE template_key='publicity.song';") > 0, "the papers write about it");
        return check_publicity(c, why);
    }

    bool rivals(std::uint32_t seed, int years, std::string& why, const std::string& name)
    {
        ac::CareerService svc(fresh_dir(name));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, seed), why));
        SqliteConnection& c = svc.writer();
        CHECK(c.execute("UPDATE archive_rule SET keep_years=0 WHERE id=1;"), "every payment of these years stays, to be checked"); // the world is the same (LC-002)
        const std::int64_t begin = state_of(svc).current_minute;
        for (int y = 1; y <= years; ++y)
        {
            REQUIRE(advance_to(svc, cal::add_months(begin, 12 * y), why));
            REQUIRE(check_publicity(c, why));
        }
        const std::string films = "(SELECT r.project_id,r.release_at FROM release_run r JOIN project p ON p.id=r.project_id WHERE r.kind='original' AND r.status IN('playing','completed') AND r.release_at>" + n(begin + 400 * kDay) + ")";
        const std::int64_t opened = scalar(c, "SELECT count(*) FROM " + films + ";"), trailers = scalar(c, "SELECT count(*) FROM " + films + " f JOIN project_plan pl ON pl.project_id=f.project_id WHERE pl.trailer_at IS NOT NULL;");
        const auto with = [&](const std::string& kind) { return scalar(c, "SELECT count(DISTINCT f.project_id) FROM " + films + " f JOIN publicity_item i ON i.project_id=f.project_id AND i.status='released' AND i.kind='" + kind + "';"); };
        const std::string seen = n(opened) + " films, trailers " + n(trailers) + ", posters " + n(with("poster")) + ", teasers " + n(with("teaser")) + ", songs " + n(with("song")) + ", final " + n(with("final_trailer"));
        CHECK(opened >= 40 && trailers * 100 >= opened * 95, "every film has its trailer: " + seen);
        CHECK(with("poster") * 100 >= opened * 25 && with("poster") < opened && with("teaser") * 100 >= opened * 10 && with("teaser") < with("poster") && with("song") * 100 >= opened * 20 && with("final_trailer") * 100 >= opened * 25, "larger films show more: " + seen);
        CHECK(scalar(c, "SELECT count(*) FROM publicity_item WHERE status='released' AND company_id=" + n(player_of(svc)) + ";") == 0, "nobody decides for the player");
        const std::int64_t shown = scalar(c, "SELECT count(*) FROM publicity_item WHERE status='released' AND kind IN('teaser','trailer','final_trailer');"), shared = scalar(c, "SELECT count(*) FROM publicity_item WHERE status='released' AND rival_item_id IS NOT NULL;");
        CHECK(shared * 100 <= shown * 40, "studios look for quiet days: " + n(shared) + " of " + n(shown));
        const std::int64_t songs = scalar(c, "SELECT count(*) FROM publicity_item WHERE status='released' AND kind='song';"), hits = scalar(c, "SELECT count(*) FROM publicity_item WHERE status='released' AND kind='song' AND reaction>=" + n(ac::kHitSong) + ";");
        CHECK(songs > 50 && hits >= 1 && hits * 100 <= songs * 30, "hits are rare: " + n(hits) + " of " + n(songs));
        // Trailers come early, yet festivals still find films that nobody has seen.
        const std::string festivals = "FROM award_event ev JOIN award_body b ON b.id=ev.body_id WHERE b.scope='festival' AND ev.status<>'open' AND ev.opens_at>" + n(begin + 365 * kDay);
        const std::int64_t held = scalar(c, "SELECT count(*) " + festivals + " AND ev.status<>'skipped';"), all = scalar(c, "SELECT count(*) " + festivals + ";");
        CHECK(all >= 5 && held * 100 >= all * 60, "festivals are held: " + n(held) + " of " + n(all));
        CHECK(scalar(c, "SELECT count(*) FROM award_entry ae JOIN award_event ev ON ev.id=ae.award_event_id JOIN award_body b ON b.id=ev.body_id JOIN release_run r ON r.movie_id=ae.movie_id AND r.kind='original' AND r.status<>'cancelled' "
                        "WHERE b.scope='festival' AND r.release_at<ev.opens_at;") == 0,
              "a film opens in cinemas after its festival");
        return true;
    }
    bool pb012_rivals(std::string& why) { return rivals(5U, 3, why, "pb012"); }
    bool pb013_rivals_other(std::string& why) { return rivals(11U, 3, why, "pb013"); }

    bool pb014_cancelled(std::string& why)
    {
        ac::CareerService svc(fresh_dir("pb014"));
        std::int64_t project = 0;
        REQUIRE(announced(svc, "horror", "low", project, why));
        SqliteConnection& c = svc.writer();
        CHECK(plan(svc, project, "teaser", option(svc, project, "teaser").earliest).ok && plan(svc, project, "trailer", option(svc, project, "trailer").earliest).ok, "two plans");
        CHECK(studio(svc, ac::StudioAction::CancelProject, project_args(project)).ok, "the film is given up");
        CHECK(scalar(c, "SELECT count(*) FROM publicity_item WHERE project_id=" + n(project) + " AND status='planned';") == 0 && options(svc, project).problem.find("cancelled") != std::string::npos, "and with it everything planned for it");
        const std::int64_t money = scalar(c, "SELECT count(*) FROM journal_entry WHERE company_id=" + n(player_of(svc)) + " AND (source_key LIKE 'publicity:%' OR source_key LIKE 'trailer:%');");
        REQUIRE(advance_days(svc, 150, why));
        CHECK(money == 0 && inbox_count(c, "publicity.out") == 0 && inbox_count(c, "publicity.off") == 0, "nothing comes out, and nobody writes about it");
        return check_publicity(c, why);
    }

    bool pb015_same_world(std::string& why)
    {
        const fs::path root = fresh_dir("pb015a");
        ac::CareerService daily(root);
        std::int64_t project = 0;
        REQUIRE(announced(daily, "musical", "mid", project, why, 2026U, "IND", true));
        CHECK(plan(daily, project, "poster", state_of(daily).current_minute + 6 * kDay).ok && plan(daily, project, "teaser", option(daily, project, "teaser").suggested_at).ok && plan(daily, project, "song", option(daily, project, "song").suggested_at).ok &&
                  plan(daily, project, "trailer", option(daily, project, "trailer").suggested_at).ok, "a plan for everything");
        ac::CareerService jump(fresh_dir("pb015b"));
        REQUIRE(twin(daily, root, jump, why));
        for (int d = 0; d < 60; ++d) REQUIRE(advance_days(daily, 1, why));
        const std::string uuid = daily.open_uuid();
        std::string e;
        daily.close_career();
        CHECK(daily.open_career(uuid, &e), "reopen: " + e);
        for (int d = 0; d < 100; ++d) REQUIRE(advance_days(daily, 1, why));
        REQUIRE(advance_days(jump, 160, why));
        for (const char* sql : {"SELECT count(*)||':'||sum(release_at)||':'||sum(cost_minor)||':'||COALESCE(sum(reaction),0)||':'||COALESCE(sum(attention_bp),0)||':'||COALESCE(sum(listeners),0) FROM publicity_item;",
                                "SELECT group_concat(title,'/') FROM (SELECT title FROM publicity_item WHERE kind='song' ORDER BY id);", "SELECT count(*)||':'||sum(awareness)||':'||sum(anticipation) FROM audience_snapshot;"})
        {
            const std::string x = text_scalar(daily.writer(), sql), y = text_scalar(jump.writer(), sql);
            CHECK(!x.empty() && x == y, "the same day by day and in one jump: " + x + " / " + y);
        }
        CHECK(status_of(jump.writer(), project, "poster") == "released", "the plan was carried out");
        return check_publicity(jump.writer(), why);
    }

    struct TestCase
    {
        const char* id;
        const char* name;
        std::function<bool(std::string&)> fn;
    };

    const TestCase kTests[] = {
        {"PB-001", "the rules for songs, hits, attention and the order of things", pb001_rules},
        {"PB-002", "a schema 18 save upgrades, and a film in the making can show itself", pb002_older_save},
        {"PB-003", "when a poster, a teaser and a trailer can be shown, and what they cost", pb003_when},
        {"PB-004", "step by step: what comes later closes what comes before", pb004_order},
        {"PB-005", "a day is chosen, moved and called off; no money, no poster", pb005_days},
        {"PB-006", "songs: when they are ready, good and weak ones, India and the USA", pb006_songs},
        {"PB-007", "late effects move the trailer", pb007_effects},
        {"PB-008", "the final trailer in the weeks before the opening", pb008_final},
        {"PB-009", "a rival's trailer around the same day takes attention", pb009_crowd},
        {"PB-010", "shown too early, a film is forgotten; something new brings it back", pb010_forgetting},
        {"PB-011", "read models: the player's plans, rivals only when it is out", pb011_read_models},
        {"PB-012", "rival studios show their films for three years, and keep some for a festival", pb012_rivals},
        {"PB-013", "three years in a second world", pb013_rivals_other},
        {"PB-014", "a film that is given up shows nothing any more", pb014_cancelled},
        {"PB-015", "day by day, one jump and reopening give the same world", pb015_same_world},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_publicity_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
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
    std::printf("\n%d/%d publicity tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
