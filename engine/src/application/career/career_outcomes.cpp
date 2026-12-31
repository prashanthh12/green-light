#include "career_outcomes.h"
#include "../../core/hash/fnv1a.h"
#include "../../persistence/career/sql_query.h"
#include "studio_operations.h"
#include "studio_rules.h"

#include <algorithm>
#include <map>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;

    namespace
    {
        bool fail(std::string* e, std::string msg)
        {
            if (e != nullptr) *e = std::move(msg);
            return false;
        }
        std::int64_t clampv(std::int64_t v, std::int64_t lo, std::int64_t hi) { return v < lo ? lo : (v > hi ? hi : v); }

        struct MarketResult
        {
            std::int64_t market_id = 0;
            std::string currency;
            std::int64_t admissions = 0;
            std::int64_t gross = 0;
            std::int64_t annual = 1;
        };
    }

    bool ensure_outcome_rules(SqliteConnection& conn, std::string* e)
    {
        const std::string config =
            "{\"reputation\":{\"verdict\":{\"blockbuster\":350,\"hit\":180,\"average\":40,\"flop\":-120,\"disaster\":-250},"
            "\"per_score_point\":3,\"floor\":500},\"popularity\":{\"per_score_point\":8,\"reach_full_bp\":500,\"reach_max\":300,"
            "\"role_weight_pct\":{\"lead_1\":100,\"lead_2\":80,\"director\":70,\"supporting\":50,\"writer\":30},\"reception_min_seen_pct\":25},"
            "\"headline_market\":\"producer_home_else_most_admissions\"}";
        Sql ins(conn, "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
        ins.i(kRuleOutcome).t("career_outcome").t(kOutcomeVersion).t("provisional").t(core::hash::to_hex64(core::hash::fnv1a64(config))).t(config);
        return ins.exec(e);
    }

    bool apply_release_outcome(SqliteConnection& conn, std::int64_t run_id, const std::string& verdict, std::int64_t today,
                               ReleaseOutcome& out, std::string* e)
    {
        out = ReleaseOutcome{};
        std::int64_t movie = 0, producer = 0, home = 0, released_at = 0;
        {
            Sql q(conn,
                "SELECT r.movie_id,r.producer_id,c.home_market_id,r.release_at FROM release_run r JOIN company c ON c.id=r.producer_id WHERE r.id=?;");
            q.i(run_id);
            if (!q.next()) return q.ok() ? fail(e, "Release run not found.") : q.fail_into(e);
            movie = q.col_i(0);
            producer = q.col_i(1);
            home = q.col_i(2);
            released_at = q.col_i(3);
        }
        {
            std::int64_t done = 0;
            Sql q(conn, "SELECT count(*) FROM film_result WHERE run_id=?;");
            q.i(run_id);
            if (!q.one(done, e)) return false;
            if (done > 0) return true;
        }

        // Public figures per market. Audience score is admissions-weighted word of mouth (0..100).
        std::vector<MarketResult> markets;
        std::int64_t total_admissions = 0, wom_weighted = 0, wom_weight = 0;
        {
            Sql q(conn,
                "SELECT rm.market_id,mk.currency_code,rm.admissions_total,rm.gross_total_minor,rm.wom,"
                "(SELECT s.population/1000*s.admissions_per_capita_milli FROM market_snapshot s WHERE s.market_id=rm.market_id ORDER BY s.at_minute DESC LIMIT 1) "
                "FROM release_market rm JOIN market mk ON mk.id=rm.market_id WHERE rm.run_id=? AND rm.status<>'cancelled' ORDER BY rm.market_id;");
            q.i(run_id);
            while (q.next())
            {
                MarketResult m;
                m.market_id = q.col_i(0);
                m.currency = q.col_t(1);
                m.admissions = q.col_i(2);
                m.gross = q.col_i(3);
                m.annual = std::max<std::int64_t>(1, q.col_i(5));
                total_admissions += m.admissions;
                if (!q.col_null(4))
                {
                    const std::int64_t w = std::max<std::int64_t>(1, m.admissions);
                    wom_weighted += q.col_i(4) * w;
                    wom_weight += w;
                }
                markets.push_back(std::move(m));
            }
            if (!q.ok()) return q.fail_into(e);
        }
        if (markets.empty()) return true; // withdrawn before any market played: nothing public to record
        out.audience_score = wom_weight > 0 ? clampv(wom_weighted / wom_weight / 100, 0, 100) : 0;
        const MarketResult* headline = &markets.front();
        for (const MarketResult& m : markets)
        {
            if (m.market_id == home)
            {
                headline = &m;
                break;
            }
            if (m.admissions > headline->admissions) headline = &m;
        }
        out.headline_market_id = headline->market_id;
        {
            Sql ins(conn,
                "INSERT INTO film_result(movie_id,run_id,market_id,released_at,completed_at,currency_code,gross_minor,admissions,audience_score,"
                "markets,total_admissions,rule_version_id) VALUES(?,?,?,?,?,?,?,?,?,?,?,?);");
            ins.i(movie).i(run_id).i(headline->market_id).i(released_at).i(std::max(today, released_at)).t(headline->currency).i(headline->gross)
                .i(headline->admissions).i(out.audience_score).i(static_cast<std::int64_t>(markets.size())).i(total_admissions).i(kRuleOutcome);
            if (!ins.exec(e)) return false;
        }

        std::int64_t scale = 1;
        if (!money_scale(conn, scale, e)) return false;
        const std::int64_t liked = reputation_points(out.audience_score, realistic(scale));

        // Producer reputation.
        {
            Sql q(conn, "SELECT reputation FROM company WHERE id=?;");
            q.i(producer);
            if (!q.one(out.reputation_before, e)) return false;
        }
        const std::int64_t delta = reputation_verdict_delta(verdict) + liked * kReputationPerScorePoint;
        out.reputation_delta = delta;
        // The floor stops declines; it never lifts a studio that already sits below it.
        out.reputation_after = clampv(out.reputation_before + delta, std::min(out.reputation_before, kReputationFloor), 10000);
        {
            Sql u(conn, "UPDATE company SET reputation=? WHERE id=?;");
            u.i(out.reputation_after).i(producer);
            if (!u.exec(e)) return false;
            Sql h(conn,
                "INSERT INTO reputation_history(company_id,at_minute,before_rating,after_rating,reason,run_id,rule_version_id) "
                "VALUES(?,?,?,?,'release_verdict',?,?);");
            h.i(producer).i(today).i(out.reputation_before).i(out.reputation_after).i(run_id).i(kRuleOutcome);
            if (!h.exec(e)) return false;
        }

        // Talent popularity in every market the film played.
        struct Credit
        {
            std::int64_t person;
            std::string name, role;
            std::int64_t billing, home;
        };
        std::vector<Credit> credits;
        {
            Sql q(conn,
                "SELECT mc.person_id,p.name,mc.role_kind,mc.billing_order,p.home_market_id FROM movie_credit mc JOIN person p ON p.id=mc.person_id "
                "WHERE mc.movie_id=? ORDER BY mc.role_kind,mc.billing_order,mc.person_id;");
            q.i(movie);
            while (q.next()) credits.push_back({q.col_i(0), q.col_t(1), q.col_t(2), q.col_i(3), q.col_i(4)});
            if (!q.ok()) return q.fail_into(e);
        }
        const std::int64_t reception = liked * kPopularityPerScorePoint;
        for (const MarketResult& m : markets)
        {
            // Reach: share of the market's yearly admissions. Reception counts in proportion to how widely
            // the film was seen there (at least a quarter: the trade press reports it anyway).
            const std::int64_t reach_bp = m.admissions * 10000 / m.annual;
            const std::int64_t reach = std::min(kPopularityReachMax, reach_bp * kPopularityReachMax / kReachFullBp);
            const std::int64_t seen_pct = clampv(reach_bp * 100 / kReachFullBp, kReceptionMinSeenPct, 100);
            for (const Credit& c : credits)
            {
                // Those who are never seen or heard become known where they work, not wherever a film plays.
                if ((c.role == "cinematographer" || c.role == "editor") && m.market_id != home && m.market_id != c.home) continue;
                std::int64_t before = 0;
                {
                    Sql q(conn, "SELECT rating FROM person_popularity WHERE person_id=? AND market_id=? ORDER BY at_minute DESC LIMIT 1;");
                    q.i(c.person).i(m.market_id);
                    if (q.next()) before = q.col_i(0);
                    if (!q.ok()) return q.fail_into(e);
                }
                const std::int64_t move = (reception * seen_pct / 100 + reach) * popularity_role_weight_pct(c.role, c.billing) / 100;
                const std::int64_t after = clampv(before + move, 0, 10000);
                if (after == before) continue;
                Sql ins(conn,
                    "INSERT INTO person_popularity(person_id,market_id,at_minute,rating) VALUES(?,?,?,?) "
                    "ON CONFLICT(person_id,market_id,at_minute) DO UPDATE SET rating=excluded.rating;");
                ins.i(c.person).i(m.market_id).i(today).i(after);
                if (!ins.exec(e)) return false;
                out.talent.push_back({c.person, c.name, c.role, m.market_id, before, after});
            }
        }
        std::stable_sort(out.talent.begin(), out.talent.end(), [&](const TalentMove& a, const TalentMove& b) {
            return (a.market_id == home) > (b.market_id == home);
        });
        return true;
    }
}
