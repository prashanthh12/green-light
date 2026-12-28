#ifndef GREENLIGHT_APPLICATION_CAREER_FILM_FACTS_H
#define GREENLIGHT_APPLICATION_CAREER_FILM_FACTS_H

#include "exchange_rates.h"
#include "studio_operations.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

/**
 * What everybody may know about a finished film: when and where the public
 * could see it, how many people did, what they thought and how well known it
 * is. Every buyer of rights (streaming in ADR 0012, television, music
 * and merchandise in ADR 0013) values films from these facts alone.
 */
namespace greenlight::application::career::rights_detail
{
    /** People who have heard of a film that nobody has seen or advertised (bp). */
    inline constexpr std::int64_t kUnknownFilmBp = 200;

    // ------------------------------------------------------------ small helpers
    bool fail(std::string* error_message, std::string msg);
    OpResult from_error(const std::string& why);
    std::string num(std::int64_t v);
    std::int64_t clampv(std::int64_t v, std::int64_t lo, std::int64_t hi);
    /** a*b/c with a wide product; the callers' ranges never overflow the result. */
    std::int64_t scaled(std::int64_t a, std::int64_t b, std::int64_t c);
    std::string date_text(std::int64_t minute);
    std::string grouped(std::int64_t v);
    std::int64_t unit_of(persistence::sqlite::SqliteConnection& conn, const std::string& currency);
    /** Whole currency units for inbox text; negotiated amounts are always round. */
    std::string money(persistence::sqlite::SqliteConnection& conn, std::int64_t minor, const std::string& currency);
    /** Keeps the first three digits, as people quote prices. */
    std::int64_t round_price(std::int64_t minor, std::int64_t unit);
    std::string joined(const std::vector<std::string>& names);
    std::int64_t payload_revision(const std::string& json);
    bool event_pending(persistence::sqlite::SqliteConnection& conn, const char* kind, bool& out, std::string* e);

    // ------------------------------------------------------------ markets and films
    struct MarketFacts
    {
        std::string name;
        std::string language;
        std::string language_name;
        std::int64_t population = 0;
        MarketMoney money;
        std::int64_t money_scale = 1; // how large amounts of money are in this career (ADR 0019)
        std::string code;
    };
    std::int64_t money_scale_of(const std::map<std::int64_t, MarketFacts>& markets);
    bool load_markets(persistence::sqlite::SqliteConnection& conn, std::map<std::int64_t, MarketFacts>& out, std::string* e);

    /** Tickets sold in `market`, counted in tickets of `base` that are worth as much. */
    std::int64_t counted_in(const std::map<std::int64_t, MarketFacts>& markets, std::int64_t tickets, std::int64_t market, std::int64_t base);
    /** The price of tickets of `market` in the money of the country `paid_in`. */
    std::int64_t paid_in(const std::map<std::int64_t, MarketFacts>& markets, std::int64_t tickets, std::int64_t market, std::int64_t paid_in);

    /** Public facts about a finished film. */
    struct Film
    {
        std::int64_t movie_id = 0;
        std::int64_t project_id = 0;
        std::int64_t owner_id = 0;
        std::int64_t owner_market = 0;                   // the owner's home, and so its currency
        std::string title;
        std::string genre;
        std::string second_genre;                        // empty: only one
        std::string language;
        std::string language_name;
        std::string stage;
        std::int64_t created_at = 0;
        std::optional<std::int64_t> first_public;        // first cinema opening or streaming start, past or planned
        bool seen = false;                               // that day has come
        bool run_planned = false;                        // a cinema release is booked or running
        bool judged = false;                             // audiences have scored it
        std::int64_t audience = 5000;                    // 0..10000
        std::map<std::int64_t, std::int64_t> admissions; // by market
        std::map<std::int64_t, std::int64_t> openings;   // latest cinema opening by market
        std::map<std::int64_t, std::int64_t> awareness;  // from the film's own publicity
        std::optional<std::int64_t> franchise_standing;  // T6.3: of the series it belongs to, if any
        std::int64_t franchise_films = 0;                // how many of them the public has seen
        bool music_counts = false;                       // T6.10: planned with a composer in mind
        std::map<std::int64_t, std::int64_t> composer;   // the fame of the composer by market; empty when there is none
        std::int64_t songs_bp = 10'000;                  // T6.11: what its songs, already heard, do to the sales of its music
    };
    bool load_film(persistence::sqlite::SqliteConnection& conn, std::int64_t movie_id, std::int64_t now, std::optional<Film>& out, std::string* e);

    inline constexpr std::int64_t kHalfKnownPpm = 15'000; // 1.5% of a country went to see it: half of those who can know it do
    std::int64_t known_from_admissions(std::int64_t admissions, std::int64_t population, std::int64_t money_scale = 1);
    /** Share (bp) of a market's people who have heard of the film. */
    std::int64_t known_in(const Film& f, const std::map<std::int64_t, MarketFacts>& markets, std::int64_t market_id);
    /** How strongly a film pulls people who know it is there, 0..10000. */
    std::int64_t appeal_from(std::int64_t audience, std::int64_t star, std::int64_t genre);
}

#endif
