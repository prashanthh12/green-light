#include "../../src/core/random/random_engine.h"
#include "../../src/domain/world/world.h"
#include "../../src/domain/world/world_config.h"
#include "../../src/domain/world/world_entities.h"
#include "../../src/application/world/world_fingerprint.h"
#include "../../src/application/world/world_generator.h"
#include "../../src/application/world/world_validator.h"
#include "../../benchmarks/baseline_workload.h"

#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace
{
    using greenlight::application::world::compute_world_fingerprint;
    using greenlight::application::world::generate_world;
    using greenlight::application::world::validate_world;
    using greenlight::core::random::RandomEngine;
    using greenlight::domain::world::World;
    using greenlight::domain::world::WorldConfig;

    bool worlds_equal(const World& a, const World& b)
    {
        if (a.markets.size() != b.markets.size() ||
            a.studios.size() != b.studios.size() ||
            a.actors.size() != b.actors.size() ||
            a.directors.size() != b.directors.size() ||
            a.movies.size() != b.movies.size() ||
            a.screens.size() != b.screens.size())
        {
            return false;
        }

        for (std::size_t i = 0; i < a.markets.size(); ++i)
        {
            if (a.markets[i].id != b.markets[i].id ||
                a.markets[i].demand != b.markets[i].demand)
            {
                return false;
            }
        }
        for (std::size_t i = 0; i < a.studios.size(); ++i)
        {
            if (a.studios[i].id != b.studios[i].id ||
                a.studios[i].market_id != b.studios[i].market_id ||
                a.studios[i].cash != b.studios[i].cash)
            {
                return false;
            }
        }
        for (std::size_t i = 0; i < a.actors.size(); ++i)
        {
            if (a.actors[i].id != b.actors[i].id ||
                a.actors[i].market_id != b.actors[i].market_id ||
                a.actors[i].skill != b.actors[i].skill ||
                a.actors[i].popularity != b.actors[i].popularity)
            {
                return false;
            }
        }
        for (std::size_t i = 0; i < a.directors.size(); ++i)
        {
            if (a.directors[i].id != b.directors[i].id ||
                a.directors[i].market_id != b.directors[i].market_id ||
                a.directors[i].skill != b.directors[i].skill ||
                a.directors[i].popularity != b.directors[i].popularity)
            {
                return false;
            }
        }
        for (std::size_t i = 0; i < a.movies.size(); ++i)
        {
            if (a.movies[i].id != b.movies[i].id ||
                a.movies[i].studio_id != b.movies[i].studio_id ||
                a.movies[i].director_id != b.movies[i].director_id ||
                a.movies[i].lead_actor_id != b.movies[i].lead_actor_id ||
                a.movies[i].release_year != b.movies[i].release_year)
            {
                return false;
            }
        }
        for (std::size_t i = 0; i < a.screens.size(); ++i)
        {
            if (a.screens[i].id != b.screens[i].id ||
                a.screens[i].market_id != b.screens[i].market_id ||
                a.screens[i].seating_capacity != b.screens[i].seating_capacity)
            {
                return false;
            }
        }
        return true;
    }

    bool check_counts(const WorldConfig& cfg, std::uint64_t expected_total)
    {
        const auto gen = generate_world(cfg, 2026U);
        if (!gen.ok)
        {
            return false;
        }
        if (gen.world.markets.size() != cfg.market_count ||
            gen.world.studios.size() != cfg.studio_count ||
            gen.world.actors.size() != cfg.actor_count ||
            gen.world.directors.size() != cfg.director_count ||
            gen.world.movies.size() != cfg.movie_count ||
            gen.world.screens.size() != cfg.screen_count)
        {
            return false;
        }
        if (gen.world.total_entities() != expected_total)
        {
            return false;
        }
        return validate_world(gen.world, cfg).valid;
    }

    bool test_wg_001() { return check_counts(WorldConfig::mvp(), 1780ULL); }
    bool test_wg_002() { return check_counts(WorldConfig::medium(), 26325ULL); }
    bool test_wg_003() { return check_counts(WorldConfig::stress(), 231695ULL); }

    bool test_wg_004()
    {
        const auto cfg = WorldConfig::mvp();
        const auto gen = generate_world(cfg, 2026U);
        if (!gen.ok) return false;

        auto check_seq = [](const auto& vec) -> bool
        {
            for (std::size_t i = 0; i < vec.size(); ++i)
            {
                if (vec[i].id == 0U || vec[i].id != static_cast<std::uint32_t>(i + 1U))
                {
                    return false;
                }
            }
            return true;
        };

        return check_seq(gen.world.markets) &&
               check_seq(gen.world.studios) &&
               check_seq(gen.world.actors) &&
               check_seq(gen.world.directors) &&
               check_seq(gen.world.movies) &&
               check_seq(gen.world.screens);
    }

    bool test_wg_005()
    {
        const auto cfg = WorldConfig::mvp();
        const auto gen = generate_world(cfg, 2026U);
        return gen.ok && validate_world(gen.world, cfg).valid;
    }

    bool test_wg_006()
    {
        const auto cfg = WorldConfig::medium();
        const auto gen = generate_world(cfg, 2026U);
        if (!gen.ok) return false;

        for (const auto& m : gen.world.markets)
        {
            if (m.demand < 1U || m.demand > 100U) return false;
        }
        for (const auto& s : gen.world.studios)
        {
            if (s.cash < 1'000'000LL || s.cash > 100'000'000LL) return false;
        }
        for (const auto& a : gen.world.actors)
        {
            if (a.skill < 1U || a.skill > 100U || a.popularity < 1U || a.popularity > 100U) return false;
        }
        for (const auto& d : gen.world.directors)
        {
            if (d.skill < 1U || d.skill > 100U || d.popularity < 1U || d.popularity > 100U) return false;
        }
        for (const auto& mv : gen.world.movies)
        {
            if (mv.release_year < 2000U || mv.release_year > 2025U) return false;
        }
        for (const auto& sc : gen.world.screens)
        {
            if (sc.seating_capacity < 50U || sc.seating_capacity > 500U) return false;
        }
        return true;
    }

    bool test_wg_007()
    {
        const auto cfg = WorldConfig::mvp();
        const auto a = generate_world(cfg, 2026U);
        const auto b = generate_world(cfg, 2026U);
        if (!a.ok || !b.ok) return false;

        return worlds_equal(a.world, b.world) &&
               compute_world_fingerprint(a.world) == compute_world_fingerprint(b.world);
    }

    bool test_wg_008()
    {
        const auto cfg = WorldConfig::mvp();
        const auto a = generate_world(cfg, 2026U);
        const auto b = generate_world(cfg, 2027U);
        if (!a.ok || !b.ok) return false;

        return !worlds_equal(a.world, b.world) &&
               compute_world_fingerprint(a.world) != compute_world_fingerprint(b.world);
    }

    bool test_wg_009()
    {
        const auto cfg = WorldConfig::mvp();
        auto gen = generate_world(cfg, 2026U);
        if (!gen.ok) return false;

        // Corrupt studio market_id to non-existent market.
        gen.world.studios[0].market_id = 9999U;
        if (validate_world(gen.world, cfg).valid) return false;

        // Corrupt screen market_id to 0 (invalid ID).
        auto gen2 = generate_world(cfg, 2026U);
        gen2.world.screens[0].market_id = 0U;
        return !validate_world(gen2.world, cfg).valid;
    }

    bool test_wg_010()
    {
        const auto cfg = WorldConfig::mvp();
        {
            auto gen = generate_world(cfg, 2026U);
            gen.world.movies[0].studio_id = 9999U;
            if (validate_world(gen.world, cfg).valid) return false;
        }
        {
            auto gen = generate_world(cfg, 2026U);
            gen.world.movies[0].director_id = 9999U;
            if (validate_world(gen.world, cfg).valid) return false;
        }
        {
            auto gen = generate_world(cfg, 2026U);
            gen.world.movies[0].lead_actor_id = 9999U;
            if (validate_world(gen.world, cfg).valid) return false;
        }
        return true;
    }

    bool test_wg_011()
    {
        const auto cfg = WorldConfig::mvp();
        {
            auto gen = generate_world(cfg, 2026U);
            gen.world.actors[1].id = gen.world.actors[0].id;
            if (validate_world(gen.world, cfg).valid) return false;
        }
        {
            auto gen = generate_world(cfg, 2026U);
            gen.world.markets[0].id = 0U;
            if (validate_world(gen.world, cfg).valid) return false;
        }
        return true;
    }

    bool test_wg_012()
    {
        const auto cfg = WorldConfig::mvp();
        auto check_corrupt = [&](auto mutator) -> bool
        {
            auto gen = generate_world(cfg, 2026U);
            mutator(gen.world);
            return !validate_world(gen.world, cfg).valid;
        };

        return check_corrupt([](World& w) { w.markets[0].demand = 0U; }) &&
               check_corrupt([](World& w) { w.markets[0].demand = 101U; }) &&
               check_corrupt([](World& w) { w.studios[0].cash = 999'999LL; }) &&
               check_corrupt([](World& w) { w.studios[0].cash = 100'000'001LL; }) &&
               check_corrupt([](World& w) { w.actors[0].skill = 101U; }) &&
               check_corrupt([](World& w) { w.directors[0].popularity = 0U; }) &&
               check_corrupt([](World& w) { w.movies[0].release_year = 1999U; }) &&
               check_corrupt([](World& w) { w.movies[0].release_year = 2026U; }) &&
               check_corrupt([](World& w) { w.screens[0].seating_capacity = 49U; }) &&
               check_corrupt([](World& w) { w.screens[0].seating_capacity = 501U; });
    }

    bool test_wg_013()
    {
        const WorldConfig no_markets_with_studios{
            .market_count = 0U, .studio_count = 1U
        };
        const WorldConfig no_markets_with_screens{
            .market_count = 0U, .screen_count = 1U
        };
        const WorldConfig movies_without_studios{
            .market_count = 1U, .studio_count = 0U, .actor_count = 1U,
            .director_count = 1U, .movie_count = 1U
        };
        const WorldConfig movies_without_directors{
            .market_count = 1U, .studio_count = 1U, .actor_count = 1U,
            .director_count = 0U, .movie_count = 1U
        };
        const WorldConfig movies_without_actors{
            .market_count = 1U, .studio_count = 1U, .actor_count = 0U,
            .director_count = 1U, .movie_count = 1U
        };

        return !generate_world(no_markets_with_studios, 2026U).ok &&
               !generate_world(no_markets_with_screens, 2026U).ok &&
               !generate_world(movies_without_studios, 2026U).ok &&
               !generate_world(movies_without_directors, 2026U).ok &&
               !generate_world(movies_without_actors, 2026U).ok;
    }

    bool test_wg_014()
    {
        const auto cfg = WorldConfig::mvp();
        const auto gen = generate_world(cfg, 2026U);
        if (!gen.ok) return false;

        const auto& w = gen.world;
        const std::uint64_t expected_raw =
            w.markets.size() * sizeof(greenlight::domain::world::Market) +
            w.studios.size() * sizeof(greenlight::domain::world::Studio) +
            w.actors.size() * sizeof(greenlight::domain::world::Actor) +
            w.directors.size() * sizeof(greenlight::domain::world::Director) +
            w.movies.size() * sizeof(greenlight::domain::world::Movie) +
            w.screens.size() * sizeof(greenlight::domain::world::CinemaScreen);

        const std::uint64_t expected_cap =
            w.markets.capacity() * sizeof(greenlight::domain::world::Market) +
            w.studios.capacity() * sizeof(greenlight::domain::world::Studio) +
            w.actors.capacity() * sizeof(greenlight::domain::world::Actor) +
            w.directors.capacity() * sizeof(greenlight::domain::world::Director) +
            w.movies.capacity() * sizeof(greenlight::domain::world::Movie) +
            w.screens.capacity() * sizeof(greenlight::domain::world::CinemaScreen);

        return w.raw_entity_bytes() == expected_raw &&
               w.allocated_capacity_bytes() == expected_cap &&
               w.allocated_capacity_bytes() >= w.raw_entity_bytes();
    }

    bool test_wg_015()
    {
        const std::vector<std::size_t> sizes = {1000, 10000, 100000, 1000000};
        constexpr std::uint32_t ticket_price = 250;

        for (const auto size : sizes)
        {
            std::vector<std::uint32_t> ticket_sales;
            ticket_sales.reserve(size);
            for (std::size_t i = 0; i < size; ++i)
            {
                ticket_sales.push_back(static_cast<std::uint32_t>((i % 1000) + 1));
            }

            const std::uint64_t expected =
                500500ULL * ticket_price * (size / 1000);
            const std::uint64_t actual =
                greenlight::benchmark::calculate_total_revenue(ticket_sales, ticket_price);
            if (actual != expected)
            {
                return false;
            }
        }
        return true;
    }

    bool test_wg_016()
    {
        // Standard C++11/20 reference check: 10,000th output of mt19937(5489) == 4123659995.
        RandomEngine std_ref(5489U);
        std::uint32_t val = 0U;
        for (int i = 0; i < 10000; ++i)
        {
            val = std_ref.next_u32();
        }
        if (val != 4123659995U)
        {
            return false;
        }

        // Invalid ranges must return false and leave output untouched.
        RandomEngine rng(2026U);
        std::uint32_t u32_out = 777U;
        std::int32_t i32_out = -42;
        std::int64_t i64_out = 123456LL;

        if (rng.try_next_u32(10U, 5U, u32_out) || u32_out != 777U) return false;
        if (rng.try_next_i32(5, -5, i32_out) || i32_out != -42) return false;
        if (rng.try_next_i64(100LL, 99LL, i64_out) || i64_out != 123456LL) return false;

        // Degenerate single-value range.
        if (!rng.try_next_u32(42U, 42U, u32_out) || u32_out != 42U) return false;
        if (!rng.try_next_i32(-7, -7, i32_out) || i32_out != -7) return false;
        if (!rng.try_next_i64(999LL, 999LL, i64_out) || i64_out != 999LL) return false;

        // Bounded range invariants across 10,000 draws.
        for (int i = 0; i < 10000; ++i)
        {
            if (!rng.try_next_u32(50U, 500U, u32_out) || u32_out < 50U || u32_out > 500U)
            {
                return false;
            }
            if (!rng.try_next_i32(-10, 10, i32_out) || i32_out < -10 || i32_out > 10)
            {
                return false;
            }
            if (!rng.try_next_i64(1'000'000LL, 100'000'000LL, i64_out) ||
                i64_out < 1'000'000LL || i64_out > 100'000'000LL)
            {
                return false;
            }
        }

        return true;
    }
}

int main()
{
    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)();
    };

    const TestCase tests[] = {
        {"WG-001", "MVP entity counts", test_wg_001},
        {"WG-002", "Medium entity counts", test_wg_002},
        {"WG-003", "Stress entity counts", test_wg_003},
        {"WG-004", "Unique IDs", test_wg_004},
        {"WG-005", "Valid entity relationships", test_wg_005},
        {"WG-006", "Valid generated attribute ranges", test_wg_006},
        {"WG-007", "Same seed reproducibility", test_wg_007},
        {"WG-008", "Different seed variation", test_wg_008},
        {"WG-009", "Invalid market reference rejection", test_wg_009},
        {"WG-010", "Invalid movie reference rejection", test_wg_010},
        {"WG-011", "Duplicate ID rejection", test_wg_011},
        {"WG-012", "Invalid attribute rejection", test_wg_012},
        {"WG-013", "Invalid configuration rejection", test_wg_013},
        {"WG-014", "Storage estimation correctness", test_wg_014},
        {"WG-015", "Existing T1.1 benchmark regression", test_wg_015},
        {"WG-016", "PRNG reference sequence and bounded-range tests", test_wg_016},
    };

    int passed = 0;
    const int total = static_cast<int>(sizeof(tests) / sizeof(tests[0]));

    std::cout << "========================================\n";
    std::cout << " THE GREENLIGHT - WORLD GENERATION TESTS\n";
    std::cout << "========================================\n";

    for (const auto& t : tests)
    {
        const bool ok = t.fn();
        std::cout << "[" << (ok ? "PASS" : "FAIL") << "] "
                  << t.id << " - " << t.name << '\n';
        if (ok)
        {
            ++passed;
        }
    }

    std::cout << "----------------------------------------\n";
    std::cout << "Passed: " << passed << "/" << total << '\n';
    std::cout << "========================================\n";

    return passed == total ? 0 : 1;
}
