#include "booking_engine.h"
#include "../world/world_validator.h"

#include <algorithm>
#include <limits>

namespace greenlight::application::booking
{
    namespace
    {
        inline constexpr std::uint32_t kInvalidLinkIdx = std::numeric_limits<std::uint32_t>::max();

        bool check_mul_i64(std::int64_t a, std::int64_t b, std::int64_t& out) noexcept
        {
            if (a < 0LL || b < 0LL) return false;
            if (a == 0LL || b == 0LL)
            {
                out = 0LL;
                return true;
            }
            if (a > std::numeric_limits<std::int64_t>::max() / b) return false;
            out = a * b;
            return true;
        }

        bool check_add_i64(std::int64_t a, std::int64_t b, std::int64_t& out) noexcept
        {
            if (b > 0LL && a > std::numeric_limits<std::int64_t>::max() - b) return false;
            if (b < 0LL && a < std::numeric_limits<std::int64_t>::min() - b) return false;
            out = a + b;
            return true;
        }

        bool check_add_u32(std::uint32_t a, std::uint32_t b, std::uint32_t& out) noexcept
        {
            if (a > std::numeric_limits<std::uint32_t>::max() - b) return false;
            out = a + b;
            return true;
        }

        template <typename Entity>
        bool is_contiguous_one_based(const std::vector<Entity>& entities) noexcept
        {
            if (entities.empty()) return false;
            for (std::size_t i = 0; i < entities.size(); ++i)
            {
                if (entities[i].id != static_cast<std::uint32_t>(i + 1U))
                {
                    return false;
                }
            }
            return true;
        }
    }

    void FlatOperationIdSet::collect_sorted_ids(std::vector<std::uint64_t>& out_ids) const
    {
        out_ids.clear();
        out_ids.reserve(count_);
        if (has_zero_)
        {
            out_ids.push_back(0ULL);
        }
        for (const std::uint64_t id : slots_)
        {
            if (id != 0ULL)
            {
                out_ids.push_back(id);
            }
        }
        std::sort(out_ids.begin(), out_ids.end());
    }

    BookingEngine::BookingEngine(
        const domain::world::World& world,
        const BookingConfig& config
    )
        : world_(world),
          config_(config)
    {
        std::string err;
        if (!config_.is_valid(&err))
        {
            init_error_ = err;
            return;
        }
        domain::world::WorldConfig inferred_cfg{
            static_cast<std::uint32_t>(world_.markets.size()),
            static_cast<std::uint32_t>(world_.studios.size()),
            static_cast<std::uint32_t>(world_.actors.size()),
            static_cast<std::uint32_t>(world_.directors.size()),
            static_cast<std::uint32_t>(world_.movies.size()),
            static_cast<std::uint32_t>(world_.screens.size())
        };
        const auto wval = world::validate_world(world_, inferred_cfg);
        if (!wval.valid)
        {
            init_error_ = "World failed validation: " + wval.error;
            return;
        }

        markets_contiguous_one_based_ = is_contiguous_one_based(world_.markets);
        if (!markets_contiguous_one_based_)
        {
            market_index_map_.reserve(world_.markets.size());
            for (std::size_t i = 0; i < world_.markets.size(); ++i)
            {
                (void)market_index_map_.insert(world_.markets[i].id, i);
            }
        }

        movies_contiguous_one_based_ = is_contiguous_one_based(world_.movies);
        if (!movies_contiguous_one_based_)
        {
            movie_index_map_.reserve(world_.movies.size());
            for (std::size_t i = 0; i < world_.movies.size(); ++i)
            {
                (void)movie_index_map_.insert(world_.movies[i].id, i);
            }
        }

        screens_contiguous_one_based_ = is_contiguous_one_based(world_.screens);
        if (!screens_contiguous_one_based_)
        {
            screen_index_map_.reserve(world_.screens.size());
            for (std::size_t i = 0; i < world_.screens.size(); ++i)
            {
                (void)screen_index_map_.insert(world_.screens[i].id, i);
            }
        }

        screen_show_head_.assign(world_.screens.size(), kInvalidLinkIdx);
        screen_max_end_minute_.assign(world_.screens.size(), -1LL);

        if (config_.expected_operation_capacity_hint > 0ULL)
        {
            state_.accepted_operation_ids.reserve(
                static_cast<std::size_t>(config_.expected_operation_capacity_hint));
        }

        initialized_ = true;
    }

