#include "career_calendar.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/hash/fnv1a.h"
#include "archive.h"
#include "exchange_rates.h"
#include "film_plan.h"
#include "long_term.h"
#include "world_data_pack.h"

#include <chrono>
#include <cstdio>

namespace greenlight::application::career
{
    namespace
    {
        namespace cal = core::calendar;
        using persistence::career::CareerState;
        using persistence::career::EventRow;
        using persistence::sqlite::SqliteConnection;

        bool fail(std::string* error_message, std::string msg)
        {
            if (error_message != nullptr) *error_message = std::move(msg);
            return false;
        }

        std::int64_t clamp64(std::int64_t v, std::int64_t lo, std::int64_t hi)
        {
            return v < lo ? lo : (v > hi ? hi : v);
        }

        std::string percent_change(std::int64_t before, std::int64_t after)
        {
            if (before <= 0) return "n/a";
            const std::int64_t bp = (after - before) * 10000 / before; // basis points
            const std::int64_t abs_bp = bp < 0 ? -bp : bp;
            char buf[32] = {};
            std::snprintf(buf, sizeof(buf), "%c%lld.%lld%%", bp < 0 ? '-' : '+',
                          static_cast<long long>(abs_bp / 100), static_cast<long long>((abs_bp % 100) / 10));
            return std::string(buf);
        }
    }

    const char* advance_status_name(AdvanceStatus status) noexcept
    {
        switch (status)
        {
        case AdvanceStatus::Completed: return "completed";
        case AdvanceStatus::PausedForDecision: return "paused_decision";
        case AdvanceStatus::PausedForInbox: return "paused_inbox";
        case AdvanceStatus::Cancelled: return "cancelled";
        case AdvanceStatus::Failed:
        default: return "failed";
        }
    }

    EventContext::EventContext(SqliteConnection& conn, CareerState& state, const EventRow& event)
        : conn_(conn),
          state_(state),
          event_(event),
          rng_(core::hash::derive_seed32(state.seed, event.kind, static_cast<std::uint64_t>(event.sequence)))
    {
    }

    bool EventContext::schedule(
        std::int64_t due_minute,
        std::int32_t priority,
        const std::string& kind,
        std::optional<std::int64_t> subject_id,
        const std::string& payload_json,
        std::string* error_message
    )
    {
        return persistence::career::schedule_event(
            conn_, state_, event_.due_minute, due_minute, priority, kind, subject_id, payload_json, nullptr, error_message);
    }

    bool EventContext::notify(
        std::int64_t company_id,
        const std::string& kind,
        const std::string& title,
        const std::string& body,
        const std::string& payload_json,
        const std::vector<std::string>& decision_options,
        bool blocking,
        std::string* error_message
    )
    {
        persistence::career::InboxInsert item;
        item.company_id = company_id;
        item.source_event_id = event_.id;
        item.kind = kind;
        item.created_at = event_.due_minute;
        item.title = title;
        item.body = body;
        item.payload_json = payload_json.empty() ? std::string("{}") : payload_json;
        std::int64_t inbox_id = 0;
        if (!persistence::career::insert_inbox_item(conn_, item, inbox_id, error_message)) return false;
        ++inbox_created_;
        if (company_id == state_.player_company_id) ++player_inbox_created_;
        if (!decision_options.empty())
        {
            std::int64_t decision_id = 0;
            if (!persistence::career::insert_decision(
                    conn_, inbox_id, blocking, decision_options, event_.due_minute, decision_id, error_message))
            {
                return false;
            }
            if (blocking) blocking_created_ = true;
        }
        return true;
    }

    CareerCalendar::CareerCalendar()
    {
        register_handler("market.monthly_review", &handle_market_monthly_review);
        register_handler("world.year_start", &handle_world_year_start);
    }

    void CareerCalendar::register_handler(const std::string& kind, EventHandler handler)
    {
        handlers_[kind] = std::move(handler);
    }

    bool CareerCalendar::has_handler(const std::string& kind) const
    {
        return handlers_.count(kind) != 0U;
    }

