#ifndef GREENLIGHT_APPLICATION_CAREER_FINANCE_REPORTS_H
#define GREENLIGHT_APPLICATION_CAREER_FINANCE_REPORTS_H

#include "studio_operations.h"

#include "../../persistence/career/career_queries.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

/**
 * T7.3 the Finances pages (ADR 0028): what the studio earned and spent, film by
 * film and month by month, what it has agreed to pay and will be paid, and a
 * forecast. Everything is read from the books and the contracts; nothing here
 * writes, so careers need no upgrade. Only the player's own studio is ever read.
 *
 * Two ways to look at one booking:
 * - its result: what it adds to or takes from the profit (income minus costs)
 * - its cash: the money that moved. Loans, money from and to the owners move
 *   cash without being income or a cost; a bill that waits is a cost already.
 */
namespace greenlight::application::career
{
    enum class FinanceKind : std::uint8_t
    {
        Income = 0,
        Expense = 1,
        Funding = 2 // the owners, the bank, and companies bought and sold
    };

    /** A line of the reports. Lines with the same section stand together. */
    struct FinanceLine
    {
        const char* code;
        const char* section;
        const char* name;
        const char* section_name;
        FinanceKind kind;
    };
    inline constexpr std::size_t kFinanceLines = 62;
    extern const std::array<FinanceLine, kFinanceLines> kFinanceLineTable;

    // ------------------------------------------------------------ the forecast: PROVISIONAL (ADR 0028), shown only, never stored
    inline constexpr const char* kFinanceForecastVersion = "t7-forecast-1";
    inline constexpr std::int32_t kForecastMonths = 12;       // the rest of this month is the first
    inline constexpr std::int64_t kUsualReturnPct = 80;       // of its costs a usual film gets back from cinemas (measured: the median of 2,332 films is 79)
    inline constexpr std::int64_t kUsualReturnFilms = 2;      // counted as so many films beside the studio's own
    inline constexpr std::int64_t kReturnFilms = 5;           // its own last films that count
    inline constexpr std::int64_t kReturnMostPct = 200;       // a lucky film counts at most so much
    /** What cinemas pay in each week after the first day, of all they will pay (bp; measured over 150 runs). */
    inline constexpr std::array<std::int64_t, 16> kReceiptWeekBp = {1310, 1510, 1290, 1080, 880, 730, 630, 560, 450, 360, 310, 250, 210, 160, 140, 130};

    struct FinanceAmount
    {
        const FinanceLine* line = nullptr;
        std::int64_t result_minor = 0;   // income is positive, a cost negative
        std::int64_t cash_in_minor = 0;
        std::int64_t cash_out_minor = 0;
        std::int64_t before_minor = 0;   // the result in the time compared with
    };

    struct FinanceBucket
    {
        std::int64_t from_at = 0, to_at = 0; // the end is exclusive
        std::int64_t income_minor = 0, expense_minor = 0;
        std::int64_t cash_in_minor = 0, cash_out_minor = 0, cash_end_minor = 0;
        std::vector<std::pair<const char*, std::int64_t>> sections; // results, in the order of the lines
    };

    struct FinanceShare
    {
        std::int64_t id = 0; // a film (0: no film) or a country
        std::string name;
        std::int64_t income_minor = 0, expense_minor = 0;
    };

    /** What people paid for tickets and who got which part of it, in the studio's money at the rates of the day. The parts add up to the whole. */
    struct TicketMoney
    {
        std::int64_t gross_minor = 0, tax_minor = 0, cinemas_minor = 0, distributors_minor = 0, studio_minor = 0;
    };

    struct FinanceMonth
    {
        std::int64_t from_at = 0;
        std::int64_t income_minor = 0, expense_minor = 0;
    };

    /** Departments whose cost is agreed before it is paid: people, the three stages, money for problems, effects, advertising. */
    inline constexpr std::size_t kPlannedParts = 7;
    struct PlannedPart
    {
        const char* code;
        const char* name;
    };
    extern const std::array<PlannedPart, kPlannedParts> kPlannedPartTable;

    struct FinanceReport
    {
        std::string currency;
        std::string step;                          // "day", "month" or "year": the width of a bucket
        std::int64_t from_at = 0, to_at = 0;       // the end is exclusive
        std::int64_t before_from_at = 0, before_to_at = 0;
        bool has_before = false;                   // the studio already had books then
        std::int64_t income_minor = 0, expense_minor = 0;
        std::int64_t income_before_minor = 0, expense_before_minor = 0;
        std::int64_t cash_start_minor = 0, cash_end_minor = 0, cash_in_minor = 0, cash_out_minor = 0;
        std::vector<FinanceBucket> buckets;
        std::vector<FinanceAmount> lines;          // only those with a figure, in the order of the table
        std::vector<FinanceShare> films;           // most income first
        std::vector<FinanceShare> countries;       // what cinemas of a country paid, most first
        TicketMoney tickets;                       // settled in this time
    };

