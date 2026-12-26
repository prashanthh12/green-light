#include "cinebook.h"

#include "businesses.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/hash/fnv1a.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"

#include <algorithm>
#include <map>
#include <optional>
#include <utility>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;

    namespace
    {
        namespace cal = core::calendar;
        constexpr std::int64_t kDay = cal::kCalMinutesPerDay;

        std::string num(std::int64_t v) { return std::to_string(v); }
        OpResult from_error(const std::string& why) { return OpResult::error("failed", why); }
        bool fail(std::string* error_message, const std::string& why)
        {
            if (error_message != nullptr) *error_message = why;
            return false;
        }

        /** Whether a chain is bold or careful about a film: the same answer every time it is asked. */
        std::int64_t chain_mood_bp(std::int64_t circuit_id, std::int64_t run_id)
        {
            const std::uint64_t h = core::hash::fnv1a64("extra_shows:" + num(circuit_id) + ":" + num(run_id));
            return static_cast<std::int64_t>((h >> 16U) % static_cast<std::uint64_t>(2 * kChainMoodBp + 1)) - kChainMoodBp;
        }

        bool insert_request(SqliteConnection& conn, std::int64_t run_id, std::int64_t market_id, std::int64_t company_id, std::int64_t now, std::string* e)
        {
            Sql ins(conn, "INSERT INTO extra_show_request(run_id,market_id,company_id,asked_at,status,rule_version_id) VALUES(?,?,?,?,'asked',?);");
            ins.i(run_id).i(market_id).i(company_id).i(now).i(kRuleCineBook);
            return ins.exec(e);
        }

        /** When a studio last asked here, and whether the cinemas still owe an answer. */
        bool last_request(SqliteConnection& conn, std::int64_t run_id, std::int64_t market_id, std::optional<std::int64_t>& asked_at, bool& open, std::string* e)
        {
            asked_at.reset();
            open = false;
            Sql q(conn, "SELECT asked_at,status='asked' FROM extra_show_request WHERE run_id=? AND market_id=? ORDER BY asked_at DESC,id DESC LIMIT 1;");
            q.i(run_id).i(market_id);
            if (q.next())
            {
                asked_at = q.col_i(0);
                open = q.col_i(1) != 0;
            }
            return q.ok() ? true : q.fail_into(e);
        }

        /** The first moment a studio may ask again: a full two days after the day it asked. */
        std::int64_t may_ask_from(std::int64_t asked_at) { return cal::start_of_day(asked_at) + kAskAgainDays * kDay; }
    }

    // =====================================================================
    // Asking
    // =====================================================================

    OpResult op_ask_extra_shows(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, std::int64_t market_id)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        studio_detail::ProjectInfo p;
        if (!studio_detail::load_film_project(conn, project_id, p, &e)) return from_error(e);
        if (p.id == 0) return OpResult::error("not_found", "Project not found.");
        if (p.company_id != actor) return OpResult::error("not_owner", "This project belongs to another studio.");
        struct Place
        {
            std::int64_t market_id;
            std::string name;
        };
        std::int64_t run_id = 0;
        std::vector<Place> places;
        {
            Sql q(conn,
                "SELECT r.id,rm.market_id,m.name FROM release_run r JOIN release_market rm ON rm.run_id=r.id JOIN market m ON m.id=rm.market_id "
                "WHERE r.project_id=? AND r.status IN('booking','playing') AND rm.status IN('booking','playing') ORDER BY rm.market_id;");
            q.i(project_id);
            while (q.next())
            {
                run_id = q.col_i(0);
                places.push_back(Place{q.col_i(1), q.col_t(2)});
            }
            if (!q.ok()) return from_error(q.error());
        }
        if (places.empty()) return OpResult::error("invalid_stage", "Tickets for this film are not on sale.");
        if (market_id != 0)
        {
            places.erase(std::remove_if(places.begin(), places.end(), [&](const Place& x) { return x.market_id != market_id; }), places.end());
            if (places.empty()) return OpResult::error("not_found", "Tickets for this film are not on sale in that country.");
        }
        std::string waiting;
        std::int64_t asked = 0;
        for (const Place& x : places)
        {
            std::optional<std::int64_t> before;
            bool open = false;
            if (!last_request(conn, run_id, x.market_id, before, open, &e)) return from_error(e);
            if (open)
            {
                waiting = "The cinemas in " + x.name + " answer tomorrow morning.";
                continue;
            }
            if (before.has_value() && ctx.now() < may_ask_from(*before))
            {
                waiting = "You asked the cinemas in " + x.name + " a moment ago. Ask again from " + cal::format_date(cal::date_from_minute(may_ask_from(*before))) + ".";
                continue;
            }
            if (!insert_request(conn, run_id, x.market_id, actor, ctx.now(), &e)) return from_error(e);
            ++asked;
        }
        if (asked == 0) return OpResult::error("invalid_command", waiting);
        return OpResult::success(run_id);
    }

    bool npc_ask_extra_shows(SqliteConnection& conn, std::int64_t run_id, std::int64_t market_id, std::int64_t company_id, std::int64_t today, std::string* e)
    {
        std::optional<std::int64_t> before;
        bool open = false;
        if (!last_request(conn, run_id, market_id, before, open, e)) return false;
        if (open || (before.has_value() && today < may_ask_from(*before))) return true;
        return insert_request(conn, run_id, market_id, company_id, today, e);
    }

    // =====================================================================
    // Answers
    // =====================================================================

    bool extra_shows_between(SqliteConnection& conn, std::int64_t run_id, std::int64_t contract_id, std::int64_t from, std::int64_t to, ExtraByDay& out,
                             std::string* e)
    {
        out.clear();
        Sql q(conn,
            "SELECT x.day,x.format,sum(min(x.halls,p.screens)*x.per_hall),sum(min(x.halls,p.screens)*x.per_hall*(p.seats_per_day/p.shows_per_day)) "
            "FROM exhibition_agreement a CROSS JOIN extra_show x ON x.agreement_id=a.id AND x.day BETWEEN ? AND ? "
            "CROSS JOIN programme_week p ON p.agreement_id=a.id AND p.format=x.format AND p.shows_per_day>0 "
            " AND p.week_start=(SELECT max(w.week_start) FROM programme_week w WHERE w.agreement_id=a.id AND w.week_start<=x.day) "
            "WHERE a.run_id=? AND a.contract_id=? GROUP BY x.day,x.format ORDER BY x.day,x.format;");
        q.i(from).i(to).i(run_id).i(contract_id);
        while (q.next()) out[{q.col_i(0), q.col_t(1)}] = ExtraSeats{q.col_i(2), q.col_i(3)};
        return q.ok() ? true : q.fail_into(e);
    }

    namespace
    {
        struct ShowDay
        {
            std::int64_t day;
            std::string format;
            std::int64_t course_bp;
        };

        struct Agreement
        {
            std::int64_t id;
            std::int64_t circuit_id;
            std::int64_t halls_early; // most halls the chain opens early or late on one day
            bool own;                 // it belongs to the studio that made the film (T7.4)
        };

        struct Outcome
        {
            std::int64_t shows = 0;
            std::int64_t seats = 0;
            bool wants = false;   // at least one day was full enough
            bool no_halls = false;
            bool already = false;
            bool plays = false;   // the chain shows the film on at least one of the days
        };

        /** How many halls of a chain are open early and late on a day, for all films together. */
        using HallsInUse = std::map<std::pair<std::int64_t, std::int64_t>, std::int64_t>; // by circuit and day

        bool load_halls_in_use(SqliteConnection& conn, std::int64_t from, std::int64_t to, HallsInUse& out, std::string* e)
        {
            Sql q(conn,
                "SELECT g.circuit_id,x.day,sum(x.halls) FROM extra_show x JOIN exhibition_agreement g ON g.id=x.agreement_id WHERE x.day BETWEEN ? AND ? "
                "GROUP BY g.circuit_id,x.day;");
            q.i(from).i(to);
            while (q.next()) out[{q.col_i(0), q.col_i(1)}] = q.col_i(2);
            return q.ok() ? true : q.fail_into(e);
        }

        /** One chain looks at every day on sale and opens what it can. */
        bool chain_answers(SqliteConnection& conn, const Agreement& a, std::int64_t run_id, std::int64_t reputation, const std::vector<ShowDay>& days,
                           std::int64_t request_id, HallsInUse& in_use, std::set<std::int64_t>& on_days, Outcome& out, std::string* e)
        {
            const std::int64_t wanted = extra_shows_wanted_bp(a.own ? -kChainMoodBp : chain_mood_bp(a.circuit_id, run_id), reputation);
            for (const ShowDay& d : days)
            {
                std::int64_t screens = 0, seats_a_show = 0;
                {
                    Sql q(conn,
                        "SELECT screens,seats_per_day/shows_per_day FROM programme_week WHERE agreement_id=?1 AND format=?2 AND shows_per_day>0 "
                        "AND week_start=(SELECT max(week_start) FROM programme_week WHERE agreement_id=?1 AND week_start<=?3);");
                    q.i(a.id).t(d.format).i(d.day);
                    if (q.next())
                    {
                        screens = q.col_i(0);
                        seats_a_show = q.col_i(1);
                    }
                    if (!q.ok()) return q.fail_into(e);
                }
                if (screens <= 0) continue;
                out.plays = true;
                const std::int64_t per_hall = extra_per_hall(d.course_bp, wanted);
                if (per_hall == 0) continue;
                out.wants = true;
                std::int64_t booked = 0, had_halls = 0, had_per_hall = 0;
                {
                    Sql q(conn, "SELECT halls,per_hall FROM extra_show WHERE agreement_id=? AND day=? AND format=?;");
                    q.i(a.id).i(d.day).t(d.format);
                    if (q.next())
                    {
                        booked = q.col_i(0);
                        had_halls = std::min(booked, screens);
                        had_per_hall = q.col_i(1);
                    }
                    if (!q.ok()) return q.fail_into(e);
                }
                std::int64_t& open_that_day = in_use[{a.circuit_id, d.day}];
                const std::int64_t others = open_that_day - booked;
                const std::int64_t halls = std::max(had_halls, std::min(screens, std::max<std::int64_t>(0, a.halls_early - others)));
                if (halls <= 0)
                {
                    out.no_halls = true;
                    continue;
                }
                const std::int64_t each = std::max(per_hall, had_per_hall);
                const std::int64_t added = halls * each - had_halls * had_per_hall;
                if (added <= 0)
                {
                    (had_halls * had_per_hall > 0 ? out.already : out.no_halls) = true;
                    continue;
                }
                Sql up(conn,
                    "INSERT INTO extra_show(agreement_id,day,format,halls,per_hall,request_id) VALUES(?,?,?,?,?,?) "
                    "ON CONFLICT(agreement_id,day,format) DO UPDATE SET halls=excluded.halls,per_hall=excluded.per_hall,request_id=excluded.request_id;");
                up.i(a.id).i(d.day).t(d.format).i(halls).i(each).i(request_id);
                if (!up.exec(e)) return false;
                open_that_day = others + halls;
                out.shows += added;
                out.seats += added * seats_a_show;
                on_days.insert(d.day);
            }
            return true;
        }
    }

    bool answer_extra_show_requests(SqliteConnection& conn, std::int64_t today, const std::set<RunMarketKey>& on_sale, std::vector<ExtraShowsAnswer>& out,
                                    std::string* e)
    {
        out.clear();
        struct Open
        {
            ExtraShowsAnswer answer;
            std::int64_t market_id = 0;
            std::int64_t contract_id = 0;
            std::int64_t reputation = 0;
        };
        std::vector<Open> open;
        {
            Sql q(conn,
                "SELECT x.id,x.run_id,r.project_id,x.company_id,mv.title,m.name,x.market_id,k.id,d.reputation FROM extra_show_request x INDEXED BY extra_show_request_open JOIN release_run r ON r.id=x.run_id "
                "JOIN movie mv ON mv.id=r.movie_id JOIN market m ON m.id=x.market_id JOIN distribution_contract k ON k.run_id=x.run_id AND k.market_id=x.market_id "
                "JOIN company d ON d.id=k.distributor_id WHERE x.status='asked' ORDER BY x.id;");
            while (q.next())
            {
                Open o;
                o.answer.request_id = q.col_i(0);
                o.answer.run_id = q.col_i(1);
                o.answer.project_id = q.col_i(2);
                o.answer.company_id = q.col_i(3);
                o.answer.title = q.col_t(4);
                o.answer.market_name = q.col_t(5);
                o.market_id = q.col_i(6);
                o.contract_id = q.col_i(7);
                o.reputation = q.col_i(8);
                open.push_back(std::move(o));
            }
            if (!q.ok()) return q.fail_into(e);
        }
        const std::int64_t to = today + (kBookingWindowDays - 1) * kDay;
        HallsInUse in_use;
        if (!open.empty() && !load_halls_in_use(conn, today, to, in_use, e)) return false;
        for (Open& o : open)
        {
            ExtraShowsAnswer& answer = o.answer;
            answer.lapsed = on_sale.count({answer.run_id, o.market_id}) == 0U;
            std::vector<ShowDay> days;
            std::vector<Agreement> chains;
            std::set<std::int64_t> on_days;
            if (!answer.lapsed)
            {
                {
                    // Bookings up to last night: the day that follows has seen one day less of sales than it will tonight.
                    Sql q(conn,
                        "SELECT day,format,sold,capacity FROM show_day WHERE run_id=? AND market_id=? AND recognized_at IS NULL AND day BETWEEN ? AND ? ORDER BY day,format;");
                    q.i(answer.run_id).i(o.market_id).i(today).i(to);
                    while (q.next())
                    {
                        const std::int64_t day = q.col_i(0);
                        days.push_back(ShowDay{day, q.col_t(1), on_course_bp(q.col_i(2), q.col_i(3), (day - today) / kDay + 1)});
                    }
                    if (!q.ok()) return q.fail_into(e);
                }
                Sql q(conn,
                    "SELECT a.id,a.circuit_id,ci.screens,EXISTS(SELECT 1 FROM ownership o JOIN release_run r ON r.producer_id=o.owner_id WHERE o.company_id=ci.exhibitor_id AND o.ended_at IS NULL AND r.id=a.run_id) "
                    "FROM exhibition_agreement a JOIN cinema_circuit ci ON ci.id=a.circuit_id "
                    "WHERE a.run_id=? AND a.contract_id=? AND a.status='active' ORDER BY a.circuit_id;");
                q.i(answer.run_id).i(o.contract_id);
                while (q.next()) chains.push_back(Agreement{q.col_i(0), q.col_i(1), std::max<std::int64_t>(1, q.col_i(2) * kExtraHallsPct / 100), q.col_i(3) != 0});
                if (!q.ok()) return q.fail_into(e);
            }
            for (const Agreement& a : chains)
            {
                Outcome done;
                if (!chain_answers(conn, a, answer.run_id, o.reputation, days, answer.request_id, in_use, on_days, done, e)) return false;
                if (!done.plays) continue;
                const char* said = done.shows > 0 ? "agreed" : (done.no_halls ? "no_halls" : (done.already ? "already_added" : "not_full"));
                Sql ins(conn, "INSERT INTO extra_show_answer(request_id,circuit_id,answer,shows,seats) VALUES(?,?,?,?,?);");
                ins.i(answer.request_id).i(a.circuit_id).t(said).i(done.shows).i(done.seats);
                if (!ins.exec(e)) return false;
                ++answer.chains;
                answer.agreed += done.shows > 0 ? 1 : 0;
                answer.no_halls += done.shows == 0 && done.no_halls ? 1 : 0;
                answer.already += done.shows == 0 && !done.no_halls && done.already ? 1 : 0;
                answer.shows += done.shows;
                answer.seats += done.seats;
            }
            answer.days = static_cast<std::int64_t>(on_days.size());
            if (answer.shows > 0)
            {
                // The new shows go on sale at once.
                ExtraByDay extra;
                if (!extra_shows_between(conn, answer.run_id, o.contract_id, today, to, extra, e)) return false;
                for (const auto& [key, x] : extra)
                {
                    Sql u(conn,
                        "UPDATE show_day SET shows=shows-extra_shows+?1,capacity=max(sold,capacity-extra_seats+?2),extra_shows=?1,extra_seats=?2 "
                        "WHERE run_id=?3 AND market_id=?4 AND day=?5 AND format=?6 AND recognized_at IS NULL;");
                    u.i(x.shows).i(x.seats).i(answer.run_id).i(o.market_id).i(key.first).t(key.second);
                    if (!u.exec(e)) return false;
                }
            }
            const char* status = answer.lapsed || answer.chains == 0 ? "lapsed"
                                 : answer.shows == 0                 ? "declined"
                                 : answer.agreed == answer.chains    ? "granted"
                                                                     : "partly";
            answer.lapsed = std::string(status) == "lapsed";
            Sql u(conn, "UPDATE extra_show_request SET status=?,answered_at=?,shows_added=?,seats_added=? WHERE id=?;");
            u.t(status).i(today).i(answer.shows).i(answer.seats).i(answer.request_id);
            if (!u.exec(e)) return false;
            out.push_back(answer);
        }
        return true;
    }

    // =====================================================================
    // Advance sales
    // =====================================================================

    bool record_booking_milestones(SqliteConnection& conn, std::int64_t run_id, std::int64_t today, std::int64_t& best, std::string* e)
    {
        best = 0;
        std::int64_t passed = 0, total = 0;
        {
            Sql q(conn, "SELECT COALESCE(max(tickets),0) FROM booking_milestone WHERE run_id=?;");
            q.i(run_id);
            if (!q.one(passed, e)) return false;
        }
        {
            Sql q(conn, "SELECT COALESCE(sum(sold-cancelled),0) FROM booking_day WHERE run_id=? AND day<?;");
            q.i(run_id).i(today);
            if (!q.one(total, e)) return false;
        }
        std::vector<std::int64_t> reached;
        for (std::int64_t m : kBookingMilestones)
        {
            if (m > passed && m <= total) reached.push_back(m);
        }
        if (reached.empty()) return true;
        std::size_t k = 0;
        std::int64_t sum = 0, last = today - kDay;
        std::vector<std::pair<std::int64_t, std::int64_t>> found; // tickets, hour
        {
            Sql q(conn, "SELECT hour_at,sum(sold-cancelled) FROM booking_hour WHERE run_id=? AND hour_at<? GROUP BY hour_at ORDER BY hour_at;");
            q.i(run_id).i(today);
            while (q.next() && k < reached.size())
            {
                sum += q.col_i(1);
                last = q.col_i(0);
                while (k < reached.size() && sum >= reached[k]) found.emplace_back(reached[k++], last);
            }
            if (!q.ok()) return q.fail_into(e);
        }
        while (k < reached.size()) found.emplace_back(reached[k++], last); // a save from before the hours were kept
        for (const auto& [tickets, at] : found)
        {
            Sql ins(conn, "INSERT INTO booking_milestone(run_id,tickets,reached_at) VALUES(?,?,?);");
            ins.i(run_id).i(tickets).i(at);
            if (!ins.exec(e)) return false;
        }
        best = reached.back();
        return true;
    }

    // =====================================================================
    // Setup
    // =====================================================================

    bool ensure_cinebook(SqliteConnection& conn, std::string* error_message)
    {
        std::string milestones;
        for (std::int64_t m : kBookingMilestones) milestones += (milestones.empty() ? "" : ",") + num(m);
        const std::string config =
            "{\"interested_one_in\":" + num(kInterestedOneIn) + ",\"extra_shows\":{\"per_hall\":" + num(kMostExtraPerHall) + ",\"one_bp\":" + num(kExtraOneBp) + ",\"two_bp\":" + num(kExtraTwoBp) +
            ",\"mood_bp\":" + num(kChainMoodBp) + ",\"distributor_says_pct\":" + num(kDistributorSaysPct) + ",\"halls_pct\":" + num(kExtraHallsPct) + ",\"ask_again_days\":" + num(kAskAgainDays) +
            ",\"rivals_ask_bp\":" + num(kNpcAsksBp) + ",\"answer\":\"next morning\",\"price\":\"none\"},\"milestones\":[" + milestones + "],\"clash\":{\"spread_pct\":" + num(kClashSpreadPct) +
            ",\"still_playing_bp\":" + num(kClashStillPlayingBp) + "}}";
        std::string e;
        Sql ins(conn, "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
        ins.i(kRuleCineBook).t("cinebook").t(kCineBookVersion).t("provisional").t(core::hash::to_hex64(core::hash::fnv1a64(config))).t(config);
        if (!ins.exec(&e)) return fail(error_message, "CineBook setup failed: " + e);
        return true;
    }
}
