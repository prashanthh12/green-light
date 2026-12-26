#include "career_repository.h"

#include "../../core/hash/fnv1a.h"
#include "../../domain/career/career_types.h"
#include "../sqlite/sqlite_statement.h"
#include "sql_query.h"

#include <cstdio>
#include <set>
#include <string>

namespace greenlight::persistence::career
{
    namespace
    {
        using application::career::CareerWorld;
        using application::career::CreditRole;
        using application::career::kNoMinute;
        using sqlite::SqliteConnection;
        using sqlite::SqliteStatement;

        bool fail(std::string* error_message, std::string msg)
        {
            if (error_message != nullptr) *error_message = std::move(msg);
            return false;
        }

        /** Sequential parameter binder for one prepared statement execution. */
        class Bind
        {
        public:
            explicit Bind(SqliteStatement& st) : st_(st) {}
            Bind& i64(std::int64_t v) { ok_ = ok_ && st_.bind_int64(idx_++, v); return *this; }
            Bind& text(std::string_view v) { ok_ = ok_ && st_.bind_text(idx_++, v); return *this; }
            Bind& null() { ok_ = ok_ && st_.bind_null(idx_++); return *this; }
            Bind& opt(const std::optional<std::int64_t>& v) { return v.has_value() ? i64(*v) : null(); }
            Bind& minute_or_null(std::int64_t v) { return v == kNoMinute ? null() : i64(v); }
            Bind& blob(const void* data, int size) { ok_ = ok_ && st_.bind_blob(idx_++, data, size); return *this; }

            /** Executes, then resets the statement for reuse. */
            bool run(std::string* error_message)
            {
                if (!ok_) return fail(error_message, st_.last_error());
                if (!st_.step_done())
                {
                    const std::string why = st_.last_error();
                    st_.reset();
                    st_.clear_bindings();
                    return fail(error_message, why);
                }
                st_.reset();
                st_.clear_bindings();
                return true;
            }

        private:
            SqliteStatement& st_;
            int idx_ = 1;
            bool ok_ = true;
        };

        bool prepare(SqliteConnection& conn, SqliteStatement& out, const char* sql, std::string* error_message)
        {
            out = conn.prepare(sql);
            if (!out.is_valid()) return fail(error_message, conn.last_error());
            return true;
        }

        const char* role_name(std::uint8_t bit)
        {
            using namespace domain::career;
            switch (bit)
            {
            case kRoleStudio: return "studio";
            case kRoleDistributor: return "distributor";
            case kRoleExhibitor: return "exhibitor";
            case kRoleOtt: return "ott";
            default: return "technology";
            }
        }

        const char* credit_role_name(CreditRole r)
        {
            switch (r)
            {
            case CreditRole::Director: return "director";
            case CreditRole::Writer: return "writer";
            case CreditRole::LeadActor:
            default: return "lead_actor";
            }
        }

        bool valid_option_key(const std::string& k)
        {
            if (k.empty() || k.size() > 32U) return false;
            for (char c : k)
            {
                if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
            }
            return true;
        }

        int changes(SqliteConnection& conn) { return sqlite3_changes(conn.handle()); }
    }

