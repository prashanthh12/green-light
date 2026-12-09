#include "../../src/application/booking/booking_aggregator.h"
#include "../../src/application/booking/booking_config.h"
#include "../../src/application/booking/booking_engine.h"
#include "../../src/application/booking/booking_fingerprint.h"
#include "../../src/application/booking/booking_fixture.h"
#include "../../src/application/world/world_generator.h"
#include "../../src/core/calendar/simulation_clock.h"
#include "../../src/persistence/benchmark/booking/booking_repository.h"
#include "../../src/persistence/sqlite/sqlite_configuration.h"
#include "../../src/persistence/sqlite/sqlite_connection.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace
{
    using namespace greenlight::application::booking;
    using namespace greenlight::domain::exhibition;
    using namespace greenlight::domain::world;
    using namespace greenlight::persistence::sqlite;
    using namespace greenlight::persistence::benchmark::booking;

    std::filesystem::path g_test_dir;

    World build_small_oracle_world()
    {
        World w;
        w.markets.push_back(Market{1U, 80U});
        w.markets.push_back(Market{2U, 40U});

        w.studios.push_back(Studio{1U, 1U, 5000000LL});
        w.studios.push_back(Studio{2U, 2U, 4000000LL});

        w.actors.push_back(Actor{1U, 1U, 80U, 85U});
        w.directors.push_back(Director{1U, 1U, 75U, 70U});

        w.movies.push_back(Movie{1U, 1U, 1U, 1U, 2025U});
        w.movies.push_back(Movie{2U, 2U, 1U, 1U, 2025U});

        w.screens.push_back(CinemaScreen{1U, 1U, 100U});
        w.screens.push_back(CinemaScreen{2U, 1U, 400U});
        w.screens.push_back(CinemaScreen{3U, 2U, 200U});
        return w;
    }

    Screening make_screening(
        std::uint64_t id,
        std::uint32_t movie_id,
        std::uint32_t screen_id,
        std::uint32_t market_id,
        std::int64_t open_min,
        std::int64_t start_min,
        std::int64_t end_min,
        std::uint32_t cap,
        std::int64_t price_minor
    )
    {
        Screening s;
        s.id = id;
        s.movie_id = movie_id;
        s.screen_id = screen_id;
        s.market_id = market_id;
        s.booking_open_minute = open_min;
        s.start_minute = start_min;
        s.end_minute = end_min;
        s.seat_capacity = cap;
        s.tickets_sold = 0U;
        s.ticket_price_minor = price_minor;
        s.gross_booked_minor = 0LL;
        s.status = ScreeningStatus::Scheduled;
        return s;
    }

    void clean_db(const std::filesystem::path& p) noexcept
    {
        std::error_code ec;
        std::filesystem::remove(p, ec);
        std::filesystem::remove(p.string() + "-wal", ec);
        std::filesystem::remove(p.string() + "-shm", ec);
        std::filesystem::remove(p.string() + "-journal", ec);
    }

    bool test_bk_001()
    {
        const World w = build_small_oracle_world();
        BookingEngine eng(w, BookingConfig{});
        if (!eng.is_initialized()) return false;
        const Screening s = make_screening(1ULL, 1U, 1U, 1U, 0LL, 10620LL, 10770LL, 100U, 2500LL);
        return eng.try_add_screening(s) &&
               eng.state().screenings.size() == 1U &&
               eng.state().totals.total_capacity == 100ULL &&
               eng.validate_invariants();
    }

    bool test_bk_002()
    {
        const World w = build_small_oracle_world();
        BookingEngine eng(w, BookingConfig{});
        // Unknown market, unknown movie, unknown screen, screen/market mismatch
        const Screening bad_mkt = make_screening(1ULL, 1U, 1U, 99U, 0LL, 1000LL, 1150LL, 50U, 1000LL);
        const Screening bad_mov = make_screening(2ULL, 99U, 1U, 1U, 0LL, 1000LL, 1150LL, 50U, 1000LL);
        const Screening bad_scr = make_screening(3ULL, 1U, 99U, 1U, 0LL, 1000LL, 1150LL, 50U, 1000LL);
        const Screening mismatch = make_screening(4ULL, 1U, 3U, 1U, 0LL, 1000LL, 1150LL, 50U, 1000LL);
        return !eng.try_add_screening(bad_mkt) &&
               !eng.try_add_screening(bad_mov) &&
               !eng.try_add_screening(bad_scr) &&
               !eng.try_add_screening(mismatch) &&
               eng.state().screenings.empty();
    }

    bool test_bk_003()
    {
        const World w = build_small_oracle_world();
        BookingEngine eng(w, BookingConfig{});
        const Screening zero_cap = make_screening(1ULL, 1U, 1U, 1U, 0LL, 1000LL, 1150LL, 0U, 1000LL);
        const Screening over_cap = make_screening(2ULL, 1U, 1U, 1U, 0LL, 1000LL, 1150LL, 101U, 1000LL);
        const Screening zero_price = make_screening(3ULL, 1U, 1U, 1U, 0LL, 1000LL, 1150LL, 50U, 0LL);
        const Screening neg_price = make_screening(4ULL, 1U, 1U, 1U, 0LL, 1000LL, 1150LL, 50U, -100LL);
        const Screening bad_win = make_screening(5ULL, 1U, 1U, 1U, 1200LL, 1000LL, 1150LL, 50U, 1000LL);
        const Screening bad_end = make_screening(6ULL, 1U, 1U, 1U, 0LL, 1000LL, 1000LL, 50U, 1000LL);
        Screening bad_soldout = make_screening(7ULL, 1U, 1U, 1U, 0LL, 1000LL, 1150LL, 50U, 1000LL);
        bad_soldout.status = ScreeningStatus::SoldOut;
        return !eng.try_add_screening(zero_cap) &&
               !eng.try_add_screening(over_cap) &&
               !eng.try_add_screening(zero_price) &&
               !eng.try_add_screening(neg_price) &&
               !eng.try_add_screening(bad_win) &&
               !eng.try_add_screening(bad_end) &&
               !eng.try_add_screening(bad_soldout) &&
               eng.state().screenings.empty();
    }

    bool test_bk_004()
    {
        const World w = build_small_oracle_world();
        BookingEngine eng(w, BookingConfig{});
        const Screening first = make_screening(1ULL, 1U, 1U, 1U, 0LL, 1000LL, 1150LL, 100U, 2000LL);
        const Screening overlap_mid = make_screening(2ULL, 1U, 1U, 1U, 0LL, 1100LL, 1250LL, 100U, 2000LL);
        const Screening overlap_wrap = make_screening(3ULL, 1U, 1U, 1U, 0LL, 900LL, 1200LL, 100U, 2000LL);
        const Screening adjacent_next = make_screening(4ULL, 1U, 1U, 1U, 0LL, 1150LL, 1300LL, 100U, 2000LL);
        const Screening same_time_other_screen = make_screening(5ULL, 1U, 2U, 1U, 0LL, 1000LL, 1150LL, 400U, 2000LL);
        return eng.try_add_screening(first) &&
               !eng.try_add_screening(overlap_mid) &&
               !eng.try_add_screening(overlap_wrap) &&
               eng.try_add_screening(adjacent_next) &&
               eng.try_add_screening(same_time_other_screen) &&
               eng.state().screenings.size() == 3U;
    }

    bool test_bk_005()
    {
        const World w = build_small_oracle_world();
        BookingEngine eng(w, BookingConfig{});
        if (!eng.try_add_screening(make_screening(1ULL, 1U, 1U, 1U, 100LL, 1000LL, 1150LL, 50U, 1500LL)))
        {
            return false;
        }
        const auto res = eng.process_request(BookingRequest{1ULL, 1ULL, 500LL, 1U});
        return res.accepted &&
               res.status == BookingStatusCode::Accepted &&
               res.accepted_quantity == 1U &&
               res.gross_amount_minor == 1500LL &&
               eng.state().screenings[0].tickets_sold == 1U &&
               eng.state().screenings[0].gross_booked_minor == 1500LL &&
               eng.validate_invariants();
    }

    bool test_bk_006()
    {
        const World w = build_small_oracle_world();
        BookingEngine eng(w, BookingConfig{});
        if (!eng.try_add_screening(make_screening(1ULL, 1U, 1U, 1U, 100LL, 1000LL, 1150LL, 50U, 1750LL)))
        {
            return false;
        }
        const auto res = eng.process_request(BookingRequest{10ULL, 1ULL, 500LL, 4U});
        return res.accepted &&
               res.accepted_quantity == 4U &&
               res.gross_amount_minor == 7000LL &&
               eng.state().totals.tickets_accepted == 4ULL &&
               eng.state().totals.gross_booked_minor == 7000LL &&
               eng.validate_invariants();
    }

    bool test_bk_007()
    {
        const World w = build_small_oracle_world();
        BookingEngine eng(w, BookingConfig{});
        if (!eng.try_add_screening(make_screening(1ULL, 1U, 1U, 1U, 0LL, 1000LL, 1150LL, 10U, 1200LL)))
        {
            return false;
        }
        const auto r1 = eng.process_request(BookingRequest{1ULL, 1ULL, 500LL, 6U});
        const auto r2 = eng.process_request(BookingRequest{2ULL, 1ULL, 505LL, 4U});
        return r1.accepted && r2.accepted &&
               eng.state().screenings[0].tickets_sold == 10U &&
               eng.state().screenings[0].remaining_capacity() == 0U &&
               eng.state().screenings[0].status == ScreeningStatus::SoldOut &&
               eng.state().totals.sold_out_screenings == 1ULL &&
               eng.state().totals.gross_booked_minor == 12000LL &&
               eng.validate_invariants();
    }

    bool test_bk_008()
    {
        const World w = build_small_oracle_world();
        BookingEngine eng(w, BookingConfig{});
        if (!eng.try_add_screening(make_screening(1ULL, 1U, 1U, 1U, 0LL, 1000LL, 1150LL, 8U, 1000LL)))
        {
            return false;
        }
        if (!eng.process_request(BookingRequest{1ULL, 1ULL, 500LL, 5U}).accepted) return false;
        const auto over = eng.process_request(BookingRequest{2ULL, 1ULL, 505LL, 4U}); // remaining=3 < 4
        return !over.accepted &&
               over.status == BookingStatusCode::InsufficientCapacity &&
               over.accepted_quantity == 0U &&
               over.gross_amount_minor == 0LL &&
               eng.state().screenings[0].tickets_sold == 5U && // no partial fulfillment
               eng.state().totals.gross_booked_minor == 5000LL &&
               eng.state().totals.rejected_insufficient_capacity == 1ULL &&
               eng.validate_invariants();
    }

    bool test_bk_009()
    {
        const World w = build_small_oracle_world();
        BookingEngine eng(w, BookingConfig{});
        if (!eng.try_add_screening(make_screening(1ULL, 1U, 1U, 1U, 0LL, 1000LL, 1150LL, 4U, 1000LL)))
        {
            return false;
        }
        if (!eng.process_request(BookingRequest{1ULL, 1ULL, 500LL, 4U}).accepted) return false;
        const auto r = eng.process_request(BookingRequest{2ULL, 1ULL, 510LL, 1U});
        return !r.accepted &&
               r.status == BookingStatusCode::InsufficientCapacity &&
               eng.state().screenings[0].status == ScreeningStatus::SoldOut &&
               eng.state().screenings[0].tickets_sold == 4U &&
               eng.validate_invariants();
    }

    bool test_bk_010()
    {
        const World w = build_small_oracle_world();
        BookingEngine eng(w, BookingConfig{});
        if (!eng.try_add_screening(make_screening(1ULL, 1U, 1U, 1U, 0LL, 1000LL, 1150LL, 50U, 1000LL)))
        {
            return false;
        }
        const auto zero_q = eng.process_request(BookingRequest{1ULL, 1ULL, 500LL, 0U});
        const auto huge_q = eng.process_request(BookingRequest{2ULL, 1ULL, 500LL, 7U});
        return !zero_q.accepted && zero_q.status == BookingStatusCode::InvalidQuantity &&
               !huge_q.accepted && huge_q.status == BookingStatusCode::InvalidQuantity &&
               eng.state().totals.rejected_invalid_quantity == 2ULL &&
               eng.state().totals.accepted_bookings == 0ULL;
    }

    bool test_bk_011()
    {
        const World w = build_small_oracle_world();
        BookingEngine eng(w, BookingConfig{});
        if (!eng.try_add_screening(make_screening(1ULL, 1U, 1U, 1U, 0LL, 1000LL, 1150LL, 50U, 1000LL)))
        {
            return false;
        }
        const auto unk = eng.process_request(BookingRequest{1ULL, 999999ULL, 500LL, 2U});
        return !unk.accepted &&
               unk.status == BookingStatusCode::InvalidScreening &&
               eng.state().totals.rejected_invalid_screening == 1ULL &&
               eng.state().totals.tickets_accepted == 0ULL;
    }

    bool test_bk_012()
    {
        const World w = build_small_oracle_world();
        BookingEngine eng(w, BookingConfig{});
        if (!eng.try_add_screening(make_screening(1ULL, 1U, 1U, 1U, 500LL, 1000LL, 1150LL, 50U, 1000LL)))
        {
            return false;
        }
        const auto too_early = eng.process_request(BookingRequest{1ULL, 1ULL, 499LL, 2U});
        const auto exact_open = eng.process_request(BookingRequest{2ULL, 1ULL, 500LL, 2U});
        return !too_early.accepted &&
               too_early.status == BookingStatusCode::BookingNotOpen &&
               exact_open.accepted &&
               exact_open.accepted_quantity == 2U &&
               eng.state().totals.rejected_booking_not_open == 1ULL &&
               eng.validate_invariants();
    }

    bool test_bk_013()
    {
        const World w = build_small_oracle_world();
        BookingConfig cfg;
        cfg.epoch_release_offset_days = 7LL;
        BookingEngine eng(w, cfg);
        const std::int64_t show_start = 7LL * 1440LL + 540LL; // day 7, 09:00 = 10,620
        const std::int64_t open_min = show_start - 7LL * 1440LL; // day 0, 09:00 = 540
        if (!eng.try_add_screening(make_screening(1ULL, 1U, 1U, 1U, open_min, show_start, show_start + 150LL, 100U, 2000LL)))
        {
            return false;
        }
        const auto adv = eng.process_request(BookingRequest{1ULL, 1ULL, open_min + 60LL, 3U});
        const auto sum = compute_advance_bookings_for_movie(eng.state(), 1U);
        return adv.accepted &&
               sum.advance_tickets_booked == 3ULL &&
               sum.advance_gross_booked_minor == 6000LL &&
               eng.validate_invariants();
    }

    bool test_bk_014()
    {
        const World w = build_small_oracle_world();
        BookingEngine eng(w, BookingConfig{});
        if (!eng.try_add_screening(make_screening(1ULL, 1U, 1U, 1U, 100LL, 1000LL, 1150LL, 50U, 1000LL)))
        {
            return false;
        }
        const auto just_before = eng.process_request(BookingRequest{1ULL, 1ULL, 999LL, 2U});
        const auto at_start = eng.process_request(BookingRequest{2ULL, 1ULL, 1000LL, 2U});
        const auto after_start = eng.process_request(BookingRequest{3ULL, 1ULL, 1050LL, 2U});
        return just_before.accepted &&
               !at_start.accepted && at_start.status == BookingStatusCode::BookingClosed &&
               !after_start.accepted && after_start.status == BookingStatusCode::BookingClosed &&
               eng.state().screenings[0].tickets_sold == 2U &&
               eng.state().totals.rejected_booking_closed == 2ULL &&
               eng.validate_invariants();
    }

    bool test_bk_015()
    {
        const World w = build_small_oracle_world();
        BookingEngine eng(w, BookingConfig{});
        const std::int64_t huge_price = (std::numeric_limits<std::int64_t>::max() / 2LL) + 100LL;
        if (!eng.try_add_screening(make_screening(1ULL, 1U, 1U, 1U, 0LL, 1000LL, 1150LL, 100U, huge_price)))
        {
            return false;
        }
        const auto r_mul = eng.process_request(BookingRequest{1ULL, 1ULL, 500LL, 2U}); // 2 * huge_price overflows
        const auto r_ok = eng.process_request(BookingRequest{2ULL, 1ULL, 500LL, 1U});  // 1 * huge_price succeeds
        const auto r_add = eng.process_request(BookingRequest{3ULL, 1ULL, 510LL, 1U}); // gross + huge_price overflows
        return !r_mul.accepted && r_mul.status == BookingStatusCode::ArithmeticOverflow &&
               r_ok.accepted && r_ok.gross_amount_minor == huge_price &&
               !r_add.accepted && r_add.status == BookingStatusCode::ArithmeticOverflow &&
               eng.state().totals.rejected_arithmetic_overflow == 2ULL &&
               eng.state().totals.tickets_accepted == 1ULL &&
               eng.validate_invariants();
    }

    bool test_bk_016()
    {
        const World w = build_small_oracle_world();
        BookingEngine eng(w, BookingConfig{});
        if (!eng.try_add_screening(make_screening(1ULL, 1U, 1U, 1U, 0LL, 1000LL, 1150LL, 50U, 1000LL)))
        {
            return false;
        }
        const auto r1 = eng.process_request(BookingRequest{42ULL, 1ULL, 500LL, 3U});
        const auto r2 = eng.process_request(BookingRequest{42ULL, 1ULL, 505LL, 3U});
        return r1.accepted && !r2.accepted &&
               r2.status == BookingStatusCode::DuplicateOperation &&
               eng.state().screenings[0].tickets_sold == 3U &&
               eng.state().totals.accepted_bookings == 1ULL &&
               eng.state().totals.gross_booked_minor == 3000LL &&
               eng.state().totals.rejected_duplicate == 1ULL &&
               eng.validate_invariants();
    }

    bool test_bk_017()
    {
        const World w = build_small_oracle_world();
        BookingEngine eng(w, BookingConfig{});
        if (!eng.try_add_screening(make_screening(1ULL, 1U, 1U, 1U, 100LL, 1000LL, 1150LL, 6U, 1500LL)))
        {
            return false;
        }
        if (!eng.process_request(BookingRequest{1ULL, 1ULL, 500LL, 4U}).accepted) return false;

        const auto sold_before = eng.state().screenings[0].tickets_sold;
        const auto gross_before = eng.state().totals.gross_booked_minor;
        const auto accepted_before = eng.state().totals.accepted_bookings;

        // Fire all rejection types sequentially.
        (void)eng.process_request(BookingRequest{1ULL, 1ULL, 500LL, 1U});    // duplicate
        (void)eng.process_request(BookingRequest{2ULL, 999ULL, 500LL, 1U});  // unknown screening
        (void)eng.process_request(BookingRequest{3ULL, 1ULL, 500LL, 0U});    // invalid qty
        (void)eng.process_request(BookingRequest{4ULL, 1ULL, 50LL, 1U});     // before open
        (void)eng.process_request(BookingRequest{5ULL, 1ULL, 1000LL, 1U});   // at start
        (void)eng.process_request(BookingRequest{6ULL, 1ULL, 510LL, 5U});    // over capacity

        return eng.state().screenings[0].tickets_sold == sold_before &&
               eng.state().totals.gross_booked_minor == gross_before &&
               eng.state().totals.accepted_bookings == accepted_before &&
               eng.state().totals.tickets_accepted == 4ULL &&
               eng.state().totals.rejected_requests == 6ULL &&
               eng.validate_invariants();
    }

    bool test_bk_018()
    {
        const World w = build_small_oracle_world();
        BookingEngine eng(w, BookingConfig{});
        if (!eng.try_add_screening(make_screening(1ULL, 1U, 1U, 1U, 0LL, 1000LL, 1150LL, 80U, 1000LL)))
        {
            return false;
        }
        if (!eng.process_request(BookingRequest{1ULL, 1ULL, 500LL, 6U}).accepted ||
            !eng.process_request(BookingRequest{2ULL, 1ULL, 505LL, 4U}).accepted)
        {
            return false;
        }
        const auto aggs = compute_screening_aggregates(eng.state());
        return aggs.size() == 1U &&
               aggs[0].tickets_sold == 10ULL &&
               aggs[0].total_capacity == 80ULL &&
               aggs[0].available_seats == 70ULL &&
               std::abs(aggs[0].occupancy_ratio - 0.125) < 1e-12;
    }

    bool test_bk_019()
    {
        // Manual capacity-weighted oracle:
        // Screen 1 (Market 1, cap=100, sold=100 -> 100%)
        // Screen 2 (Market 1, cap=400, sold=100 -> 25%)
        // Combined Movie 1 & Market 1: total sold=200 / total cap=500 = 0.40 (NOT unweighted avg 0.625!)
        const World w = build_small_oracle_world();
        BookingConfig cfg;
        cfg.max_tickets_per_request = 100U;
        BookingEngine eng(w, cfg);
        if (!eng.try_add_screening(make_screening(1ULL, 1U, 1U, 1U, 0LL, 1000LL, 1150LL, 100U, 1000LL)) ||
            !eng.try_add_screening(make_screening(2ULL, 1U, 2U, 1U, 0LL, 1000LL, 1150LL, 400U, 1000LL)))
        {
            return false;
        }
        if (!eng.process_request(BookingRequest{1ULL, 1ULL, 500LL, 100U}).accepted ||
            !eng.process_request(BookingRequest{2ULL, 2ULL, 500LL, 100U}).accepted)
        {
            return false;
        }
        const auto mv_aggs = compute_movie_aggregates(eng.state());
        const auto mk_aggs = compute_market_aggregates(eng.state());
        return mv_aggs.size() == 1U &&
               mk_aggs.size() == 1U &&
               mv_aggs[0].tickets_sold == 200ULL &&
               mv_aggs[0].total_capacity == 500ULL &&
               std::abs(mv_aggs[0].occupancy_ratio - 0.40) < 1e-12 &&
               std::abs(mk_aggs[0].occupancy_ratio - 0.40) < 1e-12;
    }

    bool test_bk_020()
    {
        const World w = build_small_oracle_world();
        BookingEngine eng(w, BookingConfig{});
        if (!eng.try_add_screening(make_screening(1ULL, 1U, 1U, 1U, 0LL, 1000LL, 1150LL, 100U, 1000LL)))
        {
            return false;
        }
        // Hour 0 = [0, 60), Hour 1 = [60, 120)
        if (!eng.process_request(BookingRequest{1ULL, 1ULL, 0LL, 2U}).accepted ||
            !eng.process_request(BookingRequest{2ULL, 1ULL, 59LL, 3U}).accepted ||
            !eng.process_request(BookingRequest{3ULL, 1ULL, 60LL, 4U}).accepted)
        {
            return false;
        }
        BucketAccumulator h0{}, h1{};
        return try_get_hour_aggregate(eng.state(), 0LL, h0) &&
               try_get_hour_aggregate(eng.state(), 1LL, h1) &&
               h0.accepted_bookings == 2ULL && h0.tickets_accepted == 5ULL && h0.gross_booked_minor == 5000LL &&
               h1.accepted_bookings == 1ULL && h1.tickets_accepted == 4ULL && h1.gross_booked_minor == 4000LL;
    }

    bool test_bk_021()
    {
        const World w = build_small_oracle_world();
        BookingEngine eng(w, BookingConfig{});
        if (!eng.try_add_screening(make_screening(1ULL, 1U, 1U, 1U, 0LL, 3000LL, 3150LL, 100U, 2000LL)))
        {
            return false;
        }
        // Day 0 = [0, 1440), Day 1 = [1440, 2880)
        if (!eng.process_request(BookingRequest{1ULL, 1ULL, 1439LL, 3U}).accepted ||
            !eng.process_request(BookingRequest{2ULL, 1ULL, 1440LL, 5U}).accepted ||
            eng.process_request(BookingRequest{3ULL, 1ULL, 3000LL, 2U}).accepted) // rejected at start
        {
            return false;
        }
        BucketAccumulator d0{}, d1{}, d2{};
        return try_get_day_aggregate(eng.state(), 0LL, d0) &&
               try_get_day_aggregate(eng.state(), 1LL, d1) &&
               try_get_day_aggregate(eng.state(), 2LL, d2) &&
               d0.tickets_accepted == 3ULL && d0.gross_booked_minor == 6000LL &&
               d1.tickets_accepted == 5ULL && d1.gross_booked_minor == 10000LL &&
               d2.tickets_accepted == 0ULL && d2.rejected_requests == 1ULL &&
               eng.validate_invariants();
    }

    bool test_bk_022()
    {
        const World w = build_small_oracle_world();
        BookingConfig cfg;
        cfg.retain_booking_records = true;
        BookingEngine eng(w, cfg);
        if (!eng.try_add_screening(make_screening(1ULL, 1U, 1U, 1U, 0LL, 2000LL, 2150LL, 50U, 1200LL)) ||
            !eng.try_add_screening(make_screening(2ULL, 2U, 3U, 2U, 0LL, 2000LL, 2150LL, 100U, 2500LL)))
        {
            return false;
        }
        (void)eng.process_request(BookingRequest{1ULL, 1ULL, 100LL, 5U});  // 6,000
        (void)eng.process_request(BookingRequest{2ULL, 2ULL, 150LL, 4U});  // 10,000
        (void)eng.process_request(BookingRequest{3ULL, 1ULL, 200LL, 2U});  // 2,400
        (void)eng.process_request(BookingRequest{4ULL, 1ULL, 2500LL, 2U}); // rejected closed

        std::int64_t record_sum = 0LL;
        for (const auto& rec : eng.state().retained_bookings) record_sum += rec.gross_amount_minor;

        std::int64_t market_sum = 0LL;
        for (const auto& ma : compute_market_aggregates(eng.state())) market_sum += ma.gross_booked_minor;

        std::int64_t movie_sum = 0LL;
        for (const auto& mv : compute_movie_aggregates(eng.state())) movie_sum += mv.gross_booked_minor;

        return eng.state().totals.gross_booked_minor == 18400LL &&
               record_sum == 18400LL &&
               market_sum == 18400LL &&
               movie_sum == 18400LL &&
               eng.validate_invariants();
    }

    bool test_bk_023()
    {
        const auto gen = greenlight::application::world::generate_world(WorldConfig::mvp(), 2026U);
        if (!gen.ok) return false;

        BookingConfig cfg;
        const auto sched = generate_screening_schedule(
            gen.world, cfg, ScheduleFixtureSpec{100U, 1U, 2026U, false});
        const auto reqs = generate_booking_requests(
            gen.world, sched.screenings, cfg, DemandFixtureSpec{2000U, 2026U, DemandIntensity::Normal, false, 1LL, 0U});

        BookingEngine e1(gen.world, cfg), e2(gen.world, cfg);
        if (!e1.try_add_screenings(sched.screenings) || !e2.try_add_screenings(sched.screenings))
        {
            return false;
        }
        (void)e1.process_batch(reqs);
        (void)e2.process_batch(reqs);

        return compute_booking_fingerprint(e1) == compute_booking_fingerprint(e2) &&
               e1.state().totals.gross_booked_minor == e2.state().totals.gross_booked_minor &&
               e1.validate_invariants();
    }

    bool test_bk_024()
    {
        const auto gen = greenlight::application::world::generate_world(WorldConfig::mvp(), 2026U);
        if (!gen.ok) return false;

        BookingConfig cfg;
        const auto sched = generate_screening_schedule(
            gen.world, cfg, ScheduleFixtureSpec{100U, 1U, 2026U, false});
        const auto reqs_a = generate_booking_requests(
            gen.world, sched.screenings, cfg, DemandFixtureSpec{2000U, 2026U, DemandIntensity::Normal, false, 1LL, 0U});
        const auto reqs_b = generate_booking_requests(
            gen.world, sched.screenings, cfg, DemandFixtureSpec{2000U, 2027U, DemandIntensity::Normal, false, 1LL, 0U});

        BookingEngine e1(gen.world, cfg), e2(gen.world, cfg);
        if (!e1.try_add_screenings(sched.screenings) || !e2.try_add_screenings(sched.screenings))
        {
            return false;
        }
        (void)e1.process_batch(reqs_a);
        (void)e2.process_batch(reqs_b);

        return compute_booking_fingerprint(e1) != compute_booking_fingerprint(e2) &&
               e1.validate_invariants() && e2.validate_invariants();
    }

    bool test_bk_025()
    {
        const auto gen = greenlight::application::world::generate_world(WorldConfig::mvp(), 2026U);
        if (!gen.ok) return false;

        BookingConfig cfg;
        const auto sched = generate_screening_schedule(
            gen.world, cfg, ScheduleFixtureSpec{100U, 1U, 2026U, false});
        const auto reqs = generate_booking_requests(
            gen.world, sched.screenings, cfg, DemandFixtureSpec{2000U, 2026U, DemandIntensity::Normal, false, 1LL, 0U});

        BookingEngine e_single(gen.world, cfg), e_batch(gen.world, cfg);
        if (!e_single.try_add_screenings(sched.screenings) || !e_batch.try_add_screenings(sched.screenings))
        {
            return false;
        }
        for (const auto& r : reqs) (void)e_single.process_request(r);
        (void)e_batch.process_batch(reqs);

        // Explicit out-of-order request determinism on non-exhausted screenings:
        const World ow = build_small_oracle_world();
        BookingEngine o1(ow, cfg), o2(ow, cfg);
        const Screening sa = make_screening(101ULL, 1U, 1U, 1U, 100LL, 2000LL, 2150LL, 50U, 1200LL);
        const Screening sb = make_screening(102ULL, 1U, 2U, 1U, 100LL, 2000LL, 2150LL, 50U, 1200LL);
        if (!o1.try_add_screenings({sa, sb}) || !o2.try_add_screenings({sa, sb})) return false;
        const BookingRequest r_early{1ULL, 101ULL, 300LL, 2U};
        const BookingRequest r_mid{2ULL, 102ULL, 500LL, 3U};
        const BookingRequest r_late{3ULL, 101ULL, 900LL, 1U};
        (void)o1.process_batch({r_early, r_mid, r_late});
        (void)o2.process_batch({r_late, r_early, r_mid});
        const bool out_of_order_ok =
            compute_booking_fingerprint(o1) == compute_booking_fingerprint(o2) &&
            o1.state().latest_processed_minute == 900LL &&
            o2.state().latest_processed_minute == 900LL;

        return out_of_order_ok &&
               compute_booking_fingerprint(e_single) == compute_booking_fingerprint(e_batch) &&
               e_single.state().totals.gross_booked_minor == e_batch.state().totals.gross_booked_minor;
    }

    bool test_bk_026()
    {
        const std::filesystem::path db_path = g_test_dir / "bk026_atomic.db";
        clean_db(db_path);

        const World w = build_small_oracle_world();
        const Screening s = make_screening(1ULL, 1U, 1U, 1U, 0LL, 2000LL, 2150LL, 20U, 1500LL);
        {
            SqliteConnection conn;
            if (!conn.open(db_path.string()) ||
                !apply_sqlite_configuration(conn, SqliteDatabaseConfig::wal_full(5000, 1000)) ||
                !create_booking_benchmark_schema(conn) ||
                !seed_screenings(conn, {s}))
            {
                return false;
            }

            // 1. Valid commit
            const auto ok_res = execute_atomic_booking_transaction(
                conn, BookingRequest{1ULL, 1ULL, 500LL, 4U}, 1U, 6U);
            // 2. Failure after capacity update before order insert -> RAII rollback
            const auto f1 = execute_atomic_booking_transaction(
                conn, BookingRequest{2ULL, 1ULL, 505LL, 3U}, 1U, 6U,
                BookingTxFailurePoint::AfterCapacityUpdateBeforeOrderInsert);
            // 3. Failure before commit -> RAII rollback
            const auto f2 = execute_atomic_booking_transaction(
                conn, BookingRequest{3ULL, 1ULL, 510LL, 3U}, 1U, 6U,
                BookingTxFailurePoint::BeforeCommit);
            // 4. Explicit rollback
            const auto f3 = execute_atomic_booking_transaction(
                conn, BookingRequest{4ULL, 1ULL, 515LL, 3U}, 1U, 6U,
                BookingTxFailurePoint::None, true);

            if (!ok_res.accepted || f1.accepted || f2.accepted || f3.accepted) return false;
            conn.close();
        }

        SqliteConnection reopen;
        PersistedBookingTotals tot;
        const bool ok = reopen.open(db_path.string(), false) &&
                        apply_sqlite_configuration(reopen, SqliteDatabaseConfig::wal_full(5000, 1000)) &&
                        inspect_booking_db_totals(reopen, tot) &&
                        tot.integrity_ok && tot.foreign_keys_ok &&
                        tot.order_count == 1ULL &&
                        tot.total_tickets_sold == 4ULL &&
                        tot.total_gross_booked_minor == 6000LL;
        reopen.close();
        clean_db(db_path);
        return ok;
    }

    bool test_bk_027()
    {
        const std::filesystem::path db_path = g_test_dir / "bk027_conflicts.db";
        clean_db(db_path);

        const Screening s = make_screening(1ULL, 1U, 1U, 1U, 100LL, 2000LL, 2150LL, 6U, 2000LL);
        SqliteConnection conn;
        if (!conn.open(db_path.string()) ||
            !apply_sqlite_configuration(conn, SqliteDatabaseConfig::wal_full(5000, 1000)) ||
            !create_booking_benchmark_schema(conn) ||
            !seed_screenings(conn, {s}))
        {
            return false;
        }

        const auto r_ok = execute_atomic_booking_transaction(
            conn, BookingRequest{100ULL, 1ULL, 500LL, 4U}, 1U, 6U);
        const auto r_dup = execute_atomic_booking_transaction(
            conn, BookingRequest{100ULL, 1ULL, 505LL, 2U}, 1U, 6U);
        const auto r_cap = execute_atomic_booking_transaction(
            conn, BookingRequest{101ULL, 1ULL, 510LL, 3U}, 1U, 6U); // remaining = 2
        const auto r_early = execute_atomic_booking_transaction(
            conn, BookingRequest{102ULL, 1ULL, 99LL, 1U}, 1U, 6U);
        const auto r_late = execute_atomic_booking_transaction(
            conn, BookingRequest{103ULL, 1ULL, 2000LL, 1U}, 1U, 6U);

        PersistedBookingTotals tot;
        const bool ok = r_ok.accepted &&
                        !r_dup.accepted && r_dup.status == BookingStatusCode::DuplicateOperation &&
                        !r_cap.accepted && r_cap.status == BookingStatusCode::InsufficientCapacity &&
                        !r_early.accepted && r_early.status == BookingStatusCode::BookingNotOpen &&
                        !r_late.accepted && r_late.status == BookingStatusCode::BookingClosed &&
                        inspect_booking_db_totals(conn, tot) &&
                        tot.integrity_ok && tot.foreign_keys_ok &&
                        tot.order_count == 1ULL &&
                        tot.total_tickets_sold == 4ULL &&
                        tot.total_gross_booked_minor == 8000LL;
        conn.close();
        clean_db(db_path);
        return ok;
    }

    bool test_bk_028()
    {
        const std::filesystem::path db_path = g_test_dir / "bk028_parity.db";
        clean_db(db_path);

        const auto gen = greenlight::application::world::generate_world(WorldConfig::mvp(), 2026U);
        if (!gen.ok) return false;

        BookingConfig cfg;
        const auto sched = generate_screening_schedule(
            gen.world, cfg, ScheduleFixtureSpec{50U, 1U, 2026U, false});
        auto reqs = generate_booking_requests(
            gen.world, sched.screenings, cfg, DemandFixtureSpec{250U, 2026U, DemandIntensity::Saturation, false, 1LL, 12U});
        // Add explicit duplicate & boundary closed requests to test DB/memory parity on rejections too.
        if (!reqs.empty())
        {
            auto dup = reqs.front();
            reqs.push_back(dup);
            reqs.push_back(BookingRequest{999999ULL, sched.screenings[0].id, sched.screenings[0].start_minute, 2U});
        }

        BookingEngine mem_eng(gen.world, cfg);
        if (!mem_eng.try_add_screenings(sched.screenings)) return false;

        {
            SqliteConnection conn;
            if (!conn.open(db_path.string()) ||
                !apply_sqlite_configuration(conn, SqliteDatabaseConfig::wal_full(5000, 1000)) ||
                !create_booking_benchmark_schema(conn) ||
                !seed_screenings(conn, sched.screenings))
            {
                return false;
            }

            for (const auto& req : reqs)
            {
                const auto mem_res = mem_eng.process_request(req);
                const auto db_res = execute_atomic_booking_transaction(
                    conn, req, cfg.min_tickets_per_request, cfg.max_tickets_per_request);
                if (mem_res.accepted != db_res.accepted ||
                    mem_res.status != db_res.status ||
                    mem_res.accepted_quantity != db_res.accepted_quantity ||
                    mem_res.gross_amount_minor != db_res.gross_amount_minor)
                {
                    conn.close();
                    clean_db(db_path);
                    return false;
                }
            }
            conn.close();
        }

        SqliteConnection reopen;
        std::string err;
        const bool ok = reopen.open(db_path.string(), false) &&
                        apply_sqlite_configuration(reopen, SqliteDatabaseConfig::wal_full(5000, 1000)) &&
                        mem_eng.validate_invariants(&err) &&
                        verify_booking_db_parity(reopen, mem_eng, &err);
        reopen.close();
        clean_db(db_path);
        return ok;
    }
}

