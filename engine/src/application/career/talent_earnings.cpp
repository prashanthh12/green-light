#include "talent_earnings.h"

#include "exchange_rates.h"
#include "film_facts.h"

#include "../../core/hash/fnv1a.h"
#include "../../core/math/wide_arithmetic.h"
#include "../../persistence/career/sql_query.h"

#include <map>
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
        struct Pay
        {
            const char* role;
            std::int64_t first_bp, others_bp;
        };
        constexpr std::array<Pay, 7> kEarlierPay{{{"director", 250, 250}, {"lead_actor", 200, 120}, {"writer", 75, 75}, {"supporting_actor", 40, 40}, {"composer", 40, 40}, {"cinematographer", 30, 30}, {"editor", 20, 20}}};
        constexpr std::array<std::int64_t, 3> kStepDollars{1'000'000, 5'000'000, 20'000'000};

        /** The money every total is kept in; empty while a career has no player yet. */
        bool own_money(SqliteConnection& conn, std::string& currency, std::string* e)
        {
            Sql q(conn, "SELECT m.currency_code FROM career k JOIN company c ON c.id=k.player_company_id JOIN market m ON m.id=c.home_market_id WHERE k.id=1;");
            if (q.next()) currency = q.col_t(0);
            return q.ok() ? true : q.fail_into(e);
        }

        std::map<std::string, MarketMoney> by_currency(const MoneyByMarket& money)
        {
            std::map<std::string, MarketMoney> out;
            for (const auto& entry : money) out.emplace(entry.second.currency, entry.second);
            return out;
        }

        struct Paid
        {
            std::int64_t person = 0, amount = 0, at = 0;
            std::string currency;
        };

        /** Everything that was paid to people so far, each payment at the rates of its day. */
        bool count_payments(SqliteConnection& conn, const std::string& home, std::map<std::int64_t, std::pair<std::int64_t, std::int64_t>>& sums, std::string* e)
        {
            std::vector<Paid> all;
            {
                Sql q(conn,
                    "SELECT k.person_id,o.amount_minor,o.settled_at AS at,o.currency_code FROM payment_obligation o JOIN talent_contract k ON k.id=o.contract_id WHERE o.status='paid' "
                    "UNION ALL SELECT s.person_id,s.paid_minor,s.first_paid_at,s.currency_code FROM film_share s WHERE s.paid_minor>0 AND s.first_paid_at IS NOT NULL ORDER BY at;");
                while (q.next()) all.push_back(Paid{q.col_i(0), q.col_i(1), q.col_i(2), q.col_t(3)});
                if (!q.ok()) return q.fail_into(e);
            }
            if (all.empty()) return true;
            MoneyByMarket money;
            if (!load_market_money(conn, money, e)) return false;
            std::map<std::string, MarketMoney> then;
            std::int64_t day = -1;
            for (const Paid& p : all)
            {
                std::int64_t worth = p.amount;
                if (p.currency != home)
                {
                    if (p.at != day)
                    {
                        if (!rates_of_day(conn, p.at, money, e)) return false;
                        then = by_currency(money);
                        day = p.at;
                    }
                    const auto from = then.find(p.currency), to = then.find(home);
                    if (from == then.end() || to == then.end() || !quote_between(from->second, to->second).convert(p.amount, worth)) return fail(e, "What people earned cannot be counted.");
                }
                sums[p.person].second += worth;
            }
            return true;
        }
    }

    std::int64_t earlier_pay_bp(const std::string& role_kind, std::int64_t billing) noexcept
    {
        for (const Pay& p : kEarlierPay)
        {
            if (role_kind == p.role) return billing <= 1 ? p.first_bp : p.others_bp;
        }
        return 0;
    }

    bool note_earning(SqliteConnection& conn, std::int64_t contract_id, std::int64_t amount_minor, const std::string& currency, std::string* e)
    {
        if (amount_minor <= 0) return true;
        std::string home;
        if (!own_money(conn, home, e)) return false;
        if (home.empty()) return true;
        std::int64_t worth = amount_minor;
        if (currency != home)
        {
            ExchangeQuote rate;
            if (!exchange_quote(conn, currency, home, rate, e)) return false;
            if (!rate.convert(amount_minor, worth)) return fail(e, "What people earned cannot be counted.");
        }
        Sql add(conn, "INSERT INTO person_earning(person_id,earned_minor,currency_code,rule_version_id) SELECT k.person_id,?2,?3,?4 FROM talent_contract k WHERE k.id=?1 "
                      "ON CONFLICT(person_id) DO UPDATE SET earned_minor=earned_minor+excluded.earned_minor;");
        add.i(contract_id).i(worth).t(home).i(kRuleTalentEarnings);
        return add.exec(e);
    }

    std::int64_t round_amount(std::int64_t minor) noexcept
    {
        std::int64_t zeros = 1;
        while (minor / zeros >= 10) zeros *= 10;
        // The borders lie where two neighbours are equally many times too large and too small.
        const std::int64_t tenths = zeros >= 10 ? minor / (zeros / 10) : minor * 10;
        return zeros * (tenths < 14 ? 1 : (tenths < 32 ? 2 : (tenths < 71 ? 5 : 10)));
    }

    bool earning_steps(SqliteConnection& conn, std::array<std::int64_t, 3>& out, std::string* e)
    {
        std::string home;
        MoneyByMarket money;
        if (!own_money(conn, home, e) || !load_market_money(conn, money, e)) return false;
        const auto all = by_currency(money);
        const auto own = all.find(home);
        if (own == all.end()) return fail(e, "The player's country has no money.");
        for (std::size_t i = 0; i < out.size(); ++i)
        {
            if (!core::math::mul_div_floor(kStepDollars[i] * own->second.unit, own->second.per_dollar_micro, kOneDollarMicro, out[i])) return fail(e, "An amount is too large to count.");
            out[i] = round_amount(out[i]);
        }
        return true;
    }

    bool ensure_talent_earnings(SqliteConnection& conn, std::string* e)
    {
        std::string pay;
        for (const Pay& p : kEarlierPay) pay += (pay.empty() ? "" : ",") + std::string("\"") + p.role + "\":[" + num(p.first_bp) + "," + num(p.others_bp) + "]";
        const std::string config = "{\"counts\":\"fees and shares, on the day they are paid\",\"money\":\"the player's country\",\"earlier_films_bp_of_collection\":{" + pay + "}}";
        const std::string hash = core::hash::to_hex64(core::hash::fnv1a64(config));

        std::string home;
        std::int64_t known = 0;
        {
            Sql q(conn, "SELECT count(*) FROM rule_version WHERE id=?;");
            q.i(kRuleTalentEarnings);
            if (!q.one(known, e)) return false;
        }
        if (known != 0) return true;
        if (!own_money(conn, home, e)) return false;

        std::map<std::int64_t, std::pair<std::int64_t, std::int64_t>> sums; // person: before the career, since
        if (!home.empty())
        {
            Sql q(conn, "SELECT mc.person_id,mc.role_kind,mc.billing_order,x.total_minor FROM run_collection x JOIN movie_credit mc ON mc.movie_id=x.movie_id WHERE x.run_id IS NULL ORDER BY mc.id;");
            while (q.next())
            {
                std::int64_t part = 0;
                if (!core::math::mul_div_floor(q.col_i(3), earlier_pay_bp(q.col_t(1), q.col_i(2)), 10'000, part)) return fail(e, "What people earned cannot be counted.");
                sums[q.col_i(0)].first += part;
            }
            if (!q.ok()) return q.fail_into(e);
            if (!count_payments(conn, home, sums, e)) return false;
        }
        if (!conn.execute("SAVEPOINT earnings;")) return fail(e, conn.last_error());
        const auto work = [&]() -> bool
        {
            Sql rule(conn, "INSERT INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
            rule.i(kRuleTalentEarnings).t("talent_earnings").t(kTalentEarningsVersion).t("provisional").t(hash).t(config);
            if (!rule.exec(e)) return false;
            for (const auto& [person, sum] : sums)
            {
                if (sum.first == 0 && sum.second == 0) continue;
                Sql ins(conn, "INSERT INTO person_earning(person_id,before_minor,earned_minor,currency_code,rule_version_id) VALUES(?,?,?,?,?);");
                ins.i(person).i(sum.first).i(sum.second).t(home).i(kRuleTalentEarnings);
                if (!ins.exec(e)) return false;
            }
            return true;
        };
        if (!work())
        {
            conn.execute("ROLLBACK TO earnings;");
            conn.execute("RELEASE earnings;");
            return false;
        }
        return conn.execute("RELEASE earnings;") || fail(e, conn.last_error());
    }
}
