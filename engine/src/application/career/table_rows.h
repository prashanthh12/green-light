#ifndef GREENLIGHT_APPLICATION_CAREER_TABLE_ROWS_H
#define GREENLIGHT_APPLICATION_CAREER_TABLE_ROWS_H

#include "../../core/calendar/civil_calendar.h"
#include "../../persistence/career/career_queries.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

/** Pages for tables whose figures are worked out here instead of in SQL (finance_reports.cpp, businesses.cpp). */
namespace greenlight::application::career::table_rows
{
    inline persistence::career::QueryValue number(std::int64_t v)
    {
        persistence::career::QueryValue x;
        x.kind = persistence::career::QueryValue::Kind::Int;
        x.i = v;
        return x;
    }

    inline persistence::career::QueryValue words(std::string v)
    {
        persistence::career::QueryValue x;
        x.kind = persistence::career::QueryValue::Kind::Text;
        x.s = std::move(v);
        return x;
    }

    inline void put(persistence::career::QueryRow& row, const char* key, std::int64_t v) { row.emplace_back(key, number(v)); }
    inline void put(persistence::career::QueryRow& row, const char* key, const std::string& v) { row.emplace_back(key, words(v)); }
    inline void put_day(persistence::career::QueryRow& row, const std::string& key, const std::optional<std::int64_t>& v)
    {
        row.emplace_back(key, v.has_value() ? number(*v) : persistence::career::QueryValue{});
        row.emplace_back(key + "_date", v.has_value() ? words(core::calendar::format_date(core::calendar::date_from_minute(*v))) : persistence::career::QueryValue{});
    }

    inline std::string lower(std::string s)
    {
        for (char& c : s)
        {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        return s;
    }

    /** Sorts by a key and keeps the order of what is equal; then the part that was asked for. */
    template <typename Row, typename Key>
    void window(std::vector<Row>& rows, Key key, bool ascending, const persistence::career::PageRequest& r, persistence::career::QueryPage& out)
    {
        std::stable_sort(rows.begin(), rows.end(), [&](const Row& a, const Row& b) { return ascending ? key(a) < key(b) : key(b) < key(a); });
        out.total = static_cast<std::int64_t>(rows.size());
        const std::int64_t from = std::min(r.offset, out.total), to = std::min(out.total, from + r.limit);
        rows = std::vector<Row>(rows.begin() + from, rows.begin() + to);
    }
}

#endif
