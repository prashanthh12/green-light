#include "career_world_builder.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/hash/fnv1a.h"
#include "../../core/math/checked_arithmetic.h"
#include "../../core/random/random_engine.h"
#include "world_data_pack.h"

#include <algorithm>
#include <cstdio>
#include <set>

namespace greenlight::application::career
{
    namespace
    {
        using core::random::RandomEngine;
        using domain::career::CapitalTier;
        using domain::career::CareerSetup;
        using domain::career::Profession;
        using domain::career::WorldCounts;
        namespace cal = core::calendar;

        constexpr std::int32_t kPriceBaseYear = 2026;
        constexpr std::int64_t kMinutesPerYearApprox = 365LL * cal::kCalMinutesPerDay;

        bool fail(std::string* error_message, std::string msg)
        {
            if (error_message != nullptr) *error_message = std::move(msg);
            return false;
        }

        RandomEngine stream(std::uint32_t seed, const char* domain)
        {
            return RandomEngine(core::hash::derive_seed32(seed, domain, 0ULL));
        }

        /** Approximately bell-shaped 0..10000 value (mean of three uniforms). */
        std::int64_t bell(RandomEngine& rng)
        {
            const std::int64_t a = uniform_i64(rng, 0, 10000);
            const std::int64_t b = uniform_i64(rng, 0, 10000);
            const std::int64_t c = uniform_i64(rng, 0, 10000);
            return (a + b + c) / 3;
        }

        /** Low-skewed 0..10000 value (u^2 / 10000). */
        std::int64_t skew_low(RandomEngine& rng)
        {
            const std::int64_t u = uniform_i64(rng, 0, 10000);
            return (u * u) / 10000;
        }

        std::int64_t isqrt(std::int64_t v)
        {
            if (v <= 0) return 0;
            std::int64_t x = v;
            std::int64_t y = (x + 1) / 2;
            while (y < x)
            {
                x = y;
                y = (x + v / x) / 2;
            }
            return x;
        }

        std::int64_t clamp64(std::int64_t v, std::int64_t lo, std::int64_t hi)
        {
            return v < lo ? lo : (v > hi ? hi : v);
        }

        std::int64_t random_date_in_year(RandomEngine& rng, std::int32_t year)
        {
            const std::uint32_t month = static_cast<std::uint32_t>(uniform_i64(rng, 1, 12));
            const std::uint32_t day = static_cast<std::uint32_t>(uniform_i64(rng, 1, 28));
            return cal::minute_from_date(cal::CivilDate{year, month, day});
        }

        bool checked_mul(std::int64_t a, std::int64_t b, std::int64_t& out)
        {
            return core::math::check_mul_i64(a, b, out);
        }

        std::string unique_name(std::set<std::string>& used, std::string candidate, const std::string& qualifier)
        {
            if (used.insert(candidate).second) return candidate;
            std::string alt = candidate + " " + qualifier;
            for (int n = 2; !used.insert(alt).second; ++n)
            {
                alt = candidate + " " + qualifier + " " + std::to_string(n);
            }
            return alt;
        }

        /** Weighted index from a cumulative-weight table. */
        std::size_t weighted_pick(RandomEngine& rng, const std::vector<std::int64_t>& cumulative)
        {
            if (cumulative.empty() || cumulative.back() <= 0) return 0U;
            const std::int64_t r = uniform_i64(rng, 0, cumulative.back() - 1);
            const auto it = std::upper_bound(cumulative.begin(), cumulative.end(), r);
            return static_cast<std::size_t>(it - cumulative.begin());
        }

        void add_rules(CareerWorld& w)
        {
            const WorldCounts& c = w.counts;
            using namespace domain::career;
            const std::string counts_json =
                "{\"markets\":" + std::to_string(c.markets) +
                ",\"npc_studios\":" + std::to_string(c.npc_studios) +
                ",\"actors\":" + std::to_string(c.actors) +
                ",\"directors\":" + std::to_string(c.directors) +
                ",\"writers\":" + std::to_string(c.writers) +
                ",\"distributors\":" + std::to_string(c.distributors) +
                ",\"exhibitors\":" + std::to_string(c.exhibitors) +
                ",\"ott_platforms\":" + std::to_string(c.ott_platforms) +
                ",\"historical_movies\":" + std::to_string(c.historical_movies) +
                ",\"history_years\":" + std::to_string(c.history_years) + "}";

            w.rules.push_back({kRuleRuleset, "ruleset", "t2.0", "provisional",
                "{\"components\":{\"world_generation\":\"t2-worldgen-1\",\"career_presets\":\"t2-presets-1\","
                "\"calendar\":\"t2-cal-1\",\"talent_attributes\":\"t2-talent-1\",\"historical_quality\":\"t2-hq-1\"},"
                "\"note\":\"Provisional T2 rules; economy and talent tuning pending (ROADMAP section 12).\"}"});
            w.rules.push_back({kRuleWorldGeneration, "world_generation", kGeneratorVersion, "provisional",
                std::string("{\"data_pack\":\"") + kDataPackVersion + "\",\"seed_derivation\":" +
                std::to_string(core::hash::kSeedDerivationVersion) + ",\"rng\":\"mt19937-v1\",\"size\":\"" +
                world_size_name(w.setup.world_size) + "\",\"counts\":" + counts_json + "}"});
            w.rules.push_back({kRuleCareerPresets, "career_presets", "t2-presets-1", "provisional",
                "{\"capital_unit\":\"tickets_worth\",\"indie\":" + std::to_string(kIndieTicketsWorth) +
                ",\"established\":" + std::to_string(kEstablishedTicketsWorth) +
                ",\"major\":" + std::to_string(kMajorTicketsWorth) +
                ",\"custom_min\":" + std::to_string(kMinCustomTicketsWorth) +
                ",\"custom_max\":" + std::to_string(kMaxCustomTicketsWorth) +
                ",\"start_year_min\":" + std::to_string(kMinStartYear) +
                ",\"start_year_max\":" + std::to_string(kMaxStartYear) + "}"});
            w.rules.push_back({kRuleCalendar, "calendar", "t2-cal-1", "provisional",
                "{\"epoch\":\"1900-01-01T00:00Z\",\"unit\":\"minute\",\"order\":[\"due_minute\",\"priority\",\"sequence\"],"
                "\"events\":{\"world.year_start\":50,\"market.monthly_review\":100},"
                "\"event_rng\":\"derive_seed32(seed,kind,sequence)\",\"max_events_per_minute\":10000}"});
            w.rules.push_back({kRuleTalentAttributes, "talent_attributes", "t2-talent-1", "provisional",
                "{\"scale\":10000,\"hidden\":[\"craft\",\"potential\",\"professionalism\",\"ambition\",\"reliability\","
                "\"screen_presence\"],\"popularity\":\"market_specific_saturating\"}"});
            w.rules.push_back({kRuleHistoricalQuality, "historical_quality", "t2-hq-1", "provisional",
                "{\"weights_pct\":{\"director\":35,\"writer\":30,\"leads\":25,\"noise\":10},"
                "\"note\":\"Generated pre-career history only; the T3 production quality model is not approved.\"}"});
        }
    }

