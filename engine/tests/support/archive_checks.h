#ifndef GREENLIGHT_TESTS_SUPPORT_ARCHIVE_CHECKS_H
#define GREENLIGHT_TESTS_SUPPORT_ARCHIVE_CHECKS_H

#include <cstdint>
#include <string>
#include <utility>

/**
 * What rivals did long ago is condensed (T7.1, ADR 0026), so a suite can check
 * single days, settlements and payments only since the cut. What was condensed
 * must still add up: `archive_checks::problem` names the first thing that does not.
 */
namespace archive_checks
{
    template <typename Connection>
    std::string problem(Connection& c)
    {
        const std::pair<const char*, const char*> checks[] = {
            {"SELECT count(*) FROM (SELECT account_id,sum(debit_minor-credit_minor) AS s FROM main.journal_line GROUP BY account_id) l JOIN main.account_total t ON t.account_id=l.account_id "
             "WHERE t.balance_minor<>l.s;",
             "a balance is not the sum of its lines"},
            {"SELECT count(*) FROM main.release_week w WHERE NOT EXISTS(SELECT 1 FROM main.archived_run a WHERE a.run_id=w.run_id);", "weeks of a run that still has its days"},
            {"SELECT count(*) FROM main.archived_run a WHERE EXISTS(SELECT 1 FROM main.show_day s WHERE s.run_id=a.run_id) OR EXISTS(SELECT 1 FROM main.booking_day b WHERE b.run_id=a.run_id);",
             "days left of a condensed run"},
            {"SELECT count(*) FROM main.archived_run a JOIN main.release_market m ON m.run_id=a.run_id WHERE m.gross_total_minor<>COALESCE((SELECT sum(w.gross_minor) FROM main.release_week w "
             "WHERE w.run_id=m.run_id AND w.market_id=m.market_id),0) OR m.admissions_total<>COALESCE((SELECT sum(w.admissions) FROM main.release_week w WHERE w.run_id=m.run_id AND w.market_id=m.market_id),0);",
             "the weeks of a run do not add up to its totals"},
            {"SELECT count(*) FROM main.archived_run a WHERE COALESCE((SELECT sum(w.gross_minor) FROM main.release_week w WHERE w.run_id=a.run_id),0)<>"
             "COALESCE((SELECT sum(s.gross_minor) FROM main.settlement s JOIN main.distribution_contract k ON k.id=s.contract_id WHERE k.run_id=a.run_id),0) "
             "OR COALESCE((SELECT sum(w.tax_minor) FROM main.release_week w WHERE w.run_id=a.run_id),0)<>"
             "COALESCE((SELECT sum(s.tax_minor) FROM main.settlement s JOIN main.distribution_contract k ON k.id=s.contract_id WHERE k.run_id=a.run_id),0);",
             "the weeks of a run do not add up to its settlements"},
            {"SELECT count(*) FROM main.archived_licence a JOIN main.streaming_title t ON t.grant_id=a.grant_id WHERE t.views<>COALESCE((SELECT sum(x.views) FROM main.streaming_report x "
             "WHERE x.grant_id=t.grant_id AND x.market_id=t.market_id),0);",
             "a condensed licence lost views"},
            {"SELECT count(*) FROM main.archived_run a JOIN main.release_run r ON r.id=a.run_id,main.career c WHERE r.producer_id=c.player_company_id;", "a run of the player was condensed"},
            {"SELECT count(*) FROM main.closed_books b,main.career c WHERE b.company_id=c.player_company_id;", "books of the player were closed"},
        };
        for (const auto& [sql, what] : checks)
        {
            std::int64_t wrong = 0;
            if (!c.query_int64(sql, wrong)) return std::string(what) + "? " + c.last_error();
            if (wrong != 0) return std::string(what) + ": " + std::to_string(wrong);
        }
        return std::string();
    }
}

#endif
