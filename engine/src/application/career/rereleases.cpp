#include "rereleases.h"

#include "ancillary_rights.h"
#include "dubbing.h"
#include "film_facts.h"
#include "streaming_rights.h"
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
        constexpr std::int64_t kYear = 365 * kDay;
        constexpr std::array<std::int64_t, 6> kAnniversaries = {10, 20, 25, 30, 40, 50};

        std::string run_key(std::int64_t run_id) { return "rerelease:" + num(run_id); }

        /** The first Friday on or after a day. */
        std::int64_t friday_from(std::int64_t minute)
        {
            std::int64_t day = cal::start_of_day(minute);
            while (cal::weekday_from_minute(day) != kWeekdayFriday) day += kDay;
            return day;
        }

        std::int64_t years_between(std::int64_t from, std::int64_t to)
        {
            if (to <= from) return 0;
            const std::int64_t months = 12;
            std::int64_t y = (to - from) / (366 * kDay);
            while (cal::add_months(from, static_cast<std::int32_t>((y + 1) * months)) <= to) ++y;
            return y;
        }

        std::string ordinal(std::int64_t n)
        {
            const std::int64_t t = n % 100;
            const char* end = t >= 11 && t <= 13 ? "th" : (n % 10 == 1 ? "st" : (n % 10 == 2 ? "nd" : (n % 10 == 3 ? "rd" : "th")));
            return num(n) + end;
        }

        // ------------------------------------------------------------ the film

        /** One earlier (or current) cinema run in one market. */
        struct Showing
        {
            std::int64_t market = 0;
            std::int64_t opened = 0;
            std::int64_t ended = 0;       // or the longest it can still run
            bool returning = false;
            std::string edition = "original";
        };

        struct Print
        {
            std::int64_t id = 0;          // 0: a film from before the career whose version has no record yet
            std::string edition = "original";
            std::int64_t runtime = 0;
            std::int64_t rating = 0;      // of the picture
            std::int64_t opinion = 0;     // what audiences make of a new cut (0: the film they know)
        };

        struct Moment
        {
            std::int64_t at = 0;
            std::int64_t strength = 0;
            std::string text;
        };

        struct Subject
        {
            Film film;
            std::int64_t runtime = 0;
            bool active_run = false;
            std::int64_t franchise = 0;
            std::vector<Showing> showings;
            std::vector<Print> prints;    // the theatrical one first
            std::vector<Moment> moments;  // when everybody shared a scene
            std::vector<Moment> awards;   // strength: interest at the ceremony
            std::optional<std::int64_t> premium_since;
            std::set<std::string> dubs;   // languages
        };

        bool load_subject(SqliteConnection& conn, std::int64_t movie_id, std::int64_t now, std::optional<Subject>& out, std::string* e)
        {
            out.reset();
            std::optional<Film> film;
            if (!load_film(conn, movie_id, now, film, e)) return false;
            if (!film.has_value()) return true;
            Subject s;
            s.film = std::move(*film);
            {
                Sql q(conn,
                    "SELECT mv.runtime_minutes,COALESCE((SELECT x.franchise_id FROM franchise_film x WHERE x.project_id=mv.project_id),0),"
                    "EXISTS(SELECT 1 FROM release_run r WHERE r.project_id=mv.project_id AND r.status IN('planned','booking','playing')) FROM movie mv WHERE mv.id=?;");
                q.i(movie_id);
                if (q.next())
                {
                    s.runtime = q.col_i(0);
                    s.franchise = q.col_i(1);
                    s.active_run = q.col_i(2) != 0;
                }
                if (!q.ok()) return q.fail_into(e);
            }
            {
                Sql q(conn,
                    "SELECT rm.market_id,r.release_at,COALESCE(rm.ended_at,r.ended_at,r.release_at+?),r.kind='re_release',v.edition FROM release_run r JOIN release_market rm ON rm.run_id=r.id "
                    "JOIN movie_version v ON v.id=r.version_id WHERE r.movie_id=? AND rm.status IN('playing','ended') AND r.release_at<=? "
                    "UNION ALL SELECT h.market_id,h.released_at,h.released_at+?,0,'original' FROM historical_release h WHERE h.movie_id=? ORDER BY 2,1;");
                q.i(kMaxRunWeeks * 7 * kDay).i(movie_id).i(now).i(kHistoryRunDays * kDay).i(movie_id);
                while (q.next()) s.showings.push_back(Showing{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3) != 0, q.col_t(4)});
                if (!q.ok()) return q.fail_into(e);
            }
            const std::int64_t born = s.film.first_public.value_or(s.film.created_at);
            {
                Sql q(conn, "SELECT id,edition,method,runtime_minutes,COALESCE(presentation,0),format,language_code,approved_at FROM movie_version WHERE movie_id=? AND state='approved' ORDER BY id;");
                q.i(movie_id);
                while (q.next())
                {
                    if (q.col_t(5) != "2d")
                    {
                        if (!s.premium_since.has_value() || q.col_i(7) < *s.premium_since) s.premium_since = q.col_i(7);
                        continue;
                    }
                    const std::string method = q.col_t(2);
                    if (method == "dub")
                    {
                        s.dubs.insert(q.col_t(6));
                        continue;
                    }
                    Print p;
                    p.id = q.col_i(0);
                    p.edition = q.col_t(1);
                    p.runtime = q.col_i(3);
                    p.rating = q.col_i(4);
                    if (method == "original") p.rating = print_rating_after(years_between(born, now));
                    if (method == "recut")
                    {
                        p.opinion = p.rating;
                        p.rating = kRestoredRating - kRestoredSpread; // made anew from the negative
                    }
                    s.prints.push_back(p);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            if (s.prints.empty()) s.prints.push_back(Print{0, "original", s.runtime, print_rating_after(years_between(born, now)), 0});
            {
                Sql q(conn, "SELECT at_minute,strength,cause FROM viral_moment WHERE movie_id=? AND at_minute>? ORDER BY at_minute DESC,id DESC;");
                q.i(movie_id).i(now - kViralDays * kDay);
                while (q.next()) s.moments.push_back(Moment{q.col_i(0), q.col_i(1), q.col_t(2)});
                if (!q.ok()) return q.fail_into(e);
            }
            {
                Sql q(conn,
                    "SELECT ar.finalized_at,c.code IN('best_film','grand_prize'),c.name,b.name FROM award_nomination an JOIN award_result ar ON ar.nomination_id=an.id "
                    "JOIN award_category c ON c.id=an.category_id JOIN award_event ev ON ev.id=c.award_event_id JOIN award_body b ON b.id=ev.body_id "
                    "WHERE an.movie_id=? AND ar.finalized_at>? ORDER BY 2 DESC,ar.finalized_at DESC,ar.category_id;");
                q.i(movie_id).i(now - kAwardDays * kDay);
                while (q.next()) s.awards.push_back(Moment{q.col_i(0), q.col_i(1) != 0 ? kInterestBestFilm : kInterestAward, q.col_t(2) + " at the " + q.col_t(3)});
                if (!q.ok()) return q.fail_into(e);
            }
            out = std::move(s);
            return true;
        }

        const Print* find_print(const Subject& s, std::int64_t version_id)
        {
            const Print* best = nullptr;
            for (const Print& p : s.prints)
            {
                if (version_id != 0 && p.id == version_id) return &p;
                // Unless told otherwise, cinemas get the film people know in its best print.
                if (version_id == 0 && (best == nullptr || p.edition == "restored")) best = p.edition == "directors_cut" ? best : &p;
            }
            return version_id == 0 ? best : nullptr;
        }

        // ------------------------------------------------------------ interest

        struct Interest
        {
            bool shown = false;
            std::int64_t total = 0;
            std::vector<InterestReason> reasons;
            std::string problem;
        };

        /** The one place that says how much a market wants to see a film again on a day. Public facts only. */
        bool interest_in(SqliteConnection& conn, const Subject& s, const Print& print, std::int64_t market, const std::string& market_name, std::int64_t at, bool marathon,
                         Interest& out, std::string* e)
        {
            out = Interest{};
            const Showing* first = nullptr;
            const Showing* last = nullptr;
            for (const Showing& x : s.showings)
            {
                if (x.market != market) continue;
                if (first == nullptr) first = &x;
                if (last == nullptr || x.ended >= last->ended) last = &x;
            }
            const std::int64_t warmth = std::max(kMinWarmthBp, liking_bp(s.film.audience));
            std::int64_t sum = 0;
            auto add = [&](const char* code, std::int64_t points, std::string detail)
            {
                if (points == 0) return;
                sum += points;
                out.reasons.push_back(InterestReason{code, points, std::move(detail)});
            };
            auto warm = [&](std::int64_t points) { return points * warmth / 10'000; };

            const std::int64_t born = s.film.first_public.value_or(s.film.created_at);
            if (first == nullptr)
            {
                add("new_here", std::max(kInterestNewHereMin, kInterestNewHere - years_between(born, at) * kInterestNewHereFade), "It has never been shown in the cinemas of " + in_sentence(market_name) + ".");
            }
            else
            {
                out.shown = true;
                add("classic", kInterestClassic, "Some people would see it any day.");
                const std::int64_t years = years_between(first->opened, at);
                if (years > 0)
                {
                    add("nostalgia", warm(std::min(years, kNostalgiaYears) * kInterestNostalgiaYear),
                        "It opened here " + (years == 1 ? std::string("a year") : num(years) + " years") + " ago, and " +
                            (warmth >= 7'000 ? "people remember it fondly." : (warmth > kMinWarmthBp ? "many remember it well." : "few remember it well.")));
                }
                for (std::int64_t mark : kAnniversaries)
                {
                    const std::int64_t date = cal::add_months(first->opened, static_cast<std::int32_t>(mark * 12));
                    if (std::abs(date - at) > kAnniversaryDays * kDay) continue;
                    add("anniversary", warm(mark == 25 || mark == 50 ? kInterestJubilee : kInterestAnniversary), "Its " + ordinal(mark) + " anniversary is on " + date_text(date) + ".");
                    break;
                }
            }
            if (s.franchise != 0)
            {
                Sql q(conn,
                    "SELECT mv.title,r.release_at FROM franchise_film x JOIN movie mv ON mv.project_id=x.project_id JOIN release_run r ON r.movie_id=mv.id AND r.kind='original' "
                    "JOIN release_market rm ON rm.run_id=r.id AND rm.market_id=? WHERE (x.franchise_id=? OR x.partner_id=?) AND mv.id<>? AND r.status<>'cancelled' "
                    "AND r.release_at BETWEEN ? AND ? ORDER BY abs(r.release_at-?),mv.id LIMIT 1;");
                q.i(market).i(s.franchise).i(s.franchise).i(s.film.movie_id).i(at - kSequelAfterDays * kDay).i(at + kSequelBeforeDays * kDay).i(at);
                if (q.next())
                {
                    add("sequel", warm(kInterestSequel), "\"" + q.col_t(0) + "\" from the same series " + (q.col_i(1) > at ? "opens" : "opened") + " on " + date_text(q.col_i(1)) + ".");
                }
                if (!q.ok()) return q.fail_into(e);
            }
            for (const Moment& a : s.awards)
            {
                if (a.at > at || at - a.at > kAwardDays * kDay) continue;
                add("award", warm(a.strength), "It won " + a.text + " on " + date_text(a.at) + ".");
                break;
            }
            for (const Moment& m : s.moments)
            {
                const std::int64_t days = (at - m.at) / kDay;
                if (days < 0 || days >= kViralDays) continue;
                add("viral", m.strength * (kViralDays - days) / kViralDays, m.text + " Such talk fades within " + num(kViralDays / 30) + " months.");
                break;
            }
            const bool had_edition = std::any_of(s.showings.begin(), s.showings.end(), [&](const Showing& x) { return x.market == market && x.edition == print.edition; });
            if (!had_edition && print.edition == "restored") add("restored", warm(kInterestRestored), "The restored print has not been shown here yet.");
            if (!had_edition && print.edition == "directors_cut") add("directors_cut", warm(kInterestDirectorsCut), "Nobody here has seen the director's cut.");
            if (print.edition != "directors_cut" && s.premium_since.has_value() && last != nullptr && *s.premium_since >= last->ended)
            {
                add("premium", warm(kInterestPremium), "It comes to premium screens for the first time.");
            }
            if (marathon) add("marathon", warm(kInterestMarathon), "The films of the series are shown together.");

            std::int64_t again = 0, times = 0;
            for (const Showing& x : s.showings)
            {
                if (x.market != market || !x.returning) continue;
                const std::int64_t days = (at - x.opened) / kDay;
                if (days < 0 || days >= kSeenAgainDays) continue;
                again += kSeenAgainLoss * (kSeenAgainDays - days) / kSeenAgainDays;
                ++times;
            }
            if (again > 0) add("seen_again", -again, "It already returned " + (times == 1 ? std::string("once") : num(times) + " times") + " here in the last five years.");
            if (last != nullptr && at < last->ended + kRestedDays * kDay)
            {
                const std::int64_t rest = std::max<std::int64_t>(0, (at - last->ended) / kDay);
                if (rest < kRestDays)
                {
                    out.problem = "It only left cinemas in " + in_sentence(market_name) + " on " + date_text(last->ended) + ". It can return there from " + date_text(last->ended + kRestDays * kDay) + ".";
                }
                const std::int64_t missing = kRestedDays - std::max(rest, kRestDays);
                add("too_soon", -std::max<std::int64_t>(0, sum) / 2 * missing / (kRestedDays - kRestDays), "It left cinemas here on " + date_text(last->ended) + ", which feels recent.");
            }
            out.total = clampv(sum, kInterestMin, kInterestMax);
            if (out.total != sum)
            {
                out.reasons.push_back(InterestReason{"limit", out.total - sum, sum > out.total ? "Never as much as for a new film." : "A few people always come."});
            }
            return true;
        }

        // ------------------------------------------------------------ the whole plan

        struct MarketSize
        {
            std::int64_t annual = 0; // tickets sold in a year
        };

        /** What reaches the producer of a ticket under the terms in force (TEST-ONLY), after about 12% ticket tax. */
        constexpr std::int64_t kProducerPct = (10'000 - kTestExhibitorBp - kTestDistributorBp) * 88 / 10'000;

        std::int64_t prepare_tickets(std::int64_t annual, std::int64_t people, bool marathon, std::int64_t money_scale)
        {
            const std::int64_t whole_market = std::min(kPrepareMaxTickets, kPrepareBaseTickets + annual / 1'000'000 * kPreparePerMillion) * money_scale;
            const std::int64_t t = std::min(whole_market, kPrepareBaseTickets * money_scale + people * kPreparePer100 / 100);
            return marathon ? t * kMarathonPreparePct / 100 : t;
        }

        bool load_sizes(SqliteConnection& conn, std::map<std::int64_t, MarketSize>& out, std::string* e)
        {
            out.clear();
            Sql q(conn,
                "SELECT s.market_id,s.population/1000*s.admissions_per_capita_milli FROM market_snapshot s WHERE s.at_minute=(SELECT max(y.at_minute) FROM market_snapshot y WHERE y.market_id=s.market_id) "
                "AND EXISTS(SELECT 1 FROM cinema_circuit ci JOIN company co ON co.id=ci.exhibitor_id WHERE ci.market_id=s.market_id AND co.status='active') ORDER BY s.market_id;");
            while (q.next()) out[q.col_i(0)] = MarketSize{q.col_i(1)};
            return q.ok() ? true : q.fail_into(e);
        }

        struct Study
        {
            RereleaseOutlook outlook;
            std::optional<Subject> subject;
            Print print;
            std::string code;                                 // of outlook.problem
            std::map<std::int64_t, RunMarketStart> starts;    // by market, without distributor
        };

        /** How well known a returning film still is; the noise of its first campaign fades over ten years. */
        std::int64_t still_known(const Subject& s, const std::map<std::int64_t, MarketFacts>& markets, std::int64_t market, std::int64_t at)
        {
            Film f = s.film;
            const std::int64_t years = years_between(f.first_public.value_or(f.created_at), at);
            for (auto& [m, aw] : f.awareness) aw = aw * std::max<std::int64_t>(0, 10 - years) / 10;
            return known_in(f, markets, market);
        }

        bool study(SqliteConnection& conn, std::int64_t company_id, const ReturnRequest& request, std::int64_t only_market, std::int64_t now, Study& out, std::string* e)
        {
            out = Study{};
            RereleaseOutlook& o = out.outlook;
            o.movie_id = request.movie_id;
            auto stop = [&](const char* code, std::string why)
            {
                out.code = code;
                o.problem = std::move(why);
                return true;
            };
            if (!load_subject(conn, request.movie_id, now, out.subject, e)) return false;
            if (!out.subject.has_value()) return stop("not_found", "Film not found.");
            const Subject& s = *out.subject;
            o.title = s.film.title;
            if (s.film.owner_id != company_id) return stop("not_owner", "This film belongs to another studio.");
            studio_detail::CompanyInfo c;
            if (!studio_detail::load_company(conn, company_id, c, e) || !pc::available_cash(conn, company_id, c.currency, o.available_minor, e)) return false;
            o.currency = c.currency;
            const Print* print = find_print(s, request.version_id);
            if (print == nullptr) return stop("invalid_command", "This film has no such version for cinemas.");
            out.print = *print;
            o.version_id = print->id;
            o.edition = print->edition;
            o.runtime = print->runtime;
            o.print_rating = print->rating;
            const bool marathon = request.marathon.size() > 1U;
            o.weeks = marathon ? kMarathonWeeks : kReturnWeeks;
            if (s.active_run) return stop("invalid_stage", "This film already has a release planned or running.");
            if (s.film.stage != "catalogue" || s.showings.empty()) return stop("invalid_stage", "Only a film whose first cinema run is over can return.");
            if (shows_per_screen_for_runtime(print->runtime) == 0) return stop("invalid_command", "This version is too long for any cinema show slot.");
            const OpResult day = check_opening_day(request.release_at, now);
            if (!day.ok) return stop(day.code.c_str(), day.message);

            std::map<std::int64_t, MarketFacts> facts;
            std::map<std::int64_t, MarketSize> sizes;
            std::map<std::int64_t, std::int64_t> others; // the share of the audience that other films have taken lately
            if (!load_markets(conn, facts, e) || !load_sizes(conn, sizes, e) || !films_share_lately(conn, now, others, e)) return false;
            for (const auto& [id, size] : sizes)
            {
                if (only_market != 0 && id != only_market) continue;
                const MarketFacts& m = facts.at(id);
                RereleaseOutlook::Market row;
                row.market_id = id;
                row.name = m.name;
                Interest interest;
                if (!interest_in(conn, s, *print, id, m.name, request.release_at, marathon, interest, e)) return false;
                row.shown_before = interest.shown;
                row.interest_bp = interest.total;
                row.reasons = interest.reasons;
                row.problem = interest.problem;
                if (row.problem.empty() && !streaming_blocks_release(conn, s.film.movie_id, id, request.release_at, true, row.problem, e)) return false;
                if (row.problem.empty() && !television_blocks_release(conn, s.film.movie_id, id, request.release_at, true, row.problem, e)) return false;
                row.foreign = m.language != s.film.language;
                row.dubbed = row.foreign && s.dubs.count(m.language) != 0U;

                RunMarketStart start;
                start.market_id = id;
                start.awareness = still_known(s, facts, id, request.release_at);
                start.anticipation = s.film.audience;
                start.wom = s.film.audience;
                start.wom_weight = print->opinion > 0 ? kReturnWomWeight / 4 : kReturnWomWeight; // about a new cut people wait and see
                std::int64_t taste = 10'000;
                if (!return_reach(conn, s.film.movie_id, id, start.reach_bp, taste, e)) return false;
                start.language_bp = (!row.foreign ? 10'000 : (row.dubbed ? dubbed_audience_bp(m.code) : kForeignLanguageBp)) * taste / 10'000;
                start.shown_in = !row.foreign ? "original" : (row.dubbed ? "dub" : "subtitles");
                start.interest_bp = interest.total;
                {
                    Sql q(conn, "SELECT COALESCE(max(admissions),0) FROM movie_market_run WHERE movie_id=? AND market_id=? AND kind='original';");
                    q.i(s.film.movie_id).i(id);
                    if (!q.one(start.first_people, e)) return false;
                }
                if (!film_star_power(conn, s.film.movie_id, id, start.star, e) || !film_genre_fit(conn, id, s.film.genre, s.film.second_genre, start.genre_fit, e)) return false;
                out.starts[id] = start;

                std::int64_t home_since = 0; // first day it could be watched at home here
                {
                    Sql q(conn,
                        "SELECT COALESCE(min(at),0) FROM (SELECT g.starts_at AS at FROM rights_grant g JOIN rights_market x ON x.grant_id=g.id AND x.market_id=?1 WHERE g.movie_id=?2 AND g.state IN('signed','streaming') "
                        "UNION ALL SELECT a.starts_at FROM ancillary_grant a JOIN ancillary_market y ON y.grant_id=a.id AND y.market_id=?1 WHERE a.movie_id=?2 AND a.kind='satellite' AND a.state IN('signed','active'));");
                    q.i(id).i(s.film.movie_id);
                    if (!q.one(home_since, e)) return false;
                }
                Sql q(conn,
                    "SELECT c.id,c.name,c.reputation FROM company c JOIN company_role r ON r.company_id=c.id AND r.role='distributor' "
                    "WHERE c.home_market_id=? AND c.status='active' AND c.id<>? ORDER BY c.reputation DESC,c.id;");
                q.i(id).i(company_id);
                while (q.next())
                {
                    RereleaseOutlook::Distributor d;
                    d.id = q.col_i(0);
                    d.name = q.col_t(1);
                    d.reputation = q.col_i(2);
                    RunMarketStart pushed = start;
                    pushed.awareness = std::max(start.awareness, return_push_awareness(d.reputation));
                    ReturnForecast forecast;
                    if (!forecast_return(conn, pushed, request.release_at, o.weeks, print->runtime, home_since, others[id], forecast, e)) return false;
                    d.admissions = forecast.admissions;
                    // Prints and posters are paid for where they are used, at the prices of that country.
                    d.cost_minor = paid_in(facts, prepare_tickets(size.annual, d.admissions, marathon, money_scale_of(facts)), id, s.film.owner_market);
                    d.earns_minor = paid_in(facts, d.admissions * kProducerPct / 100, id, s.film.owner_market);
                    d.accepts = forecast.admissions > 0 && forecast.share_bp >= return_min_share_bp(d.reputation, realistic(money_scale_of(facts)));
                    if (!d.accepts) d.reason = forecast.admissions == 0 ? "No cinema would keep a screen free for so few people." : d.name + " expects too few people.";
                    row.distributors.push_back(std::move(d));
                }
                if (!q.ok()) return q.fail_into(e);
                o.markets.push_back(std::move(row));
            }
            return true;
        }

        const RereleaseOutlook::Market* market_of(const RereleaseOutlook& o, std::int64_t id)
        {
            for (const RereleaseOutlook::Market& m : o.markets)
            {
                if (m.market_id == id) return &m;
            }
            return nullptr;
        }

        const char* reason_label(const std::string& code)
        {
            if (code == "anniversary") return "an anniversary";
            if (code == "sequel") return "a new film of the series";
            if (code == "award") return "an award";
            if (code == "viral") return "sudden attention";
            return "fond memories";
        }

        /** Who advances the preparation when it is not the producer. */
        struct Sponsor
        {
            std::int64_t company_id = 0;
            std::string currency;
            std::int64_t amount_minor = 0;
        };

        OpResult plan_return(StudioContext& ctx, std::int64_t actor, const ReturnRequest& request, const std::vector<DistributionAssignment>& assignments,
                             std::optional<std::int64_t> marathon_id, const std::optional<Sponsor>& sponsor, Study& s, std::int64_t& cost)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t now = ctx.now();
            std::string e;
            if (!study(conn, actor, request, sponsor.has_value() && assignments.size() == 1U ? assignments.front().market_id : 0, now, s, &e)) return from_error(e);
            const RereleaseOutlook& o = s.outlook;
            if (!o.problem.empty()) return OpResult::error(s.code, o.problem);
            if (assignments.empty()) return OpResult::error("invalid_command", "Choose at least one market and distributor.");

            RunPlan plan;
            plan.producer_id = actor;
            plan.project_id = s.subject->film.project_id;
            plan.movie_id = o.movie_id;
            plan.version_id = o.version_id;
            plan.returning = true;
            plan.marathon_id = marathon_id;
            plan.print_rating = o.print_rating;
            plan.release_at = request.release_at;
            if (plan.version_id == 0 && !theatrical_version(conn, o.movie_id, plan.version_id, &e)) return from_error(e);
            std::set<std::int64_t> seen;
            cost = 0;
            for (const DistributionAssignment& a : assignments)
            {
                const RereleaseOutlook::Market* m = market_of(o, a.market_id);
                if (m == nullptr) return OpResult::error("invalid_command", "There are no cinemas to book in this market.");
                if (!seen.insert(a.market_id).second) return OpResult::error("invalid_command", "Each market can have only one distributor per release.");
                if (a.distributor_id == actor) return OpResult::error("invalid_command", "A studio cannot distribute its own film.");
                if (!m->problem.empty()) return OpResult::error("invalid_command", m->problem);
                const RereleaseOutlook::Distributor* d = nullptr;
                for (const RereleaseOutlook::Distributor& x : m->distributors)
                {
                    if (x.id == a.distributor_id) d = &x;
                }
                if (d == nullptr) return OpResult::error("invalid_command", "This company does not distribute films in " + m->name + ".");
                if (!d->accepts && !sponsor.has_value()) return OpResult::error("refused", d->reason + " (" + m->name + ")");
                RunMarketStart start = s.starts.at(a.market_id);
                start.distributor_id = a.distributor_id;
                plan.markets.push_back(start);
                cost += d->cost_minor;
            }
            std::int64_t run_id = 0;
            if (!book_run(ctx, plan, run_id, &e)) return from_error(e);
            for (const RunMarketStart& m : plan.markets)
            {
                std::int64_t position = 0;
                for (const InterestReason& r : market_of(o, m.market_id)->reasons)
                {
                    Sql ins(conn, "INSERT INTO rerelease_reason(run_id,market_id,position,reason,interest_bp,detail) VALUES(?,?,?,?,?,?);");
                    ins.i(run_id).i(m.market_id).i(position++).t(r.code).i(r.interest_bp).t(r.detail);
                    if (!ins.exec(&e)) return from_error(e);
                }
                // Advertising for the return builds on what people know today, not on the film's first campaign.
                Sql snap(conn, "INSERT INTO audience_snapshot(project_id,market_id,at_minute,awareness,anticipation,campaign_id,source) VALUES(?,?,?,?,?,NULL,'re_release');");
                snap.i(plan.project_id).i(m.market_id).i(now).i(m.awareness).i(m.anticipation);
                if (!snap.exec(&e)) return from_error(e);
            }
            std::int64_t commitment = 0;
            const std::int64_t payer = sponsor.has_value() ? sponsor->company_id : actor;
            const std::string currency = sponsor.has_value() ? sponsor->currency : o.currency;
            if (sponsor.has_value()) cost = sponsor->amount_minor;
            if (!pc::create_commitment(conn, payer, plan.project_id, run_key(run_id), currency, cost, now, commitment, &e)) return from_error(e);
            return OpResult::success(run_id, "{\"run_id\":" + num(run_id) + ",\"release_at\":" + num(request.release_at) + ",\"cost_minor\":" + num(cost) + ",\"settlement\":\"test_only\"}");
        }

        std::string where_text(const Study& s, const std::vector<DistributionAssignment>& assignments)
        {
            std::vector<std::string> names;
            for (const DistributionAssignment& a : assignments) names.push_back(in_sentence(market_of(s.outlook, a.market_id)->name));
            return joined(names);
        }

        std::string edition_phrase(const std::string& edition)
        {
            if (edition == "restored") return " in its restored print";
            return edition == "directors_cut" ? " as the director's cut" : "";
        }

        // ------------------------------------------------------------ proposals

        struct Proposal
        {
            std::int64_t id = 0;
            std::int64_t movie = 0;
            std::int64_t owner = 0;
            std::int64_t distributor = 0;
            std::int64_t market = 0;
            std::int64_t release_at = 0;
            std::int64_t support = 0;
            std::string currency;
            std::int64_t expires = 0;
            std::string status;
            std::string title;
            std::string distributor_name;
        };

        bool load_proposal(SqliteConnection& conn, std::int64_t id, std::optional<Proposal>& out, std::string* e)
        {
            out.reset();
            Sql q(conn,
                "SELECT p.id,p.movie_id,p.owner_id,p.distributor_id,p.market_id,p.release_at,p.support_minor,p.currency_code,p.expires_at,p.status,mv.title,co.name "
                "FROM rerelease_proposal p JOIN movie mv ON mv.id=p.movie_id JOIN company co ON co.id=p.distributor_id WHERE p.id=?;");
            q.i(id);
            if (q.next())
            {
                out = Proposal{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3), q.col_i(4), q.col_i(5), q.col_i(6), q.col_t(7), q.col_i(8), q.col_t(9), q.col_t(10), q.col_t(11)};
            }
            return q.ok() ? true : q.fail_into(e);
        }

        bool close_proposal(SqliteConnection& conn, std::int64_t id, const char* status, std::optional<std::int64_t> run_id, std::int64_t now, std::string* e)
        {
            Sql u(conn, "UPDATE rerelease_proposal SET status=?,closed_at=?,run_id=? WHERE id=? AND status='open';");
            u.t(status).i(now).opt(run_id).i(id);
            return u.exec(e);
        }
    }

    // =====================================================================
    // Editions
    // =====================================================================

    const char* edition_code(EditionKind kind) noexcept
    {
        switch (kind)
        {
        case EditionKind::DirectorsCut: return "directors_cut";
        case EditionKind::Dub: return "dub";
        case EditionKind::Restoration:
        default: return "restoration";
        }
    }

    const char* edition_name(EditionKind kind) noexcept
    {
        switch (kind)
        {
        case EditionKind::DirectorsCut: return "Director's cut";
        case EditionKind::Dub: return "Dub";
        case EditionKind::Restoration:
        default: return "Restored print";
        }
    }

    bool parse_edition(const std::string& code, EditionKind& out) noexcept
    {
        for (EditionKind k : kAllEditions)
        {
            if (code == edition_code(k))
            {
                out = k;
                return true;
            }
        }
        return false;
    }

    bool theatrical_version(SqliteConnection& conn, std::int64_t movie_id, std::int64_t& out, std::string* e)
    {
        out = 0;
        {
            Sql q(conn, "SELECT id FROM movie_version WHERE movie_id=? AND method='original' ORDER BY id LIMIT 1;");
            q.i(movie_id);
            if (q.next()) out = q.col_i(0);
            if (!q.ok()) return q.fail_into(e);
        }
        if (out != 0) return true;
        Sql ins(conn,
            "INSERT INTO movie_version(movie_id,language_code,runtime_minutes,format,state,approved_at) SELECT mv.id,mv.language_code,mv.runtime_minutes,'2d','approved',"
            "COALESCE((SELECT h.released_at FROM historical_release h WHERE h.movie_id=mv.id),mv.created_at) FROM movie mv WHERE mv.id=?;");
        ins.i(movie_id);
        if (!ins.exec(e)) return false;
        out = pc::last_insert_id(conn);
        return true;
    }

    bool edition_options(SqliteConnection& conn, std::int64_t company_id, std::int64_t movie_id, std::int64_t now, EditionOptions& out, std::string* e)
    {
        out = EditionOptions{};
        std::optional<Subject> s;
        if (!load_subject(conn, movie_id, now, s, e)) return false;
        if (!s.has_value()) return fail(e, "Film not found.");
        if (s->film.owner_id != company_id) return fail(e, "This film belongs to another studio.");
        studio_detail::CompanyInfo c;
        if (!studio_detail::load_company(conn, company_id, c, e) || !pc::available_cash(conn, company_id, c.currency, out.available_minor, e)) return false;
        out.movie_id = movie_id;
        out.title = s->film.title;
        out.currency = c.currency;
        const std::int64_t age = years_between(s->film.first_public.value_or(s->film.created_at), now);
        const std::int64_t length = std::max<std::int64_t>(1, s->prints.front().runtime);
        std::string barred;
        if (s->film.stage != "catalogue") barred = s->film.stage == "released" ? "New editions are made once the film has left cinemas." : "New editions are made once the first cinema run is over.";

        std::int64_t director = 0;
        std::string director_name;
        bool director_works = false;
        {
            Sql q(conn, "SELECT p.id,p.name,p.status='active' FROM movie_credit c JOIN person p ON p.id=c.person_id WHERE c.movie_id=? AND c.role_kind='director' ORDER BY c.billing_order LIMIT 1;");
            q.i(movie_id);
            if (q.next())
            {
                director = q.col_i(0);
                director_name = q.col_t(1);
                director_works = q.col_i(2) != 0;
            }
            if (!q.ok()) return q.fail_into(e);
        }
        auto put = [&](EditionKind kind, const std::string& language, std::string name, std::int64_t tickets, std::int64_t extra, std::int64_t work_days, std::string why)
        {
            EditionOption o;
            o.kind = kind;
            o.language_code = language;
            o.name = std::move(name);
            if (tickets > 0 && !cost_worth(conn, company_id, std::max<std::int64_t>(1, tickets * length / 120), o.cost_minor, e)) return false;
            o.cost_minor += extra;
            o.ready_at = cal::start_of_day(now) + work_days * kDay;
            Sql q(conn,
                "SELECT j.state,j.cost_minor,j.due_at,COALESCE(v.presentation,0) FROM edition_job j LEFT JOIN movie_version v ON v.id=j.output_version_id WHERE j.movie_id=? AND j.kind=? AND j.language_code=?;");
            q.i(movie_id).t(edition_code(kind)).t(language);
            if (q.next())
            {
                o.state = q.col_t(0);
                o.cost_minor = q.col_i(1);
                o.ready_at = q.col_i(2);
                o.rating = q.col_i(3);
                why = o.state == "done" ? "It is finished." : "It is being made.";
            }
            if (!q.ok()) return q.fail_into(e);
            if (kind == EditionKind::Dub && o.state.empty()) // or it was dubbed before it first opened (T7.13)
            {
                Sql d(conn,
                    "SELECT x.state,x.cost_minor,COALESCE(x.closed_at,x.due_at),COALESCE(v.presentation,0) FROM project_dub x JOIN movie mv ON mv.project_id=x.project_id LEFT JOIN movie_version v ON v.id=x.output_version_id "
                    "WHERE mv.id=? AND x.language_code=? AND x.state<>'cancelled';");
                d.i(movie_id).t(language);
                if (d.next())
                {
                    o.state = d.col_t(0);
                    o.cost_minor = d.col_i(1);
                    o.ready_at = d.col_i(2);
                    o.rating = d.col_i(3);
                    why = o.state == "done" ? "It is finished." : "It is being made.";
                }
                if (!d.ok()) return d.fail_into(e);
            }
            o.reason = o.state.empty() && !barred.empty() ? barred : why;
            o.can_order = o.reason.empty();
            out.editions.push_back(std::move(o));
            return true;
        };
        if (!put(EditionKind::Restoration, s->film.language, edition_name(EditionKind::Restoration), kRestoreTickets, 0, kRestoreDays,
                 age < kRestoreYears ? "The print still looks good. Films are restored from their " + ordinal(kRestoreYears) + " year." : ""))
        {
            return false;
        }
        std::int64_t fee = 0;
        if (director != 0 && !talent_quote(conn, director, company_id, "director", fee, e)) return false;
        std::string cut_reason;
        if (director == 0 || !director_works) cut_reason = director == 0 ? "The director is not on record." : director_name + " no longer works, and nobody else can make a director's cut.";
        else if (shows_per_screen_for_runtime(length * (100 + kCutLengthLo) / 100) == 0) cut_reason = "The film is already as long as cinemas can show.";
        if (!put(EditionKind::DirectorsCut, s->film.language, edition_name(EditionKind::DirectorsCut), kCutTickets, fee * kCutFeePct / 100, kCutDays, cut_reason)) return false;
        std::vector<std::pair<std::string, std::string>> languages;
        {
            Sql q(conn,
                "SELECT DISTINCT l.code,l.name FROM market m JOIN language l ON l.code=m.language_code WHERE l.code<>? AND EXISTS(SELECT 1 FROM cinema_circuit ci WHERE ci.market_id=m.id) ORDER BY l.name,l.code;");
            q.t(s->film.language);
            while (q.next()) languages.emplace_back(q.col_t(0), q.col_t(1));
            if (!q.ok()) return q.fail_into(e);
        }
        for (const auto& [code, name] : languages)
        {
            std::int64_t price = 0; // the same as before the first release (ADR 0038)
            if (!dub_price(conn, company_id, code, length, price, e) || !put(EditionKind::Dub, code, name + " dub", 0, price, kDubWorkDays, "")) return false;
        }
        return true;
    }

    OpResult op_order_edition(StudioContext& ctx, std::int64_t actor, std::int64_t movie_id, const std::string& kind_code, const std::string& language)
    {
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.now();
        std::string e;
        EditionKind kind = EditionKind::Restoration;
        if (!parse_edition(kind_code, kind)) return OpResult::error("invalid_command", "Unknown edition.");
        std::int64_t owner = 0, project = 0;
        {
            Sql q(conn, "SELECT p.lead_company_id,p.id FROM movie mv JOIN project p ON p.id=mv.project_id WHERE mv.id=?;");
            q.i(movie_id);
            if (q.next())
            {
                owner = q.col_i(0);
                project = q.col_i(1);
            }
            if (!q.ok()) return from_error(q.error());
        }
        if (owner == 0) return OpResult::error("not_found", "Film not found.");
        if (owner != actor) return OpResult::error("not_owner", "This film belongs to another studio.");
        EditionOptions options;
        if (!edition_options(conn, actor, movie_id, now, options, &e)) return from_error(e);
        const EditionOption* o = nullptr;
        for (const EditionOption& x : options.editions)
        {
            if (x.kind == kind && (kind != EditionKind::Dub || x.language_code == language)) o = &x;
        }
        if (o == nullptr) return OpResult::error("invalid_command", "Films are dubbed for the languages of other markets.");
        if (!o->can_order) return OpResult::error("invalid_stage", o->reason);
        std::int64_t source = 0;
        if (!theatrical_version(conn, movie_id, source, &e)) return from_error(e);
        Sql ins(conn,
            "INSERT INTO edition_job(movie_id,company_id,kind,language_code,source_version_id,cost_minor,currency_code,ordered_at,due_at,state,rule_version_id) VALUES(?,?,?,?,?,?,?,?,?,'active',?);");
        ins.i(movie_id).i(actor).t(edition_code(kind)).t(o->language_code).i(source).i(o->cost_minor).t(options.currency).i(now).i(o->ready_at).i(kind == EditionKind::Dub ? kRuleDubbing : kRuleRereleases);
        if (!ins.exec(&e)) return from_error(e);
        const std::int64_t job = pc::last_insert_id(conn);
        if (!pc::pay_expense(conn, actor, options.currency, pc::kAccountEditions, o->cost_minor, "edition:" + num(job), "project:" + num(project), o->name + ": " + options.title, now,
                             std::nullopt, nullptr, &e) ||
            !ctx.schedule(o->ready_at, kPriorityEditionDue, kEventEditionDue, job, "{}", &e))
        {
            return from_error(e);
        }
        return OpResult::success(job, "{\"job_id\":" + num(job) + ",\"ready_at\":" + num(o->ready_at) + ",\"cost_minor\":" + num(o->cost_minor) + "}");
    }

    // =====================================================================
    // Returns
    // =====================================================================

    bool rerelease_outlook(SqliteConnection& conn, std::int64_t company_id, const ReturnRequest& request, std::int64_t now, RereleaseOutlook& out, std::string* e)
    {
        Study s;
        if (!study(conn, company_id, request, 0, now, s, e)) return false;
        out = std::move(s.outlook);
        return true;
    }

    OpResult op_plan_rerelease(StudioContext& ctx, std::int64_t actor, std::int64_t movie_id, std::int64_t version_id, std::int64_t release_at,
                               const std::vector<DistributionAssignment>& assignments)
    {
        ReturnRequest request;
        request.movie_id = movie_id;
        request.version_id = version_id;
        request.release_at = release_at;
        Study s;
        std::int64_t cost = 0;
        const OpResult r = plan_return(ctx, actor, request, assignments, std::nullopt, std::nullopt, s, cost);
        if (!r.ok) return r;
        std::string e;
        if (!ctx.notify_player(actor, "release.planned", "Back in cinemas: " + s.outlook.title,
                               s.outlook.title + " returns to cinemas" + edition_phrase(s.outlook.edition) + " on " + date_text(release_at) + " in " + where_text(s, assignments) + ". " +
                                   money(ctx.conn(), cost, s.outlook.currency) + " is set aside for prints and posters and is spent when bookings open on " +
                                   date_text(release_at - kBookingWindowDays * kDay) + ". Settlement terms are TEST-ONLY until the real policy is approved.",
                               "{\"project_id\":" + num(s.subject->film.project_id) + ",\"run_id\":" + num(r.entity_id) + "}", &e))
        {
            return from_error(e);
        }
        return r;
    }

    OpResult op_plan_marathon(StudioContext& ctx, std::int64_t actor, const std::string& raw_name, const std::vector<std::int64_t>& movies, std::int64_t release_at,
                              const std::vector<DistributionAssignment>& assignments)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        const std::set<std::int64_t> distinct(movies.begin(), movies.end());
        const auto count = static_cast<std::int64_t>(movies.size());
        if (distinct.size() != movies.size()) return OpResult::error("invalid_command", "Each film can be shown once in a marathon.");
        if (count < kMinMarathonFilms || count > kMaxMarathonFilms)
        {
            return OpResult::error("invalid_command", "A marathon shows " + num(kMinMarathonFilms) + " to " + num(kMaxMarathonFilms) + " films of one series.");
        }
        std::int64_t franchise = 0;
        std::string series;
        for (std::int64_t movie : movies)
        {
            Sql q(conn, "SELECT f.id,f.name FROM movie mv JOIN franchise_film x ON x.project_id=mv.project_id JOIN franchise f ON f.id=x.franchise_id WHERE mv.id=?;");
            q.i(movie);
            const std::int64_t id = q.next() ? q.col_i(0) : 0;
            if (!q.ok()) return from_error(q.error());
            if (id == 0 || (franchise != 0 && id != franchise)) return OpResult::error("invalid_command", "The films of a marathon belong to the same franchise.");
            franchise = id;
            series = q.col_t(1);
        }
        std::string name = raw_name;
        while (!name.empty() && name.back() == ' ') name.pop_back();
        name.erase(0, std::min(name.find_first_not_of(' '), name.size()));
        if (name.empty()) name = series + " Marathon";
        if (name.size() > kMaxMarathonName || std::any_of(name.begin(), name.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20U || c == 0x7F; }))
        {
            return OpResult::error("invalid_command", "The name of a marathon has up to " + num(static_cast<std::int64_t>(kMaxMarathonName)) + " characters.");
        }
        Sql ins(conn, "INSERT INTO marathon(company_id,franchise_id,name,release_at,planned_at) VALUES(?,?,?,?,?);");
        ins.i(actor).i(franchise).t(name).i(release_at).i(ctx.now());
        if (!ins.exec(&e)) return from_error(e);
        const std::int64_t id = pc::last_insert_id(conn);
        std::vector<std::string> titles;
        std::string where, currency;
        std::int64_t total = 0, first_run = 0, first_project = 0;
        for (std::int64_t movie : movies)
        {
            ReturnRequest request;
            request.movie_id = movie;
            request.release_at = release_at;
            request.marathon = movies;
            Study s;
            std::int64_t cost = 0;
            OpResult r = plan_return(ctx, actor, request, assignments, id, std::nullopt, s, cost);
            if (!r.ok)
            {
                if (!s.outlook.title.empty()) r.message = s.outlook.title + ": " + r.message;
                return r; // nothing of the marathon remains
            }
            titles.push_back(s.outlook.title);
            total += cost;
            currency = s.outlook.currency;
            where = where_text(s, assignments);
            if (first_run == 0)
            {
                first_run = r.entity_id;
                first_project = s.subject->film.project_id;
            }
        }
        if (!ctx.notify_player(actor, "release.planned", "Marathon planned: " + name,
                               joined(titles) + " are shown together from " + date_text(release_at) + " in " + where + ", for up to " + num(kMarathonWeeks) + " weeks. " +
                                   money(conn, total, currency) + " is set aside for prints and posters. Every film sells its own tickets. Settlement terms are TEST-ONLY until the real policy is approved.",
                               "{\"project_id\":" + num(first_project) + ",\"run_id\":" + num(first_run) + ",\"marathon_id\":" + num(id) + "}", &e))
        {
            return from_error(e);
        }
        return OpResult::success(id, "{\"marathon_id\":" + num(id) + ",\"run_id\":" + num(first_run) + ",\"cost_minor\":" + num(total) + ",\"settlement\":\"test_only\"}");
    }

    OpResult op_accept_rerelease(StudioContext& ctx, std::int64_t actor, std::int64_t proposal_id)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        std::optional<Proposal> p;
        if (!load_proposal(conn, proposal_id, p, &e)) return from_error(e);
        if (!p.has_value()) return OpResult::error("not_found", "Proposal not found.");
        if (p->owner != actor) return OpResult::error("not_owner", "This proposal was made to another studio.");
        if (p->status != "open") return OpResult::error("invalid_stage", "This proposal is closed.");
        ReturnRequest request;
        request.movie_id = p->movie;
        request.release_at = p->release_at;
        const std::vector<DistributionAssignment> where = {DistributionAssignment{p->market, p->distributor}};
        Study s;
        std::int64_t cost = 0;
        OpResult r = plan_return(ctx, actor, request, where, std::nullopt, Sponsor{p->distributor, p->currency, p->support}, s, cost);
        if (r.code == "insufficient_funds") return OpResult::error("refused", p->distributor_name + " can no longer advance the preparation.");
        if (!r.ok) return r;
        if (!close_proposal(conn, p->id, "accepted", r.entity_id, ctx.now(), &e)) return from_error(e);
        if (!ctx.notify_player(actor, "release.planned", "Back in cinemas: " + p->title,
                               p->title + " returns to cinemas on " + date_text(p->release_at) + " in " + where_text(s, where) + ". " + p->distributor_name + " advances " + money(conn, cost, p->currency) +
                                   " for prints and posters and gets it back out of your receipts from this return, as far as they reach. Settlement terms are TEST-ONLY until the real policy is approved.",
                               "{\"project_id\":" + num(s.subject->film.project_id) + ",\"run_id\":" + num(r.entity_id) + "}", &e))
        {
            return from_error(e);
        }
        return r;
    }

    OpResult op_decline_rerelease(StudioContext& ctx, std::int64_t actor, std::int64_t proposal_id)
    {
        std::string e;
        std::optional<Proposal> p;
        if (!load_proposal(ctx.conn(), proposal_id, p, &e)) return from_error(e);
        if (!p.has_value()) return OpResult::error("not_found", "Proposal not found.");
        if (p->owner != actor) return OpResult::error("not_owner", "This proposal was made to another studio.");
        if (p->status != "open") return OpResult::error("invalid_stage", "This proposal is closed.");
        if (!close_proposal(ctx.conn(), p->id, "declined", std::nullopt, ctx.now(), &e)) return from_error(e);
        return OpResult::success(p->id);
    }

    // =====================================================================
    // Hooks of the theatrical market
    // =====================================================================

    bool pay_rerelease(SqliteConnection& conn, std::int64_t run_id, const std::string& title, std::int64_t now, std::string* e)
    {
        std::int64_t id = 0, payer = 0, amount = 0;
        std::string currency;
        {
            Sql q(conn, "SELECT id,company_id,currency_code,remaining_minor FROM commitment WHERE source_key=? AND status='open';");
            q.t(run_key(run_id));
            if (q.next())
            {
                id = q.col_i(0);
                payer = q.col_i(1);
                currency = q.col_t(2);
                amount = q.col_i(3);
            }
            if (!q.ok()) return q.fail_into(e);
        }
        if (id == 0) return true;
        return pc::pay_expense(conn, payer, currency, pc::kAccountMarketing, amount, run_key(run_id) + ":prepare", "release:" + num(run_id), "Prints and posters: " + title, now, id, nullptr, e) &&
               pc::close_commitment(conn, id, true, now, e);
    }

    bool repay_advance(SqliteConnection& conn, std::int64_t run_id, std::int64_t receipts, const std::string& key, std::int64_t now, std::string* e)
    {
        std::int64_t id = 0, owner = 0, partner = 0, support = 0, advance = 0, repaid = 0;
        std::string currency, owner_currency, title;
        {
            Sql q(conn,
                "SELECT p.id,p.owner_id,p.distributor_id,p.support_minor,p.advance_minor,p.repaid_minor,p.currency_code,co.operating_currency,mv.title FROM rerelease_proposal p "
                "JOIN company co ON co.id=p.owner_id JOIN movie mv ON mv.id=p.movie_id WHERE p.run_id=? AND p.repaid_minor<p.advance_minor;");
            q.i(run_id);
            if (q.next())
            {
                id = q.col_i(0);
                owner = q.col_i(1);
                partner = q.col_i(2);
                support = q.col_i(3);
                advance = q.col_i(4);
                repaid = q.col_i(5);
                currency = q.col_t(6);
                owner_currency = q.col_t(7);
                title = q.col_t(8);
            }
            if (!q.ok()) return q.fail_into(e);
        }
        const std::int64_t pay = std::min(advance - repaid, receipts);
        if (id == 0 || pay <= 0) return true;
        // Both sides count in their own currency; the last payment settles the rest of the advance exactly.
        const std::int64_t back = scaled(support, repaid + pay, advance) - scaled(support, repaid, advance);
        const std::string group = "release:" + num(run_id), memo = "Advance for prints and posters paid back: " + title;
        if (!pc::pay_expense(conn, owner, owner_currency, pc::kAccountMarketing, pay, key + ":paid", group, memo, now, std::nullopt, nullptr, e)) return false;
        if (back > 0)
        {
            pc::LedgerPosting p;
            p.company_id = partner;
            p.currency_code = currency;
            p.source_key = key + ":received";
            p.business_group = group;
            p.memo = memo;
            p.at_minute = now;
            p.lines = {{pc::kAccountCash, back, 0}, {pc::kAccountMarketing, 0, back}};
            if (!pc::post_entry(conn, p, nullptr, e)) return false;
        }
        Sql u(conn, "UPDATE rerelease_proposal SET repaid_minor=repaid_minor+? WHERE id=?;");
        u.i(pay).i(id);
        return u.exec(e);
    }

    bool rerelease_withdrawn(SqliteConnection& conn, std::int64_t run_id, std::int64_t now, std::string* e)
    {
        std::optional<std::int64_t> id;
        if (!pc::find_commitment(conn, run_key(run_id), id, nullptr, e)) return false;
        return !id.has_value() || pc::close_commitment(conn, *id, false, now, e);
    }

    bool rerelease_costs(SqliteConnection& conn, std::int64_t run_id, std::int64_t& out, std::string* e)
    {
        // Advertising, premium masters and new editions paid since the run before belong to this return.
        Sql q(conn,
            "SELECT COALESCE(sum(l.debit_minor),0) FROM release_run r JOIN company co ON co.id=r.producer_id JOIN journal_entry je ON je.company_id=r.producer_id AND je.currency_code=co.operating_currency "
            "AND (je.business_group='release:'||r.id OR (je.business_group='project:'||r.project_id AND je.at_minute>=COALESCE((SELECT max(o.ended_at) FROM release_run o WHERE o.project_id=r.project_id "
            "AND o.status='completed' AND o.id<r.id),0))) JOIN journal_line l ON l.entry_id=je.id JOIN account a ON a.id=l.account_id AND a.code IN(?,?,?) WHERE r.id=?;");
        q.t(pc::kAccountMarketing).t(pc::kAccountFormats).t(pc::kAccountEditions).i(run_id);
        return q.one(out, e);
    }

    bool rerelease_report(SqliteConnection& conn, std::int64_t run_id, std::string& out, std::string* e)
    {
        std::int64_t now_seen = 0, ever = 0;
        Sql q(conn,
            "SELECT (SELECT COALESCE(sum(admissions_total),0) FROM release_market WHERE run_id=r.id),(SELECT COALESCE(sum(admissions),0) FROM movie_market_run WHERE movie_id=(SELECT movie_id FROM release_run WHERE id=?1)) FROM release_run r WHERE r.id=?1;");
        q.i(run_id);
        if (q.next())
        {
            now_seen = q.col_i(0);
            ever = q.col_i(1);
        }
        out = grouped(now_seen) + " people came this time, " + grouped(ever) + " over all its runs. The figures of its first run stay as they were.";
        return q.ok() ? true : q.fail_into(e);
    }

    // =====================================================================
    // NPC studios
    // =====================================================================

    namespace
    {
        struct Candidate
        {
            std::int64_t movie = 0;
            std::int64_t interest = 0;
        };

        /** Old films of a studio that people would like to see again in its home market, best first. */
        bool own_candidates(SqliteConnection& conn, std::int64_t company_id, std::int64_t market, std::int64_t at, std::int64_t now, std::vector<Candidate>& out, std::string* e)
        {
            out.clear();
            std::vector<std::int64_t> films;
            {
                Sql q(conn,
                    "SELECT mv.id FROM project p JOIN movie mv ON mv.project_id=p.id JOIN public_release h ON h.movie_id=mv.id WHERE p.lead_company_id=? AND p.stage='catalogue' AND h.audience_score>=55 "
                    "AND NOT EXISTS(SELECT 1 FROM release_run r WHERE r.movie_id=mv.id AND (r.status IN('planned','booking','playing') OR (r.kind='re_release' AND r.status='completed' AND r.release_at>?))) "
                    "ORDER BY h.audience_score DESC,h.admissions DESC,mv.id LIMIT 40;");
                q.i(company_id).i(now - 3 * kYear);
                while (q.next()) films.push_back(q.col_i(0));
                if (!q.ok()) return q.fail_into(e);
            }
            for (std::int64_t id : films)
            {
                std::optional<Subject> s;
                if (!load_subject(conn, id, now, s, e)) return false;
                if (!s.has_value()) continue;
                const Print* print = find_print(*s, 0);
                Interest i;
                if (print == nullptr || !interest_in(conn, *s, *print, market, "", at, false, i, e)) return print == nullptr;
                if (i.problem.empty()) out.push_back(Candidate{id, i.total * std::max<std::int64_t>(1, s->film.audience) / 10'000});
            }
            std::stable_sort(out.begin(), out.end(), [](const Candidate& a, const Candidate& b) { return a.interest > b.interest; });
            return true;
        }


        /** Partners and markets whose expected receipts are worth the preparation; at most `limit`, home first. */
        std::vector<std::pair<std::int64_t, std::int64_t>> worthwhile(const RereleaseOutlook& o, std::int64_t home, std::size_t limit)
        {
            struct Pick
            {
                std::int64_t market, distributor, earns;
                bool home;
            };
            std::vector<Pick> picks;
            for (const RereleaseOutlook::Market& m : o.markets)
            {
                if (!m.problem.empty()) continue;
                const RereleaseOutlook::Distributor* best = nullptr;
                for (const RereleaseOutlook::Distributor& d : m.distributors)
                {
                    if (d.accepts && (best == nullptr || d.admissions > best->admissions)) best = &d;
                }
                if (best == nullptr || scaled(best->earns_minor, 10'000, std::max<std::int64_t>(1, best->cost_minor)) < kNpcMinEarningsBp) continue;
                picks.push_back(Pick{m.market_id, best->id, best->earns_minor, m.market_id == home});
            }
            std::stable_sort(picks.begin(), picks.end(), [](const Pick& a, const Pick& b) { return a.home != b.home ? a.home : a.earns > b.earns; });
            std::vector<std::pair<std::int64_t, std::int64_t>> out;
            for (const Pick& p : picks)
            {
                if (out.size() < limit) out.emplace_back(p.market, p.distributor);
            }
            return out;
        }

        bool npc_does(StudioContext& ctx, std::int64_t company_id, StudioAction action, const StudioArgs& args, bool* done, std::string* e)
        {
            const OpResult r = apply_studio_action(ctx, company_id, action, args);
            if (done != nullptr) *done = r.ok;
            return r.ok || r.code != "failed" ? true : fail(e, r.message);
        }

        /** Before a new film of a series opens, its older films may be shown together. */
        bool npc_marathon(StudioContext& ctx, std::int64_t company_id, std::int64_t home, bool& done, std::string* e)
        {
            done = false;
            SqliteConnection& conn = ctx.conn();
            const std::int64_t now = ctx.now();
            std::int64_t franchise = 0, opens = 0;
            {
                Sql q(conn,
                    "SELECT x.franchise_id,r.release_at FROM release_run r JOIN franchise_film x ON x.project_id=r.project_id JOIN franchise f ON f.id=x.franchise_id AND f.owner_id=r.producer_id "
                    "WHERE r.producer_id=? AND r.kind='original' AND r.status='planned' AND r.release_at BETWEEN ? AND ? ORDER BY r.release_at,r.id LIMIT 1;");
                q.i(company_id).i(now + 28 * kDay).i(now + 126 * kDay);
                if (q.next())
                {
                    franchise = q.col_i(0);
                    opens = q.col_i(1);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            if (franchise == 0 || uniform_i64(ctx.rng(), 0, 99) >= kNpcMarathonPct) return true;
            StudioArgs a;
            {
                Sql q(conn,
                    "SELECT mv.id FROM franchise_film x JOIN project p ON p.id=x.project_id JOIN movie mv ON mv.project_id=p.id JOIN public_release h ON h.movie_id=mv.id "
                    "WHERE x.franchise_id=? AND p.lead_company_id=? AND p.stage='catalogue' ORDER BY h.released_at DESC,mv.id LIMIT ?;");
                q.i(franchise).i(company_id).i(kMaxMarathonFilms);
                while (q.next()) a.movies.push_back(q.col_i(0));
                if (!q.ok()) return q.fail_into(e);
            }
            if (static_cast<std::int64_t>(a.movies.size()) < kMinMarathonFilms) return true;
            std::reverse(a.movies.begin(), a.movies.end());
            a.release_at = std::max(friday_from(now + (kMinReleaseLeadDays + 1) * kDay), opens - 21 * kDay);
            ReturnRequest request;
            request.movie_id = a.movies.back();
            request.release_at = a.release_at;
            request.marathon = a.movies;
            RereleaseOutlook o;
            if (!rerelease_outlook(conn, company_id, request, now, o, e)) return false;
            if (!o.problem.empty()) return true;
            a.assignments = worthwhile(o, home, 1U);
            return a.assignments.empty() || npc_does(ctx, company_id, StudioAction::PlanMarathon, a, &done, e);
        }
    }

    bool npc_rereleases(StudioContext& ctx, std::int64_t company_id, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.now();
        const std::int64_t roll = uniform_i64(ctx.rng(), 0, 99);
        studio_detail::CompanyInfo c;
        std::int64_t price = 0, recent = 0;
        if (!studio_detail::load_company(conn, company_id, c, e) || !tickets_worth(conn, company_id, 1, price, e)) return false;
        {
            Sql q(conn, "SELECT count(*) FROM release_run WHERE producer_id=? AND kind='re_release' AND status<>'cancelled' AND (planned_at>? OR status<>'completed');");
            q.i(company_id).i(now - kNpcReturnRestDays * kDay);
            if (!q.one(recent, e)) return false;
        }
        bool done = false;
        if (recent == 0 && !npc_marathon(ctx, company_id, c.home_market_id, done, e)) return false;
        if (recent == 0 && !done && roll < kNpcReturnPct)
        {
            const std::int64_t at = friday_from(now + 35 * kDay);
            std::vector<Candidate> films;
            if (!own_candidates(conn, company_id, c.home_market_id, at, now, films, e)) return false;
            for (std::size_t i = 0; i < films.size() && i < 2U && !done; ++i)
            {
                ReturnRequest request;
                request.movie_id = films[i].movie;
                request.release_at = at;
                RereleaseOutlook o;
                if (!rerelease_outlook(conn, company_id, request, now, o, e)) return false;
                if (!o.problem.empty()) continue;
                StudioArgs a;
                a.movie_id = films[i].movie;
                a.release_at = at;
                a.assignments = worthwhile(o, c.home_market_id, 3U);
                if (!a.assignments.empty() && !npc_does(ctx, company_id, StudioAction::PlanRerelease, a, &done, e)) return false;
            }
        }
        if (roll >= 100 - kNpcRestorePct)
        {
            // A studio looks after its best: old prints are restored, and now and then a loved newer film gets its director's cut.
            StudioArgs a;
            {
                Sql q(conn,
                    "SELECT mv.id,h.released_at<=?1 FROM project p JOIN movie mv ON mv.project_id=p.id JOIN public_release h ON h.movie_id=mv.id WHERE p.lead_company_id=?2 AND p.stage='catalogue' "
                    "AND ((h.released_at<=?1 AND h.audience_score>=68 AND NOT EXISTS(SELECT 1 FROM edition_job j WHERE j.movie_id=mv.id AND j.kind='restoration')) "
                    "OR (h.released_at>?1 AND h.audience_score>=76 AND NOT EXISTS(SELECT 1 FROM edition_job j WHERE j.movie_id=mv.id AND j.kind='directors_cut'))) "
                    "ORDER BY h.audience_score DESC,h.admissions DESC,mv.id LIMIT 1;");
                q.i(now - 18 * kYear).i(company_id);
                if (q.next())
                {
                    a.movie_id = q.col_i(0);
                    a.edition = q.col_i(1) != 0 ? "restoration" : "directors_cut";
                }
                if (!q.ok()) return q.fail_into(e);
            }
            std::int64_t cash = 0, restoring = 0;
            if (!pc::available_cash(conn, company_id, c.currency, cash, e) || !cost_worth(conn, company_id, kRestoreTickets, restoring, e)) return false;
            if (a.movie_id != 0 && restoring * 25 <= cash && !npc_does(ctx, company_id, StudioAction::OrderEdition, a, nullptr, e)) return false;
        }
        return true;
    }

    // =====================================================================
    // Events
    // =====================================================================

    namespace
    {
        bool handle_edition_due(EventContext& ectx, std::string* e)
        {
            StudioContext ctx = StudioContext::for_event(ectx);
            SqliteConnection& conn = ctx.conn();
            const std::int64_t id = ectx.event().subject_id.value_or(0), now = ctx.now();
            std::int64_t movie = 0, project = 0, company = 0, source = 0, runtime = 0, base = 0;
            std::string kind_text, language, title, language_name;
            {
                Sql q(conn,
                    "SELECT j.movie_id,mv.project_id,j.company_id,j.source_version_id,v.runtime_minutes,COALESCE((SELECT qa.overall_score FROM quality_assessment qa WHERE qa.movie_id=mv.id ORDER BY qa.assessed_at DESC LIMIT 1),"
                    "(SELECT h.audience_score*100 FROM public_release h WHERE h.movie_id=mv.id),5000),j.kind,j.language_code,mv.title,l.name FROM edition_job j JOIN movie mv ON mv.id=j.movie_id "
                    "JOIN movie_version v ON v.id=j.source_version_id JOIN language l ON l.code=j.language_code WHERE j.id=? AND j.state='active';");
                q.i(id);
                if (!q.next()) return q.ok() ? true : q.fail_into(e);
                movie = q.col_i(0);
                project = q.col_i(1);
                company = q.col_i(2);
                source = q.col_i(3);
                runtime = q.col_i(4);
                base = q.col_i(5);
                kind_text = q.col_t(6);
                language = q.col_t(7);
                title = q.col_t(8);
                language_name = q.col_t(9);
            }
            EditionKind kind = EditionKind::Restoration;
            if (!parse_edition(kind_text, kind)) return fail(e, "Unknown edition work.");
            std::int64_t rating = 0;
            const char* method = "restoration";
            const char* edition = "restored";
            std::string body;
            switch (kind)
            {
            case EditionKind::Restoration:
                rating = clampv(kRestoredRating + uniform_i64(ctx.rng(), -kRestoredSpread, kRestoredSpread), 0, 10'000);
                body = "The restored print of " + title + " is ready and looks better than it has in years. Returning with it gives people one more reason to come, and premium masters can be made from it.";
                break;
            case EditionKind::DirectorsCut:
                method = "recut";
                edition = "directors_cut";
                runtime = std::min(kMaxRuntimeMinutes, runtime * (100 + uniform_i64(ctx.rng(), kCutLengthLo, kCutLengthHi)) / 100);
                rating = clampv(base + uniform_i64(ctx.rng(), kCutChangeLo, kCutChangeHi), 0, 10'000);
                body = "The director's cut of " + title + " is finished and runs " + num(runtime) + " minutes. It is shown on standard screens only. Audiences will say whether it is the better film.";
                break;
            case EditionKind::Dub:
                method = "dub";
                edition = "original";
                rating = clampv(kDubRating + uniform_i64(ctx.rng(), -kDubSpread, kDubSpread), 0, 10'000);
                body = title + " now speaks " + language_name + ". Where people speak it, more of them can follow it when the film returns than with subtitles.";
                break;
            }
            Sql ins(conn,
                "INSERT INTO movie_version(movie_id,language_code,runtime_minutes,format,state,approved_at,method,source_version_id,presentation,edition) VALUES(?,?,?,'2d','approved',?,?,?,?,?);");
            ins.i(movie).t(language).i(runtime).i(now).t(method).i(source).i(rating).t(edition);
            if (!ins.exec(e)) return false;
            Sql u(conn, "UPDATE edition_job SET state='done',output_version_id=? WHERE id=?;");
            u.i(pc::last_insert_id(conn)).i(id);
            if (!u.exec(e)) return false;
            // A return that is planned already is heard in the new language too.
            if (kind == EditionKind::Dub && !update_run_languages(conn, project, now, e)) return false;
            return ctx.notify_player(company, "legacy.edition", (kind == EditionKind::Dub ? language_name + " dub" : std::string(edition_name(kind))) + " ready: " + title, body,
                                     "{\"project_id\":" + num(project) + ",\"movie_id\":" + num(movie) + "}", e);
        }

        bool handle_proposal_lapse(EventContext& ectx, std::string* e)
        {
            StudioContext ctx = StudioContext::for_event(ectx);
            std::optional<Proposal> p;
            if (!load_proposal(ctx.conn(), ectx.event().subject_id.value_or(0), p, e)) return false;
            if (!p.has_value() || p->status != "open") return true;
            if (!close_proposal(ctx.conn(), p->id, "expired", std::nullopt, ctx.now(), e)) return false;
            return ctx.notify_player(p->owner, "legacy.proposal", "Proposal lapsed: " + p->title, p->distributor_name + " got no answer about showing " + p->title + " again and has made other plans.",
                                     "{\"movie_id\":" + num(p->movie) + ",\"proposal_id\":" + num(p->id) + "}", e);
        }

        /** Now and then an older film is suddenly everywhere. Public, and good for one season. */
        bool viral_moments(StudioContext& ctx, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t now = ctx.now();
            constexpr std::array<const char*, 4> kCauses = {"A scene from the film is shared everywhere.", "Its song is suddenly in every video.", "A line from the film has become a saying.",
                                                            "A new generation has discovered the film."};
            std::vector<std::pair<std::int64_t, std::int64_t>> owners; // studio, films
            {
                Sql q(conn,
                    "SELECT p.lead_company_id,count(*) FROM project p JOIN movie mv ON mv.project_id=p.id JOIN public_release h ON h.movie_id=mv.id JOIN company co ON co.id=p.lead_company_id "
                    "WHERE p.stage='catalogue' AND co.status='active' AND h.audience_score>=? AND h.released_at<=? GROUP BY p.lead_company_id ORDER BY p.lead_company_id;");
                q.i(kViralMinScore).i(now - kViralMinYears * kYear);
                while (q.next()) owners.emplace_back(q.col_i(0), q.col_i(1));
                if (!q.ok()) return q.fail_into(e);
            }
            for (const auto& [owner, films] : owners)
            {
                if (uniform_i64(ctx.rng(), 0, 9'999) >= kViralChanceBp) continue;
                std::int64_t movie = 0, project = 0;
                std::string title;
                {
                    Sql q(conn,
                        "SELECT mv.id,p.id,mv.title FROM project p JOIN movie mv ON mv.project_id=p.id JOIN public_release h ON h.movie_id=mv.id WHERE p.lead_company_id=? AND p.stage='catalogue' "
                        "AND h.audience_score>=? AND h.released_at<=? ORDER BY mv.id LIMIT 1 OFFSET ?;");
                    q.i(owner).i(kViralMinScore).i(now - kViralMinYears * kYear).i(uniform_index(ctx.rng(), static_cast<std::size_t>(films)));
                    if (q.next())
                    {
                        movie = q.col_i(0);
                        project = q.col_i(1);
                        title = q.col_t(2);
                    }
                    if (!q.ok()) return q.fail_into(e);
                }
                const std::int64_t strength = uniform_i64(ctx.rng(), kViralMin, kViralMax);
                const std::string cause = kCauses[uniform_index(ctx.rng(), kCauses.size())];
                if (movie == 0) continue;
                Sql ins(conn, "INSERT INTO viral_moment(movie_id,at_minute,strength,cause,rule_version_id) VALUES(?,?,?,?,?);");
                ins.i(movie).i(now).i(strength).t(cause).i(kRuleRereleases);
                if (!ins.exec(e)) return false;
                if (!ctx.notify_player(owner, "legacy.viral", "Everybody talks about " + title,
                                       cause + " " + title + " would draw more people to cinemas now. The talk fades within " + num(kViralDays / 30) + " months, and a return takes at least " +
                                           num(kMinReleaseLeadDays) + " days to prepare.",
                                       "{\"project_id\":" + num(project) + ",\"movie_id\":" + num(movie) + "}", e))
                {
                    return false;
                }
            }
            return true;
        }

        struct Wish
        {
            std::int64_t movie = 0;
            std::int64_t owner = 0;
            std::int64_t release_at = 0;
            std::int64_t interest = 0;
            std::string reason;
            std::string detail;
        };

        /** The film a distributor would most like to show again in its market, if there is one. */
        bool best_wish(StudioContext& ctx, std::int64_t market, const std::string& market_name, Wish& out, std::string* e)
        {
            out = Wish{};
            SqliteConnection& conn = ctx.conn();
            const std::int64_t now = ctx.now();
            const std::int64_t soon = now + kProposalLeadDays * kDay, late = now + 130 * kDay;
            std::vector<std::pair<std::int64_t, std::int64_t>> ideas; // film, day
            auto collect = [&](Sql& q, auto day_for)
            {
                while (q.next()) ideas.emplace_back(q.col_i(0), day_for(q.col_i(1)));
                return q.ok() ? true : q.fail_into(e);
            };
            for (std::int64_t mark : kAnniversaries)
            {
                const auto months = static_cast<std::int32_t>(-mark * 12);
                Sql q(conn,
                    // Not a join: that would first read the scores of all films there are.
                    "SELECT movie_id,opened_at FROM (SELECT x.movie_id,x.opened_at,x.admissions,(SELECT h.audience_score FROM public_release h WHERE h.movie_id=x.movie_id) AS score "
                    "FROM movie_market_run x WHERE x.market_id=? AND x.kind='original' AND x.opened_at BETWEEN ? AND ?) WHERE score IS NOT NULL ORDER BY score DESC,admissions DESC,movie_id LIMIT 4;");
                q.i(market).i(cal::add_months(soon, months)).i(cal::add_months(late, months));
                if (!collect(q, [&](std::int64_t opened) { return friday_from(cal::add_months(opened, static_cast<std::int32_t>(mark * 12)) - 3 * kDay); })) return false;
            }
            {
                Sql q(conn,
                    "SELECT DISTINCT mv.id,r.release_at FROM release_run r JOIN release_market rm ON rm.run_id=r.id AND rm.market_id=? JOIN franchise_film n ON n.project_id=r.project_id "
                    "JOIN franchise_film x ON x.franchise_id=n.franchise_id AND x.id<>n.id JOIN movie mv ON mv.project_id=x.project_id WHERE r.kind='original' AND r.status='planned' "
                    "AND r.release_at BETWEEN ? AND ? ORDER BY mv.id LIMIT 8;");
                q.i(market).i(soon).i(late);
                if (!collect(q, [&](std::int64_t opens) { return std::max(friday_from(soon), opens - 14 * kDay); })) return false;
            }
            {
                Sql q(conn,
                    "SELECT movie_id,at_minute FROM viral_moment WHERE at_minute>? UNION SELECT an.movie_id,max(ar.finalized_at) FROM award_result ar CROSS JOIN award_nomination an ON an.id=ar.nomination_id "
                    "WHERE ar.finalized_at>? GROUP BY an.movie_id ORDER BY 1 LIMIT 40;");
                q.i(now - 40 * kDay).i(now - 60 * kDay);
                if (!collect(q, [&](std::int64_t) { return friday_from(soon); })) return false;
            }
            {
                std::int64_t shelf = 0;
                Sql n(conn, "SELECT count(*) FROM historical_release WHERE market_id=? AND released_at<=? AND audience_score>=72;");
                n.i(market).i(now - 15 * kYear);
                if (!n.one(shelf, e)) return false;
                const std::int64_t at = shelf > 0 ? uniform_i64(ctx.rng(), 0, shelf - 1) : 0;
                Sql q(conn, "SELECT movie_id,released_at FROM historical_release WHERE market_id=? AND released_at<=? AND audience_score>=72 ORDER BY movie_id LIMIT 3 OFFSET ?;");
                q.i(market).i(now - 15 * kYear).i(at);
                if (!collect(q, [&](std::int64_t) { return friday_from(soon); })) return false;
            }
            std::set<std::int64_t> looked;
            for (const auto& [movie, day] : ideas)
            {
                if (!looked.insert(movie).second || day < now + kProposalLeadDays * kDay || day > now + kMaxReleaseLeadDays * kDay) continue;
                std::int64_t asked = 0;
                {
                    Sql q(conn, "SELECT count(*) FROM rerelease_proposal WHERE movie_id=? AND (status='open' OR (market_id=? AND created_at>?));");
                    q.i(movie).i(market).i(now - kProposalRestDays * kDay);
                    if (!q.one(asked, e)) return false;
                }
                std::optional<Subject> s;
                if (asked > 0 || !load_subject(conn, movie, now, s, e))
                {
                    if (asked > 0) continue;
                    return false;
                }
                if (!s.has_value() || s->active_run || s->film.stage != "catalogue") continue;
                const Print* print = find_print(*s, 0);
                Interest i;
                if (print == nullptr) continue;
                if (!interest_in(conn, *s, *print, market, market_name, day, false, i, e)) return false;
                if (!i.problem.empty() || !i.shown || i.total < kProposalMinInterest || i.total <= out.interest) continue;
                // They write about the strongest reason they can name.
                const InterestReason* why = nullptr;
                for (const InterestReason& r : i.reasons)
                {
                    const bool named = r.code == "anniversary" || r.code == "sequel" || r.code == "award" || r.code == "viral" || r.code == "nostalgia";
                    if (named && (why == nullptr || r.interest_bp > why->interest_bp || why->code == "nostalgia")) why = &r;
                }
                if (why == nullptr) continue;
                out = Wish{movie, s->film.owner_id, day, i.total, why->code, why->detail};
            }
            return true;
        }

        bool propose_returns(StudioContext& ctx, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t now = ctx.now();
            std::map<std::int64_t, MarketFacts> facts;
            std::map<std::int64_t, MarketSize> sizes;
            if (!load_markets(conn, facts, e) || !load_sizes(conn, sizes, e)) return false;
            std::vector<std::string> titles, letters; // one letter a month for the player, however many partners write
            std::string payload;
            for (const auto& [market, size] : sizes)
            {
                if (uniform_i64(ctx.rng(), 0, 99) >= kProposalPct) continue;
                Wish w;
                if (!best_wish(ctx, market, facts.at(market).name, w, e)) return false;
                if (w.movie == 0) continue;
                bool owner_active = false;
                {
                    studio_detail::CompanyInfo owner;
                    if (!studio_detail::load_company(conn, w.owner, owner, e)) return false;
                    owner_active = owner.active;
                }
                if (!owner_active) continue;
                ReturnRequest request;
                request.movie_id = w.movie;
                request.release_at = w.release_at;
                Study s;
                if (!study(conn, w.owner, request, market, now, s, e)) return false;
                if (!s.outlook.problem.empty() || s.outlook.markets.empty() || !s.outlook.markets.front().problem.empty()) continue;
                std::vector<const RereleaseOutlook::Distributor*> willing;
                for (const RereleaseOutlook::Distributor& d : s.outlook.markets.front().distributors)
                {
                    if (d.accepts) willing.push_back(&d);
                }
                if (willing.empty()) continue;
                const RereleaseOutlook::Distributor& d = *willing[uniform_index(ctx.rng(), willing.size())];
                studio_detail::CompanyInfo partner;
                std::int64_t support = 0, cash = 0, scale = 1;
                if (!studio_detail::load_company(conn, d.id, partner, e) || !money_scale(conn, scale, e) ||
                    !tickets_worth(conn, d.id, prepare_tickets(size.annual, d.admissions, false, scale), support, e) ||
                    !pc::available_cash(conn, d.id, partner.currency, cash, e))
                {
                    return false;
                }
                if (cash < 2 * support) continue;
                const std::int64_t expires = now + kProposalDays * kDay;
                Sql ins(conn,
                    "INSERT INTO rerelease_proposal(movie_id,owner_id,distributor_id,market_id,release_at,reason,detail,support_minor,advance_minor,currency_code,created_at,expires_at,status) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,'open');");
                ins.i(w.movie).i(w.owner).i(d.id).i(market).i(w.release_at).t(w.reason).t(w.detail).i(support).i(std::max<std::int64_t>(1, d.cost_minor)).t(partner.currency).i(now).i(expires);
                if (!ins.exec(e)) return false;
                const std::int64_t id = pc::last_insert_id(conn);
                if (!ctx.schedule(expires, kPriorityProposalLapse, kEventProposalLapse, id, "{}", e)) return false;
                if (w.owner == ctx.state().player_company_id)
                {
                    titles.push_back(s.outlook.title);
                    letters.push_back(d.name + " would bring " + s.outlook.title + " back to the cinemas of " + in_sentence(facts.at(market).name) + " on " + date_text(w.release_at) + ", because of " +
                                               reason_label(w.reason) + ". " + w.detail +  " It advances " + money(conn, support, partner.currency) + " for prints and posters and gets it back only out of this return. You keep the film and decide by " +
                                               date_text(expires) + " on the Back Catalogue page.");
                    if (payload.empty()) payload = "{\"movie_id\":" + num(w.movie) + ",\"proposal_id\":" + num(id) + "}";
                    continue;
                }
                // Other studios answer at once, and mostly agree: the partner carries the risk.
                StudioArgs a;
                a.proposal_id = id;
                bool done = false;
                const bool yes = uniform_i64(ctx.rng(), 0, 99) < 80;
                if (yes && !npc_does(ctx, w.owner, StudioAction::AcceptRerelease, a, &done, e)) return false;
                if (!done && !npc_does(ctx, w.owner, StudioAction::DeclineRerelease, a, nullptr, e)) return false;
            }
            if (letters.empty()) return true;
            std::string body;
            for (const std::string& letter : letters) body += (body.empty() ? "" : "\n\n") + letter;
            return ctx.notify_player(ctx.state().player_company_id, "legacy.proposal",
                                     letters.size() == 1U ? "A distributor wants to show " + titles.front() + " again" : num(static_cast<std::int64_t>(letters.size())) + " distributors want to show films of yours again", body,
                                     payload, e);
        }

        bool handle_legacy_monthly(EventContext& ectx, std::string* e)
        {
            StudioContext ctx = StudioContext::for_event(ectx);
            if (!viral_moments(ctx, e) || !propose_returns(ctx, e)) return false;
            return ctx.schedule(cal::start_of_next_month(ctx.now()), kPriorityLegacyMonthly, kEventLegacyMonthly, std::nullopt, "{}", e);
        }
    }

    void register_rerelease_handlers(CareerCalendar& calendar)
    {
        calendar.register_handler(kEventEditionDue, &handle_edition_due);
        calendar.register_handler(kEventLegacyMonthly, &handle_legacy_monthly);
        calendar.register_handler(kEventProposalLapse, &handle_proposal_lapse);
    }

    // =====================================================================
    // Upgrade and new-career setup
    // =====================================================================

    bool ensure_rereleases(SqliteConnection& conn, std::string* error_message)
    {
        if (!conn.execute("BEGIN IMMEDIATE;")) return fail(error_message, conn.last_error());
        auto abort = [&](const std::string& why)
        {
            conn.execute("ROLLBACK;");
            return fail(error_message, "Re-release setup failed: " + why);
        };
        std::string e;
        const std::string config =
            "{\"interest\":{\"classic\":" + num(kInterestClassic) + ",\"new_here\":[" + num(kInterestNewHere) + "," + num(kInterestNewHereFade) + "," + num(kInterestNewHereMin) + "],\"nostalgia_year\":" +
            num(kInterestNostalgiaYear) + ",\"anniversary\":[" + num(kInterestAnniversary) + "," + num(kInterestJubilee) + "],\"sequel\":" + num(kInterestSequel) + ",\"award\":[" + num(kInterestBestFilm) + "," +
            num(kInterestAward) + "],\"viral\":[" + num(kViralMin) + "," + num(kViralMax) + "," + num(kViralDays) + "],\"restored\":" + num(kInterestRestored) + ",\"directors_cut\":" + num(kInterestDirectorsCut) +
            ",\"premium\":" + num(kInterestPremium) + ",\"marathon\":" + num(kInterestMarathon) + ",\"seen_again\":[" + num(kSeenAgainLoss) + "," + num(kSeenAgainDays) + "],\"rest_days\":[" + num(kRestDays) + "," +
            num(kRestedDays) + "],\"range\":[" + num(kInterestMin) + "," + num(kInterestMax) + "]},\"run\":{\"weeks\":" + num(kReturnWeeks) + ",\"marathon_weeks\":" + num(kMarathonWeeks) + ",\"decay_bp\":" +
            num(kReturnDecayBp) + ",\"opinion_weight\":" + num(kReturnWomWeight) + "},\"prepare_tickets\":[" + num(kPrepareBaseTickets) + "," + num(kPreparePer100) + "," + num(kPreparePerMillion) + "," + num(kPrepareMaxTickets) +
            "],\"editions\":{\"restoration\":[" + num(kRestoreTickets) + "," + num(kRestoreDays) + "],\"directors_cut\":[" + num(kCutTickets) + "," + num(kCutDays) + "," + num(kCutFeePct) + "],\"dub\":[" +
            num(kDubTickets) + "," + num(kDubDays) + "," + num(kDubbedLanguageBp) + "]},\"proposal\":{\"days\":" + num(kProposalDays) + ",\"pct\":" + num(kProposalPct) + "},\"judged_again\":false,\"inputs\":\"public_facts\"}";
        Sql ins(conn, "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
        ins.i(kRuleRereleases).t("rereleases").t(kRereleasesVersion).t("provisional").t(core::hash::to_hex64(core::hash::fnv1a64(config))).t(config);
        if (!ins.exec(&e)) return abort(e);
        pc::CareerState state;
        if (!pc::read_career_state(conn, state, &e)) return abort(e);
        bool pending = false;
        if (!event_pending(conn, kEventLegacyMonthly, pending, &e)) return abort(e);
        if (!pending)
        {
            if (!pc::schedule_event(conn, state, state.current_minute, cal::start_of_next_month(state.current_minute), kPriorityLegacyMonthly, kEventLegacyMonthly, std::nullopt, "{}", nullptr, &e) ||
                !pc::write_career_progress(conn, state, &e))
            {
                return abort(e);
            }
        }
        if (!conn.execute("COMMIT;")) return abort(conn.last_error());
        return true;
    }
}
