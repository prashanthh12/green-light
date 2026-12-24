#include "career_queries.h"

#include "../../application/career/world_data_pack.h"
#include "../../core/calendar/civil_calendar.h"
#include "../sqlite/sqlite_statement.h"

#include <map>

namespace greenlight::persistence::career
{
    namespace
    {
        using sqlite::SqliteConnection;
        using sqlite::SqliteStatement;

        /** SQL condition for `scheduled_event e`: what the player may see on the calendar and in the header.
            Licence events only for the player's own films: rivals' talks and payments are private, and so is an offer still being
            drafted. Careers may start decades before streaming exists; its first review is not news until it is near. */
        std::string visible_event(const std::string& player)
        {
            return "(e.kind<>'streaming.monthly_review' OR e.due_minute<=(SELECT current_minute FROM career WHERE id=1)+89280)"
                   " AND (e.kind NOT LIKE 'license.%' OR CASE WHEN e.kind IN('license.turn','license.lapse') THEN EXISTS(SELECT 1 FROM license_negotiation k WHERE "
                   "k.id=e.subject_id AND k.status='open' AND k.producer_id=" + player + " AND e.payload_json='{\"revision\":'||(SELECT max(o.revision) FROM license_offer o "
                   "WHERE o.negotiation_id=k.id)||'}') WHEN e.kind='license.payment' THEN EXISTS(SELECT 1 FROM license_payment lp JOIN rights_grant g ON g.id=lp.grant_id "
                   "WHERE lp.id=e.subject_id AND g.grantor_id=" + player + ") ELSE EXISTS(SELECT 1 FROM rights_grant g WHERE g.id=e.subject_id AND g.grantor_id=" + player + ") END)"
                   // The same for television, music, remake and merchandise rights, where the player may also be the buyer.
                   " AND (e.kind NOT LIKE 'ancillary.%' OR CASE WHEN e.kind IN('ancillary.turn','ancillary.lapse') THEN EXISTS(SELECT 1 FROM ancillary_talk k WHERE "
                   "k.id=e.subject_id AND k.status='open' AND " + player + " IN(k.seller_id,k.buyer_id) AND e.payload_json='{\"revision\":'||(SELECT max(o.revision) "
                   "FROM ancillary_offer o WHERE o.talk_id=k.id)||'}') WHEN e.kind='ancillary.payment' THEN EXISTS(SELECT 1 FROM ancillary_payment ap JOIN ancillary_grant g "
                   "ON g.id=ap.grant_id WHERE ap.id=e.subject_id AND " + player + " IN(g.grantor_id,g.grantee_id)) WHEN e.kind='ancillary.monthly' THEN EXISTS(SELECT 1 FROM "
                   "ancillary_grant g WHERE g.grantor_id=" + player + " AND g.kind IN('music','merchandise') AND g.state='active') ELSE EXISTS(SELECT 1 FROM ancillary_grant g "
                   "WHERE g.id=e.subject_id AND " + player + " IN(g.grantor_id,g.grantee_id) AND (g.state IN('signed','active') OR e.kind='ancillary.remake')) END)"
                   // Crossovers: only the player's own talks and permissions.
                   " AND (e.kind NOT LIKE 'franchise.%' OR CASE WHEN e.kind='franchise.permit_end' THEN EXISTS(SELECT 1 FROM crossover_permit k WHERE k.id=e.subject_id AND "
                   "k.state='active' AND k.holder_id=" + player + ") ELSE EXISTS(SELECT 1 FROM crossover_talk k WHERE k.id=e.subject_id AND k.status='open' AND " + player +
                   " IN(k.owner_id,k.asker_id) AND e.payload_json='{\"revision\":'||(SELECT max(o.revision) FROM crossover_offer o WHERE o.talk_id=k.id)||'}') END)"
                   // Old films: only the player's own editions and the proposals made to the player.
                   " AND (e.kind NOT LIKE 'legacy.%' OR CASE e.kind WHEN 'legacy.edition_due' THEN EXISTS(SELECT 1 FROM edition_job j WHERE j.id=e.subject_id AND j.company_id=" + player +
                   ") WHEN 'legacy.proposal_lapse' THEN EXISTS(SELECT 1 FROM rerelease_proposal p WHERE p.id=e.subject_id AND p.status='open' AND p.owner_id=" + player + ") ELSE 0 END)"
                   // Every studio invites the public to its showcases; the daily news desk is nothing to wait for.
                   " AND (e.kind NOT LIKE 'media.%' OR (e.kind='media.showcase' AND EXISTS(SELECT 1 FROM showcase s WHERE s.id=e.subject_id AND s.status='planned')))";
        }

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

        /** Something about the person who last played a character in a finished film (`a` the appearance, `p` the person). */
        std::string last_performer(const std::string& character, const std::string& what, const std::string& more = "")
        {
            return "(SELECT " + what + " FROM character_appearance a JOIN movie mv ON mv.id=a.movie_id JOIN person p ON p.id=a.person_id WHERE a.character_id=" + character + " " + more +
                   " ORDER BY mv.created_at DESC,mv.id DESC LIMIT 1)";
        }

        /**
         * What one unit of a currency costs in another, as people quote it: "$1 = \xE2\x82\xB992.85", starting from the one that is worth more.
         * `rate` is the units of the home currency for one of the foreign currency; the text is NULL within one currency.
         */
        std::string rate_text(const std::string& rate, const std::string& foreign, const std::string& home)
        {
            auto line = [](const std::string& r, const std::string& one, const std::string& many)
            {
                return "printf('%s1 = %s%,.*f'," + one + ".symbol," + many + ".symbol,CASE WHEN " + r + ">=2 THEN 2 ELSE 4 END," + r + ")";
            };
            return "CASE WHEN " + foreign + ".code=" + home + ".code THEN NULL WHEN " + rate + ">=1 THEN " + line(rate, foreign, home) + " ELSE " + line("(1.0/" + rate + ")", home, foreign) + " END";
        }

        /** Minor units in one unit of a currency, as a real number. */
        std::string units_of(const std::string& currency)
        {
            return "(CASE " + currency + ".minor_scale WHEN 0 THEN 1.0 WHEN 1 THEN 10.0 WHEN 2 THEN 100.0 WHEN 3 THEN 1000.0 WHEN 4 THEN 10000.0 WHEN 5 THEN 100000.0 ELSE 1000000.0 END)";
        }

        /** What a dollar buys in a market at a time; careers without rates compare the price of a ticket instead (as load_market_money does). */
        std::string per_dollar(const std::string& market, const std::string& currency, const std::string& until)
        {
            return "COALESCE((SELECT x.per_dollar_micro*1.0 FROM exchange_rate x WHERE x.currency_code=" + currency + ".code AND x.at_minute<=" + until + " ORDER BY x.at_minute DESC LIMIT 1),"
                   "(SELECT y.avg_ticket_price_minor*1000000/" + units_of(currency) + " FROM market_snapshot y WHERE y.market_id=" + market + " AND y.at_minute<=" + until +
                   " ORDER BY y.at_minute DESC LIMIT 1))";
        }

