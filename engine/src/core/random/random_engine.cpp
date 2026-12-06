#include "random_engine.h"

#include <cstddef>
#include <limits>
#include <locale>
#include <sstream>

namespace greenlight::core::random
{
    namespace
    {
        inline constexpr std::uint8_t kStateMagic[4] = {'G', 'L', 'R', 'N'};
        inline constexpr std::size_t kMtWordCount = 624U; // C++ [rand.eng.mers] canonical state words
        inline constexpr std::size_t kHeaderBytes = 16U;  // magic(4) + version(4) + algo(4) + seed(4)
        inline constexpr std::size_t kFooterBytes = 8U;   // FNV-1a 64-bit checksum
        inline constexpr std::size_t kExpectedByteSize =
            kHeaderBytes + (kMtWordCount * sizeof(std::uint32_t)) + kFooterBytes;

        inline constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
        inline constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

        std::uint64_t fnv1a_bytes(const std::uint8_t* data, std::size_t size) noexcept
        {
            std::uint64_t hash = kFnvOffsetBasis;
            for (std::size_t i = 0; i < size; ++i)
            {
                hash ^= static_cast<std::uint64_t>(data[i]);
                hash *= kFnvPrime;
            }
            return hash;
        }

        void append_u32_le(std::vector<std::uint8_t>& out, std::uint32_t value)
        {
            out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
            out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
            out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
            out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
        }

