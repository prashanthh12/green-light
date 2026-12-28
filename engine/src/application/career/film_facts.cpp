#include "film_facts.h"

#include "publicity.h"

#include "streaming_rights.h"
#include "studio_operations.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/math/wide_arithmetic.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <utility>

namespace greenlight::application::career::rights_detail
{
    namespace pc = persistence::career;
    namespace cal = core::calendar;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;

    namespace
    {
        constexpr std::size_t kFundsPrefix = sizeof("insufficient_funds: ") - 1U;
    }

    bool fail(std::string* error_message, std::string msg)
    {
        if (error_message != nullptr) *error_message = std::move(msg);
        return false;
    }

    OpResult from_error(const std::string& why)
    {
        if (pc::is_insufficient_funds(why)) return OpResult::error("insufficient_funds", why.substr(kFundsPrefix));
        return OpResult::error("failed", why);
    }

    std::string num(std::int64_t v) { return std::to_string(v); }
    std::int64_t clampv(std::int64_t v, std::int64_t lo, std::int64_t hi) { return v < lo ? lo : (v > hi ? hi : v); }

    std::int64_t scaled(std::int64_t a, std::int64_t b, std::int64_t c)
    {
        std::int64_t out = 0;
        return core::math::mul_div_floor(a, b, c, out) ? out : 0;
    }

    std::string date_text(std::int64_t minute) { return cal::format_date(cal::date_from_minute(minute)); }

    std::string grouped(std::int64_t v)
    {
        std::string s = num(v);
        for (int pos = static_cast<int>(s.size()) - 3; pos > (v < 0 ? 1 : 0); pos -= 3) s.insert(static_cast<std::size_t>(pos), ",");
        return s;
    }

    std::int64_t unit_of(SqliteConnection& conn, const std::string& currency)
    {
        std::int64_t scale = 2;
        Sql q(conn, "SELECT minor_scale FROM currency WHERE code=?;");
        q.t(currency);
        if (q.next()) scale = q.col_i(0);
        std::int64_t unit = 1;
        for (std::int64_t i = 0; i < scale; ++i) unit *= 10;
        return unit;
    }

    std::string money(SqliteConnection& conn, std::int64_t minor, const std::string& currency)
    {
        return currency + " " + grouped(minor / unit_of(conn, currency));
    }

    std::int64_t round_price(std::int64_t minor, std::int64_t unit)
    {
        const std::int64_t major = minor / unit;
        if (major < 1) return std::max<std::int64_t>(1, minor);
        std::int64_t step = 1;
        while (major / step >= 1000) step *= 10;
        return major / step * step * unit;
    }

    std::string joined(const std::vector<std::string>& names)
    {
        std::string s;
        for (std::size_t i = 0; i < names.size(); ++i)
        {
            if (i > 0) s += i + 1 == names.size() ? " and " : ", ";
            s += names[i];
        }
        return s;
    }

    std::int64_t payload_revision(const std::string& json)
    {
        const std::size_t at = json.find("\"revision\":");
        return at == std::string::npos ? -1 : std::strtoll(json.c_str() + at + 11, nullptr, 10);
    }

    bool event_pending(SqliteConnection& conn, const char* kind, bool& out, std::string* e)
    {
        std::int64_t n = 0;
        Sql q(conn, "SELECT EXISTS(SELECT 1 FROM scheduled_event WHERE kind=? AND state='pending');");
        q.t(kind);
        if (!q.one(n, e)) return false;
        out = n > 0;
        return true;
    }

    bool load_markets(SqliteConnection& conn, std::map<std::int64_t, MarketFacts>& out, std::string* e)
    {
        PriceMemory* memory = PriceMemory::of(conn);
        if (memory != nullptr && memory->facts != nullptr)
        {
            out = *memory->facts;
            return true;
        }
        out.clear();
        Sql q(conn,
            "SELECT m.id,m.name,m.language_code,l.name,s.population,m.code FROM market m JOIN language l ON l.code=m.language_code "
            "JOIN market_snapshot s ON s.market_id=m.id AND s.at_minute=(SELECT max(y.at_minute) FROM market_snapshot y WHERE y.market_id=m.id) "
            "ORDER BY m.id;");
        while (q.next()) out[q.col_i(0)] = MarketFacts{q.col_t(1), q.col_t(2), q.col_t(3), q.col_i(4), MarketMoney{}, 1, q.col_t(5)};
        if (!q.ok()) return q.fail_into(e);
        MoneyByMarket money;
        if (!load_market_money(conn, money, e)) return false;
        std::int64_t scale = 1;
        if (!money_scale(conn, scale, e)) return false;
        for (auto& [id, facts] : out)
        {
            facts.money = money[id];
            facts.money_scale = scale;
        }
        if (memory != nullptr) memory->facts = std::make_shared<const std::map<std::int64_t, MarketFacts>>(out);
        return true;
    }

