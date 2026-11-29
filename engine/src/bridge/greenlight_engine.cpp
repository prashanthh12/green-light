#include "greenlight_engine.h"
#include "sqlite3.h"
#include <memory>

#include <godot_cpp/core/class_db.hpp>
#include <limits>

using namespace godot;

void GreenlightEngine::_bind_methods()
{
    ClassDB::bind_method(
        D_METHOD("get_engine_status"),
        &GreenlightEngine::get_engine_status
    );

    ClassDB::bind_method(
        D_METHOD("get_engine_version"),
        &GreenlightEngine::get_engine_version
    );

    ClassDB::bind_method(
        D_METHOD(
            "calculate_box_office",
            "tickets",
            "ticket_price"
        ),
        &GreenlightEngine::calculate_box_office
    );
    ClassDB::bind_method(
    D_METHOD("test_database", "database_path"),
    &GreenlightEngine::test_database
);
}

String GreenlightEngine::get_engine_status() const
{
    return "Greenlight Native Engine Connected";
}

String GreenlightEngine::get_engine_version() const
{
    return "0.1.0";
}

int64_t GreenlightEngine::calculate_box_office(
    int64_t tickets,
    int64_t ticket_price
) const
{
    if (tickets < 0 || ticket_price < 0)
    {
        return -1;
    }

    if (ticket_price != 0 &&
        tickets > std::numeric_limits<int64_t>::max()
                  / ticket_price)
    {
        return -1;
    }

    return tickets * ticket_price;
}
String GreenlightEngine::test_database(
    const String &database_path
) const
{
    sqlite3 *raw_db = nullptr;

    int result = sqlite3_open(
        database_path.utf8().get_data(),
        &raw_db
    );

    // Automatically close the database
    std::unique_ptr<sqlite3, decltype(&sqlite3_close_v2)>
        db(raw_db, sqlite3_close_v2);

    if (result != SQLITE_OK)
    {
        return String("SQLite open failed: ") +
            String::utf8(
                raw_db ? sqlite3_errmsg(raw_db)
                       : "No database handle"
            );
    }

    const char *sql = R"SQL(
        CREATE TABLE IF NOT EXISTS integration_test (
            id INTEGER PRIMARY KEY,
            studio_name TEXT NOT NULL,
            run_count INTEGER NOT NULL DEFAULT 0
        );

        INSERT INTO integration_test (
            id, studio_name, run_count
        )
        VALUES (1, 'Coastal Pictures', 1)
        ON CONFLICT(id) DO UPDATE SET
            run_count = run_count + 1;
    )SQL";

    result = sqlite3_exec(
        db.get(), sql, nullptr, nullptr, nullptr
    );

    if (result != SQLITE_OK)
    {
        return String("SQLite write failed: ") +
            String::utf8(sqlite3_errmsg(db.get()));
    }

    sqlite3_stmt *raw_stmt = nullptr;

    result = sqlite3_prepare_v2(
        db.get(),
        "SELECT studio_name, run_count "
        "FROM integration_test WHERE id = 1;",
        -1,
        &raw_stmt,
        nullptr
    );

    // Automatically release the SQL statement
    std::unique_ptr<
        sqlite3_stmt,
        decltype(&sqlite3_finalize)
    > stmt(raw_stmt, sqlite3_finalize);

    if (result != SQLITE_OK)
    {
        return String("SQLite query failed: ") +
            String::utf8(sqlite3_errmsg(db.get()));
    }

    if (sqlite3_step(stmt.get()) != SQLITE_ROW)
    {
        return "SQLite read failed.";
    }

    const unsigned char *name =
        sqlite3_column_text(stmt.get(), 0);

    int64_t run_count =
        sqlite3_column_int64(stmt.get(), 1);

    return String("SQLite Connected Successfully\n") +
        "SQLite Version: " +
        String::utf8(sqlite3_libversion()) +
        "\nStudio: " +
        String::utf8(
            reinterpret_cast<const char *>(name)
        ) +
        "\nDatabase Run Count: " +
        String::num_int64(run_count);
}