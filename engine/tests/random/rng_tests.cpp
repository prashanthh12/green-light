#include "../../src/core/random/random_engine.h"
#include "../../src/application/simulation/simulation_config.h"
#include "../../src/application/simulation/simulation_engine.h"
#include "../../src/application/simulation/simulation_fingerprint.h"
#include "../../src/application/world/world_fingerprint.h"
#include "../../src/application/world/world_generator.h"
#include "../../src/domain/world/world_config.h"

#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace
{
    using greenlight::application::simulation::SimulationConfig;
    using greenlight::application::simulation::SimulationEngine;
    using greenlight::application::simulation::compute_simulation_fingerprint;
    using greenlight::application::world::compute_world_fingerprint;
    using greenlight::application::world::generate_world;
    using greenlight::core::random::RandomEngine;
    using greenlight::domain::world::WorldConfig;

    void write_u32_le(std::vector<std::uint8_t>& buf, std::size_t offset, std::uint32_t value)
    {
        buf[offset] = static_cast<std::uint8_t>(value & 0xFFU);
        buf[offset + 1U] = static_cast<std::uint8_t>((value >> 8U) & 0xFFU);
        buf[offset + 2U] = static_cast<std::uint8_t>((value >> 16U) & 0xFFU);
        buf[offset + 3U] = static_cast<std::uint8_t>((value >> 24U) & 0xFFU);
    }

    void recompute_footer_checksum(std::vector<std::uint8_t>& buf)
    {
        constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
        constexpr std::uint64_t kFnvPrime = 1099511628211ULL;
        const std::size_t payload_size = buf.size() - 8U;

        std::uint64_t hash = kFnvOffsetBasis;
        for (std::size_t i = 0; i < payload_size; ++i)
        {
            hash ^= static_cast<std::uint64_t>(buf[i]);
            hash *= kFnvPrime;
        }
        for (int i = 0; i < 8; ++i)
        {
            buf[payload_size + static_cast<std::size_t>(i)] =
                static_cast<std::uint8_t>((hash >> (i * 8)) & 0xFFULL);
        }
    }

    bool test_rng_001()
    {
        const std::uint32_t seeds[] = {0U, 1U, 5489U, 2026U, 2027U, 0xFFFFFFFFU};
        for (const auto s : seeds)
        {
            RandomEngine a(s);
            RandomEngine b(s);
            for (int i = 0; i < 10000; ++i)
            {
                if (a.next_u32() != b.next_u32()) return false;
            }
        }
        return true;
    }

    bool test_rng_002()
    {
        RandomEngine rng(2026U);
        const std::uint64_t fp0 = rng.state_fingerprint();
        (void)rng.next_u32();
        const std::uint64_t fp1 = rng.state_fingerprint();
        for (int i = 0; i < 99; ++i) (void)rng.next_u32();
        const std::uint64_t fp100 = rng.state_fingerprint();
        for (int i = 0; i < 900; ++i) (void)rng.next_u32();
        const std::uint64_t fp1000 = rng.state_fingerprint();

        return fp0 != 0ULL &&
               fp0 != fp1 &&
               fp1 != fp100 &&
               fp100 != fp1000;
    }

    bool test_rng_003()
    {
        const std::uint32_t seeds[] = {0U, 5489U, 2026U, 2027U};
        const int draw_counts[] = {0, 1, 623, 624, 625, 5000};

        for (const auto s : seeds)
        {
            for (const int draws : draw_counts)
            {
                RandomEngine orig(s);
                for (int i = 0; i < draws; ++i) (void)orig.next_u32();

                std::vector<std::uint8_t> bytes;
                std::string err;
                if (!orig.serialize_state(bytes, &err)) return false;

                RandomEngine restored(999U);
                if (!restored.restore_state(bytes, &err)) return false;

                if (restored.seed() != orig.seed() ||
                    restored.state_fingerprint() != orig.state_fingerprint())
                {
                    return false;
                }
            }
        }
        return true;
    }

    bool test_rng_004()
    {
        RandomEngine orig(2026U);
        for (int i = 0; i < 1337; ++i) (void)orig.next_u32();

        std::vector<std::uint8_t> bytes;
        if (!orig.serialize_state(bytes)) return false;

        RandomEngine restored(42U);
        if (!restored.restore_state(bytes)) return false;

        for (int i = 0; i < 10000; ++i)
        {
            if (orig.next_u32() != restored.next_u32()) return false;

            std::int64_t orig_v = 0;
            std::int64_t rest_v = 0;
            if (!orig.try_next_i64(1'000'000LL, 100'000'000LL, orig_v) ||
                !restored.try_next_i64(1'000'000LL, 100'000'000LL, rest_v) ||
                orig_v != rest_v)
            {
                return false;
            }
        }
        return true;
    }

    bool test_rng_005()
    {
        RandomEngine base(2026U);
        std::vector<std::uint8_t> valid;
        if (!base.serialize_state(valid)) return false;

        RandomEngine target(777U);
        std::string err;

        // 1. Empty payload
        if (target.restore_state({}, &err)) return false;

        // 2. Truncated payload
        {
            auto truncated = valid;
            truncated.pop_back();
            if (target.restore_state(truncated, &err)) return false;
        }

        // 3. Extra trailing byte
        {
            auto extended = valid;
            extended.push_back(0x00);
            if (target.restore_state(extended, &err)) return false;
        }

        // 4. Bad magic
        {
            auto bad_magic = valid;
            bad_magic[0] = 'X';
            if (target.restore_state(bad_magic, &err)) return false;
        }

        // 5. Corrupted payload bit (checksum mismatch)
        {
            auto corrupted = valid;
            corrupted[32] ^= 0x01U;
            if (target.restore_state(corrupted, &err)) return false;
        }

        // 6. All-zero degenerate MT state with valid checksum
        {
            auto zero_state = valid;
            for (std::size_t i = 16U; i < 16U + (624U * 4U); ++i)
            {
                zero_state[i] = 0U;
            }
            recompute_footer_checksum(zero_state);
            if (target.restore_state(zero_state, &err)) return false;
        }

        // 7. Unsupported algorithm ID with valid checksum
        {
            auto bad_algo = valid;
            write_u32_le(bad_algo, 8U, 999U);
            recompute_footer_checksum(bad_algo);
            if (target.restore_state(bad_algo, &err)) return false;
        }

        return true;
    }

    bool test_rng_006()
    {
        RandomEngine engine(2026U);
        for (int i = 0; i < 250; ++i) (void)engine.next_u32();

        const std::uint64_t fp_before = engine.state_fingerprint();
        RandomEngine expected(2026U);
        for (int i = 0; i < 250; ++i) (void)expected.next_u32();

        std::vector<std::uint8_t> valid;
        if (!engine.serialize_state(valid)) return false;
        auto bad = valid;
        bad[20] ^= 0xFFU;

        std::string err;
        if (engine.restore_state(bad, &err)) return false;
        if (engine.restore_state({}, &err)) return false;

        if (engine.state_fingerprint() != fp_before) return false;
        for (int i = 0; i < 500; ++i)
        {
            if (engine.next_u32() != expected.next_u32()) return false;
        }
        return true;
    }

    bool test_rng_007()
    {
        const auto world = generate_world(WorldConfig::mvp(), 2026U).world;
        const SimulationConfig cfg;

        SimulationEngine a(world, cfg, 2026U);
        SimulationEngine b(world, cfg, 2026U);
        if (!a.advance_days(15ULL) || !b.advance_days(15ULL)) return false;

        const std::uint64_t fp_before = compute_simulation_fingerprint(a);
        if (fp_before != compute_simulation_fingerprint(b)) return false;

        // Advance a separate RNG with same seed and inject into b's identical state.
        RandomEngine diverged_rng(2026U);
        for (int i = 0; i < 5000; ++i) (void)diverged_rng.next_u32();
        std::vector<std::uint8_t> diverged_bytes;
        if (!diverged_rng.serialize_state(diverged_bytes)) return false;

        std::string err;
        if (!b.try_restore_snapshot(b.state(), b.config(), diverged_bytes, &err))
        {
            return false;
        }

        const std::uint64_t fp_after = compute_simulation_fingerprint(b);
        return fp_before != fp_after;
    }

    bool test_rng_008()
    {
        const auto world = generate_world(WorldConfig::mvp(), 2026U).world;
        const SimulationConfig cfg;

        SimulationEngine uninterrupted(world, cfg, 2026U);
        if (!uninterrupted.advance_days(30ULL)) return false;

        // Capture full simulation + RNG snapshot at day 30.
        std::vector<std::uint8_t> rng_bytes;
        if (!uninterrupted.rng().serialize_state(rng_bytes)) return false;
        const auto saved_state = uninterrupted.state();
        const auto saved_cfg = uninterrupted.config();

        // Restore into a fresh SimulationEngine initialized with a completely different seed.
        SimulationEngine restored(world, cfg, 99999U);
        std::string err;
        if (!restored.try_restore_snapshot(saved_state, saved_cfg, rng_bytes, &err))
        {
            return false;
        }

        if (compute_simulation_fingerprint(uninterrupted) !=
            compute_simulation_fingerprint(restored))
        {
            return false;
        }

        // Continue both simulations for 60 more days.
        if (!uninterrupted.advance_days(60ULL) || !restored.advance_days(60ULL))
        {
            return false;
        }

        return compute_simulation_fingerprint(uninterrupted) ==
               compute_simulation_fingerprint(restored) &&
               uninterrupted.state().metrics.productions_initiated ==
                   restored.state().metrics.productions_initiated &&
               uninterrupted.state().metrics.productions_completed ==
                   restored.state().metrics.productions_completed &&
               uninterrupted.state().metrics.total_expenses_recorded ==
                   restored.state().metrics.total_expenses_recorded;
    }

    bool test_rng_009()
    {
        RandomEngine engine(2026U);
        std::vector<std::uint8_t> valid;
        if (!engine.serialize_state(valid)) return false;
        const std::uint64_t fp_before = engine.state_fingerprint();

        const std::uint32_t bad_versions[] = {0U, 2U, 999U};
        for (const auto ver : bad_versions)
        {
            auto payload = valid;
            write_u32_le(payload, 4U, ver);
            recompute_footer_checksum(payload);

            std::string err;
            if (engine.restore_state(payload, &err)) return false;
        }

        return engine.state_fingerprint() == fp_before;
    }

    bool test_rng_010()
    {
        const auto mvp = generate_world(WorldConfig::mvp(), 2026U);
        const auto med = generate_world(WorldConfig::medium(), 2026U);
        const auto str = generate_world(WorldConfig::stress(), 2026U);

        return mvp.ok && med.ok && str.ok &&
               compute_world_fingerprint(mvp.world) == 0x2772ee9e8f64428cULL &&
               compute_world_fingerprint(med.world) == 0x49cc92420a475b31ULL &&
               compute_world_fingerprint(str.world) == 0xb58d88a35fd11af4ULL;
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
        {"RNG-001", "Identical seeds generate identical sequences", test_rng_001},
        {"RNG-002", "Consuming random values changes the RNG state", test_rng_002},
        {"RNG-003", "State serialization and restoration round-trip", test_rng_003},
        {"RNG-004", "Restored RNG produces identical subsequent values", test_rng_004},
        {"RNG-005", "Malformed serialized state rejected", test_rng_005},
        {"RNG-006", "Failed restoration preserves existing state", test_rng_006},
        {"RNG-007", "Simulation fingerprint includes current RNG state", test_rng_007},
        {"RNG-008", "Simulation continuation after RNG restoration is deterministic", test_rng_008},
        {"RNG-009", "Unsupported state-format version rejected", test_rng_009},
        {"RNG-010", "Existing world generation fingerprints remain unchanged", test_rng_010},
    };

    int passed = 0;
    const int total = static_cast<int>(sizeof(tests) / sizeof(tests[0]));

    std::cout << "==========================================\n";
    std::cout << " THE GREENLIGHT - RNG HARDENING TESTS\n";
    std::cout << "==========================================\n";

    for (const auto& t : tests)
    {
        const bool ok = t.fn();
        std::cout << "[" << (ok ? "PASS" : "FAIL") << "] "
                  << t.id << " - " << t.name << '\n';
        if (ok) ++passed;
    }

    std::cout << "------------------------------------------\n";
    std::cout << "Passed: " << passed << "/" << total << '\n';
    std::cout << "==========================================\n";

    return passed == total ? 0 : 1;
}
