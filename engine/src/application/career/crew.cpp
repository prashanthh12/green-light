#include "crew.h"

#include "businesses.h"
#include "exchange_rates.h"
#include "film_facts.h"
#include "long_term.h"
#include "people_traits.h"
#include "world_data_pack.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/hash/fnv1a.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"

#include <algorithm>
#include <map>
#include <set>
#include <utility>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    namespace cal = core::calendar;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace rights_detail;
    using namespace studio_detail;

    // =====================================================================
    // Rules
    // =====================================================================

    bool is_crew_role(const std::string& role_kind) noexcept
    {
        return std::any_of(kCrewRoles.begin(), kCrewRoles.end(), [&](const char* kind) { return role_kind == kind; });
    }

    const char* role_words(const std::string& role_kind) noexcept
    {
        if (role_kind == "cinematographer") return "director of photography";
        if (role_kind == "composer") return "music director";
        if (role_kind == "editor") return "editor";
        if (role_kind == "director") return "director";
        if (role_kind == "writer") return "writer";
        return "actor";
    }

    bool role_can_be_filled(const std::string& stage, const std::string& role_kind) noexcept
    {
        if (stage == "development") return true;
        if (role_kind == "cinematographer") return stage == "preproduction";
        return (role_kind == "composer" || role_kind == "editor") && (stage == "preproduction" || stage == "shooting");
    }

    std::int64_t music_matters_bp(const std::string& code) noexcept
    {
        if (code == "IND") return 2'500;
        if (code == "NGA" || code == "EGY" || code == "IDN" || code == "TUR") return 1'500;
        if (code == "KOR" || code == "JPN" || code == "BRA" || code == "MEX") return 1'000;
        return 600;
    }

    std::int64_t effects_expected(const std::string& genre, BudgetTier tier, const std::string& second) noexcept
    {
        if (!second.empty()) return (2 * effects_expected(genre, tier) + effects_expected(second, tier) + 1) / 3;
        const std::int64_t t = tier_index(tier);
        const std::int64_t high = tier_index(BudgetTier::High), tentpole = tier_index(BudgetTier::Tentpole), mega = tier_index(BudgetTier::Mega);
        if (genre == "science_fiction" || genre == "fantasy" || genre == "animation") return t >= tentpole ? 3 : 2;
        if (genre == "action" || genre == "adventure") return t >= mega ? 3 : (t >= high ? 2 : 1);
        if (genre == "horror" || genre == "historical" || genre == "family") return t >= tentpole ? 2 : (t >= high ? 1 : 0);
        return t >= tentpole ? 1 : 0;
    }

    QualityWeights quality_weights(const std::string& genre, BudgetTier tier, std::int64_t effects_level, const std::string& second) noexcept
    {
        QualityWeights w;
        if (genre == "musical")
        {
            w.screenplay = 25;
            w.direction = 23;
            w.acting = 21;
            w.technical = 7;
            w.music = 14;
        }
        if (!second.empty() && (genre == "musical" || second == "musical")) // songs in half of the film, or in some of it
        {
            const QualityWeights plain;
            const bool first = genre == "musical";
            const auto mix = [first](std::int64_t with_songs, std::int64_t without) { return first ? mixed(with_songs, without) : mixed(without, with_songs); };
            w.direction = mix(23, plain.direction);
            w.acting = mix(21, plain.acting);
            w.technical = mix(7, plain.technical);
            w.music = mix(14, plain.music);
            w.screenplay = 100 - w.direction - w.acting - w.technical - w.music - w.cinematography - w.editing;
        }
        const std::int64_t expected = effects_expected(genre, tier, second);
        w.effects = expected == 0 ? (effects_level > 0 ? 3 : 0) : 2 + 4 * expected;
        const std::int64_t part = w.effects * 35 / 100;
        w.screenplay -= part;
        w.acting -= part;
        w.direction -= w.effects - 2 * part;
        return w;
    }

    CrewQuality compute_crew_quality(const QualityInputs& in, const CrewWork& crew, const std::string& genre, BudgetTier tier, const std::string& second) noexcept
    {
        CrewQuality r;
        r.film = compute_quality(in); // story, direction and acting are judged as before
        const auto part = [](std::int64_t v) { return clamp_i64(v, 0, 10'000); };
        std::int64_t norm = std::max<std::int64_t>(1, in.genre_norm_minor), budget = std::max<std::int64_t>(0, in.budget_minor);
        while (budget > 100'000'000'000'000LL || norm > 100'000'000'000'000LL)
        {
            budget /= 1000;
            norm = std::max<std::int64_t>(1, norm / 1000);
        }
        const std::int64_t allowed = in.look_bp >= 0 ? in.look_bp : 10'000 * budget / (budget + norm); // what the money pays for
        r.film.technical = part((allowed * 75 + in.director_craft * 25) / 100);
        r.cinematography = part((crew.cinematography * 85 + allowed * 15) / 100);
        r.editing = part((crew.editing * 80 + r.film.direction * 20) / 100);
        r.music = part(crew.music);
        const std::int64_t expected = effects_expected(genre, tier, second);
        if (crew.effects_level == 0) r.effects = part(kOwnEffectsBase + allowed / 5);
        else if (crew.effects_level >= expected) r.effects = part(crew.effects_work + (expected == 0 ? 0 : (crew.effects_level - expected) * kMoreEffects));
        else r.effects = part(crew.effects_work * (100 - 20 * (expected - crew.effects_level)) / 100); // good work, but too little of it
        r.weights = quality_weights(genre, tier, crew.effects_level, second);
        const QualityWeights& w = r.weights;
        r.film.overall = part((r.film.screenplay * w.screenplay + r.film.direction * w.direction + r.film.acting * w.acting + r.film.technical * w.technical + r.cinematography * w.cinematography +
                               r.editing * w.editing + r.music * w.music + r.effects * w.effects) / 100 + in.noise - kIncidentQualityPenalty * in.incidents);
        return r;
    }

    namespace
    {
        constexpr std::int64_t kDay = kMinutesPerDay;
        constexpr std::int64_t kYear = 525'949;

        const EffectsLevel& level_of(std::int64_t level) { return kEffectsLevels[static_cast<std::size_t>(clamp_i64(level, 0, 3))]; }

        OpResult own_project(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, CompanyInfo& c, ProjectInfo& p)
        {
            std::string e;
            if (!load_company(ctx.conn(), actor, c, &e) || !load_project(ctx.conn(), project_id, p, &e)) return from_error(e);
            if (c.id == 0 || !c.is_studio || !c.active) return OpResult::error("not_owner", "Only an active studio can do this.");
            if (p.id == 0) return OpResult::error("not_found", "Project not found.");
            if (p.company_id != actor) return OpResult::error("not_owner", "This project belongs to another studio.");
            if (p.stage != "development" && p.stage != "preproduction" && p.stage != "shooting") return OpResult::error("invalid_stage", "Visual effects are ordered before shooting ends.");
            return OpResult::success(project_id);
        }

        struct House
        {
            std::int64_t id = 0, home = 0, reputation = 0, teams = 0, busy = 0, skill = 0, reliability = 0, joined = 0;
            std::int64_t owner = 0; // the studio it belongs to (T7.4)
            std::string name, currency;

            std::int64_t free() const { return teams - busy; }
        };

        bool load_houses(SqliteConnection& conn, std::vector<House>& out, std::string* e, std::int64_t only = 0)
        {
            out.clear();
            Sql q(conn,
                "SELECT h.company_id,c.home_market_id,c.reputation,h.teams,h.skill,h.reliability,h.joined_at,c.name,c.operating_currency,"
                "(SELECT COALESCE(sum(CASE k.level WHEN 1 THEN 1 WHEN 2 THEN 2 ELSE 4 END),0) FROM effects_contract k WHERE k.house_id=h.company_id AND k.status IN('signed','working')),"
                "COALESCE((SELECT o.owner_id FROM ownership o WHERE o.company_id=h.company_id AND o.ended_at IS NULL),0) "
                "FROM effects_house h JOIN company c ON c.id=h.company_id WHERE c.status='active' AND (?1=0 OR c.id=?1) ORDER BY c.id;");
            q.i(only);
            while (q.next())
            {
                House h;
                h.id = q.col_i(0);
                h.home = q.col_i(1);
                h.reputation = q.col_i(2);
                h.teams = q.col_i(3);
                h.skill = q.col_i(4);
                h.reliability = q.col_i(5);
                h.joined = q.col_i(6);
                h.name = q.col_t(7);
                h.currency = q.col_t(8);
                h.busy = q.col_i(9);
                h.owner = q.col_i(10);
                out.push_back(std::move(h));
            }
            return q.ok() ? true : q.fail_into(e);
        }

        struct Contract
        {
            std::int64_t id = 0, project = 0, studio = 0, house = 0, level = 0, price = 0, days = 0, due = 0, late = 0, paid = 0;
            std::string currency, status, title, house_name;
        };

        /** A contract by its own id, or the one of a film that has not been cancelled. */
        bool load_contract(SqliteConnection& conn, std::int64_t id, std::int64_t project_id, Contract& out, std::string* e)
        {
            out = Contract{};
            Sql q(conn,
                "SELECT k.id,k.project_id,k.company_id,k.house_id,k.level,k.price_minor,k.work_days,COALESCE(k.due_at,0),k.late_days,k.paid_minor,k.currency_code,k.status,p.working_title,c.name "
                "FROM effects_contract k JOIN project p ON p.id=k.project_id JOIN company c ON c.id=k.house_id WHERE k.id=?1 OR (?1=0 AND k.project_id=?2 AND k.status<>'cancelled');");
            q.i(id).i(project_id);
            if (q.next())
            {
                out.id = q.col_i(0);
                out.project = q.col_i(1);
                out.studio = q.col_i(2);
                out.house = q.col_i(3);
                out.level = q.col_i(4);
                out.price = q.col_i(5);
                out.days = q.col_i(6);
                out.due = q.col_i(7);
                out.late = q.col_i(8);
                out.paid = q.col_i(9);
                out.currency = q.col_t(10);
                out.status = q.col_t(11);
                out.title = q.col_t(12);
                out.house_name = q.col_t(13);
            }
            return q.ok() ? true : q.fail_into(e);
        }

        std::string commitment_key(std::int64_t contract) { return "effects:" + num(contract); }

        /** Pays a part of the price from the money that was set aside; the company banks it in its own currency. */
        bool pay_house(StudioContext& ctx, const Contract& k, std::int64_t amount, const char* milestone, std::string* e)
        {
            if (amount <= 0) return true;
            SqliteConnection& conn = ctx.conn();
            std::optional<std::int64_t> commitment;
            const std::string key = commitment_key(k.id) + ":" + milestone, memo = "Visual effects (" + std::string(milestone) + "): " + k.title;
            CompanyInfo house;
            ExchangeQuote rate;
            std::int64_t received = 0;
            if (!pc::find_commitment(conn, commitment_key(k.id), commitment, nullptr, e) ||
                !pc::pay_expense(conn, k.studio, k.currency, pc::kAccountEffects, amount, key, "project:" + num(k.project), memo, ctx.now(), commitment, nullptr, e) ||
                !load_company(conn, k.house, house, e) || !exchange_quote(conn, k.currency, house.currency, rate, e))
            {
                return false;
            }
            Sql u(conn, "UPDATE effects_contract SET paid_minor=paid_minor+? WHERE id=?;");
            u.i(amount).i(k.id);
            if (!u.exec(e)) return false;
            if (!rate.convert(amount, received)) return fail(e, "The payment for visual effects is too large.");
            if (received <= 0) return true;
            pc::LedgerPosting p;
            p.company_id = k.house;
            p.currency_code = house.currency;
            p.source_key = key + ":house";
            p.business_group = "effects";
            p.memo = memo;
            p.at_minute = ctx.now();
            p.lines = {{pc::kAccountCash, received, 0}, {pc::kAccountEffectsRevenue, 0, received}};
            return pc::post_entry(conn, p, nullptr, e);
        }

        bool close_talks(SqliteConnection& conn, std::int64_t project_id, std::string* e)
        {
            Sql b(conn, "UPDATE effects_bid SET status='closed' WHERE status='open' AND request_id IN(SELECT id FROM effects_request WHERE project_id=?);");
            Sql r(conn, "UPDATE effects_request SET status='closed' WHERE project_id=? AND status<>'closed';");
            b.i(project_id);
            r.i(project_id);
            return b.exec(e) && r.exec(e);
        }

        /** A signed company begins to work: with the first day of shooting, or today when the cameras are already rolling. */
        bool start_work(StudioContext& ctx, const Contract& k, std::string* e)
        {
            const std::int64_t due = ctx.now() + days(k.days);
            Sql u(ctx.conn(), "UPDATE effects_contract SET status='working',started_at=?,due_at=? WHERE id=?;");
            u.i(ctx.now()).i(due).i(k.id);
            return u.exec(e) && pay_house(ctx, k, k.price * kHousePayStartPct / 100, "start of work", e) &&
                   ctx.schedule(due, kPriorityEffectsDelivery, kEventEffectsDelivery, k.id, "{}", e);
        }

        std::string effects_payload(std::int64_t project_id) { return "{\"project_id\":" + num(project_id) + "}"; }

        /** The teams a company of this size has, how good it is and how well it is known. */
        bool found_house(SqliteConnection& conn, core::random::RandomEngine& rng, std::int64_t market, std::int64_t founded_at, std::int64_t now, std::int64_t reputation, std::int64_t teams,
                         std::int64_t& out, std::string* e)
        {
            std::string name, where, currency;
            {
                Sql q(conn, "SELECT name,currency_code FROM market WHERE id=?;");
                q.i(market);
                if (!q.next()) return q.ok() ? fail(e, "Country not found.") : q.fail_into(e);
                where = q.col_t(0);
                currency = q.col_t(1);
            }
            const std::uint32_t style = name_style_of_market(conn, market);
            for (int attempt = 0; attempt < 64; ++attempt)
            {
                name = make_company_name(rng, CompanyKind::Effects, style);
                std::int64_t taken = 0;
                Sql q(conn, "SELECT EXISTS(SELECT 1 FROM company WHERE name=?);");
                q.t(name);
                if (!q.one(taken, e)) return false;
                if (taken == 0) break;
                if (attempt == 63) name += " " + where;
            }
            Sql co(conn, "INSERT INTO company(name,home_market_id,operating_currency,founded_at,status,is_player,reputation) VALUES(?,?,?,?,'active',0,?);");
            co.t(name).i(market).t(currency).i(founded_at).i(reputation);
            if (!co.exec(e)) return false;
            out = pc::last_insert_id(conn);
            Sql role(conn, "INSERT INTO company_role(company_id,role) VALUES(?,'effects');");
            role.i(out);
            // Reputation tells something about skill, but not everything.
            const auto roll = [&rng]() { return (uniform_i64(rng, 0, 10'000) + uniform_i64(rng, 0, 10'000) + uniform_i64(rng, 0, 10'000)) / 3; };
            const std::int64_t chance = roll(), reliability = roll();
            Sql h(conn, "INSERT INTO effects_house(company_id,teams,skill,reliability,joined_at,rule_version_id) VALUES(?,?,?,?,?,?);");
            h.i(out).i(teams).i(clamp_i64((reputation * 60 + chance * 40) / 100 + 1'000, 1'000, 9'700)).i(reliability).i(now).i(kRuleCrew);
            std::int64_t cash = 0;
            if (!role.exec(e) || !h.exec(e) || !cost_worth(conn, out, kHouseCashTickets, cash, e)) return false;
            pc::LedgerPosting opening;
            opening.company_id = out;
            opening.currency_code = currency;
            opening.source_key = "opening:" + num(out);
            opening.business_group = "opening_balance";
            opening.memo = "Opening capital";
            opening.at_minute = now;
            opening.lines = {{pc::kAccountCash, cash, 0}, {pc::kAccountEquity, 0, cash}};
            return pc::post_entry(conn, opening, nullptr, e);
        }

        bool houses_wanted(SqliteConnection& conn, std::int64_t& out, std::string* e)
        {
            Sql q(conn, "SELECT count(*) FROM company c JOIN company_role r ON r.company_id=c.id AND r.role='studio' WHERE c.status='active';");
            if (!q.one(out, e)) return false;
            out = std::max(kFewestHouses, out / kStudiosPerHouse);
            return true;
        }
    }

    // =====================================================================
    // Facts for the rest of the engine
    // =====================================================================

    bool effects_teams_busy(SqliteConnection& conn, std::int64_t house_id, std::int64_t& out, std::string* e)
    {
        std::vector<House> houses;
        if (!load_houses(conn, houses, e, house_id)) return false;
        out = houses.empty() ? 0 : houses.front().busy;
        return true;
    }

    bool load_production_dates(SqliteConnection& conn, ProjectInfo& p, std::string* e)
    {
        p.shoot_from = p.shoot_until = p.post_until = 0;
        if (!p.greenlit_at.has_value()) return true;
        std::map<std::string, std::pair<std::int64_t, std::int64_t>> stages;
        std::map<std::string, std::string> states;
        {
            Sql q(conn, "SELECT kind,planned_start,planned_end,state FROM production_task WHERE project_id=?;");
            q.i(p.id);
            while (q.next())
            {
                stages[q.col_t(0)] = {q.col_i(1), q.col_i(2)};
                states[q.col_t(0)] = q.col_t(3);
            }
            if (!q.ok()) return q.fail_into(e);
        }
        if (stages.size() < 3) return true;
        // A stage that has not begun follows the end of the one before it, whatever was planned at first.
        const auto [pre_from, pre_until] = stages["preproduction"];
        (void)pre_from;
        const auto [shoot_from, shoot_until] = stages["shooting"];
        const auto [post_from, post_until] = stages["postproduction"];
        p.shoot_from = states["shooting"] == "planned" ? pre_until : shoot_from;
        p.shoot_until = p.shoot_from + (shoot_until - shoot_from);
        p.post_until = states["postproduction"] == "planned" ? p.shoot_until + (post_until - post_from) : post_until;
        return true;
    }

    bool composer_is_full(SqliteConnection& conn, std::int64_t person_id, bool& out, std::string* e)
    {
        std::int64_t films = 0;
        Sql q(conn, "SELECT count(*) FROM talent_contract k JOIN project_role r ON r.id=k.project_role_id WHERE k.person_id=? AND k.status='active' AND r.role_kind='composer';");
        q.i(person_id);
        if (!q.one(films, e)) return false;
        out = films >= kComposerFilms;
        return true;
    }

    bool load_crew_work(SqliteConnection& conn, std::int64_t project_id, CrewWork& out, std::string* e)
    {
        out = CrewWork{};
        struct Work
        {
            std::string kind, genre, second;
            std::int64_t craft = 0, person = 0;
        };
        std::vector<Work> team;
        {
            Sql q(conn,
                "SELECT r.role_kind,(SELECT a.value FROM person_attribute a WHERE a.person_id=k.person_id AND a.attribute_key='craft' ORDER BY a.at_minute DESC LIMIT 1),k.person_id,p.genre_code,COALESCE(p.second_genre_code,'') "
                "FROM project_role r JOIN project p ON p.id=r.project_id LEFT JOIN talent_contract k ON k.project_role_id=r.id AND k.status<>'terminated' WHERE r.project_id=? AND r.role_kind IN('cinematographer','composer','editor');");
            q.i(project_id);
            while (q.next())
            {
                out.applies = true;
                if (q.col_null(1)) continue;
                team.push_back(Work{q.col_t(0), q.col_t(3), q.col_t(4), q.col_i(1), q.col_i(2)});
            }
            if (!q.ok()) return q.fail_into(e);
        }
        for (Work& w : team)
        {
            if (!fit_craft_to_film(conn, w.person, w.genre, w.second, w.craft, e)) return false;
            (w.kind == "cinematographer" ? out.cinematography : (w.kind == "composer" ? out.music : out.editing)) = w.craft;
        }
        Sql q(conn, "SELECT level,work_score FROM effects_contract WHERE project_id=? AND status='delivered';");
        q.i(project_id);
        if (q.next())
        {
            out.effects_level = q.col_i(0);
            out.effects_work = q.col_i(1);
        }
        return q.ok() ? true : q.fail_into(e);
    }

    // =====================================================================
    // Prices, bargaining and contracts
    // =====================================================================

    OpResult op_ask_effects(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, std::int64_t level)
    {
        SqliteConnection& conn = ctx.conn();
        CompanyInfo c;
        ProjectInfo p;
        const OpResult own = own_project(ctx, actor, project_id, c, p);
        if (!own.ok) return own;
        if (level < 0 || level > 3) return OpResult::error("invalid_command", "Unknown amount of visual effects.");
        std::string e;
        Contract signed_one;
        if (!load_contract(conn, 0, p.id, signed_one, &e)) return from_error(e);
        if (signed_one.id != 0) return OpResult::error("invalid_stage", signed_one.house_name + " is already making the effects.");
        if (level > 0)
        {
            Sql q(conn, "SELECT status,level,asked_at FROM effects_request WHERE project_id=? ORDER BY id DESC;");
            q.i(p.id);
            while (q.next())
            {
                if (q.col_t(0) == "asked") return OpResult::error("invalid_command", "The companies are still working on their prices.");
                const std::int64_t again = q.col_i(2) + days(kEffectsAskAgainDays);
                if (q.col_i(1) == level && again > ctx.now())
                {
                    return OpResult::error("invalid_command", "The companies have just named their prices for this. Ask again in " + num((again - ctx.now() + kDay - 1) / kDay) + " days, or for another amount.");
                }
            }
            if (!q.ok()) return from_error(q.error());
        }
        Sql plan(conn, "UPDATE project_plan SET effects_level=? WHERE project_id=?;");
        plan.i(level).i(p.id);
        if (!close_talks(conn, p.id, &e) || !plan.exec(&e)) return from_error(e);
        if (level == 0) return OpResult::success(p.id);
        Sql r(conn, "INSERT INTO effects_request(project_id,company_id,level,asked_at,status,rule_version_id) VALUES(?,?,?,?,'asked',?);");
        r.i(p.id).i(actor).i(level).i(ctx.now()).i(kRuleCrew);
        if (!r.exec(&e)) return from_error(e);
        const std::int64_t id = pc::last_insert_id(conn), wait = uniform_i64(ctx.rng(), kBidDaysLo, kBidDaysHi);
        if (!ctx.schedule(ctx.now() + days(wait), kPriorityEffectsBids, kEventEffectsBids, id, "{}", &e)) return from_error(e);
        return OpResult::success(id, "{\"request_id\":" + num(id) + ",\"answer_in_days\":" + num(wait) + "}");
    }

    namespace
    {
        struct Bid
        {
            std::int64_t id = 0, request = 0, project = 0, house = 0, price = 0, days = 0, valid_until = 0, level = 0, studio = 0;
            std::optional<std::int64_t> asked;
            std::string currency, status, reply, house_name;
        };

        bool load_bid(SqliteConnection& conn, std::int64_t id, Bid& out, std::string* e)
        {
            out = Bid{};
            Sql q(conn,
                "SELECT b.id,b.request_id,r.project_id,b.house_id,b.price_minor,b.work_days,b.valid_until,r.level,r.company_id,b.asked_minor,b.currency_code,b.status,COALESCE(b.reply,''),c.name "
                "FROM effects_bid b JOIN effects_request r ON r.id=b.request_id JOIN company c ON c.id=b.house_id WHERE b.id=?;");
            q.i(id);
            if (q.next())
            {
                out.id = q.col_i(0);
                out.request = q.col_i(1);
                out.project = q.col_i(2);
                out.house = q.col_i(3);
                out.price = q.col_i(4);
                out.days = q.col_i(5);
                out.valid_until = q.col_i(6);
                out.level = q.col_i(7);
                out.studio = q.col_i(8);
                out.asked = q.col_opt(9);
                out.currency = q.col_t(10);
                out.status = q.col_t(11);
                out.reply = q.col_t(12);
                out.house_name = q.col_t(13);
            }
            return q.ok() ? true : q.fail_into(e);
        }

        /** The bid itself, its film and its company, when the studio can still act on it. */
        OpResult open_bid(StudioContext& ctx, std::int64_t actor, std::int64_t bid_id, Bid& b, CompanyInfo& c, ProjectInfo& p, House& h)
        {
            std::string e;
            if (!load_bid(ctx.conn(), bid_id, b, &e)) return from_error(e);
            if (b.id == 0) return OpResult::error("not_found", "This price was not found.");
            if (b.studio != actor) return OpResult::error("not_owner", "This price was named to another studio.");
            const OpResult own = own_project(ctx, actor, b.project, c, p);
            if (!own.ok) return own;
            if (b.status != "open" || b.valid_until <= ctx.now()) return OpResult::error("invalid_stage", "This price no longer stands.");
            std::vector<House> houses;
            if (!load_houses(ctx.conn(), houses, &e, b.house)) return from_error(e);
            if (houses.empty()) return OpResult::error("invalid_stage", b.house_name + " has closed.");
            h = houses.front();
            return OpResult::success(bid_id);
        }
    }

    OpResult op_accept_effects(StudioContext& ctx, std::int64_t actor, std::int64_t bid_id)
    {
        SqliteConnection& conn = ctx.conn();
        Bid b;
        CompanyInfo c;
        ProjectInfo p;
        House h;
        const OpResult open = open_bid(ctx, actor, bid_id, b, c, p, h);
        if (!open.ok) return open;
        if (h.free() < level_of(b.level).teams) return OpResult::error("schedule_conflict", h.name + " has taken other work and has no team left for this film.");
        std::string e;
        Sql ins(conn,
            "INSERT INTO effects_contract(bid_id,project_id,company_id,house_id,level,price_minor,currency_code,work_days,signed_at,status,rule_version_id) VALUES(?,?,?,?,?,?,?,?,?,'signed',?);");
        ins.i(b.id).i(p.id).i(actor).i(h.id).i(b.level).i(b.price).t(b.currency).i(b.days).i(ctx.now()).i(kRuleCrew);
        if (!ins.exec(&e)) return from_error(e);
        const std::int64_t id = pc::last_insert_id(conn);
        std::int64_t commitment = 0;
        Sql won(conn, "UPDATE effects_bid SET status='accepted' WHERE id=?;");
        won.i(b.id);
        Contract k;
        if (!won.exec(&e) || !close_talks(conn, p.id, &e) || !pc::create_commitment(conn, actor, p.id, commitment_key(id), b.currency, b.price, ctx.now(), commitment, &e) ||
            !load_contract(conn, id, 0, k, &e) || !pay_house(ctx, k, k.price * kHousePaySigningPct / 100, "signing", &e))
        {
            return from_error(e);
        }
        if (p.stage == "shooting" && !start_work(ctx, k, &e)) return from_error(e);
        return OpResult::success(id, "{\"contract_id\":" + num(id) + ",\"project_id\":" + num(p.id) + "}");
    }

    OpResult op_bargain_effects(StudioContext& ctx, std::int64_t actor, std::int64_t bid_id, std::int64_t amount_minor)
    {
        SqliteConnection& conn = ctx.conn();
        Bid b;
        CompanyInfo c;
        ProjectInfo p;
        House h;
        const OpResult open = open_bid(ctx, actor, bid_id, b, c, p, h);
        if (!open.ok) return open;
        if (b.asked.has_value()) return OpResult::error("invalid_command", b.reply.empty() ? h.name + " is still thinking about your price." : h.name + " has already answered. Its price is final.");
        if (h.owner == actor) return OpResult::error("invalid_command", h.name + " belongs to your studio: what you pay it comes back as its profit.");
        if (amount_minor <= 0 || amount_minor >= b.price) return OpResult::error("invalid_command", "Ask for less than the price it named.");
        std::string e;
        Sql u(conn, "UPDATE effects_bid SET asked_minor=? WHERE id=?;");
        u.i(amount_minor).i(b.id);
        const std::int64_t wait = uniform_i64(ctx.rng(), kEffectsReplyDaysLo, kEffectsReplyDaysHi);
        if (!u.exec(&e) || !ctx.schedule(ctx.now() + days(wait), kPriorityEffectsReply, kEventEffectsReply, b.id, "{}", &e)) return from_error(e);
        return OpResult::success(b.id, "{\"answer_in_days\":" + num(wait) + "}");
    }

    namespace
    {
        /** What so much work is worth in a film of this cost, before anybody bargains. */
        bool work_worth(SqliteConnection& conn, std::int64_t company_id, std::int64_t level, std::int64_t film_cost, std::int64_t& out, std::string* e)
        {
            const EffectsLevel& l = level_of(level);
            if (!cost_worth(conn, company_id, l.least_tickets, out, e)) return false;
            out = std::max(film_cost / 100 * l.budget_pct, out);
            return true;
        }

        /** What a company asks for this much work, and how long it takes. */
        bool name_price(StudioContext& ctx, const ProjectInfo& p, std::int64_t level, const House& h, HouseTerms& out, std::string* e)
        {
            const EffectsLevel& l = level_of(level);
            std::int64_t price = 0, pay = 10'000;
            if (!work_worth(ctx.conn(), p.company_id, level, p.production_budget, price, e) || !pay_level(ctx.conn(), h.home, pay, e)) return false;
            price = scaled(price, kPriceReputationBase + h.reputation * kPriceReputationPct / 100, 10'000);
            price = scaled(price, (10'000 + pay) / 2, 10'000); // people cost less in some countries, computers do not
            price = scaled(price, 10'000 + h.busy * kPriceBusyBp / std::max<std::int64_t>(1, h.teams), 10'000);
            const std::int64_t noise = uniform_i64(ctx.rng(), -kPriceNoiseBp, kPriceNoiseBp), pace = uniform_i64(ctx.rng(), 9'000, 11'000);
            out.price_minor = std::max<std::int64_t>(kMinFeeMinor, scaled(price, 10'000 + noise, 10'000));
            out.work_days = std::max<std::int64_t>(7, l.days * (11'500 - h.reliability * 3 / 10) / 10'000 * pace / 10'000);
            return true;
        }

        /** A rival studio takes the company that is best for its money, or makes the effects itself. */
        bool npc_choose(StudioContext& ctx, const ProjectInfo& p, std::int64_t level, std::int64_t request, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            std::int64_t focus = 5'000, available = 0;
            {
                Sql q(conn, "SELECT quality_focus FROM studio_profile WHERE company_id=?;");
                q.i(p.company_id);
                if (q.next()) focus = q.col_i(0);
                if (!q.ok()) return q.fail_into(e);
            }
            if (!pc::available_cash(conn, p.company_id, p.currency, available, e)) return false;
            const std::int64_t cap = std::max<std::int64_t>(1, std::min(p.production_budget / 100 * kNpcEffectsPct[static_cast<std::size_t>(level)], available / 2));
            std::int64_t best = 0, best_score = 0;
            {
                Sql q(conn,
                    "SELECT b.id,b.price_minor,c.reputation,EXISTS(SELECT 1 FROM ownership o WHERE o.company_id=b.house_id AND o.ended_at IS NULL AND o.owner_id=?2) "
                    "FROM effects_bid b JOIN company c ON c.id=b.house_id WHERE b.request_id=?1 AND b.status='open' ORDER BY b.id;");
                q.i(request).i(p.company_id);
                while (q.next())
                {
                    if (q.col_i(1) > cap) continue;
                    // Work of its own company costs a studio only what the company spends on it (T7.4).
                    const std::int64_t price = q.col_i(3) != 0 ? scaled(q.col_i(1), business_rules(BusinessKind::Effects).running_pct, 100) : q.col_i(1);
                    const std::int64_t score = 20'000 + q.col_i(2) * focus / 10'000 - scaled(price, 4'000, cap);
                    if (score > best_score)
                    {
                        best = q.col_i(0);
                        best_score = score;
                    }
                }
                if (!q.ok()) return q.fail_into(e);
            }
            StudioArgs args;
            args.bid_id = best;
            if (best != 0) (void)apply_studio_action(ctx, p.company_id, StudioAction::AcceptEffects, args);
            return true;
        }

        bool handle_effects_bids(EventContext& ectx, std::string* e)
        {
            StudioContext ctx = StudioContext::for_event(ectx);
            SqliteConnection& conn = ctx.conn();
            const std::int64_t request = ectx.event().subject_id.value_or(0);
            std::int64_t project = 0, level = 0;
            {
                Sql q(conn, "SELECT project_id,level FROM effects_request WHERE id=? AND status='asked';");
                q.i(request);
                if (q.next())
                {
                    project = q.col_i(0);
                    level = q.col_i(1);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            if (project == 0) return true;
            ProjectInfo p;
            CompanyInfo studio;
            if (!load_project(conn, project, p, e) || !load_company(conn, p.company_id, studio, e)) return false;
            if (!studio.active || (p.stage != "development" && p.stage != "preproduction" && p.stage != "shooting")) return close_talks(conn, project, e);

            const EffectsLevel& l = level_of(level);
            std::vector<House> houses;
            if (!load_houses(conn, houses, e)) return false;
            houses.erase(std::remove_if(houses.begin(), houses.end(), [&](const House& h) { return h.free() < l.teams; }), houses.end());
            std::int64_t bids = 0;
            while (!houses.empty() && bids < kMostBids)
            {
                // Those who are known well are asked first, and those from the same country hear of it sooner.
                std::int64_t total = 0;
                const auto weight = [&](const House& h) { return (h.reputation + 2'000) * (h.home == studio.home_market_id ? 3 : 1); };
                for (const House& h : houses) total += weight(h);
                std::int64_t roll = uniform_i64(ctx.rng(), 0, total - 1);
                std::size_t pick = 0;
                while (pick + 1 < houses.size() && roll >= weight(houses[pick])) roll -= weight(houses[pick++]);
                if (bids == 0) // the studio's own company always names a price (T7.4)
                {
                    const auto own = std::find_if(houses.begin(), houses.end(), [&](const House& h) { return h.owner == p.company_id; });
                    if (own != houses.end()) pick = static_cast<std::size_t>(own - houses.begin());
                }
                const House h = houses[pick];
                houses.erase(houses.begin() + static_cast<std::ptrdiff_t>(pick));
                HouseTerms t;
                if (!name_price(ctx, p, level, h, t, e)) return false;
                Sql b(conn, "INSERT INTO effects_bid(request_id,house_id,first_price_minor,price_minor,currency_code,work_days,made_at,valid_until,status) VALUES(?,?,?,?,?,?,?,?,'open');");
                b.i(request).i(h.id).i(t.price_minor).i(t.price_minor).t(p.currency).i(t.work_days).i(ctx.now()).i(ctx.now() + days(kBidValidDays));
                if (!b.exec(e)) return false;
                ++bids;
            }
            Sql u(conn, "UPDATE effects_request SET status='answered',answered_at=? WHERE id=?;");
            u.i(ctx.now()).i(request);
            if (!u.exec(e)) return false;
            if (!studio.is_player) return bids == 0 || npc_choose(ctx, p, level, request, e);
            return ctx.notify_player(p.company_id, "effects_bids", bids == 0 ? "Nobody has a team free for the effects of " + p.title : (bids == 1 ? std::string("One company") : num(bids) + " companies") + " would make the effects of " + p.title,
                                     bids == 0 ? "Every company that could do this much work is busy. Ask again later, or for fewer effects."
                                               : "Compare price, time and past work under Productions. The prices stand for " + num(kBidValidDays) + " days.",
                                     effects_payload(p.id), e);
        }

        bool handle_effects_reply(EventContext& ectx, std::string* e)
        {
            StudioContext ctx = StudioContext::for_event(ectx);
            SqliteConnection& conn = ctx.conn();
            Bid b;
            if (!load_bid(conn, ectx.event().subject_id.value_or(0), b, e)) return false;
            if (b.id == 0 || b.status != "open" || !b.asked.has_value() || !b.reply.empty()) return true;
            ProjectInfo p;
            CompanyInfo studio;
            std::vector<House> houses;
            if (!load_project(conn, b.project, p, e) || !load_company(conn, b.studio, studio, e) || !load_houses(conn, houses, e, b.house)) return false;
            if (houses.empty()) return true;
            const House& h = houses.front();
            // The better known and the busier it is, the less it gives way; a studio with a good name gets a little more.
            const std::int64_t floor = kFloorBase + h.reputation * kFloorReputationPct / 100 + h.busy * kFloorBusyBp / std::max<std::int64_t>(1, h.teams) - studio.reputation / 40 +
                                       uniform_i64(ctx.rng(), -kFloorNoiseBp, kFloorNoiseBp);
            const std::int64_t asked = scaled(*b.asked, 10'000, b.price), least = std::min(b.price, scaled(b.price, floor, 10'000));
            const bool agreed = asked >= floor, offended = asked < kOffendedBelowBp, meets = !agreed && !offended && asked + kMeetWithinBp >= floor;
            const std::int64_t price = agreed ? *b.asked : (meets ? least : b.price);
            Sql u(conn, "UPDATE effects_bid SET price_minor=?,reply=?,status=? WHERE id=?;");
            u.i(price).t(agreed ? "agreed" : (meets ? "best_price" : "refused")).t(offended ? "withdrawn" : "open").i(b.id);
            if (!u.exec(e)) return false;
            return ctx.notify_player(b.studio, "effects_reply",
                                     h.name + (agreed ? " agrees to your price" : (meets ? " names its best price" : (offended ? " no longer wants the work" : " stays with its price"))),
                                     agreed  ? "It will make the effects of " + p.title + " for what you asked. Sign before the offer ends."
                                     : meets ? "It cannot do the effects of " + p.title + " for what you asked, but it has come down as far as it can."
                                     : offended ? "Your price for the effects of " + p.title + " was too far from what the work costs."
                                                : "It would not make the effects of " + p.title + " for less. Its first price still stands.",
                                     effects_payload(p.id), e);
        }

        bool handle_effects_delivery(EventContext& ectx, std::string* e)
        {
            StudioContext ctx = StudioContext::for_event(ectx);
            SqliteConnection& conn = ctx.conn();
            Contract k;
            const std::int64_t id = ectx.event().subject_id.value_or(0);
            if (id == 0) return true;
            if (!load_contract(conn, id, 0, k, e)) return false;
            if (k.status != "working" || k.due > ctx.now()) return true;
            House h;
            {
                Sql q(conn, "SELECT h.skill,h.reliability,h.teams,c.reputation FROM effects_house h JOIN company c ON c.id=h.company_id WHERE h.company_id=?;");
                q.i(k.house);
                if (!q.next()) return q.ok() ? fail(e, "The effects company was not found.") : q.fail_into(e);
                h.skill = q.col_i(0);
                h.reliability = q.col_i(1);
                h.teams = q.col_i(2);
                h.reputation = q.col_i(3);
            }
            if (!effects_teams_busy(conn, k.house, h.busy, e)) return false;
            if (k.late == 0)
            {
                const std::int64_t chance = kLateBaseBp + (10'000 - h.reliability) / kLateReliabilityDivisor + (h.busy >= h.teams ? kLateFullBp : 0);
                const std::int64_t roll = uniform_i64(ctx.rng(), 0, 9'999), late = uniform_i64(ctx.rng(), kLateDaysLo, kLateDaysHi) + kLateDaysPerLevel * k.level;
                if (roll < chance)
                {
                    Sql u(conn, "UPDATE effects_contract SET late_days=?,due_at=? WHERE id=?;");
                    u.i(late).i(ctx.now() + days(late)).i(k.id);
                    return u.exec(e) && ctx.schedule(ctx.now() + days(late), kPriorityEffectsDelivery, kEventEffectsDelivery, k.id, "{}", e) &&
                           ctx.notify_player(k.studio, "effects_late", "The effects of " + k.title + " are late",
                                             k.house_name + " needs " + num(late) + " more days. It gives back " + num(kPenaltyPctPerDay) + "% of its price for every day, at most " + num(kPenaltyMostPct) + "%.",
                                             effects_payload(k.project), e);
                }
            }
            const std::int64_t work = clamp_i64(h.skill + uniform_i64(ctx.rng(), -kWorkNoise, kWorkNoise), 0, 10'000);
            const std::int64_t penalty = std::min(k.price - k.paid, k.price / 100 * std::min(kPenaltyMostPct, k.late * kPenaltyPctPerDay));
            if (!pay_house(ctx, k, k.price - k.paid - penalty, "delivery", e)) return false;
            std::optional<std::int64_t> commitment;
            std::int64_t left = 0;
            if (!pc::find_commitment(conn, commitment_key(k.id), commitment, &left, e)) return false;
            if (commitment.has_value() && !pc::close_commitment(conn, *commitment, left == 0, ctx.now(), e)) return false;
            Sql u(conn, "UPDATE effects_contract SET status='delivered',ended_at=?,penalty_minor=?,work_score=? WHERE id=?;");
            u.i(ctx.now()).i(penalty).i(work).i(k.id);
            Sql r(conn, "UPDATE company SET reputation=? WHERE id=?;");
            r.i(clamp_i64(h.reputation + clamp_i64((work - h.reputation) / 12, -200, 200) - (k.late > 0 ? 60 : 0), 300, 10'000)).i(k.house);
            return u.exec(e) && r.exec(e) &&
                   ctx.notify_player(k.studio, "effects_delivered", "The effects of " + k.title + " are finished", k.house_name + " has delivered its work" + (k.late > 0 ? ", " + num(k.late) + " days late." : " on time."),
                                     effects_payload(k.project), e);
        }

        /** The first of January: companies grow or shrink with their work, some close, and new ones open. */
        bool handle_effects_year(EventContext& ectx, std::string* e)
        {
            StudioContext ctx = StudioContext::for_event(ectx);
            SqliteConnection& conn = ctx.conn();
            const std::int64_t now = ctx.now();
            const auto record = [&](const char* kind, std::int64_t market, std::int64_t company, std::optional<std::int64_t> films) {
                Sql ins(conn, "INSERT INTO industry_change(kind,at_minute,market_id,company_id,value,detail,rule_version_id) VALUES(?,?,?,?,?,NULL,?);");
                ins.t(kind).i(now).i(market).i(company).opt(films).i(kRuleCrew);
                return ins.exec(e);
            };
            std::vector<House> houses;
            std::int64_t wanted = 0, active = 0;
            if (!load_houses(conn, houses, e) || !houses_wanted(conn, wanted, e)) return false;
            for (const House& h : houses)
            {
                std::int64_t worked = 0, last = 0, films = 0;
                {
                    Sql q(conn,
                        "SELECT COALESCE(sum(CASE WHEN ended_at>=?2 OR ended_at IS NULL THEN work_days*CASE level WHEN 1 THEN 1 WHEN 2 THEN 2 ELSE 4 END ELSE 0 END),0),COALESCE(max(signed_at),0),"
                        "COALESCE(sum(status='delivered'),0) FROM effects_contract WHERE house_id=?1 AND status<>'cancelled';");
                    q.i(h.id).i(now - kYear);
                    if (!q.next()) return q.ok() ? fail(e, "The work of a year could not be counted.") : q.fail_into(e);
                    worked = q.col_i(0);
                    last = q.col_i(1);
                    films = q.col_i(2);
                }
                const std::int64_t used = worked * 10'000 / (365 * h.teams), drift = uniform_i64(ctx.rng(), -250, 250) + (used >= 3'000 ? 100 : -50);
                // Its owner decides how large it is, and pays for it when there is no work (T7.4).
                if (h.owner == 0 && h.teams <= kHouseTeamsLeast && h.busy == 0 && std::max(last, h.joined) < now - kHouseIdleYears * kYear)
                {
                    Sql u(conn, "UPDATE company SET status='failed',closed_at=? WHERE id=?;");
                    Sql b(conn, "UPDATE effects_bid SET status='withdrawn' WHERE house_id=? AND status='open';");
                    u.i(now).i(h.id);
                    b.i(h.id);
                    if (!u.exec(e) || !b.exec(e) || !record("effects_closed", h.home, h.id, films)) return false;
                    continue;
                }
                ++active;
                const std::int64_t teams = h.owner != 0 ? h.teams : used >= kHouseGrowBp ? std::min(kHouseTeamsMost, h.teams + 1) : (used < kHouseShrinkBp ? std::max(std::max(kHouseTeamsLeast, h.busy), h.teams - 1) : h.teams);
                Sql u(conn, "UPDATE effects_house SET teams=?,skill=? WHERE company_id=?;");
                u.i(teams).i(clamp_i64(h.skill + drift, 1'000, 9'700)).i(h.id);
                if (!u.exec(e)) return false;
            }
            std::vector<std::int64_t> markets;
            {
                Sql q(conn, "SELECT id FROM market ORDER BY id;");
                while (q.next()) markets.push_back(q.col_i(0));
                if (!q.ok()) return q.fail_into(e);
            }
            for (std::int64_t i = active; i < wanted; ++i)
            {
                if (uniform_i64(ctx.rng(), 0, 99) >= kHouseFoundingPct) continue;
                const std::int64_t market = markets[uniform_index(ctx.rng(), markets.size())];
                std::int64_t id = 0;
                // drawn one after the other: as arguments of one call each compiler may choose its own order
                const std::int64_t teams = uniform_i64(ctx.rng(), kHouseTeamsLeast, kHouseTeamsLo + 1), reputation = uniform_i64(ctx.rng(), 800, 3'000);
                if (!found_house(conn, ctx.rng(), market, now, now, reputation, teams, id, e) ||
                    !record("effects_founded", market, id, std::nullopt))
                {
                    return false;
                }
            }
            return ctx.schedule(cal::start_of_next_year(now), kPriorityEffectsYear, kEventEffectsYear, std::nullopt, "{}", e);
        }
    }

    bool effects_shooting_started(StudioContext& ctx, const ProjectInfo& p, std::string* e)
    {
        Contract k;
        if (!load_contract(ctx.conn(), 0, p.id, k, e)) return false;
        return k.id == 0 || k.status != "signed" || start_work(ctx, k, e);
    }

    bool effects_waited_for(SqliteConnection& conn, std::int64_t project_id, std::int64_t now, std::optional<std::int64_t>& until, std::string& house, std::string* e)
    {
        until.reset();
        Contract k;
        if (!load_contract(conn, 0, project_id, k, e)) return false;
        if (k.status == "working" && k.due > now)
        {
            until = k.due;
            house = k.house_name;
        }
        return true;
    }

    bool reprice_effects(SqliteConnection& conn, std::int64_t company_id, std::int64_t project_id, std::int64_t old_cost, std::int64_t new_cost, std::string* e)
    {
        if (old_cost == new_cost) return true;
        for (std::int64_t level = 1; level <= 3; ++level)
        {
            std::int64_t before = 0, after = 0;
            if (!work_worth(conn, company_id, level, old_cost, before, e) || !work_worth(conn, company_id, level, new_cost, after, e)) return false;
            if (before <= 0 || before == after) continue;
            Sql u(conn, "UPDATE effects_bid SET first_price_minor=max(?1,CAST(1.0*first_price_minor*?2/?3 AS INTEGER)),price_minor=max(?1,CAST(1.0*price_minor*?2/?3 AS INTEGER)),"
                        "asked_minor=max(1,CAST(1.0*asked_minor*?2/?3 AS INTEGER)) WHERE status='open' AND request_id IN(SELECT id FROM effects_request WHERE project_id=?4 AND level=?5);");
            u.i(kMinFeeMinor).i(after).i(before).i(project_id).i(level);
            if (!u.exec(e)) return false;
        }
        return true;
    }

    bool effects_shooting_ended(StudioContext& ctx, std::int64_t project_id, std::string* e) { return close_talks(ctx.conn(), project_id, e); }

    bool effects_cancelled(StudioContext& ctx, std::int64_t project_id, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        Contract k;
        if (!close_talks(conn, project_id, e) || !load_contract(conn, 0, project_id, k, e)) return false;
        if (k.id == 0 || k.status == "delivered") return true;
        // What was paid stays paid; the rest of the price is not owed.
        std::optional<std::int64_t> commitment;
        if (!pc::find_commitment(conn, commitment_key(k.id), commitment, nullptr, e)) return false;
        if (commitment.has_value() && !pc::close_commitment(conn, *commitment, false, ctx.now(), e)) return false;
        Sql u(conn, "UPDATE effects_contract SET status='cancelled',ended_at=? WHERE id=?;");
        u.i(ctx.now()).i(k.id);
        return u.exec(e);
    }

    bool npc_ask_effects(StudioContext& ctx, std::int64_t company_id, const ProjectInfo& p, std::string* e)
    {
        BudgetTier tier = BudgetTier::Mid;
        parse_budget_tier(p.budget_tier, tier);
        const std::int64_t level = effects_expected(p.genre, tier, p.second_genre);
        if (level == 0) return true;
        std::int64_t asked = 0, roles = 0;
        {
            Sql q(ctx.conn(), "SELECT count(*) FROM effects_request WHERE project_id=?;");
            q.i(p.id);
            if (!q.one(asked, e)) return false;
        }
        {
            Sql q(ctx.conn(), "SELECT count(*) FROM project_role WHERE project_id=? AND role_kind='cinematographer';"); // films from before ADR 0024 are judged as before
            q.i(p.id);
            if (!q.one(roles, e)) return false;
        }
        if (asked >= 2 || roles == 0) return true; // a second try is enough
        StudioArgs args;
        args.project_id = p.id;
        args.level = level;
        (void)apply_studio_action(ctx, company_id, StudioAction::AskEffects, args);
        return true;
    }

    bool effects_options(SqliteConnection& conn, std::int64_t company_id, std::int64_t project_id, EffectsOptions& out, std::string* e)
    {
        out = EffectsOptions{};
        ProjectInfo p;
        if (!load_project(conn, project_id, p, e)) return false;
        if (p.id == 0 || p.company_id != company_id) return fail(e, "Project not found.");
        BudgetTier tier = BudgetTier::Mid;
        parse_budget_tier(p.budget_tier, tier);
        out.project_id = p.id;
        out.currency = p.currency;
        out.expected = effects_expected(p.genre, tier, p.second_genre);
        {
            Sql q(conn, "SELECT effects_level FROM project_plan WHERE project_id=?;");
            q.i(p.id);
            if (!q.one(out.chosen, e)) return false;
        }
        Contract k;
        std::vector<House> houses;
        if (!load_contract(conn, 0, p.id, k, e) || !load_houses(conn, houses, e)) return false;
        if (k.id != 0) out.problem = k.house_name + " is making the effects.";
        else if (p.stage != "development" && p.stage != "preproduction" && p.stage != "shooting") out.problem = "Visual effects are ordered before shooting ends.";
        for (std::int64_t level = 1; level <= 3; ++level)
        {
            const EffectsLevel& l = level_of(level);
            EffectsChoice c;
            c.level = level;
            c.days = l.days;
            std::int64_t least = 0;
            if (!cost_worth(conn, p.company_id, l.least_tickets, least, e)) return false;
            const std::int64_t base = std::max(p.production_budget / 100 * l.budget_pct, least);
            c.low_minor = base / 100 * 70;
            c.high_minor = base / 100 * 135;
            for (const House& h : houses) c.houses += h.free() >= l.teams ? 1 : 0;
            out.choices.push_back(c);
        }
        return true;
    }

    // =====================================================================
    // Setup
    // =====================================================================

    void register_crew_handlers(CareerCalendar& calendar)
    {
        calendar.register_handler(kEventEffectsBids, &handle_effects_bids);
        calendar.register_handler(kEventEffectsReply, &handle_effects_reply);
        calendar.register_handler(kEventEffectsDelivery, &handle_effects_delivery);
        calendar.register_handler(kEventEffectsYear, &handle_effects_year);
    }

    namespace
    {
        struct NewPerson
        {
            std::int64_t id = 0, home = 0, born = 0, points = 0, debut = 0;
        };

        /** Everybody behind the camera a world needs, with their past films and the fame those brought. */
        bool create_crew(SqliteConnection& conn, const pc::CareerState& state, std::string* e)
        {
            const std::int64_t now = state.current_minute;
            struct Country
            {
                std::int64_t id = 0, directors = 0;
                std::uint32_t style = 0;
            };
            std::vector<Country> countries;
            {
                Sql q(conn,
                    "SELECT m.id,(SELECT count(*) FROM person p JOIN person_profession f ON f.person_id=p.id AND f.profession='director' AND f.is_primary=1 WHERE p.home_market_id=m.id AND p.status='active') "
                    "FROM market m ORDER BY m.id;");
                while (q.next()) countries.push_back(Country{q.col_i(0), q.col_i(1), 0});
                if (!q.ok()) return q.fail_into(e);
            }
            for (Country& c : countries) c.style = name_style_of_market(conn, c.id);
            std::set<std::string> names;
            {
                Sql q(conn, "SELECT name FROM person;");
                while (q.next()) names.insert(q.col_t(0));
                if (!q.ok()) return q.fail_into(e);
            }
            struct Film
            {
                std::int64_t movie = 0, market = 0, released = 0, score = 0;
            };
            std::vector<Film> films;
            {
                Sql q(conn, "SELECT movie_id,market_id,released_at,audience_score FROM historical_release ORDER BY released_at,movie_id;");
                while (q.next()) films.push_back(Film{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3)});
                if (!q.ok()) return q.fail_into(e);
            }
            const std::int64_t first = films.empty() ? now : films.front().released, span = std::max<std::int64_t>(1, now - first);

            const std::int64_t share[] = {kCinematographersPct, kComposersPct, kEditorsPct}, renown[] = {350, 600, 220};
            for (std::size_t r = 0; r < kCrewRoles.size(); ++r)
            {
                core::random::RandomEngine rng(core::hash::derive_seed32(state.seed, "t6.crew", static_cast<std::uint64_t>(r)));
                const auto bell = [&rng]() { return (uniform_i64(rng, 0, 10'000) + uniform_i64(rng, 0, 10'000) + uniform_i64(rng, 0, 10'000)) / 3; };
                std::vector<NewPerson> people;
                std::map<std::int64_t, std::vector<std::size_t>> at_home;
                for (const Country& c : countries)
                {
                    const std::int64_t count = std::max<std::int64_t>(1, (c.directors * share[r] + 50) / 100);
                    for (std::int64_t i = 0; i < count; ++i)
                    {
                        std::string name = make_person_name(rng, c.style);
                        while (!names.insert(name).second) name = make_person_name(rng, c.style);
                        NewPerson p;
                        p.home = c.id;
                        // drawn one after the other: inside one sum each compiler may choose its own order
                        const std::int64_t days = uniform_i64(rng, 0, 364), years = uniform_i64(rng, kCrewYoungest, kCrewOldest);
                        p.born = cal::start_of_day(now - years * kYear - days * kDay);
                        Sql ins(conn, "INSERT INTO person(name,home_market_id,born_at,debut_at,status) VALUES(?,?,?,NULL,'active');");
                        ins.t(name).i(c.id).i(p.born);
                        if (!ins.exec(e)) return false;
                        p.id = pc::last_insert_id(conn);
                        Sql f(conn, "INSERT INTO person_profession(person_id,profession,is_primary) VALUES(?,?,1);");
                        f.i(p.id).t(kCrewRoles[r]);
                        if (!f.exec(e)) return false;
                        const std::int64_t craft = bell(), potential = std::max(craft, bell()), professionalism = bell(), ambition = bell(), reliability = bell();
                        const std::pair<const char*, std::int64_t> attributes[] = {{"craft", craft}, {"potential", potential}, {"professionalism", professionalism}, {"ambition", ambition}, {"reliability", reliability}};
                        for (const auto& [key, value] : attributes)
                        {
                            Sql a(conn, "INSERT INTO person_attribute(person_id,attribute_key,at_minute,value,visibility,rule_version_id) VALUES(?,?,?,?,'hidden',?);");
                            a.i(p.id).t(key).i(now).i(value).i(kRuleCrew);
                            if (!a.exec(e)) return false;
                        }
                        at_home[c.id].push_back(people.size());
                        people.push_back(p);
                    }
                }
                for (const Film& film : films)
                {
                    const std::int64_t latest_birth = cal::add_months(film.released, static_cast<std::int32_t>(-12 * (kCrewYoungest - 2)));
                    const std::vector<std::size_t>& local = at_home[film.market];
                    const bool abroad = uniform_i64(rng, 0, 99) >= 85 || local.empty();
                    std::size_t pick = people.size();
                    for (int attempt = 0; attempt < 12 && pick == people.size(); ++attempt)
                    {
                        const std::size_t i = abroad || attempt >= 8 ? uniform_index(rng, people.size()) : local[uniform_index(rng, local.size())];
                        if (people[i].born <= latest_birth) pick = i;
                    }
                    if (pick == people.size()) continue; // nobody was old enough: the name is lost
                    NewPerson& p = people[pick];
                    Sql cr(conn, "INSERT INTO movie_credit(movie_id,person_id,role_kind,billing_order) VALUES(?,?,?,1);");
                    cr.i(film.movie).i(p.id).t(kCrewRoles[r]);
                    if (!cr.exec(e)) return false;
                    if (p.debut == 0 || film.released < p.debut) p.debut = film.released;
                    p.points += renown[r] * (600 + film.score * 14) / 1'000 * (300 + 700 * ((film.released - first) / kDay) / std::max<std::int64_t>(1, span / kDay)) / 1'000;
                }
                for (const NewPerson& p : people)
                {
                    const std::int64_t buzz = uniform_i64(rng, 0, 600), raw = p.points + buzz;
                    Sql fame(conn, "INSERT INTO person_popularity(person_id,market_id,at_minute,rating) VALUES(?,?,?,?);");
                    fame.i(p.id).i(p.home).i(now).i(10'000 * raw / (raw + 6'000));
                    if (!fame.exec(e)) return false;
                    if (p.debut == 0) continue;
                    Sql d(conn, "UPDATE person SET debut_at=? WHERE id=?;");
                    d.i(p.debut).i(p.id);
                    if (!d.exec(e)) return false;
                }
                Sql base(conn,
                    "INSERT INTO industry_base(kind,market_id,number) SELECT ?1,m.id,(SELECT count(*) FROM person p JOIN person_profession f ON f.person_id=p.id AND f.profession=?1 AND f.is_primary=1 "
                    "WHERE p.home_market_id=m.id AND p.status='active') FROM market m WHERE true ON CONFLICT(kind,market_id) DO UPDATE SET number=excluded.number;");
                base.t(kCrewRoles[r]);
                // Films that are still being planned can hire them too.
                Sql open(conn, "INSERT INTO project_role(project_id,role_kind,billing_order,required) SELECT p.id,?,1,0 FROM project p JOIN project_plan l ON l.project_id=p.id WHERE p.stage='development' ORDER BY p.id;");
                open.t(kCrewRoles[r]);
                if (!base.exec(e) || !open.exec(e)) return false;
            }
            return true;
        }

        bool create_houses(SqliteConnection& conn, const pc::CareerState& state, std::string* e)
        {
            std::int64_t wanted = 0;
            if (!houses_wanted(conn, wanted, e)) return false;
            std::vector<std::pair<std::int64_t, std::int64_t>> markets; // by how much film is made there
            std::int64_t total = 0;
            {
                Sql q(conn, "SELECT m.id,1+(SELECT count(*) FROM company c JOIN company_role r ON r.company_id=c.id AND r.role='studio' WHERE c.home_market_id=m.id) FROM market m ORDER BY m.id;");
                while (q.next())
                {
                    markets.emplace_back(q.col_i(0), q.col_i(1));
                    total += q.col_i(1);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            core::random::RandomEngine rng(core::hash::derive_seed32(state.seed, "t6.effects_houses", 0ULL));
            const std::int32_t year = cal::date_from_minute(state.start_minute).year;
            for (std::int64_t i = 0; i < wanted; ++i)
            {
                std::int64_t roll = uniform_i64(rng, 0, total - 1);
                std::size_t pick = 0;
                while (pick + 1 < markets.size() && roll >= markets[pick].second) roll -= markets[pick++].second;
                // The first two are known everywhere: there is always somebody for a large film.
                const std::int64_t reputation = i < 2 ? uniform_i64(rng, 6'500, 8'800) : uniform_i64(rng, 1'500, 7'000);
                const std::int64_t teams = clamp_i64(kHouseTeamsLo + reputation * (kHouseTeamsHi - kHouseTeamsLo) / 9'000 + uniform_i64(rng, -1, 1), kHouseTeamsLo, kHouseTeamsHi);
                const std::int32_t founded = static_cast<std::int32_t>(std::max<std::int64_t>(cal::kMinSupportedYear, year - uniform_i64(rng, 2, 28)));
                std::int64_t id = 0;
                if (!found_house(conn, rng, markets[pick].first, cal::minute_from_date(cal::CivilDate{founded, static_cast<std::uint32_t>(uniform_i64(rng, 1, 12)), 1U}), state.current_minute, reputation, teams, id, e)) return false;
            }
            return true;
        }

        std::string crew_config()
        {
            std::string levels;
            for (const EffectsLevel& l : kEffectsLevels)
            {
                levels += std::string(levels.empty() ? "" : ",") + "\"" + l.code + "\":[" + num(l.budget_pct) + "," + num(l.least_tickets) + "," + num(l.days) + "," + num(l.teams) + "]";
            }
            const QualityWeights plain, much = quality_weights("science_fiction", BudgetTier::Tentpole, 3), musical = quality_weights("musical", BudgetTier::Mid, 0);
            const auto weights = [](const QualityWeights& w) {
                return "[" + num(w.screenplay) + "," + num(w.direction) + "," + num(w.acting) + "," + num(w.technical) + "," + num(w.cinematography) + "," + num(w.editing) + "," + num(w.music) + "," + num(w.effects) + "]";
            };
            return "{\"crew\":{\"pay_tickets\":{\"cinematographer\":[" + num(kCinematographerPayBase) + "," + num(kCinematographerPayMost) + "],\"composer\":[" + num(kComposerPayBase) + "," + num(kComposerPayMost) +
                   "],\"editor\":[" + num(kEditorPayBase) + "," + num(kEditorPayMost) + "]},\"composer_films\":" + num(kComposerFilms) + ",\"per_director_pct\":[" + num(kCinematographersPct) + "," + num(kComposersPct) + "," +
                   num(kEditorsPct) + "],\"rivals_pay_pct\":" + num(kNpcCrewPayPct) + "},\"quality\":{\"parts\":[\"screenplay\",\"direction\",\"acting\",\"technical\",\"cinematography\",\"editing\",\"music\",\"effects\"],\"plain\":" +
                   weights(plain) + ",\"huge_effects\":" + weights(much) + ",\"musical\":" + weights(musical) + ",\"unnamed_crew\":" + num(kUnnamedCrew) + ",\"own_effects\":" + num(kOwnEffectsBase) +
                   "},\"music\":{\"IND\":" + num(music_matters_bp("IND")) + ",\"others\":" + num(music_matters_bp("")) + ",\"soundtrack_bp\":[" + num(kUnknownSoundtrackBp) + "," + num(kSoundtrackBaseBp) + "," + num(kSoundtrackPerFamePct) +
                   "]},\"effects\":{\"levels_pct_tickets_days_teams\":{" + levels + "},\"bids\":" + num(kMostBids) + ",\"valid_days\":" + num(kBidValidDays) + ",\"price_bp\":[" + num(kPriceReputationBase) + "," + num(kPriceReputationPct) + "," +
                   num(kPriceBusyBp) + "," + num(kPriceNoiseBp) + "],\"floor_bp\":[" + num(kFloorBase) + "," + num(kFloorReputationPct) + "," + num(kFloorBusyBp) + "," + num(kFloorNoiseBp) + "],\"instalments_pct\":[" + num(kHousePaySigningPct) + "," +
                   num(kHousePayStartPct) + "," + num(100 - kHousePaySigningPct - kHousePayStartPct) + "],\"late\":[" + num(kLateBaseBp) + "," + num(kLateDaysLo) + "," + num(kLateDaysHi) + "," + num(kLateDaysPerLevel) + "],\"penalty_pct\":[" +
                   num(kPenaltyPctPerDay) + "," + num(kPenaltyMostPct) + "],\"houses\":\"one for " + num(kStudiosPerHouse) + " studios\",\"rivals_pay_pct\":[" + num(kNpcEffectsPct[1]) + "," + num(kNpcEffectsPct[2]) + "," + num(kNpcEffectsPct[3]) + "]}}";
        }
    }

    bool ensure_crew(SqliteConnection& conn, std::string* error_message)
    {
        if (!conn.execute("BEGIN IMMEDIATE;")) return fail(error_message, conn.last_error());
        auto abort = [&](const std::string& why)
        {
            conn.execute("ROLLBACK;");
            return fail(error_message, "Crew setup failed: " + why);
        };
        std::string e;
        const std::string config = crew_config();
        Sql ins(conn, "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
        ins.i(kRuleCrew).t("crew").t(kCrewVersion).t("provisional").t(core::hash::to_hex64(core::hash::fnv1a64(config))).t(config);
        if (!ins.exec(&e)) return abort(e);
        pc::CareerState state;
        if (!pc::read_career_state(conn, state, &e)) return abort(e);
        std::int64_t people = 0, houses = 0;
        {
            Sql q(conn, "SELECT count(*) FROM person_profession WHERE profession IN('cinematographer','composer','editor');");
            if (!q.one(people, &e)) return abort(e);
        }
        {
            Sql q(conn, "SELECT count(*) FROM effects_house;");
            if (!q.one(houses, &e)) return abort(e);
        }
        if (people == 0 && !create_crew(conn, state, &e)) return abort(e);
        if (houses == 0 && !create_houses(conn, state, &e)) return abort(e);
        bool pending = false;
        if (!event_pending(conn, kEventEffectsYear, pending, &e)) return abort(e);
        if (!pending && (!pc::schedule_event(conn, state, state.current_minute, cal::start_of_next_year(state.current_minute), kPriorityEffectsYear, kEventEffectsYear, std::nullopt, "{}", nullptr, &e) ||
                         !pc::write_career_progress(conn, state, &e)))
        {
            return abort(e);
        }
        if (!conn.execute("COMMIT;")) return abort(conn.last_error());
        return true;
    }
}
