#include "../../src/application/simulation/simulation_config.h"
#include "../../src/application/simulation/simulation_engine.h"
#include "../../src/application/simulation/simulation_fingerprint.h"
#include "../../src/application/world/world_generator.h"
#include "../../src/core/random/random_engine.h"
#include "../../src/domain/world/world_config.h"

#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
    using greenlight::application::simulation::SimulationConfig;
    using greenlight::application::simulation::SimulationEngine;
    using greenlight::application::simulation::compute_simulation_fingerprint;
    using greenlight::application::world::generate_world;
    using greenlight::core::random::RandomEngine;
    using greenlight::domain::world::WorldConfig;

    constexpr std::uint32_t kSeeds[] = {0U, 1U, 2026U, 2027U, 4294967295U};
    constexpr std::uint32_t kDrawCounts[] = {0U, 1U, 623U, 624U, 625U, 1000U, 10000U, 100000U};
    constexpr std::size_t kRawSamples = 10000U;
    constexpr std::size_t kBoundedSamples = 1000U;

    std::string make_vector_name(std::uint32_t seed, std::uint32_t draws, const char* ext)
    {
        std::ostringstream oss;
        oss << "rng_s" << seed << "_d" << draws << ext;
        return oss.str();
    }

    void append_u32_le(std::vector<std::uint8_t>& buf, std::uint32_t v)
    {
        buf.push_back(static_cast<std::uint8_t>(v & 0xFFU));
        buf.push_back(static_cast<std::uint8_t>((v >> 8U) & 0xFFU));
        buf.push_back(static_cast<std::uint8_t>((v >> 16U) & 0xFFU));
        buf.push_back(static_cast<std::uint8_t>((v >> 24U) & 0xFFU));
    }

    void append_i64_le(std::vector<std::uint8_t>& buf, std::int64_t sv)
    {
        const auto v = static_cast<std::uint64_t>(sv);
        for (int shift = 0; shift < 64; shift += 8)
        {
            buf.push_back(static_cast<std::uint8_t>((v >> shift) & 0xFFULL));
        }
    }

    std::uint32_t read_u32_le(const std::uint8_t* p) noexcept
    {
        return static_cast<std::uint32_t>(p[0]) |
               (static_cast<std::uint32_t>(p[1]) << 8U) |
               (static_cast<std::uint32_t>(p[2]) << 16U) |
               (static_cast<std::uint32_t>(p[3]) << 24U);
    }

    std::int64_t read_i64_le(const std::uint8_t* p) noexcept
    {
        std::uint64_t v = 0ULL;
        for (int i = 0; i < 8; ++i)
        {
            v |= static_cast<std::uint64_t>(p[i]) << (i * 8);
        }
        return static_cast<std::int64_t>(v);
    }

    bool write_binary_file(const std::string& path, const std::vector<std::uint8_t>& data)
    {
        std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return false;
        ofs.write(reinterpret_cast<const char*>(data.data()),
                  static_cast<std::streamsize>(data.size()));
        return ofs.good();
    }

    bool read_binary_file(const std::string& path, std::vector<std::uint8_t>& out_data)
    {
        std::ifstream ifs(path, std::ios::binary | std::ios::ate);
        if (!ifs.is_open()) return false;
        const std::streampos size = ifs.tellg();
        if (size < 0) return false;
        ifs.seekg(0, std::ios::beg);
        out_data.resize(static_cast<std::size_t>(size));
        if (!out_data.empty())
        {
            ifs.read(reinterpret_cast<char*>(out_data.data()), size);
        }
        return ifs.good();
    }

    std::vector<std::uint8_t> build_subsequent_sequence(RandomEngine& rng)
    {
        std::vector<std::uint8_t> seq;
        seq.reserve((kRawSamples * 4U) + (kBoundedSamples * 8U) + (kBoundedSamples * 4U));

        for (std::size_t i = 0U; i < kRawSamples; ++i)
        {
            append_u32_le(seq, rng.next_u32());
        }
        for (std::size_t i = 0U; i < kBoundedSamples; ++i)
        {
            std::int64_t v = 0LL;
            if (!rng.try_next_i64(1'000'000LL, 100'000'000LL, v))
            {
                return {};
            }
            append_i64_le(seq, v);
        }
        for (std::size_t i = 0U; i < kBoundedSamples; ++i)
        {
            std::uint32_t v = 0U;
            if (!rng.try_next_u32(50U, 500U, v))
            {
                return {};
            }
            append_u32_le(seq, v);
        }
        return seq;
    }

    bool compute_sim_continuation_artifacts(
        std::vector<std::uint8_t>& out_rng_day30,
        std::uint64_t& out_day90_fp
    )
    {
        const auto gen = generate_world(WorldConfig::mvp(), 2026U);
        if (!gen.ok) return false;

        const SimulationConfig cfg;
        SimulationEngine engine(gen.world, cfg, 2026U);
        if (!engine.is_initialized() || !engine.advance_days(30ULL)) return false;

        if (!engine.rng().serialize_state(out_rng_day30)) return false;

        if (!engine.advance_days(60ULL)) return false;
        out_day90_fp = compute_simulation_fingerprint(engine);
        return true;
    }

    int run_export(const std::string& dir)
    {
        int count = 0;
        for (const auto seed : kSeeds)
        {
            for (const auto draws : kDrawCounts)
            {
                RandomEngine rng(seed);
                for (std::uint32_t d = 0U; d < draws; ++d)
                {
                    (void)rng.next_u32();
                }

                std::vector<std::uint8_t> state_bytes;
                if (!rng.serialize_state(state_bytes))
                {
                    std::cerr << "FAIL: serialize_state failed for seed=" << seed
                              << " draws=" << draws << '\n';
                    return 1;
                }

                const auto seq_bytes = build_subsequent_sequence(rng);
                if (seq_bytes.empty())
                {
                    std::cerr << "FAIL: build_subsequent_sequence failed.\n";
                    return 1;
                }

                const std::string bin_path = dir + "/" + make_vector_name(seed, draws, ".bin");
                const std::string seq_path = dir + "/" + make_vector_name(seed, draws, ".seq");
                if (!write_binary_file(bin_path, state_bytes) ||
                    !write_binary_file(seq_path, seq_bytes))
                {
                    std::cerr << "FAIL: Unable to write export files in " << dir << '\n';
                    return 1;
                }
                ++count;
            }
        }

        std::vector<std::uint8_t> sim_rng_bytes;
        std::uint64_t sim_fp90 = 0ULL;
        if (!compute_sim_continuation_artifacts(sim_rng_bytes, sim_fp90) ||
            !write_binary_file(dir + "/sim_day30_rng.bin", sim_rng_bytes))
        {
            std::cerr << "FAIL: Failed to export simulation continuation RNG.\n";
            return 1;
        }

        std::ofstream fp_out(dir + "/sim_day90_fp.txt", std::ios::trunc);
        if (!fp_out.is_open())
        {
            std::cerr << "FAIL: Unable to write sim_day90_fp.txt\n";
            return 1;
        }
        fp_out << sim_fp90 << '\n';

        std::cout << "EXPORT OK: " << count << " RNG state/sequence vectors + simulation continuation written to "
                  << dir << '\n';
        return 0;
    }

    int run_verify(const std::string& dir)
    {
        int passed = 0;
        int total = 0;

        for (const auto seed : kSeeds)
        {
            for (const auto draws : kDrawCounts)
            {
                ++total;
                const std::string bin_path = dir + "/" + make_vector_name(seed, draws, ".bin");
                const std::string seq_path = dir + "/" + make_vector_name(seed, draws, ".seq");

                std::vector<std::uint8_t> state_bytes;
                std::vector<std::uint8_t> expected_seq;
                if (!read_binary_file(bin_path, state_bytes) ||
                    !read_binary_file(seq_path, expected_seq))
                {
                    std::cerr << "[FAIL] Missing vector files for seed=" << seed
                              << " draws=" << draws << '\n';
                    return 1;
                }

                RandomEngine restored(999U);
                std::string err;
                if (!restored.restore_state(state_bytes, &err))
                {
                    std::cerr << "[FAIL] restore_state failed for seed=" << seed
                              << " draws=" << draws << ": " << err << '\n';
                    return 1;
                }

                const auto actual_seq = build_subsequent_sequence(restored);
                if (actual_seq.size() != expected_seq.size() || actual_seq != expected_seq)
                {
                    std::cerr << "[FAIL] Sequence mismatch for seed=" << seed
                              << " draws=" << draws << '\n';
                    return 1;
                }

                ++passed;
            }
        }

        // Negative checks on imported state: malformed + unsupported version.
        {
            std::vector<std::uint8_t> sample_bin;
            if (!read_binary_file(dir + "/" + make_vector_name(2026U, 1000U, ".bin"), sample_bin))
            {
                return 1;
            }
            RandomEngine guard(42U);
            const std::uint64_t guard_fp = guard.state_fingerprint();

            auto truncated = sample_bin;
            truncated.pop_back();
            if (guard.restore_state(truncated) || guard.state_fingerprint() != guard_fp)
            {
                std::cerr << "[FAIL] Malformed truncated state was accepted or mutated RNG.\n";
                return 1;
            }

            auto bad_ver = sample_bin;
            bad_ver[4] = 99U; // version = 99
            if (guard.restore_state(bad_ver) || guard.state_fingerprint() != guard_fp)
            {
                std::cerr << "[FAIL] Unsupported version state was accepted or mutated RNG.\n";
                return 1;
            }
        }

        // Cross-platform simulation continuation check from imported day-30 RNG state.
        {
            std::vector<std::uint8_t> imported_rng;
            if (!read_binary_file(dir + "/sim_day30_rng.bin", imported_rng))
            {
                std::cerr << "[FAIL] Missing sim_day30_rng.bin\n";
                return 1;
            }
            std::ifstream fp_in(dir + "/sim_day90_fp.txt");
            std::uint64_t expected_fp90 = 0ULL;
            if (!(fp_in >> expected_fp90))
            {
                std::cerr << "[FAIL] Invalid sim_day90_fp.txt\n";
                return 1;
            }

            const auto gen = generate_world(WorldConfig::mvp(), 2026U);
            const SimulationConfig cfg;
            SimulationEngine local_sim(gen.world, cfg, 2026U);
            if (!gen.ok || !local_sim.advance_days(30ULL))
            {
                return 1;
            }

            SimulationEngine restored_sim(gen.world, cfg, 77777U);
            std::string err;
            if (!restored_sim.try_restore_snapshot(local_sim.state(), cfg, imported_rng, &err))
            {
                std::cerr << "[FAIL] Simulation snapshot restore failed: " << err << '\n';
                return 1;
            }

            if (!restored_sim.advance_days(60ULL))
            {
                return 1;
            }

            const std::uint64_t actual_fp90 = compute_simulation_fingerprint(restored_sim);
            if (actual_fp90 != expected_fp90)
            {
                std::cerr << "[FAIL] Simulation continuation fingerprint mismatch: expected "
                          << expected_fp90 << ", got " << actual_fp90 << '\n';
                return 1;
            }
        }

        std::cout << "VERIFY OK: " << passed << "/" << total
                  << " bidirectional RNG vectors (10,000 raw + 2,000 bounded draws each), "
                  << "malformed/version rejection, and simulation continuation PASSED.\n";
        return 0;
    }

    int run_self_test()
    {
        int passed = 0;
        int total = 0;

        for (const auto seed : kSeeds)
        {
            for (const auto draws : kDrawCounts)
            {
                ++total;
                RandomEngine orig(seed);
                for (std::uint32_t d = 0U; d < draws; ++d)
                {
                    (void)orig.next_u32();
                }

                std::vector<std::uint8_t> bin;
                if (!orig.serialize_state(bin)) return 1;

                RandomEngine rest(123U);
                if (!rest.restore_state(bin)) return 1;

                if (build_subsequent_sequence(orig) != build_subsequent_sequence(rest))
                {
                    return 1;
                }
                ++passed;
            }
        }

        std::cout << "SELF-TEST OK: " << passed << "/" << total << " vectors passed.\n";
        return 0;
    }
}

int main(int argc, char* argv[])
{
    std::string mode = "self-test";
    std::string dir = ".";

    for (int i = 1; i < argc; ++i)
    {
        const std::string arg(argv[i]);
        if (arg.rfind("--mode=", 0) == 0)
        {
            mode = arg.substr(7);
        }
        else if (arg.rfind("--dir=", 0) == 0)
        {
            dir = arg.substr(6);
        }
    }

    if (mode == "export") return run_export(dir);
    if (mode == "verify") return run_verify(dir);
    if (mode == "self-test") return run_self_test();

    std::cerr << "Unknown --mode=" << mode << " (expected export, verify, or self-test)\n";
    return 1;
}
