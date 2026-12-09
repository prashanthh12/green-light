#ifndef GREENLIGHT_APPLICATION_BOOKING_BOOKING_ENGINE_H
#define GREENLIGHT_APPLICATION_BOOKING_BOOKING_ENGINE_H

#include "../../domain/exhibition/screening_types.h"
#include "../../domain/world/world.h"
#include "booking_config.h"
#include "booking_state.h"

#include <cstdint>
#include <string>
#include <vector>

namespace greenlight::application::booking
{
    /**
     * Deterministic capacity-based cinema ticket booking engine.
     * Independent of Godot and SQLite; validates world references, non-overlapping
     * screen intervals, booking time windows, idempotent operation IDs, and checked
     * integer monetary arithmetic.
     */
    class BookingEngine
    {
    public:
        BookingEngine(
            const domain::world::World& world,
            const BookingConfig& config
        );

        bool is_initialized() const noexcept { return initialized_; }
        const std::string& init_error() const noexcept { return init_error_; }

        const BookingConfig& config() const noexcept { return config_; }
        const domain::world::World& world() const noexcept { return world_; }
        const BookingState& state() const noexcept { return state_; }

        void reserve_capacity(
            std::size_t expected_screenings,
            std::size_t expected_requests,
            std::size_t expected_hours = 0U,
            std::size_t expected_days = 0U
        );

        bool try_add_screening(
            const domain::exhibition::Screening& screening,
            std::string* error_message = nullptr
        );

        bool try_add_screenings(
            const std::vector<domain::exhibition::Screening>& screenings,
            std::string* error_message = nullptr
        );

        const domain::exhibition::Screening* find_screening(
            std::uint64_t screening_id
        ) const noexcept;

        domain::exhibition::BookingResult process_request(
            const domain::exhibition::BookingRequest& request
        );

        std::vector<domain::exhibition::BookingResult> process_batch(
            const std::vector<domain::exhibition::BookingRequest>& requests
        );

        bool validate_invariants(std::string* error_message = nullptr) const;

    private:
        bool try_find_market_slot(std::uint32_t market_id, std::size_t& out_slot) const noexcept;
        bool try_find_movie_slot(std::uint32_t movie_id, std::size_t& out_slot) const noexcept;
        bool try_find_screen_slot(std::uint32_t screen_id, std::size_t& out_slot) const noexcept;
        bool try_find_screening_slot(
            std::uint64_t screening_id,
            std::size_t& out_slot
        ) const noexcept;

        domain::exhibition::BookingResult reject_request(
            const domain::exhibition::BookingRequest& request,
            domain::exhibition::BookingStatusCode code,
            const char* reason
        );

        void record_bucket_update(
            std::int64_t minute,
            std::uint32_t quantity,
            bool accepted,
            std::int64_t gross_delta
        );

        static void update_bucket_vector(
            std::vector<BucketAccumulator>& vec,
            FlatIdIndexMap& index_map,
            std::int64_t bucket_index,
            std::uint32_t quantity,
            bool accepted,
            std::int64_t gross_delta
        );

        const domain::world::World& world_;
        BookingConfig config_;
        BookingState state_;

        bool markets_contiguous_one_based_ = false;
        bool movies_contiguous_one_based_ = false;
        bool screens_contiguous_one_based_ = false;
        FlatIdIndexMap market_index_map_;
        FlatIdIndexMap movie_index_map_;
        FlatIdIndexMap screen_index_map_;

        // Linked list per world screen slot for zero-heap-per-show overlap checks.
        std::vector<std::uint32_t> screen_show_head_;
        std::vector<std::int64_t> screen_max_end_minute_;
        std::vector<std::uint32_t> show_next_on_screen_;

        FlatIdIndexMap hourly_index_map_;
        FlatIdIndexMap daily_index_map_;

        bool initialized_ = false;
        std::string init_error_;
    };
}

#endif
