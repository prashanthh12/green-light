#include "career_ledger.h"

#include "sql_query.h"

#include <limits>

namespace greenlight::persistence::career
{
    namespace
    {
        using sqlite::SqliteConnection;

        constexpr const char* kInsufficient = "insufficient_funds: ";

        bool fail(std::string* error_message, std::string msg)
        {
            if (error_message != nullptr) *error_message = std::move(msg);
            return false;
        }

        struct ChartEntry
        {
            const char* code;
            const char* name;
            const char* kind;
        };

        constexpr ChartEntry kChart[] = {
            {kAccountCash, "Cash", "asset"},
            {kAccountEquity, "Owner equity", "equity"},
            {kAccountTalentFees, "Talent fees", "expense"},
            {kAccountProduction, "Production costs", "expense"},
            {kAccountMarketing, "Marketing", "expense"},
            {kAccountDevelopment, "Development costs", "expense"},
            {kAccountFxClearing, "FX clearing", "asset"},
            {kAccountTheatricalRevenue, "Theatrical receipts", "revenue"},
            {kAccountDistributionRevenue, "Distribution commission", "revenue"},
            {kAccountExhibitionRevenue, "Exhibition revenue", "revenue"},
            {kAccountAwardPrizes, "Award prizes", "revenue"},
            {kAccountAwards, "Awards and festivals", "expense"},
            {kAccountTechnologyRevenue, "Technology licensing", "revenue"},
            {kAccountFormats, "Premium formats", "expense"},
            {kAccountEditions, "Restorations and new editions", "expense"},
            {kAccountStreamingRevenue, "Streaming licences", "revenue"},
            {kAccountSubscriptions, "Subscriptions", "revenue"},
            {kAccountContentLicences, "Content licences", "expense"},
            {kAccountPlatformOperations, "Platform operations", "expense"},
            {kAccountTelevisionRights, "TV rights", "revenue"},
            {kAccountMusicRights, "Music rights", "revenue"},
            {kAccountMerchandiseRights, "Merchandise rights", "revenue"},
            {kAccountCrossovers, "Characters lent to other studios", "revenue"},
            {kAccountPartnersPaid, "Paid by partners", "revenue"},
            {kAccountPartnerIncome, "Income from films of partners", "revenue"},
            {kAccountPartnersPart, "Partners' part of the income", "expense"},
            {kAccountPartnerCosts, "Films of partners", "expense"},
            {kAccountEffects, "Visual effects", "expense"},
            {kAccountFilmShares, "Film shares", "expense"},
            {kAccountEffectsRevenue, "Effects work", "revenue"},
            {kAccountCompanySales, "Company sales", "revenue"},
            {kAccountRightsPurchases, "Film rights bought", "expense"},
            {kAccountCompanyOperations, "Company operations", "expense"},
            {kAccountBankLoans, "Bank loans", "liability"},
            {kAccountUnpaidBills, "Unpaid bills", "liability"},
            {kAccountOwners, "Profit to the owners", "equity"},
            {kAccountInterest, "Interest on loans", "expense"},
            {kAccountRunningCosts, "Offices and staff", "expense"},
            {kAccountOwnedCompanies, "Owned companies", "asset"},
            {kAccountSnacks, "Snacks and drinks", "revenue"},
            {kAccountCompanyProfit, "Profit of owned companies", "revenue"},
            {kAccountCompanyGainOnSale, "Gain on a company sold", "revenue"},
            {kAccountCompanyLosses, "Losses of owned companies", "expense"},
            {kAccountCompanyLossOnSale, "Loss on a company sold", "expense"},
        };

        const ChartEntry* chart_entry(const std::string& code)
        {
            for (const ChartEntry& c : kChart)
            {
                if (code == c.code) return &c;
            }
            return nullptr;
        }

        bool checked_add(std::int64_t a, std::int64_t b, std::int64_t& out)
        {
            if ((b > 0 && a > std::numeric_limits<std::int64_t>::max() - b) ||
                (b < 0 && a < std::numeric_limits<std::int64_t>::min() - b))
            {
                return false;
            }
            out = a + b;
            return true;
        }
    }

    bool is_insufficient_funds(const std::string& error_message) noexcept
    {
        return error_message.rfind(kInsufficient, 0) == 0;
    }

