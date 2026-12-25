#include "ancillary_rights.h"
#include "crew.h"
#include "publicity.h"

#include "film_facts.h"
#include "franchises.h"
#include "release_operations.h"
#include "world_data_pack.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/hash/fnv1a.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"

#include <algorithm>
#include <array>
#include <map>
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
        constexpr std::int64_t kHistoryYears = 5;      // buyers look this far back into the film library
        constexpr std::int64_t kCandidates = 20;
        constexpr std::int64_t kRetryDays = 180;       // before the same two companies talk about the same right again
        constexpr std::int64_t kAiringHour = 20;
        constexpr std::int64_t kNpcRemakePct = 5;      // chance a month that an NPC studio looks for a film to remake
        constexpr std::int64_t kNpcOfferPct = 45;      // and that it offers one of its own rights
        constexpr std::int64_t kNpcRemakeCashPct = 12; // of its available cash
        constexpr std::int64_t kRemakeMinAudience = 6'000;

        std::string kind_code(RightsKind kind) { return rights_kind_code(kind); }
        std::string project_group(std::int64_t project_id) { return "project:" + num(project_id); }

        std::string payload(RightsKind kind, std::int64_t movie_id, std::int64_t talk_id, std::int64_t grant_id)
        {
            std::string s = "{\"movie_id\":" + num(movie_id) + ",\"kind\":\"" + kind_code(kind) + "\"";
            if (talk_id > 0) s += ",\"talk_id\":" + num(talk_id);
            if (grant_id > 0) s += ",\"grant_id\":" + num(grant_id);
            return s + "}";
        }

        std::string pct_text(std::int64_t bp)
        {
            return bp % 100 == 0 ? num(bp / 100) + "%" : num(bp / 100) + "." + num(bp % 100 / 10) + "%";
        }

        std::string with_article(const std::string& name, bool capital)
        {
            const bool vowel = !name.empty() && std::string("AEIOUaeiou").find(name[0]) != std::string::npos;
            return std::string(capital ? "A" : "a") + (vowel ? "n " : " ") + name;
        }

        // ------------------------------------------------------------ buyers

        struct Buyer
        {
            std::int64_t id = 0;
            std::string name;
            std::string currency;
            bool active = false;
            bool is_player = false;
            bool studio = false;
            std::string kind;       // ancillary_buyer.kind; empty for studios
            std::string executive;
            std::string genre1;
            std::string genre2;
            std::int64_t market_id = 0; // a network's market; a studio's home market
            std::int64_t strength = 10'000;
            std::string language;       // of that market
        };

        bool load_buyer(SqliteConnection& conn, std::int64_t id, std::optional<Buyer>& out, std::string* e)
        {
            out.reset();
            Sql q(conn,
                "SELECT c.id,c.name,c.operating_currency,c.status='active',c.is_player,"
                "EXISTS(SELECT 1 FROM company_role r WHERE r.company_id=c.id AND r.role='studio'),COALESCE(b.kind,''),COALESCE(b.executive,''),"
                "COALESCE(b.genre1,s.genre_primary,''),COALESCE(b.genre2,s.genre_secondary,''),COALESCE(b.market_id,c.home_market_id),COALESCE(b.strength_bp,10000),"
                "m.language_code FROM company c LEFT JOIN ancillary_buyer b ON b.company_id=c.id LEFT JOIN studio_profile s ON s.company_id=c.id "
                "JOIN market m ON m.id=COALESCE(b.market_id,c.home_market_id) WHERE c.id=?;");
            q.i(id);
            if (q.next())
            {
                Buyer b;
                b.id = q.col_i(0);
                b.name = q.col_t(1);
                b.currency = q.col_t(2);
                b.active = q.col_i(3) != 0;
                b.is_player = q.col_i(4) != 0;
                b.studio = q.col_i(5) != 0;
                b.kind = q.col_t(6);
                b.executive = q.col_t(7);
                b.genre1 = q.col_t(8);
                b.genre2 = q.col_t(9);
                b.market_id = q.col_i(10);
                b.strength = q.col_i(11);
                b.language = q.col_t(12);
                out = std::move(b);
            }
            return q.ok() ? true : q.fail_into(e);
        }

        bool deals_in(const Buyer& b, RightsKind kind) { return kind == RightsKind::Remake ? b.studio : b.kind == rights_kind_code(kind); }

        std::int64_t taste_bp(const Buyer& b, const std::string& genre)
        {
            if (b.genre1.empty()) return 10'000; // the player decides for themselves
            return genre == b.genre1 ? 12'000 : (genre == b.genre2 ? 11'000 : 9'500);
        }

        // ------------------------------------------------------------ what a right is worth

        std::int64_t ends_of(const RightsTerms& t) { return cal::add_months(t.starts_at, static_cast<std::int32_t>(t.months)); }

        /** Interest (0..10000) grows with the square of appeal: a film people love sells far more than an average one. */
        std::int64_t interest_of(std::int64_t appeal) { return clampv(appeal, 0, 10'000) * clampv(appeal, 0, 10'000) / 10'000; }

        std::int64_t freshness_at(const Film& f, std::int64_t at)
        {
            if (!f.first_public.has_value() || at <= *f.first_public) return 10'000;
            return rights_freshness_bp((at - *f.first_public) / kDay);
        }

        bool streams_in(SqliteConnection& conn, std::int64_t movie_id, std::int64_t market_id, std::int64_t by, bool& out, std::string* e)
        {
            Sql q(conn,
                "SELECT 1 FROM rights_grant g JOIN rights_market m ON m.grant_id=g.id AND m.market_id=? WHERE g.movie_id=? AND g.state<>'draft' AND g.starts_at<=? LIMIT 1;");
            q.i(market_id).i(movie_id).i(by);
            out = q.next();
            return q.ok() ? true : q.fail_into(e);
        }

        /** Viewers of a network's first airing on `at`. */
        bool first_airing(SqliteConnection& conn, const Film& f, const Buyer& b, const std::map<std::int64_t, MarketFacts>& markets, std::int64_t at,
                          std::int64_t appeal, std::int64_t& viewers, std::int64_t& reach, std::string* e)
        {
            viewers = reach = 0;
            const auto it = markets.find(b.market_id);
            if (it == markets.end()) return true;
            reach = scaled(it->second.population, b.strength, 10'000);
            std::int64_t v = scaled(reach, clampv(known_in(f, markets, b.market_id) + 300, 0, 10'000), 10'000);
            v = scaled(v, scaled(interest_of(appeal), kTvReachBp, 10'000), 10'000);
            v = scaled(v, taste_bp(b, f.genre), 10'000);
            if (it->second.language != f.language) v = scaled(v, kTvForeignBp, 10'000);
            v = scaled(v, freshness_at(f, at), 10'000);
            bool streams = false;
            if (!streams_in(conn, f.movie_id, b.market_id, at, streams, e)) return false;
            viewers = streams ? scaled(v, kTvAfterStreamingBp, 10'000) : v;
            return true;
        }

        std::int64_t repeat_bp(std::int64_t airing) // 0 is the first
        {
            std::int64_t v = 10'000;
            for (std::int64_t i = 0; i < airing; ++i) v = v * kRepeatAudienceBp / 10'000;
            return v;
        }

        /** Sales in pieces, and the same sales with each piece counted by what a ticket is worth where it is sold (in tickets of the buyer's home). */
        struct Sales
        {
            std::int64_t units = 0;
            std::int64_t worth = 0;

            Sales times(std::int64_t a, std::int64_t b) const { return Sales{scaled(units, a, b), scaled(worth, a, b)}; }
        };

        /** Albums or products a film sells in its first year, given how good they are. */
        Sales year_units(RightsKind kind, const Film& f, const Buyer& b, const std::vector<std::int64_t>& territory,
                                const std::map<std::int64_t, MarketFacts>& markets, std::int64_t appeal)
        {
            const bool music = kind == RightsKind::Music;
            std::int64_t rate = (music ? kAlbumBuyersPpm : kProductBuyersPpm) * 1'000 * money_scale_of(markets); // per thousand million
            rate = scaled(rate, interest_of(appeal), 10'000);
            rate = scaled(rate, music ? music_genre_bp(f.genre) : goods_genre_bp(f.genre), 10'000);
            rate = scaled(rate, b.strength, 10'000);
            rate = scaled(rate, taste_bp(b, f.genre), 10'000);
            if (!music) rate = scaled(rate, franchise_goods_bp(f.franchise_standing, f.franchise_films), 10'000);
            Sales sales;
            for (std::int64_t m : territory)
            {
                const auto it = markets.find(m);
                if (it == markets.end()) continue;
                std::int64_t u = scaled(scaled(it->second.population, known_in(f, markets, m), 10'000), rate, 1'000'000'000);
                if (music && it->second.language != f.language) u = scaled(u, kForeignSongsBp, 10'000);
                if (music && !f.composer.empty())
                {
                    const auto fame = f.composer.find(m);
                    u = scaled(u, kSoundtrackBaseBp + (fame == f.composer.end() ? 0 : fame->second) * kSoundtrackPerFamePct / 100, 10'000);
                }
                else if (music && f.music_counts) u = scaled(u, kUnknownSoundtrackBp, 10'000);
                if (music) u = scaled(u, f.songs_bp, 10'000); // everybody can see which songs people like
                sales.units += u;
                sales.worth += counted_in(markets, u, m, b.market_id);
            }
            return sales;
        }

        std::int64_t unit_tickets_bp(RightsKind kind) { return kind == RightsKind::Music ? kAlbumTicketsBp : kProductTicketsBp; }

        /** Half of a soundtrack or a product line is the film; nobody can hear or see the other half in advance. */
        std::int64_t sales_appeal(std::int64_t film_score, std::int64_t craft) { return (film_score + craft) / 2; }

        std::int64_t limit_tickets(RightsKind kind, const RightsAppraisal& a, std::int64_t royalty_bp, std::int64_t mood_bp)
        {
            const std::int64_t value = scaled(a.value_tickets, mood_bp, 10'000);
            return pays_royalty(kind) ? advance_limit(value, a.receipts_tickets, royalty_bp) : value;
        }

        /** Buyers expect a film that has not opened yet to find the audience a budget like its own usually finds at home. */
        bool expect_opening(SqliteConnection& conn, Film& f, std::string* e)
        {
            if (f.seen || !f.admissions.empty()) return true;
            Sql q(conn, "SELECT pl.budget_tier,co.home_market_id FROM project_plan pl JOIN project p ON p.id=pl.project_id JOIN company co ON co.id=p.lead_company_id WHERE pl.project_id=?;");
            q.i(f.project_id);
            BudgetTier tier = BudgetTier::Low;
            std::int64_t scale = 1;
            if (!money_scale(conn, scale, e)) return false;
            if (q.next() && parse_budget_tier(q.col_t(0), tier)) f.admissions[q.col_i(1)] = tier_tickets(tier) * scale;
            return q.ok() ? true : q.fail_into(e);
        }

        bool appraise(SqliteConnection& conn, RightsKind kind, const Film& known, const Buyer& b, const std::map<std::int64_t, MarketFacts>& markets,
                      const RightsTerms& t, RightsAppraisal& out, std::string* e)
        {
            Film f = known;
            if (!expect_opening(conn, f, e)) return false;
            out = RightsAppraisal{};
            out.unseen = !f.judged;
            if (kind == RightsKind::Satellite)
            {
                std::int64_t star = 0, genre = 0, viewers = 0, reach = 0;
                if (!film_star_power(conn, f.movie_id, b.market_id, star, e) || !film_genre_fit(conn, b.market_id, f.genre, genre, e) ||
                    !first_airing(conn, f, b, markets, t.starts_at, appeal_from(f.audience, star, genre), viewers, reach, e))
                {
                    return false;
                }
                std::int64_t sum = 0;
                for (std::int64_t i = 0; i < airings_in(t.months); ++i) sum += repeat_bp(i);
                if (out.unseen) viewers = scaled(viewers, kUnseenRightsBp, 10'000);
                out.expected_units = scaled(viewers, sum, 10'000);
                out.value_tickets = scaled(out.expected_units, kTvViewValuePpm * money_scale_of(markets), 1'000'000);
            }
            else if (kind == RightsKind::Remake)
            {
                std::int64_t admissions = 0; // what the film brought in, not how many people it was
                for (const auto& a : f.admissions) admissions += counted_in(markets, a.second, a.first, b.market_id);
                std::int64_t v = kRemakeBaseTickets * money_scale_of(markets) + scaled(scaled(admissions, kRemakeAdmissionsBp, 10'000), 4'000 + f.audience * 12 / 10, 10'000);
                v = scaled(v, taste_bp(b, f.genre), 10'000);
                v = scaled(v, remake_term_bp(t.months), 10'000);
                if (f.first_public.has_value() && t.starts_at > *f.first_public)
                {
                    v = scaled(v, std::max<std::int64_t>(4'000, 10'000 - (t.starts_at - *f.first_public) / (365 * kDay) * 600), 10'000);
                }
                out.value_tickets = std::min(v, kRemakeMaxTickets * money_scale_of(markets));
            }
            else
            {
                Sales sales = year_units(kind, f, b, t.markets, markets, sales_appeal(f.audience, 5'000));
                sales = sales.times(freshness_at(f, t.starts_at), 10'000).times(sales_term_bp(kind, t.months), 10'000);
                if (out.unseen) sales = sales.times(kUnseenRightsBp, 10'000);
                out.expected_units = sales.units;
                out.receipts_tickets = scaled(sales.worth, unit_tickets_bp(kind), 10'000);
                out.value_tickets = scaled(out.receipts_tickets, kind == RightsKind::Music ? kMusicMarginBp : kGoodsMarginBp, 10'000);
            }
            out.fair_tickets = limit_tickets(kind, out, t.royalty_bp, 10'000);
            const std::int64_t receipts = paid_in(markets, out.receipts_tickets, b.market_id, f.owner_market);
            out.fair_minor = paid_in(markets, out.fair_tickets, b.market_id, f.owner_market);
            out.expected_receipts_minor = receipts;
            out.expected_royalty_minor = scaled(receipts, t.royalty_bp, 10'000);
            return true;
        }

        /** Nobody signs anything smaller. */
        std::int64_t least(const std::map<std::int64_t, MarketFacts>& markets) { return kMinRightsTickets * money_scale_of(markets); }

        /** What a network or company takes in a month, in tickets of its home; customers abroad count by what a ticket is worth there. */
        std::int64_t monthly_income_tickets(const Buyer& b, const std::map<std::int64_t, MarketFacts>& markets)
        {
            std::int64_t people = 0;
            for (const auto& [m, facts] : markets)
            {
                if (b.kind != "satellite") people += counted_in(markets, facts.population, m, b.market_id);
                else if (m == b.market_id) people = scaled(facts.population, b.strength, 10'000);
            }
            return scaled(people, (b.kind == "satellite" ? kNetworkIncomePpm : kCompanyIncomePpm) * money_scale_of(markets), 1'000'000);
        }

        /** Tickets a buyer may still spend on rights: a year's budget less what it signed, or part of a studio's free cash. */
        bool budget_left(SqliteConnection& conn, const Buyer& b, const std::map<std::int64_t, MarketFacts>& markets, std::int64_t now, std::int64_t& out,
                         std::string* e)
        {
            out = 0;
            std::int64_t price = 0;
            if (!tickets_worth(conn, b.id, 1, price, e)) return false;
            price = std::max<std::int64_t>(1, price);
            std::int64_t cash = 0;
            if (!pc::available_cash(conn, b.id, b.currency, cash, e)) return false;
            if (b.kind.empty())
            {
                out = std::max<std::int64_t>(0, cash) / price * (b.is_player ? 100 : kNpcRemakeCashPct) / 100;
                return true;
            }
            const std::int64_t year = scaled(monthly_income_tickets(b, markets) * 12, kRightsBudgetPct, 100);
            std::int64_t spent = 0;
            Sql q(conn, "SELECT COALESCE(sum(buyer_fee_minor),0) FROM ancillary_grant WHERE grantee_id=? AND state<>'draft' AND signed_at>?;");
            q.i(b.id).i(now - 365 * kDay);
            if (!q.one(spent, e)) return false;
            out = std::max<std::int64_t>(0, std::min(year - spent / price, cash / price));
            return true;
        }

        // ------------------------------------------------------------ conflicts and terms

        /** The first signed grant of the same right that these terms would contradict; empty when there is none. */
        bool find_conflict(SqliteConnection& conn, RightsKind kind, std::int64_t movie_id, const RightsTerms& t, std::string& reason, std::string* e)
        {
            reason.clear();
            Sql q(conn,
                "SELECT g.id,co.name,g.ends_at,COALESCE(g.language_code,''),COALESCE(l.name,''),g.state FROM ancillary_grant g JOIN company co ON co.id=g.grantee_id "
                "LEFT JOIN language l ON l.code=g.language_code WHERE g.movie_id=? AND g.kind=? AND g.state<>'draft' AND g.starts_at<? AND g.ends_at>? ORDER BY g.starts_at,g.id;");
            q.i(movie_id).t(rights_kind_code(kind)).i(ends_of(t)).i(t.starts_at);
            while (q.next())
            {
                if (kind == RightsKind::Remake)
                {
                    if (q.col_t(3) != t.language) continue;
                    reason = q.col_t(1) + (q.col_t(5) == "used" ? " is already making the " + q.col_t(4) + " remake." :
                                                                  " holds the " + q.col_t(4) + " remake rights until " + date_text(q.col_i(2)) + ".");
                    return true;
                }
                std::vector<std::string> where;
                Sql m(conn, "SELECT x.market_id,k.name FROM ancillary_market x JOIN market k ON k.id=x.market_id WHERE x.grant_id=? ORDER BY x.market_id;");
                m.i(q.col_i(0));
                while (m.next())
                {
                    if (std::find(t.markets.begin(), t.markets.end(), m.col_i(0)) != t.markets.end()) where.push_back(in_sentence(m.col_t(1)));
                }
                if (!m.ok()) return m.fail_into(e);
                if (where.empty()) continue;
                reason = q.col_t(1) + " holds the " + rights_kind_name(kind) + (kind == RightsKind::Music ? std::string() : " in " + joined(where)) + " until " +
                         date_text(q.col_i(2)) + ".";
                return true;
            }
            return q.ok() ? true : q.fail_into(e);
        }

        /** The first day a network may show the film: some weeks after its opening there and its first showing anywhere. */
        std::int64_t tv_window_ends(const Film& f, const Buyer& b)
        {
            std::int64_t opening = f.first_public.value_or(0);
            const auto it = f.openings.find(b.market_id);
            if (it != f.openings.end()) opening = std::max(opening, it->second);
            return cal::start_of_day(opening) + kTvWindowDays * kDay;
        }

        std::int64_t earliest_start(RightsKind kind, const Film& f, const Buyer& b, std::int64_t now)
        {
            const std::int64_t today = cal::start_of_day(now);
            if (kind == RightsKind::Remake) return today;
            const std::int64_t soonest = today + kMinRightsLeadDays * kDay;
            return kind == RightsKind::Satellite ? std::max(soonest, tv_window_ends(f, b)) : soonest;
        }

        /** Fills in what the kind of right itself decides: a network's market, the whole world, a studio's language. */
        void complete_terms(RightsKind kind, const Buyer& b, const std::map<std::int64_t, MarketFacts>& markets, std::int64_t now, RightsTerms& t)
        {
            if (kind == RightsKind::Satellite && t.markets.empty()) t.markets = {b.market_id};
            if (kind == RightsKind::Music && t.markets.empty())
            {
                for (const auto& m : markets) t.markets.push_back(m.first);
            }
            if (kind == RightsKind::Remake)
            {
                if (t.language.empty()) t.language = b.language;
                t.starts_at = cal::start_of_day(now);
            }
        }

        bool check_terms(SqliteConnection& conn, RightsKind kind, const std::optional<Film>& film, const std::optional<Buyer>& buyer,
                         const std::map<std::int64_t, MarketFacts>& markets, const RightsTerms& t, std::int64_t now, std::int64_t lead_days, std::string& reason,
                         std::string* e)
        {
            reason.clear();
            auto refuse = [&](const std::string& why)
            {
                reason = why;
                return true;
            };
            if (!film.has_value()) return refuse("Film not found.");
            if (!buyer.has_value() || !deals_in(*buyer, kind)) return refuse(std::string("This company does not buy ") + rights_kind_name(kind) + ".");
            if (!buyer->active) return refuse(buyer->name + " is no longer in business.");
            if (buyer->id == film->owner_id) return refuse("The studio already owns this film.");
            const TermLimits& limits = term_limits(kind);
            if (t.months < limits.months_lo || t.months > limits.months_hi)
            {
                return refuse("The term must be " + num(limits.months_lo) + " to " + num(limits.months_hi) + " months.");
            }
            if (pays_royalty(kind))
            {
                if (t.royalty_bp < limits.royalty_lo || t.royalty_bp > limits.royalty_hi || t.royalty_bp % 50 != 0)
                {
                    return refuse("The royalty must be " + pct_text(limits.royalty_lo) + " to " + pct_text(limits.royalty_hi) + ".");
                }
            }
            else if (t.royalty_bp != 0) return refuse("These rights are sold for a fixed fee.");

            std::set<std::int64_t> seen;
            for (std::int64_t m : t.markets)
            {
                if (markets.count(m) == 0U) return refuse("Unknown market.");
                if (!seen.insert(m).second) return refuse("Each market can be listed only once.");
            }
            if (kind == RightsKind::Remake)
            {
                if (!t.markets.empty()) return refuse("Remake rights go by language, not by market.");
                if (t.language != buyer->language) return refuse(buyer->name + " makes films in its own language only.");
                if (t.language == film->language) return refuse("The film was made in this language already.");
                if (!film->seen || !film->judged) return refuse("Nobody can buy a remake before audiences have seen the original.");
                return find_conflict(conn, kind, film->movie_id, t, reason, e);
            }
            if (!t.language.empty()) return refuse("Only remake rights go by language.");
            if (t.markets.empty()) return refuse("Choose at least one market.");
            if (kind == RightsKind::Satellite && (t.markets.size() != 1U || t.markets[0] != buyer->market_id))
            {
                return refuse(buyer->name + " broadcasts in " + in_sentence(markets.at(buyer->market_id).name) + " only.");
            }
            if (kind == RightsKind::Music && t.markets.size() != markets.size()) return refuse("Music rights are sold for the whole world.");
            if (t.starts_at != cal::start_of_day(t.starts_at)) return refuse("The rights must start at the beginning of a day.");
            const std::int64_t today = cal::start_of_day(now);
            if (t.starts_at < today + lead_days * kDay) return refuse("The rights must start at least " + num(lead_days) + " days from today.");
            if (t.starts_at > today + kMaxRightsLeadDays * kDay) return refuse("The rights can start at most " + num(kMaxRightsLeadDays) + " days from today.");
            if (kind == RightsKind::Satellite)
            {
                if (!film->first_public.has_value()) return refuse("A network waits until the film's first showing is planned.");
                const std::int64_t earliest = tv_window_ends(*film, *buyer);
                if (t.starts_at < earliest)
                {
                    return refuse("Television has to wait " + num(kTvWindowDays) + " days after the film's opening: " + date_text(earliest) + " at the earliest.");
                }
            }
            return find_conflict(conn, kind, film->movie_id, t, reason, e);
        }

        /** The deal in words, for mail. */
        std::string terms_text(RightsKind kind, const std::map<std::int64_t, MarketFacts>& markets, const std::string& language_name, const RightsTerms& t)
        {
            if (kind == RightsKind::Remake)
            {
                return "The right to make one " + language_name + " remake, to be greenlit within " + num(t.months) + " months of signing. The whole fee is paid on signing.";
            }
            std::string s = kind == RightsKind::Satellite ? "Television rights" : (kind == RightsKind::Music ? "The soundtrack" : "Merchandise");
            if (kind == RightsKind::Music) s += " worldwide";
            else
            {
                std::vector<std::string> where;
                for (std::int64_t m : t.markets)
                {
                    const auto it = markets.find(m);
                    if (it != markets.end()) where.push_back(in_sentence(it->second.name));
                }
                s += " in " + joined(where);
            }
            s += " for " + num(t.months) + " months from " + date_text(t.starts_at);
            if (pays_royalty(kind)) s += ", with a royalty of " + pct_text(t.royalty_bp) + " of sales once they have earned back the advance";
            return s + ". Half is paid on signing and half at the start.";
        }

        std::string fee_word(RightsKind kind) { return pays_royalty(kind) ? "Advance " : "Fee "; }

        // ------------------------------------------------------------ talks

        struct Talk
        {
            std::int64_t id = 0;
            RightsKind kind = RightsKind::Satellite;
            std::int64_t movie_id = 0;
            std::int64_t seller_id = 0;
            std::int64_t buyer_id = 0;
            std::int64_t mood = 10'000;
            std::string status;
            std::string awaiting;
            std::int64_t side(const std::string& name) const { return name == "seller" ? seller_id : buyer_id; }
        };

        struct Offer
        {
            std::int64_t id = 0;
            std::int64_t revision = 0;
            std::string from_side;
            bool is_final = false;
            std::string currency;
            std::int64_t expires_at = 0;
            RightsTerms terms;
        };

        bool load_talk(SqliteConnection& conn, std::int64_t id, std::optional<Talk>& out, std::string* e)
        {
            out.reset();
            Sql q(conn, "SELECT id,kind,movie_id,seller_id,buyer_id,mood_bp,status,COALESCE(awaiting,'') FROM ancillary_talk WHERE id=?;");
            q.i(id);
            if (q.next())
            {
                Talk t;
                t.id = q.col_i(0);
                if (!parse_rights_kind(q.col_t(1), t.kind)) return fail(e, "Unknown kind of right.");
                t.movie_id = q.col_i(2);
                t.seller_id = q.col_i(3);
                t.buyer_id = q.col_i(4);
                t.mood = q.col_i(5);
                t.status = q.col_t(6);
                t.awaiting = q.col_t(7);
                out = std::move(t);
            }
            return q.ok() ? true : q.fail_into(e);
        }

        bool latest_offer(SqliteConnection& conn, std::int64_t talk_id, std::optional<Offer>& out, std::string* e)
        {
            out.reset();
            {
                Sql q(conn,
                    "SELECT id,revision,from_side,is_final,currency_code,expires_at,fee_minor,royalty_bp,starts_at,months,COALESCE(language_code,'') "
                    "FROM ancillary_offer WHERE talk_id=? ORDER BY revision DESC LIMIT 1;");
                q.i(talk_id);
                if (q.next())
                {
                    Offer o;
                    o.id = q.col_i(0);
                    o.revision = q.col_i(1);
                    o.from_side = q.col_t(2);
                    o.is_final = q.col_i(3) != 0;
                    o.currency = q.col_t(4);
                    o.expires_at = q.col_i(5);
                    o.terms.fee_minor = q.col_i(6);
                    o.terms.royalty_bp = q.col_i(7);
                    o.terms.starts_at = q.col_i(8);
                    o.terms.months = q.col_i(9);
                    o.terms.language = q.col_t(10);
                    out = std::move(o);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            if (!out.has_value()) return true;
            Sql m(conn, "SELECT market_id FROM ancillary_offer_market WHERE offer_id=? ORDER BY market_id;");
            m.i(out->id);
            while (m.next()) out->terms.markets.push_back(m.col_i(0));
            return m.ok() ? true : m.fail_into(e);
        }

        bool offers_from(SqliteConnection& conn, std::int64_t talk_id, const std::string& side, std::int64_t& out, std::string* e)
        {
            Sql q(conn, "SELECT count(*) FROM ancillary_offer WHERE talk_id=? AND from_side=?;");
            q.i(talk_id).t(side);
            return q.one(out, e);
        }

        /** After talks that led nowhere both sides wait a month before the next ones; `reason` says until when. */
        bool talks_rest(SqliteConnection& conn, RightsKind kind, std::int64_t movie_id, std::int64_t buyer_id, const std::string& other_name, std::int64_t now,
                        std::string& reason, std::string* e)
        {
            Sql q(conn,
                "SELECT max(k.closed_at) FROM ancillary_talk k WHERE k.movie_id=? AND k.kind=? AND k.buyer_id=? AND k.status IN('declined','withdrawn','expired') "
                "AND EXISTS(SELECT 1 FROM ancillary_offer o WHERE o.talk_id=k.id);");
            q.i(movie_id).t(rights_kind_code(kind)).i(buyer_id);
            if (q.next() && !q.col_null(0) && now < q.col_i(0) + kRightsReopenDays * kDay)
            {
                reason = "Talks with " + other_name + " about these rights just ended. Ask again after " + date_text(q.col_i(0) + kRightsReopenDays * kDay) + ".";
            }
            return q.ok() ? true : q.fail_into(e);
        }

        bool open_talk(StudioContext& ctx, RightsKind kind, std::int64_t movie_id, std::int64_t seller_id, std::int64_t buyer_id, const char* side, Talk& out,
                       std::string* e)
        {
            out = Talk{0, kind, movie_id, seller_id, buyer_id, uniform_i64(ctx.rng(), 8'000, 12'000), "open", side};
            Sql ins(ctx.conn(),
                "INSERT INTO ancillary_talk(kind,movie_id,seller_id,buyer_id,opened_by,opened_at,mood_bp,status,awaiting) VALUES(?,?,?,?,?,?,?,'open',?);");
            ins.t(rights_kind_code(kind)).i(movie_id).i(seller_id).i(buyer_id).t(side).i(ctx.now()).i(out.mood).t(side);
            if (!ins.exec(e)) return false;
            out.id = pc::last_insert_id(ctx.conn());
            return true;
        }

        bool close_talk(SqliteConnection& conn, std::int64_t id, const char* status, const std::string& reason, std::int64_t now, std::string* e)
        {
            Sql u(conn, "UPDATE ancillary_talk SET status=?,awaiting=NULL,closed_at=?,reason=? WHERE id=? AND status='open';");
            u.t(status).i(now).t(reason).i(id);
            return u.exec(e);
        }

        bool schedule_turn(StudioContext& ctx, std::int64_t talk_id, std::int64_t revision, std::int64_t days_lo, std::int64_t days_hi, std::string* e)
        {
            const std::int64_t due = cal::start_of_day(ctx.now()) + uniform_i64(ctx.rng(), days_lo, days_hi) * kDay + uniform_i64(ctx.rng(), 9, 17) * 60;
            return ctx.schedule(due, kPriorityRightsTurn, kEventRightsTurn, talk_id, "{\"revision\":" + num(revision) + "}", e);
        }

        /** Puts an offer on the table: the next revision, to be answered by the other side. */
        bool put_offer(StudioContext& ctx, const Talk& talk, const std::string& from, bool is_final, const RightsTerms& t, const std::string& currency,
                       std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            std::int64_t revision = 0;
            {
                Sql q(conn, "SELECT COALESCE(max(revision),0)+1 FROM ancillary_offer WHERE talk_id=?;");
                q.i(talk.id);
                if (!q.one(revision, e)) return false;
            }
            const std::int64_t expires = cal::start_of_day(ctx.now()) + kRightsOfferValidDays * kDay;
            Sql ins(conn,
                "INSERT INTO ancillary_offer(talk_id,revision,from_side,is_final,fee_minor,currency_code,royalty_bp,starts_at,months,language_code,created_at,expires_at) "
                "VALUES(?,?,?,?,?,?,?,?,?,?,?,?);");
            ins.i(talk.id).i(revision).t(from).i(is_final ? 1 : 0).i(t.fee_minor).t(currency).i(t.royalty_bp).i(t.starts_at).i(t.months);
            if (t.language.empty()) ins.n();
            else ins.t(t.language);
            ins.i(ctx.now()).i(expires);
            if (!ins.exec(e)) return false;
            const std::int64_t offer_id = pc::last_insert_id(conn);
            for (std::int64_t m : t.markets)
            {
                Sql q(conn, "INSERT INTO ancillary_offer_market(offer_id,market_id) VALUES(?,?);");
                q.i(offer_id).i(m);
                if (!q.exec(e)) return false;
            }
            const std::string other = from == "seller" ? "buyer" : "seller";
            Sql u(conn, "UPDATE ancillary_talk SET awaiting=? WHERE id=?;");
            u.t(other).i(talk.id);
            if (!u.exec(e)) return false;
            if (talk.side(other) != ctx.state().player_company_id) return schedule_turn(ctx, talk.id, revision, kRightsReplyDaysLo, kRightsReplyDaysHi, e);
            return ctx.schedule(expires, kPriorityRightsLapse, kEventRightsLapse, talk.id, "{\"revision\":" + num(revision) + "}", e);
        }

        /** The facts every step of a talk needs. */
        struct Table
        {
            std::optional<Film> film;
            std::optional<Buyer> buyer;
            std::map<std::int64_t, MarketFacts> markets;
            studio_detail::CompanyInfo seller;
            std::string language_name; // of a remake
        };

        bool load_table(SqliteConnection& conn, std::int64_t movie_id, std::int64_t buyer_id, std::int64_t now, Table& out, std::string* e)
        {
            if (!load_film(conn, movie_id, now, out.film, e) || !load_buyer(conn, buyer_id, out.buyer, e) || !load_markets(conn, out.markets, e)) return false;
            if (out.film.has_value() && !studio_detail::load_company(conn, out.film->owner_id, out.seller, e)) return false;
            if (out.buyer.has_value())
            {
                const auto it = out.markets.find(out.buyer->market_id);
                if (it != out.markets.end()) out.language_name = it->second.language_name;
            }
            return true;
        }

        // ------------------------------------------------------------ payments

        const char* revenue_account(RightsKind kind)
        {
            switch (kind)
            {
            case RightsKind::Satellite: return pc::kAccountTelevisionRights;
            case RightsKind::Music: return pc::kAccountMusicRights;
            case RightsKind::Remake: return pc::kAccountRemakeRights;
            case RightsKind::Merchandise:
            default: return pc::kAccountMerchandiseRights;
            }
        }

        struct Grant
        {
            std::int64_t id = 0;
            RightsKind kind = RightsKind::Satellite;
            std::int64_t movie_id = 0;
            std::int64_t project_id = 0;
            std::string title;
            std::int64_t seller_id = 0;
            std::string seller_name;
            std::int64_t buyer_id = 0;
            std::string buyer_name;
            std::string language;
            std::int64_t starts_at = 0;
            std::int64_t ends_at = 0;
            std::string currency;
            std::int64_t fee = 0;
            std::string buyer_currency;
            std::int64_t buyer_fee = 0;
            std::int64_t royalty_bp = 0;
            std::int64_t ticket = 1;
            std::int64_t buyer_ticket = 1;
            std::int64_t expected_units = 0;
            std::string state;
            std::vector<std::int64_t> markets;
        };

        bool load_grant(SqliteConnection& conn, std::int64_t id, std::optional<Grant>& out, std::string* e)
        {
            out.reset();
            {
                Sql q(conn,
                    "SELECT g.id,g.kind,g.movie_id,mv.project_id,mv.title,g.grantor_id,s.name,g.grantee_id,b.name,COALESCE(g.language_code,''),g.starts_at,g.ends_at,"
                    "g.currency_code,g.fee_minor,g.buyer_currency,g.buyer_fee_minor,g.royalty_bp,g.ticket_minor,g.buyer_ticket_minor,g.expected_units,g.state "
                    "FROM ancillary_grant g JOIN movie mv ON mv.id=g.movie_id JOIN company s ON s.id=g.grantor_id JOIN company b ON b.id=g.grantee_id WHERE g.id=?;");
                q.i(id);
                if (!q.next()) return q.ok() ? true : q.fail_into(e);
                Grant g;
                g.id = q.col_i(0);
                if (!parse_rights_kind(q.col_t(1), g.kind)) return fail(e, "Unknown kind of right.");
                g.movie_id = q.col_i(2);
                g.project_id = q.col_i(3);
                g.title = q.col_t(4);
                g.seller_id = q.col_i(5);
                g.seller_name = q.col_t(6);
                g.buyer_id = q.col_i(7);
                g.buyer_name = q.col_t(8);
                g.language = q.col_t(9);
                g.starts_at = q.col_i(10);
                g.ends_at = q.col_i(11);
                g.currency = q.col_t(12);
                g.fee = q.col_i(13);
                g.buyer_currency = q.col_t(14);
                g.buyer_fee = q.col_i(15);
                g.royalty_bp = q.col_i(16);
                g.ticket = q.col_i(17);
                g.buyer_ticket = q.col_i(18);
                g.expected_units = q.col_i(19);
                g.state = q.col_t(20);
                out = std::move(g);
            }
            Sql m(conn, "SELECT market_id FROM ancillary_market WHERE grant_id=? ORDER BY market_id;");
            m.i(id);
            while (m.next()) out->markets.push_back(m.col_i(0));
            return m.ok() ? true : m.fail_into(e);
        }

        bool set_state(SqliteConnection& conn, std::int64_t grant_id, const char* state, std::string* e)
        {
            Sql u(conn, "UPDATE ancillary_grant SET state=? WHERE id=?;");
            u.t(state).i(grant_id);
            return u.exec(e);
        }

        std::string fee_commitment(std::int64_t grant_id) { return "rights:" + num(grant_id); }

        /** Moves money from the buyer to the seller: an expense there, rights revenue here, one source key each. */
        bool pay_seller(SqliteConnection& conn, const Grant& g, const std::string& memo, const std::string& source_key, std::int64_t amount, std::int64_t buyer_amount,
                        std::optional<std::int64_t> commitment, std::int64_t at, std::string* e)
        {
            if (!pc::pay_expense(conn, g.buyer_id, g.buyer_currency, pc::kAccountRightsPurchases, buyer_amount, source_key + ":buyer", "rights:" + num(g.id), memo, at,
                                 commitment, nullptr, e))
            {
                return false;
            }
            pc::LedgerPosting in;
            in.company_id = g.seller_id;
            in.currency_code = g.currency;
            in.source_key = source_key;
            in.business_group = project_group(g.project_id);
            in.memo = memo;
            in.at_minute = at;
            in.lines = {{pc::kAccountCash, amount, 0}, {revenue_account(g.kind), 0, amount}};
            return pc::post_entry(conn, in, nullptr, e);
        }

        std::string deal_memo(const Grant& g, bool royalty)
        {
            const char* what = g.kind == RightsKind::Satellite ? "TV rights"
                               : g.kind == RightsKind::Music   ? (royalty ? "Music royalty" : "Music advance")
                               : g.kind == RightsKind::Remake  ? "Remake rights"
                                                               : (royalty ? "Merchandise royalty" : "Merchandise guarantee");
            return std::string(what) + ": " + g.title;
        }

        struct Payment
        {
            std::int64_t id = 0;
            std::int64_t grant_id = 0;
            std::int64_t amount = 0;
            std::int64_t buyer_amount = 0;
            std::string source_key;
        };

        bool settle_fee(SqliteConnection& conn, const Payment& p, std::int64_t at, std::string* e)
        {
            std::optional<Grant> g;
            if (!load_grant(conn, p.grant_id, g, e)) return false;
            if (!g.has_value()) return fail(e, "Rights payment without a grant.");
            std::optional<std::int64_t> commitment;
            if (!pc::find_commitment(conn, fee_commitment(p.grant_id), commitment, nullptr, e)) return false;
            if (!pay_seller(conn, *g, deal_memo(*g, false), p.source_key, p.amount, p.buyer_amount, commitment, at, e)) return false;
            Sql u(conn, "UPDATE ancillary_payment SET state='paid',paid_at=? WHERE id=? AND state='scheduled';");
            u.i(at).i(p.id);
            if (!u.exec(e)) return false;
            if (pc::rows_changed(conn) != 1) return fail(e, "Rights payment was already settled.");
            std::int64_t open = 0;
            Sql left(conn, "SELECT count(*) FROM ancillary_payment WHERE grant_id=? AND kind='fee' AND state='scheduled';");
            left.i(p.grant_id);
            if (!left.one(open, e)) return false;
            return open > 0 || !commitment.has_value() || pc::close_commitment(conn, *commitment, true, at, e);
        }

        // ------------------------------------------------------------ signing

        /** Ends open talks about the same right that the new grant makes impossible, and tells the player if they were in them. */
        bool close_contradicted(StudioContext& ctx, const Talk& signed_talk, const std::string& title, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            std::vector<std::int64_t> open;
            {
                Sql q(conn, "SELECT id FROM ancillary_talk WHERE movie_id=? AND kind=? AND status='open' AND id<>? ORDER BY id;");
                q.i(signed_talk.movie_id).t(rights_kind_code(signed_talk.kind)).i(signed_talk.id);
                while (q.next()) open.push_back(q.col_i(0));
                if (!q.ok()) return q.fail_into(e);
            }
            std::string told;
            const std::int64_t player = ctx.state().player_company_id;
            for (std::int64_t id : open)
            {
                std::optional<Talk> talk;
                std::optional<Offer> o;
                if (!load_talk(conn, id, talk, e) || !latest_offer(conn, id, o, e)) return false;
                if (!talk.has_value() || !o.has_value()) continue;
                std::string why;
                RightsTerms t = o->terms;
                if (talk->kind == RightsKind::Remake) t.starts_at = cal::start_of_day(ctx.now());
                if (!find_conflict(conn, talk->kind, talk->movie_id, t, why, e)) return false;
                if (why.empty()) continue;
                if (!close_talk(conn, id, "withdrawn", "The rights went elsewhere: " + why, ctx.now(), e)) return false;
                if (talk->seller_id == player || talk->buyer_id == player) told = why;
            }
            // The player's own signature needs no mail about the talks it ended.
            if (told.empty() || signed_talk.seller_id == player || signed_talk.buyer_id == player) return true;
            return ctx.notify_player(player, "rights.refused", std::string("Talks ended: the ") + rights_kind_name(signed_talk.kind) + " of " + title,
                                     "The rights went elsewhere. " + told, payload(signed_talk.kind, signed_talk.movie_id, 0, 0), e);
        }

        /**
         * Turns the offer on the table into a signed grant. `refused` explains
         * a business reason that prevents it; a false result is a real error.
         */
        bool sign_rights(StudioContext& ctx, const Talk& talk, const Offer& o, std::string& refused, std::int64_t& grant_id, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t now = ctx.now();
            Table at;
            if (!load_table(conn, talk.movie_id, talk.buyer_id, now, at, e)) return false;
            RightsTerms t = o.terms;
            if (talk.kind == RightsKind::Remake) t.starts_at = cal::start_of_day(now);
            if (!check_terms(conn, talk.kind, at.film, at.buyer, at.markets, t, now, 1, refused, e)) return false;
            if (!refused.empty()) return true;
            if (at.film->owner_id != talk.seller_id)
            {
                refused = "The film has a new owner.";
                return true;
            }
            RightsAppraisal a;
            if (!appraise(conn, talk.kind, *at.film, *at.buyer, at.markets, t, a, e)) return false;

            // The buyer's side is converted once, at the exchange rate of the day, and never repriced. Statements
            // count tickets of the buyer's home: what one costs there, and the same money in the seller's currency.
            ExchangeQuote rate;
            std::int64_t buyer_ticket = 0;
            if (!exchange_quote(conn, o.currency, at.buyer->currency, rate, e) || !tickets_worth(conn, talk.buyer_id, 1, buyer_ticket, e)) return false;
            buyer_ticket = std::max<std::int64_t>(1, buyer_ticket);
            const std::int64_t ticket = std::max<std::int64_t>(1, paid_in(at.markets, 1, at.buyer->market_id, at.seller.home_market_id));
            const std::int64_t buyer_fee = std::max<std::int64_t>(1, rate(t.fee_minor));
            std::int64_t available = 0;
            if (!pc::available_cash(conn, talk.buyer_id, at.buyer->currency, available, e)) return false;
            if (available < buyer_fee)
            {
                refused = at.buyer->is_player ? "You need " + money(conn, buyer_fee, at.buyer->currency) + " in free cash to sign this." :
                                                at.buyer->name + " cannot afford these rights.";
                return true;
            }

            Sql g(conn,
                "INSERT INTO ancillary_grant(talk_id,offer_id,movie_id,kind,grantor_id,grantee_id,language_code,starts_at,ends_at,signed_at,currency_code,fee_minor,"
                "buyer_currency,buyer_fee_minor,royalty_bp,ticket_minor,buyer_ticket_minor,expected_units,state,agreement_version,rule_version_id) "
                "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,'draft',?,?);");
            g.i(talk.id).i(o.id).i(talk.movie_id).t(rights_kind_code(talk.kind)).i(talk.seller_id).i(talk.buyer_id);
            if (t.language.empty()) g.n();
            else g.t(t.language);
            g.i(t.starts_at).i(ends_of(t)).i(now).t(o.currency).i(t.fee_minor).t(at.buyer->currency).i(buyer_fee).i(t.royalty_bp).i(ticket).i(buyer_ticket)
                .i(a.expected_units).t(kAncillaryVersion).i(kRuleAncillary);
            if (!g.exec(e)) return false;
            grant_id = pc::last_insert_id(conn);
            for (std::int64_t m : t.markets)
            {
                Sql q(conn, "INSERT INTO ancillary_market(grant_id,market_id) VALUES(?,?);");
                q.i(grant_id).i(m);
                if (!q.exec(e)) return false;
            }
            if (!set_state(conn, grant_id, "signed", e) || !close_talk(conn, talk.id, "signed", "", now, e) || !close_contradicted(ctx, talk, at.film->title, e)) return false;

            std::int64_t reserve = 0;
            if (!pc::create_commitment(conn, talk.buyer_id, std::nullopt, fee_commitment(grant_id), at.buyer->currency, buyer_fee, now, reserve, e)) return false;
            std::vector<std::int64_t> due{now};
            if (talk.kind != RightsKind::Remake) due.push_back(t.starts_at);
            const std::int64_t parts = static_cast<std::int64_t>(due.size());
            if (t.fee_minor < parts || buyer_fee < parts) return fail(e, "The fee is too small to pay in parts.");
            std::vector<Payment> schedule; // written in full first: the reserve closes with the last open payment
            for (std::int64_t i = 0; i < parts; ++i)
            {
                const bool last = i + 1 == parts;
                Payment p{0, grant_id, last ? t.fee_minor - t.fee_minor / parts * i : t.fee_minor / parts, last ? buyer_fee - buyer_fee / parts * i : buyer_fee / parts,
                          "rights:" + num(grant_id) + ":fee:" + num(i + 1)};
                Sql ins(conn,
                    "INSERT INTO ancillary_payment(grant_id,kind,ordinal,due_at,amount_minor,buyer_minor,state,source_key) VALUES(?,'fee',?,?,?,?,'scheduled',?);");
                ins.i(grant_id).i(i + 1).i(due[static_cast<std::size_t>(i)]).i(p.amount).i(p.buyer_amount).t(p.source_key);
                if (!ins.exec(e)) return false;
                p.id = pc::last_insert_id(conn);
                schedule.push_back(p);
            }
            if (!settle_fee(conn, schedule[0], now, e)) return false;
            if (parts > 1 && !ctx.schedule(t.starts_at, kPriorityRightsPayment, kEventRightsPayment, schedule[1].id, "{}", e)) return false;
            if (talk.kind == RightsKind::Remake)
            {
                if (!set_state(conn, grant_id, "active", e)) return false;
            }
            else if (!ctx.schedule(t.starts_at, kPriorityRightsStart, kEventRightsStart, grant_id, "{}", e)) return false;
            return ctx.schedule(ends_of(t), kPriorityRightsEnd, kEventRightsEnd, grant_id, "{}", e);
        }

        // ------------------------------------------------------------ the other side of the table

        /** What an NPC buyer would pay for these terms today, in the seller's currency; 0 when it is not interested, and then `why`. */
        bool buyer_limit(StudioContext& ctx, const Talk& talk, const Table& at, const RightsTerms& t, std::int64_t& out, std::string& why, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            out = 0;
            why = "The film does not fit our plans at the moment.";
            RightsAppraisal a;
            std::int64_t left = 0;
            if (!appraise(conn, talk.kind, *at.film, *at.buyer, at.markets, t, a, e) || !budget_left(conn, *at.buyer, at.markets, ctx.now(), left, e)) return false;
            if (talk.kind == RightsKind::Remake)
            {
                std::int64_t idle = 0;
                if (!idle_remake_grant(conn, talk.buyer_id, ctx.now(), idle, e)) return false;
                if (idle > 0) // one remake at a time
                {
                    why = "We still have to make the remake we bought last.";
                    return true;
                }
            }
            const std::int64_t worth = limit_tickets(talk.kind, a, t.royalty_bp, talk.mood);
            if (worth >= least(at.markets) && left < least(at.markets)) why = at.buyer->kind.empty() ? "We cannot spend money on rights at the moment." : "We have spent this year's budget for film rights.";
            if (std::min(worth, left) < least(at.markets)) return true;
            out = paid_in(at.markets, std::min(worth, left), at.buyer->market_id, at.seller.home_market_id);
            // The answer to a price far above this.
            if (left >= worth) why = "The price is far above what the rights are worth to us.";
            else why = at.buyer->kind.empty() ? "We cannot spend that much on rights at the moment." : "We have spent most of this year's budget for film rights.";
            return true;
        }

        StudioArgs offer_args(const Talk& talk, const RightsTerms& t)
        {
            StudioArgs args;
            args.rights_kind = rights_kind_code(talk.kind);
            args.movie_id = talk.movie_id;
            args.buyer_id = talk.buyer_id;
            args.negotiation_id = talk.id;
            args.amount_minor = t.fee_minor;
            args.royalty_bp = t.royalty_bp;
            args.starts_at = t.starts_at;
            args.months = t.months;
            args.markets = t.markets;
            if (!t.language.empty()) args.languages = {t.language};
            return args;
        }

        bool npc_declines(StudioContext& ctx, const Talk& talk, const std::string& side, const std::string& why, std::string* e);

        /** The terms a buyer asks for when it comes to the studio itself. */
        bool draft_terms(StudioContext& ctx, const Talk& talk, const Table& at, RightsTerms& t, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            t = RightsTerms{};
            const TermLimits& limits = term_limits(talk.kind);
            const std::int64_t steps = (limits.months_hi - limits.months_lo) / 12;
            t.months = std::min(limits.months_hi, limits.months_lo + uniform_i64(ctx.rng(), 0, std::min<std::int64_t>(steps, 2)) * 12);
            t.royalty_bp = limits.royalty_default;
            t.starts_at = std::max(cal::start_of_day(ctx.now()) + uniform_i64(ctx.rng(), 30, 60) * kDay, earliest_start(talk.kind, *at.film, *at.buyer, ctx.now()));
            if (talk.kind == RightsKind::Satellite)
            {
                // A renewal follows the network's own current licence.
                Sql q(conn, "SELECT max(ends_at) FROM ancillary_grant WHERE movie_id=? AND kind='satellite' AND grantee_id=? AND state<>'draft';");
                q.i(talk.movie_id).i(talk.buyer_id);
                if (q.next() && !q.col_null(0)) t.starts_at = std::max(t.starts_at, q.col_i(0));
                if (!q.ok()) return q.fail_into(e);
            }
            complete_terms(talk.kind, *at.buyer, at.markets, ctx.now(), t);
            if (talk.kind == RightsKind::Merchandise)
            {
                for (const auto& m : at.markets)
                {
                    std::string why;
                    RightsTerms one = t;
                    one.markets = {m.first};
                    if (!find_conflict(conn, talk.kind, talk.movie_id, one, why, e)) return false;
                    if (why.empty()) t.markets.push_back(m.first);
                }
            }
            return true;
        }

        bool buyer_turn(StudioContext& ctx, const Talk& talk, const std::optional<Offer>& offered, const Table& at, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t unit = unit_of(conn, at.seller.currency);
            RightsTerms t;
            std::int64_t limit = 0;
            if (!offered.has_value())
            {
                std::string why;
                if (!draft_terms(ctx, talk, at, t, e)) return false;
                if (!check_terms(conn, talk.kind, at.film, at.buyer, at.markets, t, ctx.now(), kMinRightsLeadDays, why, e)) return false;
                std::string pass;
                if (why.empty() && !buyer_limit(ctx, talk, at, t, limit, pass, e)) return false;
                if (!why.empty() || limit <= 0) return close_talk(conn, talk.id, "withdrawn", why, ctx.now(), e);
                t.fee_minor = std::max<std::int64_t>(2, round_price(limit * 78 / 100, unit));
                const OpResult r = apply_studio_action(ctx, talk.buyer_id, StudioAction::OfferRights, offer_args(talk, t));
                if (r.ok) return true;
                return r.code == "failed" ? fail(e, r.message) : close_talk(conn, talk.id, "withdrawn", r.message, ctx.now(), e);
            }
            std::int64_t mine = 0, theirs = 0;
            if (!offers_from(conn, talk.id, "buyer", mine, e) || !offers_from(conn, talk.id, "seller", theirs, e)) return false;
            t = offered->terms;
            std::string pass;
            if (!buyer_limit(ctx, talk, at, t, limit, pass, e)) return false;
            const std::int64_t asked = t.fee_minor;
            StudioArgs args;
            args.negotiation_id = talk.id;
            if (limit > 0 && asked <= limit)
            {
                const OpResult r = apply_studio_action(ctx, talk.buyer_id, StudioAction::AcceptRights, args);
                return r.ok ? true : (r.code == "failed" ? fail(e, r.message) : npc_declines(ctx, talk, "buyer", r.message, e));
            }
            bool lower_royalty = false;
            if (limit <= 0 && pays_royalty(talk.kind) && t.royalty_bp > term_limits(talk.kind).royalty_default)
            {
                t.royalty_bp = term_limits(talk.kind).royalty_default;
                if (!buyer_limit(ctx, talk, at, t, limit, pass, e)) return false;
                lower_royalty = limit > 0;
            }
            if (limit <= 0) return npc_declines(ctx, talk, "buyer", pass, e);
            if (!lower_royalty && asked / 5 * 2 > limit) return npc_declines(ctx, talk, "buyer", pass, e);
            if (offered->is_final || mine >= kMaxOffersPerSide) return npc_declines(ctx, talk, "buyer", "We could not agree on a price.", e);
            t.starts_at = std::max(t.starts_at, earliest_start(talk.kind, *at.film, *at.buyer, ctx.now())); // talks took time
            t.fee_minor = std::max<std::int64_t>(2, round_price(limit * (theirs >= kMaxOffersPerSide ? 95 : (theirs == 2 ? 88 : 80)) / 100, unit));
            if (!lower_royalty) t.fee_minor = std::min(t.fee_minor, asked);
            const OpResult r = apply_studio_action(ctx, talk.buyer_id, StudioAction::OfferRights, offer_args(talk, t));
            return r.ok ? true : (r.code == "failed" ? fail(e, r.message) : npc_declines(ctx, talk, "buyer", r.message, e));
        }

        bool seller_turn(StudioContext& ctx, const Talk& talk, const std::optional<Offer>& offered, const Table& at, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            if (!offered.has_value()) return close_talk(conn, talk.id, "withdrawn", "", ctx.now(), e);
            RightsAppraisal a;
            std::int64_t mine = 0, theirs = 0;
            if (!appraise(conn, talk.kind, *at.film, *at.buyer, at.markets, offered->terms, a, e) || !offers_from(conn, talk.id, "seller", mine, e) ||
                !offers_from(conn, talk.id, "buyer", theirs, e))
            {
                return false;
            }
            StudioArgs args;
            args.negotiation_id = talk.id;
            const std::int64_t reserve = std::max<std::int64_t>(1, a.fair_minor * uniform_i64(ctx.rng(), 68, 92) / 100);
            if (offered->terms.fee_minor >= reserve)
            {
                const OpResult r = apply_studio_action(ctx, talk.seller_id, StudioAction::AcceptRights, args);
                return r.ok ? true : (r.code == "failed" ? fail(e, r.message) : npc_declines(ctx, talk, "seller", r.message, e));
            }
            if (offered->is_final || mine >= kMaxOffersPerSide || offered->terms.fee_minor < a.fair_minor / 4)
            {
                return npc_declines(ctx, talk, "seller", offered->is_final || mine >= kMaxOffersPerSide ? "We could not agree on a price." : "The offer is far too low.", e);
            }
            RightsTerms t = offered->terms;
            t.starts_at = std::max(t.starts_at, earliest_start(talk.kind, *at.film, *at.buyer, ctx.now()));
            t.fee_minor = std::max(t.fee_minor + 1, round_price(a.fair_minor * (112 - 6 * std::min<std::int64_t>(theirs, 3)) / 100, unit_of(conn, at.seller.currency)));
            const OpResult r = apply_studio_action(ctx, talk.seller_id, StudioAction::OfferRights, offer_args(talk, t));
            return r.ok ? true : (r.code == "failed" ? fail(e, r.message) : npc_declines(ctx, talk, "seller", r.message, e));
        }

        bool notify_offer(StudioContext& ctx, const Talk& talk, const Offer& o, const Table& at, std::string* e)
        {
            const std::int64_t player = ctx.state().player_company_id;
            const bool to_seller = o.from_side == "buyer";
            if (talk.side(to_seller ? "seller" : "buyer") != player) return true;
            SqliteConnection& conn = ctx.conn();
            const std::string from = to_seller ? at.buyer->name : at.seller.name;
            const std::string what = std::string("the ") + rights_kind_name(talk.kind) + " of " + at.film->title;
            const std::string title = o.is_final          ? from + " makes a final offer for " + what
                                      : o.revision == 1   ? from + " wants " + what
                                      : to_seller         ? from + " answers with an offer for " + what
                                                          : from + " names its price for " + what;
            std::string who = to_seller && !at.buyer->executive.empty() ? at.buyer->executive + " of " + from : from;
            std::string body = who + (to_seller ? " makes an offer. " : " answers your bid. ") + fee_word(talk.kind) + money(conn, o.terms.fee_minor, o.currency) + ". " +
                               terms_text(talk.kind, at.markets, at.language_name, o.terms) + " The offer stands until " + date_text(o.expires_at) + ".";
            return ctx.notify_player(player, "rights.offer", title, body, payload(talk.kind, talk.movie_id, talk.id, 0), e);
        }

        bool notify_signed(StudioContext& ctx, const Talk& talk, const Offer& o, std::int64_t grant_id, bool player_signed, std::string* e)
        {
            const std::int64_t player = ctx.state().player_company_id;
            if (talk.seller_id != player && talk.buyer_id != player) return true;
            Table at;
            if (!load_table(ctx.conn(), talk.movie_id, talk.buyer_id, ctx.now(), at, e)) return false;
            const bool selling = talk.seller_id == player;
            const std::string other = selling ? at.buyer->name : at.seller.name;
            std::string body = (player_signed ? "You signed the deal with " + other + ". " : other + " accepts your offer. ") + fee_word(talk.kind) +
                               money(ctx.conn(), o.terms.fee_minor, o.currency) + ". " + terms_text(talk.kind, at.markets, at.language_name, o.terms);
            if (!selling) body += " You can start the remake from the Other Rights page.";
            return ctx.notify_player(player, "rights.signed", std::string("Signed: the ") + rights_kind_name(talk.kind) + " of " + at.film->title, body,
                                     payload(talk.kind, talk.movie_id, talk.id, grant_id), e);
        }

        bool npc_declines(StudioContext& ctx, const Talk& talk, const std::string& side, const std::string& why, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            if (!close_talk(conn, talk.id, "declined", why, ctx.now(), e)) return false;
            const std::string other = side == "seller" ? "buyer" : "seller";
            if (talk.side(other) != ctx.state().player_company_id) return true;
            Table at;
            if (!load_table(conn, talk.movie_id, talk.buyer_id, ctx.now(), at, e)) return false;
            const std::string name = side == "seller" ? at.seller.name : at.buyer->name;
            return ctx.notify_player(talk.side(other), "rights.refused", name + (side == "seller" ? " turns down your bid for " : " passes on ") + at.film->title,
                                     name + " ends the talks about the " + rights_kind_name(talk.kind) + ". " + why + " You can ask again after " +
                                         date_text(ctx.now() + kRightsReopenDays * kDay) + ".",
                                     payload(talk.kind, talk.movie_id, talk.id, 0), e);
        }

        // ------------------------------------------------------------ results

        bool film_quality(SqliteConnection& conn, const Film& f, std::int64_t& out, std::string* e)
        {
            out = f.audience;
            Sql q(conn, "SELECT overall_score FROM quality_assessment WHERE movie_id=? ORDER BY assessed_at DESC,id DESC LIMIT 1;");
            q.i(f.movie_id);
            if (q.next()) out = q.col_i(0);
            return q.ok() ? true : q.fail_into(e);
        }

        /** How good a film's songs or products turn out: the same whoever buys them, and unknown before they are out. */
        std::int64_t hidden_craft(std::uint32_t seed, RightsKind kind, std::int64_t movie_id)
        {
            core::random::RandomEngine rng(core::hash::derive_seed32(seed, kind == RightsKind::Music ? "t6.soundtrack" : "t6.merchandise", static_cast<std::uint64_t>(movie_id)));
            return uniform_i64(rng, 1'800, 9'000);
        }

        struct Performance
        {
            std::int64_t appeal = 0;
            std::int64_t units = 0;
            std::int64_t receipts = 0;
            std::int64_t royalty = 0;
            std::int64_t paid = 0;
            std::int64_t reported_until = 0;
        };

        bool load_performance(SqliteConnection& conn, std::int64_t grant_id, std::optional<Performance>& out, std::string* e)
        {
            out.reset();
            Sql q(conn, "SELECT appeal,units,receipts_minor,royalty_minor,paid_minor,reported_until FROM ancillary_performance WHERE grant_id=?;");
            q.i(grant_id);
            if (q.next()) out = Performance{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3), q.col_i(4), q.col_i(5)};
            return q.ok() ? true : q.fail_into(e);
        }

        struct RoyaltyDue
        {
            Grant grant;
            std::int64_t period_end = 0;
            std::int64_t amount = 0;
            std::int64_t buyer_amount = 0;
            bool first = false; // the advance has just been earned back
        };

        /**
         * Reports one label's or company's sales up to `until`. The receipts are
         * added to `receipts` (buyer -> its own currency) and a royalty above the
         * advance to `due`, so the caller can book the sales before paying it.
         */
        bool write_statement(StudioContext& ctx, const Grant& g, const std::map<std::int64_t, MarketFacts>& markets, std::int64_t until,
                             std::map<std::int64_t, std::int64_t>& receipts, std::vector<RoyaltyDue>& due, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            std::optional<Performance> p;
            std::optional<Film> film;
            std::optional<Buyer> buyer;
            if (!load_performance(conn, g.id, p, e)) return false;
            if (!p.has_value() || until <= p->reported_until) return true;
            if (!load_film(conn, g.movie_id, ctx.now(), film, e) || !load_buyer(conn, g.buyer_id, buyer, e)) return false;
            if (!film.has_value() || !buyer.has_value()) return true;
            // Sales start again, stronger, when a film opens after its soundtrack or products.
            std::int64_t anchor = g.starts_at;
            if (film->first_public.has_value() && *film->first_public > g.starts_at && *film->first_public <= until) anchor = cal::start_of_day(*film->first_public);
            std::int64_t share = 0;
            for (std::int64_t day = p->reported_until; day < until; day += kDay)
            {
                const std::int64_t k = (day >= anchor ? day - anchor : day - g.starts_at) / (30 * kDay);
                share += g.kind == RightsKind::Music ? album_month_bp(k) : goods_month_bp(k);
            }
            const Sales sold = year_units(g.kind, *film, *buyer, g.markets, markets, p->appeal)
                                   .times(freshness_at(*film, g.starts_at), 10'000)
                                   .times(share, 30 * 10'000)
                                   .times(uniform_i64(ctx.rng(), 90, 110), 100);
            const std::int64_t units = sold.units;
            const std::int64_t sales = scaled(scaled(sold.worth, unit_tickets_bp(g.kind), 10'000), g.ticket, 1);
            const std::int64_t royalty = scaled(sales, g.royalty_bp, 10'000);
            const std::int64_t above = std::max<std::int64_t>(0, p->royalty + royalty - g.fee) - p->paid;
            Sql ins(conn,
                "INSERT INTO ancillary_statement(grant_id,period_start,period_end,units,receipts_minor,royalty_minor,paid_minor) VALUES(?,?,?,?,?,?,?);");
            ins.i(g.id).i(p->reported_until).i(until).i(units).i(sales).i(royalty).i(above);
            if (!ins.exec(e)) return false;
            Sql u(conn,
                "UPDATE ancillary_performance SET units=units+?,receipts_minor=receipts_minor+?,royalty_minor=royalty_minor+?,paid_minor=paid_minor+?,reported_until=? "
                "WHERE grant_id=?;");
            u.i(units).i(sales).i(royalty).i(above).i(until).i(g.id);
            if (!u.exec(e)) return false;
            const std::int64_t converted = scaled(sales, g.buyer_ticket, g.ticket);
            if (converted > 0) receipts[g.buyer_id] += converted;
            if (above > 0) due.push_back(RoyaltyDue{g, until, above, std::max<std::int64_t>(1, scaled(above, g.buyer_ticket, g.ticket)), p->paid == 0});
            return true;
        }

        /** A buyer's own income: part stays as cash, the rest runs the company. */
        bool book_income(StudioContext& ctx, std::int64_t buyer_id, const std::string& currency, std::int64_t income, std::int64_t kept, const std::string& key,
                         const std::string& memo, std::string* e)
        {
            if (income <= 0) return true;
            kept = clampv(kept, 0, income);
            pc::LedgerPosting post;
            post.company_id = buyer_id;
            post.currency_code = currency;
            post.source_key = key + ":" + num(buyer_id) + ":" + num(ctx.now());
            post.business_group = "rights";
            post.memo = memo;
            post.at_minute = ctx.now();
            if (kept > 0) post.lines.push_back({pc::kAccountCash, kept, 0});
            if (income > kept) post.lines.push_back({pc::kAccountCompanyOperations, income - kept, 0});
            post.lines.push_back({pc::kAccountCompanySales, 0, income});
            return pc::post_entry(ctx.conn(), post, nullptr, e);
        }

        bool pay_royalty(StudioContext& ctx, const RoyaltyDue& d, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            std::int64_t ordinal = 0;
            {
                Sql q(conn, "SELECT count(*)+1 FROM ancillary_payment WHERE grant_id=? AND kind='royalty';");
                q.i(d.grant.id);
                if (!q.one(ordinal, e)) return false;
            }
            const std::string key = "rights:" + num(d.grant.id) + ":royalty:" + num(ordinal);
            if (!pay_seller(conn, d.grant, deal_memo(d.grant, true), key, d.amount, d.buyer_amount, std::nullopt, ctx.now(), e)) return false;
            Sql ins(conn,
                "INSERT INTO ancillary_payment(grant_id,kind,ordinal,due_at,amount_minor,buyer_minor,state,paid_at,source_key) VALUES(?,'royalty',?,?,?,?,'paid',?,?);");
            ins.i(d.grant.id).i(ordinal).i(d.period_end).i(d.amount).i(d.buyer_amount).i(ctx.now()).t(key);
            return ins.exec(e);
        }

        constexpr std::int64_t kSalesKeptPct = 40; // of receipts stays with the buyer; always more than the highest royalty

        // ------------------------------------------------------------ buyers look for films

        /** Whether this right of this film is free for `buyer` to ask for, and the two have not talked about it lately. */
        bool may_ask(SqliteConnection& conn, RightsKind kind, std::int64_t movie_id, const Buyer& b, std::int64_t now, bool& out, std::string* e)
        {
            out = false;
            const std::string scope = kind == RightsKind::Satellite ? " AND EXISTS(SELECT 1 FROM ancillary_market m WHERE m.grant_id=g.id AND m.market_id=" + num(b.market_id) + ")"
                                      : kind == RightsKind::Remake  ? " AND g.language_code='" + b.language + "'"
                                                                    : std::string();
            const std::string rivals = kind == RightsKind::Satellite ? " AND EXISTS(SELECT 1 FROM ancillary_buyer x WHERE x.company_id=t.buyer_id AND x.market_id=" + num(b.market_id) + ")"
                                       : kind == RightsKind::Remake  ? " AND EXISTS(SELECT 1 FROM company c JOIN market x ON x.id=c.home_market_id WHERE c.id=t.buyer_id AND x.language_code='" +
                                                                          b.language + "')"
                                                                    : std::string();
            Sql q(conn, ("SELECT NOT EXISTS(SELECT 1 FROM ancillary_grant g WHERE g.movie_id=?1 AND g.kind=?2 AND g.state<>'draft' AND g.ends_at>?3" + scope +
                         ") AND NOT EXISTS(SELECT 1 FROM ancillary_talk t WHERE t.movie_id=?1 AND t.kind=?2 AND ((t.status='open'" + rivals +
                         ") OR (t.buyer_id=?4 AND t.opened_at>?5)));").c_str());
            q.i(movie_id).t(rights_kind_code(kind)).i(now + 60 * kDay).i(b.id).i(now - kRetryDays * kDay);
            std::int64_t v = 0;
            if (!q.one(v, e)) return false;
            out = v != 0;
            return true;
        }

        /** Films a buyer could hear of: finished ones, newest first, from the past few years. */
        bool film_shelf(SqliteConnection& conn, std::int64_t now, std::vector<std::int64_t>& out, std::string* e)
        {
            Sql q(conn,
                "SELECT mv.id FROM movie mv JOIN project pr ON pr.id=mv.project_id JOIN company co ON co.id=pr.lead_company_id "
                "LEFT JOIN historical_release h ON h.movie_id=mv.id "
                "WHERE co.status='active' AND pr.stage<>'cancelled' AND (h.released_at>=? OR pr.origin='career') ORDER BY mv.id DESC LIMIT ?;");
            q.i(now - kHistoryYears * 365 * kDay).i(kCandidates * 2);
            while (q.next()) out.push_back(q.col_i(0));
            return q.ok() ? true : q.fail_into(e);
        }

        using FilmCache = std::map<std::int64_t, std::optional<Film>>;

        bool cached_film(SqliteConnection& conn, FilmCache& cache, std::int64_t movie_id, std::int64_t now, const std::optional<Film>*& out, std::string* e)
        {
            auto it = cache.find(movie_id);
            if (it == cache.end())
            {
                std::optional<Film> f;
                if (!load_film(conn, movie_id, now, f, e)) return false;
                it = cache.emplace(movie_id, std::move(f)).first;
            }
            out = &it->second;
            return true;
        }

        bool look_for_rights(StudioContext& ctx, const Buyer& b, const std::map<std::int64_t, MarketFacts>& markets, const std::vector<std::int64_t>& shelf,
                             FilmCache& cache, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t now = ctx.now();
            RightsKind kind = RightsKind::Satellite;
            if (!parse_rights_kind(b.kind, kind)) return true;
            std::int64_t left = 0;
            if (!budget_left(conn, b, markets, now, left, e)) return false;
            if (left < 2 * least(markets)) return true;
            if (kind == RightsKind::Satellite)
            {
                // A film that did well enough is renewed before its time runs out.
                std::vector<std::pair<std::int64_t, std::int64_t>> ending;
                Sql q(conn,
                    "SELECT g.movie_id,g.grantor_id,g.expected_units,p.units FROM ancillary_grant g JOIN ancillary_performance p ON p.grant_id=g.id "
                    "JOIN company co ON co.id=g.grantor_id WHERE g.grantee_id=? AND g.state='active' AND g.ends_at>? AND g.ends_at<=? AND co.status='active' "
                    "AND NOT EXISTS(SELECT 1 FROM ancillary_grant n WHERE n.movie_id=g.movie_id AND n.kind=g.kind AND n.grantee_id=g.grantee_id AND n.starts_at>=g.ends_at) "
                    "AND NOT EXISTS(SELECT 1 FROM ancillary_talk t WHERE t.movie_id=g.movie_id AND t.kind=g.kind AND t.buyer_id=g.grantee_id AND (t.status='open' OR t.opened_at>?)) "
                    "ORDER BY g.ends_at,g.id;");
                q.i(b.id).i(now + 45 * kDay).i(now + 90 * kDay).i(now - kRetryDays * kDay);
                while (q.next())
                {
                    if (q.col_i(3) * 10 >= q.col_i(2) * 7) ending.emplace_back(q.col_i(0), q.col_i(1));
                }
                if (!q.ok()) return q.fail_into(e);
                for (const auto& [movie, seller] : ending)
                {
                    if (uniform_i64(ctx.rng(), 0, 99) >= 70) continue;
                    Talk talk;
                    if (!open_talk(ctx, kind, movie, seller, b.id, "buyer", talk, e) || !schedule_turn(ctx, talk.id, 0, 1, 12, e)) return false;
                }
            }
            if (uniform_i64(ctx.rng(), 0, 99) >= 60) return true;
            struct Candidate
            {
                std::int64_t value, movie_id, seller_id;
            };
            std::vector<Candidate> found;
            for (std::int64_t movie : shelf)
            {
                const std::optional<Film>* f = nullptr;
                if (!cached_film(conn, cache, movie, now, f, e)) return false;
                if (!f->has_value()) continue;
                if (kind == RightsKind::Satellite && !(*f)->first_public.has_value()) continue;
                if (kind == RightsKind::Merchandise && goods_genre_bp((*f)->genre) < 4'000) continue;
                bool free = false;
                if (!may_ask(conn, kind, movie, b, now, free, e)) return false;
                if (!free) continue;
                RightsTerms t;
                t.months = term_limits(kind).months_default;
                t.royalty_bp = term_limits(kind).royalty_default;
                t.starts_at = std::max(cal::start_of_day(now) + 45 * kDay, earliest_start(kind, **f, b, now));
                complete_terms(kind, b, markets, now, t);
                if (kind == RightsKind::Merchandise)
                {
                    for (const auto& m : markets) t.markets.push_back(m.first);
                }
                RightsAppraisal a;
                if (!appraise(conn, kind, **f, b, markets, t, a, e)) return false;
                if (a.fair_tickets >= 2 * least(markets) && a.fair_tickets <= left) found.push_back(Candidate{a.fair_tickets, movie, (*f)->owner_id});
            }
            std::sort(found.begin(), found.end(), [](const Candidate& x, const Candidate& y)
            {
                return x.value != y.value ? x.value > y.value : x.movie_id < y.movie_id;
            });
            for (const Candidate& c : found)
            {
                if (uniform_i64(ctx.rng(), 0, 99) >= 50) continue;
                Talk talk;
                return open_talk(ctx, kind, c.movie_id, c.seller_id, b.id, "buyer", talk, e) && schedule_turn(ctx, talk.id, 0, 1, 20, e);
            }
            return true;
        }

        bool load_buyers(SqliteConnection& conn, std::vector<std::int64_t>& out, std::string* e)
        {
            Sql q(conn, "SELECT b.company_id FROM ancillary_buyer b JOIN company c ON c.id=b.company_id WHERE c.status='active' ORDER BY b.company_id;");
            while (q.next()) out.push_back(q.col_i(0));
            return q.ok() ? true : q.fail_into(e);
        }

        bool load_remake(SqliteConnection& conn, std::int64_t project_id, std::int64_t& grant_id, std::int64_t& source_movie, std::string* e)
        {
            grant_id = source_movie = 0;
            Sql q(conn, "SELECT grant_id,source_movie_id FROM remake_project WHERE project_id=?;");
            q.i(project_id);
            if (q.next())
            {
                grant_id = q.col_i(0);
                source_movie = q.col_i(1);
            }
            return q.ok() ? true : q.fail_into(e);
        }
    }

    // =====================================================================
    // Public rules
    // =====================================================================

    const char* rights_kind_code(RightsKind kind) noexcept
    {
        switch (kind)
        {
        case RightsKind::Satellite: return "satellite";
        case RightsKind::Music: return "music";
        case RightsKind::Remake: return "remake";
        case RightsKind::Merchandise:
        default: return "merchandise";
        }
    }

    const char* rights_kind_name(RightsKind kind) noexcept
    {
        switch (kind)
        {
        case RightsKind::Satellite: return "TV rights";
        case RightsKind::Music: return "music rights";
        case RightsKind::Remake: return "remake rights";
        case RightsKind::Merchandise:
        default: return "merchandise rights";
        }
    }

    bool parse_rights_kind(const std::string& code, RightsKind& out) noexcept
    {
        for (RightsKind k : kAllRights)
        {
            if (code == rights_kind_code(k))
            {
                out = k;
                return true;
            }
        }
        return false;
    }

    namespace
    {
        struct GenreSales
        {
            const char* genre;
            std::int64_t music, goods;
        };
        constexpr GenreSales kGenreSales[] = {
            {"action", 9'000, 13'000},     {"adventure", 8'000, 14'000},  {"animation", 14'000, 30'000},     {"comedy", 8'000, 5'000},   {"crime", 6'000, 2'500},
            {"documentary", 2'500, 800},   {"drama", 9'000, 1'500},       {"family", 11'000, 20'000},        {"fantasy", 9'000, 18'000}, {"historical", 8'000, 3'000},
            {"horror", 5'000, 5'000},      {"musical", 30'000, 6'000},    {"romance", 16'000, 3'000},        {"science_fiction", 8'000, 18'000}, {"thriller", 6'000, 2'500},
        };
        constexpr std::array<std::int64_t, 12> kAlbumMonths = {3'000, 1'800, 1'200, 900, 700, 600, 500, 400, 300, 250, 200, 150};
        constexpr std::array<std::int64_t, 12> kGoodsMonths = {2'400, 1'700, 1'300, 1'000, 800, 700, 600, 500, 400, 250, 200, 150};
    }

    std::int64_t music_genre_bp(const std::string& genre) noexcept
    {
        for (const GenreSales& g : kGenreSales)
        {
            if (genre == g.genre) return g.music;
        }
        return 8'000;
    }

    std::int64_t goods_genre_bp(const std::string& genre) noexcept
    {
        for (const GenreSales& g : kGenreSales)
        {
            if (genre == g.genre) return g.goods;
        }
        return 4'000;
    }

    std::int64_t album_month_bp(std::int64_t k) noexcept { return k < 0 ? 0 : (k < 12 ? kAlbumMonths[static_cast<std::size_t>(k)] : (k < 24 ? 100 : 60)); }
    std::int64_t goods_month_bp(std::int64_t k) noexcept { return k < 0 ? 0 : (k < 12 ? kGoodsMonths[static_cast<std::size_t>(k)] : (k < 24 ? 130 : 70)); }

    std::int64_t sales_term_bp(RightsKind kind, std::int64_t months) noexcept
    {
        std::int64_t sum = 0;
        for (std::int64_t k = 0; k < months; ++k) sum += kind == RightsKind::Music ? album_month_bp(k) : goods_month_bp(k);
        return sum;
    }

    std::int64_t advance_limit(std::int64_t value, std::int64_t receipts, std::int64_t royalty_bp) noexcept
    {
        const std::int64_t royalty = scaled(receipts, royalty_bp, 10'000);
        if (royalty >= value) return 0;
        const std::int64_t above = value - royalty / 4; // an advance larger than the royalties it covers
        return above > royalty ? above : std::min(royalty, (value - royalty) * 4);
    }

    std::int64_t remake_term_bp(std::int64_t months) noexcept { return months <= 24 ? 9'000 : (months <= 36 ? 9'000 + (months - 24) * 1'000 / 12 : 10'000 + (months - 36) * 800 / 12); }

    RightsTerms rights_terms_from(const StudioArgs& a)
    {
        RightsTerms t;
        t.fee_minor = a.amount_minor;
        t.royalty_bp = a.royalty_bp;
        t.starts_at = a.starts_at;
        t.months = a.months;
        t.markets = a.markets;
        if (!a.languages.empty()) t.language = a.languages[0];
        return t;
    }

    bool appraise_rights(SqliteConnection& conn, RightsKind kind, std::int64_t movie_id, std::int64_t buyer_id, const RightsTerms& terms, std::int64_t now,
                         RightsAppraisal& out, std::string* e)
    {
        out = RightsAppraisal{};
        Table at;
        if (!load_table(conn, movie_id, buyer_id, now, at, e)) return false;
        if (!at.film.has_value() || !at.buyer.has_value()) return true;
        RightsTerms t = terms;
        complete_terms(kind, *at.buyer, at.markets, now, t);
        return appraise(conn, kind, *at.film, *at.buyer, at.markets, t, out, e);
    }

    bool check_rights_terms(SqliteConnection& conn, RightsKind kind, std::int64_t movie_id, std::int64_t buyer_id, const RightsTerms& terms, std::int64_t now,
                            std::string& reason, std::string* e)
    {
        Table at;
        if (!load_table(conn, movie_id, buyer_id, now, at, e)) return false;
        RightsTerms t = terms;
        if (at.buyer.has_value()) complete_terms(kind, *at.buyer, at.markets, now, t);
        return check_terms(conn, kind, at.film, at.buyer, at.markets, t, now, kMinRightsLeadDays, reason, e);
    }

    bool television_blocks_release(SqliteConnection& conn, std::int64_t movie_id, std::int64_t market_id, std::int64_t release_at, bool returning, std::string& reason, std::string* e)
    {
        reason.clear();
        Sql q(conn,
            "SELECT co.name,g.starts_at,m.name FROM ancillary_grant g JOIN ancillary_market x ON x.grant_id=g.id AND x.market_id=? JOIN market m ON m.id=x.market_id "
            "JOIN company co ON co.id=g.grantee_id WHERE g.movie_id=? AND g.kind='satellite' AND g.state IN('signed','active') AND g.ends_at>? AND g.starts_at<? AND g.starts_at>? "
            "ORDER BY g.starts_at,g.id LIMIT 1;");
        q.i(market_id).i(movie_id).i(release_at).i(release_at + kTvWindowDays * kDay).i(returning ? release_at : 0);
        if (q.next())
        {
            reason = q.col_t(0) + " shows the film on television in " + in_sentence(q.col_t(2)) + " from " + date_text(q.col_i(1)) + ". Cinemas there need to open it at least " +
                     num(kTvWindowDays) + " days earlier.";
        }
        return q.ok() ? true : q.fail_into(e);
    }

    bool rights_quote(SqliteConnection& conn, std::int64_t company_id, RightsKind kind, std::int64_t movie_id, std::int64_t buyer_id, const RightsTerms& terms,
                      std::int64_t now, RightsQuote& out, std::string* e)
    {
        out = RightsQuote{};
        out.kind = rights_kind_code(kind);
        std::optional<Film> film;
        if (!load_film(conn, movie_id, now, film, e)) return false;
        if (!film.has_value()) return fail(e, "Film not found.");
        out.selling = film->owner_id == company_id;
        if (!out.selling && kind != RightsKind::Remake) return fail(e, "This film belongs to another studio.");
        const std::int64_t buyer = out.selling ? buyer_id : company_id;
        Table at;
        if (!load_table(conn, movie_id, buyer, now, at, e)) return false;
        if (!at.buyer.has_value() || !deals_in(*at.buyer, kind)) return fail(e, std::string("This company does not buy ") + rights_kind_name(kind) + ".");
        RightsTerms t = terms;
        complete_terms(kind, *at.buyer, at.markets, now, t);
        out.movie_id = movie_id;
        out.title = film->title;
        out.language_code = kind == RightsKind::Remake ? t.language : film->language;
        out.language_name = kind == RightsKind::Remake ? at.language_name : film->language_name;
        out.other_id = out.selling ? at.buyer->id : at.seller.id;
        out.other_name = out.selling ? at.buyer->name : at.seller.name;
        out.executive = out.selling ? at.buyer->executive : std::string();
        out.currency = at.seller.currency;
        out.earliest_start = earliest_start(kind, *film, *at.buyer, now);
        if (!check_terms(conn, kind, film, at.buyer, at.markets, t, now, kMinRightsLeadDays, out.problem, e)) return false;
        RightsAppraisal a;
        if (!appraise(conn, kind, *film, *at.buyer, at.markets, t, a, e)) return false;
        const std::int64_t unit = unit_of(conn, out.currency);
        std::int64_t low = 0, high = 0;
        // A buyer's mood is unknown; a studio parts with its rights for between two thirds and nearly all of what they are worth.
        const std::int64_t low_tickets = out.selling ? limit_tickets(kind, a, t.royalty_bp, 8'000) : a.fair_tickets * 68 / 100;
        const std::int64_t high_tickets = out.selling ? limit_tickets(kind, a, t.royalty_bp, 11'500) : a.fair_tickets * 95 / 100;
        low = paid_in(at.markets, low_tickets, at.buyer->market_id, at.seller.home_market_id);
        high = paid_in(at.markets, high_tickets, at.buyer->market_id, at.seller.home_market_id);
        out.low_minor = low_tickets < least(at.markets) && out.selling ? 0 : round_price(low, unit);
        out.high_minor = high_tickets < least(at.markets) && out.selling ? 0 : round_price(high, unit);
        if (out.problem.empty() && out.selling && out.high_minor == 0)
        {
            out.problem = pays_royalty(kind) && t.royalty_bp > term_limits(kind).royalty_default ? out.other_name + " could not pay this royalty and an advance as well. Ask for less."
                                                                                                : out.other_name + " sees too little in these rights to make a deal.";
        }
        out.expected_units = a.expected_units;
        out.expected_receipts_minor = a.expected_receipts_minor;
        out.expected_royalty_minor = a.expected_royalty_minor;
        out.unseen = a.unseen;
        if (kind == RightsKind::Remake)
        {
            out.known_bp = known_in(*film, at.markets, at.buyer->market_id);
            out.own_currency = at.buyer->currency;
            ExchangeQuote rate;
            if (!exchange_quote(conn, out.currency, out.own_currency, rate, e)) return false;
            out.own_cost_minor = rate(out.high_minor);
        }
        Sql q(conn, "SELECT id FROM ancillary_talk WHERE movie_id=? AND kind=? AND buyer_id=? AND status='open';");
        q.i(movie_id).t(out.kind).i(buyer);
        if (q.next()) out.open_talk_id = q.col_i(0);
        if (!q.ok()) return q.fail_into(e);
        return !out.problem.empty() || out.open_talk_id > 0 || talks_rest(conn, kind, movie_id, buyer, out.other_name, now, out.problem, e);
    }

    // =====================================================================
    // Operations
    // =====================================================================

    OpResult op_offer_rights(StudioContext& ctx, std::int64_t actor, RightsKind kind, std::int64_t movie_id, std::int64_t buyer_id, const RightsTerms& terms)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        std::optional<Film> film;
        if (!load_film(conn, movie_id, ctx.now(), film, &e)) return from_error(e);
        if (!film.has_value()) return OpResult::error("not_found", "Film not found.");
        const bool selling = film->owner_id == actor;
        if (!selling && buyer_id != 0 && buyer_id != actor) return OpResult::error("not_owner", "This film belongs to another studio.");
        Table at;
        if (!load_table(conn, movie_id, selling ? buyer_id : actor, ctx.now(), at, &e)) return from_error(e);
        if (!at.buyer.has_value() || !deals_in(*at.buyer, kind))
        {
            return selling ? OpResult::error("invalid_command", std::string("This company does not buy ") + rights_kind_name(kind) + ".") :
                             OpResult::error("not_owner", "This film belongs to another studio.");
        }
        if (terms.fee_minor < 2 || terms.fee_minor > 1'000'000'000'000'000) return OpResult::error("invalid_command", "Enter the amount you want to offer.");
        RightsTerms t = terms;
        complete_terms(kind, *at.buyer, at.markets, ctx.now(), t);
        std::string why;
        if (!check_terms(conn, kind, at.film, at.buyer, at.markets, t, ctx.now(), kMinRightsLeadDays, why, &e)) return from_error(e);
        if (!why.empty()) return OpResult::error("invalid_command", why);

        const std::string side = selling ? "seller" : "buyer";
        const std::string other = selling ? "buyer" : "seller";
        const std::string other_name = selling ? at.buyer->name : at.seller.name;
        if (!selling)
        {
            std::int64_t available = 0;
            ExchangeQuote rate;
            if (!exchange_quote(conn, at.seller.currency, at.buyer->currency, rate, &e) || !pc::available_cash(conn, actor, at.buyer->currency, available, &e))
            {
                return from_error(e);
            }
            const std::int64_t cost = rate(t.fee_minor);
            if (cost > available) return OpResult::error("insufficient_funds", "This bid needs " + money(conn, cost, at.buyer->currency) + " in free cash.");
        }

        std::int64_t open_id = 0;
        {
            Sql q(conn, "SELECT id FROM ancillary_talk WHERE movie_id=? AND kind=? AND buyer_id=? AND status='open';");
            q.i(movie_id).t(rights_kind_code(kind)).i(at.buyer->id);
            if (q.next()) open_id = q.col_i(0);
            if (!q.ok()) return from_error(q.error());
        }
        std::optional<Talk> talk;
        bool is_final = false;
        if (open_id > 0)
        {
            std::optional<Offer> last;
            std::int64_t mine = 0, theirs = 0;
            if (!load_talk(conn, open_id, talk, &e) || !latest_offer(conn, open_id, last, &e) || !offers_from(conn, open_id, side, mine, &e) ||
                !offers_from(conn, open_id, other, theirs, &e))
            {
                return from_error(e);
            }
            if (talk->awaiting != side)
            {
                return OpResult::error("invalid_stage", other_name + (last.has_value() ? " is still considering your last offer." : " is already preparing an offer for this film."));
            }
            if (mine >= kMaxOffersPerSide || (last.has_value() && last->is_final))
            {
                return OpResult::error("invalid_stage", "The talks have come to a final offer: accept or decline it.");
            }
            is_final = theirs >= kMaxOffersPerSide;
        }
        else
        {
            if (!talks_rest(conn, kind, movie_id, at.buyer->id, other_name, ctx.now(), why, &e)) return from_error(e);
            if (!why.empty()) return OpResult::error("invalid_stage", why);
            Talk fresh;
            if (!open_talk(ctx, kind, movie_id, at.seller.id, at.buyer->id, side.c_str(), fresh, &e)) return from_error(e);
            talk = fresh;
        }
        if (!put_offer(ctx, *talk, side, is_final, t, at.seller.currency, &e)) return from_error(e);
        std::optional<Offer> o;
        if (!latest_offer(conn, talk->id, o, &e) || !notify_offer(ctx, *talk, *o, at, &e)) return from_error(e);
        return OpResult::success(talk->id, "{\"talk_id\":" + num(talk->id) + ",\"fee_minor\":" + num(t.fee_minor) + "}");
    }

    namespace
    {
        /** The talk an actor answers; `mine` tells whether it is the actor's turn. */
        OpResult load_own_talk(StudioContext& ctx, std::int64_t actor, std::int64_t talk_id, std::optional<Talk>& talk, std::optional<Offer>& offer, bool& mine)
        {
            std::string e;
            if (!load_talk(ctx.conn(), talk_id, talk, &e) || !latest_offer(ctx.conn(), talk_id, offer, &e)) return from_error(e);
            if (!talk.has_value()) return OpResult::error("not_found", "Offer not found.");
            if (talk->seller_id != actor && talk->buyer_id != actor) return OpResult::error("not_owner", "This offer is for another company.");
            if (talk->status != "open") return OpResult::error("invalid_stage", "These talks have ended.");
            mine = talk->side(talk->awaiting) == actor;
            return OpResult::success(talk_id);
        }
    }

    OpResult op_accept_rights(StudioContext& ctx, std::int64_t actor, std::int64_t talk_id)
    {
        std::string e;
        std::optional<Talk> talk;
        std::optional<Offer> o;
        bool mine = false;
        const OpResult r = load_own_talk(ctx, actor, talk_id, talk, o, mine);
        if (!r.ok) return r;
        if (!mine || !o.has_value()) return OpResult::error("invalid_stage", "The other side has not made its offer yet.");
        std::string refused;
        std::int64_t grant_id = 0;
        if (!sign_rights(ctx, *talk, *o, refused, grant_id, &e)) return from_error(e);
        if (!refused.empty()) return OpResult::error("invalid_command", refused);
        if (!notify_signed(ctx, *talk, *o, grant_id, actor == ctx.state().player_company_id, &e)) return from_error(e);
        return OpResult::success(grant_id, "{\"grant_id\":" + num(grant_id) + ",\"fee_minor\":" + num(o->terms.fee_minor) + "}");
    }

    OpResult op_decline_rights(StudioContext& ctx, std::int64_t actor, std::int64_t talk_id)
    {
        std::string e;
        std::optional<Talk> talk;
        std::optional<Offer> o;
        bool mine = false;
        const OpResult r = load_own_talk(ctx, actor, talk_id, talk, o, mine);
        if (!r.ok) return r;
        if (!o.has_value()) return OpResult::error("invalid_stage", "There is no offer to decline yet.");
        if (!close_talk(ctx.conn(), talk->id, mine ? "declined" : "withdrawn", mine ? "The offer was declined." : "The offer was withdrawn.", ctx.now(), &e)) return from_error(e);
        return OpResult::success(talk->id);
    }

    OpResult op_start_remake(StudioContext& ctx, std::int64_t actor, std::int64_t grant_id, const std::string& title, const std::string& budget_tier,
                             const std::string& logline)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        std::optional<Grant> g;
        if (!load_grant(conn, grant_id, g, &e)) return from_error(e);
        if (!g.has_value() || g->kind != RightsKind::Remake) return OpResult::error("not_found", "Remake rights not found.");
        if (g->buyer_id != actor) return OpResult::error("not_owner", "Another studio holds these remake rights.");
        if (g->state == "used") return OpResult::error("invalid_stage", "The remake was already greenlit under these rights.");
        if (g->state != "active" || ctx.now() >= g->ends_at) return OpResult::error("invalid_stage", "These remake rights have ended.");
        {
            Sql q(conn, "SELECT p.working_title FROM remake_project r JOIN project p ON p.id=r.project_id WHERE r.grant_id=? AND p.stage<>'cancelled' LIMIT 1;");
            q.i(grant_id);
            if (q.next()) return OpResult::error("invalid_stage", "\"" + q.col_t(0) + "\" is already being developed under these rights.");
            if (!q.ok()) return from_error(q.error());
        }
        std::string genre, language;
        {
            Sql q(conn, "SELECT mv.genre_code,l.name FROM movie mv JOIN language l ON l.code=? WHERE mv.id=?;");
            q.t(g->language).i(g->movie_id);
            if (q.next())
            {
                genre = q.col_t(0);
                language = q.col_t(1);
            }
            if (!q.ok()) return from_error(q.error());
        }
        OpResult r = studio_detail::create_project(ctx, actor, title, genre, budget_tier,
                                                   logline.empty() ? with_article(language, true) + " retelling of \"" + g->title + "\"." : logline, "remake");
        if (!r.ok) return r;
        Sql ins(conn, "INSERT INTO remake_project(project_id,grant_id,source_movie_id,created_at) VALUES(?,?,?,?);");
        ins.i(r.entity_id).i(grant_id).i(g->movie_id).i(ctx.now());
        if (!ins.exec(&e)) return from_error(e);
        return r;
    }

    bool idle_remake_grant(SqliteConnection& conn, std::int64_t company_id, std::int64_t now, std::int64_t& out, std::string* e)
    {
        out = 0;
        Sql q(conn,
            "SELECT g.id FROM ancillary_grant g WHERE g.kind='remake' AND g.grantee_id=? AND g.state='active' AND g.ends_at>? "
            "AND NOT EXISTS(SELECT 1 FROM remake_project r JOIN project p ON p.id=r.project_id WHERE r.grant_id=g.id AND p.stage<>'cancelled') ORDER BY g.ends_at,g.id LIMIT 1;");
        q.i(company_id).i(now + 60 * kDay);
        if (q.next()) out = q.col_i(0);
        return q.ok() ? true : q.fail_into(e);
    }

    bool npc_trade_rights(StudioContext& ctx, std::int64_t company_id, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.now();
        std::int64_t open = 0;
        {
            Sql q(conn, "SELECT EXISTS(SELECT 1 FROM ancillary_buyer b JOIN company c ON c.id=b.company_id WHERE c.status='active');");
            if (!q.one(open, e)) return false;
        }
        if (open == 0) return true; // a world without rights buyers has no such trade at all
        const std::int64_t roll = uniform_i64(ctx.rng(), 0, 99);
        if (roll >= kNpcRemakePct + kNpcOfferPct) return true;
        std::map<std::int64_t, MarketFacts> markets;
        std::optional<Buyer> self;
        if (!load_markets(conn, markets, e) || !load_buyer(conn, company_id, self, e)) return false;
        if (!self.has_value()) return true;

        if (roll < kNpcRemakePct)
        {
            // A foreign film that audiences loved, in a genre the studio likes, that nobody is remaking in its language.
            std::int64_t idle = 0, left = 0;
            if (!idle_remake_grant(conn, company_id, now, idle, e) || !budget_left(conn, *self, markets, now, left, e)) return false;
            if (idle > 0 || left < 2 * least(markets)) return true;
            std::vector<std::int64_t> films;
            {
                Sql q(conn,
                    "SELECT pub.movie_id FROM public_release pub JOIN movie mv ON mv.id=pub.movie_id JOIN project p ON p.id=mv.project_id JOIN company co ON co.id=p.lead_company_id "
                    "WHERE mv.language_code<>? AND mv.genre_code IN(?,?) AND co.status='active' AND p.lead_company_id<>? AND pub.audience_score>=? "
                    "AND pub.released_at BETWEEN ? AND ? ORDER BY pub.admissions DESC,pub.movie_id LIMIT 8;");
                q.t(self->language).t(self->genre1).t(self->genre2).i(company_id).i(kRemakeMinAudience / 100).i(now - kHistoryYears * 365 * kDay).i(now - 90 * kDay);
                while (q.next()) films.push_back(q.col_i(0));
                if (!q.ok()) return q.fail_into(e);
            }
            for (std::int64_t movie : films)
            {
                bool free = false;
                if (!may_ask(conn, RightsKind::Remake, movie, *self, now, free, e)) return false;
                if (!free) continue;
                std::optional<Film> f;
                if (!load_film(conn, movie, now, f, e)) return false;
                RightsTerms t;
                t.months = term_limits(RightsKind::Remake).months_default;
                complete_terms(RightsKind::Remake, *self, markets, now, t);
                RightsAppraisal a;
                if (!appraise(conn, RightsKind::Remake, *f, *self, markets, t, a, e)) return false;
                if (a.fair_tickets > left) continue;
                Talk talk;
                return open_talk(ctx, RightsKind::Remake, movie, f->owner_id, company_id, "buyer", talk, e) && schedule_turn(ctx, talk.id, 0, 1, 12, e);
            }
            return true;
        }

        // One of the studio's newest films, one right, the buyer that should value it most.
        std::vector<std::int64_t> films;
        {
            Sql q(conn,
                "SELECT mv.id FROM movie mv JOIN project p ON p.id=mv.project_id WHERE p.lead_company_id=? AND p.origin='career' AND p.stage<>'cancelled' ORDER BY mv.id DESC LIMIT 3;");
            q.i(company_id);
            while (q.next()) films.push_back(q.col_i(0));
            if (!q.ok()) return q.fail_into(e);
        }
        if (films.empty()) return true;
        const std::int64_t movie = films[uniform_index(ctx.rng(), films.size())];
        constexpr RightsKind kOffered[] = {RightsKind::Satellite, RightsKind::Music, RightsKind::Merchandise};
        const RightsKind kind = kOffered[uniform_index(ctx.rng(), 3U)];
        std::optional<Film> f;
        if (!load_film(conn, movie, now, f, e)) return false;
        if (!f.has_value() || (kind == RightsKind::Satellite && !f->first_public.has_value())) return true;
        std::vector<std::int64_t> buyers;
        {
            Sql q(conn, "SELECT b.company_id FROM ancillary_buyer b JOIN company c ON c.id=b.company_id WHERE b.kind=? AND c.status='active' ORDER BY b.company_id;");
            q.t(rights_kind_code(kind));
            while (q.next()) buyers.push_back(q.col_i(0));
            if (!q.ok()) return q.fail_into(e);
        }
        std::int64_t best = 0, best_buyer = 0;
        RightsTerms best_terms;
        for (std::int64_t id : buyers)
        {
            std::optional<Buyer> b;
            bool free = false;
            if (!load_buyer(conn, id, b, e)) return false;
            if (!b.has_value()) continue;
            if (!may_ask(conn, kind, movie, *b, now, free, e)) return false;
            if (!free) continue;
            RightsTerms t;
            t.months = term_limits(kind).months_default;
            t.royalty_bp = term_limits(kind).royalty_default;
            t.starts_at = std::max(cal::start_of_day(now) + 45 * kDay, earliest_start(kind, *f, *b, now));
            complete_terms(kind, *b, markets, now, t);
            if (kind == RightsKind::Merchandise)
            {
                for (const auto& m : markets) t.markets.push_back(m.first);
            }
            RightsAppraisal a;
            if (!appraise(conn, kind, *f, *b, markets, t, a, e)) return false;
            if (a.fair_tickets >= 2 * least(markets) && a.fair_minor > best)
            {
                best = a.fair_minor;
                best_buyer = id;
                best_terms = t;
            }
        }
        if (best_buyer == 0) return true;
        studio_detail::CompanyInfo owner;
        if (!studio_detail::load_company(conn, company_id, owner, e)) return false;
        best_terms.fee_minor = std::max<std::int64_t>(2, round_price(best * uniform_i64(ctx.rng(), 105, 130) / 100, unit_of(conn, owner.currency)));
        Talk plan;
        plan.kind = kind;
        plan.movie_id = movie;
        plan.buyer_id = best_buyer;
        const OpResult r = apply_studio_action(ctx, company_id, StudioAction::OfferRights, offer_args(plan, best_terms));
        return r.ok || r.code != "failed" ? true : fail(e, r.message);
    }

    // =====================================================================
    // Remakes inside the studio's own rules
    // =====================================================================

    bool remake_blocks_greenlight(SqliteConnection& conn, std::int64_t project_id, std::int64_t now, std::string& reason, std::string* e)
    {
        reason.clear();
        std::int64_t grant_id = 0, source = 0;
        if (!load_remake(conn, project_id, grant_id, source, e)) return false;
        if (grant_id == 0) return true;
        std::optional<Grant> g;
        if (!load_grant(conn, grant_id, g, e)) return false;
        if (!g.has_value() || g->state != "active" || now >= g->ends_at)
        {
            reason = "The remake rights to \"" + (g.has_value() ? g->title : std::string("the original")) + "\" ended" + (g.has_value() ? " on " + date_text(g->ends_at) : std::string()) +
                     ". Buy them again before making this film.";
        }
        return true;
    }

    bool remake_greenlit(StudioContext& ctx, std::int64_t project_id, std::string* e)
    {
        std::int64_t grant_id = 0, source = 0;
        if (!load_remake(ctx.conn(), project_id, grant_id, source, e)) return false;
        if (grant_id == 0) return true;
        std::optional<Grant> g;
        if (!set_state(ctx.conn(), grant_id, "used", e) || !load_grant(ctx.conn(), grant_id, g, e)) return false;
        if (!g.has_value() || g->seller_id != ctx.state().player_company_id) return true;
        // A mail of its own event: several studios may greenlight remakes in the same monthly review.
        return ctx.schedule(cal::start_of_day(ctx.now()) + kDay + 10 * 60, kPriorityRightsEnd, kEventRemakeNews, grant_id, "{}", e);
    }

    bool remake_first_draft(SqliteConnection& conn, std::int64_t project_id, std::int64_t& quality, std::string* e)
    {
        std::int64_t grant_id = 0, source = 0;
        if (!load_remake(conn, project_id, grant_id, source, e)) return false;
        if (grant_id == 0) return true;
        std::int64_t story = 0;
        {
            Sql q(conn,
                "SELECT COALESCE((SELECT c.score FROM quality_component c WHERE c.assessment_id=a.id AND c.component='screenplay'),a.overall_score) FROM quality_assessment a "
                "WHERE a.movie_id=? ORDER BY a.assessed_at DESC,a.id DESC LIMIT 1;");
            q.i(source);
            if (q.next()) story = q.col_i(0);
            if (!q.ok()) return q.fail_into(e);
        }
        if (story > 0) quality = clampv((quality * (100 - kRemakeStoryPct) + story * kRemakeStoryPct) / 100, 0, 10'000);
        return true;
    }

    bool remake_familiarity(SqliteConnection& conn, std::int64_t project_id, std::int64_t market_id, std::int64_t now, std::int64_t& awareness,
                            std::int64_t& anticipation, std::string* e)
    {
        awareness = anticipation = 0;
        std::int64_t grant_id = 0, source = 0;
        if (!load_remake(conn, project_id, grant_id, source, e)) return false;
        if (grant_id == 0) return true;
        std::optional<Film> film;
        std::map<std::int64_t, MarketFacts> markets;
        if (!load_film(conn, source, now, film, e) || !load_markets(conn, markets, e)) return false;
        if (!film.has_value()) return true;
        awareness = known_in(*film, markets, market_id) * kRemakeKnownPct / 100;
        anticipation = std::max<std::int64_t>(0, film->audience - 5'000) / 4;
        return true;
    }

    // =====================================================================
    // Events
    // =====================================================================

    bool handle_rights_turn(EventContext& ectx, std::string* e)
    {
        StudioContext ctx = StudioContext::for_event(ectx);
        std::optional<Talk> talk;
        std::optional<Offer> o;
        if (!load_talk(ctx.conn(), ectx.event().subject_id.value_or(0), talk, e)) return false;
        if (!talk.has_value() || talk->status != "open") return true;
        if (!latest_offer(ctx.conn(), talk->id, o, e)) return false;
        if (payload_revision(ectx.event().payload_json) != (o.has_value() ? o->revision : 0)) return true; // answered in the meantime
        if (talk->side(talk->awaiting) == ctx.state().player_company_id) return true;
        Table at;
        if (!load_table(ctx.conn(), talk->movie_id, talk->buyer_id, ctx.now(), at, e)) return false;
        if (!at.film.has_value() || !at.buyer.has_value()) return close_talk(ctx.conn(), talk->id, "withdrawn", "", ctx.now(), e);
        return talk->awaiting == "buyer" ? buyer_turn(ctx, *talk, o, at, e) : seller_turn(ctx, *talk, o, at, e);
    }

    bool handle_rights_lapse(EventContext& ectx, std::string* e)
    {
        StudioContext ctx = StudioContext::for_event(ectx);
        std::optional<Talk> talk;
        std::optional<Offer> o;
        if (!load_talk(ctx.conn(), ectx.event().subject_id.value_or(0), talk, e)) return false;
        if (!talk.has_value() || talk->status != "open") return true;
        if (!latest_offer(ctx.conn(), talk->id, o, e)) return false;
        if (!o.has_value() || payload_revision(ectx.event().payload_json) != o->revision) return true;
        if (!close_talk(ctx.conn(), talk->id, "expired", "The offer was not answered in time.", ctx.now(), e)) return false;
        Table at;
        if (!load_table(ctx.conn(), talk->movie_id, talk->buyer_id, ctx.now(), at, e)) return false;
        const std::string from = o->from_side == "buyer" ? at.buyer->name : at.seller.name;
        return ctx.notify_player(talk->side(talk->awaiting), "rights.lapsed", std::string("Offer lapsed: the ") + rights_kind_name(talk->kind) + " of " + at.film->title,
                                 from + "'s offer was not answered in time.", payload(talk->kind, talk->movie_id, talk->id, 0), e);
    }

    bool handle_rights_payment(EventContext& ectx, std::string* e)
    {
        Payment p;
        {
            Sql q(ectx.conn(), "SELECT id,grant_id,amount_minor,buyer_minor,source_key FROM ancillary_payment WHERE id=? AND state='scheduled';");
            q.i(ectx.event().subject_id.value_or(0));
            if (!q.next()) return q.ok() ? true : q.fail_into(e);
            p = Payment{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3), q.col_t(4)};
        }
        return settle_fee(ectx.conn(), p, ectx.event().due_minute, e);
    }

    bool handle_rights_start(EventContext& ectx, std::string* e)
    {
        StudioContext ctx = StudioContext::for_event(ectx);
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.now();
        std::optional<Grant> g;
        if (!load_grant(conn, ectx.event().subject_id.value_or(0), g, e)) return false;
        if (!g.has_value() || g->state != "signed") return true;
        Table at;
        if (!load_table(conn, g->movie_id, g->buyer_id, now, at, e)) return false;
        if (!at.film.has_value() || !at.buyer.has_value()) return true;
        std::int64_t quality = 0, appeal = 0;
        if (!film_quality(conn, *at.film, quality, e)) return false;
        if (g->kind == RightsKind::Satellite)
        {
            std::int64_t star = 0, genre = 0;
            if (!film_star_power(conn, g->movie_id, at.buyer->market_id, star, e) || !film_genre_fit(conn, at.buyer->market_id, at.film->genre, genre, e)) return false;
            appeal = appeal_from((at.film->audience + quality) / 2, star, genre);
        }
        else
        {
            std::int64_t craft = hidden_craft(ctx.state().seed, g->kind, g->movie_id);
            if (g->kind == RightsKind::Music)
            {
                // Since ADR 0024 it is the music somebody wrote.
                Sql q(conn, "SELECT c.score FROM quality_component c JOIN quality_assessment a ON a.id=c.assessment_id WHERE a.movie_id=? AND c.component='music' ORDER BY a.id DESC LIMIT 1;");
                q.i(g->movie_id);
                if (q.next()) craft = q.col_i(0);
                if (!q.ok()) return q.fail_into(e);
            }
            appeal = clampv(sales_appeal(quality, craft), 0, 10'000);
        }
        if (!set_state(conn, g->id, "active", e)) return false;
        Sql ins(conn, "INSERT INTO ancillary_performance(grant_id,appeal,reported_until) VALUES(?,?,?);");
        ins.i(g->id).i(appeal).i(g->starts_at);
        if (!ins.exec(e)) return false;

        if (g->kind == RightsKind::Satellite)
        {
            return ctx.schedule(cal::start_of_day(now) + kAiringHour * 60, kPriorityTvAiring, kEventTvAiring, g->id, "{}", e);
        }
        std::string body;
        if (g->kind == RightsKind::Music)
        {
            body = "The soundtrack of " + g->title + " is out on " + g->buyer_name + ". Royalty statements arrive on the 1st of every month.";
            if (!at.film->seen)
            {
                // Songs heard before the opening are publicity: more for a musical, and more when they are good.
                // What was released as a song before is known already.
                std::int64_t unheard = 10'000;
                if (!songs_unheard_bp(conn, g->project_id, unheard, e)) return false;
                const std::int64_t gain = scaled(150 + scaled(appeal, music_genre_bp(at.film->genre), 10'000) * 8 / 100, unheard, 10'000);
                for (const auto& [m, facts] : at.markets)
                {
                    std::int64_t aw = 0, an = 0;
                    {
                        Sql q(conn, "SELECT awareness,anticipation FROM audience_snapshot WHERE project_id=? AND market_id=? ORDER BY id DESC LIMIT 1;");
                        q.i(g->project_id).i(m);
                        if (q.next())
                        {
                            aw = q.col_i(0);
                            an = q.col_i(1);
                        }
                        else if (q.ok()) an = 1'000;
                        if (!q.ok()) return q.fail_into(e);
                    }
                    const std::int64_t here = facts.language == at.film->language ? gain : scaled(gain, kForeignSongsBp, 10'000);
                    Sql s(conn,
                        "INSERT INTO audience_snapshot(project_id,market_id,at_minute,awareness,anticipation,campaign_id,source) VALUES(?,?,?,?,?,NULL,'soundtrack');");
                    s.i(g->project_id).i(m).i(now).i(clampv(aw + here, 0, 10'000)).i(clampv(an + here / 3, 0, 10'000));
                    if (!s.exec(e)) return false;
                }
                body += " People are humming the songs before the film opens, so more of them know about it.";
            }
        }
        else body = g->buyer_name + " puts products of " + g->title + " on sale. Royalty statements arrive on the 1st of every month.";
        return ctx.notify_player(g->seller_id, "rights.started", g->kind == RightsKind::Music ? "Soundtrack released: " + g->title : "Merchandise on sale: " + g->title, body,
                                 payload(g->kind, g->movie_id, 0, g->id), e);
    }

    bool handle_tv_airing(EventContext& ectx, std::string* e)
    {
        StudioContext ctx = StudioContext::for_event(ectx);
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.now();
        std::optional<Grant> g;
        std::optional<Performance> p;
        if (!load_grant(conn, ectx.event().subject_id.value_or(0), g, e)) return false;
        if (!g.has_value() || g->state != "active" || now >= g->ends_at) return true;
        if (!load_performance(conn, g->id, p, e)) return false;
        if (!p.has_value()) return fail(e, "A television licence without its totals.");
        Table at;
        std::int64_t before = 0, viewers = 0, reach = 0;
        if (!load_table(conn, g->movie_id, g->buyer_id, now, at, e)) return false;
        {
            Sql q(conn, "SELECT count(*) FROM tv_airing WHERE grant_id=?;");
            q.i(g->id);
            if (!q.one(before, e)) return false;
        }
        if (!first_airing(conn, *at.film, *at.buyer, at.markets, g->starts_at, p->appeal, viewers, reach, e)) return false;
        viewers = scaled(viewers, repeat_bp(before), 10'000) * uniform_i64(ctx.rng(), 85, 115) / 100;
        const std::int64_t rating = clampv(scaled(viewers, 10'000, std::max<std::int64_t>(1, reach)), 0, 10'000);
        Sql ins(conn, "INSERT INTO tv_airing(grant_id,ordinal,aired_at,viewers,rating_bp) VALUES(?,?,?,?,?);");
        ins.i(g->id).i(before + 1).i(now).i(viewers).i(rating);
        if (!ins.exec(e)) return false;
        Sql u(conn, "UPDATE ancillary_performance SET units=units+?,reported_until=? WHERE grant_id=?;");
        u.i(viewers).i(now).i(g->id);
        if (!u.exec(e)) return false;
        const std::int64_t next = cal::start_of_day(now) + (kAiringGapDays + uniform_i64(ctx.rng(), -10, 10)) * kDay + kAiringHour * 60;
        if (before + 1 < kMaxAirings && next < g->ends_at && !ctx.schedule(next, kPriorityTvAiring, kEventTvAiring, g->id, "{}", e)) return false;
        if (before > 0) return true;
        return ctx.notify_player(g->seller_id, "rights.started", g->title + " is on television",
                                 grouped(viewers) + " people watched " + g->title + " on " + g->buyer_name + " tonight, " + pct_text(rating / 10 * 10) + " of those it reaches.",
                                 payload(g->kind, g->movie_id, 0, g->id), e);
    }

    bool handle_rights_end(EventContext& ectx, std::string* e)
    {
        StudioContext ctx = StudioContext::for_event(ectx);
        SqliteConnection& conn = ctx.conn();
        const std::int64_t player = ctx.state().player_company_id;
        std::optional<Grant> g;
        if (!load_grant(conn, ectx.event().subject_id.value_or(0), g, e)) return false;
        if (!g.has_value() || g->state != "active") return true;
        if (g->kind == RightsKind::Remake)
        {
            if (!set_state(conn, g->id, "ended", e)) return false;
            const bool bought = g->buyer_id == player;
            return ctx.notify_player(bought ? g->buyer_id : g->seller_id, "rights.ended", "Remake rights ended: " + g->title,
                                     bought ? "You did not greenlight a remake in time, so the rights went back to " + g->seller_name + "." :
                                              g->buyer_name + " did not make its remake in time. You can sell these rights again.",
                                     payload(g->kind, g->movie_id, 0, g->id), e);
        }
        if (pays_royalty(g->kind))
        {
            std::map<std::int64_t, MarketFacts> markets;
            std::map<std::int64_t, std::int64_t> receipts;
            std::vector<RoyaltyDue> due;
            if (!load_markets(conn, markets, e) || !write_statement(ctx, *g, markets, g->ends_at, receipts, due, e)) return false;
            for (const auto& [buyer, sales] : receipts)
            {
                if (!book_income(ctx, buyer, g->buyer_currency, sales, sales * kSalesKeptPct / 100, "rights-sales:" + num(g->id), "Sales", e)) return false;
            }
            for (const RoyaltyDue& d : due)
            {
                if (!pay_royalty(ctx, d, e)) return false;
            }
        }
        if (!set_state(conn, g->id, "ended", e)) return false;
        if (g->seller_id != player) return true;
        std::optional<Performance> p;
        if (!load_performance(conn, g->id, p, e)) return false;
        const std::string done = g->kind == RightsKind::Satellite ? grouped(p->units) + " viewers watched it there in all." :
                                 grouped(p->units) + (g->kind == RightsKind::Music ? " albums" : " products") + " were sold in all, and you earned " +
                                     money(conn, g->fee + p->paid, g->currency) + ".";
        return ctx.notify_player(player, "rights.ended", std::string("The ") + rights_kind_name(g->kind) + " of " + g->title + " are yours again",
                                 "The deal with " + g->buyer_name + " ended today. " + done + " You can sell the rights again.", payload(g->kind, g->movie_id, 0, g->id), e);
    }

    bool handle_remake_news(EventContext& ectx, std::string* e)
    {
        StudioContext ctx = StudioContext::for_event(ectx);
        std::optional<Grant> g;
        if (!load_grant(ctx.conn(), ectx.event().subject_id.value_or(0), g, e)) return false;
        if (!g.has_value()) return true;
        std::string title;
        {
            Sql q(ctx.conn(), "SELECT p.working_title FROM remake_project r JOIN project p ON p.id=r.project_id WHERE r.grant_id=? ORDER BY r.project_id DESC LIMIT 1;");
            q.i(g->id);
            if (q.next()) title = q.col_t(0);
            if (!q.ok()) return q.fail_into(e);
        }
        return ctx.notify_player(g->seller_id, "rights.remake", g->buyer_name + " remakes " + g->title,
                                 g->buyer_name + " gave the green light to \"" + title + "\", its remake of your film. You keep the original and everything it earns.",
                                 payload(g->kind, g->movie_id, 0, g->id), e);
    }

    bool handle_rights_month(EventContext& ectx, std::string* e)
    {
        StudioContext ctx = StudioContext::for_event(ectx);
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.now();
        std::map<std::int64_t, MarketFacts> markets;
        std::vector<std::int64_t> grants, buyers;
        if (!load_markets(conn, markets, e) || !load_buyers(conn, buyers, e)) return false;
        {
            Sql q(conn, "SELECT id FROM ancillary_grant WHERE state='active' AND kind IN('music','merchandise') AND ends_at>? ORDER BY id;");
            q.i(now);
            while (q.next()) grants.push_back(q.col_i(0));
            if (!q.ok()) return q.fail_into(e);
        }
        std::map<std::int64_t, std::int64_t> receipts;
        std::vector<RoyaltyDue> due;
        for (std::int64_t id : grants)
        {
            std::optional<Grant> g;
            if (!load_grant(conn, id, g, e) || !write_statement(ctx, *g, markets, now, receipts, due, e)) return false;
        }
        std::vector<std::int64_t> shelf;
        FilmCache cache;
        if (!film_shelf(conn, now, shelf, e)) return false;
        std::vector<Buyer> open;
        for (std::int64_t id : buyers)
        {
            std::optional<Buyer> b;
            std::int64_t income = 0, available = 0;
            if (!load_buyer(conn, id, b, e)) return false;
            if (!tickets_worth(conn, id, monthly_income_tickets(*b, markets), income, e) || !pc::available_cash(conn, id, b->currency, available, e)) return false;
            // Two years of rights budget in the bank is enough; the rest of the income runs the company.
            const std::int64_t budget = income * kRightsBudgetPct / 100;
            const std::int64_t sales = receipts.count(id) != 0U ? receipts.at(id) : 0;
            if (!book_income(ctx, id, b->currency, income + sales, clampv(budget * 24 - available, 0, budget) + sales * kSalesKeptPct / 100, "rights-income", "Company sales", e)) return false;
            open.push_back(*b);
        }
        std::int64_t earned = 0;
        std::vector<std::string> lines, recouped;
        std::string currency;
        std::int64_t movie = 0, grant = 0;
        RightsKind kind = RightsKind::Music;
        for (const RoyaltyDue& d : due)
        {
            if (!pay_royalty(ctx, d, e)) return false;
            if (d.grant.seller_id != ctx.state().player_company_id) continue;
            earned += d.amount;
            currency = d.grant.currency;
            movie = d.grant.movie_id;
            grant = d.grant.id;
            kind = d.grant.kind;
            lines.push_back(d.grant.title + " (" + d.grant.buyer_name + ") " + money(conn, d.amount, d.grant.currency));
            if (d.first) recouped.push_back(d.grant.title);
        }
        if (!lines.empty())
        {
            std::string body = "Paid today: " + joined(lines) + ".";
            if (!recouped.empty()) body += " " + joined(recouped) + (recouped.size() > 1U ? " have" : " has") + " earned back the advance, so every sale now pays a royalty.";
            if (!ctx.notify_player(ctx.state().player_company_id, "rights.royalty", "Royalties of " + money(conn, earned, currency), body, payload(kind, movie, 0, grant), e)) return false;
        }
        for (const Buyer& b : open)
        {
            if (!look_for_rights(ctx, b, markets, shelf, cache, e)) return false;
        }
        return ctx.schedule(cal::start_of_next_month(now), kPriorityRightsMonth, kEventRightsMonth, std::nullopt, "{}", e);
    }

    void register_ancillary_handlers(CareerCalendar& calendar)
    {
        calendar.register_handler(kEventRightsTurn, &handle_rights_turn);
        calendar.register_handler(kEventRightsLapse, &handle_rights_lapse);
        calendar.register_handler(kEventRightsStart, &handle_rights_start);
        calendar.register_handler(kEventRightsEnd, &handle_rights_end);
        calendar.register_handler(kEventRightsPayment, &handle_rights_payment);
        calendar.register_handler(kEventTvAiring, &handle_tv_airing);
        calendar.register_handler(kEventRemakeNews, &handle_remake_news);
        calendar.register_handler(kEventRightsMonth, &handle_rights_month);
    }

    // =====================================================================
    // Upgrade and new-career setup
    // =====================================================================

    bool ensure_ancillary_rights(SqliteConnection& conn, std::string* error_message)
    {
        if (!conn.execute("BEGIN IMMEDIATE;")) return fail(error_message, conn.last_error());
        auto abort = [&](const std::string& why)
        {
            conn.execute("ROLLBACK;");
            return fail(error_message, "Film rights upgrade failed: " + why);
        };
        std::string e;
        {
            std::string config = "{\"terms\":{";
            for (RightsKind k : kAllRights)
            {
                const TermLimits& l = term_limits(k);
                config += std::string(k == RightsKind::Satellite ? "" : ",") + "\"" + rights_kind_code(k) + "\":{\"months\":[" + num(l.months_lo) + "," + num(l.months_hi) + "],\"royalty_bp\":[" +
                          num(l.royalty_lo) + "," + num(l.royalty_hi) + "]}";
            }
            config += "},\"exclusive\":\"always\",\"buyers\":{\"networks_per_market\":" + num(kNetworksPerMarket) + ",\"labels\":" + num(kRecordLabels) + ",\"goods\":" + num(kGoodsCompanies) +
                      ",\"income_ppm\":[" + num(kNetworkIncomePpm) + "," + num(kCompanyIncomePpm) + "],\"budget_pct\":" + num(kRightsBudgetPct) + "},\"tv\":{\"window_days\":" + num(kTvWindowDays) +
                      ",\"gap_days\":" + num(kAiringGapDays) + ",\"max_airings\":" + num(kMaxAirings) + ",\"repeat_bp\":" + num(kRepeatAudienceBp) + ",\"reach_bp\":" + num(kTvReachBp) +
                      ",\"after_streaming_bp\":" + num(kTvAfterStreamingBp) + ",\"view_value_ppm\":" + num(kTvViewValuePpm) + ",\"foreign_bp\":" + num(kTvForeignBp) + "},\"music\":{\"buyers_ppm\":" +
                      num(kAlbumBuyersPpm) + ",\"tickets_bp\":" + num(kAlbumTicketsBp) + ",\"margin_bp\":" + num(kMusicMarginBp) + ",\"foreign_bp\":" + num(kForeignSongsBp) +
                      "},\"goods\":{\"buyers_ppm\":" + num(kProductBuyersPpm) + ",\"tickets_bp\":" + num(kProductTicketsBp) + ",\"margin_bp\":" + num(kGoodsMarginBp) +
                      "},\"remake\":{\"base\":" + num(kRemakeBaseTickets) + ",\"admissions_bp\":" + num(kRemakeAdmissionsBp) + ",\"max\":" + num(kRemakeMaxTickets) + ",\"story_pct\":" +
                      num(kRemakeStoryPct) + ",\"known_pct\":" + num(kRemakeKnownPct) + "},\"unseen_bp\":" + num(kUnseenRightsBp) + ",\"fees\":\"fixed_at_signing\",\"inputs\":\"public_facts\"}";
            Sql ins(conn, "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
            ins.i(kRuleAncillary).t("ancillary_rights").t(kAncillaryVersion).t("provisional").t(core::hash::to_hex64(core::hash::fnv1a64(config))).t(config);
            if (!ins.exec(&e)) return abort(e);
        }
        pc::CareerState state;
        std::map<std::int64_t, MarketFacts> markets;
        if (!pc::read_career_state(conn, state, &e) || !load_markets(conn, markets, &e)) return abort(e);
        if (markets.empty()) return abort("the career has no markets");
        std::vector<std::int64_t> ids;
        for (const auto& m : markets) ids.push_back(m.first);

        std::int64_t have = 0;
        {
            Sql q(conn, "SELECT count(*) FROM ancillary_buyer;");
            if (!q.one(have, &e)) return abort(e);
        }
        if (have == 0)
        {
            std::set<std::string> used;
            {
                Sql q(conn, "SELECT name FROM company;");
                while (q.next()) used.insert(q.col_t(0));
                if (!q.ok()) return abort(q.error());
            }
            struct Plan
            {
                const char* kind;
                const char* role;
                CompanyKind name;
                std::int64_t home;
            };
            core::random::RandomEngine rng(core::hash::derive_seed32(state.seed, "t6.rights_buyers", 0U));
            std::vector<Plan> plans;
            for (std::int64_t m : ids)
            {
                for (std::int64_t i = 0; i < kNetworksPerMarket; ++i) plans.push_back(Plan{"satellite", "television", CompanyKind::Television, m});
            }
            for (std::int64_t i = 0; i < kRecordLabels; ++i) plans.push_back(Plan{"music", "music", CompanyKind::Music, ids[uniform_index(rng, ids.size())]});
            for (std::int64_t i = 0; i < kGoodsCompanies; ++i) plans.push_back(Plan{"merchandise", "merchandise", CompanyKind::Goods, ids[uniform_index(rng, ids.size())]});
            const std::int32_t start_year = cal::date_from_minute(state.start_minute).year;
            const auto& genres = genre_catalogue();
            for (const Plan& plan : plans)
            {
                const std::uint32_t style = name_style_of_market(conn, plan.home);
                std::string name = make_company_name(rng, plan.name, style);
                for (int i = 0; i < 64 && used.count(name) != 0U; ++i) name = make_company_name(rng, plan.name, style);
                if (used.count(name) != 0U) name += " " + markets.at(plan.home).name;
                used.insert(name);
                const std::int32_t founded = std::max(cal::kMinSupportedYear, start_year - static_cast<std::int32_t>(uniform_i64(rng, 5, 45)));
                Sql co(conn,
                    "INSERT INTO company(name,home_market_id,operating_currency,founded_at,status,is_player,reputation) SELECT ?,m.id,m.currency_code,?,'active',0,? FROM market m WHERE m.id=?;");
                co.t(name).i(cal::minute_from_date(cal::CivilDate{founded, 4U, 1U})).i(uniform_i64(rng, 3'500, 8'500)).i(plan.home);
                if (!co.exec(&e)) return abort(e);
                const std::int64_t id = pc::last_insert_id(conn);
                Sql role(conn, "INSERT INTO company_role(company_id,role) VALUES(?,?);");
                role.i(id).t(plan.role);
                if (!role.exec(&e)) return abort(e);
                const std::uint32_t first = uniform_index(rng, genres.size());
                const std::uint32_t second = (first + 1U + uniform_index(rng, genres.size() - 1U)) % static_cast<std::uint32_t>(genres.size());
                const bool network = std::string(plan.kind) == "satellite";
                Sql ins(conn, "INSERT INTO ancillary_buyer(company_id,kind,executive,genre1,genre2,market_id,strength_bp,rule_version_id) VALUES(?,?,?,?,?,?,?,?);");
                ins.i(id).t(plan.kind).t(make_person_name(rng, style)).t(genres[first].code).t(genres[second].code)
                    .opt(network ? std::optional<std::int64_t>(plan.home) : std::nullopt)
                    .i(network ? uniform_i64(rng, kNetworkReachLo, kNetworkReachHi) : uniform_i64(rng, kSellingPowerLo, kSellingPowerHi)).i(kRuleAncillary);
                if (!ins.exec(&e)) return abort(e);
                std::optional<Buyer> b;
                std::int64_t cash = 0;
                if (!load_buyer(conn, id, b, &e) || !tickets_worth(conn, id, monthly_income_tickets(*b, markets) * 12 * kRightsBudgetPct / 100, cash, &e)) return abort(e);
                pc::LedgerPosting opening;
                opening.company_id = id;
                opening.currency_code = b->currency;
                opening.source_key = "opening:" + num(id);
                opening.business_group = "opening_balance";
                opening.memo = "Opening capital";
                opening.at_minute = state.current_minute;
                opening.lines = {{pc::kAccountCash, cash, 0}, {pc::kAccountEquity, 0, cash}};
                if (!pc::post_entry(conn, opening, nullptr, &e)) return abort(e);
            }
        }

        bool pending = false;
        if (!event_pending(conn, kEventRightsMonth, pending, &e)) return abort(e);
        if (!pending)
        {
            if (!pc::schedule_event(conn, state, state.current_minute, cal::start_of_next_month(state.current_minute), kPriorityRightsMonth, kEventRightsMonth, std::nullopt, "{}",
                                    nullptr, &e) ||
                !pc::write_career_progress(conn, state, &e))
            {
                return abort(e);
            }
        }
        if (!conn.execute("COMMIT;")) return abort(conn.last_error());
        return true;
    }
}
