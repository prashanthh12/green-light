#ifndef GREENLIGHT_CORE_MATH_CHECKED_ARITHMETIC_H
#define GREENLIGHT_CORE_MATH_CHECKED_ARITHMETIC_H

#include <cstdint>
#include <limits>

namespace greenlight::core::math
{
    inline bool check_add_u32(std::uint32_t a, std::uint32_t b, std::uint32_t& out) noexcept
    {
        if (a > std::numeric_limits<std::uint32_t>::max() - b) return false;
        out = a + b;
        return true;
    }

    inline bool check_add_u64(std::uint64_t a, std::uint64_t b, std::uint64_t& out) noexcept
    {
        if (a > std::numeric_limits<std::uint64_t>::max() - b) return false;
        out = a + b;
        return true;
    }

    inline bool check_add_i64(std::int64_t a, std::int64_t b, std::int64_t& out) noexcept
    {
        if (b > 0LL && a > std::numeric_limits<std::int64_t>::max() - b) return false;
        if (b < 0LL && a < std::numeric_limits<std::int64_t>::min() - b) return false;
        out = a + b;
        return true;
    }

    inline bool check_sub_i64(std::int64_t a, std::int64_t b, std::int64_t& out) noexcept
    {
        if (b < 0LL && a > std::numeric_limits<std::int64_t>::max() + b) return false;
        if (b > 0LL && a < std::numeric_limits<std::int64_t>::min() + b) return false;
        out = a - b;
        return true;
    }

    inline bool check_mul_i64(std::int64_t a, std::int64_t b, std::int64_t& out) noexcept
    {
        if (a == 0LL || b == 0LL)
        {
            out = 0LL;
            return true;
        }
        if (a > 0LL && b > 0LL)
        {
            if (a > std::numeric_limits<std::int64_t>::max() / b) return false;
            out = a * b;
            return true;
        }
        if (a < 0LL && b < 0LL)
        {
            if (a < std::numeric_limits<std::int64_t>::max() / b) return false;
            out = a * b;
            return true;
        }
        // Mixed signs
        if (a > 0LL)
        {
            if (b < std::numeric_limits<std::int64_t>::min() / a) return false;
            out = a * b;
            return true;
        }
        // a < 0, b > 0
        if (a < std::numeric_limits<std::int64_t>::min() / b) return false;
        out = a * b;
        return true;
    }

    /**
     * Exact portable unsigned 64x64 -> 128-bit multiply followed by 64-bit division,
     * immune to 64-bit intermediate overflow across MSVC x86_64 and Android ARM64 Clang.
     */
    struct UInt128
    {
        std::uint64_t hi = 0ULL;
        std::uint64_t lo = 0ULL;
    };

    inline UInt128 mul_u64_u64(std::uint64_t a, std::uint64_t b) noexcept
    {
        const std::uint64_t a_lo = a & 0xFFFFFFFFULL;
        const std::uint64_t a_hi = a >> 32U;
        const std::uint64_t b_lo = b & 0xFFFFFFFFULL;
        const std::uint64_t b_hi = b >> 32U;

        const std::uint64_t p0 = a_lo * b_lo;
        const std::uint64_t p1 = a_lo * b_hi;
        const std::uint64_t p2 = a_hi * b_lo;
        const std::uint64_t p3 = a_hi * b_hi;

        const std::uint64_t mid1 = (p0 >> 32U) + (p1 & 0xFFFFFFFFULL);
        const std::uint64_t mid2 = (mid1 & 0xFFFFFFFFULL) + (p2 & 0xFFFFFFFFULL);

        UInt128 out;
        out.lo = (p0 & 0xFFFFFFFFULL) | ((mid2 & 0xFFFFFFFFULL) << 32U);
        out.hi = p3 + (p1 >> 32U) + (p2 >> 32U) + (mid1 >> 32U) + (mid2 >> 32U);
        return out;
    }

    inline bool try_add_u128_u64(UInt128& v, std::uint64_t rhs) noexcept
    {
        const std::uint64_t next_lo = v.lo + rhs;
        const std::uint64_t carry = (next_lo < v.lo) ? 1ULL : 0ULL;
        if (carry > 0ULL && v.hi == std::numeric_limits<std::uint64_t>::max())
        {
            return false;
        }
        v.lo = next_lo;
        v.hi += carry;
        return true;
    }

    /**
     * Divides 128-bit `num` by small non-zero 32-bit divisor `den` (`<= 2^31 - 1`),
     * checking that the quotient fits in `std::uint64_t`.
     */
    inline bool try_div_u128_u32(
        const UInt128& num,
        std::uint32_t den,
        std::uint64_t& out_quotient,
        std::uint32_t& out_remainder
    ) noexcept
    {
        if (den == 0U) return false;
        if (num.hi >= static_cast<std::uint64_t>(den))
        {
            return false; // Quotient would exceed 64 bits.
        }
        const std::uint64_t d = static_cast<std::uint64_t>(den);
        const std::uint64_t top_hi = (num.hi << 32U) | (num.lo >> 32U);
        const std::uint64_t q_hi = top_hi / d;
        const std::uint64_t r_hi = top_hi % d;

        const std::uint64_t top_lo = (r_hi << 32U) | (num.lo & 0xFFFFFFFFULL);
        const std::uint64_t q_lo = top_lo / d;
        const std::uint64_t r_lo = top_lo % d;

        out_quotient = (q_hi << 32U) | q_lo;
        out_remainder = static_cast<std::uint32_t>(r_lo);
        return true;
    }
}

#endif
