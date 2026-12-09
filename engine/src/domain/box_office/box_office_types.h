#ifndef GREENLIGHT_DOMAIN_BOX_OFFICE_BOX_OFFICE_TYPES_H
#define GREENLIGHT_DOMAIN_BOX_OFFICE_BOX_OFFICE_TYPES_H

#include "../../core/calendar/simulation_clock.h"
#include "../../core/math/checked_arithmetic.h"
#include "../exhibition/screening_types.h"
#include "../world/world_entities.h"

#include <cstdint>
#include <limits>
#include <string>

namespace greenlight::domain::box_office
{
    /**
     * Explicit benchmark-only monetary denominations.
     * Existing WorldConfig/Market carries no production currency metadata yet,
     * so T1.7 tags each screening explicitly and forbids mixing distinct currencies.
     */
    enum class CurrencyCode : std::uint16_t
    {
        Invalid = 0,
        SYN_USD = 1,
        SYN_INR = 2,
        SYN_EUR = 3,
        SYN_GBP = 4
    };

    inline constexpr CurrencyCode kDefaultBenchmarkCurrency = CurrencyCode::SYN_USD;

    inline const char* currency_code_name(CurrencyCode code) noexcept
    {
        switch (code)
        {
            case CurrencyCode::SYN_USD: return "SYN_USD";
            case CurrencyCode::SYN_INR: return "SYN_INR";
            case CurrencyCode::SYN_EUR: return "SYN_EUR";
            case CurrencyCode::SYN_GBP: return "SYN_GBP";
            default: return "INVALID";
        }
    }

    inline bool is_valid_currency(CurrencyCode code) noexcept
    {
        return code >= CurrencyCode::SYN_USD && code <= CurrencyCode::SYN_GBP;
    }

    enum class SettlementStatusCode : std::uint8_t
    {
        Recognized = 0,
        InvalidInput = 1,
        InvalidEntityReference = 2,
        InvalidCapacityOrTickets = 3,
        InvalidMonetaryValue = 4,
        ScreeningNotEnded = 5,
        BookingStateNotFinalized = 6,
        DuplicateIdentical = 7,
        DuplicateConflict = 8,
        MixedCurrencyConflict = 9,
        ArithmeticOverflow = 10,
        InvalidEngineState = 11
    };

    inline const char* settlement_status_name(SettlementStatusCode code) noexcept
    {
        switch (code)
        {
            case SettlementStatusCode::Recognized: return "Recognized";
            case SettlementStatusCode::InvalidInput: return "InvalidInput";
            case SettlementStatusCode::InvalidEntityReference: return "InvalidEntityReference";
            case SettlementStatusCode::InvalidCapacityOrTickets: return "InvalidCapacityOrTickets";
            case SettlementStatusCode::InvalidMonetaryValue: return "InvalidMonetaryValue";
            case SettlementStatusCode::ScreeningNotEnded: return "ScreeningNotEnded";
            case SettlementStatusCode::BookingStateNotFinalized: return "BookingStateNotFinalized";
            case SettlementStatusCode::DuplicateIdentical: return "DuplicateIdentical";
            case SettlementStatusCode::DuplicateConflict: return "DuplicateConflict";
            case SettlementStatusCode::MixedCurrencyConflict: return "MixedCurrencyConflict";
            case SettlementStatusCode::ArithmeticOverflow: return "ArithmeticOverflow";
            case SettlementStatusCode::InvalidEngineState: return "InvalidEngineState";
            default: return "Unknown";
        }
    }

    /**
     * Immutable settlement candidate snapshot derived from a T1.6 Screening.
     */
    struct FinalizedScreeningInput
    {
        std::uint64_t settlement_id = 0ULL;
        std::uint64_t screening_id = 0ULL;
        std::uint32_t movie_id = world::kInvalidEntityId;
        std::uint32_t screen_id = world::kInvalidEntityId;
        std::uint32_t market_id = world::kInvalidEntityId;
        CurrencyCode currency = kDefaultBenchmarkCurrency;
        std::int64_t start_minute = 0LL;
        std::int64_t end_minute = 0LL;
        std::uint32_t seat_capacity = 0U;
        std::uint32_t tickets_sold = 0U;
        std::int64_t ticket_price_minor = 0LL;
        std::int64_t gross_booked_minor = 0LL;
        bool booking_finalized = true;
        bool screening_eligible = true;

        std::int64_t reporting_day() const noexcept
        {
            // Provisional synthetic reporting rule: screening's theatrical day follows start_minute.
            return core::calendar::day_bucket_from_minute(start_minute);
        }
    };