        const char* const kHomeMoney = "JOIN company hco ON hco.id=(SELECT player_company_id FROM career WHERE id=1) JOIN currency hc ON hc.code=hco.operating_currency ";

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
                // Where a country lies never changes, so it is not stored; the invented ones of older careers have no continent.
                std::string continent = "CASE m.code";
                for (const application::career::MarketTemplate& t : application::career::curated_market_templates())
                {
                    continent += std::string(" WHEN '") + t.code + "' THEN '" + t.continent + "'";
                }
                continent += " END";
                q.select =
                    "m.id,m.code,m.name," + continent + " AS continent,m.currency_code,c.symbol AS currency_symbol,c.name AS currency_name,c.minor_scale,l.name AS language,"
                    "s.population,s.avg_ticket_price_minor,s.demand_index,s.inflation_bp,s.admissions_per_capita_milli,"
                    "s.at_minute AS snapshot_at," + rate_text("(" + per_dollar("hco.home_market_id", "hc", "s.at_minute") + "/" + per_dollar("m.id", "c", "s.at_minute") + ")", "c", "hc") +
                    " AS exchange_rate,"
                    "(SELECT count(*) FROM company co WHERE co.home_market_id=m.id) AS companies,"
                    "(SELECT count(*) FROM person p WHERE p.home_market_id=m.id) AS people";
                q.from =
                    "market m JOIN currency c ON c.code=m.currency_code JOIN language l ON l.code=m.language_code "
                    "JOIN market_snapshot s ON s.market_id=m.id AND s.at_minute=(SELECT max(at_minute) FROM market_snapshot x WHERE x.market_id=m.id) " + std::string(kHomeMoney);
                add_text_filter(q, "m.name", r.text);
                q.sorts = {{"id", "m.id"}, {"name", "m.name COLLATE NOCASE"}, {"continent", continent}, {"population", "s.population"},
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
                    "(SELECT f.id FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id WHERE x.project_id=pr.id) AS franchise_id,"
                    "(SELECT f.name FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id WHERE x.project_id=pr.id) AS franchise_name,"
                    "(SELECT x.relation FROM franchise_film x WHERE x.project_id=pr.id) AS relation,"
                    "(SELECT p.name FROM movie_credit mc JOIN person p ON p.id=mc.person_id WHERE mc.movie_id=mv.id AND mc.role_kind='director') AS director,"
                    "(SELECT p.name FROM movie_credit mc JOIN person p ON p.id=mc.person_id WHERE mc.movie_id=mv.id AND mc.role_kind='lead_actor' AND mc.billing_order=1) AS lead_actor";
                q.from =
                    "movie mv JOIN project pr ON pr.id=mv.project_id JOIN company co ON co.id=pr.lead_company_id "
                    "JOIN genre g ON g.code=mv.genre_code LEFT JOIN public_release hr ON hr.movie_id=mv.id "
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
                    "hr.gross_minor,hr.currency_code,hr.audience_score,"
                    "(SELECT group_concat(c.name, ', ') FROM character_appearance a JOIN story_character c ON c.id=a.character_id WHERE a.movie_id=mv.id AND a.person_id=mc.person_id) AS character_name";
                q.from =
                    "movie_credit mc JOIN movie mv ON mv.id=mc.movie_id JOIN project pr ON pr.id=mv.project_id "
                    "JOIN company co ON co.id=pr.lead_company_id LEFT JOIN public_release hr ON hr.movie_id=mv.id";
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
                    "i.id,i.kind,i.created_at,i.title,i.body,i.read_at,i.payload_json,d.id AS decision_id,d.status AS decision_status,"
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
                q.select = "e.id,e.due_minute,e.kind,e.priority,e.sequence,CASE WHEN e.kind='media.showcase' THEN (SELECT co.name||': '||s.name FROM showcase s JOIN company co ON co.id=s.company_id "
                           "WHERE s.id=e.subject_id) END AS detail";
                q.from = "scheduled_event e";
                q.where.push_back("e.state='pending'");
                q.where.push_back(visible_event(player));
                q.sorts = {{"due", "e.due_minute"}};
                q.default_sort = "due";
                q.tiebreak = "e.priority,e.sequence";
                return true;
            }
            if (r.kind == "market_history")
            {
                if (r.entity_id <= 0) return fail(error_message, "market_history requires entity_id (market).");
                q.select = "s.at_minute AS snapshot_at,s.population,s.avg_ticket_price_minor,s.demand_index,s.inflation_bp,s.admissions_per_capita_milli," +
                           rate_text("(" + per_dollar("hco.home_market_id", "hc", "s.at_minute") + "/" + per_dollar("s.market_id", "c", "s.at_minute") + ")", "c", "hc") + " AS exchange_rate";
                q.from = "market_snapshot s JOIN market m ON m.id=s.market_id JOIN currency c ON c.code=m.currency_code " + std::string(kHomeMoney);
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
                    "pl.cancelled_at,pl.origin_kind,(SELECT om.title FROM remake_project rr JOIN movie om ON om.id=rr.source_movie_id WHERE rr.project_id=pr.id) AS remake_of,"
                    "(SELECT f.id FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id WHERE x.project_id=pr.id) AS franchise_id,"
                    "(SELECT f.name FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id WHERE x.project_id=pr.id) AS franchise_name,"
                    "(SELECT x.relation FROM franchise_film x WHERE x.project_id=pr.id) AS relation,"
                    "(SELECT x.id FROM franchise_film x WHERE x.project_id=pr.id) AS film_id,"
                    "(SELECT COALESCE(bp.working_title,b.title) FROM franchise_film x JOIN franchise_film b ON b.id=x.follows_id LEFT JOIN project bp ON bp.id=b.project_id WHERE x.project_id=pr.id) AS follows_title,"
                    "(SELECT f.name FROM franchise_film x JOIN franchise f ON f.id=x.partner_id WHERE x.project_id=pr.id) AS partner_name,"
                    "(SELECT COALESCE(tp.working_title,t.title) FROM franchise_teaser z JOIN franchise_film t ON t.id=z.film_id LEFT JOIN project tp ON tp.id=t.project_id WHERE z.project_id=pr.id) AS teases_title,"
                    "pl.logline,pl.revisions_requested,pl.draft_due,pl.incidents,pl.announced_at,pl.trailer_at,"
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
                    "(SELECT f.id FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id WHERE x.project_id=pr.id) AS franchise_id,"
                    "(SELECT f.name FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id WHERE x.project_id=pr.id) AS franchise_name,"
                    "(SELECT x.relation FROM franchise_film x WHERE x.project_id=pr.id) AS relation,"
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
                    "o.fee_minor AS offer_fee_minor,o.created_at AS offered_at,ch.character_id,sc.name AS character_name," +
                    last_performer("ch.character_id", "a.person_id", "AND mv.project_id<>ro.project_id") + " AS performer_id," +
                    last_performer("ch.character_id", "p.name", "AND mv.project_id<>ro.project_id") + " AS performer_name";
                q.from = "project_role ro JOIN project pr ON pr.id=ro.project_id "
                         "LEFT JOIN talent_contract k ON k.project_role_id=ro.id AND k.status<>'terminated' "
                         "LEFT JOIN talent_offer o ON o.project_role_id=ro.id AND o.status='pending' "
                         "LEFT JOIN project_character ch ON ch.project_role_id=ro.id LEFT JOIN story_character sc ON sc.id=ch.character_id";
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
            // ---------------------------------------------------------------- T4 release and box office read models
            // Box office (tickets, admissions, grosses, screens, audience scores) is public, as the trade
            // press reports it. Producer receipts, costs, verdicts, audience-interest estimates, terms and
            // settlements are shown for the player's own releases only. Hidden quality never appears.
            const std::string own_run = "r.producer_id=" + player;
            const std::string now = "(SELECT current_minute FROM career WHERE id=1)";
            if (r.kind == "releases")
            {
                q.select =
                    "r.id,r.project_id,r.movie_id,mv.title,g.name AS genre_name,r.producer_id,co.name AS producer_name,(" + own_run + ") AS is_mine,"
                    "r.kind AS run_kind,(SELECT x.name FROM marathon x WHERE x.id=r.marathon_id) AS marathon_name,r.status,r.release_at,r.booking_opens_at,r.planned_at,r.ended_at,co.operating_currency AS producer_currency,"
                    "(SELECT count(*) FROM release_market m WHERE m.run_id=r.id) AS markets,"
                    "(SELECT COALESCE(sum(m.admissions_total),0) FROM release_market m WHERE m.run_id=r.id) AS admissions,"
                    "CASE WHEN " + own_run + " THEN r.producer_receipts_minor END AS receipts_minor,"
                    "CASE WHEN " + own_run + " THEN r.costs_minor END AS costs_minor,"
                    "CASE WHEN " + own_run + " THEN r.verdict END AS verdict,"
                    "(SELECT max(t.test_only) FROM distribution_terms t JOIN distribution_contract k ON k.id=t.contract_id WHERE k.run_id=r.id) AS terms_test_only";
                q.from = "release_run r JOIN movie mv ON mv.id=r.movie_id JOIN genre g ON g.code=mv.genre_code JOIN company co ON co.id=r.producer_id";
                if (r.role == "mine") q.where.push_back(own_run);
                else if (r.role == "active") q.where.push_back("r.status IN('planned','booking','playing')");
                else if (r.role == "mine_active") q.where.push_back(own_run + " AND r.status IN('planned','booking','playing')");
                else if (!r.role.empty()) add_text_param_filter(q, "r.status=?", r.role);
                if (r.entity_id > 0) add_int_filter(q, "r.project_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "EXISTS(SELECT 1 FROM release_market m WHERE m.run_id=r.id AND m.market_id=?)", r.market_id);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"release", "r.release_at"}, {"admissions", "admissions"}, {"title", "mv.title COLLATE NOCASE"}};
                q.default_sort = "release";
                q.default_ascending = false;
                q.tiebreak = "r.id DESC";
                return true;
            }
            if (r.kind == "release_markets")
            {
                const std::string screens_now =
                    "(SELECT COALESCE(sum(p.screens),0) FROM programme_week p JOIN exhibition_agreement a ON a.id=p.agreement_id WHERE a.run_id=rm.run_id "
                    "AND a.contract_id=rm.contract_id AND p.week_start=(SELECT max(p2.week_start) FROM programme_week p2 WHERE p2.agreement_id=p.agreement_id "
                    "AND p2.week_start<=" + now + "))";
                const std::string latest_terms = "FROM distribution_terms t WHERE t.contract_id=rm.contract_id ORDER BY t.revision DESC LIMIT 1";
                q.select =
                    "rm.run_id,rm.market_id,mk.code AS market_code,mk.name AS market_name,mk.currency_code,cu.symbol AS currency_symbol,cu.minor_scale,"
                    "k.distributor_id,d.name AS distributor_name,rm.status,rm.admissions_total,rm.gross_total_minor,"
                    "CASE WHEN rm.wom IS NULL THEN NULL ELSE rm.wom/100 END AS audience_score,rm.ended_at," + screens_now + " AS screens,"
                    "CASE WHEN " + own_run + " THEN rm.awareness END AS awareness,"
                    "CASE WHEN " + own_run + " THEN rm.anticipation END AS anticipation,"
                    "CASE WHEN " + own_run + " THEN rm.interest_bp END AS interest_bp,"
                    "CASE WHEN " + own_run + " THEN (SELECT t.policy_code " + latest_terms + ") END AS policy_code,"
                    "CASE WHEN " + own_run + " THEN (SELECT t.test_only " + latest_terms + ") END AS test_only,"
                    "CASE WHEN " + own_run + " THEN (SELECT t.exhibitor_bp " + latest_terms + ") END AS exhibitor_bp,"
                    "CASE WHEN " + own_run + " THEN (SELECT t.distributor_bp " + latest_terms + ") END AS distributor_bp,"
                    "(SELECT x.ticket_tax_bp FROM market_exhibition x WHERE x.market_id=rm.market_id) AS ticket_tax_bp";
                q.from = "release_market rm JOIN release_run r ON r.id=rm.run_id JOIN market mk ON mk.id=rm.market_id JOIN currency cu ON cu.code=mk.currency_code "
                         "JOIN distribution_contract k ON k.id=rm.contract_id JOIN company d ON d.id=k.distributor_id";
                if (r.entity_id > 0) add_int_filter(q, "rm.run_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "rm.market_id=?", r.market_id);
                q.sorts = {{"market", "mk.id"}, {"admissions", "rm.admissions_total"}};
                q.default_sort = "market";
                q.tiebreak = "rm.run_id";
                return true;
            }
            if (r.kind == "box_office_daily" || r.kind == "cinebook")
            {
                q.select =
                    "d.run_id,d.market_id,mk.code AS market_code,mk.currency_code,mv.title,d.day AS played_at,(d.day-r.release_at)/1440+1 AS day_of_release,d.shows,d.capacity,d.sold,"
                    "d.cancelled,d.capacity-d.sold AS seats_left,d.price_minor,d.gross_minor,d.refunded_minor,d.admissions,d.sold_out_shows,"
                    "d.premium_gross_minor,(d.recognized_at IS NOT NULL) AS final,CASE WHEN d.capacity>0 THEN d.sold*10000/d.capacity ELSE 0 END AS occupancy_bp";
                // One row per day: a day's formats add up, each ticket in exactly one of them.
                q.from = "(SELECT run_id,market_id,day,sum(shows) AS shows,sum(capacity) AS capacity,sum(sold) AS sold,sum(cancelled) AS cancelled,"
                         "min(price_minor) AS price_minor,sum(gross_minor) AS gross_minor,sum(refunded_minor) AS refunded_minor,sum(admissions) AS admissions,"
                         "sum(sold_out_shows) AS sold_out_shows,min(recognized_at) AS recognized_at,sum(CASE WHEN format<>'2d' THEN gross_minor ELSE 0 END) "
                         "AS premium_gross_minor FROM show_day GROUP BY run_id,market_id,day) d JOIN release_run r ON r.id=d.run_id JOIN market mk ON mk.id=d.market_id JOIN movie mv ON mv.id=r.movie_id";
                if (r.entity_id > 0) add_int_filter(q, "d.run_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "d.market_id=?", r.market_id);
                if (r.kind == "cinebook") q.where.push_back("d.recognized_at IS NULL");
                else if (r.role == "final") q.where.push_back("d.recognized_at IS NOT NULL");
                q.sorts = {{"day", "d.day"}};
                q.default_sort = "day";
                q.default_ascending = r.kind == "cinebook";
                q.tiebreak = "d.market_id";
                return true;
            }
            if (r.kind == "cinebook_hourly")
            {
                q.select = "h.run_id,h.market_id,mk.code AS market_code,mk.currency_code,h.hour_at,h.sold,h.cancelled,h.gross_minor,h.refunded_minor";
                q.from = "(SELECT run_id,market_id,hour_at,sum(sold) AS sold,sum(cancelled) AS cancelled,sum(gross_minor) AS gross_minor,"
                         "sum(refunded_minor) AS refunded_minor FROM booking_hour GROUP BY run_id,market_id,hour_at) h JOIN market mk ON mk.id=h.market_id";
                // The daily tick books a whole day at once; CineBook reveals each hour only once it has passed.
                q.where.push_back("h.hour_at<" + now);
                if (r.entity_id > 0) add_int_filter(q, "h.run_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "h.market_id=?", r.market_id);
                q.sorts = {{"hour", "h.hour_at"}};
                q.default_sort = "hour";
                q.tiebreak = "h.market_id";
                return true;
            }
            if (r.kind == "box_office_chart")
            {
                std::int64_t market = r.market_id;
                if (market <= 0 && !player_home_market(conn, market)) return fail(error_message, conn.last_error());
                std::int64_t end = r.entity_id;
                if (end <= 0)
                {
                    const std::string sql = "SELECT COALESCE(max(day),-1) FROM show_day WHERE market_id=" + std::to_string(market) + " AND recognized_at IS NOT NULL;";
                    if (!conn.query_int64(sql.c_str(), end)) return fail(error_message, conn.last_error());
                }
                const std::string from_day = std::to_string(end - 6 * core::calendar::kCalMinutesPerDay), to_day = std::to_string(end);
                const std::string window = "s.run_id=rm.run_id AND s.market_id=rm.market_id AND s.recognized_at IS NOT NULL AND s.day BETWEEN " + from_day +
                                           " AND " + to_day;
                q.select =
                    "rm.run_id,r.project_id,r.movie_id,mv.title,r.kind AS run_kind,co.name AS producer_name,(" + own_run + ") AS is_mine,d.name AS distributor_name,rm.market_id,"
                    "(SELECT x.currency_code FROM market x WHERE x.id=rm.market_id) AS currency_code,"
                    "r.release_at," + from_day + " AS week_from," + to_day + " AS week_until,(" + to_day + "-r.release_at)/1440+1 AS days_in_release,"
                    "(SELECT COALESCE(sum(s.gross_minor),0) FROM show_day s WHERE " + window + ") AS week_gross_minor,"
                    "(SELECT COALESCE(sum(s.admissions),0) FROM show_day s WHERE " + window + ") AS week_admissions,"
                    "(SELECT COALESCE(max(n),0) FROM (SELECT sum(s.shows) AS n FROM show_day s WHERE " + window + " GROUP BY s.day)) AS shows_per_day,"
                    "rm.gross_total_minor AS total_gross_minor,rm.admissions_total AS total_admissions,"
                    "CASE WHEN rm.wom IS NULL THEN NULL ELSE rm.wom/100 END AS audience_score";
                q.from = "release_market rm JOIN release_run r ON r.id=rm.run_id JOIN movie mv ON mv.id=r.movie_id JOIN company co ON co.id=r.producer_id "
                         "JOIN distribution_contract k ON k.id=rm.contract_id JOIN company d ON d.id=k.distributor_id";
                add_int_filter(q, "rm.market_id=?", market);
                q.where.push_back("EXISTS(SELECT 1 FROM show_day s WHERE " + window + ")");
                q.sorts = {{"week_gross", "week_gross_minor"}, {"total_gross", "rm.gross_total_minor"}, {"admissions", "week_admissions"}};
                q.default_sort = "week_gross";
                q.default_ascending = false;
                q.tiebreak = "rm.run_id";
                return true;
            }
            if (r.kind == "settlements")
            {
                q.select =
                    "s.id,s.contract_id,k.run_id,mv.title,k.market_id,mk.code AS market_code,d.name AS distributor_name,s.period_from,"
                    "s.period_to AS period_until,s.currency_code,s.admissions,s.gross_minor,s.tax_minor,s.net_minor,s.exhibitor_minor,s.distributor_minor,"
                    "s.producer_minor,s.producer_currency,s.fx_numerator,s.fx_denominator,s.producer_home_minor,s.settled_at,t.revision AS terms_revision,"
                    "t.policy_code,t.test_only,t.exhibitor_bp,t.distributor_bp," + rate_text("(s.fx_numerator*1.0/s.fx_denominator*" + units_of("fc") + "/" + units_of("pc") + ")", "fc", "pc") +
                    " AS exchange_rate";
                q.from = "settlement s JOIN currency fc ON fc.code=s.currency_code JOIN currency pc ON pc.code=s.producer_currency "
                         "JOIN distribution_contract k ON k.id=s.contract_id JOIN release_run r ON r.id=k.run_id JOIN movie mv ON mv.id=r.movie_id "
                         "JOIN market mk ON mk.id=k.market_id JOIN company d ON d.id=k.distributor_id JOIN distribution_terms t ON t.id=s.terms_id";
                q.where.push_back("k.producer_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "k.run_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "k.market_id=?", r.market_id);
                q.sorts = {{"settled", "s.settled_at"}, {"period", "s.period_from"}};
                q.default_sort = "period";
                q.default_ascending = false;
                q.tiebreak = "s.id DESC";
                return true;
            }
            if (r.kind == "circuits")
            {
                q.select =
                    "ci.id,ci.name,ci.exhibitor_id,co.name AS exhibitor_name,co.reputation,ci.market_id,mk.code AS market_code,mk.name AS market_name,"
                    "ci.venues,ci.screens,ci.avg_seats,ci.screens*ci.avg_seats AS seats,(SELECT COALESCE(sum(cf.screens),0) FROM circuit_format cf "
                    "WHERE cf.circuit_id=ci.id AND cf.effective_from=(SELECT max(y.effective_from) FROM circuit_format y WHERE y.circuit_id=cf.circuit_id "
                    "AND y.format_code=cf.format_code AND y.effective_from<=" + now + ")) AS premium_screens,"
                    "(SELECT count(DISTINCT a.run_id) FROM exhibition_agreement a WHERE a.circuit_id=ci.id AND a.status='active') AS films_showing";
                q.from = "cinema_circuit ci JOIN company co ON co.id=ci.exhibitor_id JOIN market mk ON mk.id=ci.market_id";
                if (r.market_id > 0) add_int_filter(q, "ci.market_id=?", r.market_id);
                add_text_filter(q, "ci.name", r.text);
                q.sorts = {{"screens", "ci.screens"}, {"name", "ci.name COLLATE NOCASE"}};
                q.default_sort = "screens";
                q.default_ascending = false;
                q.tiebreak = "ci.id";
                return true;
            }
            if (r.kind == "programme")
            {
                q.select =
                    "a.id AS agreement_id,a.run_id,ci.id AS circuit_id,ci.name AS circuit_name,co.name AS exhibitor_name,mk.code AS market_code,"
                    "p.week_start AS week_from,p.format,sf.name AS format_name,p.screens,p.shows_per_day,p.seats_per_day,ci.screens AS circuit_screens";
                q.from = "programme_week p JOIN screen_format sf ON sf.code=p.format JOIN exhibition_agreement a ON a.id=p.agreement_id JOIN cinema_circuit ci ON ci.id=a.circuit_id "
                         "JOIN company co ON co.id=ci.exhibitor_id JOIN market mk ON mk.id=ci.market_id";
                if (r.entity_id > 0) add_int_filter(q, "a.run_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "ci.market_id=?", r.market_id);
                q.sorts = {{"week", "p.week_start"}, {"screens", "p.screens"}};
                q.default_sort = "week";
                q.default_ascending = false;
                q.tiebreak = "ci.id,sf.position";
                return true;
            }
            if (r.kind == "distributors")
            {
                q.select =
                    "co.id,co.name,co.reputation,mk.id AS market_id,mk.code AS market_code,mk.name AS market_name,"
                    "(SELECT count(*) FROM distribution_contract k WHERE k.distributor_id=co.id AND k.status IN('signed','active')) AS active_contracts,"
                    "(SELECT count(*) FROM distribution_contract k WHERE k.distributor_id=co.id) AS releases_handled";
                q.from = "company co JOIN company_role cr ON cr.company_id=co.id AND cr.role='distributor' JOIN market mk ON mk.id=co.home_market_id";
                q.where.push_back("co.status='active' AND co.is_player=0");
                if (r.market_id > 0) add_int_filter(q, "co.home_market_id=?", r.market_id);
                add_text_filter(q, "co.name", r.text);
                q.sorts = {{"reputation", "co.reputation"}, {"name", "co.name COLLATE NOCASE"}};
                q.default_sort = "reputation";
                q.default_ascending = false;
                q.tiebreak = "co.id";
                return true;
            }
            if (r.kind == "release_calendar")
            {
                q.select =
                    "rm.run_id,r.project_id,r.movie_id,r.release_at,r.booking_opens_at,mv.title,r.kind AS run_kind,g.name AS genre_name,co.name AS studio_name,(" + own_run + ") AS is_mine,"
                    "rm.market_id,mk.code AS market_code,mk.name AS market_name,rm.status,d.name AS distributor_name";
                q.from = "release_market rm JOIN release_run r ON r.id=rm.run_id JOIN movie mv ON mv.id=r.movie_id JOIN genre g ON g.code=mv.genre_code "
                         "JOIN company co ON co.id=r.producer_id JOIN market mk ON mk.id=rm.market_id JOIN distribution_contract k ON k.id=rm.contract_id "
                         "JOIN company d ON d.id=k.distributor_id";
                q.where.push_back("r.status IN('planned','booking','playing') AND rm.status<>'cancelled'");
                if (r.market_id > 0) add_int_filter(q, "rm.market_id=?", r.market_id);
                q.sorts = {{"release", "r.release_at"}};
                q.default_sort = "release";
                q.tiebreak = "rm.run_id,rm.market_id";
                return true;
            }
            // ---------------------------------------------------------------- T6.1 premium formats
            // Formats, screens, prices and a film's approved versions are public. A studio's rentals, fees and
            // unfinished masters are its own business and shown only to the player for its own films.
            const std::string network_now =
                "cf.effective_from=(SELECT max(y.effective_from) FROM circuit_format y WHERE y.circuit_id=cf.circuit_id AND y.format_code=cf.format_code "
                "AND y.effective_from<=" + now + ")";
            if (r.kind == "formats")
            {
                q.select =
                    "sf.code,sf.name,sf.description,sf.position,co.id AS partner_id,co.name AS partner_name,co.reputation AS partner_reputation,"
                    "(fp.available_from<=" + now + ") AS launched,"
                    "(SELECT COALESCE(sum(cf.screens),0) FROM circuit_format cf WHERE cf.format_code=sf.code AND " + network_now + ") AS screens,"
                    "(SELECT count(*) FROM movie_version v WHERE v.format=sf.code) AS masters,"
                    "(SELECT count(*) FROM movie_version v JOIN release_run r ON r.movie_id=v.movie_id WHERE v.format=sf.code AND r.status IN('booking','playing')) "
                    "AS showing_now";
                q.from = "screen_format sf JOIN format_partner fp ON fp.format_code=sf.code JOIN company co ON co.id=fp.company_id";
                q.where.push_back("sf.kind='premium'");
                add_text_filter(q, "sf.name", r.text);
                q.sorts = {{"position", "sf.position"}, {"screens", "screens"}, {"name", "sf.name COLLATE NOCASE"}};
                q.default_sort = "position";
                q.tiebreak = "sf.code";
                return true;
            }
            if (r.kind == "format_networks")
            {
                q.select =
                    "mf.market_id,mk.code AS market_code,mk.name AS market_name,sf.code,sf.name,sf.position,mf.price_bp,mf.appetite_bp,mk.currency_code,"
                    "(SELECT s.avg_ticket_price_minor*mf.price_bp/10000 FROM market_snapshot s WHERE s.market_id=mf.market_id ORDER BY s.at_minute DESC LIMIT 1) "
                    "AS ticket_price_minor,"
                    "(SELECT COALESCE(sum(cf.screens),0) FROM circuit_format cf JOIN cinema_circuit ci ON ci.id=cf.circuit_id WHERE ci.market_id=mf.market_id "
                    "AND cf.format_code=mf.format_code AND " + network_now + ") AS screens,"
                    "(SELECT count(DISTINCT r.id) FROM movie_version v JOIN release_run r ON r.movie_id=v.movie_id JOIN release_market rm ON rm.run_id=r.id "
                    "WHERE v.format=mf.format_code AND rm.market_id=mf.market_id AND rm.status IN('planned','booking','playing')) AS films_booked,"
                    "(fp.available_from<=" + now + ") AS launched";
                q.from = "market_format mf JOIN market mk ON mk.id=mf.market_id JOIN screen_format sf ON sf.code=mf.format_code "
                         "JOIN format_partner fp ON fp.format_code=mf.format_code";
                if (r.market_id > 0) add_int_filter(q, "mf.market_id=?", r.market_id);
                if (!r.role.empty()) add_text_param_filter(q, "mf.format_code=?", r.role);
                q.sorts = {{"position", "sf.position"}, {"screens", "screens"}, {"market", "mf.market_id"}};
                q.default_sort = "position";
                q.tiebreak = "mf.market_id";
                return true;
            }
            if (r.kind == "box_office_formats")
            {
                // Recognised receipts per format; a run's rows add up to its gross in that market.
                q.select =
                    "d.run_id,r.project_id,r.movie_id,mv.title,co.name AS producer_name,(" + own_run + ") AS is_mine,d.market_id,mk.code AS market_code,"
                    "mk.currency_code,sf.code,sf.name,sf.position,d.shows,d.capacity,d.sold,d.admissions,d.gross_minor,d.days,"
                    "CASE WHEN d.capacity>0 THEN d.sold*10000/d.capacity ELSE 0 END AS occupancy_bp,"
                    "CASE WHEN rm.gross_total_minor>0 THEN d.gross_minor*100/rm.gross_total_minor ELSE 0 END AS share_pct,"
                    "(SELECT v.presentation/100 FROM movie_version v WHERE v.movie_id=r.movie_id AND v.format=d.format) AS rating";
                q.from = "(SELECT run_id,market_id,format,count(*) AS days,sum(shows) AS shows,sum(capacity) AS capacity,sum(sold) AS sold,"
                         "sum(admissions) AS admissions,sum(gross_minor) AS gross_minor FROM show_day WHERE recognized_at IS NOT NULL "
                         "GROUP BY run_id,market_id,format) d JOIN release_run r ON r.id=d.run_id JOIN release_market rm ON rm.run_id=d.run_id "
                         "AND rm.market_id=d.market_id JOIN movie mv ON mv.id=r.movie_id JOIN company co ON co.id=r.producer_id "
                         "JOIN market mk ON mk.id=d.market_id JOIN screen_format sf ON sf.code=d.format";
                if (r.entity_id > 0) add_int_filter(q, "d.run_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "d.market_id=?", r.market_id);
                if (r.role == "premium") q.where.push_back("sf.kind='premium'");
                else if (!r.role.empty()) add_text_param_filter(q, "sf.code=?", r.role);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"position", "sf.position"}, {"gross", "d.gross_minor"}, {"admissions", "d.admissions"}, {"title", "mv.title COLLATE NOCASE"}};
                q.default_sort = "position";
                q.tiebreak = "d.market_id,d.run_id";
                return true;
            }
            if (r.kind == "movie_versions")
            {
                // What people will think of a recut film stays unknown until they have seen it.
                q.select =
                    "v.id,v.movie_id,mv.project_id,mv.title,sf.code,sf.name,sf.position,v.method,v.edition,v.approved_at,v.runtime_minutes,l.name AS language_name,"
                    "CASE WHEN v.method<>'recut' THEN v.presentation/100 END AS rating";
                q.from = "movie_version v JOIN movie mv ON mv.id=v.movie_id JOIN screen_format sf ON sf.code=v.format JOIN language l ON l.code=v.language_code";
                if (r.entity_id > 0) add_int_filter(q, "v.movie_id=?", r.entity_id);
                if (!r.role.empty()) add_text_param_filter(q, "sf.code=?", r.role);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"position", "sf.position"}, {"approved", "v.approved_at"}, {"rating", "CASE WHEN v.method<>'recut' THEN v.presentation END"}};
                q.default_sort = "position";
                q.tiebreak = "v.id";
                return true;
            }
            if (r.kind == "mastering_jobs")
            {
                q.select =
                    "j.id,j.project_id,j.movie_id,mv.title,sf.code,sf.name,co.name AS partner_name,j.method,j.state,j.ordered_at,j.starts_at,j.due_at,j.reworks,"
                    "j.cost_minor,a.licence_minor,j.cost_minor+a.licence_minor AS total_minor,j.currency_code,"
                    "(SELECT v.presentation/100 FROM movie_version v WHERE v.id=j.output_version_id) AS rating";
                q.from = "mastering_job j JOIN technology_agreement a ON a.id=j.agreement_id JOIN movie mv ON mv.id=j.movie_id "
                         "JOIN screen_format sf ON sf.code=j.format_code JOIN company co ON co.id=j.partner_id";
                q.where.push_back("a.licensee_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "j.project_id=?", r.entity_id);
                if (!r.role.empty()) add_text_param_filter(q, "j.state=?", r.role);
                q.sorts = {{"due", "j.due_at"}, {"ordered", "j.ordered_at"}};
                q.default_sort = "due";
                q.default_ascending = false;
                q.tiebreak = "j.id DESC";
                return true;
            }
            // ---------------------------------------------------------------- T6.5 re-releases and legacy
            // Public: every run with its tickets, lifetime totals, editions, and films everybody talks about.
            // Private to the owner: how curious a market is, costs and receipts, work in progress and proposals.
            if (r.kind == "library")
            {
                q.select =
                    "mv.id AS movie_id,mv.project_id,mv.title,g.name AS genre_name,p.stage,h.released_at,h.audience_score,"
                    "(" + now + "-h.released_at)/525600 AS years,"
                    "(SELECT COALESCE(sum(x.admissions),0) FROM movie_market_run x WHERE x.movie_id=mv.id) AS lifetime_admissions,"
                    "(SELECT COALESCE(sum(x.admissions),0) FROM movie_market_run x WHERE x.movie_id=mv.id AND x.kind='re_release') AS return_admissions,"
                    "(SELECT count(*) FROM release_run r2 WHERE r2.movie_id=mv.id AND r2.kind='re_release' AND r2.status IN('playing','completed')) AS returns,"
                    "(SELECT max(x.opened_at) FROM movie_market_run x WHERE x.movie_id=mv.id) AS last_opened_at,"
                    "(SELECT r2.id FROM release_run r2 WHERE r2.movie_id=mv.id AND r2.status IN('planned','booking','playing')) AS active_run_id,"
                    "(SELECT r2.status FROM release_run r2 WHERE r2.movie_id=mv.id AND r2.status IN('planned','booking','playing')) AS active_status,"
                    "(SELECT r2.release_at FROM release_run r2 WHERE r2.movie_id=mv.id AND r2.status IN('planned','booking','playing')) AS active_release_at,"
                    "(SELECT count(*) FROM movie_version v WHERE v.movie_id=mv.id AND v.method<>'original') AS editions,"
                    "(SELECT count(*) FROM edition_job j WHERE j.movie_id=mv.id AND j.state='active') AS editions_due,"
                    "(SELECT count(*) FROM viral_moment t WHERE t.movie_id=mv.id AND t.at_minute>" + now + "-172800) AS talked_about,"
                    "(SELECT count(*) FROM rerelease_proposal o WHERE o.movie_id=mv.id AND o.status='open') AS open_proposals,"
                    "f.id AS franchise_id,f.name AS franchise_name";
                q.from = "movie mv JOIN project p ON p.id=mv.project_id JOIN genre g ON g.code=mv.genre_code JOIN public_release h ON h.movie_id=mv.id "
                         "LEFT JOIN franchise_film x ON x.project_id=p.id LEFT JOIN franchise f ON f.id=x.franchise_id";
                q.where.push_back("p.lead_company_id=" + player + " AND p.stage IN('released','catalogue')");
                if (r.entity_id > 0) add_int_filter(q, "mv.id=?", r.entity_id);
                if (r.role == "resting") q.where.push_back("p.stage='catalogue' AND NOT EXISTS(SELECT 1 FROM release_run r2 WHERE r2.movie_id=mv.id AND r2.status IN('planned','booking','playing'))");
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"released", "h.released_at"}, {"admissions", "lifetime_admissions"}, {"score", "h.audience_score"}, {"title", "mv.title COLLATE NOCASE"}};
                q.default_sort = "released";
                q.default_ascending = false;
                q.tiebreak = "mv.id";
                return true;
            }
            if (r.kind == "movie_runs")
            {
                if (r.entity_id <= 0) return fail(error_message, "movie_runs requires entity_id (movie).");
                q.select =
                    "x.run_id,x.kind AS run_kind,x.market_id,mk.code AS market_code,mk.name AS market_name,x.opened_at,x.status,x.admissions,x.gross_minor,x.currency_code,"
                    // What was shown, in one word: the first run, a return, or a return with a new edition.
                    "COALESCE((SELECT NULLIF(v.edition,'original') FROM release_run r2 JOIN movie_version v ON v.id=r2.version_id WHERE r2.id=x.run_id),x.kind) AS showing,"
                    "(SELECT v.edition FROM release_run r2 JOIN movie_version v ON v.id=r2.version_id WHERE r2.id=x.run_id) AS edition,"
                    "(SELECT m.name FROM release_run r2 JOIN marathon m ON m.id=r2.marathon_id WHERE r2.id=x.run_id) AS marathon_name";
                q.from = "movie_market_run x JOIN market mk ON mk.id=x.market_id";
                add_int_filter(q, "x.movie_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "x.market_id=?", r.market_id);
                q.sorts = {{"opened", "x.opened_at"}, {"admissions", "x.admissions"}};
                q.default_sort = "opened";
                q.default_ascending = false;
                q.tiebreak = "x.admissions DESC,x.market_id";
                return true;
            }
            if (r.kind == "movie_lifetime")
            {
                // Summed from the runs every time, so a total can never drift from its parts.
                if (r.entity_id <= 0) return fail(error_message, "movie_lifetime requires entity_id (movie).");
                q.select =
                    "x.market_id,mk.code AS market_code,mk.name AS market_name,mk.currency_code,x.runs,x.first_opened_at,x.first_admissions,x.first_gross_minor,"
                    "x.return_admissions,x.return_gross_minor,x.first_admissions+x.return_admissions AS lifetime_admissions,x.first_gross_minor+x.return_gross_minor AS lifetime_gross_minor";
                q.from =
                    "(SELECT movie_id,market_id,count(*) AS runs,min(opened_at) AS first_opened_at,sum(CASE kind WHEN 'original' THEN admissions ELSE 0 END) AS first_admissions,"
                    "sum(CASE kind WHEN 'original' THEN gross_minor ELSE 0 END) AS first_gross_minor,sum(CASE kind WHEN 'original' THEN 0 ELSE admissions END) AS return_admissions,"
                    "sum(CASE kind WHEN 'original' THEN 0 ELSE gross_minor END) AS return_gross_minor FROM movie_market_run GROUP BY movie_id,market_id) x JOIN market mk ON mk.id=x.market_id";
                add_int_filter(q, "x.movie_id=?", r.entity_id);
                q.sorts = {{"admissions", "lifetime_admissions"}, {"market", "x.market_id"}};
                q.default_sort = "admissions";
                q.default_ascending = false;
                q.tiebreak = "x.market_id";
                return true;
            }
            if (r.kind == "all_time")
            {
                std::int64_t market = r.market_id;
                if (market <= 0 && !player_home_market(conn, market)) return fail(error_message, conn.last_error());
                q.select =
                    "x.movie_id,mv.title,co.id AS studio_id,co.name AS studio_name,(co.id=" + player + ") AS is_mine,g.name AS genre_name,x.market_id,mk.currency_code,x.runs,x.first_opened_at,"
                    "x.admissions AS lifetime_admissions,x.gross_minor AS lifetime_gross_minor,x.return_admissions,"
                    "(SELECT h.audience_score FROM public_release h WHERE h.movie_id=x.movie_id) AS audience_score";
                q.from =
                    "(SELECT movie_id,market_id,count(*) AS runs,min(opened_at) AS first_opened_at,sum(admissions) AS admissions,sum(gross_minor) AS gross_minor,"
                    "sum(CASE kind WHEN 'original' THEN 0 ELSE admissions END) AS return_admissions FROM movie_market_run WHERE market_id=" + std::to_string(market) +
                    " GROUP BY movie_id) x JOIN movie mv ON mv.id=x.movie_id JOIN genre g ON g.code=mv.genre_code JOIN project p ON p.id=mv.project_id JOIN company co ON co.id=p.lead_company_id "
                    "JOIN market mk ON mk.id=x.market_id";
                if (r.role == "mine") q.where.push_back("co.id=" + player);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"admissions", "x.admissions"}, {"gross", "x.gross_minor"}, {"returned", "x.return_admissions"}};
                q.default_sort = "admissions";
                q.default_ascending = false;
                q.tiebreak = "x.movie_id";
                return true;
            }
            if (r.kind == "rereleases")
            {
                q.select =
                    "r.id AS run_id,r.movie_id,r.project_id,mv.title,co.id AS studio_id,co.name AS studio_name,(" + own_run + ") AS is_mine,r.status,r.release_at,r.ended_at,v.edition,"
                    "(SELECT m.name FROM marathon m WHERE m.id=r.marathon_id) AS marathon_name,"
                    "(SELECT group_concat(nm.name, ', ' ORDER BY nm.id) FROM release_market rm JOIN market nm ON nm.id=rm.market_id WHERE rm.run_id=r.id) AS market_names,"
                    "(SELECT COALESCE(sum(rm.admissions_total),0) FROM release_market rm WHERE rm.run_id=r.id) AS admissions,"
                    "(SELECT COALESCE(sum(x.admissions),0) FROM movie_market_run x WHERE x.movie_id=r.movie_id) AS lifetime_admissions,"
                    "(SELECT min(x.opened_at) FROM movie_market_run x WHERE x.movie_id=r.movie_id) AS first_opened_at,"
                    "CASE WHEN " + own_run + " THEN r.producer_receipts_minor END AS receipts_minor,CASE WHEN " + own_run + " THEN r.costs_minor END AS costs_minor,"
                    "CASE WHEN " + own_run + " THEN (SELECT k.amount_minor FROM commitment k WHERE k.source_key='rerelease:'||r.id AND k.company_id=r.producer_id) END AS prepared_minor,"
                    "CASE WHEN " + own_run + " THEN (SELECT d.name FROM rerelease_proposal o JOIN company d ON d.id=o.distributor_id WHERE o.run_id=r.id) END AS partner_name,"
                    "co.operating_currency AS producer_currency";
                q.from = "release_run r JOIN movie mv ON mv.id=r.movie_id JOIN company co ON co.id=r.producer_id JOIN movie_version v ON v.id=r.version_id";
                q.where.push_back("r.kind='re_release'");
                if (r.role == "mine") q.where.push_back(own_run);
                else if (r.role == "active") q.where.push_back("r.status IN('planned','booking','playing')");
                else q.where.push_back("(r.status<>'cancelled' OR " + own_run + ")");
                if (r.entity_id > 0) add_int_filter(q, "r.id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "EXISTS(SELECT 1 FROM release_market rm WHERE rm.run_id=r.id AND rm.market_id=?)", r.market_id);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"release", "r.release_at"}, {"admissions", "admissions"}};
                q.default_sort = "release";
                q.default_ascending = false;
                q.tiebreak = "r.id DESC";
                return true;
            }
            if (r.kind == "rerelease_reasons")
            {
                if (r.entity_id <= 0) return fail(error_message, "rerelease_reasons requires entity_id (run).");
                q.select = "x.run_id,x.market_id,mk.name AS market_name,x.position,x.reason,x.interest_bp,x.detail";
                q.from = "rerelease_reason x JOIN release_run r ON r.id=x.run_id JOIN market mk ON mk.id=x.market_id";
                add_int_filter(q, "x.run_id=?", r.entity_id);
                q.where.push_back(own_run);
                q.sorts = {{"position", "x.market_id,x.position"}};
                q.default_sort = "position";
                q.tiebreak = "x.reason";
                return true;
            }
            if (r.kind == "rerelease_proposals")
            {
                q.select =
                    "o.id,o.movie_id,mv.project_id,mv.title,o.distributor_id,d.name AS distributor_name,o.market_id,mk.name AS market_name,o.release_at,o.reason,o.detail,o.advance_minor,o.repaid_minor,"
                    "co.operating_currency AS currency_code,o.created_at,o.expires_at,o.status,o.closed_at,o.run_id";
                q.from = "rerelease_proposal o JOIN movie mv ON mv.id=o.movie_id JOIN company d ON d.id=o.distributor_id JOIN market mk ON mk.id=o.market_id JOIN company co ON co.id=o.owner_id";
                q.where.push_back("o.owner_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "o.movie_id=?", r.entity_id);
                if (!r.role.empty()) add_text_param_filter(q, "o.status=?", r.role);
                q.sorts = {{"created", "o.status<>'open',-o.created_at"}, {"expires", "o.expires_at"}};
                q.default_sort = "created";
                q.tiebreak = "o.id DESC";
                return true;
            }
            if (r.kind == "edition_jobs")
            {
                q.select =
                    "j.id,j.movie_id,mv.project_id,mv.title,j.kind AS edition_kind,l.name AS language_name,j.state,j.cost_minor,j.currency_code,j.ordered_at,j.due_at,"
                    "(SELECT v.presentation/100 FROM movie_version v WHERE v.id=j.output_version_id AND v.method<>'recut') AS rating,"
                    "(SELECT v.runtime_minutes FROM movie_version v WHERE v.id=j.output_version_id) AS runtime_minutes";
                q.from = "edition_job j JOIN movie mv ON mv.id=j.movie_id JOIN language l ON l.code=j.language_code";
                q.where.push_back("j.company_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "j.movie_id=?", r.entity_id);
                if (!r.role.empty()) add_text_param_filter(q, "j.state=?", r.role);
                q.sorts = {{"due", "j.due_at"}};
                q.default_sort = "due";
                q.default_ascending = false;
                q.tiebreak = "j.id DESC";
                return true;
            }
            if (r.kind == "viral_moments")
            {
                q.select = "t.id,t.movie_id,mv.title,co.name AS studio_name,(co.id=" + player + ") AS is_mine,t.cause,t.at_minute AS started_at,t.at_minute+172800 AS fades_at,"
                           "(SELECT h.released_at FROM public_release h WHERE h.movie_id=mv.id) AS released_at";
                q.from = "viral_moment t JOIN movie mv ON mv.id=t.movie_id JOIN project p ON p.id=mv.project_id JOIN company co ON co.id=p.lead_company_id";
                if (r.entity_id > 0) add_int_filter(q, "t.movie_id=?", r.entity_id);
                if (r.role == "active") q.where.push_back("t.at_minute>" + now + "-172800");
                q.sorts = {{"started", "t.at_minute"}};
                q.default_sort = "started";
                q.default_ascending = false;
                q.tiebreak = "t.id DESC";
                return true;
            }
            // ---------------------------------------------------------------- T6.6 news, rumours, talk and showcases
            // All of it is public, except the line-up of another studio's coming showcase. Whether a rumour came from somebody who
            // knows (rumour.basis) and how strict an outlet is (press_outlet.strictness) never leave the engine.
            if (r.kind == "news")
            {
                q.select = "n.id,n.published_at,n.topic,n.reliability,n.headline,n.body,n.weight,n.company_id AS studio_id,co.name AS studio_name,(n.company_id=" + player + ") AS is_mine,"
                           "n.project_id,COALESCE(n.movie_id,(SELECT mv.id FROM movie mv WHERE mv.project_id=n.project_id)) AS movie_id,n.person_id,n.source_kind,n.source_id,n.rumour_id,"
                           "u.status AS rumour_status,u.denied_at,CASE n.source_kind WHEN 'showcase' THEN n.source_id WHEN 'showcase_item' THEN (SELECT i.showcase_id FROM showcase_item i WHERE i.id=n.source_id) END AS showcase_id";
                q.from = "news_item n LEFT JOIN company co ON co.id=n.company_id LEFT JOIN rumour u ON u.id=n.rumour_id";
                if (r.role == "front") q.where.push_back("(n.weight>=35 OR n.company_id=" + player + ")");
                else if (r.role == "mine") q.where.push_back("n.company_id=" + player);
                else if (r.role == "official" || r.role == "reported" || r.role == "rumour") add_text_param_filter(q, "n.reliability=?", r.role);
                else if (r.role == "movie") add_int_filter(q, "n.project_id=(SELECT mv.project_id FROM movie mv WHERE mv.id=?)", r.entity_id);
                else if (r.role == "project") add_int_filter(q, "n.project_id=?", r.entity_id);
                else if (r.role == "company") add_int_filter(q, "n.company_id=?", r.entity_id);
                else if (!r.role.empty()) add_text_param_filter(q, "n.topic=?", r.role);
                add_text_filter(q, "n.headline", r.text);
                q.sorts = {{"published", "n.published_at"}};
                q.default_sort = "published";
                q.default_ascending = false;
                q.tiebreak = "n.weight DESC,n.id";
                return true;
            }
            if (r.kind == "rumours")
            {
                q.select = "u.id,u.claim,upper(substr(u.text,1,1))||substr(u.text,2) AS text,u.company_id AS studio_id,co.name AS studio_name,(u.company_id=" + player + ") AS is_mine,u.movie_id,u.person_id,u.started_at,u.status,u.denied_at,u.closed_at,"
                           "(u.company_id=" + player + " AND u.status='open' AND u.denied_at IS NULL) AS can_deny";
                q.from = "rumour u JOIN company co ON co.id=u.company_id";
                if (r.entity_id > 0) add_int_filter(q, "u.id=?", r.entity_id);
                if (r.role == "open") q.where.push_back("u.status='open'");
                else if (r.role == "settled") q.where.push_back("u.status<>'open'");
                else if (r.role == "mine") q.where.push_back("u.company_id=" + player);
                add_text_filter(q, "u.text", r.text);
                q.sorts = {{"started", "u.started_at"}};
                q.default_sort = "started";
                q.default_ascending = false;
                q.tiebreak = "u.id DESC";
                return true;
            }
            if (r.kind == "talk")
            {
                std::int64_t market = r.market_id;
                if (market <= 0 && !player_home_market(conn, market)) return fail(error_message, conn.last_error());
                const std::string m = std::to_string(market);
                const std::string before = "(SELECT b.%s FROM social_summary b WHERE b.market_id=t.market_id AND b.week_start=t.week_start-10080 AND b.project_id=t.project_id)";
                const auto last_week = [&](const std::string& what) { std::string x = before; return x.replace(x.find("%s"), 2, what); };
                q.select = "t.project_id,mv.id AS movie_id,COALESCE(mv.title,p.working_title) AS title,g.name AS genre_name,co.id AS studio_id,co.name AS studio_name,(co.id=" + player + ") AS is_mine,t.phase,t.mentions,"
                           "t.sentiment/100 AS mood," + last_week("mentions") + " AS mentions_before," + last_week("sentiment") + "/100 AS mood_before,t.week_start AS week_from,t.week_start+8640 AS week_until,"
                           "(SELECT CAST(avg(v.score) AS INTEGER) FROM press_review v WHERE v.movie_id=mv.id) AS critics";
                q.from = "social_summary t JOIN project p ON p.id=t.project_id JOIN company co ON co.id=p.lead_company_id JOIN genre g ON g.code=p.genre_code LEFT JOIN movie mv ON mv.project_id=p.id";
                add_int_filter(q, "t.market_id=?", market);
                q.where.push_back("t.week_start=(SELECT max(x.week_start) FROM social_summary x WHERE x.market_id=" + m + ")");
                if (r.role == "mine") q.where.push_back("co.id=" + player);
                else if (!r.role.empty()) add_text_param_filter(q, "t.phase=?", r.role);
                add_text_filter(q, "COALESCE(mv.title,p.working_title)", r.text);
                q.sorts = {{"mentions", "t.mentions"}, {"mood", "t.sentiment"}, {"title", "title COLLATE NOCASE"}};
                q.default_sort = "mentions";
                q.default_ascending = false;
                q.tiebreak = "t.project_id";
                return true;
            }
            if (r.kind == "talk_history")
            {
                if (r.entity_id <= 0) return fail(error_message, "talk_history requires entity_id (project).");
                std::int64_t market = r.market_id;
                if (market <= 0 && !player_home_market(conn, market)) return fail(error_message, conn.last_error());
                q.select = "t.week_start AS week_from,t.phase,t.mentions,t.sentiment/100 AS mood";
                q.from = "social_summary t";
                add_int_filter(q, "t.project_id=?", r.entity_id);
                add_int_filter(q, "t.market_id=?", market);
                q.sorts = {{"week", "t.week_start"}};
                q.default_sort = "week";
                q.tiebreak = "t.project_id";
                return true;
            }
            if (r.kind == "movie_reviews")
            {
                if (r.entity_id <= 0) return fail(error_message, "movie_reviews requires entity_id (movie).");
                q.select = "v.id,o.name AS outlet_name,COALESCE(m.name,'Everywhere') AS market_name,v.score,v.line,v.published_at";
                q.from = "press_review v JOIN press_outlet o ON o.id=v.outlet_id LEFT JOIN market m ON m.id=o.market_id";
                add_int_filter(q, "v.movie_id=?", r.entity_id);
                q.sorts = {{"score", "v.score"}, {"outlet", "o.id"}};
                q.default_sort = "outlet";
                q.tiebreak = "v.id";
                return true;
            }
            if (r.kind == "records")
            {
                q.select = "x.id,x.kind AS record_kind,x.market_id,m.name AS market_name,x.movie_id,mv.title,co.id AS studio_id,co.name AS studio_name,(co.id=" + player + ") AS is_mine,x.admissions,x.gross_minor,"
                           "x.currency_code,x.set_at,b.admissions AS admissions_before,(SELECT t.title FROM movie t WHERE t.id=b.movie_id) AS title_before";
                q.from = "industry_record x JOIN market m ON m.id=x.market_id LEFT JOIN movie mv ON mv.id=x.movie_id LEFT JOIN project p ON p.id=mv.project_id LEFT JOIN company co ON co.id=p.lead_company_id "
                         "LEFT JOIN industry_record b ON b.id=x.previous_id";
                if (r.market_id > 0) add_int_filter(q, "x.market_id=?", r.market_id);
                if (r.role != "history") q.where.push_back("NOT EXISTS(SELECT 1 FROM industry_record n WHERE n.previous_id=x.id)");
                q.sorts = {{"market", "x.market_id"}, {"set", "x.set_at"}, {"admissions", "x.admissions"}};
                q.default_sort = r.role == "history" ? "set" : "market";
                q.default_ascending = r.role != "history";
                q.tiebreak = "CASE x.kind WHEN 'first_run' THEN 0 WHEN 'opening_weekend' THEN 1 WHEN 'opening_day' THEN 2 ELSE 3 END,x.id";
                return true;
            }
            if (r.kind == "milestones")
            {
                q.select = "x.id,x.kind AS milestone_kind,x.value,x.reached_at,x.movie_id,mv.title,co.id AS studio_id,co.name AS studio_name,(co.id=" + player + ") AS is_mine,x.person_id,pe.name AS person_name";
                q.from = "milestone x JOIN movie mv ON mv.id=x.movie_id JOIN project p ON p.id=mv.project_id JOIN company co ON co.id=p.lead_company_id LEFT JOIN person pe ON pe.id=x.person_id";
                if (r.role == "mine") q.where.push_back("co.id=" + player);
                q.sorts = {{"reached", "x.reached_at"}};
                q.default_sort = "reached";
                q.default_ascending = false;
                q.tiebreak = "x.id DESC";
                return true;
            }
            if (r.kind == "showcases")
            {
                const std::string mine = "(s.company_id=" + player + ")";
                q.select = "s.id,s.name,s.company_id AS studio_id,co.name AS studio_name," + mine + " AS is_mine,s.scale,s.booked_at,s.held_at,s.status,s.viewers,s.reception/100 AS reception,"
                           "CASE WHEN " + mine + " THEN s.cost_minor END AS cost_minor,s.currency_code,CASE WHEN s.status='held' OR " + mine + " THEN (SELECT count(*) FROM showcase_item i WHERE i.showcase_id=s.id AND "
                           "(s.status='planned' OR i.outcome='shown')) END AS films";
                q.from = "showcase s JOIN company co ON co.id=s.company_id";
                if (r.entity_id > 0) add_int_filter(q, "s.id=?", r.entity_id);
                if (r.role == "mine") q.where.push_back(mine);
                else if (!r.role.empty()) add_text_param_filter(q, "s.status=?", r.role);
                q.sorts = {{"held", "s.held_at"}, {"viewers", "s.viewers"}};
                q.default_sort = "held";
                q.default_ascending = false;
                q.tiebreak = "s.id DESC";
                return true;
            }
            if (r.kind == "showcase_items")
            {
                if (r.entity_id <= 0) return fail(error_message, "showcase_items requires entity_id (showcase).");
                q.select = "i.id,i.position,i.kind AS item_kind,i.title,i.project_id,(SELECT mv.id FROM movie mv WHERE mv.project_id=i.project_id) AS movie_id,g.name AS genre_name,i.outcome,i.reaction/100 AS reaction,i.note,"
                           "f.awareness_gain,f.anticipation_gain,(SELECT count(*) FROM showcase_effect o WHERE o.item_id=i.id) AS markets";
                q.from = "showcase_item i JOIN showcase s ON s.id=i.showcase_id JOIN company co ON co.id=s.company_id LEFT JOIN project p ON p.id=i.project_id LEFT JOIN franchise_film x ON x.id=i.film_id "
                         "LEFT JOIN genre g ON g.code=COALESCE(p.genre_code,x.genre_code) LEFT JOIN showcase_effect f ON f.item_id=i.id AND f.market_id=co.home_market_id";
                add_int_filter(q, "i.showcase_id=?", r.entity_id);
                q.where.push_back("(s.status='held' OR s.company_id=" + player + ")");
                q.where.push_back("(i.outcome<>'dropped' OR s.company_id=" + player + ")");
                q.sorts = {{"position", "i.position"}};
                q.default_sort = "position";
                q.tiebreak = "i.id";
                return true;
            }
            // ---------------------------------------------------------------- T6.2 streaming licences
            // Public: platforms, who streams what and until when, and viewing charts. Private to the player's own films:
            // fees, offers, completion and payments. A platform's mood and forecast are never shown.
            const auto names_of = [](const std::string& table, const std::string& key, const std::string& id)
            {
                return "(SELECT group_concat(nm.name, ', ' ORDER BY nm.id) FROM " + table + " nx JOIN market nm ON nm.id=nx.market_id WHERE nx." + key + "=" + id + ")";
            };
            const auto languages_of = [](const std::string& table, const std::string& key, const std::string& id)
            {
                return "(SELECT group_concat(nl.name, ', ' ORDER BY nl.name) FROM " + table + " nx JOIN language nl ON nl.code=nx.language_code WHERE nx." + key + "=" +
                       id + ")";
            };
            if (r.kind == "platforms")
            {
                q.select =
                    "f.company_id AS id,co.name,mk.name AS market_name,co.reputation,f.executive,g1.name AS genre1_name,g2.name AS genre2_name,f.launched_at,"
                    "(SELECT COALESCE(sum((SELECT s.subscribers FROM platform_subscribers s WHERE s.platform_id=pm.platform_id AND s.market_id=pm.market_id "
                    " ORDER BY s.at_minute DESC LIMIT 1)),0) FROM platform_market pm WHERE pm.platform_id=f.company_id) AS subscribers,"
                    "(SELECT count(*) FROM platform_market pm WHERE pm.platform_id=f.company_id) AS markets,"
                    "(SELECT count(*) FROM rights_grant g WHERE g.grantee_id=f.company_id AND g.state='streaming') AS titles,"
                    "(SELECT count(*) FROM rights_grant g WHERE g.grantee_id=f.company_id AND g.state IN('signed','streaming') AND g.grantor_id=" + player +
                    ") AS my_titles";
                q.from = "platform_profile f JOIN company co ON co.id=f.company_id JOIN market mk ON mk.id=co.home_market_id JOIN genre g1 ON g1.code=f.genre1 "
                         "JOIN genre g2 ON g2.code=f.genre2";
                q.where.push_back("co.status='active'");
                q.where.push_back("f.launched_at<=(SELECT current_minute FROM career WHERE id=1)");
                if (r.entity_id > 0) add_int_filter(q, "f.company_id=?", r.entity_id);
                add_text_filter(q, "co.name", r.text);
                q.sorts = {{"subscribers", "subscribers"}, {"name", "co.name COLLATE NOCASE"}, {"titles", "titles"}, {"mine", "my_titles"}};
                q.default_sort = "subscribers";
                q.default_ascending = false;
                q.tiebreak = "f.company_id";
                return true;
            }
            if (r.kind == "platform_markets")
            {
                q.select =
                    "pm.market_id AS id,pm.platform_id,co.name AS platform_name,mk.name AS market_name,mk.code AS market_code,l.name AS language_name,"
                    "COALESCE((SELECT s.subscribers FROM platform_subscribers s WHERE s.platform_id=pm.platform_id AND s.market_id=pm.market_id "
                    " ORDER BY s.at_minute DESC LIMIT 1),0) AS subscribers,"
                    "(SELECT s.subscribers FROM platform_subscribers s WHERE s.platform_id=pm.platform_id AND s.market_id=pm.market_id "
                    " ORDER BY s.at_minute DESC LIMIT 1 OFFSET 4) AS subscribers_year_ago,"
                    "(SELECT s.population FROM market_snapshot s WHERE s.market_id=pm.market_id ORDER BY s.at_minute DESC LIMIT 1) AS population";
                q.from = "platform_market pm JOIN company co ON co.id=pm.platform_id JOIN market mk ON mk.id=pm.market_id JOIN language l ON l.code=mk.language_code";
                if (r.entity_id > 0) add_int_filter(q, "pm.platform_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "pm.market_id=?", r.market_id);
                q.sorts = {{"subscribers", "subscribers"}, {"market", "mk.name COLLATE NOCASE"}};
                q.default_sort = "subscribers";
                q.default_ascending = false;
                q.tiebreak = "pm.platform_id,pm.market_id";
                return true;
            }
            if (r.kind == "license_films")
            {
                q.select =
                    "mv.id,mv.id AS movie_id,mv.project_id,mv.title,mv.genre_code AS genre,g.name AS genre_name,l.name AS language_name,p.stage,mv.created_at AS finished_at,"
                    "hr.released_at,hr.audience_score,"
                    "(SELECT r2.release_at FROM release_run r2 WHERE r2.movie_id=mv.id AND r2.status IN('planned','booking','playing')) AS release_at,"
                    "(SELECT group_concat(DISTINCT co.name) FROM rights_grant x JOIN company co ON co.id=x.grantee_id WHERE x.movie_id=mv.id AND x.state IN('signed','streaming')) AS platforms,"
                    "(SELECT min(x.ends_at) FROM rights_grant x WHERE x.movie_id=mv.id AND x.state IN('signed','streaming')) AS ends_at,"
                    "(SELECT count(*) FROM license_negotiation n WHERE n.movie_id=mv.id AND n.status='open' AND EXISTS(SELECT 1 FROM license_offer o WHERE o.negotiation_id=n.id)) AS talks,"
                    "(SELECT count(*) FROM license_negotiation n WHERE n.movie_id=mv.id AND n.status='open' AND n.awaiting='producer') AS offers,"
                    "(SELECT COALESCE(sum(lp.amount_minor),0) FROM license_payment lp JOIN rights_grant x ON x.id=lp.grant_id WHERE x.movie_id=mv.id AND x.grantor_id=" + player +
                    " AND lp.state='paid') AS earned_minor,"
                    "(SELECT COALESCE(sum(t.views),0) FROM streaming_title t JOIN rights_grant x ON x.id=t.grant_id WHERE x.movie_id=mv.id) AS views,"
                    "(SELECT co.operating_currency FROM company co WHERE co.id=p.lead_company_id) AS currency_code";
                q.from = "movie mv JOIN project p ON p.id=mv.project_id JOIN genre g ON g.code=mv.genre_code JOIN language l ON l.code=mv.language_code "
                         "LEFT JOIN public_release hr ON hr.movie_id=mv.id";
                q.where.push_back("p.lead_company_id=" + player);
                q.where.push_back("p.stage<>'cancelled'");
                if (r.entity_id > 0) add_int_filter(q, "mv.id=?", r.entity_id);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"finished", "mv.created_at"}, {"title", "mv.title COLLATE NOCASE"}, {"earned", "earned_minor"}, {"views", "views"}, {"offers", "offers"}};
                q.default_sort = "finished";
                q.default_ascending = false;
                q.tiebreak = "mv.id DESC";
                return true;
            }
            if (r.kind == "license_negotiations")
            {
                q.select =
                    "n.id,n.movie_id,mv.title,mv.genre_code AS genre,n.platform_id,co.name AS platform_name,f.executive,n.kind,n.opened_by,n.opened_at,n.status,n.awaiting,"
                    "n.closed_at,n.reason,o.revision,o.from_side,o.is_final,o.fee_minor,o.currency_code,o.exclusive,o.starts_at,o.months,o.payment_plan,o.bonus_bp,"
                    "o.fee_minor*o.bonus_bp/10000 AS bonus_minor,o.bonus_target,o.premiere,o.created_at AS offered_at,o.expires_at,"
                    "CASE WHEN n.status='open' THEN n.awaiting ELSE n.status END AS state,"
                    "(SELECT count(*) FROM license_offer x WHERE x.negotiation_id=n.id AND x.from_side='producer') AS my_rounds,"
                    "(SELECT group_concat(x.market_id, ',' ORDER BY x.market_id) FROM license_offer_market x WHERE x.offer_id=o.id) AS market_ids,"
                    "(SELECT group_concat(x.language_code, ',' ORDER BY x.language_code) FROM license_offer_language x WHERE x.offer_id=o.id) AS language_codes," +
                    names_of("license_offer_market", "offer_id", "o.id") + " AS markets," + languages_of("license_offer_language", "offer_id", "o.id") + " AS languages";
                q.from = "license_negotiation n JOIN license_offer o ON o.negotiation_id=n.id AND o.revision=(SELECT max(x.revision) FROM license_offer x WHERE x.negotiation_id=n.id) "
                         "JOIN movie mv ON mv.id=n.movie_id JOIN company co ON co.id=n.platform_id JOIN platform_profile f ON f.company_id=n.platform_id";
                q.where.push_back("n.producer_id=" + player);
                if (r.role == "open") q.where.push_back("n.status='open'");
                else if (r.role == "waiting") q.where.push_back("n.status='open' AND n.awaiting='producer'");
                else if (r.role == "closed") q.where.push_back("n.status<>'open'");
                if (r.entity_id > 0) add_int_filter(q, "n.id=?", r.entity_id);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"recent", "o.created_at"}, {"expires", "o.expires_at"}, {"fee", "o.fee_minor"}, {"title", "mv.title COLLATE NOCASE"}};
                q.default_sort = "recent";
                q.default_ascending = false;
                q.tiebreak = "n.id DESC";
                return true;
            }
            if (r.kind == "license_offers")
            {
                if (r.entity_id <= 0) return fail(error_message, "license_offers requires entity_id (negotiation).");
                q.select =
                    "o.id,o.revision,o.from_side,o.is_final,o.fee_minor,o.currency_code,o.exclusive,o.starts_at,o.months,o.payment_plan,o.bonus_bp,o.created_at AS offered_at," +
                    names_of("license_offer_market", "offer_id", "o.id") + " AS markets";
                q.from = "license_offer o JOIN license_negotiation n ON n.id=o.negotiation_id";
                q.where.push_back("n.producer_id=" + player);
                add_int_filter(q, "o.negotiation_id=?", r.entity_id);
                q.sorts = {{"revision", "o.revision"}};
                q.default_sort = "revision";
                q.tiebreak = "o.id";
                return true;
            }
            if (r.kind == "rights_grants")
            {
                const std::string mine = "g.grantor_id=" + player;
                q.select =
                    "g.id,g.movie_id,mv.title,mv.genre_code AS genre,g.grantor_id,st.name AS studio_name,g.grantee_id AS platform_id,co.name AS platform_name,"
                    "(" + mine + ") AS is_mine,g.exclusive,g.premiere,g.starts_at,g.ends_at,g.signed_at,g.state,"
                    "CASE WHEN " + mine + " THEN g.fee_minor END AS fee_minor,g.currency_code,"
                    "CASE WHEN " + mine + " THEN (SELECT COALESCE(sum(lp.amount_minor),0) FROM license_payment lp WHERE lp.grant_id=g.id AND lp.state='paid') END AS paid_minor,"
                    "CASE WHEN " + mine + " THEN g.payment_plan END AS payment_plan,CASE WHEN " + mine + " THEN g.bonus_minor END AS bonus_minor,"
                    "CASE WHEN " + mine + " THEN g.bonus_target END AS bonus_target,CASE WHEN " + mine + " THEN g.bonus_state END AS bonus_state,"
                    "(SELECT COALESCE(sum(t.views),0) FROM streaming_title t WHERE t.grant_id=g.id) AS views,"
                    "CASE WHEN " + mine + " THEN (SELECT 100*sum(t.completions)/NULLIF(sum(t.views),0) FROM streaming_title t WHERE t.grant_id=g.id) END AS completion_pct," +
                    names_of("rights_market", "grant_id", "g.id") + " AS markets," + languages_of("rights_language", "grant_id", "g.id") + " AS languages";
                q.from = "rights_grant g JOIN movie mv ON mv.id=g.movie_id JOIN company st ON st.id=g.grantor_id JOIN company co ON co.id=g.grantee_id";
                q.where.push_back("g.state<>'draft'");
                if (r.role == "mine") q.where.push_back(mine);
                else if (r.role == "live") q.where.push_back("g.state IN('signed','streaming')");
                if (r.entity_id > 0) add_int_filter(q, "g.id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "EXISTS(SELECT 1 FROM rights_market x WHERE x.grant_id=g.id AND x.market_id=?)", r.market_id);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"signed", "g.signed_at"}, {"starts", "g.starts_at"}, {"ends", "g.ends_at"}, {"views", "views"}, {"title", "mv.title COLLATE NOCASE"}};
                q.default_sort = "signed";
                q.default_ascending = false;
                q.tiebreak = "g.id DESC";
                return true;
            }
            if (r.kind == "platform_titles" || r.kind == "movie_streaming")
            {
                if (r.entity_id <= 0) return fail(error_message, r.kind + " requires entity_id.");
                q.select =
                    "g.id,g.movie_id,mv.title,mv.genre_code AS genre,st.name AS studio_name,g.grantee_id AS platform_id,co.name AS platform_name,g.exclusive,g.starts_at,"
                    "g.ends_at,g.state,(SELECT COALESCE(sum(t.views),0) FROM streaming_title t WHERE t.grant_id=g.id) AS views," +
                    names_of("rights_market", "grant_id", "g.id") + " AS markets";
                q.from = "rights_grant g JOIN movie mv ON mv.id=g.movie_id JOIN company st ON st.id=g.grantor_id JOIN company co ON co.id=g.grantee_id";
                q.where.push_back("g.state<>'draft'");
                add_int_filter(q, r.kind == "platform_titles" ? "g.grantee_id=?" : "g.movie_id=?", r.entity_id);
                q.sorts = {{"starts", "g.starts_at"}, {"ends", "g.ends_at"}, {"views", "views"}, {"title", "mv.title COLLATE NOCASE"}};
                q.default_sort = "starts";
                q.default_ascending = false;
                q.tiebreak = "g.id DESC";
                return true;
            }
            if (r.kind == "streaming_chart")
            {
                // The latest full week (Monday to Sunday) of titles in their first half year.
                std::int64_t week_end = 0;
                if (!conn.query_int64("SELECT current_minute-current_minute%10080 FROM career WHERE id=1;", week_end)) return fail(error_message, conn.last_error());
                q.select =
                    "w.grant_id AS id,rank() OVER (ORDER BY w.views DESC) AS place,g.movie_id,mv.title,mv.genre_code AS genre,st.name AS studio_name,co.name AS platform_name,"
                    "(g.grantor_id=" + player + ") AS is_mine,g.starts_at,(" + std::to_string(week_end) + "-g.starts_at+10079)/10080 AS weeks,w.views,"
                    "(SELECT COALESCE(sum(t.views),0) FROM streaming_title t WHERE t.grant_id=g.id" +
                    (r.market_id > 0 ? " AND t.market_id=" + std::to_string(r.market_id) : std::string()) + ") AS views_total," + std::to_string(week_end) + " AS week_until";
                q.from = "(SELECT x.grant_id,sum(x.views) AS views FROM streaming_report x WHERE x.period_end>" + std::to_string(week_end - 10080) + " AND x.period_end<=" +
                         std::to_string(week_end) + " AND x.period_start>=" + std::to_string(week_end - 10080) +
                         (r.market_id > 0 ? " AND x.market_id=" + std::to_string(r.market_id) : std::string()) +
                         " GROUP BY x.grant_id) w JOIN rights_grant g ON g.id=w.grant_id JOIN movie mv ON mv.id=g.movie_id JOIN company st ON st.id=g.grantor_id "
                         "JOIN company co ON co.id=g.grantee_id";
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"views", "w.views"}, {"total", "views_total"}};
                q.default_sort = "views";
                q.default_ascending = false;
                q.tiebreak = "w.grant_id";
                return true;
            }
            if (r.kind == "streaming_reports")
            {
                if (r.entity_id <= 0) return fail(error_message, "streaming_reports requires entity_id (licence).");
                q.select = "x.period_end AS id,x.period_start AS week_from,x.period_end AS week_until,x.views,x.viewing_minutes/60 AS hours,x.completions,"
                           "100*x.completions/NULLIF(x.views,0) AS completion_pct";
                q.from = "(SELECT grant_id,period_end,min(period_start) AS period_start,sum(views) AS views,sum(viewing_minutes) AS viewing_minutes,"
                         "sum(completions) AS completions FROM streaming_report GROUP BY grant_id,period_end) x JOIN rights_grant g ON g.id=x.grant_id";
                q.where.push_back("g.grantor_id=" + player);
                add_int_filter(q, "x.grant_id=?", r.entity_id);
                q.sorts = {{"week", "x.period_end"}};
                q.default_sort = "week";
                q.tiebreak = "x.period_end";
                return true;
            }
            if (r.kind == "license_payments")
            {
                q.select = "lp.id,lp.grant_id,g.movie_id,mv.title,mv.genre_code AS genre,co.name AS platform_name,lp.kind,lp.ordinal,lp.due_at,lp.amount_minor,g.currency_code,lp.state,lp.paid_at";
                q.from = "license_payment lp JOIN rights_grant g ON g.id=lp.grant_id JOIN movie mv ON mv.id=g.movie_id JOIN company co ON co.id=g.grantee_id";
                q.where.push_back("g.grantor_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "lp.grant_id=?", r.entity_id);
                if (!r.role.empty()) add_text_param_filter(q, "lp.state=?", r.role);
                q.sorts = {{"due", "lp.due_at"}, {"amount", "lp.amount_minor"}};
                q.default_sort = "due";
                q.tiebreak = "lp.id";
                return true;
            }
            // ---------------------------------------------------------------- T6.2 television, music, remake and merchandise rights
            // Public: the buyers, who holds which right until when, television audiences. Private to the two parties: fees, royalties,
            // offers and sales. A buyer's mood and limit are never shown.
            const std::string right_order = "CASE k.kind WHEN 'satellite' THEN 1 WHEN 'music' THEN 2 WHEN 'merchandise' THEN 3 ELSE 4 END";
            if (r.kind == "rights_buyers")
            {
                q.select =
                    "b.company_id AS id,b.kind,co.name,b.executive,b.market_id,CASE WHEN b.kind='satellite' THEN mk.name ELSE 'Worldwide' END AS market_name,"
                    "g1.name AS genre1_name,g2.name AS genre2_name,b.strength_bp,"
                    "CASE WHEN b.kind='satellite' THEN (SELECT s.population FROM market_snapshot s WHERE s.market_id=b.market_id ORDER BY s.at_minute DESC LIMIT 1)*b.strength_bp/10000 END AS reach,"
                    "(SELECT count(*) FROM ancillary_grant g WHERE g.grantee_id=b.company_id AND g.state='active') AS titles,"
                    "(SELECT count(*) FROM ancillary_grant g WHERE g.grantee_id=b.company_id AND g.state IN('signed','active') AND g.grantor_id=" + player + ") AS my_titles";
                q.from = "ancillary_buyer b JOIN company co ON co.id=b.company_id JOIN market mk ON mk.id=co.home_market_id JOIN genre g1 ON g1.code=b.genre1 "
                         "JOIN genre g2 ON g2.code=b.genre2";
                q.where.push_back("co.status='active'");
                if (!r.role.empty()) add_text_param_filter(q, "b.kind=?", r.role);
                if (r.entity_id > 0) add_int_filter(q, "b.company_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "b.market_id=?", r.market_id);
                add_text_filter(q, "co.name", r.text);
                q.sorts = {{"kind", "CASE b.kind WHEN 'satellite' THEN 1 WHEN 'music' THEN 2 ELSE 3 END"}, {"name", "co.name COLLATE NOCASE"}, {"reach", "reach"},
                           {"titles", "titles"}, {"strength", "b.strength_bp"}};
                q.default_sort = "kind";
                q.tiebreak = "b.market_id,b.company_id";
                return true;
            }
            if (r.kind == "rights_films")
            {
                const auto live = [&](const char* kind) { return std::string(" FROM ancillary_grant x WHERE x.movie_id=mv.id AND x.kind='") + kind + "' AND x.state IN('signed','active'"; };
                q.select =
                    "mv.id,mv.id AS movie_id,mv.project_id,mv.title,mv.genre_code AS genre,g.name AS genre_name,l.name AS language_name,p.stage,mv.created_at AS finished_at,"
                    "pub.released_at,pub.audience_score,"
                    "(SELECT r2.release_at FROM release_run r2 WHERE r2.movie_id=mv.id AND r2.status IN('planned','booking','playing')) AS release_at,"
                    "(SELECT count(*)" + live("satellite") + ")) AS tv_deals,"
                    "(SELECT group_concat(nm.name, ', ' ORDER BY nm.id) FROM ancillary_grant x JOIN ancillary_market xm ON xm.grant_id=x.id JOIN market nm ON nm.id=xm.market_id "
                    " WHERE x.movie_id=mv.id AND x.kind='satellite' AND x.state IN('signed','active')) AS tv_markets,"
                    "(SELECT co.name FROM ancillary_grant x JOIN company co ON co.id=x.grantee_id WHERE x.movie_id=mv.id AND x.kind='music' AND x.state IN('signed','active') "
                    " ORDER BY x.starts_at LIMIT 1) AS music_holder,"
                    "(SELECT group_concat(co.name, ', ') FROM ancillary_grant x JOIN company co ON co.id=x.grantee_id WHERE x.movie_id=mv.id AND x.kind='merchandise' "
                    " AND x.state IN('signed','active')) AS goods_holders,"
                    "(SELECT group_concat(nl.name, ', ' ORDER BY nl.name) FROM ancillary_grant x JOIN language nl ON nl.code=x.language_code WHERE x.movie_id=mv.id AND x.kind='remake' "
                    " AND x.state IN('active','used')) AS remake_languages,"
                    "(SELECT count(*) FROM ancillary_talk t WHERE t.movie_id=mv.id AND t.status='open' AND EXISTS(SELECT 1 FROM ancillary_offer o WHERE o.talk_id=t.id)) AS talks,"
                    "(SELECT count(*) FROM ancillary_talk t WHERE t.movie_id=mv.id AND t.status='open' AND t.awaiting='seller' AND EXISTS(SELECT 1 FROM ancillary_offer o WHERE o.talk_id=t.id)) AS offers,"
                    "(SELECT COALESCE(sum(ap.amount_minor),0) FROM ancillary_payment ap JOIN ancillary_grant x ON x.id=ap.grant_id WHERE x.movie_id=mv.id AND x.grantor_id=" + player +
                    " AND ap.state='paid') AS earned_minor,"
                    "(SELECT co.operating_currency FROM company co WHERE co.id=p.lead_company_id) AS currency_code";
                q.from = "movie mv JOIN project p ON p.id=mv.project_id JOIN genre g ON g.code=mv.genre_code JOIN language l ON l.code=mv.language_code "
                         "LEFT JOIN public_release pub ON pub.movie_id=mv.id";
                q.where.push_back("p.lead_company_id=" + player);
                q.where.push_back("p.stage<>'cancelled'");
                if (r.entity_id > 0) add_int_filter(q, "mv.id=?", r.entity_id);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"finished", "mv.created_at"}, {"title", "mv.title COLLATE NOCASE"}, {"earned", "earned_minor"}, {"offers", "offers"}};
                q.default_sort = "finished";
                q.default_ascending = false;
                q.tiebreak = "mv.id DESC";
                return true;
            }
            if (r.kind == "remake_studios")
            {
                // Studios that make films in another language than this one, and whether that remake is already spoken for.
                if (r.entity_id <= 0) return fail(error_message, "remake_studios requires entity_id (film).");
                const std::string film = std::to_string(r.entity_id);
                q.select =
                    "co.id,co.name,mk.name AS market_name,mk.language_code,l.name AS language_name,co.reputation,"
                    "(SELECT hc.name FROM ancillary_grant x JOIN company hc ON hc.id=x.grantee_id WHERE x.movie_id=" + film + " AND x.kind='remake' AND x.language_code=mk.language_code "
                    " AND x.state IN('active','used') LIMIT 1) AS holder";
                q.from = "company co JOIN market mk ON mk.id=co.home_market_id JOIN language l ON l.code=mk.language_code";
                q.where.push_back("co.status='active' AND co.is_player=0");
                q.where.push_back("EXISTS(SELECT 1 FROM company_role cr WHERE cr.company_id=co.id AND cr.role='studio')");
                q.where.push_back("mk.language_code<>(SELECT language_code FROM movie WHERE id=" + film + ")");
                add_text_filter(q, "co.name", r.text);
                q.sorts = {{"reputation", "co.reputation"}, {"name", "co.name COLLATE NOCASE"}, {"language", "l.name"}};
                q.default_sort = "reputation";
                q.default_ascending = false;
                q.tiebreak = "co.id";
                return true;
            }
            if (r.kind == "rights_talks")
            {
                q.select =
                    "k.id,k.kind,k.movie_id,mv.title,mv.genre_code AS genre,CASE WHEN k.seller_id=" + player + " THEN 'seller' ELSE 'buyer' END AS my_side,"
                    "k.buyer_id,CASE WHEN k.seller_id=" + player + " THEN k.buyer_id ELSE k.seller_id END AS other_id,"
                    "CASE WHEN k.seller_id=" + player + " THEN bu.name ELSE se.name END AS other_name,CASE WHEN k.seller_id=" + player + " THEN b.executive END AS executive,"
                    "k.opened_by,k.opened_at,k.status,k.closed_at,k.reason,o.revision,o.from_side,o.is_final,o.fee_minor,o.currency_code,o.royalty_bp,o.starts_at,o.months,"
                    "o.language_code,nl.name AS language_name,o.created_at AS offered_at,o.expires_at,"
                    "CASE WHEN k.status<>'open' THEN k.status WHEN (k.awaiting='seller')=(k.seller_id=" + player + ") THEN 'mine' ELSE 'theirs' END AS state,"
                    "(SELECT count(*) FROM ancillary_offer x WHERE x.talk_id=k.id AND (x.from_side='seller')=(k.seller_id=" + player + ")) AS my_rounds,"
                    "(SELECT group_concat(x.market_id, ',' ORDER BY x.market_id) FROM ancillary_offer_market x WHERE x.offer_id=o.id) AS market_ids," +
                    names_of("ancillary_offer_market", "offer_id", "o.id") + " AS markets";
                q.from = "ancillary_talk k JOIN ancillary_offer o ON o.talk_id=k.id AND o.revision=(SELECT max(x.revision) FROM ancillary_offer x WHERE x.talk_id=k.id) "
                         "JOIN movie mv ON mv.id=k.movie_id JOIN company se ON se.id=k.seller_id JOIN company bu ON bu.id=k.buyer_id LEFT JOIN ancillary_buyer b ON b.company_id=k.buyer_id "
                         "LEFT JOIN language nl ON nl.code=o.language_code";
                q.where.push_back(player + " IN(k.seller_id,k.buyer_id)");
                if (r.role == "open") q.where.push_back("k.status='open'");
                else if (r.role == "waiting") q.where.push_back("k.status='open' AND (k.awaiting='seller')=(k.seller_id=" + player + ")");
                else if (r.role == "closed") q.where.push_back("k.status<>'open'");
                if (r.entity_id > 0) add_int_filter(q, "k.id=?", r.entity_id);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"recent", "o.created_at"}, {"expires", "o.expires_at"}, {"fee", "o.fee_minor"}, {"title", "mv.title COLLATE NOCASE"}};
                q.default_sort = "recent";
                q.default_ascending = false;
                q.tiebreak = "k.id DESC";
                return true;
            }
            if (r.kind == "rights_offers")
            {
                if (r.entity_id <= 0) return fail(error_message, "rights_offers requires entity_id (talk).");
                q.select =
                    "o.id,o.revision,CASE WHEN (o.from_side='seller')=(k.seller_id=" + player + ") THEN 'mine' ELSE 'theirs' END AS from_side,o.is_final,o.fee_minor,o.currency_code,"
                    "o.royalty_bp,o.starts_at,o.months,o.created_at AS offered_at," + names_of("ancillary_offer_market", "offer_id", "o.id") + " AS markets";
                q.from = "ancillary_offer o JOIN ancillary_talk k ON k.id=o.talk_id";
                q.where.push_back(player + " IN(k.seller_id,k.buyer_id)");
                add_int_filter(q, "o.talk_id=?", r.entity_id);
                q.sorts = {{"revision", "o.revision"}};
                q.default_sort = "revision";
                q.tiebreak = "o.id";
                return true;
            }
            if (r.kind == "rights_deals" || r.kind == "movie_rights")
            {
                const std::string party = "(" + player + " IN(k.grantor_id,k.grantee_id))";
                const std::string mine = "k.grantor_id=" + player;
                q.select =
                    "k.id,k.kind,k.movie_id,mv.title,mv.genre_code AS genre,k.grantor_id,st.name AS studio_name,k.grantee_id AS buyer_id,co.name AS buyer_name,"
                    + party + " AS is_party,(" + mine + ") AS is_mine,CASE WHEN " + party + " THEN CASE WHEN " + mine + " THEN 'seller' ELSE 'buyer' END END AS my_side,"
                    "k.starts_at,k.ends_at,k.signed_at,k.state,k.currency_code,CASE WHEN " + party + " THEN k.fee_minor END AS fee_minor,"
                    "CASE WHEN " + party + " THEN k.royalty_bp END AS royalty_bp,CASE WHEN k.grantee_id=" + player + " THEN k.buyer_fee_minor END AS cost_minor,k.buyer_currency,"
                    "CASE WHEN " + party + " THEN (SELECT COALESCE(sum(ap.amount_minor),0) FROM ancillary_payment ap WHERE ap.grant_id=k.id AND ap.state='paid') END AS paid_minor,"
                    "CASE WHEN " + party + " OR k.kind='satellite' THEN pf.units END AS units,CASE WHEN " + mine + " THEN pf.receipts_minor END AS receipts_minor,"
                    "CASE WHEN " + mine + " THEN pf.royalty_minor END AS royalty_minor,"
                    "CASE WHEN " + mine + " AND k.royalty_bp>0 AND k.fee_minor>0 THEN min(10000,COALESCE(pf.royalty_minor,0)*10000/k.fee_minor) END AS recouped_bp,"
                    "(SELECT count(*) FROM tv_airing a WHERE a.grant_id=k.id) AS airings,"
                    "CASE WHEN k.kind='satellite' AND k.state='active' THEN (SELECT min(e.due_minute) FROM scheduled_event e WHERE e.kind='ancillary.airing' AND e.subject_id=k.id "
                    " AND e.state='pending') END AS next_airing_at,"
                    "nl.name AS language_name,k.language_code,"
                    "CASE WHEN k.kind='remake' AND (" + party + " OR k.state='used') THEN (SELECT rp.working_title FROM remake_project rr JOIN project rp ON rp.id=rr.project_id "
                    " WHERE rr.grant_id=k.id AND rp.stage<>'cancelled' ORDER BY rr.project_id DESC LIMIT 1) END AS remake_title,"
                    "CASE WHEN k.grantee_id=" + player + " THEN (SELECT rr.project_id FROM remake_project rr JOIN project rp ON rp.id=rr.project_id "
                    " WHERE rr.grant_id=k.id AND rp.stage<>'cancelled' ORDER BY rr.project_id DESC LIMIT 1) END AS remake_project_id,"
                    "CASE WHEN k.kind='music' THEN 'Worldwide' ELSE " + names_of("ancillary_market", "grant_id", "k.id") + " END AS markets";
                q.from = "ancillary_grant k JOIN movie mv ON mv.id=k.movie_id JOIN company st ON st.id=k.grantor_id JOIN company co ON co.id=k.grantee_id "
                         "LEFT JOIN ancillary_performance pf ON pf.grant_id=k.id LEFT JOIN language nl ON nl.code=k.language_code";
                q.where.push_back("k.state<>'draft'");
                if (r.kind == "movie_rights")
                {
                    if (r.entity_id <= 0) return fail(error_message, "movie_rights requires entity_id (film).");
                    add_int_filter(q, "k.movie_id=?", r.entity_id);
                }
                else if (r.entity_id > 0) add_int_filter(q, "k.id=?", r.entity_id);
                if (r.role == "mine") q.where.push_back(party);
                else if (r.role == "live") q.where.push_back("k.state IN('signed','active')");
                else if (r.role == "remakes") q.where.push_back("k.kind='remake' AND k.grantee_id=" + player);
                else if (!r.role.empty()) add_text_param_filter(q, "k.kind=?", r.role);
                if (r.market_id > 0) add_int_filter(q, "EXISTS(SELECT 1 FROM ancillary_market x WHERE x.grant_id=k.id AND x.market_id=?)", r.market_id);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"signed", "k.signed_at"}, {"starts", "k.starts_at"}, {"ends", "k.ends_at"}, {"kind", right_order}, {"title", "mv.title COLLATE NOCASE"}, {"units", "pf.units"}};
                q.default_sort = "signed";
                q.default_ascending = false;
                q.tiebreak = "k.id DESC";
                return true;
            }
            if (r.kind == "rights_airings")
            {
                q.select =
                    "a.grant_id*100+a.ordinal AS id,a.grant_id,a.ordinal,a.aired_at,a.viewers,a.rating_bp,k.movie_id,mv.title,mv.genre_code AS genre,st.name AS studio_name,"
                    "co.name AS buyer_name,(k.grantor_id=" + player + ") AS is_mine," + names_of("ancillary_market", "grant_id", "k.id") + " AS markets";
                q.from = "tv_airing a JOIN ancillary_grant k ON k.id=a.grant_id JOIN movie mv ON mv.id=k.movie_id JOIN company st ON st.id=k.grantor_id JOIN company co ON co.id=k.grantee_id";
                if (r.entity_id > 0) add_int_filter(q, "a.grant_id=?", r.entity_id);
                else q.where.push_back("a.aired_at>(SELECT current_minute FROM career WHERE id=1)-43200"); // the past 30 days
                if (r.market_id > 0) add_int_filter(q, "EXISTS(SELECT 1 FROM ancillary_market x WHERE x.grant_id=k.id AND x.market_id=?)", r.market_id);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"aired", "a.aired_at"}, {"viewers", "a.viewers"}, {"rating", "a.rating_bp"}};
                q.default_sort = "aired";
                q.default_ascending = false;
                q.tiebreak = "a.grant_id DESC,a.ordinal DESC";
                return true;
            }
            if (r.kind == "rights_statements")
            {
                if (r.entity_id <= 0) return fail(error_message, "rights_statements requires entity_id (deal).");
                q.select = "s.period_end AS id,s.period_start AS sold_from,s.period_end AS sold_until,s.units,s.receipts_minor,s.royalty_minor,s.paid_minor,k.currency_code";
                q.from = "ancillary_statement s JOIN ancillary_grant k ON k.id=s.grant_id";
                q.where.push_back("k.grantor_id=" + player);
                add_int_filter(q, "s.grant_id=?", r.entity_id);
                q.sorts = {{"period", "s.period_end"}, {"units", "s.units"}};
                q.default_sort = "period";
                q.tiebreak = "s.period_end";
                return true;
            }
            if (r.kind == "rights_payments")
            {
                q.select = "ap.id,ap.grant_id,k.kind AS right_kind,k.movie_id,mv.title,mv.genre_code AS genre,co.name AS buyer_name,ap.kind,ap.ordinal,ap.due_at,ap.amount_minor,k.currency_code,ap.state,ap.paid_at";
                q.from = "ancillary_payment ap JOIN ancillary_grant k ON k.id=ap.grant_id JOIN movie mv ON mv.id=k.movie_id JOIN company co ON co.id=k.grantee_id";
                q.where.push_back("k.grantor_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "ap.grant_id=?", r.entity_id);
                if (!r.role.empty()) add_text_param_filter(q, "ap.state=?", r.role);
                q.sorts = {{"due", "ap.due_at"}, {"amount", "ap.amount_minor"}};
                q.default_sort = "due";
                q.tiebreak = "ap.id";
                return true;
            }
            if (r.kind == "remake_market")
            {
                // Foreign films other studios released in the past five years, which the player could remake in its own language.
                const std::string own_language = "(SELECT hm.language_code FROM company hc JOIN market hm ON hm.id=hc.home_market_id WHERE hc.id=" + player + ")";
                q.select =
                    "mv.id,mv.id AS movie_id,mv.title,mv.genre_code AS genre,g.name AS genre_name,l.name AS language_name,st.id AS studio_id,st.name AS studio_name,"
                    "pub.released_at,pub.audience_score,pub.admissions,"
                    "(SELECT co.name FROM ancillary_grant x JOIN company co ON co.id=x.grantee_id WHERE x.movie_id=mv.id AND x.kind='remake' AND x.language_code=" + own_language +
                    " AND x.state IN('active','used') LIMIT 1) AS holder,"
                    "(SELECT t.id FROM ancillary_talk t WHERE t.movie_id=mv.id AND t.kind='remake' AND t.buyer_id=" + player + " AND t.status='open') AS talk_id";
                q.from = "public_release pub JOIN movie mv ON mv.id=pub.movie_id JOIN project p ON p.id=mv.project_id JOIN company st ON st.id=p.lead_company_id "
                         "JOIN genre g ON g.code=mv.genre_code JOIN language l ON l.code=mv.language_code";
                q.where.push_back("p.lead_company_id<>" + player);
                q.where.push_back("st.status='active'");
                q.where.push_back("mv.language_code<>" + own_language);
                q.where.push_back("pub.released_at>(SELECT current_minute FROM career WHERE id=1)-2628000");
                if (r.entity_id > 0) add_int_filter(q, "mv.id=?", r.entity_id);
                if (!r.role.empty()) add_text_param_filter(q, "mv.genre_code=?", r.role);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"admissions", "pub.admissions"}, {"score", "pub.audience_score"}, {"released", "pub.released_at"}, {"title", "mv.title COLLATE NOCASE"}};
                q.default_sort = "admissions";
                q.default_ascending = false;
                q.tiebreak = "mv.id";
                return true;
            }
            // ---------------------------------------------------------------- T5 career standing
            // ---------------------------------------------------------------- T6.3 franchises (ADR 0014)
            // A rival's film appears once it was announced, greenlit or finished; its plans before that are its own business.
            if (r.kind == "franchises")
            {
                const std::string known = "(f.owner_id=" + player + " OR x.announced_at IS NOT NULL OR xm.id IS NOT NULL OR xl.greenlit_at IS NOT NULL)";
                const std::string films = "FROM franchise_film x LEFT JOIN movie xm ON xm.project_id=x.project_id LEFT JOIN project_plan xl ON xl.project_id=x.project_id "
                                          "WHERE x.franchise_id=f.id AND x.dropped_at IS NULL AND " + known;
                const std::string seen = "FROM franchise_film x JOIN movie xm ON xm.project_id=x.project_id JOIN public_release h ON h.movie_id=xm.id WHERE x.franchise_id=f.id";
                const std::string star = "(SELECT c.id FROM story_character c WHERE c.franchise_id=f.id ORDER BY (SELECT count(*) FROM character_appearance a WHERE a.character_id=c.id "
                                         "AND a.role_kind='lead_actor') DESC,c.id LIMIT 1)";
                q.select =
                    "f.id,f.name,f.theme,f.owner_id,co.name AS owner_name,(f.owner_id=" + player + ") AS is_mine,f.origin,f.created_at,f.standing,"
                    "(SELECT count(*) " + seen + ") AS films,(SELECT count(*) " + films + " AND xm.id IS NULL) AS upcoming,"
                    "(SELECT count(*) FROM story_character c WHERE c.franchise_id=f.id) AS characters,"
                    "(SELECT count(*) FROM franchise_phase h WHERE h.franchise_id=f.id) AS phases,"
                    "(SELECT xm.title " + seen + " ORDER BY h.released_at DESC,xm.id DESC LIMIT 1) AS last_title,(SELECT max(h.released_at) " + seen + ") AS last_released_at,"
                    "COALESCE((SELECT sum(h.admissions) " + seen + "),0) AS admissions,"
                    "(SELECT g.name FROM franchise_film x JOIN genre g ON g.code=x.genre_code WHERE x.franchise_id=f.id ORDER BY x.relation='original' DESC,x.id LIMIT 1) AS genre_name,"
                    "(SELECT x.genre_code FROM franchise_film x WHERE x.franchise_id=f.id ORDER BY x.relation='original' DESC,x.id LIMIT 1) AS genre,"
                    "(SELECT c.name FROM story_character c WHERE c.id=" + star + ") AS hero," + last_performer(star, "p.name") + " AS hero_actor";
                q.from = "franchise f JOIN company co ON co.id=f.owner_id";
                if (r.role == "mine") q.where.push_back("f.owner_id=" + player);
                else if (r.role == "industry") q.where.push_back("f.owner_id<>" + player);
                else if (r.role == "partners") q.where.push_back("co.status='active' AND EXISTS(SELECT 1 " + seen + ")");
                if (r.entity_id > 0) add_int_filter(q, "f.id=?", r.entity_id);
                add_text_filter(q, "f.name", r.text);
                q.sorts = {{"name", "f.name COLLATE NOCASE"}, {"standing", "f.standing"}, {"films", "films"}, {"admissions", "admissions"},
                           {"owner", "co.name COLLATE NOCASE"}, {"last", "last_released_at"}, {"created", "f.created_at"}};
                q.default_sort = "standing";
                q.default_ascending = false;
                q.tiebreak = "f.id";
                return true;
            }
            if (r.kind == "franchise_films")
            {
                const std::string mine = "f.owner_id=" + player;
                q.select =
                    "x.id,x.franchise_id,f.name AS franchise_name,(" + mine + ") AS is_mine,x.relation,x.follows_id,(SELECT COALESCE(bp.working_title,b.title) FROM franchise_film b "
                    "LEFT JOIN project bp ON bp.id=b.project_id WHERE b.id=x.follows_id) AS follows_title,x.partner_id,pa.name AS partner_name,(pa.owner_id=" + player + ") AS partner_is_mine,"
                    "po.name AS partner_owner,x.continuity,x.story_order,x.phase_id,ph.name AS phase_name,ph.ordinal AS phase_no,COALESCE(mv.title,pr.working_title,x.title) AS title,"
                    "g.code AS genre,g.name AS genre_name,CASE WHEN x.dropped_at IS NOT NULL THEN 'dropped' WHEN hr.movie_id IS NOT NULL THEN 'released' WHEN mv.id IS NOT NULL THEN 'finished' "
                    "WHEN x.project_id IS NOT NULL THEN 'in_production' WHEN x.announced_at IS NOT NULL THEN 'announced' ELSE 'planned' END AS state,pr.stage,"
                    "CASE WHEN " + mine + " THEN x.project_id END AS project_id,mv.id AS movie_id,x.created_at,x.announced_at,x.dropped_at,hr.released_at,hr.audience_score,hr.admissions,"
                    "CASE WHEN " + mine + " THEN x.buzz END AS buzz,"
                    "CASE WHEN x.partner_id IS NULL THEN '' WHEN pa.owner_id=f.owner_id THEN 'own' WHEN NOT " + mine + " THEN '' ELSE COALESCE((SELECT k.state FROM crossover_permit k WHERE k.film_id=x.id "
                    " ORDER BY k.id DESC LIMIT 1),(SELECT 'asked' FROM crossover_talk t WHERE t.film_id=x.id AND t.status='open'),'needed') END AS permit_state,"
                    "CASE WHEN " + mine + " THEN (SELECT k.ends_at FROM crossover_permit k WHERE k.film_id=x.id AND k.state='active') END AS permit_ends_at,"
                    "(x.project_id IS NULL AND x.dropped_at IS NULL AND (x.follows_id IS NULL OR EXISTS(SELECT 1 FROM franchise_film b WHERE b.id=x.follows_id AND b.project_id IS NOT NULL))) AS can_start";
                q.from = "franchise_film x JOIN franchise f ON f.id=x.franchise_id LEFT JOIN franchise pa ON pa.id=x.partner_id LEFT JOIN company po ON po.id=pa.owner_id "
                         "LEFT JOIN franchise_phase ph ON ph.id=x.phase_id LEFT JOIN project pr ON pr.id=x.project_id LEFT JOIN project_plan pl ON pl.project_id=x.project_id "
                         "LEFT JOIN movie mv ON mv.project_id=x.project_id LEFT JOIN public_release hr ON hr.movie_id=mv.id JOIN genre g ON g.code=COALESCE(mv.genre_code,pr.genre_code,x.genre_code)";
                q.where.push_back("(" + mine + " OR x.announced_at IS NOT NULL OR mv.id IS NOT NULL OR pl.greenlit_at IS NOT NULL)");
                if (r.entity_id > 0)
                {
                    q.where.push_back("(x.franchise_id=? OR x.partner_id=?)");
                    q.params.push_back({false, r.entity_id, ""});
                    q.params.push_back({false, r.entity_id, ""});
                }
                else q.where.push_back(mine);
                if (r.role == "open") q.where.push_back("x.project_id IS NULL");
                else if (r.role == "unfinished") q.where.push_back("mv.id IS NULL");
                if (r.role != "all") q.where.push_back("x.dropped_at IS NULL");
                q.sorts = {{"story", "x.continuity,x.story_order"}, {"release", "COALESCE(hr.released_at,mv.created_at,9000000000000)"}, {"created", "x.created_at"}};
                q.default_sort = "story";
                q.tiebreak = "x.id";
                return true;
            }
            if (r.kind == "franchise_characters")
            {
                if (r.entity_id <= 0) return fail(error_message, "franchise_characters requires entity_id (franchise).");
                q.select =
                    "c.id,c.franchise_id,c.name,c.created_at,(SELECT count(*) FROM character_appearance a WHERE a.character_id=c.id) AS films,"
                    "(SELECT count(*) FROM character_appearance a WHERE a.character_id=c.id AND a.role_kind='lead_actor') AS leads,"
                    "(SELECT count(DISTINCT a.person_id) FROM character_appearance a WHERE a.character_id=c.id) AS performers," +
                    last_performer("c.id", "a.person_id") + " AS performer_id," + last_performer("c.id", "p.name") + " AS performer_name," + last_performer("c.id", "p.status") +
                    " AS performer_status," + last_performer("c.id", "mv.title") + " AS last_title";
                q.from = "story_character c";
                add_int_filter(q, "c.franchise_id=?", r.entity_id);
                q.sorts = {{"films", "films"}, {"name", "c.name COLLATE NOCASE"}};
                q.default_sort = "films";
                q.default_ascending = false;
                q.tiebreak = "c.id";
                return true;
            }
            if (r.kind == "character_appearances")
            {
                if (r.entity_id <= 0) return fail(error_message, "character_appearances requires entity_id (character).");
                q.select = "a.movie_id,mv.title,a.person_id,p.name AS person_name,a.role_kind,a.billing_order,hr.released_at,hr.audience_score";
                q.from = "character_appearance a JOIN movie mv ON mv.id=a.movie_id JOIN person p ON p.id=a.person_id LEFT JOIN public_release hr ON hr.movie_id=mv.id";
                add_int_filter(q, "a.character_id=?", r.entity_id);
                q.sorts = {{"made", "mv.created_at"}};
                q.default_sort = "made";
                q.tiebreak = "a.movie_id";
                return true;
            }
            if (r.kind == "franchise_parts")
            {
                // Parts in finished films of the franchise that no character has been named for.
                if (r.entity_id <= 0) return fail(error_message, "franchise_parts requires entity_id (franchise).");
                q.select = "mc.id,mv.id AS movie_id,mv.title,mc.person_id,p.name AS person_name,mc.role_kind,mc.billing_order";
                q.from = "franchise_film x JOIN franchise f ON f.id=x.franchise_id JOIN movie mv ON mv.project_id=x.project_id JOIN movie_credit mc ON mc.movie_id=mv.id "
                         "AND mc.role_kind IN('lead_actor','supporting_actor') JOIN person p ON p.id=mc.person_id";
                q.where.push_back("f.owner_id=" + player);
                q.where.push_back("NOT EXISTS(SELECT 1 FROM character_appearance a WHERE a.movie_id=mv.id AND a.person_id=mc.person_id)");
                add_int_filter(q, "x.franchise_id=?", r.entity_id);
                q.sorts = {{"made", "mv.created_at"}};
                q.default_sort = "made";
                q.tiebreak = "mc.role_kind,mc.billing_order,mc.id";
                return true;
            }
            if (r.kind == "franchise_phases")
            {
                if (r.entity_id <= 0) return fail(error_message, "franchise_phases requires entity_id (franchise).");
                q.select = "h.id,h.ordinal,h.name,(SELECT count(*) FROM franchise_film x WHERE x.phase_id=h.id AND x.dropped_at IS NULL) AS films,"
                           "(SELECT count(*) FROM franchise_film x JOIN movie m ON m.project_id=x.project_id WHERE x.phase_id=h.id) AS made";
                q.from = "franchise_phase h JOIN franchise f ON f.id=h.franchise_id";
                q.where.push_back("f.owner_id=" + player);
                add_int_filter(q, "h.franchise_id=?", r.entity_id);
                q.sorts = {{"order", "h.ordinal"}};
                q.default_sort = "order";
                q.tiebreak = "h.id";
                return true;
            }
            if (r.kind == "franchise_history")
            {
                if (r.entity_id <= 0) return fail(error_message, "franchise_history requires entity_id (franchise).");
                q.select = "s.id,s.at_minute AS changed_at,s.reason,s.before_standing,s.after_standing,COALESCE(mv.title,x.title) AS title,x.relation";
                q.from = "franchise_standing s JOIN franchise_film x ON x.id=s.film_id LEFT JOIN movie mv ON mv.project_id=x.project_id";
                add_int_filter(q, "s.franchise_id=?", r.entity_id);
                q.sorts = {{"at", "s.at_minute"}};
                q.default_sort = "at";
                q.tiebreak = "s.id";
                return true;
            }
            if (r.kind == "franchise_candidates")
            {
                // Own finished films a franchise can grow out of.
                q.select = "mv.id,mv.title,g.name AS genre_name,hr.released_at,hr.audience_score,hr.admissions,(SELECT p.name FROM movie_credit mc JOIN person p ON p.id=mc.person_id "
                           "WHERE mc.movie_id=mv.id AND mc.role_kind='lead_actor' AND mc.billing_order=1) AS lead_actor";
                q.from = "movie mv JOIN project pr ON pr.id=mv.project_id JOIN genre g ON g.code=mv.genre_code LEFT JOIN public_release hr ON hr.movie_id=mv.id";
                q.where.push_back(own_project);
                q.where.push_back("NOT EXISTS(SELECT 1 FROM franchise_film x WHERE x.project_id=pr.id) AND NOT EXISTS(SELECT 1 FROM remake_project x WHERE x.project_id=pr.id)");
                q.sorts = {{"made", "mv.created_at"}, {"score", "hr.audience_score"}};
                q.default_sort = "made";
                q.default_ascending = false;
                q.tiebreak = "mv.id DESC";
                return true;
            }
            if (r.kind == "crossover_talks")
            {
                const std::string own = "(k.owner_id=" + player + ")";
                q.select =
                    "k.id,k.film_id,x.title,x.franchise_id AS asker_franchise_id,af.name AS asker_franchise,k.franchise_id,f.name AS franchise_name,CASE WHEN " + own +
                    " THEN 'owner' ELSE 'asker' END AS my_side,CASE WHEN " + own + " THEN k.asker_id ELSE k.owner_id END AS other_id,CASE WHEN " + own +
                    " THEN ask.name ELSE own.name END AS other_name,k.opened_at,k.status,k.closed_at,k.reason,o.revision,o.is_final,o.fee_minor,o.currency_code,o.created_at AS offered_at,"
                    "o.expires_at,CASE WHEN o.from_side='owner' THEN " + own + " ELSE NOT " + own + " END AS last_is_mine,"
                    "CASE WHEN k.status<>'open' THEN k.status WHEN (k.awaiting='owner')=" + own + " THEN 'mine' ELSE 'theirs' END AS state,"
                    "(SELECT count(*) FROM crossover_offer z WHERE z.talk_id=k.id AND (z.from_side='owner')=" + own + ") AS my_rounds,"
                    "p.state AS permit_state,p.ends_at AS permit_ends_at,CASE WHEN " + own + " THEN p.fee_minor ELSE p.holder_fee_minor END AS paid_minor,"
                    "CASE WHEN " + own + " THEN p.currency_code ELSE p.holder_currency END AS paid_currency";
                q.from = "crossover_talk k JOIN crossover_offer o ON o.talk_id=k.id AND o.revision=(SELECT max(z.revision) FROM crossover_offer z WHERE z.talk_id=k.id) "
                         "JOIN franchise_film x ON x.id=k.film_id JOIN franchise af ON af.id=x.franchise_id JOIN franchise f ON f.id=k.franchise_id JOIN company own ON own.id=k.owner_id "
                         "JOIN company ask ON ask.id=k.asker_id LEFT JOIN crossover_permit p ON p.talk_id=k.id";
                q.where.push_back(player + " IN(k.owner_id,k.asker_id)");
                if (r.role == "open") q.where.push_back("k.status='open'");
                else if (r.role == "waiting") q.where.push_back("k.status='open' AND (k.awaiting='owner')=" + own);
                if (r.entity_id > 0) add_int_filter(q, "k.id=?", r.entity_id);
                q.sorts = {{"recent", "o.created_at"}, {"fee", "o.fee_minor"}};
                q.default_sort = "recent";
                q.default_ascending = false;
                q.tiebreak = "k.id DESC";
                return true;
            }
            if (r.kind == "reputation_history")
            {
                // Public: the trade press reports why a studio's standing moved.
                q.select =
                    "h.id,h.company_id,co.name AS company_name,h.at_minute AS changed_at,h.before_rating,h.after_rating,"
                    "h.after_rating-h.before_rating AS change,h.reason,h.run_id,COALESCE(mv.title,amv.title) AS title,r.verdict,f.audience_score,"
                    "ac.name AS award_category,ab.name AS award_body,ae.edition AS award_edition";
                q.from = "reputation_history h JOIN company co ON co.id=h.company_id LEFT JOIN release_run r ON r.id=h.run_id "
                         "LEFT JOIN movie mv ON mv.id=r.movie_id LEFT JOIN film_result f ON f.run_id=h.run_id "
                         "LEFT JOIN award_nomination an ON an.id=h.award_nomination_id LEFT JOIN movie amv ON amv.id=an.movie_id "
                         "LEFT JOIN award_category ac ON ac.id=an.category_id LEFT JOIN award_event ae ON ae.id=ac.award_event_id "
                         "LEFT JOIN award_body ab ON ab.id=ae.body_id";
                if (r.entity_id > 0) add_int_filter(q, "h.company_id=?", r.entity_id);
                else q.where.push_back("h.company_id=" + player);
                q.sorts = {{"at", "h.at_minute"}, {"change", "change"}};
                q.default_sort = "at";
                q.default_ascending = false;
                q.tiebreak = "h.id DESC";
                return true;
            }
            // ---------------------------------------------------------------- T5 profiles (public facts only)
            if (r.kind == "movie_profile")
            {
                if (r.entity_id <= 0) return fail(error_message, "movie_profile requires entity_id (movie).");
                const std::string latest_run =
                    "(SELECT r2.id FROM release_run r2 WHERE r2.movie_id=mv.id AND r2.status<>'cancelled' ORDER BY r2.id DESC LIMIT 1)";
                q.select =
                    "mv.id,mv.title,mv.genre_code AS genre,g.name AS genre_name,l.name AS language_name,mv.runtime_minutes,"
                    "(SELECT f.id FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id WHERE x.project_id=pr.id) AS franchise_id,"
                    "(SELECT f.name FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id WHERE x.project_id=pr.id) AS franchise_name,"
                    "(SELECT x.relation FROM franchise_film x WHERE x.project_id=pr.id) AS relation,"
                    "co.id AS studio_id,co.name AS studio_name,(co.id=" + player + ") AS is_mine,pr.stage,"
                    "hr.origin,mk.code AS market_code,mk.name AS market_name,hr.released_at,hr.gross_minor,hr.currency_code,"
                    "hr.admissions,hr.audience_score,f.markets AS result_markets,f.total_admissions,f.completed_at," +
                    latest_run + " AS run_id,(SELECT r3.status FROM release_run r3 WHERE r3.id=" + latest_run + ") AS run_status,"
                    "(SELECT r3.release_at FROM release_run r3 WHERE r3.id=" + latest_run + ") AS release_at,"
                    "(SELECT CAST(avg(v.score) AS INTEGER) FROM press_review v WHERE v.movie_id=mv.id) AS critics,(SELECT count(*) FROM press_review v WHERE v.movie_id=mv.id) AS reviews";
                q.from =
                    "movie mv JOIN project pr ON pr.id=mv.project_id JOIN company co ON co.id=pr.lead_company_id "
                    "JOIN genre g ON g.code=mv.genre_code JOIN language l ON l.code=mv.language_code "
                    "LEFT JOIN public_release hr ON hr.movie_id=mv.id LEFT JOIN market mk ON mk.id=hr.market_id "
                    "LEFT JOIN film_result f ON f.movie_id=mv.id";
                add_int_filter(q, "mv.id=?", r.entity_id);
                q.sorts = {{"id", "mv.id"}};
                q.default_sort = "id";
                q.tiebreak = "mv.id";
                return true;
            }
            if (r.kind == "movie_credits")
            {
                if (r.entity_id <= 0) return fail(error_message, "movie_credits requires entity_id (movie).");
                std::int64_t home = 0;
                if (!player_home_market(conn, home)) return fail(error_message, conn.last_error());
                q.select =
                    "mc.id,mc.person_id,p.name,mc.role_kind,mc.billing_order,mk.code AS market_code,"
                    "(SELECT group_concat(c.name, ', ') FROM character_appearance a JOIN story_character c ON c.id=a.character_id WHERE a.movie_id=mc.movie_id AND a.person_id=mc.person_id) AS character_name,"
                    "(SELECT pp.rating FROM person_popularity pp WHERE pp.person_id=p.id AND pp.market_id=" + std::to_string(home) +
                    " ORDER BY pp.at_minute DESC LIMIT 1) AS popularity";
                q.from = "movie_credit mc JOIN person p ON p.id=mc.person_id JOIN market mk ON mk.id=p.home_market_id";
                add_int_filter(q, "mc.movie_id=?", r.entity_id);
                q.sorts = {{"billing", "CASE mc.role_kind WHEN 'director' THEN 0 WHEN 'lead_actor' THEN 1 WHEN 'writer' THEN 2 ELSE 3 END,mc.billing_order"}};
                q.default_sort = "billing";
                q.tiebreak = "mc.id";
                return true;
            }
            if (r.kind == "movie_markets")
            {
                // Box office by market is public; terms and receipts stay on the Box Office page for own runs.
                if (r.entity_id <= 0) return fail(error_message, "movie_markets requires entity_id (movie).");
                q.select =
                    "rm.run_id,rm.market_id,mk.code AS market_code,mk.name AS market_name,mk.currency_code,d.name AS distributor_name,"
                    "rm.status,r.kind AS run_kind,r.release_at,rm.ended_at,rm.admissions_total,rm.gross_total_minor,"
                    "CASE WHEN rm.wom IS NULL THEN NULL ELSE rm.wom/100 END AS audience_score";
                q.from = "release_market rm JOIN release_run r ON r.id=rm.run_id JOIN market mk ON mk.id=rm.market_id "
                         "JOIN distribution_contract k ON k.id=rm.contract_id JOIN company d ON d.id=k.distributor_id";
                add_int_filter(q, "r.movie_id=?", r.entity_id);
                q.where.push_back("rm.status<>'cancelled'");
                q.sorts = {{"admissions", "rm.admissions_total"}, {"market", "mk.id"}};
                q.default_sort = "admissions";
                q.default_ascending = false;
                q.tiebreak = "rm.market_id";
                return true;
            }
            if (r.kind == "person_profile")
            {
                if (r.entity_id <= 0) return fail(error_message, "person_profile requires entity_id (person).");
                std::int64_t home = 0;
                if (!player_home_market(conn, home)) return fail(error_message, conn.last_error());
                const std::string films =
                    "FROM movie_credit mc JOIN public_release hr ON hr.movie_id=mc.movie_id WHERE mc.person_id=p.id";
                q.select =
                    "p.id,p.name,p.status,p.born_at,p.debut_at,mk.id AS market_id,mk.code AS market_code,mk.name AS market_name,"
                    "(SELECT pf.profession FROM person_profession pf WHERE pf.person_id=p.id AND pf.is_primary=1) AS primary_profession,"
                    "(SELECT group_concat(pf.profession, ',' ORDER BY pf.is_primary DESC, pf.profession) FROM person_profession pf WHERE pf.person_id=p.id) AS professions,"
                    "(SELECT pp.rating FROM person_popularity pp WHERE pp.person_id=p.id AND pp.market_id=" + std::to_string(home) +
                    " ORDER BY pp.at_minute DESC LIMIT 1) AS popularity,"
                    "(SELECT count(*) FROM movie_credit mc WHERE mc.person_id=p.id) AS credits,"
                    "(SELECT count(DISTINCT mc.movie_id) " + films + ") AS released_films,"
                    "(SELECT CAST(round(avg(hr.audience_score)) AS INTEGER) " + films + ") AS avg_score,"
                    "(SELECT max(hr.audience_score) " + films + ") AS best_score,"
                    "(SELECT max(hr.released_at) " + films + ") AS last_release_at,"
                    "(SELECT count(*) FROM talent_contract tc WHERE tc.person_id=p.id AND tc.status='active') AS active_contracts";
                q.from = "person p JOIN market mk ON mk.id=p.home_market_id";
                add_int_filter(q, "p.id=?", r.entity_id);
                q.sorts = {{"id", "p.id"}};
                q.default_sort = "id";
                q.tiebreak = "p.id";
                return true;
            }
            if (r.kind == "person_popularity")
            {
                // Latest rating in each market with the change from the snapshot before it.
                if (r.entity_id <= 0) return fail(error_message, "person_popularity requires entity_id (person).");
                const std::string latest =
                    "(SELECT max(x.at_minute) FROM person_popularity x WHERE x.person_id=pp.person_id AND x.market_id=pp.market_id)";
                q.select =
                    "pp.market_id,mk.code AS market_code,mk.name AS market_name,pp.rating,pp.at_minute AS changed_at,"
                    "pp.rating-COALESCE((SELECT y.rating FROM person_popularity y WHERE y.person_id=pp.person_id AND y.market_id=pp.market_id "
                    "AND y.at_minute<pp.at_minute ORDER BY y.at_minute DESC LIMIT 1),pp.rating) AS change,"
                    "(SELECT count(*) FROM person_popularity z WHERE z.person_id=pp.person_id AND z.market_id=pp.market_id) AS snapshots";
                q.from = "person_popularity pp JOIN market mk ON mk.id=pp.market_id";
                add_int_filter(q, "pp.person_id=?", r.entity_id);
                q.where.push_back("pp.at_minute=" + latest);
                q.sorts = {{"rating", "pp.rating"}, {"market", "mk.id"}};
                q.default_sort = "rating";
                q.default_ascending = false;
                q.tiebreak = "pp.market_id";
                return true;
            }
            // ---------------------------------------------------------------- T6.4 awards and festivals (jury scores never leave the engine)
            if (r.kind == "award_editions")
            {
                const std::string in_event =
                    "FROM award_nomination n JOIN award_category c ON c.id=n.category_id WHERE c.award_event_id=e.id AND c.code<>'jury_prize'";
                q.select =
                    "e.id,e.body_id,b.name AS body_name,b.short_name,b.scope,mk.id AS market_id,COALESCE(mk.code,'ALL') AS market_code,"
                    "COALESCE(mk.name,'All markets') AS market_name,e.edition,e.status,e.eligible_from,e.eligible_until,e.reminder_at,"
                    "e.entries_close_at,e.nominations_at,e.opens_at,e.ceremony_at,e.eligible_films,"
                    "(SELECT count(*) FROM award_entry x WHERE x.award_event_id=e.id) AS entries,"
                    "(SELECT count(*) FROM award_entry x WHERE x.award_event_id=e.id AND x.company_id=" + player + ") AS my_entries,"
                    "(SELECT count(*) " + in_event + ") AS nominations,"
                    "(SELECT count(*) " + in_event + " AND n.company_id=" + player + ") AS my_nominations,"
                    "(SELECT count(*) FROM award_result ar JOIN award_nomination n ON n.id=ar.nomination_id JOIN award_category c ON c.id=ar.category_id "
                    "WHERE c.award_event_id=e.id AND n.company_id=" + player + ") AS my_wins,"
                    "(SELECT mv.title FROM award_result ar JOIN award_category c ON c.id=ar.category_id AND c.code IN('best_film','grand_prize') "
                    "JOIN award_nomination n ON n.id=ar.nomination_id JOIN movie mv ON mv.id=n.movie_id WHERE c.award_event_id=e.id) AS best_film";
                q.from = "award_event e JOIN award_body b ON b.id=e.body_id LEFT JOIN market mk ON mk.id=b.market_id";
                if (r.market_id > 0) add_int_filter(q, "b.market_id=?", r.market_id);
                if (r.entity_id > 0) add_int_filter(q, "e.id=?", r.entity_id);
                if (r.role == "open" || r.role == "nominated" || r.role == "complete" || r.role == "skipped") add_text_param_filter(q, "e.status=?", r.role);
                else if (r.role == "decided") q.where.push_back("e.status IN('nominated','complete','skipped')");
                else if (r.role == "national" || r.role == "international" || r.role == "festival") add_text_param_filter(q, "b.scope=?", r.role);
                add_text_filter(q, "b.name", r.text);
                q.sorts = {{"ceremony", "e.ceremony_at"}, {"edition", "e.edition"}, {"market", "mk.id"}, {"entries", "e.entries_close_at"}};
                q.default_sort = "ceremony";
                q.default_ascending = false;
                q.tiebreak = "b.id,e.id";
                return true;
            }
            if (r.kind == "award_nominations" || r.kind == "movie_awards" || r.kind == "person_awards")
            {
                const char* need = r.kind == "award_nominations" ? "award_nominations requires entity_id (award event)."
                                   : r.kind == "movie_awards"    ? "movie_awards requires entity_id (movie)."
                                                                 : "person_awards requires entity_id (person).";
                if (r.entity_id <= 0) return fail(error_message, need);
                // A festival's lineup is one row per film; the prize it won (Grand or Jury Prize) is on that row.
                const std::string won =
                    "CASE WHEN b.scope='festival' THEN (SELECT c2.name FROM award_result r2 JOIN award_nomination n2 ON n2.id=r2.nomination_id "
                    "JOIN award_category c2 ON c2.id=r2.category_id WHERE c2.award_event_id=e.id AND n2.movie_id=n.movie_id ORDER BY c2.display_order LIMIT 1) "
                    "WHEN ar.nomination_id IS NOT NULL THEN c.name END";
                const std::string prize =
                    "CASE WHEN b.scope='festival' THEN (SELECT r2.prize_minor FROM award_result r2 JOIN award_nomination n2 ON n2.id=r2.nomination_id "
                    "JOIN award_category c2 ON c2.id=r2.category_id WHERE c2.award_event_id=e.id AND n2.movie_id=n.movie_id ORDER BY c2.display_order LIMIT 1) "
                    "ELSE ar.prize_minor END";
                const std::string prize_currency =
                    "CASE WHEN b.scope='festival' THEN (SELECT r2.prize_currency_code FROM award_result r2 JOIN award_nomination n2 ON n2.id=r2.nomination_id "
                    "JOIN award_category c2 ON c2.id=r2.category_id WHERE c2.award_event_id=e.id AND n2.movie_id=n.movie_id ORDER BY c2.display_order LIMIT 1) "
                    "ELSE ar.prize_currency_code END";
                q.select =
                    "n.id,e.id AS award_event_id,b.name AS body_name,b.scope,COALESCE(mk.code,'ALL') AS market_code,e.edition,e.status,e.ceremony_at,"
                    "c.id AS category_id,c.code AS category_code,CASE WHEN b.scope='festival' THEN 'In Competition' ELSE c.name END AS category_name,"
                    "c.display_order,c.subject_kind,n.movie_id,mv.title,n.person_id,p.name AS person_name,n.company_id,co.name AS studio_name,"
                    "(n.company_id=" + player + ") AS is_mine,((" + won + ") IS NOT NULL) AS is_winner,(" + won + ") AS prize_name,"
                    "(" + prize + ") AS prize_minor,(" + prize_currency + ") AS prize_currency,"
                    "CASE WHEN (" + won + ") IS NOT NULL THEN CASE WHEN b.scope='festival' THEN (" + won + ") ELSE 'Winner' END "
                    "WHEN b.scope='festival' THEN 'Selected' ELSE 'Nominee' END AS result,"
                    "(SELECT count(*) FROM award_result x JOIN award_category cx ON cx.id=x.category_id WHERE cx.award_event_id=e.id)>0 AS decided";
                q.from = "award_nomination n JOIN award_category c ON c.id=n.category_id JOIN award_event e ON e.id=c.award_event_id "
                         "JOIN award_body b ON b.id=e.body_id LEFT JOIN market mk ON mk.id=b.market_id JOIN movie mv ON mv.id=n.movie_id "
                         "JOIN company co ON co.id=n.company_id LEFT JOIN person p ON p.id=n.person_id LEFT JOIN award_result ar ON ar.nomination_id=n.id";
                q.where.push_back("c.code<>'jury_prize'");
                if (r.kind == "award_nominations") add_int_filter(q, "e.id=?", r.entity_id);
                else if (r.kind == "movie_awards") add_int_filter(q, "n.movie_id=?", r.entity_id);
                else add_int_filter(q, "n.person_id=?", r.entity_id);
                if (r.role == "wins") q.where.push_back("(" + won + ") IS NOT NULL");
                if (r.market_id > 0) add_int_filter(q, "b.market_id=?", r.market_id);
                q.sorts = {{"category", "e.ceremony_at DESC,c.display_order"}, {"ceremony", "e.ceremony_at"}};
                q.default_sort = "category";
                q.tiebreak = "n.id";
                return true;
            }
            if (r.kind == "award_entries")
            {
                // The player's own entries (fees and campaigns are the player's private spending).
                q.select =
                    "x.id,x.award_event_id,b.name AS body_name,b.scope,e.edition,e.status,e.entries_close_at,x.movie_id,mv.title,x.entered_at,"
                    "x.fee_minor,x.campaign_minor,x.currency_code";
                q.from = "award_entry x JOIN award_event e ON e.id=x.award_event_id JOIN award_body b ON b.id=e.body_id JOIN movie mv ON mv.id=x.movie_id";
                q.where.push_back("x.company_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "x.award_event_id=?", r.entity_id);
                q.sorts = {{"entered", "x.entered_at"}};
                q.default_sort = "entered";
                q.default_ascending = false;
                q.tiebreak = "x.id";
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
            "(SELECT count(*) FROM market),(SELECT count(*) FROM company),(SELECT count(*) FROM person),(SELECT count(*) FROM movie),"
            "co.reputation,"
            "(SELECT COALESCE(sum(k.remaining_minor),0) FROM commitment k WHERE k.company_id=c.player_company_id AND k.status='open' "
            " AND k.currency_code=co.operating_currency),"
            "(SELECT count(*) FROM release_run r WHERE r.producer_id=c.player_company_id AND r.kind='original' AND r.status IN('playing','completed')) "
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
        out.reputation = st.column_int64(21);
        out.committed_minor = st.column_int64(22);
        out.films_released = st.column_int64(23);

        auto ev = reader.prepare(("SELECT e.due_minute,e.kind FROM scheduled_event e WHERE e.state='pending' AND " +
                                 visible_event("(SELECT player_company_id FROM career WHERE id=1)") + " ORDER BY e.due_minute,e.priority,e.sequence LIMIT 1;").c_str());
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
