#include "long_term.h"

#include "businesses.h"
#include "coproductions.h"
#include "film_facts.h"
#include "franchise_phases.h"
#include "people_traits.h"
#include "premium_formats.h"
#include "release_rules.h"
#include "release_operations.h"
#include "studio_economy.h"
#include "studio_operations.h"
#include "studio_rules.h"
#include "world_data_pack.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/hash/fnv1a.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/career_repository.h"
#include "../../persistence/career/sql_query.h"

#include <algorithm>
#include <array>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    namespace cal = core::calendar;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace rights_detail;

    // =====================================================================
    // Rules
    // =====================================================================

    const char* craft_name(Craft craft) noexcept
    {
        switch (craft)
        {
        case Craft::Actor: return "actor";
        case Craft::Director: return "director";
        case Craft::Cinematographer: return "cinematographer";
        case Craft::Composer: return "composer";
        case Craft::Editor: return "editor";
        case Craft::Writer:
        default: return "writer";
        }
    }

    Craft craft_of(const std::string& profession) noexcept
    {
        for (const Craft craft : kAllCrafts)
        {
            if (profession == craft_name(craft)) return craft;
        }
        return Craft::Writer;
    }

    std::int64_t craft_after_year(Craft craft, std::int64_t value, std::int64_t potential, std::int64_t age, std::int64_t films) noexcept
    {
        const std::int64_t left = std::max<std::int64_t>(0, potential - value);
        const std::int64_t speed = age < 30 ? 150 : (age < 45 ? 100 : (age < 60 ? 60 : 30));
        const std::int64_t learned = left * (kLearnBp + kLearnPerFilmBp * std::min(films, kLearnFilmsMost)) / 10'000 * speed / 100;
        const std::int64_t past = std::max<std::int64_t>(0, age - best_until(craft));
        return clamp_i64(value + learned - std::min(kCraftLossMost, past * kCraftLossPerYear), 0, 10'000);
    }

    std::int64_t presence_after_year(std::int64_t value, std::int64_t age, std::int64_t films) noexcept
    {
        const std::int64_t change = age > kPresenceUntilAge ? -kPresenceLoss : std::min(films, kLearnFilmsMost) * kPresencePerFilm * (10'000 - value) / 10'000;
        return clamp_i64(value + change, 0, 10'000);
    }

    std::int64_t fame_after_year(std::int64_t rating, std::int64_t quiet_years) noexcept
    {
        if (rating <= kFameFloor) return rating;
        const std::int64_t pct = quiet_years < 1 ? kFameWorkingPct : (quiet_years < 3 ? kFameQuietPct : kFameForgottenPct);
        return std::max(kFameFloor, rating - rating * rating / 10'000 * pct / 100);
    }

    std::int64_t retire_chance_bp(Craft craft, std::int64_t age, std::int64_t quiet_years, std::int64_t fame) noexcept
    {
        if (age >= kLastAge) return 10'000;
        std::int64_t chance = age > best_until(craft) ? kRetireStartBp + (age - best_until(craft)) * kRetirePerYearBp : 0;
        if (fame < kFamous && quiet_years >= kIdleYears) chance += quiet_years >= kLongIdleYears ? kLongIdleLeaveBp : kIdleLeaveBp;
        return std::min<std::int64_t>(10'000, chance);
    }

    std::int64_t reputation_after_year(std::int64_t reputation, bool quiet) noexcept
    {
        return reputation <= kReputationKept ? reputation : std::max(kReputationKept, reputation - reputation * reputation / 10'000 * (quiet ? kQuietYearPct : kPassingYearPct) / 100);
    }

    CourseWeights course_weights(std::int64_t level_pct, std::int64_t start_admissions_milli) noexcept
    {
        // Far from its start a country tends to come back; where people seldom go there is more room to grow.
        const std::int64_t away = level_pct - 100;
        CourseWeights w;
        w.steady = 35;
        w.growing = clamp_i64(35 - away + (start_admissions_milli < 1'200 ? 10 : 0), 5, 80);
        w.shrinking = clamp_i64(30 + away + (start_admissions_milli >= 2'500 ? 5 : 0), 5, 80);
        return w;
    }

    std::int64_t population_growth_bp(const std::string& market_code, std::int32_t year)
    {
        const MarketTemplate* t = find_market_template(market_code);
        const std::int64_t today = t != nullptr ? t->population_growth_bp : kUnknownCountryGrowthBp;
        const std::int64_t after = std::max<std::int64_t>(0, year - 2026);
        return today * std::max<std::int64_t>(0, 100 - after * kPopulationSlowdownPct) / 100;
    }

    std::int64_t screens_after_year(std::int64_t screens, std::int64_t wanted) noexcept
    {
        const std::int64_t most = std::max<std::int64_t>(1, screens * kScreensStepPct / 100);
        return screens + clamp_i64(wanted - screens, -most, most);
    }

    // =====================================================================
    // Shared facts
    // =====================================================================

    bool takes_no_new_work(SqliteConnection& conn, std::int64_t person_id, std::int64_t now, bool& out, std::string* e)
    {
        Sql q(conn, "SELECT 1 FROM person WHERE id=? AND (status<>'active' OR stops_at<=?);");
        q.i(person_id).i(now);
        out = q.next();
        return q.ok() ? true : q.fail_into(e);
    }

    std::int64_t usual_inflation_bp(std::int64_t at_start_bp, std::int64_t years) noexcept
    {
        return kNormalInflationBp + (at_start_bp - kNormalInflationBp) * kInflationHalfYears / (kInflationHalfYears + std::max<std::int64_t>(0, years));
    }

    bool load_market_drift(SqliteConnection& conn, std::int64_t at, std::map<std::int64_t, MarketDrift>& out, std::string* e)
    {
        out.clear();
        const cal::CivilDate date = cal::date_from_minute(at);
        Sql q(conn,
            "SELECT m.id,m.code,f.inflation_bp,f.demand_index,f.admissions_per_capita_milli,c.from_minute,c.yearly_bp,c.from_admissions_milli,f.at_minute FROM market m "
            "JOIN market_snapshot f ON f.market_id=m.id AND f.at_minute=(SELECT min(x.at_minute) FROM market_snapshot x WHERE x.market_id=m.id) "
            "LEFT JOIN market_course c ON c.market_id=m.id AND c.from_minute=(SELECT max(y.from_minute) FROM market_course y WHERE y.market_id=m.id AND y.from_minute<?) ORDER BY m.id;");
        q.i(at);
        while (q.next())
        {
            MarketDrift d;
            d.inflation_bp = usual_inflation_bp(q.col_i(2), date.year - cal::date_from_minute(q.col_i(8)).year);
            d.demand_index = q.col_i(3);
            d.growth_bp = population_growth_bp(q.col_t(1), date.year);
            const std::int64_t first = q.col_i(4);
            d.admissions_milli = first;
            if (const std::optional<std::int64_t> from = q.col_opt(5); from.has_value())
            {
                const cal::CivilDate began = cal::date_from_minute(*from);
                const std::int64_t months = (date.year - began.year) * 12 + static_cast<std::int64_t>(date.month) - static_cast<std::int64_t>(began.month);
                const std::int64_t start = q.col_i(7);
                d.admissions_milli = clamp_i64(start + start * q.col_i(6) * months / 120'000, first * kLeastAdmissionsPct / 100, first * kMostAdmissionsPct / 100);
            }
            out[q.col_i(0)] = d;
        }
        return q.ok() ? true : q.fail_into(e);
    }

    namespace
    {
        constexpr std::int64_t kDay = cal::kCalMinutesPerDay;
        constexpr std::int64_t kYear = 525'949; // minutes, on average

        std::int64_t isqrt(std::int64_t v)
        {
            if (v <= 0) return 0;
            std::int64_t x = v, y = (x + 1) / 2;
            while (y < x)
            {
                x = y;
                y = (x + v / x) / 2;
            }
            return x;
        }

        std::int64_t age_at(std::int64_t born_at, std::int64_t now) { return (now - born_at) / kYear; }

        /** Films as the public knows them, from before the career and since: movie_id and the day it first opened. */
        constexpr const char* kOpenings =
            "(SELECT movie_id,released_at AS opened_at FROM historical_release UNION ALL SELECT movie_id,release_at FROM release_run WHERE kind='original' AND status IN('playing','completed'))";

        struct Country
        {
            std::string name, code;
            std::int64_t population = 0, admissions_milli = 0, ticket_minor = 0, demand = 0, inflation = 0;
            std::int64_t first_yearly = 1; // people times visits when counting began
            std::int64_t first_demand = 0;
            std::string currency;

            std::int64_t yearly() const { return population / 1'000 * admissions_milli; }
            /** What a number of people or companies at the start becomes as cinema-going grows: with the square root. */
            std::int64_t grown(std::int64_t number) const { return (number * isqrt(scaled(yearly(), 100'000'000, std::max<std::int64_t>(1, first_yearly))) + 5'000) / 10'000; }
        };

        bool load_countries(SqliteConnection& conn, std::int64_t until, std::map<std::int64_t, Country>& out, std::string* e)
        {
            out.clear();
            Sql q(conn,
                "SELECT m.id,m.name,m.currency_code,s.population,s.admissions_per_capita_milli,s.avg_ticket_price_minor,s.demand_index,s.inflation_bp,f.population/1000*f.admissions_per_capita_milli,f.demand_index,m.code FROM market m "
                "JOIN market_snapshot s ON s.market_id=m.id AND s.at_minute=(SELECT max(x.at_minute) FROM market_snapshot x WHERE x.market_id=m.id AND x.at_minute<=?) "
                "JOIN market_snapshot f ON f.market_id=m.id AND f.at_minute=(SELECT min(y.at_minute) FROM market_snapshot y WHERE y.market_id=m.id) ORDER BY m.id;");
            q.i(until);
            while (q.next())
            {
                Country c;
                c.name = q.col_t(1);
                c.currency = q.col_t(2);
                c.population = q.col_i(3);
                c.admissions_milli = q.col_i(4);
                c.ticket_minor = q.col_i(5);
                c.demand = q.col_i(6);
                c.inflation = q.col_i(7);
                c.first_yearly = std::max<std::int64_t>(1, q.col_i(8));
                c.first_demand = q.col_i(9);
                c.code = q.col_t(10);
                out[q.col_i(0)] = std::move(c);
            }
            return q.ok() ? true : q.fail_into(e);
        }

        struct Change
        {
            const char* kind = "";
            std::int64_t market = 0;
            std::int64_t person = 0, company = 0;
            std::optional<std::int64_t> value;
            std::string detail;
        };

        bool record(StudioContext& ctx, const Change& c, std::string* e)
        {
            Sql ins(ctx.conn(), "INSERT INTO industry_change(kind,at_minute,market_id,person_id,company_id,value,detail,rule_version_id) VALUES(?,?,?,?,?,?,?,?);");
            ins.t(c.kind).i(ctx.now()).i(c.market);
            if (c.person != 0) ins.i(c.person);
            else ins.n();
            if (c.company != 0) ins.i(c.company);
            else ins.n();
            ins.opt(c.value);
            if (!c.detail.empty()) ins.t(c.detail);
            else ins.n();
            ins.i(kRuleLongTerm);
            return ins.exec(e);
        }

        // ------------------------------------------------------------ people

        struct Person
        {
            std::int64_t id = 0, home = 0, born = 0;
            std::optional<std::int64_t> stops_at;
            Craft craft = Craft::Actor;
            bool directs = false;
            std::int64_t skill = 0, potential = 0, presence = -1;
            std::int64_t seen_at = 0;    // when a film of theirs last opened, or when they came
            std::int64_t films = 0, films_of_year = 0;
            std::map<std::int64_t, std::int64_t> fame;

            std::int64_t fame_at_home() const
            {
                const auto it = fame.find(home);
                return it == fame.end() ? 0 : it->second;
            }
        };

        bool load_people(SqliteConnection& conn, std::int64_t now, std::int64_t career_start, std::vector<Person>& out, std::string* e)
        {
            out.clear();
            std::map<std::int64_t, std::size_t> at;
            const auto value = [](const char* key) {
                return std::string("(SELECT a.value FROM person_attribute a WHERE a.person_id=p.id AND a.attribute_key='") + key + "' ORDER BY a.at_minute DESC LIMIT 1)";
            };
            {
                static const std::string sql =
                    "SELECT p.id,p.home_market_id,p.born_at,p.stops_at,f.profession,EXISTS(SELECT 1 FROM person_profession d WHERE d.person_id=p.id AND d.profession='director')," + value("craft") + "," + value("potential") +
                    "," + value("screen_presence") + ",(SELECT i.at_minute FROM industry_change i WHERE i.person_id=p.id AND i.kind='newcomer') FROM person p "
                    "JOIN person_profession f ON f.person_id=p.id AND f.is_primary=1 AND f.profession IN('actor','director','writer','cinematographer','composer','editor') WHERE p.status='active' ORDER BY p.id;";
                Sql q(conn, sql.c_str());
                while (q.next())
                {
                    Person p;
                    p.id = q.col_i(0);
                    p.home = q.col_i(1);
                    p.born = q.col_i(2);
                    p.stops_at = q.col_opt(3);
                    p.craft = craft_of(q.col_t(4));
                    p.directs = q.col_i(5) != 0;
                    p.skill = q.col_opt(6).value_or(5'000);
                    p.potential = std::max(p.skill, q.col_opt(7).value_or(5'000));
                    p.presence = q.col_opt(8).value_or(-1);
                    p.seen_at = q.col_opt(9).value_or(career_start);
                    at[p.id] = out.size();
                    out.push_back(std::move(p));
                }
                if (!q.ok()) return q.fail_into(e);
            }
            {
                static const std::string sql = "SELECT c.person_id,max(o.opened_at),count(DISTINCT c.movie_id),count(DISTINCT CASE WHEN o.opened_at>=? THEN c.movie_id END) FROM movie_credit c JOIN " +
                                               std::string(kOpenings) + " o ON o.movie_id=c.movie_id GROUP BY c.person_id;";
                Sql q(conn, sql.c_str());
                q.i(cal::add_months(now, -12));
                while (q.next())
                {
                    const auto it = at.find(q.col_i(0));
                    if (it == at.end()) continue;
                    Person& p = out[it->second];
                    p.seen_at = std::max(p.seen_at, q.col_i(1));
                    p.films = q.col_i(2);
                    p.films_of_year = q.col_i(3);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            Sql q(conn,
                "SELECT p.id,m.id,r.rating FROM person p CROSS JOIN market m CROSS JOIN person_popularity r ON r.person_id=p.id AND r.market_id=m.id "
                "AND r.at_minute=(SELECT max(x.at_minute) FROM person_popularity x WHERE x.person_id=p.id AND x.market_id=m.id);");
            while (q.next())
            {
                const auto it = at.find(q.col_i(0));
                if (it != at.end()) out[it->second].fame[q.col_i(1)] = q.col_i(2);
            }
            return q.ok() ? true : q.fail_into(e);
        }

        bool set_attribute(StudioContext& ctx, std::int64_t person, const char* key, std::int64_t value, std::string* e)
        {
            Sql ins(ctx.conn(), "INSERT INTO person_attribute(person_id,attribute_key,at_minute,value,visibility,rule_version_id) VALUES(?,?,?,?,'hidden',?);");
            ins.i(person).t(key).i(ctx.now()).i(value).i(kRuleLongTerm);
            return ins.exec(e);
        }

        bool set_fame(StudioContext& ctx, std::int64_t person, std::int64_t market, std::int64_t rating, std::string* e)
        {
            Sql ins(ctx.conn(), "INSERT INTO person_popularity(person_id,market_id,at_minute,rating) VALUES(?,?,?,?) ON CONFLICT(person_id,market_id,at_minute) DO UPDATE SET rating=excluded.rating;");
            ins.i(person).i(market).i(ctx.now()).i(rating);
            return ins.exec(e);
        }

        bool stop(StudioContext& ctx, const Person& p, std::int64_t at, std::string* e)
        {
            Sql u(ctx.conn(), "UPDATE person SET stops_at=? WHERE id=?;");
            u.i(at).i(p.id);
            return u.exec(e);
        }

        /** A year older: what people learn and lose, who fades from memory, who starts something new and who decides to stop. */
        bool people_grow_older(StudioContext& ctx, std::string* e)
        {
            std::vector<Person> people;
            const std::int64_t now = ctx.now();
            if (!load_people(ctx.conn(), now, ctx.state().start_minute, people, e)) return false;
            for (const Person& p : people)
            {
                const std::int64_t age = age_at(p.born, now), quiet = (now - p.seen_at) / kYear;
                const std::int64_t skill = craft_after_year(p.craft, p.skill, p.potential, age, p.films_of_year);
                if (skill != p.skill && !set_attribute(ctx, p.id, "craft", skill, e)) return false;
                if (p.presence >= 0)
                {
                    const std::int64_t presence = presence_after_year(p.presence, age, p.films_of_year);
                    if (presence != p.presence && !set_attribute(ctx, p.id, "screen_presence", presence, e)) return false;
                }
                const std::int64_t home_fame = p.fame_at_home();
                for (const auto& [market, rating] : p.fame)
                {
                    const std::int64_t after = fame_after_year(rating, quiet);
                    if (after != rating && !set_fame(ctx, p.id, market, after, e)) return false;
                }
                const std::int64_t roll = uniform_i64(ctx.rng(), 0, 9'999), change = uniform_i64(ctx.rng(), 0, 9'999);
                if (p.stops_at.has_value()) continue;
                if (roll < retire_chance_bp(p.craft, age, quiet, home_fame))
                {
                    // Somebody everybody knows says so a year ahead: there is time for one more film.
                    const bool famous = home_fame >= kFamous;
                    const std::int64_t at = famous ? cal::add_months(now, 12) : now;
                    if (!stop(ctx, p, at, e) || (famous && !record(ctx, Change{"retiring", p.home, p.id, 0, at, ""}, e))) return false;
                    continue;
                }
                if (!p.directs && p.craft != Craft::Composer && age >= kNewDirectorAge && p.films >= kNewDirectorFilms && change < kNewDirectorBp)
                {
                    Sql ins(ctx.conn(), "INSERT INTO person_profession(person_id,profession,is_primary) VALUES(?,'director',0);");
                    ins.i(p.id);
                    if (!ins.exec(e) || !record(ctx, Change{"new_profession", p.home, p.id, 0, p.films, "director"}, e)) return false;
                }
            }
            return true;
        }

        /** Those who have decided to stop leave as soon as everything they signed is done. */
        bool people_leave(StudioContext& ctx, std::string* e)
        {
            {
                // An idea nobody has taken up yet goes with them.
                Sql u(ctx.conn(),
                    "UPDATE project_pitch SET status='expired',responded_at=?1,chain_closed=1 WHERE status='pending' AND EXISTS(SELECT 1 FROM person p WHERE p.id IN(project_pitch.director_person_id,project_pitch.writer_person_id) "
                    "AND p.stops_at<=?1);");
                u.i(ctx.now());
                if (!u.exec(e)) return false;
            }
            struct Leaving
            {
                std::int64_t id, market, films;
            };
            std::vector<Leaving> leaving;
            {
                static const std::string sql =
                    "SELECT p.id,p.home_market_id,(SELECT count(DISTINCT c.movie_id) FROM movie_credit c JOIN " + std::string(kOpenings) + " o ON o.movie_id=c.movie_id WHERE c.person_id=p.id) FROM person p "
                    "WHERE p.status='active' AND p.stops_at<=? AND NOT EXISTS(SELECT 1 FROM talent_contract k WHERE k.person_id=p.id AND k.status='active') "
                    "AND NOT EXISTS(SELECT 1 FROM talent_offer o WHERE o.person_id=p.id AND o.status='pending') ORDER BY p.id;";
                Sql q(ctx.conn(), sql.c_str());
                q.i(ctx.now());
                while (q.next()) leaving.push_back({q.col_i(0), q.col_i(1), q.col_i(2)});
                if (!q.ok()) return q.fail_into(e);
            }
            for (const Leaving& p : leaving)
            {
                Sql u(ctx.conn(), "UPDATE person SET status='retired',retired_at=? WHERE id=?;");
                u.i(ctx.now()).i(p.id);
                if (!u.exec(e) || !record(ctx, Change{"retired", p.market, p.id, 0, p.films, ""}, e)) return false;
            }
            return true;
        }

        struct Origin
        {
            const char* code;
            std::int64_t weight;
            std::int64_t skill_lo, skill_hi; // of the potential (pct)
            std::int64_t fame_lo, fame_hi;   // at home
        };
        constexpr std::array<Origin, 6> kActorOrigins = {{{"acting_school", 30, 55, 80, 100, 900},
                                                          {"theatre", 25, 65, 90, 200, 1'200},
                                                          {"short_films", 18, 50, 75, 100, 900},
                                                          {"television", 14, 50, 80, 1'500, 4'000},
                                                          {"music", 6, 35, 60, 2'000, 4'500},
                                                          {"modelling", 7, 35, 60, 800, 2'500}}};
        constexpr std::array<Origin, 5> kDirectorOrigins = {{{"film_school", 35, 55, 80, 100, 700},
                                                             {"short_films", 25, 55, 85, 100, 900},
                                                             {"commercials", 15, 50, 75, 100, 900},
                                                             {"television", 15, 55, 85, 500, 1'800},
                                                             {"theatre", 10, 60, 85, 300, 1'500}}};
        constexpr std::array<Origin, 5> kWriterOrigins = {{{"film_school", 28, 50, 80, 50, 500},
                                                           {"novels", 22, 60, 90, 300, 2'000},
                                                           {"television", 20, 55, 85, 200, 1'200},
                                                           {"journalism", 15, 50, 80, 100, 900},
                                                           {"theatre", 15, 60, 85, 100, 900}}};

        constexpr std::array<Origin, 5> kCinematographerOrigins = {{{"film_school", 32, 55, 80, 50, 500},
                                                                    {"camera_crew", 30, 60, 90, 100, 600},
                                                                    {"commercials", 18, 55, 80, 100, 700},
                                                                    {"photography", 12, 50, 75, 100, 900},
                                                                    {"television", 8, 55, 80, 100, 600}}};
        constexpr std::array<Origin, 5> kComposerOrigins = {{{"music_school", 30, 60, 85, 50, 600},
                                                             {"bands", 27, 50, 80, 500, 3'000},
                                                             {"commercials", 18, 50, 75, 50, 500},
                                                             {"television", 15, 55, 85, 200, 1'200},
                                                             {"theatre", 10, 60, 85, 100, 700}}};
        constexpr std::array<Origin, 4> kEditorOrigins = {{{"film_school", 35, 55, 80, 50, 400},
                                                           {"television", 30, 55, 85, 100, 600},
                                                           {"cutting_room", 20, 60, 90, 50, 400},
                                                           {"commercials", 15, 50, 75, 50, 400}}};

        template <std::size_t N>
        const Origin& pick_origin(core::random::RandomEngine& rng, const std::array<Origin, N>& origins)
        {
            std::int64_t total = 0;
            for (const Origin& o : origins) total += o.weight;
            std::int64_t roll = uniform_i64(rng, 0, total - 1);
            for (const Origin& o : origins)
            {
                if (roll < o.weight) return o;
                roll -= o.weight;
            }
            return origins.front();
        }

        const Origin& origin_for(core::random::RandomEngine& rng, Craft craft)
        {
            switch (craft)
            {
            case Craft::Actor: return pick_origin(rng, kActorOrigins);
            case Craft::Director: return pick_origin(rng, kDirectorOrigins);
            case Craft::Cinematographer: return pick_origin(rng, kCinematographerOrigins);
            case Craft::Composer: return pick_origin(rng, kComposerOrigins);
            case Craft::Editor: return pick_origin(rng, kEditorOrigins);
            case Craft::Writer:
            default: return pick_origin(rng, kWriterOrigins);
            }
        }

        std::int64_t bell(core::random::RandomEngine& rng)
        {
            const std::int64_t a = uniform_i64(rng, 0, 10'000), b = uniform_i64(rng, 0, 10'000), c = uniform_i64(rng, 0, 10'000);
            return (a + b + c) / 3;
        }

        bool new_person(StudioContext& ctx, Craft craft, std::int64_t market, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            core::random::RandomEngine& rng = ctx.rng();
            const std::uint32_t style = name_style_of_market(conn, market);
            std::string name;
            for (int attempt = 0; attempt < 40; ++attempt)
            {
                name = make_person_name(rng, style);
                std::int64_t taken = 0;
                Sql q(conn, "SELECT EXISTS(SELECT 1 FROM person WHERE name=?);");
                q.t(name);
                if (!q.one(taken, e)) return false;
                if (taken == 0) break;
            }
            const std::int64_t youngest = craft == Craft::Actor ? 18 : (craft == Craft::Director ? 25 : 22), span = craft == Craft::Actor ? 10 : 15;
            const std::int64_t draw = uniform_i64(rng, 0, 10'000), age = youngest + draw * draw / 10'000 * span / 10'000;
            const std::int64_t born = cal::start_of_day(ctx.now()) - age * kYear - uniform_i64(rng, 0, 364) * kDay;
            const Origin& origin = origin_for(rng, craft);
            {
                Sql ins(conn, "INSERT INTO person(name,home_market_id,born_at,debut_at,status) VALUES(?,?,?,NULL,'active');");
                ins.t(name).i(market).i(cal::start_of_day(born));
                if (!ins.exec(e)) return false;
            }
            const std::int64_t id = pc::last_insert_id(conn);
            // A second profession is as common as among those who were there before.
            const std::int64_t extra = uniform_i64(rng, 0, 99);
            const char* second = craft == Craft::Director ? (extra < 30 ? "writer" : nullptr)
                                 : craft == Craft::Actor || craft == Craft::Writer ? (extra < (craft == Craft::Writer ? 12 : 4) ? "director" : nullptr)
                                                                                   : nullptr;
            for (const char* profession : {craft_name(craft), second})
            {
                if (profession == nullptr) continue;
                Sql ins(conn, "INSERT INTO person_profession(person_id,profession,is_primary) VALUES(?,?,?);");
                ins.i(id).t(profession).i(profession == second ? 0 : 1);
                if (!ins.exec(e)) return false;
            }
            const std::int64_t potential = std::max(bell(rng), bell(rng));
            const std::pair<const char*, std::int64_t> attributes[] = {{"craft", potential * uniform_i64(rng, origin.skill_lo, origin.skill_hi) / 100},
                                                                     {"potential", potential},
                                                                     {"professionalism", bell(rng)},
                                                                     {"ambition", bell(rng)},
                                                                     {"reliability", bell(rng)},
                                                                     {"screen_presence", craft == Craft::Actor ? bell(rng) : -1}};
            for (const auto& [key, value] : attributes)
            {
                if (value >= 0 && !set_attribute(ctx, id, key, value, e)) return false;
            }
            return set_fame(ctx, id, market, uniform_i64(rng, origin.fame_lo, origin.fame_hi), e) && give_traits(conn, ctx.state().seed, id, ctx.now(), e) && record(ctx, Change{"newcomer", market, id, 0, age, origin.code}, e);
        }

        /** Newcomers take the places of those who left, a quarter of them a month. */
        bool people_arrive(StudioContext& ctx, const std::map<std::int64_t, Country>& countries, std::string* e)
        {
            struct Pool
            {
                std::string craft;
                std::int64_t market, base, have;
            };
            std::vector<Pool> pools;
            {
                Sql q(ctx.conn(),
                    "SELECT b.kind,b.market_id,b.number,(SELECT count(*) FROM person p JOIN person_profession f ON f.person_id=p.id AND f.profession=b.kind AND f.is_primary=1 WHERE p.home_market_id=b.market_id AND "
                    "p.status='active' AND (p.stops_at IS NULL OR p.stops_at>?)) FROM industry_base b WHERE b.kind<>'studio' ORDER BY b.kind,b.market_id;");
                q.i(ctx.now());
                while (q.next()) pools.push_back({q.col_t(0), q.col_i(1), q.col_i(2), q.col_i(3)});
                if (!q.ok()) return q.fail_into(e);
            }
            for (const Pool& pool : pools)
            {
                const std::int64_t missing = countries.at(pool.market).grown(pool.base) - pool.have;
                if (missing <= 0) continue;
                const std::int64_t count = missing / 4 + (uniform_i64(ctx.rng(), 0, 3) < missing % 4 ? 1 : 0);
                const Craft craft = craft_of(pool.craft);
                for (std::int64_t i = 0; i < count; ++i)
                {
                    if (!new_person(ctx, craft, pool.market, e)) return false;
                }
            }
            return true;
        }

        // ------------------------------------------------------------ studios

        struct Studio
        {
            std::int64_t id = 0, home = 0, risk = 0, slate = 0, reputation = 0;
            std::string name, currency;
            std::optional<std::int64_t> trouble_since;
            bool only_films = false;             // no other business that could carry it
            bool busy = false;                   // something in the works or in cinemas
            bool open_talks = false;
            std::optional<std::int64_t> owes_since; // T7.2: unpaid bills, or a late payment to the bank
            bool given_up = false;                  // its owners close it
            std::int64_t available = 0, smallest = 0;
        };

        bool load_studios(SqliteConnection& conn, std::vector<Studio>& out, std::string* e)
        {
            out.clear();
            {
                Sql q(conn,
                    "SELECT c.id,c.home_market_id,s.risk_appetite,s.slate_target,c.reputation,c.name,c.operating_currency,s.trouble_since,(SELECT count(*) FROM company_role r WHERE r.company_id=c.id)=1,"
                    "EXISTS(SELECT 1 FROM project p WHERE p.lead_company_id=c.id AND p.origin='career' AND p.stage NOT IN('catalogue','cancelled')) OR "
                    "EXISTS(SELECT 1 FROM release_run r WHERE r.producer_id=c.id AND r.status IN('planned','booking','playing')) OR "
                    "EXISTS(SELECT 1 FROM coproduction x WHERE x.partner_id=c.id AND x.status IN('signed','running') AND x.ends_at IS NULL)," // a film of a partner that has not opened
                    "EXISTS(SELECT 1 FROM license_negotiation n WHERE n.producer_id=c.id AND n.status='open') OR EXISTS(SELECT 1 FROM showcase x WHERE x.company_id=c.id AND x.status='planned') OR "
                    "EXISTS(SELECT 1 FROM rerelease_proposal o WHERE o.owner_id=c.id AND o.status='open') OR EXISTS(SELECT 1 FROM ancillary_talk t WHERE t.status='open' AND (t.seller_id=c.id OR t.buyer_id=c.id)) OR "
                    "EXISTS(SELECT 1 FROM crossover_talk t WHERE t.status='open' AND (t.owner_id=c.id OR t.asker_id=c.id)) OR EXISTS(SELECT 1 FROM partner_talk t WHERE t.status='open' AND (t.lead_id=c.id OR t.partner_id=c.id)) OR "
                    "EXISTS(SELECT 1 FROM edition_job j WHERE j.company_id=c.id AND j.state='active'),"
                    "(SELECT min(x.since) FROM (SELECT unpaid_since AS since FROM studio_finance WHERE company_id=c.id UNION ALL SELECT overdue_since FROM loan WHERE company_id=c.id AND status='open') x),"
                    "EXISTS(SELECT 1 FROM studio_finance f WHERE f.company_id=c.id AND f.closing_since IS NOT NULL) "
                    "FROM company c JOIN studio_profile s ON s.company_id=c.id WHERE c.status='active' AND c.is_player=0 ORDER BY c.id;");
                while (q.next())
                {
                    Studio s;
                    s.id = q.col_i(0);
                    s.home = q.col_i(1);
                    s.risk = q.col_i(2);
                    s.slate = q.col_i(3);
                    s.reputation = q.col_i(4);
                    s.name = q.col_t(5);
                    s.currency = q.col_t(6);
                    s.trouble_since = q.col_opt(7);
                    s.only_films = q.col_i(8) != 0;
                    s.busy = q.col_i(9) != 0;
                    s.open_talks = q.col_i(10) != 0;
                    s.owes_since = q.col_opt(11);
                    s.given_up = q.col_i(12) != 0;
                    out.push_back(std::move(s));
                }
                if (!q.ok()) return q.fail_into(e);
            }
            for (Studio& s : out)
            {
                std::int64_t cost = 0;
                if (!pc::available_cash(conn, s.id, s.currency, s.available, e) || !cost_worth(conn, s.id, tier_tickets(BudgetTier::Micro), cost, e)) return false;
                s.smallest = cost / 10 * 16; // with the people who make it, as rival studios plan
            }
            return true;
        }

        bool close_studio(StudioContext& ctx, const Studio& s, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            if (!partners_studio_closes(ctx, s.id, e) || !settle_debts(ctx, s.id, e) || !give_up_phases(conn, s.id, ctx.now(), e)) return false;
            Sql u(conn, "UPDATE company SET status='failed',closed_at=? WHERE id=?;");
            u.i(ctx.now()).i(s.id);
            Sql p(conn, "UPDATE project_pitch SET status='declined',responded_at=? WHERE to_company_id=? AND status='pending';");
            p.i(ctx.now()).i(s.id);
            std::int64_t films = 0;
            Sql q(conn, "SELECT count(*) FROM project p JOIN movie m ON m.project_id=p.id WHERE p.lead_company_id=? AND EXISTS(SELECT 1 FROM public_release r WHERE r.movie_id=m.id);");
            q.i(s.id);
            return u.exec(e) && p.exec(e) && q.one(films, e) && record(ctx, Change{"studio_closed", s.home, 0, s.id, films, s.given_up ? "owners" : ""}, e);
        }

        /** Who cannot pay for even the smallest film, and for how long; after a year of that a studio closes. One with nothing in the works closes sooner when it cannot pay its bills or its owners have given up on it. */
        bool studios_in_trouble(StudioContext& ctx, std::string* e)
        {
            std::vector<Studio> studios;
            if (!load_studios(ctx.conn(), studios, e)) return false;
            for (const Studio& s : studios)
            {
                if (s.only_films && !s.busy && !s.open_talks && (s.given_up || (s.owes_since.has_value() && ctx.now() - *s.owes_since >= days(kOwesTooLongDays))))
                {
                    if (!close_studio(ctx, s, e)) return false;
                    continue;
                }
                const bool trouble = s.only_films && !s.busy && s.available / 10'000 * kBoldest < s.smallest;
                if (trouble && s.trouble_since.has_value())
                {
                    if (ctx.now() - *s.trouble_since >= days(kTroubleDays) && !s.open_talks && !close_studio(ctx, s, e)) return false;
                    continue;
                }
                if (trouble == s.trouble_since.has_value()) continue;
                Sql u(ctx.conn(), "UPDATE studio_profile SET trouble_since=? WHERE company_id=?;");
                u.opt(trouble ? std::optional<std::int64_t>(ctx.now()) : std::nullopt).i(s.id);
                if (!u.exec(e)) return false;
            }
            return true;
        }

        /** What a studio plans for the new year follows what it can pay for and how last year's films did. */
        bool studios_make_plans(StudioContext& ctx, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t now = ctx.now(), year_ago = cal::add_months(now, -12);
            std::vector<Studio> studios;
            if (!load_studios(conn, studios, e)) return false;
            for (const Studio& s : studios)
            {
                std::int64_t usual = 0, started = 0, shown = 0, flops = 0;
                {
                    Sql q(conn, "SELECT COALESCE(CAST(avg(b) AS INTEGER),0) FROM (SELECT l.production_budget_minor AS b FROM project_plan l JOIN project p ON p.id=l.project_id WHERE p.lead_company_id=? AND l.greenlit_at IS NOT NULL "
                                "ORDER BY l.greenlit_at DESC,p.id DESC LIMIT 3);");
                    q.i(s.id);
                    if (!q.one(usual, e)) return false;
                }
                {
                    Sql q(conn, "SELECT count(*) FROM project WHERE lead_company_id=? AND origin='career' AND (created_at>=? OR stage NOT IN('catalogue','cancelled'));");
                    q.i(s.id).i(year_ago);
                    if (!q.one(started, e)) return false;
                }
                {
                    Sql q(conn, "SELECT count(*),COALESCE(sum(verdict IN('flop','disaster')),0) FROM release_run WHERE producer_id=? AND kind='original' AND status='completed' AND ended_at>=?;");
                    q.i(s.id).i(year_ago);
                    if (q.next())
                    {
                        shown = q.col_i(0);
                        flops = q.col_i(1);
                    }
                    if (!q.ok()) return q.fail_into(e);
                }
                const std::int64_t film = std::max(s.smallest, usual / 10 * 16);
                const std::int64_t payable = std::max<std::int64_t>(0, s.available) / std::max<std::int64_t>(1, film);
                std::int64_t slate = s.slate, risk = s.risk;
                const bool rich = payable >= kRichFilms && (shown == 0 || flops < shown); // T7.2
                if ((rich || (payable >= (s.slate <= kSmallSlate ? kSmallGrowFilms : kGrowFilms) && flops * 2 <= shown)) && s.slate < kMostSlate && started >= s.slate) ++slate;
                else if ((payable < kShrinkFilms || (shown >= 2 && flops == shown)) && s.slate > 1) --slate;
                // A studio that did nothing for a year although it could has been too careful.
                if (started == 0 && s.available >= s.smallest) risk = std::min(kBoldest, std::max(s.risk, s.risk + kBolder));
                if (slate == s.slate && risk == s.risk) continue;
                Sql u(conn, "UPDATE studio_profile SET slate_target=?,risk_appetite=? WHERE company_id=?;");
                u.i(slate).i(risk).i(s.id);
                if (!u.exec(e)) return false;
                if (slate != s.slate && !record(ctx, Change{slate > s.slate ? "studio_growing" : "studio_shrinking", s.home, 0, s.id, slate, ""}, e)) return false;
            }
            return true;
        }

        /** What a studio did years ago counts less, and one that showed nothing in cinemas for a calendar year is forgotten sooner. The player's too. */
        bool reputations_fade(StudioContext& ctx, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t from = cal::add_months(ctx.now(), -12);
            struct Name
            {
                std::int64_t id, before;
                bool quiet;
            };
            std::vector<Name> studios;
            {
                Sql q(conn,
                    "SELECT c.id,c.reputation,NOT EXISTS(SELECT 1 FROM release_run x WHERE x.producer_id=c.id AND x.status IN('playing','completed') AND (x.release_at>=?1 OR x.status='playing')) "
                    "FROM company c JOIN company_role r ON r.company_id=c.id AND r.role='studio' WHERE c.status='active' AND c.founded_at<=?1 ORDER BY c.id;");
                q.i(from);
                while (q.next()) studios.push_back({q.col_i(0), q.col_i(1), q.col_i(2) != 0});
                if (!q.ok()) return q.fail_into(e);
            }
            for (const auto& [id, before, quiet] : studios)
            {
                const std::int64_t after = reputation_after_year(before, quiet);
                if (after == before) continue;
                Sql u(conn, "UPDATE company SET reputation=? WHERE id=?;");
                u.i(after).i(id);
                Sql h(conn, "INSERT INTO reputation_history(company_id,at_minute,before_rating,after_rating,reason,rule_version_id) VALUES(?,?,?,?,?,?);");
                h.i(id).i(ctx.now()).i(before).i(after).t(quiet ? "quiet_year" : "passing_year").i(kRuleLongTerm);
                if (!u.exec(e) || !h.exec(e)) return false;
            }
            return true;
        }

        bool found_studio(StudioContext& ctx, std::int64_t market, const Country& country, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            core::random::RandomEngine& rng = ctx.rng();
            const std::uint32_t style = name_style_of_market(conn, market);
            std::string name;
            for (int attempt = 0; attempt < 64; ++attempt)
            {
                name = make_company_name(rng, CompanyKind::Studio, style);
                std::int64_t taken = 0;
                Sql q(conn, "SELECT EXISTS(SELECT 1 FROM company WHERE name=?);");
                q.t(name);
                if (!q.one(taken, e)) return false;
                if (taken == 0) break;
                if (attempt == 63) name += " " + country.name;
            }
            // Now and then somebody people know starts a studio of their own.
            std::int64_t founder = 0, fame = 0;
            if (uniform_i64(rng, 0, 99) < kFounderKnownPct)
            {
                std::vector<std::pair<std::int64_t, std::int64_t>> known;
                Sql q(conn,
                    "SELECT p.id,(SELECT x.rating FROM person_popularity x WHERE x.person_id=p.id AND x.market_id=p.home_market_id ORDER BY x.at_minute DESC LIMIT 1) AS fame FROM person p WHERE p.home_market_id=? AND p.status='active' "
                    "AND p.stops_at IS NULL AND p.born_at<=? AND fame>=? AND NOT EXISTS(SELECT 1 FROM industry_change i WHERE i.kind='studio_founded' AND i.person_id=p.id) ORDER BY p.id;");
                q.i(market).i(ctx.now() - kFounderAge * kYear).i(kFounderFame);
                while (q.next()) known.emplace_back(q.col_i(0), q.col_i(1));
                if (!q.ok()) return q.fail_into(e);
                if (!known.empty()) std::tie(founder, fame) = known[uniform_index(rng, known.size())];
            }
            const std::int64_t reputation = uniform_i64(rng, kNewStudioReputationLo, kNewStudioReputationHi) + fame / 5;
            {
                Sql ins(conn, "INSERT INTO company(name,home_market_id,operating_currency,founded_at,status,is_player,reputation) VALUES(?,?,?,?,'active',0,?);");
                ins.t(name).i(market).t(country.currency).i(ctx.now()).i(reputation);
                if (!ins.exec(e)) return false;
            }
            const std::int64_t id = pc::last_insert_id(conn);
            Sql role(conn, "INSERT INTO company_role(company_id,role) VALUES(?,'studio');");
            role.i(id);
            if (!role.exec(e) || !create_studio_profile(conn, ctx.state().seed, id, e)) return false;
            // As much money as a smaller studio of a new world begins with.
            std::int64_t scale = kOldMoneyScale, cash = 0;
            if (!money_scale(conn, scale, e)) return false;
            const std::int64_t size_bp = realistic(scale) ? company_size_bp(country.yearly() / 10'000 * country.demand) : 10'000;
            if (!tickets_worth(conn, id, (kStartingTicketsBase + reputation * kStartingTicketsPerPoint) * scale / 10'000 * size_bp, cash, e)) return false;
            const bool wealthy = uniform_i64(rng, 0, 99) < kWealthyPct; // T7.2
            if (wealthy) cash *= kWealthyTimes;
            pc::LedgerPosting opening;
            opening.company_id = id;
            opening.currency_code = country.currency;
            opening.source_key = "opening:" + num(id);
            opening.business_group = "opening_balance";
            opening.memo = "Opening capital";
            opening.at_minute = ctx.now();
            opening.lines = {{pc::kAccountCash, cash, 0}, {pc::kAccountEquity, 0, cash}};
            return pc::post_entry(conn, opening, nullptr, e) && record(ctx, Change{"studio_founded", market, founder, id, std::nullopt, wealthy ? "wealthy" : ""}, e);
        }

        bool studios_are_founded(StudioContext& ctx, const std::map<std::int64_t, Country>& countries, std::string* e)
        {
            std::vector<std::array<std::int64_t, 3>> pools;
            {
                Sql q(ctx.conn(),
                    "SELECT b.market_id,b.number,(SELECT count(*) FROM company c JOIN studio_profile s ON s.company_id=c.id WHERE c.home_market_id=b.market_id AND c.status='active' AND c.is_player=0) "
                    "FROM industry_base b WHERE b.kind='studio' ORDER BY b.market_id;");
                while (q.next()) pools.push_back({q.col_i(0), q.col_i(1), q.col_i(2)});
                if (!q.ok()) return q.fail_into(e);
            }
            for (const auto& [market, base, have] : pools)
            {
                const Country& country = countries.at(market);
                for (std::int64_t missing = std::max<std::int64_t>(1, country.grown(base)) - have; missing > 0; --missing)
                {
                    if (uniform_i64(ctx.rng(), 0, 9'999) < kFoundingBp && !found_studio(ctx, market, country, e)) return false;
                }
            }
            return true;
        }

        // ------------------------------------------------------------ countries

        bool take_courses(SqliteConnection& conn, core::random::RandomEngine& rng, std::int64_t now, std::string* e)
        {
            struct Row
            {
                std::int64_t id, level, first;
            };
            std::vector<Row> rows;
            {
                Sql q(conn,
                    "SELECT m.id,s.admissions_per_capita_milli,f.admissions_per_capita_milli FROM market m JOIN market_snapshot s ON s.market_id=m.id AND s.at_minute=(SELECT max(x.at_minute) FROM market_snapshot x WHERE x.market_id=m.id) "
                    "JOIN market_snapshot f ON f.market_id=m.id AND f.at_minute=(SELECT min(y.at_minute) FROM market_snapshot y WHERE y.market_id=m.id) "
                    "WHERE NOT EXISTS(SELECT 1 FROM market_course c WHERE c.market_id=m.id AND c.until_minute>?) ORDER BY m.id;");
                q.i(now);
                while (q.next()) rows.push_back({q.col_i(0), q.col_i(1), std::max<std::int64_t>(1, q.col_i(2))});
                if (!q.ok()) return q.fail_into(e);
            }
            for (const Row& r : rows)
            {
                const std::int64_t level = r.level * 100 / r.first;
                const CourseWeights w = course_weights(level, r.first);
                const std::int64_t roll = uniform_i64(rng, 0, w.growing + w.steady + w.shrinking - 1), years = uniform_i64(rng, kCourseYearsLo, kCourseYearsHi);
                const std::int64_t up = uniform_i64(rng, kGrowLoBp, kGrowHiBp), down = uniform_i64(rng, kShrinkLoBp, kShrinkHiBp), flat = uniform_i64(rng, -kSteadyBp, kSteadyBp);
                std::int64_t yearly = roll < w.growing ? up : (roll < w.growing + w.steady ? flat : -down);
                // It ends inside the limits, so that no country ever stands at one for years.
                yearly = clamp_i64(yearly, (kLeastAdmissionsPct * 100 / std::max<std::int64_t>(1, level) - 100) * 100 / years, (kMostAdmissionsPct * 100 / std::max<std::int64_t>(1, level) - 100) * 100 / years);
                const char* course = yearly > kSteadyBp ? "growing" : (yearly < -kSteadyBp ? "shrinking" : "steady");
                Sql ins(conn, "INSERT INTO market_course(market_id,from_minute,until_minute,course,yearly_bp,from_admissions_milli,rule_version_id) VALUES(?,?,?,?,?,?,?);");
                ins.i(r.id).i(now).i(cal::start_of_next_year(cal::add_months(now, static_cast<std::int32_t>(years) * 12 - 1))).t(course).i(yearly).i(r.level).i(kRuleLongTerm);
                if (!ins.exec(e)) return false;
            }
            return true;
        }

        bool handle_screens(EventContext& ectx, std::string* e)
        {
            StudioContext ctx = StudioContext::for_event(ectx);
            SqliteConnection& conn = ctx.conn();
            std::map<std::int64_t, Country> countries;
            bool real = false;
            if (!load_countries(conn, ctx.now(), countries, e) || !real_countries(conn, real, e)) return false;
            struct Circuit
            {
                std::int64_t id, market, screens, venues, premium;
                bool owned; // by a studio: only that studio builds there (T7.4)
            };
            std::vector<Circuit> circuits;
            std::map<std::int64_t, std::pair<std::int64_t, std::int64_t>> size; // market -> circuits, screens
            std::map<std::int64_t, std::int64_t> theirs; // screens of chains that belong to studios
            {
                Sql q(conn,
                    "SELECT c.id,c.market_id,c.screens,c.venues,COALESCE((SELECT sum(f.screens) FROM circuit_format f WHERE f.circuit_id=c.id AND f.effective_from=(SELECT max(x.effective_from) FROM circuit_format x "
                    "WHERE x.circuit_id=f.circuit_id AND x.format_code=f.format_code)),0),EXISTS(SELECT 1 FROM ownership w WHERE w.company_id=o.id AND w.ended_at IS NULL) FROM cinema_circuit c JOIN company o ON o.id=c.exhibitor_id WHERE o.status='active' ORDER BY c.id;");
                while (q.next())
                {
                    circuits.push_back({q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3), q.col_i(4), q.col_i(5) != 0});
                    if (circuits.back().owned)
                    {
                        theirs[q.col_i(1)] += q.col_i(2);
                        continue;
                    }
                    auto& s = size[q.col_i(1)];
                    ++s.first;
                    s.second += q.col_i(2);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            for (const Circuit& c : circuits)
            {
                if (c.owned) continue;
                const Country& m = countries.at(c.market);
                const auto& [chains, screens] = size.at(c.market);
                const std::int64_t wanted = std::max<std::int64_t>(
                    chains * 4, screens_for_visits(m.code, real, m.yearly() / 10'000 * m.demand, m.first_yearly / 10'000 * m.first_demand) - theirs[c.market]);
                // Premium screens stay, and never take more than their share of a chain.
                const std::int64_t least = std::max<std::int64_t>({4, c.venues == 0 ? 0 : 1, c.premium * 100 / kMaxPremiumScreensPct});
                const std::int64_t after = std::max(least, screens_after_year(c.screens, scaled(c.screens, wanted, std::max<std::int64_t>(1, screens))));
                if (after == c.screens) continue;
                Sql u(conn, "UPDATE cinema_circuit SET screens=?,venues=? WHERE id=?;");
                u.i(after).i(clamp_i64(scaled(c.venues, after, c.screens), 1, after)).i(c.id);
                if (!u.exec(e)) return false;
            }
            std::int64_t next = cal::start_of_next_year(ctx.now());
            while (cal::weekday_from_minute(next) != kWeekdayFriday) next += kDay;
            return ctx.schedule(next, kPriorityScreens, kEventScreens, std::nullopt, "{}", e);
        }

        // ------------------------------------------------------------ the books of a year

        struct Counted
        {
            std::int64_t films = 0, admissions = 0, gross = 0;
            std::int64_t best_movie = 0, best = 0;
        };

        void count_in(Counted& c, std::int64_t movie, std::int64_t admissions, std::int64_t gross)
        {
            c.admissions += admissions;
            c.gross += gross;
            if (admissions > c.best || (admissions == c.best && admissions > 0 && movie < c.best_movie))
            {
                c.best = admissions;
                c.best_movie = movie;
            }
        }

        bool close_the_books(StudioContext& ctx, std::int32_t year, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t from = cal::minute_from_date(cal::CivilDate{year, 1U, 1U}), until = ctx.now();
            std::map<std::int64_t, Country> countries;
            MoneyByMarket money;
            if (!load_countries(conn, until - 1, countries, e) || !load_market_money(conn, money, e)) return false;

            std::map<std::int64_t, Counted> markets;
            std::map<std::int64_t, Counted> studios;                                        // gross in the money of the first country
            std::map<std::int64_t, std::map<std::int64_t, std::int64_t>> takings;           // studio -> market -> minor units
            std::map<std::int64_t, std::pair<std::int64_t, std::int64_t>> film_people;      // movie -> studio, admissions everywhere
            const std::int64_t reference = countries.begin()->first;
            {
                Sql q(conn,
                    "SELECT s.market_id,r.producer_id,r.movie_id,sum(s.admissions),sum(s.gross_minor) FROM show_day s JOIN release_run r ON r.id=s.run_id "
                    "WHERE s.recognized_at IS NOT NULL AND s.day>=? AND s.day<? GROUP BY s.market_id,r.producer_id,r.movie_id ORDER BY s.market_id,r.producer_id,r.movie_id;");
                q.i(from).i(until);
                while (q.next())
                {
                    const std::int64_t market = q.col_i(0), studio = q.col_i(1), movie = q.col_i(2), people = q.col_i(3), gross = q.col_i(4);
                    count_in(markets[market], movie, people, gross);
                    studios[studio].admissions += people;
                    studios[studio].gross += quote_between(money.at(market), money.at(reference))(gross);
                    takings[studio][market] += gross;
                    auto& f = film_people[movie];
                    f.first = studio;
                    f.second += people;
                }
                if (!q.ok()) return q.fail_into(e);
            }
            for (const auto& [movie, f] : film_people)
            {
                Counted& s = studios[f.first];
                if (f.second > s.best)
                {
                    s.best = f.second;
                    s.best_movie = movie;
                }
            }
            {
                Sql q(conn,
                    "SELECT r.producer_id,m.market_id,r.id FROM release_run r JOIN release_market m ON m.run_id=r.id AND m.status<>'cancelled' WHERE r.kind='original' AND r.status IN('playing','completed') "
                    "AND r.release_at>=? AND r.release_at<? ORDER BY r.id,m.market_id;");
                q.i(from).i(until);
                std::int64_t last = 0;
                while (q.next())
                {
                    ++markets[q.col_i(1)].films;
                    if (q.col_i(2) != last) ++studios[q.col_i(0)].films;
                    last = q.col_i(2);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            for (const auto& [id, c] : countries)
            {
                std::int64_t screens = 0;
                {
                    Sql q(conn, "SELECT COALESCE(sum(c.screens),0) FROM cinema_circuit c JOIN company o ON o.id=c.exhibitor_id WHERE c.market_id=? AND o.status='active';");
                    q.i(id);
                    if (!q.one(screens, e)) return false;
                }
                const Counted& t = markets[id];
                Sql ins(conn,
                    "INSERT OR IGNORE INTO market_year(market_id,year,population,admissions_per_capita_milli,avg_ticket_price_minor,demand_index,inflation_bp,screens,films,admissions,gross_minor,best_movie_id,best_admissions,"
                    "rule_version_id) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?);");
                ins.i(id).i(year).i(c.population).i(c.admissions_milli).i(c.ticket_minor).i(c.demand).i(c.inflation).i(screens).i(t.films).i(t.admissions).i(t.gross)
                    .opt(t.best_movie == 0 ? std::nullopt : std::optional<std::int64_t>(t.best_movie)).i(t.best).i(kRuleLongTerm);
                if (!ins.exec(e)) return false;
            }

            struct Row
            {
                std::int64_t id, home, reputation;
                Counted t;
            };
            std::vector<Row> table;
            {
                Sql q(conn, "SELECT c.id,c.home_market_id,c.reputation FROM company c JOIN company_role r ON r.company_id=c.id AND r.role='studio' WHERE c.status='active' ORDER BY c.id;");
                while (q.next()) table.push_back({q.col_i(0), q.col_i(1), q.col_i(2), studios[q.col_i(0)]});
                if (!q.ok()) return q.fail_into(e);
            }
            std::stable_sort(table.begin(), table.end(), [](const Row& a, const Row& b) {
                return a.t.gross != b.t.gross ? a.t.gross > b.t.gross : (a.t.admissions != b.t.admissions ? a.t.admissions > b.t.admissions : a.reputation > b.reputation);
            });
            for (std::size_t i = 0; i < table.size(); ++i)
            {
                const Row& r = table[i];
                std::int64_t gross = 0;
                for (const auto& [market, minor] : takings[r.id]) gross += quote_between(money.at(market), money.at(r.home))(minor);
                Sql ins(conn, "INSERT OR IGNORE INTO studio_year(company_id,year,place,films,admissions,gross_minor,reputation,best_movie_id,rule_version_id) VALUES(?,?,?,?,?,?,?,?,?);");
                ins.i(r.id).i(year).i(static_cast<std::int64_t>(i) + 1).i(r.t.films).i(r.t.admissions).i(gross).i(r.reputation)
                    .opt(r.t.best_movie == 0 ? std::nullopt : std::optional<std::int64_t>(r.t.best_movie)).i(kRuleLongTerm);
                if (!ins.exec(e)) return false;
            }
            return true;
        }

        std::string plural(std::int64_t n, const char* one, const char* many) { return grouped(n) + " " + (n == 1 ? one : many); }

        /** The player's letter on the first of January: the studio's place, the best of the year, who left and who came, and every country. */
        bool write_outlook(StudioContext& ctx, std::int32_t year, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t now = ctx.now(), player = ctx.state().player_company_id, from = cal::minute_from_date(cal::CivilDate{year, 1U, 1U});
            std::string body = "The books of " + num(year) + " are closed.\n\n";
            {
                Sql q(conn, "SELECT y.place,y.films,y.admissions,(SELECT count(*) FROM studio_year x WHERE x.year=y.year) FROM studio_year y WHERE y.company_id=? AND y.year=?;");
                q.i(player).i(year);
                if (q.next())
                {
                    body += q.col_i(2) == 0 ? std::string("None of your films played in cinemas.\n")
                                            : "Your studio took place " + num(q.col_i(0)) + " of " + num(q.col_i(3)) + " with " + plural(q.col_i(1), "new film", "new films") + " and " + plural(q.col_i(2), "ticket", "tickets") + ".\n";
                }
                if (!q.ok()) return q.fail_into(e);
            }
            {
                Sql q(conn, "SELECT c.name,c.id,(SELECT m.title FROM movie m WHERE m.id=y.best_movie_id) FROM studio_year y JOIN company c ON c.id=y.company_id WHERE y.year=? AND y.place=1 AND y.admissions>0;");
                q.i(year);
                if (q.next() && q.col_i(1) != player) body += "No studio took more money in cinemas than " + q.col_t(0) + "; its biggest film was \"" + q.col_t(2) + "\".\n";
                if (!q.ok()) return q.fail_into(e);
            }
            {
                std::vector<std::string> names;
                Sql q(conn,
                    "SELECT p.name FROM industry_change i JOIN person p ON p.id=i.person_id WHERE i.kind='retired' AND i.at_minute>=? AND i.at_minute<? ORDER BY "
                    "(SELECT x.rating FROM person_popularity x WHERE x.person_id=p.id AND x.market_id=p.home_market_id ORDER BY x.at_minute DESC LIMIT 1) DESC,i.id;");
                q.i(from).i(now);
                while (q.next()) names.push_back(q.col_t(0));
                if (!q.ok()) return q.fail_into(e);
                const std::size_t shown = std::min<std::size_t>(3, names.size());
                if (shown > 0)
                {
                    const std::int64_t more = static_cast<std::int64_t>(names.size() - shown);
                    std::vector<std::string> first(names.begin(), names.begin() + static_cast<std::ptrdiff_t>(shown));
                    if (more > 0) first.push_back(plural(more, "other", "others"));
                    body += joined(first) + (names.size() == 1 ? " has" : " have") + " retired.\n";
                }
            }
            {
                Sql q(conn, "SELECT COALESCE(sum(kind='newcomer'),0),COALESCE(sum(kind='studio_founded'),0),COALESCE(sum(kind='studio_closed'),0) FROM industry_change WHERE at_minute>=? AND at_minute<?;");
                q.i(from).i(now);
                if (q.next())
                {
                    if (q.col_i(0) > 0) body += plural(q.col_i(0), "newcomer", "newcomers") + " started in film.\n";
                    if (q.col_i(1) + q.col_i(2) > 0) body += "New studios: " + num(q.col_i(1)) + ". Studios that closed: " + num(q.col_i(2)) + ".\n";
                }
                if (!q.ok()) return q.fail_into(e);
            }
            std::string payload;
            body += "\nPrices and cinema demand over the past twelve months:";
            if (!describe_market_year(conn, now, body, payload, e)) return false;
            return ctx.notify_player(player, "industry_outlook", "Industry outlook " + num(year + 1), body, payload, e);
        }

        // ------------------------------------------------------------ the first of January, and of every month

        bool handle_year(EventContext& ectx, std::string* e)
        {
            StudioContext ctx = StudioContext::for_event(ectx);
            const std::int32_t ended = cal::date_from_minute(ctx.now()).year - 1;
            return close_the_books(ctx, ended, e) && write_outlook(ctx, ended, e) && take_courses(ctx.conn(), ctx.rng(), ctx.now(), e) && people_grow_older(ctx, e) && reputations_fade(ctx, e) && studios_make_plans(ctx, e) && businesses_close_year(ctx, ended, e) &&
                   owners_take_profit(ctx, e);
        }

        bool handle_generations(EventContext& ectx, std::string* e)
        {
            StudioContext ctx = StudioContext::for_event(ectx);
            const std::int64_t now = ctx.now();
            {
                static const std::string sql = "UPDATE person SET debut_at=(SELECT min(o.opened_at) FROM movie_credit c JOIN " + std::string(kOpenings) + " o ON o.movie_id=c.movie_id WHERE c.person_id=person.id) "
                                               "WHERE debut_at IS NULL AND status='active' AND EXISTS(SELECT 1 FROM movie_credit c JOIN " + std::string(kOpenings) + " o ON o.movie_id=c.movie_id WHERE c.person_id=person.id);";
                Sql u(ctx.conn(), sql.c_str());
                if (!u.exec(e)) return false;
            }
            std::map<std::int64_t, Country> countries;
            if (!load_countries(ctx.conn(), now, countries, e) || !people_leave(ctx, e) || !people_arrive(ctx, countries, e) || !businesses_settle_month(ctx, e) || !partners_settle_month(ctx, e) || !studios_pay_their_month(ctx, e) || !studios_in_trouble(ctx, e) || !studios_are_founded(ctx, countries, e)) return false;
            return ctx.schedule(cal::start_of_next_month(now), kPriorityGenerations, kEventGenerations, std::nullopt, "{}", e);
        }
    }

    // =====================================================================
    // Registration and upgrade
    // =====================================================================

    void register_long_term_handlers(CareerCalendar& calendar)
    {
        calendar.register_handler(kEventYearBooks, &handle_year);
        calendar.register_handler(kEventGenerations, &handle_generations);
        calendar.register_handler(kEventScreens, &handle_screens);
    }

    bool ensure_long_term(SqliteConnection& conn, std::string* error_message)
    {
        if (!conn.execute("BEGIN IMMEDIATE;")) return fail(error_message, conn.last_error());
        auto abort = [&](const std::string& why)
        {
            conn.execute("ROLLBACK;");
            return fail(error_message, "Long-term setup failed: " + why);
        };
        std::string e;
        const std::string config =
            "{\"people\":{\"learn_bp\":[" + num(kLearnBp) + "," + num(kLearnPerFilmBp) + "," + num(kLearnFilmsMost) + "],\"best_until\":{\"actor\":" + num(best_until(Craft::Actor)) + ",\"director\":" + num(best_until(Craft::Director)) +
            ",\"writer\":" + num(best_until(Craft::Writer)) + "},\"craft_loss\":[" + num(kCraftLossPerYear) + "," + num(kCraftLossMost) + "],\"presence\":[" + num(kPresenceUntilAge) + "," + num(kPresencePerFilm) + "," + num(kPresenceLoss) +
            "],\"fame_loss_pct\":[" + num(kFameWorkingPct) + "," + num(kFameQuietPct) + "," + num(kFameForgottenPct) + "],\"fame_floor\":" + num(kFameFloor) + ",\"farewell_fame\":" + num(kFamous) + ",\"retire_bp\":[" + num(kRetireStartBp) + "," +
            num(kRetirePerYearBp) + "],\"last_age\":" + num(kLastAge) + ",\"idle\":[" + num(kIdleYears) + "," + num(kIdleLeaveBp) + "," + num(kLongIdleYears) + "," + num(kLongIdleLeaveBp) + "],\"new_director\":[" + num(kNewDirectorAge) + "," +
            num(kNewDirectorFilms) + "," + num(kNewDirectorBp) + "],\"newcomers\":\"a quarter of the missing a month\"},\"studios\":{\"trouble_days\":" + num(kTroubleDays) + ",\"founding_bp\":" + num(kFoundingBp) + ",\"founder\":[" +
            num(kFounderKnownPct) + "," + num(kFounderAge) + "," + num(kFounderFame) + "],\"capital_tickets\":[" + num(kStartingTicketsBase) + "," + num(kStartingTicketsPerPoint) + "],\"reputation\":[" + num(kNewStudioReputationLo) + "," +
            num(kNewStudioReputationHi) + "],\"plans\":[" + num(kGrowFilms) + "," + num(kShrinkFilms) + "," + num(kMostSlate) + "],\"small_plans\":[" + num(kSmallSlate) + "," + num(kSmallGrowFilms) + "],\"bolder\":[" + num(kBolder) + "," + num(kBoldest) + "],\"reputation_loss_pct\":[" + num(kPassingYearPct) + "," + num(kQuietYearPct) + "," + num(kReputationKept) + "]" +
            ",\"player_closes\":\"never\"},\"countries\":{\"course_years\":[" + num(kCourseYearsLo) + "," + num(kCourseYearsHi) + "],\"grow_bp\":[" + num(kGrowLoBp) + "," + num(kGrowHiBp) + "],\"shrink_bp\":[" + num(kShrinkLoBp) + "," +
            num(kShrinkHiBp) + "],\"steady_bp\":" + num(kSteadyBp) + ",\"limits_pct\":[" + num(kLeastAdmissionsPct) + "," + num(kMostAdmissionsPct) + "],\"return_months\":{\"inflation\":" + num(kInflationReturnMonths) + ",\"demand\":" +
            num(kDemandReturnMonths) + "},\"usual_inflation\":{\"nears_bp\":" + num(kNormalInflationBp) + ",\"half_the_way_years\":" + num(kInflationHalfYears) + "},\"population\":\"growth of 2026, " + num(kPopulationSlowdownPct) + "% less every year\",\"screens_step_pct\":" + num(kScreensStepPct) + "},\"size_of_the_industry\":\"with the square root of cinema-going\",\"news\":[" + num(kNotedPerson) + "," + num(kNotedNewcomer) + "," + num(kNotedTurnBp) + "]}";
        Sql ins(conn, "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
        ins.i(kRuleLongTerm).t("long_term").t(kLongTermVersion).t("provisional").t(core::hash::to_hex64(core::hash::fnv1a64(config))).t(config);
        if (!ins.exec(&e)) return abort(e);
        pc::CareerState state;
        if (!pc::read_career_state(conn, state, &e)) return abort(e);

        std::int64_t counted = 0;
        {
            Sql q(conn, "SELECT count(*) FROM industry_base;");
            if (!q.one(counted, &e)) return abort(e);
        }
        if (counted == 0)
        {
            for (const Craft craft : kAllCrafts)
            {
                Sql b(conn,
                    "INSERT INTO industry_base(kind,market_id,number) SELECT ?1,m.id,(SELECT count(*) FROM person p JOIN person_profession f ON f.person_id=p.id AND f.profession=?1 AND f.is_primary=1 "
                    "WHERE p.home_market_id=m.id AND p.status='active') FROM market m;");
                b.t(craft_name(craft));
                if (!b.exec(&e)) return abort(e);
            }
            Sql b(conn,
                "INSERT INTO industry_base(kind,market_id,number) SELECT 'studio',m.id,(SELECT count(*) FROM company c JOIN studio_profile s ON s.company_id=c.id WHERE c.home_market_id=m.id AND c.status='active' AND c.is_player=0) FROM market m;");
            if (!b.exec(&e)) return abort(e);
            core::random::RandomEngine rng(core::hash::derive_seed32(state.seed, "long_term.courses", 0ULL));
            // A course begins with a month's figures; an older save takes it up with the figures it has.
            std::int64_t at = state.current_minute;
            Sql q(conn, "SELECT max(at_minute) FROM market_snapshot;");
            if (!q.one(at, &e)) return abort(e);
            if (!take_courses(conn, rng, at, &e)) return abort(e);
        }

        bool pending = false, screens = false;
        if (!event_pending(conn, kEventGenerations, pending, &e) || !event_pending(conn, kEventScreens, screens, &e)) return abort(e);
        if (!pending || !screens)
        {
            std::int64_t friday = cal::start_of_next_year(state.current_minute);
            while (cal::weekday_from_minute(friday) != kWeekdayFriday) friday += kDay;
            if ((!pending && !pc::schedule_event(conn, state, state.current_minute, cal::start_of_next_month(state.current_minute), kPriorityGenerations, kEventGenerations, std::nullopt, "{}", nullptr, &e)) ||
                (!screens && !pc::schedule_event(conn, state, state.current_minute, friday, kPriorityScreens, kEventScreens, std::nullopt, "{}", nullptr, &e)) || !pc::write_career_progress(conn, state, &e))
            {
                return abort(e);
            }
        }
        if (!conn.execute("COMMIT;")) return abort(conn.last_error());
        return true;
    }
}
