#include "../../src/application/booking/booking_config.h"
#include "../../src/application/booking/booking_engine.h"
#include "../../src/application/box_office/box_office_aggregator.h"
#include "../../src/application/box_office/box_office_config.h"
#include "../../src/application/box_office/box_office_engine.h"
#include "../../src/application/box_office/box_office_fingerprint.h"
#include "../../src/application/box_office/box_office_fixture.h"
#include "../../src/application/world/world_generator.h"
#include "../../src/core/calendar/simulation_clock.h"
#include "../../src/domain/box_office/box_office_types.h"
#include "../../src/persistence/benchmark/box_office/box_office_repository.h"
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
    using namespace greenlight::application::box_office;
    using namespace greenlight::domain::box_office;
    using namespace greenlight::domain::exhibition;
    using namespace greenlight::domain::world;
    using namespace greenlight::persistence::sqlite;
    using namespace greenlight::persistence::benchmark::box_office;

    std::filesystem::path g_test_dir;

    World build_small_oracle_world()
    {
        World w;
        w.markets.push_back(Market{1U, 80U});
        w.markets.push_back(Market{2U, 60U});

        w.studios.push_back(Studio{1U, 1U, 5000000LL});
        w.studios.push_back(Studio{2U, 2U, 4000000LL});

        w.actors.push_back(Actor{1U, 1U, 80U, 85U});
        w.directors.push_back(Director{1U, 1U, 75U, 70U});

        w.movies.push_back(Movie{1U, 1U, 1U, 1U, 2025U});
        w.movies.push_back(Movie{2U, 2U, 1U, 1U, 2025U});
        w.movies.push_back(Movie{3U, 1U, 1U, 1U, 2025U});

        w.screens.push_back(CinemaScreen{1U, 1U, 100U});
        w.screens.push_back(CinemaScreen{2U, 1U, 400U});
        w.screens.push_back(CinemaScreen{3U, 2U, 200U});
        return w;
    }

    FinalizedScreeningInput make_input(
        std::uint64_t id,
        std::uint32_t movie_id,
        std::uint32_t screen_id,
        std::uint32_t market_id,
        std::int64_t start_min,
        std::int64_t end_min,
        std::uint32_t cap,
        std::uint32_t sold,
        std::int64_t price,
        CurrencyCode cur = CurrencyCode::SYN_USD,
        bool finalized = true,
        std::uint64_t settlement_id_override = 0ULL
    )
    {
        FinalizedScreeningInput in;
        in.settlement_id = (settlement_id_override != 0ULL) ? settlement_id_override : id;
        in.screening_id = id;
        in.movie_id = movie_id;
        in.screen_id = screen_id;
        in.market_id = market_id;
        in.currency = cur;
        in.start_minute = start_min;
        in.end_minute = end_min;
        in.seat_capacity = cap;
        in.tickets_sold = sold;
        in.ticket_price_minor = price;
        in.gross_booked_minor = static_cast<std::int64_t>(sold) * price;
        in.booking_finalized = finalized;
        in.screening_eligible = true;
        return in;
    }

    void clean_db(const std::filesystem::path& p) noexcept
    {
        std::error_code ec;
        std::filesystem::remove(p, ec);
        std::filesystem::remove(p.string() + "-wal", ec);
        std::filesystem::remove(p.string() + "-shm", ec);
        std::filesystem::remove(p.string() + "-journal", ec);
    }

    bool test_bo_001()
    {
        const World w = build_small_oracle_world();
        BoxOfficeConfig cfg;
        cfg.retain_settlement_history = true;
        BoxOfficeEngine eng(w, cfg);
        eng.set_current_minute(11000LL);
        const auto in = make_input(1ULL, 1U, 1U, 1U, 10620LL, 10770LL, 100U, 40U, 2000LL);
        const auto r = eng.settle_screening(in);
        return eng.is_initialized() && r.recognized &&
               r.status == SettlementStatusCode::Recognized &&
               r.recognized_gross_minor == 80000LL &&
               eng.state().retained_settlements.size() == 1U &&
               eng.validate_invariants();
    }

    bool test_bo_002()
    {
        const World w = build_small_oracle_world();
        BoxOfficeEngine eng(w, BoxOfficeConfig{});
        eng.set_current_minute(12000LL);
        const auto bad_mov = make_input(1ULL, 99U, 1U, 1U, 1000LL, 1150LL, 50U, 10U, 1000LL);
        const auto bad_scr = make_input(2ULL, 1U, 99U, 1U, 1000LL, 1150LL, 50U, 10U, 1000LL);
        const auto bad_mkt = make_input(3ULL, 1U, 1U, 99U, 1000LL, 1150LL, 50U, 10U, 1000LL);
        const auto mismatch = make_input(4ULL, 1U, 3U, 1U, 1000LL, 1150LL, 50U, 10U, 1000LL);
        return eng.settle_screening(bad_mov).status == SettlementStatusCode::InvalidEntityReference &&
               eng.settle_screening(bad_scr).status == SettlementStatusCode::InvalidEntityReference &&
               eng.settle_screening(bad_mkt).status == SettlementStatusCode::InvalidEntityReference &&
               eng.settle_screening(mismatch).status == SettlementStatusCode::InvalidEntityReference &&
               eng.state().counters.recognized_screenings == 0ULL;
    }

    bool test_bo_003()
    {
        const World w = build_small_oracle_world();
        BoxOfficeEngine eng(w, BoxOfficeConfig{});
        eng.set_current_minute(12000LL);
        const auto zero_cap = make_input(1ULL, 1U, 1U, 1U, 1000LL, 1150LL, 0U, 0U, 1000LL);
        const auto over_phys = make_input(2ULL, 1U, 1U, 1U, 1000LL, 1150LL, 101U, 10U, 1000LL);
        auto over_sold = make_input(3ULL, 1U, 1U, 1U, 1000LL, 1150LL, 50U, 51U, 1000LL);
        return eng.settle_screening(zero_cap).status == SettlementStatusCode::InvalidCapacityOrTickets &&
               eng.settle_screening(over_phys).status == SettlementStatusCode::InvalidCapacityOrTickets &&
               eng.settle_screening(over_sold).status == SettlementStatusCode::InvalidCapacityOrTickets &&
               eng.state().counters.recognized_screenings == 0ULL;
    }

    bool test_bo_004()
    {
        const World w = build_small_oracle_world();
        BoxOfficeEngine eng(w, BoxOfficeConfig{});
        eng.set_current_minute(12000LL);
        const auto zero_p = make_input(1ULL, 1U, 1U, 1U, 1000LL, 1150LL, 50U, 10U, 0LL);
        const auto neg_p = make_input(2ULL, 1U, 1U, 1U, 1000LL, 1150LL, 50U, 10U, -100LL);
        auto mismatch_gross = make_input(3ULL, 1U, 1U, 1U, 1000LL, 1150LL, 50U, 10U, 1000LL);
        mismatch_gross.gross_booked_minor = 9999LL;
        auto invalid_cur = make_input(4ULL, 1U, 1U, 1U, 1000LL, 1150LL, 50U, 10U, 1000LL, CurrencyCode::Invalid);
        return eng.settle_screening(zero_p).status == SettlementStatusCode::InvalidMonetaryValue &&
               eng.settle_screening(neg_p).status == SettlementStatusCode::InvalidMonetaryValue &&
               eng.settle_screening(mismatch_gross).status == SettlementStatusCode::InvalidMonetaryValue &&
               eng.settle_screening(invalid_cur).status == SettlementStatusCode::InvalidMonetaryValue &&
               eng.state().counters.recognized_screenings == 0ULL;
    }

    bool test_bo_005()
    {
        const World w = build_small_oracle_world();
        BoxOfficeEngine eng(w, BoxOfficeConfig{});
        eng.set_current_minute(1149LL); // 1 minute before screening ends at 1150
        const auto in = make_input(1ULL, 1U, 1U, 1U, 1000LL, 1150LL, 50U, 20U, 1000LL);
        const auto r = eng.settle_screening(in);
        return !r.recognized &&
               r.status == SettlementStatusCode::ScreeningNotEnded &&
               eng.state().counters.recognized_screenings == 0ULL &&
               eng.state().currency_totals.empty();
    }

    bool test_bo_006()
    {
        const World w = build_small_oracle_world();
        BoxOfficeEngine eng(w, BoxOfficeConfig{});
        eng.set_current_minute(1150LL);
        const auto at_end = make_input(1ULL, 1U, 1U, 1U, 1000LL, 1150LL, 50U, 20U, 1000LL);
        const auto one_past = make_input(2ULL, 1U, 2U, 1U, 1001LL, 1151LL, 50U, 20U, 1000LL);
        const auto r1 = eng.settle_screening(at_end);
        const auto r2 = eng.settle_screening(one_past);
        return r1.recognized && r1.status == SettlementStatusCode::Recognized &&
               !r2.recognized && r2.status == SettlementStatusCode::ScreeningNotEnded &&
               eng.state().counters.recognized_screenings == 1ULL;
    }

    bool test_bo_007()
    {
        const World w = build_small_oracle_world();
        BookingConfig bcfg;
        BookingEngine b_eng(w, bcfg);
        const std::int64_t release_start = 7LL * 1440LL + 540LL; // day 7, 09:00 = 10,620
        const Screening adv_show{
            1ULL, 0LL, release_start, release_start + 150LL, 2500LL, 0LL,
            1U, 1U, 1U, 100U, 0U, ScreeningStatus::Scheduled
        };
        if (!b_eng.try_add_screening(adv_show)) return false;
        if (!b_eng.process_request(BookingRequest{1ULL, 1ULL, 100LL, 5U}).accepted) return false;

        // Mutable unfinalized booking or future cutoff (Day 3) must NOT recognize gross.
        BoxOfficeEngine bo(w, BoxOfficeConfig{});
        bo.set_current_minute(3LL * 1440LL);
        const auto unfinalized = make_input(1ULL, 1U, 1U, 1U, release_start, release_start + 150LL,
                                            100U, 5U, 2500LL, CurrencyCode::SYN_USD, false);
        const auto future_fin = make_settlement_input(b_eng.state().screenings[0], CurrencyCode::SYN_USD, true);
        return bo.settle_screening(unfinalized).status == SettlementStatusCode::BookingStateNotFinalized &&
               bo.settle_screening(future_fin).status == SettlementStatusCode::ScreeningNotEnded &&
               bo.state().currency_totals.empty();
    }

    bool test_bo_008()
    {
        // 3 screenings across Day 7, Day 8, Day 9, all receiving advance bookings on Day 0..7.
        const World w = build_small_oracle_world();
        BookingEngine bk(w, BookingConfig{});
        const std::int64_t d7 = 7LL * 1440LL;
        const std::int64_t d8 = 8LL * 1440LL;
        const std::int64_t d9 = 9LL * 1440LL;
        if (!bk.try_add_screening(Screening{1ULL, 0LL, d7 + 540LL, d7 + 690LL, 2000LL, 0LL, 1U, 1U, 1U, 100U, 0U, ScreeningStatus::Scheduled}) ||
            !bk.try_add_screening(Screening{2ULL, 0LL, d8 + 540LL, d8 + 690LL, 3000LL, 0LL, 1U, 2U, 1U, 100U, 0U, ScreeningStatus::Scheduled}) ||
            !bk.try_add_screening(Screening{3ULL, 0LL, d9 + 540LL, d9 + 690LL, 1000LL, 0LL, 2U, 3U, 2U, 100U, 0U, ScreeningStatus::Scheduled}))
        {
            return false;
        }
        // Advance bookings + release-day booking + post-release-day booking
        (void)bk.process_request(BookingRequest{10ULL, 1ULL, 100LL, 4U});       // 8,000 (Day 0 -> Show Day 7)
        (void)bk.process_request(BookingRequest{11ULL, 1ULL, d7 + 500LL, 6U});  // 12,000 (Day 7 -> Show Day 7)
        (void)bk.process_request(BookingRequest{12ULL, 2ULL, 200LL, 5U});       // 15,000 (Day 0 -> Show Day 8)
        (void)bk.process_request(BookingRequest{13ULL, 3ULL, d8 + 100LL, 3U});  // 3,000 (Day 8 -> Show Day 9)
        // Total booked across all 3 shows = 38,000

        std::vector<FinalizedScreeningInput> pop;
        for (const auto& s : bk.state().screenings)
        {
            pop.push_back(make_settlement_input(s));
        }

        BoxOfficeEngine bo(w, BoxOfficeConfig{});
        // Cutoff 1: Day 7 evening (show 1 ended, shows 2 & 3 future). Settle only show 1 -> recognized = 20,000, future = 18,000
        bo.set_current_minute(d7 + 700LL);
        (void)bo.settle_batch(pop);
        // Repeat attempt must not double count!
        (void)bo.settle_batch(pop);
        auto rep1 = reconcile_booked_vs_box_office(pop, bo, d7 + 700LL);
        if (rep1.size() != 1U || !rep1[0].balanced ||
            rep1[0].finalized_booked_gross_minor != 38000LL ||
            rep1[0].recognized_gross_minor != 20000LL ||
            rep1[0].eligible_unsettled_gross_minor != 0LL ||
            rep1[0].future_screening_booked_gross_minor != 18000LL)
        {
            return false;
        }

        // Cutoff 2: Day 8 end (show 2 becomes eligible unsettled BEFORE batch, then settled AFTER batch).
        auto rep_mid = reconcile_booked_vs_box_office(pop, bo, d8 + 700LL);
        if (!rep_mid[0].balanced ||
            rep_mid[0].recognized_gross_minor != 20000LL ||
            rep_mid[0].eligible_unsettled_gross_minor != 15000LL ||
            rep_mid[0].future_screening_booked_gross_minor != 3000LL)
        {
            return false;
        }

        // Cutoff 3: Day 10 -> settle twice -> total recognized equals exactly 38,000 (never 2x advance!).
        bo.set_current_minute(10LL * 1440LL);
        (void)bo.settle_batch(pop);
        (void)bo.settle_batch(pop);
        auto rep_end = reconcile_booked_vs_box_office(pop, bo, 10LL * 1440LL);
        return rep_end[0].balanced &&
               rep_end[0].finalized_booked_gross_minor == 38000LL &&
               rep_end[0].recognized_gross_minor == 38000LL &&
               rep_end[0].eligible_unsettled_gross_minor == 0LL &&
               rep_end[0].future_screening_booked_gross_minor == 0LL &&
               bo.validate_invariants();
    }

    bool test_bo_009()
    {
        const World w = build_small_oracle_world();
        BoxOfficeEngine eng(w, BoxOfficeConfig{});
        eng.set_current_minute(2000LL);
        const auto in = make_input(7ULL, 2U, 3U, 2U, 1000LL, 1150LL, 200U, 137U, 1250LL);
        const auto res = eng.settle_screening(in);
        MovieLifetimeAggregate ml{};
        return res.recognized && res.recognized_gross_minor == 171250LL &&
               eng.try_find_movie_lifetime(2U, CurrencyCode::SYN_USD, ml) &&
               ml.recognized_gross_minor == 171250LL &&
               ml.tickets_sold == 137ULL && ml.seat_capacity == 200ULL;
    }

    bool test_bo_010()
    {
        const World w = build_small_oracle_world();
        BoxOfficeEngine eng(w, BoxOfficeConfig{});
        eng.set_current_minute(2000LL);
        const auto zero_s = make_input(1ULL, 1U, 1U, 1U, 1000LL, 1150LL, 100U, 0U, 1500LL);
        const auto res = eng.settle_screening(zero_s);
        return res.recognized && res.recognized_gross_minor == 0LL &&
               eng.state().counters.recognized_screenings == 1ULL &&
               eng.state().counters.zero_ticket_screenings == 1ULL &&
               eng.state().currency_totals[0].total_capacity == 100ULL &&
               eng.state().currency_totals[0].total_tickets_sold == 0ULL &&
               eng.validate_invariants();
    }

    bool test_bo_011()
    {
        const World w = build_small_oracle_world();
        BoxOfficeEngine eng(w, BoxOfficeConfig{});
        eng.set_current_minute(2000LL);
        const auto in = make_input(10ULL, 1U, 1U, 1U, 1000LL, 1150LL, 100U, 25U, 1000LL);
        const auto r1 = eng.settle_screening(in);
        const auto r2 = eng.settle_screening(in);
        return r1.recognized && !r2.recognized &&
               r2.status == SettlementStatusCode::DuplicateIdentical &&
               eng.state().counters.recognized_screenings == 1ULL &&
               eng.state().counters.rejected_duplicate_identical == 1ULL &&
               eng.state().currency_totals[0].recognized_gross_minor == 25000LL &&
               eng.validate_invariants();
    }

    bool test_bo_012()
    {
        const World w = build_small_oracle_world();
        BoxOfficeEngine eng(w, BoxOfficeConfig{});
        eng.set_current_minute(2000LL);
        const auto base = make_input(10ULL, 1U, 1U, 1U, 1000LL, 1150LL, 100U, 25U, 1000LL);
        if (!eng.settle_screening(base).recognized) return false;

        // Conflict 1: same screening_id + settlement_id, changed tickets sold
        const auto mod_tkt = make_input(10ULL, 1U, 1U, 1U, 1000LL, 1150LL, 100U, 30U, 1000LL);
        // Conflict 2: same screening_id, different settlement_id
        const auto diff_sid = make_input(10ULL, 1U, 1U, 1U, 1000LL, 1150LL, 100U, 25U, 1000LL, CurrencyCode::SYN_USD, true, 99ULL);
        // Conflict 3: different screening_id, same settlement_id
        const auto same_st = make_input(11ULL, 1U, 2U, 1U, 1000LL, 1150LL, 100U, 25U, 1000LL, CurrencyCode::SYN_USD, true, 10ULL);

        const bool before_rollover_ok =
            eng.settle_screening(mod_tkt).status == SettlementStatusCode::DuplicateConflict &&
            eng.settle_screening(diff_sid).status == SettlementStatusCode::DuplicateConflict &&
            eng.settle_screening(same_st).status == SettlementStatusCode::DuplicateConflict &&
            eng.state().counters.rejected_duplicate_conflict == 3ULL;

        // Retire finalized window up to 1200 (after sealing base show [1000, 1150)) and attempt replays:
        const std::size_t retired = eng.clear_retained_guards_for_window_rollover(1200LL);
        const auto replay_ident = eng.settle_screening(base);
        const auto replay_conf = eng.settle_screening(mod_tkt);
        const auto replay_alt_id = eng.settle_screening(make_input(10ULL, 1U, 1U, 1U, 1000LL, 1150LL, 100U, 25U, 1000LL, CurrencyCode::SYN_USD, true, 777ULL));
        const auto replay_unsealed_new = eng.settle_screening(make_input(20ULL, 1U, 2U, 1U, 1250LL, 1400LL, 100U, 10U, 1000LL));

        return before_rollover_ok &&
               retired == 1U &&
               !replay_ident.recognized && replay_ident.status == SettlementStatusCode::DuplicateConflict &&
               !replay_conf.recognized && replay_conf.status == SettlementStatusCode::DuplicateConflict &&
               !replay_alt_id.recognized && replay_alt_id.status == SettlementStatusCode::DuplicateConflict &&
               replay_unsealed_new.recognized &&
               eng.state().currency_totals[0].recognized_gross_minor == 35000LL &&
               eng.validate_invariants();
    }

    bool test_bo_013()
    {
        const World w = build_small_oracle_world();
        BoxOfficeEngine eng(w, BoxOfficeConfig{});
        eng.set_current_minute(2000LL);
        const auto ok_in = make_input(1ULL, 1U, 1U, 1U, 1000LL, 1150LL, 100U, 20U, 1000LL);
        if (!eng.settle_screening(ok_in).recognized) return false;

        const auto gross_before = eng.state().currency_totals[0].recognized_gross_minor;
        const auto tkt_before = eng.state().currency_totals[0].total_tickets_sold;

        (void)eng.settle_screening(make_input(1ULL, 1U, 1U, 1U, 1000LL, 1150LL, 100U, 20U, 1000LL));
        (void)eng.settle_screening(make_input(2ULL, 99U, 1U, 1U, 1000LL, 1150LL, 100U, 10U, 1000LL));
        (void)eng.settle_screening(make_input(3ULL, 1U, 1U, 1U, 2000LL, 2150LL, 100U, 10U, 1000LL)); // future
        (void)eng.settle_screening(make_input(4ULL, 1U, 1U, 1U, 1000LL, 1150LL, 100U, 10U, 0LL));

        return eng.state().currency_totals[0].recognized_gross_minor == gross_before &&
               eng.state().currency_totals[0].total_tickets_sold == tkt_before &&
               eng.state().counters.recognized_screenings == 1ULL &&
               eng.validate_invariants();
    }

    bool test_bo_014()
    {
        const World w = build_small_oracle_world();
        BoxOfficeEngine eng(w, BoxOfficeConfig{});
        eng.set_current_minute(2000LL);
        const std::int64_t huge_p = (std::numeric_limits<std::int64_t>::max() / 2LL) + 500LL;
        FinalizedScreeningInput ov;
        ov.settlement_id = 1ULL;
        ov.screening_id = 1ULL;
        ov.movie_id = 1U;
        ov.screen_id = 1U;
        ov.market_id = 1U;
        ov.start_minute = 1000LL;
        ov.end_minute = 1150LL;
        ov.seat_capacity = 50U;
        ov.tickets_sold = 2U;
        ov.ticket_price_minor = huge_p;
        ov.gross_booked_minor = 0LL; // Even before equality check, mul_i64 must reject overflow!

        const auto res = eng.settle_screening(ov);
        return !res.recognized &&
               res.status == SettlementStatusCode::ArithmeticOverflow &&
               eng.state().counters.rejected_overflow == 1ULL &&
               eng.state().currency_totals.empty();
    }

    bool test_bo_015()
    {
        const World w = build_small_oracle_world();
        BoxOfficeEngine eng(w, BoxOfficeConfig{});
        eng.set_current_minute(2000LL);
        const std::int64_t half_max = (std::numeric_limits<std::int64_t>::max() / 2LL) + 1000LL;
        const auto s1 = make_input(1ULL, 1U, 1U, 1U, 1000LL, 1150LL, 100U, 1U, half_max);
        const auto s2 = make_input(2ULL, 2U, 2U, 1U, 1000LL, 1150LL, 100U, 1U, half_max);
        if (!eng.settle_screening(s1).recognized) return false;

        const auto ov = eng.settle_screening(s2);
        return !ov.recognized &&
               ov.status == SettlementStatusCode::ArithmeticOverflow &&
               eng.state().counters.recognized_screenings == 1ULL &&
               eng.state().currency_totals[0].recognized_gross_minor == half_max &&
               eng.state().settled_settlement_digests.size() == 1U &&
               eng.validate_invariants();
    }

    bool test_bo_016()
    {
        const World w = build_small_oracle_world();
        BoxOfficeEngine eng(w, BoxOfficeConfig{});
        const std::int64_t d7 = 7LL * 1440LL;
        const std::int64_t d8 = 8LL * 1440LL;
        eng.set_current_minute(10LL * 1440LL);
        (void)eng.settle_screening(make_input(1ULL, 1U, 1U, 1U, d7 + 600LL, d7 + 750LL, 100U, 10U, 1000LL)); // 10,000
        (void)eng.settle_screening(make_input(2ULL, 1U, 2U, 1U, d7 + 800LL, d7 + 950LL, 100U, 15U, 2000LL)); // 30,000
        (void)eng.settle_screening(make_input(3ULL, 1U, 1U, 1U, d8 + 600LL, d8 + 750LL, 100U, 5U, 1000LL));  // 5,000
        MovieDailyAggregate md7{}, md8{};
        return eng.try_find_movie_daily(1U, 7LL, CurrencyCode::SYN_USD, md7) &&
               eng.try_find_movie_daily(1U, 8LL, CurrencyCode::SYN_USD, md8) &&
               md7.recognized_gross_minor == 40000LL && md7.settled_screenings == 2ULL &&
               md8.recognized_gross_minor == 5000LL && md8.settled_screenings == 1ULL;
    }

    bool test_bo_017()
    {
        const World w = build_small_oracle_world();
        BoxOfficeEngine eng(w, BoxOfficeConfig{});
        const std::int64_t d7 = 7LL * 1440LL;
        eng.set_current_minute(9LL * 1440LL);
        (void)eng.settle_screening(make_input(1ULL, 1U, 1U, 1U, d7 + 500LL, d7 + 650LL, 100U, 20U, 1000LL)); // Mkt 1: 20,000
        (void)eng.settle_screening(make_input(2ULL, 2U, 2U, 1U, d7 + 500LL, d7 + 650LL, 200U, 10U, 3000LL)); // Mkt 1: 30,000
        (void)eng.settle_screening(make_input(3ULL, 2U, 3U, 2U, d7 + 500LL, d7 + 650LL, 150U, 12U, 2000LL)); // Mkt 2: 24,000
        MarketDailyAggregate k1{}, k2{};
        const auto mlt = retrieve_market_lifetime_collections(eng.state(), CurrencyCode::SYN_USD);
        return eng.try_find_market_daily(1U, 7LL, CurrencyCode::SYN_USD, k1) &&
               eng.try_find_market_daily(2U, 7LL, CurrencyCode::SYN_USD, k2) &&
               k1.recognized_gross_minor == 50000LL &&
               k2.recognized_gross_minor == 24000LL &&
               mlt.size() == 2U && mlt[0].recognized_gross_minor == 50000LL &&
               mlt[1].recognized_gross_minor == 24000LL;
    }

    bool test_bo_018()
    {
        // Screen 1: 100/100 (100%), Screen 2: 100/400 (25%) -> aggregate capacity-weighted = 200/500 = 0.40 (NOT 0.625)
        const World w = build_small_oracle_world();
        BoxOfficeEngine eng(w, BoxOfficeConfig{});
        eng.set_current_minute(2000LL);
        (void)eng.settle_screening(make_input(1ULL, 1U, 1U, 1U, 1000LL, 1150LL, 100U, 100U, 1000LL));
        (void)eng.settle_screening(make_input(2ULL, 1U, 2U, 1U, 1000LL, 1150LL, 400U, 100U, 1000LL));
        std::vector<BoxOfficeLeaderboardEntry> lb;
        if (!try_compute_leaderboard(
                eng.state(),
                LeaderboardQuery{RankingMetric::LifetimeGross, CurrencyCode::SYN_USD, 0LL, 0U, 10U},
                lb))
        {
            return false;
        }
        return lb.size() == 1U &&
               lb[0].tickets_sold == 200ULL &&
               lb[0].total_capacity == 500ULL &&
               std::abs(lb[0].occupancy_ratio - 0.40) < 1e-12;
    }

    bool test_bo_019()
    {
        // Release Day 7: Day7=10k, Day8=20k, Day9=30k, Day10=40k
        // Opening-day = 10k; Opening-3d (days 7,8,9) = 60k; Lifetime = 100k
        const World w = build_small_oracle_world();
        BoxOfficeEngine eng(w, BoxOfficeConfig{});
        eng.set_current_minute(15LL * 1440LL);
        (void)eng.set_movie_release_day(1U, CurrencyCode::SYN_USD, 7LL);
        (void)eng.settle_screening(make_input(1ULL, 1U, 1U, 1U, 7LL * 1440LL + 600LL, 7LL * 1440LL + 750LL, 100U, 10U, 1000LL));
        (void)eng.settle_screening(make_input(2ULL, 1U, 1U, 1U, 8LL * 1440LL + 600LL, 8LL * 1440LL + 750LL, 100U, 20U, 1000LL));
        (void)eng.settle_screening(make_input(3ULL, 1U, 1U, 1U, 9LL * 1440LL + 600LL, 9LL * 1440LL + 750LL, 100U, 30U, 1000LL));
        (void)eng.settle_screening(make_input(4ULL, 1U, 1U, 1U, 10LL * 1440LL + 600LL, 10LL * 1440LL + 750LL, 100U, 40U, 1000LL));
        // Explicit release_day (7) remains anchored even if an earlier preview show (Day 6) settles later.
        (void)eng.settle_screening(make_input(5ULL, 1U, 1U, 1U, 6LL * 1440LL + 1200LL, 6LL * 1440LL + 1350LL, 100U, 5U, 1000LL));
        MovieLifetimeAggregate ml{};
        return eng.try_find_movie_lifetime(1U, CurrencyCode::SYN_USD, ml) &&
               ml.has_explicit_release_day &&
               ml.release_day == 7LL &&
               ml.opening_day_gross_minor == 10000LL &&
               ml.opening_3_day_gross_minor == 60000LL &&
               ml.recognized_gross_minor == 105000LL;
    }

    bool test_bo_020()
    {
        // Release Day 7 -> Week 0 = days 7..13, Week 1 = days 14..20
        const World w = build_small_oracle_world();
        BoxOfficeEngine eng(w, BoxOfficeConfig{});
        eng.set_current_minute(25LL * 1440LL);
        (void)eng.settle_screening(make_input(1ULL, 1U, 1U, 1U, 7LL * 1440LL + 600LL, 7LL * 1440LL + 750LL, 100U, 10U, 1000LL));   // W0: 10k
        (void)eng.settle_screening(make_input(2ULL, 1U, 1U, 1U, 13LL * 1440LL + 600LL, 13LL * 1440LL + 750LL, 100U, 25U, 1000LL)); // W0: 25k
        (void)eng.settle_screening(make_input(3ULL, 1U, 1U, 1U, 14LL * 1440LL + 600LL, 14LL * 1440LL + 750LL, 100U, 15U, 1000LL)); // W1: 15k
        const auto weekly = compute_movie_weekly_collections(eng.state(), CurrencyCode::SYN_USD, 1U);
        MovieLifetimeAggregate ml{};
        return weekly.size() == 2U &&
               weekly[0].week_index == 0LL && weekly[0].recognized_gross_minor == 35000LL &&
               weekly[1].week_index == 1LL && weekly[1].recognized_gross_minor == 15000LL &&
               eng.try_find_movie_lifetime(1U, CurrencyCode::SYN_USD, ml) &&
               ml.first_7_day_gross_minor == 35000LL &&
               ml.recognized_gross_minor == 50000LL;
    }

    bool test_bo_021()
    {
        const World w = build_small_oracle_world();
        BoxOfficeConfig cfg;
        cfg.retain_settlement_history = true;
        BoxOfficeEngine eng(w, cfg);
        eng.set_current_minute(25LL * 1440LL);
        (void)eng.settle_batch({
            make_input(1ULL, 1U, 1U, 1U, 7LL * 1440LL + 600LL, 7LL * 1440LL + 750LL, 100U, 10U, 1000LL),
            make_input(2ULL, 1U, 3U, 2U, 10LL * 1440LL + 600LL, 10LL * 1440LL + 750LL, 100U, 20U, 2000LL),
            make_input(3ULL, 2U, 2U, 1U, 15LL * 1440LL + 600LL, 15LL * 1440LL + 750LL, 200U, 30U, 1500LL)
        });
        std::int64_t sum_s = 0LL, sum_d = 0LL, sum_w = 0LL, sum_l = 0LL, sum_m = 0LL;
        for (const auto& r : eng.state().retained_settlements) sum_s += r.recognized_gross_minor;
        for (const auto& d : retrieve_movie_daily_collections(eng.state(), CurrencyCode::SYN_USD)) sum_d += d.recognized_gross_minor;
        for (const auto& wk : compute_movie_weekly_collections(eng.state(), CurrencyCode::SYN_USD)) sum_w += wk.recognized_gross_minor;
        for (const auto& l : retrieve_movie_lifetime_collections(eng.state(), CurrencyCode::SYN_USD)) sum_l += l.recognized_gross_minor;
        for (const auto& m : retrieve_market_lifetime_collections(eng.state(), CurrencyCode::SYN_USD)) sum_m += m.recognized_gross_minor;

        return sum_s == 95000LL && sum_d == 95000LL && sum_w == 95000LL && sum_l == 95000LL && sum_m == 95000LL &&
               eng.validate_invariants();
    }

    bool test_bo_022()
    {
        // Midnight crossing: start = Day 7 23:30 (minute 11490), end = Day 8 02:00 (minute 11640)
        // Reporting day follows start_minute -> Day 7!
        const World w = build_small_oracle_world();
        BoxOfficeEngine eng(w, BoxOfficeConfig{});
        eng.set_current_minute(11640LL);
        const std::int64_t start_m = 7LL * 1440LL + 23LL * 60LL + 30LL;
        const std::int64_t end_m = start_m + 150LL;
        const auto res = eng.settle_screening(make_input(1ULL, 1U, 1U, 1U, start_m, end_m, 100U, 20U, 1000LL));
        MovieDailyAggregate md7{}, md8{};
        return res.recognized && res.reporting_day == 7LL &&
               eng.try_find_movie_daily(1U, 7LL, CurrencyCode::SYN_USD, md7) &&
               !eng.try_find_movie_daily(1U, 8LL, CurrencyCode::SYN_USD, md8) &&
               md7.recognized_gross_minor == 20000LL;
    }

    bool test_bo_023()
    {
        // Late processing on Day 20 still attributes Day 7 screening strictly to Day 7.
        const World w = build_small_oracle_world();
        BoxOfficeEngine eng(w, BoxOfficeConfig{});
        eng.set_current_minute(20LL * 1440LL);
        const auto res = eng.settle_screening(make_input(1ULL, 1U, 1U, 1U, 7LL * 1440LL + 600LL, 7LL * 1440LL + 750LL, 100U, 12U, 2000LL));
        MovieDailyAggregate md7{}, md20{};
        return res.recognized && res.reporting_day == 7LL &&
               eng.try_find_movie_daily(1U, 7LL, CurrencyCode::SYN_USD, md7) &&
               !eng.try_find_movie_daily(1U, 20LL, CurrencyCode::SYN_USD, md20) &&
               md7.recognized_gross_minor == 24000LL;
    }

    bool test_bo_024()
    {
        // Ties on gross (movies 1 & 2 both 30,000; movie 3 has 50,000) -> order: 3, then 1, then 2!
        const World w = build_small_oracle_world();
        BoxOfficeEngine eng(w, BoxOfficeConfig{});
        eng.set_current_minute(10LL * 1440LL);
        (void)eng.settle_batch({
            make_input(1ULL, 2U, 1U, 1U, 7LL * 1440LL + 540LL, 7LL * 1440LL + 690LL, 100U, 30U, 1000LL),
            make_input(2ULL, 1U, 2U, 1U, 7LL * 1440LL + 540LL, 7LL * 1440LL + 690LL, 100U, 15U, 2000LL),
            make_input(3ULL, 3U, 3U, 2U, 7LL * 1440LL + 540LL, 7LL * 1440LL + 690LL, 100U, 50U, 1000LL)
        });
        std::vector<BoxOfficeLeaderboardEntry> lb_all, lb_top2, lb_mkt1;
        return try_compute_leaderboard(eng.state(), LeaderboardQuery{RankingMetric::LifetimeGross, CurrencyCode::SYN_USD, 0LL, 0U, 0U}, lb_all) &&
               try_compute_leaderboard(eng.state(), LeaderboardQuery{RankingMetric::LifetimeGross, CurrencyCode::SYN_USD, 0LL, 0U, 2U}, lb_top2) &&
               try_compute_leaderboard(eng.state(), LeaderboardQuery{RankingMetric::MarketLifetimeGross, CurrencyCode::SYN_USD, 0LL, 1U, 10U}, lb_mkt1) &&
               lb_all.size() == 3U && lb_all[0].movie_id == 3U && lb_all[1].movie_id == 1U && lb_all[2].movie_id == 2U &&
               lb_top2.size() == 2U && lb_top2[0].movie_id == 3U && lb_top2[1].movie_id == 1U &&
               lb_mkt1.size() == 2U && lb_mkt1[0].movie_id == 1U && lb_mkt1[1].movie_id == 2U;
    }

    bool test_bo_025()
    {
        // Mixed-currency isolation: SYN_USD and SYN_INR retain separate totals and reject combined ranking.
        const World w = build_small_oracle_world();
        BoxOfficeEngine eng(w, BoxOfficeConfig{});
        eng.set_current_minute(10LL * 1440LL);
        (void)eng.settle_screening(make_input(1ULL, 1U, 1U, 1U, 7LL * 1440LL + 540LL, 7LL * 1440LL + 690LL, 100U, 10U, 1000LL, CurrencyCode::SYN_USD));
        (void)eng.settle_screening(make_input(2ULL, 2U, 3U, 2U, 7LL * 1440LL + 540LL, 7LL * 1440LL + 690LL, 100U, 20U, 50000LL, CurrencyCode::SYN_INR));

        // Market 1 already bound to SYN_USD must reject SYN_INR on a subsequent show in Market 1.
        const auto mkt_conflict = eng.settle_screening(
            make_input(3ULL, 1U, 2U, 1U, 7LL * 1440LL + 800LL, 7LL * 1440LL + 950LL, 100U, 5U, 1000LL, CurrencyCode::SYN_INR));

        std::vector<BoxOfficeLeaderboardEntry> bad_lb;
        const auto usd_lt = retrieve_movie_lifetime_collections(eng.state(), CurrencyCode::SYN_USD);
        const auto inr_lt = retrieve_movie_lifetime_collections(eng.state(), CurrencyCode::SYN_INR);

        // Enforce single currency mode also rejects unlike currencies.
        BoxOfficeConfig strict_cfg;
        strict_cfg.enforce_single_currency = true;
        strict_cfg.primary_currency = CurrencyCode::SYN_USD;
        BoxOfficeEngine strict_eng(w, strict_cfg);
        strict_eng.set_current_minute(10LL * 1440LL);
        const auto rejected_inr = strict_eng.settle_screening(
            make_input(2ULL, 2U, 3U, 2U, 7LL * 1440LL + 540LL, 7LL * 1440LL + 690LL, 100U, 20U, 50000LL, CurrencyCode::SYN_INR));

        return !has_single_currency(eng.state()) &&
               eng.state().currency_totals.size() == 2U &&
               !mkt_conflict.recognized && mkt_conflict.status == SettlementStatusCode::MixedCurrencyConflict &&
               usd_lt.size() == 1U && usd_lt[0].recognized_gross_minor == 10000LL &&
               inr_lt.size() == 1U && inr_lt[0].recognized_gross_minor == 1000000LL &&
               !try_compute_leaderboard(eng.state(), LeaderboardQuery{RankingMetric::LifetimeGross, CurrencyCode::Invalid, 0LL, 0U, 10U}, bad_lb) &&
               rejected_inr.status == SettlementStatusCode::MixedCurrencyConflict;
    }

    bool test_bo_026()
    {
        RevenueAllocationResult r{};
        if (!try_allocate_revenue(10000LL, {0U, 10000U}, r) || r.distributor_amount_minor != 0LL || r.exhibitor_amount_minor != 10000LL) return false;
        if (!try_allocate_revenue(10001LL, {5000U, 5000U}, r) || r.distributor_amount_minor != 5001LL || r.exhibitor_amount_minor != 5000LL) return false; // half-up
        if (!try_allocate_revenue(10001LL, {5000U, 5000U, AllocationRoundingPolicy::FloorPrimaryResidualToSecondary}, r) || r.distributor_amount_minor != 5000LL || r.exhibitor_amount_minor != 5001LL) return false;
        if (!try_allocate_revenue(1000LL, {7000U, 3000U}, r) || r.distributor_amount_minor != 700LL || r.exhibitor_amount_minor != 300LL) return false;
        if (!try_allocate_revenue(1000LL, {10000U, 0U}, r) || r.distributor_amount_minor != 1000LL || r.exhibitor_amount_minor != 0LL) return false;
        if (!try_allocate_revenue(12345LL, {3333U, 6667U}, r) || r.distributor_amount_minor + r.exhibitor_amount_minor != 12345LL) return false;

        // Near-INT64_MAX intermediate-overflow resistance test
        const std::int64_t near_max = std::numeric_limits<std::int64_t>::max() - 123LL;
        if (!try_allocate_revenue(near_max, {7125U, 2875U}, r) ||
            r.distributor_amount_minor + r.exhibitor_amount_minor != near_max ||
            r.distributor_amount_minor <= 0LL || r.exhibitor_amount_minor <= 0LL)
        {
            return false;
        }

        // Negative / invalid bp rejections
        if (try_allocate_revenue(-1LL, {5000U, 5000U}, r)) return false;
        if (try_allocate_revenue(1000LL, {6000U, 5000U}, r)) return false;
        if (try_allocate_revenue(1000LL, {10001U, 0U}, r)) return false;
        return true;
    }

    bool test_bo_027()
    {
        const auto gen = greenlight::application::world::generate_world(WorldConfig::mvp(), 2026U);
        if (!gen.ok) return false;
        const auto fix = generate_finalized_settlement_fixture(gen.world, 100U, 1U, 2000U, 2026U);

        BoxOfficeEngine e1(gen.world, BoxOfficeConfig{}), e2(gen.world, BoxOfficeConfig{});
        e1.set_current_minute(fix.latest_end_minute);
        e2.set_current_minute(fix.latest_end_minute);
        (void)e1.settle_batch(fix.inputs);
        (void)e2.settle_batch(fix.inputs);

        return compute_box_office_fingerprint(e1) == compute_box_office_fingerprint(e2) &&
               e1.state().counters.recognized_screenings == fix.inputs.size() &&
               e1.validate_invariants();
    }

    bool test_bo_028()
    {
        const World w = build_small_oracle_world();
        const std::int64_t d7 = 7LL * 1440LL;
        const std::int64_t d8 = 8LL * 1440LL;
        const std::vector<FinalizedScreeningInput> seq{
            make_input(1ULL, 1U, 1U, 1U, d7 + 540LL, d7 + 690LL, 100U, 10U, 1000LL),
            make_input(2ULL, 1U, 1U, 1U, d8 + 540LL, d8 + 690LL, 100U, 20U, 1000LL),
            make_input(3ULL, 2U, 3U, 2U, d7 + 540LL, d7 + 690LL, 200U, 30U, 2000LL)
        };
        const std::vector<FinalizedScreeningInput> rev{seq[2], seq[1], seq[0]};

        BoxOfficeEngine e_single(w, BoxOfficeConfig{}), e_batch(w, BoxOfficeConfig{}), e_rev(w, BoxOfficeConfig{});
        e_single.set_current_minute(10LL * 1440LL);
        e_batch.set_current_minute(10LL * 1440LL);
        e_rev.set_current_minute(10LL * 1440LL);

        for (const auto& s : seq) (void)e_single.settle_screening(s);
        (void)e_batch.settle_batch(seq);
        (void)e_rev.settle_batch(rev);

        const auto fp1 = compute_box_office_fingerprint(e_single);
        const auto fp2 = compute_box_office_fingerprint(e_batch);
        const auto fp3 = compute_box_office_fingerprint(e_rev);
        MovieLifetimeAggregate m1_a{}, m1_r{};
        return fp1 == fp2 && fp1 == fp3 &&
               e_single.try_find_movie_lifetime(1U, CurrencyCode::SYN_USD, m1_a) &&
               e_rev.try_find_movie_lifetime(1U, CurrencyCode::SYN_USD, m1_r) &&
               m1_a.opening_day_gross_minor == 10000LL &&
               m1_r.opening_day_gross_minor == 10000LL &&
               m1_r.recognized_gross_minor == 30000LL;
    }

    bool test_bo_029()
    {
        const std::filesystem::path db_path = g_test_dir / "bo029_atomic.db";
        clean_db(db_path);

        const std::int64_t cutoff = 12000LL;
        {
            SqliteConnection conn;
            if (!conn.open(db_path.string()) ||
                !apply_sqlite_configuration(conn, SqliteDatabaseConfig::wal_full(5000, 1000)) ||
                !create_box_office_benchmark_schema(conn))
            {
                return false;
            }
            const auto r_ok = execute_atomic_settlement_transaction(
                conn, make_input(1ULL, 1U, 1U, 1U, 10620LL, 10770LL, 100U, 10U, 2000LL), cutoff);
            const auto r_f1 = execute_atomic_settlement_transaction(
                conn, make_input(2ULL, 1U, 2U, 1U, 10620LL, 10770LL, 100U, 15U, 2000LL), cutoff,
                BoxOfficeTxFailurePoint::AfterSettlementInsertBeforeDailyUpdate);
            const auto r_f2 = execute_atomic_settlement_transaction(
                conn, make_input(3ULL, 1U, 2U, 1U, 10800LL, 10950LL, 100U, 15U, 2000LL), cutoff,
                BoxOfficeTxFailurePoint::AfterDailyUpdateBeforeLifetimeUpdate);
            const auto r_f3 = execute_atomic_settlement_transaction(
                conn, make_input(4ULL, 1U, 2U, 1U, 11000LL, 11150LL, 100U, 15U, 2000LL), cutoff,
                BoxOfficeTxFailurePoint::BeforeCommit);
            const auto r_rb = execute_atomic_settlement_transaction(
                conn, make_input(5ULL, 1U, 2U, 1U, 11200LL, 11350LL, 100U, 15U, 2000LL), cutoff,
                BoxOfficeTxFailurePoint::None, true);

            if (!r_ok.recognized || r_f1.recognized || r_f2.recognized || r_f3.recognized || r_rb.recognized)
            {
                return false;
            }
            conn.close();
        }

        SqliteConnection reopen;
        PersistedBoxOfficeTotals tot;
        const bool ok = reopen.open(db_path.string(), false) &&
                        apply_sqlite_configuration(reopen, SqliteDatabaseConfig::wal_full(5000, 1000)) &&
                        inspect_box_office_db_totals(reopen, tot) &&
                        tot.integrity_ok && tot.foreign_keys_ok &&
                        tot.settlement_count == 1ULL &&
                        tot.total_recognized_gross_minor == 20000LL &&
                        tot.movie_daily_gross_sum_minor == 20000LL &&
                        tot.market_daily_gross_sum_minor == 20000LL &&
                        tot.movie_lifetime_gross_sum_minor == 20000LL;
        reopen.close();
        clean_db(db_path);
        return ok;
    }

    bool test_bo_030()
    {
        const std::filesystem::path db_path = g_test_dir / "bo030_parity.db";
        clean_db(db_path);

        const auto gen = greenlight::application::world::generate_world(WorldConfig::mvp(), 2026U);
        if (!gen.ok) return false;
        const auto fix = generate_finalized_settlement_fixture(gen.world, 40U, 2U, 500U, 2026U);

        BoxOfficeEngine ref(gen.world, BoxOfficeConfig{});
        ref.set_current_minute(fix.latest_end_minute);
        (void)ref.settle_batch(fix.inputs);

        {
            SqliteConnection conn;
            if (!conn.open(db_path.string()) ||
                !apply_sqlite_configuration(conn, SqliteDatabaseConfig::wal_full(5000, 1000)) ||
                !create_box_office_benchmark_schema(conn))
            {
                return false;
            }
            std::size_t rec_n = 0U;
            if (!execute_batched_settlement_transaction(conn, fix.inputs, fix.latest_end_minute, rec_n) ||
                rec_n != fix.inputs.size())
            {
                return false;
            }
            conn.close();
        }

        SqliteConnection reopen;
        std::string err;
        if (!reopen.open(db_path.string(), false) ||
            !apply_sqlite_configuration(reopen, SqliteDatabaseConfig::wal_full(5000, 1000)))
        {
            return false;
        }
        // After reopen, duplicate identical & conflicting repeats must be cleanly rejected!
        const auto dup_r = execute_atomic_settlement_transaction(reopen, fix.inputs[0], fix.latest_end_minute);
        auto conflict_in = fix.inputs[0];
        conflict_in.tickets_sold = (conflict_in.tickets_sold > 0U) ? (conflict_in.tickets_sold - 1U) : 1U;
        conflict_in.gross_booked_minor = static_cast<std::int64_t>(conflict_in.tickets_sold) * conflict_in.ticket_price_minor;
        const auto con_r = execute_atomic_settlement_transaction(reopen, conflict_in, fix.latest_end_minute);

        const bool ok = !dup_r.recognized && dup_r.status == SettlementStatusCode::DuplicateIdentical &&
                        !con_r.recognized && con_r.status == SettlementStatusCode::DuplicateConflict &&
                        verify_box_office_db_parity(reopen, ref, &err);
        reopen.close();
        clean_db(db_path);
        return ok;
    }
}