    void BookingEngine::reserve_capacity(
        std::size_t expected_screenings,
        std::size_t expected_requests,
        std::size_t expected_hours,
        std::size_t expected_days
    )
    {
        if (expected_screenings > 0U)
        {
            state_.screenings.reserve(expected_screenings);
            show_next_on_screen_.reserve(expected_screenings);
            state_.screening_index.reserve(expected_screenings);
        }
        if (expected_requests > 0U)
        {
            state_.accepted_operation_ids.reserve(expected_requests);
            if (config_.retain_booking_records)
            {
                state_.retained_bookings.reserve(expected_requests);
            }
        }
        if (expected_hours > 0U)
        {
            state_.hourly_buckets.reserve(expected_hours);
            hourly_index_map_.reserve(expected_hours);
        }
        if (expected_days > 0U)
        {
            state_.daily_buckets.reserve(expected_days);
            daily_index_map_.reserve(expected_days);
        }
    }

    bool BookingEngine::try_add_screening(
        const domain::exhibition::Screening& screening,
        std::string* error_message
    )
    {
        auto fail = [&](const char* msg) -> bool
        {
            if (error_message != nullptr) *error_message = msg;
            return false;
        };

        if (!initialized_) return fail("BookingEngine is not initialized.");
        if (screening.id == 0ULL) return fail("Screening ID must be non-zero.");
        if (screening.seat_capacity == 0U) return fail("Screening capacity must be positive.");
        if (screening.ticket_price_minor <= 0LL) return fail("Ticket price must be positive.");
        if (screening.tickets_sold > screening.seat_capacity)
        {
            return fail("tickets_sold cannot exceed seat_capacity.");
        }
        if (screening.status == domain::exhibition::ScreeningStatus::SoldOut &&
            !screening.is_sold_out())
        {
            return fail("Screening cannot carry SoldOut status while seats remain.");
        }
        if (screening.booking_open_minute < 0LL ||
            screening.start_minute < screening.booking_open_minute ||
            screening.end_minute <= screening.start_minute)
        {
            return fail("Invalid screening time boundaries.");
        }

        std::int64_t expected_gross = 0LL;
        if (!check_mul_i64(
                static_cast<std::int64_t>(screening.tickets_sold),
                screening.ticket_price_minor,
                expected_gross) ||
            screening.gross_booked_minor != expected_gross)
        {
            return fail("Initial gross_booked_minor does not match tickets_sold * ticket_price.");
        }

        std::size_t dummy_idx = 0U;
        if (!try_find_market_slot(screening.market_id, dummy_idx))
        {
            return fail("Screening references unknown market_id.");
        }
        if (!try_find_movie_slot(screening.movie_id, dummy_idx))
        {
            return fail("Screening references unknown movie_id.");
        }

        std::size_t screen_slot = 0U;
        if (!try_find_screen_slot(screening.screen_id, screen_slot))
        {
            return fail("Screening references unknown screen_id.");
        }

        const auto& target_screen = world_.screens[screen_slot];
        if (target_screen.market_id != screening.market_id)
        {
            return fail("Screening market_id mismatches target cinema screen market_id.");
        }
        if (screening.seat_capacity > target_screen.seating_capacity)
        {
            return fail("Screening capacity exceeds physical cinema screen seating capacity.");
        }

        std::size_t existing_slot = 0U;
        if (try_find_screening_slot(screening.id, existing_slot))
        {
            return fail("Duplicate screening ID rejected.");
        }

        // Fast O(1) path if added monotonically after existing shows on the screen.
        if (screening.start_minute < screen_max_end_minute_[screen_slot])
        {
            std::uint32_t cur = screen_show_head_[screen_slot];
            while (cur != kInvalidLinkIdx)
            {
                const auto& other = state_.screenings[cur];
                if (screening.start_minute < other.end_minute &&
                    other.start_minute < screening.end_minute)
                {
                    return fail("Overlapping screening on the same cinema screen rejected.");
                }
                cur = show_next_on_screen_[cur];
            }
        }

        const std::size_t new_slot = state_.screenings.size();
        if (!state_.screening_index.insert(screening.id, new_slot))
        {
            return fail("Failed to index screening ID.");
        }

        auto normalized = screening;
        if (normalized.is_sold_out())
        {
            normalized.status = domain::exhibition::ScreeningStatus::SoldOut;
        }
        state_.screenings.push_back(normalized);

        show_next_on_screen_.push_back(screen_show_head_[screen_slot]);
        screen_show_head_[screen_slot] = static_cast<std::uint32_t>(new_slot);
        if (normalized.end_minute > screen_max_end_minute_[screen_slot])
        {
            screen_max_end_minute_[screen_slot] = normalized.end_minute;
        }

        state_.totals.total_capacity += static_cast<std::uint64_t>(normalized.seat_capacity);
        state_.totals.tickets_accepted += static_cast<std::uint64_t>(normalized.tickets_sold);
        state_.totals.gross_booked_minor += normalized.gross_booked_minor;
        if (normalized.is_sold_out())
        {
            ++state_.totals.sold_out_screenings;
        }

        return true;
    }

