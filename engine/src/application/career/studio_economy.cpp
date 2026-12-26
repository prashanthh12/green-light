#include "studio_economy.h"

#include "film_facts.h"
#include "long_term.h"
#include "world_data_pack.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/hash/fnv1a.h"
#include "../../core/math/wide_arithmetic.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    namespace cal = core::calendar;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace rights_detail;
    using namespace studio_detail;

    namespace
    {
        constexpr std::int64_t kDay = kMinutesPerDay;

        /** a * b / c without overflow; the largest number when even the result is too large. */
        std::int64_t part_of(std::int64_t a, std::int64_t b, std::int64_t c) noexcept
        {
            std::int64_t out = 0;
            if (a <= 0 || b <= 0 || c <= 0) return 0;
            return core::math::mul_div_floor(a, b, c, out) ? out : std::numeric_limits<std::int64_t>::max();
        }

        struct Loan
        {
            std::int64_t id = 0, amount = 0, balance = 0, rate_bp = 0, taken_at = 0, first_part_at = 0, ends_at = 0, parts = 0, interest_until = 0, overdue = 0;
        };

        bool open_loans(SqliteConnection& conn, std::int64_t company_id, std::vector<Loan>& out, std::string* e)
        {
            out.clear();
            Sql q(conn, "SELECT id,amount_minor,balance_minor,rate_bp,taken_at,first_part_at,ends_at,parts,interest_until,overdue_minor FROM loan WHERE company_id=? AND status='open' ORDER BY id;");
            q.i(company_id);
            while (q.next())
            {
                Loan l;
                l.id = q.col_i(0);
                l.amount = q.col_i(1);
                l.balance = q.col_i(2);
                l.rate_bp = q.col_i(3);
                l.taken_at = q.col_i(4);
                l.first_part_at = q.col_i(5);
                l.ends_at = q.col_i(6);
                l.parts = q.col_i(7);
                l.interest_until = q.col_i(8);
                l.overdue = q.col_i(9);
                out.push_back(l);
            }
            return q.ok() ? true : q.fail_into(e);
        }

        /** Months from the first part to `now`, both on the first of a month: the parts that are due by then. */
        std::int64_t parts_due(const Loan& l, std::int64_t now)
        {
            if (now < l.first_part_at) return 0;
            const cal::CivilDate a = cal::date_from_minute(l.first_part_at), b = cal::date_from_minute(now);
            return std::min(l.parts, (static_cast<std::int64_t>(b.year) - a.year) * 12 + static_cast<std::int64_t>(b.month) - static_cast<std::int64_t>(a.month) + 1);
        }

        /** A loan never grows beyond twice what was borrowed, however long it stays open. */
        std::int64_t interest_until(const Loan& l, std::int64_t now)
        {
            if (now <= l.interest_until) return 0;
            const std::int64_t most = std::max<std::int64_t>(0, part_of(l.amount, kDebtMostPct, 100) - l.balance);
            return std::min(most, part_of(l.balance, l.rate_bp * ((now - l.interest_until) / kDay), 10'000 * 365));
        }

        bool unpaid_bills(SqliteConnection& conn, std::int64_t company_id, std::int64_t& amount, std::optional<std::int64_t>& since, std::string* e)
        {
            amount = 0;
            since.reset();
            Sql q(conn, "SELECT unpaid_minor,unpaid_since FROM studio_finance WHERE company_id=?;");
            q.i(company_id);
            if (q.next())
            {
                amount = q.col_i(0);
                since = q.col_opt(1);
            }
            return q.ok() ? true : q.fail_into(e);
        }

        bool set_unpaid_bills(SqliteConnection& conn, std::int64_t company_id, std::int64_t amount, const std::optional<std::int64_t>& since, std::string* e)
        {
            Sql u(conn, "INSERT INTO studio_finance(company_id,unpaid_minor,unpaid_since) VALUES(?,?,?) ON CONFLICT(company_id) DO UPDATE SET unpaid_minor=excluded.unpaid_minor,unpaid_since=excluded.unpaid_since;");
            u.i(company_id).i(amount).opt(since);
            return u.exec(e);
        }

        /** Every entry of this file is "money:<company>" in the books, so that it is not counted for a film. */
        pc::LedgerPosting posting(std::int64_t company_id, const std::string& currency, const std::string& key, const std::string& memo, std::int64_t at)
        {
            pc::LedgerPosting p;
            p.company_id = company_id;
            p.currency_code = currency;
            p.source_key = key;
            p.business_group = "money:" + num(company_id);
            p.memo = memo;
            p.at_minute = at;
            return p;
        }

        std::string month_key(std::int64_t now)
        {
            const cal::CivilDate d = cal::date_from_minute(now);
            return num(d.year) + "-" + num(static_cast<std::int64_t>(d.month));
        }

        bool company_exists(SqliteConnection& conn, std::int64_t id, CompanyInfo& c, std::string* e) { return load_company(conn, id, c, e) && (c.id != 0 || fail(e, "Company not found.")); }

        std::string money_payload(std::int64_t loan_id) { return "{\"loan_id\":" + num(loan_id) + "}"; }
    }

    // =====================================================================
    // Rules
    // =====================================================================

    std::int64_t loan_rate_bp(std::int64_t inflation_bp, std::int64_t reputation, std::int64_t owed_minor, std::int64_t limit_minor) noexcept
    {
        const std::int64_t weak = 10'000 - clampv(reputation, 0, 10'000);
        const std::int64_t debt = limit_minor <= 0 ? 10'000 : std::min<std::int64_t>(10'000, part_of(owed_minor, 10'000, limit_minor));
        return clampv(std::max<std::int64_t>(0, inflation_bp) + kMarginBp + kMarginNameBp * weak / 10'000 + kMarginDebtBp * debt / 10'000, 1, kHighestRateBp);
    }

    std::int64_t loan_planned_balance(std::int64_t amount_minor, std::int64_t parts, std::int64_t parts_done) noexcept
    {
        if (parts <= 0 || parts_done >= parts) return 0;
        return amount_minor - part_of(amount_minor, std::max<std::int64_t>(0, parts_done), parts);
    }

    bool running_costs(SqliteConnection& conn, std::int64_t company_id, std::int64_t now, RunningCosts& out, std::string* e)
    {
        out = {};
        std::int64_t scale = kOldMoneyScale, home = 0;
        if (!money_scale(conn, scale, e)) return false;
        std::int64_t size_bp = 10'000;
        if (realistic(scale))
        {
            Sql q(conn, "SELECT s.population/1000*s.admissions_per_capita_milli/10000*s.demand_index FROM company c JOIN market_snapshot s ON s.market_id=c.home_market_id WHERE c.id=? ORDER BY s.at_minute DESC LIMIT 1;");
            q.i(company_id);
            if (!q.one(home, e)) return false;
            size_bp = company_size_bp(home);
        }
        if (!cost_worth(conn, company_id, kOfficeTickets * size_bp / 10'000, out.office_minor, e)) return false;
        Sql q(conn, "SELECT COALESCE(sum(l.production_budget_minor),0) FROM project_plan l JOIN project p ON p.id=l.project_id WHERE p.lead_company_id=? AND p.origin='career' AND l.greenlit_at>?;");
        q.i(company_id).i(cal::add_months(now, -12 * static_cast<std::int32_t>(kStaffYears)));
        if (!q.one(out.films_a_year_minor, e)) return false;
        out.films_a_year_minor /= kStaffYears;
        out.staff_minor = part_of(out.films_a_year_minor, kStaffBp, 10'000);
        return true;
    }

    bool bank_view(SqliteConnection& conn, std::int64_t company_id, std::int64_t now, BankView& out, std::string* e)
    {
        out = {};
        CompanyInfo c;
        if (!company_exists(conn, company_id, c, e)) return false;
        out.reputation = c.reputation;
        std::int64_t scale = kOldMoneyScale, home = 0, name_minor = 0, gross = 0, loans = 0, late = 0, bills = 0;
        std::optional<std::int64_t> since;
        {
            Sql q(conn, "SELECT population/1000*admissions_per_capita_milli/10000*demand_index,inflation_bp FROM market_snapshot WHERE market_id=? ORDER BY at_minute DESC LIMIT 1;");
            q.i(c.home_market_id);
            if (q.next())
            {
                home = q.col_i(0);
                out.inflation_bp = q.col_i(1);
            }
            if (!q.ok()) return q.fail_into(e);
        }
        if (!money_scale(conn, scale, e)) return false;
        const std::int64_t size_bp = realistic(scale) ? company_size_bp(home) : 10'000;
        if (!cost_worth(conn, company_id, (kBankBaseTickets + c.reputation * kBankTicketsPerPoint) * size_bp / 10'000, name_minor, e) ||
            !cost_worth(conn, company_id, std::max<std::int64_t>(1, kLeastLoanTickets * size_bp / 10'000), out.least_minor, e))
        {
            return false;
        }
        {
            const std::int32_t year = cal::date_from_minute(now).year;
            Sql q(conn, "SELECT COALESCE(sum(gross_minor/3),0) FROM studio_year WHERE company_id=? AND year BETWEEN ? AND ?;");
            q.i(company_id).i(year - 3).i(year - 1);
            if (!q.one(gross, e)) return false;
        }
        {
            Sql q(conn, "SELECT COALESCE(sum(balance_minor),0),COALESCE(sum(overdue_minor),0) FROM loan WHERE company_id=? AND status='open';");
            q.i(company_id);
            if (q.next())
            {
                loans = q.col_i(0);
                late = q.col_i(1);
            }
            if (!q.ok()) return q.fail_into(e);
        }
        if (!unpaid_bills(conn, company_id, bills, since, e)) return false;
        out.limit_minor = name_minor + part_of(gross, kBankGrossPct, 100);
        out.owed_minor = loans + bills;
        out.free_minor = std::max<std::int64_t>(0, out.limit_minor - out.owed_minor);
        if (!c.active) out.problem = "The studio has closed.";
        else if (late > 0) out.problem = "The bank lends nothing more while payments are late.";
        else if (out.free_minor < out.least_minor) out.problem = "The studio has borrowed as much as the bank lends it.";
        if (!out.problem.empty()) out.free_minor = 0;
        return true;
    }

    LoanQuote loan_quote(const BankView& bank, std::int64_t now, std::int64_t amount_minor, std::int64_t months)
    {
        LoanQuote q;
        q.amount_minor = amount_minor;
        q.months = months;
        q.rate_bp = loan_rate_bp(bank.inflation_bp, bank.reputation, bank.owed_minor + amount_minor, bank.limit_minor);
        const std::int64_t parts = months - kInterestOnlyMonths;
        q.interest_month_minor = part_of(amount_minor, q.rate_bp, 120'000);
        q.part_minor = parts > 0 ? amount_minor / parts : amount_minor;
        // Interest on the whole amount in the first year, then on a balance that falls to nothing in equal steps.
        q.interest_total_minor = part_of(amount_minor, q.rate_bp * (2 * kInterestOnlyMonths + parts + 1), 240'000);
        const std::int64_t first = cal::start_of_next_month(now);
        q.first_part_at = cal::add_months(first, static_cast<std::int32_t>(kInterestOnlyMonths));
        q.ends_at = cal::add_months(q.first_part_at, static_cast<std::int32_t>(parts - 1));
        return q;
    }

    // =====================================================================
    // Borrowing and paying back
    // =====================================================================

    namespace
    {
        bool take_loan(StudioContext& ctx, const CompanyInfo& c, const BankView& bank, std::int64_t amount, std::int64_t months, std::int64_t& loan_id, std::string* e)
        {
            const std::int64_t now = ctx.now();
            const LoanQuote q = loan_quote(bank, now, amount, months);
            Sql ins(ctx.conn(),
                "INSERT INTO loan(company_id,currency_code,amount_minor,balance_minor,rate_bp,taken_at,first_part_at,ends_at,parts,interest_until,status,rule_version_id) VALUES(?,?,?,?,?,?,?,?,?,?,'open',?);");
            ins.i(c.id).t(c.currency).i(amount).i(amount).i(q.rate_bp).i(now).i(q.first_part_at).i(q.ends_at).i(months - kInterestOnlyMonths).i(now).i(kRuleStudioEconomy);
            if (!ins.exec(e)) return false;
            loan_id = pc::last_insert_id(ctx.conn());
            pc::LedgerPosting p = posting(c.id, c.currency, "loan:" + num(loan_id), "Bank loan for " + num(months / 12) + " years", now);
            p.lines = {{pc::kAccountCash, amount, 0}, {pc::kAccountBankLoans, 0, amount}};
            return pc::post_entry(ctx.conn(), p, nullptr, e);
        }

        /** Pays interest up to today and then a part of the loan. The caller has checked that the money is there. */
        bool pay_loan(StudioContext& ctx, const CompanyInfo& c, Loan& l, std::int64_t interest_due, std::int64_t interest_paid, std::int64_t part_paid, const std::string& key, const std::string& memo, std::string* e)
        {
            const std::int64_t now = ctx.now();
            pc::LedgerPosting p = posting(c.id, c.currency, key, memo, now);
            if (interest_due > 0) p.lines.push_back({pc::kAccountInterest, interest_due, 0});
            if (part_paid > 0) p.lines.push_back({pc::kAccountBankLoans, part_paid, 0});
            if (interest_due > interest_paid) p.lines.push_back({pc::kAccountBankLoans, 0, interest_due - interest_paid}); // what is not paid is owed as well
            if (interest_paid + part_paid > 0) p.lines.push_back({pc::kAccountCash, 0, interest_paid + part_paid});
            if (!p.lines.empty() && !pc::post_entry(ctx.conn(), p, nullptr, e)) return false;
            l.balance += interest_due - interest_paid - part_paid;
            l.interest_until = now;
            const std::int64_t before = l.overdue;
            l.overdue = std::min(l.balance, std::max<std::int64_t>(0, l.balance - loan_planned_balance(l.amount, l.parts, parts_due(l, now))));
            Sql u(ctx.conn(),
                "UPDATE loan SET balance_minor=?1,interest_until=?2,interest_minor=interest_minor+?3,overdue_minor=?4,overdue_since=CASE WHEN ?4=0 THEN NULL ELSE COALESCE(overdue_since,?2) END,payments=payments+?5,"
                "status=CASE WHEN ?1=0 THEN 'repaid' ELSE 'open' END,closed_at=CASE WHEN ?1=0 THEN ?2 END WHERE id=?6;");
            u.i(l.balance).i(now).i(interest_due).i(l.overdue).i(interest_paid + part_paid > 0 ? 1 : 0).i(l.id);
            if (!u.exec(e)) return false;
            if (l.balance == 0)
            {
                return ctx.notify_player(c.id, "money.loan_repaid", "A loan is paid back", "The bank confirms that the loan of " + money(ctx.conn(), l.amount, c.currency) + " is paid back in full.", money_payload(l.id), e);
            }
            if (before == 0 && l.overdue > 0)
            {
                return ctx.notify_player(c.id, "money.loan_late", "A payment to the bank is late",
                    "There was not enough free money for this month's payment. " + money(ctx.conn(), l.overdue, c.currency) + " of the loan of " + money(ctx.conn(), l.amount, c.currency) +
                        " is late now. It costs interest, and the bank lends nothing more until it is paid. The bank takes it on the first of a month, as soon as there is money.",
                    money_payload(l.id), e);
            }
            return true;
        }
    }

    OpResult op_take_loan(StudioContext& ctx, std::int64_t actor, std::int64_t amount_minor, std::int64_t months)
    {
        std::string e;
        CompanyInfo c;
        if (!load_company(ctx.conn(), actor, c, &e)) return from_error(e);
        if (c.id == 0 || !c.is_studio) return OpResult::error("not_found", "Studio not found.");
        if (std::find(kLoanMonths.begin(), kLoanMonths.end(), months) == kLoanMonths.end()) return OpResult::error("invalid_command", "The bank lends for two, three or five years.");
        if (amount_minor <= 0) return OpResult::error("invalid_command", "Choose an amount.");
        BankView bank;
        if (!bank_view(ctx.conn(), actor, ctx.now(), bank, &e)) return from_error(e);
        if (!bank.problem.empty()) return OpResult::error("invalid_stage", bank.problem);
        if (amount_minor < bank.least_minor) return OpResult::error("invalid_command", "The smallest loan is " + money(ctx.conn(), bank.least_minor, c.currency) + ".");
        if (amount_minor > bank.free_minor) return OpResult::error("invalid_command", "The bank lends this studio at most " + money(ctx.conn(), bank.free_minor, c.currency) + " more.");
        std::int64_t id = 0;
        if (!take_loan(ctx, c, bank, amount_minor, months, id, &e)) return from_error(e);
        return OpResult::success(id);
    }

    OpResult op_repay_loan(StudioContext& ctx, std::int64_t actor, std::int64_t loan_id, std::int64_t amount_minor)
    {
        std::string e;
        CompanyInfo c;
        std::vector<Loan> loans;
        if (!load_company(ctx.conn(), actor, c, &e) || !open_loans(ctx.conn(), actor, loans, &e)) return from_error(e);
        const auto l = std::find_if(loans.begin(), loans.end(), [&](const Loan& x) { return x.id == loan_id; });
        if (l == loans.end()) return OpResult::error("not_found", "This studio has no such open loan.");
        if (amount_minor < 0) return OpResult::error("invalid_command", "Choose an amount.");
        const std::int64_t interest = interest_until(*l, ctx.now()), all = l->balance + interest;
        const std::int64_t amount = amount_minor == 0 ? all : amount_minor;
        if (amount > all) return OpResult::error("invalid_command", "Only " + money(ctx.conn(), all, c.currency) + " is still owed.");
        if (amount <= interest) return OpResult::error("invalid_command", "Pay more than the interest since the last payment, " + money(ctx.conn(), interest, c.currency) + ".");
        std::int64_t available = 0;
        if (!pc::available_cash(ctx.conn(), actor, c.currency, available, &e)) return from_error(e);
        if (amount > available) return OpResult::error("insufficient_funds", "The studio has " + money(ctx.conn(), std::max<std::int64_t>(0, available), c.currency) + " free to spend.");
        std::int64_t payments = 0;
        Sql q(ctx.conn(), "SELECT payments FROM loan WHERE id=?;");
        q.i(loan_id);
        if (!q.one(payments, &e)) return from_error(e);
        if (!pay_loan(ctx, c, *l, interest, interest, amount - interest, "loan:" + num(loan_id) + ":paid:" + num(ctx.now()) + ":" + num(payments), "Loan paid back early", &e)) return from_error(e);
        return OpResult::success(loan_id);
    }

    // =====================================================================
    // The owners
    // =====================================================================

    namespace
    {
        bool pay_owners(StudioContext& ctx, const CompanyInfo& c, std::int64_t amount, std::int64_t& id, std::string* e)
        {
            Sql ins(ctx.conn(), "INSERT INTO owner_payment(company_id,currency_code,amount_minor,at_minute,rule_version_id) VALUES(?,?,?,?,?);");
            ins.i(c.id).t(c.currency).i(amount).i(ctx.now()).i(kRuleStudioEconomy);
            if (!ins.exec(e)) return false;
            id = pc::last_insert_id(ctx.conn());
            pc::LedgerPosting p = posting(c.id, c.currency, "owners:" + num(id), "Profit to the owners", ctx.now());
            p.lines = {{pc::kAccountOwners, amount, 0}, {pc::kAccountCash, 0, amount}};
            return pc::post_entry(ctx.conn(), p, nullptr, e);
        }

        /** Why the owners cannot take money out now; empty if they can. */
        bool owners_blocked(SqliteConnection& conn, std::int64_t company_id, std::string& why, std::string* e)
        {
            why.clear();
            std::int64_t loans = 0, bills = 0;
            std::optional<std::int64_t> since;
            Sql q(conn, "SELECT count(*) FROM loan WHERE company_id=? AND status='open';");
            q.i(company_id);
            if (!q.one(loans, e) || !unpaid_bills(conn, company_id, bills, since, e)) return false;
            if (bills > 0) why = "Pay the open bills first.";
            else if (loans > 0) why = "The bank asks that its loans are paid back first.";
            return true;
        }
    }

    OpResult op_pay_owners(StudioContext& ctx, std::int64_t actor, std::int64_t amount_minor)
    {
        std::string e, why;
        CompanyInfo c;
        if (!load_company(ctx.conn(), actor, c, &e)) return from_error(e);
        if (c.id == 0 || !c.is_studio || !c.active) return OpResult::error("not_found", "Studio not found.");
        if (amount_minor <= 0) return OpResult::error("invalid_command", "Choose an amount.");
        if (!owners_blocked(ctx.conn(), actor, why, &e)) return from_error(e);
        if (!why.empty()) return OpResult::error("invalid_stage", why);
        std::int64_t available = 0, id = 0;
        if (!pc::available_cash(ctx.conn(), actor, c.currency, available, &e)) return from_error(e);
        if (amount_minor > available) return OpResult::error("insufficient_funds", "The studio has " + money(ctx.conn(), std::max<std::int64_t>(0, available), c.currency) + " free to spend.");
        if (!pay_owners(ctx, c, amount_minor, id, &e)) return from_error(e);
        return OpResult::success(id);
    }

    // =====================================================================
    // Rivals
    // =====================================================================

    bool npc_borrow(StudioContext& ctx, std::int64_t company_id, std::int64_t missing_minor, bool& borrowed, std::string* e)
    {
        borrowed = false;
        CompanyInfo c;
        BankView bank;
        std::int64_t open = 0;
        Sql q(ctx.conn(), "SELECT count(*) FROM loan WHERE company_id=? AND status='open';");
        q.i(company_id);
        if (!q.one(open, e)) return false;
        if (open >= kNpcOpenLoans) return true;
        if (!company_exists(ctx.conn(), company_id, c, e) || !bank_view(ctx.conn(), company_id, ctx.now(), bank, e)) return false;
        const std::int64_t amount = std::max(missing_minor, bank.least_minor);
        if (!bank.problem.empty() || missing_minor <= 0 || amount > bank.free_minor) return true;
        std::int64_t id = 0;
        if (!take_loan(ctx, c, bank, amount, kNpcLoanMonths, id, e)) return false;
        borrowed = true;
        return true;
    }

    namespace
    {
        bool active_studios(SqliteConnection& conn, bool rivals_only, std::vector<CompanyInfo>& out, std::string* e)
        {
            out.clear();
            Sql q(conn, "SELECT c.id,c.name,c.operating_currency,c.home_market_id,c.reputation,c.is_player FROM company c JOIN company_role r ON r.company_id=c.id AND r.role='studio' WHERE c.status='active' ORDER BY c.id;");
            while (q.next())
            {
                CompanyInfo c;
                c.id = q.col_i(0);
                c.name = q.col_t(1);
                c.currency = q.col_t(2);
                c.home_market_id = q.col_i(3);
                c.reputation = q.col_i(4);
                c.is_player = q.col_i(5) != 0;
                c.is_studio = c.active = true;
                if (!rivals_only || !c.is_player) out.push_back(std::move(c));
            }
            return q.ok() ? true : q.fail_into(e);
        }

        /** Offices and staff of the month, after what is still open from earlier ones. */
        bool pay_running_costs(StudioContext& ctx, const CompanyInfo& c, std::int64_t& available, std::string* e)
        {
            const std::int64_t now = ctx.now();
            std::int64_t owed = 0;
            std::optional<std::int64_t> since;
            RunningCosts costs;
            if (!unpaid_bills(ctx.conn(), c.id, owed, since, e) || !running_costs(ctx.conn(), c.id, now, costs, e)) return false;
            const std::int64_t month = costs.total(), old_paid = std::min(owed, available);
            available -= old_paid;
            const std::int64_t paid = std::min(month, available), left = month - paid;
            available -= paid;
            pc::LedgerPosting p = posting(c.id, c.currency, "running:" + num(c.id) + ":" + month_key(now), "Offices and staff", now);
            if (month > 0) p.lines.push_back({pc::kAccountRunningCosts, month, 0});
            if (old_paid > 0) p.lines.push_back({pc::kAccountUnpaidBills, old_paid, 0});
            if (left > 0) p.lines.push_back({pc::kAccountUnpaidBills, 0, left});
            if (old_paid + paid > 0) p.lines.push_back({pc::kAccountCash, 0, old_paid + paid});
            if (p.lines.size() > 1U && !pc::post_entry(ctx.conn(), p, nullptr, e)) return false;
            const std::int64_t still = owed - old_paid + left;
            if (still == owed && still == 0) return true;
            // Whoever pays the oldest bills has only the newer ones open.
            if (!set_unpaid_bills(ctx.conn(), c.id, still, still == 0 ? std::nullopt : std::optional<std::int64_t>(owed - old_paid > 0 && since.has_value() ? *since : now), e)) return false;
            if (owed > 0 || still == 0) return true;
            return ctx.notify_player(c.id, "money.bills_open", "The studio cannot pay its bills",
                "Offices and staff cost " + money(ctx.conn(), month, c.currency) + " this month, and " + money(ctx.conn(), still, c.currency) +
                    " could not be paid. The bills stay open until there is free money. A loan from the bank, a sale of rights or a film that brings something in can help.",
                "{}", e);
        }
    }

    // =====================================================================
    // Called by the calendar
    // =====================================================================

    bool studios_pay_their_month(StudioContext& ctx, std::string* e)
    {
        std::vector<CompanyInfo> studios;
        if (!active_studios(ctx.conn(), false, studios, e)) return false;
        const std::int64_t now = ctx.now();
        for (const CompanyInfo& c : studios)
        {
            std::int64_t available = 0;
            if (!pc::available_cash(ctx.conn(), c.id, c.currency, available, e)) return false;
            available = std::max<std::int64_t>(0, available);
            if (!pay_running_costs(ctx, c, available, e)) return false;
            std::vector<Loan> loans;
            if (!open_loans(ctx.conn(), c.id, loans, e)) return false;
            for (Loan& l : loans)
            {
                const std::int64_t interest = interest_until(l, now);
                const std::int64_t interest_paid = std::min(interest, available);
                available -= interest_paid;
                const std::int64_t due = std::max<std::int64_t>(0, l.balance - loan_planned_balance(l.amount, l.parts, parts_due(l, now)));
                const std::int64_t part = std::min(due, available);
                available -= part;
                if (!pay_loan(ctx, c, l, interest, interest_paid, part, "loan:" + num(l.id) + ":" + month_key(now), "Bank loan: " + std::string(part > 0 ? "interest and a part" : "interest"), e)) return false;
            }
        }
        return true;
    }

    bool home_carries(std::int64_t scale, std::int64_t home_tickets, BudgetTier tier) noexcept
    {
        if (!realistic(scale)) return tier != BudgetTier::Mega;
        return tier == BudgetTier::Micro || home_tickets >= kGiantHomeTickets || tier_tickets(tier) * scale <= home_tickets / 10'000 * kNpcBudgetMarketBp;
    }

    bool studio_is_closing(SqliteConnection& conn, std::int64_t company_id, bool& out, std::string* e)
    {
        std::int64_t n = 0;
        Sql q(conn, "SELECT EXISTS(SELECT 1 FROM studio_finance WHERE company_id=? AND closing_since IS NOT NULL);");
        q.i(company_id);
        if (!q.one(n, e)) return false;
        out = n != 0;
        return true;
    }

    namespace
    {
        /** What a studio saves for: a film one size larger than its last three on average, as much as it would risk for one. */
        bool next_size_cost(SqliteConnection& conn, const CompanyInfo& c, std::int64_t& out, std::string* e)
        {
            out = 0;
            std::int64_t sum = 0, films = 0, scale = kOldMoneyScale, home = 0, risk = 0;
            {
                Sql q(conn, "SELECT l.budget_tier FROM project_plan l JOIN project p ON p.id=l.project_id WHERE p.lead_company_id=? AND p.origin='career' AND l.greenlit_at IS NOT NULL ORDER BY l.greenlit_at DESC,p.id DESC LIMIT 3;");
                q.i(c.id);
                while (q.next())
                {
                    BudgetTier t = BudgetTier::Micro;
                    parse_budget_tier(q.col_t(0), t);
                    sum += tier_index(t);
                    ++films;
                }
                if (!q.ok()) return q.fail_into(e);
            }
            {
                Sql q(conn, "SELECT s.population/1000*s.admissions_per_capita_milli/10000*s.demand_index,(SELECT risk_appetite FROM studio_profile WHERE company_id=?1) FROM market_snapshot s WHERE s.market_id=?2 ORDER BY s.at_minute DESC LIMIT 1;");
                q.i(c.id).i(c.home_market_id);
                if (q.next())
                {
                    home = q.col_i(0);
                    risk = q.col_i(1);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            const std::int64_t next = films == 0 ? 0 : (sum + films / 2) / films + 1;
            if (next > tier_index(BudgetTier::Mega) || !money_scale(conn, scale, e)) return next > tier_index(BudgetTier::Mega);
            if (!home_carries(scale, home, kAllTiers[static_cast<std::size_t>(next)])) return true;
            std::int64_t price = 0;
            if (!cost_worth(conn, c.id, tier_tickets(kAllTiers[static_cast<std::size_t>(next)]), price, e)) return false;
            out = part_of(price / 10 * 16, 10'000, std::max(kLeastShareBp, risk));
            return true;
        }

        /** What a studio needs before it plans one more film a year (long_term.cpp); 0 if it makes as many as anybody or none yet. */
        bool one_more_film_cost(SqliteConnection& conn, std::int64_t company_id, std::int64_t& out, std::string* e)
        {
            Sql q(conn,
                "SELECT COALESCE((SELECT CASE WHEN s.slate_target>=?2 THEN 0 ELSE COALESCE((SELECT CAST(avg(b) AS INTEGER) FROM (SELECT l.production_budget_minor AS b FROM project_plan l JOIN project p ON p.id=l.project_id "
                "WHERE p.lead_company_id=?1 AND l.greenlit_at IS NOT NULL ORDER BY l.greenlit_at DESC,p.id DESC LIMIT 3)),0)/10*16 END FROM studio_profile s WHERE s.company_id=?1),0);");
            q.i(company_id).i(kMostSlate);
            if (!q.one(out, e)) return false;
            out = part_of(out, kGrowFilms, 1);
            return true;
        }

        /** Nearly everything failed: the owners may close a studio that has no other business. */
        bool owners_give_up(StudioContext& ctx, const CompanyInfo& c, bool& closing, std::string* e)
        {
            if (!studio_is_closing(ctx.conn(), c.id, closing, e)) return false;
            if (closing) return true;
            std::int64_t films = 0, failed = 0, disasters = 0;
            {
                Sql q(ctx.conn(),
                    "SELECT count(*),COALESCE(sum(verdict IN('flop','disaster')),0),COALESCE(sum(verdict='disaster'),0) FROM (SELECT verdict FROM release_run WHERE producer_id=?1 AND kind='original' AND status='completed' "
                    "ORDER BY ended_at DESC,id DESC LIMIT ?2) WHERE (SELECT count(*) FROM company_role r WHERE r.company_id=?1)=1;");
                q.i(c.id).i(kPatienceFilms);
                if (q.next())
                {
                    films = q.col_i(0);
                    failed = q.col_i(1);
                    disasters = q.col_i(2);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            if (films < kPatienceFilms || failed < kPatienceFailed || disasters < kPatienceDisasters || uniform_i64(ctx.rng(), 0, 99) >= kGiveUpPct) return true;
            closing = true;
            Sql u(ctx.conn(), "INSERT INTO studio_finance(company_id,closing_since) VALUES(?,?) ON CONFLICT(company_id) DO UPDATE SET closing_since=excluded.closing_since;");
            u.i(c.id).i(ctx.now());
            return u.exec(e);
        }
    }

    bool owners_take_profit(StudioContext& ctx, std::string* e)
    {
        std::vector<CompanyInfo> studios;
        if (!active_studios(ctx.conn(), true, studios, e)) return false;
        for (const CompanyInfo& c : studios)
        {
            bool closing = false;
            if (!owners_give_up(ctx, c, closing, e)) return false;
            if (closing) continue; // what is left is theirs when it closes
            std::int64_t available = 0, smallest = 0, larger = 0, more = 0;
            RunningCosts costs;
            if (!pc::available_cash(ctx.conn(), c.id, c.currency, available, e) || !running_costs(ctx.conn(), c.id, ctx.now(), costs, e) ||
                !cost_worth(ctx.conn(), c.id, tier_tickets(BudgetTier::Micro), smallest, e) || !next_size_cost(ctx.conn(), c, larger, e) ||
                !one_more_film_cost(ctx.conn(), c.id, more, e))
            {
                return false;
            }
            const std::int64_t a_year = part_of(costs.films_a_year_minor, kSpendingPct, 100) + costs.total() * 12;
            const std::int64_t reserve = std::max({a_year * kReserveYears, smallest / 10 * 16 * kReserveFilms, larger, more});
            std::int64_t spare = available - reserve;
            if (spare <= 0) continue;
            // Who has more than enough does not pay interest.
            std::vector<Loan> loans;
            if (!open_loans(ctx.conn(), c.id, loans, e)) return false;
            bool free = true;
            for (Loan& l : loans)
            {
                const std::int64_t interest = interest_until(l, ctx.now()), all = l.balance + interest;
                if (all > spare)
                {
                    free = false;
                    continue;
                }
                spare -= all;
                if (!pay_loan(ctx, c, l, interest, interest, l.balance, "loan:" + num(l.id) + ":settled", "Loan paid back early", e)) return false;
            }
            std::string why;
            if (!owners_blocked(ctx.conn(), c.id, why, e)) return false;
            const std::int64_t amount = part_of(spare, kOwnersPct, 100);
            std::int64_t id = 0;
            if (free && why.empty() && amount > smallest / 10 && !pay_owners(ctx, c, amount, id, e)) return false;
        }
        return true;
    }

    bool settle_debts(StudioContext& ctx, std::int64_t company_id, std::string* e)
    {
        CompanyInfo c;
        std::vector<Loan> loans;
        std::int64_t bills = 0, available = 0;
        std::optional<std::int64_t> since;
        if (!company_exists(ctx.conn(), company_id, c, e) || !open_loans(ctx.conn(), company_id, loans, e) || !unpaid_bills(ctx.conn(), company_id, bills, since, e) ||
            !pc::available_cash(ctx.conn(), company_id, c.currency, available, e))
        {
            return false;
        }
        available = std::max<std::int64_t>(0, available);
        const auto settle = [&](std::int64_t owed, const char* account, const std::string& key, const std::string& memo, std::int64_t& lost)
        {
            const std::int64_t paid = std::min(owed, available);
            lost = owed - paid;
            available -= paid;
            pc::LedgerPosting p = posting(company_id, c.currency, key, memo, ctx.now());
            p.lines.push_back({account, owed, 0});
            if (paid > 0) p.lines.push_back({pc::kAccountCash, 0, paid});
            if (lost > 0) p.lines.push_back({pc::kAccountEquity, 0, lost}); // whoever lent it bears it
            return pc::post_entry(ctx.conn(), p, nullptr, e);
        };
        std::int64_t lost = 0;
        if (bills > 0 && (!settle(bills, pc::kAccountUnpaidBills, "closing:" + num(company_id) + ":bills", "Open bills when the studio closed", lost) || !set_unpaid_bills(ctx.conn(), company_id, 0, std::nullopt, e))) return false;
        for (const Loan& l : loans)
        {
            if (!settle(l.balance, pc::kAccountBankLoans, "closing:" + num(company_id) + ":loan:" + num(l.id), "Bank loan when the studio closed", lost)) return false;
            Sql u(ctx.conn(), "UPDATE loan SET balance_minor=0,overdue_minor=0,overdue_since=NULL,written_off_minor=?1,status=CASE WHEN ?1>0 THEN 'written_off' ELSE 'repaid' END,closed_at=?2 WHERE id=?3;");
            u.i(lost).i(ctx.now()).i(l.id);
            if (!u.exec(e)) return false;
        }
        std::int64_t id = 0;
        return available <= 0 || pay_owners(ctx, c, available, id, e);
    }

    // =====================================================================
    // For the finance page
    // =====================================================================

    bool studio_money(SqliteConnection& conn, std::int64_t company_id, std::int64_t now, std::int64_t amount_minor, StudioMoney& out, std::string* e)
    {
        out = {};
        CompanyInfo c;
        if (!company_exists(conn, company_id, c, e)) return false;
        out.currency = c.currency;
        if (!pc::cash_balance(conn, company_id, c.currency, out.cash_minor, e) || !pc::available_cash(conn, company_id, c.currency, out.available_minor, e) || !running_costs(conn, company_id, now, out.costs, e) ||
            !unpaid_bills(conn, company_id, out.unpaid_minor, out.unpaid_since, e) || !bank_view(conn, company_id, now, out.bank, e))
        {
            return false;
        }
        std::vector<Loan> open;
        if (!open_loans(conn, company_id, open, e)) return false;
        const std::int64_t next = cal::start_of_next_month(now);
        Sql q(conn, "SELECT id,amount_minor,balance_minor,rate_bp,taken_at,first_part_at,ends_at,interest_minor,overdue_minor,status,closed_at FROM loan WHERE company_id=? ORDER BY status<>'open',COALESCE(closed_at,0) DESC,id LIMIT 40;");
        q.i(company_id);
        while (q.next())
        {
            LoanRow r;
            r.id = q.col_i(0);
            r.amount_minor = q.col_i(1);
            r.balance_minor = q.col_i(2);
            r.rate_bp = q.col_i(3);
            r.taken_at = q.col_i(4);
            r.first_part_at = q.col_i(5);
            r.ends_at = q.col_i(6);
            r.interest_minor = q.col_i(7);
            r.overdue_minor = q.col_i(8);
            r.status = q.col_t(9);
            r.closed_at = q.col_opt(10);
            for (const Loan& l : open)
            {
                if (l.id != r.id) continue;
                const std::int64_t interest = interest_until(l, next);
                r.next_minor = interest + std::max<std::int64_t>(0, l.balance - loan_planned_balance(l.amount, l.parts, parts_due(l, next)));
            }
            out.loans.push_back(std::move(r));
        }
        if (!q.ok()) return q.fail_into(e);
        if (amount_minor > 0)
        {
            for (const std::int64_t months : kLoanMonths) out.quotes.push_back(loan_quote(out.bank, now, amount_minor, months));
        }
        Sql taken(conn, "SELECT COALESCE(sum(amount_minor),0) FROM owner_payment WHERE company_id=?;");
        taken.i(company_id);
        if (!taken.one(out.owners_minor, e) || !owners_blocked(conn, company_id, out.owners_problem, e)) return false;
        out.owners_most_minor = out.owners_problem.empty() ? std::max<std::int64_t>(0, out.available_minor) : 0;
        return true;
    }

    bool loan_payments(SqliteConnection& conn, std::int64_t company_id, std::int64_t now, std::int64_t until, std::vector<LoanPayment>& out, std::string* e)
    {
        out.clear();
        std::vector<Loan> open;
        if (!open_loans(conn, company_id, open, e)) return false;
        for (Loan& l : open)
        {
            for (std::int64_t at = cal::start_of_next_month(now); at <= until && l.balance > 0; at = cal::start_of_next_month(at))
            {
                LoanPayment p;
                p.loan_id = l.id;
                p.at = at;
                p.interest_minor = interest_until(l, at);
                p.part_minor = std::max<std::int64_t>(0, l.balance - loan_planned_balance(l.amount, l.parts, parts_due(l, at)));
                l.balance -= p.part_minor;
                l.interest_until = at;
                out.push_back(p);
            }
        }
        std::stable_sort(out.begin(), out.end(), [](const LoanPayment& a, const LoanPayment& b) { return a.at < b.at; });
        return true;
    }

    // =====================================================================
    // Upgrade
    // =====================================================================

    bool ensure_studio_economy(SqliteConnection& conn, std::string* error_message)
    {
        std::string sizes; // from the largest size a studio can pay for down, for each such size
        for (const auto& mix : kSizeMixPct) sizes += (sizes.empty() ? "[" : ",[") + num(mix[0]) + "," + num(mix[1]) + "," + num(mix[2]) + "," + num(mix[3]) + "]";
        const std::string config =
            "{\"running_costs\":{\"office_tickets\":" + num(kOfficeTickets) + ",\"staff_bp_of_a_years_films\":" + num(kStaffBp) + ",\"years\":" + num(kStaffYears) + "},\"bank\":{\"months\":[" + num(kLoanMonths[0]) + "," + num(kLoanMonths[1]) + "," +
            num(kLoanMonths[2]) + "],\"interest_only_months\":" + num(kInterestOnlyMonths) + ",\"limit\":{\"tickets\":" + num(kBankBaseTickets) + ",\"tickets_per_point\":" + num(kBankTicketsPerPoint) + ",\"gross_pct\":" + num(kBankGrossPct) +
            "},\"least_tickets\":" + num(kLeastLoanTickets) + ",\"margin_bp\":[" + num(kMarginBp) + "," + num(kMarginNameBp) + "," + num(kMarginDebtBp) + "],\"highest_bp\":" + num(kHighestRateBp) + ",\"most_debt_pct\":" + num(kDebtMostPct) + "},\"owners\":{\"reserve_years\":" + num(kReserveYears) +
            ",\"reserve_films\":" + num(kReserveFilms) + ",\"pct\":" + num(kOwnersPct) + ",\"spending_pct\":" + num(kSpendingPct) + "},\"rivals\":{\"closes_after_days\":" + num(kOwesTooLongDays) + ",\"loan_months\":" + num(kNpcLoanMonths) + ",\"open_loans\":" +
            num(kNpcOpenLoans) + ",\"ambition_risk\":" + num(kAmbitionRisk) + ",\"least_share_bp\":" + num(kLeastShareBp) + ",\"in_works\":[" + num(kMegasInWorks) + "," + num(kLargeInWorks) + "],\"rich_films\":" + num(kRichFilms) + ",\"owners_give_up\":[" + num(kPatienceFilms) + "," + num(kPatienceFailed) + "," + num(kPatienceDisasters) + "," + num(kGiveUpPct) +
            "],\"wealthy_new\":[" + num(kWealthyPct) + "," + num(kWealthyTimes) + "],\"sizes_pct\":[" + sizes + "]},\"player_closes\":\"never\"}";
        Sql ins(conn, "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
        ins.i(kRuleStudioEconomy).t("studio_economy").t(kStudioEconomyVersion).t("provisional").t(core::hash::to_hex64(core::hash::fnv1a64(config))).t(config);
        return ins.exec(error_message);
    }
}
