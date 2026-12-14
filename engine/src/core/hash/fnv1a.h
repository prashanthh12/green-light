#ifndef GREENLIGHT_CORE_HASH_FNV1A_H
#define GREENLIGHT_CORE_HASH_FNV1A_H

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

namespace greenlight::core::hash
{
    inline constexpr std::uint64_t kFnv64OffsetBasis = 14695981039346656037ULL;
    inline constexpr std::uint64_t kFnv64Prime = 1099511628211ULL;

    /**
     * Incremental 64-bit FNV-1a hasher with explicit little-endian encoding of
     * integers and length-prefixed strings, so the same logical sequence of
     * values hashes identically on every platform.
     */
    class Fnv1a64
    {
    public:
        constexpr Fnv1a64() noexcept = default;

        constexpr void add_byte(std::uint8_t b) noexcept
        {
            hash_ ^= static_cast<std::uint64_t>(b);
            hash_ *= kFnv64Prime;
        }

        constexpr void add_bytes(const std::uint8_t* data, std::size_t size) noexcept
        {
            for (std::size_t i = 0; i < size; ++i) add_byte(data[i]);
        }

        constexpr void add_u64(std::uint64_t v) noexcept
        {
            for (int shift = 0; shift < 64; shift += 8)
            {
                add_byte(static_cast<std::uint8_t>((v >> shift) & 0xFFULL));
            }
        }

        constexpr void add_i64(std::int64_t v) noexcept
        {
            add_u64(static_cast<std::uint64_t>(v));
        }

        constexpr void add_string(std::string_view s) noexcept
        {
            add_u64(static_cast<std::uint64_t>(s.size()));
            for (char c : s) add_byte(static_cast<std::uint8_t>(c));
        }

        constexpr std::uint64_t value() const noexcept { return hash_; }

    private:
        std::uint64_t hash_ = kFnv64OffsetBasis;
    };

    constexpr std::uint64_t fnv1a64(std::string_view s) noexcept
    {
        std::uint64_t h = kFnv64OffsetBasis;
        for (char c : s)
        {
            h ^= static_cast<std::uint64_t>(static_cast<std::uint8_t>(c));
            h *= kFnv64Prime;
        }
        return h;
    }

    inline std::string to_hex64(std::uint64_t v)
    {
        char buf[20] = {};
        std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(v));
        return std::string(buf);
    }

    /** SplitMix64 finalizer: a well-distributed, portable 64-bit mix. */
    constexpr std::uint64_t splitmix64(std::uint64_t x) noexcept
    {
        x += 0x9E3779B97F4A7C15ULL;
        x = (x ^ (x >> 30U)) * 0xBF58476D1CE4E5B9ULL;
        x = (x ^ (x >> 27U)) * 0x94D049BB133111EBULL;
        return x ^ (x >> 31U);
    }

    /**
     * Derives an independent 32-bit PRNG seed from the career seed, a named
     * stream domain and a numeric key (entity id, event sequence, ...).
     * Derivation scheme version 1 — changing it changes every career world.
     */
    inline constexpr std::uint32_t kSeedDerivationVersion = 1U;

    constexpr std::uint32_t derive_seed32(std::uint32_t base_seed, std::string_view domain, std::uint64_t key) noexcept
    {
        Fnv1a64 h;
        h.add_u64(kSeedDerivationVersion);
        h.add_u64(base_seed);
        h.add_string(domain);
        h.add_u64(key);
        const std::uint64_t mixed = splitmix64(h.value());
        return static_cast<std::uint32_t>(mixed ^ (mixed >> 32U));
    }
}

#endif
