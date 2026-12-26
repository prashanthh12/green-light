#ifndef GREENLIGHT_APPLICATION_CAREER_STUDIO_ECONOMY_H
#define GREENLIGHT_APPLICATION_CAREER_STUDIO_ECONOMY_H

#include "studio_operations.h"
#include "studio_rules.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/**
 * T7.2 the economy of a studio (ADR 0027). Every value here is PROVISIONAL.
 *
 * - Running costs: offices cost the same for every studio of a country, staff
 *   follows the films it made in the last three years. Paid on the first of
 *   every month. What cannot be paid is owed and paid as soon as there is money.
 * - Loans: the bank lends up to a limit that follows the studio's name and what
 *   cinemas took for its films. The rate is the country's inflation and a
 *   margin. The first year costs only interest, then come equal monthly parts.
 * - Owners: rival studios keep money for some years of work, and each January
 *   the owners take a part of the rest. The player decides on their own.
 * - A rival that owes money for half a year and has nothing in the works
 *   closes. The player's studio never does (ADR 0009, still open).
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRuleStudioEconomy = 33;
    inline constexpr const char* kStudioEconomyVersion = "t7-economy-1";

    // ------------------------------------------------------------ running costs, a month
    inline constexpr std::int64_t kOfficeTickets = 600;       // at the career's size of money, less in small countries
    inline constexpr std::int64_t kStaffBp = 100;             // of the film budgets of a usual year
    inline constexpr std::int64_t kStaffYears = 3;            // a usual year: the average of the last three

    struct RunningCosts
    {
        std::int64_t office_minor = 0;
        std::int64_t staff_minor = 0;
        std::int64_t films_a_year_minor = 0;                  // budgets of a usual year
        std::int64_t total() const noexcept { return office_minor + staff_minor; }
    };
    bool running_costs(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t now, RunningCosts& out, std::string* error_message);

    // ------------------------------------------------------------ the bank
    inline constexpr std::array<std::int64_t, 3> kLoanMonths = {24, 36, 60};
    inline constexpr std::int64_t kInterestOnlyMonths = 12;
    inline constexpr std::int64_t kBankBaseTickets = 10'000, kBankTicketsPerPoint = 30; // for the name of a studio
    inline constexpr std::int64_t kBankGrossPct = 30;         // of what cinemas took for its films in a usual year of the last three
    inline constexpr std::int64_t kLeastLoanTickets = 2'000;
    inline constexpr std::int64_t kMarginBp = 200, kMarginNameBp = 400, kMarginDebtBp = 400; // on top of inflation; the last two at worst
    inline constexpr std::int64_t kHighestRateBp = 6'000;
    inline constexpr std::int64_t kDebtMostPct = 200;         // of what was borrowed; no interest beyond that, however late the payments are

    /** Interest a year for a studio of this name that owes this part of its limit. */
    std::int64_t loan_rate_bp(std::int64_t inflation_bp, std::int64_t reputation, std::int64_t owed_minor, std::int64_t limit_minor) noexcept;
    /** What is still owed after the part of this month when everything was paid on time. */
    std::int64_t loan_planned_balance(std::int64_t amount_minor, std::int64_t parts, std::int64_t parts_done) noexcept;

    struct BankView
    {
        std::int64_t limit_minor = 0;                         // for all loans together
        std::int64_t owed_minor = 0;                          // loans and unpaid bills
        std::int64_t free_minor = 0;                          // what it would still lend
        std::int64_t least_minor = 0;
        std::int64_t reputation = 0, inflation_bp = 0;
        std::string problem;                                  // why it lends nothing
    };
    bool bank_view(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t now, BankView& out, std::string* error_message);

    struct LoanQuote
    {
        std::int64_t amount_minor = 0, months = 0, rate_bp = 0;
        std::int64_t interest_month_minor = 0;                // while only interest is paid
        std::int64_t part_minor = 0;                          // each monthly part after that, without interest
        std::int64_t interest_total_minor = 0;
        std::int64_t first_part_at = 0, ends_at = 0;
    };
    LoanQuote loan_quote(const BankView& bank, std::int64_t now, std::int64_t amount_minor, std::int64_t months);

    OpResult op_take_loan(StudioContext& ctx, std::int64_t actor, std::int64_t amount_minor, std::int64_t months);
    /** Pays back a part before its time, or everything when `amount_minor` is 0. */
    OpResult op_repay_loan(StudioContext& ctx, std::int64_t actor, std::int64_t loan_id, std::int64_t amount_minor);

    // ------------------------------------------------------------ the owners
    inline constexpr std::int64_t kReserveYears = 2;          // of its usual spending a rival keeps
    inline constexpr std::int64_t kReserveFilms = 4;          // and at least this many of its smallest films
    inline constexpr std::int64_t kOwnersPct = 60;            // of the rest, every January
    inline constexpr std::int64_t kSpendingPct = 190;         // people, advertising and all the rest, of the production budgets
    OpResult op_pay_owners(StudioContext& ctx, std::int64_t actor, std::int64_t amount_minor);

    // ------------------------------------------------------------ rivals
    inline constexpr std::int64_t kOwesTooLongDays = 180;     // with nothing in the works: the studio closes
    inline constexpr std::int64_t kNpcLoanMonths = 36, kNpcOpenLoans = 2;
    inline constexpr std::int64_t kAmbitionRisk = 5'000;      // such a studio borrows for a film one size larger after a success
    inline constexpr std::int64_t kRichFilms = 12;            // who can pay for this many of its usual films plans one more at a time, unless all of last year's flopped
    // Owners give up on a studio that only makes films when this many of its last six failed. It finishes what is in production and then closes.
    inline constexpr std::int64_t kPatienceFilms = 6, kPatienceFailed = 5, kPatienceDisasters = 4;
    inline constexpr std::int64_t kGiveUpPct = 15;            // the chance of it, every January
    inline constexpr std::int64_t kWealthyPct = 30, kWealthyTimes = 6; // some new studios begin with much more money
    inline constexpr std::int64_t kLeastShareBp = 4'000;      // of its free money even a careful rival puts into one film
    inline constexpr std::int64_t kMegasInWorks = 2, kLargeInWorks = 3; // no rival has more mega films, or more tentpole and mega films together, in the works
    /** How often a rival makes a film of the largest size it can pay for (micro ... mega), one size smaller, two, three. */
    inline constexpr std::array<std::array<std::int64_t, 4>, 6> kSizeMixPct = {{{100, 0, 0, 0}, {85, 15, 0, 0}, {75, 25, 0, 0}, {50, 35, 15, 0}, {40, 30, 20, 10}, {35, 30, 20, 15}}};
    /** A rival asks its bank for what is missing; nothing happens when the bank would not lend that much. */
    bool npc_borrow(StudioContext& ctx, std::int64_t company_id, std::int64_t missing_minor, bool& borrowed, std::string* error_message);

    // ------------------------------------------------------------ called by the calendar (long_term.cpp)
    /** The first of a month: offices, staff, interest and the parts of loans of every studio. */
    bool studios_pay_their_month(StudioContext& ctx, std::string* error_message);
    /**
     * The first of January: rivals pay back loans they no longer need, then their owners take what is neither needed for two years nor for a film
     * one size larger than the last ones. Some give up on a studio that only fails.
     */
    bool owners_take_profit(StudioContext& ctx, std::string* error_message);
    /** Whether the owners have decided to close this studio. */
    bool studio_is_closing(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, bool& out, std::string* error_message);
    /** Whether the audience of a country (tickets a year) can carry films of this size made by its own studios. */
    bool home_carries(std::int64_t scale, std::int64_t home_tickets, BudgetTier tier) noexcept;
    /** A studio that closes: the bank takes what it is owed, the owners the rest. What is missing the bank loses. */
    bool settle_debts(StudioContext& ctx, std::int64_t company_id, std::string* error_message);

    // ------------------------------------------------------------ for the finance page
    struct LoanRow
    {
        std::int64_t id = 0, amount_minor = 0, balance_minor = 0, rate_bp = 0, taken_at = 0, first_part_at = 0, ends_at = 0, interest_minor = 0, overdue_minor = 0;
        std::int64_t next_minor = 0;                          // what the bank takes on the first of next month
        std::string status;
        std::optional<std::int64_t> closed_at;
    };
    struct StudioMoney
    {
        std::string currency;
        std::int64_t cash_minor = 0, available_minor = 0;
        RunningCosts costs;
        std::int64_t unpaid_minor = 0;
        std::optional<std::int64_t> unpaid_since;
        BankView bank;
        std::vector<LoanRow> loans;                           // open ones first
        std::vector<LoanQuote> quotes;                        // for the asked amount, one for each length
        std::int64_t owners_minor = 0;                        // taken out so far
        std::int64_t owners_most_minor = 0;                   // what they could take now
        std::string owners_problem;
    };
    bool studio_money(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t now, std::int64_t amount_minor, StudioMoney& out, std::string* error_message);

    /** What the bank takes on the first of a month if every payment before is made in time (T7.3, the forecast). */
    struct LoanPayment
    {
        std::int64_t loan_id = 0, at = 0, interest_minor = 0, part_minor = 0;
        std::int64_t total() const noexcept { return interest_minor + part_minor; }
    };
    /** All payments for the open loans of a studio up to and including `until`, the earliest first. */
    bool loan_payments(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t now, std::int64_t until, std::vector<LoanPayment>& out, std::string* error_message);

    /** One-time and idempotent: the rule itself. */
    bool ensure_studio_economy(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