int main(int argc, char* argv[])
{
    g_test_dir = std::filesystem::temp_directory_path() / "greenlight_booking_tests";
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg(argv[i]);
        if (arg.rfind("--dir=", 0) == 0) g_test_dir = arg.substr(6);
    }

    std::error_code ec;
    std::filesystem::create_directories(g_test_dir, ec);

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)();
    };

    const TestCase tests[] = {
        {"BK-001", "Valid screening fixture", test_bk_001},
        {"BK-002", "Invalid entity reference rejection", test_bk_002},
        {"BK-003", "Invalid capacity or ticket price rejection", test_bk_003},
        {"BK-004", "Overlapping screening rejection", test_bk_004},
        {"BK-005", "Valid single-ticket booking", test_bk_005},
        {"BK-006", "Multiple-ticket booking", test_bk_006},
        {"BK-007", "Exact remaining-capacity booking", test_bk_007},
        {"BK-008", "Overbooking rejection", test_bk_008},
        {"BK-009", "Sold-out screening rejection", test_bk_009},
        {"BK-010", "Invalid request quantity", test_bk_010},
        {"BK-011", "Unknown screening rejection", test_bk_011},
        {"BK-012", "Booking before opening rejection", test_bk_012},
        {"BK-013", "Advance booking acceptance", test_bk_013},
        {"BK-014", "Booking at or after show start rejection", test_bk_014},
        {"BK-015", "Monetary overflow protection", test_bk_015},
        {"BK-016", "Duplicate operation rejection", test_bk_016},
        {"BK-017", "Rejected request preserves logical state", test_bk_017},
        {"BK-018", "Correct screening occupancy", test_bk_018},
        {"BK-019", "Capacity-weighted movie and market occupancy", test_bk_019},
        {"BK-020", "Hourly booking aggregation", test_bk_020},
        {"BK-021", "Daily booking aggregation", test_bk_021},
        {"BK-022", "Gross booked amount reconciliation", test_bk_022},
        {"BK-023", "Same-seed determinism", test_bk_023},
        {"BK-024", "Different-seed variation", test_bk_024},
        {"BK-025", "Single versus batched processing equivalence", test_bk_025},
        {"BK-026", "SQLite atomic booking and rollback", test_bk_026},
        {"BK-027", "SQLite duplicate and capacity conflict handling", test_bk_027},
        {"BK-028", "Persisted booking totals and independent reference parity", test_bk_028},
    };

    int passed = 0;
    const int total = static_cast<int>(sizeof(tests) / sizeof(tests[0]));

    std::cout << "==========================================\n";
    std::cout << " THE GREENLIGHT - BOOKING TESTS (T1.6)\n";
    std::cout << " SQLite Version: " << SqliteConnection::sqlite_version() << '\n';
    std::cout << "==========================================\n";

    for (const auto& t : tests)
    {
        const bool ok = t.fn();
        std::cout << "[" << (ok ? "PASS" : "FAIL") << "] "
                  << t.id << " - " << t.name << '\n';
        if (ok) ++passed;
    }

    std::filesystem::remove_all(g_test_dir, ec);

    std::cout << "------------------------------------------\n";
    std::cout << "Passed: " << passed << "/" << total << '\n';
    std::cout << "==========================================\n";

    return passed == total ? 0 : 1;
}
