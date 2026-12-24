#ifndef GREENLIGHT_APPLICATION_CAREER_CAREER_WORLD_H
#define GREENLIGHT_APPLICATION_CAREER_CAREER_WORLD_H

#include "../../domain/career/career_types.h"

#include <array>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace greenlight::application::career
{
    inline constexpr std::int64_t kNoMinute = std::numeric_limits<std::int64_t>::min();

    struct CurrencyRow
    {
        std::string code;
        std::string name;
        std::string symbol;
        std::uint32_t minor_scale = 2U;
    };

    struct LanguageRow
    {
        std::string code;
        std::string name;
    };

    struct GenreRow
    {
        std::string code;
        std::string name;
    };

    struct MarketRow
    {
        std::int64_t id = 0;
        std::string code;
        std::string name;
        std::string currency_code;
        std::string language_code;
        std::string timezone_key;
        std::int32_t utc_offset_minutes = 0;
        std::int64_t population = 0;
        std::int64_t admissions_per_capita_milli = 0;
        std::int64_t avg_ticket_price_minor = 0;
        std::int64_t inflation_bp = 0;
        std::int64_t per_dollar_micro = 0;
        std::int64_t demand_index = 0;
        std::uint32_t name_style = 0U;
        std::uint32_t runtime_min = 90U;
        std::uint32_t runtime_max = 140U;
    };

    struct CompanyRow
    {
        std::int64_t id = 0;
        std::string name;
        std::int64_t home_market_id = 0;
        std::string currency_code;
        std::int64_t founded_at = 0;
        bool is_player = false;
        std::int64_t reputation = 0;   // 0..10000
        std::uint8_t roles = 0U;       // CompanyRoleBits
        std::int64_t opening_cash_minor = 0;
    };

    struct PersonAttributes
    {
        std::int64_t craft = 0;
        std::int64_t potential = 0;
        std::int64_t professionalism = 0;
        std::int64_t ambition = 0;
        std::int64_t reliability = 0;
        std::int64_t screen_presence = -1; // actors only; -1 = not applicable
    };

    struct PersonRow
    {
        std::int64_t id = 0;
        std::string name;
        std::int64_t home_market_id = 0;
        std::int64_t born_at = 0;
        std::int64_t debut_at = kNoMinute;
        domain::career::Profession primary = domain::career::Profession::Actor;
        std::uint8_t professions = 0U; // profession_bit mask
        PersonAttributes attributes;
    };

    struct PopularityRow
    {
        std::int64_t person_id = 0;
        std::int64_t market_id = 0;
        std::int64_t rating = 0;
    };

    enum class CreditRole : std::uint8_t
    {
        Director = 0,
        Writer = 1,
        LeadActor = 2
    };

    struct CreditRow
    {
        std::int64_t person_id = 0;
        CreditRole role = CreditRole::Director;
        std::uint32_t billing_order = 1U;
    };

    struct HistoricalMovieRow
    {
        std::int64_t id = 0;            // movie id == project id
        std::int64_t studio_id = 0;
        std::int64_t market_id = 0;
        std::string title;
        std::string genre_code;
        std::string language_code;
        std::string currency_code;
        std::int64_t project_created_at = 0;
        std::int64_t movie_created_at = 0;
        std::int64_t released_at = 0;
        std::uint32_t runtime_minutes = 0U;
        std::int64_t budget_minor = 0;
        std::int64_t admissions = 0;
        std::int64_t gross_minor = 0;
        std::int64_t audience_score = 0; // 0..100, public
        std::int64_t quality = 0;        // 0..10000, hidden
        std::int64_t share_ppm = 0;      // share of annual market admissions
        std::vector<CreditRow> credits;
    };

    struct RuleRow
    {
        std::int64_t id = 0;
        std::string module;
        std::string version;
        std::string status;
        std::string config_json;
    };

    struct InitialEvent
    {
        std::int64_t due_minute = 0;
        std::int32_t priority = 0;
        std::string kind;
    };

    /** A complete, validated world ready to be written in one transaction. */
    struct CareerWorld
    {
        domain::career::CareerSetup setup;
        domain::career::WorldCounts counts;
        std::int64_t start_minute = 0;
        std::int64_t money_scale = 15; // kMoneyScale in studio_rules.h (ADR 0019)
        std::int64_t player_company_id = 0;
        std::int64_t player_market_id = 0;
        std::vector<RuleRow> rules;
        std::vector<CurrencyRow> currencies;
        std::vector<LanguageRow> languages;
        std::vector<GenreRow> genres;
        std::vector<MarketRow> markets;
        std::vector<CompanyRow> companies;
        std::vector<PersonRow> people;
        std::vector<PopularityRow> popularity;
        std::vector<HistoricalMovieRow> movies;
        std::vector<InitialEvent> initial_events;
    };
}

#endif
