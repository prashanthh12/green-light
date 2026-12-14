#include "career_queries.h"

#include "../../core/calendar/civil_calendar.h"
#include "../sqlite/sqlite_statement.h"

#include <map>

namespace greenlight::persistence::career
{
    namespace
    {
        using sqlite::SqliteConnection;
        using sqlite::SqliteStatement;

        bool fail(std::string* error_message, std::string msg)
        {
            if (error_message != nullptr) *error_message = std::move(msg);
            return false;
        }

        struct Param
        {
            bool is_text = false;
            std::int64_t i = 0;
            std::string s;
        };

        struct QuerySpec
        {
            std::string select;
            std::string from;
            std::vector<std::string> where;
            std::vector<Param> params;
            std::map<std::string, std::string> sorts; // key -> ORDER BY expression
            std::string default_sort;
            bool default_ascending = true;
            std::string tiebreak;
        };

        std::string like_pattern(const std::string& text)
        {
            std::string out = "%";
            for (char c : text)
            {
                if (c == '%' || c == '_' || c == '\\') out += '\\';
                out += c;
            }
            out += "%";
            return out;
        }

        void add_text_filter(QuerySpec& q, const std::string& column, const std::string& text)
        {
            if (text.empty()) return;
            q.where.push_back(column + " LIKE ? ESCAPE '\\'");
            q.params.push_back({true, 0, like_pattern(text)});
        }

        void add_int_filter(QuerySpec& q, const std::string& clause, std::int64_t v)
        {
            q.where.push_back(clause);
            q.params.push_back({false, v, {}});
        }

        void add_text_param_filter(QuerySpec& q, const std::string& clause, const std::string& v)
        {
            q.where.push_back(clause);
            q.params.push_back({true, 0, v});
        }

        bool bind_params(SqliteStatement& st, const std::vector<Param>& params, int& idx)
        {
            for (const Param& p : params)
            {
                const bool ok = p.is_text ? st.bind_text(idx, p.s) : st.bind_int64(idx, p.i);
                if (!ok) return false;
                ++idx;
            }
            return true;
        }

        bool ends_with(const std::string& s, const char* suffix)
        {
            const std::string suf(suffix);
            return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
        }

        bool player_home_market(SqliteConnection& conn, std::int64_t& out)
        {
            return conn.query_int64(
                "SELECT home_market_id FROM company WHERE id=(SELECT player_company_id FROM career WHERE id=1);", out);
        }

