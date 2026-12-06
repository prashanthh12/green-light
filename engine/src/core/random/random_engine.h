#ifndef GREENLIGHT_CORE_RANDOM_RANDOM_ENGINE_H
#define GREENLIGHT_CORE_RANDOM_RANDOM_ENGINE_H

#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace greenlight::core::random
{
    /**
     * Deterministic pseudo-random number generator wrapper.
     *
     * Backed by std::mt19937 with explicit 32-bit seeding, unbiased rejection
     * sampling for bounded integer ranges, and versioned binary state
     * serialization/restoration.
     */
    class RandomEngine
    {
    public:
        static constexpr std::uint32_t kStateFormatVersion = 1U;
        static constexpr std::uint32_t kAlgorithmMt19937 = 1U;

        explicit RandomEngine(std::uint32_t seed) noexcept;

        std::uint32_t seed() const noexcept;

        std::uint32_t next_u32() noexcept;
        std::uint64_t next_u64() noexcept;

        bool try_next_i32(
            std::int32_t min_inclusive,
            std::int32_t max_inclusive,
            std::int32_t& out_value
        ) noexcept;

        bool try_next_u32(
            std::uint32_t min_inclusive,
            std::uint32_t max_inclusive,
            std::uint32_t& out_value
        ) noexcept;

        bool try_next_i64(
            std::int64_t min_inclusive,
            std::int64_t max_inclusive,
            std::int64_t& out_value
        ) noexcept;

        /**
         * Captures the complete current PRNG state into a versioned,
         * checksummed little-endian binary payload.
         */
        bool serialize_state(
            std::vector<std::uint8_t>& out_bytes,
            std::string* error_message = nullptr
        ) const;

        /**
         * Validates and restores a serialized PRNG state.
         * Leaves the existing RandomEngine state untouched if validation fails.
         */
        bool restore_state(
            const std::vector<std::uint8_t>& bytes,
            std::string* error_message = nullptr
        );

        /**
         * Computes a deterministic 64-bit FNV-1a fingerprint of the complete
         * current PRNG state (format version, algorithm ID, seed, and internal
         * Mersenne Twister state words).
         */
        std::uint64_t state_fingerprint() const;

    private:
        bool extract_mt_words(std::vector<std::uint32_t>& out_words) const;

        std::uint32_t seed_;
        std::mt19937 engine_;
    };
}

#endif