    std::int64_t ticket_price_at_year(std::int64_t base_price_2026, std::int64_t inflation_bp, std::int32_t year)
    {
        std::int64_t price = base_price_2026;
        if (year < kPriceBaseYear)
        {
            for (std::int32_t y = year; y < kPriceBaseYear; ++y)
            {
                price = price * 10000 / (10000 + inflation_bp);
            }
        }
        else
        {
            for (std::int32_t y = kPriceBaseYear; y < year; ++y)
            {
                price = price + (price * inflation_bp + 5000) / 10000;
            }
        }
        return price < 1 ? 1 : price;
    }

    bool validate_career_setup(const CareerSetup& setup, std::string* error_message)
    {
        using namespace domain::career;
        auto valid_text = [](const std::string& s, std::size_t max_len)
        {
            if (s.empty() || s.size() > max_len) return false;
            if (s.front() == ' ' || s.back() == ' ') return false;
            for (unsigned char ch : s)
            {
                if (ch < 0x20U || ch == 0x7FU) return false;
            }
            return true;
        };
        if (!valid_text(setup.studio_name, kMaxStudioNameLength))
        {
            return fail(error_message, "Studio name must be 1-48 printable characters without leading/trailing spaces.");
        }
        if (!valid_text(setup.founder_name, kMaxFounderNameLength))
        {
            return fail(error_message, "Founder name must be 1-48 printable characters without leading/trailing spaces.");
        }
        if (setup.start_year < kMinStartYear || setup.start_year > kMaxStartYear)
        {
            return fail(error_message, "Start year must be between 1970 and 2060.");
        }
        bool market_ok = false;
        for (const auto& t : curated_market_templates())
        {
            if (setup.home_market_code == t.code) market_ok = true;
        }
        if (!market_ok) return fail(error_message, "Unknown home market: " + setup.home_market_code);
        if (setup.capital_tier == CapitalTier::Custom &&
            (setup.custom_capital_tickets_worth < kMinCustomTicketsWorth ||
             setup.custom_capital_tickets_worth > kMaxCustomTicketsWorth))
        {
            return fail(error_message, "Custom starting capital is outside the supported range.");
        }
        if (static_cast<std::uint8_t>(setup.capital_tier) > static_cast<std::uint8_t>(CapitalTier::Custom))
        {
            return fail(error_message, "Unknown capital preset.");
        }
        if (setup.difficulty != "standard")
        {
            return fail(error_message, "Only the 'standard' difficulty exists until difficulty rules are approved.");
        }
        return true;
    }

    std::vector<HomeMarketChoice> list_home_market_choices(std::int32_t start_year)
    {
        using namespace domain::career;
        std::vector<HomeMarketChoice> out;
        for (const auto& t : curated_market_templates())
        {
            HomeMarketChoice c;
            c.code = t.code;
            c.name = t.name;
            c.currency_code = t.currency_code;
            c.currency_name = t.currency_name;
            c.currency_symbol = t.currency_symbol;
            c.minor_scale = t.minor_scale;
            c.avg_ticket_price_minor = ticket_price_at_year(t.avg_ticket_price_minor, t.inflation_bp, start_year);
            for (CapitalTier tier : {CapitalTier::Indie, CapitalTier::Established, CapitalTier::Major})
            {
                CapitalPreset p;
                p.tier = tier;
                p.tickets_worth = tickets_worth_for(tier, 0);
                p.amount_minor = p.tickets_worth * c.avg_ticket_price_minor;
                c.capital_presets.push_back(p);
            }
            out.push_back(std::move(c));
        }
        return out;
    }

