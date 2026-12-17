#ifndef GREENLIGHT_CORE_MATH_WIDE_ARITHMETIC_H
#define GREENLIGHT_CORE_MATH_WIDE_ARITHMETIC_H

#include <cstdint>
#include <limits>

namespace greenlight::core::math
{
    /**
     * floor(a * b / c) for non-negative a, b and positive c, exact over the
     * full 128-bit intermediate product. Portable integer code (no __int128,
     * no floating point), so Windows and Android give identical results.
     * Returns false if an input is out of range or the quotient does not fit
     * in int64.
     */
    inline bool mul_div_floor(std::int64_t a, std::int64_t b, std::int64_t c, std::int64_t& out) noexcept
    {
        if (a < 0 || b < 0 || c <= 0) return false;
        if (a == 0 || b == 0)
        {
            out = 0;
            return true;
        }
        if (a <= std::numeric_limits<std::int64_t>::max() / b)
        {
            out = (a * b) / c;
            return true;
        }
        // 64x64 -> 128-bit product from 32-bit limbs.
        const std::uint64_t ua = static_cast<std::uint64_t>(a), ub = static_cast<std::uint64_t>(b);
        const std::uint64_t a_lo = ua & 0xFFFFFFFFULL, a_hi = ua >> 32U;
        const std::uint64_t b_lo = ub & 0xFFFFFFFFULL, b_hi = ub >> 32U;
        const std::uint64_t ll = a_lo * b_lo, lh = a_lo * b_hi, hl = a_hi * b_lo, hh = a_hi * b_hi;
        const std::uint64_t mid = (ll >> 32U) + (lh & 0xFFFFFFFFULL) + (hl & 0xFFFFFFFFULL);
        std::uint64_t lo = (ll & 0xFFFFFFFFULL) | (mid << 32U);
        std::uint64_t hi = hh + (lh >> 32U) + (hl >> 32U) + (mid >> 32U);
        const std::uint64_t uc = static_cast<std::uint64_t>(c);
        if (hi >= uc) return false; // quotient would exceed 64 bits
        // Restoring long division of the 128-bit value by c, one bit at a time.
        std::uint64_t q = 0, r = hi;
        for (int i = 63; i >= 0; --i)
        {
            const bool carry = (r >> 63U) != 0U;
            r = (r << 1U) | ((lo >> static_cast<unsigned>(i)) & 1ULL);
            q <<= 1U;
            if (carry || r >= uc)
            {
                r -= uc;
                q |= 1ULL;
            }
        }
        if (q > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) return false;
        out = static_cast<std::int64_t>(q);
        return true;
    }

    /** (a * b) mod c for non-negative a, b and positive c, exact (used for largest-remainder ranking). */
    inline std::int64_t mul_mod(std::int64_t a, std::int64_t b, std::int64_t c) noexcept
    {
        if (a < 0 || b < 0 || c <= 0) return 0;
        std::int64_t q = 0;
        if (!mul_div_floor(a % c, b % c, c, q)) return 0;
        // (a%c)*(b%c) = q*c + r with r < c; r = product - q*c computed modulo 2^64 is exact because r < c.
        const std::uint64_t prod = static_cast<std::uint64_t>(a % c) * static_cast<std::uint64_t>(b % c);
        return static_cast<std::int64_t>(prod - static_cast<std::uint64_t>(q) * static_cast<std::uint64_t>(c));
    }
}

#endif