    bool BookingEngine::try_add_screenings(
        const std::vector<domain::exhibition::Screening>& screenings,
        std::string* error_message
    )
    {
        for (const auto& s : screenings)
        {
            if (!try_add_screening(s, error_message))
            {
                return false;
            }
        }
        return true;
    }

    bool BookingEngine::try_find_market_slot(
        std::uint32_t market_id,
        std::size_t& out_slot
    ) const noexcept
    {
        if (markets_contiguous_one_based_)
        {
            if (market_id == 0U || market_id > world_.markets.size()) return false;
            out_slot = static_cast<std::size_t>(market_id - 1U);
            return true;
        }
        return market_index_map_.find(market_id, out_slot);
    }

    bool BookingEngine::try_find_movie_slot(
        std::uint32_t movie_id,
        std::size_t& out_slot
    ) const noexcept
    {
        if (movies_contiguous_one_based_)
        {
            if (movie_id == 0U || movie_id > world_.movies.size()) return false;
            out_slot = static_cast<std::size_t>(movie_id - 1U);
            return true;
        }
        return movie_index_map_.find(movie_id, out_slot);
    }

    bool BookingEngine::try_find_screen_slot(
        std::uint32_t screen_id,
        std::size_t& out_slot
    ) const noexcept
    {
        if (screens_contiguous_one_based_)
        {
            if (screen_id == 0U || screen_id > world_.screens.size()) return false;
            out_slot = static_cast<std::size_t>(screen_id - 1U);
            return true;
        }
        return screen_index_map_.find(screen_id, out_slot);
    }

    bool BookingEngine::try_find_screening_slot(
        std::uint64_t screening_id,
        std::size_t& out_slot
    ) const noexcept
    {
        if (screening_id == 0ULL) return false;
        const std::size_t count = state_.screenings.size();
        if (screening_id <= count &&
            state_.screenings[static_cast<std::size_t>(screening_id - 1ULL)].id == screening_id)
        {
            out_slot = static_cast<std::size_t>(screening_id - 1ULL);
            return true;
        }
        return state_.screening_index.find(screening_id, out_slot);
    }

    const domain::exhibition::Screening* BookingEngine::find_screening(
        std::uint64_t screening_id
    ) const noexcept
    {
        std::size_t slot = 0U;
        if (!try_find_screening_slot(screening_id, slot))
        {
            return nullptr;
        }
        return &state_.screenings[slot];
    }

