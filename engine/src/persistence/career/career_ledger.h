#ifndef GREENLIGHT_PERSISTENCE_CAREER_CAREER_LEDGER_H
#define GREENLIGHT_PERSISTENCE_CAREER_CAREER_LEDGER_H

#include "../sqlite/sqlite_connection.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace greenlight::persistence::career
{
    /**
     * Double-entry ledger and cash commitments (TDD §15, DDD §11, ADR 0006 §2).
     *
     * Every function runs inside the caller's write transaction. A journal
     * entry belongs to one company and one currency, is inserted as a draft,
     * checked for balance with checked arithmetic and posted in the same
     * transaction; posted entries are immutable (migration 002 triggers).
     * A source key can be used once, so a retried payment cannot post twice.
     */

    inline constexpr const char* kAccountCash = "1000";
    inline constexpr const char* kAccountEquity = "3000";
    inline constexpr const char* kAccountTalentFees = "5100";
    inline constexpr const char* kAccountProduction = "5200";
    inline constexpr const char* kAccountMarketing = "5300";
    inline constexpr const char* kAccountDevelopment = "5400";
    // T4 theatrical accounts (ADR 0008)
    inline constexpr const char* kAccountFxClearing = "1900";
    inline constexpr const char* kAccountTheatricalRevenue = "4100";
    inline constexpr const char* kAccountDistributionRevenue = "4200";
    inline constexpr const char* kAccountExhibitionRevenue = "4300";
    // T6.4 awards and festivals (ADR 0010)
    inline constexpr const char* kAccountAwardPrizes = "4400";
    inline constexpr const char* kAccountAwards = "5500";
    // T6.1 premium formats (ADR 0011)
    inline constexpr const char* kAccountTechnologyRevenue = "4500";
    inline constexpr const char* kAccountFormats = "5600";
    // T6.2 streaming licences (ADR 0012)
    inline constexpr const char* kAccountEditions = "5650"; // T6.5: restorations, director's cuts and dubs
    inline constexpr const char* kAccountStreamingRevenue = "4600";
    inline constexpr const char* kAccountSubscriptions = "4700";
    inline constexpr const char* kAccountContentLicences = "5700";
    inline constexpr const char* kAccountPlatformOperations = "5800";
    // T6.2 television, music and merchandise rights (ADR 0013)
    inline constexpr const char* kAccountTelevisionRights = "4810";
    inline constexpr const char* kAccountMusicRights = "4820";
    // 4830 was "Remake rights" until T7.2; older books keep it
    inline constexpr const char* kAccountMerchandiseRights = "4840";
    inline constexpr const char* kAccountCrossovers = "4850"; // T6.3: characters lent to another studio
    // T6.10 visual effects (ADR 0024)
    inline constexpr const char* kAccountEffects = "5250";
    inline constexpr const char* kAccountEffectsRevenue = "4550";
    inline constexpr const char* kAccountFilmShares = "5150"; // T7.7: what directors and leads get of a film (ADR 0032)
    // T7.19 films of two studios (ADR 0042)
    inline constexpr const char* kAccountPartnersPaid = "4870";    // the lead: the partner's part of the costs
    inline constexpr const char* kAccountPartnerIncome = "4880";   // the partner: its part of the income
    inline constexpr const char* kAccountPartnersPart = "5160";    // the lead: what the partner gets of the income
    inline constexpr const char* kAccountPartnerCosts = "5170";    // the partner: its part of the costs
    inline constexpr const char* kAccountCompanySales = "4900";
    inline constexpr const char* kAccountRightsPurchases = "5900";
    inline constexpr const char* kAccountCompanyOperations = "5950";
    // T7.2 the economy of a studio (ADR 0027)
    inline constexpr const char* kAccountBankLoans = "2100";   // always what is still owed (loan.balance_minor)
    inline constexpr const char* kAccountUnpaidBills = "2200"; // offices and staff of past months (studio_finance.unpaid_minor)
    inline constexpr const char* kAccountOwners = "3100";      // profit the owners took out
    inline constexpr const char* kAccountInterest = "5960";
    inline constexpr const char* kAccountRunningCosts = "5970";
    // T7.4 owned businesses (ADR 0029)
    inline constexpr const char* kAccountOwnedCompanies = "1500";   // what they cost, with everything put in since
    inline constexpr const char* kAccountSnacks = "4310";
    inline constexpr const char* kAccountCompanyProfit = "4750";
    inline constexpr const char* kAccountCompanyGainOnSale = "4760";
    inline constexpr const char* kAccountCompanyLosses = "5980";    // paid by the owner
    inline constexpr const char* kAccountCompanyLossOnSale = "5990";

    /** Returns the account id, creating a known chart-of-accounts code on first use. */
    bool ensure_account(sqlite::SqliteConnection& conn, std::int64_t company_id, const std::string& currency_code,
                        const std::string& code, std::int64_t& out_id, std::string* error_message);

    struct LedgerLine
    {
        std::string account_code;
        std::int64_t debit_minor = 0;
        std::int64_t credit_minor = 0;
    };

    struct LedgerPosting
    {
        std::int64_t company_id = 0;
        std::string currency_code;
        std::string source_key;     // unique business key
        std::string business_group; // e.g. project:12
        std::string memo;
        std::int64_t at_minute = 0;
        std::vector<LedgerLine> lines;
    };

    /** Validates, inserts, balance-checks and posts one entry. */
    bool post_entry(sqlite::SqliteConnection& conn, const LedgerPosting& posting, std::int64_t* out_entry_id, std::string* error_message);

    /** Posted balance (debits - credits) of one account code; 0 if the account does not exist yet. */
    bool account_balance(sqlite::SqliteConnection& conn, std::int64_t company_id, const std::string& currency_code,
                         const std::string& code, std::int64_t& out_minor, std::string* error_message);

    bool cash_balance(sqlite::SqliteConnection& conn, std::int64_t company_id, const std::string& currency_code,
                      std::int64_t& out_minor, std::string* error_message);

    /** Sum of remaining amounts of open commitments. */
    bool open_commitments(sqlite::SqliteConnection& conn, std::int64_t company_id, const std::string& currency_code,
                          std::int64_t& out_minor, std::string* error_message);

    /** Cash minus open commitments: what a new obligation may use. */
    bool available_cash(sqlite::SqliteConnection& conn, std::int64_t company_id, const std::string& currency_code,
                        std::int64_t& out_minor, std::string* error_message);

    /**
     * Pays an expense from cash (debit expense, credit cash). `from_commitment`
     * draws the same amount from that open commitment first (reserved money);
     * otherwise the payment must fit in available cash. Fails with
     * "insufficient_funds:" prefix when cash cannot cover it.
     */
    bool pay_expense(sqlite::SqliteConnection& conn, std::int64_t company_id, const std::string& currency_code,
                     const std::string& expense_code, std::int64_t amount_minor, const std::string& source_key,
                     const std::string& business_group, const std::string& memo, std::int64_t at_minute,
                     std::optional<std::int64_t> from_commitment, std::int64_t* out_entry_id, std::string* error_message);

    /** Reserves cash. Fails with "insufficient_funds:" when available cash is too low. */
    bool create_commitment(sqlite::SqliteConnection& conn, std::int64_t company_id, std::optional<std::int64_t> project_id,
                           const std::string& source_key, const std::string& currency_code, std::int64_t amount_minor,
                           std::int64_t at_minute, std::int64_t& out_id, std::string* error_message);

    /** Closes an open commitment: settled (fully used) or released (remainder freed). */
    bool close_commitment(sqlite::SqliteConnection& conn, std::int64_t commitment_id, bool settled, std::int64_t at_minute,
                          std::string* error_message);

    bool find_commitment(sqlite::SqliteConnection& conn, const std::string& source_key, std::optional<std::int64_t>& out_id,
                         std::int64_t* out_remaining, std::string* error_message);

    /** True when the message came from a funds check (so callers can map it to an error code). */
    bool is_insufficient_funds(const std::string& error_message) noexcept;
}

#endif
