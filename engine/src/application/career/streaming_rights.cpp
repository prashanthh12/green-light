#include "streaming_rights.h"

#include "businesses.h"
#include "film_facts.h"
#include "release_operations.h"
#include "world_data_pack.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/hash/fnv1a.h"
#include "../../core/math/wide_arithmetic.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <optional>
#include <set>
#include <utility>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace rights_detail;

    namespace
    {
        namespace cal = core::calendar;
        constexpr std::int64_t kDay = cal::kCalMinutesPerDay;
        constexpr std::int64_t kHistoryYears = 5;        // platforms look this far back into the film library
        constexpr std::int64_t kCandidates = 24;
        constexpr std::int64_t kOffersPerMonth = 2;
        constexpr std::int64_t kViews12WeeksPct = 78;    // of the first year, with a 12% weekly pickup
        constexpr std::int64_t kPlatformRetryDays = 180;
        constexpr std::int64_t kNpcShelfDays = 120;      // an NPC film no distributor took is offered to platforms after this

        std::string payload(std::int64_t movie_id, std::int64_t platform_id, std::int64_t negotiation_id, std::int64_t grant_id)
        {
            std::string s = "{\"movie_id\":" + num(movie_id) + ",\"platform_id\":" + num(platform_id);
            if (negotiation_id > 0) s += ",\"negotiation_id\":" + num(negotiation_id);
            if (grant_id > 0) s += ",\"grant_id\":" + num(grant_id);
            return s + "}";
        }

        // ------------------------------------------------------------ what is known about platforms

        struct Platform
        {
            std::int64_t id = 0;
            std::string name;
            std::string currency;
            std::int64_t home = 0; // the market its books are kept in; its budget counts tickets there
            bool active = false;
            std::string executive;
            std::string genre1;
            std::string genre2;
            std::int64_t launched_at = 0;
            std::int64_t owner = 0; // the studio that founded it and still has it; 0 for all the others
            std::map<std::int64_t, std::int64_t> subscribers; // by market
            /** Its members, each counted by what a ticket is worth where they live. */
            std::int64_t members_worth(const std::map<std::int64_t, MarketFacts>& markets) const
            {
                std::int64_t n = 0;
                for (const auto& s : subscribers) n += counted_in(markets, s.second, s.first, home);
                return n;
            }
        };

        bool load_platform(SqliteConnection& conn, std::int64_t id, std::optional<Platform>& out, std::string* e)
        {
            out.reset();
            {
                Sql q(conn,
                    "SELECT c.id,c.name,c.operating_currency,c.status='active',f.executive,f.genre1,f.genre2,f.launched_at,c.home_market_id,"
                    "COALESCE((SELECT o.owner_id FROM ownership o WHERE o.company_id=c.id AND o.ended_at IS NULL),0) "
                    "FROM platform_profile f JOIN company c ON c.id=f.company_id WHERE c.id=?;");
                q.i(id);
                if (q.next())
                {
                    Platform p;
                    p.id = q.col_i(0);
                    p.name = q.col_t(1);
                    p.currency = q.col_t(2);
                    p.active = q.col_i(3) != 0;
                    p.executive = q.col_t(4);
                    p.genre1 = q.col_t(5);
                    p.genre2 = q.col_t(6);
                    p.launched_at = q.col_i(7);
                    p.home = q.col_i(8);
                    p.owner = q.col_i(9);
                    out = std::move(p);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            if (!out.has_value()) return true;
            Sql q(conn,
                "SELECT pm.market_id,COALESCE((SELECT s.subscribers FROM platform_subscribers s WHERE s.platform_id=pm.platform_id "
                "AND s.market_id=pm.market_id ORDER BY s.at_minute DESC LIMIT 1),0) FROM platform_market pm WHERE pm.platform_id=? ORDER BY pm.market_id;");
            q.i(id);
            while (q.next()) out->subscribers[q.col_i(0)] = q.col_i(1);
            return q.ok() ? true : q.fail_into(e);
        }

        std::int64_t language_bp(const Film& f, const std::string& market_language, const std::vector<std::string>& offered)
        {
            const bool original = std::find(offered.begin(), offered.end(), f.language) != offered.end();
            const bool local = std::find(offered.begin(), offered.end(), market_language) != offered.end();
            if (local) return market_language == f.language ? 10'000 : kDubbedBp;
            return original ? kSubtitledBp : kOtherLanguageBp;
        }

        /** Of the subscribers who know the film is there, how many (ppm) will watch it. */
        std::int64_t interest_ppm(std::int64_t appeal, const Platform& p, const Film& film)
        {
            const std::int64_t taste = of_mix(film.genre, film.second_genre, [&p](const std::string& g) -> std::int64_t { return g == p.genre1 ? 12'000 : (g == p.genre2 ? 11'000 : 9'500); });
            return appeal * appeal / 10'000 * kMaxReachBp / 100 * taste / 10'000;
        }

        std::int64_t promotion_bp(bool exclusive, bool premiere) { return premiere ? 800 : (exclusive ? 400 : 200); }

        bool count_other_platforms(SqliteConnection& conn, std::int64_t movie_id, std::int64_t platform_id, const LicenseTerms& t, std::int64_t& out,
                                   std::string* e)
        {
            const std::set<std::int64_t> wanted(t.markets.begin(), t.markets.end());
            std::set<std::int64_t> others;
            Sql q(conn,
                "SELECT g.grantee_id,rm.market_id FROM rights_grant g JOIN rights_market rm ON rm.grant_id=g.id "
                "WHERE g.movie_id=? AND g.grantee_id<>? AND g.state<>'draft' AND g.starts_at<? AND g.ends_at>? ORDER BY g.id,rm.market_id;");
            q.i(movie_id).i(platform_id).i(cal::add_months(t.starts_at, static_cast<std::int32_t>(t.months))).i(t.starts_at);
            while (q.next())
            {
                if (wanted.count(q.col_i(1)) != 0U) others.insert(q.col_i(0));
            }
            out = static_cast<std::int64_t>(others.size());
            return q.ok() ? true : q.fail_into(e);
        }

        std::int64_t freshness_at(const Film& f, std::int64_t starts_at)
        {
            if (!f.first_public.has_value()) return license_freshness_bp(0);
            return license_freshness_bp(std::max<std::int64_t>(0, (starts_at - *f.first_public) / kDay));
        }

        bool is_premiere(const Film& f, const LicenseTerms& t) { return t.exclusive && !f.seen && !f.run_planned; }

        bool screening_impression(SqliteConnection& conn, std::int64_t movie_id, std::int64_t platform_id, std::optional<std::int64_t>& out, std::string* e)
        {
            out.reset();
            Sql q(conn, "SELECT impression FROM license_screening WHERE movie_id=? AND platform_id=?;");
            q.i(movie_id).i(platform_id);
            if (q.next()) out = q.col_i(0);
            return q.ok() ? true : q.fail_into(e);
        }

        /** Nobody signs anything smaller. */
        std::int64_t least(const std::map<std::int64_t, MarketFacts>& markets) { return kMinDealTickets * money_scale_of(markets); }

        bool appraise(SqliteConnection& conn, const Film& f, const Platform& p, const std::map<std::int64_t, MarketFacts>& markets, const LicenseTerms& t,
                      LicenseAppraisal& out, std::string* e)
        {
            out = LicenseAppraisal{};
            out.unseen = !f.judged;
            out.premiere = is_premiere(f, t);
            std::int64_t audience = f.audience;
            bool screened = false;
            if (!f.judged)
            {
                std::optional<std::int64_t> impression;
                if (!screening_impression(conn, f.movie_id, p.id, impression, e)) return false;
                if (impression.has_value())
                {
                    audience = *impression;
                    screened = true;
                }
            }
            const std::int64_t fresh = freshness_at(f, t.starts_at);
            std::int64_t worth = 0; // the views, each counted by what a ticket is worth where it is watched
            for (std::int64_t m : t.markets)
            {
                const auto mit = markets.find(m);
                const auto sit = p.subscribers.find(m);
                if (mit == markets.end() || sit == p.subscribers.end()) continue;
                std::int64_t star = 0, genre = 0;
                if (!film_star_power(conn, f.movie_id, m, star, e) || !film_genre_fit(conn, m, f.genre, f.second_genre, genre, e)) return false;
                const std::int64_t known = clampv(known_in(f, markets, m) + promotion_bp(t.exclusive, out.premiere), 0, 10'000);
                std::int64_t views = scaled(sit->second, known, 10'000);
                views = scaled(views, interest_ppm(appeal_from(audience, star, genre), p, f), 1'000'000);
                views = scaled(views, language_bp(f, mit->second.language, t.languages), 10'000);
                views = scaled(views, fresh, 10'000);
                out.views_year += views;
                worth += counted_in(markets, views, m, p.home);
            }
            out.views_12_weeks = out.views_year * kViews12WeeksPct / 100;
            std::int64_t fair = scaled(worth, kViewValueBp * money_scale_of(markets), 10'000);
            fair = scaled(fair, license_term_bp(t.months), 10'000);
            if (!t.exclusive) fair = scaled(fair, kNonExclusiveBp, 10'000);
            std::int64_t others = 0;
            if (!count_other_platforms(conn, f.movie_id, p.id, t, others, e)) return false;
            for (std::int64_t i = 0; i < others; ++i) fair = scaled(fair, kSharedTitleBp, 10'000);
            if (out.premiere) fair = scaled(fair, kPremiereBp, 10'000);
            if (out.unseen && !screened) fair = scaled(fair, kUnseenBp, 10'000);
            // The player's platform starts with few members. Its people pay the least anybody signs for, rather than get no films at all.
            if (p.owner != 0 && out.views_year > 0) fair = std::max(fair, least(markets));
            out.fair_tickets = fair;
            out.fair_minor = paid_in(markets, fair, p.home, f.owner_market);
            return true;
        }

        std::int64_t bonus_target_for(const LicenseAppraisal& a, std::int64_t bonus_bp)
        {
            if (bonus_bp <= 0) return 0;
            return std::max<std::int64_t>(1, a.views_12_weeks * kBonusTargetBp / 10'000 / 100 * 100);
        }

        /** The most a platform pays up front for these terms, given how keen it is. */
        std::int64_t fee_limit(const LicenseAppraisal& a, const LicenseTerms& t, std::int64_t mood_bp)
        {
            const std::int64_t plan = t.payment_plan == "signing" ? 9'500 : (t.payment_plan == "instalments" ? 10'500 : 10'000);
            std::int64_t v = scaled(a.fair_minor, mood_bp, 10'000);
            v = scaled(v, plan, 10'000);
            return scaled(v, 10'000, 10'000 + t.bonus_bp * 3 / 10);
        }

        /** What members pay a platform of the player's own in a year. An old career, with its small amounts of money, has small platforms too. */
        std::int64_t year_of_members(const std::map<std::int64_t, MarketFacts>& markets, std::int64_t worth)
        {
            return scaled(scaled(worth * 12, kSubscriptionTicketsBp, 10'000), money_scale_of(markets), kMoneyScale);
        }

        std::int64_t film_budget_tickets(const Platform& p, const std::map<std::int64_t, MarketFacts>& markets) // a month
        {
            return scaled(scaled(p.members_worth(markets), kSubscriptionTicketsBp, 10'000), kFilmBudgetBp * money_scale_of(markets), 10'000);
        }

        /** What is left (tickets) of twelve months' film budget after the licences signed in the past year. */
        bool budget_left(SqliteConnection& conn, const Platform& p, const std::map<std::int64_t, MarketFacts>& markets, std::int64_t now, std::int64_t& out,
                         std::string* e)
        {
            std::int64_t price = 0, spent = 0;
            if (!tickets_worth(conn, p.id, 1, price, e)) return false;
            Sql q(conn, "SELECT COALESCE(sum(platform_fee_minor),0) FROM rights_grant WHERE grantee_id=? AND state<>'draft' AND signed_at>? AND grantor_id<>?;");
            q.i(p.id).i(now - 365 * kDay).i(p.owner); // what the player's own films cost is the player's decision
            if (!q.one(spent, e)) return false;
            if (p.owner != 0)
            {
                // Part of what comes in, in the beginning part of its first money, and never more than half of what it has.
                std::int64_t cash = 0;
                if (!pc::available_cash(conn, p.id, p.currency, cash, e)) return false;
                std::vector<StreamingCountry> known;
                if (!streaming_countries(conn, now, p.home, known, e)) return false;
                std::int64_t all = 0;
                for (const StreamingCountry& s : known) all += p.subscribers.count(s.market_id) != 0U ? s.year : 0;
                const std::int64_t year = std::max(year_of_members(markets, p.members_worth(markets)) * kPlatformFilmsPct / 100, scaled(all, kPlatformFilmsLeastBp, 10'000));
                out = std::max<std::int64_t>(0, std::min(cash / 2, year * price - spent) / std::max<std::int64_t>(1, price));
                return true;
            }
            out = std::max<std::int64_t>(0, film_budget_tickets(p, markets) * 12 - spent / std::max<std::int64_t>(1, price));
            return true;
        }

        // ------------------------------------------------------------ conflicts and terms

        /** The first signed grant that these terms would contradict; empty when there is none. */
        bool find_conflict(SqliteConnection& conn, std::int64_t movie_id, std::int64_t platform_id, const std::vector<std::int64_t>& markets,
                           const std::vector<std::string>& languages, bool exclusive, std::int64_t starts_at, std::int64_t ends_at, std::string& reason,
                           std::string* e)
        {
            reason.clear();
            Sql q(conn,
                "SELECT rm.market_id,m.name,co.name,g.exclusive,g.grantee_id,g.starts_at,g.ends_at,rl.language_code FROM rights_grant g "
                "JOIN company co ON co.id=g.grantee_id JOIN rights_market rm ON rm.grant_id=g.id JOIN market m ON m.id=rm.market_id "
                "JOIN rights_language rl ON rl.grant_id=g.id "
                "WHERE g.movie_id=? AND g.state<>'draft' AND g.starts_at<? AND g.ends_at>? ORDER BY g.starts_at,g.id,rm.market_id,rl.language_code;");
            q.i(movie_id).i(ends_at).i(starts_at);
            while (q.next())
            {
                const bool same = q.col_i(4) == platform_id;
                if (q.col_i(3) == 0 && !exclusive && !same) continue;
                if (std::find(markets.begin(), markets.end(), q.col_i(0)) == markets.end()) continue;
                if (std::find(languages.begin(), languages.end(), q.col_t(7)) == languages.end()) continue;
                const std::string until = " until " + date_text(q.col_i(6));
                if (same) reason = q.col_t(2) + " already holds these rights in " + q.col_t(1) + until + ".";
                else if (q.col_i(3) != 0) reason = q.col_t(2) + " has exclusive streaming rights in " + q.col_t(1) + until + ".";
                else reason = q.col_t(2) + " holds shared streaming rights in " + q.col_t(1) + until + ", so exclusive rights cannot be promised there.";
                return true;
            }
            return q.ok() ? true : q.fail_into(e);
        }

        std::int64_t ends_of(const LicenseTerms& t) { return cal::add_months(t.starts_at, static_cast<std::int32_t>(t.months)); }

        bool check_terms(SqliteConnection& conn, const std::optional<Film>& film, const std::optional<Platform>& platform,
                         const std::map<std::int64_t, MarketFacts>& markets, const LicenseTerms& t, std::int64_t now, std::int64_t min_lead_days,
                         std::string& reason, std::string* e)
        {
            reason.clear();
            auto refuse = [&](std::string why)
            {
                reason = std::move(why);
                return true;
            };
            if (!film.has_value()) return refuse("Only a finished film can be licensed.");
            if (film->stage == "cancelled") return refuse("This film was cancelled.");
            if (!platform.has_value()) return refuse("Unknown streaming platform.");
            if (!platform->active || platform->launched_at > now) return refuse(platform->name + " is not in business.");
            if (t.markets.empty()) return refuse("Choose at least one market.");
            if (std::set<std::int64_t>(t.markets.begin(), t.markets.end()).size() != t.markets.size()) return refuse("Each market can be listed once.");
            for (std::int64_t m : t.markets)
            {
                if (markets.count(m) == 0U) return refuse("Unknown market.");
                if (platform->subscribers.count(m) == 0U) return refuse(platform->name + " has no service in " + in_sentence(markets.at(m).name) + ".");
            }
            if (t.languages.empty()) return refuse("Choose at least one language.");
            if (std::set<std::string>(t.languages.begin(), t.languages.end()).size() != t.languages.size()) return refuse("Each language can be listed once.");
            for (const std::string& l : t.languages)
            {
                std::int64_t n = 0;
                Sql q(conn, "SELECT count(*) FROM language WHERE code=?;");
                q.t(l);
                if (!q.one(n, e)) return false;
                if (n == 0) return refuse("Unknown language.");
            }
            if (t.months < kMinLicenseMonths || t.months > kMaxLicenseMonths)
            {
                return refuse("A licence runs for " + num(kMinLicenseMonths) + " to " + num(kMaxLicenseMonths) + " months.");
            }
            if (t.payment_plan != "signing" && t.payment_plan != "split" && t.payment_plan != "instalments") return refuse("Unknown payment plan.");
            if (t.bonus_bp < 0 || t.bonus_bp > kMaxBonusBp) return refuse("The bonus can be at most " + num(kMaxBonusBp / 100) + "% of the fee.");
            const std::int64_t today = cal::start_of_day(now);
            if (t.starts_at != cal::start_of_day(t.starts_at)) return refuse("A licence starts at the beginning of a day.");
            if (t.starts_at < today + min_lead_days * kDay)
            {
                return refuse("The licence must start on " + date_text(today + min_lead_days * kDay) + " or later.");
            }
            if (t.starts_at > today + kMaxLicenseLeadDays * kDay) return refuse("The licence can start at most 18 months from now.");
            for (std::int64_t m : t.markets)
            {
                const auto it = film->openings.find(m);
                if (it == film->openings.end()) continue;
                const std::int64_t earliest = it->second + kMinTheatricalWindowDays * kDay;
                if (t.starts_at < earliest)
                {
                    return refuse("Cinemas in " + in_sentence(markets.at(m).name) + " keep the film for " + num(kMinTheatricalWindowDays) +
                                  " days first: streaming there can start on " + date_text(earliest) + ".");
                }
            }
            return find_conflict(conn, film->movie_id, platform->id, t.markets, t.languages, t.exclusive, t.starts_at, ends_of(t), reason, e);
        }

        bool terms_text(SqliteConnection& conn, const std::map<std::int64_t, MarketFacts>& markets, const LicenseTerms& t, std::string& out, std::string* e)
        {
            std::vector<std::string> where, spoken;
            for (std::int64_t m : t.markets)
            {
                const auto it = markets.find(m);
                if (it != markets.end()) where.push_back(in_sentence(it->second.name));
            }
            for (const std::string& l : t.languages)
            {
                Sql q(conn, "SELECT name FROM language WHERE code=?;");
                q.t(l);
                if (q.next()) spoken.push_back(q.col_t(0));
                if (!q.ok()) return q.fail_into(e);
            }
            out = std::string(t.exclusive ? "Exclusive" : "Shared") + " streaming rights in " + joined(where) + " for " + num(t.months) + " months from " +
                  date_text(t.starts_at) + ", in " + joined(spoken) + ". Payment: " +
                  (t.payment_plan == "signing" ? "all of the fee on signing"
                                               : (t.payment_plan == "split" ? "half on signing and half when it starts" : "four instalments from the start")) +
                  ".";
            return true;
        }

        // ------------------------------------------------------------ negotiations

        struct Negotiation
        {
            std::int64_t id = 0;
            std::int64_t movie_id = 0;
            std::int64_t platform_id = 0;
            std::int64_t producer_id = 0;
            std::string kind;
            std::int64_t mood = 10'000;
            std::string status;
            std::string awaiting;
        };

        struct Offer
        {
            std::int64_t id = 0;
            std::int64_t revision = 0;
            std::string from_side;
            bool is_final = false;
            std::string currency;
            std::int64_t bonus_target = 0;
            bool premiere = false;
            std::int64_t expires_at = 0;
            LicenseTerms terms;
        };

        bool load_negotiation(SqliteConnection& conn, std::int64_t id, std::optional<Negotiation>& out, std::string* e)
        {
            out.reset();
            Sql q(conn, "SELECT id,movie_id,platform_id,producer_id,kind,mood_bp,status,COALESCE(awaiting,'') FROM license_negotiation WHERE id=?;");
            q.i(id);
            if (q.next()) out = Negotiation{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3), q.col_t(4), q.col_i(5), q.col_t(6), q.col_t(7)};
            return q.ok() ? true : q.fail_into(e);
        }

        bool latest_offer(SqliteConnection& conn, std::int64_t negotiation_id, std::optional<Offer>& out, std::string* e)
        {
            out.reset();
            {
                Sql q(conn,
                    "SELECT id,revision,from_side,is_final,currency_code,bonus_target,premiere,expires_at,starts_at,months,exclusive,payment_plan,bonus_bp,"
                    "fee_minor FROM license_offer WHERE negotiation_id=? ORDER BY revision DESC LIMIT 1;");
                q.i(negotiation_id);
                if (q.next())
                {
                    Offer o;
                    o.id = q.col_i(0);
                    o.revision = q.col_i(1);
                    o.from_side = q.col_t(2);
                    o.is_final = q.col_i(3) != 0;
                    o.currency = q.col_t(4);
                    o.bonus_target = q.col_i(5);
                    o.premiere = q.col_i(6) != 0;
                    o.expires_at = q.col_i(7);
                    o.terms.starts_at = q.col_i(8);
                    o.terms.months = q.col_i(9);
                    o.terms.exclusive = q.col_i(10) != 0;
                    o.terms.payment_plan = q.col_t(11);
                    o.terms.bonus_bp = q.col_i(12);
                    o.terms.fee_minor = q.col_i(13);
                    out = std::move(o);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            if (!out.has_value()) return true;
            Sql m(conn, "SELECT market_id FROM license_offer_market WHERE offer_id=? ORDER BY market_id;");
            m.i(out->id);
            while (m.next()) out->terms.markets.push_back(m.col_i(0));
            if (!m.ok()) return m.fail_into(e);
            Sql l(conn, "SELECT language_code FROM license_offer_language WHERE offer_id=? ORDER BY language_code;");
            l.i(out->id);
            while (l.next()) out->terms.languages.push_back(l.col_t(0));
            return l.ok() ? true : l.fail_into(e);
        }

        bool producer_rounds(SqliteConnection& conn, std::int64_t negotiation_id, std::int64_t& out, std::string* e)
        {
            Sql q(conn, "SELECT count(*) FROM license_offer WHERE negotiation_id=? AND from_side='producer';");
            q.i(negotiation_id);
            return q.one(out, e);
        }

        bool open_negotiation(StudioContext& ctx, std::int64_t movie_id, std::int64_t platform_id, std::int64_t producer_id, const char* opened_by,
                              Negotiation& out, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            std::int64_t before = 0;
            {
                Sql q(conn, "SELECT count(*) FROM rights_grant WHERE movie_id=? AND +grantee_id=? AND state<>'draft';");
                q.i(movie_id).i(platform_id);
                if (!q.one(before, e)) return false;
            }
            out = Negotiation{0, movie_id, platform_id, producer_id, before > 0 ? "renewal" : "new", uniform_i64(ctx.rng(), 8'000, 12'000), "open", "platform"};
            Sql ins(conn,
                "INSERT INTO license_negotiation(movie_id,platform_id,producer_id,kind,opened_by,opened_at,mood_bp,status,awaiting) "
                "VALUES(?,?,?,?,?,?,?,'open','platform');");
            ins.i(movie_id).i(platform_id).i(producer_id).t(out.kind).t(opened_by).i(ctx.now()).i(out.mood);
            if (!ins.exec(e)) return false;
            out.id = pc::last_insert_id(conn);
            return true;
        }

        bool close_negotiation(SqliteConnection& conn, std::int64_t id, const char* status, const std::string& reason, std::int64_t now, std::string* e)
        {
            Sql u(conn, "UPDATE license_negotiation SET status=?,awaiting=NULL,closed_at=?,reason=? WHERE id=? AND status='open';");
            u.t(status).i(now).t(reason).i(id);
            return u.exec(e);
        }

        bool schedule_turn(StudioContext& ctx, std::int64_t negotiation_id, std::int64_t revision, std::int64_t days_lo, std::int64_t days_hi, std::string* e)
        {
            // drawn one after the other: inside one sum each compiler may choose its own order
            const std::int64_t days = uniform_i64(ctx.rng(), days_lo, days_hi), hour = uniform_i64(ctx.rng(), 9, 17);
            const std::int64_t due = cal::start_of_day(ctx.now()) + days * kDay + hour * 60;
            return ctx.schedule(due, kPriorityLicenseTurn, kEventLicenseTurn, negotiation_id, "{\"revision\":" + num(revision) + "}", e);
        }

        /** Puts an offer on the table: the next revision, answered by the other side. */
        bool put_offer(StudioContext& ctx, const Negotiation& n, bool from_producer, bool is_final, const LicenseTerms& t, const LicenseAppraisal& a,
                       const std::string& currency, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            std::int64_t revision = 0;
            {
                Sql q(conn, "SELECT COALESCE(max(revision),0)+1 FROM license_offer WHERE negotiation_id=?;");
                q.i(n.id);
                if (!q.one(revision, e)) return false;
            }
            const std::int64_t expires = cal::start_of_day(ctx.now()) + kOfferValidDays * kDay;
            Sql ins(conn,
                "INSERT INTO license_offer(negotiation_id,revision,from_side,is_final,fee_minor,currency_code,exclusive,starts_at,months,payment_plan,bonus_bp,"
                "bonus_target,premiere,created_at,expires_at) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?);");
            ins.i(n.id).i(revision).t(from_producer ? "producer" : "platform").i(is_final ? 1 : 0).i(t.fee_minor).t(currency).i(t.exclusive ? 1 : 0)
                .i(t.starts_at).i(t.months).t(t.payment_plan).i(t.bonus_bp).i(bonus_target_for(a, t.bonus_bp)).i(a.premiere ? 1 : 0).i(ctx.now()).i(expires);
            if (!ins.exec(e)) return false;
            const std::int64_t offer_id = pc::last_insert_id(conn);
            for (std::int64_t m : t.markets)
            {
                Sql q(conn, "INSERT INTO license_offer_market(offer_id,market_id) VALUES(?,?);");
                q.i(offer_id).i(m);
                if (!q.exec(e)) return false;
            }
            for (const std::string& l : t.languages)
            {
                Sql q(conn, "INSERT INTO license_offer_language(offer_id,language_code) VALUES(?,?);");
                q.i(offer_id).t(l);
                if (!q.exec(e)) return false;
            }
            Sql u(conn, "UPDATE license_negotiation SET awaiting=? WHERE id=?;");
            u.t(from_producer ? "platform" : "producer").i(n.id);
            if (!u.exec(e)) return false;
            const bool someone_answers = from_producer || n.producer_id != ctx.state().player_company_id;
            if (someone_answers) return schedule_turn(ctx, n.id, revision, kReplyDaysLo, kReplyDaysHi, e);
            return ctx.schedule(expires, kPriorityLicenseLapse, kEventLicenseLapse, n.id, "{\"revision\":" + num(revision) + "}", e);
        }

        // ------------------------------------------------------------ signing and payments

        struct Payment
        {
            std::int64_t id = 0;
            std::int64_t grant_id = 0;
            std::string kind;
            std::int64_t ordinal = 0;
            std::int64_t amount = 0;
            std::int64_t platform_amount = 0;
            std::string source_key;
        };

        std::string fee_commitment(std::int64_t grant_id) { return "license:" + num(grant_id); }
        std::string bonus_commitment(std::int64_t grant_id) { return "license:" + num(grant_id) + ":bonus"; }

        /** Moves one payment: the platform's reserve pays, the producer receives the amounts fixed at signing. */
        bool settle_payment(SqliteConnection& conn, const Payment& p, std::int64_t at, std::string* e)
        {
            std::int64_t producer = 0, platform = 0, project = 0;
            std::string currency, platform_currency, title;
            {
                Sql q(conn,
                    "SELECT g.grantor_id,g.grantee_id,g.currency_code,g.platform_currency,mv.title,mv.project_id FROM rights_grant g "
                    "JOIN movie mv ON mv.id=g.movie_id WHERE g.id=?;");
                q.i(p.grant_id);
                if (!q.next()) return q.ok() ? fail(e, "Licence payment without a licence.") : q.fail_into(e);
                producer = q.col_i(0);
                platform = q.col_i(1);
                currency = q.col_t(2);
                platform_currency = q.col_t(3);
                title = q.col_t(4);
                project = q.col_i(5);
            }
            const std::string reserve = p.kind == "bonus" ? bonus_commitment(p.grant_id) : fee_commitment(p.grant_id);
            std::optional<std::int64_t> commitment;
            if (!pc::find_commitment(conn, reserve, commitment, nullptr, e)) return false;
            const std::string memo = (p.kind == "bonus" ? "Streaming bonus: " : "Streaming licence: ") + title;
            if (!pc::pay_expense(conn, platform, platform_currency, pc::kAccountContentLicences, p.platform_amount, p.source_key + ":platform",
                                 "license:" + num(p.grant_id), memo, at, commitment, nullptr, e))
            {
                return false;
            }
            pc::LedgerPosting in;
            in.company_id = producer;
            in.currency_code = currency;
            in.source_key = p.source_key;
            in.business_group = "project:" + num(project);
            in.memo = memo;
            in.at_minute = at;
            in.lines = {{pc::kAccountCash, p.amount, 0}, {pc::kAccountStreamingRevenue, 0, p.amount}};
            if (!pc::post_entry(conn, in, nullptr, e)) return false;
            Sql u(conn, "UPDATE license_payment SET state='paid',paid_at=? WHERE id=? AND state='scheduled';");
            u.i(at).i(p.id);
            if (!u.exec(e)) return false;
            if (pc::rows_changed(conn) != 1) return fail(e, "Licence payment was already settled.");
            std::int64_t open = 0;
            Sql left(conn, "SELECT count(*) FROM license_payment WHERE grant_id=? AND kind=? AND state='scheduled';");
            left.i(p.grant_id).t(p.kind);
            if (!left.one(open, e)) return false;
            return open > 0 || !commitment.has_value() || pc::close_commitment(conn, *commitment, true, at, e);
        }

        bool add_payment(SqliteConnection& conn, std::int64_t grant_id, const char* kind, std::int64_t ordinal, std::int64_t due_at, std::int64_t amount,
                         std::int64_t platform_amount, Payment& out, std::string* e)
        {
            out = Payment{0, grant_id, kind, ordinal, amount, platform_amount, "license:" + num(grant_id) + ":" + kind + ":" + num(ordinal)};
            Sql ins(conn,
                "INSERT INTO license_payment(grant_id,kind,ordinal,due_at,amount_minor,platform_minor,state,source_key) VALUES(?,?,?,?,?,?,'scheduled',?);");
            ins.i(grant_id).t(kind).i(ordinal).i(due_at).i(amount).i(platform_amount).t(out.source_key);
            if (!ins.exec(e)) return false;
            out.id = pc::last_insert_id(conn);
            return true;
        }

        /** Ends open talks about the film that the new grant makes impossible. */
        bool close_contradicted(SqliteConnection& conn, std::int64_t movie_id, std::int64_t signed_negotiation, std::int64_t now, std::string* e)
        {
            std::vector<std::pair<std::int64_t, std::int64_t>> open;
            {
                Sql q(conn, "SELECT id,platform_id FROM license_negotiation WHERE movie_id=? AND status='open' AND id<>? ORDER BY id;");
                q.i(movie_id).i(signed_negotiation);
                while (q.next()) open.emplace_back(q.col_i(0), q.col_i(1));
                if (!q.ok()) return q.fail_into(e);
            }
            for (const auto& [id, platform_id] : open)
            {
                std::optional<Offer> o;
                if (!latest_offer(conn, id, o, e)) return false;
                if (!o.has_value()) continue;
                std::string why;
                if (!find_conflict(conn, movie_id, platform_id, o->terms.markets, o->terms.languages, o->terms.exclusive, o->terms.starts_at, ends_of(o->terms),
                                   why, e))
                {
                    return false;
                }
                if (!why.empty() && !close_negotiation(conn, id, "withdrawn", "The rights went elsewhere: " + why, now, e)) return false;
            }
            return true;
        }

        /**
         * Turns the offer on the table into a signed grant. `refused` explains
         * a business reason that prevents it; a false result is a real error.
         */
        bool sign_license(StudioContext& ctx, const Negotiation& n, const Offer& o, std::string& refused, std::int64_t& grant_id, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t now = ctx.now();
            const LicenseTerms& t = o.terms;
            std::optional<Film> film;
            std::optional<Platform> platform;
            std::map<std::int64_t, MarketFacts> markets;
            if (!load_film(conn, n.movie_id, now, film, e) || !load_platform(conn, n.platform_id, platform, e) || !load_markets(conn, markets, e)) return false;
            if (!check_terms(conn, film, platform, markets, t, now, 1, refused, e)) return false;
            if (!refused.empty()) return true;
            if (film->owner_id != n.producer_id)
            {
                refused = "The film has a new owner.";
                return true;
            }
            if (o.premiere && !is_premiere(*film, t))
            {
                refused = "This price was for the film's first showing, and that is no longer possible.";
                return true;
            }
            LicenseAppraisal a;
            if (!appraise(conn, *film, *platform, markets, t, a, e)) return false;

            // The platform's side is converted once, at the exchange rate of the day, and never repriced.
            ExchangeQuote rate;
            if (!exchange_quote(conn, o.currency, platform->currency, rate, e)) return false;
            const std::int64_t bonus = scaled(t.fee_minor, t.bonus_bp, 10'000);
            const std::int64_t platform_fee = std::max<std::int64_t>(1, rate(t.fee_minor));
            const std::int64_t platform_bonus = bonus > 0 ? std::max<std::int64_t>(1, rate(bonus)) : 0;
            std::int64_t available = 0;
            if (!pc::available_cash(conn, n.platform_id, platform->currency, available, e)) return false;
            if (available < platform_fee + platform_bonus)
            {
                refused = platform->name + " cannot afford this licence.";
                return true;
            }

            const bool has_bonus = o.bonus_target > 0 && bonus > 0;
            Sql g(conn,
                "INSERT INTO rights_grant(negotiation_id,offer_id,movie_id,grantor_id,grantee_id,rights_kind,exclusive,premiere,starts_at,ends_at,signed_at,"
                "currency_code,fee_minor,platform_currency,platform_fee_minor,payment_plan,bonus_minor,platform_bonus_minor,bonus_target,bonus_state,"
                "expected_views,state,agreement_version,rule_version_id) "
                "VALUES(?,?,?,?,?,'streaming',?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,'draft',?,?);");
            g.i(n.id).i(o.id).i(n.movie_id).i(n.producer_id).i(n.platform_id).i(t.exclusive ? 1 : 0).i(o.premiere ? 1 : 0).i(t.starts_at).i(ends_of(t)).i(now)
                .t(o.currency).i(t.fee_minor).t(platform->currency).i(platform_fee).t(t.payment_plan).i(has_bonus ? bonus : 0).i(has_bonus ? platform_bonus : 0)
                .i(has_bonus ? o.bonus_target : 0).t(has_bonus ? "pending" : "none").i(a.views_12_weeks).t(kStreamingVersion).i(kRuleStreaming);
            if (!g.exec(e)) return false;
            grant_id = pc::last_insert_id(conn);
            for (std::int64_t m : t.markets)
            {
                Sql q(conn, "INSERT INTO rights_market(grant_id,market_id) VALUES(?,?);");
                q.i(grant_id).i(m);
                if (!q.exec(e)) return false;
            }
            for (const std::string& l : t.languages)
            {
                Sql q(conn, "INSERT INTO rights_language(grant_id,language_code) VALUES(?,?);");
                q.i(grant_id).t(l);
                if (!q.exec(e)) return false;
            }
            Sql s(conn, "UPDATE rights_grant SET state='signed' WHERE id=?;");
            s.i(grant_id);
            if (!s.exec(e)) return false;
            if (!close_negotiation(conn, n.id, "signed", "", now, e) || !close_contradicted(conn, n.movie_id, n.id, now, e)) return false;

            std::int64_t reserve = 0;
            if (!pc::create_commitment(conn, n.platform_id, std::nullopt, fee_commitment(grant_id), platform->currency, platform_fee, now, reserve, e)) return false;
            if (has_bonus &&
                !pc::create_commitment(conn, n.platform_id, std::nullopt, bonus_commitment(grant_id), platform->currency, platform_bonus, now, reserve, e))
            {
                return false;
            }
            std::vector<std::int64_t> due;
            if (t.payment_plan == "signing") due = {now};
            else if (t.payment_plan == "split") due = {now, t.starts_at};
            else
            {
                const std::int64_t step = std::min<std::int64_t>(90, (ends_of(t) - t.starts_at) / kDay / 4);
                for (std::int64_t i = 0; i < 4; ++i) due.push_back(t.starts_at + i * step * kDay);
            }
            const std::int64_t parts = static_cast<std::int64_t>(due.size());
            std::int64_t paid = 0, platform_paid = 0;
            std::vector<std::pair<std::int64_t, Payment>> schedule; // written in full first: the reserve closes with the last open payment
            for (std::int64_t i = 0; i < parts; ++i)
            {
                const bool last = i + 1 == parts;
                const std::int64_t amount = last ? t.fee_minor - paid : t.fee_minor / parts;
                const std::int64_t converted = last ? platform_fee - platform_paid : platform_fee / parts;
                paid += amount;
                platform_paid += converted;
                if (amount <= 0 || converted <= 0) return fail(e, "Licence fee is too small to pay in parts.");
                const std::int64_t at = due[static_cast<std::size_t>(i)];
                Payment p;
                if (!add_payment(conn, grant_id, "fee", i + 1, at, amount, converted, p, e)) return false;
                schedule.emplace_back(at, p);
            }
            for (const auto& [at, p] : schedule)
            {
                if (at <= now)
                {
                    if (!settle_payment(conn, p, now, e)) return false;
                }
                else if (!ctx.schedule(at, kPriorityLicensePayment, kEventLicensePayment, p.id, "{}", e)) return false;
            }
            return ctx.schedule(t.starts_at, kPriorityLicensePremiere, kEventLicensePremiere, grant_id, "{}", e) &&
                   ctx.schedule(t.starts_at + kReviewDays * kDay, kPriorityLicenseReview, kEventLicenseReview, grant_id, "{}", e) &&
                   ctx.schedule(ends_of(t), kPriorityLicenseEnds, kEventLicenseEnds, grant_id, "{}", e);
        }

        bool notify_signed(StudioContext& ctx, const Negotiation& n, const Offer& o, std::int64_t grant_id, const char* lead, std::string* e)
        {
            if (n.producer_id != ctx.state().player_company_id) return true;
            SqliteConnection& conn = ctx.conn();
            std::optional<Film> film;
            std::optional<Platform> platform;
            std::map<std::int64_t, MarketFacts> markets;
            std::string text;
            if (!load_film(conn, n.movie_id, ctx.now(), film, e) || !load_platform(conn, n.platform_id, platform, e) || !load_markets(conn, markets, e) ||
                !terms_text(conn, markets, o.terms, text, e))
            {
                return false;
            }
            std::string body = std::string(lead) + " " + text + " Fee " + money(conn, o.terms.fee_minor, o.currency) + ", fixed whatever the film does.";
            if (o.terms.bonus_bp > 0)
            {
                body += " A bonus of " + money(conn, scaled(o.terms.fee_minor, o.terms.bonus_bp, 10'000), o.currency) + " follows if it reaches " +
                        grouped(o.bonus_target) + " views in 12 weeks.";
            }
            if (o.premiere) body += " The film opens on the platform: no cinema can show it before then.";
            return ctx.notify_player(n.producer_id, "license.signed", "Licence signed: " + film->title + " on " + platform->name, body,
                                     payload(n.movie_id, n.platform_id, n.id, grant_id), e);
        }

        // ------------------------------------------------------------ the platform's side

        std::string offer_line(SqliteConnection& conn, const Offer& o)
        {
            std::string s = "Fee " + money(conn, o.terms.fee_minor, o.currency) + ".";
            if (o.terms.bonus_bp > 0)
            {
                s += " Bonus " + money(conn, scaled(o.terms.fee_minor, o.terms.bonus_bp, 10'000), o.currency) + " at " + grouped(o.bonus_target) +
                     " views in 12 weeks.";
            }
            return s;
        }

        /** What a platform asks for when it comes to the studio itself. Leaves `t.markets` empty when nothing is free. */
        bool draft_platform_terms(StudioContext& ctx, const Film& f, const Platform& p, const std::map<std::int64_t, MarketFacts>& markets, bool renewal,
                                  LicenseTerms& t, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            t = LicenseTerms{};
            constexpr std::int64_t kLengths[] = {12, 18, 24, 36};
            constexpr const char* kPlans[] = {"split", "split", "signing", "instalments"};
            t.months = kLengths[uniform_index(ctx.rng(), 4)];
            t.payment_plan = kPlans[uniform_index(ctx.rng(), 4)];
            t.exclusive = uniform_i64(ctx.rng(), 0, 99) < 65;
            t.bonus_bp = uniform_i64(ctx.rng(), 0, 99) < 30 ? 1'500 : 0;
            const std::int64_t today = cal::start_of_day(ctx.now());
            t.starts_at = today + uniform_i64(ctx.rng(), 30, 60) * kDay;
            std::vector<std::int64_t> wanted;
            if (renewal)
            {
                std::int64_t old = 0;
                {
                    Sql q(conn,
                        "SELECT id,ends_at,exclusive FROM rights_grant WHERE movie_id=? AND +grantee_id=? AND state<>'draft' ORDER BY ends_at DESC,id DESC LIMIT 1;");
                    q.i(f.movie_id).i(p.id);
                    if (q.next())
                    {
                        old = q.col_i(0);
                        t.starts_at = std::max(t.starts_at, q.col_i(1));
                        t.exclusive = q.col_i(2) != 0;
                    }
                    if (!q.ok()) return q.fail_into(e);
                }
                Sql q(conn, "SELECT market_id FROM rights_market WHERE grant_id=? ORDER BY market_id;");
                q.i(old);
                while (q.next()) wanted.push_back(q.col_i(0));
                if (!q.ok()) return q.fail_into(e);
            }
            else
            {
                for (const auto& s : p.subscribers) wanted.push_back(s.first);
            }
            for (std::int64_t m : wanted)
            {
                const auto it = f.openings.find(m);
                if (it != f.openings.end()) t.starts_at = std::max(t.starts_at, it->second + kStandardTheatricalWindowDays * kDay);
            }
            std::set<std::string> languages{f.language};
            for (std::int64_t m : wanted) languages.insert(markets.at(m).language);
            t.languages.assign(languages.begin(), languages.end());
            for (int attempt = 0; attempt < 2 && t.markets.empty(); ++attempt)
            {
                if (attempt == 1)
                {
                    if (!t.exclusive) break;
                    t.exclusive = false; // someone shares the film already: ask for shared rights instead
                }
                for (std::int64_t m : wanted)
                {
                    std::string why;
                    if (!find_conflict(conn, f.movie_id, p.id, {m}, t.languages, t.exclusive, t.starts_at, ends_of(t), why, e)) return false;
                    if (why.empty()) t.markets.push_back(m);
                }
            }
            return true;
        }

        bool platform_opens(StudioContext& ctx, const Negotiation& n, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            std::optional<Film> film;
            std::optional<Platform> platform;
            std::map<std::int64_t, MarketFacts> markets;
            if (!load_film(conn, n.movie_id, ctx.now(), film, e) || !load_platform(conn, n.platform_id, platform, e) || !load_markets(conn, markets, e)) return false;
            if (!film.has_value() || !platform.has_value()) return close_negotiation(conn, n.id, "withdrawn", "", ctx.now(), e);
            LicenseTerms t;
            if (!draft_platform_terms(ctx, *film, *platform, markets, n.kind == "renewal", t, e)) return false;
            std::string why;
            if (!check_terms(conn, film, platform, markets, t, ctx.now(), kMinLicenseLeadDays, why, e)) return false;
            if (!why.empty()) return close_negotiation(conn, n.id, "withdrawn", why, ctx.now(), e);
            LicenseAppraisal a;
            std::int64_t left = 0, left_minor = 0;
            if (!appraise(conn, *film, *platform, markets, t, a, e) || !budget_left(conn, *platform, markets, ctx.now(), left, e)) return false;
            left_minor = paid_in(markets, left, platform->home, film->owner_market);
            if (std::min(a.fair_tickets, left) < least(markets)) return close_negotiation(conn, n.id, "withdrawn", "", ctx.now(), e);
            studio_detail::CompanyInfo producer;
            if (!studio_detail::load_company(conn, n.producer_id, producer, e)) return false;
            t.fee_minor = round_price(std::min(fee_limit(a, t, n.mood), left_minor) * 78 / 100, unit_of(conn, producer.currency));
            if (!put_offer(ctx, n, false, false, t, a, producer.currency, e)) return false;
            if (n.producer_id != ctx.state().player_company_id) return true;
            std::optional<Offer> o;
            std::string text;
            if (!latest_offer(conn, n.id, o, e) || !terms_text(conn, markets, t, text, e)) return false;
            return ctx.notify_player(n.producer_id, "license.offer",
                                     platform->name + (n.kind == "renewal" ? " wants to renew " : " wants to license ") + film->title,
                                     platform->executive + " of " + platform->name + " makes an offer. " + offer_line(conn, *o) + " " + text +
                                         " The offer stands until " + date_text(o->expires_at) + ".",
                                     payload(n.movie_id, n.platform_id, n.id, 0), e);
        }

        bool platform_answers(StudioContext& ctx, const Negotiation& n, const Offer& asked, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            std::optional<Film> film;
            std::optional<Platform> platform;
            std::map<std::int64_t, MarketFacts> markets;
            if (!load_film(conn, n.movie_id, ctx.now(), film, e) || !load_platform(conn, n.platform_id, platform, e) || !load_markets(conn, markets, e)) return false;
            auto decline = [&](const std::string& why)
            {
                if (!close_negotiation(conn, n.id, "declined", why, ctx.now(), e)) return false;
                return ctx.notify_player(n.producer_id, "license.declined", platform->name + " passes on " + film->title, platform->executive + ": " + why,
                                         payload(n.movie_id, n.platform_id, n.id, 0), e);
            };
            std::string why;
            if (!check_terms(conn, film, platform, markets, asked.terms, ctx.now(), 1, why, e)) return false;
            if (!film.has_value() || !platform.has_value()) return close_negotiation(conn, n.id, "withdrawn", why, ctx.now(), e);
            if (!why.empty()) return decline(why);
            LicenseAppraisal a;
            std::int64_t left = 0, left_minor = 0, rounds = 0;
            if (!appraise(conn, *film, *platform, markets, asked.terms, a, e) || !budget_left(conn, *platform, markets, ctx.now(), left, e) ||
                !producer_rounds(conn, n.id, rounds, e))
            {
                return false;
            }
            left_minor = paid_in(markets, left, platform->home, film->owner_market);
            if (a.fair_tickets < least(markets)) return decline("Too few of our members would watch it.");
            if (left < least(markets)) return decline("Our film budget is spent for now.");
            const std::int64_t limit = std::min(fee_limit(a, asked.terms, n.mood), left_minor);
            if (asked.terms.fee_minor <= limit)
            {
                std::string refused;
                std::int64_t grant_id = 0;
                if (!sign_license(ctx, n, asked, refused, grant_id, e)) return false;
                if (!refused.empty()) return decline(refused);
                return notify_signed(ctx, n, asked, grant_id, (platform->name + " accepts your terms.").c_str(), e);
            }
            if (asked.terms.fee_minor / 5 * 2 > limit) return decline("The fee is far above what the film is worth to us.");
            const bool final_offer = rounds >= kMaxProducerRounds;
            LicenseTerms t = asked.terms;
            t.fee_minor = round_price(limit * (final_offer ? 95 : (rounds >= 2 ? 88 : 80)) / 100, unit_of(conn, asked.currency));
            if (!put_offer(ctx, n, false, final_offer, t, a, asked.currency, e)) return false;
            if (n.producer_id != ctx.state().player_company_id) return true;
            std::optional<Offer> o;
            std::string text;
            if (!latest_offer(conn, n.id, o, e) || !terms_text(conn, markets, t, text, e)) return false;
            return ctx.notify_player(n.producer_id, "license.offer", platform->name + (final_offer ? " makes a final offer for " : " answers with an offer for ") + film->title,
                                     platform->executive + " of " + platform->name + " makes a counter-offer. " + offer_line(conn, *o) + " " + text +
                                         " The offer stands until " + date_text(o->expires_at) + ".",
                                     payload(n.movie_id, n.platform_id, n.id, 0), e);
        }

        /** An NPC studio answers a platform's offer through the same commands the player uses. */
        bool npc_answers(StudioContext& ctx, const Negotiation& n, const Offer& offered, std::string* e)
        {
            LicenseAppraisal a;
            std::int64_t rounds = 0;
            if (!appraise_license(ctx.conn(), n.movie_id, n.platform_id, offered.terms, ctx.now(), a, e) || !producer_rounds(ctx.conn(), n.id, rounds, e)) return false;
            StudioArgs args;
            args.negotiation_id = n.id;
            const std::int64_t reserve = a.fair_minor * uniform_i64(ctx.rng(), 68, 92) / 100;
            if (offered.terms.fee_minor >= reserve)
            {
                if (apply_studio_action(ctx, n.producer_id, StudioAction::AcceptLicense, args).ok) return true;
            }
            else if (!offered.is_final && rounds < kMaxProducerRounds)
            {
                args.movie_id = n.movie_id;
                args.platform_id = n.platform_id;
                args.starts_at = offered.terms.starts_at;
                args.months = offered.terms.months;
                args.markets = offered.terms.markets;
                args.languages = offered.terms.languages;
                args.exclusive = offered.terms.exclusive;
                args.payment_plan = offered.terms.payment_plan;
                args.bonus_bp = offered.terms.bonus_bp;
                args.amount_minor = std::max(offered.terms.fee_minor + 1, round_price(a.fair_minor * (112 - 6 * rounds) / 100, unit_of(ctx.conn(), offered.currency)));
                if (apply_studio_action(ctx, n.producer_id, StudioAction::OfferLicense, args).ok) return true;
            }
            const OpResult r = apply_studio_action(ctx, n.producer_id, StudioAction::DeclineLicense, args);
            return r.ok || r.code != "failed" ? true : fail(e, r.message);
        }

        // ------------------------------------------------------------ audience

        /** Books the views since the last report of the titles that are due: weekly while new, then monthly. */
        bool report_views(StudioContext& ctx, std::int64_t only_grant, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t now = ctx.now();
            const bool month_start = cal::date_from_minute(now).day <= 7U;
            struct Title
            {
                std::int64_t grant_id, market_id, awareness, interest, satisfaction, completion, views, minutes, completions, from, starts_at, runtime, subscribers;
            };
            std::vector<Title> titles;
            {
                Sql q(conn,
                    "SELECT t.grant_id,t.market_id,t.awareness,t.interest_ppm,t.satisfaction,t.completion_bp,t.views,t.viewing_minutes,t.completions,"
                    "t.reported_until,g.starts_at,mv.runtime_minutes,COALESCE((SELECT s.subscribers FROM platform_subscribers s WHERE s.platform_id=g.grantee_id "
                    "AND s.market_id=t.market_id ORDER BY s.at_minute DESC LIMIT 1),0) FROM rights_grant g JOIN streaming_title t ON t.grant_id=g.id "
                    "JOIN movie mv ON mv.id=g.movie_id WHERE g.state='streaming' AND (?=0 OR g.id=?) ORDER BY t.grant_id,t.market_id;");
                q.i(only_grant).i(only_grant);
                while (q.next())
                {
                    const Title t{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3), q.col_i(4), q.col_i(5), q.col_i(6), q.col_i(7), q.col_i(8), q.col_i(9),
                                  q.col_i(10), q.col_i(11), q.col_i(12)};
                    if (t.from >= now) continue;
                    if (only_grant == 0 && now - t.starts_at > kWeeklyReportDays * kDay && !month_start) continue;
                    titles.push_back(t);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            for (Title& t : titles)
            {
                std::int64_t viewed = 0;
                const std::int64_t noise = uniform_i64(ctx.rng(), 9'000, 11'000);
                for (std::int64_t days = (now - t.from) / kDay; days > 0; days -= 7)
                {
                    const std::int64_t part = std::min<std::int64_t>(7, days);
                    const std::int64_t audience = scaled(scaled(t.subscribers, t.awareness, 10'000), t.interest, 1'000'000);
                    const std::int64_t waiting = std::max<std::int64_t>(0, audience - t.views - viewed);
                    viewed += scaled(scaled(waiting, kWeeklyPickupBp * part, 70'000), noise, 10'000);
                    // People recommend what they enjoyed: a film better than its reputation keeps finding viewers.
                    t.awareness = clampv(t.awareness + t.awareness * (t.satisfaction - 4'500) / 10'000 * 15 / 100 * part / 7, 100, 10'000);
                }
                const std::int64_t finished = scaled(viewed, t.completion, 10'000);
                const std::int64_t minutes = finished * t.runtime + (viewed - finished) * t.runtime * 35 / 100;
                Sql r(conn, "INSERT INTO streaming_report(grant_id,market_id,period_start,period_end,views,viewing_minutes,completions) VALUES(?,?,?,?,?,?,?);");
                r.i(t.grant_id).i(t.market_id).i(t.from).i(now).i(viewed).i(minutes).i(finished);
                if (!r.exec(e)) return false;
                Sql u(conn,
                    "UPDATE streaming_title SET awareness=?,views=views+?,viewing_minutes=viewing_minutes+?,completions=completions+?,reported_until=? "
                    "WHERE grant_id=? AND market_id=?;");
                u.i(t.awareness).i(viewed).i(minutes).i(finished).i(now).i(t.grant_id).i(t.market_id);
                if (!u.exec(e)) return false;
            }
            return true;
        }

        struct Grant
        {
            std::int64_t id = 0;
            std::int64_t movie_id = 0;
            std::int64_t producer_id = 0;
            std::int64_t platform_id = 0;
            bool exclusive = false;
            bool premiere = false;
            std::int64_t starts_at = 0;
            std::int64_t ends_at = 0;
            std::string state;
            std::string bonus_state;
            std::int64_t bonus = 0;
            std::int64_t platform_bonus = 0;
            std::int64_t bonus_target = 0;
            std::string currency;
            std::int64_t expected = 0;
        };

        bool load_grant(SqliteConnection& conn, std::int64_t id, std::optional<Grant>& out, std::string* e)
        {
            out.reset();
            Sql q(conn,
                "SELECT id,movie_id,grantor_id,grantee_id,exclusive,premiere,starts_at,ends_at,state,bonus_state,bonus_minor,platform_bonus_minor,bonus_target,"
                "currency_code,expected_views FROM rights_grant WHERE id=?;");
            q.i(id);
            if (q.next())
            {
                out = Grant{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3), q.col_i(4) != 0, q.col_i(5) != 0, q.col_i(6), q.col_i(7), q.col_t(8), q.col_t(9),
                            q.col_i(10), q.col_i(11), q.col_i(12), q.col_t(13), q.col_i(14)};
            }
            return q.ok() ? true : q.fail_into(e);
        }

        bool grant_views(SqliteConnection& conn, std::int64_t grant_id, std::int64_t& out, std::string* e)
        {
            Sql q(conn, "SELECT COALESCE(sum(views),0) FROM streaming_title WHERE grant_id=?;");
            q.i(grant_id);
            return q.one(out, e);
        }

        std::int64_t next_monday(std::int64_t now)
        {
            return now - now % cal::kCalMinutesPerWeek + cal::kCalMinutesPerWeek; // the calendar's first minute was a Monday
        }

        // ------------------------------------------------------------ platforms as businesses

        std::int64_t adoption_now(std::int64_t mature_bp, std::int64_t now)
        {
            const cal::CivilDate d = cal::date_from_minute(now);
            const std::int64_t a = streaming_adoption_bp(mature_bp, d.year);
            return a + (streaming_adoption_bp(mature_bp, d.year + 1) - a) * static_cast<std::int64_t>(d.month - 1U) / 12;
        }

        std::int64_t members_of_all(std::int64_t population, std::int64_t adoption_bp) { return scaled(population, adoption_bp, 10'000) * (100 - kUnsimulatedServicesPct) / 100; }

        /**
         * People join the player's platform for the films they want to see there, and for its name. Its share of a country moves a third of the
         * way towards what its films are good for, every time members are counted.
         */
        bool move_own_shares(SqliteConnection& conn, std::int64_t now, std::string* e)
        {
            struct Row
            {
                std::int64_t platform_id, market_id, share, reputation, wanted;
            };
            std::vector<Row> rows;
            {
                // How many of its films one member wants to see (in millionths of a film); shared films and those of the year before count half.
                Sql q(conn,
                    "SELECT pm.platform_id,pm.market_id,pm.share_bp,co.reputation,COALESCE((SELECT sum(t.awareness*t.interest_ppm/10000*(1+g.exclusive)/2/(1+(g.starts_at<?1))) FROM rights_grant g "
                    "JOIN streaming_title t ON t.grant_id=g.id AND t.market_id=pm.market_id WHERE g.grantee_id=pm.platform_id AND g.state='streaming'),0) "
                    "FROM ownership o JOIN platform_market pm ON pm.platform_id=o.company_id JOIN company co ON co.id=o.company_id WHERE o.kind='ott' AND o.ended_at IS NULL ORDER BY pm.platform_id,pm.market_id;");
                q.i(now - 365 * kDay);
                while (q.next()) rows.push_back(Row{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3), q.col_i(4)});
                if (!q.ok()) return q.fail_into(e);
            }
            for (const Row& r : rows)
            {
                const std::int64_t target = std::max(kPlatformLeastShareBp, scaled(platform_share_bp(r.wanted), 5'000 + r.reputation / 2, 10'000));
                Sql u(conn, "UPDATE platform_market SET share_bp=? WHERE platform_id=? AND market_id=?;");
                u.i(r.share + (target - r.share) / 3).i(r.platform_id).i(r.market_id);
                if (!u.exec(e)) return false;
            }
            return true;
        }

        bool count_subscribers(SqliteConnection& conn, core::random::RandomEngine& rng, std::int64_t now, std::string* e)
        {
            if (!move_own_shares(conn, now, e)) return false;
            struct Row
            {
                std::int64_t platform_id, market_id, share, mature, population;
                bool founded;
            };
            std::vector<Row> rows;
            std::map<std::int64_t, std::int64_t> taken; // by platforms the player founded: the others share what is left
            {
                Sql q(conn,
                    "SELECT pm.platform_id,pm.market_id,pm.share_bp,ms.adoption_bp,s.population,EXISTS(SELECT 1 FROM ownership o WHERE o.company_id=pm.platform_id) FROM platform_market pm "
                    "JOIN platform_profile f ON f.company_id=pm.platform_id AND f.launched_at<=? JOIN market_streaming ms ON ms.market_id=pm.market_id "
                    "JOIN market_snapshot s ON s.market_id=pm.market_id AND s.at_minute=(SELECT max(y.at_minute) FROM market_snapshot y WHERE y.market_id=pm.market_id) "
                    "ORDER BY pm.platform_id,pm.market_id;");
                q.i(now);
                while (q.next()) rows.push_back(Row{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3), q.col_i(4), q.col_i(5) != 0});
                if (!q.ok()) return q.fail_into(e);
            }
            for (const Row& r : rows)
            {
                if (r.founded) taken[r.market_id] += r.share;
            }
            for (const Row& r : rows)
            {
                std::int64_t n = members_of_all(r.population, adoption_now(r.mature, now));
                const auto t = taken.find(r.market_id);
                if (!r.founded && t != taken.end()) n = scaled(n, std::max<std::int64_t>(1'000, 10'000 - t->second), 10'000);
                n = scaled(scaled(n, r.share, 10'000), uniform_i64(rng, 9'900, 10'100), 10'000);
                Sql ins(conn, "INSERT OR IGNORE INTO platform_subscribers(platform_id,market_id,at_minute,subscribers) VALUES(?,?,?,?);");
                ins.i(r.platform_id).i(r.market_id).i(now).i(n);
                if (!ins.exec(e)) return false;
            }
            return true;
        }

        /** A month of subscriptions. What is not needed for film licences runs the service and pays for everything else on it. */
        bool book_subscriptions(StudioContext& ctx, const Platform& p, const std::map<std::int64_t, MarketFacts>& markets, std::string* e)
        {
            if (p.owner != 0) return true; // its books are closed with those of the player's other companies (businesses.cpp)
            SqliteConnection& conn = ctx.conn();
            const std::int64_t tickets = scaled(p.members_worth(markets), kSubscriptionTicketsBp, 10'000);
            std::int64_t revenue = 0, budget = 0, available = 0;
            if (!tickets_worth(conn, p.id, tickets, revenue, e) || !tickets_worth(conn, p.id, film_budget_tickets(p, markets), budget, e) ||
                !pc::available_cash(conn, p.id, p.currency, available, e))
            {
                return false;
            }
            if (revenue <= 0) return true;
            const std::int64_t kept = clampv(budget * 24 - available, 0, budget); // up to two years of film budget in the bank
            pc::LedgerPosting post;
            post.company_id = p.id;
            post.currency_code = p.currency;
            post.source_key = "subscriptions:" + num(p.id) + ":" + num(ctx.now());
            post.business_group = "streaming";
            post.memo = "Subscriptions";
            post.at_minute = ctx.now();
            if (kept > 0) post.lines.push_back({pc::kAccountCash, kept, 0});
            if (revenue > kept) post.lines.push_back({pc::kAccountPlatformOperations, revenue - kept, 0});
            post.lines.push_back({pc::kAccountSubscriptions, 0, revenue});
            return pc::post_entry(conn, post, nullptr, e);
        }

        /** The platform looks for films: renewals of what is about to end, then new titles. */
        bool look_for_films(StudioContext& ctx, const Platform& p, const std::map<std::int64_t, MarketFacts>& markets, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t now = ctx.now();
            std::int64_t left = 0;
            if (!budget_left(conn, p, markets, now, left, e)) return false;
            {
                std::vector<std::pair<std::int64_t, std::int64_t>> ending; // movie, producer
                Sql q(conn,
                    "SELECT g.movie_id,pr.lead_company_id,g.expected_views,(SELECT COALESCE(sum(t.views),0) FROM streaming_title t WHERE t.grant_id=g.id) "
                    "FROM rights_grant g JOIN movie mv ON mv.id=g.movie_id JOIN project pr ON pr.id=mv.project_id JOIN company co ON co.id=pr.lead_company_id "
                    "WHERE g.grantee_id=? AND g.state='streaming' AND g.ends_at>? AND g.ends_at<=? AND co.status='active' AND co.id<>? " // its owner comes to it
                    "AND NOT EXISTS(SELECT 1 FROM rights_grant n WHERE n.movie_id=g.movie_id AND n.grantee_id=g.grantee_id AND n.starts_at>=g.ends_at) "
                    "AND NOT EXISTS(SELECT 1 FROM license_negotiation k WHERE k.movie_id=g.movie_id AND k.platform_id=g.grantee_id "
                    " AND (k.status='open' OR (k.kind='renewal' AND k.opened_at>?))) ORDER BY g.ends_at,g.id;");
                q.i(p.id).i(now + 45 * kDay).i(now + 90 * kDay).i(p.owner).i(now - kPlatformRetryDays * kDay);
                while (q.next())
                {
                    if (q.col_i(3) * 10 >= q.col_i(2) * 6) ending.emplace_back(q.col_i(0), q.col_i(1));
                }
                if (!q.ok()) return q.fail_into(e);
                for (const auto& [movie, producer] : ending)
                {
                    if (uniform_i64(ctx.rng(), 0, 99) >= 70) continue;
                    Negotiation n;
                    if (!open_negotiation(ctx, movie, p.id, producer, "platform", n, e) || !schedule_turn(ctx, n.id, 0, 1, 12, e)) return false;
                }
            }
            if (left < least(markets)) return true;

            std::vector<std::pair<std::int64_t, std::int64_t>> films;
            {
                Sql q(conn,
                    "SELECT mv.id,pr.lead_company_id FROM movie mv JOIN project pr ON pr.id=mv.project_id JOIN company co ON co.id=pr.lead_company_id "
                    "LEFT JOIN historical_release h ON h.movie_id=mv.id "
                    "WHERE co.status='active' AND co.id<>? AND (h.released_at>=? OR (pr.origin='career' AND pr.stage IN('released','catalogue') "
                    " AND EXISTS(SELECT 1 FROM release_run r WHERE r.movie_id=mv.id AND r.status IN('playing','completed') AND r.release_at<=?))) "
                    "AND NOT EXISTS(SELECT 1 FROM rights_grant g WHERE g.movie_id=mv.id AND g.ends_at>? AND (g.exclusive=1 OR g.grantee_id=?)) "
                    "AND NOT EXISTS(SELECT 1 FROM license_negotiation k WHERE k.movie_id=mv.id AND (k.status='open' OR (k.platform_id=? AND k.opened_at>?))) "
                    "ORDER BY mv.id DESC LIMIT ?;");
                q.i(p.owner).i(now - kHistoryYears * 365 * kDay).i(now - 14 * kDay).i(now).i(p.id).i(p.id).i(now - kPlatformRetryDays * kDay).i(kCandidates);
                while (q.next()) films.emplace_back(q.col_i(0), q.col_i(1));
                if (!q.ok()) return q.fail_into(e);
            }
            struct Candidate
            {
                std::int64_t value, movie_id, producer_id;
            };
            std::vector<Candidate> found;
            LicenseTerms t;
            for (const auto& s : p.subscribers) t.markets.push_back(s.first);
            t.starts_at = cal::start_of_day(now) + 45 * kDay;
            for (const auto& [movie, producer] : films)
            {
                std::optional<Film> f;
                if (!load_film(conn, movie, now, f, e)) return false;
                if (!f.has_value()) continue;
                std::set<std::string> languages{f->language};
                for (std::int64_t m : t.markets) languages.insert(markets.at(m).language);
                t.languages.assign(languages.begin(), languages.end());
                LicenseAppraisal a;
                if (!appraise(conn, *f, p, markets, t, a, e)) return false;
                if (a.fair_tickets >= (p.owner != 0 ? 1 : 2) * least(markets) && a.fair_tickets <= left) found.push_back(Candidate{a.fair_tickets, movie, producer});
            }
            std::sort(found.begin(), found.end(), [](const Candidate& x, const Candidate& y)
            {
                return x.value != y.value ? x.value > y.value : x.movie_id < y.movie_id;
            });
            std::int64_t opened = 0;
            for (const Candidate& c : found)
            {
                if (opened >= (p.owner != 0 ? kPlatformOffersPerMonth : kOffersPerMonth)) break;
                if (c.value > left || uniform_i64(ctx.rng(), 0, 99) >= 55) continue;
                Negotiation n;
                if (!open_negotiation(ctx, c.movie_id, p.id, c.producer_id, "platform", n, e) || !schedule_turn(ctx, n.id, 0, 1, 20, e)) return false;
                left -= c.value;
                ++opened;
            }
            return true;
        }
    }

    // =====================================================================
    // Public rules
    // =====================================================================

    bool streaming_countries(SqliteConnection& conn, std::int64_t now, std::int64_t base, std::vector<StreamingCountry>& out, std::string* e)
    {
        out.clear();
        std::map<std::int64_t, MarketFacts> markets;
        if (!load_markets(conn, markets, e)) return false;
        Sql q(conn, "SELECT market_id,adoption_bp FROM market_streaming ORDER BY market_id;");
        while (q.next())
        {
            const auto m = markets.find(q.col_i(0));
            if (m == markets.end()) continue;
            StreamingCountry c;
            c.market_id = m->first;
            c.name = m->second.name;
            c.members = members_of_all(m->second.population, adoption_now(q.col_i(1), now));
            c.grown = members_of_all(m->second.population, q.col_i(1));
            c.year = year_of_members(markets, counted_in(markets, c.members, c.market_id, base));
            c.grown_year = year_of_members(markets, counted_in(markets, c.grown, c.market_id, base));
            out.push_back(std::move(c));
        }
        if (!q.ok()) return q.fail_into(e);
        std::stable_sort(out.begin(), out.end(), [](const StreamingCountry& a, const StreamingCountry& b) { return a.grown_year > b.grown_year; });
        return true;
    }

    bool platform_audience(SqliteConnection& conn, std::int64_t platform_id, PlatformAudience& out, std::string* e)
    {
        out = PlatformAudience{};
        std::optional<Platform> p;
        std::map<std::int64_t, MarketFacts> markets;
        if (!load_platform(conn, platform_id, p, e) || !load_markets(conn, markets, e)) return false;
        if (!p.has_value()) return fail(e, "Unknown streaming platform.");
        for (const auto& [market, members] : p->subscribers)
        {
            out.markets.push_back(market);
            out.members += members;
        }
        out.year = year_of_members(markets, p->members_worth(markets));
        Sql q(conn, "SELECT count(*),COALESCE(sum(grantor_id=?),0) FROM rights_grant WHERE grantee_id=? AND state='streaming';");
        q.i(p->owner).i(platform_id);
        if (!q.next()) return q.ok() ? fail(e, "Films of a platform could not be counted.") : q.fail_into(e);
        out.titles = q.col_i(0);
        out.own_titles = q.col_i(1);
        return true;
    }

    bool open_platform_in(StudioContext& ctx, std::int64_t platform_id, std::int64_t market_id, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        std::vector<StreamingCountry> countries;
        if (!streaming_countries(conn, ctx.now(), market_id, countries, e)) return false;
        const auto c = std::find_if(countries.begin(), countries.end(), [&](const StreamingCountry& x) { return x.market_id == market_id; });
        if (c == countries.end()) return fail(e, "Country not found.");
        Sql m(conn, "INSERT INTO platform_market(platform_id,market_id,share_bp) VALUES(?,?,?);");
        m.i(platform_id).i(market_id).i(kPlatformFirstShareBp);
        Sql s(conn, "INSERT INTO platform_subscribers(platform_id,market_id,at_minute,subscribers) VALUES(?,?,?,?);");
        s.i(platform_id).i(market_id).i(ctx.now()).i(scaled(c->members, kPlatformFirstShareBp, 10'000));
        return m.exec(e) && s.exec(e);
    }

    bool open_platform(StudioContext& ctx, std::int64_t company_id, std::int64_t home_market_id, const std::vector<std::int64_t>& markets, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        core::random::RandomEngine rng(core::hash::derive_seed32(ctx.state().seed, "business.platform", static_cast<std::uint64_t>(company_id)));
        const auto& genres = genre_catalogue();
        const std::uint32_t first = uniform_index(rng, genres.size());
        const std::uint32_t second = (first + 1U + uniform_index(rng, genres.size() - 1U)) % static_cast<std::uint32_t>(genres.size());
        Sql ins(conn, "INSERT INTO platform_profile(company_id,executive,genre1,genre2,launched_at,rule_version_id) VALUES(?,?,?,?,?,?);");
        ins.i(company_id).t(make_person_name(rng, name_style_of_market(conn, home_market_id))).t(genres[first].code).t(genres[second].code).i(cal::start_of_day(ctx.now())).i(kRuleStreaming);
        if (!ins.exec(e)) return false;
        for (std::int64_t m : markets)
        {
            if (!open_platform_in(ctx, company_id, m, e)) return false;
        }
        return true;
    }

    std::int64_t streaming_adoption_bp(std::int64_t mature_bp, std::int32_t year) noexcept
    {
        const std::int64_t t = clampv(year - kStreamingLaunchYear + 1, 0, kAdoptionRampYears);
        const std::int64_t x = t * 10'000 / kAdoptionRampYears;
        const std::int64_t s = x * x / 10'000 * (30'000 - 2 * x) / 10'000; // slow start, fast middle, saturation
        return mature_bp * s / 10'000;
    }

    LicenseTerms license_terms_from(const StudioArgs& args)
    {
        LicenseTerms t;
        t.markets = args.markets;
        t.languages = args.languages;
        std::sort(t.markets.begin(), t.markets.end());
        std::sort(t.languages.begin(), t.languages.end());
        t.starts_at = args.starts_at;
        t.months = args.months;
        t.exclusive = args.exclusive;
        t.payment_plan = args.payment_plan;
        t.bonus_bp = args.bonus_bp;
        t.fee_minor = args.amount_minor;
        return t;
    }

    bool appraise_license(SqliteConnection& conn, std::int64_t movie_id, std::int64_t platform_id, const LicenseTerms& terms, std::int64_t now,
                          LicenseAppraisal& out, std::string* e)
    {
        out = LicenseAppraisal{};
        std::optional<Film> film;
        std::optional<Platform> platform;
        std::map<std::int64_t, MarketFacts> markets;
        if (!load_film(conn, movie_id, now, film, e) || !load_platform(conn, platform_id, platform, e) || !load_markets(conn, markets, e)) return false;
        if (!film.has_value() || !platform.has_value()) return true;
        return appraise(conn, *film, *platform, markets, terms, out, e);
    }

    bool check_license_terms(SqliteConnection& conn, std::int64_t movie_id, std::int64_t platform_id, const LicenseTerms& terms, std::int64_t now,
                             std::string& reason, std::string* e)
    {
        std::optional<Film> film;
        std::optional<Platform> platform;
        std::map<std::int64_t, MarketFacts> markets;
        if (!load_film(conn, movie_id, now, film, e) || !load_platform(conn, platform_id, platform, e) || !load_markets(conn, markets, e)) return false;
        return check_terms(conn, film, platform, markets, terms, now, kMinLicenseLeadDays, reason, e);
    }

    bool streaming_blocks_release(SqliteConnection& conn, std::int64_t movie_id, std::int64_t market_id, std::int64_t release_at, bool returning, std::string& reason,
                                  std::string* e)
    {
        reason.clear();
        Sql q(conn,
            "SELECT co.name,g.premiere,g.starts_at,m.name,EXISTS(SELECT 1 FROM rights_market x WHERE x.grant_id=g.id AND x.market_id=m.id) "
            "FROM rights_grant g JOIN company co ON co.id=g.grantee_id JOIN market m ON m.id=? "
            "WHERE g.movie_id=? AND g.state IN('signed','streaming') AND g.ends_at>? ORDER BY g.starts_at,g.id;");
        q.i(market_id).i(movie_id).i(release_at);
        while (q.next())
        {
            const std::int64_t starts = q.col_i(2);
            if (q.col_i(1) != 0 && release_at < starts)
            {
                reason = q.col_t(0) + " paid for the first showing on " + date_text(starts) + "; no cinema can open the film before then.";
                return true;
            }
            if (returning && starts <= release_at) continue; // who has it at home may still come to see it on a big screen
            if (q.col_i(4) != 0 && starts < release_at + kMinTheatricalWindowDays * kDay)
            {
                reason = q.col_t(0) + " streams the film in " + in_sentence(q.col_t(3)) + " from " + date_text(starts) + ". Cinemas there need to open it at least " +
                         num(kMinTheatricalWindowDays) + " days earlier.";
                return true;
            }
        }
        return q.ok() ? true : q.fail_into(e);
    }

    namespace
    {
        /** Why this platform does not talk about this film yet, after talks that failed; empty when it does. */
        bool talks_pause(SqliteConnection& conn, std::int64_t movie_id, std::int64_t platform_id, const std::string& platform, std::int64_t now,
                         std::string& why, std::string* e)
        {
            std::optional<std::int64_t> closed;
            Sql q(conn,
                "SELECT max(k.closed_at) FROM license_negotiation k WHERE k.movie_id=? AND k.platform_id=? AND k.status IN('declined','withdrawn','expired') "
                "AND EXISTS(SELECT 1 FROM license_offer o WHERE o.negotiation_id=k.id);");
            q.i(movie_id).i(platform_id);
            if (q.next()) closed = q.col_opt(0);
            if (!q.ok()) return q.fail_into(e);
            if (closed.has_value() && now < *closed + kReopenDays * kDay)
            {
                why = "Talks with " + platform + " about this film just ended. Ask again after " + date_text(*closed + kReopenDays * kDay) + ".";
            }
            return true;
        }
    } // namespace

    bool license_quote(SqliteConnection& conn, std::int64_t company_id, std::int64_t movie_id, std::int64_t platform_id, const LicenseTerms& terms,
                       std::int64_t now, LicenseQuote& out, std::string* e)
    {
        out = LicenseQuote{};
        std::optional<Film> film;
        std::optional<Platform> platform;
        std::map<std::int64_t, MarketFacts> markets;
        if (!load_film(conn, movie_id, now, film, e) || !load_platform(conn, platform_id, platform, e) || !load_markets(conn, markets, e)) return false;
        if (!film.has_value()) return fail(e, "Film not found.");
        if (film->owner_id != company_id) return fail(e, "This film belongs to another studio.");
        if (!platform.has_value()) return fail(e, "Unknown streaming platform.");
        studio_detail::CompanyInfo owner;
        if (!studio_detail::load_company(conn, company_id, owner, e)) return false;
        out.movie_id = movie_id;
        out.title = film->title;
        out.language_code = film->language;
        out.language_name = film->language_name;
        out.platform_id = platform_id;
        out.platform_name = platform->name;
        out.executive = platform->executive;
        out.currency = owner.currency;
        const std::int64_t today = cal::start_of_day(now);
        out.earliest_start = today + kMinLicenseLeadDays * kDay;
        const bool dated = terms.starts_at > 0 && terms.months >= 1 && terms.months <= 120;
        for (const auto& [m, subscribers] : platform->subscribers)
        {
            const MarketFacts& facts = markets.at(m);
            LicenseMarketOption o;
            o.market_id = m;
            o.name = facts.name;
            o.language_code = facts.language;
            o.language_name = facts.language_name;
            o.subscribers = subscribers;
            o.earliest_start = today + kMinLicenseLeadDays * kDay;
            const auto it = film->openings.find(m);
            if (it != film->openings.end()) o.earliest_start = std::max(o.earliest_start, it->second + kMinTheatricalWindowDays * kDay);
            if (dated && !find_conflict(conn, movie_id, platform_id, {m}, terms.languages, terms.exclusive, terms.starts_at, ends_of(terms), o.blocked, e)) return false;
            if (std::find(terms.markets.begin(), terms.markets.end(), m) != terms.markets.end()) out.earliest_start = std::max(out.earliest_start, o.earliest_start);
            out.markets.push_back(std::move(o));
        }
        if (!check_terms(conn, film, platform, markets, terms, now, kMinLicenseLeadDays, out.problem, e)) return false;
        LicenseAppraisal a;
        if (!appraise(conn, *film, *platform, markets, terms, a, e)) return false;
        const std::int64_t unit = unit_of(conn, owner.currency);
        out.low_minor = round_price(fee_limit(a, terms, 8'000), unit);
        out.high_minor = round_price(fee_limit(a, terms, 11'500), unit);
        out.views_12_weeks = a.views_12_weeks;
        out.bonus_target = bonus_target_for(a, terms.bonus_bp);
        out.premiere = a.premiere;
        out.screening_useful = !film->judged && !film->seen;
        std::optional<std::int64_t> impression;
        if (!screening_impression(conn, movie_id, platform_id, impression, e)) return false;
        out.screened = impression.has_value();
        if (!tickets_worth(conn, company_id, kScreeningTickets, out.screening_minor, e)) return false;
        Sql q(conn, "SELECT id FROM license_negotiation WHERE movie_id=? AND platform_id=? AND status='open';");
        q.i(movie_id).i(platform_id);
        if (q.next()) out.open_negotiation_id = q.col_i(0);
        if (!q.ok()) return q.fail_into(e);
        if (platform->owner == company_id)
        {
            out.own = true;
            std::int64_t cash = 0;
            ExchangeQuote rate;
            if (!pc::available_cash(conn, platform->id, platform->currency, cash, e) || !exchange_quote(conn, platform->currency, out.currency, rate, e)) return false;
            if (!rate.convert(std::max<std::int64_t>(0, cash), out.can_pay_minor)) out.can_pay_minor = 0;
            const std::int64_t asked = terms.fee_minor + scaled(terms.fee_minor, terms.bonus_bp, 10'000);
            if (asked > out.can_pay_minor && out.problem.empty()) out.problem = platform->name + " has only " + money(conn, out.can_pay_minor, out.currency) + ". Ask for a smaller fee.";
            return true;
        }
        // The dialog says so before an offer is written, not after it is sent.
        return out.open_negotiation_id > 0 || !out.problem.empty() || talks_pause(conn, movie_id, platform_id, platform->name, now, out.problem, e);
    }

    // =====================================================================
    // Studio operations
    // =====================================================================

    OpResult op_offer_license(StudioContext& ctx, std::int64_t actor, std::int64_t movie_id, std::int64_t platform_id, const LicenseTerms& terms)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        std::optional<Film> film;
        std::optional<Platform> platform;
        std::map<std::int64_t, MarketFacts> markets;
        if (!load_film(conn, movie_id, ctx.now(), film, &e) || !load_platform(conn, platform_id, platform, &e) || !load_markets(conn, markets, &e)) return from_error(e);
        if (!film.has_value()) return OpResult::error("not_found", "Film not found.");
        if (film->owner_id != actor) return OpResult::error("not_owner", "This film belongs to another studio.");
        if (terms.fee_minor <= 0 || terms.fee_minor > 1'000'000'000'000'000) return OpResult::error("invalid_command", "Enter the licence fee you want.");
        std::string why;
        if (!check_terms(conn, film, platform, markets, terms, ctx.now(), kMinLicenseLeadDays, why, &e)) return from_error(e);
        if (!why.empty()) return OpResult::error("invalid_command", why);

        const bool own = platform->owner == actor;
        std::int64_t open_id = 0;
        {
            Sql q(conn, "SELECT id FROM license_negotiation WHERE movie_id=? AND platform_id=? AND status='open';");
            q.i(movie_id).i(platform_id);
            if (q.next()) open_id = q.col_i(0);
            if (!q.ok()) return from_error(q.error());
        }
        std::optional<Negotiation> n;
        if (open_id > 0)
        {
            std::optional<Offer> last;
            std::int64_t rounds = 0;
            if (!load_negotiation(conn, open_id, n, &e) || !latest_offer(conn, open_id, last, &e) || !producer_rounds(conn, open_id, rounds, &e)) return from_error(e);
            if (!last.has_value()) return OpResult::error("invalid_stage", platform->name + " is already preparing an offer for this film.");
            if (n->awaiting != "producer") return OpResult::error("invalid_stage", platform->name + " is still considering your last offer.");
            if (last->is_final || rounds >= kMaxProducerRounds)
            {
                return OpResult::error("invalid_stage", platform->name + " will not go further: accept or decline its offer.");
            }
        }
        else
        {
            std::string pause;
            if (!own && !talks_pause(conn, movie_id, platform_id, platform->name, ctx.now(), pause, &e)) return from_error(e);
            if (!pause.empty()) return OpResult::error("invalid_stage", pause);
            Negotiation fresh;
            if (!open_negotiation(ctx, movie_id, platform_id, actor, "producer", fresh, &e)) return from_error(e);
            n = fresh;
        }
        studio_detail::CompanyInfo owner;
        LicenseAppraisal a;
        if (!studio_detail::load_company(conn, actor, owner, &e) || !appraise(conn, *film, *platform, markets, terms, a, &e)) return from_error(e);
        if (!put_offer(ctx, *n, true, false, terms, a, owner.currency, &e)) return from_error(e);
        if (own)
        {
            // There is no bargaining with oneself: the studio's own platform signs at once whatever it can pay for (ADR 0029).
            std::optional<Offer> o;
            std::string refused;
            std::int64_t grant_id = 0;
            if (!latest_offer(conn, n->id, o, &e) || !sign_license(ctx, *n, *o, refused, grant_id, &e)) return from_error(e);
            if (!refused.empty()) return OpResult::error("insufficient_funds", refused);
            if (!notify_signed(ctx, *n, *o, grant_id, "Your own platform takes the film.", &e)) return from_error(e);
            return OpResult::success(grant_id, "{\"negotiation_id\":" + num(n->id) + ",\"grant_id\":" + num(grant_id) + ",\"fee_minor\":" + num(terms.fee_minor) + "}");
        }
        return OpResult::success(n->id, "{\"negotiation_id\":" + num(n->id) + ",\"fee_minor\":" + num(terms.fee_minor) + "}");
    }

    OpResult op_accept_license(StudioContext& ctx, std::int64_t actor, std::int64_t negotiation_id)
    {
        std::string e;
        std::optional<Negotiation> n;
        std::optional<Offer> o;
        if (!load_negotiation(ctx.conn(), negotiation_id, n, &e) || !latest_offer(ctx.conn(), negotiation_id, o, &e)) return from_error(e);
        if (!n.has_value()) return OpResult::error("not_found", "Offer not found.");
        if (n->producer_id != actor) return OpResult::error("not_owner", "This offer is for another studio.");
        if (n->status != "open") return OpResult::error("invalid_stage", "These talks have ended.");
        if (n->awaiting != "producer" || !o.has_value()) return OpResult::error("invalid_stage", "The platform has not made its offer yet.");
        std::string refused;
        std::int64_t grant_id = 0;
        if (!sign_license(ctx, *n, *o, refused, grant_id, &e)) return from_error(e);
        if (!refused.empty()) return OpResult::error("invalid_command", refused);
        if (!notify_signed(ctx, *n, *o, grant_id, "You signed the licence.", &e)) return from_error(e);
        return OpResult::success(grant_id, "{\"grant_id\":" + num(grant_id) + ",\"fee_minor\":" + num(o->terms.fee_minor) + "}");
    }

    OpResult op_decline_license(StudioContext& ctx, std::int64_t actor, std::int64_t negotiation_id)
    {
        std::string e;
        std::optional<Negotiation> n;
        if (!load_negotiation(ctx.conn(), negotiation_id, n, &e)) return from_error(e);
        if (!n.has_value()) return OpResult::error("not_found", "Offer not found.");
        if (n->producer_id != actor) return OpResult::error("not_owner", "This offer is for another studio.");
        if (n->status != "open") return OpResult::error("invalid_stage", "These talks have ended.");
        const bool declines = n->awaiting == "producer";
        if (!close_negotiation(ctx.conn(), n->id, declines ? "declined" : "withdrawn", declines ? "The studio declined." : "The studio withdrew its offer.",
                               ctx.now(), &e))
        {
            return from_error(e);
        }
        return OpResult::success(n->id);
    }

    OpResult op_license_screening(StudioContext& ctx, std::int64_t actor, std::int64_t movie_id, std::int64_t platform_id)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        std::optional<Film> film;
        std::optional<Platform> platform;
        if (!load_film(conn, movie_id, ctx.now(), film, &e) || !load_platform(conn, platform_id, platform, &e)) return from_error(e);
        if (!film.has_value()) return OpResult::error("not_found", "Film not found.");
        if (film->owner_id != actor) return OpResult::error("not_owner", "This film belongs to another studio.");
        if (!platform.has_value() || !platform->active || platform->launched_at > ctx.now()) return OpResult::error("not_found", "Unknown streaming platform.");
        if (film->judged || film->seen) return OpResult::error("invalid_stage", "The public has already seen this film; the platform can judge it without a screening.");
        std::optional<std::int64_t> before;
        if (!screening_impression(conn, movie_id, platform_id, before, &e)) return from_error(e);
        if (before.has_value()) return OpResult::error("invalid_stage", platform->name + " has already seen this film.");
        std::int64_t impression = 0;
        {
            Sql q(conn, "SELECT (estimate_low+estimate_high)/2 FROM screening_report WHERE movie_id=? AND company_id=?;");
            q.i(movie_id).i(actor);
            if (!q.next()) return q.ok() ? OpResult::error("invalid_stage", "This film has no test screening to show.") : from_error(q.error());
            impression = q.col_i(0);
        }
        studio_detail::CompanyInfo owner;
        std::int64_t cost = 0;
        if (!studio_detail::load_company(conn, actor, owner, &e) || !tickets_worth(conn, actor, kScreeningTickets, cost, &e)) return from_error(e);
        if (cost > 0 && !pc::pay_expense(conn, actor, owner.currency, pc::kAccountMarketing, cost, "license_screening:" + num(movie_id) + ":" + num(platform_id),
                                         "project:" + num(film->project_id), "Private screening for " + platform->name + ": " + film->title, ctx.now(), std::nullopt,
                                         nullptr, &e))
        {
            return from_error(e);
        }
        Sql ins(conn, "INSERT INTO license_screening(movie_id,platform_id,held_at,impression) VALUES(?,?,?,?);");
        ins.i(movie_id).i(platform_id).i(ctx.now()).i(impression);
        if (!ins.exec(&e)) return from_error(e);
        const char* reaction = impression >= 6'500 ? "left delighted" : (impression >= 5'000 ? "liked it" : (impression >= 3'500 ? "was polite about it" : "left early"));
        return OpResult::success(movie_id, "{\"cost_minor\":" + num(cost) + ",\"reaction\":\"" + pc::json_escape(platform->executive + " " + reaction) + "\"}");
    }

    bool npc_license_films(StudioContext& ctx, std::int64_t company_id, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.now();
        std::vector<std::int64_t> platforms;
        {
            Sql q(conn, "SELECT f.company_id FROM platform_profile f JOIN company c ON c.id=f.company_id WHERE c.status='active' AND f.launched_at<=? ORDER BY f.company_id;");
            q.i(now);
            while (q.next()) platforms.push_back(q.col_i(0));
            if (!q.ok()) return q.fail_into(e);
        }
        if (platforms.empty()) return true;
        std::int64_t movie_id = 0;
        {
            // The newest film with nobody to stream it: after its cinema opening, or when no distributor wanted it.
            Sql q(conn,
                "SELECT mv.id FROM movie mv JOIN project p ON p.id=mv.project_id WHERE p.lead_company_id=? AND p.origin='career' "
                "AND ((p.stage IN('released','catalogue') AND EXISTS(SELECT 1 FROM release_run r WHERE r.movie_id=mv.id AND r.status IN('playing','completed') AND r.release_at<=?)) "
                " OR (p.stage='release_ready' AND mv.created_at<=? AND NOT EXISTS(SELECT 1 FROM release_run r WHERE r.movie_id=mv.id AND r.status IN('planned','booking')))) "
                "AND NOT EXISTS(SELECT 1 FROM rights_grant g WHERE g.movie_id=mv.id AND g.state IN('signed','streaming')) "
                "AND NOT EXISTS(SELECT 1 FROM license_negotiation k WHERE k.movie_id=mv.id AND (k.status='open' OR (k.opened_by='producer' AND k.opened_at>?))) "
                "ORDER BY mv.id DESC LIMIT 1;");
            q.i(company_id).i(now - 21 * kDay).i(now - kNpcShelfDays * kDay).i(now - kPlatformRetryDays * kDay);
            if (q.next()) movie_id = q.col_i(0);
            if (!q.ok()) return q.fail_into(e);
        }
        if (movie_id == 0) return true;
        std::optional<Film> film;
        std::map<std::int64_t, MarketFacts> markets;
        if (!load_film(conn, movie_id, now, film, e) || !load_markets(conn, markets, e)) return false;
        std::int64_t best_platform = 0, best = 0;
        LicenseTerms best_terms;
        for (std::int64_t id : platforms)
        {
            std::optional<Platform> p;
            if (!load_platform(conn, id, p, e)) return false;
            LicenseTerms t;
            t.starts_at = cal::start_of_day(now) + 45 * kDay;
            std::set<std::string> languages{film->language};
            for (const auto& s : p->subscribers)
            {
                t.markets.push_back(s.first);
                languages.insert(markets.at(s.first).language);
                const auto it = film->openings.find(s.first);
                if (it != film->openings.end()) t.starts_at = std::max(t.starts_at, it->second + kStandardTheatricalWindowDays * kDay);
            }
            t.languages.assign(languages.begin(), languages.end());
            LicenseAppraisal a;
            if (!appraise(conn, *film, *p, markets, t, a, e)) return false;
            if (a.fair_tickets >= least(markets) && a.fair_minor > best)
            {
                best = a.fair_minor;
                best_platform = id;
                best_terms = t;
            }
        }
        if (best_platform == 0) return true;
        studio_detail::CompanyInfo owner;
        if (!studio_detail::load_company(conn, company_id, owner, e)) return false;
        StudioArgs args;
        args.movie_id = movie_id;
        args.platform_id = best_platform;
        args.markets = best_terms.markets;
        args.languages = best_terms.languages;
        args.starts_at = best_terms.starts_at;
        args.months = best_terms.months;
        args.exclusive = best_terms.exclusive;
        args.payment_plan = best_terms.payment_plan;
        args.amount_minor = round_price(best * uniform_i64(ctx.rng(), 105, 130) / 100, unit_of(conn, owner.currency));
        (void)apply_studio_action(ctx, company_id, StudioAction::OfferLicense, args);
        return true;
    }

    // =====================================================================
    // Events
    // =====================================================================

    bool handle_license_turn(EventContext& ectx, std::string* e)
    {
        StudioContext ctx = StudioContext::for_event(ectx);
        std::optional<Negotiation> n;
        std::optional<Offer> o;
        if (!load_negotiation(ctx.conn(), ectx.event().subject_id.value_or(0), n, e)) return false;
        if (!n.has_value() || n->status != "open") return true;
        if (!latest_offer(ctx.conn(), n->id, o, e)) return false;
        if (payload_revision(ectx.event().payload_json) != (o.has_value() ? o->revision : 0)) return true; // answered in the meantime
        if (n->awaiting == "platform") return o.has_value() ? platform_answers(ctx, *n, *o, e) : platform_opens(ctx, *n, e);
        return n->producer_id == ctx.state().player_company_id ? true : npc_answers(ctx, *n, *o, e);
    }

    bool handle_license_lapse(EventContext& ectx, std::string* e)
    {
        StudioContext ctx = StudioContext::for_event(ectx);
        std::optional<Negotiation> n;
        std::optional<Offer> o;
        if (!load_negotiation(ctx.conn(), ectx.event().subject_id.value_or(0), n, e)) return false;
        if (!n.has_value() || n->status != "open") return true;
        if (!latest_offer(ctx.conn(), n->id, o, e)) return false;
        if (!o.has_value() || payload_revision(ectx.event().payload_json) != o->revision) return true;
        if (!close_negotiation(ctx.conn(), n->id, "expired", "The offer was not answered in time.", ctx.now(), e)) return false;
        std::optional<Film> film;
        std::optional<Platform> platform;
        if (!load_film(ctx.conn(), n->movie_id, ctx.now(), film, e) || !load_platform(ctx.conn(), n->platform_id, platform, e)) return false;
        return ctx.notify_player(n->producer_id, "license.lapsed", "Offer lapsed: " + film->title, platform->name + "'s offer was not answered in time.",
                                 payload(n->movie_id, n->platform_id, n->id, 0), e);
    }

    bool handle_license_payment(EventContext& ectx, std::string* e)
    {
        StudioContext ctx = StudioContext::for_event(ectx);
        Payment p;
        {
            Sql q(ctx.conn(), "SELECT id,grant_id,kind,ordinal,amount_minor,platform_minor,source_key FROM license_payment WHERE id=? AND state='scheduled';");
            q.i(ectx.event().subject_id.value_or(0));
            if (!q.next()) return q.ok() ? true : q.fail_into(e);
            p = Payment{q.col_i(0), q.col_i(1), q.col_t(2), q.col_i(3), q.col_i(4), q.col_i(5), q.col_t(6)};
        }
        return settle_payment(ctx.conn(), p, ctx.now(), e);
    }

    bool handle_license_premiere(EventContext& ectx, std::string* e)
    {
        StudioContext ctx = StudioContext::for_event(ectx);
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.now();
        std::optional<Grant> g;
        if (!load_grant(conn, ectx.event().subject_id.value_or(0), g, e)) return false;
        if (!g.has_value() || g->state != "signed") return true;
        std::optional<Film> film;
        std::optional<Platform> platform;
        std::map<std::int64_t, MarketFacts> markets;
        if (!load_film(conn, g->movie_id, now, film, e) || !load_platform(conn, g->platform_id, platform, e) || !load_markets(conn, markets, e)) return false;
        LicenseTerms t;
        t.starts_at = g->starts_at;
        t.exclusive = g->exclusive;
        {
            Sql m(conn, "SELECT market_id FROM rights_market WHERE grant_id=? ORDER BY market_id;");
            m.i(g->id);
            while (m.next()) t.markets.push_back(m.col_i(0));
            if (!m.ok()) return m.fail_into(e);
            Sql l(conn, "SELECT language_code FROM rights_language WHERE grant_id=? ORDER BY language_code;");
            l.i(g->id);
            while (l.next()) t.languages.push_back(l.col_t(0));
            if (!l.ok()) return l.fail_into(e);
        }
        std::int64_t quality = 5'000;
        {
            Sql q(conn, "SELECT overall_score FROM quality_assessment WHERE movie_id=? ORDER BY assessed_at DESC,id DESC LIMIT 1;");
            q.i(g->movie_id);
            if (q.next()) quality = q.col_i(0);
            if (!q.ok()) return q.fail_into(e);
        }
        Sql s(conn, "UPDATE rights_grant SET state='streaming' WHERE id=?;");
        s.i(g->id);
        if (!s.exec(e)) return false;
        std::vector<std::string> names;
        for (std::int64_t m : t.markets)
        {
            std::int64_t star = 0, genre = 0;
            if (!film_star_power(conn, g->movie_id, m, star, e) || !film_genre_fit(conn, m, film->genre, film->second_genre, genre, e)) return false;
            const std::int64_t satisfaction = clampv(quality + uniform_i64(ctx.rng(), -800, 800), 0, 10'000);
            // What people have heard counts for half; the other half is the film they actually find.
            const std::int64_t expectation = film->judged ? film->audience : 5'000;
            const std::int64_t appeal = appeal_from((expectation + satisfaction) / 2, star, genre);
            std::int64_t interest = interest_ppm(appeal, *platform, *film) * uniform_i64(ctx.rng(), 85, 115) / 100;
            interest = scaled(interest, language_bp(*film, markets.at(m).language, t.languages), 10'000);
            interest = clampv(scaled(interest, freshness_at(*film, now), 10'000), 0, 1'000'000);
            std::int64_t awareness = clampv(known_in(*film, markets, m) + promotion_bp(g->exclusive, g->premiere) + uniform_i64(ctx.rng(), -300, 300), 100, 10'000);
            if (platform->owner == g->producer_id) awareness = std::min<std::int64_t>(10'000, awareness * kOwnTitlesPct / 100); // on the first page of its owner's platform
            Sql ins(conn,
                "INSERT INTO streaming_title(grant_id,market_id,awareness,interest_ppm,satisfaction,completion_bp,reported_until) VALUES(?,?,?,?,?,?,?);");
            ins.i(g->id).i(m).i(awareness).i(interest).i(satisfaction).i(clampv(completion_for(satisfaction) + uniform_i64(ctx.rng(), -200, 200), 500, 9'800)).i(now);
            if (!ins.exec(e)) return false;
            names.push_back(in_sentence(markets.at(m).name));
        }
        if (!film->run_planned)
        {
            Sql p(conn, "UPDATE project SET stage='catalogue' WHERE id=? AND stage='release_ready';");
            p.i(film->project_id);
            if (!p.exec(e)) return false;
        }
        bool pending = false;
        if (!event_pending(conn, kEventStreamingWeek, pending, e)) return false;
        if (!pending && !ctx.schedule(next_monday(now), kPriorityStreamingWeek, kEventStreamingWeek, std::nullopt, "{}", e)) return false;
        return ctx.notify_player(g->producer_id, "license.premiere", film->title + " is on " + platform->name,
                                 film->title + " starts streaming today in " + joined(names) + ". Viewing figures arrive every Monday.",
                                 payload(g->movie_id, g->platform_id, 0, g->id), e);
    }

    bool handle_license_review(EventContext& ectx, std::string* e)
    {
        StudioContext ctx = StudioContext::for_event(ectx);
        SqliteConnection& conn = ctx.conn();
        std::optional<Grant> g;
        if (!load_grant(conn, ectx.event().subject_id.value_or(0), g, e)) return false;
        if (!g.has_value() || g->state != "streaming") return true;
        std::int64_t views = 0;
        if (!report_views(ctx, g->id, e) || !grant_views(conn, g->id, views, e)) return false;
        std::string bonus;
        if (g->bonus_state == "pending")
        {
            const bool earned = views >= g->bonus_target;
            if (earned)
            {
                Payment p;
                if (!add_payment(conn, g->id, "bonus", 1, ctx.now(), g->bonus, g->platform_bonus, p, e) || !settle_payment(conn, p, ctx.now(), e)) return false;
                bonus = " That reaches the target, and the bonus of " + money(conn, g->bonus, g->currency) + " is paid today.";
            }
            else
            {
                std::optional<std::int64_t> reserve;
                if (!pc::find_commitment(conn, bonus_commitment(g->id), reserve, nullptr, e)) return false;
                if (reserve.has_value() && !pc::close_commitment(conn, *reserve, false, ctx.now(), e)) return false;
                bonus = " The bonus needed " + grouped(g->bonus_target) + ", so it is not paid.";
            }
            Sql u(conn, "UPDATE rights_grant SET bonus_state=? WHERE id=?;");
            u.t(earned ? "earned" : "missed").i(g->id);
            if (!u.exec(e)) return false;
        }
        if (g->producer_id != ctx.state().player_company_id) return true;
        std::optional<Film> film;
        std::optional<Platform> platform;
        if (!load_film(conn, g->movie_id, ctx.now(), film, e) || !load_platform(conn, g->platform_id, platform, e)) return false;
        const char* verdict = views * 10 >= g->expected * 15 ? "far more than the platform expected"
                                                             : (views * 10 >= g->expected * 11 ? "more than the platform expected"
                                                                                               : (views * 10 >= g->expected * 8 ? "about what the platform expected" : "fewer than the platform hoped"));
        return ctx.notify_player(g->producer_id, "license.review", film->title + ": 12 weeks on " + platform->name,
                                 grouped(views) + " views in 12 weeks, " + verdict + "." + bonus, payload(g->movie_id, g->platform_id, 0, g->id), e);
    }

    bool handle_license_ends(EventContext& ectx, std::string* e)
    {
        StudioContext ctx = StudioContext::for_event(ectx);
        SqliteConnection& conn = ctx.conn();
        std::optional<Grant> g;
        if (!load_grant(conn, ectx.event().subject_id.value_or(0), g, e)) return false;
        if (!g.has_value() || g->state != "streaming") return true;
        std::int64_t views = 0, renewed = 0;
        if (!report_views(ctx, g->id, e) || !grant_views(conn, g->id, views, e)) return false;
        Sql u(conn, "UPDATE rights_grant SET state='expired' WHERE id=?;");
        u.i(g->id);
        if (!u.exec(e)) return false;
        {
            Sql q(conn, "SELECT count(*) FROM rights_grant WHERE movie_id=? AND +grantee_id=? AND state='signed';");
            q.i(g->movie_id).i(g->platform_id);
            if (!q.one(renewed, e)) return false;
        }
        std::optional<Film> film;
        std::optional<Platform> platform;
        if (!load_film(conn, g->movie_id, ctx.now(), film, e) || !load_platform(conn, g->platform_id, platform, e)) return false;
        return ctx.notify_player(g->producer_id, "license.ended", "Licence ended: " + film->title + " on " + platform->name,
                                 "It drew " + grouped(views) + " views. " +
                                     (renewed > 0 ? "The renewed licence takes over." : "The streaming rights are yours again and can be licensed to anyone."),
                                 payload(g->movie_id, g->platform_id, 0, g->id), e);
    }

    bool handle_streaming_week(EventContext& ectx, std::string* e)
    {
        StudioContext ctx = StudioContext::for_event(ectx);
        if (!report_views(ctx, 0, e)) return false;
        std::int64_t live = 0;
        Sql q(ctx.conn(), "SELECT count(*) FROM rights_grant WHERE state='streaming';");
        if (!q.one(live, e)) return false;
        return live == 0 || ctx.schedule(next_monday(ctx.now()), kPriorityStreamingWeek, kEventStreamingWeek, std::nullopt, "{}", e);
    }

    bool handle_platform_review(EventContext& ectx, std::string* e)
    {
        StudioContext ctx = StudioContext::for_event(ectx);
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.now();
        std::int64_t counted = 0;
        {
            Sql q(conn, "SELECT count(*) FROM platform_subscribers;");
            if (!q.one(counted, e)) return false;
        }
        if ((cal::date_from_minute(now).month - 1U) % 3U == 0U || counted == 0)
        {
            if (!count_subscribers(conn, ctx.rng(), now, e)) return false;
        }
        std::map<std::int64_t, MarketFacts> markets;
        if (!load_markets(conn, markets, e)) return false;
        std::vector<std::int64_t> platforms;
        {
            Sql q(conn, "SELECT f.company_id FROM platform_profile f JOIN company c ON c.id=f.company_id WHERE c.status='active' AND f.launched_at<=? ORDER BY f.company_id;");
            q.i(now);
            while (q.next()) platforms.push_back(q.col_i(0));
            if (!q.ok()) return q.fail_into(e);
        }
        std::vector<std::string> names;
        for (std::int64_t id : platforms)
        {
            std::optional<Platform> p;
            if (!load_platform(conn, id, p, e) || !book_subscriptions(ctx, *p, markets, e) || !look_for_films(ctx, *p, markets, e)) return false;
            names.push_back(p->name);
        }
        if (counted == 0 && !names.empty() &&
            !ctx.notify_player(ctx.state().player_company_id, "streaming.launch", "Films can now be watched at home by subscription",
                               joined(names) + (names.size() > 1U ? " open" : " opens") + " for business. Finished films and films from your library can be licensed to them for a limited time.",
                               "{}", e))
        {
            return false;
        }
        return ctx.schedule(cal::start_of_next_month(now), kPriorityPlatformReview, kEventPlatformReview, std::nullopt, "{}", e);
    }

    void register_streaming_handlers(CareerCalendar& calendar)
    {
        calendar.register_handler(kEventLicenseTurn, &handle_license_turn);
        calendar.register_handler(kEventLicenseLapse, &handle_license_lapse);
        calendar.register_handler(kEventLicensePremiere, &handle_license_premiere);
        calendar.register_handler(kEventLicenseEnds, &handle_license_ends);
        calendar.register_handler(kEventLicenseReview, &handle_license_review);
        calendar.register_handler(kEventLicensePayment, &handle_license_payment);
        calendar.register_handler(kEventPlatformReview, &handle_platform_review);
        calendar.register_handler(kEventStreamingWeek, &handle_streaming_week);
    }

    // =====================================================================
    // Upgrade and new-career setup
    // =====================================================================

    bool ensure_streaming(SqliteConnection& conn, std::string* error_message)
    {
        if (!conn.execute("BEGIN IMMEDIATE;")) return fail(error_message, conn.last_error());
        auto abort = [&](const std::string& why)
        {
            conn.execute("ROLLBACK;");
            return fail(error_message, "Streaming upgrade failed: " + why);
        };
        std::string e;
        {
            const std::string config =
                "{\"launch_year\":" + num(kStreamingLaunchYear) + ",\"adoption\":{\"ramp_years\":" + num(kAdoptionRampYears) + ",\"mature_bp\":[" + num(kAdoptionLo) +
                "," + num(kAdoptionHi) + "]},\"unsimulated_pct\":" + num(kUnsimulatedServicesPct) + ",\"subscription_tickets_bp\":" + num(kSubscriptionTicketsBp) +
                ",\"film_budget_bp\":" + num(kFilmBudgetBp) + ",\"window_days\":{\"minimum\":" + num(kMinTheatricalWindowDays) + ",\"standard\":" +
                num(kStandardTheatricalWindowDays) + "},\"months\":[" + num(kMinLicenseMonths) + "," + num(kMaxLicenseMonths) + "],\"view_value_bp\":" +
                num(kViewValueBp) + ",\"non_exclusive_bp\":" + num(kNonExclusiveBp) + ",\"premiere_bp\":" + num(kPremiereBp) + ",\"unseen_bp\":" + num(kUnseenBp) +
                ",\"languages_bp\":[10000," + num(kDubbedBp) + "," + num(kSubtitledBp) + "," + num(kOtherLanguageBp) + "],\"bonus\":{\"max_bp\":" + num(kMaxBonusBp) +
                ",\"target_bp\":" + num(kBonusTargetBp) + ",\"days\":" + num(kReviewDays) + "},\"max_reach_bp\":" + num(kMaxReachBp) + ",\"weekly_pickup_bp\":" +
                num(kWeeklyPickupBp) + ",\"fee_policy\":\"fixed_at_signing\",\"inputs\":\"public_facts_and_own_screening\"}";
            Sql ins(conn, "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
            ins.i(kRuleStreaming).t("streaming_rights").t(kStreamingVersion).t("provisional").t(core::hash::to_hex64(core::hash::fnv1a64(config))).t(config);
            if (!ins.exec(&e)) return abort(e);
        }
        pc::CareerState state;
        if (!pc::read_career_state(conn, state, &e)) return abort(e);
        std::vector<std::int64_t> markets;
        {
            Sql q(conn, "SELECT id FROM market ORDER BY id;");
            while (q.next()) markets.push_back(q.col_i(0));
            if (!q.ok()) return abort(q.error());
        }
        for (std::int64_t m : markets)
        {
            core::random::RandomEngine rng(core::hash::derive_seed32(state.seed, "t6.market_streaming", static_cast<std::uint64_t>(m)));
            Sql ins(conn, "INSERT OR IGNORE INTO market_streaming(market_id,adoption_bp,rule_version_id) VALUES(?,?,?);");
            ins.i(m).i(uniform_i64(rng, kAdoptionLo, kAdoptionHi)).i(kRuleStreaming);
            if (!ins.exec(&e)) return abort(e);
        }

        struct Company
        {
            std::int64_t id, home, reputation, founded_at;
        };
        std::vector<Company> companies;
        {
            Sql q(conn,
                "SELECT c.id,c.home_market_id,c.reputation,c.founded_at FROM company c JOIN company_role r ON r.company_id=c.id AND r.role='ott' "
                "WHERE NOT EXISTS(SELECT 1 FROM platform_profile f WHERE f.company_id=c.id) ORDER BY c.id;");
            while (q.next()) companies.push_back(Company{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3)});
            if (!q.ok()) return abort(q.error());
        }
        const std::int64_t launch = cal::minute_from_date(cal::CivilDate{kStreamingLaunchYear, 1U, 1U});
        std::map<std::int64_t, std::vector<std::pair<std::int64_t, std::int64_t>>> weights; // market -> (platform, weight)
        for (const Company& c : companies)
        {
            core::random::RandomEngine rng(core::hash::derive_seed32(state.seed, "t6.platform", static_cast<std::uint64_t>(c.id)));
            const auto& genres = genre_catalogue();
            const std::uint32_t first = uniform_index(rng, genres.size());
            const std::uint32_t second = (first + 1U + uniform_index(rng, genres.size() - 1U)) % static_cast<std::uint32_t>(genres.size());
            const std::uint32_t style = name_style_of_market(conn, c.home);
            Sql ins(conn, "INSERT INTO platform_profile(company_id,executive,genre1,genre2,launched_at,rule_version_id) VALUES(?,?,?,?,?,?);");
            ins.i(c.id).t(make_person_name(rng, style)).t(genres[first].code).t(genres[second].code).i(std::max(launch, cal::start_of_day(c.founded_at))).i(kRuleStreaming);
            if (!ins.exec(&e)) return abort(e);
            for (std::int64_t m : markets)
            {
                const bool home = m == c.home;
                const std::int64_t roll = uniform_i64(rng, 0, 9'999);
                const std::int64_t jitter = uniform_i64(rng, 70, 130);
                if (!home && roll >= 1'500 + c.reputation * 6 / 10) continue; // a strong brand reaches more countries
                weights[m].emplace_back(c.id, (5'000 + c.reputation) * jitter / 100 * (home ? 3 : 1));
            }
        }
        for (const auto& [m, entries] : weights)
        {
            std::int64_t total = 0;
            for (const auto& w : entries) total += w.second;
            for (const auto& [platform, weight] : entries)
            {
                Sql ins(conn, "INSERT INTO platform_market(platform_id,market_id,share_bp) VALUES(?,?,?);");
                ins.i(platform).i(m).i(clampv(weight * 10'000 / std::max<std::int64_t>(1, total), 1, 10'000));
                if (!ins.exec(&e)) return abort(e);
            }
        }

        bool pending = false;
        if (!event_pending(conn, kEventPlatformReview, pending, &e)) return abort(e);
        if (!pending)
        {
            if (state.current_minute >= launch)
            {
                core::random::RandomEngine rng(core::hash::derive_seed32(state.seed, "t6.subscribers", 0U));
                if (!count_subscribers(conn, rng, cal::start_of_day(state.current_minute), &e)) return abort(e);
            }
            if (!pc::schedule_event(conn, state, state.current_minute, std::max(launch, cal::start_of_next_month(state.current_minute)), kPriorityPlatformReview,
                                    kEventPlatformReview, std::nullopt, "{}", nullptr, &e) ||
                !pc::write_career_progress(conn, state, &e))
            {
                return abort(e);
            }
        }
        if (!conn.execute("COMMIT;")) return abort(conn.last_error());
        return true;
    }
}
