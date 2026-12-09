#include "box_office_engine.h"
#include "../../core/calendar/simulation_clock.h"
#include "../../core/math/checked_arithmetic.h"
#include "../world/world_validator.h"

#include <algorithm>
#include <limits>

namespace greenlight::application::box_office
{
    namespace
    {
        inline constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
        inline constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

        inline void mix_u64(std::uint64_t& h, std::uint64_t v) noexcept
        {
            for (int shift = 0; shift < 64; shift += 8)
            {
                h ^= static_cast<std::uint64_t>((v >> shift) & 0xFFULL);
                h *= kFnvPrime;
            }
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

        bool is_in_open_window(std::int64_t day, std::int64_t release_day, std::int64_t span_days) noexcept
        {
            if (day < release_day) return false;
            return (day - release_day) < span_days;
        }
    }

    std::uint64_t FlatTripletIndexMap::hash_key(
        std::uint32_t k1,
        std::int64_t k2,
        std::uint16_t k3
    ) noexcept
    {
        std::uint64_t h = static_cast<std::uint64_t>(k1) * 0x9e3779b97f4a7c15ULL;
        h ^= static_cast<std::uint64_t>(k2) * 0xbf58476d1ce4e5b9ULL;
        h ^= static_cast<std::uint64_t>(k3) * 0x94d049bb133111ebULL;
        h ^= h >> 30;
        h *= 0xbf58476d1ce4e5b9ULL;
        h ^= h >> 27;
        h *= 0x94d049bb133111ebULL;
        h ^= h >> 31;
        return h;
    }

    void FlatTripletIndexMap::reserve(std::size_t expected_elements)
    {
        if (expected_elements == 0U) return;
        std::size_t cap = 256U;
        const std::size_t target = (expected_elements * 10U) / 7U + 16U;
        while (cap < target) cap <<= 1U;
        if (cap > slots_.size()) rehash(cap);
    }

    bool FlatTripletIndexMap::find(
        std::uint32_t k1,
        std::int64_t k2,
        std::uint16_t k3,
        std::size_t& out_index
    ) const noexcept
    {
        if (slots_.empty()) return false;
        const std::size_t mask = slots_.size() - 1U;
        std::size_t idx = static_cast<std::size_t>(hash_key(k1, k2, k3)) & mask;
        while (true)
        {
            const Slot& s = slots_[idx];
            if (s.occupied == 0U) return false;
            if (s.k1 == k1 && s.k2 == k2 && s.k3 == k3)
            {
                out_index = static_cast<std::size_t>(s.value);
                return true;
            }
            idx = (idx + 1U) & mask;
        }
    }

    bool FlatTripletIndexMap::insert(
        std::uint32_t k1,
        std::int64_t k2,
        std::uint16_t k3,
        std::size_t value
    )
    {
        if (slots_.empty() || (count_ + 1U) * 10U >= slots_.size() * 7U)
        {
            rehash(slots_.empty() ? 256U : (slots_.size() << 1U));
        }
        const std::size_t mask = slots_.size() - 1U;
        std::size_t idx = static_cast<std::size_t>(hash_key(k1, k2, k3)) & mask;
        while (true)
        {
            Slot& s = slots_[idx];
            if (s.occupied == 0U)
            {
                s.k1 = k1;
                s.k2 = k2;
                s.k3 = k3;
                s.value = static_cast<std::uint32_t>(value);
                s.occupied = 1U;
                ++count_;
                return true;
            }
            if (s.k1 == k1 && s.k2 == k2 && s.k3 == k3) return false;
            idx = (idx + 1U) & mask;
        }
    }

    void FlatTripletIndexMap::clear() noexcept
    {
        slots_.clear();
        count_ = 0U;
    }

    void FlatTripletIndexMap::rehash(std::size_t new_capacity)
    {
        std::vector<Slot> next(new_capacity);
        const std::size_t mask = new_capacity - 1U;
        for (const Slot& s : slots_)
        {
            if (s.occupied == 0U) continue;
            std::size_t idx = static_cast<std::size_t>(hash_key(s.k1, s.k2, s.k3)) & mask;
            while (next[idx].occupied != 0U) idx = (idx + 1U) & mask;
            next[idx] = s;
        }
        slots_.swap(next);
    }

    BoxOfficeEngine::BoxOfficeEngine(
        const domain::world::World& world,
        const BoxOfficeConfig& config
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
        market_bound_currencies_.assign(world_.markets.size(), domain::box_office::CurrencyCode::Invalid);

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

        if (config_.expected_settlement_capacity_hint > 0ULL)
        {
            reserve_capacity(
                static_cast<std::size_t>(config_.expected_settlement_capacity_hint),
                world_.movies.size(),
                world_.markets.size(),
                world_.screens.size());
        }

        initialized_ = true;
    }

    void BoxOfficeEngine::set_current_minute(std::int64_t simulation_minute) noexcept
    {
        if (simulation_minute >= 0LL)
        {
            state_.current_simulation_minute = simulation_minute;
        }
    }