    void BookingEngine::update_bucket_vector(
        std::vector<BucketAccumulator>& vec,
        FlatIdIndexMap& index_map,
        std::int64_t bucket_index,
        std::uint32_t quantity,
        bool accepted,
        std::int64_t gross_delta
    )
    {
        // Encode bucket_index >= 0 to non-zero key (bucket_index + 1).
        const std::uint64_t map_key =
            (bucket_index >= 0LL)
                ? (static_cast<std::uint64_t>(bucket_index) + 1ULL)
                : std::numeric_limits<std::uint64_t>::max();
        std::size_t vec_slot = 0U;
        if (!index_map.find(map_key, vec_slot))
        {
            vec_slot = vec.size();
            vec.push_back(BucketAccumulator{bucket_index, 0ULL, 0ULL, 0ULL, 0ULL, 0ULL, 0ULL, 0LL});
            (void)index_map.insert(map_key, vec_slot);
        }

        auto& b = vec[vec_slot];
        ++b.request_count;
        b.tickets_requested += static_cast<std::uint64_t>(quantity);
        if (accepted)
        {
            ++b.accepted_bookings;
            b.tickets_accepted += static_cast<std::uint64_t>(quantity);
            b.gross_booked_minor += gross_delta;
        }
        else
        {
            ++b.rejected_requests;
            b.tickets_rejected += static_cast<std::uint64_t>(quantity);
        }
    }

    void BookingEngine::record_bucket_update(
        std::int64_t minute,
        std::uint32_t quantity,
        bool accepted,
        std::int64_t gross_delta
    )
    {
        const std::int64_t h = core::calendar::hour_bucket_from_minute(minute);
        const std::int64_t d = core::calendar::day_bucket_from_minute(minute);
        update_bucket_vector(state_.hourly_buckets, hourly_index_map_, h, quantity, accepted, gross_delta);
        update_bucket_vector(state_.daily_buckets, daily_index_map_, d, quantity, accepted, gross_delta);
    }

    domain::exhibition::BookingResult BookingEngine::reject_request(
        const domain::exhibition::BookingRequest& request,
        domain::exhibition::BookingStatusCode code,
        const char* reason
    )
    {
        using domain::exhibition::BookingStatusCode;
        ++state_.totals.total_requests;
        ++state_.totals.rejected_requests;
        state_.totals.tickets_requested += static_cast<std::uint64_t>(request.quantity);
        state_.totals.tickets_rejected += static_cast<std::uint64_t>(request.quantity);

        switch (code)
        {
            case BookingStatusCode::InvalidScreening: ++state_.totals.rejected_invalid_screening; break;
            case BookingStatusCode::InvalidQuantity: ++state_.totals.rejected_invalid_quantity; break;
            case BookingStatusCode::BookingNotOpen: ++state_.totals.rejected_booking_not_open; break;
            case BookingStatusCode::BookingClosed: ++state_.totals.rejected_booking_closed; break;
            case BookingStatusCode::InsufficientCapacity: ++state_.totals.rejected_insufficient_capacity; break;
            case BookingStatusCode::DuplicateOperation: ++state_.totals.rejected_duplicate; break;
            case BookingStatusCode::ArithmeticOverflow: ++state_.totals.rejected_arithmetic_overflow; break;
            default: ++state_.totals.rejected_invalid_state; break;
        }

        if (request.booking_minute >= 0LL)
        {
            record_bucket_update(request.booking_minute, request.quantity, false, 0LL);
        }

        domain::exhibition::BookingResult res;
        res.accepted = false;
        res.status = code;
        res.accepted_quantity = 0U;
        res.gross_amount_minor = 0LL;
        res.rejection_reason = reason;
        return res;
    }

