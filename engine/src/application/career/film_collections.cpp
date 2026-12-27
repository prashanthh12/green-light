#include "film_collections.h"

#include "exchange_rates.h"
#include "film_facts.h"

#include "../../core/math/wide_arithmetic.h"
#include "../../persistence/career/sql_query.h"

#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace rights_detail;

    namespace
    {
        struct Home
        {
            std::int64_t market = 0;
            std::string currency;
        };

        /** The player's country: every total is kept in its money. */
        bool player_home(SqliteConnection& conn, Home& out, std::string* e)
        {
            Sql q(conn, "SELECT c.home_market_id,m.currency_code FROM career k JOIN company c ON c.id=k.player_company_id JOIN market m ON m.id=c.home_market_id WHERE k.id=1;");
            if (q.next())
            {
                out.market = q.col_i(0);
                out.currency = q.col_t(1);
            }
            return q.ok() ? true : q.fail_into(e);
        }

        struct Sold
        {
            std::int64_t market = 0, admissions = 0, gross = 0;
        };

        struct Total
        {
            std::int64_t countries = 0, admissions = 0, cents = 0, total = 0, home = 0;
        };

        /** Everything a film sold, country by country, in one kind of money. */
        bool add_up(const std::vector<Sold>& sold, const MoneyByMarket& money, const Home& home, std::int64_t studio_market, Total& out, std::string* e)
        {
            out = {};
            const auto own = money.find(home.market);
            if (own == money.end()) return fail(e, "The player's country has no money.");
            for (const Sold& s : sold)
            {
                if (s.gross <= 0 && s.admissions <= 0) continue;
                const auto there = money.find(s.market);
                if (there == money.end()) return fail(e, "A country without money.");
                const MarketMoney& m = there->second;
                std::int64_t at_home = 0, cents = 0;
                if (!quote_between(m, own->second).convert(s.gross, at_home) || !core::math::mul_div_floor(s.gross, 100 * kOneDollarMicro, m.per_dollar_micro * m.unit, cents))
                {
                    return fail(e, "A total collection is too large to count.");
                }
                ++out.countries;
                out.admissions += s.admissions;
                out.total += at_home;
                out.cents += cents;
                if (s.market == studio_market) out.home += at_home;
            }
            return true;
        }

        bool insert_total(SqliteConnection& conn, std::int64_t movie, std::optional<std::int64_t> run, const std::string& kind, std::int64_t at, const Total& t, const Home& home, std::string* e)
        {
            Sql ins(conn, "INSERT INTO run_collection(movie_id,run_id,kind,counted_at,countries,admissions,dollar_cents,total_minor,home_minor,currency_code) VALUES(?,?,?,?,?,?,?,?,?,?);");
            ins.i(movie).opt(run).t(kind).i(at).i(t.countries).i(t.admissions).i(t.cents).i(t.total).i(t.home).t(home.currency);
            return ins.exec(e);
        }

        bool count_run(SqliteConnection& conn, std::int64_t run_id, std::int64_t at, const MoneyByMarket& money, const Home& home, std::string* e)
        {
            std::int64_t movie = 0, studio_market = 0;
            std::string kind;
            {
                Sql q(conn,
                    "SELECT r.movie_id,r.kind,c.home_market_id FROM release_run r JOIN company c ON c.id=r.producer_id WHERE r.id=? AND NOT EXISTS(SELECT 1 FROM run_collection x WHERE x.run_id=r.id);");
                q.i(run_id);
                if (q.next())
                {
                    movie = q.col_i(0);
                    kind = q.col_t(1);
                    studio_market = q.col_i(2);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            if (movie == 0) return true;
            std::vector<Sold> sold;
            {
                Sql q(conn, "SELECT market_id,admissions_total,gross_total_minor FROM release_market WHERE run_id=? AND status IN('playing','ended') ORDER BY market_id;");
                q.i(run_id);
                while (q.next()) sold.push_back(Sold{q.col_i(0), q.col_i(1), q.col_i(2)});
                if (!q.ok()) return q.fail_into(e);
            }
            Total t;
            return add_up(sold, money, home, studio_market, t, e) && insert_total(conn, movie, run_id, kind, at, t, home, e);
        }

        /** The rates of another day; a career without rates compares the price of a ticket, as it does everywhere. */
        bool rates_of(SqliteConnection& conn, std::int64_t at, MoneyByMarket& money, std::string* e)
        {
            Sql q(conn, "SELECT m.id,(SELECT x.per_dollar_micro FROM exchange_rate x WHERE x.currency_code=m.currency_code AND x.at_minute<=? ORDER BY x.at_minute DESC LIMIT 1) FROM market m;");
            q.i(at);
            while (q.next())
            {
                const auto m = money.find(q.col_i(0));
                if (m != money.end() && !q.col_null(1)) m->second.per_dollar_micro = q.col_i(1);
            }
            return q.ok() ? true : q.fail_into(e);
        }
    }

    bool record_collection(SqliteConnection& conn, std::int64_t run_id, std::int64_t now, std::string* error_message)
    {
        Home home;
        MoneyByMarket money;
        return player_home(conn, home, error_message) && load_market_money(conn, money, error_message) && count_run(conn, run_id, now, money, home, error_message);
    }

    bool ensure_collections(SqliteConnection& conn, std::string* error_message)
    {
        Home home;
        MoneyByMarket today;
        if (!player_home(conn, home, error_message) || !load_market_money(conn, today, error_message)) return false;
        if (home.market == 0) return true;

        struct Old
        {
            std::int64_t movie = 0, studio_market = 0, at = 0;
            Sold sold;
        };
        std::vector<Old> history;
        {
            Sql q(conn,
                "SELECT h.movie_id,c.home_market_id,h.released_at,h.market_id,h.admissions,h.gross_minor FROM historical_release h JOIN movie mv ON mv.id=h.movie_id JOIN project p ON p.id=mv.project_id "
                "JOIN company c ON c.id=p.lead_company_id WHERE NOT EXISTS(SELECT 1 FROM run_collection x WHERE x.movie_id=h.movie_id AND x.run_id IS NULL) ORDER BY h.movie_id;");
            while (q.next()) history.push_back(Old{q.col_i(0), q.col_i(1), q.col_i(2), Sold{q.col_i(3), q.col_i(4), q.col_i(5)}});
            if (!q.ok()) return q.fail_into(error_message);
        }
        std::vector<std::pair<std::int64_t, std::int64_t>> runs;
        {
            Sql q(conn, "SELECT r.id,r.ended_at FROM release_run r WHERE r.status='completed' AND NOT EXISTS(SELECT 1 FROM run_collection x WHERE x.run_id=r.id) ORDER BY r.ended_at,r.id;");
            while (q.next()) runs.emplace_back(q.col_i(0), q.col_i(1));
            if (!q.ok()) return q.fail_into(error_message);
        }
        if (history.empty() && runs.empty()) return true;

        // The rates of the first day stand for every year before it.
        MoneyByMarket first = today;
        std::int64_t start = 0;
        {
            Sql q(conn, "SELECT COALESCE(min(at_minute),0) FROM exchange_rate;");
            if (!q.one(start, error_message) || !rates_of(conn, start, first, error_message)) return false;
        }
        if (!conn.execute("SAVEPOINT collections;")) return fail(error_message, conn.last_error());
        const auto work = [&]() -> bool
        {
            for (const Old& o : history)
            {
                Total t;
                if (!add_up({o.sold}, first, home, o.studio_market, t, error_message) || !insert_total(conn, o.movie, std::nullopt, "original", o.at, t, home, error_message)) return false;
            }
            MoneyByMarket then = first;
            std::int64_t day = -1;
            for (const auto& [run, ended] : runs)
            {
                if (ended != day && !rates_of(conn, ended, then, error_message)) return false;
                day = ended;
                if (!count_run(conn, run, ended, then, home, error_message)) return false;
            }
            return true;
        };
        if (!work())
        {
            conn.execute("ROLLBACK TO collections;");
            conn.execute("RELEASE collections;");
            return false;
        }
        return conn.execute("RELEASE collections;") || fail(error_message, conn.last_error());
    }
}
