#ifndef GREENLIGHT_TESTS_SUPPORT_EXCHANGE_CHECKS_H
#define GREENLIGHT_TESTS_SUPPORT_EXCHANGE_CHECKS_H

#include "../../src/persistence/sqlite/sqlite_connection.h"

#include <cstdint>
#include <string>

/** Every contract that crosses a border was converted at the real exchange rate of its day (ADR 0018). */
namespace exchange_checks
{
    /** Units of `to` for one unit of `from`, in minor units, at the rates known at `at`; `op` is "<" or "<=" because a contract may be made in the minute the rates change. */
    inline std::string rate(const std::string& from, const std::string& to, const std::string& at, const std::string& op)
    {
        auto side = [&](const std::string& currency)
        {
            return "((SELECT x.per_dollar_micro*1.0 FROM exchange_rate x WHERE x.currency_code=" + currency + " AND x.at_minute" + op + at +
                   " ORDER BY x.at_minute DESC LIMIT 1)*(SELECT CASE c.minor_scale WHEN 0 THEN 1 ELSE 100 END FROM currency c WHERE c.code=" + currency + "))";
        };
        return "(" + side(to) + "/" + side(from) + ")";
    }

    inline bool all_at_real_rates(greenlight::persistence::sqlite::SqliteConnection& c, std::string& why)
    {
        std::int64_t rates = 0;
        if (!c.query_int64("SELECT count(*) FROM exchange_rate;", rates))
        {
            why = "exchange rates: " + c.last_error();
            return false;
        }
        if (rates == 0) return true; // made before the game had real rates
        struct Contract
        {
            const char *what, *table, *from, *to, *paid, *received, *at, *which = "";
        };
        const Contract contracts[] = {
            {"settlements", "settlement", "currency_code", "producer_currency", "producer_minor", "producer_home_minor", "settled_at", " AND t.source_key NOT LIKE 'archive:%'"}, // the archive adds up weeks of different rates (T7.1)
            {"streaming licences", "rights_grant", "currency_code", "platform_currency", "fee_minor", "platform_fee_minor", "signed_at"},
            {"other rights", "ancillary_grant", "currency_code", "buyer_currency", "fee_minor", "buyer_fee_minor", "signed_at"},
            {"crossovers", "crossover_permit", "currency_code", "holder_currency", "fee_minor", "holder_fee_minor", "signed_at"},
        };
        for (const Contract& k : contracts)
        {
            auto off = [&](const char* op)
            {
                const std::string expected = std::string("t.") + k.paid + "*" + rate(std::string("t.") + k.from, std::string("t.") + k.to, std::string("t.") + k.at, op);
                return "COALESCE(abs(t." + std::string(k.received) + "-" + expected + ")>1.5+1e-9*" + expected + ",1)";
            };
            std::int64_t wrong = 0;
            if (!c.query_int64(("SELECT count(*) FROM " + std::string(k.table) + " t WHERE t." + k.from + "<>t." + k.to + k.which + " AND " + off("<=") + " AND " + off("<") + ";").c_str(), wrong))
            {
                why = std::string(k.what) + ": " + c.last_error();
                return false;
            }
            if (wrong > 0)
            {
                why = std::to_string(wrong) + " " + k.what + " not converted at the real exchange rate";
                return false;
            }
        }
        return true;
    }
}

#endif