    WorldBuildResult build_career_world(const CareerSetup& setup)
    {
        using namespace domain::career;
        WorldBuildResult result;
        if (!validate_career_setup(setup, &result.error)) return result;

        CareerWorld& w = result.world;
        w.setup = setup;
        w.counts = WorldCounts::for_size(setup.world_size);
        const WorldCounts& counts = w.counts;
        const std::int32_t start_year = setup.start_year;
        w.start_minute = cal::minute_from_date(cal::CivilDate{start_year, 1U, 1U});
        add_rules(w);
        for (const GenreInfo& g : genre_catalogue()) w.genres.push_back({g.code, g.name});

        // ---------------------------------------------------------------- markets
        RandomEngine rng_m = stream(setup.seed, "world.markets");
        const auto& templates = curated_market_templates();
        std::set<std::string> used_currency;
        std::set<std::string> used_market_codes;
        std::set<std::string> used_market_names;
        for (const auto& t : templates)
        {
            used_currency.insert(t.currency_code);
            used_market_codes.insert(t.code);
            used_market_names.insert(t.name);
        }

        for (std::uint32_t i = 0; i < counts.markets; ++i)
        {
            MarketRow m;
            m.id = static_cast<std::int64_t>(i) + 1;
            if (i < templates.size())
            {
                const MarketTemplate& t = templates[i];
                m.code = t.code;
                m.name = t.name;
                m.currency_code = t.currency_code;
                m.language_code = t.language_code;
                m.utc_offset_minutes = t.utc_offset_minutes;
                m.name_style = t.name_style;
                m.runtime_min = t.runtime_min;
                m.runtime_max = t.runtime_max;
                w.currencies.push_back({t.currency_code, t.currency_name, t.currency_symbol, t.minor_scale});
                w.languages.push_back({t.language_code, t.language_name});

                const std::int64_t pop_jitter = uniform_i64(rng_m, -300, 300);
                const std::int64_t demand_jitter = uniform_i64(rng_m, -400, 400);
                const std::int64_t infl_jitter = uniform_i64(rng_m, -40, 40);
                m.population = t.population + (t.population / 10000) * pop_jitter;
                m.admissions_per_capita_milli = t.admissions_per_capita_milli;
                m.inflation_bp = t.inflation_bp + infl_jitter;
                m.demand_index = clamp64(t.demand_index + demand_jitter, 1000, 10000);
                m.avg_ticket_price_minor = ticket_price_at_year(t.avg_ticket_price_minor, t.inflation_bp, start_year);
            }
            else
            {
                const std::uint32_t style = i % kNameStyleCount;
                const MarketTemplate& base = templates[style];
                m.name_style = style;
                std::string name;
                for (int attempt = 0; attempt < 64; ++attempt)
                {
                    name = make_place_name(rng_m, style);
                    if (used_market_names.count(name) == 0U) break;
                }
                m.name = unique_name(used_market_names, name, "Republic");

                std::string code;
                for (std::size_t k = 0; code.empty() || used_market_codes.count(code) != 0U; ++k)
                {
                    code.clear();
                    for (char ch : m.name)
                    {
                        if (code.size() == 2U) break;
                        if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
                        if (ch >= 'A' && ch <= 'Z') code += ch;
                    }
                    code += static_cast<char>('A' + static_cast<char>(k % 26U));
                }
                used_market_codes.insert(code);
                m.code = code;

                std::string currency;
                for (std::uint32_t k = 0; currency.empty() || used_currency.count(currency) != 0U; ++k)
                {
                    const std::uint32_t idx = (i - static_cast<std::uint32_t>(templates.size())) * 7U + k;
                    currency = std::string("Q") +
                               static_cast<char>('M' + static_cast<char>((idx / 26U) % 14U)) +
                               static_cast<char>('A' + static_cast<char>(idx % 26U));
                }
                used_currency.insert(currency);
                m.currency_code = currency;
                std::string lang = "x" + code;
                for (char& ch : lang) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
                m.language_code = lang;
                w.currencies.push_back({currency, m.name + " Mark", currency.substr(1), base.minor_scale});
                w.languages.push_back({lang, m.name + "an"});

                const std::int64_t offset_hours = uniform_i64(rng_m, -10, 12);
                const std::int64_t pop = uniform_i64(rng_m, 5'000'000, 150'000'000);
                const std::int64_t adm = uniform_i64(rng_m, 800, 3000);
                const std::int64_t price_pct = uniform_i64(rng_m, 70, 140);
                const std::int64_t infl = uniform_i64(rng_m, 100, 800);
                const std::int64_t demand = uniform_i64(rng_m, 3500, 7500);
                m.utc_offset_minutes = static_cast<std::int32_t>(offset_hours * 60);
                m.population = pop;
                m.admissions_per_capita_milli = adm;
                m.inflation_bp = infl;
                m.demand_index = demand;
                m.avg_ticket_price_minor =
                    ticket_price_at_year(base.avg_ticket_price_minor * price_pct / 100, infl, start_year);
                m.runtime_min = base.runtime_min;
                m.runtime_max = base.runtime_max;
            }
            const std::int32_t off = m.utc_offset_minutes;
            const std::int32_t abs_off = off < 0 ? -off : off;
            char tz[24] = {};
            std::snprintf(tz, sizeof(tz), "fixed:%c%02d:%02d", off < 0 ? '-' : '+', abs_off / 60, abs_off % 60);
            m.timezone_key = tz;
            if (m.code == setup.home_market_code) w.player_market_id = m.id;
            w.markets.push_back(std::move(m));
        }
        if (w.player_market_id == 0)
        {
            result.error = "Home market is not part of the generated world.";
            return result;
        }

        std::vector<std::int64_t> market_cumulative;
        {
            std::int64_t acc = 0;
            for (const MarketRow& m : w.markets)
            {
                acc += std::max<std::int64_t>(1, isqrt((m.population / 1'000'000) * m.admissions_per_capita_milli));
                market_cumulative.push_back(acc);
            }
        }
        auto market_by_id = [&](std::int64_t id) -> const MarketRow& { return w.markets[static_cast<std::size_t>(id - 1)]; };

        // -------------------------------------------------------------- companies
        RandomEngine rng_c = stream(setup.seed, "world.companies");
        std::set<std::string> used_company_names;
        used_company_names.insert(setup.studio_name);
        const std::int64_t history_start =
            cal::minute_from_date(cal::CivilDate{start_year - static_cast<std::int32_t>(counts.history_years), 1U, 1U});

        {
            const MarketRow& home = market_by_id(w.player_market_id);
            CompanyRow player;
            player.id = 1;
            player.name = setup.studio_name;
            player.home_market_id = home.id;
            player.currency_code = home.currency_code;
            player.founded_at = w.start_minute;
            player.is_player = true;
            player.reputation = 1000;
            player.roles = kRoleStudio;
            const std::int64_t tickets = tickets_worth_for(setup.capital_tier, setup.custom_capital_tickets_worth);
            if (!checked_mul(tickets, home.avg_ticket_price_minor, player.opening_cash_minor))
            {
                result.error = "Starting capital overflows.";
                return result;
            }
            w.player_company_id = 1;
            w.companies.push_back(std::move(player));
        }

        struct CompanySpec
        {
            CompanyKind kind;
            std::uint32_t count;
            std::uint8_t role;
            std::int64_t min_years;
            std::int64_t max_years;
            std::int64_t base_tickets;
            std::int64_t tickets_per_rep;
        };
        const CompanySpec specs[] = {
            {CompanyKind::Studio, counts.npc_studios, kRoleStudio, 1, 70, 100'000, 300},
            {CompanyKind::Distributor, counts.distributors, kRoleDistributor, 1, 60, 200'000, 180},
            {CompanyKind::Exhibitor, counts.exhibitors, kRoleExhibitor, 1, 80, 100'000, 140},
            {CompanyKind::Ott, counts.ott_platforms, kRoleOtt, 1, 15, 2'000'000, 1800},
        };
        for (const CompanySpec& spec : specs)
        {
            for (std::uint32_t i = 0; i < spec.count; ++i)
            {
                CompanyRow c;
                c.id = static_cast<std::int64_t>(w.companies.size()) + 1;
                // The first company of each kind per market is round-robin so every
                // market has at least one of each where counts allow.
                std::size_t market_index = 0U;
                const std::size_t weighted = weighted_pick(rng_c, market_cumulative);
                market_index = (i < w.markets.size()) ? i : weighted;
                const MarketRow& m = w.markets[market_index];
                c.home_market_id = m.id;
                c.currency_code = m.currency_code;
                std::string name;
                for (int attempt = 0; attempt < 24; ++attempt)
                {
                    name = make_company_name(rng_c, spec.kind, m.name_style);
                    if (used_company_names.count(name) == 0U) break;
                }
                c.name = unique_name(used_company_names, name, m.name);

                std::int64_t years = uniform_i64(rng_c, spec.min_years, spec.max_years);
                const bool established = spec.kind == CompanyKind::Studio && i < w.markets.size();
                if (established)
                {
                    // Each market's first studio predates the generated history.
                    years = uniform_i64(rng_c, static_cast<std::int64_t>(counts.history_years) + 2, 70);
                }
                c.founded_at = random_date_in_year(rng_c, start_year - static_cast<std::int32_t>(years));
                const std::int64_t s = skew_low(rng_c);
                c.reputation = 300 + s * 9400 / 10000;
                if (established) c.reputation = std::max<std::int64_t>(c.reputation, 6000);
                c.roles = spec.role;
                if (spec.kind == CompanyKind::Studio && c.reputation > 6000)
                {
                    const std::int64_t vertical = uniform_i64(rng_c, 0, 4);
                    if (vertical == 0) c.roles = static_cast<std::uint8_t>(c.roles | kRoleDistributor);
                }
                const std::int64_t tickets = spec.base_tickets + c.reputation * spec.tickets_per_rep;
                if (!checked_mul(tickets, m.avg_ticket_price_minor, c.opening_cash_minor))
                {
                    result.error = "Company opening cash overflows.";
                    return result;
                }
                w.companies.push_back(std::move(c));
            }
        }

        // ----------------------------------------------------------------- people
        RandomEngine rng_p = stream(setup.seed, "world.people");
        struct PersonSpec
        {
            Profession primary;
            std::uint32_t count;
            std::int64_t min_age;
            std::int64_t max_age;
            bool skew_young;
        };
        const PersonSpec person_specs[] = {
            {Profession::Actor, counts.actors, 18, 75, true},
            {Profession::Director, counts.directors, 25, 80, false},
            {Profession::Writer, counts.writers, 22, 80, false},
        };
        for (const PersonSpec& spec : person_specs)
        {
            for (std::uint32_t i = 0; i < spec.count; ++i)
            {
                PersonRow p;
                p.id = static_cast<std::int64_t>(w.people.size()) + 1;
                const std::size_t weighted = weighted_pick(rng_p, market_cumulative);
                const std::size_t market_index = (i < w.markets.size()) ? i : weighted;
                const MarketRow& m = w.markets[market_index];
                p.home_market_id = m.id;
                p.name = make_person_name(rng_p, m.name_style);
                const std::int64_t span = spec.max_age - spec.min_age;
                const std::int64_t r = spec.skew_young ? skew_low(rng_p) : uniform_i64(rng_p, 0, 10000);
                const std::int64_t age = spec.min_age + r * span / 10000;
                p.born_at = random_date_in_year(rng_p, start_year - static_cast<std::int32_t>(age) - 1);
                p.primary = spec.primary;
                p.professions = profession_bit(spec.primary);
                const std::int64_t extra = uniform_i64(rng_p, 0, 99);
                if (spec.primary == Profession::Director && extra < 30) p.professions |= profession_bit(Profession::Writer);
                if (spec.primary == Profession::Writer && extra < 12) p.professions |= profession_bit(Profession::Director);
                if (spec.primary == Profession::Actor && extra < 4) p.professions |= profession_bit(Profession::Director);
                p.attributes.craft = bell(rng_p);
                const std::int64_t pot = bell(rng_p);
                p.attributes.potential = std::max(p.attributes.craft, pot);
                p.attributes.professionalism = bell(rng_p);
                p.attributes.ambition = bell(rng_p);
                p.attributes.reliability = bell(rng_p);
                if (spec.primary == Profession::Actor) p.attributes.screen_presence = bell(rng_p);
                w.people.push_back(std::move(p));
            }
        }

        // ---------------------------------------------------------------- history
        RandomEngine rng_h = stream(setup.seed, "world.history");
        std::vector<std::vector<std::int64_t>> directors_by_market(w.markets.size() + 1);
        std::vector<std::vector<std::int64_t>> writers_by_market(w.markets.size() + 1);
        std::vector<std::vector<std::int64_t>> actors_by_market(w.markets.size() + 1);
        std::vector<std::int64_t> all_directors;
        std::vector<std::int64_t> all_writers;
        std::vector<std::int64_t> all_actors;
        for (const PersonRow& p : w.people)
        {
            const auto mi = static_cast<std::size_t>(p.home_market_id);
            if (p.professions & profession_bit(Profession::Director)) { directors_by_market[mi].push_back(p.id); all_directors.push_back(p.id); }
            if (p.professions & profession_bit(Profession::Writer)) { writers_by_market[mi].push_back(p.id); all_writers.push_back(p.id); }
            if (p.professions & profession_bit(Profession::Actor)) { actors_by_market[mi].push_back(p.id); all_actors.push_back(p.id); }
        }

        std::vector<std::int64_t> studio_ids;
        std::vector<std::int64_t> studio_cumulative;
        {
            std::int64_t acc = 0;
            for (const CompanyRow& c : w.companies)
            {
                if (c.is_player || (c.roles & kRoleStudio) == 0U) continue;
                studio_ids.push_back(c.id);
                acc += 200 + c.reputation;
                studio_cumulative.push_back(acc);
            }
        }
        auto company_by_id = [&](std::int64_t id) -> const CompanyRow& { return w.companies[static_cast<std::size_t>(id - 1)]; };
        auto person_by_id = [&](std::int64_t id) -> PersonRow& { return w.people[static_cast<std::size_t>(id - 1)]; };

        auto pick_person = [&](const std::vector<std::int64_t>& local,
                               const std::vector<std::int64_t>& global,
                               std::int64_t release,
                               std::int64_t min_age,
                               const std::vector<std::int64_t>& exclude) -> std::int64_t
        {
            const std::int64_t latest_birth = cal::add_months(release, static_cast<std::int32_t>(-12 * min_age));
            auto eligible = [&](std::int64_t id)
            {
                if (person_by_id(id).born_at > latest_birth) return false;
                return std::find(exclude.begin(), exclude.end(), id) == exclude.end();
            };
            const std::int64_t prefer_local = uniform_i64(rng_h, 0, 99);
            const std::vector<std::int64_t>& pool = (prefer_local < 85 && !local.empty()) ? local : global;
            for (int attempt = 0; attempt < 24 && !pool.empty(); ++attempt)
            {
                const std::int64_t id = pool[uniform_index(rng_h, pool.size())];
                if (eligible(id)) return id;
            }
            if (global.empty()) return 0;
            const std::size_t start = uniform_index(rng_h, global.size());
            for (std::size_t k = 0; k < global.size(); ++k)
            {
                const std::int64_t id = global[(start + k) % global.size()];
                if (eligible(id)) return id;
            }
            return 0;
        };

        std::vector<std::int64_t> genre_cumulative;
        {
            std::int64_t acc = 0;
            for (const GenreInfo& g : genre_catalogue())
            {
                acc += g.weight;
                genre_cumulative.push_back(acc);
            }
        }

        const std::int64_t first_day = cal::epoch_day_from_date(cal::date_from_minute(history_start));
        const std::int64_t last_day = cal::epoch_day_from_date(cal::date_from_minute(w.start_minute)) - 1;
        std::vector<std::int64_t> release_days;
        release_days.reserve(counts.historical_movies);
        for (std::uint32_t i = 0; i < counts.historical_movies; ++i)
        {
            release_days.push_back(uniform_i64(rng_h, first_day, last_day));
        }
        std::sort(release_days.begin(), release_days.end());

        std::set<std::string> used_titles;
        for (std::uint32_t i = 0; i < counts.historical_movies; ++i)
        {
            HistoricalMovieRow mv;
            mv.id = static_cast<std::int64_t>(i) + 1;
            mv.released_at = release_days[i] * cal::kCalMinutesPerDay;
            const std::int64_t studio_gate = mv.released_at - kMinutesPerYearApprox;

            std::int64_t studio_id = 0;
            for (int attempt = 0; attempt < 24 && studio_id == 0; ++attempt)
            {
                const std::int64_t id = studio_ids[weighted_pick(rng_h, studio_cumulative)];
                if (company_by_id(id).founded_at <= studio_gate) studio_id = id;
            }
            if (studio_id == 0)
            {
                std::int64_t oldest = 0;
                for (std::int64_t id : studio_ids)
                {
                    if (oldest == 0 || company_by_id(id).founded_at < company_by_id(oldest).founded_at) oldest = id;
                }
                studio_id = oldest;
            }
            const CompanyRow& studio = company_by_id(studio_id);
            const MarketRow& market = market_by_id(studio.home_market_id);
            const auto mi = static_cast<std::size_t>(market.id);
            mv.studio_id = studio_id;
            mv.market_id = market.id;
            mv.language_code = market.language_code;
            mv.currency_code = market.currency_code;

            const std::vector<std::int64_t> none;
            const std::int64_t director = pick_person(directors_by_market[mi], all_directors, mv.released_at, 23, none);
            const std::int64_t writer = pick_person(writers_by_market[mi], all_writers, mv.released_at, 20, none);
            const std::int64_t lead_count = uniform_i64(rng_h, 1, 3);
            std::vector<std::int64_t> leads;
            for (std::int64_t k = 0; k < lead_count; ++k)
            {
                const std::int64_t a = pick_person(actors_by_market[mi], all_actors, mv.released_at, 16, leads);
                if (a != 0) leads.push_back(a);
            }
            if (director == 0 || writer == 0 || leads.empty())
            {
                result.error = "History generation found no eligible talent for movie " + std::to_string(mv.id) + ".";
                return result;
            }
            mv.credits.push_back({director, CreditRole::Director, 1U});
            mv.credits.push_back({writer, CreditRole::Writer, 1U});
            for (std::size_t k = 0; k < leads.size(); ++k)
            {
                mv.credits.push_back({leads[k], CreditRole::LeadActor, static_cast<std::uint32_t>(k + 1U)});
            }

            mv.genre_code = genre_catalogue()[weighted_pick(rng_h, genre_cumulative)].code;
            mv.runtime_minutes = static_cast<std::uint32_t>(uniform_i64(rng_h, market.runtime_min, market.runtime_max));

            std::string title;
            for (int attempt = 0; attempt < 12; ++attempt)
            {
                title = make_movie_title(rng_h);
                if (used_titles.count(title) == 0U) break;
            }
            used_titles.insert(title);
            mv.title = title;

            std::int64_t lead_craft = 0;
            std::int64_t lead_presence = 0;
            for (std::int64_t a : leads)
            {
                lead_craft += person_by_id(a).attributes.craft;
                lead_presence += person_by_id(a).attributes.screen_presence;
            }
            lead_craft /= static_cast<std::int64_t>(leads.size());
            lead_presence /= static_cast<std::int64_t>(leads.size());
            const std::int64_t noise = uniform_i64(rng_h, 0, 10000);
            mv.quality = (person_by_id(director).attributes.craft * 35 + person_by_id(writer).attributes.craft * 30 +
                          lead_craft * 25 + noise * 10) / 100;
            const std::int64_t luck = uniform_i64(rng_h, 0, 10000);
            const std::int64_t appeal = (mv.quality * 40 + lead_presence * 35 + luck * 25) / 100;
            mv.share_ppm = 200 + (appeal * appeal * appeal) / (1'000'000'000'000LL / 60'000LL);

            const std::int32_t release_year = cal::date_from_minute(mv.released_at).year;
            const std::int64_t price_then = std::max<std::int64_t>(
                1, ticket_price_at_year(market.avg_ticket_price_minor, market.inflation_bp,
                                        release_year + (kPriceBaseYear - start_year)));
            const std::int64_t annual_admissions = market.population / 1000 * market.admissions_per_capita_milli;
            mv.admissions = annual_admissions / 1000 * mv.share_ppm / 1000;
            if (!checked_mul(mv.admissions, price_then, mv.gross_minor))
            {
                result.error = "Historical gross overflows.";
                return result;
            }
            const std::int64_t budget_shape = skew_low(rng_h);
            const std::int64_t budget_tickets = (80'000 + budget_shape * 392) * (5000 + studio.reputation) / 10000;
            if (!checked_mul(budget_tickets, price_then, mv.budget_minor))
            {
                result.error = "Historical budget overflows.";
                return result;
            }
            const std::int64_t score_noise = uniform_i64(rng_h, 0, 30);
            mv.audience_score = clamp64(mv.quality * 70 / 10000 + score_noise, 1, 100);
            const std::int64_t dev_days = uniform_i64(rng_h, 240, 900);
            const std::int64_t post_days = uniform_i64(rng_h, 20, 120);
            mv.project_created_at = std::max(studio.founded_at, mv.released_at - dev_days * cal::kCalMinutesPerDay);
            mv.movie_created_at = std::max(mv.project_created_at, mv.released_at - post_days * cal::kCalMinutesPerDay);
            w.movies.push_back(std::move(mv));
        }

        // ------------------------------------------- debut dates and popularity
        RandomEngine rng_pop = stream(setup.seed, "world.popularity");
        const std::size_t market_count = w.markets.size();
        std::vector<std::int64_t> raw(w.people.size() * market_count, 0);
        const std::int64_t history_span = std::max<std::int64_t>(1, w.start_minute - history_start);
        for (const HistoricalMovieRow& mv : w.movies)
        {
            const std::int64_t success = 1000 + std::min<std::int64_t>(3000, mv.share_ppm / 4);
            const std::int64_t recency = 300 + 700 * (mv.released_at - history_start) / history_span;
            for (const CreditRow& cr : mv.credits)
            {
                PersonRow& p = person_by_id(cr.person_id);
                if (p.debut_at == kNoMinute || mv.released_at < p.debut_at) p.debut_at = mv.released_at;
                std::int64_t weight = 300;
                if (cr.role == CreditRole::Director) weight = 700;
                if (cr.role == CreditRole::LeadActor) weight = (cr.billing_order == 1U) ? 1000 : 700;
                const std::int64_t points = weight * success / 1000 * recency / 1000;
                const std::size_t base = static_cast<std::size_t>(cr.person_id - 1) * market_count;
                for (std::size_t m = 0; m < market_count; ++m)
                {
                    const bool released_here = static_cast<std::int64_t>(m) + 1 == mv.market_id;
                    raw[base + m] += released_here ? points : points / 5;
                }
            }
        }
        for (const PersonRow& p : w.people)
        {
            const std::size_t base = static_cast<std::size_t>(p.id - 1) * market_count;
            for (std::size_t m = 0; m < market_count; ++m)
            {
                const bool home = static_cast<std::int64_t>(m) + 1 == p.home_market_id;
                const std::int64_t buzz = uniform_i64(rng_pop, 0, home ? 1500 : 300);
                const std::int64_t r = raw[base + m] + buzz;
                w.popularity.push_back({p.id, static_cast<std::int64_t>(m) + 1, 10000 * r / (r + 6000)});
            }
        }

        // ------------------------------------------------------- initial events
        w.initial_events.push_back({cal::start_of_next_year(w.start_minute), 50, "world.year_start"});
        w.initial_events.push_back({cal::start_of_next_month(w.start_minute), 100, "market.monthly_review"});

        if (!validate_career_world(w, &result.error)) return result;
        result.ok = true;
        return result;
    }

    bool validate_career_world(const CareerWorld& w, std::string* error_message)
    {
        using namespace domain::career;
        const WorldCounts& c = w.counts;
        if (w.markets.size() != c.markets) return fail(error_message, "Market count does not match fixture.");
        if (w.companies.size() != 1U + c.npc_studios + c.distributors + c.exhibitors + c.ott_platforms)
        {
            return fail(error_message, "Company count does not match fixture.");
        }
        if (w.people.size() != static_cast<std::size_t>(c.actors) + c.directors + c.writers)
        {
            return fail(error_message, "People count does not match fixture.");
        }
        if (w.movies.size() != c.historical_movies) return fail(error_message, "Historical movie count does not match fixture.");

        std::set<std::string> currencies;
        for (const CurrencyRow& cur : w.currencies)
        {
            if (cur.code.size() != 3U || !currencies.insert(cur.code).second) return fail(error_message, "Invalid or duplicate currency.");
        }
        std::set<std::string> languages;
        for (const LanguageRow& l : w.languages) languages.insert(l.code);

        std::set<std::string> market_codes;
        for (std::size_t i = 0; i < w.markets.size(); ++i)
        {
            const MarketRow& m = w.markets[i];
            if (m.id != static_cast<std::int64_t>(i) + 1) return fail(error_message, "Market ids must be contiguous.");
            if (!market_codes.insert(m.code).second) return fail(error_message, "Duplicate market code.");
            if (currencies.count(m.currency_code) == 0U || languages.count(m.language_code) == 0U)
            {
                return fail(error_message, "Market references unknown currency or language.");
            }
            if (m.population <= 0 || m.avg_ticket_price_minor <= 0 || m.demand_index < 0 || m.demand_index > 10000)
            {
                return fail(error_message, "Market indicators out of range.");
            }
        }
        auto market_ok = [&](std::int64_t id) { return id >= 1 && id <= static_cast<std::int64_t>(w.markets.size()); };

        int players = 0;
        for (std::size_t i = 0; i < w.companies.size(); ++i)
        {
            const CompanyRow& co = w.companies[i];
            if (co.id != static_cast<std::int64_t>(i) + 1) return fail(error_message, "Company ids must be contiguous.");
            if (!market_ok(co.home_market_id)) return fail(error_message, "Company references unknown market.");
            if (co.currency_code != w.markets[static_cast<std::size_t>(co.home_market_id - 1)].currency_code)
            {
                return fail(error_message, "Company operating currency differs from its home market.");
            }
            if (co.roles == 0U) return fail(error_message, "Company has no role.");
            if (co.founded_at > w.start_minute) return fail(error_message, "Company founded after career start.");
            if (co.reputation < 0 || co.reputation > 10000) return fail(error_message, "Company reputation out of range.");
            if (co.opening_cash_minor < 0) return fail(error_message, "Company opening cash is negative.");
            if (co.is_player)
            {
                ++players;
                if (co.id != w.player_company_id || (co.roles & kRoleStudio) == 0U || co.opening_cash_minor <= 0)
                {
                    return fail(error_message, "Player company is invalid.");
                }
            }
        }
        if (players != 1) return fail(error_message, "Exactly one player company is required.");

        const std::int64_t youngest_birth = cal::add_months(w.start_minute, -12 * 16);
        for (std::size_t i = 0; i < w.people.size(); ++i)
        {
            const PersonRow& p = w.people[i];
            if (p.id != static_cast<std::int64_t>(i) + 1) return fail(error_message, "Person ids must be contiguous.");
            if (!market_ok(p.home_market_id)) return fail(error_message, "Person references unknown market.");
            if (p.born_at > youngest_birth) return fail(error_message, "Person is too young for the industry.");
            if ((p.professions & profession_bit(p.primary)) == 0U) return fail(error_message, "Primary profession missing.");
            if (p.debut_at != kNoMinute && p.debut_at < p.born_at) return fail(error_message, "Debut precedes birth.");
            const PersonAttributes& a = p.attributes;
            for (std::int64_t v : {a.craft, a.potential, a.professionalism, a.ambition, a.reliability})
            {
                if (v < 0 || v > 10000) return fail(error_message, "Person attribute out of range.");
            }
        }

        std::vector<std::int64_t> first_credit(w.people.size(), kNoMinute);
        for (std::size_t i = 0; i < w.movies.size(); ++i)
        {
            const HistoricalMovieRow& mv = w.movies[i];
            if (mv.id != static_cast<std::int64_t>(i) + 1) return fail(error_message, "Movie ids must be contiguous.");
            if (mv.studio_id < 1 || mv.studio_id > static_cast<std::int64_t>(w.companies.size()))
            {
                return fail(error_message, "Movie references unknown studio.");
            }
            const CompanyRow& studio = w.companies[static_cast<std::size_t>(mv.studio_id - 1)];
            if (studio.is_player || (studio.roles & kRoleStudio) == 0U) return fail(error_message, "Movie studio is not an NPC studio.");
            if (!(studio.founded_at <= mv.project_created_at && mv.project_created_at <= mv.movie_created_at &&
                  mv.movie_created_at <= mv.released_at && mv.released_at < w.start_minute))
            {
                return fail(error_message, "Movie chronology is invalid: " + mv.title);
            }
            if (!market_ok(mv.market_id) ||
                mv.currency_code != w.markets[static_cast<std::size_t>(mv.market_id - 1)].currency_code)
            {
                return fail(error_message, "Movie market or currency is invalid.");
            }
            if (mv.gross_minor < 0 || mv.admissions < 0 || mv.audience_score < 0 || mv.audience_score > 100 ||
                mv.quality < 0 || mv.quality > 10000 || mv.runtime_minutes == 0U)
            {
                return fail(error_message, "Movie values out of range.");
            }
            int directors = 0;
            int writers = 0;
            int leads = 0;
            std::set<std::pair<std::int64_t, int>> seen;
            for (const CreditRow& cr : mv.credits)
            {
                if (cr.person_id < 1 || cr.person_id > static_cast<std::int64_t>(w.people.size()))
                {
                    return fail(error_message, "Credit references unknown person.");
                }
                if (!seen.insert({cr.person_id, static_cast<int>(cr.role)}).second) return fail(error_message, "Duplicate credit.");
                const PersonRow& p = w.people[static_cast<std::size_t>(cr.person_id - 1)];
                const std::int32_t age = cal::completed_years_between(p.born_at, mv.released_at);
                const std::int32_t min_age = cr.role == CreditRole::Director ? 23 : (cr.role == CreditRole::Writer ? 20 : 16);
                if (age < min_age) return fail(error_message, "Credited person below minimum age at release.");
                const domain::career::Profession needed =
                    cr.role == CreditRole::Director ? Profession::Director
                    : (cr.role == CreditRole::Writer ? Profession::Writer : Profession::Actor);
                if ((p.professions & profession_bit(needed)) == 0U) return fail(error_message, "Credit role does not match profession.");
                if (cr.role == CreditRole::Director) ++directors;
                if (cr.role == CreditRole::Writer) ++writers;
                if (cr.role == CreditRole::LeadActor) ++leads;
                std::int64_t& fc = first_credit[static_cast<std::size_t>(cr.person_id - 1)];
                if (fc == kNoMinute || mv.released_at < fc) fc = mv.released_at;
            }
            if (directors != 1 || writers < 1 || leads < 1) return fail(error_message, "Movie lacks required credits.");
        }
        for (std::size_t i = 0; i < w.people.size(); ++i)
        {
            if (w.people[i].debut_at != first_credit[i]) return fail(error_message, "Debut does not match first credit.");
        }

        if (w.popularity.size() != w.people.size() * w.markets.size())
        {
            return fail(error_message, "Popularity must cover every person in every market.");
        }
        for (const PopularityRow& pr : w.popularity)
        {
            if (pr.rating < 0 || pr.rating > 10000) return fail(error_message, "Popularity out of range.");
        }
        for (const InitialEvent& e : w.initial_events)
        {
            if (e.due_minute <= w.start_minute) return fail(error_message, "Initial event must be in the future.");
        }
        return true;
    }
}
