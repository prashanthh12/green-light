#include "coproductions.h"

#include "career_outcomes.h"
#include "exchange_rates.h"
#include "film_facts.h"
#include "film_shares.h"
#include "studio_economy.h"
#include "studio_rules.h"
#include "world_data_pack.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/hash/fnv1a.h"
#include "../../core/math/wide_arithmetic.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    namespace cal = core::calendar;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace rights_detail;
    using namespace studio_detail;

    namespace
    {
        constexpr std::int64_t kDay = cal::kCalMinutesPerDay;

        std::int64_t part_of(std::int64_t amount, std::int64_t bp)
        {
            std::int64_t out = 0;
            return amount > 0 && core::math::mul_div_floor(amount, bp, 10'000, out) ? out : 0;
        }

        std::string percent(std::int64_t bp) { return num(bp / 100) + "%"; }
        std::string quoted(const std::string& title) { return "\"" + title + "\""; }
        std::string letter(std::int64_t project, std::int64_t talk) { return "{\"project_id\":" + num(project) + ",\"partner_talk_id\":" + num(talk) + "}"; }
        std::string terms_text(const PartnerTerms& t) { return percent(t.cost_bp) + " of the costs for " + percent(t.income_bp) + " of the income"; }

        std::int64_t floor_step(std::int64_t bp) { return bp / kPartnerStepBp * kPartnerStepBp; }
        std::int64_t ceil_step(std::int64_t bp) { return floor_step(bp + kPartnerStepBp - 1); }
        /** The largest part of the income that can go with a part of the costs. */
        std::int64_t income_limit(std::int64_t cost_bp) { return std::min(kPartnerIncomeHiBp, cost_bp + kPartnerApartBp); }

        OpResult check_terms(const PartnerTerms& t)
        {
            if (t.cost_bp % kPartnerStepBp != 0 || t.income_bp % kPartnerStepBp != 0) return OpResult::error("invalid_command", "Parts go in steps of " + percent(kPartnerStepBp) + ".");
            if (t.cost_bp < kPartnerCostLoBp || t.cost_bp > kPartnerCostHiBp)
            {
                return OpResult::error("invalid_command", "A partner pays from " + percent(kPartnerCostLoBp) + " to " + percent(kPartnerCostHiBp) + " of the costs.");
            }
            if (t.income_bp < std::max(kPartnerIncomeLoBp, t.cost_bp - kPartnerApartBp) || t.income_bp > income_limit(t.cost_bp))
            {
                return OpResult::error("invalid_command", "For " + percent(t.cost_bp) + " of the costs a partner gets from " + percent(std::max(kPartnerIncomeLoBp, t.cost_bp - kPartnerApartBp)) + " to " +
                                                              percent(income_limit(t.cost_bp)) + " of the income.");
            }
            return OpResult::success(0);
        }

        // ------------------------------------------------------------ talks

        struct Talk
        {
            std::int64_t id = 0, project = 0, lead = 0, partner = 0, mood = 10'000;
            std::string status, awaiting, title;
            std::int64_t side(const std::string& s) const { return s == "lead" ? lead : partner; }
        };
        struct Offer
        {
            std::int64_t revision = 0;
            std::string from;
            bool is_final = false;
            PartnerTerms terms;
        };

        bool load_talk(SqliteConnection& conn, std::int64_t id, std::optional<Talk>& out, std::string* e)
        {
            out.reset();
            Sql q(conn, "SELECT t.id,t.project_id,t.lead_id,t.partner_id,t.mood_bp,t.status,COALESCE(t.awaiting,''),p.working_title FROM partner_talk t JOIN project p ON p.id=t.project_id WHERE t.id=?;");
            q.i(id);
            if (q.next()) out = Talk{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3), q.col_i(4), q.col_t(5), q.col_t(6), q.col_t(7)};
            return q.ok() ? true : q.fail_into(e);
        }

        bool latest_offer(SqliteConnection& conn, std::int64_t talk_id, Offer& out, std::string* e)
        {
            Sql q(conn, "SELECT revision,from_side,is_final,cost_bp,income_bp FROM partner_offer WHERE talk_id=? ORDER BY revision DESC LIMIT 1;");
            q.i(talk_id);
            if (q.next())
            {
                out = Offer{q.col_i(0), q.col_t(1), q.col_i(2) != 0, PartnerTerms{q.col_i(3), q.col_i(4)}};
                return true;
            }
            return q.ok() ? fail(e, "Partner talks without an offer.") : q.fail_into(e);
        }

        /** How many offers one side has made, and its last one. */
        bool offers_from(SqliteConnection& conn, std::int64_t talk_id, const std::string& side, std::int64_t& count, PartnerTerms& last, std::string* e)
        {
            count = 0;
            last = {};
            Sql q(conn, "SELECT cost_bp,income_bp FROM partner_offer WHERE talk_id=? AND from_side=? ORDER BY revision;");
            q.i(talk_id).t(side);
            while (q.next())
            {
                ++count;
                last = PartnerTerms{q.col_i(0), q.col_i(1)};
            }
            return q.ok() ? true : q.fail_into(e);
        }

        bool end_talk(StudioContext& ctx, std::int64_t talk_id, const char* status, const std::string& reason, std::string* e)
        {
            Sql u(ctx.conn(), "UPDATE partner_talk SET status=?,awaiting=NULL,closed_at=?,reason=? WHERE id=? AND status='open';");
            u.t(status).i(ctx.now()).t(reason).i(talk_id);
            return u.exec(e);
        }

        bool between_rivals(const StudioContext& ctx, const Talk& t)
        {
            const std::int64_t player = ctx.state().player_company_id;
            return t.lead != player && t.partner != player;
        }

        bool put_offer(StudioContext& ctx, const Talk& talk, const std::string& from, bool is_final, const PartnerTerms& terms, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            std::int64_t revision = 0;
            {
                Sql q(conn, "SELECT COALESCE(max(revision),0)+1 FROM partner_offer WHERE talk_id=?;");
                q.i(talk.id);
                if (!q.one(revision, e)) return false;
            }
            const std::int64_t today = cal::start_of_day(ctx.now()), expires = today + kPartnerOfferDays * kDay;
            Sql ins(conn, "INSERT INTO partner_offer(talk_id,revision,from_side,is_final,cost_bp,income_bp,created_at,expires_at) VALUES(?,?,?,?,?,?,?,?);");
            ins.i(talk.id).i(revision).t(from).i(is_final ? 1 : 0).i(terms.cost_bp).i(terms.income_bp).i(ctx.now()).i(expires);
            const std::string other = from == "lead" ? "partner" : "lead";
            Sql u(conn, "UPDATE partner_talk SET awaiting=? WHERE id=?;");
            u.t(other).i(talk.id);
            if (!ins.exec(e) || !u.exec(e)) return false;
            if (between_rivals(ctx, talk)) return true; // they settle it at once
            const std::string mark = "{\"revision\":" + num(revision) + "}";
            if (talk.side(other) != ctx.state().player_company_id)
            {
                const std::int64_t days_until = uniform_i64(ctx.rng(), kPartnerReplyLo, kPartnerReplyHi), hour = uniform_i64(ctx.rng(), 9, 17);
                if (!ctx.schedule(today + days_until * kDay + hour * 60, kPriorityPartnerTurn, kEventPartnerTurn, talk.id, mark, e)) return false;
            }
            return ctx.schedule(expires, kPriorityPartnerLapse, kEventPartnerLapse, talk.id, mark, e);
        }

        // ------------------------------------------------------------ the film they talk about

        struct PartnerFilm
        {
            ProjectInfo project;
            CompanyInfo lead;
            std::int64_t whole = 0;     // what a film of this budget costs in the end, in the lead's money
            std::int64_t script = -1;   // the middle of what readers think of it; below 0: not written yet
            std::int64_t hoped_pct = 0; // what it may bring of its costs
        };

        bool load_partner_film(SqliteConnection& conn, std::int64_t project_id, PartnerFilm& out, std::string* e)
        {
            out = {};
            std::optional<std::pair<std::int64_t, std::int64_t>> estimate;
            if (!load_film_project(conn, project_id, out.project, e)) return false;
            if (out.project.id == 0) return true;
            if (!load_company(conn, out.project.company_id, out.lead, e) || !latest_script_estimate(conn, project_id, estimate, e)) return false;
            if (estimate.has_value()) out.script = (estimate->first + estimate->second) / 2;
            BudgetTier tier = BudgetTier::Micro;
            parse_budget_tier(out.project.budget_tier, tier);
            out.whole = out.project.production_budget / 100 * kWholeCostPct;
            // The script and the name of the studio, each worth up to 40 points: an average one of both makes 100.
            const std::int64_t strength = 60 + std::max<std::int64_t>(0, out.script) * 40 / 10'000 + out.lead.reputation * 40 / 10'000;
            out.hoped_pct = std::max<std::int64_t>(1, hoped_income_pct(tier) * strength / 100);
            return true;
        }

        /** The smallest part of the income at which this part of the costs pays for a partner that wants `margin_pct` of its money. */
        std::int64_t income_wanted(const PartnerFilm& f, std::int64_t cost_bp, std::int64_t margin_pct) { return std::max(kPartnerIncomeLoBp, ceil_step((cost_bp * margin_pct + f.hoped_pct - 1) / f.hoped_pct)); }

        /** What the partner has to have free when it signs, in its own money. */
        bool reserve_of(SqliteConnection& conn, const PartnerFilm& f, const CompanyInfo& partner, std::int64_t cost_bp, std::int64_t& out, std::string* e)
        {
            ExchangeQuote rate;
            if (!exchange_quote(conn, f.lead.currency, partner.currency, rate, e)) return false;
            out = std::max<std::int64_t>(1, rate(part_of(f.whole, cost_bp)));
            return true;
        }

        std::int64_t limit_of(const PartnerFilm& f, std::int64_t cost_bp) { return std::max<std::int64_t>(1, part_of(f.project.production_budget, cost_bp) / 100 * kPartnerMostPct); }

        std::int64_t mood_of(const StudioContext& ctx, std::int64_t project, std::int64_t studio)
        {
            // Of its own dice: asking the same studio again about the same film never changes its mind.
            core::random::RandomEngine rng(core::hash::derive_seed32(ctx.state().seed, "t7.partner.mood", static_cast<std::uint64_t>(project * 1'000'003 + studio)));
            return uniform_i64(rng, 8'500, 11'500);
        }

        /** Why these two cannot begin to talk about this film; empty when they can. */
        bool talking_problem(SqliteConnection& conn, const PartnerFilm& f, const CompanyInfo& partner, std::int64_t now, std::string& why, std::string* e)
        {
            why.clear();
            std::int64_t signed_with = 0, open = 0, last_no = 0;
            {
                Sql q(conn, "SELECT (SELECT count(*) FROM coproduction WHERE project_id=?1),(SELECT count(*) FROM partner_talk WHERE project_id=?1 AND status='open'),"
                            "(SELECT COALESCE(max(closed_at),0) FROM partner_talk WHERE project_id=?1 AND partner_id=?2 AND status IN('declined','withdrawn','expired'));");
                q.i(f.project.id).i(partner.id);
                if (!q.next()) return q.fail_into(e);
                signed_with = q.col_i(0);
                open = q.col_i(1);
                last_no = q.col_i(2);
            }
            if (f.project.stage != "development") why = "Partners are found before the green light.";
            else if (f.script < 0) why = "Other studios want to read the script first.";
            else if (signed_with != 0) why = "This film has a partner already.";
            else if (open != 0) why = "You are already talking with a studio about this film.";
            else if (partner.id == f.lead.id) why = "A film needs another studio as its partner.";
            else if (!partner.is_studio || !partner.active) why = "Only an active studio can be a partner.";
            else if (last_no != 0 && last_no + kPartnerRetryDays * kDay > now) why = partner.name + " has just said no. Ask again after " + date_text(last_no + kPartnerRetryDays * kDay) + ".";
            return true;
        }

        // ------------------------------------------------------------ deals

        struct Deal
        {
            std::int64_t id = 0, project = 0, lead = 0, partner = 0, signed_at = 0;
            PartnerTerms terms;
            std::int64_t most = 0;
            std::string lead_currency, partner_currency, status, reason;
            std::optional<std::int64_t> ends_at;
            std::int64_t cursor = 0, costs = 0, income = 0, stars = 0, paid = 0, paid_partner = 0, received = 0, received_partner = 0, owed_lead = 0, owed_partner = 0, payments = 0;
            std::string title, stage, lead_name, partner_name;
            std::int64_t talk = 0;
        };

        bool load_deals(SqliteConnection& conn, const char* where, std::int64_t value, std::vector<Deal>& out, std::string* e)
        {
            out.clear();
            const std::string sql = std::string("SELECT x.id,x.project_id,x.lead_id,x.partner_id,x.signed_at,x.cost_bp,x.income_bp,x.most_minor,x.lead_currency,x.partner_currency,x.status,x.end_reason,x.ends_at,"
                                                "x.entry_cursor,x.costs_minor,x.income_minor,x.stars_minor,x.paid_minor,x.paid_partner_minor,x.received_minor,x.received_partner_minor,x.owed_to_lead_minor,"
                                                "x.owed_to_partner_minor,x.payments,COALESCE(mv.title,p.working_title),p.stage,l.name,o.name,x.talk_id FROM coproduction x JOIN project p ON p.id=x.project_id "
                                                "JOIN company l ON l.id=x.lead_id JOIN company o ON o.id=x.partner_id LEFT JOIN movie mv ON mv.project_id=p.id WHERE x.status<>'ended' AND ") +
                                    where + " ORDER BY x.id;";
            Sql q(conn, sql.c_str());
            q.i(value);
            while (q.next())
            {
                Deal d;
                d.id = q.col_i(0);
                d.project = q.col_i(1);
                d.lead = q.col_i(2);
                d.partner = q.col_i(3);
                d.signed_at = q.col_i(4);
                d.terms = PartnerTerms{q.col_i(5), q.col_i(6)};
                d.most = q.col_i(7);
                d.lead_currency = q.col_t(8);
                d.partner_currency = q.col_t(9);
                d.status = q.col_t(10);
                d.reason = q.col_t(11);
                d.ends_at = q.col_opt(12);
                d.cursor = q.col_i(13);
                d.costs = q.col_i(14);
                d.income = q.col_i(15);
                d.stars = q.col_i(16);
                d.paid = q.col_i(17);
                d.paid_partner = q.col_i(18);
                d.received = q.col_i(19);
                d.received_partner = q.col_i(20);
                d.owed_lead = q.col_i(21);
                d.owed_partner = q.col_i(22);
                d.payments = q.col_i(23);
                d.title = q.col_t(24);
                d.stage = q.col_t(25);
                d.lead_name = q.col_t(26);
                d.partner_name = q.col_t(27);
                d.talk = q.col_i(28);
                out.push_back(std::move(d));
            }
            return q.ok() ? true : q.fail_into(e);
        }

        std::string deal_key(const Deal& d) { return "partners:" + num(d.id); }

        bool save_deal(SqliteConnection& conn, const Deal& d, std::string* e)
        {
            Sql u(conn, "UPDATE coproduction SET status=?,end_reason=?,ends_at=?,entry_cursor=?,costs_minor=?,income_minor=?,stars_minor=?,paid_minor=?,paid_partner_minor=?,received_minor=?,received_partner_minor=?,"
                        "owed_to_lead_minor=?,owed_to_partner_minor=?,payments=? WHERE id=?;");
            u.t(d.status).t(d.reason).opt(d.ends_at).i(d.cursor).i(d.costs).i(d.income).i(d.stars).i(d.paid).i(d.paid_partner).i(d.received).i(d.received_partner).i(d.owed_lead).i(d.owed_partner).i(d.payments).i(d.id);
            return u.exec(e);
        }

        /** What the lead has not needed stays with the partner. */
        bool free_reserve(StudioContext& ctx, const Deal& d, std::string* e)
        {
            std::optional<std::int64_t> commitment;
            if (!pc::find_commitment(ctx.conn(), deal_key(d), commitment, nullptr, e)) return false;
            return !commitment.has_value() || pc::close_commitment(ctx.conn(), *commitment, false, ctx.now(), e);
        }

        bool end_deal(StudioContext& ctx, Deal& d, const std::string& reason, std::string* e)
        {
            d.reason = reason;
            if (!save_deal(ctx.conn(), d, e) || !free_reserve(ctx, d, e)) return false;
            Sql u(ctx.conn(), "UPDATE coproduction SET status='ended',ended_at=? WHERE id=?;");
            u.i(ctx.now()).i(d.id);
            d.status = "ended";
            return u.exec(e);
        }

        /** The bookings of the film in the lead's books since the last time. */
        bool read_books(SqliteConnection& conn, Deal& d, std::string* e)
        {
            Sql q(conn,
                "SELECT je.id,a.code,l.credit_minor-l.debit_minor FROM journal_entry je JOIN journal_line l ON l.entry_id=je.id JOIN account a ON a.id=l.account_id "
                "WHERE je.business_group IN(SELECT 'project:'||?1 UNION ALL SELECT 'release:'||r.id FROM release_run r WHERE r.project_id=?1) AND je.company_id=?2 AND je.id>?3 AND je.state='posted' AND je.currency_code=?4;");
            q.i(d.project).i(d.lead).i(d.cursor).t(d.lead_currency);
            std::int64_t newest = d.cursor;
            while (q.next())
            {
                newest = std::max(newest, q.col_i(0));
                const std::string code = q.col_t(1);
                const std::int64_t credit = q.col_i(2);
                if (code == pc::kAccountFilmShares) d.stars -= credit;
                else if (!code.empty() && code[0] == '5') d.costs -= credit;
                else if (code == pc::kAccountTheatricalRevenue || code == pc::kAccountFxClearing || code == pc::kAccountStreamingRevenue || code == pc::kAccountTelevisionRights || code == pc::kAccountMusicRights ||
                         code == pc::kAccountMerchandiseRights)
                {
                    d.income += credit;
                }
            }
            d.cursor = newest;
            return q.ok() ? true : q.fail_into(e);
        }

        bool post_income(StudioContext& ctx, std::int64_t company, const std::string& currency, const char* account, std::int64_t amount, const std::string& key, const Deal& d, const std::string& memo, std::string* e)
        {
            pc::LedgerPosting p;
            p.company_id = company;
            p.currency_code = currency;
            p.source_key = key;
            p.business_group = deal_key(d);
            p.memo = memo;
            p.at_minute = ctx.now();
            p.lines = {{pc::kAccountCash, amount, 0}, {account, 0, amount}};
            return pc::post_entry(ctx.conn(), p, nullptr, e);
        }

        struct Settled
        {
            std::int64_t to_lead = 0, to_lead_partner = 0;       // costs; below 0: money the lead gave back
            std::int64_t to_partner = 0, to_partner_partner = 0; // income
        };

        /** Pays what each side owes the other, as far as there is money. */
        bool pay_both(StudioContext& ctx, Deal& d, Settled& out, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            out = {};
            if (d.owed_lead == 0 && d.owed_partner == 0) return true;
            ExchangeQuote to_partner, to_lead;
            if (!exchange_quote(conn, d.lead_currency, d.partner_currency, to_partner, e) || !exchange_quote(conn, d.partner_currency, d.lead_currency, to_lead, e)) return false;
            const std::string key = deal_key(d) + ":" + num(d.payments + 1);
            if (d.owed_lead > 0)
            {
                std::optional<std::int64_t> commitment;
                std::int64_t reserved = 0, available = 0;
                if (!pc::find_commitment(conn, deal_key(d), commitment, &reserved, e) || !pc::available_cash(conn, d.partner, d.partner_currency, available, e)) return false;
                if (!commitment.has_value()) reserved = 0;
                const std::int64_t wanted = std::max<std::int64_t>(1, to_partner(d.owed_lead)), has = reserved + std::max<std::int64_t>(0, available), pays = std::min(wanted, has);
                const std::int64_t gets = pays == wanted ? d.owed_lead : std::min(d.owed_lead, to_lead(pays));
                if (pays > 0 && gets > 0)
                {
                    const std::int64_t first = std::min(pays, reserved);
                    const std::string memo = "Our part of the costs: " + d.title;
                    if (first > 0 && !pc::pay_expense(conn, d.partner, d.partner_currency, pc::kAccountPartnerCosts, first, key + ":cost", deal_key(d), memo, ctx.now(), commitment, nullptr, e)) return false;
                    if (pays > first && !pc::pay_expense(conn, d.partner, d.partner_currency, pc::kAccountPartnerCosts, pays - first, key + ":cost_more", deal_key(d), memo, ctx.now(), std::nullopt, nullptr, e)) return false;
                    if (!post_income(ctx, d.lead, d.lead_currency, pc::kAccountPartnersPaid, gets, key + ":paid", d, "Part of the costs from " + d.partner_name + ": " + d.title, e)) return false;
                    out.to_lead = gets;
                    out.to_lead_partner = pays;
                }
            }
            else if (d.owed_lead < 0)
            {
                std::int64_t available = 0;
                if (!pc::available_cash(conn, d.lead, d.lead_currency, available, e)) return false;
                const std::int64_t back = std::min(-d.owed_lead, std::max<std::int64_t>(0, available)), gets = to_partner(back);
                if (back > 0 && gets > 0)
                {
                    if (!pc::pay_expense(conn, d.lead, d.lead_currency, pc::kAccountPartnersPaid, back, key + ":back", deal_key(d), "Not needed, back to " + d.partner_name + ": " + d.title, ctx.now(), std::nullopt, nullptr, e) ||
                        !post_income(ctx, d.partner, d.partner_currency, pc::kAccountPartnerCosts, gets, key + ":returned", d, "Not needed, back from " + d.lead_name + ": " + d.title, e))
                    {
                        return false;
                    }
                    out.to_lead = -back;
                    out.to_lead_partner = -gets;
                }
                else if (gets == 0) d.owed_lead = std::min<std::int64_t>(0, d.owed_lead + back); // less than the smallest coin of the partner
            }
            if (d.owed_partner > 0)
            {
                std::int64_t available = 0;
                if (!pc::available_cash(conn, d.lead, d.lead_currency, available, e)) return false;
                const std::int64_t pays = std::min(d.owed_partner, std::max<std::int64_t>(0, available)), gets = to_partner(pays);
                if (pays > 0 && gets > 0)
                {
                    if (!pc::pay_expense(conn, d.lead, d.lead_currency, pc::kAccountPartnersPart, pays, key + ":part", deal_key(d), "Part of the income for " + d.partner_name + ": " + d.title, ctx.now(), std::nullopt, nullptr, e) ||
                        !post_income(ctx, d.partner, d.partner_currency, pc::kAccountPartnerIncome, gets, key + ":income", d, "Our part of the income: " + d.title, e))
                    {
                        return false;
                    }
                    out.to_partner = pays;
                    out.to_partner_partner = gets;
                }
            }
            d.paid += out.to_lead;
            d.paid_partner += out.to_lead_partner;
            d.owed_lead -= out.to_lead;
            d.received += out.to_partner;
            d.received_partner += out.to_partner_partner;
            d.owed_partner -= out.to_partner;
            if (out.to_lead != 0 || out.to_partner != 0) ++d.payments;
            return true;
        }

        /** Reads the books and pays. `coming_minor`: costs that are certain and not reserved yet. */
        bool settle(StudioContext& ctx, Deal& d, std::int64_t coming_minor, Settled& out, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            if (d.status == "running")
            {
                std::int64_t reserved = 0;
                if (!read_books(conn, d, e)) return false;
                Sql q(conn, "SELECT COALESCE(sum(remaining_minor),0) FROM commitment WHERE project_id=? AND company_id=? AND status='open';");
                q.i(d.project).i(d.lead);
                if (!q.one(reserved, e)) return false;
                d.owed_lead = std::min(d.most, part_of(d.costs + reserved + coming_minor, d.terms.cost_bp)) - d.paid;
                d.owed_partner = std::max<std::int64_t>(0, part_of(d.income - d.stars, d.terms.income_bp) - d.received);
            }
            return pay_both(ctx, d, out, e) && save_deal(conn, d, e);
        }

        bool deal_of(SqliteConnection& conn, std::int64_t project_id, std::optional<Deal>& out, std::string* e)
        {
            std::vector<Deal> all;
            out.reset();
            if (!load_deals(conn, "x.project_id=?1", project_id, all, e)) return false;
            if (!all.empty()) out = std::move(all.front());
            return true;
        }

        /** What a deal came to, for a letter. */
        std::string sums(SqliteConnection& conn, const Deal& d, bool as_partner)
        {
            return as_partner ? "You paid " + money(conn, d.paid_partner, d.partner_currency) + " and got " + money(conn, d.received_partner, d.partner_currency) + "."
                              : d.partner_name + " paid " + money(conn, d.paid, d.lead_currency) + " and got " + money(conn, d.received, d.lead_currency) + ".";
        }
    }

    // =====================================================================
    // Talks
    // =====================================================================

    OpResult op_offer_partnership(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, std::int64_t studio_id, std::int64_t talk_id, const PartnerTerms& terms)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        std::optional<Talk> talk;
        std::string side = "lead";
        bool is_final = false;
        if (talk_id != 0)
        {
            if (!load_talk(conn, talk_id, talk, &e)) return from_error(e);
            if (!talk.has_value()) return OpResult::error("not_found", "Talks not found.");
            if (actor != talk->lead && actor != talk->partner) return OpResult::error("not_owner", "These talks are between other studios.");
            if (talk->status != "open") return OpResult::error("invalid_stage", "These talks have ended.");
            side = actor == talk->lead ? "lead" : "partner";
            if (talk->awaiting != side) return OpResult::error("invalid_stage", "It is the other studio's turn to answer.");
            Offer last;
            std::int64_t mine = 0;
            PartnerTerms before;
            if (!latest_offer(conn, talk->id, last, &e) || !offers_from(conn, talk->id, side, mine, before, &e)) return from_error(e);
            if (last.is_final) return OpResult::error("invalid_stage", "This was their final offer: accept it or decline.");
            if (mine >= kPartnerRounds) return OpResult::error("invalid_stage", "You have made all your offers: accept or decline.");
            if (terms == last.terms) return OpResult::error("invalid_command", "These are the terms they named: accept them.");
            is_final = mine + 1 >= kPartnerRounds || (mine > 0 && terms == before); // to say the same again is a last word
            project_id = talk->project;
            studio_id = talk->partner;
        }
        const OpResult fits = check_terms(terms);
        if (!fits.ok) return fits;
        PartnerFilm f;
        CompanyInfo partner;
        if (!load_partner_film(conn, project_id, f, &e) || !load_company(conn, studio_id, partner, &e)) return from_error(e);
        if (f.project.id == 0) return OpResult::error("not_found", "Project not found.");
        if (!talk.has_value() && f.lead.id != actor) return OpResult::error("not_owner", "This project belongs to another studio.");
        if (partner.id == 0) return OpResult::error("not_found", "Studio not found.");
        if (side == "partner")
        {
            std::int64_t needed = 0, available = 0;
            if (!reserve_of(conn, f, partner, terms.cost_bp, needed, &e) || !pc::available_cash(conn, partner.id, partner.currency, available, &e)) return from_error(e);
            if (needed > available)
            {
                return OpResult::error("insufficient_funds", percent(terms.cost_bp) + " of the costs may be " + money(conn, needed, partner.currency) + ", and the studio has " +
                                                                 money(conn, std::max<std::int64_t>(0, available), partner.currency) + " free.");
            }
        }
        if (!talk.has_value())
        {
            std::string why;
            if (!talking_problem(conn, f, partner, ctx.now(), why, &e)) return from_error(e);
            if (!why.empty()) return OpResult::error("invalid_stage", why);
            Talk t{0, project_id, actor, studio_id, mood_of(ctx, project_id, actor == ctx.state().player_company_id ? studio_id : actor), "open", "lead", f.project.title};
            Sql ins(conn, "INSERT INTO partner_talk(project_id,lead_id,partner_id,opened_at,mood_bp,status,awaiting) VALUES(?,?,?,?,?,'open','lead');");
            ins.i(t.project).i(t.lead).i(t.partner).i(ctx.now()).i(t.mood);
            if (!ins.exec(&e)) return from_error(e);
            t.id = pc::last_insert_id(conn);
            talk = t;
        }
        if (!put_offer(ctx, *talk, side, is_final, terms, &e)) return from_error(e);
        const std::string until = " The offer stands until " + date_text(cal::start_of_day(ctx.now()) + kPartnerOfferDays * kDay) + ".";
        const bool to_partner = side == "lead";
        std::string body = to_partner ? f.lead.name + " makes " + quoted(f.project.title) + " and looks for a partner: " + terms_text(terms) + "." :
                                        partner.name + " would pay " + terms_text(terms) + " of " + quoted(f.project.title) + ".";
        if (!ctx.notify_player(to_partner ? talk->partner : talk->lead, "partner.offer", to_partner ? f.lead.name + " offers you a part of " + quoted(f.project.title) : partner.name + " names other terms",
                               body + (is_final ? " This is a final offer." : "") + until, letter(project_id, talk->id), &e))
        {
            return from_error(e);
        }
        return OpResult::success(talk->id, "{\"talk_id\":" + num(talk->id) + "}");
    }

    OpResult op_accept_partnership(StudioContext& ctx, std::int64_t actor, std::int64_t talk_id)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        std::optional<Talk> talk;
        if (!load_talk(conn, talk_id, talk, &e)) return from_error(e);
        if (!talk.has_value()) return OpResult::error("not_found", "Talks not found.");
        if (actor != talk->lead && actor != talk->partner) return OpResult::error("not_owner", "These talks are between other studios.");
        if (talk->status != "open") return OpResult::error("invalid_stage", "These talks have ended.");
        if (talk->side(talk->awaiting) != actor) return OpResult::error("invalid_stage", "It is the other studio's turn to answer.");
        Offer o;
        PartnerFilm f;
        CompanyInfo partner;
        std::int64_t reserve = 0, available = 0;
        if (!latest_offer(conn, talk->id, o, &e) || !load_partner_film(conn, talk->project, f, &e) || !load_company(conn, talk->partner, partner, &e)) return from_error(e);
        if (f.project.stage != "development") return OpResult::error("invalid_stage", "This film is no longer looking for a partner.");
        if (!reserve_of(conn, f, partner, o.terms.cost_bp, reserve, &e) || !pc::available_cash(conn, partner.id, partner.currency, available, &e)) return from_error(e);
        if (reserve > available)
        {
            return OpResult::error("insufficient_funds", actor == partner.id ? "Your part of the costs may be " + money(conn, reserve, partner.currency) + ", and the studio has " +
                                                                                   money(conn, std::max<std::int64_t>(0, available), partner.currency) + " free."
                                                                             : partner.name + " no longer has the money for it.");
        }
        const std::int64_t now = ctx.now(), most = limit_of(f, o.terms.cost_bp);
        Sql u(conn, "UPDATE partner_talk SET status='signed',awaiting=NULL,closed_at=? WHERE id=?;");
        u.i(now).i(talk->id);
        Sql ins(conn, "INSERT INTO coproduction(talk_id,project_id,lead_id,partner_id,signed_at,cost_bp,income_bp,most_minor,lead_currency,partner_currency,status,rule_version_id) VALUES(?,?,?,?,?,?,?,?,?,?,'signed',?);");
        ins.i(talk->id).i(talk->project).i(talk->lead).i(talk->partner).i(now).i(o.terms.cost_bp).i(o.terms.income_bp).i(most).t(f.lead.currency).t(partner.currency).i(kRuleCoproductions);
        if (!u.exec(&e) || !ins.exec(&e)) return from_error(e);
        const std::int64_t id = pc::last_insert_id(conn);
        // Its project stays empty: money set aside for a film counts as a cost of the studio that makes it.
        std::int64_t commitment = 0;
        if (!pc::create_commitment(conn, partner.id, std::nullopt, "partners:" + num(id), partner.currency, reserve, now, commitment, &e)) return from_error(e);
        const bool by_partner = actor == talk->partner;
        const std::string what = by_partner ? partner.name + " is your partner for " + quoted(f.project.title) + ": " + terms_text(o.terms) + ". It pays its part of what was spent so far and of the budget when the film gets its green light, and never more than " +
                                                  money(conn, most, f.lead.currency) + "."
                                            : f.lead.name + " accepts: you pay " + terms_text(o.terms) + " of " + quoted(f.project.title) + ". " + money(conn, reserve, partner.currency) + " is set aside until its green light.";
        if (!ctx.notify_player(by_partner ? talk->lead : talk->partner, "partner.signed", (by_partner ? partner.name : f.lead.name) + " signs for " + quoted(f.project.title), what, letter(talk->project, talk->id), &e)) return from_error(e);
        return OpResult::success(id, "{\"partnership_id\":" + num(id) + ",\"set_aside_minor\":" + num(by_partner ? reserve : 0) + "}");
    }

    OpResult op_decline_partnership(StudioContext& ctx, std::int64_t actor, std::int64_t talk_id)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        std::optional<Talk> talk;
        CompanyInfo who;
        if (!load_talk(conn, talk_id, talk, &e)) return from_error(e);
        if (!talk.has_value()) return OpResult::error("not_found", "Talks not found.");
        if (actor != talk->lead && actor != talk->partner) return OpResult::error("not_owner", "These talks are between other studios.");
        if (talk->status != "open") return OpResult::error("invalid_stage", "These talks have ended.");
        const bool my_turn = talk->side(talk->awaiting) == actor;
        if (!load_company(conn, actor, who, &e) || !end_talk(ctx, talk->id, my_turn ? "declined" : "withdrawn", "", &e)) return from_error(e);
        const bool lead_ends = actor == talk->lead;
        if (!ctx.notify_player(lead_ends ? talk->partner : talk->lead, "partner.declined", who.name + (lead_ends ? " makes " + quoted(talk->title) + " without you" : " will not be a partner of " + quoted(talk->title)),
                               lead_ends ? "The talks about a part of the film are over." : "You can ask another studio, or this one again after " + date_text(ctx.now() + kPartnerRetryDays * kDay) + ".",
                               letter(talk->project, talk->id), &e))
        {
            return from_error(e);
        }
        return OpResult::success(talk->id);
    }

    // =====================================================================
    // The life of a deal
    // =====================================================================

    bool partners_block_greenlight(SqliteConnection& conn, std::int64_t project_id, std::string& reason, std::string* e)
    {
        reason.clear();
        Sql q(conn, "SELECT c.name FROM partner_talk t JOIN company c ON c.id=t.partner_id WHERE t.project_id=? AND t.status='open';");
        q.i(project_id);
        if (q.next()) reason = "You are still talking with " + q.col_t(0) + " about a part of this film. Wait for the answer, or end the talks.";
        return q.ok() ? true : q.fail_into(e);
    }

    bool partners_greenlit(StudioContext& ctx, const ProjectInfo& p, std::string* e)
    {
        std::optional<Deal> d;
        if (!deal_of(ctx.conn(), p.id, d, e)) return false;
        if (!d.has_value() || d->status != "signed") return true;
        Sql u(ctx.conn(), "UPDATE coproduction SET status='running',started_at=? WHERE id=?;");
        u.i(ctx.now()).i(d->id);
        d->status = "running";
        Settled paid;
        if (!u.exec(e) || !settle(ctx, *d, p.production_budget, paid, e)) return false;
        return ctx.notify_player(d->partner, "partner.begins", quoted(d->title) + " gets its green light",
                                 d->lead_name + " begins with the film. Your part of what was spent so far and of the budget was " + money(ctx.conn(), paid.to_lead_partner, d->partner_currency) + ".", letter(d->project, d->talk), e) &&
               ctx.notify_player(d->lead, "partner.paid", d->partner_name + " pays its part of " + quoted(d->title),
                                 money(ctx.conn(), paid.to_lead, d->lead_currency) + ": " + percent(d->terms.cost_bp) + " of what was spent so far and of the budget. From now on you settle once a month.", letter(d->project, d->talk), e);
    }

    bool partners_cancelled(StudioContext& ctx, std::int64_t project_id, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        std::int64_t open = 0;
        {
            Sql q(conn, "SELECT id FROM partner_talk WHERE project_id=? AND status='open';");
            q.i(project_id);
            if (q.next()) open = q.col_i(0);
            if (!q.ok()) return q.fail_into(e);
        }
        if (open != 0)
        {
            std::optional<Talk> talk;
            if (!load_talk(conn, open, talk, e) || !end_talk(ctx, open, "withdrawn", "The film was cancelled.", e) ||
                !ctx.notify_player(talk->partner, "partner.declined", quoted(talk->title) + " will not be made", "The studio has given the film up, so the talks about a part of it are over.", letter(project_id, open), e))
            {
                return false;
            }
        }
        std::optional<Deal> d;
        if (!deal_of(conn, project_id, d, e)) return false;
        if (!d.has_value()) return true;
        const bool began = d->status == "running";
        if (began)
        {
            Settled last;
            if (!settle(ctx, *d, 0, last, e)) return false;
        }
        const bool even = d->owed_lead == 0 && d->owed_partner == 0;
        if (began && !even)
        {
            d->status = "ending";
            d->reason = "cancelled";
            if (!save_deal(conn, *d, e) || !free_reserve(ctx, *d, e)) return false;
        }
        else if (!end_deal(ctx, *d, "cancelled", e)) return false;
        return ctx.notify_player(d->partner, "partner.ended", d->lead_name + " gives up " + quoted(d->title),
                                 began ? "The film will not be finished. What was not spent came back; your part of the rest is lost. " + sums(conn, *d, true) : "The money you had set aside for it is free again.", letter(project_id, d->talk), e) &&
               (!began || ctx.notify_player(d->lead, "partner.ended", "Settled with " + d->partner_name + ": " + quoted(d->title), "Your partner lost its part of what the film had cost, and got back the rest.", letter(project_id, d->talk), e));
    }

    bool partners_settle_month(StudioContext& ctx, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        std::vector<Deal> deals;
        if (!load_deals(conn, "?1=0", 0, deals, e)) return false;
        for (Deal& d : deals)
        {
            if (d.status == "signed")
            {
                if (cal::add_months(d.signed_at, kPartnerMonthsToBegin) > ctx.now()) continue;
                if (!end_deal(ctx, d, "not_made", e)) return false;
                const std::string waited = "The film did not get its green light within a year, so the deal is over.";
                if (!ctx.notify_player(d.lead, "partner.ended", d.partner_name + " no longer waits for " + quoted(d.title), waited, letter(d.project, d.talk), e) ||
                    !ctx.notify_player(d.partner, "partner.ended", "No part of " + quoted(d.title), waited + " The money you had set aside is free again.", letter(d.project, d.talk), e))
                {
                    return false;
                }
                continue;
            }
            std::int64_t opened = 0;
            bool over = false;
            if (d.status == "running")
            {
                Sql q(conn, "SELECT release_at,status='completed' FROM release_run WHERE project_id=? AND kind='original' AND status IN('playing','completed') ORDER BY id LIMIT 1;");
                q.i(d.project);
                if (q.next())
                {
                    opened = q.col_i(0);
                    over = q.col_i(1) != 0;
                }
                if (!q.ok()) return q.fail_into(e);
            }
            if (opened != 0 && !d.ends_at.has_value()) d.ends_at = cal::add_months(cal::start_of_day(opened), 12 * kPartnerYears);
            const bool first = d.received == 0;
            Settled paid;
            if (!settle(ctx, d, 0, paid, e) || (over && !free_reserve(ctx, d, e))) return false; // the film is made and was shown: nothing large can follow
            if (first && paid.to_partner_partner > 0 &&
                !ctx.notify_player(d.partner, "partner.income", quoted(d.title) + " brings its first money",
                                   d.lead_name + " sent you " + money(conn, paid.to_partner_partner, d.partner_currency) + ", " + percent(d.terms.income_bp) + " of what the film has earned. More comes every month.", letter(d.project, d.talk), e))
            {
                return false;
            }
            if (d.status == "running" && d.ends_at.has_value() && *d.ends_at <= ctx.now())
            {
                d.status = "ending";
                d.reason = "time";
                if (!save_deal(conn, d, e)) return false;
            }
            if (d.status != "ending" || d.owed_lead != 0 || d.owed_partner != 0) continue;
            const std::string why = d.reason;
            if (!end_deal(ctx, d, why, e)) return false;
            if (why != "time") continue;
            const std::string years = "Ten years after its opening the deal is over. Whatever the film still earns goes to " + d.lead_name + " alone. ";
            if (!ctx.notify_player(d.lead, "partner.ended", "The deal with " + d.partner_name + " is over: " + quoted(d.title), years + sums(conn, d, false), letter(d.project, d.talk), e) ||
                !ctx.notify_player(d.partner, "partner.ended", "Your part of " + quoted(d.title) + " is over", years + sums(conn, d, true), letter(d.project, d.talk), e))
            {
                return false;
            }
        }
        return true;
    }

    bool partners_studio_closes(StudioContext& ctx, std::int64_t company_id, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        std::vector<std::int64_t> talks;
        {
            Sql q(conn, "SELECT id FROM partner_talk WHERE status='open' AND ?1 IN(lead_id,partner_id) ORDER BY id;");
            q.i(company_id);
            while (q.next()) talks.push_back(q.col_i(0));
            if (!q.ok()) return q.fail_into(e);
        }
        for (const std::int64_t id : talks)
        {
            const OpResult r = op_decline_partnership(ctx, company_id, id);
            if (!r.ok) return fail(e, r.message);
        }
        std::vector<Deal> deals;
        if (!load_deals(conn, "?1 IN(x.lead_id,x.partner_id)", company_id, deals, e)) return false;
        for (Deal& d : deals)
        {
            Settled last;
            const bool is_lead = d.lead == company_id;
            if (d.status != "signed" && !settle(ctx, d, 0, last, e)) return false;
            if (!end_deal(ctx, d, is_lead ? "lead_closed" : "partner_closed", e)) return false;
            const std::string& who = is_lead ? d.lead_name : d.partner_name;
            if (!ctx.notify_player(is_lead ? d.partner : d.lead, "partner.ended", who + " has closed: " + quoted(d.title),
                                   (is_lead ? "Nobody pays you a part of the film any more. " : "The whole film is yours again. ") + sums(conn, d, is_lead), letter(d.project, d.talk), e))
            {
                return false;
            }
        }
        return true;
    }

    bool partner_judged(SqliteConnection& conn, std::int64_t project_id, std::int64_t run_id, std::int64_t lead_delta, std::int64_t today, PartnerVerdict& out, std::string* e)
    {
        out = PartnerVerdict{};
        {
            Sql q(conn, "SELECT c.id,c.reputation FROM coproduction x JOIN company c ON c.id=x.partner_id WHERE x.project_id=? AND x.started_at IS NOT NULL AND x.status<>'ended' AND c.status='active';");
            q.i(project_id);
            if (!q.next()) return q.ok() ? true : q.fail_into(e);
            out.company_id = q.col_i(0);
            out.before = q.col_i(1);
        }
        out.after = clampv(out.before + lead_delta * kPartnerNamePct / 100, std::min(out.before, kReputationFloor), 10'000);
        Sql u(conn, "UPDATE company SET reputation=? WHERE id=?;");
        u.i(out.after).i(out.company_id);
        Sql h(conn, "INSERT INTO reputation_history(company_id,at_minute,before_rating,after_rating,reason,run_id,rule_version_id) VALUES(?,?,?,?,'release_verdict',?,?);");
        h.i(out.company_id).i(today).i(out.before).i(out.after).i(run_id).i(kRuleCoproductions);
        return u.exec(e) && h.exec(e);
    }

    bool partner_home(SqliteConnection& conn, std::int64_t project_id, std::int64_t& out, std::string* e)
    {
        out = 0;
        Sql q(conn, "SELECT c.home_market_id FROM coproduction x JOIN company c ON c.id=x.partner_id WHERE x.project_id=? AND x.started_at IS NOT NULL;");
        q.i(project_id);
        if (q.next()) out = q.col_i(0);
        return q.ok() ? true : q.fail_into(e);
    }

    // =====================================================================
    // Rivals
    // =====================================================================

    namespace
    {
        /** One answer of a rival. False in `went_on` when the talks are over. */
        bool answer(StudioContext& ctx, const Talk& talk, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t me = talk.side(talk.awaiting);
            Offer o;
            PartnerFilm f;
            CompanyInfo partner;
            std::int64_t mine = 0;
            PartnerTerms before;
            if (!latest_offer(conn, talk.id, o, e) || !load_partner_film(conn, talk.project, f, e) || !load_company(conn, talk.partner, partner, e) || !offers_from(conn, talk.id, talk.awaiting, mine, before, e)) return false;
            StudioArgs a;
            a.negotiation_id = talk.id;
            const auto act = [&](StudioAction action) {
                const OpResult r = apply_studio_action(ctx, me, action, a);
                if (r.ok) return true;
                return r.code == "failed" ? fail(e, r.message) : end_talk(ctx, talk.id, "withdrawn", r.message, e);
            };
            const auto name_terms = [&](const PartnerTerms& t) {
                if (o.is_final || mine >= kPartnerRounds) return act(StudioAction::DeclinePartnership);
                a.cost_bp = t.cost_bp;
                a.share_bp = t.income_bp;
                return act(StudioAction::OfferPartnership);
            };
            if (f.project.stage != "development") return act(StudioAction::DeclinePartnership);
            if (talk.awaiting == "lead")
            {
                // The lead gives a little more of the income than of the costs to a studio it likes.
                const std::int64_t most = std::min(income_limit(o.terms.cost_bp), std::max(kPartnerIncomeLoBp, floor_step(o.terms.cost_bp * (talk.mood + 1'500) / 10'000)));
                return o.terms.income_bp <= most ? act(StudioAction::AcceptPartnership) : name_terms(PartnerTerms{o.terms.cost_bp, most});
            }
            bool closing = false;
            std::int64_t running = 0, available = 0, whole = 0;
            if (!studio_is_closing(conn, me, closing, e) || !pc::available_cash(conn, me, partner.currency, available, e) || !reserve_of(conn, f, partner, 10'000, whole, e)) return false;
            {
                Sql q(conn, "SELECT count(*) FROM coproduction WHERE partner_id=? AND status IN('signed','running') AND ends_at IS NULL;");
                q.i(me);
                if (!q.one(running, e)) return false;
            }
            if (closing || !partner.active || running >= kPartnerFilmsMost) return act(StudioAction::DeclinePartnership);
            const std::int64_t purse = std::max<std::int64_t>(0, available) / 100 * kPartnerCashPct;
            const std::int64_t can_pay = purse >= whole / 100 * 50 ? kPartnerCostHiBp : floor_step(scaled(purse, 10'000, whole));
            const std::int64_t margin = kPartnerMarginPct * 10'000 / talk.mood;
            if (o.terms.cost_bp <= can_pay && o.terms.income_bp >= income_wanted(f, o.terms.cost_bp, margin)) return act(StudioAction::AcceptPartnership);
            std::int64_t cost = std::min(o.terms.cost_bp, can_pay);
            while (cost >= kPartnerCostLoBp && income_wanted(f, cost, margin) > income_limit(cost)) cost -= kPartnerStepBp;
            if (cost < kPartnerCostLoBp) return act(StudioAction::DeclinePartnership); // too much money for it, or too little hope
            const std::int64_t wanted = std::max(income_wanted(f, cost, margin), cost - kPartnerApartBp);
            return name_terms(PartnerTerms{cost, mine == 0 ? std::min(income_limit(cost), wanted + kPartnerStepBp) : wanted});
        }

        bool handle_partner_turn(EventContext& ectx, std::string* e)
        {
            StudioContext ctx = StudioContext::for_event(ectx);
            std::optional<Talk> talk;
            Offer o;
            if (!load_talk(ctx.conn(), ectx.event().subject_id.value_or(0), talk, e)) return false;
            if (!talk.has_value() || talk->status != "open") return true;
            if (!latest_offer(ctx.conn(), talk->id, o, e)) return false;
            if (payload_revision(ectx.event().payload_json) != o.revision || talk->side(talk->awaiting) == ctx.state().player_company_id) return true;
            return answer(ctx, *talk, e);
        }

        bool handle_partner_lapse(EventContext& ectx, std::string* e)
        {
            StudioContext ctx = StudioContext::for_event(ectx);
            std::optional<Talk> talk;
            Offer o;
            if (!load_talk(ctx.conn(), ectx.event().subject_id.value_or(0), talk, e)) return false;
            if (!talk.has_value() || talk->status != "open") return true;
            if (!latest_offer(ctx.conn(), talk->id, o, e)) return false;
            if (payload_revision(ectx.event().payload_json) != o.revision) return true;
            if (!end_talk(ctx, talk->id, "expired", "The offer was not answered in time.", e)) return false;
            return between_rivals(ctx, *talk) || ctx.notify_player(ctx.state().player_company_id, "partner.lapsed", "Talks about " + quoted(talk->title) + " ended", "The last offer was not answered in time.", letter(talk->project, talk->id), e);
        }
    }

    bool npc_find_partner(StudioContext& ctx, const CompanyInfo& lead, const ProjectInfo& p, bool& waits, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        waits = false;
        {
            std::int64_t talks = 0, open = 0;
            Sql q(conn, "SELECT count(*),COALESCE(sum(status='open'),0) FROM partner_talk WHERE project_id=?;");
            q.i(p.id);
            if (q.next())
            {
                talks = q.col_i(0);
                open = q.col_i(1);
            }
            if (!q.ok()) return q.fail_into(e);
            waits = open != 0;
            if (talks != 0) return true; // once for each film
        }
        BudgetTier tier = BudgetTier::Micro;
        parse_budget_tier(p.budget_tier, tier);
        if (tier_index(tier) < tier_index(BudgetTier::Mid) || p.draft_due) return true;
        PartnerFilm f;
        std::int64_t available = 0;
        if (!load_partner_film(conn, p.id, f, e) || !pc::available_cash(conn, lead.id, lead.currency, available, e)) return false;
        if (f.script < 0) return true;
        // Dice of the film itself, so that they fall the same in every month.
        core::random::RandomEngine rng(core::hash::derive_seed32(ctx.state().seed, "t7.partner.seek", static_cast<std::uint64_t>(p.id)));
        const std::int64_t roll = uniform_i64(rng, 0, 99);
        const bool poor = f.whole / 100 * 100 > std::max<std::int64_t>(0, available) / 100 * kSeeksPoorPct;
        if (roll >= (poor ? kSeeksPartnerPoorPct : kSeeksPartnerPct)) return true;
        const std::int64_t steps = uniform_i64(rng, 0, 3);
        const PartnerTerms terms{(poor ? 3'000 : 2'000) + steps * kPartnerStepBp, (poor ? 3'000 : 2'000) + steps * kPartnerStepBp};

        std::vector<CompanyInfo> studios;
        {
            Sql q(conn,
                "SELECT c.id,c.name,c.operating_currency,c.home_market_id,c.reputation,c.is_player FROM company c JOIN company_role r ON r.company_id=c.id AND r.role='studio' WHERE c.status='active' AND c.id<>?1 "
                "AND NOT EXISTS(SELECT 1 FROM studio_finance s WHERE s.company_id=c.id AND s.closing_since IS NOT NULL) "
                "AND (c.is_player=1 OR (SELECT count(*) FROM coproduction x WHERE x.partner_id=c.id AND x.status IN('signed','running') AND x.ends_at IS NULL)<?2) ORDER BY c.id;");
            q.i(lead.id).i(kPartnerFilmsMost);
            while (q.next())
            {
                CompanyInfo c;
                c.id = q.col_i(0);
                c.name = q.col_t(1);
                c.currency = q.col_t(2);
                c.home_market_id = q.col_i(3);
                c.reputation = q.col_i(4);
                c.is_player = q.col_i(5) != 0;
                c.active = c.is_studio = true;
                studios.push_back(std::move(c));
            }
            if (!q.ok()) return q.fail_into(e);
        }
        const std::int64_t player_roll = uniform_i64(rng, 0, 99);
        std::int64_t best = 0, best_score = -1;
        for (const CompanyInfo& c : studios)
        {
            const std::int64_t liking = uniform_i64(rng, 0, 4'000);
            std::int64_t needed = 0, has = 0;
            if (!reserve_of(conn, f, c, terms.cost_bp, needed, e) || !pc::available_cash(conn, c.id, c.currency, has, e)) return false;
            if (c.is_player)
            {
                if (player_roll >= kAsksPlayerPct || needed > has) continue;
                std::int64_t lately = 0;
                Sql q(conn, "SELECT count(*) FROM partner_talk WHERE partner_id=? AND (status='open' OR opened_at>?);");
                q.i(c.id).i(ctx.now() - kAsksPlayerDays * kDay);
                if (!q.one(lately, e)) return false;
                if (lately != 0) continue;
                best = c.id;
                break;
            }
            if (needed > std::max<std::int64_t>(0, has) / 100 * kPartnerCashPct) continue;
            // Known studios first, and rather one from another country: it brings an audience of its own.
            const std::int64_t score = liking + c.reputation + (c.home_market_id != lead.home_market_id ? 500 : 0);
            if (score > best_score)
            {
                best = c.id;
                best_score = score;
            }
        }
        if (best == 0) return true;
        StudioArgs a;
        a.project_id = p.id;
        a.studio_id = best;
        a.cost_bp = terms.cost_bp;
        a.share_bp = terms.income_bp;
        const OpResult r = apply_studio_action(ctx, lead.id, StudioAction::OfferPartnership, a);
        if (!r.ok) return r.code == "failed" ? fail(e, r.message) : true;
        if (best == ctx.state().player_company_id)
        {
            waits = true;
            return true;
        }
        for (std::int64_t turn = 0; turn < 2 * kPartnerRounds + 1; ++turn)
        {
            std::optional<Talk> talk;
            if (!load_talk(conn, r.entity_id, talk, e)) return false;
            if (!talk.has_value() || talk->status != "open") return true;
            if (!answer(ctx, *talk, e)) return false;
        }
        return end_talk(ctx, r.entity_id, "expired", "No agreement.", e);
    }

    // =====================================================================
    // For the pages
    // =====================================================================

    bool partner_quote(SqliteConnection& conn, std::int64_t player, std::int64_t project_id, std::int64_t studio_id, const PartnerTerms& terms, std::int64_t now, PartnerQuote& out, std::string* e)
    {
        out = PartnerQuote{};
        PartnerFilm f;
        CompanyInfo partner;
        if (!load_partner_film(conn, project_id, f, e) || !load_company(conn, studio_id, partner, e)) return false;
        // Only the two at the table: the budget and the script of a film are nobody else's business.
        std::int64_t asked = 0;
        {
            Sql q(conn, "SELECT count(*) FROM partner_talk WHERE project_id=? AND partner_id=?;");
            q.i(project_id).i(player);
            if (!q.one(asked, e)) return false;
        }
        const bool is_lead = f.lead.id == player;
        if (f.project.id == 0 || partner.id == 0 || (!is_lead && (studio_id != player || asked == 0))) return fail(e, "This film belongs to another studio.");
        const CompanyInfo& me = is_lead ? f.lead : partner;
        ExchangeQuote rate;
        std::int64_t reserve = 0;
        if (!exchange_quote(conn, f.lead.currency, me.currency, rate, e) || !reserve_of(conn, f, partner, terms.cost_bp, reserve, e) || !pc::available_cash(conn, me.id, me.currency, out.available_minor, e)) return false;
        out.project_id = project_id;
        out.title = f.project.title;
        out.side = is_lead ? "lead" : "partner";
        out.currency = me.currency;
        out.budget_minor = rate(f.project.production_budget);
        out.expected_costs_minor = rate(f.whole);
        out.partner_pays_minor = rate(part_of(f.whole, terms.cost_bp));
        out.most_minor = rate(limit_of(f, terms.cost_bp));
        out.set_aside_minor = is_lead ? 0 : reserve;
        if (terms.income_bp > 0) out.earns_back_minor = scaled(out.expected_costs_minor, terms.cost_bp, terms.income_bp);
        const OpResult fits = check_terms(terms);
        if (!fits.ok) out.problem = fits.message;
        else if (is_lead)
        {
            std::int64_t open_here = 0;
            Sql q(conn, "SELECT count(*) FROM partner_talk WHERE project_id=? AND partner_id=? AND status='open';");
            q.i(project_id).i(studio_id);
            if (!q.one(open_here, e) || (open_here == 0 && !talking_problem(conn, f, partner, now, out.problem, e))) return false;
        }
        else if (reserve > out.available_minor) out.problem = "Your studio does not have " + money(conn, reserve, me.currency) + " free.";
        // From the same public facts the other studio looks at; what it has in the bank and in mind stays its own.
        const std::int64_t wants = income_wanted(f, terms.cost_bp, kPartnerMarginPct);
        out.feeling = terms.income_bp >= wants + kPartnerStepBp ? "likely" : (terms.income_bp >= wants - kPartnerStepBp ? "unsure" : "unlikely");
        return true;
    }

    // =====================================================================
    // Setup
    // =====================================================================

    void register_coproduction_handlers(CareerCalendar& calendar)
    {
        calendar.register_handler(kEventPartnerTurn, &handle_partner_turn);
        calendar.register_handler(kEventPartnerLapse, &handle_partner_lapse);
    }

    bool ensure_coproductions(SqliteConnection& conn, std::string* error_message)
    {
        const std::string config = "{\"cost_bp\":[" + num(kPartnerCostLoBp) + "," + num(kPartnerCostHiBp) + "],\"income_bp\":[" + num(kPartnerIncomeLoBp) + "," + num(kPartnerIncomeHiBp) + "],\"apart_bp\":" + num(kPartnerApartBp) +
                                   ",\"step_bp\":" + num(kPartnerStepBp) + ",\"most_pct_of_budget\":" + num(kPartnerMostPct) + ",\"talks\":{\"rounds\":" + num(kPartnerRounds) + ",\"offer_days\":" + num(kPartnerOfferDays) +
                                   ",\"retry_days\":" + num(kPartnerRetryDays) + "},\"months_to_begin\":" + num(kPartnerMonthsToBegin) + ",\"years\":" + num(kPartnerYears) + ",\"home_bp\":" + num(kPartnerHomeBp) +
                                   ",\"reputation_pct\":" + num(kPartnerNamePct) + ",\"settles\":\"monthly, never with money a studio does not have\",\"lead_keeps\":\"prizes, characters, series, rights\",\"rivals\":{\"margin_pct\":" +
                                   num(kPartnerMarginPct) + ",\"cash_pct\":" + num(kPartnerCashPct) + ",\"films\":" + num(kPartnerFilmsMost) + ",\"seek_pct\":[" + num(kSeeksPartnerPct) + "," + num(kSeeksPartnerPoorPct) + "," +
                                   num(kSeeksPoorPct) + "],\"ask_player\":[" + num(kAsksPlayerPct) + "," + num(kAsksPlayerDays) + "]}}";
        Sql ins(conn, "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
        ins.i(kRuleCoproductions).t("coproductions").t(kCoproductionVersion).t("provisional").t(core::hash::to_hex64(core::hash::fnv1a64(config))).t(config);
        return ins.exec(error_message);
    }
}