    bool BoxOfficeEngine::set_movie_release_day(
        std::uint32_t movie_id,
        domain::box_office::CurrencyCode currency,
        std::int64_t release_day
    )
    {
        if (!initialized_ || !domain::box_office::is_valid_currency(currency) || release_day < 0LL)
        {
            return false;
        }
        std::size_t dummy = 0U;
        if (!try_find_movie_slot(movie_id, dummy)) return false;

        const std::uint64_t mk = pair_key(movie_id, currency);
        std::size_t slot = 0U;
        if (!movie_lifetime_index_.find(mk, slot))
        {
            slot = state_.movie_lifetime.size();
            MovieLifetimeAggregate agg;
            agg.movie_id = movie_id;
            agg.currency = currency;
            agg.has_release_day = true;
            agg.has_explicit_release_day = true;
            agg.release_day = release_day;
            state_.movie_lifetime.push_back(agg);
            (void)movie_lifetime_index_.insert(mk, slot);
            return true;
        }
        auto& agg = state_.movie_lifetime[slot];
        agg.has_release_day = true;
        agg.has_explicit_release_day = true;
        agg.release_day = release_day;
        // Recompute opening slices across already settled days if any.
        agg.opening_day_gross_minor = 0LL;
        agg.opening_3_day_gross_minor = 0LL;
        agg.first_7_day_gross_minor = 0LL;
        for (const auto& md : state_.movie_daily)
        {
            if (md.movie_id == movie_id && md.currency == currency)
            {
                if (md.reporting_day == agg.release_day)
                {
                    agg.opening_day_gross_minor += md.recognized_gross_minor;
                }
                if (is_in_open_window(md.reporting_day, agg.release_day, 3LL))
                {
                    agg.opening_3_day_gross_minor += md.recognized_gross_minor;
                }
                if (is_in_open_window(md.reporting_day, agg.release_day, 7LL))
                {
                    agg.first_7_day_gross_minor += md.recognized_gross_minor;
                }
            }
        }
        return true;
    }

    bool BoxOfficeEngine::set_market_currency(
        std::uint32_t market_id,
        domain::box_office::CurrencyCode currency
    )
    {
        if (!initialized_ || !domain::box_office::is_valid_currency(currency)) return false;
        std::size_t mkt_slot = 0U;
        if (!try_find_market_slot(market_id, mkt_slot)) return false;
        if (config_.enforce_single_currency && currency != config_.primary_currency) return false;
        const auto existing = market_bound_currencies_[mkt_slot];
        if (existing != domain::box_office::CurrencyCode::Invalid && existing != currency)
        {
            return false;
        }
        market_bound_currencies_[mkt_slot] = currency;
        return true;
    }

    void BoxOfficeEngine::reserve_capacity(
        std::size_t expected_settlements,
        std::size_t expected_movies,
        std::size_t expected_markets,
        std::size_t expected_screens
    )
    {
        if (expected_settlements > 0U)
        {
            state_.settled_settlement_digests.reserve(expected_settlements);
            state_.settled_screening_digests.reserve(expected_settlements);
            if (config_.retain_settlement_history)
            {
                state_.retained_settlements.reserve(expected_settlements);
            }
        }
        if (expected_movies > 0U)
        {
            state_.movie_lifetime.reserve(expected_movies);
            movie_lifetime_index_.reserve(expected_movies);
            state_.movie_daily.reserve(expected_movies);
            movie_daily_index_.reserve(expected_movies);
        }
        if (expected_markets > 0U)
        {
            state_.market_lifetime.reserve(expected_markets);
            market_lifetime_index_.reserve(expected_markets);
            state_.market_daily.reserve(expected_markets);
            market_daily_index_.reserve(expected_markets);
        }
        if (config_.track_screen_aggregates && expected_screens > 0U)
        {
            state_.screen_lifetime.reserve(expected_screens);
            screen_lifetime_index_.reserve(expected_screens);
        }
        if (config_.track_movie_market_aggregates && expected_settlements > 0U)
        {
            // Upper bound unique (movie, market) pairs by actual world cardinality (movies * markets),
            // avoiding allocating hundreds of thousands of slots when a small world runs for 365 days.
            const std::size_t m_cnt = world_.movies.size();
            const std::size_t k_cnt = world_.markets.size();
            const std::size_t world_mm_cap =
                (m_cnt > 0U && k_cnt > 0U && m_cnt <= (262144U / k_cnt + 1U))
                    ? (m_cnt * k_cnt)
                    : 262144U;
            const std::size_t mm_est = std::min<std::size_t>(
                expected_settlements, std::min<std::size_t>(world_mm_cap, 262144U));
            if (mm_est > 0U)
            {
                state_.movie_market_lifetime.reserve(mm_est);
                movie_market_index_.reserve(mm_est);
            }
        }
    }

