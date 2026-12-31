#include "studio_operations.h"

#include "awards.h"
#include "businesses.h"
#include "cinebook.h"
#include "crew.h"
#include "coproductions.h"
#include "dubbing.h"
#include "exchange_rates.h"
#include "film_dates.h"
#include "film_facts.h"
#include "film_plan.h"
#include "people_traits.h"

#include "franchise_phases.h"
#include "franchises.h"
#include "long_term.h"
#include "media.h"
#include "rereleases.h"
#include "premium_formats.h"
#include "publicity.h"
#include "ancillary_rights.h"
#include "streaming_rights.h"
#include "release_operations.h"
#include "cast_size.h"
#include "film_shares.h"
#include "studio_economy.h"
#include "talent_earnings.h"
#include "talent_wishes.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/hash/fnv1a.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"
#include "world_data_pack.h"

#include <algorithm>
#include <iterator>
#include <tuple>
#include <vector>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace studio_detail;

    namespace
    {
        namespace cal = core::calendar;

        constexpr std::size_t kFundsPrefix = sizeof("insufficient_funds: ") - 1U;

        bool fail(std::string* error_message, std::string msg)
        {
            if (error_message != nullptr) *error_message = std::move(msg);
            return false;
        }

        OpResult from_error(const std::string& why)
        {
            if (pc::is_insufficient_funds(why)) return OpResult::error("insufficient_funds", why.substr(kFundsPrefix));
            return OpResult::error("failed", why);
        }

        std::string js(const std::string& s) { return "\"" + pc::json_escape(s) + "\""; }
        std::string group_of(std::int64_t project_id) { return "project:" + std::to_string(project_id); }
        std::string num(std::int64_t v) { return std::to_string(v); }

        bool payload_flag(const std::string& payload, const char* key)
        {
            return payload.find(std::string("\"") + key + "\":1") != std::string::npos;
        }

        std::string trim(const std::string& s)
        {
            const auto b = s.find_first_not_of(" \t\r\n");
            if (b == std::string::npos) return std::string();
            const auto e = s.find_last_not_of(" \t\r\n");
            return s.substr(b, e - b + 1);
        }

        bool has_control_chars(const std::string& s)
        {
            for (unsigned char ch : s)
            {
                if (ch < 0x20U || ch == 0x7FU) return true;
            }
            return false;
        }

        const char* stage_for_task(const std::string& kind)
        {
            if (kind == "preproduction") return "preproduction";
            if (kind == "shooting") return "shooting";
            return "postproduction";
        }

        const char* stage_label(const std::string& kind)
        {
            if (kind == "preproduction") return "Pre-production";
            if (kind == "shooting") return "Shooting";
            return "Post-production";
        }

        /** Rolls back everything an operation wrote when it fails. Nested use is fine. */
        class Savepoint
        {
        public:
            explicit Savepoint(SqliteConnection& c) : c_(c) { ok_ = c_.execute("SAVEPOINT studio_op;"); }
            Savepoint(const Savepoint&) = delete;
            Savepoint& operator=(const Savepoint&) = delete;
            ~Savepoint()
            {
                if (ok_ && !released_)
                {
                    c_.execute("ROLLBACK TO studio_op;");
                    c_.execute("RELEASE studio_op;");
                }
            }
            bool ok() const noexcept { return ok_; }
            bool release()
            {
                released_ = c_.execute("RELEASE studio_op;");
                return released_;
            }

        private:
            SqliteConnection& c_;
            bool ok_ = false;
            bool released_ = false;
        };

        bool person_attr(SqliteConnection& conn, std::int64_t person_id, const char* key, std::int64_t& out, std::string* e)
        {
            out = 5000;
            Sql q(conn, "SELECT value FROM person_attribute WHERE person_id=? AND attribute_key=? ORDER BY at_minute DESC LIMIT 1;");
            q.i(person_id).t(key);
            if (q.next()) out = q.col_i(0);
            return q.ok() ? true : q.fail_into(e);
        }

        struct ContractRow
        {
            std::int64_t id = 0;
            std::int64_t person_id = 0;
            std::int64_t role_id = 0;
            std::string role_kind;
            std::int64_t billing = 0;
            std::int64_t fee = 0;
        };

        bool active_contracts(SqliteConnection& conn, std::int64_t project_id, std::vector<ContractRow>& out, std::string* e)
        {
            out.clear();
            Sql q(conn,
                "SELECT c.id,c.person_id,c.project_role_id,r.role_kind,r.billing_order,c.fee_minor FROM talent_contract c "
                "JOIN project_role r ON r.id=c.project_role_id WHERE c.project_id=? AND c.status='active' ORDER BY r.id;");
            q.i(project_id);
            while (q.next())
            {
                out.push_back({q.col_i(0), q.col_i(1), q.col_i(2), q.col_t(3), q.col_i(4), q.col_i(5)});
            }
            return q.ok() ? true : q.fail_into(e);
        }

        std::string contract_commitment_key(std::int64_t contract_id) { return "contract:" + num(contract_id); }
        std::string budget_commitment_key(std::int64_t project_id) { return "budget:" + num(project_id); }

        bool close_commitment_by_key(SqliteConnection& conn, const std::string& key, std::int64_t now, std::string* e)
        {
            std::optional<std::int64_t> id;
            std::int64_t remaining = 0;
            if (!pc::find_commitment(conn, key, id, &remaining, e)) return false;
            if (!id.has_value()) return true;
            return pc::close_commitment(conn, *id, remaining == 0, now, e);
        }

        /** Pays one due fee instalment from its contract's commitment. */
        bool pay_obligation(StudioContext& ctx, std::int64_t obligation_id, const std::string& title, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            Sql q(conn,
                "SELECT o.company_id,o.project_id,o.contract_id,o.milestone,o.amount_minor,o.currency_code,o.status,p.name "
                "FROM payment_obligation o JOIN talent_contract c ON c.id=o.contract_id JOIN person p ON p.id=c.person_id WHERE o.id=?;");
            q.i(obligation_id);
            if (!q.next()) return q.ok() ? fail(e, "Payment obligation not found.") : q.fail_into(e);
            const std::int64_t company = q.col_i(0);
            const std::int64_t project = q.col_i(1);
            const std::int64_t contract = q.col_i(2);
            const std::string milestone = q.col_t(3);
            const std::int64_t amount = q.col_i(4);
            const std::string currency = q.col_t(5);
            const std::string status = q.col_t(6);
            const std::string who = q.col_t(7);
            if (status != "due") return true;

            std::optional<std::int64_t> commitment;
            if (!pc::find_commitment(conn, contract_commitment_key(contract), commitment, nullptr, e)) return false;
            std::int64_t entry = 0;
            if (!pc::pay_expense(conn, company, currency, pc::kAccountTalentFees, amount,
                                 "fee:" + num(contract) + ":" + milestone, group_of(project),
                                 "Fee (" + milestone + "): " + who + " - " + title, ctx.now(), commitment, &entry, e))
            {
                return false;
            }
            Sql upd(conn, "UPDATE payment_obligation SET status='paid',settled_at=?,journal_entry_id=? WHERE id=?;");
            upd.i(ctx.now()).i(entry).i(obligation_id);
            return upd.exec(e) && note_earning(conn, contract, amount, currency, e);
        }

        bool pay_project_obligations(StudioContext& ctx, std::int64_t project_id, const char* milestone, const std::string& title,
                                     std::string* e)
        {
            std::vector<std::int64_t> ids;
            {
                Sql q(ctx.conn(), milestone == nullptr
                    ? "SELECT id FROM payment_obligation WHERE project_id=? AND status='due' ORDER BY id;"
                    : "SELECT id FROM payment_obligation WHERE project_id=? AND status='due' AND milestone=? ORDER BY id;");
                q.i(project_id);
                if (milestone != nullptr) q.t(milestone);
                while (q.next()) ids.push_back(q.col_i(0));
                if (!q.ok()) return q.fail_into(e);
            }
            for (std::int64_t id : ids)
            {
                if (!pay_obligation(ctx, id, title, e)) return false;
            }
            return true;
        }

        struct TaskRow
        {
            std::int64_t id = 0;
            std::int64_t project_id = 0;
            std::string kind;
            std::string state;
            std::int64_t planned_start = 0;
            std::int64_t planned_end = 0;
            std::int64_t budget = 0;
            std::int64_t spent = 0;
            std::int64_t delay_days = 0;
        };

        bool load_task(SqliteConnection& conn, std::int64_t id, TaskRow& out, std::string* e)
        {
            out = TaskRow{};
            Sql q(conn,
                "SELECT id,project_id,kind,state,planned_start,planned_end,budget_minor,spent_minor,delay_days "
                "FROM production_task WHERE id=?;");
            q.i(id);
            if (q.next())
            {
                out = {q.col_i(0), q.col_i(1), q.col_t(2), q.col_t(3), q.col_i(4), q.col_i(5), q.col_i(6), q.col_i(7), q.col_i(8)};
                return true;
            }
            return q.ok() ? true : q.fail_into(e);
        }

        bool load_task_by_kind(SqliteConnection& conn, std::int64_t project_id, const char* kind, TaskRow& out, std::string* e)
        {
            std::int64_t id = 0;
            Sql q(conn, "SELECT id FROM production_task WHERE project_id=? AND kind=?;");
            q.i(project_id).t(kind);
            if (q.next()) id = q.col_i(0);
            if (!q.ok()) return q.fail_into(e);
            out = TaskRow{};
            return id == 0 ? true : load_task(conn, id, out, e);
        }

        OpResult require_studio(StudioContext& ctx, std::int64_t actor, CompanyInfo& c)
        {
            std::string e;
            if (!load_company(ctx.conn(), actor, c, &e)) return from_error(e);
            if (c.id == 0) return OpResult::error("not_found", "Company not found.");
            if (!c.is_studio || !c.active) return OpResult::error("not_owner", "Only an active studio can do this.");
            return OpResult::success(actor);
        }

        OpResult load_owned(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, CompanyInfo& c, ProjectInfo& p)
        {
            OpResult r = require_studio(ctx, actor, c);
            if (!r.ok) return r;
            std::string e;
            if (!load_project(ctx.conn(), project_id, p, &e)) return from_error(e);
            if (p.id == 0) return OpResult::error("not_found", "Project not found.");
            if (p.company_id != actor) return OpResult::error("not_owner", "This project belongs to another studio.");
            return OpResult::success(project_id);
        }

        bool latest_audience(SqliteConnection& conn, std::int64_t project_id, std::int64_t market_id, std::int64_t& awareness,
                             std::int64_t& anticipation, std::string* e)
        {
            awareness = 0;
            anticipation = 0;
            Sql q(conn, "SELECT awareness,anticipation FROM audience_snapshot WHERE project_id=? AND market_id=? ORDER BY id DESC LIMIT 1;");
            q.i(project_id).i(market_id);
            if (q.next())
            {
                awareness = q.col_i(0);
                anticipation = q.col_i(1);
            }
            return q.ok() ? true : q.fail_into(e);
        }

        bool insert_snapshot(SqliteConnection& conn, std::int64_t project_id, std::int64_t market_id, std::int64_t at,
                             std::int64_t awareness, std::int64_t anticipation, std::optional<std::int64_t> campaign_id,
                             const char* source, std::string* e)
        {
            Sql ins(conn,
                "INSERT INTO audience_snapshot(project_id,market_id,at_minute,awareness,anticipation,campaign_id,source) VALUES(?,?,?,?,?,?,?);");
            ins.i(project_id).i(market_id).i(at).i(clamp_i64(awareness, 0, 10000)).i(clamp_i64(anticipation, 0, 10000))
                .opt(campaign_id).t(source);
            return ins.exec(e);
        }

        /** Band [read - half, read + half] around a noisy reading of `truth`, clamped to the scale. */
        void estimate_band(core::random::RandomEngine& rng, std::int64_t truth, std::int64_t read_noise, std::int64_t half,
                           std::int64_t& low, std::int64_t& high)
        {
            const std::int64_t noise = uniform_i64(rng, -read_noise, read_noise);
            const std::int64_t read = clamp_i64(truth + noise, 0, 10000);
            low = clamp_i64(read - half, 0, 10000);
            high = clamp_i64(read + half, 0, 10000);
        }
    }

    // =====================================================================
    // Context
    // =====================================================================

    StudioContext StudioContext::for_event(EventContext& ectx)
    {
        EventContext* ev = &ectx;
        return StudioContext(
            ectx.conn(), ectx.state(), ectx.rng(), ectx.event().due_minute,
            [ev](std::int64_t due, std::int32_t priority, const std::string& kind, std::optional<std::int64_t> subject,
                 const std::string& payload, std::string* e) { return ev->schedule(due, priority, kind, subject, payload, e); },
            [ev](std::int64_t company, const std::string& kind, const std::string& title, const std::string& body,
                 const std::string& payload, std::string* e) { return ev->notify(company, kind, title, body, payload, {}, false, e); });
    }

    // =====================================================================
    // Shared helpers
    // =====================================================================

    namespace studio_detail
    {
        bool load_company(SqliteConnection& conn, std::int64_t id, CompanyInfo& out, std::string* e)
        {
            out = CompanyInfo{};
            Sql q(conn,
                "SELECT c.name,c.operating_currency,c.home_market_id,c.reputation,c.is_player,c.status,"
                "EXISTS(SELECT 1 FROM company_role r WHERE r.company_id=c.id AND r.role='studio') FROM company c WHERE c.id=?;");
            q.i(id);
            if (q.next())
            {
                out.id = id;
                out.name = q.col_t(0);
                out.currency = q.col_t(1);
                out.home_market_id = q.col_i(2);
                out.reputation = q.col_i(3);
                out.is_player = q.col_i(4) != 0;
                out.active = q.col_t(5) == "active";
                out.is_studio = q.col_i(6) != 0;
                return true;
            }
            return q.ok() ? true : q.fail_into(e);
        }

        bool load_project(SqliteConnection& conn, std::int64_t id, ProjectInfo& out, std::string* e)
        {
            out = ProjectInfo{};
            Sql q(conn,
                "SELECT p.lead_company_id,p.working_title,p.genre_code,p.language_code,p.stage,p.currency_code,p.created_at,"
                "l.budget_tier,l.production_budget_minor,l.planned_preproduction_at,l.preproduction_days,l.shooting_days,"
                "l.postproduction_days,l.greenlit_at,l.suspended_task_id,l.revisions_requested,l.draft_due,l.incidents,"
                "l.contingency_minor,l.announced_at,l.trailer_at,COALESCE(p.second_genre_code,'') "
                "FROM project p JOIN project_plan l ON l.project_id=p.id WHERE p.id=?;");
            q.i(id);
            if (q.next())
            {
                out.id = id;
                out.company_id = q.col_i(0);
                out.title = q.col_t(1);
                out.genre = q.col_t(2);
                out.language = q.col_t(3);
                out.stage = q.col_t(4);
                out.currency = q.col_t(5);
                out.created_at = q.col_i(6);
                out.budget_tier = q.col_t(7);
                out.production_budget = q.col_i(8);
                out.planned_pre = q.col_i(9);
                out.pre_days = q.col_i(10);
                out.shoot_days = q.col_i(11);
                out.post_days = q.col_i(12);
                out.greenlit_at = q.col_opt(13);
                out.suspended_task = q.col_opt(14);
                out.revisions = q.col_i(15);
                out.draft_due = q.col_i(16) != 0;
                out.incidents = q.col_i(17);
                out.contingency = q.col_i(18);
                out.announced_at = q.col_opt(19);
                out.trailer_at = q.col_opt(20);
                out.second_genre = q.col_t(21);
                return true;
            }
            return q.ok() ? true : q.fail_into(e);
        }

        bool load_film_project(SqliteConnection& conn, std::int64_t project_id, ProjectInfo& p, std::string* e)
        {
            if (!load_project(conn, project_id, p, e)) return false;
            if (p.id != 0) return true;
            Sql q(conn, "SELECT p.id,p.lead_company_id,mv.title,mv.genre_code,mv.language_code,p.stage FROM project p JOIN movie mv ON mv.project_id=p.id WHERE p.id=? AND p.origin='generated_history';");
            q.i(project_id);
            if (q.next())
            {
                p.id = q.col_i(0);
                p.company_id = q.col_i(1);
                p.title = q.col_t(2);
                p.genre = q.col_t(3);
                p.language = q.col_t(4);
                p.stage = q.col_t(5);
            }
            return q.ok() ? true : q.fail_into(e);
        }

        bool person_popularity(SqliteConnection& conn, std::int64_t person_id, std::int64_t market_id, std::int64_t& out)
        {
            out = 0;
            Sql q(conn, "SELECT rating FROM person_popularity WHERE person_id=? AND market_id=? ORDER BY at_minute DESC LIMIT 1;");
            q.i(person_id).i(market_id);
            if (q.next()) out = q.col_i(0);
            return q.ok();
        }

        bool exclusive_conflict(SqliteConnection& conn, std::int64_t person_id, std::int64_t start, std::int64_t end,
                                std::optional<std::int64_t> ignore_project, bool& out_conflict, std::string* e)
        {
            Sql q(conn,
                "SELECT 1 FROM resource_reservation WHERE person_id=? AND state='active' AND exclusive=1 "
                "AND starts_at<? AND ends_at>? AND project_id<>? LIMIT 1;");
            q.i(person_id).i(end).i(start).i(ignore_project.value_or(-1));
            out_conflict = q.next();
            return q.ok() ? true : q.fail_into(e);
        }

        std::int64_t plan_anchor(const ProjectInfo& p, std::int64_t now)
        {
            if (p.greenlit_at.has_value()) return p.planned_pre;
            return std::max(p.planned_pre, now + days(7));
        }

        void role_window(const ProjectInfo& p, const std::string& role_kind, std::int64_t anchor, std::int64_t now,
                         std::int64_t& start, std::int64_t& end)
        {
            const std::int64_t pre = days(p.pre_days);
            const std::int64_t shoot = days(p.shoot_days);
            const std::int64_t post = days(p.post_days);
            if (role_kind == "director")
            {
                start = anchor;
                end = anchor + pre + shoot + post;
            }
            else if (role_kind == "writer")
            {
                start = now;
                end = std::max(anchor, now + days(60));
            }
            else if (is_crew_role(role_kind))
            {
                // Planned from the start of pre-production, or from the real dates once the film is being made.
                const std::int64_t from = p.shoot_from != 0 ? p.shoot_from : anchor + pre;
                const std::int64_t until = p.shoot_from != 0 ? p.shoot_until : from + shoot;
                const std::int64_t finished = p.shoot_from != 0 ? p.post_until : until + post;
                if (role_kind == "cinematographer")
                {
                    start = from - days(kCameraLeadInDays);
                    end = until + days(kCameraBufferDays);
                }
                else
                {
                    start = role_kind == "editor" ? until - days(kEditorLeadInDays) : from - days(kComposerLeadInDays);
                    end = finished;
                }
                if (p.shoot_from != 0) start = std::max(start, now);
                end = std::max(end, start + kMinutesPerDay);
            }
            else
            {
                start = anchor + pre - days(kCastLeadInDays);
                end = anchor + pre + shoot + days(kCastBufferDays);
            }
        }

        bool role_is_exclusive(const std::string& role_kind) { return role_kind != "writer" && role_kind != "composer"; }

        std::int64_t track_from(std::int64_t credits, std::int64_t audience_score_sum)
        {
            // Released credits' audience scores (0-100), shrunk toward an unknown-newcomer prior of 40.
            return clamp_i64((audience_score_sum * 100 + 4000 * 2) / (credits + 2), 0, 10000);
        }

        std::int64_t asking_tickets(const std::string& role_kind, std::int64_t popularity, std::int64_t track_record, std::int64_t scale)
        {
            if (realistic(scale))
            {
                const auto pay = [popularity](std::int64_t base, std::int64_t most) { return base + most * popularity / 10'000 * popularity / 10'000 * popularity / 10'000; };
                if (role_kind == "director") return pay(kDirectorPayBase, kDirectorPayMost);
                if (role_kind == "writer") return pay(kWriterPayBase, kWriterPayMost);
                if (role_kind == "cinematographer") return pay(kCinematographerPayBase, kCinematographerPayMost);
                if (role_kind == "composer") return pay(kComposerPayBase, kComposerPayMost);
                if (role_kind == "editor") return pay(kEditorPayBase, kEditorPayMost);
                const std::int64_t star = pay(kLeadPayBase, kLeadPayMost) * (8'500 + track_record * 3 / 10) / 10'000;
                return role_kind == "supporting_actor" ? star * kSupportingPayPct / 100 : star;
            }
            if (role_kind == "director") return kDirectorFeeBase + kDirectorFeePerPopularity * popularity;
            if (role_kind == "writer") return kWriterFeeBase + kWriterFeePerPopularity10 * popularity / 10;
            if (role_kind == "cinematographer") return kCinematographerFeeBase + kCinematographerFeePer10 * popularity / 10;
            if (role_kind == "composer") return kComposerFeeBase + kComposerFeePer10 * popularity / 10;
            if (role_kind == "editor") return kEditorFeeBase + kEditorFeePer10 * popularity / 10;
            const std::int64_t lead = kLeadFeeBase + kLeadFeePerPopularity * popularity + track_record;
            return role_kind == "supporting_actor" ? lead * kSupportingFeePct / 100 : lead;
        }

        std::string role_profession(const std::string& role_kind)
        {
            if (role_kind == "director") return "director";
            if (role_kind == "writer" || is_crew_role(role_kind)) return role_kind;
            return "actor";
        }

        std::string make_logline(core::random::RandomEngine& rng, const std::string& genre_name)
        {
            static const char* kWho[] = {"A retired stunt pilot", "Two estranged sisters", "A small-town reporter", "An exiled chef",
                                         "A rookie detective", "A travelling band", "A widowed inventor", "A reluctant heir",
                                         "A night-shift nurse", "A disgraced coach"};
            static const char* kWhat[] = {"uncovers a secret that", "takes on a rival who", "chases a dream that",
                                          "inherits a house that", "joins a race that", "makes a promise that"};
            static const char* kEnd[] = {"could change everything.", "nobody else believes in.", "tests every loyalty.",
                                         "turns their quiet life upside down.", "comes with a price.", "leads all the way home."};
            const std::string who = kWho[uniform_index(rng, std::size(kWho))];
            const std::string what = kWhat[uniform_index(rng, std::size(kWhat))];
            const std::string end = kEnd[uniform_index(rng, std::size(kEnd))];
            return genre_name + ": " + who + " " + what + " " + end;
        }

        bool count_active_projects(SqliteConnection& conn, std::int64_t company_id, std::int64_t& out, std::string* e)
        {
            Sql q(conn,
                "SELECT count(*) FROM project WHERE lead_company_id=? AND origin='career' "
                "AND stage IN('development','preproduction','shooting','postproduction','suspended');");
            q.i(company_id);
            return q.one(out, e);
        }

        bool latest_script_estimate(SqliteConnection& conn, std::int64_t project_id,
                                    std::optional<std::pair<std::int64_t, std::int64_t>>& out, std::string* e)
        {
            out.reset();
            Sql q(conn, "SELECT estimate_low,estimate_high FROM script_revision WHERE project_id=? ORDER BY revision_no DESC LIMIT 1;");
            q.i(project_id);
            if (q.next()) out = std::make_pair(q.col_i(0), q.col_i(1));
            return q.ok() ? true : q.fail_into(e);
        }

        bool role_is_filled(SqliteConnection& conn, std::int64_t role_id, bool& out, std::string* e)
        {
            Sql q(conn, "SELECT 1 FROM talent_contract WHERE project_role_id=? AND status<>'terminated' LIMIT 1;");
            q.i(role_id);
            out = q.next();
            return q.ok() ? true : q.fail_into(e);
        }

        bool role_has_pending_offer(SqliteConnection& conn, std::int64_t role_id, bool& out, std::string* e)
        {
            Sql q(conn, "SELECT 1 FROM talent_offer WHERE project_role_id=? AND status='pending' LIMIT 1;");
            q.i(role_id);
            out = q.next();
            return q.ok() ? true : q.fail_into(e);
        }

        bool person_on_project(SqliteConnection& conn, std::int64_t person_id, std::int64_t project_id, bool& out, std::string* e)
        {
            Sql q(conn,
                "SELECT 1 FROM talent_contract WHERE person_id=? AND project_id=? AND status<>'terminated' "
                "UNION ALL SELECT 1 FROM talent_offer o JOIN project_role r ON r.id=o.project_role_id "
                "WHERE o.person_id=? AND r.project_id=? AND o.status='pending' LIMIT 1;");
            q.i(person_id).i(project_id).i(person_id).i(project_id);
            out = q.next();
            return q.ok() ? true : q.fail_into(e);
        }
    }

    bool money_scale(SqliteConnection& conn, std::int64_t& out, std::string* e)
    {
        Sql q(conn, "SELECT COALESCE((SELECT money_scale FROM economy WHERE id=1),1);");
        return q.one(out, e);
    }

    std::uint32_t name_style_of_market(SqliteConnection& conn, std::int64_t market_id)
    {
        Sql q(conn, "SELECT code FROM market WHERE id=?;");
        q.i(market_id);
        return name_style_of(q.next() ? q.col_t(0) : std::string(), market_id);
    }

    bool real_countries(SqliteConnection& conn, bool& out, std::string* e)
    {
        std::int64_t found = 0;
        Sql q(conn, "SELECT count(*) FROM rule_version WHERE id=?;");
        q.i(kRuleCountries);
        if (!q.one(found, e)) return false;
        out = found != 0;
        return true;
    }

    bool pay_level(SqliteConnection& conn, std::int64_t market_id, std::int64_t& out_bp, std::string* e)
    {
        out_bp = 10'000;
        Sql q(conn, "SELECT population/1000*admissions_per_capita_milli/10000*demand_index FROM market_snapshot WHERE market_id=? AND EXISTS(SELECT 1 FROM rule_version WHERE id=?) "
                    "ORDER BY at_minute DESC LIMIT 1;");
        q.i(market_id).i(kRuleCountries);
        if (q.next()) out_bp = pay_level_bp(q.col_i(0));
        return q.ok() ? true : q.fail_into(e);
    }

    bool cost_worth(SqliteConnection& conn, std::int64_t company_id, std::int64_t tickets, std::int64_t& out_minor, std::string* e)
    {
        std::int64_t scale = kOldMoneyScale;
        return money_scale(conn, scale, e) && tickets_worth(conn, company_id, tickets * scale, out_minor, e);
    }

    bool tickets_worth(SqliteConnection& conn, std::int64_t company_id, std::int64_t tickets, std::int64_t& out_minor, std::string* e)
    {
        Sql q(conn,
            "SELECT s.avg_ticket_price_minor FROM company c JOIN market_snapshot s ON s.market_id=c.home_market_id "
            "WHERE c.id=? ORDER BY s.at_minute DESC LIMIT 1;");
        q.i(company_id);
        std::int64_t price = 0;
        if (!q.one(price, e)) return false;
        out_minor = tickets * price;
        return true;
    }

    bool public_track_record(SqliteConnection& conn, std::int64_t person_id, std::int64_t& out, std::string* e)
    {
        // Public: released credits and their audience scores, shrunk toward an unknown-newcomer prior.
        Sql q(conn,
            "SELECT count(*),COALESCE(sum(score),0) FROM (" // the two halves of public_release, so that only this person's films are read
            "SELECT h.audience_score AS score FROM movie_credit mc JOIN historical_release h ON h.movie_id=mc.movie_id WHERE mc.person_id=?1 UNION ALL "
            "SELECT f.audience_score FROM movie_credit mc JOIN film_result f ON f.movie_id=mc.movie_id WHERE mc.person_id=?1);");
        q.i(person_id);
        if (!q.next()) return q.ok() ? fail(e, "Track record query returned no row.") : q.fail_into(e);
        out = track_from(q.col_i(0), q.col_i(1));
        return true;
    }

    bool talent_quote(SqliteConnection& conn, std::int64_t person_id, std::int64_t company_id, const std::string& role_kind,
                      std::int64_t& out_fee_minor, std::string* e)
    {
        CompanyInfo c;
        if (!load_company(conn, company_id, c, e)) return false;
        if (c.id == 0) return fail(e, "Company not found.");
        std::int64_t pop = 0;
        if (!person_popularity(conn, person_id, c.home_market_id, pop)) return fail(e, conn.last_error());
        std::int64_t record = 0;
        if (role_kind == "lead_actor" || role_kind == "supporting_actor")
        {
            if (!public_track_record(conn, person_id, record, e)) return false;
        }
        std::int64_t scale = kOldMoneyScale;
        if (!money_scale(conn, scale, e)) return false;
        const std::int64_t tickets = asking_tickets(role_kind, pop, record, scale);
        std::int64_t home = 0, at_home = 0, level = 10'000;
        {
            Sql q(conn, "SELECT home_market_id FROM person WHERE id=?;");
            q.i(person_id);
            if (!q.one(home, e)) return false;
        }
        if (!pay_level(conn, c.home_market_id, level, e) || !tickets_worth(conn, company_id, tickets * level / 10'000, out_fee_minor, e)) return false;
        if (home == c.home_market_id) return true;
        // Nobody works abroad for less than the studio pays its own people, or for less than they could earn at home (ADR 0018).
        std::int64_t there = tickets;
        if (realistic(scale))
        {
            if (!person_popularity(conn, person_id, home, pop)) return fail(e, conn.last_error());
            if (!pay_level(conn, home, level, e)) return false;
            there = std::max(tickets, asking_tickets(role_kind, pop, record, scale)) * level / 10'000;
        }
        if (!tickets_worth_in(conn, company_id, home, there, at_home, e)) return false;
        out_fee_minor = std::max(out_fee_minor, at_home);
        return true;
    }

    // =====================================================================
    // Development
    // =====================================================================

    namespace
    {
        OpResult create_project_impl(StudioContext& ctx, std::int64_t actor, const NewProject& film)
        {
            const std::string& genre_code = film.genre;
            SqliteConnection& conn = ctx.conn();
            CompanyInfo c;
            OpResult r = require_studio(ctx, actor, c);
            if (!r.ok) return r;
            std::string e;

            const std::string title = trim(film.title);
            if (title.empty() || title.size() > 80U || has_control_chars(title))
            {
                return OpResult::error("invalid_command", "A title needs 1-80 characters.");
            }
            std::string genre_name;
            {
                Sql q(conn, "SELECT name FROM genre WHERE code=?;");
                q.t(genre_code);
                if (q.next()) genre_name = q.col_t(0);
                if (!q.ok()) return from_error(q.error());
            }
            if (genre_name.empty()) return OpResult::error("invalid_command", "Unknown genre.");
            if (!film.second_genre.empty())
            {
                std::int64_t known = 0;
                Sql q(conn, "SELECT count(*) FROM genre WHERE code=?;");
                q.t(film.second_genre);
                if (!q.one(known, &e)) return from_error(e);
                if (known == 0) return OpResult::error("invalid_command", "Unknown genre.");
                if (film.second_genre == genre_code) return OpResult::error("invalid_command", "Choose two different genres, or only one.");
            }
            BudgetTier tier = BudgetTier::Mid;
            if (film.budget_tier.empty())
            {
                if (!suggested_size(conn, actor, genre_code, film.second_genre, tier, &e)) return from_error(e);
            }
            else if (!parse_budget_tier(film.budget_tier, tier)) return OpResult::error("invalid_command", "Unknown budget tier.");
            std::int64_t scale = kOldMoneyScale;
            if (!money_scale(conn, scale, &e)) return from_error(e);
            if (tier == BudgetTier::Mega && !realistic(scale)) return OpResult::error("invalid_command", "Mega budgets exist only in careers started since they were added.");
            std::string logline = trim(film.logline);
            if (logline.size() > 240U || has_control_chars(logline))
            {
                return OpResult::error("invalid_command", "A logline is at most 240 characters.");
            }

            std::int64_t active = 0;
            if (!count_active_projects(conn, actor, active, &e)) return from_error(e);
            if (active >= kMaxActiveProjects)
            {
                return OpResult::error("invalid_command", "A studio can run at most " + num(kMaxActiveProjects) + " active projects.");
            }

            if (logline.empty()) logline = make_logline(ctx.rng(), genre_name);
            std::int64_t budget = 0;
            if (!tickets_worth(conn, actor, tier_tickets(tier) * scale, budget, &e)) return from_error(e);
            std::string language;
            {
                Sql q(conn, "SELECT language_code FROM market WHERE id=?;");
                q.i(c.home_market_id);
                if (q.next()) language = q.col_t(0);
                if (!q.ok() || language.empty()) return from_error(q.ok() ? "Home market not found." : q.error());
            }

            const std::int64_t ti = tier_index(tier);
            std::int64_t pre = kPreDaysLo + (kPreDaysHi - kPreDaysLo) * ti / 4;
            const std::int64_t j1 = uniform_i64(ctx.rng(), -kStageJitterDays, kStageJitterDays);
            pre = std::max<std::int64_t>(7, pre + j1);
            std::int64_t shoot = kShootDaysLo + (kShootDaysHi - kShootDaysLo) * ti / 4;
            const std::int64_t j2 = uniform_i64(ctx.rng(), -kStageJitterDays, kStageJitterDays);
            shoot = std::max<std::int64_t>(7, shoot + j2);
            std::int64_t post = kPostDaysLo + (kPostDaysHi - kPostDaysLo) * ti / 4;
            const std::int64_t j3 = uniform_i64(ctx.rng(), -kStageJitterDays, kStageJitterDays);
            post = std::max<std::int64_t>(7, post + j3);
            if (c.is_player) // the player sees the plan of the film and changes it: it says exactly what it takes
            {
                pre = kPreDaysLo + (kPreDaysHi - kPreDaysLo) * ti / 4;
                shoot = usual_days(ti);
                post = kPostDaysLo + (kPostDaysHi - kPostDaysLo) * ti / 4;
            }

            Sql ins(conn,
                "INSERT INTO project(lead_company_id,working_title,genre_code,second_genre_code,language_code,created_at,stage,budget_minor,currency_code,origin) "
                "VALUES(?,?,?,NULLIF(?,''),?,?,'development',?,?,'career');");
            ins.i(actor).t(title).t(genre_code).t(film.second_genre).t(language).i(ctx.now()).i(budget).t(c.currency);
            if (!ins.exec(&e)) return from_error(e);
            const std::int64_t project_id = pc::last_insert_id(conn);

            Sql plan(conn,
                "INSERT INTO project_plan(project_id,origin_kind,logline,budget_tier,production_budget_minor,planned_preproduction_at,"
                "preproduction_days,shooting_days,postproduction_days) VALUES(?,?,?,?,?,?,?,?,?);");
            plan.i(project_id).t(film.origin_kind).t(logline).t(budget_tier_name(tier)).i(budget)
                .i(ctx.now() + days(kPlannedDevelopmentDays)).i(pre).i(shoot).i(post);
            if (!plan.exec(&e)) return from_error(e);

            struct RoleSpec
            {
                const char* kind;
                std::int64_t billing;
                std::int64_t required;
            };
            constexpr RoleSpec roles[] = {{"director", 1, 1}, {"writer", 1, 1}, {"lead_actor", 1, 1},
                                          {"lead_actor", 2, 0}, {"supporting_actor", 1, 0}, {"supporting_actor", 2, 0},
                                          {"cinematographer", 1, 0}, {"composer", 1, 0}, {"editor", 1, 0}};
            for (const RoleSpec& rs : roles)
            {
                Sql role(conn, "INSERT INTO project_role(project_id,role_kind,billing_order,required) VALUES(?,?,?,?);");
                role.i(project_id).t(rs.kind).i(rs.billing).i(rs.required);
                if (!role.exec(&e)) return from_error(e);
            }
            if (c.is_player && !begin_shoot_plan(conn, project_id, even_plan(tier), &e)) return from_error(e);
            if (!c.is_player && (!choose_rival_cast(ctx, project_id, tier, &e) || !name_rival_characters(ctx, project_id, c.home_market_id, &e))) return from_error(e);
            return OpResult::success(project_id, "{\"project_id\":" + num(project_id) + ",\"budget_minor\":" + num(budget) + "}");
        }
    }

    OpResult studio_detail::create_project(StudioContext& ctx, std::int64_t actor, const NewProject& film) { return create_project_impl(ctx, actor, film); }

    OpResult op_make_offer(StudioContext& ctx, std::int64_t actor, std::int64_t role_id, std::int64_t person_id, const ShareTerms& terms)
    {
        const std::int64_t fee_minor = terms.fee_minor;
        SqliteConnection& conn = ctx.conn();
        std::string e;
        std::int64_t project_id = 0;
        std::string role_kind;
        {
            Sql q(conn, "SELECT project_id,role_kind FROM project_role WHERE id=? AND dropped_at IS NULL;");
            q.i(role_id);
            if (q.next())
            {
                project_id = q.col_i(0);
                role_kind = q.col_t(1);
            }
            if (!q.ok()) return from_error(q.error());
        }
        if (project_id == 0) return OpResult::error("not_found", "Role not found.");
        CompanyInfo c;
        ProjectInfo p;
        OpResult r = load_owned(ctx, actor, project_id, c, p);
        if (!r.ok) return r;
        if (!role_can_be_filled(p.stage, role_kind))
        {
            return OpResult::error("invalid_stage", !is_crew_role(role_kind) ? "Casting happens during development."
                                                    : role_kind == "cinematographer" ? "A director of photography joins before shooting begins."
                                                                                     : std::string(role_kind == "composer" ? "A music director" : "An editor") + " joins before shooting ends.");
        }

        bool flag = false;
        if (!role_is_filled(conn, role_id, flag, &e)) return from_error(e);
        if (flag) return OpResult::error("invalid_stage", "This role is already filled.");
        if (!role_has_pending_offer(conn, role_id, flag, &e)) return from_error(e);
        if (flag) return OpResult::error("invalid_command", "An offer for this role is already waiting for an answer.");

        std::string name;
        {
            Sql q(conn,
                "SELECT p.name FROM person p WHERE p.id=? AND p.status='active' "
                "AND EXISTS(SELECT 1 FROM person_profession f WHERE f.person_id=p.id AND f.profession=?);");
            q.i(person_id).t(role_profession(role_kind));
            if (q.next()) name = q.col_t(0);
            if (!q.ok()) return from_error(q.error());
        }
        if (name.empty()) return OpResult::error("invalid_command", std::string("This person is not a working ") + role_words(role_kind) + ".");
        if (!takes_no_new_work(conn, person_id, ctx.now(), flag, &e)) return from_error(e);
        if (flag) return OpResult::error("invalid_command", name + " is retiring and takes no new work.");
        if (!person_on_project(conn, person_id, project_id, flag, &e)) return from_error(e);
        if (flag) return OpResult::error("invalid_command", name + " is already attached to this project.");
        std::string other;
        if (!part_problem(conn, role_id, person_id, other, &e)) return from_error(e);
        if (!other.empty()) return OpResult::error("invalid_command", other + ".");
        if (fee_minor < kMinFeeMinor || fee_minor > 10'000'000'000'000LL)
        {
            return OpResult::error("invalid_command", "The fee is outside the allowed range.");
        }
        // The owner's rule: whoever wants a share of the film asks for it (T7.7).
        if (terms.share_bp != 0) return OpResult::error("invalid_command", "A studio offers a fee. Whoever wants a share of the film asks for it.");

        std::int64_t start = 0;
        std::int64_t end = 0;
        if (!load_production_dates(conn, p, &e)) return from_error(e);
        role_window(p, role_kind, plan_anchor(p, ctx.now()), ctx.now(), start, end);
        std::int64_t film_starts = 0;
        if (role_kind == "composer")
        {
            if (!composer_is_full(conn, person_id, flag, &e)) return from_error(e);
            if (flag) return OpResult::error("schedule_conflict", name + " is already writing music for " + num(kComposerFilms) + " films.");
        }
        if (role_is_exclusive(role_kind) && p.stage == "development")
        {
            // Whoever works on another film can be asked for the first days when they are free: the film waits for them (ADR 0039).
            FilmDates dates;
            FilmStart with;
            std::int64_t busy_until = 0;
            if (!dates.load(conn, p, ctx.now(), &e) || !dates.with(conn, person_id, role_kind, plan_anchor(p, ctx.now()), with, busy_until, &e)) return from_error(e);
            if (with.at == 0) return OpResult::error("schedule_conflict", name + " is booked on other films for more than a year. Your film cannot wait that long.");
            role_window(p, role_kind, with.at, ctx.now(), start, end);
            film_starts = with.at;
        }
        else if (role_is_exclusive(role_kind))
        {
            bool conflict = false;
            if (!exclusive_conflict(conn, person_id, start, end, p.id, conflict, &e)) return from_error(e);
            if (conflict) return OpResult::error("schedule_conflict", name + " works on another film on those days, and your film cannot wait any more.");
        }
        std::int64_t available = 0;
        if (!pc::available_cash(conn, actor, c.currency, available, &e)) return from_error(e);
        if (fee_minor > available) return OpResult::error("insufficient_funds", "The studio cannot cover this fee.");

        Sql ins(conn,
            "INSERT INTO talent_offer(project_role_id,person_id,company_id,fee_minor,currency_code,window_start,window_end,status,created_at,share_bp,share_from) "
            "VALUES(?,?,?,?,?,?,?,'pending',?,?,?);");
        ins.i(role_id).i(person_id).i(actor).i(fee_minor).t(c.currency).i(start).i(end).i(ctx.now()).i(terms.share_bp).t(share_from_code(terms.from));
        if (!ins.exec(&e)) return from_error(e);
        const std::int64_t offer_id = pc::last_insert_id(conn);
        const std::int64_t wait = uniform_i64(ctx.rng(), kOfferResponseDaysLo, kOfferResponseDaysHi);
        if (!ctx.schedule(ctx.now() + days(wait), kPriorityOfferResponse, kEventOfferResponse, offer_id, "{}", &e)) return from_error(e);
        return OpResult::success(offer_id, "{\"offer_id\":" + num(offer_id) + ",\"answer_in_days\":" + num(wait) + ",\"film_starts\":" + num(film_starts) + "}");
    }

    OpResult op_withdraw_offer(StudioContext& ctx, std::int64_t actor, std::int64_t offer_id)
    {
        CompanyInfo c;
        OpResult r = require_studio(ctx, actor, c);
        if (!r.ok) return r;
        std::int64_t owner = 0;
        std::string status;
        {
            Sql q(ctx.conn(), "SELECT company_id,status FROM talent_offer WHERE id=?;");
            q.i(offer_id);
            if (q.next())
            {
                owner = q.col_i(0);
                status = q.col_t(1);
            }
            if (!q.ok()) return from_error(q.error());
        }
        if (owner == 0) return OpResult::error("not_found", "Offer not found.");
        if (owner != actor) return OpResult::error("not_owner", "This offer belongs to another studio.");
        if (status != "pending") return OpResult::error("invalid_stage", "This offer was already answered.");
        Sql upd(ctx.conn(), "UPDATE talent_offer SET status='withdrawn',responded_at=?,response_reason='withdrawn' WHERE id=?;");
        upd.i(ctx.now()).i(offer_id);
        std::string e;
        if (!upd.exec(&e)) return from_error(e);
        return OpResult::success(offer_id);
    }

    namespace
    {
        bool sign_contract(StudioContext& ctx, std::int64_t offer_id, std::int64_t role_id, const std::string& role_kind,
                           std::int64_t person_id, const CompanyInfo& c, const ProjectInfo& p, const ShareTerms& terms,
                           std::int64_t start, std::int64_t end, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t fee = terms.fee_minor;
            Sql ins(conn,
                "INSERT INTO talent_contract(offer_id,project_id,project_role_id,person_id,company_id,fee_minor,currency_code,signed_at,status,terms_version) "
                "VALUES(?,?,?,?,?,?,?,?,'active',?);");
            ins.i(offer_id).i(p.id).i(role_id).i(person_id).i(c.id).i(fee).t(c.currency).i(ctx.now()).t(kTalentMarketVersion);
            if (!ins.exec(e)) return false;
            const std::int64_t contract_id = pc::last_insert_id(conn);
            if (!sign_share(conn, contract_id, p.id, person_id, c.id, terms, c.currency, e)) return false;
            if (c.is_player && terms.share_bp > 0 && !promise_size(conn, p.id, e)) return false;
            std::int64_t commitment = 0;
            if (!pc::create_commitment(conn, c.id, p.id, contract_commitment_key(contract_id), c.currency, fee, ctx.now(), commitment, e))
            {
                return false;
            }
            Sql res(conn,
                "INSERT INTO resource_reservation(person_id,project_id,contract_id,starts_at,ends_at,exclusive,state) VALUES(?,?,?,?,?,?,'active');");
            res.i(person_id).i(p.id).i(contract_id).i(start).i(end).i(role_is_exclusive(role_kind) ? 1 : 0);
            if (!res.exec(e)) return false;

            const std::int64_t signing = fee * kInstalmentSigningPct / 100;
            const std::int64_t shooting = fee * kInstalmentShootingPct / 100;
            const std::int64_t completion = fee - signing - shooting;
            const std::pair<const char*, std::int64_t> parts[] = {{"signing", signing}, {"shooting_start", shooting}, {"completion", completion}};
            std::int64_t signing_obligation = 0;
            for (const auto& part : parts)
            {
                Sql ob(conn,
                    "INSERT INTO payment_obligation(company_id,project_id,contract_id,milestone,amount_minor,currency_code,status) "
                    "VALUES(?,?,?,?,?,?,'due');");
                ob.i(c.id).i(p.id).i(contract_id).t(part.first).i(part.second).t(c.currency);
                if (!ob.exec(e)) return false;
                if (signing_obligation == 0) signing_obligation = pc::last_insert_id(conn);
            }
            if (!pay_obligation(ctx, signing_obligation, p.title, e)) return false;
            // Whoever joins while the cameras roll is paid that part at once.
            if (p.stage == "shooting" && !pay_obligation(ctx, signing_obligation + 1, p.title, e)) return false;

            // A writer's signing starts the first draft.
            if (role_kind == "writer" && !p.draft_due)
            {
                std::int64_t drafts = 0;
                Sql q(conn, "SELECT count(*) FROM script_revision WHERE project_id=?;");
                q.i(p.id);
                if (!q.one(drafts, e)) return false;
                if (drafts == 0)
                {
                    const std::int64_t wait = uniform_i64(ctx.rng(), kDraftDaysLo, kDraftDaysHi);
                    Sql upd(conn, "UPDATE project_plan SET draft_due=1 WHERE project_id=?;");
                    upd.i(p.id);
                    if (!upd.exec(e)) return false;
                    if (!ctx.schedule(ctx.now() + days(wait), kPriorityScriptDraft, kEventScriptDraft, p.id, "{}", e)) return false;
                }
            }
            return true;
        }
    }

    namespace
    {
        /** An offer with everything needed to answer it. */
        struct OpenOffer
        {
            std::int64_t id = 0, role_id = 0, person_id = 0, company_id = 0, project_id = 0, round = 1;
            std::int64_t start = 0, end = 0; // the dates as they are now
            bool taken = false;              // other work stands in the way of the dates that were offered
            std::string status, role_kind, name;
            ShareTerms terms;
            CompanyInfo c;
            ProjectInfo p;
        };

        bool load_open_offer(StudioContext& ctx, std::int64_t offer_id, OpenOffer& o, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            o = {};
            std::int64_t asked_for = 0;
            {
                Sql q(conn,
                    "SELECT o.project_role_id,o.person_id,o.company_id,o.fee_minor,o.status,o.share_bp,o.share_from,o.round,r.project_id,r.role_kind,p.name,o.window_start FROM talent_offer o "
                    "JOIN project_role r ON r.id=o.project_role_id JOIN person p ON p.id=o.person_id WHERE o.id=?;");
                q.i(offer_id);
                if (q.next())
                {
                    o.id = offer_id;
                    o.role_id = q.col_i(0);
                    o.person_id = q.col_i(1);
                    o.company_id = q.col_i(2);
                    o.terms.fee_minor = q.col_i(3);
                    o.status = q.col_t(4);
                    o.terms.share_bp = q.col_i(5);
                    parse_share_from(q.col_t(6), o.terms.from);
                    o.round = q.col_i(7);
                    o.project_id = q.col_i(8);
                    o.role_kind = q.col_t(9);
                    o.name = q.col_t(10);
                    asked_for = q.col_i(11);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            if (o.id == 0 || o.status != "pending") return true;
            if (!load_company(conn, o.company_id, o.c, e) || !load_project(conn, o.project_id, o.p, e) || !load_production_dates(conn, o.p, e)) return false;
            const std::int64_t planned = plan_anchor(o.p, ctx.now());
            role_window(o.p, o.role_kind, planned, ctx.now(), o.start, o.end);
            if (!role_is_exclusive(o.role_kind)) return true;
            if (o.p.stage != "development") return exclusive_conflict(conn, o.person_id, o.start, o.end, o.p.id, o.taken, e);
            // The film may have moved since the offer was made, and so may this person's other work. They sign for about the dates they were asked for.
            FilmDates dates;
            FilmStart with;
            std::int64_t busy_until = 0, others = 0;
            if (!dates.load(conn, o.p, ctx.now(), e) || !dates.with(conn, o.person_id, o.role_kind, planned, with, busy_until, e)) return false;
            role_window(o.p, o.role_kind, std::max(planned, dates.from(planned).at), ctx.now(), others, o.end);
            if (with.at != 0) role_window(o.p, o.role_kind, with.at, ctx.now(), o.start, o.end);
            o.taken = with.at == 0 || o.start > std::max(asked_for, others) + days(kLaterThanAskedDays);
            return true;
        }

        /** Whether the part, the dates or the person stand in the way. */
        bool person_obstacle(StudioContext& ctx, const OpenOffer& o, std::string& reason, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            bool flag = false;
            if (!role_is_filled(conn, o.role_id, flag, e)) return false;
            if (!role_can_be_filled(o.p.stage, o.role_kind) || flag || !o.c.active) reason = "project_unavailable";
            if (reason.empty() && o.taken) reason = "schedule_conflict";
            if (reason.empty() && o.role_kind == "composer")
            {
                bool full = false;
                if (!composer_is_full(conn, o.person_id, full, e)) return false;
                if (full) reason = "schedule_conflict";
            }
            return true;
        }

        bool cash_obstacle(StudioContext& ctx, const OpenOffer& o, std::int64_t fee, std::string& reason, std::string* e)
        {
            std::int64_t available = 0;
            if (!pc::available_cash(ctx.conn(), o.company_id, o.c.currency, available, e)) return false;
            if (fee > available) reason = "insufficient_funds";
            return true;
        }

        bool close_loaded(StudioContext& ctx, const OpenOffer& o, const ShareTerms& terms, const std::string& reason, std::string* e)
        {
            const bool accepted = reason.empty();
            Sql upd(ctx.conn(), "UPDATE talent_offer SET status=?,responded_at=?,response_reason=?,fee_minor=?,share_bp=?,share_from=? WHERE id=?;");
            upd.t(accepted ? "accepted" : "declined").i(ctx.now());
            if (accepted) upd.n(); else upd.t(reason);
            upd.i(terms.fee_minor).i(terms.share_bp).t(share_from_code(terms.from)).i(o.id);
            if (!upd.exec(e)) return false;
            if (accepted && !sign_contract(ctx, o.id, o.role_id, o.role_kind, o.person_id, o.c, o.p, terms, o.start, o.end, e)) return false;
            std::string dates;
            if (accepted && o.p.stage == "development")
            {
                // One plan for everybody: whoever signed before keeps the same days free.
                const std::int64_t planned = plan_anchor(o.p, ctx.now());
                FilmStart start;
                if (!keep_film_dates(ctx.conn(), o.p, ctx.now(), planned, start, e)) return false;
                if (start.at > planned)
                {
                    dates = " " + name_of_person(ctx.conn(), start.waits_for) + " works on another film until " + rights_detail::date_text(start.until) + ", so yours is now planned to start on " +
                            rights_detail::date_text(start.at) + ". Everybody who has signed keeps the days free.";
                }
            }

            const char* why = reason == "schedule_conflict" ? "has taken other work for those dates"
                            : reason == "terms" ? "turned down the terms"
                            : reason == "no_answer" ? "got no answer in time and looked for other work"
                            : reason == "insufficient_funds" ? "could not be paid: the studio lacks uncommitted cash"
                            : "is no longer needed";
            const std::string title = accepted ? o.name + " signed for " + o.p.title : o.name + " declined " + o.p.title;
            const std::string body = accepted ? o.name + " accepted the offer and signed the contract. The first instalment was paid." +
                                                    (terms.share_bp > 0 ? " Beside the fee, " + o.name + " gets " + share_text(terms.share_bp, terms.from) + "." : std::string()) + dates
                                              : o.name + " " + why + ".";
            return ctx.notify_player(o.company_id, accepted ? "offer_accepted" : "offer_declined", title, body,
                                     "{\"offer_id\":" + num(o.id) + ",\"project_id\":" + num(o.p.id) + "}", e);
        }

        /** T7.7: what the person thinks of the terms: 0 or more is a yes. The share counts for what films of this size usually earn. */
        struct Judgement
        {
            std::int64_t wants = 0;
            std::optional<ShareTerms> counter;
            bool takes_offer = false; // signs for the offer when the studio refuses the counter
        };

        bool judge_offer(StudioContext& ctx, const OpenOffer& o, Judgement& j, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            j = {};
            Thoughts t;
            t.round = o.round;
            t.names_terms = shares_for_role(o.role_kind);
            if (t.names_terms && (!follows_a_film(conn, o.p.id, t.series, e) || (t.series && !was_in_series(conn, o.p.id, o.person_id, t.returning, e)))) return false;
            t.production_budget = o.p.production_budget;
            parse_budget_tier(o.p.budget_tier, t.tier);
            if (!talent_quote(conn, o.person_id, o.company_id, o.role_kind, t.asking, e) || !person_attr(conn, o.person_id, "ambition", t.ambition, e)) return false;
            const std::int64_t most_worth = t.asking / 100 * (100 - kLeastFeePct);
            const auto value_of = [&](const ShareTerms& x) { return x.fee_minor + std::min(most_worth, share_worth(t.tier, t.production_budget, x.share_bp, x.from)); };
            const std::int64_t value = value_of(o.terms);
            const bool enough_fee = o.terms.share_bp == 0 || o.terms.fee_minor >= t.asking / 100 * kLeastFeePct;
            if (o.round == 1)
            {
                const std::int64_t ratio_bp = std::min(kOfferRatioCapBp, value * 10000 / std::max<std::int64_t>(1, t.asking));
                const std::int64_t noise = uniform_i64(ctx.rng(), -kOfferNoise, kOfferNoise);
                j.wants = (ratio_bp - 10000) + (o.c.reputation - 5000) / 5 + kOfferWillingness - (t.ambition - 5000) / 10 + noise;
                if (!enough_fee) j.wants = std::min<std::int64_t>(j.wants, -1);
            }
            else
            {
                // The talks go on from the terms this person named.
                ShareTerms named, first;
                bool takes = false;
                {
                    Sql q(conn, "SELECT fee_minor,share_bp,share_from,offered_fee_minor,offered_share_bp,offered_from,takes_offer FROM offer_counter WHERE offer_id=? AND round=?;");
                    q.i(o.id).i(o.round - 1);
                    if (!q.next()) return q.ok() ? fail(e, "The talks have no beginning.") : q.fail_into(e);
                    named = {q.col_i(0), q.col_i(1)};
                    parse_share_from(q.col_t(2), named.from);
                    first = {q.col_i(3), q.col_i(4)};
                    parse_share_from(q.col_t(5), first.from);
                    takes = q.col_i(6) != 0;
                }
                const std::int64_t patience = uniform_i64(ctx.rng(), 0, kPatienceBp);
                const std::int64_t gap = (value_of(named) - value) * 10'000 / std::max<std::int64_t>(1, t.asking);
                j.wants = (takes && value >= value_of(first)) ? 0 : patience - gap;
                if (!enough_fee) j.wants = std::min<std::int64_t>(j.wants, -1);
                j.takes_offer = false;
                if (j.wants < 0 && o.round < kMostRounds)
                {
                    // Halfway between what was named and what is offered now, with the share the studio speaks of.
                    ShareTerms half = o.terms.share_bp > 0 ? o.terms : named;
                    std::int64_t room = 0;
                    if (!share_room(conn, o.p.id, o.id, room, e)) return false;
                    half.share_bp = std::min(half.share_bp, room);
                    const std::int64_t worth = value_of(half) - half.fee_minor;
                    half.fee_minor = std::max((value_of(named) + value) / 2 - worth, half.share_bp > 0 ? t.asking / 100 * kLeastFeePct : kMinFeeMinor);
                    half.fee_minor = std::max(kMinFeeMinor, rights_detail::round_price(half.fee_minor, rights_detail::unit_of(conn, o.c.currency)));
                    if (value * 100 >= t.asking * kInsultingPct) j.counter = half;
                }
                return true;
            }
            if (!t.names_terms) return true;
            if (!share_fame(conn, o.person_id, o.company_id, t.fame, e)) return false;
            if (t.fame < kNamesTermsFame) return true;
            if (!share_room(conn, o.p.id, o.id, t.room_bp, e)) return false;
            const std::int64_t roll = uniform_i64(ctx.rng(), 0, 99);
            j.counter = counter_to(t, o.terms, j.wants, roll);
            if (j.counter.has_value()) j.counter->fee_minor = std::max(kMinFeeMinor, rights_detail::round_price(j.counter->fee_minor, rights_detail::unit_of(conn, o.c.currency)));
            j.takes_offer = j.counter.has_value() && j.wants >= 0;
            return true;
        }
    }

    bool studio_detail::offer_obstacle(StudioContext& ctx, std::int64_t offer_id, std::int64_t fee_minor, std::string& out_reason, std::string* e)
    {
        out_reason.clear();
        OpenOffer o;
        if (!load_open_offer(ctx, offer_id, o, e)) return false;
        if (o.status != "pending")
        {
            out_reason = "project_unavailable";
            return true;
        }
        return person_obstacle(ctx, o, out_reason, e) && (!out_reason.empty() || cash_obstacle(ctx, o, fee_minor, out_reason, e));
    }

    bool studio_detail::close_offer(StudioContext& ctx, std::int64_t offer_id, const ShareTerms& terms, const std::string& reason, std::string* e)
    {
        OpenOffer o;
        return load_open_offer(ctx, offer_id, o, e) && (o.status != "pending" || close_loaded(ctx, o, terms, reason, e));
    }

    bool handle_offer_response(EventContext& ectx, std::string* error_message)
    {
        StudioContext ctx = StudioContext::for_event(ectx);
        if (!ectx.event().subject_id.has_value()) return true;
        OpenOffer o;
        if (!load_open_offer(ctx, *ectx.event().subject_id, o, error_message)) return false;
        if (o.status != "pending") return true; // withdrawn or already answered

        std::string reason;
        ShareTerms agreed = o.terms;
        if (!person_obstacle(ctx, o, reason, error_message)) return false;
        if (reason.empty())
        {
            Judgement j;
            if (!judge_offer(ctx, o, j, error_message)) return false;
            if (j.wants < 0) reason = "terms";
            if (j.counter.has_value() && o.c.is_player)
            {
                return make_counter(ctx, o.id, o.company_id, o.p.id, o.name, o.p.title, o.round, *j.counter, o.terms, j.takes_offer, o.c.currency, error_message);
            }
            if (j.counter.has_value() && j.counter->fee_minor <= o.terms.fee_minor / 100 * kRivalMostMorePct) // a rival says yes or no at once
            {
                std::string no;
                if (!cash_obstacle(ctx, o, j.counter->fee_minor, no, error_message)) return false;
                if (no.empty())
                {
                    agreed = *j.counter;
                    reason.clear();
                }
            }
        }
        if (reason.empty() && !cash_obstacle(ctx, o, agreed.fee_minor, reason, error_message)) return false;
        return close_loaded(ctx, o, agreed, reason, error_message);
    }

    bool handle_script_draft(EventContext& ectx, std::string* error_message)
    {
        StudioContext ctx = StudioContext::for_event(ectx);
        SqliteConnection& conn = ctx.conn();
        if (!ectx.event().subject_id.has_value()) return true;
        ProjectInfo p;
        if (!load_project(conn, *ectx.event().subject_id, p, error_message)) return false;
        if (p.id == 0 || !p.draft_due) return true;
        Sql clear(conn, "UPDATE project_plan SET draft_due=0 WHERE project_id=?;");
        clear.i(p.id);
        if (!clear.exec(error_message)) return false;
        if (p.stage == "cancelled") return true;

        std::int64_t writer = 0;
        {
            Sql q(conn,
                "SELECT c.person_id FROM talent_contract c JOIN project_role r ON r.id=c.project_role_id "
                "WHERE c.project_id=? AND r.role_kind='writer' AND c.status<>'terminated' LIMIT 1;");
            q.i(p.id);
            if (q.next()) writer = q.col_i(0);
            if (!q.ok()) return q.fail_into(error_message);
        }
        if (writer == 0) return true;
        std::int64_t craft = 0;
        if (!person_attr(conn, writer, "craft", craft, error_message) || !fit_craft_to_film(conn, writer, p.genre, p.second_genre, craft, error_message)) return false;

        std::int64_t revision_no = 1;
        std::optional<std::int64_t> previous;
        {
            Sql q(conn, "SELECT revision_no,hidden_quality FROM script_revision WHERE project_id=? ORDER BY revision_no DESC LIMIT 1;");
            q.i(p.id);
            if (q.next())
            {
                revision_no = q.col_i(0) + 1;
                previous = q.col_i(1);
            }
            if (!q.ok()) return q.fail_into(error_message);
        }
        std::int64_t quality = 0;
        if (!previous.has_value())
        {
            const std::int64_t noise = uniform_i64(ctx.rng(), -kDraftNoise, kDraftNoise);
            quality = clamp_i64(craft + noise, 0, 10000);
        }
        else
        {
            const std::int64_t noise = uniform_i64(ctx.rng(), kRevisionNoiseLo, kRevisionNoiseHi);
            quality = clamp_i64(*previous + (craft - *previous) / 3 + noise, 0, 10000);
        }
        std::int64_t low = 0, high = 0;
        estimate_band(ctx.rng(), quality, kEstimateReadNoise, kEstimateHalfWidth, low, high);
        Sql ins(conn,
            "INSERT INTO script_revision(project_id,revision_no,writer_person_id,delivered_at,hidden_quality,estimate_low,estimate_high) "
            "VALUES(?,?,?,?,?,?,?);");
        ins.i(p.id).i(revision_no).i(writer).i(ctx.now()).i(quality).i(low).i(high);
        if (!ins.exec(error_message)) return false;
        return ctx.notify_player(p.company_id, "script_delivered",
            (revision_no == 1 ? "First draft of " : "Revised draft of ") + p.title,
            "Draft " + num(revision_no) + " is in. Script readers estimate it at " + num(low / 100) + "-" + num(high / 100) + " out of 100.",
            "{\"project_id\":" + num(p.id) + ",\"revision\":" + num(revision_no) + "}", error_message);
    }

    OpResult op_request_revision(StudioContext& ctx, std::int64_t actor, std::int64_t project_id)
    {
        CompanyInfo c;
        ProjectInfo p;
        OpResult r = load_owned(ctx, actor, project_id, c, p);
        if (!r.ok) return r;
        if (p.stage != "development") return OpResult::error("invalid_stage", "Scripts are revised during development.");
        if (p.draft_due) return OpResult::error("invalid_stage", "A draft is already being written.");
        if (p.revisions >= kMaxRevisions) return OpResult::error("invalid_command", "This script has had its maximum revisions.");
        std::string e;
        std::optional<std::pair<std::int64_t, std::int64_t>> estimate;
        if (!latest_script_estimate(ctx.conn(), p.id, estimate, &e)) return from_error(e);
        if (!estimate.has_value()) return OpResult::error("invalid_stage", "There is no draft to revise yet.");
        std::int64_t writer_fee = 0;
        {
            Sql q(ctx.conn(),
                "SELECT c.fee_minor FROM talent_contract c JOIN project_role r ON r.id=c.project_role_id "
                "WHERE c.project_id=? AND r.role_kind='writer' AND c.status='active' LIMIT 1;");
            q.i(p.id);
            if (q.next()) writer_fee = q.col_i(0);
            if (!q.ok()) return from_error(q.error());
        }
        if (writer_fee == 0) return OpResult::error("invalid_stage", "The project has no writer under contract.");
        const std::int64_t cost = std::max<std::int64_t>(1, writer_fee * kRevisionFeePct / 100);
        const std::int64_t n = p.revisions + 1;
        if (!pc::pay_expense(ctx.conn(), actor, c.currency, pc::kAccountDevelopment, cost, "revision:" + num(p.id) + ":" + num(n),
                             group_of(p.id), "Script revision " + num(n) + ": " + p.title, ctx.now(), std::nullopt, nullptr, &e))
        {
            return from_error(e);
        }
        Sql upd(ctx.conn(), "UPDATE project_plan SET revisions_requested=revisions_requested+1,draft_due=1 WHERE project_id=?;");
        upd.i(p.id);
        if (!upd.exec(&e)) return from_error(e);
        const std::int64_t wait = uniform_i64(ctx.rng(), kRevisionDaysLo, kRevisionDaysHi);
        if (!ctx.schedule(ctx.now() + days(wait), kPriorityScriptDraft, kEventScriptDraft, p.id, "{}", &e)) return from_error(e);
        return OpResult::success(p.id, "{\"cost_minor\":" + num(cost) + ",\"due_in_days\":" + num(wait) + "}");
    }

    OpResult op_audition(StudioContext& ctx, std::int64_t actor, std::int64_t role_id, std::int64_t person_id)
    {
        SqliteConnection& conn = ctx.conn();
        std::int64_t project_id = 0;
        std::string role_kind;
        {
            Sql q(conn, "SELECT project_id,role_kind FROM project_role WHERE id=? AND dropped_at IS NULL;");
            q.i(role_id);
            if (q.next())
            {
                project_id = q.col_i(0);
                role_kind = q.col_t(1);
            }
            if (!q.ok()) return from_error(q.error());
        }
        if (project_id == 0) return OpResult::error("not_found", "Role not found.");
        if (role_kind != "lead_actor" && role_kind != "supporting_actor") return OpResult::error("invalid_command", "Only acting roles hold auditions.");
        CompanyInfo c;
        ProjectInfo p;
        OpResult r = load_owned(ctx, actor, project_id, c, p);
        if (!r.ok) return r;
        if (p.stage != "development") return OpResult::error("invalid_stage", "Auditions happen during development.");
        std::string name;
        {
            Sql q(conn,
                "SELECT p.name FROM person p WHERE p.id=? AND p.status='active' "
                "AND EXISTS(SELECT 1 FROM person_profession f WHERE f.person_id=p.id AND f.profession='actor');");
            q.i(person_id);
            if (q.next()) name = q.col_t(0);
            if (!q.ok()) return from_error(q.error());
        }
        if (name.empty()) return OpResult::error("invalid_command", "This person is not an active actor.");
        std::string e;
        bool stopping = false;
        if (!takes_no_new_work(conn, person_id, ctx.now(), stopping, &e)) return from_error(e);
        if (stopping) return OpResult::error("invalid_command", name + " is retiring and takes no new work.");
        std::string other;
        if (!part_problem(conn, role_id, person_id, other, &e)) return from_error(e);
        if (!other.empty()) return OpResult::error("invalid_command", other + ".");
        {
            Sql q(conn, "SELECT 1 FROM audition WHERE project_role_id=? AND person_id=?;");
            q.i(role_id).i(person_id);
            if (q.next()) return OpResult::error("invalid_command", name + " already auditioned for this role.");
            if (!q.ok()) return from_error(q.error());
        }
        std::int64_t cost = 0;
        if (!cost_worth(conn, actor, kAuditionTickets, cost, &e)) return from_error(e);
        std::int64_t entry = 0;
        if (!pc::pay_expense(conn, actor, c.currency, pc::kAccountDevelopment, cost, "audition:" + num(role_id) + ":" + num(person_id),
                             group_of(p.id), "Audition: " + name + " - " + p.title, ctx.now(), std::nullopt, &entry, &e))
        {
            return from_error(e);
        }
        std::int64_t craft = 0, presence = 0;
        if (!person_attr(conn, person_id, "craft", craft, &e) || !person_attr(conn, person_id, "screen_presence", presence, &e))
        {
            return from_error(e);
        }
        std::vector<std::string> known;
        if (!load_specialities(conn, person_id, known, &e)) return from_error(e);
        const std::int64_t kind = at_home_bp(known, p.genre, p.second_genre);
        craft = craft_in_film(craft, kind);
        const std::int64_t acting_pct = role_kind == "lead_actor" ? kLeadActingPct : 100; // what counts in the finished film
        const std::int64_t suitability = (craft * acting_pct + presence * (100 - acting_pct)) / 100;
        std::int64_t low = 0, high = 0;
        estimate_band(ctx.rng(), suitability, kAuditionReadNoise, kAuditionHalfWidth, low, high);
        // What was seen of each part agrees with the whole: the same luck, and a little that moves from one to the other (ADR 0040).
        const std::int64_t read = low == 0 ? high - kAuditionHalfWidth : low + kAuditionHalfWidth;
        core::random::RandomEngine own(core::hash::derive_seed32(ctx.state().seed, "t7.audition", static_cast<std::uint64_t>(role_id) * 1'000'003U + static_cast<std::uint64_t>(person_id)));
        const std::int64_t tilt = uniform_i64(own, -kAuditionTilt, kAuditionTilt);
        const std::int64_t acting = clamp_i64(craft + read - suitability + tilt * (100 - acting_pct) / 100, 0, 10'000);
        const std::int64_t seen = clamp_i64(presence + read - suitability - tilt * acting_pct / 100, 0, 10'000);
        Sql ins(conn,
            "INSERT INTO audition(project_role_id,person_id,company_id,held_at,estimate_low,estimate_high,cost_minor,journal_entry_id,saw_acting,saw_presence,saw_kind) "
            "VALUES(?,?,?,?,?,?,?,?,?,?,?);");
        ins.i(role_id).i(person_id).i(actor).i(ctx.now()).i(low).i(high).i(cost).i(entry).i(acting).i(seen).i(kind);
        if (!ins.exec(&e)) return from_error(e);
        const std::int64_t id = pc::last_insert_id(conn);
        return OpResult::success(id, "{\"estimate_low\":" + num(low) + ",\"estimate_high\":" + num(high) + ",\"cost_minor\":" + num(cost) + "}");
    }

    // =====================================================================
    // Greenlight and production
    // =====================================================================

    OpResult op_greenlight(StudioContext& ctx, std::int64_t actor, std::int64_t project_id)
    {
        SqliteConnection& conn = ctx.conn();
        CompanyInfo c;
        ProjectInfo p;
        OpResult r = load_owned(ctx, actor, project_id, c, p);
        if (!r.ok) return r;
        if (p.stage != "development") return OpResult::error("invalid_stage", "Only a project in development can be greenlit.");
        if (p.draft_due) return OpResult::error("invalid_stage", "Wait for the script draft that is being written.");
        std::string e;
        std::optional<std::pair<std::int64_t, std::int64_t>> estimate;
        if (!latest_script_estimate(conn, p.id, estimate, &e)) return from_error(e);
        if (!estimate.has_value()) return OpResult::error("invalid_stage", "A greenlight needs a delivered script.");
        std::string rights;
        if (!franchise_blocks_greenlight(conn, p.id, ctx.now(), rights, &e) || (rights.empty() && !partners_block_greenlight(conn, p.id, rights, &e))) return from_error(e);
        if (!rights.empty()) return OpResult::error("invalid_stage", rights);

        std::vector<ContractRow> contracts;
        if (!active_contracts(conn, p.id, contracts, &e)) return from_error(e);
        bool has_director = false, has_writer = false, has_lead = false;
        for (const ContractRow& k : contracts)
        {
            has_director = has_director || k.role_kind == "director";
            has_writer = has_writer || k.role_kind == "writer";
            has_lead = has_lead || (k.role_kind == "lead_actor" && k.billing == 1);
        }
        if (!has_director || !has_writer || !has_lead)
        {
            return OpResult::error("invalid_stage", "A greenlight needs a signed director, writer and lead actor.");
        }

        // Pre-production begins today and lasts until everybody who has signed is free (ADR 0039).
        const std::int64_t now = ctx.now();
        FilmDates dates;
        if (!dates.load(conn, p, now, &e)) return from_error(e);
        const FilmStart start = dates.from(now);
        if (start.at == 0)
        {
            return OpResult::error("schedule_conflict", name_of_person(conn, start.waits_for) + " works on other films until " + rights_detail::date_text(start.until) +
                                                            ". A film cannot wait more than a year for its people.");
        }
        const std::int64_t anchor = start.at;

        {
            // The plan at today's prices: this is what the film costs to make.
            std::optional<ShootPlan> made;
            if (!load_shoot_plan(conn, p.id, made, &e)) return from_error(e);
            if (made.has_value())
            {
                if (!cost_worth(conn, actor, plan_tickets(*made), p.production_budget, &e)) return from_error(e);
                Sql a(conn, "UPDATE project_plan SET production_budget_minor=? WHERE project_id=?;");
                Sql b(conn, "UPDATE project SET budget_minor=? WHERE id=?;");
                a.i(p.production_budget).i(p.id);
                b.i(p.production_budget).i(p.id);
                if (!a.exec(&e) || !b.exec(&e)) return from_error(e);
            }
        }
        std::int64_t available = 0;
        if (!partners_greenlit(ctx, p, &e) || !pc::available_cash(conn, actor, c.currency, available, &e)) return from_error(e);
        if (p.production_budget > available)
        {
            return OpResult::error("insufficient_funds",
                                   "The film needs " + rights_detail::money(conn, p.production_budget, c.currency) + " and the studio has " +
                                       rights_detail::money(conn, std::max<std::int64_t>(0, available), c.currency) +
                                       " free to spend. The bank on the Finances page may lend the rest.");
        }
        std::int64_t budget_commitment = 0;
        if (!pc::create_commitment(conn, actor, p.id, budget_commitment_key(p.id), c.currency, p.production_budget, now,
                                   budget_commitment, &e))
        {
            return from_error(e);
        }
        {
            // The script is written: the writer is free.
            Sql upd(conn,
                "UPDATE resource_reservation SET state='released' WHERE contract_id IN(SELECT k.id FROM talent_contract k JOIN project_role r ON r.id=k.project_role_id "
                "WHERE k.project_id=? AND k.status='active' AND r.role_kind='writer');");
            upd.i(p.id);
            FilmStart kept;
            if (!upd.exec(&e) || !keep_film_dates(conn, p, now, now, kept, &e)) return from_error(e);
        }
        {
            Sql upd(conn,
                "UPDATE talent_offer SET status='withdrawn',responded_at=?,response_reason='project_greenlit' "
                "WHERE status='pending' AND project_role_id IN(SELECT id FROM project_role WHERE project_id=? AND role_kind NOT IN('cinematographer','composer','editor'));");
            upd.i(now).i(p.id);
            if (!upd.exec(&e)) return from_error(e);
        }

        const std::int64_t b = p.production_budget;
        const std::int64_t pre_budget = b * kSplitPreproductionPct / 100;
        const std::int64_t shoot_budget = b * kSplitShootingPct / 100;
        const std::int64_t post_budget = b * kSplitPostproductionPct / 100;
        const std::int64_t contingency = b - pre_budget - shoot_budget - post_budget;
        const std::int64_t t1 = anchor + days(p.pre_days);
        const std::int64_t t2 = t1 + days(p.shoot_days);
        const std::int64_t t3 = t2 + days(p.post_days);
        const std::tuple<const char*, std::int64_t, std::int64_t, std::int64_t> stages[] = {
            {"preproduction", now, t1, pre_budget}, {"shooting", t1, t2, shoot_budget}, {"postproduction", t2, t3, post_budget}};
        std::int64_t task_ids[3] = {0, 0, 0};
        for (int i = 0; i < 3; ++i)
        {
            Sql ins(conn,
                "INSERT INTO production_task(project_id,kind,state,planned_start,planned_end,budget_minor) VALUES(?,?,'planned',?,?,?);");
            ins.i(p.id).t(std::get<0>(stages[i])).i(std::get<1>(stages[i])).i(std::get<2>(stages[i])).i(std::get<3>(stages[i]));
            if (!ins.exec(&e)) return from_error(e);
            task_ids[i] = pc::last_insert_id(conn);
            if (i > 0)
            {
                Sql dep(conn, "INSERT INTO task_dependency(task_id,prerequisite_id) VALUES(?,?);");
                dep.i(task_ids[i]).i(task_ids[i - 1]);
                if (!dep.exec(&e)) return from_error(e);
            }
        }
        {
            Sql upd(conn,
                "UPDATE project_plan SET greenlit_at=?,planned_preproduction_at=?,contingency_minor=? WHERE project_id=?;");
            upd.i(now).i(anchor).i(contingency).i(p.id);
            if (!upd.exec(&e)) return from_error(e);
            Sql st(conn, "UPDATE project SET stage='preproduction' WHERE id=?;");
            st.i(p.id);
            if (!st.exec(&e)) return from_error(e);
            Sql task(conn, "UPDATE production_task SET state='active',actual_start=?,spent_minor=budget_minor WHERE id=?;");
            task.i(now).i(task_ids[0]);
            if (!task.exec(&e)) return from_error(e);
        }
        if (pre_budget > 0 &&
            !pc::pay_expense(conn, actor, c.currency, pc::kAccountProduction, pre_budget, "task:" + num(task_ids[0]) + ":start",
                             group_of(p.id), "Pre-production budget: " + p.title, now, budget_commitment, nullptr, &e))
        {
            return from_error(e);
        }
        if (!ctx.schedule(t1, kPriorityStageEnd, kEventStageEnd, task_ids[0], "{}", &e)) return from_error(e);
        if (!franchise_greenlit(ctx, p.id, &e)) return from_error(e);
        return OpResult::success(p.id, "{\"preproduction_task_id\":" + num(task_ids[0]) + ",\"production_start\":" + num(anchor) +
                                           ",\"completes_at\":" + num(t3) + "}");
    }

    namespace
    {
        /** What one of its people gives to a film: a little more to one they are at home in (ADR 0036). */
        bool add_person(SqliteConnection& conn, const ProjectInfo& p, const ContractRow& k, QualityInputs& in, std::string* e)
        {
            std::int64_t craft = 0;
            if (!person_attr(conn, k.person_id, "craft", craft, e) || !fit_craft_to_film(conn, k.person_id, p.genre, p.second_genre, craft, e)) return false;
            if (k.role_kind == "director")
            {
                // Two directors count as their average (ADR 0031).
                std::int64_t reliability = 0;
                if (!person_attr(conn, k.person_id, "reliability", reliability, e)) return false;
                in.director_craft = (in.director_craft * in.directors + craft) / (in.directors + 1);
                in.director_reliability = (in.director_reliability * in.directors + reliability) / (in.directors + 1);
                ++in.directors;
                return true;
            }
            if (k.role_kind == "lead_actor")
            {
                std::int64_t presence = 0;
                if (!person_attr(conn, k.person_id, "screen_presence", presence, e)) return false;
                const std::int64_t w = k.billing == 1 ? 2 : 1;
                in.lead_weighted_sum += w * ((craft * kLeadActingPct + presence * (100 - kLeadActingPct)) / 100);
                in.lead_weight += w;
            }
            else if (k.role_kind == "supporting_actor")
            {
                in.supporting_craft_sum += craft;
                ++in.supporting_count;
            }
            return true;
        }

        /** What the script, the money and the mishaps give to it. */
        bool add_film(SqliteConnection& conn, const ProjectInfo& p, QualityInputs& in, std::string* e)
        {
            {
                Sql q(conn, "SELECT hidden_quality FROM script_revision WHERE project_id=? ORDER BY revision_no DESC LIMIT 1;");
                q.i(p.id);
                if (q.next()) in.screenplay = q.col_i(0);
                if (!q.ok()) return q.fail_into(e);
            }
            if (!cost_worth(conn, p.company_id, kGenreNormTickets, in.genre_norm_minor, e)) return false;
            in.genre_norm_minor = in.genre_norm_minor * norm_bp(p.genre, p.second_genre) / 10'000;
            std::optional<ShootPlan> plan;
            if (!load_shoot_plan(conn, p.id, plan, e)) return false;
            if (plan.has_value()) in.look_bp = look_of_plan(*plan, p.genre, p.second_genre);
            in.budget_minor = p.production_budget;
            in.incidents = p.incidents;
            return true;
        }

        CrewQuality judge(const ProjectInfo& p, const QualityInputs& in, const CrewWork& crew, std::int64_t scale)
        {
            BudgetTier tier = BudgetTier::Mid;
            parse_budget_tier(p.budget_tier, tier);
            CrewQuality made;
            if (crew.applies) made = compute_crew_quality(in, crew, p.genre, tier, p.second_genre);
            else made.film = compute_quality(in);
            if (realistic(scale))
            {
                widen(made.film);
                for (std::int64_t* score : {&made.cinematography, &made.editing, &made.music, &made.effects}) *score = wide_rating(*score);
            }
            return made;
        }

        /** Movie, credits, hidden quality, screening estimate, final fees, releases. */
        bool complete_project(StudioContext& ctx, const ProjectInfo& p, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t now = ctx.now();
            const std::int64_t runtime = uniform_i64(ctx.rng(), 88, 150);
            Sql mv(conn, "INSERT INTO movie(project_id,title,genre_code,second_genre_code,language_code,runtime_minutes,created_at) VALUES(?,?,?,NULLIF(?,''),?,?,?);");
            mv.i(p.id).t(p.title).t(p.genre).t(p.second_genre).t(p.language).i(runtime).i(now);
            if (!mv.exec(e)) return false;
            const std::int64_t movie_id = pc::last_insert_id(conn);
            Sql ver(conn, "INSERT INTO movie_version(movie_id,language_code,runtime_minutes,format,state,approved_at) VALUES(?,?,?,'2d','approved',?);");
            ver.i(movie_id).t(p.language).i(runtime).i(now);
            if (!ver.exec(e)) return false;

            std::vector<ContractRow> contracts;
            if (!active_contracts(conn, p.id, contracts, e)) return false;
            QualityInputs in;
            for (const ContractRow& k : contracts)
            {
                Sql cr(conn, "INSERT INTO movie_credit(movie_id,person_id,role_kind,billing_order) VALUES(?,?,?,?);");
                cr.i(movie_id).i(k.person_id).t(k.role_kind).i(k.billing);
                if (!cr.exec(e) || !add_person(conn, p, k, in, e)) return false;
            }
            {
                Sql names(conn,
                    "UPDATE movie_credit SET character_name=(SELECT r.character_name FROM project_role r WHERE r.project_id=? AND r.role_kind=movie_credit.role_kind AND r.billing_order=movie_credit.billing_order "
                    "AND r.dropped_at IS NULL) WHERE movie_id=? AND role_kind IN('lead_actor','supporting_actor');");
                names.i(p.id).i(movie_id);
                if (!names.exec(e)) return false;
            }
            if (!add_film(conn, p, in, e)) return false;
            in.noise = uniform_i64(ctx.rng(), -kQualityNoise, kQualityNoise);
            if (!franchise_film_finished(ctx, p.id, movie_id, e)) return false;
            std::int64_t scale = 1;
            if (!money_scale(conn, scale, e)) return false;
            CrewWork crew;
            if (!load_crew_work(conn, p.id, crew, e)) return false;
            const CrewQuality made = judge(p, in, crew, scale);
            const QualityResult& q = made.film;
            const std::int64_t overall = q.overall;
            const std::int64_t screenplay = q.screenplay;
            const std::int64_t direction = q.direction;
            const std::int64_t acting = q.acting;
            const std::int64_t technical = q.technical;

            Sql qa(conn, "INSERT INTO quality_assessment(movie_id,rule_version_id,assessed_at,overall_score,visibility) VALUES(?,?,?,?,'hidden');");
            qa.i(movie_id).i(crew.applies ? kRuleCrew : (realistic(scale) ? kRuleRatings : kRuleQuality)).i(now).i(overall);
            if (!qa.exec(e)) return false;
            const std::int64_t assessment = pc::last_insert_id(conn);
            std::vector<std::tuple<const char*, std::int64_t, std::int64_t>> parts;
            if (crew.applies)
            {
                const QualityWeights& w = made.weights;
                parts = {{"screenplay", screenplay, w.screenplay}, {"direction", direction, w.direction}, {"acting", acting, w.acting}, {"technical", technical, w.technical},
                         {"cinematography", made.cinematography, w.cinematography}, {"editing", made.editing, w.editing}, {"music", made.music, w.music}};
                if (w.effects > 0) parts.emplace_back("effects", made.effects, w.effects);
            }
            else
            {
                parts = {{"screenplay", screenplay, kWeightScreenplayPct}, {"direction", direction, kWeightDirectionPct},
                         {"acting", acting, kWeightActingPct}, {"technical", technical, kWeightTechnicalPct}};
            }
            for (const auto& part : parts)
            {
                Sql qc(conn, "INSERT INTO quality_component(assessment_id,component,score,weight_pct) VALUES(?,?,?,?);");
                qc.i(assessment).t(std::get<0>(part)).i(clamp_i64(std::get<1>(part), 0, 10000)).i(std::get<2>(part));
                if (!qc.exec(e)) return false;
            }
            std::int64_t low = 0, high = 0;
            estimate_band(ctx.rng(), overall, kScreeningReadNoise, kScreeningHalfWidth, low, high);
            Sql sr(conn, "INSERT INTO screening_report(movie_id,company_id,reported_at,estimate_low,estimate_high) VALUES(?,?,?,?,?);");
            sr.i(movie_id).i(p.company_id).i(now).i(low).i(high);
            if (!sr.exec(e)) return false;

            if (!pay_project_obligations(ctx, p.id, nullptr, p.title, e)) return false;
            for (const ContractRow& k : contracts)
            {
                Sql done(conn, "UPDATE talent_contract SET status='completed',ended_at=? WHERE id=?;");
                done.i(now).i(k.id);
                if (!done.exec(e)) return false;
                if (!close_commitment_by_key(conn, contract_commitment_key(k.id), now, e)) return false;
            }
            Sql rel(conn, "UPDATE resource_reservation SET state='released' WHERE project_id=? AND state='active';");
            rel.i(p.id);
            if (!rel.exec(e)) return false;
            if (!close_commitment_by_key(conn, budget_commitment_key(p.id), now, e)) return false;
            Sql plan(conn, "UPDATE project_plan SET completed_at=?,contingency_minor=0 WHERE project_id=?;");
            plan.i(now).i(p.id);
            if (!plan.exec(e)) return false;
            Sql st(conn, "UPDATE project SET stage='release_ready' WHERE id=?;");
            st.i(p.id);
            if (!st.exec(e) || !dubs_film_finished(ctx, p.id, e)) return false;
            return ctx.notify_player(p.company_id, "movie_completed", p.title + " is finished",
                "The final cut is locked. The internal screening suggests a quality of " + num(low / 100) + "-" + num(high / 100) +
                " out of 100. The film is ready for release planning.",
                "{\"project_id\":" + num(p.id) + ",\"movie_id\":" + num(movie_id) + "}", e);
        }

        /** Closes the active stage and starts the next one (or completes the film). */
        bool advance_stage(StudioContext& ctx, const ProjectInfo& p, const TaskRow& task, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t now = ctx.now();
            Sql done(conn, "UPDATE production_task SET state='done',actual_end=? WHERE id=?;");
            done.i(now).i(task.id);
            if (!done.exec(e)) return false;
            const char* next_kind = task.kind == "preproduction" ? "shooting" : task.kind == "shooting" ? "postproduction" : nullptr;
            if (next_kind == nullptr) return complete_project(ctx, p, e);

            TaskRow next;
            if (!load_task_by_kind(conn, p.id, next_kind, next, e)) return false;
            if (next.id == 0) return fail(e, "Production task missing for " + std::string(next_kind) + ".");
            const std::int64_t length = next.planned_end - next.planned_start;
            Sql start(conn,
                "UPDATE production_task SET state='active',actual_start=?,planned_start=?,planned_end=?,spent_minor=spent_minor+budget_minor WHERE id=?;");
            start.i(now).i(now).i(now + length).i(next.id);
            if (!start.exec(e)) return false;
            Sql st(conn, "UPDATE project SET stage=? WHERE id=?;");
            st.t(stage_for_task(next_kind)).i(p.id);
            if (!st.exec(e)) return false;
            std::optional<std::int64_t> commitment;
            if (!pc::find_commitment(conn, budget_commitment_key(p.id), commitment, nullptr, e)) return false;
            if (next.budget > 0 &&
                !pc::pay_expense(conn, p.company_id, p.currency, pc::kAccountProduction, next.budget, "task:" + num(next.id) + ":start",
                                 group_of(p.id), std::string(stage_label(next_kind)) + " budget: " + p.title, now, commitment, nullptr, e))
            {
                return false;
            }
            if (std::string(next_kind) == "shooting")
            {
                Sql late(conn,
                    "UPDATE talent_offer SET status='withdrawn',responded_at=?,response_reason='too_late' "
                    "WHERE status='pending' AND project_role_id IN(SELECT id FROM project_role WHERE project_id=? AND role_kind='cinematographer');");
                late.i(now).i(p.id);
                if (!late.exec(e) || !pay_project_obligations(ctx, p.id, "shooting_start", p.title, e) || !effects_shooting_started(ctx, p, e)) return false;
            }
            else
            {
                Sql late(conn,
                    "UPDATE talent_offer SET status='withdrawn',responded_at=?,response_reason='too_late' "
                    "WHERE status='pending' AND project_role_id IN(SELECT id FROM project_role WHERE project_id=?);");
                late.i(now).i(p.id);
                if (!late.exec(e) || !effects_shooting_ended(ctx, p.id, e)) return false;
            }
            if (!ctx.schedule(now + length, kPriorityStageEnd, kEventStageEnd, next.id, "{}", e)) return false;
            return ctx.notify_player(p.company_id, "production_update", p.title + ": " + stage_label(next_kind) + " started",
                std::string(stage_label(task.kind)) + " wrapped. " + stage_label(next_kind) + " is planned for " +
                num(length / kMinutesPerDay) + " days.",
                "{\"project_id\":" + num(p.id) + ",\"task_id\":" + num(next.id) + "}", e);
        }

        /** People whose reservations a delay in this stage stretches. */
        bool delay_affected(SqliteConnection& conn, std::int64_t project_id, const std::string& stage_kind,
                            std::vector<std::pair<std::int64_t, std::int64_t>>& out, std::string* e)
        {
            out.clear();
            Sql q(conn,
                "SELECT r.id,r.person_id,pr.role_kind FROM resource_reservation r JOIN talent_contract c ON c.id=r.contract_id "
                "JOIN project_role pr ON pr.id=c.project_role_id WHERE r.project_id=? AND r.state='active' AND r.exclusive=1 ORDER BY r.id;");
            q.i(project_id);
            while (q.next())
            {
                const std::string role = q.col_t(2);
                if (role == "director" || role == "editor" || stage_kind != "postproduction") out.emplace_back(q.col_i(0), q.col_i(1));
            }
            return q.ok() ? true : q.fail_into(e);
        }

        /** Tries to stretch the affected reservations by `delay_days`; false (and nothing changed) on any clash. */
        bool try_extend(SqliteConnection& conn, const ProjectInfo& p, const std::string& stage_kind, std::int64_t delay_days,
                        bool& out_extended, std::string* e)
        {
            out_extended = false;
            std::vector<std::pair<std::int64_t, std::int64_t>> affected;
            if (!delay_affected(conn, p.id, stage_kind, affected, e)) return false;
            std::vector<std::pair<std::int64_t, std::int64_t>> ends;
            for (const auto& [reservation, person] : affected)
            {
                std::int64_t end = 0;
                Sql q(conn, "SELECT ends_at FROM resource_reservation WHERE id=?;");
                q.i(reservation);
                if (!q.one(end, e)) return false;
                bool conflict = false;
                if (!exclusive_conflict(conn, person, end, end + days(delay_days), p.id, conflict, e)) return false;
                if (conflict) return true;
                ends.emplace_back(reservation, end + days(delay_days));
            }
            for (const auto& [reservation, end] : ends)
            {
                Sql upd(conn, "UPDATE resource_reservation SET ends_at=? WHERE id=?;");
                upd.i(end).i(reservation);
                if (!upd.exec(e)) return false;
            }
            out_extended = true;
            return true;
        }

        /** Pays an incident cost: contingency (inside the budget commitment) first, then free cash. */
        bool pay_incident(StudioContext& ctx, const ProjectInfo& p, std::int64_t incident_id, std::int64_t cost,
                          std::int64_t contingency, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t from_contingency = std::min(cost, contingency);
            const std::int64_t overrun = cost - from_contingency;
            if (from_contingency > 0)
            {
                std::optional<std::int64_t> commitment;
                if (!pc::find_commitment(conn, budget_commitment_key(p.id), commitment, nullptr, e)) return false;
                if (!pc::pay_expense(conn, p.company_id, p.currency, pc::kAccountProduction, from_contingency,
                                     "incident:" + num(incident_id) + ":contingency", group_of(p.id),
                                     "Production incident (contingency): " + p.title, ctx.now(), commitment, nullptr, e))
                {
                    return false;
                }
            }
            if (overrun > 0 &&
                !pc::pay_expense(conn, p.company_id, p.currency, pc::kAccountProduction, overrun, "incident:" + num(incident_id) + ":overrun",
                                 group_of(p.id), "Production overrun: " + p.title, ctx.now(), std::nullopt, nullptr, e))
            {
                return false;
            }
            Sql upd(conn, "UPDATE project_plan SET contingency_minor=contingency_minor-? WHERE project_id=?;");
            upd.i(from_contingency).i(p.id);
            return upd.exec(e);
        }
    }

    bool apply_production_incident(StudioContext& ctx, std::int64_t task_id, std::int64_t delay_days, std::int64_t cost_minor,
                                   IncidentOutcome& outcome, std::string* error_message)
    {
        SqliteConnection& conn = ctx.conn();
        outcome = IncidentOutcome::Continue;
        TaskRow task;
        if (!load_task(conn, task_id, task, error_message)) return false;
        if (task.id == 0 || task.state != "active") return fail(error_message, "Incidents only hit an active production stage.");
        ProjectInfo p;
        if (!load_project(conn, task.project_id, p, error_message)) return false;
        if (p.stage == "cancelled" || p.stage == "suspended") return fail(error_message, "The project is not in production.");
        const std::int64_t cost = std::max<std::int64_t>(0, cost_minor);
        const std::int64_t delay = std::max<std::int64_t>(0, delay_days);

        bool extended = false;
        if (delay > 0 && !try_extend(conn, p, task.kind, delay, extended, error_message)) return false;
        const std::string kind = extended || delay == 0 ? "delay" : "overtime";
        const std::string description = extended
            ? std::string(stage_label(task.kind)) + " ran " + num(delay) + " days over schedule."
            : delay == 0 ? std::string(stage_label(task.kind)) + " needed unplanned extra spending."
                         : std::string(stage_label(task.kind)) + " hit trouble; cast commitments elsewhere forced paid overtime instead of a delay.";
        Sql inc(conn,
            "INSERT INTO production_incident(project_id,task_id,occurred_at,kind,delay_days,cost_minor,currency_code,description) "
            "VALUES(?,?,?,?,?,?,?,?);");
        inc.i(p.id).i(task.id).i(ctx.now()).t(kind).i(extended ? delay : 0).i(cost).t(p.currency).t(description);
        if (!inc.exec(error_message)) return false;
        const std::int64_t incident_id = pc::last_insert_id(conn);
        Sql bump(conn, "UPDATE project_plan SET incidents=incidents+1 WHERE project_id=?;");
        bump.i(p.id);
        if (!bump.exec(error_message)) return false;
        if (extended)
        {
            Sql t(conn, "UPDATE production_task SET planned_end=planned_end+?,delay_days=delay_days+? WHERE id=?;");
            t.i(days(delay)).i(delay).i(task.id);
            if (!t.exec(error_message)) return false;
        }

        std::int64_t available = 0;
        if (!pc::available_cash(conn, p.company_id, p.currency, available, error_message)) return false;
        const std::int64_t overrun = cost - std::min(cost, p.contingency);
        if (overrun > available)
        {
            outcome = IncidentOutcome::Suspended;
            Sql sus(conn,
                "UPDATE project_plan SET suspended_task_id=?,suspended_reason='insufficient_funds',pending_cost_minor=?,"
                "pending_delay_days=? WHERE project_id=?;");
            sus.i(task.id).i(cost).i(extended ? delay : 0).i(p.id);
            if (!sus.exec(error_message)) return false;
            Sql st(conn, "UPDATE project SET stage='suspended' WHERE id=?;");
            st.i(p.id);
            if (!st.exec(error_message)) return false;
            return ctx.notify_player(p.company_id, "production_suspended", p.title + " is suspended",
                description + " The overrun exceeds the contingency and the studio's uncommitted cash, so production is on hold "
                "until it is paid (resume) or the project is cancelled.",
                "{\"project_id\":" + num(p.id) + ",\"incident_id\":" + num(incident_id) + "}", error_message);
        }
        if (cost > 0 && !pay_incident(ctx, p, incident_id, cost, p.contingency, error_message)) return false;
        Sql spent(conn, "UPDATE production_task SET spent_minor=spent_minor+? WHERE id=?;");
        spent.i(cost).i(task.id);
        if (!spent.exec(error_message)) return false;
        if (!ctx.notify_player(p.company_id, "production_incident", p.title + ": production incident", description,
                               "{\"project_id\":" + num(p.id) + ",\"incident_id\":" + num(incident_id) + "}", error_message))
        {
            return false;
        }
        if (!extended) return true;
        outcome = IncidentOutcome::Delayed;
        return ctx.schedule(task.planned_end + days(delay), kPriorityStageEnd, kEventStageEnd, task.id, "{\"after_incident\":1}",
                            error_message);
    }

    bool studio_detail::film_so_far(SqliteConnection& conn, const ProjectInfo& p, std::int64_t& out, std::string* e)
    {
        {
            Sql q(conn, "SELECT a.overall_score FROM quality_assessment a JOIN movie m ON m.id=a.movie_id WHERE m.project_id=? ORDER BY a.assessed_at DESC,a.id DESC LIMIT 1;");
            q.i(p.id);
            if (q.next())
            {
                out = q.col_i(0);
                return true;
            }
            if (!q.ok()) return q.fail_into(e);
        }
        QualityInputs in;
        std::vector<ContractRow> contracts;
        CrewWork crew;
        std::int64_t scale = 1;
        if (!active_contracts(conn, p.id, contracts, e)) return false;
        for (const ContractRow& k : contracts)
        {
            if (!add_person(conn, p, k, in, e)) return false;
        }
        if (!add_film(conn, p, in, e) || !money_scale(conn, scale, e) || !load_crew_work(conn, p.id, crew, e)) return false;
        out = judge(p, in, crew, scale).film.overall;
        return true;
    }

    bool handle_stage_end(EventContext& ectx, std::string* error_message)
    {
        StudioContext ctx = StudioContext::for_event(ectx);
        SqliteConnection& conn = ctx.conn();
        if (!ectx.event().subject_id.has_value()) return true;
        TaskRow task;
        if (!load_task(conn, *ectx.event().subject_id, task, error_message)) return false;
        if (task.id == 0 || task.state != "active") return true;
        ProjectInfo p;
        if (!load_project(conn, task.project_id, p, error_message)) return false;
        if (p.stage == "cancelled" || p.stage == "suspended") return true;
        // A rescheduled end (after a delay or a resume) was superseded if the stage moved on.
        if (task.planned_end > ctx.now()) return true;

        if (!payload_flag(ectx.event().payload_json, "after_incident"))
        {
            std::int64_t reliability = 5000;
            {
                std::int64_t sum = 0, directors = 0, one = 0;
                Sql q(conn,
                    "SELECT c.person_id FROM talent_contract c JOIN project_role r ON r.id=c.project_role_id "
                    "WHERE c.project_id=? AND r.role_kind='director' AND c.status='active' ORDER BY r.billing_order;");
                q.i(p.id);
                while (q.next())
                {
                    if (!person_attr(conn, q.col_i(0), "reliability", one, error_message)) return false;
                    sum += one;
                    ++directors;
                }
                if (!q.ok()) return q.fail_into(error_message);
                if (directors > 0) reliability = sum / directors;
            }
            std::optional<ShootPlan> plan; // a shoot in a hurry goes wrong more often
            if (!load_shoot_plan(conn, p.id, plan, error_message)) return false;
            const std::int64_t chance = std::max(kIncidentFloorBp, kIncidentBaseBp - reliability / 5 + (plan.has_value() ? haste_bp(*plan) : 0));
            const std::int64_t roll = uniform_i64(ctx.rng(), 0, 9999);
            if (roll < chance)
            {
                const std::int64_t delay = uniform_i64(ctx.rng(), kIncidentDelayLo, kIncidentDelayHi);
                const std::int64_t planned_days = std::max<std::int64_t>(1, (task.planned_end - task.planned_start) / kMinutesPerDay);
                IncidentOutcome outcome = IncidentOutcome::Continue;
                if (!apply_production_incident(ctx, task.id, delay, task.budget * delay / planned_days, outcome, error_message)) return false;
                if (outcome != IncidentOutcome::Continue) return true;
            }
        }
        if (!load_project(conn, task.project_id, p, error_message)) return false;
        if (task.kind == "postproduction")
        {
            // A film is not finished before its effects are.
            std::optional<std::int64_t> until;
            std::string house;
            if (!effects_waited_for(conn, p.id, ctx.now(), until, house, error_message)) return false;
            if (until.has_value())
            {
                const std::int64_t wait = std::max<std::int64_t>(1, (*until - ctx.now() + kMinutesPerDay - 1) / kMinutesPerDay);
                bool extended = false; // the director and the editor stay with the film if they can
                if (!try_extend(conn, p, task.kind, wait, extended, error_message)) return false;
                Sql t(conn, "UPDATE production_task SET planned_end=?,delay_days=delay_days+? WHERE id=?;");
                t.i(*until).i(wait).i(task.id);
                return t.exec(error_message) && ctx.schedule(*until, kPriorityStageEnd, kEventStageEnd, task.id, "{\"after_incident\":1}", error_message) &&
                       ctx.notify_player(p.company_id, "production_update", p.title + " waits for its effects",
                                         "Everything else is finished. " + house + " still needs " + num(wait) + (wait == 1 ? " day." : " days."),
                                         "{\"project_id\":" + num(p.id) + ",\"task_id\":" + num(task.id) + "}", error_message);
            }
        }
        return advance_stage(ctx, p, task, error_message);
    }

    OpResult op_resume_project(StudioContext& ctx, std::int64_t actor, std::int64_t project_id)
    {
        SqliteConnection& conn = ctx.conn();
        CompanyInfo c;
        ProjectInfo p;
        OpResult r = load_owned(ctx, actor, project_id, c, p);
        if (!r.ok) return r;
        if (p.stage != "suspended" || !p.suspended_task.has_value()) return OpResult::error("invalid_stage", "The project is not suspended.");
        std::string e;
        std::int64_t cost = 0, delay = 0, incident_id = 0;
        {
            Sql q(conn,
                "SELECT l.pending_cost_minor,l.pending_delay_days,(SELECT max(id) FROM production_incident WHERE task_id=l.suspended_task_id) "
                "FROM project_plan l WHERE l.project_id=?;");
            q.i(p.id);
            if (!q.next()) return from_error(q.ok() ? "Plan not found." : q.error());
            cost = q.col_i(0);
            delay = q.col_i(1);
            incident_id = q.col_i(2);
        }
        std::int64_t available = 0;
        if (!pc::available_cash(conn, actor, c.currency, available, &e)) return from_error(e);
        if (cost - std::min(cost, p.contingency) > available)
        {
            return OpResult::error("insufficient_funds", "The studio still cannot cover the overrun.");
        }
        if (cost > 0 && !pay_incident(ctx, p, incident_id, cost, p.contingency, &e)) return from_error(e);
        TaskRow task;
        if (!load_task(conn, *p.suspended_task, task, &e)) return from_error(e);
        Sql spent(conn, "UPDATE production_task SET spent_minor=spent_minor+? WHERE id=?;");
        spent.i(cost).i(task.id);
        if (!spent.exec(&e)) return from_error(e);
        Sql clear(conn,
            "UPDATE project_plan SET suspended_task_id=NULL,suspended_reason=NULL,pending_cost_minor=0,pending_delay_days=0 WHERE project_id=?;");
        clear.i(p.id);
        if (!clear.exec(&e)) return from_error(e);
        Sql st(conn, "UPDATE project SET stage=? WHERE id=?;");
        st.t(stage_for_task(task.kind)).i(p.id);
        if (!st.exec(&e)) return from_error(e);
        (void)delay; // already applied to the task's planned end when the incident happened
        const std::int64_t due = std::max(ctx.now(), task.planned_end);
        if (!ctx.schedule(due, kPriorityStageEnd, kEventStageEnd, task.id, "{\"after_incident\":1}", &e)) return from_error(e);
        return OpResult::success(p.id, "{\"paid_minor\":" + num(cost) + "}");
    }

    OpResult op_cancel_project(StudioContext& ctx, std::int64_t actor, std::int64_t project_id)
    {
        SqliteConnection& conn = ctx.conn();
        CompanyInfo c;
        ProjectInfo p;
        OpResult r = load_owned(ctx, actor, project_id, c, p);
        if (!r.ok) return r;
        if (p.stage == "cancelled" || p.stage == "release_ready" || p.stage == "released" || p.stage == "catalogue")
        {
            return OpResult::error("invalid_stage", "This project can no longer be cancelled.");
        }
        std::string e;
        const std::int64_t now = ctx.now();
        bool shooting_started = false;
        {
            Sql q(conn, "SELECT 1 FROM production_task WHERE project_id=? AND kind='shooting' AND actual_start IS NOT NULL;");
            q.i(p.id);
            shooting_started = q.next();
            if (!q.ok()) return from_error(q.error());
        }
        Sql wd(conn,
            "UPDATE talent_offer SET status='withdrawn',responded_at=?,response_reason='project_cancelled' "
            "WHERE status='pending' AND project_role_id IN(SELECT id FROM project_role WHERE project_id=?);");
        wd.i(now).i(p.id);
        if (!wd.exec(&e)) return from_error(e);

        std::vector<ContractRow> contracts;
        if (!active_contracts(conn, p.id, contracts, &e)) return from_error(e);
        std::int64_t paid_out = 0;
        if (shooting_started)
        {
            // Pay-or-play: once cameras roll, signed fees are owed in full.
            Sql q(conn, "SELECT COALESCE(sum(amount_minor),0) FROM payment_obligation WHERE project_id=? AND status='due';");
            q.i(p.id);
            if (!q.one(paid_out, &e)) return from_error(e);
            if (!pay_project_obligations(ctx, p.id, nullptr, p.title, &e)) return from_error(e);
        }
        else
        {
            Sql cancel(conn, "UPDATE payment_obligation SET status='cancelled',settled_at=? WHERE project_id=? AND status='due';");
            cancel.i(now).i(p.id);
            if (!cancel.exec(&e)) return from_error(e);
        }
        for (const ContractRow& k : contracts)
        {
            Sql end(conn, "UPDATE talent_contract SET status='terminated',ended_at=? WHERE id=?;");
            end.i(now).i(k.id);
            if (!end.exec(&e)) return from_error(e);
            if (!close_commitment_by_key(conn, contract_commitment_key(k.id), now, &e)) return from_error(e);
        }
        Sql tasks(conn, "UPDATE production_task SET state='cancelled' WHERE project_id=? AND state IN('planned','active');");
        tasks.i(p.id);
        if (!tasks.exec(&e)) return from_error(e);
        Sql rel(conn, "UPDATE resource_reservation SET state='released' WHERE project_id=? AND state='active';");
        rel.i(p.id);
        if (!rel.exec(&e)) return from_error(e);
        if (!close_commitment_by_key(conn, budget_commitment_key(p.id), now, &e)) return from_error(e);
        std::vector<std::int64_t> campaigns;
        {
            Sql q(conn, "SELECT id FROM campaign WHERE project_id=? AND status='active';");
            q.i(p.id);
            while (q.next()) campaigns.push_back(q.col_i(0));
            if (!q.ok()) return from_error(q.error());
        }
        for (std::int64_t id : campaigns)
        {
            Sql cc(conn, "UPDATE campaign SET status='cancelled' WHERE id=?;");
            cc.i(id);
            if (!cc.exec(&e) || !close_commitment_by_key(conn, "campaign:" + num(id), now, &e)) return from_error(e);
        }
        Sql plan(conn,
            "UPDATE project_plan SET cancelled_at=?,draft_due=0,suspended_task_id=NULL,suspended_reason=NULL,pending_cost_minor=0,"
            "pending_delay_days=0 WHERE project_id=?;");
        plan.i(now).i(p.id);
        if (!plan.exec(&e)) return from_error(e);
        Sql st(conn, "UPDATE project SET stage='cancelled' WHERE id=?;");
        st.i(p.id);
        if (!st.exec(&e)) return from_error(e);
        if (!franchise_cancelled(ctx, p.id, &e) || !effects_cancelled(ctx, p.id, &e) || !publicity_cancelled(ctx, p.id, &e) || !dubs_cancelled(ctx, p.id, &e) || !partners_cancelled(ctx, p.id, &e)) return from_error(e);
        return OpResult::success(p.id, "{\"pay_or_play_minor\":" + num(paid_out) + "}");
    }

    // =====================================================================
    // Marketing
    // =====================================================================

    OpResult op_announce(StudioContext& ctx, std::int64_t actor, std::int64_t project_id)
    {
        SqliteConnection& conn = ctx.conn();
        CompanyInfo c;
        ProjectInfo p;
        OpResult r = load_owned(ctx, actor, project_id, c, p);
        if (!r.ok) return r;
        if (p.stage == "cancelled" || p.stage == "suspended") return OpResult::error("invalid_stage", "This project cannot be announced now.");
        if (p.announced_at.has_value()) return OpResult::error("invalid_command", "This project was already announced.");
        std::string e;
        std::vector<ContractRow> contracts;
        if (!active_contracts(conn, p.id, contracts, &e)) return from_error(e);
        std::int64_t music = 0;
        for (const ContractRow& k : contracts)
        {
            if (k.role_kind == "composer")
            {
                // Where songs carry films, a known music director is news too.
                std::string country;
                Sql q(conn, "SELECT code FROM market WHERE id=?;");
                q.i(c.home_market_id);
                if (q.next()) country = q.col_t(0);
                std::int64_t fame = 0;
                if (!q.ok() || !person_popularity(conn, k.person_id, c.home_market_id, fame)) return from_error(conn.last_error());
                music = fame * music_matters_bp(country) / 10'000 / kComposerBuzzDivisor;
            }
        }
        TeamFame names;
        if (!project_fame(conn, p.id, c.home_market_id, names, &e)) return from_error(e);
        const std::int64_t buzz = names.total() / 20 + music;
        const std::int64_t now = ctx.now();
        Sql camp(conn,
            "INSERT INTO campaign(project_id,company_id,market_id,kind,budget_minor,currency_code,weeks,started_at,ends_at,status) "
            "VALUES(?,?,?,'announcement',0,?,0,?,?,'completed');");
        camp.i(p.id).i(actor).i(c.home_market_id).t(c.currency).i(now).i(now);
        if (!camp.exec(&e)) return from_error(e);
        const std::int64_t campaign_id = pc::last_insert_id(conn);
        std::int64_t aw = 0, an = 0;
        if (!latest_audience(conn, p.id, c.home_market_id, aw, an, &e)) return from_error(e);
        if (!insert_snapshot(conn, p.id, c.home_market_id, now, std::max(aw, 300 + buzz), std::max(an, 1000 + buzz), campaign_id,
                             "announcement", &e))
        {
            return from_error(e);
        }
        Sql upd(conn, "UPDATE project_plan SET announced_at=? WHERE project_id=?;");
        upd.i(now).i(p.id);
        if (!upd.exec(&e) || !franchise_announced(ctx, p.id, &e)) return from_error(e);
        return OpResult::success(p.id);
    }

    OpResult op_release_trailer(StudioContext& ctx, std::int64_t actor, std::int64_t project_id)
    {
        StudioArgs args; // since ADR 0025 the first of two trailers, shown at once
        args.project_id = project_id;
        args.material = "trailer";
        return op_plan_publicity(ctx, actor, args);
    }

    OpResult op_start_campaign(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, std::int64_t market_id,
                               std::int64_t budget_minor, std::int64_t weeks)
    {
        SqliteConnection& conn = ctx.conn();
        CompanyInfo c;
        ProjectInfo p;
        OpResult r = require_studio(ctx, actor, c);
        if (!r.ok) return r;
        std::string e;
        if (!studio_detail::load_film_project(conn, project_id, p, &e)) return from_error(e);
        if (p.id == 0) return OpResult::error("not_found", "Project not found.");
        if (p.company_id != actor) return OpResult::error("not_owner", "This project belongs to another studio.");
        if (p.stage == "cancelled" || p.stage == "suspended") return OpResult::error("invalid_stage", "This project cannot be marketed now.");
        if (p.stage == "catalogue")
        {
            Sql q(conn, "SELECT 1 FROM release_run WHERE project_id=? AND status IN('planned','booking','playing');"); // T6.5: a film on the shelf has nothing to advertise
            q.i(p.id);
            if (!q.next()) return q.ok() ? OpResult::error("invalid_stage", "Plan its return to cinemas first; there is nothing to advertise.") : from_error(q.error());
        }
        else if (!p.announced_at.has_value() && p.stage != "released") return OpResult::error("invalid_stage", "Announce the project before a campaign.");
        if (weeks < 1 || weeks > kCampaignMaxWeeks) return OpResult::error("invalid_command", "A campaign runs 1-12 weeks.");
        if (budget_minor < weeks || budget_minor > 10'000'000'000'000LL) return OpResult::error("invalid_command", "The campaign budget is out of range.");
        std::string currency;
        {
            Sql q(conn, "SELECT currency_code FROM market WHERE id=?;");
            q.i(market_id);
            if (q.next()) currency = q.col_t(0);
            if (!q.ok()) return from_error(q.error());
        }
        if (currency.empty()) return OpResult::error("not_found", "Market not found.");
        if (currency != c.currency)
        {
            return OpResult::error("invalid_command", "Campaigns in T3 are limited to markets that use the studio's currency.");
        }
        {
            Sql q(conn, "SELECT 1 FROM campaign WHERE project_id=? AND market_id=? AND status='active' AND kind='campaign';");
            q.i(p.id).i(market_id);
            if (q.next()) return OpResult::error("invalid_command", "A campaign is already running in this market.");
            if (!q.ok()) return from_error(q.error());
        }
        const std::int64_t now = ctx.now();
        Sql camp(conn,
            "INSERT INTO campaign(project_id,company_id,market_id,kind,budget_minor,currency_code,weeks,started_at,ends_at,status) "
            "VALUES(?,?,?,'campaign',?,?,?,?,?,'active');");
        camp.i(p.id).i(actor).i(market_id).i(budget_minor).t(c.currency).i(weeks).i(now).i(now + days(7 * weeks));
        if (!camp.exec(&e)) return from_error(e);
        const std::int64_t campaign_id = pc::last_insert_id(conn);
        std::int64_t commitment = 0;
        if (!pc::create_commitment(conn, actor, p.id, "campaign:" + num(campaign_id), c.currency, budget_minor, now, commitment, &e))
        {
            return from_error(e);
        }
        if (!ctx.schedule(now + days(7), kPriorityCampaignWeek, kEventCampaignWeek, campaign_id, "{}", &e)) return from_error(e);
        return OpResult::success(campaign_id, "{\"campaign_id\":" + num(campaign_id) + "}");
    }

    bool handle_campaign_week(EventContext& ectx, std::string* error_message)
    {
        StudioContext ctx = StudioContext::for_event(ectx);
        SqliteConnection& conn = ctx.conn();
        if (!ectx.event().subject_id.has_value()) return true;
        const std::int64_t id = *ectx.event().subject_id;
        std::int64_t project_id = 0, company_id = 0, market_id = 0, budget = 0, spent = 0, weeks = 0, run = 0;
        std::string currency, status;
        {
            Sql q(conn,
                "SELECT project_id,company_id,market_id,budget_minor,spent_minor,weeks,weeks_run,currency_code,status FROM campaign WHERE id=?;");
            q.i(id);
            if (q.next())
            {
                project_id = q.col_i(0);
                company_id = q.col_i(1);
                market_id = q.col_i(2);
                budget = q.col_i(3);
                spent = q.col_i(4);
                weeks = q.col_i(5);
                run = q.col_i(6);
                currency = q.col_t(7);
                status = q.col_t(8);
            }
            if (!q.ok()) return q.fail_into(error_message);
        }
        if (status != "active") return true;
        ProjectInfo p;
        if (!studio_detail::load_film_project(conn, project_id, p, error_message)) return false;
        const std::string key = "campaign:" + num(id);
        const std::int64_t week = run + 1;
        const std::int64_t spend = week == weeks ? budget - spent : budget / weeks;
        std::optional<std::int64_t> commitment;
        if (!pc::find_commitment(conn, key, commitment, nullptr, error_message)) return false;
        if (spend > 0 &&
            !pc::pay_expense(conn, company_id, currency, pc::kAccountMarketing, spend, key + ":w" + num(week), group_of(project_id),
                             "Campaign week " + num(week) + ": " + p.title, ctx.now(), commitment, nullptr, error_message))
        {
            return false;
        }
        std::int64_t half = 0;
        if (!cost_worth(conn, company_id, kCampaignHalfSaturationTickets, half, error_message)) return false;
        std::int64_t aw = 0, an = 0;
        if (!latest_audience(conn, project_id, market_id, aw, an, error_message)) return false;
        const std::int64_t gain = (10000 - aw) * spend / std::max<std::int64_t>(1, spend + half) / 2;
        if (!insert_snapshot(conn, project_id, market_id, ctx.now(), aw + gain, an + gain / 5, id, "campaign", error_message)) return false;
        const bool finished = week >= weeks;
        Sql upd(conn, "UPDATE campaign SET spent_minor=spent_minor+?,weeks_run=?,status=? WHERE id=?;");
        upd.i(spend).i(week).t(finished ? "completed" : "active").i(id);
        if (!upd.exec(error_message)) return false;
        if (finished) return close_commitment_by_key(conn, key, ctx.now(), error_message);
        return ctx.schedule(ctx.now() + days(7), kPriorityCampaignWeek, kEventCampaignWeek, id, "{}", error_message);
    }

    // =====================================================================
    // Pitches
    // =====================================================================

    OpResult op_accept_pitch(StudioContext& ctx, std::int64_t actor, std::int64_t pitch_id)
    {
        SqliteConnection& conn = ctx.conn();
        std::int64_t director = 0, to_company = 0;
        std::optional<std::int64_t> writer;
        NewProject film;
        std::string status;
        film.origin_kind = "director_pitch";
        {
            Sql q(conn,
                "SELECT director_person_id,writer_person_id,title,genre_code,logline,budget_tier,to_company_id,status,COALESCE(second_genre_code,'') FROM project_pitch WHERE id=?;");
            q.i(pitch_id);
            if (q.next())
            {
                director = q.col_i(0);
                writer = q.col_opt(1);
                film.title = q.col_t(2);
                film.genre = q.col_t(3);
                film.logline = q.col_t(4);
                film.budget_tier = q.col_t(5);
                to_company = q.col_i(6);
                status = q.col_t(7);
                film.second_genre = q.col_t(8);
            }
            if (!q.ok()) return from_error(q.error());
        }
        if (director == 0) return OpResult::error("not_found", "Pitch not found.");
        if (to_company != actor) return OpResult::error("not_owner", "This pitch was made to another studio.");
        if (status != "pending") return OpResult::error("invalid_stage", "This pitch is no longer open.");

        OpResult created = create_project_impl(ctx, actor, film);
        if (!created.ok) return created;
        const std::int64_t project_id = created.entity_id;
        std::string e;
        // The pitching director (and writer) are offered their asking fees.
        auto offer = [&](const char* role_kind, std::int64_t person) -> OpResult
        {
            std::int64_t role_id = 0;
            Sql q(conn, "SELECT id FROM project_role WHERE project_id=? AND role_kind=? AND billing_order=1;");
            q.i(project_id).t(role_kind);
            if (!q.one(role_id, &e)) return from_error(e);
            std::int64_t fee = 0;
            if (!talent_quote(conn, person, actor, role_kind, fee, &e)) return from_error(e);
            ShareTerms fee_only;
            fee_only.fee_minor = std::max(fee, kMinFeeMinor);
            return op_make_offer(ctx, actor, role_id, person, fee_only);
        };
        OpResult r = offer("director", director);
        if (!r.ok) return r;
        if (writer.has_value())
        {
            r = offer("writer", *writer);
            if (!r.ok) return r;
        }
        Sql upd(conn, "UPDATE project_pitch SET status='accepted',responded_at=?,project_id=? WHERE id=?;");
        upd.i(ctx.now()).i(project_id).i(pitch_id);
        if (!upd.exec(&e)) return from_error(e);
        return OpResult::success(project_id, "{\"project_id\":" + num(project_id) + "}");
    }

    OpResult op_decline_pitch(StudioContext& ctx, std::int64_t actor, std::int64_t pitch_id)
    {
        std::int64_t to_company = 0;
        std::string status;
        {
            Sql q(ctx.conn(), "SELECT to_company_id,status FROM project_pitch WHERE id=?;");
            q.i(pitch_id);
            if (q.next())
            {
                to_company = q.col_i(0);
                status = q.col_t(1);
            }
            if (!q.ok()) return from_error(q.error());
        }
        if (to_company == 0) return OpResult::error("not_found", "Pitch not found.");
        if (to_company != actor) return OpResult::error("not_owner", "This pitch was made to another studio.");
        if (status != "pending") return OpResult::error("invalid_stage", "This pitch is no longer open.");
        Sql upd(ctx.conn(), "UPDATE project_pitch SET status='declined',responded_at=? WHERE id=?;");
        upd.i(ctx.now()).i(pitch_id);
        std::string e;
        if (!upd.exec(&e)) return from_error(e);
        return OpResult::success(pitch_id);
    }

    // =====================================================================
    // Dispatch
    // =====================================================================

    namespace
    {
        struct ActionName
        {
            StudioAction action;
            const char* name;
        };
        constexpr ActionName kActionNames[] = {
            {StudioAction::CreateProject, "create_project"}, {StudioAction::AcceptPitch, "accept_pitch"},
            {StudioAction::DeclinePitch, "decline_pitch"}, {StudioAction::MakeOffer, "make_offer"},
            {StudioAction::WithdrawOffer, "withdraw_offer"}, {StudioAction::Audition, "audition"},
            {StudioAction::RequestRevision, "request_revision"}, {StudioAction::Greenlight, "greenlight"},
            {StudioAction::CancelProject, "cancel_project"}, {StudioAction::ResumeProject, "resume_project"},
            {StudioAction::Announce, "announce"}, {StudioAction::ReleaseTrailer, "release_trailer"},
            {StudioAction::StartCampaign, "start_campaign"}, {StudioAction::PlanRelease, "plan_release"},
            {StudioAction::CancelRelease, "cancel_release"}, {StudioAction::EnterAward, "enter_award"},
            {StudioAction::OrderCapture, "order_capture"}, {StudioAction::OrderMastering, "order_mastering"},
            {StudioAction::OfferLicense, "offer_license"}, {StudioAction::AcceptLicense, "accept_license"},
            {StudioAction::DeclineLicense, "decline_license"}, {StudioAction::LicenseScreening, "license_screening"},
            {StudioAction::OfferRights, "offer_rights"}, {StudioAction::AcceptRights, "accept_rights"},
            {StudioAction::DeclineRights, "decline_rights"},
            {StudioAction::CreateFranchise, "create_franchise"}, {StudioAction::AddPhase, "add_phase"},
            {StudioAction::AddCharacter, "add_character"}, {StudioAction::PlanFilm, "plan_film"},
            {StudioAction::AnnounceFilm, "announce_film"}, {StudioAction::DropFilm, "drop_film"},
            {StudioAction::StartFilm, "start_film"}, {StudioAction::CastCharacter, "cast_character"},
            {StudioAction::TeaseFilm, "tease_film"}, {StudioAction::OfferCrossover, "offer_crossover"},
            {StudioAction::AcceptCrossover, "accept_crossover"}, {StudioAction::DeclineCrossover, "decline_crossover"},
            {StudioAction::OrderEdition, "order_edition"}, {StudioAction::PlanRerelease, "plan_rerelease"},
            {StudioAction::PlanMarathon, "plan_marathon"}, {StudioAction::AcceptRerelease, "accept_rerelease"},
            {StudioAction::DeclineRerelease, "decline_rerelease"},
            {StudioAction::PlanShowcase, "plan_showcase"}, {StudioAction::CancelShowcase, "cancel_showcase"},
            {StudioAction::DenyRumour, "deny_rumour"}, {StudioAction::AskExtraShows, "ask_extra_shows"},
            {StudioAction::AskEffects, "ask_effects"}, {StudioAction::AcceptEffects, "accept_effects"},
            {StudioAction::BargainEffects, "bargain_effects"},
            {StudioAction::PlanPublicity, "plan_publicity"}, {StudioAction::CancelPublicity, "cancel_publicity"},
            {StudioAction::TakeLoan, "take_loan"}, {StudioAction::RepayLoan, "repay_loan"}, {StudioAction::PayOwners, "pay_owners"},
            {StudioAction::FoundBusiness, "found_business"}, {StudioAction::SellBusiness, "sell_business"}, {StudioAction::GrowBusiness, "grow_business"}, {StudioAction::TrainBusiness, "train_business"},
            {StudioAction::AddPart, "add_part"}, {StudioAction::DropPart, "drop_part"}, {StudioAction::AnswerCounter, "answer_counter"},
            {StudioAction::PlanShoot, "plan_shoot"}, {StudioAction::NameCharacter, "name_character"},
            {StudioAction::AddWish, "add_wish"}, {StudioAction::RemoveWish, "remove_wish"}, {StudioAction::ChangePlan, "change_plan"}, {StudioAction::AnnouncePhase, "announce_phase"},
            {StudioAction::SetPartGender, "set_part_gender"}, {StudioAction::OrderDubs, "order_dubs"},
            {StudioAction::OfferPartnership, "offer_partnership"}, {StudioAction::AcceptPartnership, "accept_partnership"}, {StudioAction::DeclinePartnership, "decline_partnership"},
        };
    }

    const char* studio_action_name(StudioAction action) noexcept
    {
        for (const ActionName& a : kActionNames)
        {
            if (a.action == action) return a.name;
        }
        return "unknown";
    }

    bool parse_studio_action(const std::string& name, StudioAction& out) noexcept
    {
        for (const ActionName& a : kActionNames)
        {
            if (name == a.name)
            {
                out = a.action;
                return true;
            }
        }
        return false;
    }

    namespace
    {
        /** Release fields join the canonical form only when set, so T3 command hashes are unchanged. */
        std::string release_suffix(StudioAction action, const StudioArgs& a)
        {
            std::string s;
            if (action == StudioAction::OrderDubs)
            {
                for (const std::string& l : a.languages) s += "|" + num(static_cast<std::int64_t>(l.size())) + ":" + l;
                return s;
            }
            if (a.release_at != 0 || !a.assignments.empty())
            {
                s = "|r" + num(a.release_at);
                for (const auto& [market, distributor] : a.assignments) s += "|" + num(market) + ":" + num(distributor);
            }
            // Award entry fields join the same way, so earlier command hashes are unchanged.
            if (a.award_event_id != 0 || a.movie_id != 0) s += "|a" + num(a.award_event_id) + ":" + num(a.movie_id);
            if (!a.format.empty()) s += "|f" + num(static_cast<std::int64_t>(a.format.size())) + ":" + a.format;
            if (a.platform_id != 0 || a.negotiation_id != 0)
            {
                s += "|l" + num(a.platform_id) + ":" + num(a.negotiation_id) + ":" + num(a.starts_at) + ":" + num(a.months) + ":" + (a.exclusive ? "1" : "0") + ":" +
                     num(a.bonus_bp) + ":" + num(static_cast<std::int64_t>(a.payment_plan.size())) + ":" + a.payment_plan;
                for (std::int64_t m : a.markets) s += "|m" + num(m);
                for (const std::string& l : a.languages) s += "|" + num(static_cast<std::int64_t>(l.size())) + ":" + l;
            }
            if (!a.rights_kind.empty())
            {
                s += "|x" + num(static_cast<std::int64_t>(a.rights_kind.size())) + ":" + a.rights_kind + ":" + num(a.buyer_id) + ":" + num(a.royalty_bp);
                if (a.platform_id == 0 && a.negotiation_id == 0)
                {
                    s += ":" + num(a.starts_at) + ":" + num(a.months);
                    for (std::int64_t m : a.markets) s += "|m" + num(m);
                    for (const std::string& l : a.languages) s += "|" + num(static_cast<std::int64_t>(l.size())) + ":" + l;
                }
            }
            if (a.franchise_id != 0 || a.film_id != 0 || a.character_id != 0 || a.phase_id != 0 || !a.hero.empty())
            {
                s += "|u" + num(a.franchise_id) + ":" + num(a.film_id) + ":" + num(a.follows_id) + ":" + num(a.partner_id) + ":" + num(a.phase_id) + ":" + num(a.character_id) + ":" +
                     num(static_cast<std::int64_t>(a.relation.size())) + ":" + a.relation + ":" + num(static_cast<std::int64_t>(a.hero.size())) + ":" + a.hero;
            }
            if (a.version_id != 0 || a.proposal_id != 0 || !a.edition.empty() || !a.movies.empty())
            {
                s += "|v" + num(a.version_id) + ":" + num(a.proposal_id) + ":" + num(static_cast<std::int64_t>(a.edition.size())) + ":" + a.edition;
                for (std::int64_t m : a.movies) s += "|m" + num(m);
                if (!a.edition.empty())
                {
                    for (const std::string& l : a.languages) s += "|" + num(static_cast<std::int64_t>(l.size())) + ":" + l;
                }
            }
            if (a.showcase_id != 0 || a.rumour_id != 0 || !a.scale.empty() || !a.items.empty())
            {
                s += "|w" + num(a.showcase_id) + ":" + num(a.rumour_id) + ":" + num(static_cast<std::int64_t>(a.scale.size())) + ":" + a.scale;
                for (const auto& [kind, id] : a.items) s += "|i" + num(static_cast<std::int64_t>(kind.size())) + ":" + kind + ":" + num(id);
            }
            if (a.level != 0 || a.bid_id != 0) s += "|e" + num(a.level) + ":" + num(a.bid_id);
            if (!a.material.empty() || a.item_id != 0) s += "|p" + num(static_cast<std::int64_t>(a.material.size())) + ":" + a.material + ":" + num(a.item_id);
            if (a.loan_id != 0) s += "|b" + num(a.loan_id);
            else if (a.months != 0 && a.platform_id == 0 && a.negotiation_id == 0 && a.rights_kind.empty()) s += "|b0:" + num(a.months);
            if (a.business_id != 0) s += "|c" + num(a.business_id);
            if (!a.role_kind.empty()) s += "|k" + num(static_cast<std::int64_t>(a.role_kind.size())) + ":" + a.role_kind;
            if (a.share_bp != 0 || !a.share_from.empty()) s += "|sb" + num(a.share_bp) + ":" + num(static_cast<std::int64_t>(a.share_from.size())) + ":" + a.share_from;
            if (!a.second_genre.empty() || a.directors >= 0 || a.leads >= 0 || a.supporting >= 0 || !a.characters.empty())
            {
                s += "|n" + num(static_cast<std::int64_t>(a.second_genre.size())) + ":" + a.second_genre + ":" + num(a.directors) + ":" + num(a.leads) + ":" + num(a.supporting);
                for (const std::string& name : a.characters) s += "|" + num(static_cast<std::int64_t>(name.size())) + ":" + name;
            }
            if (!a.genders.empty())
            {
                s += "|g";
                for (const std::string& g : a.genders) s += "|" + num(static_cast<std::int64_t>(g.size())) + ":" + g;
            }
            if (a.days != 0) s += "|d" + num(a.crew_level) + ":" + num(a.sets_level) + ":" + num(a.places_level) + ":" + num(a.days);
            if (a.studio_id != 0 || a.cost_bp != 0) s += "|cp" + num(a.studio_id) + ":" + num(a.cost_bp);
            if (!a.answer.empty()) s += "|aw" + num(static_cast<std::int64_t>(a.answer.size())) + ":" + a.answer;
            if (!a.business_role.empty()) s += "|f" + num(static_cast<std::int64_t>(a.business_role.size())) + ":" + a.business_role + ":" + num(a.business_size) + ":" + num(a.market_id) + ":" + num(static_cast<std::int64_t>(a.title.size())) + ":" + a.title;
            return s;
        }
    }

    std::string studio_action_canonical(StudioAction action, const StudioArgs& a)
    {
        // Length-prefixed text keeps the canonical form unambiguous.
        auto text = [](const std::string& s) { return num(static_cast<std::int64_t>(s.size())) + ":" + s; };
        return std::string(studio_action_name(action)) + "|" + num(a.project_id) + "|" + num(a.role_id) + "|" + num(a.person_id) + "|" +
               num(a.pitch_id) + "|" + num(a.offer_id) + "|" + num(a.market_id) + "|" + num(a.amount_minor) + "|" + num(a.weeks) + "|" +
               text(a.title) + "|" + text(a.genre) + "|" + text(a.budget_tier) + "|" + text(a.logline) + release_suffix(action, a);
    }

    namespace
    {
        bool terms_of(const StudioArgs& a, ShareTerms& out, OpResult& r)
        {
            out.fee_minor = a.amount_minor;
            out.share_bp = a.share_bp;
            if (parse_share_from(a.share_from, out.from)) return true;
            r = OpResult::error("invalid_command", "A share counts from the first day or after the costs.");
            return false;
        }
    }

    OpResult apply_studio_action(StudioContext& ctx, std::int64_t actor, StudioAction action, const StudioArgs& a)
    {
        Savepoint sp(ctx.conn());
        if (!sp.ok()) return OpResult::error("failed", ctx.conn().last_error());
        OpResult r;
        switch (action)
        {
        case StudioAction::CreateProject: r = op_new_film(ctx, actor, a); break;
        case StudioAction::PlanShoot: r = op_plan_shoot(ctx, actor, a.project_id, ShootPlan{{a.crew_level, a.sets_level, a.places_level}, a.days}); break;
        case StudioAction::NameCharacter: r = op_name_character(ctx, actor, a.role_id, a.title); break;
        case StudioAction::SetPartGender: r = op_set_part_gender(ctx, actor, a.role_id, a.genders.empty() ? "" : a.genders.front()); break;
        case StudioAction::AcceptPitch: r = op_accept_pitch(ctx, actor, a.pitch_id); break;
        case StudioAction::DeclinePitch: r = op_decline_pitch(ctx, actor, a.pitch_id); break;
        case StudioAction::MakeOffer: {
            ShareTerms terms;
            if (!terms_of(a, terms, r)) break;
            r = op_make_offer(ctx, actor, a.role_id, a.person_id, terms);
            break;
        }
        case StudioAction::AnswerCounter: {
            ShareTerms terms;
            if (!terms_of(a, terms, r)) break;
            r = op_answer_counter(ctx, actor, a.offer_id, a.answer, terms);
            break;
        }
        case StudioAction::WithdrawOffer: r = op_withdraw_offer(ctx, actor, a.offer_id); break;
        case StudioAction::Audition: r = op_audition(ctx, actor, a.role_id, a.person_id); break;
        case StudioAction::RequestRevision: r = op_request_revision(ctx, actor, a.project_id); break;
        case StudioAction::Greenlight: r = op_greenlight(ctx, actor, a.project_id); break;
        case StudioAction::CancelProject: r = op_cancel_project(ctx, actor, a.project_id); break;
        case StudioAction::ResumeProject: r = op_resume_project(ctx, actor, a.project_id); break;
        case StudioAction::Announce: r = op_announce(ctx, actor, a.project_id); break;
        case StudioAction::ReleaseTrailer: r = op_release_trailer(ctx, actor, a.project_id); break;
        case StudioAction::StartCampaign: r = op_start_campaign(ctx, actor, a.project_id, a.market_id, a.amount_minor, a.weeks); break;
        case StudioAction::PlanRelease:
        {
            std::vector<DistributionAssignment> plan;
            for (const auto& [market, distributor] : a.assignments) plan.push_back(DistributionAssignment{market, distributor});
            r = op_plan_release(ctx, actor, a.project_id, a.release_at, plan);
            break;
        }
        case StudioAction::CancelRelease: r = op_cancel_release(ctx, actor, a.project_id); break;
        case StudioAction::EnterAward: r = op_enter_award(ctx, actor, a.award_event_id, a.movie_id, a.amount_minor); break;
        case StudioAction::OrderCapture: r = op_order_capture(ctx, actor, a.project_id, a.format); break;
        case StudioAction::OrderMastering: r = op_order_mastering(ctx, actor, a.project_id, a.format); break;
        case StudioAction::OfferLicense: r = op_offer_license(ctx, actor, a.movie_id, a.platform_id, license_terms_from(a)); break;
        case StudioAction::AcceptLicense: r = op_accept_license(ctx, actor, a.negotiation_id); break;
        case StudioAction::DeclineLicense: r = op_decline_license(ctx, actor, a.negotiation_id); break;
        case StudioAction::LicenseScreening: r = op_license_screening(ctx, actor, a.movie_id, a.platform_id); break;
        case StudioAction::OfferRights:
        {
            RightsKind kind = RightsKind::Satellite;
            r = parse_rights_kind(a.rights_kind, kind) ? op_offer_rights(ctx, actor, kind, a.movie_id, a.buyer_id, rights_terms_from(a)) :
                                                         OpResult::error("invalid_command", "Unknown kind of right.");
            break;
        }
        case StudioAction::AcceptRights: r = op_accept_rights(ctx, actor, a.negotiation_id); break;
        case StudioAction::DeclineRights: r = op_decline_rights(ctx, actor, a.negotiation_id); break;
        case StudioAction::CreateFranchise: r = op_create_franchise(ctx, actor, a.title, a.logline, a.movie_id, a.hero); break;
        case StudioAction::AddPhase: r = op_add_phase(ctx, actor, a.franchise_id, a.title); break;
        case StudioAction::AddCharacter: r = op_add_character(ctx, actor, a.franchise_id, a.title, a.movie_id, a.person_id); break;
        case StudioAction::PlanFilm:
        {
            FilmPlan plan;
            plan.franchise_id = a.franchise_id;
            plan.phase_id = a.phase_id;
            plan.follows_id = a.follows_id;
            plan.partner_id = a.partner_id;
            plan.title = a.title;
            plan.genre = a.genre;
            plan.second_genre = a.second_genre;
            r = parse_relation(a.relation, plan.relation) ? op_plan_film(ctx, actor, plan) :
                                                            OpResult::error("invalid_command", "Unknown relation between films.");
            break;
        }
        case StudioAction::AnnounceFilm: r = op_announce_film(ctx, actor, a.film_id); break;
        case StudioAction::ChangePlan: r = op_change_plan(ctx, actor, PlanChange{a.film_id, a.title, a.genre, a.second_genre, a.phase_id}); break;
        case StudioAction::AnnouncePhase: r = op_announce_phase(ctx, actor, a.phase_id, a.assignments); break;
        case StudioAction::AddWish: r = op_add_wish(ctx, actor, a.person_id); break;
        case StudioAction::RemoveWish: r = op_remove_wish(ctx, actor, a.person_id); break;
        case StudioAction::DropFilm: r = op_drop_film(ctx, actor, a.film_id); break;
        case StudioAction::StartFilm: r = op_start_film(ctx, actor, a.film_id, a.budget_tier, a.logline); break;
        case StudioAction::CastCharacter: r = op_cast_character(ctx, actor, a.role_id, a.character_id); break;
        case StudioAction::TeaseFilm: r = op_tease_film(ctx, actor, a.project_id, a.film_id, a.character_id); break;
        case StudioAction::OfferCrossover: r = op_offer_crossover(ctx, actor, a.film_id, a.negotiation_id, a.amount_minor); break;
        case StudioAction::AcceptCrossover: r = op_accept_crossover(ctx, actor, a.negotiation_id); break;
        case StudioAction::DeclineCrossover: r = op_decline_crossover(ctx, actor, a.negotiation_id); break;
        case StudioAction::OrderDubs: r = op_order_dubs(ctx, actor, a.project_id, a.languages); break;
        case StudioAction::OfferPartnership: r = op_offer_partnership(ctx, actor, a.project_id, a.studio_id, a.negotiation_id, PartnerTerms{a.cost_bp, a.share_bp}); break;
        case StudioAction::AcceptPartnership: r = op_accept_partnership(ctx, actor, a.negotiation_id); break;
        case StudioAction::DeclinePartnership: r = op_decline_partnership(ctx, actor, a.negotiation_id); break;
        case StudioAction::OrderEdition: r = op_order_edition(ctx, actor, a.movie_id, a.edition, a.languages.empty() ? std::string() : a.languages.front()); break;
        case StudioAction::PlanRerelease:
        case StudioAction::PlanMarathon:
        {
            std::vector<DistributionAssignment> plan;
            for (const auto& [market, distributor] : a.assignments) plan.push_back(DistributionAssignment{market, distributor});
            r = action == StudioAction::PlanRerelease ? op_plan_rerelease(ctx, actor, a.movie_id, a.version_id, a.release_at, plan) :
                                                        op_plan_marathon(ctx, actor, a.title, a.movies, a.release_at, plan);
            break;
        }
        case StudioAction::AcceptRerelease: r = op_accept_rerelease(ctx, actor, a.proposal_id); break;
        case StudioAction::DeclineRerelease: r = op_decline_rerelease(ctx, actor, a.proposal_id); break;
        case StudioAction::PlanShowcase: r = op_plan_showcase(ctx, actor, a.title, a.scale, a.release_at, a.items); break;
        case StudioAction::CancelShowcase: r = op_cancel_showcase(ctx, actor, a.showcase_id); break;
        case StudioAction::DenyRumour: r = op_deny_rumour(ctx, actor, a.rumour_id); break;
        case StudioAction::AskExtraShows: r = op_ask_extra_shows(ctx, actor, a.project_id, a.market_id); break;
        case StudioAction::PlanPublicity: r = op_plan_publicity(ctx, actor, a); break;
        case StudioAction::CancelPublicity: r = op_cancel_publicity(ctx, actor, a.item_id); break;
        case StudioAction::TakeLoan: r = op_take_loan(ctx, actor, a.amount_minor, a.months); break;
        case StudioAction::RepayLoan: r = op_repay_loan(ctx, actor, a.loan_id, a.amount_minor); break;
        case StudioAction::PayOwners: r = op_pay_owners(ctx, actor, a.amount_minor); break;
        case StudioAction::AddPart: r = op_add_part(ctx, actor, a.project_id, a.role_kind); break;
        case StudioAction::DropPart: r = op_drop_part(ctx, actor, a.role_id); break;
        case StudioAction::FoundBusiness: r = op_found_business(ctx, actor, a.business_role, a.title, a.market_id, a.business_size); break;
        case StudioAction::SellBusiness: r = op_sell_business(ctx, actor, a.business_id); break;
        case StudioAction::GrowBusiness: r = op_grow_business(ctx, actor, a.business_id); break;
        case StudioAction::TrainBusiness: r = op_train_business(ctx, actor, a.business_id); break;
        case StudioAction::AskEffects: r = op_ask_effects(ctx, actor, a.project_id, a.level); break;
        case StudioAction::AcceptEffects: r = op_accept_effects(ctx, actor, a.bid_id); break;
        case StudioAction::BargainEffects: r = op_bargain_effects(ctx, actor, a.bid_id, a.amount_minor); break;
        default: r = OpResult::error("invalid_command", "Unknown studio action."); break;
        }
        if (r.ok && !sp.release()) return OpResult::error("failed", ctx.conn().last_error());
        return r;
    }

    // =====================================================================
    // Registration and upgrade
    // =====================================================================

    void register_studio_handlers(CareerCalendar& calendar)
    {
        calendar.register_handler(kEventIndustryReview, &handle_industry_review);
        calendar.register_handler(kEventOfferResponse, &handle_offer_response);
        calendar.register_handler(kEventCounterLapses, &handle_counter_lapses);
        calendar.register_handler(kEventScriptDraft, &handle_script_draft);
        calendar.register_handler(kEventStageEnd, &handle_stage_end);
        calendar.register_handler(kEventCampaignWeek, &handle_campaign_week);
    }

    bool create_studio_profile(SqliteConnection& conn, std::uint32_t career_seed, std::int64_t company_id, std::string* error_message)
    {
        const auto& genres = genre_catalogue();
        core::random::RandomEngine rng(core::hash::derive_seed32(career_seed, "studio_profile", static_cast<std::uint64_t>(company_id)));
        const std::int64_t risk = uniform_i64(rng, 2000, 8000);
        const std::int64_t focus = uniform_i64(rng, 3000, 9000);
        const std::uint32_t g1 = uniform_index(rng, genres.size());
        const std::uint32_t step = 1U + uniform_index(rng, genres.size() - 1U);
        const std::uint32_t g2 = static_cast<std::uint32_t>((g1 + step) % genres.size());
        const std::int64_t slate = uniform_i64(rng, 1, 4);
        Sql ins(conn,
            "INSERT INTO studio_profile(company_id,risk_appetite,quality_focus,genre_primary,genre_secondary,slate_target,rule_version_id) "
            "VALUES(?,?,?,?,?,?,?);");
        ins.i(company_id).i(risk).i(focus).t(genres[g1].code).t(genres[g2].code).i(slate).i(kRuleStudioAi);
        return ins.exec(error_message);
    }

    bool ensure_studio_operations(SqliteConnection& conn, std::string* error_message)
    {
        if (!conn.execute("BEGIN IMMEDIATE;")) return fail(error_message, conn.last_error());
        auto abort = [&](const std::string& why)
        {
            conn.execute("ROLLBACK;");
            return fail(error_message, "Studio operations upgrade failed: " + why);
        };
        std::string e;
        struct Rule
        {
            std::int64_t id;
            const char* module;
            const char* version;
            std::string config;
        };
        const Rule rules[] = {
            {kRuleStudioAi, "studio_ai", kStudioAiVersion,
             "{\"inputs\":\"public_only\",\"profile\":{\"risk\":[2000,8000],\"quality_focus\":[3000,9000],\"slate\":[1,4]},"
             "\"choice\":\"seeded_weighted_top3\",\"stale_development_days\":" + num(kNpcStaleDevelopmentDays) + "}"},
            {kRuleDevelopment, "development", kDevelopmentVersion,
             "{\"tiers_tickets\":{\"micro\":20000,\"low\":60000,\"mid\":150000,\"high\":400000,\"tentpole\":900000},"
             "\"draft_days\":[30,60],\"revision_days\":[20,40],\"max_revisions\":3,\"revision_fee_pct\":20,"
             "\"draft_noise\":1500,\"revision_noise\":[-600,900],\"estimate_band\":600,\"audition_tickets\":300,\"pitch_attempts\":3}"},
            {kRuleTalentMarket, "talent_market", kTalentMarketVersion,
             "{\"fee_tickets\":{\"lead\":\"2000+6*pop+track\",\"director\":\"3000+4*pop\",\"writer\":\"800+1.5*pop\",\"supporting_pct\":40},"
             "\"response_days\":[2,7],\"instalments_pct\":[25,50,25],\"pay_or_play\":\"after_shooting_start\"}"},
            {kRuleProduction, "production", kProductionVersion,
             "{\"split_pct\":{\"pre\":15,\"shoot\":55,\"post\":20,\"contingency\":10},\"days\":{\"pre\":[21,45],\"shoot\":[28,70],"
             "\"post\":[35,90]},\"incident_bp\":\"max(500,2500-reliability/5)\",\"incident_delay_days\":[3,15]}"},
            {kRuleQuality, "production_quality", kQualityVersion,
             "{\"weights_pct\":{\"screenplay\":30,\"direction\":30,\"acting\":25,\"technical\":15},\"noise\":500,"
             "\"incident_penalty\":150,\"budget\":\"saturating_technical_only\"}"},
            {kRuleRatings, "production_quality", kRatingsVersion,
             "{\"based_on\":\"" + std::string(kQualityVersion) + "\",\"middle\":" + num(kRatingMiddle) + ",\"spread_pct\":" + num(kRatingSpreadPct) + ",\"steep_until\":" + num(kRatingSteepUntil) +
                 ",\"delight_room_pct\":" + num(kDelightRoomPct) + ",\"parts\":\"each_by_itself\",\"reputation_and_fame\":\"divided_by_spread\",\"returns_to_cinemas_at_most\":\"the_first_run_in_the_country\"}"},
            {kRuleMarketing, "marketing", kMarketingVersion,
             "{\"trailer\":{\"pct_budget\":2,\"min_tickets\":2000},\"campaign\":{\"half_saturation_tickets\":25000,\"max_weeks\":12},"
             "\"metrics\":[\"awareness\",\"anticipation\"]}"},
            {kRuleFinance, "finance", kFinanceVersion,
             "{\"commitments\":\"available=cash-open_commitments\",\"fx\":\"none_in_t3\",\"expensing\":\"on_payment\","
             "\"accounts\":[\"5100\",\"5200\",\"5300\",\"5400\"]}"},
        };
        for (const Rule& rule : rules)
        {
            Sql ins(conn, "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,'provisional',?,?);");
            ins.i(rule.id).t(rule.module).t(rule.version).t(core::hash::to_hex64(core::hash::fnv1a64(rule.config))).t(rule.config);
            if (!ins.exec(&e)) return abort(e);
        }

        pc::CareerState state;
        if (!pc::read_career_state(conn, state, &e)) return abort(e);
        std::vector<std::int64_t> studios;
        {
            Sql q(conn,
                "SELECT c.id FROM company c JOIN company_role r ON r.company_id=c.id AND r.role='studio' "
                "WHERE c.is_player=0 AND NOT EXISTS(SELECT 1 FROM studio_profile s WHERE s.company_id=c.id) ORDER BY c.id;");
            while (q.next()) studios.push_back(q.col_i(0));
            if (!q.ok()) return abort(q.error());
        }
        for (std::int64_t id : studios)
        {
            if (!create_studio_profile(conn, state.seed, id, &e)) return abort(e);
        }

        std::int64_t pending = 0;
        {
            Sql q(conn, "SELECT count(*) FROM scheduled_event WHERE kind=? AND state='pending';");
            q.t(kEventIndustryReview);
            if (!q.one(pending, &e)) return abort(e);
        }
        if (pending == 0)
        {
            if (!pc::schedule_event(conn, state, state.current_minute, cal::start_of_next_month(state.current_minute),
                                    kPriorityIndustryReview, kEventIndustryReview, std::nullopt, "{}", nullptr, &e) ||
                !pc::write_career_progress(conn, state, &e))
            {
                return abort(e);
            }
        }
        if (!conn.execute("COMMIT;")) return abort(conn.last_error());
        return true;
    }
}