    std::string json_escape(const std::string& text)
    {
        std::string out;
        out.reserve(text.size() + 8U);
        for (char c : text)
        {
            switch (c)
            {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20U)
                {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
                    out += buf;
                }
                else
                {
                    out += c;
                }
            }
        }
        return out;
    }

    bool write_new_world(
        SqliteConnection& conn,
        const CareerWorld& w,
        const std::string& career_uuid,
        const std::string& created_at_utc,
        std::string* error_message
    )
    {
        using namespace domain::career;
        if (!conn.execute("BEGIN IMMEDIATE;")) return fail(error_message, conn.last_error());
        auto abort = [&](const std::string& what, const std::string& why)
        {
            conn.execute("ROLLBACK;");
            return fail(error_message, "World write failed at " + what + ": " + why);
        };
        std::string e;
        SqliteStatement st;

        if (!prepare(conn, st, "INSERT INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);", &e)) return abort("rules", e);
        for (const auto& r : w.rules)
        {
            const std::string hash = core::hash::to_hex64(core::hash::fnv1a64(r.config_json));
            if (!Bind(st).i64(r.id).text(r.module).text(r.version).text(r.status).text(hash).text(r.config_json).run(&e)) return abort("rules", e);
        }

        if (!prepare(conn, st, "INSERT INTO currency(code,name,symbol,minor_scale) VALUES(?,?,?,?);", &e)) return abort("currency", e);
        for (const auto& c : w.currencies)
        {
            if (!Bind(st).text(c.code).text(c.name).text(c.symbol).i64(c.minor_scale).run(&e)) return abort("currency", e);
        }
        if (!prepare(conn, st, "INSERT INTO language(code,name) VALUES(?,?);", &e)) return abort("language", e);
        for (const auto& l : w.languages)
        {
            if (!Bind(st).text(l.code).text(l.name).run(&e)) return abort("language", e);
        }
        if (!prepare(conn, st, "INSERT INTO genre(code,name) VALUES(?,?);", &e)) return abort("genre", e);
        for (const auto& g : w.genres)
        {
            if (!Bind(st).text(g.code).text(g.name).run(&e)) return abort("genre", e);
        }

        if (!prepare(conn, st,
                "INSERT INTO market(id,code,name,currency_code,language_code,timezone_key,utc_offset_minutes) VALUES(?,?,?,?,?,?,?);", &e))
        {
            return abort("market", e);
        }
        for (const auto& m : w.markets)
        {
            if (!Bind(st).i64(m.id).text(m.code).text(m.name).text(m.currency_code).text(m.language_code)
                     .text(m.timezone_key).i64(m.utc_offset_minutes).run(&e))
            {
                return abort("market", e);
            }
        }
        if (!prepare(conn, st,
                "INSERT INTO market_snapshot(market_id,at_minute,population,admissions_per_capita_milli,avg_ticket_price_minor,"
                "inflation_bp,demand_index) VALUES(?,?,?,?,?,?,?);", &e))
        {
            return abort("market_snapshot", e);
        }
        for (const auto& m : w.markets)
        {
            if (!Bind(st).i64(m.id).i64(w.start_minute).i64(m.population).i64(m.admissions_per_capita_milli)
                     .i64(m.avg_ticket_price_minor).i64(m.inflation_bp).i64(m.demand_index).run(&e))
            {
                return abort("market_snapshot", e);
            }
        }
        if (!prepare(conn, st, "INSERT INTO exchange_rate(currency_code,at_minute,per_dollar_micro) VALUES(?,?,?);", &e))
        {
            return abort("exchange_rate", e);
        }
        std::set<std::string> rated; // several countries can share a currency
        for (const auto& m : w.markets)
        {
            if (rated.insert(m.currency_code).second && !Bind(st).text(m.currency_code).i64(w.start_minute).i64(m.per_dollar_micro).run(&e)) return abort("exchange_rate", e);
        }
        if (!prepare(conn, st, "INSERT INTO economy(id,money_scale) VALUES(1,?);", &e) || !Bind(st).i64(w.money_scale).run(&e)) return abort("economy", e);

        SqliteStatement role_st;
        if (!prepare(conn, st,
                "INSERT INTO company(id,name,home_market_id,operating_currency,founded_at,status,is_player,reputation) "
                "VALUES(?,?,?,?,?,'active',?,?);", &e) ||
            !prepare(conn, role_st, "INSERT INTO company_role(company_id,role) VALUES(?,?);", &e))
        {
            return abort("company", e);
        }
        for (const auto& c : w.companies)
        {
            if (!Bind(st).i64(c.id).text(c.name).i64(c.home_market_id).text(c.currency_code).i64(c.founded_at)
                     .i64(c.is_player ? 1 : 0).i64(c.reputation).run(&e))
            {
                return abort("company", e);
            }
            for (std::uint8_t bit = 1U; bit != 0U && bit <= kRoleOtt; bit = static_cast<std::uint8_t>(bit << 1U))
            {
                if ((c.roles & bit) == 0U) continue;
                if (!Bind(role_st).i64(c.id).text(role_name(bit)).run(&e)) return abort("company_role", e);
            }
        }

        SqliteStatement prof_st;
        SqliteStatement attr_st;
        if (!prepare(conn, st, "INSERT INTO person(id,name,home_market_id,born_at,debut_at,status) VALUES(?,?,?,?,?,'active');", &e) ||
            !prepare(conn, prof_st, "INSERT INTO person_profession(person_id,profession,is_primary) VALUES(?,?,?);", &e) ||
            !prepare(conn, attr_st,
                "INSERT INTO person_attribute(person_id,attribute_key,at_minute,value,visibility,rule_version_id) "
                "VALUES(?,?,?,?,'hidden',?);", &e))
        {
            return abort("person", e);
        }
        for (const auto& p : w.people)
        {
            if (!Bind(st).i64(p.id).text(p.name).i64(p.home_market_id).i64(p.born_at).minute_or_null(p.debut_at).run(&e))
            {
                return abort("person", e);
            }
            for (Profession prof : {Profession::Actor, Profession::Director, Profession::Writer})
            {
                if ((p.professions & profession_bit(prof)) == 0U) continue;
                if (!Bind(prof_st).i64(p.id).text(profession_name(prof)).i64(prof == p.primary ? 1 : 0).run(&e))
                {
                    return abort("person_profession", e);
                }
            }
            const auto& a = p.attributes;
            const std::pair<const char*, std::int64_t> attrs[] = {
                {"craft", a.craft}, {"potential", a.potential}, {"professionalism", a.professionalism},
                {"ambition", a.ambition}, {"reliability", a.reliability}, {"screen_presence", a.screen_presence}};
            for (const auto& kv : attrs)
            {
                if (kv.second < 0) continue;
                if (!Bind(attr_st).i64(p.id).text(kv.first).i64(w.start_minute).i64(kv.second).i64(kRuleTalentAttributes).run(&e))
                {
                    return abort("person_attribute", e);
                }
            }
        }
        if (!prepare(conn, st, "INSERT INTO person_popularity(person_id,market_id,at_minute,rating) VALUES(?,?,?,?);", &e)) return abort("popularity", e);
        for (const auto& pr : w.popularity)
        {
            if (!Bind(st).i64(pr.person_id).i64(pr.market_id).i64(w.start_minute).i64(pr.rating).run(&e)) return abort("popularity", e);
        }

        SqliteStatement movie_st;
        SqliteStatement credit_st;
        SqliteStatement quality_st;
        SqliteStatement release_st;
        if (!prepare(conn, st,
                "INSERT INTO project(id,lead_company_id,working_title,genre_code,language_code,created_at,stage,budget_minor,"
                "currency_code,origin) VALUES(?,?,?,?,?,?,'catalogue',?,?,'generated_history');", &e) ||
            !prepare(conn, movie_st,
                "INSERT INTO movie(id,project_id,title,genre_code,language_code,runtime_minutes,created_at) VALUES(?,?,?,?,?,?,?);", &e) ||
            !prepare(conn, credit_st, "INSERT INTO movie_credit(movie_id,person_id,role_kind,billing_order) VALUES(?,?,?,?);", &e) ||
            !prepare(conn, quality_st,
                "INSERT INTO quality_assessment(movie_id,rule_version_id,assessed_at,overall_score,visibility) VALUES(?,?,?,?,'hidden');", &e) ||
            !prepare(conn, release_st,
                "INSERT INTO historical_release(movie_id,market_id,released_at,currency_code,gross_minor,admissions,audience_score,source) "
                "VALUES(?,?,?,?,?,?,?,'generated_history');", &e))
        {
            return abort("film library", e);
        }
        for (const auto& mv : w.movies)
        {
            if (!Bind(st).i64(mv.id).i64(mv.studio_id).text(mv.title).text(mv.genre_code).text(mv.language_code)
                     .i64(mv.project_created_at).i64(mv.budget_minor).text(mv.currency_code).run(&e) ||
                !Bind(movie_st).i64(mv.id).i64(mv.id).text(mv.title).text(mv.genre_code).text(mv.language_code)
                     .i64(mv.runtime_minutes).i64(mv.movie_created_at).run(&e) ||
                !Bind(quality_st).i64(mv.id).i64(kRuleHistoricalQuality).i64(mv.movie_created_at).i64(mv.quality).run(&e) ||
                !Bind(release_st).i64(mv.id).i64(mv.market_id).i64(mv.released_at).text(mv.currency_code)
                     .i64(mv.gross_minor).i64(mv.admissions).i64(mv.audience_score).run(&e))
            {
                return abort("movie " + std::to_string(mv.id), e);
            }
            for (const auto& cr : mv.credits)
            {
                if (!Bind(credit_st).i64(mv.id).i64(cr.person_id).text(credit_role_name(cr.role)).i64(cr.billing_order).run(&e))
                {
                    return abort("credit", e);
                }
            }
        }

        // Opening balances: debit Cash, credit Owner Equity, posted per company.
        SqliteStatement entry_st;
        SqliteStatement line_st;
        SqliteStatement post_st;
        if (!prepare(conn, st, "INSERT INTO account(id,company_id,currency_code,code,name,kind) VALUES(?,?,?,?,?,?);", &e) ||
            !prepare(conn, entry_st,
                "INSERT INTO journal_entry(id,company_id,currency_code,source_key,business_group,memo,at_minute) "
                "VALUES(?,?,?,?,'opening_balance','Opening capital',?);", &e) ||
            !prepare(conn, line_st,
                "INSERT INTO journal_line(entry_id,line_no,account_id,company_id,currency_code,debit_minor,credit_minor) "
                "VALUES(?,?,?,?,?,?,?);", &e) ||
            !prepare(conn, post_st, "UPDATE journal_entry SET state='posted' WHERE id=?;", &e))
        {
            return abort("ledger", e);
        }
        for (const auto& c : w.companies)
        {
            const std::int64_t cash_id = c.id * 2 - 1;
            const std::int64_t equity_id = c.id * 2;
            if (!Bind(st).i64(cash_id).i64(c.id).text(c.currency_code).text("1000").text("Cash").text("asset").run(&e) ||
                !Bind(st).i64(equity_id).i64(c.id).text(c.currency_code).text("3000").text("Owner equity").text("equity").run(&e))
            {
                return abort("account", e);
            }
            if (c.opening_cash_minor <= 0) continue;
            const std::string key = "opening:" + std::to_string(c.id);
            if (!Bind(entry_st).i64(c.id).i64(c.id).text(c.currency_code).text(key).i64(w.start_minute).run(&e) ||
                !Bind(line_st).i64(c.id).i64(1).i64(cash_id).i64(c.id).text(c.currency_code).i64(c.opening_cash_minor).i64(0).run(&e) ||
                !Bind(line_st).i64(c.id).i64(2).i64(equity_id).i64(c.id).text(c.currency_code).i64(0).i64(c.opening_cash_minor).run(&e) ||
                !Bind(post_st).i64(c.id).run(&e))
            {
                return abort("opening entry", e);
            }
        }

        const auto& player = w.companies[static_cast<std::size_t>(w.player_company_id - 1)];
        const std::int64_t next_sequence = static_cast<std::int64_t>(w.initial_events.size()) + 1;
        if (!prepare(conn, st,
                "INSERT INTO career(id,uuid,display_name,seed,epoch,start_minute,current_minute,revision,next_sequence,rules_id,"
                "player_company_id,reporting_currency,founder_name,difficulty,world_preset,generator_version,created_at_utc) "
                "VALUES(1,?,?,?,'1900-01-01T00:00Z',?,?,1,?,?,?,?,?,?,?,?,?);", &e) ||
            !Bind(st).text(career_uuid).text(w.setup.studio_name).i64(w.setup.seed).i64(w.start_minute).i64(w.start_minute)
                 .i64(next_sequence).i64(kRuleRuleset).i64(w.player_company_id).text(player.currency_code)
                 .text(w.setup.founder_name).text(w.setup.difficulty).text(world_size_name(w.setup.world_size))
                 .text(kGeneratorVersion).text(created_at_utc).run(&e))
        {
            return abort("career", e);
        }

        const std::uint8_t seed_bytes[4] = {
            static_cast<std::uint8_t>(w.setup.seed & 0xFFU), static_cast<std::uint8_t>((w.setup.seed >> 8U) & 0xFFU),
            static_cast<std::uint8_t>((w.setup.seed >> 16U) & 0xFFU), static_cast<std::uint8_t>((w.setup.seed >> 24U) & 0xFFU)};
        if (!prepare(conn, st, "INSERT INTO rng_state(stream_key,algorithm,version,state) VALUES(?,?,?,?);", &e) ||
            !Bind(st).text("event_derivation").text("mt19937 seeded by splitmix64(fnv1a(seed,kind,sequence))")
                 .i64(core::hash::kSeedDerivationVersion).blob(seed_bytes, 4).run(&e))
        {
            return abort("rng_state", e);
        }

        if (!prepare(conn, st,
                "INSERT INTO scheduled_event(due_minute,priority,sequence,kind,subject_id,payload_version,payload_json,state) "
                "VALUES(?,?,?,?,NULL,1,'{}','pending');", &e))
        {
            return abort("events", e);
        }
        std::int64_t seq = 1;
        for (const auto& ev : w.initial_events)
        {
            if (!Bind(st).i64(ev.due_minute).i64(ev.priority).i64(seq++).text(ev.kind).run(&e)) return abort("events", e);
        }

        const auto& home = w.markets[static_cast<std::size_t>(w.player_market_id - 1)];
        InboxInsert welcome;
        welcome.company_id = w.player_company_id;
        welcome.kind = "welcome";
        welcome.created_at = w.start_minute;
        welcome.title = "Welcome to " + w.setup.studio_name;
        welcome.body = w.setup.founder_name + ", your production house is registered in " + home.name +
                       ". The industry around you is already at work: " +
                       std::to_string(w.counts.npc_studios) + " studios, " +
                       std::to_string(w.counts.distributors) + " distributors and " +
                       std::to_string(w.counts.exhibitors) + " exhibitors. Explore the world, then advance time when ready.";
        std::int64_t inbox_id = 0;
        if (!insert_inbox_item(conn, welcome, inbox_id, &e)) return abort("welcome inbox", e);

        if (!conn.execute("COMMIT;")) return abort("commit", conn.last_error());
        return true;
    }

    bool read_career_state(SqliteConnection& conn, CareerState& out, std::string* error_message)
    {
        Sql st(conn,
            "SELECT uuid,display_name,seed,start_minute,current_minute,revision,next_sequence,player_company_id,"
            "reporting_currency,founder_name,world_preset FROM career WHERE id=1;");
        if (!st.next()) return st.ok() ? fail(error_message, "Career record not found.") : st.fail_into(error_message);
        out.uuid = st.col_t(0);
        out.display_name = st.col_t(1);
        out.seed = static_cast<std::uint32_t>(st.col_i(2));
        out.start_minute = st.col_i(3);
        out.current_minute = st.col_i(4);
        out.revision = st.col_i(5);
        out.next_sequence = st.col_i(6);
        out.player_company_id = st.col_i(7);
        out.reporting_currency = st.col_t(8);
        out.founder_name = st.col_t(9);
        out.world_preset = st.col_t(10);
        return true;
    }

    bool write_career_progress(SqliteConnection& conn, const CareerState& s, std::string* error_message)
    {
        Sql st(conn, "UPDATE career SET current_minute=?,revision=?,next_sequence=? WHERE id=1;");
        if (!st.i(s.current_minute).i(s.revision).i(s.next_sequence).exec(error_message)) return false;
        if (changes(conn) != 1) return fail(error_message, "Career progress update affected no row.");
        return true;
    }

    bool next_pending_event(SqliteConnection& conn, std::optional<EventRow>& out, std::string* error_message)
    {
        out.reset();
        Sql st(conn,
            "SELECT id,due_minute,priority,sequence,kind,subject_id,payload_version,payload_json FROM scheduled_event "
            "WHERE state='pending' ORDER BY due_minute,priority,sequence LIMIT 1;");
        if (!st.next()) return st.ok() ? true : st.fail_into(error_message);
        EventRow ev;
        ev.id = st.col_i(0);
        ev.due_minute = st.col_i(1);
        ev.priority = static_cast<std::int32_t>(st.col_i(2));
        ev.sequence = st.col_i(3);
        ev.kind = st.col_t(4);
        ev.subject_id = st.col_opt(5);
        ev.payload_version = static_cast<std::int32_t>(st.col_i(6));
        ev.payload_json = st.col_t(7);
        out = std::move(ev);
        return true;
    }

    bool schedule_event(
        SqliteConnection& conn,
        CareerState& state,
        std::int64_t not_before,
        std::int64_t due_minute,
        std::int32_t priority,
        const std::string& kind,
        std::optional<std::int64_t> subject_id,
        const std::string& payload_json,
        std::int64_t* out_event_id,
        std::string* error_message
    )
    {
        if (due_minute < not_before) return fail(error_message, "Cannot schedule an event in the past (" + kind + ").");
        if (kind.empty() || kind.size() > 64U) return fail(error_message, "Invalid event kind.");
        Sql st(conn,
            "INSERT INTO scheduled_event(due_minute,priority,sequence,kind,subject_id,payload_version,payload_json,state) "
            "VALUES(?,?,?,?,?,1,?,'pending');");
        if (!st.i(due_minute).i(priority).i(state.next_sequence).t(kind).opt(subject_id)
                 .t(payload_json.empty() ? std::string("{}") : payload_json).exec(error_message))
        {
            return false;
        }
        ++state.next_sequence;
        if (out_event_id != nullptr) *out_event_id = sqlite3_last_insert_rowid(conn.handle());
        return true;
    }

    bool mark_event_processed(SqliteConnection& conn, std::int64_t event_id, std::int64_t at_minute, std::string* error_message)
    {
        Sql st(conn, "UPDATE scheduled_event SET state='processed',processed_at=? WHERE id=? AND state='pending';");
        if (!st.i(at_minute).i(event_id).exec(error_message)) return false;
        if (changes(conn) != 1) return fail(error_message, "Event was not pending.");
        return true;
    }

    bool insert_inbox_item(SqliteConnection& conn, const InboxInsert& item, std::int64_t& out_id, std::string* error_message)
    {
        auto st = conn.prepare(
            "INSERT INTO inbox_item(company_id,source_event_id,kind,created_at,title,body,read_at,payload_version,payload_json) "
            "VALUES(?,?,?,?,?,?,NULL,1,?) "
            "ON CONFLICT(source_event_id,company_id,kind) DO UPDATE SET body=body||char(10)||char(10)||CASE WHEN title=excluded.title THEN '' ELSE excluded.title||': ' END||excluded.body,read_at=NULL;");
        if (!st.is_valid()) return fail(error_message, conn.last_error());
        if (!Bind(st).i64(item.company_id).opt(item.source_event_id).text(item.kind).i64(item.created_at)
                 .text(item.title).text(item.body).text(item.payload_json).run(error_message))
        {
            return false;
        }
        out_id = sqlite3_last_insert_rowid(conn.handle());
        if (!item.source_event_id.has_value()) return true;
        // Added to a letter that was there: its id is another one.
        auto q = conn.prepare("SELECT id FROM inbox_item WHERE source_event_id=? AND company_id=? AND kind=?;");
        bool there = false, done = false;
        if (!q.is_valid() || !q.bind_int64(1, *item.source_event_id) || !q.bind_int64(2, item.company_id) || !q.bind_text(3, item.kind) || !q.step(there, done) || !there)
        {
            return fail(error_message, "The letter could not be read back.");
        }
        out_id = q.column_int64(0);
        return true;
    }

    bool insert_decision(
        SqliteConnection& conn,
        std::int64_t inbox_item_id,
        bool blocking,
        const std::vector<std::string>& option_keys,
        std::int64_t created_at,
        std::int64_t& out_id,
        std::string* error_message
    )
    {
        if (option_keys.empty()) return fail(error_message, "A decision needs at least one option.");
        std::string options = "[";
        for (std::size_t i = 0; i < option_keys.size(); ++i)
        {
            if (!valid_option_key(option_keys[i])) return fail(error_message, "Invalid decision option key.");
            if (i > 0U) options += ",";
            options += "\"" + option_keys[i] + "\"";
        }
        options += "]";
        auto st = conn.prepare(
            "INSERT INTO decision(inbox_item_id,blocking,status,options_json,created_at) VALUES(?,?,'pending',?,?);");
        if (!st.is_valid()) return fail(error_message, conn.last_error());
        if (!Bind(st).i64(inbox_item_id).i64(blocking ? 1 : 0).text(options).i64(created_at).run(error_message)) return false;
        out_id = sqlite3_last_insert_rowid(conn.handle());
        return true;
    }

    bool count_pending_blocking_decisions(SqliteConnection& conn, std::int64_t& out_count, std::string* error_message)
    {
        if (!conn.query_int64("SELECT count(*) FROM decision WHERE status='pending' AND blocking=1;", out_count))
        {
            return fail(error_message, conn.last_error());
        }
        return true;
    }

    bool resolve_decision(
        SqliteConnection& conn,
        std::int64_t decision_id,
        const std::string& option_key,
        std::int64_t at_minute,
        const std::string& command_id,
        std::string* error_message
    )
    {
        auto st = conn.prepare("SELECT status,options_json FROM decision WHERE id=?;");
        if (!st.is_valid() || !st.bind_int64(1, decision_id)) return fail(error_message, conn.last_error());
        bool has_row = false;
        bool done = false;
        if (!st.step(has_row, done) || !has_row) return fail(error_message, "Decision not found.");
        if (st.column_text(0) != "pending") return fail(error_message, "Decision is already resolved.");
        if (!valid_option_key(option_key) ||
            st.column_text(1).find("\"" + option_key + "\"") == std::string::npos)
        {
            return fail(error_message, "Option '" + option_key + "' is not offered by this decision.");
        }
        auto up = conn.prepare(
            "UPDATE decision SET status='resolved',resolved_at=?,resolution=?,command_id=? WHERE id=? AND status='pending';");
        if (!up.is_valid()) return fail(error_message, conn.last_error());
        if (!Bind(up).i64(at_minute).text(option_key).text(command_id).i64(decision_id).run(error_message)) return false;
        return changes(conn) == 1 ? true : fail(error_message, "Decision update affected no row.");
    }

    bool mark_inbox_read(SqliteConnection& conn, std::int64_t inbox_item_id, std::int64_t company_id, std::int64_t at_minute, std::string* error_message)
    {
        auto st = conn.prepare("UPDATE inbox_item SET read_at=? WHERE id=? AND company_id=? AND read_at IS NULL;");
        if (!st.is_valid()) return fail(error_message, conn.last_error());
        if (!Bind(st).i64(at_minute).i64(inbox_item_id).i64(company_id).run(error_message)) return false;
        if (changes(conn) == 1) return true;
        auto chk = conn.prepare("SELECT count(*) FROM inbox_item WHERE id=? AND company_id=?;");
        bool has_row = false;
        bool done = false;
        if (!chk.is_valid() || !chk.bind_int64(1, inbox_item_id) || !chk.bind_int64(2, company_id) ||
            !chk.step(has_row, done) || !has_row || chk.column_int64(0) != 1)
        {
            return fail(error_message, "Inbox item not found.");
        }
        return true; // already read: idempotent
    }

    bool find_processed_command(SqliteConnection& conn, const std::string& command_id, std::optional<ProcessedCommand>& out, std::string* error_message)
    {
        out.reset();
        auto st = conn.prepare(
            "SELECT command_id,kind,request_hash,result_json,revision,at_minute FROM processed_command WHERE command_id=?;");
        if (!st.is_valid() || !st.bind_text(1, command_id)) return fail(error_message, conn.last_error());
        bool has_row = false;
        bool done = false;
        if (!st.step(has_row, done)) return fail(error_message, st.last_error());
        if (!has_row) return true;
        ProcessedCommand pc;
        pc.command_id = st.column_text(0);
        pc.kind = st.column_text(1);
        pc.request_hash = st.column_text(2);
        pc.result_json = st.column_text(3);
        pc.revision = st.column_int64(4);
        pc.at_minute = st.column_int64(5);
        out = std::move(pc);
        return true;
    }

    bool insert_processed_command(SqliteConnection& conn, const ProcessedCommand& cmd, std::string* error_message)
    {
        auto st = conn.prepare(
            "INSERT INTO processed_command(command_id,kind,request_hash,result_json,revision,at_minute) VALUES(?,?,?,?,?,?);");
        if (!st.is_valid()) return fail(error_message, conn.last_error());
        return Bind(st).text(cmd.command_id).text(cmd.kind).text(cmd.request_hash).text(cmd.result_json)
            .i64(cmd.revision).i64(cmd.at_minute).run(error_message);
    }

    namespace
    {
        bool read_snapshots(SqliteStatement& st, std::vector<MarketSnapshotRow>& out, std::string* error_message)
        {
            bool has_row = false;
            bool done = false;
            while (st.step(has_row, done) && has_row)
            {
                MarketSnapshotRow r;
                r.market_id = st.column_int64(0);
                r.at_minute = st.column_int64(1);
                r.population = st.column_int64(2);
                r.admissions_per_capita_milli = st.column_int64(3);
                r.avg_ticket_price_minor = st.column_int64(4);
                r.inflation_bp = st.column_int64(5);
                r.demand_index = st.column_int64(6);
                out.push_back(r);
            }
            return done ? true : fail(error_message, st.last_error());
        }
    }

    bool latest_market_snapshots(SqliteConnection& conn, std::vector<MarketSnapshotRow>& out, std::string* error_message)
    {
        out.clear();
        auto st = conn.prepare(
            "SELECT s.market_id,s.at_minute,s.population,s.admissions_per_capita_milli,s.avg_ticket_price_minor,s.inflation_bp,"
            "s.demand_index FROM market_snapshot s WHERE s.at_minute=(SELECT max(at_minute) FROM market_snapshot x "
            "WHERE x.market_id=s.market_id) ORDER BY s.market_id;");
        if (!st.is_valid()) return fail(error_message, conn.last_error());
        return read_snapshots(st, out, error_message);
    }

    bool market_snapshots_at(SqliteConnection& conn, std::int64_t at_minute, std::vector<MarketSnapshotRow>& out, std::string* error_message)
    {
        out.clear();
        auto st = conn.prepare(
            "SELECT s.market_id,s.at_minute,s.population,s.admissions_per_capita_milli,s.avg_ticket_price_minor,s.inflation_bp,"
            "s.demand_index FROM market_snapshot s WHERE s.at_minute=(SELECT max(at_minute) FROM market_snapshot x "
            "WHERE x.market_id=s.market_id AND x.at_minute<=?) ORDER BY s.market_id;");
        if (!st.is_valid() || !st.bind_int64(1, at_minute)) return fail(error_message, conn.last_error());
        return read_snapshots(st, out, error_message);
    }

    bool insert_market_snapshot(SqliteConnection& conn, const MarketSnapshotRow& r, std::string* error_message)
    {
        auto st = conn.prepare(
            "INSERT INTO market_snapshot(market_id,at_minute,population,admissions_per_capita_milli,avg_ticket_price_minor,"
            "inflation_bp,demand_index) VALUES(?,?,?,?,?,?,?);");
        if (!st.is_valid()) return fail(error_message, conn.last_error());
        return Bind(st).i64(r.market_id).i64(r.at_minute).i64(r.population).i64(r.admissions_per_capita_milli)
            .i64(r.avg_ticket_price_minor).i64(r.inflation_bp).i64(r.demand_index).run(error_message);
    }

    bool list_markets(SqliteConnection& conn, std::vector<MarketInfo>& out, std::string* error_message)
    {
        out.clear();
        auto st = conn.prepare("SELECT id,code,name,currency_code FROM market ORDER BY id;");
        if (!st.is_valid()) return fail(error_message, conn.last_error());
        bool has_row = false;
        bool done = false;
        while (st.step(has_row, done) && has_row)
        {
            out.push_back({st.column_int64(0), st.column_text(1), st.column_text(2), st.column_text(3)});
        }
        return done ? true : fail(error_message, st.last_error());
    }
}
