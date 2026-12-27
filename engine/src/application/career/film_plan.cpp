#include "film_plan.h"

#include "cast_size.h"
#include "crew.h"
#include "film_facts.h"
#include "film_shares.h"
#include "franchises.h"
#include "people_traits.h"
#include "release_operations.h"
#include "studio_economy.h"
#include "world_data_pack.h"

#include "../../core/hash/fnv1a.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"

#include <algorithm>
#include <map>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace rights_detail;
    using namespace studio_detail;

    // =====================================================================
    // Genres
    // =====================================================================

    std::string mixed_taste_sql(const std::string& market, const std::string& movie, std::int64_t neutral)
    {
        const std::string n = num(neutral);
        const auto taste = [&](const std::string& column) {
            return "COALESCE((SELECT a.affinity FROM market_genre_affinity a WHERE a.market_id=" + market + " AND a.genre_code=" + movie + "." + column + ")," + n + ")";
        };
        const std::string main = taste("genre_code"), second = taste("second_genre_code");
        return "(CASE WHEN " + movie + ".second_genre_code IS NULL THEN " + main + " ELSE min(10000,(2*" + main + "+" + second + ")/3+max(0,min(" + main + "," + second + ")-" + num(kBothLikedFrom) + ")*" +
               num(kBothLikedPct) + "/100) END)";
    }

    const std::vector<std::string>& goes_well_with(const std::string& genre)
    {
        static const std::map<std::string, std::vector<std::string>> pairs{
            {"action", {"thriller", "adventure", "crime", "comedy"}},     {"adventure", {"family", "fantasy", "action"}},
            {"animation", {"family", "comedy", "adventure"}},             {"comedy", {"romance", "family", "crime"}},
            {"crime", {"thriller", "drama", "action"}},                   {"documentary", {"historical", "musical"}},
            {"drama", {"romance", "historical", "crime"}},                {"family", {"comedy", "adventure", "fantasy"}},
            {"fantasy", {"adventure", "romance", "action"}},              {"historical", {"drama", "action", "romance"}},
            {"horror", {"thriller", "science_fiction", "comedy"}},        {"musical", {"romance", "comedy", "drama"}},
            {"romance", {"comedy", "drama", "musical"}},                  {"science_fiction", {"action", "adventure", "thriller"}},
            {"thriller", {"crime", "action", "horror"}}};
        static const std::vector<std::string> none;
        const auto it = pairs.find(genre);
        return it == pairs.end() ? none : it->second;
    }

    std::int64_t norm_bp(const std::string& genre, const std::string& second) noexcept
    {
        const auto need = [](const std::string& g) -> std::int64_t { return genre_is_effects_heavy(g) ? 15'000 : 10'000; };
        return second.empty() ? need(genre) : mixed(need(genre), need(second));
    }

    BudgetTier usual_size(const std::string& genre, const std::string& second) noexcept
    {
        const auto size = [](const std::string& g) -> std::int64_t {
            if (g == "documentary") return 0;
            if (g == "drama" || g == "romance" || g == "comedy" || g == "horror") return 1;
            if (g == "action" || g == "adventure" || g == "animation" || g == "fantasy" || g == "science_fiction" || g == "historical") return 3;
            return 2;
        };
        return kAllTiers[second.empty() ? size(genre) : (2 * size(genre) + size(second) + 1) / 3];
    }

    bool mix_gain(SqliteConnection& conn, const std::string& genre, const std::string& second, std::int64_t& out, std::string* e)
    {
        out = 0;
        Sql q(conn, "SELECT a.affinity,b.affinity FROM market_genre_affinity a JOIN market_genre_affinity b ON b.market_id=a.market_id WHERE a.genre_code=? AND b.genre_code=?;");
        q.t(genre).t(second);
        while (q.next()) out += mixed_taste(q.col_i(0), q.col_i(1)) - q.col_i(0);
        return q.ok() ? true : q.fail_into(e);
    }

    bool choose_second_genre(SqliteConnection& conn, core::random::RandomEngine& rng, const std::string& genre, const std::string& other, std::string& out, std::string* e)
    {
        out.clear();
        if (uniform_i64(rng, 0, 99) >= kRivalMixPct) return true;
        const std::vector<std::string>& pairs = goes_well_with(genre);
        const std::uint32_t at = uniform_index(rng, pairs.size() + 1U); // the studio's other taste is one more idea
        const std::string second = at < pairs.size() ? pairs[at] : other;
        if (second.empty() || second == genre) return true;
        // Mixing by chance alone would pull the films people like best towards the middle.
        std::int64_t gain = 0;
        if (!mix_gain(conn, genre, second, gain, e)) return false;
        if (gain >= 0) out = second;
        return true;
    }

    // =====================================================================
    // How a film is made
    // =====================================================================

    const char* plan_part_code(PlanPart part) noexcept
    {
        switch (part)
        {
        case PlanPart::Sets: return "sets";
        case PlanPart::Places: return "places";
        case PlanPart::Crew:
        default: return "crew";
        }
    }

    namespace
    {
        std::int64_t size_tickets(std::int64_t level) noexcept { return tier_tickets(kAllTiers[clamp_i64(level, 0, kPlanLevels - 1)]); }
    }

    std::int64_t part_tickets(const ShootPlan& plan, PlanPart part) noexcept
    {
        const std::size_t i = static_cast<std::size_t>(part);
        const std::int64_t whole = size_tickets(plan.level[i]) * kPlanSharePct[i] / 100;
        return part == PlanPart::Crew ? whole * plan.days / usual_days(plan.level[i]) : whole;
    }

    std::int64_t plan_tickets(const ShootPlan& plan) noexcept
    {
        std::int64_t sum = 0;
        for (const PlanPart part : kPlanParts) sum += part_tickets(plan, part);
        return sum;
    }

    BudgetTier size_of_cost(std::int64_t tickets) noexcept
    {
        BudgetTier out = BudgetTier::Micro;
        for (const BudgetTier t : kAllTiers)
        {
            if (tickets * 100 >= tier_tickets(t) * kSizeReachedPct) out = t;
        }
        return out;
    }

    std::array<std::int64_t, 3> part_weights(const std::string& genre, const std::string& second) noexcept
    {
        const auto of = [](const std::string& g) -> std::array<std::int64_t, 3> {
            if (g == "action") return {45, 20, 35};
            if (g == "adventure") return {35, 25, 40};
            if (g == "fantasy" || g == "historical") return {30, 50, 20};
            if (g == "science_fiction") return {40, 45, 15};
            if (g == "horror") return {45, 35, 20};
            if (g == "musical") return {35, 50, 15};
            if (g == "animation") return {80, 15, 5};
            if (g == "documentary") return {45, 5, 50};
            return {55, 20, 25};
        };
        std::array<std::int64_t, 3> w = of(genre);
        if (!second.empty())
        {
            const std::array<std::int64_t, 3> other = of(second);
            for (std::size_t i = 1; i < 3; ++i) w[i] = mixed(w[i], other[i]);
            w[0] = 100 - w[1] - w[2];
        }
        return w;
    }

    std::int64_t look_of_plan(const ShootPlan& plan, const std::string& genre, const std::string& second) noexcept
    {
        const std::int64_t norm = kGenreNormTickets * norm_bp(genre, second) / 10'000;
        const std::array<std::int64_t, 3> weights = part_weights(genre, second);
        std::int64_t sum = 0;
        for (std::size_t i = 0; i < 3; ++i)
        {
            // As if the whole film were made like this part.
            std::int64_t cost = size_tickets(plan.level[i]);
            if (i == 0) cost = cost * plan.days / usual_days(plan.level[i]);
            sum += weights[i] * (10'000 * cost / (cost + norm));
        }
        return sum / 100;
    }

    std::int64_t haste_bp(const ShootPlan& plan) noexcept
    {
        const std::int64_t pct = plan.days * 100 / usual_days(plan.level[0]);
        return pct < 100 ? (100 - pct) * kHasteBp : -(pct - 100) * kPatienceBpPerPct;
    }

    namespace
    {
        struct StoredPlan
        {
            ShootPlan plan;
            bool chosen = false;
            std::int64_t least_tickets = 0;
        };

        bool read_plan(SqliteConnection& conn, std::int64_t project_id, std::optional<StoredPlan>& out, std::string* e)
        {
            out.reset();
            Sql q(conn, "SELECT crew_level,sets_level,places_level,shooting_days,planned_at IS NOT NULL,least_tickets FROM shoot_plan WHERE project_id=?;");
            q.i(project_id);
            if (q.next()) out = StoredPlan{ShootPlan{{q.col_i(0), q.col_i(1), q.col_i(2)}, q.col_i(3)}, q.col_i(4) != 0, q.col_i(5)};
            return q.ok() ? true : q.fail_into(e);
        }

        /** The plan of a film, or the even one that its size stands for. */
        bool plan_or_even(SqliteConnection& conn, const ProjectInfo& p, StoredPlan& out, std::string* e)
        {
            std::optional<StoredPlan> found;
            if (!read_plan(conn, p.id, found, e)) return false;
            if (found.has_value())
            {
                out = *found;
                return true;
            }
            BudgetTier size = BudgetTier::Mid;
            parse_budget_tier(p.budget_tier, size);
            out = StoredPlan{even_plan(size), p.greenlit_at.has_value(), 0};
            return true;
        }

        bool write_plan(SqliteConnection& conn, std::int64_t project_id, const StoredPlan& s, std::optional<std::int64_t> planned_at, std::string* e)
        {
            Sql w(conn,
                "INSERT INTO shoot_plan(project_id,crew_level,sets_level,places_level,shooting_days,planned_at,least_tickets) VALUES(?,?,?,?,?,?,?) "
                "ON CONFLICT(project_id) DO UPDATE SET crew_level=excluded.crew_level,sets_level=excluded.sets_level,places_level=excluded.places_level,shooting_days=excluded.shooting_days,"
                "planned_at=COALESCE(excluded.planned_at,planned_at),least_tickets=excluded.least_tickets;");
            w.i(project_id).i(s.plan.level[0]).i(s.plan.level[1]).i(s.plan.level[2]).i(s.plan.days).opt(planned_at).i(s.least_tickets);
            return w.exec(e);
        }

        std::int64_t most_level(std::int64_t scale) noexcept { return realistic(scale) ? kPlanLevels - 1 : kPlanLevels - 2; }

        /** Why a film cannot be made like this; empty when it can. */
        bool plan_problem(SqliteConnection& conn, std::int64_t project_id, const StoredPlan& before, const ShootPlan& plan, std::string& out, std::string* e)
        {
            out.clear();
            std::int64_t scale = kOldMoneyScale;
            if (!money_scale(conn, scale, e)) return false;
            for (const std::int64_t level : plan.level)
            {
                if (level < 0 || level > most_level(scale)) out = "Unknown size of a crew, of sets or of places.";
            }
            if (!out.empty()) return true;
            if (plan.days < fewest_days(plan.level[0]) || plan.days > most_days(plan.level[0]))
            {
                out = "A crew of this size shoots for " + num(fewest_days(plan.level[0])) + " to " + num(most_days(plan.level[0])) + " days.";
                return true;
            }
            const std::int64_t tickets = plan_tickets(plan), was = plan_tickets(before.plan);
            const auto count = [&](const char* sql, std::int64_t& n)
            {
                Sql q(conn, sql);
                q.i(project_id);
                return q.one(n, e);
            };
            std::int64_t n = 0;
            if (tickets < before.least_tickets) out = "Somebody works on this film for a share and was promised its size: it can grow, but not become smaller than it was then.";
            else if (tickets < was)
            {
                if (!count("SELECT count(*) FROM offer_counter n JOIN talent_offer o ON o.id=n.offer_id JOIN project_role r ON r.id=o.project_role_id WHERE r.project_id=? AND n.answer IS NULL AND n.share_bp>0;", n)) return false;
                if (n > 0) out = "Somebody asks for a share of a film of this size. Answer them before you make it smaller.";
            }
            else if (tickets > was)
            {
                if (!count("SELECT count(*) FROM effects_contract WHERE project_id=? AND status<>'cancelled';", n)) return false;
                if (n > 0) out = "The visual effects are priced for a film of this size. It can become smaller, but not larger.";
            }
            return true;
        }

        /** Own film that is still being planned. */
        OpResult planned_film(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, CompanyInfo& c, ProjectInfo& p)
        {
            std::string e;
            if (!load_company(ctx.conn(), actor, c, &e) || !load_project(ctx.conn(), project_id, p, &e)) return OpResult::error("failed", e);
            if (c.id == 0 || !c.is_studio || !c.active) return OpResult::error("not_owner", "Only an active studio can do this.");
            if (p.id == 0) return OpResult::error("not_found", "Project not found.");
            if (p.company_id != actor) return OpResult::error("not_owner", "This project belongs to another studio.");
            return OpResult::success(project_id);
        }
    }

    bool load_shoot_plan(SqliteConnection& conn, std::int64_t project_id, std::optional<ShootPlan>& out, std::string* e)
    {
        std::optional<StoredPlan> found;
        if (!read_plan(conn, project_id, found, e)) return false;
        out = found.has_value() ? std::optional<ShootPlan>(found->plan) : std::nullopt;
        return true;
    }

    bool plans_at_todays_prices(SqliteConnection& conn, std::string* e)
    {
        std::vector<std::pair<std::int64_t, std::int64_t>> films; // project, company
        {
            Sql q(conn, "SELECT p.id,p.lead_company_id FROM shoot_plan s JOIN project p ON p.id=s.project_id WHERE p.stage='development' ORDER BY p.id;");
            while (q.next()) films.emplace_back(q.col_i(0), q.col_i(1));
            if (!q.ok()) return fail(e, q.error());
        }
        for (const auto& [project, company] : films)
        {
            std::optional<ShootPlan> plan;
            std::int64_t cost = 0;
            if (!load_shoot_plan(conn, project, plan, e) || !cost_worth(conn, company, plan_tickets(*plan), cost, e)) return false;
            Sql u(conn, "UPDATE project_plan SET production_budget_minor=? WHERE project_id=?;");
            Sql b(conn, "UPDATE project SET budget_minor=? WHERE id=?;");
            u.i(cost).i(project);
            b.i(cost).i(project);
            if (!u.exec(e) || !b.exec(e)) return false;
        }
        return true;
    }

    bool begin_shoot_plan(SqliteConnection& conn, std::int64_t project_id, const ShootPlan& plan, std::string* e) { return write_plan(conn, project_id, StoredPlan{plan, false, 0}, std::nullopt, e); }

    bool suggested_size(SqliteConnection& conn, std::int64_t company_id, const std::string& genre, const std::string& second, BudgetTier& out, std::string* e)
    {
        CompanyInfo c;
        std::int64_t scale = kOldMoneyScale, available = 0, home = 0;
        if (!load_company(conn, company_id, c, e) || !money_scale(conn, scale, e)) return false;
        if (c.id == 0) return fail(e, "Company not found.");
        if (!pc::available_cash(conn, company_id, c.currency, available, e)) return false;
        {
            Sql q(conn, "SELECT population/1000*admissions_per_capita_milli/10000*demand_index FROM market_snapshot WHERE market_id=? ORDER BY at_minute DESC LIMIT 1;");
            q.i(c.home_market_id);
            if (!q.one(home, e)) return false;
        }
        std::int64_t size = std::min(tier_index(usual_size(genre, second)), most_level(scale));
        for (; size > 0; --size)
        {
            // A film costs about 1.6 times its making, with the people in front of and behind the camera; a third of the money at most.
            std::int64_t cost = 0;
            if (!cost_worth(conn, company_id, tier_tickets(kAllTiers[size]), cost, e)) return false;
            if (home_carries(scale, home, kAllTiers[size]) && cost / 10 * 16 <= std::max<std::int64_t>(0, available) / 3) break;
        }
        out = kAllTiers[size];
        return true;
    }

    bool promise_size(SqliteConnection& conn, std::int64_t project_id, std::string* e)
    {
        ProjectInfo p;
        CompanyInfo c;
        if (!load_project(conn, project_id, p, e) || !load_company(conn, p.company_id, c, e)) return false;
        if (!c.is_player) return true; // rivals never change the size of a film
        StoredPlan s;
        if (!plan_or_even(conn, p, s, e)) return false;
        s.least_tickets = std::max(s.least_tickets, plan_tickets(s.plan));
        return write_plan(conn, project_id, s, std::nullopt, e);
    }

    // =====================================================================
    // Operations
    // =====================================================================

    OpResult op_new_film(StudioContext& ctx, std::int64_t actor, const StudioArgs& a)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        NewProject film;
        film.title = a.title;
        film.genre = a.genre;
        film.second_genre = a.second_genre;
        film.budget_tier = a.budget_tier;
        film.logline = a.logline;
        const std::array<std::int64_t, 3> wanted{a.directors, a.leads, a.supporting};
        std::int64_t actors = 0;
        for (std::size_t i = 0; i < kPartRanges.size(); ++i)
        {
            const PartRange& range = kPartRanges[i];
            if (wanted[i] >= 0 && (wanted[i] < range.least || wanted[i] > range.most))
            {
                return OpResult::error("invalid_command", "A film has 1 to 2 directors, 1 to 4 leads and up to 8 supporting parts.");
            }
            if (i > 0) actors += wanted[i] >= 0 ? wanted[i] : range.usual;
        }
        if (static_cast<std::int64_t>(std::max(a.characters.size(), a.genders.size())) > actors) return OpResult::error("invalid_command", "There are more characters than parts.");
        OpResult made = create_project(ctx, actor, film);
        if (!made.ok) return made;
        for (std::size_t i = 0; i < kPartRanges.size(); ++i)
        {
            if (wanted[i] < 0) continue;
            const PartRange& range = kPartRanges[i];
            for (std::int64_t billing = range.usual + 1; billing <= wanted[i]; ++billing)
            {
                if (!open_part(conn, made.entity_id, range.role_kind, billing, &e)) return OpResult::error("failed", e);
            }
            Sql gone(conn, "UPDATE project_role SET dropped_at=? WHERE project_id=? AND role_kind=? AND billing_order>? AND dropped_at IS NULL;");
            gone.i(ctx.now()).i(made.entity_id).t(range.role_kind).i(wanted[i]);
            if (!gone.exec(&e)) return OpResult::error("failed", e);
        }
        if (a.characters.empty() && a.genders.empty()) return made;
        std::vector<std::int64_t> parts;
        {
            Sql q(conn, "SELECT id FROM project_role WHERE project_id=? AND role_kind IN('lead_actor','supporting_actor') AND dropped_at IS NULL ORDER BY role_kind,billing_order;");
            q.i(made.entity_id);
            while (q.next()) parts.push_back(q.col_i(0));
            if (!q.ok()) return OpResult::error("failed", q.error());
        }
        for (std::size_t i = 0; i < a.characters.size() && i < parts.size(); ++i)
        {
            const OpResult named = op_name_character(ctx, actor, parts[i], a.characters[i]);
            if (!named.ok) return named;
        }
        for (std::size_t i = 0; i < a.genders.size() && i < parts.size(); ++i)
        {
            if (a.genders[i].empty()) continue;
            const OpResult written = op_set_part_gender(ctx, actor, parts[i], a.genders[i]);
            if (!written.ok) return written;
        }
        return made;
    }

    OpResult op_plan_shoot(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, const ShootPlan& plan)
    {
        SqliteConnection& conn = ctx.conn();
        CompanyInfo c;
        ProjectInfo p;
        const OpResult r = planned_film(ctx, actor, project_id, c, p);
        if (!r.ok) return r;
        if (p.stage != "development") return OpResult::error("invalid_stage", "How a film is made is settled once it has the green light.");
        std::string e;
        StoredPlan before;
        std::string problem;
        if (!plan_or_even(conn, p, before, &e) || !plan_problem(conn, p.id, before, plan, problem, &e)) return OpResult::error("failed", e);
        if (!problem.empty()) return OpResult::error("invalid_command", problem);
        const std::int64_t tickets = plan_tickets(plan);

        const BudgetTier size = size_of_cost(tickets);
        const std::int64_t ti = tier_index(size);
        std::int64_t cost = 0;
        if (!cost_worth(conn, actor, tickets, cost, &e) || !reprice_effects(conn, actor, p.id, p.production_budget, cost, &e)) return OpResult::error("failed", e);
        before.plan = plan;
        if (!write_plan(conn, p.id, before, ctx.now(), &e)) return OpResult::error("failed", e);
        Sql u(conn, "UPDATE project_plan SET budget_tier=?,production_budget_minor=?,preproduction_days=?,shooting_days=?,postproduction_days=? WHERE project_id=?;");
        u.t(budget_tier_name(size)).i(cost).i(kPreDaysLo + (kPreDaysHi - kPreDaysLo) * ti / 4).i(plan.days).i(kPostDaysLo + (kPostDaysHi - kPostDaysLo) * ti / 4).i(p.id);
        Sql b(conn, "UPDATE project SET budget_minor=? WHERE id=?;");
        b.i(cost).i(p.id);
        if (!u.exec(&e) || !b.exec(&e)) return OpResult::error("failed", e);
        return OpResult::success(p.id, "{\"project_id\":" + num(p.id) + ",\"budget_minor\":" + num(cost) + ",\"size\":\"" + budget_tier_name(size) + "\"}");
    }

    OpResult op_name_character(StudioContext& ctx, std::int64_t actor, std::int64_t role_id, const std::string& raw)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e, kind, name;
        std::int64_t project_id = 0;
        {
            Sql q(conn, "SELECT project_id,role_kind FROM project_role WHERE id=? AND dropped_at IS NULL;");
            q.i(role_id);
            if (q.next())
            {
                project_id = q.col_i(0);
                kind = q.col_t(1);
            }
            if (!q.ok()) return OpResult::error("failed", q.error());
        }
        if (project_id == 0) return OpResult::error("not_found", "This part does not exist.");
        CompanyInfo c;
        ProjectInfo p;
        const OpResult r = planned_film(ctx, actor, project_id, c, p);
        if (!r.ok) return r;
        if (kind != "lead_actor" && kind != "supporting_actor") return OpResult::error("invalid_command", "Only actors play characters.");
        if (!clean_character_name(raw, name)) return OpResult::error("invalid_command", "A character name is at most 48 characters.");
        bool series = false;
        const OpResult known = name_franchise_part(ctx, actor, project_id, role_id, name, series);
        if (series || !known.ok) return known;
        if (p.stage != "development" && p.stage != "preproduction" && p.stage != "shooting") return OpResult::error("invalid_stage", "The film is shot: its characters keep their names.");
        if (!name.empty())
        {
            std::int64_t taken = 0;
            Sql q(conn, "SELECT count(*) FROM project_role WHERE project_id=? AND id<>? AND dropped_at IS NULL AND character_name=? COLLATE NOCASE;");
            q.i(project_id).i(role_id).t(name);
            if (!q.one(taken, &e)) return OpResult::error("failed", e);
            if (taken > 0) return OpResult::error("invalid_command", "Somebody in this film is already called " + name + ".");
        }
        Sql u(conn, "UPDATE project_role SET character_name=NULLIF(?,'') WHERE id=?;");
        u.t(name).i(role_id);
        if (!u.exec(&e)) return OpResult::error("failed", e);
        return OpResult::success(role_id);
    }

    std::vector<CharacterIdea> character_ideas(std::uint32_t seed, std::uint32_t name_style, std::size_t count, Gender wanted)
    {
        static const char* const titles[] = {"Inspector", "Doctor", "Captain", "Professor", "Judge", "Colonel", "Aunt", "Uncle"};
        core::random::RandomEngine rng(seed);
        std::vector<CharacterIdea> out;
        for (int guard = 0; out.size() < count && guard < 400; ++guard)
        {
            const std::string whole = make_person_name(rng, name_style, wanted);
            const bool woman = uniform_i64(rng, 0, 1) == 0; // where the name fits both
            Gender gender = wanted != Gender::Any ? wanted : name_gender(whole, name_style);
            if (gender == Gender::Any) gender = woman ? Gender::Female : Gender::Male;
            const std::size_t gap = whole.find(' ');
            const std::string given = whole.substr(0, gap), family = gap == std::string::npos ? whole : whole.substr(gap + 1);
            const std::int64_t roll = uniform_i64(rng, 0, 99);
            std::string name = whole;
            if (roll < 30) name = given;
            else if (roll < 45)
            {
                const std::uint32_t t = uniform_index(rng, 8U);
                name = t >= 6U ? std::string(gender == Gender::Female ? titles[6] : titles[7]) + " " + given : std::string(titles[t]) + " " + family;
            }
            if (std::none_of(out.begin(), out.end(), [&](const CharacterIdea& i) { return i.name == name; })) out.push_back({name, gender});
        }
        return out;
    }

    bool name_rival_characters(StudioContext& ctx, std::int64_t project_id, std::int64_t home_market_id, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        std::vector<std::int64_t> parts;
        {
            Sql q(conn, "SELECT id FROM project_role WHERE project_id=? AND role_kind IN('lead_actor','supporting_actor') AND dropped_at IS NULL ORDER BY role_kind,billing_order;");
            q.i(project_id);
            while (q.next()) parts.push_back(q.col_i(0));
            if (!q.ok()) return q.fail_into(e);
        }
        const std::vector<CharacterIdea> ideas =
            character_ideas(core::hash::derive_seed32(ctx.state().seed, "t7.characters", static_cast<std::uint64_t>(project_id)), name_style_of_market(conn, home_market_id), parts.size());
        for (std::size_t i = 0; i < parts.size() && i < ideas.size(); ++i)
        {
            Sql u(conn, "UPDATE project_role SET character_name=?,part_gender=? WHERE id=?;");
            u.t(ideas[i].name).t(gender_code(ideas[i].gender)).i(parts[i]);
            if (!u.exec(e)) return false;
        }
        return true;
    }

    // =====================================================================
    // For the pages
    // =====================================================================

    bool genre_outlook(SqliteConnection& conn, std::int64_t company_id, const std::string& genre, const std::string& second, GenreOutlook& out, std::string* e)
    {
        out = {};
        CompanyInfo c;
        std::int64_t scale = kOldMoneyScale;
        if (!load_company(conn, company_id, c, e) || !money_scale(conn, scale, e)) return false;
        if (c.id == 0) return fail(e, "Company not found.");
        out.usual = kAllTiers[std::min(tier_index(usual_size(genre, second)), most_level(scale))];
        const std::int64_t usual = tier_index(out.usual);
        out.effects = effects_expected(genre, out.usual, second);
        out.weights = part_weights(genre, second);
        out.goes_well = goes_well_with(genre);
        return suggested_size(conn, company_id, genre, second, out.suggested, e) && cost_worth(conn, company_id, size_tickets(std::max<std::int64_t>(0, usual - 1)), out.low_minor, e) &&
               cost_worth(conn, company_id, size_tickets(std::min(most_level(scale), usual + 1)), out.high_minor, e) && film_genre_fit(conn, c.home_market_id, genre, second, out.taste, e);
    }

    bool plan_view(SqliteConnection& conn, std::int64_t company_id, std::int64_t project_id, PlanView& out, std::string* e)
    {
        out = {};
        ProjectInfo p;
        if (!load_project(conn, project_id, p, e)) return false;
        if (p.id == 0 || p.company_id != company_id) return fail(e, "Project not found.");
        StoredPlan s;
        std::int64_t scale = kOldMoneyScale, signed_for = 0;
        if (!plan_or_even(conn, p, s, e) || !money_scale(conn, scale, e) || !cost_worth(conn, company_id, 1, out.unit_minor, e) || !pc::available_cash(conn, company_id, p.currency, out.available_minor, e)) return false;
        out.project_id = p.id;
        out.currency = p.currency;
        out.plan = s.plan;
        out.chosen = s.chosen;
        out.least_tickets = s.least_tickets;
        out.most_level = most_level(scale);
        out.usual = kAllTiers[std::min(tier_index(usual_size(p.genre, p.second_genre)), out.most_level)];
        out.weights = part_weights(p.genre, p.second_genre);
        BudgetTier size = BudgetTier::Mid;
        parse_budget_tier(p.budget_tier, size);
        out.effects_expected = effects_expected(p.genre, size, p.second_genre);
        {
            Sql q(conn, "SELECT COALESCE(sum(fee_minor),0) FROM talent_contract WHERE project_id=? AND status<>'terminated';");
            q.i(p.id);
            if (!q.one(out.fees_minor, e)) return false;
        }
        Sql q(conn, "SELECT count(*),COALESCE(sum(price_minor),0) FROM effects_contract WHERE project_id=? AND status<>'cancelled';");
        q.i(p.id);
        if (q.next())
        {
            signed_for = q.col_i(0);
            out.effects_minor = q.col_i(1);
        }
        out.effects_signed = signed_for > 0;
        return q.ok() ? true : q.fail_into(e);
    }

    bool quote_plan(SqliteConnection& conn, std::int64_t company_id, std::int64_t project_id, const ShootPlan& plan, PlanQuote& out, std::string* e)
    {
        out = {};
        ProjectInfo p;
        if (!load_project(conn, project_id, p, e)) return false;
        if (p.id == 0 || p.company_id != company_id) return fail(e, "Project not found.");
        std::int64_t scale = kOldMoneyScale;
        StoredPlan before;
        if (!money_scale(conn, scale, e) || !plan_or_even(conn, p, before, e) || !plan_problem(conn, p.id, before, plan, out.problem, e)) return false;
        out.plan = plan;
        for (std::int64_t& level : out.plan.level) level = clamp_i64(level, 0, most_level(scale));
        out.plan.days = std::max<std::int64_t>(1, plan.days);
        for (const PlanPart part : kPlanParts)
        {
            if (!cost_worth(conn, company_id, part_tickets(out.plan, part), out.part_minor[static_cast<std::size_t>(part)], e)) return false;
        }
        const std::int64_t tickets = plan_tickets(out.plan);
        out.size = size_of_cost(tickets);
        const std::int64_t ti = tier_index(out.size);
        if (!cost_worth(conn, company_id, tickets, out.total_minor, e)) return false;
        if (ti < most_level(scale))
        {
            out.next = kAllTiers[ti + 1];
            if (!cost_worth(conn, company_id, std::max<std::int64_t>(0, tier_tickets(*out.next) * kSizeReachedPct / 100 - tickets), out.more_minor, e)) return false;
        }
        out.look_bp = look_of_plan(out.plan, p.genre, p.second_genre);
        out.haste_bp = haste_bp(out.plan);
        out.usual_days = usual_days(out.plan.level[0]);
        out.fewest_days = fewest_days(out.plan.level[0]);
        out.most_days = most_days(out.plan.level[0]);
        out.pre_days = kPreDaysLo + (kPreDaysHi - kPreDaysLo) * ti / 4;
        out.post_days = kPostDaysLo + (kPostDaysHi - kPostDaysLo) * ti / 4;
        out.effects = effects_expected(p.genre, out.size, p.second_genre);
        return true;
    }

    // =====================================================================
    // Upgrade
    // =====================================================================

    bool ensure_film_plan(SqliteConnection& conn, std::string* e)
    {
        std::string shares, needs, sizes, pairs;
        for (const PlanPart part : kPlanParts) shares += (shares.empty() ? "\"" : ",\"") + std::string(plan_part_code(part)) + "\":" + num(kPlanSharePct[static_cast<std::size_t>(part)]);
        for (const GenreInfo& g : genre_catalogue())
        {
            const std::array<std::int64_t, 3> w = part_weights(g.code, "");
            needs += (needs.empty() ? "\"" : ",\"") + std::string(g.code) + "\":[" + num(w[0]) + "," + num(w[1]) + "," + num(w[2]) + "]";
            sizes += (sizes.empty() ? "\"" : ",\"") + std::string(g.code) + "\":\"" + budget_tier_name(usual_size(g.code, "")) + "\"";
            std::string list;
            for (const std::string& other : goes_well_with(g.code)) list += (list.empty() ? "\"" : ",\"") + other + "\"";
            pairs += (pairs.empty() ? "\"" : ",\"") + std::string(g.code) + "\":[" + list + "]";
        }
        const std::string config = "{\"genres\":{\"mix\":\"(2*main+second)/3\",\"both_liked_from\":" + num(kBothLikedFrom) + ",\"both_liked_pct\":" + num(kBothLikedPct) + ",\"rival_mix_pct\":" + num(kRivalMixPct) +
                                   ",\"goes_well\":{" + pairs + "},\"usual_size\":{" + sizes + "}},\"making\":{\"share_pct\":{" + shares + "},\"size_reached_pct\":" + num(kSizeReachedPct) + ",\"days_pct\":[" +
                                   num(kFewestDaysPct) + "," + num(kMostDaysPct) + "],\"haste_bp_per_pct\":" + num(kHasteBp) + ",\"patience_bp_per_pct\":" + num(kPatienceBpPerPct) + ",\"needs_pct\":{" + needs + "}}}";
        Sql ins(conn, "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
        ins.i(kRuleFilmPlan).t("film_plan").t(kFilmPlanVersion).t("provisional").t(core::hash::to_hex64(core::hash::fnv1a64(config))).t(config);
        if (!ins.exec(e)) return false;
        // Films the player was already planning become a plan of the size they chose; the days are the usual ones for it.
        std::vector<std::pair<std::int64_t, std::int64_t>> open;
        {
            Sql q(conn,
                "SELECT p.id,l.budget_tier FROM project p JOIN project_plan l ON l.project_id=p.id JOIN career c ON c.player_company_id=p.lead_company_id "
                "WHERE p.stage='development' AND NOT EXISTS(SELECT 1 FROM shoot_plan s WHERE s.project_id=p.id) ORDER BY p.id;");
            while (q.next())
            {
                BudgetTier size = BudgetTier::Mid;
                parse_budget_tier(q.col_t(1), size);
                open.emplace_back(q.col_i(0), tier_index(size));
            }
            if (!q.ok()) return q.fail_into(e);
        }
        for (const auto& [project, level] : open)
        {
            Sql u(conn, "UPDATE project_plan SET shooting_days=? WHERE project_id=?;");
            u.i(usual_days(level)).i(project);
            if (!u.exec(e) || !begin_shoot_plan(conn, project, even_plan(kAllTiers[level]), e)) return false;
        }
        return true;
    }
}