    AdvanceOutcome CareerCalendar::advance_until(
        SqliteConnection& conn,
        std::int64_t target_minute,
        const PausePolicy& policy,
        const std::atomic<bool>* cancel_requested,
        const AdvanceProgress& progress,
        const AdvanceEnd& at_end
    ) const
    {
        AdvanceOutcome out;
        out.target_minute = target_minute;
        CareerState state;
        if (!persistence::career::read_career_state(conn, state, &out.error)) return out;
        out.from_minute = state.current_minute;
        out.reached_minute = state.current_minute;

        if (target_minute < state.current_minute)
        {
            out.error = "Target time is in the past; the clock never moves backwards.";
            return out;
        }

        std::int64_t blocking = 0;
        if (!persistence::career::count_pending_blocking_decisions(conn, blocking, &out.error)) return out;
        if (blocking > 0)
        {
            out.status = AdvanceStatus::PausedForDecision;
            return out;
        }

        // Whole due-minute batches are grouped into one write transaction (at most kGroupWallMs of
        // work or kGroupMaxBatches batches), each batch inside its own savepoint. A failing batch
        // rolls back on its own; the batches before it still commit, so the career always rests on
        // a committed event boundary. Pauses, cancellation and the end of the advance commit first.
        bool in_txn = false;
        std::int64_t batches_in_txn = 0;
        auto txn_started = std::chrono::steady_clock::now();

        auto commit_group = [&]() -> bool
        {
            if (!in_txn) return true;
            in_txn = false;
            if (!conn.execute("COMMIT;"))
            {
                out.error = conn.last_error();
                conn.execute("ROLLBACK;");
                persistence::career::read_career_state(conn, state, nullptr);
                out.reached_minute = state.current_minute;
                return false;
            }
            ++out.commits;
            batches_in_txn = 0;
            return true;
        };

        auto fail_outside_batch = [&](std::string why)
        {
            if (in_txn)
            {
                conn.execute("ROLLBACK;");
                in_txn = false;
            }
            persistence::career::read_career_state(conn, state, nullptr);
            out.reached_minute = state.current_minute;
            out.status = AdvanceStatus::Failed;
            out.error = std::move(why);
            return out;
        };

        auto finish = [&](AdvanceStatus status) -> bool
        {
            out.status = status;
            out.reached_minute = state.current_minute;
            if (at_end)
            {
                if (!in_txn && !conn.execute("BEGIN IMMEDIATE;"))
                {
                    out.error = conn.last_error();
                    return false;
                }
                in_txn = true;
                if (!at_end(out, state, &out.error)) return false;
            }
            return commit_group();
        };

        auto rollback_batch_fail = [&](std::string why)
        {
            // Undo only the failing minute, keep (and commit) the minutes before it.
            conn.execute("ROLLBACK TO minute_batch;");
            conn.execute("RELEASE minute_batch;");
            // The in-memory state may have consumed sequence numbers; reload the committed truth.
            persistence::career::read_career_state(conn, state, nullptr);
            if (!commit_group()) return fail_outside_batch(out.error);
            out.reached_minute = state.current_minute;
            out.status = AdvanceStatus::Failed;
            out.error = std::move(why);
            return out;
        };

        while (true)
        {
            if (cancel_requested != nullptr && cancel_requested->load(std::memory_order_acquire))
            {
                if (!finish(AdvanceStatus::Cancelled)) return fail_outside_batch(out.error);
                return out;
            }

            std::optional<EventRow> next;
            if (!persistence::career::next_pending_event(conn, next, &out.error)) return fail_outside_batch(out.error);
            if (!next.has_value() || next->due_minute > target_minute) break;
            if (next->due_minute < state.current_minute)
            {
                return fail_outside_batch("Overdue event found; the career queue is inconsistent.");
            }

            if (!in_txn)
            {
                if (!conn.execute("BEGIN IMMEDIATE;"))
                {
                    out.error = conn.last_error();
                    return out;
                }
                in_txn = true;
                txn_started = std::chrono::steady_clock::now();
            }
            if (!conn.execute("SAVEPOINT minute_batch;")) return fail_outside_batch(conn.last_error());
            const std::int64_t batch_minute = next->due_minute;
            std::int64_t in_batch = 0;
            AdvanceStatus pause = AdvanceStatus::Completed;

            while (next.has_value() && next->due_minute == batch_minute)
            {
                if (++in_batch > kMaxEventsPerMinute)
                {
                    return rollback_batch_fail("More than " + std::to_string(kMaxEventsPerMinute) +
                                               " events at one minute; a handler is rescheduling itself endlessly.");
                }
                const auto it = handlers_.find(next->kind);
                if (it == handlers_.end()) return rollback_batch_fail("No handler registered for event kind '" + next->kind + "'.");

                const PriceMemory prices(conn); // what an event has read of them holds until it ends
                EventContext ctx(conn, state, *next);
                std::string handler_error;
                if (!it->second(ctx, &handler_error))
                {
                    return rollback_batch_fail("Event " + next->kind + " #" + std::to_string(next->sequence) + " failed: " + handler_error);
                }
                std::string mark_error;
                if (!persistence::career::mark_event_processed(conn, next->id, batch_minute, &mark_error))
                {
                    return rollback_batch_fail(mark_error);
                }
                ++out.events_processed;
                out.inbox_created += ctx.player_inbox_created();

                if (ctx.blocking_decision_created())
                {
                    pause = AdvanceStatus::PausedForDecision;
                    break;
                }
                if (policy.stop_on_inbox && ctx.player_inbox_created() > 0)
                {
                    pause = AdvanceStatus::PausedForInbox;
                    break;
                }
                std::string next_error;
                if (!persistence::career::next_pending_event(conn, next, &next_error)) return rollback_batch_fail(next_error);
            }

            state.current_minute = batch_minute;
            ++state.revision;
            std::string write_error;
            if (!persistence::career::write_career_progress(conn, state, &write_error)) return rollback_batch_fail(write_error);
            if (!conn.execute("RELEASE minute_batch;")) return rollback_batch_fail(conn.last_error());
            ++batches_in_txn;
            out.reached_minute = state.current_minute;

            const double held_ms =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - txn_started).count();
            if (pause != AdvanceStatus::Completed)
            {
                if (!finish(pause)) return fail_outside_batch(out.error);
            }
            else if (held_ms >= kGroupWallMs || batches_in_txn >= kGroupMaxBatches)
            {
                if (!commit_group()) return fail_outside_batch(out.error);
            }
            if (progress) progress(state.current_minute, out.events_processed);
            if (pause != AdvanceStatus::Completed) return out;
        }

