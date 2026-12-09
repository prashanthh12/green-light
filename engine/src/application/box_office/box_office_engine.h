#ifndef GREENLIGHT_APPLICATION_BOX_OFFICE_BOX_OFFICE_ENGINE_H
#define GREENLIGHT_APPLICATION_BOX_OFFICE_BOX_OFFICE_ENGINE_H

#include "../../domain/box_office/box_office_types.h"
#include "../../domain/world/world.h"
#include "../booking/booking_state.h"
#include "box_office_config.h"
#include "box_office_state.h"

#include <cstdint>
#include <string>
#include <vector>

namespace greenlight::application::box_office
{
    /**
     * Open-addressing index map keyed by `(uint32 entity_id, int64 bucket, uint16 currency)`.
     */
    class FlatTripletIndexMap
    {
    public:
        void reserve(std::size_t expected_elements);
        bool find(
            std::uint32_t k1,
            std::int64_t k2,
            std::uint16_t k3,
            std::size_t& out_index
        ) const noexcept;
        bool insert(
            std::uint32_t k1,
            std::int64_t k2,
            std::uint16_t k3,
            std::size_t value
        );
        void clear() noexcept;

    private:
        struct Slot
        {
            std::int64_t k2 = 0LL;
            std::uint32_t k1 = 0U;
            std::uint32_t value = 0U;
            std::uint16_t k3 = 0U;
            std::uint8_t occupied = 0U;
        };

        static std::uint64_t hash_key(std::uint32_t k1, std::int64_t k2, std::uint16_t k3) noexcept;
        void rehash(std::size_t new_capacity);

        std::vector<Slot> slots_;
        std::size_t count_ = 0U;
    };

    struct AdvanceReconciliationReport
    {
        domain::box_office::CurrencyCode currency = domain::box_office::CurrencyCode::SYN_USD;
        std::int64_t finalized_booked_gross_minor = 0LL;
        std::int64_t recognized_gross_minor = 0LL;
        std::int64_t eligible_unsettled_gross_minor = 0LL;
        std::int64_t future_screening_booked_gross_minor = 0LL;
        std::uint64_t total_screenings = 0ULL;
        std::uint64_t settled_screenings = 0ULL;
        std::uint64_t eligible_unsettled_screenings = 0ULL;
        std::uint64_t future_screenings = 0ULL;
        bool balanced = false;
    };

    /**
     * Deterministic, integer-only box office settlement engine independent of Godot and SQLite.
     * Validates canonical world links, booking completion, simulation cutoff boundaries,
     * currency isolation, duplicate/conflict prevention, and overflow-safe aggregation.
     */
    class BoxOfficeEngine
    {
    public:
        BoxOfficeEngine(
            const domain::world::World& world,
            const BoxOfficeConfig& config
        );

        bool is_initialized() const noexcept { return initialized_; }
        const std::string& init_error() const noexcept { return init_error_; }

        const BoxOfficeConfig& config() const noexcept { return config_; }
        const domain::world::World& world() const noexcept { return world_; }
        const BoxOfficeState& state() const noexcept { return state_; }

        void set_current_minute(std::int64_t simulation_minute) noexcept;
        std::int64_t current_minute() const noexcept { return state_.current_simulation_minute; }

        bool set_movie_release_day(
            std::uint32_t movie_id,
            domain::box_office::CurrencyCode currency,
            std::int64_t release_day
        );

        bool set_market_currency(
            std::uint32_t market_id,
            domain::box_office::CurrencyCode currency
        );

        void reserve_capacity(
            std::size_t expected_settlements,
            std::size_t expected_movies = 0U,
            std::size_t expected_markets = 0U,
            std::size_t expected_screens = 0U
        );

        domain::box_office::SettlementResult settle_screening(
            const domain::box_office::FinalizedScreeningInput& input
        );

        std::vector<domain::box_office::SettlementResult> settle_batch(
            const std::vector<domain::box_office::FinalizedScreeningInput>& inputs
        );

        /**
         * Benchmark-only non-authoritative window guard retirement experiment: clears in-memory
         * guard hashes ONLY after closing/sealing all settlements with `end_minute <=
         * finalized_end_minute_inclusive` so retired identities cannot be replayed again to double-count gross.
         */
        std::size_t clear_retained_guards_for_window_rollover(
            std::int64_t finalized_end_minute_inclusive = -1LL
        ) noexcept;

        static std::uint64_t compute_input_digest(
            const domain::box_office::FinalizedScreeningInput& input
        ) noexcept;

        bool try_find_movie_lifetime(
            std::uint32_t movie_id,
            domain::box_office::CurrencyCode currency,
            MovieLifetimeAggregate& out_agg
        ) const noexcept;

        bool try_find_movie_daily(
            std::uint32_t movie_id,
            std::int64_t reporting_day,
            domain::box_office::CurrencyCode currency,
            MovieDailyAggregate& out_agg
        ) const noexcept;

        bool try_find_market_daily(
            std::uint32_t market_id,
            std::int64_t reporting_day,
            domain::box_office::CurrencyCode currency,
            MarketDailyAggregate& out_agg
        ) const noexcept;

        bool validate_invariants(std::string* error_message = nullptr) const;

    private:
        bool try_find_market_slot(std::uint32_t market_id, std::size_t& out_slot) const noexcept;
        bool try_find_movie_slot(std::uint32_t movie_id, std::size_t& out_slot) const noexcept;
        bool try_find_screen_slot(std::uint32_t screen_id, std::size_t& out_slot) const noexcept;

        domain::box_office::SettlementResult reject_settlement(
            domain::box_office::SettlementStatusCode code,
            const char* message,
            std::int64_t reporting_day = 0LL
        ) noexcept;

        static std::uint64_t pair_key(std::uint32_t entity_id, domain::box_office::CurrencyCode c) noexcept
        {
            return (static_cast<std::uint64_t>(static_cast<std::uint16_t>(c)) << 32U) |
                   static_cast<std::uint64_t>(entity_id);
        }

        const domain::world::World& world_;
        BoxOfficeConfig config_;
        BoxOfficeState state_;

        bool markets_contiguous_one_based_ = false;
        bool movies_contiguous_one_based_ = false;
        bool screens_contiguous_one_based_ = false;
        booking::FlatIdIndexMap market_index_map_;
        booking::FlatIdIndexMap movie_index_map_;
        booking::FlatIdIndexMap screen_index_map_;
        std::vector<domain::box_office::CurrencyCode> market_bound_currencies_;

        booking::FlatIdIndexMap movie_lifetime_index_;
        booking::FlatIdIndexMap market_lifetime_index_;
        booking::FlatIdIndexMap screen_lifetime_index_;
        FlatTripletIndexMap movie_daily_index_;
        FlatTripletIndexMap market_daily_index_;
        FlatTripletIndexMap movie_market_index_;

        bool initialized_ = false;
        std::string init_error_;
    };

    /**
     * Verifies `finalized_booked_gross == recognized_gross + eligible_unsettled_gross + future_booked_gross`
     * for every currency present in `population`, preventing double counting of advance bookings.
     */
    std::vector<AdvanceReconciliationReport> reconcile_booked_vs_box_office(
        const std::vector<domain::box_office::FinalizedScreeningInput>& population,
        const BoxOfficeEngine& engine,
        std::int64_t cutoff_minute
    );
}

#endif
