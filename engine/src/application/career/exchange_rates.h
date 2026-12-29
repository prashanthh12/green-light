#ifndef GREENLIGHT_APPLICATION_CAREER_EXCHANGE_RATES_H
#define GREENLIGHT_APPLICATION_CAREER_EXCHANGE_RATES_H

#include <cstdint>
#include <map>
#include <memory>
#include <string>

namespace greenlight::persistence::sqlite
{
    class SqliteConnection;
}

/**
 * Real exchange rates (ADR 0018). Every amount that crosses a border goes
 * through here: box office, licence fees, royalties, prizes, prints abroad and
 * the pay of foreign talent.
 *
 * A career starts with the published rates of kRatesDate. After that a rate
 * follows the difference in inflation between a country and the United States,
 * so a ticket keeps its real price. Careers made before schema 14 have no
 * rates: there a ticket is worth the same everywhere, as it always was in them.
 */
namespace greenlight::application::career
{
    inline constexpr const char* kExchangeVersion = "t6-fx-1";
    inline constexpr const char* kRatesDate = "2026-12-23";
    inline constexpr std::int64_t kOneDollarMicro = 1'000'000;

    /** What money is worth in one country at the moment. */
    struct MarketMoney
    {
        std::string currency;
        std::int64_t unit = 100;                         // minor units in one unit of the currency
        std::int64_t ticket_minor = 1;                   // the average cinema ticket
        std::int64_t per_dollar_micro = kOneDollarMicro; // how much of the currency one US dollar buys, in millionths
        std::int64_t yearly_tickets = 0;                 // sold in the country in a usual year

        /** The average ticket in millionths of a dollar; the same in every country of a career without rates. */
        std::int64_t ticket_value() const;
    };
    using MoneyByMarket = std::map<std::int64_t, MarketMoney>;

    bool load_market_money(persistence::sqlite::SqliteConnection& conn, MoneyByMarket& out, std::string* error_message);

    /** Puts the rates of another day into `money`. A career without rates keeps comparing the price of a ticket. */
    bool rates_of_day(persistence::sqlite::SqliteConnection& conn, std::int64_t at, MoneyByMarket& money, std::string* error_message);

    namespace rights_detail
    {
        struct MarketFacts; // film_facts.h
    }

    /**
     * Prices and rates change in the monthly review and at no other time, but
     * one event may ask for them hundreds of times. While one of these is
     * alive, they are read from the save once and then remembered. The calendar
     * holds one for every event; anybody else always gets them from the save.
     */
    class PriceMemory
    {
    public:
        explicit PriceMemory(const persistence::sqlite::SqliteConnection& conn) noexcept;
        ~PriceMemory() noexcept;
        PriceMemory(const PriceMemory&) = delete;
        PriceMemory& operator=(const PriceMemory&) = delete;

        /** The one held for this connection on this thread, or nullptr. */
        static PriceMemory* of(const persistence::sqlite::SqliteConnection& conn) noexcept;
        /** Has to be called after new prices or rates were written. */
        static void forget(const persistence::sqlite::SqliteConnection& conn) noexcept;

        std::shared_ptr<const MoneyByMarket> money;
        std::shared_ptr<const std::map<std::int64_t, rights_detail::MarketFacts>> facts;

    private:
        const persistence::sqlite::SqliteConnection* conn_;
        PriceMemory* before_;
    };

    /** A rate as an exact fraction of minor units: amount * numerator / denominator, rounded down. */
    struct ExchangeQuote
    {
        std::int64_t numerator = 1;
        std::int64_t denominator = 1;

        bool convert(std::int64_t amount, std::int64_t& out) const;
        std::int64_t operator()(std::int64_t amount) const; // for amounts in the range of the game's contracts
    };

    ExchangeQuote quote_between(const MarketMoney& from, const MarketMoney& to);
    bool exchange_quote(persistence::sqlite::SqliteConnection& conn, const std::string& from, const std::string& to, ExchangeQuote& out,
                        std::string* error_message);

    /** "1 USD = 92.85 INR", always starting from the currency that is worth more. */
    std::string exchange_text(const MarketMoney& a, const MarketMoney& b);
    bool exchange_text(persistence::sqlite::SqliteConnection& conn, const std::string& a, const std::string& b, std::string& out, std::string* error_message);

    /** Tickets sold in one country, counted in tickets of another that are worth as much. */
    std::int64_t tickets_counted_in(std::int64_t tickets, const MarketMoney& sold_in, const MarketMoney& counted_in);
    /** The price of `tickets` where they are sold, in the money of another country. */
    std::int64_t tickets_paid_in(std::int64_t tickets, const MarketMoney& sold_in, const MarketMoney& paid_in);
    /** The price of `tickets` in a market, in the company's currency. Market 0 stands for the company's home. */
    bool tickets_worth_in(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t market_id, std::int64_t tickets,
                          std::int64_t& out_minor, std::string* error_message);

    /** A price from the rules in a market, in the company's currency, at the career's size of money. */
    bool cost_worth_in(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t market_id, std::int64_t tickets,
                       std::int64_t& out_minor, std::string* error_message);

    /** The published rate of kRatesDate, moved to another year by the usual inflation of both countries. */
    std::int64_t rate_at_year(std::int64_t per_dollar_micro, std::int64_t inflation_bp, std::int32_t year);

    /** Writes this month's rates once the month's market figures are in. */
    bool review_exchange_rates(persistence::sqlite::SqliteConnection& conn, std::int64_t at_minute, std::string* error_message);
}

#endif
