#ifndef GREENLIGHT_DOMAIN_EXHIBITION_SCREENING_TYPES_H
#define GREENLIGHT_DOMAIN_EXHIBITION_SCREENING_TYPES_H

#include "../world/world_entities.h"

#include <cstdint>
#include <string>

namespace greenlight::domain::exhibition
{
    enum class ScreeningStatus : std::uint8_t
    {
        Scheduled = 0,
        Open = 1,
        SoldOut = 2,
        Closed = 3
    };

    inline const char* screening_status_name(ScreeningStatus status) noexcept
    {
        switch (status)
        {
            case ScreeningStatus::Scheduled: return "Scheduled";
            case ScreeningStatus::Open: return "Open";
            case ScreeningStatus::SoldOut: return "SoldOut";
            case ScreeningStatus::Closed: return "Closed";
            default: return "Unknown";
        }
    }

    /**
     * Compact exhibition screening record referencing canonical world entities.
     * Times use checked integer simulation minutes from a benchmark epoch: [start, end).
     */
    struct Screening
    {
        std::uint64_t id = 0ULL;
        std::int64_t booking_open_minute = 0LL;
        std::int64_t start_minute = 0LL;
        std::int64_t end_minute = 0LL;
        std::int64_t ticket_price_minor = 0LL;
        std::int64_t gross_booked_minor = 0LL;
        std::uint32_t movie_id = world::kInvalidEntityId;
        std::uint32_t screen_id = world::kInvalidEntityId;
        std::uint32_t market_id = world::kInvalidEntityId;
        std::uint32_t seat_capacity = 0U;
        std::uint32_t tickets_sold = 0U;
        ScreeningStatus status = ScreeningStatus::Scheduled;

        std::uint32_t remaining_capacity() const noexcept
        {
            return (tickets_sold <= seat_capacity) ? (seat_capacity - tickets_sold) : 0U;
        }

        bool is_sold_out() const noexcept
        {
            return seat_capacity > 0U && tickets_sold >= seat_capacity;
        }
    };

    enum class BookingStatusCode : std::uint8_t
    {
        Accepted = 0,
        InvalidScreening = 1,
        InvalidQuantity = 2,
        BookingNotOpen = 3,
        BookingClosed = 4,
        InsufficientCapacity = 5,
        DuplicateOperation = 6,
        ArithmeticOverflow = 7,
        InvalidState = 8
    };

    inline const char* booking_status_name(BookingStatusCode code) noexcept
    {
        switch (code)
        {
            case BookingStatusCode::Accepted: return "Accepted";
            case BookingStatusCode::InvalidScreening: return "InvalidScreening";
            case BookingStatusCode::InvalidQuantity: return "InvalidQuantity";
            case BookingStatusCode::BookingNotOpen: return "BookingNotOpen";
            case BookingStatusCode::BookingClosed: return "BookingClosed";
            case BookingStatusCode::InsufficientCapacity: return "InsufficientCapacity";
            case BookingStatusCode::DuplicateOperation: return "DuplicateOperation";
            case BookingStatusCode::ArithmeticOverflow: return "ArithmeticOverflow";
            case BookingStatusCode::InvalidState: return "InvalidState";
            default: return "Unknown";
        }
    }

    struct BookingRequest
    {
        std::uint64_t operation_id = 0ULL;
        std::uint64_t screening_id = 0ULL;
        std::int64_t booking_minute = 0LL;
        std::uint32_t quantity = 0U;
    };

    struct BookingResult
    {
        bool accepted = false;
        BookingStatusCode status = BookingStatusCode::InvalidState;
        std::uint32_t accepted_quantity = 0U;
        std::int64_t gross_amount_minor = 0LL;
        std::string rejection_reason;
    };
}

#endif
