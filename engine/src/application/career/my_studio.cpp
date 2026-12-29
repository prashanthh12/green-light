#include "my_studio.h"

#include "exchange_rates.h"
#include "film_facts.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../persistence/career/career_queries.h"
#include "../../persistence/career/sql_query.h"

#include <algorithm>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <utility>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    namespace cal = core::calendar;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace rights_detail;

    const std::array<const char*, kRightKinds> kRightKindCodes{{"streaming", "satellite", "music", "merchandise"}};

    std::string amount_words(std::int64_t amount)
    {
        constexpr std::int64_t kBillion = 1'000'000'000, kMillion = 1'000'000;
        const auto words = [](std::int64_t v, std::int64_t unit, const char* name) {
            const std::int64_t tenths = v / (unit / 10);
            return grouped(tenths / 10) + (tenths % 10 == 0 ? std::string() : "." + std::to_string(tenths % 10)) + " " + name;
        };
        if (amount >= kBillion) return words(amount, kBillion, "billion");
        if (amount >= kMillion) return words(amount, kMillion, "million");
        return grouped(amount);
    }

    namespace
    {
        constexpr std::int64_t kDay = cal::kCalMinutesPerDay;
        constexpr std::int64_t kEndingDays = 90;

        /** One row of a list, by the names of its columns. */
        class Row
        {
        public:
            explicit Row(const pc::QueryRow& row)
            {
                for (const auto& [name, value] : row) values_.emplace(name, &value);
            }
            std::int64_t i(const char* name) const
            {
                const auto it = values_.find(name);
                return it == values_.end() ? 0 : it->second->i;
            }
            std::optional<std::int64_t> opt(const char* name) const
            {
                const auto it = values_.find(name);
                if (it == values_.end() || it->second->kind != pc::QueryValue::Kind::Int) return std::nullopt;
                return it->second->i;
            }
            std::string t(const char* name) const
            {
                const auto it = values_.find(name);
                return it == values_.end() ? std::string() : it->second->s;
            }

        private:
            std::map<std::string, const pc::QueryValue*> values_;
        };

        bool for_rows(SqliteConnection& conn, pc::PageRequest request, const std::function<void(const Row&)>& use, std::string* e)
        {
            request.limit = 500;
            for (request.offset = 0;; request.offset += request.limit)
            {
                const pc::QueryPage page = pc::query_page(conn, request);
                if (!page.ok) return fail(e, page.error);
                for (const pc::QueryRow& row : page.rows) use(Row(row));
                if (static_cast<std::int64_t>(page.rows.size()) < request.limit) return true;
            }
        }

        // ------------------------------------------------------------ badges

        struct Record
        {
            std::string kind, market;
            std::int64_t at = 0;
        };

        std::string record_words(const std::string& kind) { return kind == "opening_day" ? "opening day" : kind == "opening_weekend" ? "opening weekend" : "first run"; }

        std::string counted(std::int64_t n, const char* one, const char* many) { return grouped(n) + " " + (n == 1 ? one : many); }

        /** What the public can see of a film, as badges. */
        std::vector<FilmBadge> badges_of(const Row& r, const pc::FilmPlace& stands, const std::vector<Record>& records)
        {
            std::vector<FilmBadge> out;
            const auto add = [&](const char* code, std::string text, std::string detail, std::int64_t at, std::int64_t weight) {
                out.push_back(FilmBadge{code, std::move(text), std::move(detail), at, weight});
            };
            const std::int64_t opened = r.i("opened_at"), ended = r.i("ended_at"), cents = r.i("total_cents");
            const std::int64_t year = stands.year, year_place = stands.year_place, ever_place = stands.ever_place;
            struct Club
            {
                std::int64_t dollars, weight;
            };
            for (const Club& c : {Club{2'000'000'000, 98}, Club{1'000'000'000, 95}, Club{500'000'000, 75}, Club{250'000'000, 60}, Club{100'000'000, 45}})
            {
                if (cents < c.dollars * 100) continue;
                add("club", "$" + amount_words(c.dollars) + " club", "It collected more than $" + amount_words(c.dollars) + " in all countries together.", ended, c.weight);
                break;
            }
            if (ever_place >= 1 && ever_place <= kBadgePlace && stands.ever_films >= kBadgeAmong * 5)
            {
                add("ever", "No. " + std::to_string(ever_place) + " of all time", "By total collection, among " + grouped(stands.ever_films) + " films.", ended, ever_place == 1 ? 100 : 92);
            }
            if (year_place >= 1 && year_place <= kBadgePlace && stands.year_films >= kBadgeAmong)
            {
                add("year", "No. " + std::to_string(year_place) + " of " + std::to_string(year), "By total collection, among " + grouped(stands.year_films) + " films that opened in " + std::to_string(year) + ".", opened,
                    year_place == 1 ? 90 : year_place <= 3 ? 70 : 40);
            }
            const std::string verdict = r.t("verdict");
            if (verdict == "blockbuster") add("verdict", "Blockbuster", "The best verdict a run in cinemas can get.", ended, 85);
            else if (verdict == "hit") add("verdict", "Hit", "It earned clearly more than it cost.", ended, 50);
            if (r.i("best_prize_count") > 0) add("best", r.i("best_prize_count") == 1 ? "Best film prize" : counted(r.i("best_prize_count"), "", "best film prizes"), r.t("best_prizes") + ".", r.i("prized_at"), 88);
            if (const std::int64_t prizes = r.i("prizes"); prizes > 0)
            {
                add("prizes", counted(prizes, "prize", "prizes"), "Out of " + counted(r.i("nominations"), "nomination", "nominations") + ".", r.i("prized_at"), prizes >= 10 ? 72 : 55);
            }
            if (!records.empty())
            {
                std::string which;
                std::set<std::string> said;
                for (const Record& x : records)
                {
                    const std::string one = record_words(x.kind) + " in " + x.market;
                    if (said.insert(one).second && said.size() <= 6) which += (which.empty() ? "" : ", ") + one;
                }
                if (said.size() > 6) which += " and " + std::to_string(said.size() - 6) + " more";
                add("records", counted(static_cast<std::int64_t>(records.size()), "record", "records"), "The largest " + which + " until then.", records.front().at, 65);
            }
            if (r.i("audience_score") >= kLovedScore) add("loved", "Loved by audiences", "Audience score " + std::to_string(r.i("audience_score")) + " of 100.", ended, 52);
            if (r.i("critics") >= kPraisedScore) add("praised", "Praised by critics", "The critics gave it " + std::to_string(r.i("critics")) + " of 100 on average.", r.i("reviewed_at"), 48);
            if (r.i("advance") >= kBadgeAdvance) add("advance", amount_words(r.i("advance")) + " in advance", "More than " + amount_words(r.i("advance")) + " tickets were sold before the first day.", r.i("advance_at"), 58);
            if (r.i("returns") > 0) add("returned", "Back in cinemas", r.i("returns") == 1 ? "It returned to cinemas." : "It returned to cinemas " + std::to_string(r.i("returns")) + " times.", r.i("returned_at"), 30);
            std::stable_sort(out.begin(), out.end(), [](const FilmBadge& a, const FilmBadge& b) { return a.weight > b.weight; });
            return out;
        }

        /** Records that films set, by film: the day, the weekend and the whole run. */
        bool read_records(SqliteConnection& conn, const char* which, std::int64_t id, std::map<std::int64_t, std::vector<Record>>& out, std::string* e)
        {
            const std::string sql = std::string("SELECT x.movie_id,x.kind,mk.name,x.set_at FROM industry_record x JOIN market mk ON mk.id=x.market_id WHERE x.movie_id IN(") + which + ") ORDER BY x.set_at,x.id;";
            Sql q(conn, sql.c_str());
            q.i(id);
            while (q.next()) out[q.col_i(0)].push_back(Record{q.col_t(1), q.col_t(2), q.col_i(3)});
            return q.ok() ? true : q.fail_into(e);
        }

        constexpr const char* kOwnFilms = "SELECT mv.id FROM movie mv JOIN project p ON p.id=mv.project_id WHERE p.lead_company_id=?";

        // ------------------------------------------------------------- goals

        struct GoalPlan
        {
            const char *code, *group, *name, *unit;
            const char *one, *many;             // "%" stands for the number
            std::vector<std::int64_t> targets;
        };

        // Provisional: from six years of two worlds, where a typical studio collected 700 million dollars and one film in ten passed 300 million.
        const std::vector<GoalPlan>& plans()
        {
            constexpr std::int64_t kMillion = 1'000'000, kMillionDollars = 100'000'000;
            static const std::vector<GoalPlan> kPlans = {
                {"released", "films", "Films in cinemas", "count", "% film opened in cinemas", "% films opened in cinemas", {1, 5, 10, 25, 50, 100}},
                {"hits", "films", "Hits", "count", "% hit or blockbuster", "% hits and blockbusters", {1, 3, 10, 25, 50}},
                {"blockbusters", "films", "Blockbusters", "count", "% blockbuster", "% blockbusters", {1, 3, 10, 25}},
                {"streak", "films", "Winning streak", "count", "", "% hits in a row", {2, 3, 5, 8}},
                {"loved", "films", "Loved by audiences", "count", "% film with an audience score of 80 or more", "% films with an audience score of 80 or more", {1, 3, 10, 25}},
                {"praised", "films", "Praised by critics", "count", "% film with 75 or more from the critics", "% films with 75 or more from the critics", {1, 3, 10, 25}},
                {"genres", "films", "All kinds of films", "count", "", "Films in % genres", {3, 6, 10, 15}},
                {"series", "films", "A series of your own", "count", "", "% films in one franchise", {2, 3, 5, 8}},
                {"returns", "films", "Back in cinemas", "count", "% film brought back to cinemas", "% returns to cinemas", {1, 3, 10}},
                {"collection", "box_office", "Total collection", "cents", "", "$% collected by all films together",
                 {10 * kMillionDollars, 100 * kMillionDollars, 500 * kMillionDollars, 1'000 * kMillionDollars, 5'000 * kMillionDollars, 10'000 * kMillionDollars, 25'000 * kMillionDollars}},
                {"biggest", "box_office", "Biggest film", "cents", "", "A film that collected $%",
                 {10 * kMillionDollars, 50 * kMillionDollars, 100 * kMillionDollars, 250 * kMillionDollars, 500 * kMillionDollars, 1'000 * kMillionDollars, 2'000 * kMillionDollars}},
                {"club", "box_office", "The $100 million club", "count", "% film over $100 million", "% films over $100 million", {1, 5, 10, 25, 50}},
                {"tickets", "box_office", "Tickets sold", "count", "", "% tickets in all countries", {kMillion, 10 * kMillion, 50 * kMillion, 100 * kMillion, 500 * kMillion, 1'000 * kMillion}},
                {"countries", "box_office", "Around the world", "count", "", "A film shown in % countries", {5, 10, 15, 19}},
                {"records", "box_office", "Records", "count", "% box office record", "% box office records", {1, 5, 10, 25}},
                {"nominations", "awards", "Nominations", "count", "% nomination", "% nominations", {1, 10, 25, 50, 100}},
                {"prizes", "awards", "Prizes", "count", "% prize", "% prizes", {1, 5, 10, 25, 50, 100}},
                {"best_film", "awards", "Best film", "count", "% prize for the best film", "% prizes for the best film", {1, 3, 5, 10}},
                {"night", "awards", "A great night", "count", "", "% prizes at one ceremony", {2, 4, 6}},
                {"place", "standing", "Place of the year", "place", "No. 1 of a year", "No. % of a year or better", {20, 10, 5, 3, 1}},
                {"top_ten", "standing", "Among the ten best", "count", "% year among the ten best studios", "% years among the ten best studios", {1, 3, 5, 10}},
                {"reputation", "standing", "Reputation", "points", "", "A reputation of % of 100", {2'500, 4'000, 5'500, 7'000, 8'500}},
                {"rights_sold", "rights", "Rights sold", "count", "% agreement signed", "% agreements signed", {1, 10, 25, 50, 100}},
                {"rights_income", "rights", "Income from rights", "cents", "", "$% paid for your rights", {kMillionDollars, 10 * kMillionDollars, 50 * kMillionDollars, 100 * kMillionDollars, 500 * kMillionDollars}},
                {"companies", "rights", "Companies of your own", "count", "% company founded", "% companies founded", {1, 2, 3, 4}},
            };
            return kPlans;
        }

        /** Something that brought the studio closer to a goal. */
        struct Step
        {
            std::int64_t at = 0;                // kRunning: a film that is still in cinemas
            std::int64_t amount = 0;            // added, or how far it got by itself
            std::int64_t movie = 0;
        };
        constexpr std::int64_t kRunning = std::numeric_limits<std::int64_t>::max();

        enum class Counting : std::uint8_t { Sum, Best, Lowest };

        std::string level_text(const GoalPlan& p, std::int64_t target)
        {
            const std::string unit = p.unit;
            const std::string number = unit == "cents" ? amount_words(target / 100) : unit == "points" ? std::to_string(target / 100) : amount_words(target);
            std::string text = target == 1 && *p.one != '\0' ? p.one : p.many;
            if (const std::size_t at = text.find('%'); at != std::string::npos) text.replace(at, 1, number);
            return text;
        }

        class Goals
        {
        public:
            Goals(std::vector<StudioGoal>& out, const std::map<std::int64_t, std::string>& titles) : out_(out), titles_(titles) {}

            void add(const std::string& code, std::vector<Step> steps, Counting counting = Counting::Sum, std::int64_t most = 0)
            {
                const auto plan = std::find_if(plans().begin(), plans().end(), [&](const GoalPlan& p) { return code == p.code; });
                if (plan == plans().end()) return;
                std::stable_sort(steps.begin(), steps.end(), [](const Step& a, const Step& b) { return a.at < b.at; });
                StudioGoal g{plan->code, plan->group, plan->name, plan->unit, 0, {}};
                for (const std::int64_t target : plan->targets)
                {
                    if (most > 0 && target > most) break;
                    g.levels.push_back(GoalLevel{target, level_text(*plan, target), false, std::nullopt, 0, {}});
                }
                for (const Step& s : steps)
                {
                    if (counting == Counting::Sum) g.value += s.amount;
                    else if (counting == Counting::Best) g.value = std::max(g.value, s.amount);
                    else g.value = g.value == 0 ? s.amount : std::min(g.value, s.amount);
                    for (GoalLevel& l : g.levels)
                    {
                        if (l.reached || (counting == Counting::Lowest ? g.value > l.target : g.value < l.target)) continue;
                        l.reached = true;
                        if (s.at != kRunning) l.reached_at = s.at;
                        l.movie_id = s.movie;
                        if (const auto t = titles_.find(s.movie); t != titles_.end()) l.title = t->second;
                    }
                }
                out_.push_back(std::move(g));
            }

        private:
            std::vector<StudioGoal>& out_;
            const std::map<std::int64_t, std::string>& titles_;
        };

        /** Steps from a statement with the columns day, amount and film. */
        bool read_steps(SqliteConnection& conn, const std::string& sql, std::int64_t player, std::vector<Step>& out, std::string* e)
        {
            Sql q(conn, sql.c_str());
            q.i(player);
            while (q.next()) out.push_back(Step{q.col_i(0), q.col_i(1), q.col_i(2)});
            return q.ok() ? true : q.fail_into(e);
        }

        bool add_goals(SqliteConnection& conn, std::int64_t player, MyStudio& out, std::string* e)
        {
            const std::string own = "(SELECT mv.id FROM movie mv JOIN project p ON p.id=mv.project_id WHERE p.lead_company_id=?)";
            std::map<std::int64_t, std::string> titles;
            for (const StudioFilm& f : out.films) titles[f.movie_id] = f.title;
            Goals goals(out.goals, titles);

            // What films collected. A run that is over counts from the day it ended, one that is still on is worth what it sold so far.
            std::vector<Step> collected, sold;
            {
                Sql q(conn, ("SELECT k.counted_at,k.dollar_cents,k.admissions,k.movie_id FROM run_collection k WHERE k.movie_id IN" + own + " ORDER BY k.counted_at,k.id;").c_str());
                q.i(player);
                while (q.next())
                {
                    collected.push_back(Step{q.col_i(0), q.col_i(1), q.col_i(3)});
                    sold.push_back(Step{q.col_i(0), q.col_i(2), q.col_i(3)});
                }
                if (!q.ok()) return q.fail_into(e);
            }
            std::map<std::int64_t, std::int64_t> cents, people;
            std::vector<Step> biggest, club;
            for (const Step& s : collected)
            {
                std::int64_t& sum = cents[s.movie];
                if (sum < kClubCents && sum + s.amount >= kClubCents) club.push_back(Step{s.at, 1, s.movie});
                sum += s.amount;
                biggest.push_back(Step{s.at, sum, s.movie});
            }
            for (const Step& s : sold) people[s.movie] += s.amount;
            for (const StudioFilm& f : out.films)
            {
                const std::int64_t before = cents[f.movie_id];
                if (f.total_cents > before)
                {
                    collected.push_back(Step{kRunning, f.total_cents - before, f.movie_id});
                    biggest.push_back(Step{kRunning, f.total_cents, f.movie_id});
                    if (before < kClubCents && f.total_cents >= kClubCents) club.push_back(Step{kRunning, 1, f.movie_id});
                }
                if (f.admissions > people[f.movie_id]) sold.push_back(Step{kRunning, f.admissions - people[f.movie_id], f.movie_id});
            }

            std::vector<Step> opened, countries, genres;
            {
                std::vector<const StudioFilm*> by_day;
                for (const StudioFilm& f : out.films) by_day.push_back(&f);
                std::stable_sort(by_day.begin(), by_day.end(), [](const StudioFilm* a, const StudioFilm* b) { return a->opened_at < b->opened_at; });
                std::set<std::string> kinds;
                for (const StudioFilm* f : by_day)
                {
                    opened.push_back(Step{f->opened_at, 1, f->movie_id});
                    countries.push_back(Step{f->opened_at, f->countries, f->movie_id});
                    for (const std::string& g : {f->genre, f->second_genre})
                    {
                        if (!g.empty() && kinds.insert(g).second) genres.push_back(Step{f->opened_at, 1, f->movie_id});
                    }
                }
            }
            std::vector<Step> hits, blockbusters, streak;
            {
                std::int64_t row = 0;
                Sql q(conn, "SELECT ended_at,verdict,movie_id FROM release_run WHERE producer_id=? AND kind='original' AND status='completed' AND verdict IS NOT NULL ORDER BY ended_at,id;");
                q.i(player);
                while (q.next())
                {
                    const std::string verdict = q.col_t(1);
                    const bool good = verdict == "hit" || verdict == "blockbuster";
                    row = good ? row + 1 : 0;
                    if (good) hits.push_back(Step{q.col_i(0), 1, q.col_i(2)});
                    if (verdict == "blockbuster") blockbusters.push_back(Step{q.col_i(0), 1, q.col_i(2)});
                    if (row >= 2) streak.push_back(Step{q.col_i(0), row, q.col_i(2)});
                }
                if (!q.ok()) return q.fail_into(e);
            }
            std::vector<Step> loved, praised, series, returns, records, nominated, prizes, best_film, night, places, top_ten, reputation, deals, companies;
            const std::string loved_sql = "SELECT completed_at,1,movie_id FROM film_result WHERE audience_score>=" + std::to_string(kLovedScore) + " AND movie_id IN" + own + ";";
            const std::string praised_sql = "SELECT max(published_at),1,movie_id FROM press_review WHERE movie_id IN" + own + " GROUP BY movie_id HAVING CAST(avg(score) AS INTEGER)>=" + std::to_string(kPraisedScore) + ";";
            const std::string series_sql =
                "SELECT r.release_at,rank() OVER (PARTITION BY x.franchise_id ORDER BY r.release_at,r.id),r.movie_id FROM franchise f JOIN franchise_film x ON x.franchise_id=f.id JOIN release_run r ON r.project_id=x.project_id "
                "AND r.kind='original' AND r.status IN('playing','completed') WHERE f.owner_id=?;";
            const std::string won = "FROM award_nomination n JOIN award_result ar ON ar.nomination_id=n.id JOIN award_category c ON c.id=n.category_id WHERE n.movie_id IN" + own;
            if (!read_steps(conn, loved_sql, player, loved, e) || !read_steps(conn, praised_sql, player, praised, e) || !read_steps(conn, series_sql, player, series, e) ||
                !read_steps(conn, "SELECT release_at,1,movie_id FROM release_run WHERE producer_id=? AND kind='re_release' AND status IN('playing','completed');", player, returns, e) ||
                !read_steps(conn, "SELECT x.set_at,1,x.movie_id FROM industry_record x WHERE x.movie_id IN" + own + ";", player, records, e) ||
                !read_steps(conn, "SELECT n.nominated_at,1,n.movie_id FROM award_nomination n JOIN award_category c ON c.id=n.category_id WHERE c.code<>'jury_prize' AND n.movie_id IN" + own + ";", player, nominated, e) ||
                !read_steps(conn, "SELECT ar.finalized_at,1,n.movie_id " + won + " ORDER BY ar.finalized_at,ar.category_id;", player, prizes, e) ||
                !read_steps(conn, "SELECT ar.finalized_at,1,n.movie_id " + won + " AND c.code IN('best_film','grand_prize') ORDER BY ar.finalized_at,ar.category_id;", player, best_film, e) ||
                !read_steps(conn, "SELECT max(ar.finalized_at),count(*),CASE WHEN count(DISTINCT n.movie_id)=1 THEN n.movie_id ELSE 0 END " + won + " GROUP BY c.award_event_id;", player, night, e) ||
                !read_steps(conn, "SELECT at_minute,after_rating,0 FROM reputation_history WHERE company_id=? ORDER BY at_minute,id;", player, reputation, e) ||
                !read_steps(conn, "SELECT signed_at,1,movie_id FROM rights_grant WHERE grantor_id=?1 AND state<>'draft' UNION ALL SELECT signed_at,1,movie_id FROM ancillary_grant WHERE grantor_id=?1 AND state<>'draft';", player, deals, e) ||
                !read_steps(conn, "SELECT founded_at,1,0 FROM ownership WHERE owner_id=? ORDER BY founded_at,id;", player, companies, e))
            {
                return false;
            }
            {
                Sql q(conn, "SELECT y.year,y.place,y.admissions,z.studios FROM studio_year y JOIN (SELECT year,count(*) AS studios FROM studio_year GROUP BY year) z ON z.year=y.year WHERE y.company_id=? ORDER BY y.year;");
                q.i(player);
                while (q.next())
                {
                    // A year without a film in cinemas is no place, and in a small world the last of seven is not "among the ten best".
                    if (q.col_i(2) == 0 || q.col_i(1) * 2 > q.col_i(3)) continue;
                    const std::int64_t at = cal::minute_from_date(cal::CivilDate{static_cast<std::int32_t>(q.col_i(0)) + 1, 1U, 1U});
                    places.push_back(Step{at, q.col_i(1), 0});
                    if (q.col_i(1) <= 10) top_ten.push_back(Step{at, 1, 0});
                }
                if (!q.ok()) return q.fail_into(e);
            }
            {
                // The studio began with a reputation, before anything was written down.
                std::int64_t first = 0;
                Sql q(conn, "SELECT COALESCE((SELECT h.before_rating FROM reputation_history h WHERE h.company_id=c.id ORDER BY h.at_minute,h.id LIMIT 1),c.reputation) FROM company c WHERE c.id=?;");
                q.i(player);
                if (!q.one(first, e)) return false;
                reputation.insert(reputation.begin(), Step{0, first, 0});
            }
            std::vector<Step> income;
            {
                // In dollars at the rate of the day it was paid; a career without rates has one that never changes.
                std::int64_t unit = 100, usual = kOneDollarMicro;
                MoneyByMarket money;
                if (!load_market_money(conn, money, e)) return false;
                for (const auto& entry : money)
                {
                    if (entry.second.currency != out.currency) continue;
                    unit = entry.second.unit;
                    usual = entry.second.per_dollar_micro;
                    break;
                }
                Sql q(conn,
                    "SELECT x.paid_at,x.amount_minor,x.movie_id,(SELECT v.per_dollar_micro FROM exchange_rate v WHERE v.currency_code=x.currency_code AND v.at_minute<=x.paid_at ORDER BY v.at_minute DESC LIMIT 1) FROM "
                    "(SELECT k.paid_at,k.amount_minor,g.movie_id,g.currency_code FROM license_payment k JOIN rights_grant g ON g.id=k.grant_id WHERE g.grantor_id=?1 AND +k.state='paid' "
                    "UNION ALL SELECT k.paid_at,k.amount_minor,g.movie_id,g.currency_code FROM ancillary_payment k JOIN ancillary_grant g ON g.id=k.grant_id WHERE g.grantor_id=?1 AND +k.state='paid') x ORDER BY x.paid_at;");
                q.i(player);
                while (q.next())
                {
                    const std::int64_t rate = q.col_null(3) ? usual : q.col_i(3);
                    const double dollars = static_cast<double>(q.col_i(1)) / static_cast<double>(unit) * static_cast<double>(kOneDollarMicro) / static_cast<double>(std::max<std::int64_t>(1, rate));
                    income.push_back(Step{q.col_i(0), static_cast<std::int64_t>(dollars * 100.0), q.col_i(2)});
                }
                if (!q.ok()) return q.fail_into(e);
            }
            std::int64_t all_countries = 0;
            if (!conn.query_int64("SELECT count(*) FROM market;", all_countries)) return fail(e, conn.last_error());

            goals.add("released", std::move(opened));
            goals.add("hits", std::move(hits));
            goals.add("blockbusters", std::move(blockbusters));
            goals.add("streak", std::move(streak), Counting::Best);
            goals.add("loved", std::move(loved));
            goals.add("praised", std::move(praised));
            goals.add("genres", std::move(genres));
            goals.add("series", std::move(series), Counting::Best);
            goals.add("returns", std::move(returns));
            goals.add("collection", std::move(collected));
            goals.add("biggest", std::move(biggest), Counting::Best);
            goals.add("club", std::move(club));
            goals.add("tickets", std::move(sold));
            goals.add("countries", std::move(countries), Counting::Best, all_countries);
            goals.add("records", std::move(records));
            goals.add("nominations", std::move(nominated));
            goals.add("prizes", std::move(prizes));
            goals.add("best_film", std::move(best_film));
            goals.add("night", std::move(night), Counting::Best);
            goals.add("place", std::move(places), Counting::Lowest);
            goals.add("top_ten", std::move(top_ten));
            goals.add("reputation", std::move(reputation), Counting::Best);
            goals.add("rights_sold", std::move(deals));
            goals.add("rights_income", std::move(income));
            goals.add("companies", std::move(companies));
            return true;
        }

        // ------------------------------------------------------------ rights

        std::size_t right_index(const std::string& kind)
        {
            for (std::size_t i = 0; i < kRightKinds; ++i)
            {
                if (kind == kRightKindCodes[i]) return i;
            }
            return kRightKinds;
        }

        bool add_rights(SqliteConnection& conn, std::int64_t player, std::int64_t now, MyStudio& out, std::string* e)
        {
            std::map<std::int64_t, std::size_t> place;
            {
                Sql q(conn, "SELECT mv.id,mv.project_id,mv.title,mv.genre_code,mv.created_at FROM project p JOIN movie mv ON mv.project_id=p.id WHERE p.lead_company_id=? AND p.stage<>'cancelled' ORDER BY mv.created_at DESC,mv.id DESC;");
                q.i(player);
                while (q.next())
                {
                    RightsFilm f;
                    f.movie_id = q.col_i(0);
                    f.project_id = q.col_i(1);
                    f.title = q.col_t(2);
                    f.genre = q.col_t(3);
                    f.finished_at = q.col_i(4);
                    place[f.movie_id] = out.rights.size();
                    out.rights.push_back(std::move(f));
                }
                if (!q.ok()) return q.fail_into(e);
            }
            struct Grant
            {
                std::int64_t movie = 0;
                std::size_t kind = 0;
                bool live = false;
            };
            // The agreement that ends next speaks for a right; ended ones only when nothing runs any more.
            const std::string grants =
                "SELECT g.id,g.movie_id,'streaming' AS kind,co.name,g.starts_at,g.ends_at,g.state,(SELECT group_concat(m.market_id) FROM rights_market m WHERE m.grant_id=g.id) FROM rights_grant g JOIN company co ON co.id=g.grantee_id "
                "WHERE g.grantor_id=?1 AND g.state<>'draft' UNION ALL SELECT g.id,g.movie_id,g.kind,co.name,g.starts_at,g.ends_at,g.state,(SELECT group_concat(m.market_id) FROM ancillary_market m WHERE m.grant_id=g.id) "
                "FROM ancillary_grant g JOIN company co ON co.id=g.grantee_id WHERE g.grantor_id=?1 AND g.state<>'draft' AND g.kind<>'remake' ORDER BY 6,1;";
            std::map<std::pair<std::int64_t, std::size_t>, std::set<std::string>> where, who;
            {
                Sql q(conn, grants.c_str());
                q.i(player);
                while (q.next())
                {
                    ++out.sum.signed_ever;
                    const auto at = place.find(q.col_i(1));
                    const std::size_t kind = right_index(q.col_t(2));
                    if (at == place.end() || kind == kRightKinds) continue;
                    FilmRight& r = out.rights[at->second].rights[kind];
                    const std::string holder = q.col_t(3), state = q.col_t(6);
                    if (state == "ended" || state == "expired") // a streaming licence expires, everything else ends
                    {
                        if (r.deals == 0)
                        {
                            r.state = "ended";
                            r.holders = holder;
                            r.starts_at = q.col_i(4);
                            r.until_at = q.col_i(5);
                        }
                        continue;
                    }
                    const auto key = std::make_pair(at->first, kind);
                    if (r.deals == 0)
                    {
                        r.holders.clear();
                        r.starts_at = q.col_i(4);
                        r.until_at = q.col_i(5);
                        r.state = "signed";
                    }
                    if (state != "signed") r.state = "active";
                    ++r.deals;
                    ++out.sum.running;
                    if (q.col_i(5) <= now + kEndingDays * kDay) ++out.sum.ending;
                    if (who[key].insert(holder).second) r.holders += (r.holders.empty() ? "" : ", ") + holder;
                    std::string markets = q.col_t(7), one;
                    for (const char c : markets + ",")
                    {
                        if (c != ',') one += c;
                        else if (!one.empty())
                        {
                            where[key].insert(one);
                            one.clear();
                        }
                    }
                    r.countries = static_cast<std::int64_t>(where[key].size());
                }
                if (!q.ok()) return q.fail_into(e);
            }
            {
                Sql q(conn,
                    "SELECT n.movie_id,'streaming',n.awaiting='producer' FROM license_negotiation n WHERE n.producer_id=?1 AND n.status='open' AND EXISTS(SELECT 1 FROM license_offer o WHERE o.negotiation_id=n.id) "
                    "UNION ALL SELECT t.movie_id,t.kind,t.awaiting='seller' FROM ancillary_talk t WHERE t.seller_id=?1 AND t.status='open' AND EXISTS(SELECT 1 FROM ancillary_offer o WHERE o.talk_id=t.id);");
                q.i(player);
                while (q.next())
                {
                    const auto at = place.find(q.col_i(0));
                    const std::size_t kind = right_index(q.col_t(1));
                    if (at == place.end() || kind == kRightKinds) continue;
                    FilmRight& r = out.rights[at->second].rights[kind];
                    const bool waits = q.col_i(2) != 0;
                    if (waits)
                    {
                        ++r.offers;
                        ++out.sum.offers;
                    }
                    if (r.deals == 0 && r.state != "offer") r.state = waits ? "offer" : "talks";
                }
                if (!q.ok()) return q.fail_into(e);
            }
            {
                const std::int64_t year = cal::minute_from_date(cal::CivilDate{cal::date_from_minute(now).year, 1U, 1U});
                std::map<std::int64_t, std::int64_t> years;
                Sql q(conn,
                    "SELECT g.movie_id,'streaming',k.state='paid',COALESCE(k.paid_at,k.due_at),k.amount_minor FROM license_payment k JOIN rights_grant g ON g.id=k.grant_id WHERE g.grantor_id=?1 "
                    "UNION ALL SELECT g.movie_id,g.kind,k.state='paid',COALESCE(k.paid_at,k.due_at),k.amount_minor FROM ancillary_payment k JOIN ancillary_grant g ON g.id=k.grant_id WHERE g.grantor_id=?1 AND g.kind<>'remake';");
                q.i(player);
                while (q.next())
                {
                    const std::size_t kind = right_index(q.col_t(1));
                    const std::int64_t amount = q.col_i(4);
                    if (kind == kRightKinds) continue;
                    if (q.col_i(2) == 0)
                    {
                        out.sum.coming_minor += amount;
                        continue;
                    }
                    out.sum.earned_minor[kind] += amount;
                    if (q.col_i(3) >= year) out.sum.year_minor += amount;
                    years[cal::date_from_minute(q.col_i(3)).year] += amount;
                    if (const auto at = place.find(q.col_i(0)); at != place.end()) out.rights[at->second].rights[kind].earned_minor += amount;
                }
                if (!q.ok()) return q.fail_into(e);
                out.sum.years.assign(years.begin(), years.end());
            }
            return true;
        }
    }

    bool film_badges(SqliteConnection& conn, std::int64_t movie_id, std::vector<FilmBadge>& out, std::string* error_message)
    {
        out.clear();
        std::map<std::int64_t, std::vector<Record>> records;
        std::map<std::int64_t, pc::FilmPlace> places;
        if (!read_records(conn, "?", movie_id, records, error_message) || !pc::read_film_places(conn, places, error_message)) return false;
        pc::PageRequest request;
        request.kind = "studio_films";
        request.role = "film";
        request.entity_id = movie_id;
        return for_rows(conn, request, [&](const Row& r) { out = badges_of(r, places[movie_id], records[movie_id]); }, error_message);
    }

    bool my_studio(SqliteConnection& conn, std::int64_t player, std::int64_t now, MyStudio& out, std::string* error_message)
    {
        out = {};
        {
            Sql q(conn, "SELECT operating_currency FROM company WHERE id=?;");
            q.i(player);
            if (q.next()) out.currency = q.col_t(0);
            if (!q.ok()) return q.fail_into(error_message);
        }
        std::map<std::int64_t, std::vector<Record>> records;
        std::map<std::int64_t, pc::FilmPlace> places;
        if (!read_records(conn, kOwnFilms, player, records, error_message) || !pc::read_film_places(conn, places, error_message)) return false;
        pc::PageRequest request;
        request.kind = "studio_films";
        request.entity_id = player;
        const auto add = [&](const Row& r) {
            StudioFilm f;
            f.movie_id = r.i("movie_id");
            f.project_id = r.i("project_id");
            f.run_id = r.i("run_id");
            f.title = r.t("title");
            f.genre = r.t("genre");
            f.second_genre = r.t("second_genre");
            f.genre_name = r.t("genre_name");
            f.franchise = r.t("franchise_name");
            f.opened_at = r.i("opened_at");
            const pc::FilmPlace& stands = places[f.movie_id];
            f.year = stands.year;
            f.year_place = stands.year_place;
            f.year_films = stands.year_films;
            f.playing = r.i("playing") != 0 || r.i("back_now") != 0;
            f.total_minor = r.i("total_minor");
            f.total_cents = r.i("total_cents");
            f.admissions = r.i("admissions");
            f.countries = r.i("countries");
            f.audience_score = r.opt("audience_score");
            f.critics = r.opt("critics");
            f.verdict = r.t("verdict");
            f.nominations = r.i("nominations");
            f.prizes = r.i("prizes");
            f.returns = r.i("returns");
            f.badges = badges_of(r, stands, records[f.movie_id]);
            out.films.push_back(std::move(f));
        };
        return for_rows(conn, request, add, error_message) && add_goals(conn, player, out, error_message) && add_rights(conn, player, now, out, error_message);
    }
}
