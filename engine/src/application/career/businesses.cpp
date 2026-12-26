#include "businesses.h"

#include "ancillary_rights.h"
#include "crew.h"
#include "exchange_rates.h"
#include "film_facts.h"
#include "release_rules.h"
#include "streaming_rights.h"
#include "studio_rules.h"
#include "world_data_pack.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/hash/fnv1a.h"
#include "../../core/math/wide_arithmetic.h"
#include "../../domain/career/career_types.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"

#include <algorithm>
#include <limits>
#include <map>
#include <utility>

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
        constexpr std::int64_t kDay = kMinutesPerDay;
        constexpr std::int64_t kYear = 365 * kDay;

        /** a * b / c without overflow; the largest number when even the result is too large. */
        std::int64_t part_of(std::int64_t a, std::int64_t b, std::int64_t c) noexcept
        {
            std::int64_t out = 0;
            if (a <= 0 || b <= 0 || c <= 0) return 0;
            return core::math::mul_div_floor(a, b, c, out) ? out : std::numeric_limits<std::int64_t>::max();
        }

        std::int64_t in_money(const Business& b, std::int64_t tickets) noexcept { return part_of(tickets, b.ticket_minor, 1); }

        const char* revenue_account(BusinessKind k) noexcept
        {
            switch (k)
            {
            case BusinessKind::Effects: return pc::kAccountEffectsRevenue;
            case BusinessKind::Cinemas: return pc::kAccountExhibitionRevenue;
            case BusinessKind::Music: return pc::kAccountCompanySales;
            case BusinessKind::Streaming: break;
            }
            return pc::kAccountSubscriptions;
        }

        const Business* find_business(const std::vector<Business>& all, std::int64_t id)
        {
            const auto it = std::lower_bound(all.begin(), all.end(), id, [](const Business& b, std::int64_t x) { return b.id < x; });
            return it != all.end() && it->id == id ? &*it : nullptr;
        }

        /** What the income of a company came from: everybody, or only the films of the studio that owned it on that day. */
        const char* const kOwnFilms =
            " AND EXISTS(SELECT 1 FROM ownership o WHERE o.company_id=je.company_id AND je.at_minute>=o.founded_at AND (o.ended_at IS NULL OR je.at_minute<=o.ended_at) AND o.owner_id="
            "CASE WHEN je.business_group='effects' THEN (SELECT p.lead_company_id FROM effects_contract k JOIN project p ON p.id=k.project_id WHERE k.id=CAST(substr(je.source_key,9) AS INTEGER)) "
            "WHEN je.business_group='rights:own' THEN o.owner_id WHEN je.business_group GLOB 'release:*' THEN (SELECT r.producer_id FROM release_run r WHERE r.id=CAST(substr(je.business_group,9) AS INTEGER)) END)";

        /** The work of a company: entries from `from` up to but not including `to`, and newer than the entry `after`. */
        bool work_between(SqliteConnection& conn, std::int64_t company_id, BusinessKind kind, std::int64_t from, std::int64_t to, std::int64_t after, bool own_films, std::int64_t& out, std::string* e)
        {
            static const std::string base =
                "SELECT COALESCE(sum(l.credit_minor-l.debit_minor),0) FROM journal_entry je JOIN journal_line l ON l.entry_id=je.id JOIN account a ON a.id=l.account_id "
                "WHERE je.company_id=? AND je.at_minute>=? AND je.at_minute<? AND je.id>? AND je.state='posted' AND je.business_group<>'archive' AND a.code=?";
            static const std::string all = base + ";", own = base + kOwnFilms + ";";
            Sql q(conn, own_films ? own.c_str() : all.c_str());
            q.i(company_id).i(from).i(to).i(after).t(revenue_account(kind));
            if (!q.one(out, e)) return false;
            out = std::max<std::int64_t>(0, out);
            return true;
        }

        /** What a company spent itself: the advances and royalties of a label, the films of a platform. */
        bool spent_since(SqliteConnection& conn, std::int64_t company_id, std::int64_t from, std::int64_t after, std::int64_t& out, std::string* e)
        {
            Sql q(conn,
                "SELECT COALESCE(sum(l.debit_minor-l.credit_minor),0) FROM journal_entry je JOIN journal_line l ON l.entry_id=je.id JOIN account a ON a.id=l.account_id "
                "WHERE je.company_id=? AND je.at_minute>=? AND je.id>? AND je.state='posted' AND je.business_group<>'archive' AND je.business_group NOT GLOB 'business:*' AND a.kind='expense';");
            q.i(company_id).i(from).i(after);
            return q.one(out, e);
        }

        struct Owned
        {
            std::int64_t id = 0, company = 0, owner = 0, founded_at = 0, cost = 0, invested = 0, covered = 0, received = 0, settled_at = 0, settled_entry = 0, unpaid = 0;
            std::optional<std::int64_t> unpaid_since, grown_at, trained_at;
            std::string currency;

            std::int64_t book() const { return cost + invested; }
        };

        /** Open ownerships: of one company, of one owner, or (both 0) all of them. */
        bool load_owned(SqliteConnection& conn, std::int64_t company, std::int64_t owner, std::vector<Owned>& out, std::string* e)
        {
            out.clear();
            Sql q(conn,
                "SELECT id,company_id,owner_id,founded_at,cost_minor,invested_minor,covered_minor,received_minor,settled_at,settled_entry,unpaid_minor,unpaid_since,grown_at,trained_at,currency_code "
                "FROM ownership WHERE ended_at IS NULL AND (?1=0 OR company_id=?1) AND (?2=0 OR owner_id=?2) ORDER BY id;");
            q.i(company).i(owner);
            while (q.next())
            {
                Owned o;
                o.id = q.col_i(0);
                o.company = q.col_i(1);
                o.owner = q.col_i(2);
                o.founded_at = q.col_i(3);
                o.cost = q.col_i(4);
                o.invested = q.col_i(5);
                o.covered = q.col_i(6);
                o.received = q.col_i(7);
                o.settled_at = q.col_i(8);
                o.settled_entry = q.col_i(9);
                o.unpaid = q.col_i(10);
                o.unpaid_since = q.col_opt(11);
                o.grown_at = q.col_opt(12);
                o.trained_at = q.col_opt(13);
                o.currency = q.col_t(14);
                out.push_back(std::move(o));
            }
            return q.ok() ? true : q.fail_into(e);
        }

        std::string key_of(std::int64_t ownership, const std::string& what) { return "business:" + num(ownership) + ":" + what; }

        pc::LedgerPosting posting(std::int64_t company_id, const std::string& currency, std::int64_t ownership, const std::string& what, const std::string& memo, std::int64_t at)
        {
            pc::LedgerPosting p;
            p.company_id = company_id;
            p.currency_code = currency;
            p.source_key = key_of(ownership, what);
            p.business_group = "business:" + num(ownership); // like "money:", never counted for a film
            p.memo = memo;
            p.at_minute = at;
            return p;
        }

        bool newest_entry(SqliteConnection& conn, std::int64_t& out, std::string* e)
        {
            Sql q(conn, "SELECT COALESCE(max(id),0) FROM journal_entry;");
            return q.one(out, e);
        }

        struct Statement
        {
            std::int64_t work = 0, own = 0, extra = 0, fixed = 0, running = 0, sent = 0, covered = 0;
            std::int64_t profit_home = 0, sent_home = 0, covered_home = 0;
            std::int64_t profit() const { return work + extra - fixed - running; }
        };

        /**
         * The books of an owned company since its last statement: it pays what it owes, keeps a reserve and sends the rest to its owner. When money
         * is missing the owner pays as much as it has free; what is still missing waits.
         */
        bool settle(StudioContext& ctx, Owned& o, const Business& b, Statement& s, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t now = ctx.now();
            s = {}; // What a company has promised for rights to a film (a commitment) is not free to send away: `cash` is without it.
            if (now <= o.settled_at) return true;
            ExchangeQuote to_owner, to_company;
            std::int64_t cash = 0, free = 0, spent = 0;
            if (!spent_since(conn, b.id, o.founded_at, o.settled_entry, spent, e) || !work_between(conn, b.id, b.kind, o.founded_at, now + 1, o.settled_entry, false, s.work, e) || !work_between(conn, b.id, b.kind, o.founded_at, now + 1, o.settled_entry, true, s.own, e) ||
                !exchange_quote(conn, b.currency, o.currency, to_owner, e) || !exchange_quote(conn, o.currency, b.currency, to_company, e) || !pc::available_cash(conn, b.id, b.currency, cash, e) ||
                !pc::available_cash(conn, o.owner, o.currency, free, e))
            {
                return false;
            }
            s.own = std::min(s.own, s.work);
            if (b.kind == BusinessKind::Cinemas) s.extra = part_of(s.work, kSnacksPct, 100);
            if (b.kind == BusinessKind::Music)
            {
                // Records of its artists. Some months have a hit; numbers of its own, so that nothing else depends on them.
                core::random::RandomEngine luck(core::hash::derive_seed32(ctx.state().seed, "business.records", static_cast<std::uint64_t>(o.id) * 1'000'000U + static_cast<std::uint64_t>(now / kDay)));
                s.extra = part_of(part_of(in_money(b, b.extra), now - o.settled_at, kYear), uniform_i64(luck, kRecordLuckLo, kRecordLuckHi), 100);
            }
            if (b.kind == BusinessKind::Streaming) s.extra = part_of(in_money(b, b.extra), now - o.settled_at, kYear); // what its members pay
            s.fixed = part_of(in_money(b, b.fixed), now - o.settled_at, kYear);
            s.running = part_of(s.work + s.extra, business_rules(b.kind).running_pct, 100);

            const std::int64_t have = std::max<std::int64_t>(0, cash) + s.extra, need = o.unpaid + s.fixed + s.running;
            std::int64_t unpaid = 0;
            if (have >= need)
            {
                s.sent = std::max<std::int64_t>(0, have - need - in_money(b, b.fixed) * business_rules(b.kind).reserve_months / 12);
                if (!to_owner.convert(s.sent, s.sent_home)) return fail(e, "The profit of " + b.name + " is too large.");
                if (s.sent_home <= 0) s.sent = s.sent_home = 0;
            }
            else
            {
                std::int64_t could = 0;
                free = std::max<std::int64_t>(0, free);
                if (!to_company.convert(free, could)) could = std::numeric_limits<std::int64_t>::max();
                s.covered = std::min(need - have, could);
                if (!to_owner.convert(s.covered, s.covered_home)) return fail(e, "The losses of " + b.name + " are too large.");
                s.covered_home = std::min(s.covered_home, free);
                if (s.covered_home <= 0) s.covered = s.covered_home = 0;
                unpaid = need - have - s.covered;
            }
            const std::int64_t costs = s.fixed + s.running;
            // Already paid: only the statement still has to say so.
            s.running += std::max<std::int64_t>(0, spent);
            s.extra += std::max<std::int64_t>(0, -spent);
            const std::int64_t gain = s.profit();
            if (!to_owner.convert(gain < 0 ? -gain : gain, s.profit_home)) return fail(e, "The profit of " + b.name + " is too large.");
            if (gain < 0) s.profit_home = -s.profit_home;

            const std::string month = num(now), memo = "Month of " + b.name;
            const std::int64_t old_paid = std::min(o.unpaid, have + s.covered), left = unpaid - (o.unpaid - old_paid);
            const std::int64_t snacks = s.extra - std::max<std::int64_t>(0, -spent), moved = snacks + s.covered - s.sent - old_paid - (costs - left); // what its cash changes by
            pc::LedgerPosting p = posting(b.id, b.currency, o.id, month, "Costs and profit", now);
            const auto line = [&p](const char* account, std::int64_t debit, std::int64_t credit) { if (debit > 0 || credit > 0) p.lines.push_back({account, debit, credit}); };
            line(pc::kAccountCash, std::max<std::int64_t>(0, moved), std::max<std::int64_t>(0, -moved));
            line(pc::kAccountCompanyOperations, costs, 0);
            line(pc::kAccountUnpaidBills, old_paid, 0);
            line(pc::kAccountUnpaidBills, 0, left);
            line(pc::kAccountOwners, s.sent, 0);
            line(b.kind == BusinessKind::Streaming ? pc::kAccountSubscriptions : pc::kAccountSnacks, 0, snacks);
            line(pc::kAccountEquity, 0, s.covered);
            if (p.lines.size() > 1U && !pc::post_entry(conn, p, nullptr, e)) return false;
            if (s.sent_home > 0)
            {
                pc::LedgerPosting in = posting(o.owner, o.currency, o.id, month + ":owner", "Profit of " + b.name, now);
                in.lines = {{pc::kAccountCash, s.sent_home, 0}, {pc::kAccountCompanyProfit, 0, s.sent_home}};
                if (!pc::post_entry(conn, in, nullptr, e)) return false;
            }
            if (s.covered_home > 0)
            {
                pc::LedgerPosting out = posting(o.owner, o.currency, o.id, month + ":owner", "Losses of " + b.name, now);
                out.lines = {{pc::kAccountCompanyLosses, s.covered_home, 0}, {pc::kAccountCash, 0, s.covered_home}};
                if (!pc::post_entry(conn, out, nullptr, e)) return false;
            }

            // Whoever pays the oldest bills has only the newer ones open.
            if (unpaid == 0) o.unpaid_since.reset();
            else if (o.unpaid == 0 || old_paid >= o.unpaid || !o.unpaid_since.has_value()) o.unpaid_since = now;
            o.unpaid = unpaid;
            o.settled_at = now;
            o.received += s.sent_home;
            o.covered += s.covered_home;
            if (!newest_entry(conn, o.settled_entry, e)) return false;
            Sql u(conn, "UPDATE ownership SET received_minor=?,covered_minor=?,settled_at=?,settled_entry=?,unpaid_minor=?,unpaid_since=? WHERE id=?;");
            u.i(o.received).i(o.covered).i(now).i(o.settled_entry).i(o.unpaid).opt(o.unpaid_since).i(o.id);
            Sql m(conn,
                "INSERT INTO business_month(ownership_id,until_minute,size,work_minor,own_minor,extra_minor,fixed_minor,running_minor,sent_minor,covered_minor,profit_home_minor,sent_home_minor,covered_home_minor) "
                "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?);");
            m.i(o.id).i(now).i(b.size).i(s.work).i(s.own).i(s.extra).i(s.fixed).i(s.running).i(s.sent).i(s.covered).i(s.profit_home).i(s.sent_home).i(s.covered_home);
            return u.exec(e) && m.exec(e);
        }

        /** The company goes on without its owner. `sold_minor` 0: its creditors took it. Open bills go with it. */
        bool end_ownership(StudioContext& ctx, const Owned& o, const Business& b, std::int64_t sold_minor, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t gain = sold_minor - o.book();
            pc::LedgerPosting p = posting(o.owner, o.currency, o.id, sold_minor > 0 ? "sold" : "lost", (sold_minor > 0 ? "Sale of " : "Lost to its creditors: ") + b.name, ctx.now());
            if (sold_minor > 0) p.lines.push_back({pc::kAccountCash, sold_minor, 0});
            if (gain < 0) p.lines.push_back({pc::kAccountCompanyLossOnSale, -gain, 0});
            p.lines.push_back({pc::kAccountOwnedCompanies, 0, o.book()});
            if (gain > 0) p.lines.push_back({pc::kAccountCompanyGainOnSale, 0, gain});
            if (!pc::post_entry(conn, p, nullptr, e)) return false;
            if (o.unpaid > 0)
            {
                pc::LedgerPosting bills = posting(b.id, b.currency, o.id, "bills", "Open bills taken over with the company", ctx.now());
                bills.lines = {{pc::kAccountUnpaidBills, o.unpaid, 0}, {pc::kAccountEquity, 0, o.unpaid}};
                if (!pc::post_entry(conn, bills, nullptr, e)) return false;
            }
            Sql u(conn, "UPDATE ownership SET ended_at=?,end_reason=?,sold_minor=?,unpaid_minor=0,unpaid_since=NULL WHERE id=?;");
            u.i(ctx.now()).t(sold_minor > 0 ? "sold" : "lost").i(sold_minor).i(o.id);
            return u.exec(e);
        }

        /** What a buyer pays today: the worth less the usual discount and the bills that are still open. */
        bool sale_price(SqliteConnection& conn, const Owned& o, const Business& b, std::int64_t& out, std::string* e)
        {
            ExchangeQuote rate;
            std::int64_t bills = 0;
            if (!exchange_quote(conn, b.currency, o.currency, rate, e)) return false;
            if (!rate.convert(in_money(b, b.sale()), out) || !rate.convert(o.unpaid, bills)) return fail(e, "The price of " + b.name + " is too large.");
            out = std::max<std::int64_t>(0, out - bills);
            return true;
        }

        /** Settles the month up to now and sells; `sold` is 0 when nobody pays anything for it. */
        bool sell(StudioContext& ctx, Owned& o, const Business& b, std::int64_t& sold, std::string* e)
        {
            Statement s;
            return settle(ctx, o, b, s, e) && sale_price(ctx.conn(), o, b, sold, e) && (sold <= 0 || end_ownership(ctx, o, b, sold, e));
        }

        /** Its first money: enough for the months it keeps in reserve. */
        std::int64_t first_money(const Business& b) { return in_money(b, b.fixed) * business_rules(b.kind).reserve_months / 12; }

        CompanyKind name_kind(BusinessKind k) noexcept
        {
            constexpr CompanyKind kKinds[] = {CompanyKind::Effects, CompanyKind::Exhibitor, CompanyKind::Music, CompanyKind::Ott};
            return kKinds[static_cast<std::size_t>(k)];
        }

        bool name_taken(SqliteConnection& conn, const std::string& name, bool& out, std::string* e)
        {
            std::int64_t n = 0;
            Sql q(conn, "SELECT EXISTS(SELECT 1 FROM company WHERE name=? COLLATE NOCASE);");
            q.t(name);
            if (!q.one(n, e)) return false;
            out = n != 0;
            return true;
        }

        /** A name nobody has yet; the same one until another company is founded. */
        bool free_name(SqliteConnection& conn, std::uint32_t seed, BusinessKind kind, std::int64_t market_id, const std::string& country, std::string& out, std::string* e)
        {
            std::int64_t companies = 0;
            Sql q(conn, "SELECT count(*) FROM company;");
            if (!q.one(companies, e)) return false;
            core::random::RandomEngine rng(core::hash::derive_seed32(seed, "business.name", (static_cast<std::uint64_t>(companies) * 1'000U + static_cast<std::uint64_t>(market_id)) * 8U + static_cast<std::uint64_t>(kind)));
            const std::uint32_t style = name_style_of_market(conn, market_id);
            for (int attempt = 0; attempt < 64; ++attempt)
            {
                bool taken = false;
                out = make_company_name(rng, name_kind(kind), style);
                if (!name_taken(conn, out, taken, e)) return false;
                if (!taken) return true;
            }
            out += " " + country;
            return true;
        }

        /** Why this studio may not found a company of this kind there; empty if it may. */
        std::string limit_reached(const std::vector<Business>& all, BusinessKind kind, std::int64_t home, const std::string& country, std::int64_t studio_id)
        {
            std::int64_t same = 0;
            for (const Business& x : all)
            {
                if (x.owner_id == studio_id && x.kind == kind && (kind != BusinessKind::Cinemas || x.home == home)) ++same;
            }
            const std::int64_t most = business_rules(kind).most_owned;
            if (same < most) return {};
            if (kind == BusinessKind::Effects) return "A studio can own " + num(most) + " effects companies at most.";
            if (kind == BusinessKind::Cinemas) return "A studio can own one cinema chain in a country, and yours has one in " + country + ".";
            return std::string("A studio can own one ") + (kind == BusinessKind::Music ? "music label" : "streaming platform") + ", and yours has one.";
        }

        struct Sizes
        {
            std::int64_t least = 1, most = 1, step = 1;
        };

        Sizes first_sizes(BusinessKind kind, std::int64_t country_screens)
        {
            if (kind == BusinessKind::Effects) return {kFirstTeamsLeast, kFirstTeamsMost, 1};
            if (kind == BusinessKind::Music) return {kFirstArtistsLeast, kFirstArtistsMost, 1};
            if (kind == BusinessKind::Streaming) return {1, kFirstCountriesMost, 1};
            return {kFirstScreensLeast, std::max(kFirstScreensLeast, country_screens * kFirstScreensMostPct / 100 / 10 * 10), 10};
        }

        /** The company somebody wants to found, as the last of all companies. */
        bool plan_company(SqliteConnection& conn, std::int64_t now, BusinessKind kind, std::int64_t market_id, std::int64_t size, std::vector<Business>& all, std::string* e)
        {
            Business plan;
            plan.kind = kind;
            plan.home = market_id;
            plan.size = std::max<std::int64_t>(1, size);
            plan.reputation = kFirstName;
            return load_businesses(conn, now, all, e, &plan);
        }

        /** Founds the planned company. The money is there and nothing speaks against it. */
        bool found(StudioContext& ctx, const CompanyInfo& owner, const Business& plan, const std::string& name, std::int64_t cost, std::int64_t& company, std::int64_t& ownership, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t now = ctx.now();
            const char* role = business_rules(plan.kind).role;
            Sql co(conn, "INSERT INTO company(name,home_market_id,operating_currency,founded_at,status,is_player,reputation) VALUES(?,?,?,?,'active',0,?);");
            co.t(name).i(plan.home).t(plan.currency).i(now).i(plan.reputation);
            if (!co.exec(e)) return false;
            company = pc::last_insert_id(conn);
            Sql r(conn, "INSERT INTO company_role(company_id,role) VALUES(?,?);");
            r.i(company).t(role);
            if (!r.exec(e)) return false;
            if (plan.kind == BusinessKind::Effects)
            {
                Sql h(conn, "INSERT INTO effects_house(company_id,teams,skill,reliability,joined_at,rule_version_id) VALUES(?,?,?,?,?,?);");
                h.i(company).i(plan.size).i(kFirstSkill).i(kFirstReliability).i(now).i(kRuleCrew);
                if (!h.exec(e)) return false;
            }
            else if (plan.kind == BusinessKind::Cinemas)
            {
                Sql c(conn, "INSERT INTO cinema_circuit(exhibitor_id,market_id,name,venues,screens,avg_seats,format,opened_at) VALUES(?,?,?,?,?,?,'2d',?);");
                c.i(company).i(plan.home).t(name).i(std::max<std::int64_t>(1, plan.size / 6)).i(plan.size).i(plan.seats).i(now);
                if (!c.exec(e)) return false;
            }
            else if (plan.kind == BusinessKind::Streaming)
            {
                if (!open_platform(ctx, company, plan.home, plan.markets, e)) return false;
            }
            else
            {
                core::random::RandomEngine rng(core::hash::derive_seed32(ctx.state().seed, "business.label", static_cast<std::uint64_t>(company)));
                const auto& genres = genre_catalogue();
                const std::uint32_t first = uniform_index(rng, genres.size());
                const std::uint32_t second = (first + 1U + uniform_index(rng, genres.size() - 1U)) % static_cast<std::uint32_t>(genres.size());
                Sql b(conn, "INSERT INTO ancillary_buyer(company_id,kind,executive,genre1,genre2,market_id,strength_bp,rule_version_id) VALUES(?,'music',?,?,?,NULL,?,?);");
                b.i(company).t(make_person_name(rng, name_style_of_market(conn, plan.home))).t(genres[first].code).t(genres[second].code).i(label_strength_bp(plan.size)).i(kRuleAncillary);
                Sql l(conn, "INSERT INTO music_label(company_id,artists) VALUES(?,?);");
                l.i(company).i(plan.size);
                if (!b.exec(e) || !l.exec(e)) return false;
            }
            Sql ins(conn, "INSERT INTO ownership(company_id,owner_id,kind,founded_at,currency_code,cost_minor,settled_at,settled_entry,rule_version_id) VALUES(?,?,?,?,?,?,?,0,?);");
            ins.i(company).i(owner.id).t(role).i(now).t(owner.currency).i(cost).i(now).i(kRuleBusinesses);
            if (!ins.exec(e)) return false;
            ownership = pc::last_insert_id(conn);
            pc::LedgerPosting p = posting(owner.id, owner.currency, ownership, "founded", "Founded " + name, now);
            p.lines = {{pc::kAccountOwnedCompanies, cost, 0}, {pc::kAccountCash, 0, cost}};
            if (!pc::post_entry(conn, p, nullptr, e)) return false;
            const std::int64_t till = first_money(plan);
            if (till > 0)
            {
                pc::LedgerPosting first = posting(company, plan.currency, ownership, "opening", "First money", now);
                first.lines = {{pc::kAccountCash, till, 0}, {pc::kAccountEquity, 0, till}};
                if (!pc::post_entry(conn, first, nullptr, e)) return false;
            }
            std::int64_t newest = 0;
            if (!newest_entry(conn, newest, e)) return false;
            Sql u(conn, "UPDATE ownership SET settled_entry=? WHERE id=?;");
            u.i(newest).i(ownership);
            return u.exec(e);
        }

        std::string until_text(std::int64_t from) { return "Possible again from " + cal::format_date(cal::date_from_minute(from)) + "."; }

        std::string grow_problem(const Business& b, const Owned& o, std::int64_t now)
        {
            if (b.step <= 0)
            {
                if (b.kind == BusinessKind::Streaming) return "It can be watched in every country already.";
                return b.kind == BusinessKind::Effects ? "It has as many teams as it can lead." : b.kind == BusinessKind::Cinemas ? "It has a quarter of all screens in " + b.market_name + " already." : "It has as many artists as it can look after.";
            }
            const std::int64_t wait = kGrowEveryDays * kDay;
            return o.grown_at.has_value() && now < *o.grown_at + wait ? until_text(*o.grown_at + wait) : std::string();
        }

        std::string train_problem(const Business& b, const Owned& o, std::int64_t now)
        {
            if (b.kind == BusinessKind::Cinemas) return "Cinemas do not do this.";
            return o.trained_at.has_value() && now < *o.trained_at + kTrainEveryDays * kDay ? until_text(*o.trained_at + kTrainEveryDays * kDay) : std::string();
        }

        OpResult studio_that_acts(StudioContext& ctx, std::int64_t actor, CompanyInfo& c)
        {
            std::string e;
            if (!load_company(ctx.conn(), actor, c, &e)) return from_error(e);
            if (c.id == 0 || !c.is_studio || !c.active) return OpResult::error("not_owner", "Only an active studio can do this.");
            return OpResult::success(actor);
        }

        /** The company and its open ownership, if it belongs to this studio. */
        OpResult own_business(StudioContext& ctx, std::int64_t actor, std::int64_t company_id, std::vector<Business>& all, const Business*& b, Owned& o)
        {
            std::string e;
            std::vector<Owned> owned;
            if (!load_businesses(ctx.conn(), ctx.now(), all, &e) || !load_owned(ctx.conn(), company_id, actor, owned, &e)) return from_error(e);
            b = find_business(all, company_id);
            if (company_id <= 0 || b == nullptr || owned.empty()) return OpResult::error("not_owner", "Your studio does not own this company.");
            o = owned.front();
            return OpResult::success(o.id);
        }

        /** The owner pays for something that makes its company larger or better. */
        OpResult invest(StudioContext& ctx, const CompanyInfo& owner, const Business& b, const Owned& o, std::int64_t tickets, const std::string& what, const std::string& memo)
        {
            std::string e;
            ExchangeQuote rate;
            std::int64_t cost = 0, available = 0;
            if (!exchange_quote(ctx.conn(), b.currency, owner.currency, rate, &e) || !pc::available_cash(ctx.conn(), owner.id, owner.currency, available, &e)) return from_error(e);
            if (!rate.convert(in_money(b, tickets), cost)) return OpResult::error("invalid_command", "This costs too much.");
            cost = std::max<std::int64_t>(1, cost);
            if (cost > available) return OpResult::error("insufficient_funds", "This costs " + money(ctx.conn(), cost, owner.currency) + ". The studio has " + money(ctx.conn(), std::max<std::int64_t>(0, available), owner.currency) + " free to spend.");
            pc::LedgerPosting p = posting(owner.id, owner.currency, o.id, what + ":" + num(ctx.now()), memo, ctx.now());
            p.lines = {{pc::kAccountOwnedCompanies, cost, 0}, {pc::kAccountCash, 0, cost}};
            Sql u(ctx.conn(), "UPDATE ownership SET invested_minor=invested_minor+?1,grown_at=CASE WHEN ?2=1 THEN ?3 ELSE grown_at END,trained_at=CASE WHEN ?2=0 THEN ?3 ELSE trained_at END WHERE id=?4;");
            u.i(cost).i(what == "grown" ? 1 : 0).i(ctx.now()).i(o.id);
            if (!pc::post_entry(ctx.conn(), p, nullptr, &e) || !u.exec(&e)) return from_error(e);
            return OpResult::success(b.id);
        }

        std::string company_payload(std::int64_t company_id) { return "{\"business_id\":" + num(company_id) + "}"; }
    }

    bool parse_business_kind(const std::string& role, BusinessKind& out) noexcept
    {
        for (std::size_t i = 0; i < kBusinessRules.size(); ++i)
        {
            if (role != kBusinessRules[i].role) continue;
            out = static_cast<BusinessKind>(i);
            return true;
        }
        return false;
    }

    // =====================================================================
    // What companies are worth
    // =====================================================================

    namespace
    {
        /** What an effects company or a label of this size and name does in a usual year (tickets), as far as nobody knows better. */
        std::int64_t normal_work(BusinessKind kind, std::int64_t size, std::int64_t reputation, std::int64_t scale) noexcept
        {
            if (kind == BusinessKind::Music) return part_of(kArtistSongsTickets * scale * size, reputation, 10'000);
            return part_of(part_of(kTeamWorkTickets * scale * size * std::min(size, kAllJobsTeams) / kAllJobsTeams, reputation, 10'000), reputation, 10'000);
        }
    }

    bool load_businesses(SqliteConnection& conn, std::int64_t now, std::vector<Business>& out, std::string* e, const Business* plan)
    {
        out.clear();
        struct Country
        {
            std::string code, name;
            std::int64_t net_tickets = 0, price = 0; // tickets a year that are shared out after the tax, for the films the game follows
            std::int64_t grown = 0, growth_pct = 100; // what cinemas get of them in a grown world, and what prices expect
            std::int64_t screens = 0, seats = 0, usual = 0;
            std::string currency;
        };
        std::map<std::int64_t, Country> countries;
        {
            Sql q(conn,
                "SELECT m.id,m.code,m.name,s.population/1000*s.admissions_per_capita_milli/10000*s.demand_index,s.avg_ticket_price_minor,COALESCE(x.ticket_tax_bp,0),m.currency_code FROM market m "
                "JOIN market_snapshot s ON s.market_id=m.id AND s.at_minute=(SELECT max(y.at_minute) FROM market_snapshot y WHERE y.market_id=m.id) LEFT JOIN market_exhibition x ON x.market_id=m.id ORDER BY m.id;");
            while (q.next())
            {
                Country c;
                c.code = q.col_t(1);
                c.name = q.col_t(2);
                c.net_tickets = part_of(q.col_i(3) / 100 * kYoungFilmsPct, 10'000 - q.col_i(5), 10'000);
                c.grown = part_of(part_of(c.net_tickets, kGrownFilmsPct, kYoungFilmsPct), kTestExhibitorBp, 10'000);
                c.price = q.col_i(4);
                c.currency = q.col_t(6);
                countries.emplace(q.col_i(0), std::move(c));
            }
            if (!q.ok()) return q.fail_into(e);
        }
        std::int64_t scale = kOldMoneyScale;
        if (!money_scale(conn, scale, e)) return false;
        std::map<std::int64_t, std::vector<StreamingCountry>> streaming; // only for the homes of platforms
        {
            Sql q(conn,
                "SELECT c.id,c.home_market_id,c.reputation,r.role,c.name,c.operating_currency,CASE r.role WHEN 'effects' THEN h.teams WHEN 'exhibitor' THEN ci.screens WHEN 'music' THEN l.artists "
                "WHEN 'ott' THEN CASE WHEN o.id IS NOT NULL THEN (SELECT count(*) FROM platform_market pm WHERE pm.platform_id=c.id) END END,COALESCE(ci.avg_seats,0),"
                "COALESCE(h.skill,0),COALESCE(h.reliability,0),CASE WHEN r.role='effects' THEN (SELECT COALESCE(sum(CASE k.level WHEN 1 THEN 1 WHEN 2 THEN 2 ELSE 4 END),0) FROM effects_contract k "
                "WHERE k.house_id=c.id AND k.status IN('signed','working')) ELSE 0 END,COALESCE(o.id,0),COALESCE(o.owner_id,0),w.name,c.founded_at FROM company_role r CROSS JOIN company c ON c.id=r.company_id "
                "LEFT JOIN effects_house h ON h.company_id=c.id LEFT JOIN cinema_circuit ci ON ci.exhibitor_id=c.id AND ci.market_id=c.home_market_id "
                "LEFT JOIN music_label l ON l.company_id=c.id LEFT JOIN ownership o ON o.company_id=c.id AND o.ended_at IS NULL LEFT JOIN company w ON w.id=o.owner_id "
                "WHERE r.role IN('effects','exhibitor','music','ott') AND c.status='active' AND (SELECT count(*) FROM company_role a WHERE a.company_id=c.id)=1 ORDER BY c.id;");
            while (q.next())
            {
                Business b;
                b.id = q.col_i(0);
                b.home = q.col_i(1);
                b.reputation = q.col_i(2);
                if (!parse_business_kind(q.col_t(3), b.kind) || q.col_null(6)) continue; // a chain without cinemas; a label no studio founded, a platform none owns
                b.name = q.col_t(4);
                b.currency = q.col_t(5);
                b.size = std::max<std::int64_t>(1, q.col_i(6));
                b.seats = q.col_i(7);
                b.skill = q.col_i(8);
                b.reliability = q.col_i(9);
                b.busy = q.col_i(10);
                b.ownership_id = q.col_i(11);
                b.owner_id = q.col_i(12);
                b.owner_name = q.col_t(13);
                b.founded_at = q.col_i(14);
                Country& c = countries[b.home];
                b.market_code = c.code;
                b.market_name = c.name;
                b.ticket_minor = std::max<std::int64_t>(1, c.price);
                if (b.kind == BusinessKind::Cinemas)
                {
                    c.screens += b.size;
                    c.seats += b.size * b.seats;
                }
                out.push_back(std::move(b));
            }
            if (!q.ok()) return q.fail_into(e);
        }
        if (plan != nullptr)
        {
            const auto at = countries.find(plan->home);
            if (at == countries.end()) return fail(e, "Country not found.");
            Country& c = at->second;
            Business b = *plan;
            b.id = std::numeric_limits<std::int64_t>::max();
            b.market_code = c.code;
            b.market_name = c.name;
            b.currency = c.currency;
            b.ticket_minor = std::max<std::int64_t>(1, c.price);
            b.founded_at = now;
            if (b.kind == BusinessKind::Cinemas)
            {
                b.seats = std::clamp<std::int64_t>(c.screens > 0 ? c.seats / c.screens : 180, 40, 600); // halls like the others of the country
                c.screens += b.size;
                c.seats += b.size * b.seats;
            }
            out.push_back(std::move(b));
        }
        for (Business& b : out)
        {
            if (b.kind != BusinessKind::Streaming) continue;
            std::vector<StreamingCountry>& known = streaming[b.home];
            if (known.empty() && !streaming_countries(conn, now, b.home, known, e)) return false;
            const auto has = [&b](std::int64_t market) { return std::find(b.markets.begin(), b.markets.end(), market) != b.markets.end(); };
            if (plan != nullptr && &b == &out.back())
            {
                // At home first, then where most money is.
                b.markets = {b.home};
                for (const StreamingCountry& s : known)
                {
                    if (static_cast<std::int64_t>(b.markets.size()) < b.size && s.market_id != b.home) b.markets.push_back(s.market_id);
                }
                for (const StreamingCountry& s : known)
                {
                    if (!has(s.market_id)) continue;
                    b.members += part_of(s.members, kPlatformFirstShareBp, 10'000);
                    b.extra += part_of(s.year, kPlatformFirstShareBp, 10'000);
                }
            }
            else
            {
                PlatformAudience a;
                if (!platform_audience(conn, b.id, a, e)) return false;
                b.markets = a.markets;
                b.members = a.members;
                b.extra = a.year;
                b.titles = a.titles;
                b.own_titles = a.own_titles;
            }
            std::vector<std::string> names;
            for (const std::int64_t m : b.markets) names.push_back(in_sentence(countries[m].name));
            b.countries = joined(names);
            b.known_years = b.id > 0 && b.ownership_id > 0 ? 1 : 0;
            for (const StreamingCountry& s : known)
            {
                if (has(s.market_id) || b.next_market != 0) continue;
                b.next_market = s.market_id;
                b.next_country = s.name;
                b.step = 1;
                b.step_cost = part_of(part_of(s.grown_year, kPlatformFloorBp, 10'000), kFoundPct, 100);
            }
        }

        // The last full years, at today's size.
        const std::int64_t year = cal::date_from_minute(now).year;
        std::int64_t first_year = 0;
        {
            Sql q(conn, "SELECT start_minute FROM career WHERE id=1;");
            if (!q.one(first_year, e)) return false;
            first_year = cal::date_from_minute(first_year).year;
        }
        std::map<std::int64_t, std::pair<std::int64_t, std::int64_t>> known; // company: number of years, tickets
        {
            Sql q(conn, "SELECT company_id,size,income_tickets FROM business_year WHERE year BETWEEN ? AND ? ORDER BY company_id,year;");
            q.i(std::max(first_year + 1, year - kUsualYears)).i(year - 1);
            while (q.next())
            {
                const Business* b = find_business(out, q.col_i(0));
                if (b == nullptr) continue;
                auto& [years, tickets] = known[b->id];
                ++years;
                tickets += part_of(q.col_i(2), b->size, q.col_i(1));
            }
            if (!q.ok()) return q.fail_into(e);
        }
        for (Business& b : out)
        {
            Country& c = countries[b.home];
            if (b.kind == BusinessKind::Streaming) continue; // its members say it all
            const auto it = known.find(b.id);
            std::int64_t normal = 0, sum = 0;
            if (b.kind == BusinessKind::Effects || b.kind == BusinessKind::Music) normal = normal_work(b.kind, b.size, b.reputation, scale);
            if (b.kind == BusinessKind::Cinemas) normal = part_of(part_of(c.net_tickets, kTestExhibitorBp, 10'000), b.size * b.seats, std::max<std::int64_t>(1, c.seats));
            if (it != known.end())
            {
                b.known_years = it->second.first;
                sum = it->second.second;
            }
            // The work of effects companies and labels comes and goes: what is missing of three years counts as normal.
            b.work = b.kind != BusinessKind::Cinemas ? (sum + normal * (kUsualYears - b.known_years)) / kUsualYears : b.known_years > 0 ? sum / b.known_years : normal;
            if (b.kind == BusinessKind::Cinemas) c.usual += b.work;
        }
        const std::int64_t growing = std::clamp<std::int64_t>(kGrowingYears - (year - first_year), 0, kGrowingYears);
        const auto growth = [growing](std::int64_t usual, std::int64_t grown) {
            return usual <= 0 || grown <= usual ? std::int64_t{100} : 100 + std::min(kMostGrowthPct, part_of(grown - usual, 100 * growing, usual) / kGrowingYears);
        };
        std::int64_t usual_all = 0, grown_all = 0;
        for (auto& [market, c] : countries)
        {
            if (c.usual <= 0) continue;
            c.growth_pct = growth(c.usual, c.grown);
            usual_all += c.usual;
            grown_all += c.grown;
        }
        for (Business& b : out)
        {
            const Country& c = countries[b.home];
            const BusinessRules& rules = business_rules(b.kind);
            std::int64_t floor = 0, usual_seats = 0;
            if (b.kind == BusinessKind::Effects || b.kind == BusinessKind::Music)
            {
                // Effects and songs are made for films of the whole world, and a team or an artist costs the same however much there is to do.
                const bool effects = b.kind == BusinessKind::Effects;
                const std::int64_t year_of_one = (effects ? kTeamYearTickets : kArtistYearTickets) * scale, least_of_one = (effects ? kTeamFloorTickets : kArtistFloorTickets) * scale;
                b.growth_pct = growth(usual_all, grown_all);
                const std::int64_t missing = kUsualYears - b.known_years, done = b.work - normal_work(b.kind, b.size, b.reputation, scale) * missing / kUsualYears; // of `work`: what it really did
                const auto extra = [&](std::int64_t size, std::int64_t name) { return effects ? 0 : part_of(kArtistRecordTickets * scale * size, name, 10'000); };
                const auto running = [&](std::int64_t work, std::int64_t records) { return (work + records) * rules.running_pct / 100 + (effects ? 0 : work * kSongsPaidPct / 100); };
                const auto worth = [&](std::int64_t size, std::int64_t name) {
                    const std::int64_t work = part_of(done, size, b.size) + normal_work(b.kind, size, name, scale) * missing / kUsualYears, records = extra(size, name);
                    return std::max({std::int64_t{1}, least_of_one * size, ((work + records - running(work, records)) * b.growth_pct / 100 - year_of_one * size) * rules.years});
                };
                b.extra = extra(b.size, b.reputation);
                b.fixed = year_of_one * b.size;
                b.running = running(b.work, b.extra);
                b.worth = worth(b.size, b.reputation);
                b.step = b.size < (effects ? kHouseTeamsMost : kMostArtists) ? 1 : 0;
                // Whatever makes a company larger or better costs at least what it adds, so that nobody gets rich by building and selling.
                b.step_cost = std::max(least_of_one, worth(b.size + 1, b.reputation) - b.worth) * kFoundPct / 100;
                b.train_cost = std::max((effects ? kTrainTickets : kPromoteTickets) * scale * b.size, worth(b.size, std::min<std::int64_t>(10'000, b.reputation + (effects ? kTrainName : kPromoteName))) - b.worth);
                continue;
            }
            switch (b.kind)
            {
            case BusinessKind::Cinemas:
                // Rents and wages follow what cinemas of the country usually earn, not what this chain does.
                usual_seats = part_of(c.usual, b.size * b.seats, std::max<std::int64_t>(1, c.seats));
                b.extra = b.work * kSnacksPct / 100;
                b.fixed = usual_seats * (100 + kSnacksPct) / 100 * kCinemaFixedPct / 100;
                floor = usual_seats * kCinemaFloorPct / 100;
                b.country_size = c.screens;
                break;
            default:
                for (const StreamingCountry& s : streaming[b.home])
                {
                    if (std::find(b.markets.begin(), b.markets.end(), s.market_id) == b.markets.end()) continue;
                    b.fixed += part_of(s.year, kPlatformFixedBp, 10'000);
                    floor += part_of(s.grown_year, kPlatformFloorBp, 10'000);
                    b.train_cost += part_of(s.grown_year, kPlatformPromoteBp, 10'000);
                }
                break;
            }
            b.running = part_of(b.work + b.extra, rules.running_pct + (b.kind == BusinessKind::Streaming ? kPlatformFilmsPct : 0), 100);
            b.growth_pct = b.kind == BusinessKind::Cinemas ? c.growth_pct : 100;
            b.worth = std::max({std::int64_t{1}, floor, (b.work + b.extra - b.running - b.fixed) * b.growth_pct / 100 * rules.years});
            if (b.kind == BusinessKind::Cinemas)
            {
                const std::int64_t more = std::max(kNewScreensLeast, b.size * kNewScreensPct / 100);
                b.step = (b.size + more) * 100 <= (c.screens + more) * kMostScreensPct ? more : 0;
                b.step_cost = part_of(b.worth * kFoundPct / 100, more, b.size);
            }
        }
        return true;
    }

    bool owner_of(SqliteConnection& conn, std::int64_t company_id, std::int64_t& out, std::string* e)
    {
        out = 0;
        Sql q(conn, "SELECT owner_id FROM ownership WHERE company_id=? AND ended_at IS NULL;");
        q.i(company_id);
        if (q.next()) out = q.col_i(0);
        return q.ok() ? true : q.fail_into(e);
    }

    // =====================================================================
    // Founding, investing and selling
    // =====================================================================

    namespace
    {
        /** Everything about a company a studio thinks of founding. `all` ends with it unless there is a problem with the request itself. */
        bool quote_company(SqliteConnection& conn, const CompanyInfo& studio, std::int64_t now, BusinessKind kind, std::int64_t market_id, std::int64_t size, std::vector<Business>& all, FoundingQuote& out, std::string* e)
        {
            out = {};
            out.role = business_rules(kind).role;
            out.currency = studio.currency;
            out.market_id = market_id;
            if (!pc::available_cash(conn, studio.id, studio.currency, out.available_minor, e) || !plan_company(conn, now, kind, market_id, size, all, e)) return false;
            const std::int64_t own = kind == BusinessKind::Cinemas ? all.back().size : 0;
            for (const Business& b : all)
            {
                if (b.kind == BusinessKind::Cinemas && b.home == market_id) out.country_size += b.size;
            }
            out.country_size -= own;
            const Sizes sizes = first_sizes(kind, out.country_size);
            if (size == 0)
            {
                if (sizes.least != all.back().size && !plan_company(conn, now, kind, market_id, sizes.least, all, e)) return false;
                size = sizes.least;
            }
            const Business& b = all.back();
            out.size = size;
            out.size_least = sizes.least;
            out.size_most = sizes.most;
            out.size_step = sizes.step;
            out.market_name = b.market_name;
            out.countries = b.countries;
            out.growth_pct = b.growth_pct;
            ExchangeQuote rate;
            const std::int64_t profit = b.profit();
            if (!exchange_quote(conn, b.currency, studio.currency, rate, e)) return false;
            if (!rate.convert(in_money(b, b.founding()), out.cost_minor) || !rate.convert(first_money(b), out.till_minor) || !rate.convert(in_money(b, b.fixed) / 12, out.month_minor) ||
                !rate.convert(in_money(b, b.work + b.extra), out.income_minor) || !rate.convert(in_money(b, profit < 0 ? -profit : profit), out.profit_minor))
            {
                return fail(e, "This company would cost too much.");
            }
            if (profit < 0) out.profit_minor = -out.profit_minor;
            out.cost_minor = std::max<std::int64_t>(1, out.cost_minor);
            out.problem = limit_reached(all, kind, market_id, b.market_name, studio.id);
            if (!out.problem.empty()) return true;
            if (size < sizes.least || size > sizes.most)
            {
                constexpr const char* kNew[] = {"effects company has ", "chain has ", "label has ", "platform has "};
                constexpr const char* kSizes[] = {" teams.", " screens in ", " artists.", " countries."};
                const std::size_t k = static_cast<std::size_t>(kind);
                out.problem = std::string("A new ") + kNew[k] + num(sizes.least) + " to " + grouped(sizes.most) + kSizes[k] + (kind == BusinessKind::Cinemas ? b.market_name + "." : "");
            }
            else if (kind == BusinessKind::Streaming && b.members <= 0)
            {
                out.problem = "Nobody pays to watch films at home yet. That begins in " + num(kStreamingLaunchYear) + ".";
            }
            else if (out.cost_minor > out.available_minor)
            {
                out.short_of_money = true;
                out.problem = "This costs " + money(conn, out.cost_minor, studio.currency) + ". The studio has " + money(conn, std::max<std::int64_t>(0, out.available_minor), studio.currency) + " free to spend.";
            }
            return true;
        }
    }

    bool founding_quote(SqliteConnection& conn, std::int64_t studio_id, std::int64_t now, BusinessKind kind, std::int64_t market_id, std::int64_t size, FoundingQuote& out, std::string* e)
    {
        CompanyInfo c;
        std::vector<Business> all;
        pc::CareerState state;
        if (!load_company(conn, studio_id, c, e) || !pc::read_career_state(conn, state, e)) return false;
        return quote_company(conn, c, now, kind, market_id > 0 ? market_id : c.home_market_id, size, all, out, e) && free_name(conn, state.seed, kind, out.market_id, out.market_name, out.name, e);
    }

    OpResult op_found_business(StudioContext& ctx, std::int64_t actor, const std::string& role, const std::string& name, std::int64_t market_id, std::int64_t size)
    {
        std::string e;
        CompanyInfo c;
        const OpResult acts = studio_that_acts(ctx, actor, c);
        if (!acts.ok) return acts;
        if (actor != ctx.state().player_company_id) return OpResult::error("not_owner", "Rival studios do not found companies.");
        BusinessKind kind = BusinessKind::Effects;
        if (!parse_business_kind(role, kind)) return OpResult::error("invalid_command", "Unknown kind of company.");
        if (name.empty() || name.size() > domain::career::kMaxStudioNameLength || name.front() == ' ' || name.back() == ' ' || std::any_of(name.begin(), name.end(), [](char x) { return static_cast<unsigned char>(x) < 0x20U || x == 0x7f; }))
        {
            return OpResult::error("invalid_command", "The company needs a name of 1 to " + num(static_cast<std::int64_t>(domain::career::kMaxStudioNameLength)) + " letters.");
        }
        bool taken = false;
        if (!name_taken(ctx.conn(), name, taken, &e)) return from_error(e);
        if (taken) return OpResult::error("invalid_command", "Another company is called " + name + " already.");
        {
            std::int64_t there = 0;
            Sql q(ctx.conn(), "SELECT EXISTS(SELECT 1 FROM market WHERE id=?);");
            q.i(market_id);
            if (!q.one(there, &e)) return from_error(e);
            if (there == 0) return OpResult::error("not_found", "Country not found.");
        }
        if (size <= 0) return OpResult::error("invalid_command", "Choose how large the company is.");
        std::vector<Business> all;
        FoundingQuote quote;
        if (!quote_company(ctx.conn(), c, ctx.now(), kind, market_id, size, all, quote, &e)) return from_error(e);
        if (!quote.problem.empty()) return OpResult::error(quote.short_of_money ? "insufficient_funds" : "invalid_command", quote.problem);
        std::int64_t company = 0, ownership = 0;
        if (!found(ctx, c, all.back(), name, quote.cost_minor, company, ownership, &e)) return from_error(e);
        return OpResult::success(company, "{\"business_id\":" + num(company) + ",\"ownership_id\":" + num(ownership) + ",\"cost_minor\":" + num(quote.cost_minor) + "}");
    }

    OpResult op_sell_business(StudioContext& ctx, std::int64_t actor, std::int64_t company_id)
    {
        std::string e;
        std::vector<Business> all;
        const Business* b = nullptr;
        Owned o;
        const OpResult own = own_business(ctx, actor, company_id, all, b, o);
        if (!own.ok) return own;
        std::int64_t price = 0;
        if (!sale_price(ctx.conn(), o, *b, price, &e)) return from_error(e);
        if (price <= 0) return OpResult::error("invalid_stage", "Nobody pays anything for " + b->name + " while so many of its bills are open.");
        std::int64_t sold = 0;
        if (!sell(ctx, o, *b, sold, &e)) return from_error(e);
        if (sold <= 0) return OpResult::error("invalid_stage", "Nobody pays anything for " + b->name + " while so many of its bills are open.");
        return OpResult::success(company_id, "{\"sold_minor\":" + num(sold) + "}");
    }

    OpResult op_grow_business(StudioContext& ctx, std::int64_t actor, std::int64_t company_id)
    {
        std::vector<Business> all;
        const Business* b = nullptr;
        Owned o;
        CompanyInfo c;
        const OpResult acts = studio_that_acts(ctx, actor, c);
        if (!acts.ok) return acts;
        const OpResult own = own_business(ctx, actor, company_id, all, b, o);
        if (!own.ok) return own;
        const std::string why = grow_problem(*b, o, ctx.now());
        if (!why.empty()) return OpResult::error("invalid_stage", why);
        constexpr const char* kMemos[] = {"A new team for ", "New screens for ", "A new artist for ", "A new country for "};
        const OpResult paid = invest(ctx, c, *b, o, b->step_cost, "grown", kMemos[static_cast<std::size_t>(b->kind)] + b->name);
        if (!paid.ok) return paid;
        std::string e;
        if (b->kind == BusinessKind::Streaming) return open_platform_in(ctx, company_id, b->next_market, &e) ? paid : from_error(e);
        Sql u(ctx.conn(), b->kind == BusinessKind::Effects   ? "UPDATE effects_house SET teams=teams+?1 WHERE company_id=?2;"
                          : b->kind == BusinessKind::Cinemas ? "UPDATE cinema_circuit SET venues=max(1,CAST(venues*(screens+?1)/screens AS INTEGER)),screens=screens+?1 WHERE exhibitor_id=?2;"
                                                             : "UPDATE music_label SET artists=artists+?1 WHERE company_id=?2;");
        u.i(b->step).i(company_id);
        if (!u.exec(&e)) return from_error(e);
        if (b->kind == BusinessKind::Music)
        {
            Sql l(ctx.conn(), "UPDATE ancillary_buyer SET strength_bp=max(strength_bp,?) WHERE company_id=?;");
            l.i(label_strength_bp(b->size + b->step)).i(company_id);
            if (!l.exec(&e)) return from_error(e);
        }
        return paid;
    }

    OpResult op_train_business(StudioContext& ctx, std::int64_t actor, std::int64_t company_id)
    {
        std::vector<Business> all;
        const Business* b = nullptr;
        Owned o;
        CompanyInfo c;
        const OpResult acts = studio_that_acts(ctx, actor, c);
        if (!acts.ok) return acts;
        const OpResult own = own_business(ctx, actor, company_id, all, b, o);
        if (!own.ok) return own;
        const std::string why = train_problem(*b, o, ctx.now());
        if (!why.empty()) return OpResult::error("invalid_stage", why);
        const OpResult paid = invest(ctx, c, *b, o, b->train_cost, "trained", (b->kind == BusinessKind::Effects ? "Training for " : "A campaign for ") + b->name);
        if (!paid.ok) return paid;
        std::string e;
        Sql h(ctx.conn(), "UPDATE effects_house SET skill=max(skill,min(9700,skill+?)),reliability=max(reliability,min(9700,reliability+?)) WHERE company_id=?;");
        Sql n(ctx.conn(), "UPDATE company SET reputation=min(10000,reputation+?) WHERE id=?;");
        h.i(kTrainSkill).i(kTrainReliability).i(company_id);
        n.i(b->kind == BusinessKind::Effects ? kTrainName : kPromoteName).i(company_id);
        if (!h.exec(&e) || !n.exec(&e)) return from_error(e);
        return paid;
    }

    // =====================================================================
    // Called by the calendar
    // =====================================================================

    namespace
    {
        bool write_year(SqliteConnection& conn, const std::vector<Business>& all, std::int32_t year, std::string* e)
        {
            const std::int64_t from = cal::minute_from_date(cal::CivilDate{year, 1U, 1U}), to = cal::minute_from_date(cal::CivilDate{year + 1, 1U, 1U});
            std::map<std::int64_t, std::int64_t> prices;
            {
                Sql q(conn, "SELECT market_id,CAST(avg(avg_ticket_price_minor) AS INTEGER) FROM market_snapshot WHERE at_minute>=? AND at_minute<? GROUP BY market_id;");
                q.i(from).i(to);
                while (q.next()) prices[q.col_i(0)] = q.col_i(1);
                if (!q.ok()) return q.fail_into(e);
            }
            for (const Business& b : all)
            {
                if (b.founded_at > from || b.kind == BusinessKind::Streaming) continue; // not a full year; a platform has its members to go by
                std::int64_t work = 0, own = 0;
                if (!work_between(conn, b.id, b.kind, from, to, 0, false, work, e) || !work_between(conn, b.id, b.kind, from, to, 0, true, own, e)) return false;
                std::int64_t others = std::max<std::int64_t>(0, work - own);
                if (b.kind == BusinessKind::Music && others > 0)
                {
                    // What it paid for this music comes on top of the usual costs, so it counts as income that never was.
                    std::int64_t rights = 0;
                    Sql q(conn,
                        "SELECT COALESCE(sum(l.debit_minor-l.credit_minor),0) FROM journal_entry je JOIN journal_line l ON l.entry_id=je.id JOIN account a ON a.id=l.account_id "
                        "WHERE je.company_id=? AND je.at_minute>=? AND je.at_minute<? AND je.state='posted' AND je.business_group<>'archive' AND a.code=?;");
                    q.i(b.id).i(from).i(to).t(pc::kAccountRightsPurchases);
                    if (!q.one(rights, e)) return false;
                    others = std::max<std::int64_t>(0, others - part_of(part_of(rights, others, work), 100, 100 - business_rules(b.kind).running_pct));
                }
                const auto price = prices.find(b.home);
                Sql ins(conn, "INSERT OR IGNORE INTO business_year(company_id,year,size,income_tickets) VALUES(?,?,?,?);");
                ins.i(b.id).i(year).i(b.size).i(others / std::max<std::int64_t>(1, price == prices.end() ? b.ticket_minor : price->second));
                if (!ins.exec(e)) return false;
            }
            return true;
        }

        /** Letters of one month to the player: one of each kind, however many companies it is about. */
        struct Letters
        {
            struct Letter
            {
                std::string kind, title, title_many, body;
                std::int64_t company = 0, companies = 0;
            };
            std::vector<Letter> all;

            void add(const std::string& kind, const std::string& title, const std::string& title_many, const std::string& body, std::int64_t company)
            {
                for (Letter& l : all)
                {
                    if (l.kind != kind) continue;
                    l.body += "\n\n" + body;
                    ++l.companies;
                    return;
                }
                all.push_back({kind, title, title_many, body, company, 1});
            }

            bool send(StudioContext& ctx, std::string* e) const
            {
                for (const Letter& l : all)
                {
                    if (!ctx.notify_player(ctx.state().player_company_id, l.kind, l.companies > 1 ? l.title_many : l.title, l.body, company_payload(l.company), e)) return false;
                }
                return true;
            }
        };

        /** To the player, about one company and one month. */
        bool tell_owner(StudioContext& ctx, const Owned& o, const Business& b, const Statement& s, bool had_unpaid, Letters& letters, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            if (o.unpaid > 0 && !had_unpaid)
            {
                letters.add("business.bills", b.name + " cannot pay its bills", "Some of your companies cannot pay their bills",
                    "Your company " + b.name + " could not pay " + money(conn, o.unpaid, b.currency) + ", and your studio had no free money for it. The bills stay open. When they are not paid within a year, its creditors take the company. "
                    "They are paid on the first of a month, as soon as there is money. You can also sell the company under Owned Businesses.",
                    b.id);
                return true;
            }
            if (s.covered_home <= 0) return true;
            std::int64_t before = 0;
            Sql q(conn, "SELECT COALESCE((SELECT covered_home_minor FROM business_month WHERE ownership_id=? AND until_minute<? ORDER BY until_minute DESC LIMIT 1),0);");
            q.i(o.id).i(ctx.now());
            if (!q.one(before, e)) return false;
            if (before > 0) return true;
            letters.add("business.losses", b.name + " needed your money", "Some of your companies needed your money",
                "Your company " + b.name + " earned less than it cost last month. Your studio paid " + money(conn, s.covered_home, o.currency) + " for it. That happens every month until it earns enough again.", b.id);
            return true;
        }

        /** January: what each company of the player brought in the year that ended. */
        bool tell_year(StudioContext& ctx, const std::vector<Business>& all, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t player = ctx.state().player_company_id;
            std::string body, first;
            std::int64_t number = 0, total = 0, id = 0;
            Sql q(conn,
                "SELECT o.company_id,o.currency_code,sum(m.profit_home_minor),sum(m.sent_home_minor),sum(m.covered_home_minor) FROM ownership o JOIN business_month m ON m.ownership_id=o.id "
                "WHERE o.owner_id=? AND o.ended_at IS NULL AND m.until_minute>? GROUP BY o.id ORDER BY o.id;");
            q.i(player).i(cal::add_months(ctx.now(), -12));
            std::string currency;
            while (q.next())
            {
                const Business* b = find_business(all, q.col_i(0));
                if (b == nullptr) continue;
                currency = q.col_t(1);
                const std::int64_t profit = q.col_i(2);
                body += b->name + (profit < 0 ? ": a loss of " + money(conn, -profit, currency) : ": a profit of " + money(conn, profit, currency)) + ". It sent you " + money(conn, q.col_i(3), currency) +
                        (q.col_i(4) > 0 ? ", and you paid " + money(conn, q.col_i(4), currency) + " for its losses.\n" : ".\n");
                total += profit;
                if (number++ == 0) id = b->id;
            }
            if (!q.ok()) return q.fail_into(e);
            if (number == 0) return true;
            if (number > 1) body += "Together: " + std::string(total < 0 ? "a loss of " + money(conn, -total, currency) : "a profit of " + money(conn, total, currency)) + ".\n";
            const std::string year = num(cal::date_from_minute(ctx.now()).year - 1);
            return ctx.notify_player(player, "business.year", (number == 1 ? "What your company earned in " : "What your companies earned in ") + year, body + "More under Owned Businesses.", company_payload(id), e);
        }
    }

    bool businesses_close_year(StudioContext& ctx, std::int32_t year, std::string* e)
    {
        std::vector<Business> all;
        return load_businesses(ctx.conn(), ctx.now(), all, e) && write_year(ctx.conn(), all, year, e);
    }

    bool businesses_settle_month(StudioContext& ctx, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.now();
        std::vector<Owned> owned;
        if (!load_owned(conn, 0, 0, owned, e)) return false;
        if (owned.empty()) return true;
        std::vector<Business> all;
        if (!load_businesses(conn, now, all, e)) return false;
        Letters letters;
        for (Owned& o : owned)
        {
            const Business* b = find_business(all, o.company);
            if (b == nullptr) return fail(e, "An owned company is not active.");
            const bool had_unpaid = o.unpaid > 0;
            Statement s;
            if (!settle(ctx, o, *b, s, e)) return false;
            if (o.unpaid > 0 && o.unpaid_since.has_value() && now - *o.unpaid_since >= kLostAfterDays * kDay)
            {
                if (!end_ownership(ctx, o, *b, 0, e)) return false;
                letters.add("business.lost", "Creditors took " + b->name, "Creditors took some of your companies",
                    "Bills of " + b->name + " were open for a year. Its creditors have taken the company. It goes on without you, and your studio owes nothing for it.", b->id);
                continue;
            }
            if (!tell_owner(ctx, o, *b, s, had_unpaid, letters, e)) return false;
        }
        return letters.send(ctx, e) && (cal::date_from_minute(now).month != 1U || tell_year(ctx, all, e));
    }

    // =====================================================================
    // For the finance pages
    // =====================================================================

    bool businesses_view(SqliteConnection& conn, std::int64_t studio_id, std::int64_t now, BusinessesView& out, std::string* e)
    {
        out = {};
        CompanyInfo c;
        std::vector<Business> all;
        std::vector<Owned> owned;
        if (!load_company(conn, studio_id, c, e) || !load_owned(conn, 0, studio_id, owned, e) || (!owned.empty() && !load_businesses(conn, now, all, e)) || !pc::available_cash(conn, studio_id, c.currency, out.available_minor, e)) return false;
        out.currency = c.currency;
        for (const Owned& o : owned)
        {
            const Business* b = find_business(all, o.company);
            if (b == nullptr) return fail(e, "An owned company is not active.");
            OwnedBusiness x;
            x.company = *b;
            x.founded_at = o.founded_at;
            x.cost_minor = o.cost;
            x.invested_minor = o.invested;
            x.covered_minor = o.covered;
            x.received_minor = o.received;
            x.unpaid_local_minor = o.unpaid;
            x.unpaid_since = o.unpaid_since;
            if (o.unpaid_since.has_value()) x.lost_at = *o.unpaid_since + kLostAfterDays * kDay;
            ExchangeQuote rate;
            const std::int64_t profit = b->profit();
            if (!pc::cash_balance(conn, b->id, b->currency, x.cash_local_minor, e) || !exchange_quote(conn, b->currency, c.currency, rate, e) || !sale_price(conn, o, *b, x.sale_minor, e)) return false;
            rate.convert(in_money(*b, profit < 0 ? -profit : profit), x.usual_profit_minor);
            if (profit < 0) x.usual_profit_minor = -x.usual_profit_minor;
            rate.convert(in_money(*b, b->step_cost), x.grow_minor);
            rate.convert(in_money(*b, b->train_cost), x.train_minor);
            x.grow_problem = grow_problem(*b, o, now);
            x.train_problem = train_problem(*b, o, now);
            Sql q(conn,
                "SELECT COALESCE(sum(work_minor),0),COALESCE(sum(own_minor),0),COALESCE(sum(extra_minor),0),COALESCE(sum(fixed_minor),0),COALESCE(sum(running_minor),0),COALESCE(sum(profit_home_minor),0),"
                "COALESCE(sum(sent_home_minor),0),COALESCE(sum(covered_home_minor),0) FROM business_month WHERE ownership_id=? AND until_minute>?;");
            q.i(o.id).i(cal::add_months(now, -12));
            if (!q.next()) return q.ok() ? fail(e, "The months of a company could not be read.") : q.fail_into(e);
            x.twelve_work_minor = q.col_i(0);
            x.twelve_own_minor = q.col_i(1);
            x.twelve_extra_minor = q.col_i(2);
            x.twelve_fixed_minor = q.col_i(3);
            x.twelve_running_minor = q.col_i(4);
            x.twelve_profit_minor = q.col_i(5);
            x.twelve_sent_minor = q.col_i(6);
            x.twelve_covered_minor = q.col_i(7);
            out.owned.push_back(std::move(x));
        }
        {
            Sql q(conn,
                "SELECT o.company_id,c.name,o.kind,o.founded_at,o.ended_at,o.cost_minor,o.invested_minor,o.covered_minor,o.received_minor,o.sold_minor,o.end_reason FROM ownership o JOIN company c ON c.id=o.company_id "
                "WHERE o.owner_id=? AND o.ended_at IS NOT NULL ORDER BY o.ended_at DESC,o.id DESC LIMIT 40;");
            q.i(studio_id);
            while (q.next())
            {
                PastBusiness p;
                p.company_id = q.col_i(0);
                p.name = q.col_t(1);
                p.role = q.col_t(2);
                p.founded_at = q.col_i(3);
                p.ended_at = q.col_i(4);
                p.cost_minor = q.col_i(5);
                p.invested_minor = q.col_i(6);
                p.covered_minor = q.col_i(7);
                p.received_minor = q.col_i(8);
                p.sold_minor = q.col_i(9);
                p.reason = q.col_t(10);
                out.past.push_back(std::move(p));
            }
            if (!q.ok()) return q.fail_into(e);
        }
        if (out.owned.empty() && out.past.empty()) return true;
        // A statement of the first of a month belongs to the month before.
        const cal::CivilDate today = cal::date_from_minute(now);
        std::int64_t from = cal::add_months(cal::minute_from_date(cal::CivilDate{today.year, today.month, 1U}), -24);
        const std::int64_t first = from;
        while (from <= now)
        {
            BusinessMonth m;
            m.from_at = from;
            m.to_at = cal::add_months(from, 1);
            out.months.push_back(m);
            from = m.to_at;
        }
        Sql q(conn, "SELECT m.until_minute,m.profit_home_minor,m.sent_home_minor,m.covered_home_minor FROM ownership o JOIN business_month m ON m.ownership_id=o.id WHERE o.owner_id=? AND m.until_minute>?;");
        q.i(studio_id).i(first);
        while (q.next())
        {
            const std::int64_t day = q.col_i(0) - 1;
            for (BusinessMonth& m : out.months)
            {
                if (day < m.from_at || day >= m.to_at) continue;
                m.profit_minor += q.col_i(1);
                m.sent_minor += q.col_i(2);
                m.covered_minor += q.col_i(3);
            }
        }
        return q.ok() ? true : q.fail_into(e);
    }

    bool businesses_monthly(SqliteConnection& conn, std::int64_t studio_id, std::int64_t now, std::int64_t& out, std::string* e)
    {
        out = 0;
        std::vector<Owned> owned;
        if (!load_owned(conn, 0, studio_id, owned, e)) return false;
        if (owned.empty()) return true;
        std::vector<Business> all;
        for (const Owned& o : owned)
        {
            std::int64_t months = 0, sum = 0;
            {
                Sql q(conn, "SELECT count(*),COALESCE(sum(sent_home_minor-covered_home_minor),0) FROM business_month WHERE ownership_id=? AND until_minute>?;");
                q.i(o.id).i(cal::add_months(now, -12));
                if (!q.next()) return q.ok() ? fail(e, "The months of a company could not be read.") : q.fail_into(e);
                months = q.col_i(0);
                sum = q.col_i(1);
            }
            if (months >= 3)
            {
                out += sum / months;
                continue;
            }
            if (all.empty() && !load_businesses(conn, now, all, e)) return false;
            const Business* b = find_business(all, o.company);
            if (b == nullptr) continue;
            ExchangeQuote rate;
            std::int64_t year = 0;
            const std::int64_t profit = b->profit();
            if (!exchange_quote(conn, b->currency, o.currency, rate, e)) return false;
            rate.convert(in_money(*b, profit < 0 ? -profit : profit), year);
            out += (profit < 0 ? -year : year) / 12;
        }
        return true;
    }

    // =====================================================================
    // Upgrade
    // =====================================================================

    bool ensure_businesses(SqliteConnection& conn, std::string* error_message)
    {
        std::string kinds;
        for (const BusinessRules& k : kBusinessRules)
        {
            kinds += std::string(kinds.empty() ? "" : ",") + "\"" + k.role + "\":{\"years\":" + num(k.years) + ",\"running_pct\":" + num(k.running_pct) + ",\"most_owned\":" + num(k.most_owned) + ",\"reserve_months\":" + num(k.reserve_months) + "}";
        }
        const auto list = [](std::initializer_list<std::int64_t> values) {
            std::string out = "[";
            for (const std::int64_t v : values) out += (out.size() > 1U ? "," : "") + num(v);
            return out + "]";
        };
        const std::string config =
            "{\"kinds\":{" + kinds + "},\"usual_years\":" + num(kUsualYears) + ",\"found_pct\":" + num(kFoundPct) + ",\"sell_pct\":" + num(kSellPct) + ",\"first_name\":" + num(kFirstName) +
            ",\"cinemas\":{\"snacks_pct\":" + num(kSnacksPct) + ",\"fixed_pct\":" + num(kCinemaFixedPct) + ",\"floor_pct\":" + num(kCinemaFloorPct) + ",\"young_films_pct\":" + num(kYoungFilmsPct) + ",\"growth\":" +
            list({kGrownFilmsPct, kGrowingYears, kMostGrowthPct}) + ",\"first\":" + list({kFirstScreensLeast, kFirstScreensMostPct}) + ",\"more\":" + list({kNewScreensLeast, kNewScreensPct, kMostScreensPct}) +
            "},\"effects_tickets\":{\"team_year\":" + num(kTeamYearTickets) + ",\"team_work\":" + num(kTeamWorkTickets) + ",\"team_floor\":" + num(kTeamFloorTickets) + ",\"train\":" + num(kTrainTickets) + ",\"training\":" +
            list({kTrainSkill, kTrainReliability, kTrainName}) + ",\"first\":" + list({kFirstTeamsMost, kFirstSkill, kFirstReliability}) + "},\"labels_tickets\":{\"artist_year\":" + num(kArtistYearTickets) + ",\"records\":" +
            num(kArtistRecordTickets) + ",\"artist_floor\":" + num(kArtistFloorTickets) + ",\"promote\":" + list({kPromoteTickets, kPromoteName}) + ",\"artists\":" + list({kFirstArtistsLeast, kFirstArtistsMost, kMostArtists}) +
            ",\"luck_pct\":" + list({kRecordLuckLo, kRecordLuckHi}) + ",\"strength_bp\":" + list({label_strength_bp(0), label_strength_bp(1) - label_strength_bp(0)}) + "},\"wait_days\":" + list({kGrowEveryDays, kTrainEveryDays}) +
            ",\"lost_after_days\":" + num(kLostAfterDays) + ",\"own_films\":{\"screens_pct\":" + num(kOwnScreensPct) + ",\"min_occupancy_pct\":" + num(kOwnMinOccupancyPct) + ",\"songs_pct\":" + num(kOwnSongsPct) +
            ",\"titles_pct\":" + num(kOwnTitlesPct) + "},\"platforms\":{\"fixed_bp\":" + num(kPlatformFixedBp) + ",\"floor_bp\":" + num(kPlatformFloorBp) + ",\"promote_bp\":" + num(kPlatformPromoteBp) + ",\"films_pct\":" +
            num(kPlatformFilmsPct) + ",\"offers_a_month\":" + num(kPlatformOffersPerMonth) + ",\"first_countries_most\":" + num(kFirstCountriesMost) + ",\"share_bp\":" +
            list({kPlatformFirstShareBp, kPlatformLeastShareBp, kPlatformMostShareBp}) + ",\"half_wanted_ppm\":" + num(kPlatformHalfWanted) + "},\"founded_by\":\"player\"}";
        Sql ins(conn, "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
        ins.i(kRuleBusinesses).t("businesses").t(kBusinessesVersion).t("provisional").t(core::hash::to_hex64(core::hash::fnv1a64(config))).t(config);
        if (!ins.exec(error_message)) return false;
        // An older career knows what its companies took last year; without that they would all look alike.
        std::int64_t known = 0;
        if (!conn.query_int64("SELECT count(*) FROM business_year;", known)) return fail(error_message, conn.last_error());
        pc::CareerState state;
        if (known > 0 || !pc::read_career_state(conn, state, error_message)) return known > 0;
        const std::int32_t last = cal::date_from_minute(state.current_minute).year - 1;
        if (state.start_minute > cal::minute_from_date(cal::CivilDate{last, 1U, 2U})) return true;
        std::vector<Business> all;
        return load_businesses(conn, state.current_minute, all, error_message) && write_year(conn, all, last, error_message);
    }
}
