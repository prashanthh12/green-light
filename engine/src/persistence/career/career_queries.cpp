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
            // ---------------------------------------------------------------- T3 studio read models
            // Own projects show estimates (script readers, screenings), never hidden scores; rivals
            // show only what the trade press would: announced or greenlit slates.
            const std::string own_project = "pr.lead_company_id=" + player;
            if (r.kind == "projects")
            {
                q.select =
                    "pr.id,pr.working_title AS title,pr.genre_code AS genre,g.name AS genre_name,pr.stage,pl.budget_tier,"
                    "pl.production_budget_minor AS budget_minor,pr.currency_code,pr.created_at,pl.greenlit_at,pl.completed_at,"
                    "pl.cancelled_at,pl.origin_kind,pl.logline,pl.revisions_requested,pl.draft_due,pl.incidents,pl.announced_at,pl.trailer_at,"
                    "pl.suspended_reason,pl.pending_cost_minor,"
                    "(SELECT count(*) FROM script_revision sr WHERE sr.project_id=pr.id) AS drafts,"
                    "(SELECT sr.estimate_low FROM script_revision sr WHERE sr.project_id=pr.id ORDER BY sr.revision_no DESC LIMIT 1) AS script_low,"
                    "(SELECT sr.estimate_high FROM script_revision sr WHERE sr.project_id=pr.id ORDER BY sr.revision_no DESC LIMIT 1) AS script_high,"
                    "(SELECT count(*) FROM project_role ro WHERE ro.project_id=pr.id) AS roles_total,"
                    "(SELECT count(*) FROM project_role ro WHERE ro.project_id=pr.id AND EXISTS(SELECT 1 FROM talent_contract k "
                    " WHERE k.project_role_id=ro.id AND k.status<>'terminated')) AS roles_filled,"
                    "(SELECT count(*) FROM project_role ro WHERE ro.project_id=pr.id AND ro.required=1 AND NOT EXISTS(SELECT 1 FROM talent_contract k "
                    " WHERE k.project_role_id=ro.id AND k.status<>'terminated')) AS required_open,"
                    "(SELECT count(*) FROM talent_offer o JOIN project_role ro ON ro.id=o.project_role_id WHERE ro.project_id=pr.id AND o.status='pending') AS offers_pending,"
                    "COALESCE((SELECT sum(l.credit_minor) FROM journal_line l JOIN journal_entry e ON e.id=l.entry_id JOIN account a ON a.id=l.account_id "
                    " WHERE e.business_group='project:'||pr.id AND a.code='1000'),0) AS spent_minor,"
                    "COALESCE((SELECT sum(m.remaining_minor) FROM commitment m WHERE m.project_id=pr.id AND m.status='open'),0) AS committed_minor,"
                    "(SELECT t.kind FROM production_task t WHERE t.project_id=pr.id AND t.state='active') AS active_task,"
                    "(SELECT t.planned_end FROM production_task t WHERE t.project_id=pr.id AND t.state='active') AS stage_ends_at,"
                    "(SELECT s.awareness FROM audience_snapshot s JOIN company co ON co.id=pr.lead_company_id WHERE s.project_id=pr.id "
                    " AND s.market_id=co.home_market_id ORDER BY s.id DESC LIMIT 1) AS awareness,"
                    "(SELECT s.anticipation FROM audience_snapshot s JOIN company co ON co.id=pr.lead_company_id WHERE s.project_id=pr.id "
                    " AND s.market_id=co.home_market_id ORDER BY s.id DESC LIMIT 1) AS anticipation,"
                    "(SELECT mv.id FROM movie mv WHERE mv.project_id=pr.id) AS movie_id,"
                    "(SELECT sc.estimate_low FROM screening_report sc JOIN movie mv ON mv.id=sc.movie_id WHERE mv.project_id=pr.id) AS screening_low,"
                    "(SELECT sc.estimate_high FROM screening_report sc JOIN movie mv ON mv.id=sc.movie_id WHERE mv.project_id=pr.id) AS screening_high";
                q.from = "project pr JOIN project_plan pl ON pl.project_id=pr.id JOIN genre g ON g.code=pr.genre_code";
                q.where.push_back(own_project);
                if (r.role == "active") q.where.push_back("pr.stage IN('development','preproduction','shooting','postproduction','suspended')");
                else if (r.role == "finished") q.where.push_back("pr.stage IN('release_ready','released','catalogue')");
                else if (!r.role.empty()) add_text_param_filter(q, "pr.stage=?", r.role);
                if (r.entity_id > 0) add_int_filter(q, "pr.id=?", r.entity_id);
                add_text_filter(q, "pr.working_title", r.text);
                q.sorts = {{"created", "pr.created_at"}, {"title", "pr.working_title COLLATE NOCASE"}, {"stage", "pr.stage"},
                           {"budget", "pl.production_budget_minor"}};
                q.default_sort = "created";
                q.default_ascending = false;
                q.tiebreak = "pr.id DESC";
                return true;
            }
            if (r.kind == "industry_projects")
            {
                q.select =
                    "pr.id,pr.working_title AS title,g.name AS genre_name,co.id AS studio_id,co.name AS studio_name,pr.stage,pl.budget_tier,"
                    "pl.greenlit_at,pl.announced_at,pl.completed_at,"
                    "(SELECT p.name FROM talent_contract k JOIN project_role ro ON ro.id=k.project_role_id JOIN person p ON p.id=k.person_id "
                    " WHERE k.project_id=pr.id AND ro.role_kind='director' AND k.status<>'terminated') AS director,"
                    "(SELECT p.name FROM talent_contract k JOIN project_role ro ON ro.id=k.project_role_id JOIN person p ON p.id=k.person_id "
                    " WHERE k.project_id=pr.id AND ro.role_kind='lead_actor' AND ro.billing_order=1 AND k.status<>'terminated') AS lead_actor";
                q.from = "project pr JOIN project_plan pl ON pl.project_id=pr.id JOIN company co ON co.id=pr.lead_company_id "
                         "JOIN genre g ON g.code=pr.genre_code";
                q.where.push_back("co.is_player=0");
                q.where.push_back("(pl.announced_at IS NOT NULL OR pl.greenlit_at IS NOT NULL)");
                q.where.push_back("pr.stage<>'cancelled'");
                if (r.entity_id > 0) add_int_filter(q, "pr.lead_company_id=?", r.entity_id);
                if (!r.role.empty()) add_text_param_filter(q, "pr.stage=?", r.role);
                add_text_filter(q, "pr.working_title", r.text);
                q.sorts = {{"greenlit", "pl.greenlit_at"}, {"title", "pr.working_title COLLATE NOCASE"}, {"studio", "co.name COLLATE NOCASE"},
                           {"stage", "pr.stage"}};
                q.default_sort = "greenlit";
                q.default_ascending = false;
                q.tiebreak = "pr.id DESC";
                return true;
            }
            if (r.kind == "project_roles")
            {
                q.select =
                    "ro.id,ro.project_id,ro.role_kind,ro.billing_order,ro.required,"
                    "k.id AS contract_id,k.person_id,(SELECT p.name FROM person p WHERE p.id=k.person_id) AS person_name,k.fee_minor,k.status AS contract_status,"
                    "o.id AS offer_id,o.person_id AS offer_person_id,(SELECT p.name FROM person p WHERE p.id=o.person_id) AS offer_person_name,"
                    "o.fee_minor AS offer_fee_minor,o.created_at AS offered_at";
                q.from = "project_role ro JOIN project pr ON pr.id=ro.project_id "
                         "LEFT JOIN talent_contract k ON k.project_role_id=ro.id AND k.status<>'terminated' "
                         "LEFT JOIN talent_offer o ON o.project_role_id=ro.id AND o.status='pending'";
                q.where.push_back(own_project);
                add_int_filter(q, "ro.project_id=?", r.entity_id);
                q.sorts = {{"role", "ro.id"}};
                q.default_sort = "role";
                q.tiebreak = "ro.id";
                return true;
            }
            if (r.kind == "offers")
            {
                q.select =
                    "o.id,ro.project_id,pr.working_title AS project_title,ro.role_kind,ro.billing_order,o.person_id,p.name AS person_name,"
                    "o.fee_minor,o.currency_code,o.status,o.created_at,o.responded_at,o.response_reason";
                q.from = "talent_offer o JOIN project_role ro ON ro.id=o.project_role_id JOIN project pr ON pr.id=ro.project_id "
                         "JOIN person p ON p.id=o.person_id";
                q.where.push_back("o.company_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "ro.project_id=?", r.entity_id);
                if (!r.role.empty()) add_text_param_filter(q, "o.status=?", r.role);
                q.sorts = {{"created", "o.created_at"}};
                q.default_sort = "created";
                q.default_ascending = false;
                q.tiebreak = "o.id DESC";
                return true;
            }
            if (r.kind == "contracts")
            {
                q.select =
                    "k.id,k.project_id,pr.working_title AS project_title,ro.role_kind,ro.billing_order,k.person_id,p.name AS person_name,"
                    "k.fee_minor,k.currency_code,k.signed_at,k.status,k.ended_at,"
                    "COALESCE((SELECT sum(amount_minor) FROM payment_obligation ob WHERE ob.contract_id=k.id AND ob.status='paid'),0) AS paid_minor,"
                    "COALESCE((SELECT sum(amount_minor) FROM payment_obligation ob WHERE ob.contract_id=k.id AND ob.status='due'),0) AS due_minor,"
                    "rr.starts_at AS reserved_from,rr.ends_at AS reserved_until,rr.exclusive";
                q.from = "talent_contract k JOIN project pr ON pr.id=k.project_id JOIN project_role ro ON ro.id=k.project_role_id "
                         "JOIN person p ON p.id=k.person_id LEFT JOIN resource_reservation rr ON rr.contract_id=k.id";
                q.where.push_back("k.company_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "k.project_id=?", r.entity_id);
                if (!r.role.empty()) add_text_param_filter(q, "k.status=?", r.role);
                q.sorts = {{"signed", "k.signed_at"}, {"fee", "k.fee_minor"}};
                q.default_sort = "signed";
                q.default_ascending = false;
                q.tiebreak = "k.id DESC";
                return true;
            }
            if (r.kind == "tasks")
            {
                q.select = "t.id,t.project_id,t.kind,t.state,t.planned_start,t.planned_end,t.actual_start,t.actual_end,t.budget_minor,t.spent_minor,t.delay_days";
                q.from = "production_task t JOIN project pr ON pr.id=t.project_id";
                q.where.push_back(own_project);
                add_int_filter(q, "t.project_id=?", r.entity_id);
                q.sorts = {{"start", "t.planned_start"}};
                q.default_sort = "start";
                q.tiebreak = "t.id";
                return true;
            }
            if (r.kind == "spend")
            {
                q.select =
                    "e.id,e.at_minute,e.at_minute AS posted_at,e.memo,e.business_group,e.source_key,e.currency_code,"
                    "(SELECT sum(l.debit_minor) FROM journal_line l WHERE l.entry_id=e.id) AS amount_minor,"
                    "(SELECT a.name FROM journal_line l JOIN account a ON a.id=l.account_id WHERE l.entry_id=e.id AND l.debit_minor>0 LIMIT 1) AS account_name";
                q.from = "journal_entry e";
                q.where.push_back("e.company_id=" + player);
                q.where.push_back("e.state='posted'");
                if (r.entity_id > 0)
                {
                    add_text_param_filter(q, "e.business_group=?", "project:" + std::to_string(r.entity_id));
                }
                q.sorts = {{"at", "e.at_minute"}};
                q.default_sort = "at";
                q.default_ascending = false;
                q.tiebreak = "e.id DESC";
                return true;
            }
            if (r.kind == "pitches")
            {
                q.select =
                    "pi.id,pi.title,pi.genre_code AS genre,g.name AS genre_name,pi.logline,pi.budget_tier,pi.status,pi.attempt,pi.proposed_at,"
                    "pi.proposed_at+43200 AS open_until,pi.responded_at,pi.project_id,pi.director_person_id,d.name AS director_name,"
                    "pi.writer_person_id,w.name AS writer_name";
                q.from = "project_pitch pi JOIN genre g ON g.code=pi.genre_code JOIN person d ON d.id=pi.director_person_id "
                         "LEFT JOIN person w ON w.id=pi.writer_person_id";
                q.where.push_back("pi.to_company_id=" + player);
                if (!r.role.empty()) add_text_param_filter(q, "pi.status=?", r.role);
                q.sorts = {{"proposed", "pi.proposed_at"}};
                q.default_sort = "proposed";
                q.default_ascending = false;
                q.tiebreak = "pi.id DESC";
                return true;
            }
            if (r.kind == "campaigns")
            {
                q.select =
                    "ca.id,ca.project_id,ca.kind,ca.market_id,mk.code AS market_code,mk.name AS market_name,ca.budget_minor,ca.spent_minor,"
                    "ca.currency_code,ca.weeks,ca.weeks_run,ca.started_at,ca.ends_at,ca.status,"
                    "(SELECT s.awareness FROM audience_snapshot s WHERE s.project_id=ca.project_id AND s.market_id=ca.market_id ORDER BY s.id DESC LIMIT 1) AS awareness,"
                    "(SELECT s.anticipation FROM audience_snapshot s WHERE s.project_id=ca.project_id AND s.market_id=ca.market_id ORDER BY s.id DESC LIMIT 1) AS anticipation";
                q.from = "campaign ca JOIN market mk ON mk.id=ca.market_id";
                q.where.push_back("ca.company_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "ca.project_id=?", r.entity_id);
                q.sorts = {{"started", "ca.started_at"}};
                q.default_sort = "started";
                q.default_ascending = false;
                q.tiebreak = "ca.id DESC";
                return true;
            }
            if (r.kind == "scripts")
            {
                q.select = "sr.id,sr.project_id,sr.revision_no,sr.writer_person_id,p.name AS writer_name,sr.delivered_at,sr.estimate_low,sr.estimate_high";
                q.from = "script_revision sr JOIN project pr ON pr.id=sr.project_id JOIN person p ON p.id=sr.writer_person_id";
                q.where.push_back(own_project);
                add_int_filter(q, "sr.project_id=?", r.entity_id);
                q.sorts = {{"revision", "sr.revision_no"}};
                q.default_sort = "revision";
                q.tiebreak = "sr.id";
                return true;
            }
            if (r.kind == "auditions")
            {
                q.select =
                    "au.id,au.project_role_id,ro.project_id,ro.role_kind,ro.billing_order,au.person_id,p.name AS person_name,au.held_at,"
                    "au.estimate_low,au.estimate_high,au.cost_minor";
                q.from = "audition au JOIN project_role ro ON ro.id=au.project_role_id JOIN person p ON p.id=au.person_id";
                q.where.push_back("au.company_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "ro.project_id=?", r.entity_id);
                q.sorts = {{"held", "au.held_at"}};
                q.default_sort = "held";
                q.default_ascending = false;
                q.tiebreak = "au.id DESC";
                return true;
            }
            if (r.kind == "incidents")
            {
                q.select = "pi.id,pi.project_id,t.kind AS stage,pi.occurred_at,pi.kind,pi.delay_days,pi.cost_minor,pi.currency_code,pi.description";
                q.from = "production_incident pi JOIN production_task t ON t.id=pi.task_id JOIN project pr ON pr.id=pi.project_id";
                q.where.push_back(own_project);
                if (r.entity_id > 0) add_int_filter(q, "pi.project_id=?", r.entity_id);
                q.sorts = {{"at", "pi.occurred_at"}};
                q.default_sort = "at";
                q.default_ascending = false;
                q.tiebreak = "pi.id DESC";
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
                const std::string& name = names[static_cast<std::size_t>(c)];
                if (v.kind == QueryValue::Kind::Int &&
                    (ends_with(name, "_at") || ends_with(name, "_until") || ends_with(name, "_from") || name.rfind("planned_", 0) == 0 ||
                     name == "due_minute"))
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