    std::uint64_t BoxOfficeEngine::compute_input_digest(
        const domain::box_office::FinalizedScreeningInput& input
    ) noexcept
    {
        std::uint64_t h = kFnvOffsetBasis;
        mix_u64(h, input.settlement_id);
        mix_u64(h, input.screening_id);
        mix_u64(h, input.movie_id);
        mix_u64(h, input.screen_id);
        mix_u64(h, input.market_id);
        mix_u64(h, static_cast<std::uint16_t>(input.currency));
        mix_u64(h, static_cast<std::uint64_t>(input.start_minute));
        mix_u64(h, static_cast<std::uint64_t>(input.end_minute));
        mix_u64(h, input.seat_capacity);
        mix_u64(h, input.tickets_sold);
        mix_u64(h, static_cast<std::uint64_t>(input.ticket_price_minor));
        mix_u64(h, static_cast<std::uint64_t>(input.gross_booked_minor));
        return h;
    }

    bool BoxOfficeEngine::try_find_market_slot(std::uint32_t market_id, std::size_t& out_slot) const noexcept
    {
        if (markets_contiguous_one_based_)
        {
            if (market_id == 0U || market_id > world_.markets.size()) return false;
            out_slot = static_cast<std::size_t>(market_id - 1U);
            return true;
        }
        return market_index_map_.find(market_id, out_slot);
    }

    bool BoxOfficeEngine::try_find_movie_slot(std::uint32_t movie_id, std::size_t& out_slot) const noexcept
    {
        if (movies_contiguous_one_based_)
        {
            if (movie_id == 0U || movie_id > world_.movies.size()) return false;
            out_slot = static_cast<std::size_t>(movie_id - 1U);
            return true;
        }
        return movie_index_map_.find(movie_id, out_slot);
    }

    bool BoxOfficeEngine::try_find_screen_slot(std::uint32_t screen_id, std::size_t& out_slot) const noexcept
    {
        if (screens_contiguous_one_based_)
        {
            if (screen_id == 0U || screen_id > world_.screens.size()) return false;
            out_slot = static_cast<std::size_t>(screen_id - 1U);
            return true;
        }
        return screen_index_map_.find(screen_id, out_slot);
    }

    domain::box_office::SettlementResult BoxOfficeEngine::reject_settlement(
        domain::box_office::SettlementStatusCode code,
        const char* message,
        std::int64_t reporting_day
    ) noexcept
    {
        using domain::box_office::SettlementStatusCode;
        ++state_.counters.total_attempts;
        switch (code)
        {
            case SettlementStatusCode::InvalidEntityReference:
                ++state_.counters.rejected_invalid_entity;
                break;
            case SettlementStatusCode::InvalidCapacityOrTickets:
                ++state_.counters.rejected_invalid_capacity_or_tickets;
                break;
            case SettlementStatusCode::InvalidMonetaryValue:
                ++state_.counters.rejected_invalid_monetary;
                break;
            case SettlementStatusCode::ScreeningNotEnded:
                ++state_.counters.rejected_not_ended;
                break;
            case SettlementStatusCode::BookingStateNotFinalized:
                ++state_.counters.rejected_not_finalized;
                break;
            case SettlementStatusCode::DuplicateIdentical:
                ++state_.counters.rejected_duplicate_identical;
                break;
            case SettlementStatusCode::DuplicateConflict:
                ++state_.counters.rejected_duplicate_conflict;
                break;
            case SettlementStatusCode::MixedCurrencyConflict:
                ++state_.counters.rejected_mixed_currency;
                break;
            case SettlementStatusCode::ArithmeticOverflow:
                ++state_.counters.rejected_overflow;
                break;
            default:
                ++state_.counters.rejected_invalid_input;
                break;
        }

        domain::box_office::SettlementResult res;
        res.recognized = false;
        res.status = code;
        res.recognized_gross_minor = 0LL;
        res.reporting_day = reporting_day;
        res.message = message;
        return res;
    }