        if (state.current_minute < target_minute)
        {
            if (!in_txn)
            {
                if (!conn.execute("BEGIN IMMEDIATE;"))
                {
                    out.error = conn.last_error();
                    return out;
                }
                in_txn = true;
            }
            state.current_minute = target_minute;
            ++state.revision;
            std::string write_error;
            if (!persistence::career::write_career_progress(conn, state, &write_error)) return fail_outside_batch(write_error);
        }
        if (!finish(AdvanceStatus::Completed)) return fail_outside_batch(out.error);
        if (progress) progress(state.current_minute, out.events_processed);
        return out;
    }

    bool handle_market_monthly_review(EventContext& ctx, std::string* error_message)
    {
        std::vector<persistence::career::MarketSnapshotRow> snaps;
        if (!persistence::career::latest_market_snapshots(ctx.conn(), snaps, error_message)) return false;
        const std::int64_t at = ctx.event().due_minute;
        std::map<std::int64_t, MarketDrift> drift;
        if (!load_market_drift(ctx.conn(), at, drift, error_message)) return false;
        for (const auto& s : snaps)
        {
            // Every country moves around its own usual figures and along its own course (ADR 0021).
            const MarketDrift& to = drift.at(s.market_id);
            if (s.at_minute >= at) return fail(error_message, "Market snapshot already exists for this review.");
            const std::int64_t d_inflation = uniform_i64(ctx.rng(), -15, 15);
            const std::int64_t d_population = uniform_i64(ctx.rng(), -6, 6);
            const std::int64_t d_demand = uniform_i64(ctx.rng(), -60, 60);

            persistence::career::MarketSnapshotRow n = s;
            n.at_minute = at;
            n.inflation_bp = clamp64(s.inflation_bp + d_inflation + (to.inflation_bp - s.inflation_bp) / kInflationReturnMonths, 0, 2500);
            n.avg_ticket_price_minor = s.avg_ticket_price_minor + (s.avg_ticket_price_minor * n.inflation_bp + 60000) / 120000;
            n.population = s.population + s.population / 1'000 * (to.growth_bp + d_population) / 120;
            n.demand_index = clamp64(s.demand_index + d_demand + (to.demand_index - s.demand_index) / kDemandReturnMonths, 1000, 10000);
            n.admissions_per_capita_milli = to.admissions_milli;
            if (!persistence::career::insert_market_snapshot(ctx.conn(), n, error_message)) return false;
        }
        PriceMemory::forget(ctx.conn());
        if (!plans_at_todays_prices(ctx.conn(), error_message)) return false; // T7.9
        if (!review_exchange_rates(ctx.conn(), at, error_message)) return false;
        if (!archive_month(ctx.conn(), at, error_message)) return false; // old details of rivals (T7.1); changes nothing the simulation reads
        return ctx.schedule(cal::start_of_next_month(at), kPriorityMarketReview, "market.monthly_review", std::nullopt, "{}", error_message);
    }

    bool describe_market_year(SqliteConnection& conn, std::int64_t at, std::string& body, std::string& payload, std::string* error_message)
    {
        const std::int32_t year = cal::date_from_minute(at).year;
        std::vector<persistence::career::MarketInfo> markets;
        std::vector<persistence::career::MarketSnapshotRow> before;
        std::vector<persistence::career::MarketSnapshotRow> now;
        if (!persistence::career::list_markets(conn, markets, error_message) ||
            !persistence::career::market_snapshots_at(conn, cal::add_months(at, -12), before, error_message) ||
            !persistence::career::latest_market_snapshots(conn, now, error_message))
        {
            return false;
        }

        payload = "{\"year\":" + std::to_string(year) + ",\"markets\":[";
        for (std::size_t i = 0; i < markets.size() && i < now.size(); ++i)
        {
            const auto* prev = (i < before.size() && before[i].market_id == now[i].market_id) ? &before[i] : nullptr;
            const std::int64_t old_price = prev != nullptr ? prev->avg_ticket_price_minor : now[i].avg_ticket_price_minor;
            const std::int64_t old_demand = prev != nullptr ? prev->demand_index : now[i].demand_index;
            body += "\n- " + markets[i].name + ": ticket prices " + percent_change(old_price, now[i].avg_ticket_price_minor) +
                    ", cinema demand " + percent_change(old_demand, now[i].demand_index) + ".";
            if (i > 0U) payload += ",";
            payload += "{\"market_id\":" + std::to_string(markets[i].id) +
                       ",\"price_before\":" + std::to_string(old_price) +
                       ",\"price_now\":" + std::to_string(now[i].avg_ticket_price_minor) +
                       ",\"demand_before\":" + std::to_string(old_demand) +
                       ",\"demand_now\":" + std::to_string(now[i].demand_index) + "}";
        }
        payload += "]}";
        return true;
    }

    bool handle_world_year_start(EventContext& ctx, std::string* error_message)
    {
        const std::int64_t at = ctx.event().due_minute;
        if (!ctx.schedule(at, kPriorityYearBooks, kEventYearBooks, std::nullopt, "{}", error_message)) return false;
        return ctx.schedule(cal::start_of_next_year(at), kPriorityYearStart, "world.year_start", std::nullopt, "{}", error_message);
    }
}