    domain::exhibition::BookingResult BookingEngine::process_request(
        const domain::exhibition::BookingRequest& request
    )
    {
        using domain::exhibition::BookingStatusCode;

        if (!initialized_)
        {
            return reject_request(request, BookingStatusCode::InvalidState, "Engine is not initialized.");
        }
        if (request.operation_id == 0ULL || request.booking_minute < 0LL)
        {
            return reject_request(request, BookingStatusCode::InvalidState, "Invalid operation ID or negative timestamp.");
        }
        if (request.quantity < config_.min_tickets_per_request ||
            request.quantity > config_.max_tickets_per_request)
        {
            return reject_request(request, BookingStatusCode::InvalidQuantity, "Requested quantity outside configured bounds.");
        }
        if (state_.accepted_operation_ids.contains(request.operation_id))
        {
            return reject_request(request, BookingStatusCode::DuplicateOperation, "Duplicate operation ID.");
        }

        std::size_t slot = 0U;
        if (!try_find_screening_slot(request.screening_id, slot))
        {
            return reject_request(request, BookingStatusCode::InvalidScreening, "Target screening does not exist.");
        }

        auto& screening = state_.screenings[slot];
        if (screening.ticket_price_minor <= 0LL || screening.tickets_sold > screening.seat_capacity)
        {
            return reject_request(request, BookingStatusCode::InvalidState, "Screening state failed pre-mutation invariant.");
        }
        if (screening.status == domain::exhibition::ScreeningStatus::Closed)
        {
            return reject_request(request, BookingStatusCode::BookingClosed, "Screening is closed.");
        }
        if (request.booking_minute < screening.booking_open_minute)
        {
            return reject_request(request, BookingStatusCode::BookingNotOpen, "Booking window is not yet open.");
        }
        if (request.booking_minute >= screening.start_minute)
        {
            return reject_request(request, BookingStatusCode::BookingClosed, "Booking window closed at screening start.");
        }

        const std::uint32_t remaining = screening.remaining_capacity();
        if (remaining < request.quantity)
        {
            return reject_request(request, BookingStatusCode::InsufficientCapacity, "Insufficient remaining seat capacity.");
        }

        // Checked arithmetic before mutating any counter.
        std::uint32_t next_tickets_sold = 0U;
        if (!check_add_u32(screening.tickets_sold, request.quantity, next_tickets_sold) ||
            next_tickets_sold > screening.seat_capacity)
        {
            return reject_request(request, BookingStatusCode::ArithmeticOverflow, "Seat counter overflow.");
        }

        std::int64_t booking_gross = 0LL;
        std::int64_t next_screening_gross = 0LL;
        std::int64_t next_total_gross = 0LL;
        if (!check_mul_i64(static_cast<std::int64_t>(request.quantity),
                           screening.ticket_price_minor,
                           booking_gross) ||
            !check_add_i64(screening.gross_booked_minor, booking_gross, next_screening_gross) ||
            !check_add_i64(state_.totals.gross_booked_minor, booking_gross, next_total_gross))
        {
            return reject_request(request, BookingStatusCode::ArithmeticOverflow, "Monetary overflow computing booking total.");
        }

        // Atomic in-memory commit after all validations pass.
        const bool became_sold_out = (!screening.is_sold_out() && next_tickets_sold == screening.seat_capacity);
        screening.tickets_sold = next_tickets_sold;
        screening.gross_booked_minor = next_screening_gross;
        screening.status = became_sold_out
            ? domain::exhibition::ScreeningStatus::SoldOut
            : domain::exhibition::ScreeningStatus::Open;

        (void)state_.accepted_operation_ids.insert(request.operation_id);

        ++state_.totals.total_requests;
        ++state_.totals.accepted_bookings;
        state_.totals.tickets_requested += static_cast<std::uint64_t>(request.quantity);
        state_.totals.tickets_accepted += static_cast<std::uint64_t>(request.quantity);
        state_.totals.gross_booked_minor = next_total_gross;
        if (became_sold_out)
        {
            ++state_.totals.sold_out_screenings;
        }
        if (request.booking_minute > state_.latest_processed_minute)
        {
            state_.latest_processed_minute = request.booking_minute;
        }

        record_bucket_update(request.booking_minute, request.quantity, true, booking_gross);

        if (config_.retain_booking_records)
        {
            state_.retained_bookings.push_back(AcceptedBookingRecord{
                request.operation_id,
                screening.id,
                screening.movie_id,
                screening.screen_id,
                screening.market_id,
                request.quantity,
                screening.ticket_price_minor,
                booking_gross,
                request.booking_minute,
                core::calendar::hour_bucket_from_minute(request.booking_minute),
                core::calendar::day_bucket_from_minute(request.booking_minute)
            });
        }

        domain::exhibition::BookingResult res;
        res.accepted = true;
        res.status = BookingStatusCode::Accepted;
        res.accepted_quantity = request.quantity;
        res.gross_amount_minor = booking_gross;
        return res;
    }