    domain::box_office::SettlementResult BoxOfficeEngine::settle_screening(
        const domain::box_office::FinalizedScreeningInput& input
    )
    {
        using domain::box_office::SettlementStatusCode;

        if (!initialized_)
        {
            return reject_settlement(SettlementStatusCode::InvalidEngineState, "BoxOfficeEngine is not initialized.");
        }
        if (input.settlement_id == 0ULL || input.screening_id == 0ULL ||
            !input.screening_eligible ||
            input.start_minute < 0LL || input.end_minute <= input.start_minute)
        {
            return reject_settlement(SettlementStatusCode::InvalidInput, "Invalid settlement ID, eligibility, or timestamps.");
        }

        const std::int64_t rep_day = input.reporting_day();

        if (!domain::box_office::is_valid_currency(input.currency))
        {
            return reject_settlement(SettlementStatusCode::InvalidMonetaryValue, "Invalid currency code.", rep_day);
        }
        if (config_.enforce_single_currency && input.currency != config_.primary_currency)
        {
            return reject_settlement(SettlementStatusCode::MixedCurrencyConflict, "Currency mismatches configured single-currency policy.", rep_day);
        }

        std::size_t market_slot = 0U;
        std::size_t dummy = 0U;
        if (!try_find_market_slot(input.market_id, market_slot) ||
            !try_find_movie_slot(input.movie_id, dummy))
        {
            return reject_settlement(SettlementStatusCode::InvalidEntityReference, "Unknown market or movie reference.", rep_day);
        }
        if (market_bound_currencies_[market_slot] != domain::box_office::CurrencyCode::Invalid &&
            market_bound_currencies_[market_slot] != input.currency)
        {
            return reject_settlement(SettlementStatusCode::MixedCurrencyConflict, "Currency mismatches market bound denomination.", rep_day);
        }
        std::size_t screen_slot = 0U;
        if (!try_find_screen_slot(input.screen_id, screen_slot))
        {
            return reject_settlement(SettlementStatusCode::InvalidEntityReference, "Unknown screen reference.", rep_day);
        }
        const auto& screen = world_.screens[screen_slot];
        if (screen.market_id != input.market_id)
        {
            return reject_settlement(SettlementStatusCode::InvalidEntityReference, "Screen market_id mismatch.", rep_day);
        }

        if (input.seat_capacity == 0U ||
            input.seat_capacity > screen.seating_capacity ||
            input.tickets_sold > input.seat_capacity)
        {
            return reject_settlement(SettlementStatusCode::InvalidCapacityOrTickets, "Invalid capacity or sold tickets count.", rep_day);
        }

        if (input.ticket_price_minor <= 0LL || input.gross_booked_minor < 0LL)
        {
            return reject_settlement(SettlementStatusCode::InvalidMonetaryValue, "Ticket price must be > 0 and gross >= 0.", rep_day);
        }

        std::int64_t expected_gross = 0LL;
        if (!core::math::check_mul_i64(
                static_cast<std::int64_t>(input.tickets_sold),
                input.ticket_price_minor,
                expected_gross))
        {
            return reject_settlement(SettlementStatusCode::ArithmeticOverflow, "Overflow computing tickets_sold * ticket_price.", rep_day);
        }
        if (expected_gross != input.gross_booked_minor)
        {
            return reject_settlement(SettlementStatusCode::InvalidMonetaryValue, "gross_booked_minor != tickets_sold * ticket_price.", rep_day);
        }

        if (!input.booking_finalized)
        {
            return reject_settlement(SettlementStatusCode::BookingStateNotFinalized, "Booking state is not finalized.", rep_day);
        }
        if (input.end_minute > state_.current_simulation_minute)
        {
            return reject_settlement(SettlementStatusCode::ScreeningNotEnded, "Screening has not yet ended at cutoff.", rep_day);
        }

        // Duplicate / conflict verification (before any mutations).
        const std::uint64_t digest = compute_input_digest(input);
        const auto st_status = state_.settled_settlement_digests.inspect(input.settlement_id, digest);
        const auto sc_status = state_.settled_screening_digests.inspect(input.screening_id, digest);

        if (st_status == FlatSettlementDigestMap::LookupStatus::Conflict ||
            sc_status == FlatSettlementDigestMap::LookupStatus::Conflict)
        {
            return reject_settlement(SettlementStatusCode::DuplicateConflict, "Conflicting duplicate settlement rejected.", rep_day);
        }
        if (st_status != sc_status)
        {
            // One ID matched identically while the paired ID differed -> conflict.
            return reject_settlement(SettlementStatusCode::DuplicateConflict, "Paired settlement_id / screening_id mismatch on repeat.", rep_day);
        }
        if (st_status == FlatSettlementDigestMap::LookupStatus::IdenticalMatch)
        {
            return reject_settlement(SettlementStatusCode::DuplicateIdentical, "Duplicate identical settlement ignored.", rep_day);
        }
        if (state_.has_sealed_window_cutoff && input.end_minute <= state_.sealed_end_minute_inclusive)
        {
            return reject_settlement(SettlementStatusCode::DuplicateConflict, "Settlement falls inside sealed/retired finalized window.", rep_day);
        }

        // Locate existing aggregate slots and pre-verify every arithmetic addition for zero overflow.
        const std::int64_t gross = input.gross_booked_minor;

        std::size_t cur_slot = state_.currency_totals.size();
        for (std::size_t i = 0; i < state_.currency_totals.size(); ++i)
        {
            if (state_.currency_totals[i].currency == input.currency)
            {
                cur_slot = i;
                break;
            }
        }
        std::int64_t next_cur_gross = gross;
        if (cur_slot < state_.currency_totals.size() &&
            !core::math::check_add_i64(state_.currency_totals[cur_slot].recognized_gross_minor, gross, next_cur_gross))
        {
            return reject_settlement(SettlementStatusCode::ArithmeticOverflow, "Currency total gross overflow.", rep_day);
        }

        const std::uint64_t movie_key = pair_key(input.movie_id, input.currency);
        std::size_t mov_lt_slot = 0U;
        const bool has_mov_lt = movie_lifetime_index_.find(movie_key, mov_lt_slot);
        std::int64_t next_mov_lt_gross = gross;
        if (has_mov_lt &&
            !core::math::check_add_i64(state_.movie_lifetime[mov_lt_slot].recognized_gross_minor, gross, next_mov_lt_gross))
        {
            return reject_settlement(SettlementStatusCode::ArithmeticOverflow, "Movie lifetime gross overflow.", rep_day);
        }

        std::size_t mov_day_slot = 0U;
        const std::uint16_t cur_u16 = static_cast<std::uint16_t>(input.currency);
        const bool has_mov_day = movie_daily_index_.find(input.movie_id, rep_day, cur_u16, mov_day_slot);
        std::int64_t next_mov_day_gross = gross;
        if (has_mov_day &&
            !core::math::check_add_i64(state_.movie_daily[mov_day_slot].recognized_gross_minor, gross, next_mov_day_gross))
        {
            return reject_settlement(SettlementStatusCode::ArithmeticOverflow, "Movie daily gross overflow.", rep_day);
        }

        const std::uint64_t market_key = pair_key(input.market_id, input.currency);
        std::size_t mkt_lt_slot = 0U;
        const bool has_mkt_lt = market_lifetime_index_.find(market_key, mkt_lt_slot);
        std::int64_t next_mkt_lt_gross = gross;
        if (has_mkt_lt &&
            !core::math::check_add_i64(state_.market_lifetime[mkt_lt_slot].recognized_gross_minor, gross, next_mkt_lt_gross))
        {
            return reject_settlement(SettlementStatusCode::ArithmeticOverflow, "Market lifetime gross overflow.", rep_day);
        }

        std::size_t mkt_day_slot = 0U;
        const bool has_mkt_day = market_daily_index_.find(input.market_id, rep_day, cur_u16, mkt_day_slot);
        std::int64_t next_mkt_day_gross = gross;
        if (has_mkt_day &&
            !core::math::check_add_i64(state_.market_daily[mkt_day_slot].recognized_gross_minor, gross, next_mkt_day_gross))
        {
            return reject_settlement(SettlementStatusCode::ArithmeticOverflow, "Market daily gross overflow.", rep_day);
        }

        std::size_t mm_slot = 0U;
        bool has_mm = false;
        std::int64_t next_mm_gross = gross;
        if (config_.track_movie_market_aggregates)
        {
            has_mm = movie_market_index_.find(
                input.movie_id, static_cast<std::int64_t>(input.market_id), cur_u16, mm_slot);
            if (has_mm &&
                !core::math::check_add_i64(state_.movie_market_lifetime[mm_slot].recognized_gross_minor, gross, next_mm_gross))
            {
                return reject_settlement(SettlementStatusCode::ArithmeticOverflow, "Movie-market gross overflow.", rep_day);
            }
        }

        std::size_t scr_slot = 0U;
        bool has_scr = false;
        std::int64_t next_scr_gross = gross;
        if (config_.track_screen_aggregates)
        {
            const std::uint64_t scr_key = pair_key(input.screen_id, input.currency);
            has_scr = screen_lifetime_index_.find(scr_key, scr_slot);
            if (has_scr &&
                !core::math::check_add_i64(state_.screen_lifetime[scr_slot].recognized_gross_minor, gross, next_scr_gross))
            {
                return reject_settlement(SettlementStatusCode::ArithmeticOverflow, "Screen gross overflow.", rep_day);
            }
        }

        // Commit state atomically in memory.
        if (market_bound_currencies_[market_slot] == domain::box_office::CurrencyCode::Invalid)
        {
            market_bound_currencies_[market_slot] = input.currency;
        }
        (void)state_.settled_settlement_digests.insert_new(input.settlement_id, digest);
        (void)state_.settled_screening_digests.insert_new(input.screening_id, digest);

        ++state_.counters.total_attempts;
        ++state_.counters.recognized_screenings;
        if (input.tickets_sold == 0U)
        {
            ++state_.counters.zero_ticket_screenings;
        }

        if (cur_slot == state_.currency_totals.size())
        {
            CurrencyTotals ct;
            ct.currency = input.currency;
            state_.currency_totals.push_back(ct);
        }
        {
            auto& ct = state_.currency_totals[cur_slot];
            ++ct.settled_screenings;
            if (input.tickets_sold == 0U) ++ct.zero_ticket_screenings;
            ct.total_capacity += static_cast<std::uint64_t>(input.seat_capacity);
            ct.total_tickets_sold += static_cast<std::uint64_t>(input.tickets_sold);
            ct.recognized_gross_minor = next_cur_gross;
        }

        if (!has_mov_day)
        {
            mov_day_slot = state_.movie_daily.size();
            MovieDailyAggregate md;
            md.movie_id = input.movie_id;
            md.currency = input.currency;
            md.reporting_day = rep_day;
            state_.movie_daily.push_back(md);
            (void)movie_daily_index_.insert(input.movie_id, rep_day, cur_u16, mov_day_slot);
        }
        {
            auto& md = state_.movie_daily[mov_day_slot];
            ++md.settled_screenings;
            md.seat_capacity += static_cast<std::uint64_t>(input.seat_capacity);
            md.tickets_sold += static_cast<std::uint64_t>(input.tickets_sold);
            md.recognized_gross_minor = next_mov_day_gross;
        }

        if (!has_mov_lt)
        {
            mov_lt_slot = state_.movie_lifetime.size();
            MovieLifetimeAggregate ml;
            ml.movie_id = input.movie_id;
            ml.currency = input.currency;
            ml.has_release_day = true;
            ml.release_day = rep_day;
            state_.movie_lifetime.push_back(ml);
            (void)movie_lifetime_index_.insert(movie_key, mov_lt_slot);
        }
        {
            auto& ml = state_.movie_lifetime[mov_lt_slot];
            ++ml.settled_screenings;
            ml.seat_capacity += static_cast<std::uint64_t>(input.seat_capacity);
            ml.tickets_sold += static_cast<std::uint64_t>(input.tickets_sold);
            ml.recognized_gross_minor = next_mov_lt_gross;

            if (!ml.has_release_day || (!ml.has_explicit_release_day && rep_day < ml.release_day))
            {
                // Inferred earliest release day arrived out of order: recompute opening windows from movie_daily.
                ml.has_release_day = true;
                ml.release_day = rep_day;
                ml.opening_day_gross_minor = 0LL;
                ml.opening_3_day_gross_minor = 0LL;
                ml.first_7_day_gross_minor = 0LL;
                for (const auto& d_entry : state_.movie_daily)
                {
                    if (d_entry.movie_id == input.movie_id && d_entry.currency == input.currency)
                    {
                        if (d_entry.reporting_day == ml.release_day)
                        {
                            ml.opening_day_gross_minor += d_entry.recognized_gross_minor;
                        }
                        if (is_in_open_window(d_entry.reporting_day, ml.release_day, 3LL))
                        {
                            ml.opening_3_day_gross_minor += d_entry.recognized_gross_minor;
                        }
                        if (is_in_open_window(d_entry.reporting_day, ml.release_day, 7LL))
                        {
                            ml.first_7_day_gross_minor += d_entry.recognized_gross_minor;
                        }
                    }
                }
            }
            else
            {
                if (rep_day == ml.release_day) ml.opening_day_gross_minor += gross;
                if (is_in_open_window(rep_day, ml.release_day, 3LL)) ml.opening_3_day_gross_minor += gross;
                if (is_in_open_window(rep_day, ml.release_day, 7LL)) ml.first_7_day_gross_minor += gross;
            }
        }

        if (!has_mkt_day)
        {
            mkt_day_slot = state_.market_daily.size();
            MarketDailyAggregate kd;
            kd.market_id = input.market_id;
            kd.currency = input.currency;
            kd.reporting_day = rep_day;
            state_.market_daily.push_back(kd);
            (void)market_daily_index_.insert(input.market_id, rep_day, cur_u16, mkt_day_slot);
        }
        {
            auto& kd = state_.market_daily[mkt_day_slot];
            ++kd.settled_screenings;
            kd.seat_capacity += static_cast<std::uint64_t>(input.seat_capacity);
            kd.tickets_sold += static_cast<std::uint64_t>(input.tickets_sold);
            kd.recognized_gross_minor = next_mkt_day_gross;
        }

        if (!has_mkt_lt)
        {
            mkt_lt_slot = state_.market_lifetime.size();
            MarketLifetimeAggregate kl;
            kl.market_id = input.market_id;
            kl.currency = input.currency;
            state_.market_lifetime.push_back(kl);
            (void)market_lifetime_index_.insert(market_key, mkt_lt_slot);
        }
        {
            auto& kl = state_.market_lifetime[mkt_lt_slot];
            ++kl.settled_screenings;
            kl.seat_capacity += static_cast<std::uint64_t>(input.seat_capacity);
            kl.tickets_sold += static_cast<std::uint64_t>(input.tickets_sold);
            kl.recognized_gross_minor = next_mkt_lt_gross;
        }

        if (config_.track_movie_market_aggregates)
        {
            if (!has_mm)
            {
                mm_slot = state_.movie_market_lifetime.size();
                MovieMarketLifetimeAggregate mm;
                mm.movie_id = input.movie_id;
                mm.market_id = input.market_id;
                mm.currency = input.currency;
                state_.movie_market_lifetime.push_back(mm);
                (void)movie_market_index_.insert(
                    input.movie_id, static_cast<std::int64_t>(input.market_id), cur_u16, mm_slot);
            }
            auto& mm = state_.movie_market_lifetime[mm_slot];
            ++mm.settled_screenings;
            mm.seat_capacity += static_cast<std::uint64_t>(input.seat_capacity);
            mm.tickets_sold += static_cast<std::uint64_t>(input.tickets_sold);
            mm.recognized_gross_minor = next_mm_gross;
        }

        if (config_.track_screen_aggregates)
        {
            if (!has_scr)
            {
                scr_slot = state_.screen_lifetime.size();
                ScreenLifetimeAggregate sa;
                sa.screen_id = input.screen_id;
                sa.market_id = input.market_id;
                sa.currency = input.currency;
                state_.screen_lifetime.push_back(sa);
                (void)screen_lifetime_index_.insert(pair_key(input.screen_id, input.currency), scr_slot);
            }
            auto& sa = state_.screen_lifetime[scr_slot];
            ++sa.settled_screenings;
            sa.seat_capacity += static_cast<std::uint64_t>(input.seat_capacity);
            sa.tickets_sold += static_cast<std::uint64_t>(input.tickets_sold);
            sa.recognized_gross_minor = next_scr_gross;
        }

        if (config_.retain_settlement_history)
        {
            state_.retained_settlements.push_back(domain::box_office::ScreeningSettlementRecord{
                input.settlement_id,
                input.screening_id,
                input.movie_id,
                input.screen_id,
                input.market_id,
                input.currency,
                input.start_minute,
                input.end_minute,
                rep_day,
                state_.current_simulation_minute,
                input.seat_capacity,
                input.tickets_sold,
                input.ticket_price_minor,
                gross
            });
        }

        domain::box_office::SettlementResult res;
        res.recognized = true;
        res.status = SettlementStatusCode::Recognized;
        res.recognized_gross_minor = gross;
        res.reporting_day = rep_day;
        res.message = "Recognized";
        return res;
    }

