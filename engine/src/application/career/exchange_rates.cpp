#include "exchange_rates.h"

#include "career_world_builder.h"
#include "studio_operations.h"
#include "world_data_pack.h"

#include "../../core/math/wide_arithmetic.h"
#include "../../persistence/career/sql_query.h"

#include <algorithm>
#include <cstdio>
#include <numeric>
#include <utility>
#include <vector>

namespace greenlight::application::career
{
    using persistence::career::Sql;
    using persistence::sqlite::SqliteConnection;

    namespace
    {
        constexpr std::int64_t kMonthsBp = 120'000; // a month's share of a yearly rate in basis points

        bool fail(std::string* error_message, std::string msg)
        {
            if (error_message != nullptr) *error_message = std::move(msg);
            return false;
        }

        const MarketMoney* find_currency(const MoneyByMarket& all, const std::string& currency)
        {
            for (const auto& entry : all) if (entry.second.currency == currency) return &entry.second;
            return nullptr;
        }

        /** Both sides of a pair of currencies. */
        bool load_pair(SqliteConnection& conn, const std::string& a, const std::string& b, MarketMoney& first, MarketMoney& second, std::string* e)
        {
            MoneyByMarket all;
            if (!load_market_money(conn, all, e)) return false;
            const MarketMoney* x = find_currency(all, a);
            const MarketMoney* y = find_currency(all, b);
            if (x == nullptr || y == nullptr) return fail(e, "No exchange rate between " + a + " and " + b + ".");
            first = *x;
            second = *y;
            return true;
        }

        thread_local PriceMemory* held_memory = nullptr;
    }

    PriceMemory::PriceMemory(const SqliteConnection& conn) noexcept : conn_(&conn), before_(held_memory) { held_memory = this; }

    PriceMemory::~PriceMemory() noexcept { held_memory = before_; }

    PriceMemory* PriceMemory::of(const SqliteConnection& conn) noexcept
    {
        return held_memory != nullptr && held_memory->conn_ == &conn ? held_memory : nullptr;
    }

    void PriceMemory::forget(const SqliteConnection& conn) noexcept
    {
        if (PriceMemory* memory = of(conn); memory != nullptr)
        {
            memory->money.reset();
            memory->facts.reset();
        }
    }

    std::int64_t MarketMoney::ticket_value() const
    {
        std::int64_t out = 0;
        if (!core::math::mul_div_floor(ticket_minor * kOneDollarMicro, kOneDollarMicro, per_dollar_micro * unit, out)) return 1;
        return std::max<std::int64_t>(1, out);
    }

    bool load_market_money(SqliteConnection& conn, MoneyByMarket& out, std::string* e)
    {
        PriceMemory* memory = PriceMemory::of(conn);
        if (memory != nullptr && memory->money != nullptr)
        {
            out = *memory->money;
            return true;
        }
        out.clear();
        bool rated = true;
        Sql q(conn,
            "SELECT m.id,m.currency_code,c.minor_scale,s.avg_ticket_price_minor,"
            "(SELECT x.per_dollar_micro FROM exchange_rate x WHERE x.currency_code=m.currency_code ORDER BY x.at_minute DESC LIMIT 1),s.population/1000*s.admissions_per_capita_milli "
            "FROM market m JOIN currency c ON c.code=m.currency_code "
            "JOIN market_snapshot s ON s.market_id=m.id AND s.at_minute=(SELECT max(y.at_minute) FROM market_snapshot y WHERE y.market_id=m.id) ORDER BY m.id;");
        while (q.next())
        {
            MarketMoney m;
            m.currency = q.col_t(1);
            m.unit = 1;
            for (std::int64_t i = 0; i < q.col_i(2); ++i) m.unit *= 10;
            m.ticket_minor = std::max<std::int64_t>(1, q.col_i(3));
            if (q.col_null(4)) rated = false;
            else m.per_dollar_micro = q.col_i(4);
            m.yearly_tickets = q.col_i(5);
            out[q.col_i(0)] = std::move(m);
        }
        if (!q.ok()) return q.fail_into(e);
        if (!rated) // an older career: a ticket buys a ticket
        {
            for (auto& entry : out) entry.second.per_dollar_micro = entry.second.ticket_minor * (kOneDollarMicro / entry.second.unit);
        }
        if (memory != nullptr) memory->money = std::make_shared<const MoneyByMarket>(out);
        return true;
    }

    bool rates_of_day(SqliteConnection& conn, std::int64_t at, MoneyByMarket& money, std::string* e)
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

    bool ExchangeQuote::convert(std::int64_t amount, std::int64_t& out) const
    {
        if (numerator == denominator)
        {
            out = amount;
            return true;
        }
        return core::math::mul_div_floor(amount, numerator, denominator, out);
    }

    std::int64_t ExchangeQuote::operator()(std::int64_t amount) const
    {
        std::int64_t out = 0;
        return convert(amount, out) ? out : 0;
    }

    ExchangeQuote quote_between(const MarketMoney& from, const MarketMoney& to)
    {
        ExchangeQuote q;
        if (from.currency == to.currency) return q;
        q.numerator = to.per_dollar_micro * to.unit;
        q.denominator = from.per_dollar_micro * from.unit;
        const std::int64_t common = std::gcd(q.numerator, q.denominator);
        q.numerator /= common;
        q.denominator /= common;
        return q;
    }

    bool exchange_quote(SqliteConnection& conn, const std::string& from, const std::string& to, ExchangeQuote& out, std::string* e)
    {
        out = ExchangeQuote{};
        if (from == to) return true;
        MarketMoney a, b;
        if (!load_pair(conn, from, to, a, b, e)) return false;
        out = quote_between(a, b);
        return true;
    }