        void append_u64_le(std::vector<std::uint8_t>& out, std::uint64_t value)
        {
            for (int shift = 0; shift < 64; shift += 8)
            {
                out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFULL));
            }
        }

        std::uint32_t read_u32_le(const std::uint8_t* data) noexcept
        {
            return static_cast<std::uint32_t>(data[0]) |
                   (static_cast<std::uint32_t>(data[1]) << 8U) |
                   (static_cast<std::uint32_t>(data[2]) << 16U) |
                   (static_cast<std::uint32_t>(data[3]) << 24U);
        }

        std::uint64_t read_u64_le(const std::uint8_t* data) noexcept
        {
            std::uint64_t value = 0ULL;
            for (int i = 0; i < 8; ++i)
            {
                value |= static_cast<std::uint64_t>(data[i]) << (i * 8);
            }
            return value;
        }
    }

    RandomEngine::RandomEngine(std::uint32_t seed) noexcept
        : seed_(seed), engine_(seed)
    {
    }

    std::uint32_t RandomEngine::seed() const noexcept
    {
        return seed_;
    }

    std::uint32_t RandomEngine::next_u32() noexcept
    {
        return static_cast<std::uint32_t>(engine_());
    }

    std::uint64_t RandomEngine::next_u64() noexcept
    {
        const std::uint64_t high = static_cast<std::uint64_t>(next_u32());
        const std::uint64_t low = static_cast<std::uint64_t>(next_u32());
        return (high << 32U) | low;
    }

    bool RandomEngine::try_next_u32(
        std::uint32_t min_inclusive,
        std::uint32_t max_inclusive,
        std::uint32_t& out_value
    ) noexcept
    {
        if (min_inclusive > max_inclusive)
        {
            return false;
        }

        const std::uint32_t span_minus_one = max_inclusive - min_inclusive;
        if (span_minus_one == std::numeric_limits<std::uint32_t>::max())
        {
            out_value = next_u32();
            return true;
        }

        const std::uint32_t span = span_minus_one + 1U;
        if (span == 1U)
        {
            out_value = min_inclusive;
            return true;
        }

        const std::uint32_t limit =
            std::numeric_limits<std::uint32_t>::max() -
            (std::numeric_limits<std::uint32_t>::max() % span);

        std::uint32_t sample = 0;
        do
        {
            sample = next_u32();
        } while (sample >= limit);

        out_value = min_inclusive + (sample % span);
        return true;
    }

    bool RandomEngine::try_next_i32(
        std::int32_t min_inclusive,
        std::int32_t max_inclusive,
        std::int32_t& out_value
    ) noexcept
    {
        if (min_inclusive > max_inclusive)
        {
            return false;
        }

        const std::uint32_t min_u = static_cast<std::uint32_t>(min_inclusive);
        const std::uint32_t max_u = static_cast<std::uint32_t>(max_inclusive);
        const std::uint32_t span_minus_one = max_u - min_u;

        std::uint32_t offset = 0;
        if (!try_next_u32(0U, span_minus_one, offset))
        {
            return false;
        }

        out_value = static_cast<std::int32_t>(min_u + offset);
        return true;
    }

    bool RandomEngine::try_next_i64(
        std::int64_t min_inclusive,
        std::int64_t max_inclusive,
        std::int64_t& out_value
    ) noexcept
    {
        if (min_inclusive > max_inclusive)
        {
            return false;
        }

        const std::uint64_t min_u = static_cast<std::uint64_t>(min_inclusive);
        const std::uint64_t max_u = static_cast<std::uint64_t>(max_inclusive);
        const std::uint64_t span_minus_one = max_u - min_u;

        if (span_minus_one == std::numeric_limits<std::uint64_t>::max())
        {
            out_value = static_cast<std::int64_t>(next_u64());
            return true;
        }

        const std::uint64_t span = span_minus_one + 1ULL;
        if (span == 1ULL)
        {
            out_value = min_inclusive;
            return true;
        }

        const std::uint64_t limit =
            std::numeric_limits<std::uint64_t>::max() -
            (std::numeric_limits<std::uint64_t>::max() % span);

        std::uint64_t sample = 0;
        do
        {
            sample = next_u64();
        } while (sample >= limit);

        out_value = static_cast<std::int64_t>(min_u + (sample % span));
        return true;
    }

    bool RandomEngine::extract_mt_words(std::vector<std::uint32_t>& out_words) const
    {
        std::ostringstream oss;
        oss.imbue(std::locale::classic());
        oss << engine_;
        if (!oss)
        {
            return false;
        }

        std::istringstream iss(oss.str());
        iss.imbue(std::locale::classic());

        out_words.clear();
        out_words.reserve(kMtWordCount);

        std::uint64_t value = 0ULL;
        while (iss >> value)
        {
            if (value > std::numeric_limits<std::uint32_t>::max())
            {
                return false;
            }
            out_words.push_back(static_cast<std::uint32_t>(value));
        }

        return !iss.bad() && out_words.size() == kMtWordCount;
    }

    bool RandomEngine::serialize_state(
        std::vector<std::uint8_t>& out_bytes,
        std::string* error_message
    ) const
    {
        std::vector<std::uint32_t> words;
        if (!extract_mt_words(words))
        {
            if (error_message != nullptr)
            {
                *error_message = "Failed to extract std::mt19937 state words.";
            }
            return false;
        }

        out_bytes.clear();
        out_bytes.reserve(kExpectedByteSize);

        for (std::uint8_t b : kStateMagic)
        {
            out_bytes.push_back(b);
        }
        append_u32_le(out_bytes, kStateFormatVersion);
        append_u32_le(out_bytes, kAlgorithmMt19937);
        append_u32_le(out_bytes, seed_);

        for (std::uint32_t word : words)
        {
            append_u32_le(out_bytes, word);
        }

        const std::uint64_t checksum = fnv1a_bytes(out_bytes.data(), out_bytes.size());
        append_u64_le(out_bytes, checksum);
        return true;
    }

    bool RandomEngine::restore_state(
        const std::vector<std::uint8_t>& bytes,
        std::string* error_message
    )
    {
        auto fail = [&](const char* message) -> bool
        {
            if (error_message != nullptr)
            {
                *error_message = message;
            }
            return false;
        };

        if (bytes.size() != kExpectedByteSize)
        {
            return fail("Serialized RNG state has invalid byte length.");
        }

        for (std::size_t i = 0; i < 4U; ++i)
        {
            if (bytes[i] != kStateMagic[i])
            {
                return fail("Serialized RNG state magic header mismatch.");
            }
        }

        const std::uint32_t version = read_u32_le(bytes.data() + 4U);
        if (version != kStateFormatVersion)
        {
            return fail("Unsupported serialized RNG state format version.");
        }

        const std::uint32_t algorithm = read_u32_le(bytes.data() + 8U);
        if (algorithm != kAlgorithmMt19937)
        {
            return fail("Unsupported serialized RNG algorithm identifier.");
        }

        const std::size_t payload_size = bytes.size() - kFooterBytes;
        const std::uint64_t expected_checksum = fnv1a_bytes(bytes.data(), payload_size);
        const std::uint64_t stored_checksum = read_u64_le(bytes.data() + payload_size);
        if (expected_checksum != stored_checksum)
        {
            return fail("Serialized RNG state checksum verification failed.");
        }

        const std::uint32_t parsed_seed = read_u32_le(bytes.data() + 12U);

        std::ostringstream canonical;
        canonical.imbue(std::locale::classic());
        bool any_nonzero = false;

        for (std::size_t i = 0; i < kMtWordCount; ++i)
        {
            const std::uint32_t word =
                read_u32_le(bytes.data() + kHeaderBytes + (i * sizeof(std::uint32_t)));
            if (word != 0U)
            {
                any_nonzero = true;
            }
            if (i > 0U)
            {
                canonical << ' ';
            }
            canonical << word;
        }

        if (!any_nonzero)
        {
            return fail("Serialized std::mt19937 state is degenerate (all-zero).");
        }

        std::mt19937 temp_engine(0U);
        std::istringstream iss(canonical.str());
        iss.imbue(std::locale::classic());
        iss >> temp_engine;
        if (!iss)
        {
            return fail("Failed to parse std::mt19937 state stream.");
        }
        iss >> std::ws;
        if (!iss.eof())
        {
            return fail("Unexpected trailing tokens in std::mt19937 state stream.");
        }

        // Atomic commit after all validation succeeds.
        seed_ = parsed_seed;
        engine_ = temp_engine;
        return true;
    }

    std::uint64_t RandomEngine::state_fingerprint() const
    {
        std::vector<std::uint8_t> serialized;
        if (!serialize_state(serialized))
        {
            return 0ULL;
        }
        return fnv1a_bytes(serialized.data(), serialized.size());
    }
}
