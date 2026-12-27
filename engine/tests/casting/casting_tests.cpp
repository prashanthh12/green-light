// T7.6 how many people direct and act in a film (CT-001 ..): adding and dropping
// parts, what large casts cost and do for a film, rival studios, sequels,
// updated saves and the pages.
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally ids (CT-001,CT-004) as argv[2].

#include "../../src/application/career/career_outcomes.h"
#include "../../src/application/career/career_service.h"
#include "../../src/application/career/cast_size.h"
#include "../../src/application/career/franchises.h"
#include "../../src/application/career/career_world_builder.h"
#include "../../src/application/career/crew.h"
#include "../../src/application/career/people_traits.h"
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

    /** Fills every open part of these kinds; whoever turns down or is taken is replaced. */
    bool fill(ac::CareerService& svc, std::int64_t project, const std::vector<std::string>& kinds, std::string& why)
    {
        SqliteConnection& c = svc.writer();
        for (int round = 0; round < 6; ++round)
        {
            std::string last;
            for (const std::string& kind : kinds)
            {
                const std::string profession = kind == "director" || kind == "writer" ? kind : "actor";
                for (int billing = 1; billing <= 8; ++billing)
                {
                    const std::int64_t open = scalar(c, "SELECT count(*) FROM project_role r WHERE r.project_id=" + n(project) + " AND r.role_kind='" + kind + "' AND r.billing_order=" + n(billing) +
                                                            " AND r.dropped_at IS NULL AND NOT EXISTS(SELECT 1 FROM talent_contract k WHERE k.project_role_id=r.id AND k.status<>'terminated');");
                    if (open != 1) continue;
                    const ac::CommandResult r = offer(svc, project, kind, billing, cheap_person(svc, profession));
                    if (!r.ok) last = kind + " " + n(billing) + ": " + r.error_code + " " + r.error;
                }
            }
            REQUIRE(advance_days(svc, 8, why));
            std::int64_t left = 0;
            for (const std::string& kind : kinds)
            {
                left += scalar(c, "SELECT count(*) FROM project_role r WHERE r.project_id=" + n(project) + " AND r.role_kind='" + kind +
                                      "' AND r.dropped_at IS NULL AND NOT EXISTS(SELECT 1 FROM talent_contract k WHERE k.project_role_id=r.id AND k.status<>'terminated');");
            }
            if (left == 0) return true;
            why = n(left) + " parts stayed open; " + last;
        }
        return false;
    }

    bool set_fame(SqliteConnection& c, std::int64_t person, std::int64_t market, std::int64_t rating)
    {
        return c.execute(("INSERT INTO person_popularity(person_id,market_id,at_minute,rating) SELECT " + n(person) + "," + n(market) + ",max(at_minute)+1," + n(rating) +
                          " FROM person_popularity WHERE person_id=" + n(person) + " AND market_id=" + n(market) + ";").c_str());
    }

    std::int64_t attr_at(SqliteConnection& c, std::int64_t person, const std::string& key, std::int64_t at)
    {
        return scalar(c, "SELECT value FROM person_attribute WHERE person_id=" + n(person) + " AND attribute_key='" + key + "' AND at_minute<=" + n(at) + " ORDER BY at_minute DESC LIMIT 1;");
    }

    std::int64_t component(SqliteConnection& c, std::int64_t movie, const std::string& name)
    {
        return scalar(c, "SELECT qc.score FROM quality_component qc JOIN quality_assessment qa ON qa.id=qc.assessment_id WHERE qa.movie_id=" + n(movie) + " AND qa.visibility='hidden' AND qc.component='" + name + "';");
    }

    /** What direction and acting should be: averages, however many people there are. */
    bool check_quality(SqliteConnection& c, std::int64_t movie, std::string& why)
    {
        const std::int64_t at = scalar(c, "SELECT created_at FROM movie WHERE id=" + n(movie) + ";");
        const std::string genre = text_scalar(c, "SELECT genre_code FROM movie WHERE id=" + n(movie) + ";"), second = text_scalar(c, "SELECT COALESCE(second_genre_code,'') FROM movie WHERE id=" + n(movie) + ";");
        std::int64_t craft = 0, reliability = 0, directors = 0, leads = 0, weight = 0, supporting = 0, actors = 0;
        const std::int64_t credits = scalar(c, "SELECT count(*) FROM movie_credit WHERE movie_id=" + n(movie) + ";");
        for (std::int64_t i = 0; i < credits; ++i)
        {
            const std::string one = " FROM movie_credit WHERE movie_id=" + n(movie) + " ORDER BY role_kind,billing_order LIMIT 1 OFFSET " + n(i) + ";";
            const std::int64_t person = scalar(c, "SELECT person_id" + one), billing = scalar(c, "SELECT billing_order" + one);
            std::int64_t skill = attr_at(c, person, "craft", at);
            CHECK(ac::fit_craft_to_film(c, person, genre, second, skill, &why), "what it is worth in this film (T7.11): " + why);
            const std::string kind = text_scalar(c, "SELECT role_kind" + one);
            if (kind == "director")
            {
                craft += skill;
                reliability += attr_at(c, person, "reliability", at);
                ++directors;
            }
            else if (kind == "lead_actor")
            {
                const std::int64_t w = billing == 1 ? 2 : 1;
                leads += w * ((skill * 60 + attr_at(c, person, "screen_presence", at) * 40) / 100);
                weight += w;
            }
            else if (kind == "supporting_actor")
            {
                supporting += skill;
                ++actors;
            }
        }
        CHECK(directors > 0 && weight > 0, "somebody directs and leads");
        const std::int64_t direction = ac::wide_rating((craft / directors * 80 + reliability / directors * 20) / 100);
        const std::int64_t acting = ac::wide_rating(actors > 0 ? (leads / weight * 75 + supporting / actors * 25) / 100 : leads / weight);
        CHECK(component(c, movie, "direction") == direction, "direction is the average of the directors: " + n(component(c, movie, "direction")) + " / " + n(direction));
        CHECK(component(c, movie, "acting") == acting, "acting follows the averages: " + n(component(c, movie, "acting")) + " / " + n(acting));
        return true;
    }

    /** What holds for the parts of all films at any moment. */
    bool check_parts(SqliteConnection& c, std::string& why)
    {
        for (const ac::PartRange& r : ac::kPartRanges)
        {
            const std::string kind = "role_kind='" + std::string(r.role_kind) + "'";
            CHECK(scalar(c, "SELECT count(*) FROM (SELECT count(*) AS x FROM project_role WHERE " + kind + " AND dropped_at IS NULL GROUP BY project_id) WHERE x>" + n(r.most) + ";") == 0, "no more than a film can have");
            CHECK(scalar(c, "SELECT count(*) FROM project_role WHERE " + kind + " AND billing_order<=" + n(r.least) + " AND (dropped_at IS NOT NULL OR required=0);") == 0, "the first ones stay");
        }
        CHECK(scalar(c, "SELECT count(*) FROM project_role WHERE dropped_at IS NOT NULL AND role_kind NOT IN('director','lead_actor','supporting_actor');") == 0, "other jobs are never dropped");
        CHECK(scalar(c, "SELECT count(*) FROM project_role r JOIN talent_contract k ON k.project_role_id=r.id AND k.status<>'terminated' WHERE r.dropped_at IS NOT NULL;") == 0, "nobody has signed for a dropped part");
        CHECK(scalar(c, "SELECT count(*) FROM project_role r JOIN talent_offer o ON o.project_role_id=r.id AND o.status='pending' WHERE r.dropped_at IS NOT NULL;") == 0, "nor has an offer for one");
        CHECK(scalar(c, "SELECT count(*) FROM project_role r JOIN project_character x ON x.project_role_id=r.id WHERE r.dropped_at IS NOT NULL;") == 0, "nor does a character belong to one");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT project_id,person_id FROM talent_contract WHERE status<>'terminated' GROUP BY project_id,person_id HAVING count(*)>1);") == 0, "nobody has two jobs on a film");
        CHECK(scalar(c, "SELECT count(*) FROM resource_reservation a JOIN resource_reservation b ON a.person_id=b.person_id AND a.id<b.id WHERE a.state='active' AND b.state='active' AND a.exclusive=1 AND b.exclusive=1 "
                        "AND a.starts_at<b.ends_at AND b.starts_at<a.ends_at;") == 0, "nobody is in two places");
        CHECK(scalar(c, "SELECT count(*) FROM company co WHERE (SELECT COALESCE(sum(l.debit_minor)-sum(l.credit_minor),0) FROM journal_line l JOIN account a ON a.id=l.account_id WHERE a.company_id=co.id AND a.code='1000') < "
                        "(SELECT COALESCE(sum(remaining_minor),0) FROM commitment m WHERE m.company_id=co.id AND m.status='open');") == 0, "no studio has promised more than it has");
        CHECK(scalar(c, "SELECT count(*) FROM pragma_foreign_key_check;") == 0, "foreign keys valid");
        return true;
    }

    // =====================================================================
    // Tests
    // =====================================================================

    bool ct001_fame(std::string& why)
    {
        using F = ac::Face;
        std::vector<F> team{{"director", 1, 5'000}, {"lead_actor", 1, 6'000}, {"lead_actor", 2, 4'000}};
        ac::TeamFame f = ac::fame_of(team);
        CHECK(f.anybody && f.main == 5'000 && f.more == 0 && f.total() == 5'000, "three names count as their average, as ever");
        team.push_back({"supporting_actor", 1, 9'000});
        team.push_back({"supporting_actor", 2, 8'000});
        CHECK(ac::fame_of(team).total() == 5'000, "two supporting actors add nothing, as ever");
        team.push_back({"supporting_actor", 3, 5'000});
        CHECK(ac::fame_of(team).more == 5'000 * 40 / 100 * 12 / 100, "a third one adds a little: " + n(ac::fame_of(team).more));
        team = {{"director", 1, 5'000}, {"lead_actor", 1, 6'000}, {"lead_actor", 2, 4'000}, {"lead_actor", 3, 8'000}};
        CHECK(ac::fame_of(team).more == 960 && ac::fame_of(team).main == 5'000, "a third lead adds 12% of their fame");
        team.push_back({"lead_actor", 4, 5'000});
        CHECK(ac::fame_of(team).more == 960 + 350, "the fourth 7%");
        team.push_back({"director", 2, 10'000});
        CHECK(ac::fame_of(team).more == 1'200 + 560 + 200, "the most famous comes first: " + n(ac::fame_of(team).more));
        const std::int64_t before = ac::fame_of(team).total();
        std::reverse(team.begin(), team.end());
        CHECK(ac::fame_of(team).total() == before, "in whatever order they are read");
        std::int64_t last = 0, step = 10'000;
        std::vector<F> stars{{"director", 1, 3'000}, {"lead_actor", 1, 3'000}, {"lead_actor", 2, 3'000}, {"supporting_actor", 1, 9'000}, {"supporting_actor", 2, 9'000}};
        for (std::int64_t i = 3; i <= 8; ++i)
        {
            stars.push_back({"supporting_actor", i, 9'000});
            const std::int64_t now = ac::fame_of(stars).more;
            CHECK(now > last && now - last <= step, "every further star adds something, and never more than the one before");
            step = now - last;
            last = now;
        }
        std::vector<F> all{{"director", 1, 10'000}, {"director", 2, 10'000}};
        for (std::int64_t i = 1; i <= 4; ++i) all.push_back({"lead_actor", i, 10'000});
        CHECK(ac::fame_of(all).total() == 10'000 && ac::fame_of(all).main == 10'000, "never above 100");
        CHECK(!ac::fame_of({}).anybody && ac::fame_of({}).total() == 0, "nobody");
        CHECK(ac::fame_of({{"director", 2, 4'000}}).main == 4'000, "whoever directs first is the first director");
        return true;
    }

    bool ct002_parts(std::string& why)
    {
        ac::CareerService svc(fresh_dir("ct002"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        CHECK(pc::latest_career_schema_version() == 27 && scalar(c, "PRAGMA user_version;") == 27 && scalar(c, "SELECT count(*) FROM rule_version WHERE id=35 AND status='provisional';") == 1, "migration 024 is the latest");
        const std::int64_t film = create_project(svc, "Seven Umbrellas", "comedy", "low", why);
        REQUIRE(film != 0);
        CHECK(parts(c, film, "director") == 1 && parts(c, film, "lead_actor") == 2 && parts(c, film, "supporting_actor") == 2, "a film starts as it always did");
        CHECK(add_part(svc, film, "director").ok && parts(c, film, "director") == 2, "a second director");
        ac::CommandResult r = add_part(svc, film, "director");
        CHECK(!r.ok && r.error_code == "invalid_command" && r.error.find("at most 2 directors") != std::string::npos, "but no third: " + r.error);
        CHECK(add_part(svc, film, "lead_actor").ok && add_part(svc, film, "lead_actor").ok && !add_part(svc, film, "lead_actor").ok && parts(c, film, "lead_actor") == 4, "four leads");
        for (int i = 0; i < 6; ++i) CHECK(add_part(svc, film, "supporting_actor").ok, "supporting part " + n(i + 3));
        CHECK(!add_part(svc, film, "supporting_actor").ok && parts(c, film, "supporting_actor") == 8, "eight supporting parts");
        for (const char* kind : {"writer", "composer", "", "stunts"}) CHECK(add_part(svc, film, kind).error_code == "invalid_command", std::string("one is enough: ") + kind);
        CHECK(add_part(svc, 987'654, "director").error_code == "not_found", "no such film");

        const std::int64_t second = role_of(c, film, "lead_actor", 2), third = role_of(c, film, "lead_actor", 3);
        CHECK(drop_part(svc, role_of(c, film, "lead_actor", 1)).error_code == "invalid_command" && drop_part(svc, role_of(c, film, "director", 1)).error_code == "invalid_command", "a film needs its first lead and its director");
        CHECK(drop_part(svc, role_of(c, film, "writer", 1)).error_code == "invalid_command" && drop_part(svc, role_of(c, film, "editor", 1)).error_code == "invalid_command", "other jobs stay");
        CHECK(drop_part(svc, second).ok && parts(c, film, "lead_actor") == 3 && drop_part(svc, second).error_code == "not_found", "the second lead goes, once");
        CHECK(offer(svc, film, "lead_actor", 2, free_person(c, "actor")).error_code == "not_found", "nobody is asked for a part that is gone");
        r = add_part(svc, film, "lead_actor");
        CHECK(r.ok && r.entity_id == second && parts(c, film, "lead_actor") == 4, "the same part comes back");

        CHECK(offer(svc, film, "lead_actor", 3, cheap_person(svc, "actor")).ok, "an offer for the third lead");
        CHECK(drop_part(svc, third).error_code == "invalid_stage", "it stays while the offer waits");
        ac::StudioArgs withdraw;
        withdraw.offer_id = scalar(c, "SELECT id FROM talent_offer WHERE project_role_id=" + n(third) + " AND status='pending';");
        CHECK(studio(svc, ac::StudioAction::WithdrawOffer, withdraw).ok && drop_part(svc, third).ok, "and can go afterwards");
        REQUIRE(fill(svc, film, {"director", "writer", "lead_actor"}, why));
        CHECK(drop_part(svc, second).error_code == "invalid_stage", "a part somebody signed for stays");
        REQUIRE(check_parts(c, why));

        const std::int64_t player = player_of(svc), rival = scalar(c, "SELECT min(company_id) FROM studio_profile WHERE company_id<>" + n(player) + ";");
        ac::StudioArgs a = project_args(film);
        a.role_kind = "lead_actor";
        CHECK(svc.apply_studio_as(rival, ac::StudioAction::AddPart, a).code == "not_owner", "only its own studio changes a film");
        a.role_id = role_of(c, film, "supporting_actor", 8);
        CHECK(svc.apply_studio_as(rival, ac::StudioAction::DropPart, a).code == "not_owner", "and drops its parts");
        for (int week = 0; week < 40 && stage_of(c, film) == "development"; ++week)
        {
            REQUIRE(advance_days(svc, 7, why));
            studio(svc, ac::StudioAction::Greenlight, project_args(film));
        }
        CHECK(stage_of(c, film) != "development", "the film gets the green light with eight open parts");
        CHECK(add_part(svc, film, "lead_actor").error_code == "invalid_stage" && drop_part(svc, role_of(c, film, "supporting_actor", 8)).error_code == "invalid_stage", "and then its parts are settled");
        return check_parts(c, why);
    }

    bool ct003_large_cast(std::string& why)
    {
        ac::CareerService svc(fresh_dir("ct003"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t film = create_project(svc, "Fourteen Strangers", "drama", "low", why), player = player_of(svc);
        REQUIRE(film != 0);
        CHECK(add_part(svc, film, "director").ok, "a second director");
        for (int i = 0; i < 2; ++i) CHECK(add_part(svc, film, "lead_actor").ok, "leads");
        for (int i = 0; i < 6; ++i) CHECK(add_part(svc, film, "supporting_actor").ok, "supporting parts");
        REQUIRE(fill(svc, film, {"director", "writer", "lead_actor", "supporting_actor"}, why));
        // People of very different skill, so that an average can be told from the best or the last.
        const auto person = [&](const std::string& kind, int billing) { return scalar(c, "SELECT person_id FROM talent_contract WHERE project_role_id=" + n(role_of(c, film, kind, billing)) + " AND status='active';"); };
        CHECK(set_attr(c, person("director", 1), "craft", 9'000) && set_attr(c, person("director", 2), "craft", 3'000) && set_attr(c, person("director", 1), "reliability", 8'000) && set_attr(c, person("director", 2), "reliability", 2'000), "directors");
        for (int i = 1; i <= 4; ++i) CHECK(set_attr(c, person("lead_actor", i), "craft", i * 2'000) && set_attr(c, person("lead_actor", i), "screen_presence", 9'000 - i * 1'500), "leads");
        for (int i = 1; i <= 8; ++i) CHECK(set_attr(c, person("supporting_actor", i), "craft", i * 1'000), "supporting actors");
        REQUIRE(produce(svc, film, why));
        const std::int64_t movie = scalar(c, "SELECT id FROM movie WHERE project_id=" + n(film) + ";");
        const auto credits = [&](const std::string& kind) { return scalar(c, "SELECT count(*) FROM movie_credit WHERE movie_id=" + n(movie) + " AND role_kind='" + kind + "';"); };
        CHECK(credits("director") == 2 && credits("lead_actor") == 4 && credits("supporting_actor") == 8 && credits("writer") == 1, "all fifteen are credited");
        REQUIRE(check_quality(c, movie, why));
        CHECK(scalar(c, "SELECT count(*) FROM talent_contract WHERE project_id=" + n(film) + " AND status='completed';") == 15 &&
                  scalar(c, "SELECT count(*) FROM payment_obligation WHERE project_id=" + n(film) + " AND status='paid';") == 45, "everybody is paid in three parts");
        const std::int64_t fees = scalar(c, "SELECT sum(fee_minor) FROM talent_contract WHERE project_id=" + n(film) + ";");
        CHECK(scalar(c, "SELECT sum(l.debit_minor) FROM journal_line l JOIN journal_entry e ON e.id=l.entry_id JOIN account a ON a.id=l.account_id WHERE a.company_id=" + n(player) + " AND e.source_key LIKE 'fee:%' AND a.code<>'1000' AND e.business_group='project:" +
                        n(film) + "';") == fees, "the books know every fee");
        CHECK(scalar(c, "SELECT count(*) FROM commitment WHERE project_id=" + n(film) + " AND status='open';") == 0, "nothing stays set aside");
        std::int64_t star = 0;
        ac::TeamFame names;
        CHECK(ac::film_star_power(c, movie, home_market(svc), star, nullptr) && ac::movie_fame(c, movie, home_market(svc), names, nullptr) && star == names.total() && names.more > 0, "the finished film is as famous as its team");
        return check_parts(c, why);
    }

    bool ct004_small_cast(std::string& why)
    {
        ac::CareerService svc(fresh_dir("ct004"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t film = create_project(svc, "One Room", "thriller", "micro", why);
        REQUIRE(film != 0);
        CHECK(drop_part(svc, role_of(c, film, "lead_actor", 2)).ok && drop_part(svc, role_of(c, film, "supporting_actor", 1)).ok && drop_part(svc, role_of(c, film, "supporting_actor", 2)).ok, "all but the first lead go");
        CHECK(parts(c, film, "lead_actor") == 1 && parts(c, film, "supporting_actor") == 0, "one actor");
        REQUIRE(staff_core(svc, film, cheap_person(svc, "director"), cheap_person(svc, "writer"), cheap_person(svc, "actor"), why));
        REQUIRE(produce(svc, film, why));
        const std::int64_t movie = scalar(c, "SELECT id FROM movie WHERE project_id=" + n(film) + ";");
        CHECK(scalar(c, "SELECT count(*) FROM movie_credit WHERE movie_id=" + n(movie) + ";") == 3, "three people made it");
        return check_quality(c, movie, why) && check_parts(c, why);
    }

    bool ct005_stars(std::string& why)
    {
        ac::CareerService svc(fresh_dir("ct005"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major), why));
        const std::int64_t film = create_project(svc, "The Long Table", "drama", "mid", why), home = home_market(svc);
        REQUIRE(film != 0);
        for (int i = 0; i < 2; ++i) CHECK(add_part(svc, film, "lead_actor").ok, "leads");
        CHECK(add_part(svc, film, "director").ok, "a second director");
        REQUIRE(staff_core(svc, film, cheap_person(svc, "director"), cheap_person(svc, "writer"), cheap_person(svc, "actor"), why));
        std::vector<std::int64_t> anticipation, fame;
        // The same evening three times: with nobody else, with one more star, with two and with three.
        for (int stars = 0; stars <= 3; ++stars)
        {
            ac::CareerService other(fresh_dir("ct005_" + n(stars)));
            REQUIRE(twin(svc, g_test_dir / ("ct005_" + n(stars)), other, why));
            SqliteConnection& c = other.writer();
            const std::vector<std::pair<std::string, int>> where{{"lead_actor", 3}, {"lead_actor", 4}, {"director", 2}};
            for (int i = 0; i < stars; ++i) CHECK(offer(other, film, where[i].first, where[i].second, cheap_person(other, where[i].first == "director" ? "director" : "actor", i)).ok, "an offer");
            REQUIRE(advance_days(other, 8, why));
            for (int i = 0; i < stars; ++i)
            {
                const std::int64_t person = scalar(c, "SELECT person_id FROM talent_contract WHERE project_role_id=" + n(role_of(c, film, where[i].first, where[i].second)) + " AND status='active';");
                CHECK(person > 0 && set_fame(c, person, home, 9'000), "signed, and famous");
            }
            ac::TeamFame names;
            CHECK(ac::project_fame(c, film, home, names, nullptr), "read");
            fame.push_back(names.total());
            const ac::CommandResult told = studio(other, ac::StudioAction::Announce, project_args(film));
            CHECK(told.ok, "announce: " + told.error);
            anticipation.push_back(scalar(c, "SELECT anticipation FROM audience_snapshot WHERE project_id=" + n(film) + " AND source='announcement' ORDER BY id DESC LIMIT 1;"));
        }
        for (std::size_t i = 1; i < fame.size(); ++i) CHECK(fame[i] - fame[i - 1] == 9'000 * ac::kMoreStarsPct[i - 1] / 100, "star " + n(static_cast<std::int64_t>(i)) + " adds " + n(fame[i] - fame[i - 1]));
        for (std::size_t i = 1; i < fame.size(); ++i) CHECK(anticipation[i] > anticipation[i - 1] && anticipation[i] - anticipation[0] == fame[i] / 20 - fame[0] / 20, "and more people wait for the film: " + n(anticipation[i]) + " / " + n(anticipation[i - 1]));
        return true;
    }

    bool ct006_rivals(std::string& why)
    {
        ac::CareerService svc(fresh_dir("ct006"));
        REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Established, 11U), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t begun = state_of(svc).current_minute;
        REQUIRE(advance_days(svc, 500, why));
        const std::string films = "FROM project p JOIN project_plan l ON l.project_id=p.id WHERE p.origin='career' AND p.created_at>" + n(begun) + " AND NOT EXISTS(SELECT 1 FROM franchise_film x WHERE x.project_id=p.id)";
        const auto has = [&](const std::string& kind) { return "(SELECT count(*) FROM project_role r WHERE r.project_id=p.id AND r.role_kind='" + kind + "' AND r.dropped_at IS NULL)"; };
        std::string line;
        for (const ac::BudgetTier t : ac::kAllTiers)
        {
            const std::size_t i = static_cast<std::size_t>(ac::tier_index(t));
            const std::string of = films + " AND l.budget_tier='" + ac::budget_tier_name(t) + "'";
            const std::int64_t made = scalar(c, "SELECT count(*) " + of + ";");
            if (made == 0) continue;
            CHECK(scalar(c, "SELECT count(*) " + of + " AND (" + has("supporting_actor") + " NOT BETWEEN " + n(ac::kRivalSupporting[i][0]) + " AND " + n(ac::kRivalSupporting[i][1]) + " OR " + has("lead_actor") + " NOT BETWEEN 1 AND 4 OR " +
                            has("director") + " NOT BETWEEN 1 AND 2);") == 0, std::string("casts of ") + ac::budget_tier_name(t) + " films");
            line += std::string(line.empty() ? "" : ", ") + ac::budget_tier_name(t) + " " + n(made) + ": " + n(scalar(c, "SELECT CAST(10*avg(" + has("lead_actor") + ") AS INTEGER) " + of + ";")) + "/" +
                    n(scalar(c, "SELECT CAST(10*avg(" + has("supporting_actor") + ") AS INTEGER) " + of + ";"));
        }
        std::printf("       films and ten times their leads/supporting parts: %s\n", line.c_str());
        CHECK(scalar(c, "SELECT count(*) " + films + " AND " + has("lead_actor") + ">=3;") > 0 && scalar(c, "SELECT count(*) " + films + " AND " + has("lead_actor") + "=1;") > 0 && scalar(c, "SELECT count(*) " + films + " AND " + has("supporting_actor") + ">=4;") > 0,
              "small and large casts");
        CHECK(scalar(c, "SELECT count(*) FROM movie m JOIN project p ON p.id=m.project_id WHERE p.created_at>" + n(begun) + ";") > 0, "and films get finished");
        // However many leads there are: a studio offers at most 15% more than people ask, and half as much again to a face that returns.
        const std::string paid = "SELECT count(*) FROM (SELECT p.id,l.production_budget_minor AS b,sum(k.fee_minor) AS f,count(*) AS x,max(k.fee_minor) AS top " + films.substr(0, films.find(" WHERE")) +
                                 " JOIN talent_contract k ON k.project_id=p.id JOIN project_role r ON r.id=k.project_role_id WHERE r.role_kind='lead_actor' AND p.created_at>" + n(begun) + " GROUP BY p.id) WHERE f>";
        const std::int64_t most = 2 * ac::kNpcStarPayPct * 115 / 100;
        CHECK(scalar(c, paid + "b/100*" + n(most) + ";") == 0, "leads together cost no more than two did");
        return check_parts(c, why);
    }

    bool ct007_sequel(std::string& why)
    {
        ac::CareerService svc(fresh_dir("ct007"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t first = create_project(svc, "The Lantern Seven", "adventure", "low", why);
        REQUIRE(first != 0);
        REQUIRE(staff_core(svc, first, cheap_person(svc, "director"), cheap_person(svc, "writer"), cheap_person(svc, "actor"), why));
        REQUIRE(produce(svc, first, why));
        ac::StudioArgs a;
        a.title = "Lantern Seven";
        a.movie_id = scalar(c, "SELECT id FROM movie WHERE project_id=" + n(first) + ";");
        a.hero = "Captain Orrin";
        ac::CommandResult r = studio(svc, ac::StudioAction::CreateFranchise, a);
        CHECK(r.ok, "franchise: " + r.error);
        const std::int64_t franchise = scalar(c, "SELECT max(id) FROM franchise;"), film1 = scalar(c, "SELECT id FROM franchise_film WHERE project_id=" + n(first) + ";");
        const auto sequel = [&](const std::string& title, std::int64_t follows, std::int64_t& project) -> std::int64_t {
            ac::StudioArgs p;
            p.franchise_id = franchise;
            p.title = title;
            p.relation = "sequel";
            p.follows_id = follows;
            ac::CommandResult x = studio(svc, ac::StudioAction::PlanFilm, p);
            if (!x.ok) { why = "plan: " + x.error; return 0; }
            const std::int64_t film = scalar(c, "SELECT max(id) FROM franchise_film;");
            ac::StudioArgs s;
            s.film_id = film;
            s.budget_tier = "low";
            x = studio(svc, ac::StudioAction::StartFilm, s);
            if (!x.ok) { why = "start: " + x.error; return 0; }
            project = scalar(c, "SELECT project_id FROM franchise_film WHERE id=" + n(film) + ";");
            return film;
        };
        std::int64_t second = 0, third = 0;
        const std::int64_t film2 = sequel("Lantern Seven: Low Tide", film1, second);
        REQUIRE(film2 != 0);
        CHECK(parts(c, second, "lead_actor") == 2 && parts(c, second, "supporting_actor") == 2, "the second film starts with the usual parts");
        CHECK(add_part(svc, second, "lead_actor").ok && add_part(svc, second, "lead_actor").ok && add_part(svc, second, "supporting_actor").ok, "and gets more");
        std::vector<std::int64_t> heroes;
        for (const auto& [name, kind, billing] : {std::tuple<const char*, const char*, int>{"Mira Vane", "lead_actor", 3}, {"Old Tamsin", "lead_actor", 4}, {"Pike", "supporting_actor", 3}})
        {
            ac::StudioArgs h;
            h.franchise_id = franchise;
            h.title = name;
            CHECK(studio(svc, ac::StudioAction::AddCharacter, h).ok, "a character");
            heroes.push_back(scalar(c, "SELECT max(id) FROM story_character;"));
            ac::StudioArgs cast;
            cast.role_id = role_of(c, second, kind, billing);
            cast.character_id = heroes.back();
            r = studio(svc, ac::StudioAction::CastCharacter, cast);
            CHECK(r.ok, "a part for " + std::string(name) + ": " + r.error);
        }
        const std::int64_t film3 = sequel("Lantern Seven: High Water", film2, third);
        REQUIRE(film3 != 0);
        CHECK(parts(c, third, "lead_actor") == 4 && parts(c, third, "supporting_actor") == 3, "the third film starts with all the parts its characters need: " + n(parts(c, third, "lead_actor")) + "/" + n(parts(c, third, "supporting_actor")));
        const auto plays = [&](std::int64_t project, const std::string& kind, int billing) { return scalar(c, "SELECT COALESCE((SELECT character_id FROM project_character WHERE project_role_id=" + n(role_of(c, project, kind, billing)) + "),0);"); };
        CHECK(plays(third, "lead_actor", 3) == heroes[0] && plays(third, "lead_actor", 4) == heroes[1] && plays(third, "supporting_actor", 3) == heroes[2], "each in the same part");
        CHECK(drop_part(svc, role_of(c, third, "lead_actor", 4)).ok && plays(third, "lead_actor", 4) == 0, "a dropped part frees its character");
        ac::StudioArgs gone;
        gone.role_id = role_of(c, third, "lead_actor", 4);
        gone.character_id = heroes[1];
        CHECK(studio(svc, ac::StudioAction::CastCharacter, gone).error_code == "not_found", "who cannot play in it any more");
        return check_parts(c, why);
    }

    bool ct008_older_save(std::string& why)
    {
        const fs::path root = fresh_dir("ct008");
        std::string uuid, e;
        std::int64_t film = 0;
        const std::string stars = "SELECT group_concat(movie_id||':'||star_power,',') FROM (SELECT r.movie_id,m.star_power FROM release_market m JOIN release_run r ON r.id=m.run_id ORDER BY r.id,m.market_id);";
        std::string before;
        std::vector<std::int64_t> power;
        const auto measure = [&](SqliteConnection& c) {
            std::vector<std::int64_t> out;
            const std::int64_t films = scalar(c, "SELECT count(*) FROM movie;");
            for (std::int64_t i = 0; i < films; i += std::max<std::int64_t>(1, films / 40))
            {
                std::int64_t star = 0;
                ac::film_star_power(c, scalar(c, "SELECT id FROM movie ORDER BY id LIMIT 1 OFFSET " + n(i) + ";"), 1, star, nullptr);
                out.push_back(star);
            }
            return out;
        };
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 5U), why));
            uuid = svc.open_uuid();
            film = create_project(svc, "Paper Boats", "drama", "low", why);
            REQUIRE(film != 0);
            REQUIRE(advance_days(svc, 100, why));
            before = text_scalar(svc.writer(), stars);
            power = measure(svc.writer());
        }
        {
            SqliteConnection c;
            CHECK(c.open(plat::utf8_from_path(root / plat::path_from_utf8(uuid) / "career.sqlite3")), "open the file");
            REQUIRE(older_saves::remove_cast_size(c, &why));
            CHECK(scalar(c, "PRAGMA user_version;") == 22, "a file of schema 22");
        }
        ac::CareerService svc(root);
        CHECK(svc.open_career(uuid, &e), "open the older save: " + e);
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "PRAGMA user_version;") == 27 && scalar(c, "SELECT count(*) FROM rule_version WHERE id=35;") == 1, "upgraded to schema 24");
        CHECK(!before.empty() && text_scalar(c, stars) == before && measure(c) == power, "films are as famous as they were");
        CHECK(parts(c, film, "lead_actor") == 2 && add_part(svc, film, "lead_actor").ok && parts(c, film, "lead_actor") == 3 && drop_part(svc, role_of(c, film, "supporting_actor", 2)).ok, "a planned film can grow and shrink");
        svc.close_career();
        CHECK(svc.open_career(uuid, &e) && scalar(svc.writer(), "SELECT count(*) FROM rule_version WHERE id=35;") == 1 && parts(svc.writer(), film, "lead_actor") == 3, "and stays that way");
        REQUIRE(advance_days(svc, 120, why));
        return check_parts(svc.writer(), why);
    }

    bool ct009_repeatable(std::string& why)
    {
        std::vector<std::uint64_t> prints;
        for (const std::int64_t step : {std::int64_t{60}, std::int64_t{7}})
        {
            const fs::path root = fresh_dir("ct009_" + n(step));
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 21U), why));
            const std::int64_t film = create_project(svc, "Nine Doors", "horror", "low", why);
            REQUIRE(film != 0);
            ac::CareerCommand twice;
            twice.command_id = "twice";
            twice.kind = ac::CommandKind::Studio;
            twice.studio_action = ac::StudioAction::AddPart;
            twice.studio.project_id = film;
            twice.studio.role_kind = "supporting_actor";
            const ac::CommandResult one = svc.execute(twice), again = svc.execute(twice);
            CHECK(one.ok && !one.duplicate && again.ok && again.duplicate && again.result_json == one.result_json && parts(svc.writer(), film, "supporting_actor") == 3, "an order that arrives twice counts once");
            twice.studio.role_kind = "lead_actor";
            CHECK(!svc.execute(twice).ok && parts(svc.writer(), film, "lead_actor") == 2, "and its number belongs to that order alone");
            CHECK(drop_part(svc, role_of(svc.writer(), film, "lead_actor", 2)).ok, "drop");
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

    bool ct010_pages(std::string& why)
    {
        ac::CareerService svc(fresh_dir("ct010"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        SqliteConnection& c = svc.writer();
        const std::int64_t film = create_project(svc, "Room for Many", "comedy", "low", why);
        REQUIRE(film != 0);
        CHECK(add_part(svc, film, "lead_actor").ok && add_part(svc, film, "director").ok && add_part(svc, film, "supporting_actor").ok && drop_part(svc, role_of(c, film, "supporting_actor", 1)).ok, "change the parts");
        const pc::QueryPage page = pc::query_page(c, request("project_roles", film));
        std::string order;
        for (const pc::QueryRow& row : page.rows) order += text_of(row, "role_kind").substr(0, 2) + n(int_of(row, "billing_order")) + " ";
        CHECK(page.ok && order == "di1 di2 wr1 le1 le2 le3 su2 su3 ci1 co1 ed1 ", "the parts in the order of the credits: " + order + page.error);
        const std::int64_t movie = scalar(c, "SELECT min(movie_id) FROM movie_credit WHERE role_kind='director';");
        const std::int64_t other = scalar(c, "SELECT min(p.id) FROM person p WHERE NOT EXISTS(SELECT 1 FROM movie_credit m WHERE m.movie_id=" + n(movie) + " AND m.person_id=p.id);");
        CHECK(c.execute(("INSERT INTO movie_credit(movie_id,person_id,role_kind,billing_order) VALUES(" + n(movie) + "," + n(other) + ",'director',2);").c_str()), "a film of two directors");
        const auto name = [&](int billing) { return text_scalar(c, "SELECT p.name FROM movie_credit m JOIN person p ON p.id=m.person_id WHERE m.movie_id=" + n(movie) + " AND m.role_kind='director' AND m.billing_order=" + n(billing) + ";"); };
        pc::PageRequest q = request("movies");
        q.text = text_scalar(c, "SELECT title FROM movie WHERE id=" + n(movie) + ";");
        const pc::QueryPage films = pc::query_page(c, q);
        bool both = false;
        for (const pc::QueryRow& row : films.rows) both = both || (int_of(row, "id") == movie && text_of(row, "director") == name(1) + " & " + name(2));
        CHECK(films.ok && both, "both directors are named: " + films.error);
        REQUIRE(advance_days(svc, 200, why));
        const pc::QueryPage works = pc::query_page(c, request("industry_projects"));
        CHECK(works.ok && works.total > 0 && !text_of(works.rows[0], "director").empty(), "and those of films in the making: " + works.error);
        return true;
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
        {"CT-001", "how much the names of a team pull", ct001_fame},
        {"CT-002", "parts are added and dropped while a film is planned", ct002_parts},
        {"CT-003", "a film with two directors, four leads and eight supporting actors", ct003_large_cast},
        {"CT-004", "a film with nobody but the three it needs", ct004_small_cast},
        {"CT-005", "stars make people hear about a film, each one less than the one before", ct005_stars},
        {"CT-006", "rival studios choose casts by the size of the film and pay no more in all", ct006_rivals},
        {"CT-007", "a sequel starts with the parts of the film before", ct007_sequel},
        {"CT-008", "a schema 22 save upgrades and its planned films can grow", ct008_older_save},
        {"CT-009", "the same orders give the same world, and an order counts once", ct009_repeatable},
        {"CT-010", "the pages: parts in order, every director by name", ct010_pages},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_casting_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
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
    std::printf("\n%d/%d casting tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