    std::vector<domain::box_office::SettlementResult> BoxOfficeEngine::settle_batch(
        const std::vector<domain::box_office::FinalizedScreeningInput>& inputs
    )
    {
        std::vector<domain::box_office::SettlementResult> results;
        results.reserve(inputs.size());
        for (const auto& item : inputs)
        {
            results.push_back(settle_screening(item));
        }
        return results;
    }

    std::size_t BoxOfficeEngine::clear_retained_guards_for_window_rollover(
        std::int64_t finalized_end_minute_inclusive
    ) noexcept
    {
        const std::size_t retired = state_.settled_settlement_digests.size();
        const std::int64_t seal_min =
            (finalized_end_minute_inclusive >= 0LL) ? finalized_end_minute_inclusive : state_.current_simulation_minute;
        if (!state_.has_sealed_window_cutoff || seal_min > state_.sealed_end_minute_inclusive)
        {
            state_.has_sealed_window_cutoff = true;
            state_.sealed_end_minute_inclusive = seal_min;
        }
        state_.counters.retired_guard_entries += static_cast<std::uint64_t>(retired);
        state_.settled_settlement_digests.clear();
        state_.settled_settlement_digests.shrink_to_fit();
        state_.settled_screening_digests.clear();
        state_.settled_screening_digests.shrink_to_fit();
        return retired;
    }