int main(int argc, char* argv[])
{
    g_test_dir = std::filesystem::temp_directory_path() / "greenlight_box_office_tests";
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
        {"BO-001", "Valid finalized screening input", test_bo_001},
        {"BO-002", "Invalid entity reference rejection", test_bo_002},
        {"BO-003", "Invalid capacity and quantity rejection", test_bo_003},
        {"BO-004", "Invalid monetary value rejection", test_bo_004},
        {"BO-005", "Future screening not recognized", test_bo_005},
        {"BO-006", "Exact screening-end boundary", test_bo_006},
        {"BO-007", "Advance booking not prematurely recognized", test_bo_007},
        {"BO-008", "No advance-booking double counting", test_bo_008},
        {"BO-009", "Correct single-screening gross", test_bo_009},
        {"BO-010", "Zero-ticket screening settlement", test_bo_010},
        {"BO-011", "Identical duplicate settlement protection", test_bo_011},
        {"BO-012", "Conflicting settlement rejection", test_bo_012},
        {"BO-013", "Invalid settlement preserves logical state", test_bo_013},
        {"BO-014", "Checked integer multiplication", test_bo_014},
        {"BO-015", "Aggregate addition overflow protection", test_bo_015},
        {"BO-016", "Correct daily movie gross", test_bo_016},
        {"BO-017", "Correct market gross", test_bo_017},
        {"BO-018", "Capacity-weighted occupancy", test_bo_018},
        {"BO-019", "Opening-day and three-day gross", test_bo_019},
        {"BO-020", "Weekly collection boundaries", test_bo_020},
        {"BO-021", "Lifetime gross reconciliation", test_bo_021},
        {"BO-022", "Midnight-crossing screening attribution", test_bo_022},
        {"BO-023", "Late processing reporting-day attribution", test_bo_023},
        {"BO-024", "Deterministic leaderboard tie-breaks", test_bo_024},
        {"BO-025", "Mixed-currency aggregation safety", test_bo_025},
        {"BO-026", "Revenue allocation and rounding", test_bo_026},
        {"BO-027", "Same-input deterministic results", test_bo_027},
        {"BO-028", "Equivalent processing batch parity", test_bo_028},
        {"BO-029", "SQLite atomic settlement and rollback", test_bo_029},
        {"BO-030", "SQLite reopen, duplicate and reference parity", test_bo_030}
    };

    int passed = 0;
    const int total = static_cast<int>(sizeof(tests) / sizeof(tests[0]));

    std::cout << "==========================================\n";
    std::cout << " THE GREENLIGHT - BOX OFFICE TESTS (T1.7)\n";
    std::cout << " SQLite Version: " << SqliteConnection::sqlite_version() << "\n";
    std::cout << "==========================================\n";

    for (const auto& t : tests)
    {
        const bool ok = t.fn();
        std::cout << (ok ? "[PASS] " : "[FAIL] ") << t.id << " - " << t.name << '\n';
        if (ok) ++passed;
    }

    std::cout << "------------------------------------------\n";
    std::cout << "Passed: " << passed << "/" << total << '\n';
    std::cout << "==========================================\n";

    std::filesystem::remove_all(g_test_dir, ec);
    return (passed == total) ? 0 : 1;
}