    inline FinalizedScreeningInput make_settlement_input(
        const exhibition::Screening& screening,
        CurrencyCode currency = kDefaultBenchmarkCurrency,
        bool booking_finalized = true,
        std::uint64_t settlement_id_override = 0ULL
    ) noexcept
    {
        FinalizedScreeningInput out;
        out.settlement_id = (settlement_id_override != 0ULL) ? settlement_id_override : screening.id;
        out.screening_id = screening.id;
        out.movie_id = screening.movie_id;
        out.screen_id = screening.screen_id;
        out.market_id = screening.market_id;
        out.currency = currency;
        out.start_minute = screening.start_minute;
        out.end_minute = screening.end_minute;
        out.seat_capacity = screening.seat_capacity;
        out.tickets_sold = screening.tickets_sold;
        out.ticket_price_minor = screening.ticket_price_minor;
        out.gross_booked_minor = screening.gross_booked_minor;
        out.booking_finalized = booking_finalized;
        out.screening_eligible = (screening.status != exhibition::ScreeningStatus::Closed);
        return out;
    }

    struct ScreeningSettlementRecord
    {
        std::uint64_t settlement_id = 0ULL;
        std::uint64_t screening_id = 0ULL;
        std::uint32_t movie_id = world::kInvalidEntityId;
        std::uint32_t screen_id = world::kInvalidEntityId;
        std::uint32_t market_id = world::kInvalidEntityId;
        CurrencyCode currency = kDefaultBenchmarkCurrency;
        std::int64_t start_minute = 0LL;
        std::int64_t end_minute = 0LL;
        std::int64_t reporting_day = 0LL;
        std::int64_t recognition_minute = 0LL;
        std::uint32_t seat_capacity = 0U;
        std::uint32_t tickets_sold = 0U;
        std::int64_t ticket_price_minor = 0LL;
        std::int64_t recognized_gross_minor = 0LL;
    };

    struct SettlementResult
    {
        bool recognized = false;
        SettlementStatusCode status = SettlementStatusCode::InvalidInput;
        std::int64_t recognized_gross_minor = 0LL;
        std::int64_t reporting_day = 0LL;
        const char* message = "";
    };

    inline constexpr std::uint32_t kBasisPointsHundredPercent = 10000U;

    enum class AllocationRoundingPolicy : std::uint8_t
    {
        HalfUpPrimaryResidualToSecondary = 0,
        FloorPrimaryResidualToSecondary = 1
    };

    struct RevenueAllocationParams
    {
        std::uint32_t distributor_bps = 5000U;
        std::uint32_t exhibitor_bps = 5000U;
        AllocationRoundingPolicy policy = AllocationRoundingPolicy::HalfUpPrimaryResidualToSecondary;
    };

    struct RevenueAllocationResult
    {
        bool ok = false;
        std::int64_t gross_minor = 0LL;
        std::int64_t distributor_amount_minor = 0LL;
        std::int64_t exhibitor_amount_minor = 0LL;
    };

    /**
     * Overflow-safe integer basis-point allocation between synthetic distribution and
     * exhibition shares. Uses exact 128-bit multiplication and exact conservation residual
     * (`distributor_amount_minor + exhibitor_amount_minor == gross_minor`).
     */
    inline bool try_allocate_revenue(
        std::int64_t gross_minor,
        const RevenueAllocationParams& params,
        RevenueAllocationResult& out
    ) noexcept
    {
        out = RevenueAllocationResult{};
        if (gross_minor < 0LL) return false;
        if (params.distributor_bps > kBasisPointsHundredPercent ||
            params.exhibitor_bps > kBasisPointsHundredPercent ||
            params.distributor_bps + params.exhibitor_bps != kBasisPointsHundredPercent)
        {
            return false;
        }

        if (params.distributor_bps == 0U)
        {
            out.ok = true;
            out.gross_minor = gross_minor;
            out.distributor_amount_minor = 0LL;
            out.exhibitor_amount_minor = gross_minor;
            return true;
        }
        if (params.distributor_bps == kBasisPointsHundredPercent)
        {
            out.ok = true;
            out.gross_minor = gross_minor;
            out.distributor_amount_minor = gross_minor;
            out.exhibitor_amount_minor = 0LL;
            return true;
        }

        core::math::UInt128 prod = core::math::mul_u64_u64(
            static_cast<std::uint64_t>(gross_minor),
            static_cast<std::uint64_t>(params.distributor_bps));
        if (params.policy == AllocationRoundingPolicy::HalfUpPrimaryResidualToSecondary)
        {
            if (!core::math::try_add_u128_u64(prod, static_cast<std::uint64_t>(kBasisPointsHundredPercent / 2U)))
            {
                return false;
            }
        }

        std::uint64_t dist_u64 = 0ULL;
        std::uint32_t rem = 0U;
        if (!core::math::try_div_u128_u32(prod, kBasisPointsHundredPercent, dist_u64, rem))
        {
            return false;
        }
        if (dist_u64 > static_cast<std::uint64_t>(gross_minor))
        {
            return false;
        }

        const std::int64_t dist_i64 = static_cast<std::int64_t>(dist_u64);
        out.ok = true;
        out.gross_minor = gross_minor;
        out.distributor_amount_minor = dist_i64;
        out.exhibitor_amount_minor = gross_minor - dist_i64;
        return true;
    }
}

#endif