    bool BoxOfficeEngine::try_find_movie_lifetime(
        std::uint32_t movie_id,
        domain::box_office::CurrencyCode currency,
        MovieLifetimeAggregate& out_agg
    ) const noexcept
    {
        std::size_t slot = 0U;
        if (!movie_lifetime_index_.find(pair_key(movie_id, currency), slot)) return false;
        out_agg = state_.movie_lifetime[slot];
        return true;
    }

    bool BoxOfficeEngine::try_find_movie_daily(
        std::uint32_t movie_id,
        std::int64_t reporting_day,
        domain::box_office::CurrencyCode currency,
        MovieDailyAggregate& out_agg
    ) const noexcept
    {
        std::size_t slot = 0U;
        if (!movie_daily_index_.find(
                movie_id, reporting_day, static_cast<std::uint16_t>(currency), slot))
        {
            return false;
        }
        out_agg = state_.movie_daily[slot];
        return true;
    }

    bool BoxOfficeEngine::try_find_market_daily(
        std::uint32_t market_id,
        std::int64_t reporting_day,
        domain::box_office::CurrencyCode currency,
        MarketDailyAggregate& out_agg
    ) const noexcept
    {
        std::size_t slot = 0U;
        if (!market_daily_index_.find(
                market_id, reporting_day, static_cast<std::uint16_t>(currency), slot))
        {
            return false;
        }
        out_agg = state_.market_daily[slot];
        return true;
    }