        bool build_spec(SqliteConnection& conn, const PageRequest& r, QuerySpec& q, std::string* error_message)
        {
            const std::string player = "(SELECT player_company_id FROM career WHERE id=1)";
            if (r.kind == "markets")
            {
                q.select =
                    "m.id,m.code,m.name,m.currency_code,c.symbol AS currency_symbol,c.minor_scale,l.name AS language,"
                    "s.population,s.avg_ticket_price_minor,s.demand_index,s.inflation_bp,s.admissions_per_capita_milli,"
                    "s.at_minute AS snapshot_at,"
                    "(SELECT count(*) FROM company co WHERE co.home_market_id=m.id) AS companies,"
                    "(SELECT count(*) FROM person p WHERE p.home_market_id=m.id) AS people";
                q.from =
                    "market m JOIN currency c ON c.code=m.currency_code JOIN language l ON l.code=m.language_code "
                    "JOIN market_snapshot s ON s.market_id=m.id AND s.at_minute=(SELECT max(at_minute) FROM market_snapshot x WHERE x.market_id=m.id)";
                add_text_filter(q, "m.name", r.text);
                q.sorts = {{"id", "m.id"}, {"name", "m.name COLLATE NOCASE"}, {"population", "s.population"},
                           {"ticket_price", "s.avg_ticket_price_minor"}, {"demand", "s.demand_index"}};
                q.default_sort = "id";
                q.tiebreak = "m.id";
                return true;
            }
            if (r.kind == "companies")
            {
                q.select =
                    "co.id,co.name,mk.code AS market_code,mk.name AS market_name,co.reputation,co.founded_at,co.is_player,co.status,"
                    "(SELECT group_concat(cr.role, ',' ORDER BY cr.role) FROM company_role cr WHERE cr.company_id=co.id) AS roles,"
                    "(SELECT count(*) FROM project pr WHERE pr.lead_company_id=co.id) AS projects";
                q.from = "company co JOIN market mk ON mk.id=co.home_market_id";
                if (r.market_id > 0) add_int_filter(q, "co.home_market_id=?", r.market_id);
                if (!r.role.empty())
                {
                    add_text_param_filter(q, "EXISTS(SELECT 1 FROM company_role cr WHERE cr.company_id=co.id AND cr.role=?)", r.role);
                }
                add_text_filter(q, "co.name", r.text);
                q.sorts = {{"name", "co.name COLLATE NOCASE"}, {"reputation", "co.reputation"}, {"founded", "co.founded_at"},
                           {"projects", "projects"}};
                q.default_sort = "reputation";
                q.default_ascending = false;
                q.tiebreak = "co.id";
                return true;
            }
            if (r.kind == "people")
            {
                std::int64_t pop_market = r.market_id;
                if (pop_market <= 0 && !player_home_market(conn, pop_market)) return fail(error_message, conn.last_error());
                const std::string m = std::to_string(pop_market);
                q.select =
                    "p.id,p.name,mk.code AS market_code,mk.name AS market_name,p.born_at,p.debut_at,p.status,"
                    "(SELECT pf.profession FROM person_profession pf WHERE pf.person_id=p.id AND pf.is_primary=1) AS primary_profession,"
                    "(SELECT group_concat(pf.profession, ',' ORDER BY pf.profession) FROM person_profession pf WHERE pf.person_id=p.id) AS professions,"
                    "(SELECT pp.rating FROM person_popularity pp WHERE pp.person_id=p.id AND pp.market_id=" + m +
                    " ORDER BY pp.at_minute DESC LIMIT 1) AS popularity,"
                    "(SELECT count(*) FROM movie_credit mc WHERE mc.person_id=p.id) AS credits";
                q.from = "person p JOIN market mk ON mk.id=p.home_market_id";
                if (r.market_id > 0) add_int_filter(q, "p.home_market_id=?", r.market_id);
                if (!r.role.empty())
                {
                    add_text_param_filter(q, "EXISTS(SELECT 1 FROM person_profession pf WHERE pf.person_id=p.id AND pf.profession=?)", r.role);
                }
                add_text_filter(q, "p.name", r.text);
                q.sorts = {{"name", "p.name COLLATE NOCASE"}, {"popularity", "popularity"}, {"born", "p.born_at"},
                           {"credits", "credits"}, {"debut", "p.debut_at"}};
                q.default_sort = "popularity";
                q.default_ascending = false;
                q.tiebreak = "p.id";
                return true;
            }
            if (r.kind == "movies")
            {
                q.select =
                    "mv.id,mv.title,mv.genre_code AS genre,g.name AS genre_name,co.id AS studio_id,co.name AS studio_name,"
                    "mk.code AS market_code,hr.released_at,hr.gross_minor,hr.currency_code,hr.admissions,hr.audience_score,"
                    "mv.runtime_minutes,"
                    "(SELECT p.name FROM movie_credit mc JOIN person p ON p.id=mc.person_id WHERE mc.movie_id=mv.id AND mc.role_kind='director') AS director,"
                    "(SELECT p.name FROM movie_credit mc JOIN person p ON p.id=mc.person_id WHERE mc.movie_id=mv.id AND mc.role_kind='lead_actor' AND mc.billing_order=1) AS lead_actor";
                q.from =
                    "movie mv JOIN project pr ON pr.id=mv.project_id JOIN company co ON co.id=pr.lead_company_id "
                    "JOIN genre g ON g.code=mv.genre_code LEFT JOIN historical_release hr ON hr.movie_id=mv.id "
                    "LEFT JOIN market mk ON mk.id=hr.market_id";
                if (r.market_id > 0) add_int_filter(q, "hr.market_id=?", r.market_id);
                if (r.entity_id > 0) add_int_filter(q, "pr.lead_company_id=?", r.entity_id);
                if (!r.role.empty()) add_text_param_filter(q, "mv.genre_code=?", r.role);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"released", "hr.released_at"}, {"title", "mv.title COLLATE NOCASE"}, {"admissions", "hr.admissions"},
                           {"gross", "hr.gross_minor"}, {"score", "hr.audience_score"}};
                q.default_sort = "released";
                q.default_ascending = false;
                q.tiebreak = "mv.id";
                return true;
            }
            if (r.kind == "filmography")
            {
                if (r.entity_id <= 0) return fail(error_message, "filmography requires entity_id (person).");
                q.select =
                    "mv.id,mv.title,mc.role_kind,mc.billing_order,hr.released_at,co.name AS studio_name,hr.admissions,"
                    "hr.gross_minor,hr.currency_code,hr.audience_score";
                q.from =
                    "movie_credit mc JOIN movie mv ON mv.id=mc.movie_id JOIN project pr ON pr.id=mv.project_id "
                    "JOIN company co ON co.id=pr.lead_company_id LEFT JOIN historical_release hr ON hr.movie_id=mv.id";
                add_int_filter(q, "mc.person_id=?", r.entity_id);
                q.sorts = {{"released", "hr.released_at"}, {"title", "mv.title COLLATE NOCASE"}};
                q.default_sort = "released";
                q.default_ascending = false;
                q.tiebreak = "mc.id";
                return true;
            }
            if (r.kind == "inbox")
            {
                q.select =
                    "i.id,i.kind,i.created_at,i.title,i.body,i.read_at,d.id AS decision_id,d.status AS decision_status,"
                    "d.blocking,d.options_json";
                q.from = "inbox_item i LEFT JOIN decision d ON d.inbox_item_id=i.id";
                q.where.push_back("i.company_id=" + player);
                if (r.role == "unread") q.where.push_back("i.read_at IS NULL");
                if (r.role == "pending") q.where.push_back("d.status='pending'");
                add_text_filter(q, "i.title", r.text);
                q.sorts = {{"created", "i.created_at"}};
                q.default_sort = "created";
                q.default_ascending = false;
                q.tiebreak = "i.id DESC";
                return true;
            }
            if (r.kind == "events")
            {
                q.select = "e.id,e.due_minute,e.kind,e.priority,e.sequence";
                q.from = "scheduled_event e";
                q.where.push_back("e.state='pending'");
                q.sorts = {{"due", "e.due_minute"}};
                q.default_sort = "due";
                q.tiebreak = "e.priority,e.sequence";
                return true;
            }
            if (r.kind == "market_history")
            {
                if (r.entity_id <= 0) return fail(error_message, "market_history requires entity_id (market).");
                q.select = "s.at_minute AS snapshot_at,s.population,s.avg_ticket_price_minor,s.demand_index,s.inflation_bp,s.admissions_per_capita_milli";
                q.from = "market_snapshot s";
                add_int_filter(q, "s.market_id=?", r.entity_id);
                q.sorts = {{"at", "s.at_minute"}};
                q.default_sort = "at";
                q.tiebreak = "s.market_id";
                return true;
            }
            if (r.kind == "accounts")
            {
                q.select =
                    "a.id,a.code,a.name,a.kind,a.currency_code,"
                    "COALESCE((SELECT sum(l.debit_minor)-sum(l.credit_minor) FROM journal_line l JOIN journal_entry e ON e.id=l.entry_id "
                    "WHERE l.account_id=a.id AND e.state='posted'),0) AS balance_minor";
                q.from = "account a";
                q.where.push_back("a.company_id=" + player);
                q.sorts = {{"code", "a.code"}};
                q.default_sort = "code";
                q.tiebreak = "a.id";
                return true;
            }
            return fail(error_message, "Unknown query kind: " + r.kind);
        }
    }

    QueryPage query_page(SqliteConnection& reader, const PageRequest& request)
    {
        QueryPage page;
        page.offset = request.offset;
        if (!reader.is_open())
        {
            page.error = "No career is open.";
            return page;
        }
        if (request.offset < 0 || request.limit < 1 || request.limit > 500)
        {
            page.error = "Invalid page window (offset >= 0, limit 1..500).";
            return page;
        }
        if (request.text.size() > 64U)
        {
            page.error = "Search text is too long.";
            return page;
        }

        QuerySpec q;
        if (!build_spec(reader, request, q, &page.error)) return page;

        std::string sort_key = request.sort.empty() ? q.default_sort : request.sort;
        const auto sort_it = q.sorts.find(sort_key);
        if (sort_it == q.sorts.end())
        {
            page.error = "Unsupported sort '" + sort_key + "' for " + request.kind + ".";
            return page;
        }
        const bool asc = request.sort.empty() ? q.default_ascending : request.ascending;

        std::string where;
        for (std::size_t i = 0; i < q.where.size(); ++i) where += (i == 0U ? " WHERE " : " AND ") + q.where[i];

        {
            const std::string sql = "SELECT count(*) FROM " + q.from + where + ";";
            auto st = reader.prepare(sql.c_str());
            int idx = 1;
            bool has_row = false;
            bool done = false;
            if (!st.is_valid() || !bind_params(st, q.params, idx) || !st.step(has_row, done) || !has_row)
            {
                page.error = st.is_valid() ? st.last_error() : reader.last_error();
                return page;
            }
            page.total = st.column_int64(0);
        }

        const std::string sql = "SELECT " + q.select + " FROM " + q.from + where + " ORDER BY " + sort_it->second +
                                (asc ? " ASC" : " DESC") + "," + q.tiebreak + " LIMIT ? OFFSET ?;";
        auto st = reader.prepare(sql.c_str());
        int idx = 1;
        if (!st.is_valid() || !bind_params(st, q.params, idx) ||
            !st.bind_int64(idx, request.limit) || !st.bind_int64(idx + 1, request.offset))
        {
            page.error = st.is_valid() ? st.last_error() : reader.last_error();
            return page;
        }
        const int ncols = st.column_count();
        std::vector<std::string> names;
        for (int c = 0; c < ncols; ++c) names.push_back(st.column_name(c));

        bool has_row = false;
        bool done = false;
        while (st.step(has_row, done) && has_row)
        {
            QueryRow row;
            row.reserve(static_cast<std::size_t>(ncols) + 2U);
            for (int c = 0; c < ncols; ++c)
            {
                QueryValue v;
                const int type = st.column_type(c);
                if (type == SQLITE_INTEGER)
                {
                    v.kind = QueryValue::Kind::Int;
                    v.i = st.column_int64(c);
                }
                else if (type == SQLITE_TEXT)
                {
                    v.kind = QueryValue::Kind::Text;
                    v.s = st.column_text(c);
                }
                row.emplace_back(names[static_cast<std::size_t>(c)], v);
                // Simulation-time columns also get a display date.
                if (v.kind == QueryValue::Kind::Int &&
                    (ends_with(names[static_cast<std::size_t>(c)], "_at") || names[static_cast<std::size_t>(c)] == "due_minute"))
                {
                    QueryValue d;
                    d.kind = QueryValue::Kind::Text;
                    d.s = names[static_cast<std::size_t>(c)] == "due_minute" ? core::calendar::format_minute(v.i)
                                                                          : core::calendar::format_date(core::calendar::date_from_minute(v.i));
                    row.emplace_back(names[static_cast<std::size_t>(c)] + "_date", d);
                }
            }
            page.rows.push_back(std::move(row));
        }
        if (!done)
        {
            page.error = st.last_error();
            return page;
        }
        page.ok = true;
        return page;
    }

    bool read_company_cash(SqliteConnection& reader, std::int64_t company_id, std::int64_t& out_minor, std::string* error_message)
    {
        auto st = reader.prepare(
            "SELECT COALESCE(sum(l.debit_minor)-sum(l.credit_minor),0) FROM journal_line l "
            "JOIN journal_entry e ON e.id=l.entry_id JOIN account a ON a.id=l.account_id "
            "WHERE a.company_id=? AND a.code='1000' AND e.state='posted';");
        bool has_row = false;
        bool done = false;
        if (!st.is_valid() || !st.bind_int64(1, company_id) || !st.step(has_row, done) || !has_row)
        {
            return fail(error_message, st.is_valid() ? st.last_error() : reader.last_error());
        }
        out_minor = st.column_int64(0);
        return true;
    }

    bool read_career_summary(SqliteConnection& reader, CareerSummary& out, std::string* error_message)
    {
        auto st = reader.prepare(
            "SELECT c.uuid,c.display_name,c.founder_name,c.start_minute,c.current_minute,c.revision,c.player_company_id,"
            "co.home_market_id,m.name,cur.code,cur.symbol,cur.minor_scale,c.world_preset,c.seed,"
            "(SELECT count(*) FROM inbox_item i WHERE i.company_id=c.player_company_id AND i.read_at IS NULL),"
            "(SELECT count(*) FROM decision d JOIN inbox_item i ON i.id=d.inbox_item_id WHERE i.company_id=c.player_company_id AND d.status='pending'),"
            "(SELECT count(*) FROM decision d WHERE d.status='pending' AND d.blocking=1),"
            "(SELECT count(*) FROM market),(SELECT count(*) FROM company),(SELECT count(*) FROM person),(SELECT count(*) FROM movie) "
            "FROM career c JOIN company co ON co.id=c.player_company_id JOIN market m ON m.id=co.home_market_id "
            "JOIN currency cur ON cur.code=co.operating_currency WHERE c.id=1;");
        bool has_row = false;
        bool done = false;
        if (!st.is_valid() || !st.step(has_row, done) || !has_row)
        {
            return fail(error_message, st.is_valid() ? (st.last_error().empty() ? "Career not found." : st.last_error()) : reader.last_error());
        }
        out.uuid = st.column_text(0);
        out.studio_name = st.column_text(1);
        out.founder_name = st.column_text(2);
        out.start_minute = st.column_int64(3);
        out.current_minute = st.column_int64(4);
        out.revision = st.column_int64(5);
        out.player_company_id = st.column_int64(6);
        out.home_market_id = st.column_int64(7);
        out.home_market_name = st.column_text(8);
        out.currency_code = st.column_text(9);
        out.currency_symbol = st.column_text(10);
        out.minor_scale = st.column_int64(11);
        out.world_preset = st.column_text(12);
        out.seed = st.column_int64(13);
        out.unread_inbox = st.column_int64(14);
        out.pending_decisions = st.column_int64(15);
        out.blocking_decisions = st.column_int64(16);
        out.markets = st.column_int64(17);
        out.companies = st.column_int64(18);
        out.people = st.column_int64(19);
        out.movies = st.column_int64(20);

        auto ev = reader.prepare(
            "SELECT due_minute,kind FROM scheduled_event WHERE state='pending' ORDER BY due_minute,priority,sequence LIMIT 1;");
        has_row = false;
        done = false;
        if (ev.is_valid() && ev.step(has_row, done) && has_row)
        {
            out.next_event_minute = ev.column_int64(0);
            out.next_event_kind = ev.column_text(1);
        }
        return read_company_cash(reader, out.player_company_id, out.cash_minor, error_message);
    }
}