    std::vector<domain::exhibition::BookingResult> BookingEngine::process_batch(
        const std::vector<domain::exhibition::BookingRequest>& requests
    )
    {
        std::vector<domain::exhibition::BookingResult> results;
        results.reserve(requests.size());
        for (const auto& req : requests)
        {
            results.push_back(process_request(req));
        }
        return results;
    }

    bool BookingEngine::validate_invariants(std::string* error_message) const
    {
        auto fail = [&](const char* msg) -> bool
        {
            if (error_message != nullptr) *error_message = msg;
            return false;
        };

        if (!initialized_) return fail("BookingEngine not initialized.");
        if (state_.totals.accepted_bookings + state_.totals.rejected_requests !=
            state_.totals.total_requests)
        {
            return fail("Accepted + rejected requests != total_requests.");
        }
        if (state_.totals.tickets_accepted + state_.totals.tickets_rejected !=
            state_.totals.tickets_requested)
        {
            return fail("Accepted + rejected tickets != tickets_requested.");
        }
        if (state_.totals.accepted_bookings != state_.accepted_operation_ids.size())
        {
            return fail("accepted_bookings count diverges from deduplication set size.");
        }

        std::uint64_t sum_cap = 0ULL;
        std::uint64_t sum_sold = 0ULL;
        std::uint64_t sum_sold_out = 0ULL;
        std::int64_t sum_gross = 0LL;

        for (const auto& s : state_.screenings)
        {
            if (s.tickets_sold > s.seat_capacity)
            {
                return fail("Screening overbooking detected.");
            }
            std::int64_t expected = 0LL;
            if (!check_mul_i64(static_cast<std::int64_t>(s.tickets_sold),
                               s.ticket_price_minor, expected) ||
                expected != s.gross_booked_minor)
            {
                return fail("Screening monetary reconciliation mismatch.");
            }
            sum_cap += static_cast<std::uint64_t>(s.seat_capacity);
            sum_sold += static_cast<std::uint64_t>(s.tickets_sold);
            if (!check_add_i64(sum_gross, s.gross_booked_minor, sum_gross))
            {
                return fail("Global gross reconciliation overflow.");
            }
            if (s.is_sold_out()) ++sum_sold_out;
        }

        if (sum_cap != state_.totals.total_capacity ||
            sum_sold != state_.totals.tickets_accepted ||
            sum_gross != state_.totals.gross_booked_minor ||
            sum_sold_out != state_.totals.sold_out_screenings)
        {
            return fail("Totals disagree with aggregated screening invariants.");
        }

        std::uint64_t h_accepted = 0ULL;
        std::uint64_t h_tickets = 0ULL;
        std::int64_t h_gross = 0LL;
        for (const auto& hb : state_.hourly_buckets)
        {
            h_accepted += hb.accepted_bookings;
            h_tickets += hb.tickets_accepted;
            h_gross += hb.gross_booked_minor;
        }
        if (h_accepted != state_.totals.accepted_bookings ||
            h_tickets != state_.totals.tickets_accepted ||
            h_gross != state_.totals.gross_booked_minor)
        {
            return fail("Hourly buckets disagree with booking totals.");
        }

        std::uint64_t d_accepted = 0ULL;
        std::uint64_t d_tickets = 0ULL;
        std::int64_t d_gross = 0LL;
        for (const auto& db : state_.daily_buckets)
        {
            d_accepted += db.accepted_bookings;
            d_tickets += db.tickets_accepted;
            d_gross += db.gross_booked_minor;
        }
        if (d_accepted != state_.totals.accepted_bookings ||
            d_tickets != state_.totals.tickets_accepted ||
            d_gross != state_.totals.gross_booked_minor)
        {
            return fail("Daily buckets disagree with booking totals.");
        }

        return true;
    }
}