    bool BoxOfficeEngine::validate_invariants(std::string* error_message) const
    {
        auto fail = [&](const char* msg) -> bool
        {
            if (error_message != nullptr) *error_message = msg;
            return false;
        };

        if (!initialized_) return fail("BoxOfficeEngine not initialized.");
        const std::uint64_t rej_sum =
            state_.counters.rejected_invalid_input +
            state_.counters.rejected_invalid_entity +
            state_.counters.rejected_invalid_capacity_or_tickets +
            state_.counters.rejected_invalid_monetary +
            state_.counters.rejected_not_ended +
            state_.counters.rejected_not_finalized +
            state_.counters.rejected_duplicate_identical +
            state_.counters.rejected_duplicate_conflict +
            state_.counters.rejected_mixed_currency +
            state_.counters.rejected_overflow;
        if (state_.counters.recognized_screenings + rej_sum != state_.counters.total_attempts)
        {
            return fail("Recognized + rejected attempts mismatch total_attempts.");
        }
        if (state_.settled_settlement_digests.size() != state_.settled_screening_digests.size())
        {
            return fail("Settlement and screening guard sizes diverge.");
        }

        // Reconcile per-currency sums across movie_lifetime, movie_daily, market_lifetime, and market_daily.
        for (const auto& ct : state_.currency_totals)
        {
            std::int64_t sum_ml = 0LL, sum_md = 0LL, sum_kl = 0LL, sum_kd = 0LL;
            std::uint64_t cnt_ml = 0ULL, cnt_md = 0ULL, cnt_kl = 0ULL, cnt_kd = 0ULL;
            for (const auto& ml : state_.movie_lifetime)
            {
                if (ml.currency == ct.currency)
                {
                    cnt_ml += ml.settled_screenings;
                    sum_ml += ml.recognized_gross_minor;
                }
            }
            for (const auto& md : state_.movie_daily)
            {
                if (md.currency == ct.currency)
                {
                    cnt_md += md.settled_screenings;
                    sum_md += md.recognized_gross_minor;
                }
            }
            for (const auto& kl : state_.market_lifetime)
            {
                if (kl.currency == ct.currency)
                {
                    cnt_kl += kl.settled_screenings;
                    sum_kl += kl.recognized_gross_minor;
                }
            }
            for (const auto& kd : state_.market_daily)
            {
                if (kd.currency == ct.currency)
                {
                    cnt_kd += kd.settled_screenings;
                    sum_kd += kd.recognized_gross_minor;
                }
            }
            if (cnt_ml != ct.settled_screenings || sum_ml != ct.recognized_gross_minor ||
                cnt_md != ct.settled_screenings || sum_md != ct.recognized_gross_minor ||
                cnt_kl != ct.settled_screenings || sum_kl != ct.recognized_gross_minor ||
                cnt_kd != ct.settled_screenings || sum_kd != ct.recognized_gross_minor)
            {
                return fail("Reconciliation mismatch across movie and market aggregates.");
            }
        }
        return true;
    }