    bool ensure_account(SqliteConnection& conn, std::int64_t company_id, const std::string& currency_code,
                        const std::string& code, std::int64_t& out_id, std::string* error_message)
    {
        {
            Sql q(conn, "SELECT id FROM account WHERE company_id=? AND currency_code=? AND code=?;");
            q.i(company_id).t(currency_code).t(code);
            if (q.next())
            {
                out_id = q.col_i(0);
                return true;
            }
            if (!q.ok()) return q.fail_into(error_message);
        }
        const ChartEntry* entry = chart_entry(code);
        if (entry == nullptr) return fail(error_message, "Unknown account code " + code + ".");
        Sql ins(conn, "INSERT INTO account(company_id,currency_code,code,name,kind) VALUES(?,?,?,?,?);");
        ins.i(company_id).t(currency_code).t(code).t(entry->name).t(entry->kind);
        if (!ins.exec(error_message)) return false;
        out_id = last_insert_id(conn);
        return true;
    }

    bool post_entry(SqliteConnection& conn, const LedgerPosting& p, std::int64_t* out_entry_id, std::string* error_message)
    {
        if (p.lines.size() < 2U) return fail(error_message, "A journal entry needs at least two lines.");
        if (p.source_key.empty()) return fail(error_message, "A journal entry needs a source key.");
        std::int64_t debits = 0;
        std::int64_t credits = 0;
        for (const LedgerLine& l : p.lines)
        {
            const bool one_sided = (l.debit_minor > 0 && l.credit_minor == 0) || (l.credit_minor > 0 && l.debit_minor == 0);
            if (!one_sided) return fail(error_message, "Each journal line must be a positive debit or a positive credit.");
            if (!checked_add(debits, l.debit_minor, debits) || !checked_add(credits, l.credit_minor, credits))
            {
                return fail(error_message, "Journal amounts overflow.");
            }
        }
        if (debits != credits) return fail(error_message, "Journal entry is not balanced.");

        Sql entry(conn,
            "INSERT INTO journal_entry(company_id,currency_code,source_key,business_group,memo,at_minute) VALUES(?,?,?,?,?,?);");
        entry.i(p.company_id).t(p.currency_code).t(p.source_key).t(p.business_group).t(p.memo).i(p.at_minute);
        if (!entry.exec(error_message))
        {
            // The table refuses a second entry with the same key; say so in plain words.
            Sql dup(conn, "SELECT 1 FROM journal_entry WHERE source_key=?;");
            dup.t(p.source_key);
            return dup.next() ? fail(error_message, "Source key " + p.source_key + " was already posted.") : false;
        }
        const std::int64_t entry_id = last_insert_id(conn);

        std::int64_t line_no = 1;
        for (const LedgerLine& l : p.lines)
        {
            std::int64_t account_id = 0;
            if (!ensure_account(conn, p.company_id, p.currency_code, l.account_code, account_id, error_message)) return false;
            Sql line(conn,
                "INSERT INTO journal_line(entry_id,line_no,account_id,company_id,currency_code,debit_minor,credit_minor) "
                "VALUES(?,?,?,?,?,?,?);");
            line.i(entry_id).i(line_no++).i(account_id).i(p.company_id).t(p.currency_code).i(l.debit_minor).i(l.credit_minor);
            if (!line.exec(error_message)) return false;
        }
        Sql post(conn, "UPDATE journal_entry SET state='posted' WHERE id=?;");
        post.i(entry_id);
        if (!post.exec(error_message)) return false;
        if (out_entry_id != nullptr) *out_entry_id = entry_id;
        return true;
    }

    bool account_balance(SqliteConnection& conn, std::int64_t company_id, const std::string& currency_code,
                         const std::string& code, std::int64_t& out_minor, std::string* error_message)
    {
        Sql q(conn,
            "SELECT COALESCE((SELECT t.balance_minor FROM account a JOIN account_total t ON t.account_id=a.id WHERE a.company_id=? AND a.currency_code=? AND a.code=?),0);");
        q.i(company_id).t(currency_code).t(code);
        return q.one(out_minor, error_message);
    }

    bool cash_balance(SqliteConnection& conn, std::int64_t company_id, const std::string& currency_code,
                      std::int64_t& out_minor, std::string* error_message)
    {
        return account_balance(conn, company_id, currency_code, kAccountCash, out_minor, error_message);
    }

    bool open_commitments(SqliteConnection& conn, std::int64_t company_id, const std::string& currency_code,
                          std::int64_t& out_minor, std::string* error_message)
    {
        Sql q(conn, "SELECT COALESCE(sum(remaining_minor),0) FROM commitment WHERE company_id=? AND currency_code=? AND status='open';");
        q.i(company_id).t(currency_code);
        return q.one(out_minor, error_message);
    }

    bool available_cash(SqliteConnection& conn, std::int64_t company_id, const std::string& currency_code,
                        std::int64_t& out_minor, std::string* error_message)
    {
        std::int64_t cash = 0;
        std::int64_t committed = 0;
        if (!cash_balance(conn, company_id, currency_code, cash, error_message) ||
            !open_commitments(conn, company_id, currency_code, committed, error_message))
        {
            return false;
        }
        out_minor = cash - committed;
        return true;
    }

