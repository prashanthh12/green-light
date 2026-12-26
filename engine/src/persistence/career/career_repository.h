#ifndef GREENLIGHT_PERSISTENCE_CAREER_CAREER_REPOSITORY_H
#define GREENLIGHT_PERSISTENCE_CAREER_CAREER_REPOSITORY_H

#include "../../application/career/career_world.h"
#include "../sqlite/sqlite_connection.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace greenlight::persistence::career
{
    /**
     * Write-side repository for one career database. Every method runs inside
     * the caller's transaction (the simulation worker is the single writer);
     * none of them begins or commits on its own except write_new_world.
     */

    struct CareerState
    {
        std::string uuid;
        std::string display_name;
        std::uint32_t seed = 0U;
        std::int64_t start_minute = 0;
        std::int64_t current_minute = 0;
        std::int64_t revision = 0;
        std::int64_t next_sequence = 1;
        std::int64_t player_company_id = 0;
        std::string reporting_currency;
        std::string founder_name;
        std::string world_preset;
    };

    /** Writes a freshly built world, opening balances and initial events in one transaction. */
    bool write_new_world(
        sqlite::SqliteConnection& conn,
        const application::career::CareerWorld& world,
        const std::string& career_uuid,
        const std::string& created_at_utc,
        std::string* error_message
    );

    bool read_career_state(sqlite::SqliteConnection& conn, CareerState& out, std::string* error_message);

    /** Persists clock, revision and sequence counter (inside the caller's transaction). */
    bool write_career_progress(sqlite::SqliteConnection& conn, const CareerState& state, std::string* error_message);

    struct EventRow
    {
        std::int64_t id = 0;
        std::int64_t due_minute = 0;
        std::int32_t priority = 0;
        std::int64_t sequence = 0;
        std::string kind;
        std::optional<std::int64_t> subject_id;
        std::int32_t payload_version = 1;
        std::string payload_json;
    };

    bool next_pending_event(sqlite::SqliteConnection& conn, std::optional<EventRow>& out, std::string* error_message);

    /** Appends an event, consuming state.next_sequence. Rejects events before `not_before`. */
    bool schedule_event(
        sqlite::SqliteConnection& conn,
        CareerState& state,
        std::int64_t not_before,
        std::int64_t due_minute,
        std::int32_t priority,
        const std::string& kind,
        std::optional<std::int64_t> subject_id,
        const std::string& payload_json,
        std::int64_t* out_event_id,
        std::string* error_message
    );

    bool mark_event_processed(sqlite::SqliteConnection& conn, std::int64_t event_id, std::int64_t at_minute, std::string* error_message);

    struct InboxInsert
    {
        std::int64_t company_id = 0;
        std::optional<std::int64_t> source_event_id;
        std::string kind;
        std::int64_t created_at = 0;
        std::string title;
        std::string body;
        std::string payload_json = "{}";
    };

    /**
     * Writes a letter. A second one of the same kind from the same event to the same company is added to the first:
     * two loans can be late on one day, and that must never stop the calendar.
     */
    bool insert_inbox_item(sqlite::SqliteConnection& conn, const InboxInsert& item, std::int64_t& out_id, std::string* error_message);

    bool insert_decision(
        sqlite::SqliteConnection& conn,
        std::int64_t inbox_item_id,
        bool blocking,
        const std::vector<std::string>& option_keys,
        std::int64_t created_at,
        std::int64_t& out_id,
        std::string* error_message
    );

    bool count_pending_blocking_decisions(sqlite::SqliteConnection& conn, std::int64_t& out_count, std::string* error_message);

    /** Resolves a pending decision; `option_key` must be one of its options. */
    bool resolve_decision(
        sqlite::SqliteConnection& conn,
        std::int64_t decision_id,
        const std::string& option_key,
        std::int64_t at_minute,
        const std::string& command_id,
        std::string* error_message
    );

    bool mark_inbox_read(sqlite::SqliteConnection& conn, std::int64_t inbox_item_id, std::int64_t company_id, std::int64_t at_minute, std::string* error_message);

    struct ProcessedCommand
    {
        std::string command_id;
        std::string kind;
        std::string request_hash;
        std::string result_json;
        std::int64_t revision = 0;
        std::int64_t at_minute = 0;
    };

    bool find_processed_command(sqlite::SqliteConnection& conn, const std::string& command_id, std::optional<ProcessedCommand>& out, std::string* error_message);
    bool insert_processed_command(sqlite::SqliteConnection& conn, const ProcessedCommand& cmd, std::string* error_message);

    struct MarketSnapshotRow
    {
        std::int64_t market_id = 0;
        std::int64_t at_minute = 0;
        std::int64_t population = 0;
        std::int64_t admissions_per_capita_milli = 0;
        std::int64_t avg_ticket_price_minor = 0;
        std::int64_t inflation_bp = 0;
        std::int64_t demand_index = 0;
    };

    /** Latest snapshot per market, ordered by market id. */
    bool latest_market_snapshots(sqlite::SqliteConnection& conn, std::vector<MarketSnapshotRow>& out, std::string* error_message);
    /** Most recent snapshot at or before `at_minute`, per market, ordered by market id. */
    bool market_snapshots_at(sqlite::SqliteConnection& conn, std::int64_t at_minute, std::vector<MarketSnapshotRow>& out, std::string* error_message);
    bool insert_market_snapshot(sqlite::SqliteConnection& conn, const MarketSnapshotRow& row, std::string* error_message);

    struct MarketInfo
    {
        std::int64_t id = 0;
        std::string code;
        std::string name;
        std::string currency_code;
    };
    bool list_markets(sqlite::SqliteConnection& conn, std::vector<MarketInfo>& out, std::string* error_message);

    /** Escapes a string for embedding in a JSON string literal. */
    std::string json_escape(const std::string& text);
}

#endif