    std::string exchange_text(const MarketMoney& a, const MarketMoney& b)
    {
        const bool turned = a.per_dollar_micro > b.per_dollar_micro;
        const MarketMoney& strong = turned ? b : a;
        const MarketMoney& weak = turned ? a : b;
        std::int64_t rate = 0; // in ten-thousandths, rounded to the nearest
        if (!core::math::mul_div_floor(weak.per_dollar_micro, 20'000, strong.per_dollar_micro, rate)) return "";
        rate = (rate + 1) / 2;
        char text[96] = {};
        if (rate >= 20'000) // two decimals are enough from 2 up
        {
            rate = (rate + 50) / 100;
            std::snprintf(text, sizeof(text), "1 %s = %lld.%02lld %s", strong.currency.c_str(), static_cast<long long>(rate / 100), static_cast<long long>(rate % 100),
                          weak.currency.c_str());
        }
        else
        {
            std::snprintf(text, sizeof(text), "1 %s = %lld.%04lld %s", strong.currency.c_str(), static_cast<long long>(rate / 10'000),
                          static_cast<long long>(rate % 10'000), weak.currency.c_str());
        }
        return text;
    }

    bool exchange_text(SqliteConnection& conn, const std::string& a, const std::string& b, std::string& out, std::string* e)
    {
        MarketMoney x, y;
        if (!load_pair(conn, a, b, x, y, e)) return false;
        out = exchange_text(x, y);
        return true;
    }

    std::int64_t tickets_counted_in(std::int64_t tickets, const MarketMoney& sold_in, const MarketMoney& counted_in)
    {
        std::int64_t out = 0;
        return core::math::mul_div_floor(tickets, sold_in.ticket_value(), counted_in.ticket_value(), out) ? out : 0;
    }

    std::int64_t tickets_paid_in(std::int64_t tickets, const MarketMoney& sold_in, const MarketMoney& paid_in)
    {
        return quote_between(sold_in, paid_in)(tickets * sold_in.ticket_minor);
    }

    bool tickets_worth_in(SqliteConnection& conn, std::int64_t company_id, std::int64_t market_id, std::int64_t tickets, std::int64_t& out_minor, std::string* e)
    {
        if (market_id == 0) return tickets_worth(conn, company_id, tickets, out_minor, e);
        std::int64_t home = 0;
        {
            Sql q(conn, "SELECT home_market_id FROM company WHERE id=?;");
            q.i(company_id);
            if (!q.one(home, e)) return false;
        }
        if (home == market_id) return tickets_worth(conn, company_id, tickets, out_minor, e);
        MoneyByMarket all;
        if (!load_market_money(conn, all, e)) return false;
        if (all.count(home) == 0U || all.count(market_id) == 0U) return fail(e, "This market has no prices.");
        out_minor = tickets_paid_in(tickets, all.at(market_id), all.at(home));
        return true;
    }

    bool cost_worth_in(SqliteConnection& conn, std::int64_t company_id, std::int64_t market_id, std::int64_t tickets, std::int64_t& out_minor, std::string* e)
    {
        std::int64_t scale = 1;
        return money_scale(conn, scale, e) && tickets_worth_in(conn, company_id, market_id, tickets * scale, out_minor, e);
    }

    std::int64_t rate_at_year(std::int64_t per_dollar_micro, std::int64_t inflation_bp, std::int32_t year)
    {
        constexpr std::int64_t kLevel = 100'000'000'000;
        std::int64_t dollar_inflation = 0;
        for (const MarketTemplate& t : curated_market_templates()) if (std::string(t.currency_code) == "USD") dollar_inflation = t.inflation_bp;
        std::int64_t out = 0;
        if (!core::math::mul_div_floor(per_dollar_micro, ticket_price_at_year(kLevel, inflation_bp, year), ticket_price_at_year(kLevel, dollar_inflation, year), out)) return 1;
        return std::max<std::int64_t>(1, out);
    }

    bool review_exchange_rates(SqliteConnection& conn, std::int64_t at, std::string* e)
    {
        struct Row
        {
            std::string currency;
            std::int64_t rate, inflation, countries = 1; // the inflation of all its countries together
        };
        std::vector<Row> rows;
        std::int64_t dollar_inflation = 0;
        {
            Sql q(conn,
                "SELECT m.currency_code,(SELECT x.per_dollar_micro FROM exchange_rate x WHERE x.currency_code=m.currency_code ORDER BY x.at_minute DESC LIMIT 1),s.inflation_bp "
                "FROM market m JOIN market_snapshot s ON s.market_id=m.id AND s.at_minute=? ORDER BY m.id;");
            q.i(at);
            while (q.next())
            {
                if (q.col_null(1)) return true; // a career without rates
                const std::string currency = q.col_t(0);
                const auto known = std::find_if(rows.begin(), rows.end(), [&](const Row& r) { return r.currency == currency; });
                if (known != rows.end())
                {
                    known->inflation += q.col_i(2);
                    ++known->countries;
                    continue;
                }
                rows.push_back(Row{currency, q.col_i(1), q.col_i(2)});
                if (currency == "USD") dollar_inflation = rows.back().inflation;
            }
            if (!q.ok()) return q.fail_into(e);
        }
        for (const Row& r : rows)
        {
            const std::int64_t base = kMonthsBp + dollar_inflation;
            std::int64_t next = 0;
            if (!core::math::mul_div_floor(r.rate, kMonthsBp + r.inflation / r.countries, base, next)) return fail(e, "The exchange rate overflows.");
            Sql ins(conn, "INSERT INTO exchange_rate(currency_code,at_minute,per_dollar_micro) VALUES(?,?,?);");
            ins.t(r.currency).i(at).i(std::max<std::int64_t>(1, next));
            if (!ins.exec(e)) return false;
        }
        PriceMemory::forget(conn);
        return true;
    }
}