    std::int64_t money_scale_of(const std::map<std::int64_t, MarketFacts>& markets) { return markets.empty() ? 1 : markets.begin()->second.money_scale; }

    std::int64_t counted_in(const std::map<std::int64_t, MarketFacts>& markets, std::int64_t tickets, std::int64_t market, std::int64_t base)
    {
        const auto a = markets.find(market), b = markets.find(base);
        return a == markets.end() || b == markets.end() ? 0 : tickets_counted_in(tickets, a->second.money, b->second.money);
    }

    std::int64_t paid_in(const std::map<std::int64_t, MarketFacts>& markets, std::int64_t tickets, std::int64_t market, std::int64_t paid)
    {
        const auto a = markets.find(market), b = markets.find(paid);
        return a == markets.end() || b == markets.end() ? 0 : tickets_paid_in(tickets, a->second.money, b->second.money);
    }

    bool load_film(SqliteConnection& conn, std::int64_t movie_id, std::int64_t now, std::optional<Film>& out, std::string* e)
    {
        out.reset();
        Film f;
        {
            Sql q(conn,
                "SELECT mv.id,mv.project_id,p.lead_company_id,mv.title,mv.genre_code,mv.language_code,l.name,p.stage,mv.created_at,co.home_market_id,COALESCE(mv.second_genre_code,'') "
                "FROM movie mv JOIN project p ON p.id=mv.project_id JOIN company co ON co.id=p.lead_company_id JOIN language l ON l.code=mv.language_code WHERE mv.id=?;");
            q.i(movie_id);
            if (!q.next()) return q.ok() ? true : q.fail_into(e);
            f.movie_id = q.col_i(0);
            f.project_id = q.col_i(1);
            f.owner_id = q.col_i(2);
            f.title = q.col_t(3);
            f.genre = q.col_t(4);
            f.language = q.col_t(5);
            f.language_name = q.col_t(6);
            f.stage = q.col_t(7);
            f.created_at = q.col_i(8);
            f.owner_market = q.col_i(9);
            f.second_genre = q.col_t(10);
        }
        auto public_from = [&](std::int64_t at)
        {
            if (!f.first_public.has_value() || at < *f.first_public) f.first_public = at;
            if (at <= now) f.seen = true;
        };
        {
            Sql q(conn,
                "SELECT f.standing,(SELECT count(*) FROM franchise_film x JOIN movie m ON m.project_id=x.project_id WHERE x.franchise_id=f.id AND EXISTS(SELECT 1 FROM public_release h WHERE h.movie_id=m.id)) "
                "FROM franchise_film ff JOIN franchise f ON f.id=ff.franchise_id WHERE ff.project_id=?;");
            q.i(f.project_id);
            if (q.next())
            {
                f.franchise_standing = q.col_opt(0);
                f.franchise_films = q.col_i(1);
            }
            if (!q.ok()) return q.fail_into(e);
        }
        {
            Sql q(conn, "SELECT EXISTS(SELECT 1 FROM project_role WHERE project_id=? AND role_kind='composer');");
            q.i(f.project_id);
            std::int64_t counts = 0;
            if (!q.one(counts, e)) return false;
            f.music_counts = counts != 0;
        }
        {
            Sql q(conn,
                "SELECT r.market_id,r.rating FROM movie_credit c CROSS JOIN market m CROSS JOIN person_popularity r ON r.person_id=c.person_id AND r.market_id=m.id "
                "AND r.at_minute=(SELECT max(x.at_minute) FROM person_popularity x WHERE x.person_id=c.person_id AND x.market_id=m.id) "
                "WHERE c.movie_id=? AND c.role_kind='composer' ORDER BY r.market_id,r.at_minute;"); // the latest only: a career has a hundred years of them
            q.i(movie_id);
            while (q.next()) f.composer[q.col_i(0)] = q.col_i(1);
            if (!q.ok()) return q.fail_into(e);
        }
        if (!songs_value_bp(conn, f.project_id, f.songs_bp, e)) return false;
        std::int64_t scored = 0, score_sum = 0;
        {
            Sql q(conn,
                "SELECT rm.market_id,r.release_at,rm.admissions_total,rm.wom,r.status,r.kind='original' FROM release_market rm JOIN release_run r ON r.id=rm.run_id "
                "WHERE r.movie_id=? AND rm.status<>'cancelled' ORDER BY r.id,rm.market_id;");
            q.i(movie_id);
            while (q.next())
            {
                const std::int64_t market = q.col_i(0);
                public_from(q.col_i(1));
                f.openings[market] = std::max(f.openings[market], q.col_i(1));
                f.admissions[market] += q.col_i(2);
                if (!q.col_null(3) && q.col_i(2) > 0 && q.col_i(5) != 0) // a return does not judge the film again (T6.5)
                {
                    scored += q.col_i(2);
                    score_sum += q.col_i(2) * q.col_i(3) / 100;
                }
                if (q.col_t(4) != "completed") f.run_planned = true;
            }
            if (!q.ok()) return q.fail_into(e);
        }
        if (scored > 0)
        {
            f.judged = true;
            f.audience = clampv(score_sum * 100 / scored, 0, 10'000);
        }
        {
            Sql q(conn, "SELECT market_id,released_at,admissions,audience_score FROM historical_release WHERE movie_id=?;");
            q.i(movie_id);
            if (q.next())
            {
                public_from(q.col_i(1));
                f.openings[q.col_i(0)] = std::max(f.openings[q.col_i(0)], q.col_i(1));
                f.admissions[q.col_i(0)] += q.col_i(2);
                f.audience = q.col_i(3) * 100;
                f.judged = true;
            }
            if (!q.ok()) return q.fail_into(e);
        }
        {
            // A film the public first met on a platform is judged by how many viewers finished it.
            Sql q(conn,
                "SELECT min(g.starts_at),COALESCE(sum(t.completions),0),COALESCE(sum(t.views),0) FROM rights_grant g "
                "LEFT JOIN streaming_title t ON t.grant_id=g.id WHERE g.movie_id=? AND g.state IN('streaming','expired');");
            q.i(movie_id);
            if (q.next() && !q.col_null(0))
            {
                public_from(q.col_i(0));
                if (!f.judged && q.col_i(2) > 0)
                {
                    const std::int64_t completion = scaled(q.col_i(1), 10'000, q.col_i(2));
                    f.audience = clampv((completion - completion_for(0)) * 100 / 55, 0, 10'000);
                    f.judged = true;
                }
            }
            if (!q.ok()) return q.fail_into(e);
        }
        {
            Sql q(conn,
                "SELECT a.market_id,a.awareness FROM market m JOIN audience_snapshot a ON a.id="
                "(SELECT max(x.id) FROM audience_snapshot x WHERE x.project_id=? AND x.market_id=m.id);");
            q.i(f.project_id);
            while (q.next()) f.awareness[q.col_i(0)] = q.col_i(1);
            if (!q.ok()) return q.fail_into(e);
        }
        out = std::move(f);
        return true;
    }

    std::int64_t known_from_admissions(std::int64_t admissions, std::int64_t population, std::int64_t money_scale)
    {
        // What counts is people per million. Before ADR 0019 even a hit sold tickets to well under 1% of a market.
        const std::int64_t seen_ppm = scaled(admissions, 1'000'000, std::max<std::int64_t>(1, population));
        return kUnknownFilmBp + 8'000 * seen_ppm / (seen_ppm + (money_scale > 1 ? kHalfKnownPpm : 3'000));
    }

    std::int64_t known_in(const Film& f, const std::map<std::int64_t, MarketFacts>& markets, std::int64_t market_id)
    {
        std::int64_t here = kUnknownFilmBp, best = 0;
        for (const auto& [m, admissions] : f.admissions)
        {
            const auto it = markets.find(m);
            if (admissions <= 0 || it == markets.end()) continue;
            const std::int64_t k = known_from_admissions(admissions, it->second.population, it->second.money_scale);
            if (m == market_id) here = std::max(here, k);
            best = std::max(best, k);
        }
        here = std::max(here, best * 45 / 100);
        const auto aw = f.awareness.find(market_id);
        if (aw != f.awareness.end()) here = std::max(here, aw->second);
        return clampv(here, 0, 10'000);
    }

    std::int64_t appeal_from(std::int64_t audience, std::int64_t star, std::int64_t genre)
    {
        return clampv((audience * 45 + star * 20 + genre * 35) / 100, 0, 10'000);
    }
}
