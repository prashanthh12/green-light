#include "film_shares.h"

#include "film_facts.h"
#include "rereleases.h"
#include "talent_earnings.h"
#include "world_data_pack.h"

#include "../../core/hash/fnv1a.h"
#include "../../core/math/wide_arithmetic.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"

#include <algorithm>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace rights_detail;
    using namespace studio_detail;

    namespace
    {
        /** Percent of an amount, never past what fits. */
        std::int64_t part_of(std::int64_t amount, std::int64_t bp)
        {
            std::int64_t out = 0;
            return amount > 0 && core::math::mul_div_floor(amount, bp, 10'000, out) ? out : 0;
        }

        /** "1.5%" */
        std::string percent_text(std::int64_t bp) { return num(bp / 100) + (bp % 100 != 0 ? "." + num(bp % 100 / 10) : std::string()) + "%"; }
    }

    bool parse_share_from(const std::string& code, ShareFrom& out) noexcept
    {
        if (code == "first_day") out = ShareFrom::FirstDay;
        else if (code.empty() || code == "costs") out = ShareFrom::Costs;
        else return false;
        return true;
    }

    std::int64_t share_worth(BudgetTier tier, std::int64_t production_budget, std::int64_t share_bp, ShareFrom from) noexcept
    {
        const std::int64_t hoped = production_budget / 100 * kWholeCostPct / 100 * (from == ShareFrom::FirstDay ? hoped_income_pct(tier) : hoped_above_costs_pct(tier));
        return hoped / 10'000 * share_bp;
    }

    std::string share_text(std::int64_t share_bp, ShareFrom from)
    {
        return percent_text(share_bp) + (from == ShareFrom::FirstDay ? " of what the film earns in cinemas from the first day" : " of what the film earns in cinemas above its costs");
    }

    std::string terms_text(SqliteConnection& conn, const ShareTerms& terms, const std::string& currency)
    {
        const std::string fee = money(conn, terms.fee_minor, currency);
        return terms.share_bp == 0 ? fee : fee + " and " + share_text(terms.share_bp, terms.from);
    }

    // =====================================================================
    // Who can have a share
    // =====================================================================

    bool shares_for_role(const std::string& role_kind) noexcept { return role_kind == "director" || role_kind == "lead_actor"; }

    bool follows_a_film(SqliteConnection& conn, std::int64_t project_id, bool& out, std::string* e)
    {
        Sql q(conn, "SELECT 1 FROM franchise_film WHERE project_id=? AND relation<>'original';");
        q.i(project_id);
        out = q.next();
        return q.ok() ? true : q.fail_into(e);
    }

    bool was_in_series(SqliteConnection& conn, std::int64_t project_id, std::int64_t person_id, bool& out, std::string* e)
    {
        Sql q(conn,
            "SELECT 1 FROM franchise_film x JOIN franchise_film o ON o.franchise_id=x.franchise_id AND o.id<>x.id JOIN movie mv ON mv.project_id=o.project_id "
            "JOIN movie_credit mc ON mc.movie_id=mv.id AND mc.role_kind IN('director','lead_actor') WHERE x.project_id=? AND mc.person_id=? LIMIT 1;");
        q.i(project_id).i(person_id);
        out = q.next();
        return q.ok() ? true : q.fail_into(e);
    }

    bool share_fame(SqliteConnection& conn, std::int64_t person_id, std::int64_t company_id, std::int64_t& out, std::string* e)
    {
        std::int64_t studio_home = 0, own_home = 0, there = 0;
        {
            Sql q(conn, "SELECT (SELECT home_market_id FROM company WHERE id=?),(SELECT home_market_id FROM person WHERE id=?);");
            q.i(company_id).i(person_id);
            if (q.next())
            {
                studio_home = q.col_i(0);
                own_home = q.col_i(1);
            }
            if (!q.ok()) return q.fail_into(e);
        }
        if (!person_popularity(conn, person_id, studio_home, out) || (own_home != studio_home && !person_popularity(conn, person_id, own_home, there))) return fail(e, conn.last_error());
        out = std::max(out, there);
        return true;
    }

    bool share_room(SqliteConnection& conn, std::int64_t project_id, std::int64_t but_offer_id, std::int64_t& out_bp, std::string* e)
    {
        Sql q(conn,
            "SELECT (SELECT COALESCE(sum(s.share_bp),0) FROM film_share s JOIN talent_contract k ON k.id=s.contract_id WHERE s.project_id=?1 AND k.status<>'terminated')+"
            // Somebody who has named their own terms may be given those.
            "(SELECT COALESCE(sum(max(o.share_bp,COALESCE((SELECT c.share_bp FROM offer_counter c WHERE c.offer_id=o.id AND c.answer IS NULL),0))),0) FROM project_role r JOIN talent_offer o ON o.project_role_id=r.id "
            "WHERE r.project_id=?1 AND o.status='pending' AND o.id<>?2);");
        q.i(project_id).i(but_offer_id);
        std::int64_t given = 0;
        if (!q.one(given, e)) return false;
        out_bp = std::max<std::int64_t>(0, kMostSharesBp - given);
        return true;
    }

    OpResult check_share(SqliteConnection& conn, std::int64_t project_id, std::int64_t offer_id, const ShareTerms& asked, const ShareTerms& terms)
    {
        if (terms.share_bp == 0) return OpResult::success(0);
        if (terms.share_bp < 0 || terms.share_bp > kMostSharesBp) return OpResult::error("invalid_command", "All shares of a film together are at most 5%.");
        if (terms.share_bp % kShareStepBp != 0) return OpResult::error("invalid_command", "Shares go in steps of half a percent.");
        if (asked.share_bp == 0) return OpResult::error("invalid_command", "Nobody asked for a share of the film here.");
        if (terms.share_bp > asked.share_bp) return OpResult::error("invalid_command", "They asked for " + percent_text(asked.share_bp) + " of the film. New terms can hold that much or less.");
        if (terms.from == ShareFrom::FirstDay && asked.from != ShareFrom::FirstDay) return OpResult::error("invalid_command", "They asked for a share after costs, not from the first day.");
        std::string e;
        std::int64_t room = 0;
        if (!share_room(conn, project_id, offer_id, room, &e)) return from_error(e);
        if (terms.share_bp > room) return OpResult::error("invalid_command", "All shares of a film together are at most 5%. This one can still give away " + percent_text(room) + ".");
        return OpResult::success(0);
    }

    bool share_quote(SqliteConnection& conn, std::int64_t company_id, std::int64_t role_id, std::int64_t person_id, ShareQuote& out, std::string* e)
    {
        out = {};
        std::int64_t project_id = 0;
        std::string role_kind;
        {
            Sql q(conn, "SELECT r.project_id,r.role_kind FROM project_role r JOIN project p ON p.id=r.project_id WHERE r.id=? AND p.lead_company_id=?;");
            q.i(role_id).i(company_id);
            if (q.next())
            {
                project_id = q.col_i(0);
                role_kind = q.col_t(1);
            }
            if (!q.ok()) return q.fail_into(e);
        }
        if (project_id == 0) return fail(e, "Your studio has no such part.");
        ProjectInfo p;
        BudgetTier tier = BudgetTier::Micro;
        std::int64_t own_offer = 0;
        {
            Sql q(conn, "SELECT id FROM talent_offer WHERE project_role_id=? AND person_id=? AND status='pending';");
            q.i(role_id).i(person_id);
            if (q.next()) own_offer = q.col_i(0);
            if (!q.ok()) return q.fail_into(e);
        }
        if (!load_project(conn, project_id, p, e) || !talent_quote(conn, person_id, company_id, role_kind, out.asking_minor, e) || !share_fame(conn, person_id, company_id, out.fame, e) ||
            !share_room(conn, project_id, own_offer, out.room_bp, e))
        {
            return false;
        }
        parse_budget_tier(p.budget_tier, tier);
        out.least_fee_minor = out.asking_minor / 100 * kLeastFeePct;
        out.worth_of_percent_minor = share_worth(tier, p.production_budget, 100, ShareFrom::Costs);
        out.worth_of_first_day_percent_minor = share_worth(tier, p.production_budget, 100, ShareFrom::FirstDay);
        bool series = false;
        if (!follows_a_film(conn, project_id, series, e)) return false;
        if (!shares_for_role(role_kind)) out.why_not = "Only directors and leads work for a share of a film.";
        else if (!series) out.why_not = "Nobody asks for a share of a first film. In a sequel big stars may.";
        else if (out.fame < kShareFame) out.why_not = "Only big stars ask for a share of a film.";
        else if (out.room_bp < kShareStepBp) out.why_not = "This film has given away its 5%.";
        out.possible = out.why_not.empty();
        if (!out.possible) return true;
        out.usual_bp = std::min(usual_share_bp(out.fame, ShareFrom::Costs), out.room_bp / kShareStepBp * kShareStepBp);
        return true;
    }

    // =====================================================================
    // Other terms
    // =====================================================================

    std::optional<ShareTerms> counter_to(const Thoughts& t, const ShareTerms& offer, std::int64_t wants, std::int64_t roll)
    {
        if (!t.names_terms || t.fame < kNamesTermsFame || t.round >= kMostRounds || t.asking <= 0) return std::nullopt;
        ShareTerms out;
        // The most ambitious of the greatest stars want theirs from the first day.
        out.from = t.fame >= kFirstDayFame && t.ambition >= 6'000 ? ShareFrom::FirstDay : ShareFrom::Costs;
        out.share_bp = t.series ? std::min(usual_share_bp(t.fame, out.from), t.room_bp / kShareStepBp * kShareStepBp) : 0;
        if (out.share_bp == 0) out.from = ShareFrom::Costs;
        const std::int64_t most_worth = t.asking / 100 * (100 - kLeastFeePct);
        const auto worth = [&](const ShareTerms& x) { return std::min(most_worth, share_worth(t.tier, t.production_budget, x.share_bp, x.from)); };
        if (wants >= 0)
        {
            // The fee is fine. Some would rather have less of it and a share.
            if (offer.share_bp > 0 || t.round > 1 || out.share_bp == 0 || roll >= kAskShareBasePct + (t.returning ? kAskShareReturningPct : 0) + t.ambition * kAskShareAmbitionPct / 10'000) return std::nullopt;
            out.fee_minor = std::max(offer.fee_minor - worth(out), t.asking / 100 * kLeastFeePct);
            return out.fee_minor < offer.fee_minor && out.fee_minor > 0 ? std::optional<ShareTerms>(out) : std::nullopt;
        }
        const std::int64_t value = offer.fee_minor + worth(offer);
        if (value < t.asking / 100 * kInsultingPct || roll >= kAskAfterNoPct) return std::nullopt;
        // What would have been enough today.
        const std::int64_t enough = value + part_of(t.asking, -wants);
        if (offer.share_bp > 0)
        {
            out.share_bp = offer.share_bp;
            out.from = offer.from;
        }
        out.fee_minor = std::max(enough - worth(out), t.asking / 100 * kLeastFeePct);
        return out;
    }

    bool make_counter(StudioContext& ctx, std::int64_t offer_id, std::int64_t company_id, std::int64_t project_id, const std::string& person_name, const std::string& title,
                      std::int64_t round, const ShareTerms& terms, const ShareTerms& offer, bool takes_offer, const std::string& currency, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        const std::int64_t until = ctx.now() + kCounterDays * 1440;
        Sql ins(conn,
            "INSERT INTO offer_counter(offer_id,round,fee_minor,share_bp,share_from,offered_fee_minor,offered_share_bp,offered_from,takes_offer,made_at,valid_until) VALUES(?,?,?,?,?,?,?,?,?,?,?);");
        ins.i(offer_id).i(round).i(terms.fee_minor).i(terms.share_bp).t(share_from_code(terms.from)).i(offer.fee_minor).i(offer.share_bp).t(share_from_code(offer.from)).i(takes_offer ? 1 : 0)
            .i(ctx.now()).i(until);
        if (!ins.exec(e) || !ctx.schedule(until, kPriorityOfferResponse, kEventCounterLapses, offer_id, "{\"round\":" + num(round) + "}", e)) return false;
        const std::string body = person_name + " would do " + title + " for " + terms_text(conn, terms, currency) + ". " +
                                 (takes_offer ? "If you say no, " + person_name + " takes your offer of " + terms_text(conn, offer, currency) + "."
                                              : "For less, " + person_name + " will not do it.") +
                                 " You have " + num(kCounterDays) + " days to accept, refuse or name new terms on the Productions page.";
        return ctx.notify_player(company_id, "offer_counter", person_name + " names other terms for " + title, body, "{\"offer_id\":" + num(offer_id) + ",\"project_id\":" + num(project_id) + "}", e);
    }

    namespace
    {
        struct Waiting
        {
            std::int64_t company_id = 0, project_id = 0, round = 0;
            std::string status;
            ShareTerms asked, offered;
            bool takes_offer = false, waiting = false;
        };

        bool load_waiting(SqliteConnection& conn, std::int64_t offer_id, Waiting& w, std::string* e)
        {
            w = {};
            Sql q(conn,
                "SELECT o.company_id,r.project_id,o.status,c.round,c.fee_minor,c.share_bp,c.share_from,c.offered_fee_minor,c.offered_share_bp,c.offered_from,c.takes_offer "
                "FROM talent_offer o JOIN project_role r ON r.id=o.project_role_id LEFT JOIN offer_counter c ON c.offer_id=o.id AND c.answer IS NULL WHERE o.id=?;");
            q.i(offer_id);
            if (q.next())
            {
                w.company_id = q.col_i(0);
                w.project_id = q.col_i(1);
                w.status = q.col_t(2);
                w.waiting = !q.col_null(3);
                w.round = q.col_i(3);
                w.asked.fee_minor = q.col_i(4);
                w.asked.share_bp = q.col_i(5);
                parse_share_from(q.col_t(6), w.asked.from);
                w.offered.fee_minor = q.col_i(7);
                w.offered.share_bp = q.col_i(8);
                parse_share_from(q.col_t(9), w.offered.from);
                w.takes_offer = q.col_i(10) != 0;
            }
            return q.ok() ? true : q.fail_into(e);
        }

        bool close_counter(SqliteConnection& conn, std::int64_t offer_id, const char* answer, std::int64_t now, std::string* e)
        {
            Sql q(conn, "UPDATE offer_counter SET answer=?,answered_at=? WHERE offer_id=? AND answer IS NULL;");
            q.t(answer).i(now).i(offer_id);
            return q.exec(e);
        }

        /** Why nobody can sign now, in words for the studio. */
        std::string obstacle_text(const std::string& reason)
        {
            return reason == "schedule_conflict" ? "This person has taken other work for those dates." : reason == "insufficient_funds" ? "The studio cannot cover this fee." : "This part can no longer be filled.";
        }
    }

    OpResult op_answer_counter(StudioContext& ctx, std::int64_t actor, std::int64_t offer_id, const std::string& answer, const ShareTerms& terms)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        Waiting w;
        if (!load_waiting(conn, offer_id, w, &e)) return from_error(e);
        if (w.company_id == 0) return OpResult::error("not_found", "Offer not found.");
        if (w.company_id != actor) return OpResult::error("not_owner", "This offer belongs to another studio.");
        if (w.status != "pending" || !w.waiting) return OpResult::error("invalid_stage", "Nobody waits for an answer here.");
        if (answer == "terms")
        {
            CompanyInfo c;
            if (!load_company(conn, actor, c, &e)) return from_error(e);
            if (terms.fee_minor < kMinFeeMinor || terms.fee_minor > 10'000'000'000'000LL) return OpResult::error("invalid_command", "The fee is outside the allowed range.");
            const OpResult allowed = check_share(conn, w.project_id, offer_id, w.asked, terms);
            if (!allowed.ok) return allowed;
            std::int64_t available = 0;
            if (!pc::available_cash(conn, actor, c.currency, available, &e)) return from_error(e);
            if (terms.fee_minor > available) return OpResult::error("insufficient_funds", "The studio cannot cover this fee.");
            Sql upd(conn, "UPDATE talent_offer SET fee_minor=?,share_bp=?,share_from=?,round=? WHERE id=?;");
            upd.i(terms.fee_minor).i(terms.share_bp).t(share_from_code(terms.from)).i(w.round + 1).i(offer_id);
            const std::int64_t wait = uniform_i64(ctx.rng(), kNewTermsDaysLo, kNewTermsDaysHi);
            if (!close_counter(conn, offer_id, "new_terms", ctx.now(), &e) || !upd.exec(&e) || !ctx.schedule(ctx.now() + wait * 1440, kPriorityOfferResponse, kEventOfferResponse, offer_id, "{}", &e)) return from_error(e);
            return OpResult::success(offer_id, "{\"offer_id\":" + num(offer_id) + ",\"answer_in_days\":" + num(wait) + "}");
        }
        if (answer != "accept" && answer != "refuse") return OpResult::error("invalid_command", "Accept, refuse, or name new terms.");
        const bool signs = answer == "accept" || w.takes_offer;
        const ShareTerms& agreed = answer == "accept" ? w.asked : w.offered;
        if (signs)
        {
            std::string reason;
            if (!offer_obstacle(ctx, offer_id, agreed.fee_minor, reason, &e)) return from_error(e);
            if (!reason.empty()) return OpResult::error(reason == "project_unavailable" ? "invalid_stage" : reason, obstacle_text(reason));
        }
        if (!close_counter(conn, offer_id, answer == "accept" ? "accepted" : "refused", ctx.now(), &e) || !close_offer(ctx, offer_id, agreed, signs ? "" : "terms", &e)) return from_error(e);
        return OpResult::success(offer_id, std::string("{\"offer_id\":") + num(offer_id) + ",\"signed\":" + (signs ? "true" : "false") + "}");
    }

    bool handle_counter_lapses(EventContext& ectx, std::string* e)
    {
        StudioContext ctx = StudioContext::for_event(ectx);
        if (!ectx.event().subject_id.has_value()) return true;
        const std::int64_t offer_id = *ectx.event().subject_id;
        Waiting w;
        if (!load_waiting(ctx.conn(), offer_id, w, e)) return false;
        if (w.status != "pending" || !w.waiting || ectx.event().payload_json != "{\"round\":" + num(w.round) + "}") return true;
        return close_counter(ctx.conn(), offer_id, "lapsed", ctx.now(), e) && close_offer(ctx, offer_id, w.offered, "no_answer", e);
    }

    // =====================================================================
    // Paying
    // =====================================================================

    bool sign_share(SqliteConnection& conn, std::int64_t contract_id, std::int64_t project_id, std::int64_t person_id, std::int64_t company_id, const ShareTerms& terms, const std::string& currency,
                    std::string* e)
    {
        if (terms.share_bp == 0) return true;
        Sql ins(conn, "INSERT INTO film_share(contract_id,project_id,person_id,company_id,share_bp,share_from,currency_code) VALUES(?,?,?,?,?,?,?);");
        ins.i(contract_id).i(project_id).i(person_id).i(company_id).i(terms.share_bp).t(share_from_code(terms.from)).t(currency);
        return ins.exec(e);
    }

    bool film_money(SqliteConnection& conn, std::int64_t project_id, FilmMoney& out, std::string* e)
    {
        out = {};
        struct Run { std::int64_t id = 0; bool returning = false; std::optional<std::int64_t> costs; };
        std::vector<Run> runs;
        {
            Sql q(conn, "SELECT id,kind='re_release',producer_receipts_minor,costs_minor FROM release_run WHERE project_id=? AND status<>'cancelled' ORDER BY id;");
            q.i(project_id);
            while (q.next())
            {
                Run r;
                r.id = q.col_i(0);
                r.returning = q.col_i(1) != 0;
                out.income_minor += q.col_i(2);
                r.costs = q.col_opt(3);
                runs.push_back(r);
            }
            if (!q.ok()) return q.fail_into(e);
        }
        for (const Run& r : runs)
        {
            std::int64_t costs = r.costs.value_or(0);
            if (!r.costs.has_value() && r.returning && !rerelease_costs(conn, r.id, costs, e)) return false;
            if (!r.costs.has_value() && !r.returning)
            {
                // The same costs the film is judged by when its run ends.
                Sql q(conn,
                    "SELECT COALESCE(sum(l.credit_minor),0)+(SELECT COALESCE(sum(k.remaining_minor),0) FROM commitment k WHERE k.project_id=?2 AND k.status='open') FROM project p JOIN company co ON co.id=p.lead_company_id JOIN journal_entry je ON je.business_group='project:'||p.id AND je.company_id=co.id "
                    "AND je.currency_code=co.operating_currency JOIN journal_line l ON l.entry_id=je.id JOIN account a ON a.id=l.account_id AND a.code=?1 WHERE p.id=?2;");
                q.t(pc::kAccountCash).i(project_id);
                if (!q.one(costs, e)) return false;
            }
            out.costs_minor += costs;
        }
        return true;
    }

    bool pay_shares(SqliteConnection& conn, const std::set<std::int64_t>& runs, std::int64_t now, std::vector<SharePaid>& out, std::string* e)
    {
        out.clear();
        struct Due { std::int64_t contract = 0, earned = 0, paid = 0, run = 0; SharePaid to; };
        std::vector<Due> all;
        std::set<std::int64_t> with_owed = runs, seen; // a film can have two runs, and still pays each share once
        {
            Sql q(conn, "SELECT (SELECT max(r.id) FROM release_run r WHERE r.project_id=s.project_id AND r.producer_id=s.company_id AND r.status<>'cancelled') FROM film_share s WHERE s.earned_minor>s.paid_minor;");
            std::vector<std::int64_t> late;
            while (q.next()) late.push_back(q.col_i(0));
            if (!q.ok()) return q.fail_into(e);
            with_owed.insert(late.begin(), late.end());
        }
        {
            for (const std::int64_t run : with_owed)
            {
                Sql q(conn,
                    "SELECT s.contract_id,s.earned_minor,s.paid_minor,r.id,s.company_id,s.project_id,s.person_id,p.name,j.working_title,s.currency_code,s.share_bp,s.share_from FROM release_run r "
                    "JOIN film_share s ON s.project_id=r.project_id AND s.company_id=r.producer_id JOIN talent_contract k ON k.id=s.contract_id AND k.status<>'terminated' "
                    "JOIN person p ON p.id=s.person_id JOIN project j ON j.id=s.project_id WHERE r.id=? ORDER BY s.contract_id;");
                q.i(run);
                while (q.next())
                {
                    Due d;
                    d.contract = q.col_i(0);
                    if (!seen.insert(d.contract).second) continue;
                    d.earned = q.col_i(1);
                    d.paid = q.col_i(2);
                    d.run = q.col_i(3);
                    d.to.company_id = q.col_i(4);
                    d.to.project_id = q.col_i(5);
                    d.to.person_id = q.col_i(6);
                    d.to.person = q.col_t(7);
                    d.to.title = q.col_t(8);
                    d.to.currency = q.col_t(9);
                    d.to.share_bp = q.col_i(10);
                    parse_share_from(q.col_t(11), d.to.from);
                    all.push_back(std::move(d));
                }
                if (!q.ok()) return q.fail_into(e);
            }
        }
        FilmMoney film;
        std::int64_t known = 0;
        for (Due& d : all)
        {
            if (known != d.to.project_id && !film_money(conn, d.to.project_id, film, e)) return false;
            known = d.to.project_id;
            const std::int64_t counts = d.to.from == ShareFrom::FirstDay ? film.income_minor : std::max<std::int64_t>(0, film.income_minor - film.costs_minor);
            const std::int64_t earned = std::max(d.earned, part_of(counts, d.to.share_bp)); // later costs take nothing back
            std::int64_t available = 0;
            if (!pc::available_cash(conn, d.to.company_id, d.to.currency, available, e)) return false;
            d.to.amount_minor = std::min(earned - d.paid, std::max<std::int64_t>(0, available)); // the rest waits for next week's money
            if (d.to.amount_minor > 0 &&
                !pc::pay_expense(conn, d.to.company_id, d.to.currency, pc::kAccountFilmShares, d.to.amount_minor, "share:" + num(d.contract) + ":" + num(now), "release:" + num(d.run),
                                 "Share of the film: " + d.to.person + " - " + d.to.title, now, std::nullopt, nullptr, e))
            {
                return false;
            }
            if (earned == d.earned && d.to.amount_minor == 0) continue;
            Sql upd(conn, "UPDATE film_share SET earned_minor=?1,paid_minor=paid_minor+?2,first_paid_at=CASE WHEN paid_minor+?2>0 THEN COALESCE(first_paid_at,?3) END WHERE contract_id=?4;");
            upd.i(earned).i(d.to.amount_minor).i(now).i(d.contract);
            if (!upd.exec(e) || !note_earning(conn, d.contract, d.to.amount_minor, d.to.currency, e)) return false;
            d.to.first = d.paid == 0 && d.to.amount_minor > 0;
            if (d.to.amount_minor > 0) out.push_back(d.to);
        }
        return true;
    }

    bool ensure_film_shares(SqliteConnection& conn, std::string* error_message)
    {
        const std::string config = "{\"most_bp\":" + num(kMostSharesBp) + ",\"step_bp\":" + num(kShareStepBp) + ",\"fame\":{\"share\":" + num(kShareFame) + ",\"first_day\":" + num(kFirstDayFame) +
                                   "},\"only\":\"films that go on from an earlier one\",\"names_terms_fame\":" + num(kNamesTermsFame) + ",\"least_fee_pct\":" + num(kLeastFeePct) + ",\"hoped_above_costs_pct\":[" + num(hoped_above_costs_pct(BudgetTier::Low)) + "," + num(hoped_above_costs_pct(BudgetTier::Mid)) +
                                   "],\"hoped_income_pct\":[" + num(hoped_income_pct(BudgetTier::Low)) + "," + num(hoped_income_pct(BudgetTier::Mid)) + "],\"counter\":{\"days\":" + num(kCounterDays) +
                                   ",\"rounds\":" + num(kMostRounds) + ",\"ask_pct\":[" + num(kAskShareBasePct) + "," + num(kAskShareAmbitionPct) + "," + num(kAskShareReturningPct) + "],\"after_no_pct\":" + num(kAskAfterNoPct) + "}}";
        Sql ins(conn, "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
        ins.i(kRuleFilmShares).t("film_shares").t(kFilmSharesVersion).t("provisional").t(core::hash::to_hex64(core::hash::fnv1a64(config))).t(config);
        return ins.exec(error_message);
    }
}