    struct FilmFinance
    {
        std::int64_t project_id = 0, movie_id = 0;
        std::string title, genre, stage, verdict;
        std::optional<std::int64_t> released_at;
        std::int64_t budget_minor = 0;
        std::int64_t gross_minor = 0;              // what people paid at the ticket office, in the studio's money at the rates of the day
        std::int64_t cinemas_minor = 0, income_minor = 0, cost_minor = 0;
        std::int64_t set_aside_minor = 0;          // reserved, not paid yet
        std::array<std::int64_t, kPlannedParts> planned{}, paid{}; // what was agreed, and what was paid for it until now
        std::optional<std::int64_t> even_at;       // the day it had earned its costs back
        std::int64_t planned_minor() const noexcept { return sum_of(planned); }
        std::int64_t paid_minor() const noexcept { return sum_of(paid); }
        static std::int64_t sum_of(const std::array<std::int64_t, kPlannedParts>& parts) noexcept
        {
            std::int64_t sum = 0;
            for (const std::int64_t p : parts) sum += p;
            return sum;
        }
        std::int64_t profit_minor() const noexcept { return income_minor - cost_minor; }
    };

    struct FilmFinanceDetail
    {
        FilmFinance film;
        std::vector<FinanceAmount> lines;
        std::vector<std::pair<std::int64_t, std::int64_t>> total; // the end of each month, and income minus costs up to then
        std::vector<FinanceShare> countries;
        TicketMoney tickets;
    };

    /** Something that will be paid, or that somebody will pay the studio. */
    struct FinanceDue
    {
        std::string kind;                          // fee, share, budget, reserve, effects, campaign, prints, bills, loan, loan_rest, partner, streaming, television, music, merchandise, bonus
        bool incoming = false;
        bool certain = true;                       // a bonus and money for problems may never be paid
        bool set_aside = false;                    // already reserved from the studio's cash
        std::optional<std::int64_t> due_at;        // the first payment
        std::int64_t last_at = 0;                  // and the last, when there are more
        std::int64_t payments = 1;
        std::int64_t amount_minor = 0;             // all of them together
        std::int64_t project_id = 0;
        std::string film, party, detail;
    };

    struct ForecastMonth
    {
        std::int64_t from_at = 0, to_at = 0;       // the end is exclusive
        std::int64_t agreed_in_minor = 0, agreed_out_minor = 0, running_minor = 0, loans_minor = 0;
        std::int64_t cinemas_minor = 0, royalties_minor = 0; // expected, not agreed
        std::int64_t businesses_minor = 0;         // expected as well: what the studio's own companies send or cost it (T7.4)
        std::int64_t balance_agreed_minor = 0, balance_expected_minor = 0;
    };

    struct ForecastFilm
    {
        std::int64_t project_id = 0, release_at = 0, expected_minor = 0; // after the shares of directors and leads
        std::int64_t shares_minor = 0;             // what those get of it (T7.7)
        std::int64_t partner_minor = 0;            // and the studio that pays a part of the film (T7.19)
        std::string title;
        bool playing = false;
    };

    struct FinanceForecast
    {
        std::string currency;
        std::int64_t cash_minor = 0;
        std::int64_t return_pct = 0;               // what the forecast gives a film of its costs
        std::int64_t return_films = 0;             // own films behind that
        std::int64_t reserve_minor = 0;            // set aside for problems on set; not counted
        std::int64_t bonus_minor = 0;              // bonuses that depend on viewers; not counted
        std::int64_t undated_films = 0;            // in production or finished, without a day in cinemas; their costs count, their income does not
        std::vector<ForecastMonth> months;
        std::vector<ForecastFilm> films;
    };

    /**
     * The player's books in memory: read once, then only what is new. Entries
     * are never changed after they are posted, and the player's are never
     * condensed (ADR 0026), so what was read stays true until another career
     * is opened. The owner serializes access and calls reset() when the
     * database is reopened.
     */
    class FinanceBooks
    {
    public:
        void reset();
        /** Reads the entries posted since the last call. */
        bool update(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::string* error_message);

        /** period: "month", "year", "last_year", "twelve" or "all". */
        bool report(persistence::sqlite::SqliteConnection& conn, std::int64_t now, const std::string& period, FinanceReport& out, std::string* error_message) const;
        bool films(persistence::sqlite::SqliteConnection& conn, std::vector<FilmFinance>& out, std::string* error_message) const;
        /** Every month since the first booking, the current one included. */
        void months(std::int64_t now, std::vector<FinanceMonth>& out) const;
        bool film(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t now, FilmFinanceDetail& out, std::string* error_message) const;
        bool forecast(persistence::sqlite::SqliteConnection& conn, std::int64_t now, FinanceForecast& out, std::string* error_message) const;

        static bool handles(const std::string& kind);
        /**
         * Pages for the tables: finance_films (sort: released, title, gross, income, cost, profit, return), finance_dues (role: in/out) and
         * finance_entries (state: in/out; role: a section; entity_id: a film; format: a period; text: in the description).
         */
        bool page(persistence::sqlite::SqliteConnection& conn, std::int64_t now, const persistence::career::PageRequest& request, persistence::career::QueryPage& out, std::string* error_message) const;

        std::size_t size() const noexcept { return bookings_.size(); }

    private:
        /** One line of one entry, as the reports see it. */
        struct Booking
        {
            std::int64_t entry = 0, at = 0;
            std::int64_t result = 0, cash = 0, gross = 0, tax = 0, distributors = 0;
            std::int64_t project = 0, market = 0;
            std::uint8_t line = 0;
        };
        static void add_tickets(TicketMoney& to, const Booking& b) noexcept;

        std::int64_t company_ = 0;
        std::int64_t home_market_ = 0;
        std::int64_t last_entry_ = 0;
        std::string currency_;
        std::vector<Booking> bookings_; // in the order they were posted
    };

    /** What the studio has agreed to pay and will be paid, the next first; undated ones last. */
    bool finance_dues(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t now, std::vector<FinanceDue>& out, std::string* error_message);
}

#endif