    bool find_commitment(SqliteConnection& conn, const std::string& source_key, std::optional<std::int64_t>& out_id,
                         std::int64_t* out_remaining, std::string* error_message)
    {
        out_id.reset();
        Sql q(conn, "SELECT id,remaining_minor FROM commitment WHERE source_key=? AND status='open';");
        q.t(source_key);
        if (q.next())
        {
            out_id = q.col_i(0);
            if (out_remaining != nullptr) *out_remaining = q.col_i(1);
            return true;
        }
        return q.ok() ? true : q.fail_into(error_message);
    }

    bool pay_expense(SqliteConnection& conn, std::int64_t company_id, const std::string& currency_code,
                     const std::string& expense_code, std::int64_t amount_minor, const std::string& source_key,
                     const std::string& business_group, const std::string& memo, std::int64_t at_minute,
                     std::optional<std::int64_t> from_commitment, std::int64_t* out_entry_id, std::string* error_message)
    {
        if (amount_minor <= 0) return fail(error_message, "Payment amount must be positive.");
        std::int64_t drawn = 0;
        if (from_commitment.has_value())
        {
            Sql q(conn, "SELECT remaining_minor,company_id,currency_code FROM commitment WHERE id=? AND status='open';");
            q.i(*from_commitment);
            if (!q.next()) return q.ok() ? fail(error_message, "Commitment is not open.") : q.fail_into(error_message);
            if (q.col_i(1) != company_id || q.col_t(2) != currency_code)
            {
                return fail(error_message, "Commitment belongs to another company or currency.");
            }
            drawn = q.col_i(0) < amount_minor ? q.col_i(0) : amount_minor;
        }
        // The undrawn part must come out of uncommitted cash.
        std::int64_t available = 0;
        if (!available_cash(conn, company_id, currency_code, available, error_message)) return false;
        if (amount_minor - drawn > available)
        {
            return fail(error_message, std::string(kInsufficient) + "available cash cannot cover " + memo + ".");
        }
        std::int64_t cash = 0;
        if (!cash_balance(conn, company_id, currency_code, cash, error_message)) return false;
        if (amount_minor > cash) return fail(error_message, std::string(kInsufficient) + "cash cannot cover " + memo + ".");

        LedgerPosting p;
        p.company_id = company_id;
        p.currency_code = currency_code;
        p.source_key = source_key;
        p.business_group = business_group;
        p.memo = memo;
        p.at_minute = at_minute;
        p.lines.push_back({expense_code, amount_minor, 0});
        p.lines.push_back({kAccountCash, 0, amount_minor});
        if (!post_entry(conn, p, out_entry_id, error_message)) return false;

        if (drawn > 0)
        {
            Sql upd(conn, "UPDATE commitment SET remaining_minor=remaining_minor-? WHERE id=?;");
            upd.i(drawn).i(*from_commitment);
            if (!upd.exec(error_message)) return false;
        }
        return true;
    }

    bool create_commitment(SqliteConnection& conn, std::int64_t company_id, std::optional<std::int64_t> project_id,
                           const std::string& source_key, const std::string& currency_code, std::int64_t amount_minor,
                           std::int64_t at_minute, std::int64_t& out_id, std::string* error_message)
    {
        if (amount_minor < 0) return fail(error_message, "Commitment amount must not be negative.");
        std::int64_t available = 0;
        if (!available_cash(conn, company_id, currency_code, available, error_message)) return false;
        if (amount_minor > available)
        {
            return fail(error_message, std::string(kInsufficient) + "the studio cannot commit this amount.");
        }
        Sql ins(conn,
            "INSERT INTO commitment(company_id,project_id,source_key,currency_code,amount_minor,remaining_minor,status,created_at) "
            "VALUES(?,?,?,?,?,?,'open',?);");
        ins.i(company_id).opt(project_id).t(source_key).t(currency_code).i(amount_minor).i(amount_minor).i(at_minute);
        if (!ins.exec(error_message)) return false;
        out_id = last_insert_id(conn);
        return true;
    }

    bool close_commitment(SqliteConnection& conn, std::int64_t commitment_id, bool settled, std::int64_t at_minute,
                          std::string* error_message)
    {
        Sql upd(conn, "UPDATE commitment SET remaining_minor=0,status=?,closed_at=? WHERE id=? AND status='open';");
        upd.t(settled ? "settled" : "released").i(at_minute).i(commitment_id);
        if (!upd.exec(error_message)) return false;
        if (rows_changed(conn) != 1) return fail(error_message, "Commitment was not open.");
        return true;
    }
}
