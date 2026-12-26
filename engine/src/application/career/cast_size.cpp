#include "cast_size.h"

#include "film_facts.h"
#include "world_data_pack.h"

#include "../../core/hash/fnv1a.h"
#include "../../persistence/career/sql_query.h"

#include <algorithm>
#include <functional>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace rights_detail;
    using namespace studio_detail;

    const PartRange* part_range(const std::string& role_kind) noexcept
    {
        for (const PartRange& r : kPartRanges)
        {
            if (role_kind == r.role_kind) return &r;
        }
        return nullptr;
    }

    // =====================================================================
    // Fame
    // =====================================================================

    TeamFame fame_of(const std::vector<Face>& faces)
    {
        TeamFame out;
        const Face* first = nullptr;
        for (const Face& f : faces)
        {
            if (f.role_kind == "director" && (first == nullptr || f.billing < first->billing)) first = &f;
        }
        std::int64_t sum = 0, count = 0;
        std::vector<std::int64_t> more, supporting;
        for (const Face& f : faces)
        {
            const bool lead = f.role_kind == "lead_actor";
            if (&f == first || (lead && f.billing <= kMainLeads))
            {
                sum += f.fame;
                ++count;
            }
            else if (lead || f.role_kind == "director") more.push_back(f.fame);
            else if (f.role_kind == "supporting_actor") supporting.push_back(f.fame * kSupportingFamePct / 100);
        }
        std::sort(supporting.begin(), supporting.end(), std::greater<>());
        for (std::size_t i = kQuietSupporting; i < supporting.size(); ++i) more.push_back(supporting[i]);
        std::sort(more.begin(), more.end(), std::greater<>());
        for (std::size_t i = 0; i < more.size(); ++i) out.more += more[i] * kMoreStarsPct[std::min(i, kMoreStarsPct.size() - 1U)];
        out.more /= 100;
        out.anybody = count > 0;
        if (count > 0) out.main = sum / count;
        return out;
    }

    namespace
    {
        /** Reads person, role and billing; the fame of supporting actors is only looked up where it can count. */
        bool read_fame(SqliteConnection& conn, Sql& q, std::int64_t market_id, TeamFame& out, std::string* e)
        {
            std::vector<Face> faces;
            std::vector<std::int64_t> people;
            std::size_t supporting = 0;
            while (q.next())
            {
                people.push_back(q.col_i(0));
                faces.push_back(Face{q.col_t(1), q.col_i(2), 0});
                if (faces.back().role_kind == "supporting_actor") ++supporting;
            }
            if (!q.ok()) return q.fail_into(e);
            for (std::size_t i = 0; i < faces.size(); ++i)
            {
                if (faces[i].role_kind == "supporting_actor" && supporting <= kQuietSupporting) continue;
                if (!person_popularity(conn, people[i], market_id, faces[i].fame)) return fail(e, conn.last_error());
            }
            out = fame_of(faces);
            return true;
        }
    }

    bool project_fame(SqliteConnection& conn, std::int64_t project_id, std::int64_t market_id, TeamFame& out, std::string* error_message)
    {
        Sql q(conn,
            "SELECT k.person_id,r.role_kind,r.billing_order FROM talent_contract k JOIN project_role r ON r.id=k.project_role_id "
            "WHERE k.project_id=? AND k.status<>'terminated' AND r.role_kind IN('director','lead_actor','supporting_actor') ORDER BY r.role_kind,r.billing_order;");
        q.i(project_id);
        return read_fame(conn, q, market_id, out, error_message);
    }

    bool movie_fame(SqliteConnection& conn, std::int64_t movie_id, std::int64_t market_id, TeamFame& out, std::string* error_message)
    {
        Sql q(conn, "SELECT person_id,role_kind,billing_order FROM movie_credit WHERE movie_id=? AND role_kind IN('director','lead_actor','supporting_actor') ORDER BY role_kind,billing_order;");
        q.i(movie_id);
        return read_fame(conn, q, market_id, out, error_message);
    }

    // =====================================================================
    // Parts
    // =====================================================================

    bool count_parts(SqliteConnection& conn, std::int64_t project_id, const std::string& role_kind, std::int64_t& out, std::string* error_message)
    {
        Sql q(conn, "SELECT count(*) FROM project_role WHERE project_id=? AND role_kind=? AND dropped_at IS NULL;");
        q.i(project_id).t(role_kind);
        return q.one(out, error_message);
    }

    bool studio_detail::open_part(SqliteConnection& conn, std::int64_t project_id, const std::string& role_kind, std::int64_t billing, std::string* error_message)
    {
        const PartRange* range = part_range(role_kind);
        if (range == nullptr || billing < 1 || billing > range->most) return true;
        Sql ins(conn,
            "INSERT INTO project_role(project_id,role_kind,billing_order,required) VALUES(?,?,?,?) "
            "ON CONFLICT(project_id,role_kind,billing_order) DO UPDATE SET dropped_at=NULL WHERE dropped_at IS NOT NULL;");
        ins.i(project_id).t(role_kind).i(billing).i(billing <= range->least ? 1 : 0);
        return ins.exec(error_message);
    }

    namespace
    {
        /** A film this studio is still planning. */
        OpResult planned_film(StudioContext& ctx, std::int64_t actor, std::int64_t project_id)
        {
            std::string e;
            CompanyInfo c;
            ProjectInfo p;
            if (!load_company(ctx.conn(), actor, c, &e) || !load_project(ctx.conn(), project_id, p, &e)) return OpResult::error("failed", e);
            if (c.id == 0 || !c.is_studio || !c.active) return OpResult::error("not_owner", "Only an active studio can do this.");
            if (p.id == 0) return OpResult::error("not_found", "Project not found.");
            if (p.company_id != actor) return OpResult::error("not_owner", "This project belongs to another studio.");
            if (p.stage != "development") return OpResult::error("invalid_stage", "The parts of a film are settled once it has the green light.");
            return OpResult::success(project_id);
        }

        const char* words(const std::string& role_kind, bool many) noexcept
        {
            if (role_kind == "director") return many ? "directors" : "director";
            if (role_kind == "lead_actor") return many ? "leads" : "lead";
            return many ? "supporting parts" : "supporting part";
        }
    }

    OpResult op_add_part(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, const std::string& role_kind)
    {
        OpResult r = planned_film(ctx, actor, project_id);
        if (!r.ok) return r;
        const PartRange* range = part_range(role_kind);
        if (range == nullptr) return OpResult::error("invalid_command", "A film can only have more directors, leads or supporting parts.");
        SqliteConnection& conn = ctx.conn();
        std::string e;
        std::vector<std::int64_t> taken;
        {
            Sql q(conn, "SELECT billing_order FROM project_role WHERE project_id=? AND role_kind=? AND dropped_at IS NULL ORDER BY billing_order;");
            q.i(project_id).t(role_kind);
            while (q.next()) taken.push_back(q.col_i(0));
            if (!q.ok()) return OpResult::error("failed", q.error());
        }
        std::int64_t billing = 1;
        while (std::find(taken.begin(), taken.end(), billing) != taken.end()) ++billing;
        if (billing > range->most) return OpResult::error("invalid_command", "A film can have at most " + num(range->most) + " " + words(role_kind, true) + ".");
        if (!open_part(conn, project_id, role_kind, billing, &e)) return OpResult::error("failed", e);
        std::int64_t id = 0;
        Sql q(conn, "SELECT id FROM project_role WHERE project_id=? AND role_kind=? AND billing_order=?;");
        q.i(project_id).t(role_kind).i(billing);
        if (!q.one(id, &e)) return OpResult::error("failed", e);
        return OpResult::success(id, "{\"role_id\":" + num(id) + ",\"billing_order\":" + num(billing) + "}");
    }

    OpResult op_drop_part(StudioContext& ctx, std::int64_t actor, std::int64_t role_id)
    {
        SqliteConnection& conn = ctx.conn();
        std::int64_t project_id = 0, billing = 0, signed_for = 0, asked = 0;
        std::string kind, e;
        {
            Sql q(conn,
                "SELECT r.project_id,r.role_kind,r.billing_order,EXISTS(SELECT 1 FROM talent_contract k WHERE k.project_role_id=r.id AND k.status<>'terminated'),"
                "EXISTS(SELECT 1 FROM talent_offer o WHERE o.project_role_id=r.id AND o.status='pending') FROM project_role r WHERE r.id=? AND r.dropped_at IS NULL;");
            q.i(role_id);
            if (q.next())
            {
                project_id = q.col_i(0);
                kind = q.col_t(1);
                billing = q.col_i(2);
                signed_for = q.col_i(3);
                asked = q.col_i(4);
            }
            if (!q.ok()) return OpResult::error("failed", q.error());
        }
        if (project_id == 0) return OpResult::error("not_found", "This part does not exist.");
        OpResult r = planned_film(ctx, actor, project_id);
        if (!r.ok) return r;
        const PartRange* range = part_range(kind);
        if (range == nullptr) return OpResult::error("invalid_command", "This job stays open. Without anybody, your studio's own people do it.");
        if (billing <= range->least) return OpResult::error("invalid_command", std::string("A film needs its first ") + words(kind, false) + ".");
        if (signed_for != 0) return OpResult::error("invalid_stage", "Somebody has signed for this part.");
        if (asked != 0) return OpResult::error("invalid_stage", "Withdraw the offer for this part first.");
        // Offers and auditions of before belong to the part, so it is kept and no longer counts.
        Sql gone(conn, "UPDATE project_role SET dropped_at=? WHERE id=?;");
        gone.i(ctx.now()).i(role_id);
        Sql character(conn, "DELETE FROM project_character WHERE project_role_id=?;");
        character.i(role_id);
        if (!gone.exec(&e) || !character.exec(&e)) return OpResult::error("failed", e);
        return OpResult::success(role_id);
    }

    // =====================================================================
    // Rival studios
    // =====================================================================

    bool choose_rival_cast(StudioContext& ctx, std::int64_t project_id, BudgetTier tier, std::string* error_message)
    {
        SqliteConnection& conn = ctx.conn();
        const std::size_t size = static_cast<std::size_t>(tier_index(tier));
        const bool two_directors = uniform_i64(ctx.rng(), 0, 99) < kRivalSecondDirectorPct;
        std::int64_t roll = uniform_i64(ctx.rng(), 0, 99), leads = 1;
        for (const std::int64_t pct : kRivalLeadsPct[size])
        {
            if (roll < pct || leads == 4) break;
            roll -= pct;
            ++leads;
        }
        const std::int64_t supporting = uniform_i64(ctx.rng(), kRivalSupporting[size][0], kRivalSupporting[size][1]);
        const std::array<std::int64_t, 3> wanted{two_directors ? 2 : 1, leads, supporting};
        for (std::size_t i = 0; i < kPartRanges.size(); ++i)
        {
            const PartRange& range = kPartRanges[i];
            for (std::int64_t billing = range.usual + 1; billing <= wanted[i]; ++billing)
            {
                if (!open_part(conn, project_id, range.role_kind, billing, error_message)) return false;
            }
            Sql gone(conn, "UPDATE project_role SET dropped_at=? WHERE project_id=? AND role_kind=? AND billing_order>? AND dropped_at IS NULL;");
            gone.i(ctx.now()).i(project_id).t(range.role_kind).i(wanted[i]);
            if (!gone.exec(error_message)) return false;
        }
        return true;
    }

    // =====================================================================
    // Upgrade
    // =====================================================================

    bool ensure_cast_size(SqliteConnection& conn, std::string* error_message)
    {
        std::string parts, stars, leads, supporting;
        for (const PartRange& r : kPartRanges) parts += (parts.empty() ? "\"" : ",\"") + std::string(r.role_kind) + "\":[" + num(r.least) + "," + num(r.usual) + "," + num(r.most) + "]";
        for (const std::int64_t pct : kMoreStarsPct) stars += (stars.empty() ? "" : ",") + num(pct);
        for (const auto& l : kRivalLeadsPct) leads += (leads.empty() ? "[" : ",[") + num(l[0]) + "," + num(l[1]) + "," + num(l[2]) + "," + num(l[3]) + "]";
        for (const auto& s : kRivalSupporting) supporting += (supporting.empty() ? "[" : ",[") + num(s[0]) + "," + num(s[1]) + "]";
        const std::string config = "{\"parts\":{" + parts + "},\"fame\":{\"main\":\"average of the first director and the first " + num(kMainLeads) + " leads\",\"more_pct\":[" + stars + "],\"supporting_pct\":" + num(kSupportingFamePct) +
                                   ",\"quiet_supporting\":" + num(static_cast<std::int64_t>(kQuietSupporting)) + "},\"rivals\":{\"leads_pct\":[" + leads + "],\"supporting\":[" + supporting + "],\"second_director_pct\":" +
                                   num(kRivalSecondDirectorPct) + "}}";
        Sql ins(conn, "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
        ins.i(kRuleCastSize).t("cast_size").t(kCastSizeVersion).t("provisional").t(core::hash::to_hex64(core::hash::fnv1a64(config))).t(config);
        return ins.exec(error_message);
    }
}
