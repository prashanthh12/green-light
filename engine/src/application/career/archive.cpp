#include "archive.h"

#include "release_rules.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace greenlight::application::career
{
    namespace cal = core::calendar;
    using persistence::career::Sql;
    using persistence::sqlite::SqliteConnection;

    namespace
    {
        constexpr std::int64_t kWeek = cal::kCalMinutesPerWeek;

        bool fail(std::string* e, std::string why)
        {
            if (e != nullptr) *e = std::move(why);
            return false;
        }

        /** Any Friday: weeks run from Friday to Thursday, as cinemas programme them. */
        constexpr std::int64_t first_friday()
        {
            std::int64_t day = 0;
            while (cal::weekday_from_minute(day) != kWeekdayFriday) day += cal::kCalMinutesPerDay;
            return day;
        }

        std::int64_t year_start(std::int64_t year) { return cal::minute_from_date(cal::CivilDate{static_cast<std::int32_t>(std::max<std::int64_t>(year, cal::kMinSupportedYear)), 1U, 1U}); }

        bool ids_of(Sql& q, std::vector<std::int64_t>& out, std::string* e)
        {
            while (q.next()) out.push_back(q.col_i(0));
            return q.ok() ? true : q.fail_into(e);
        }

        // ------------------------------------------------------------ cinemas

        /** The settlements of a contract become one with the same sums. Its rate is the one they had together. */
        bool condense_settlements(SqliteConnection& conn, std::int64_t contract, std::string* e)
        {
            std::int64_t id = 0, count = 0, sum[8] = {}, from = 0, to = 0, settled = 0;
            {
                Sql q(conn,
                    "SELECT count(*),COALESCE(min(id),0),sum(admissions),sum(gross_minor),sum(tax_minor),sum(net_minor),sum(exhibitor_minor),sum(distributor_minor),sum(producer_minor),"
                    "sum(producer_home_minor),min(period_from),max(period_to),max(settled_at) FROM settlement WHERE contract_id=?;");
                q.i(contract);
                if (!q.next()) return q.fail_into(e);
                count = q.col_i(0);
                id = q.col_i(1);
                for (int k = 0; k < 8; ++k) sum[k] = q.col_i(2 + k);
                from = q.col_i(10);
                to = q.col_i(11);
                settled = q.col_i(12);
            }
            if (count == 0) return true;
            for (const char* sql : {"DELETE FROM settlement_line WHERE settlement_id IN(SELECT id FROM settlement WHERE contract_id=?);",
                                    "DELETE FROM settlement_format WHERE settlement_id IN(SELECT id FROM settlement WHERE contract_id=?);"})
            {
                Sql d(conn, sql);
                d.i(contract);
                if (!d.exec(e)) return false;
            }
            if (count == 1) return true;
            std::int64_t terms = 0, numerator = 0, denominator = 0;
            std::string currency, producer_currency;
            {
                Sql q(conn, "SELECT terms_id,currency_code,producer_currency,fx_numerator,fx_denominator FROM settlement WHERE contract_id=? ORDER BY period_to DESC,id DESC LIMIT 1;");
                q.i(contract);
                if (!q.next()) return q.fail_into(e);
                terms = q.col_i(0);
                currency = q.col_t(1);
                producer_currency = q.col_t(2);
                numerator = q.col_i(3);
                denominator = q.col_i(4);
            }
            if (sum[6] > 0 && sum[7] > 0)
            {
                numerator = sum[7];
                denominator = sum[6];
            }
            {
                Sql d(conn, "DELETE FROM settlement WHERE contract_id=?;");
                d.i(contract);
                if (!d.exec(e)) return false;
            }
            Sql ins(conn,
                "INSERT INTO settlement(id,contract_id,terms_id,period_from,period_to,currency_code,admissions,gross_minor,tax_minor,net_minor,exhibitor_minor,distributor_minor,producer_minor,"
                "producer_currency,fx_numerator,fx_denominator,producer_home_minor,settled_at,source_key) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?);");
            ins.i(id).i(contract).i(terms).i(from).i(to).t(currency);
            for (int k = 0; k < 7; ++k) ins.i(sum[k]);
            ins.t(producer_currency).i(numerator).i(denominator).i(sum[7]).i(settled).t("archive:" + std::to_string(contract));
            return ins.exec(e);
        }

        bool condense_run(SqliteConnection& conn, std::int64_t run, std::int64_t at, std::string* e)
        {
            {
                Sql ins(conn, "INSERT INTO archived_run(run_id,at_minute) VALUES(?,?);");
                ins.i(run).i(at);
                if (!ins.exec(e)) return false;
            }
            {
                Sql ins(conn,
                    "INSERT INTO release_week(run_id,market_id,week_start,format,days,shows,capacity,sold,cancelled,gross_minor,refunded_minor,sold_out_shows,admissions,tax_minor,net_minor) "
                    "SELECT run_id,market_id,day-(day-?1)%?2 AS week,format,count(*),sum(shows),sum(capacity),sum(sold),sum(cancelled),sum(gross_minor),sum(refunded_minor),sum(sold_out_shows),"
                    "sum(admissions),sum(tax_minor),sum(net_minor) FROM show_day WHERE run_id=?3 AND recognized_at IS NOT NULL GROUP BY run_id,market_id,week,format;");
                ins.i(first_friday()).i(kWeek).i(run);
                if (!ins.exec(e)) return false;
            }
            for (const char* sql : {"DELETE FROM show_day WHERE run_id=?;", "DELETE FROM booking_day WHERE run_id=?;", "DELETE FROM booking_hour WHERE run_id=?;",
                                    "DELETE FROM extra_show WHERE agreement_id IN(SELECT id FROM exhibition_agreement WHERE run_id=?);",
                                    "DELETE FROM extra_show_answer WHERE request_id IN(SELECT id FROM extra_show_request WHERE run_id=?);", "DELETE FROM extra_show_request WHERE run_id=?;",
                                    "DELETE FROM programme_week WHERE agreement_id IN(SELECT id FROM exhibition_agreement WHERE run_id=?) "
                                    "AND week_start>(SELECT min(f.week_start) FROM programme_week f WHERE f.agreement_id=programme_week.agreement_id);"})
            {
                Sql d(conn, sql);
                d.i(run);
                if (!d.exec(e)) return false;
            }
            std::vector<std::int64_t> contracts;
            {
                Sql q(conn, "SELECT id FROM distribution_contract WHERE run_id=? ORDER BY id;");
                q.i(run);
                if (!ids_of(q, contracts, e)) return false;
            }
            for (std::int64_t contract : contracts)
            {
                if (!condense_settlements(conn, contract, e)) return false;
            }
            return true;
        }

        // ------------------------------------------------------------ streaming

        /** "[1,2,3]": many rows in one statement. Inside a minute's savepoint every statement keeps its own copy of the pages it changes. */
        std::string json_list(const std::vector<std::int64_t>& ids)
        {
            std::string out = "[";
            for (std::int64_t id : ids) out += (out.size() > 1U ? "," : "") + std::to_string(id);
            return out + "]";
        }

        /** The weekly reports of these licences until then become one for each country. */
        bool condense_licences(SqliteConnection& conn, const std::vector<std::int64_t>& grants, std::int64_t until, std::string* e)
        {
            if (grants.empty()) return true;
            const std::string ids = json_list(grants);
            {
                Sql ins(conn, "INSERT INTO archived_licence(grant_id,until_minute) SELECT value,?2 FROM json_each(?1) WHERE true ON CONFLICT(grant_id) DO UPDATE SET until_minute=excluded.until_minute;");
                ins.t(ids).i(until);
                if (!ins.exec(e)) return false;
            }
            using Total = std::array<std::int64_t, 7>; // licence, country, from, to, views, minutes, completions
            std::vector<Total> totals;
            {
                Sql q(conn,
                    "SELECT grant_id,market_id,min(period_start),max(period_end),sum(views),sum(viewing_minutes),sum(completions) FROM streaming_report "
                    "WHERE grant_id IN(SELECT value FROM json_each(?)) AND period_end<=? GROUP BY grant_id,market_id ORDER BY grant_id,market_id;");
                q.t(ids).i(until);
                while (q.next())
                {
                    Total t{};
                    for (std::size_t k = 0; k < t.size(); ++k) t[k] = q.col_i(static_cast<int>(k));
                    totals.push_back(t);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            {
                Sql d(conn, "DELETE FROM streaming_report WHERE grant_id IN(SELECT value FROM json_each(?)) AND period_end<=?;");
                d.t(ids).i(until);
                if (!d.exec(e)) return false;
            }
            for (const Total& t : totals)
            {
                Sql ins(conn, "INSERT INTO streaming_report(grant_id,market_id,period_start,period_end,views,viewing_minutes,completions) VALUES(?,?,?,?,?,?,?);");
                for (std::int64_t v : t) ins.i(v);
                if (!ins.exec(e)) return false;
            }
            return true;
        }

        // ------------------------------------------------------------ books

        constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

        /** From when a film may still ask for the payments of this group: 0 all of them (its run is not over), kNever none. */
        bool group_open_from(SqliteConnection& conn, const std::string& group, std::int64_t& from, std::string* e)
        {
            from = kNever;
            const bool run = group.rfind("release:", 0) == 0, film = group.rfind("project:", 0) == 0;
            if (!run && !film) return true;
            Sql q(conn, run ? "SELECT CASE WHEN status IN('completed','cancelled') THEN NULL ELSE 0 END FROM release_run WHERE id=?;"
                            : "SELECT CASE WHEN stage='cancelled' THEN NULL WHEN NOT EXISTS(SELECT 1 FROM release_run o WHERE o.project_id=p.id AND o.kind='original' AND o.status='completed') THEN 0 "
                              "ELSE (SELECT max(o.ended_at) FROM release_run o WHERE o.project_id=p.id AND o.status='completed') END FROM project p WHERE p.id=?;");
            q.i(std::strtoll(group.c_str() + 8, nullptr, 10));
            if (q.next())
            {
                if (const std::optional<std::int64_t> open = q.col_opt(0)) from = *open;
            }
            return q.ok() ? true : q.fail_into(e);
        }

        /** Advertising, formats and editions paid since a film's last run count for its next one. */
        bool still_counts(SqliteConnection& conn, std::int64_t entry, bool& out, std::string* e)
        {
            Sql q(conn, "SELECT EXISTS(SELECT 1 FROM journal_line l JOIN account a ON a.id=l.account_id WHERE l.entry_id=? AND a.code IN(?,?,?));");
            q.i(entry).t(persistence::career::kAccountMarketing).t(persistence::career::kAccountFormats).t(persistence::career::kAccountEditions);
            std::int64_t n = 0;
            if (!q.one(n, e)) return false;
            out = n != 0;
            return true;
        }

        /** One entry of the group `archive` with an amount (debits minus credits) for each account; none if nothing is left. */
        bool post_closing(SqliteConnection& conn, std::int64_t company, const std::string& currency, std::int64_t until, const std::string& key_end, const std::string& memo,
                          const std::map<std::int64_t, std::int64_t>& amounts, std::optional<std::int64_t>& out, std::string* e)
        {
            out.reset();
            if (std::none_of(amounts.begin(), amounts.end(), [](const auto& a) { return a.second != 0; })) return true;
            Sql ins(conn, "INSERT INTO journal_entry(company_id,currency_code,source_key,business_group,memo,at_minute) VALUES(?,?,?,?,?,?);");
            ins.i(company).t(currency).t("archive:" + std::to_string(company) + ":" + currency + ":" + std::to_string(until) + key_end).t(kArchiveGroup).t(memo).i(until - 1);
            if (!ins.exec(e)) return false;
            std::int64_t id = 0;
            if (!conn.query_int64("SELECT last_insert_rowid();", id)) return fail(e, conn.last_error());
            std::int64_t number = 1;
            for (const auto& [account, amount] : amounts)
            {
                if (amount == 0) continue;
                Sql line(conn, "INSERT INTO journal_line(entry_id,line_no,account_id,company_id,currency_code,debit_minor,credit_minor) VALUES(?,?,?,?,?,?,?);");
                line.i(id).i(number++).i(account).i(company).t(currency).i(std::max<std::int64_t>(0, amount)).i(std::max<std::int64_t>(0, -amount));
                if (!line.exec(e)) return false;
            }
            Sql post(conn, "UPDATE journal_entry SET state='posted' WHERE id=?;");
            post.i(id);
            if (!post.exec(e)) return false;
            out = id;
            return true;
        }

        /**
         * Entries before `until` become one closing entry with what is left on every account. Those a film may still ask for stay: what a film
         * cost until its first run is over, and what was spent on advertising, formats and editions since its last run (T6.5).
         *
         * A second entry closes the year as in any company's books: income and costs become its result, which goes to the owner's equity.
         * Otherwise the accounts of a company that sells in the whole world would outgrow a 64-bit number within a career.
         */
        bool close_books(SqliteConnection& conn, std::int64_t company, const std::string& currency, std::int64_t until, std::string* e)
        {
            std::vector<std::int64_t> entries;
            {
                std::map<std::string, std::int64_t> open_from; // group of a film or a run: entries from this minute on may still be asked for
                Sql q(conn,
                    "SELECT id,business_group,at_minute FROM journal_entry WHERE company_id=? AND at_minute<? AND currency_code=? AND state='posted' AND business_group<>? AND reversal_of IS NULL "
                    "AND NOT EXISTS(SELECT 1 FROM journal_entry r WHERE r.reversal_of=journal_entry.id) ORDER BY id;");
                q.i(company).i(until).t(currency).t(kArchiveGroup);
                while (q.next())
                {
                    const std::string group = q.col_t(1);
                    auto known = open_from.find(group);
                    if (known == open_from.end())
                    {
                        std::int64_t from = kNever;
                        if (!group_open_from(conn, group, from, e)) return false;
                        known = open_from.emplace(group, from).first;
                    }
                    if (q.col_i(2) >= known->second)
                    {
                        bool wanted = true;
                        if (known->second > 0 && !still_counts(conn, q.col_i(0), wanted, e)) return false;
                        if (wanted) continue;
                    }
                    entries.push_back(q.col_i(0));
                }
                if (!q.ok()) return q.fail_into(e);
            }
            if (entries.size() < 2U) return true;
            const std::string ids = json_list(entries);
            std::map<std::int64_t, std::int64_t> left, moved; // account, debits minus credits
            std::int64_t result = 0;                          // costs minus income, and what went through the exchange of currencies
            {
                Sql q(conn,
                    "SELECT l.account_id,sum(l.debit_minor-l.credit_minor),a.kind IN('revenue','expense') OR a.code=?2 FROM journal_line l JOIN account a ON a.id=l.account_id "
                    "WHERE l.entry_id IN(SELECT value FROM json_each(?1)) GROUP BY l.account_id;");
                q.t(ids).t(persistence::career::kAccountFxClearing);
                while (q.next())
                {
                    left[q.col_i(0)] = q.col_i(1);
                    if (q.col_i(2) == 0) continue;
                    moved[q.col_i(0)] = -q.col_i(1);
                    result += q.col_i(1);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            if (result != 0)
            {
                std::int64_t equity = 0;
                if (!persistence::career::ensure_account(conn, company, currency, persistence::career::kAccountEquity, equity, e)) return false;
                moved[equity] += result;
            }
            {
                Sql ins(conn,
                    "INSERT INTO closed_books(company_id,currency_code,until_minute) VALUES(?,?,?) ON CONFLICT(company_id,currency_code) DO UPDATE SET until_minute=excluded.until_minute;");
                ins.i(company).t(currency).i(until);
                if (!ins.exec(e)) return false;
            }
            const std::string day = cal::format_date(cal::date_from_minute(until - 1));
            std::optional<std::int64_t> closing, year_result;
            if (!post_closing(conn, company, currency, until, "", "Books closed until " + day + ": " + std::to_string(entries.size()) + " entries", left, closing, e)) return false;
            if (!post_closing(conn, company, currency, until, ":result", "Result until " + day + " to the owner's equity", moved, year_result, e)) return false;
            if (closing.has_value())
            {
                // A paid fee and a paid audition name their entry; from now on that is the closing one.
                for (const char* sql : {"UPDATE payment_obligation SET journal_entry_id=? WHERE journal_entry_id IN(SELECT value FROM json_each(?));",
                                        "UPDATE audition SET journal_entry_id=? WHERE journal_entry_id IN(SELECT value FROM json_each(?));"})
                {
                    Sql u(conn, sql);
                    u.i(*closing).t(ids);
                    if (!u.exec(e)) return false;
                }
            }
            for (const char* sql : {"DELETE FROM journal_line WHERE entry_id IN(SELECT value FROM json_each(?));", "DELETE FROM journal_entry WHERE id IN(SELECT value FROM json_each(?));"})
            {
                Sql d(conn, sql);
                d.t(ids);
                if (!d.exec(e)) return false;
            }
            return true;
        }

        // ------------------------------------------------------------ fame and events

        /** Between two years' ends only the last value of everybody's fame in every country stays. */
        bool condense_fame(SqliteConnection& conn, std::int64_t from, std::int64_t until, std::string* e)
        {
            std::int64_t first = 0;
            {
                Sql q(conn, "SELECT COALESCE(min(at_minute),0) FROM person_popularity;");
                if (!q.one(first, e)) return false;
            }
            std::int64_t year = year_start(cal::date_from_minute(std::max(first, from)).year);
            for (; year < until; year = cal::start_of_next_year(year))
            {
                Sql d(conn,
                    "DELETE FROM person_popularity WHERE at_minute>=?1 AND at_minute<?2 AND EXISTS(SELECT 1 FROM person_popularity n WHERE n.person_id=person_popularity.person_id "
                    "AND n.market_id=person_popularity.market_id AND n.at_minute>person_popularity.at_minute AND n.at_minute<?2);");
                d.i(year).i(cal::start_of_next_year(year));
                if (!d.exec(e)) return false;
            }
            Sql u(conn, "UPDATE archive_rule SET fame_until=? WHERE id=1;");
            u.i(until);
            return u.exec(e);
        }
    }

    bool archive_month(SqliteConnection& conn, std::int64_t at, std::string* e)
    {
        std::int64_t keep = 0, detail_from = 0, fame_until = 0;
        {
            Sql q(conn, "SELECT keep_years,detail_from,fame_until FROM archive_rule WHERE id=1;");
            if (!q.next()) return q.ok() ? fail(e, "The archive has no rule.") : q.fail_into(e);
            keep = q.col_i(0);
            detail_from = q.col_i(1);
            fame_until = q.col_i(2);
        }
        if (keep == kKeepAlways) return true;
        const cal::CivilDate today = cal::date_from_minute(at);
        if (today.month == 1U)
        {
            // An older save catches up a few years at a time.
            std::int64_t start = 0;
            if (!conn.query_int64("SELECT start_minute FROM career WHERE id=1;", start)) return fail(e, conn.last_error());
            const std::int64_t done = std::max(detail_from, year_start(cal::date_from_minute(start).year));
            const std::int64_t year = std::min<std::int64_t>(today.year - keep, cal::date_from_minute(done).year + kCatchUpYears);
            if (year_start(year) > done)
            {
                detail_from = year_start(year);
                Sql u(conn, "UPDATE archive_rule SET detail_from=? WHERE id=1;");
                u.i(detail_from);
                if (!u.exec(e)) return false;
            }
        }
        if (detail_from == 0) return true;
        const std::int64_t cut = detail_from;
        const std::int64_t share = static_cast<std::int64_t>(today.month) - 1;

        std::vector<std::int64_t> runs, licences;
        {
            Sql q(conn,
                "SELECT r.id FROM release_run r WHERE r.ended_at<? AND r.status='completed' AND r.id%12=? AND r.producer_id<>(SELECT player_company_id FROM career WHERE id=1) "
                "AND NOT EXISTS(SELECT 1 FROM archived_run a WHERE a.run_id=r.id) ORDER BY r.id;");
            q.i(cut).i(share);
            if (!ids_of(q, runs, e)) return false;
        }
        for (std::int64_t run : runs)
        {
            if (!condense_run(conn, run, at, e)) return false;
        }
        {
            Sql q(conn,
                "SELECT g.id FROM rights_grant g WHERE g.state IN('streaming','expired') AND g.starts_at<?1 AND g.id%12=?2 AND (SELECT player_company_id FROM career WHERE id=1) NOT IN(g.grantor_id,g.grantee_id) "
                "AND NOT EXISTS(SELECT 1 FROM archived_licence a WHERE a.grant_id=g.id AND (a.until_minute>=?1 OR a.until_minute>g.ends_at+?3)) ORDER BY g.id;"); // its last week ends soon after the licence
            q.i(cut).i(share).i(kWeek);
            if (!ids_of(q, licences, e)) return false;
        }
        if (!condense_licences(conn, licences, cut, e)) return false;

        std::vector<std::pair<std::int64_t, std::string>> books;
        {
            Sql q(conn,
                "SELECT DISTINCT a.company_id,a.currency_code FROM account a WHERE a.company_id%12=? AND a.company_id<>(SELECT player_company_id FROM career WHERE id=1) "
                "AND NOT EXISTS(SELECT 1 FROM closed_books b WHERE b.company_id=a.company_id AND b.currency_code=a.currency_code AND b.until_minute>=?) ORDER BY a.company_id,a.currency_code;");
            q.i(share).i(cut);
            while (q.next()) books.emplace_back(q.col_i(0), q.col_t(1));
            if (!q.ok()) return q.fail_into(e);
        }
        for (const auto& [company, currency] : books)
        {
            if (!close_books(conn, company, currency, cut, e)) return false;
        }

        if (today.month == kFameMonth && fame_until < cut && !condense_fame(conn, fame_until, cut, e)) return false;
        if (today.month == kEventsMonth)
        {
            // Award seasons ask whether an event has been held before; a letter names the event it came from.
            Sql d(conn, "DELETE FROM scheduled_event WHERE state='processed' AND due_minute<? AND kind NOT LIKE 'awards.%' AND NOT EXISTS(SELECT 1 FROM inbox_item i WHERE i.source_event_id=scheduled_event.id);");
            d.i(cut);
            if (!d.exec(e)) return false;
        }
        return true;
    }
}