    std::vector<AdvanceReconciliationReport> reconcile_booked_vs_box_office(
        const std::vector<domain::box_office::FinalizedScreeningInput>& population,
        const BoxOfficeEngine& engine,
        std::int64_t cutoff_minute
    )
    {
        std::vector<AdvanceReconciliationReport> out;
        auto get_or_add = [&](domain::box_office::CurrencyCode c) -> AdvanceReconciliationReport&
        {
            for (auto& r : out)
            {
                if (r.currency == c) return r;
            }
            AdvanceReconciliationReport r;
            r.currency = c;
            out.push_back(r);
            return out.back();
        };

        const auto& guards = engine.state().settled_screening_digests;
        for (const auto& item : population)
        {
            if (!domain::box_office::is_valid_currency(item.currency)) continue;
            auto& rep = get_or_add(item.currency);
            ++rep.total_screenings;
            rep.finalized_booked_gross_minor += item.gross_booked_minor;

            const std::uint64_t digest = BoxOfficeEngine::compute_input_digest(item);
            const auto st = guards.inspect(item.screening_id, digest);
            if (st == FlatSettlementDigestMap::LookupStatus::IdenticalMatch)
            {
                ++rep.settled_screenings;
                rep.recognized_gross_minor += item.gross_booked_minor;
            }
            else if (item.end_minute <= cutoff_minute && item.booking_finalized && item.screening_eligible)
            {
                ++rep.eligible_unsettled_screenings;
                rep.eligible_unsettled_gross_minor += item.gross_booked_minor;
            }
            else
            {
                ++rep.future_screenings;
                rep.future_screening_booked_gross_minor += item.gross_booked_minor;
            }
        }

        for (auto& r : out)
        {
            const std::int64_t rhs =
                r.recognized_gross_minor +
                r.eligible_unsettled_gross_minor +
                r.future_screening_booked_gross_minor;
            r.balanced = (r.finalized_booked_gross_minor == rhs);
        }
        std::sort(out.begin(), out.end(),
                  [](const AdvanceReconciliationReport& a, const AdvanceReconciliationReport& b) noexcept
                  {
                      return static_cast<std::uint16_t>(a.currency) < static_cast<std::uint16_t>(b.currency);
                  });
        return out;
    }
}
