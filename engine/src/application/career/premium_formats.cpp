#include "premium_formats.h"

#include "exchange_rates.h"
#include "release_rules.h"
#include "world_data_pack.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/hash/fnv1a.h"
#include "../../core/math/wide_arithmetic.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"
#include "release_operations.h"
#include "rereleases.h"

#include <algorithm>
#include <optional>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;

    namespace
    {
        namespace cal = core::calendar;
        constexpr std::int64_t kDay = cal::kCalMinutesPerDay;
        constexpr std::size_t kFundsPrefix = sizeof("insufficient_funds: ") - 1U;

        // Suitability columns: spectacle, tension, prestige, general.
        constexpr FormatRule kFormats[kFormatCount] = {
            {"2d", "Standard 2D", "", 0, 0, 0, 0, 10'000, 0, 0, {10'000, 10'000, 10'000, 10'000}, 0, 0, 0, 0, 0, 0, 0, 100'000, 0},
            {"3d", "3D", "Duoptic Labs", 2005, 8, 2'500, 10'000, 10'000, 2'200, 3'000, {10'000, 5'000, 2'000, 4'000},
             700, 3'000, 6'000, 18'000, 21, 42, 5, 200, 4},
            {"large", "Giant Screen", "Colossa Screen Systems", 1975, 20, 300, 6'000, 15'000, 1'500, 6'000, {10'000, 5'000, 5'000, 3'000},
             800, 10'000, 5'000, 8'000, 21, 30, 0, 180, 2},
            {"premium_av", "Premium Hall", "Halovane Cinema Technology", 1995, 12, 800, 8'000, 11'000, 1'800, 2'500,
             {9'000, 9'000, 5'000, 5'000}, 0, 2'500, 4'000, 4'000, 14, 14, 0, 205, 4},
            {"motion", "Motion Seats", "Kinetra Effects", 2010, 15, 200, 4'000, 5'000, 500, 8'000, {10'000, 5'000, 1'000, 2'000},
             0, 4'000, 5'000, 5'000, 21, 21, 10, 130, 2},
            {"panoramic", "Panoramic", "Tripano Vision", 2015, 15, 200, 4'000, 10'000, 500, 3'500, {8'000, 5'000, 4'000, 2'500},
             500, 3'000, 5'000, 9'000, 21, 35, 0, 180, 2},
            {"film70", "70mm Film", "Grandgauge Film Works", 1960, 10, 100, 3'000, 12'000, 500, 4'000, {6'000, 5'000, 10'000, 4'000},
             500, 1'000, 4'000, 6'000, 21, 28, 10, 145, 2},
        };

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

        std::string num(std::int64_t v) { return std::to_string(v); }
        std::string project_group(std::int64_t project_id) { return "project:" + num(project_id); }
        std::int64_t clampv(std::int64_t v, std::int64_t lo, std::int64_t hi) { return v < lo ? lo : (v > hi ? hi : v); }
        bool mul_div(std::int64_t a, std::int64_t b, std::int64_t c, std::int64_t& out) { return core::math::mul_div_floor(a, b, c, out); }
        std::int64_t launch_minute(const FormatRule& f) { return cal::minute_from_date(cal::CivilDate{static_cast<std::int32_t>(f.launch_year), 1U, 1U}); }

        struct MethodRule
        {
            const char* name;
            std::int64_t rating;
            std::int64_t spread;
            std::int64_t rework_bp;
        };
        constexpr MethodRule kNative{"native", kNativeRating, kNativeSpread, kNativeReworkBp};
        constexpr MethodRule kConversion{"conversion", kConversionRating, kConversionSpread, kConversionReworkBp};
        constexpr MethodRule kMastering{"mastering", kMasteringRating, kMasteringSpread, kMasteringReworkBp};
        const MethodRule& method_rule(const std::string& name)
        {
            if (name == kNative.name) return kNative;
            return name == kConversion.name ? kConversion : kMastering;
        }

        /** When the partner's next team is free: now, or when enough earlier jobs have finished. */
        bool partner_free_at(SqliteConnection& conn, std::int64_t partner_id, std::int64_t teams, std::int64_t now, std::int64_t& out, std::string* e)
        {
            std::vector<std::int64_t> due;
            Sql q(conn, "SELECT due_at FROM mastering_job WHERE partner_id=? AND state='active' ORDER BY due_at,id;");
            q.i(partner_id);
            while (q.next()) due.push_back(q.col_i(0));
            if (!q.ok()) return q.fail_into(e);
            out = now;
            const auto k = static_cast<std::size_t>(std::max<std::int64_t>(1, teams));
            if (due.size() >= k) out = std::max(now, due[due.size() - k]);
            return true;
        }

        /** The partner banks a payment in its own currency, at the exchange rate of the day. */
        bool pay_partner(SqliteConnection& conn, std::int64_t payer, std::int64_t partner, std::int64_t amount, const std::string& source_key,
                         const std::string& memo, std::int64_t at, std::string* e)
        {
            std::int64_t received = 0;
            studio_detail::CompanyInfo from, c;
            ExchangeQuote rate;
            if (!studio_detail::load_company(conn, payer, from, e) || !studio_detail::load_company(conn, partner, c, e) ||
                !exchange_quote(conn, from.currency, c.currency, rate, e))
            {
                return false;
            }
            if (!rate.convert(amount, received)) return fail(e, "Technology payment overflows.");
            if (received <= 0) return true;
            pc::LedgerPosting p;
            p.company_id = partner;
            p.currency_code = c.currency;
            p.source_key = source_key + ":partner";
            p.business_group = "formats";
            p.memo = memo;
            p.at_minute = at;
            p.lines = {{pc::kAccountCash, received, 0}, {pc::kAccountTechnologyRevenue, 0, received}};
            return pc::post_entry(conn, p, nullptr, e);
        }

        const FormatOption* find_option(const FormatOptions& o, std::size_t index)
        {
            for (const FormatOption& f : o.formats)
            {
                if (f.index == index) return &f;
            }
            return nullptr;
        }

        bool latest_circuit_formats(SqliteConnection& conn, std::int64_t day, std::map<std::int64_t, CircuitFormats>& out, std::string* e)
        {
            out.clear();
            Sql q(conn,
                "SELECT cf.circuit_id,cf.format_code,cf.screens,cf.avg_seats FROM circuit_format cf WHERE cf.effective_from="
                "(SELECT max(x.effective_from) FROM circuit_format x WHERE x.circuit_id=cf.circuit_id AND x.format_code=cf.format_code "
                "AND x.effective_from<=?) ORDER BY cf.circuit_id,cf.format_code;");
            q.i(day);
            while (q.next())
            {
                const std::size_t f = format_index(q.col_t(1));
                if (f == kStandardFormat || f >= kFormatCount) continue;
                out[q.col_i(0)][f] = CircuitFormat{q.col_i(2), q.col_i(3)};
            }
            return q.ok() ? true : q.fail_into(e);
        }
    }

    const FormatRule& format_rule(std::size_t index) noexcept { return kFormats[index < kFormatCount ? index : kStandardFormat]; }

    std::size_t format_index(const std::string& code) noexcept
    {
        for (std::size_t i = 0; i < kFormatCount; ++i)
        {
            if (code == kFormats[i].code) return i;
        }
        return kFormatCount;
    }

    GenreGroup genre_group(const std::string& g) noexcept
    {
        if (genre_is_effects_heavy(g)) return GenreGroup::Spectacle;
        if (g == "horror" || g == "thriller" || g == "crime" || g == "musical") return GenreGroup::Tension;
        if (g == "drama" || g == "historical" || g == "documentary") return GenreGroup::Prestige;
        return GenreGroup::General;
    }

    // =====================================================================
    // Data for the theatrical market
    // =====================================================================

    bool load_market_formats(SqliteConnection& conn, std::map<std::int64_t, MarketFormats>& out, std::string* e)
    {
        out.clear();
        Sql q(conn, "SELECT market_id,format_code,price_bp,appetite_bp FROM market_format ORDER BY market_id,format_code;");
        while (q.next())
        {
            const std::size_t f = format_index(q.col_t(1));
            if (f == kStandardFormat || f >= kFormatCount) continue;
            out[q.col_i(0)][f] = MarketFormat{q.col_i(2), q.col_i(3)};
        }
        return q.ok() ? true : q.fail_into(e);
    }

    bool load_circuit_formats(SqliteConnection& conn, std::int64_t day, std::map<std::int64_t, CircuitFormats>& out, std::string* e)
    {
        return latest_circuit_formats(conn, day, out, e);
    }

    bool load_run_masters(SqliteConnection& conn, std::map<std::int64_t, FormatAmounts>& out, std::string* e)
    {
        out.clear();
        Sql q(conn,
            "SELECT r.id,v.format,v.presentation FROM release_run r JOIN movie_version u ON u.id=r.version_id JOIN movie_version v ON v.movie_id=r.movie_id "
            "WHERE u.edition<>'directors_cut' AND r.status IN('planned','booking','playing') AND v.format<>'2d' AND v.state='approved' ORDER BY r.id,v.id;");
        while (q.next())
        {
            const std::size_t f = format_index(q.col_t(1));
            if (f == kStandardFormat || f >= kFormatCount) continue;
            out[q.col_i(0)][f] = std::max<std::int64_t>(1, q.col_i(2));
        }
        return q.ok() ? true : q.fail_into(e);
    }

    std::int64_t format_fit_bp(const FormatRule& rule, const std::string& genre, const std::string& second) noexcept
    {
        return of_mix(genre, second, [&rule](const std::string& g) { return rule.fit_bp[static_cast<std::size_t>(genre_group(g))]; });
    }

    FormatAmounts premium_preferences(const std::string& genre, const FormatAmounts& masters, const MarketFormats& market, const std::string& second) noexcept
    {
        FormatAmounts out{};
        std::int64_t sum = 0;
        for (std::size_t f = 1; f < kFormatCount; ++f)
        {
            if (masters[f] <= 0) continue;
            std::int64_t p = kFormats[f].preference_bp * format_fit_bp(kFormats[f], genre, second) / 10'000;
            p = p * market[f].appetite_bp / 10'000;
            p = p * (5'000 + clampv(masters[f], 0, 10'000) / 2) / 10'000;
            out[f] = p;
            sum += p;
        }
        if (sum > kMaxPremiumShareBp)
        {
            for (std::size_t f = 1; f < kFormatCount; ++f) out[f] = out[f] * kMaxPremiumShareBp / sum;
        }
        return out;
    }

    // =====================================================================
    // Options and orders
    // =====================================================================

    namespace
    {
        /** T6.5: very old films are mastered from a restored print only. */
        bool needs_restoring(SqliteConnection& conn, std::int64_t project_id, std::int64_t now, bool& out, std::string* e)
        {
            std::int64_t n = 0;
            Sql q(conn,
                "SELECT count(*) FROM movie mv JOIN public_release h ON h.movie_id=mv.id WHERE mv.project_id=? AND h.released_at<=? "
                "AND NOT EXISTS(SELECT 1 FROM movie_version v WHERE v.movie_id=mv.id AND v.edition='restored');");
            q.i(project_id).i(cal::add_months(now, static_cast<std::int32_t>(-12 * kPremiumRestoreYears)));
            if (!q.one(n, e)) return false;
            out = n > 0;
            return true;
        }
    }

    bool format_options(SqliteConnection& conn, std::int64_t company_id, std::int64_t project_id, std::int64_t now, FormatOptions& out, std::string* e)
    {
        out = FormatOptions{};
        studio_detail::ProjectInfo p;
        if (!studio_detail::load_film_project(conn, project_id, p, e)) return false;
        if (p.id == 0 || p.company_id != company_id) return true;
        studio_detail::CompanyInfo c;
        if (!studio_detail::load_company(conn, company_id, c, e)) return false;
        out.project_id = p.id;
        out.title = p.title;
        out.stage = p.stage;
        out.genre = p.genre;
        out.currency = c.currency;
        if (!pc::available_cash(conn, company_id, c.currency, out.available_minor, e)) return false;
        {
            Sql q(conn,
                "SELECT mv.runtime_minutes FROM movie mv WHERE mv.project_id=? AND (?='catalogue' OR EXISTS(SELECT 1 FROM movie_version v WHERE v.movie_id=mv.id "
                "AND v.format='2d' AND v.state='approved'));");
            q.i(project_id).t(p.stage);
            if (q.next()) out.runtime = q.col_i(0);
            if (!q.ok()) return q.fail_into(e);
        }
        std::map<std::int64_t, MarketFormats> markets;
        if (!load_market_formats(conn, markets, e)) return false;
        const MarketFormats& home = markets[c.home_market_id];
        FormatAmounts home_screens{};
        {
            std::map<std::int64_t, CircuitFormats> circuits;
            if (!latest_circuit_formats(conn, now, circuits, e)) return false;
            Sql q(conn, "SELECT id FROM cinema_circuit WHERE market_id=? ORDER BY id;");
            q.i(c.home_market_id);
            while (q.next())
            {
                const auto it = circuits.find(q.col_i(0));
                if (it == circuits.end()) continue;
                for (std::size_t f = 1; f < kFormatCount; ++f) home_screens[f] += it->second[f].screens;
            }
            if (!q.ok()) return q.fail_into(e);
        }

        const bool before_shoot = p.stage == "development" || p.stage == "preproduction";
        const bool finished = p.stage == "release_ready" || p.stage == "released" || p.stage == "catalogue";
        bool restore_first = false;
        if (finished && !needs_restoring(conn, project_id, now, restore_first, e)) return false;
        const std::int64_t runtime = out.runtime > 0 ? out.runtime : kReferenceRuntime;
        for (std::size_t f = 1; f < kFormatCount; ++f)
        {
            const FormatRule& rule = kFormats[f];
            FormatOption o;
            o.index = f;
            {
                Sql q(conn,
                    "SELECT fp.company_id,co.name,fp.available_from FROM format_partner fp JOIN company co ON co.id=fp.company_id "
                    "WHERE fp.format_code=? AND (fp.available_until IS NULL OR fp.available_until>?) ORDER BY fp.available_from,fp.company_id LIMIT 1;");
                q.t(rule.code).i(now);
                if (q.next())
                {
                    o.partner_id = q.col_i(0);
                    o.partner_name = q.col_t(1);
                    o.launches_at = q.col_i(2);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            o.launched = o.partner_id != 0 && o.launches_at <= now;
            o.fit_bp = format_fit_bp(rule, p.genre, p.second_genre);
            o.home_screens = home_screens[f];
            o.home_price_bp = home[f].price_bp;
            o.capture_offered = rule.capture_bp > 0;
            {
                Sql q(conn, "SELECT rental_minor FROM capture_plan WHERE project_id=? AND format_code=?;");
                q.i(project_id).t(rule.code);
                if (q.next())
                {
                    o.capture_ordered = true;
                    o.capture_minor = q.col_i(0);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            if (o.capture_offered && !o.capture_ordered)
            {
                if (!mul_div(std::max<std::int64_t>(0, p.production_budget), rule.capture_bp, 10'000, o.capture_minor)) return fail(e, "Camera rental overflows.");
                o.capture_minor = std::max<std::int64_t>(1, o.capture_minor);
            }
            if (!o.capture_offered) o.capture_reason = "This format needs no special cameras.";
            else if (o.capture_ordered) o.capture_reason = "Cameras are rented.";
            else if (!o.launched) o.capture_reason = "This technology has not launched yet.";
            else if (!before_shoot) o.capture_reason = "Cameras are chosen before the shoot starts.";
            o.can_capture = o.capture_reason.empty();

            o.method = !o.capture_offered ? kMastering.name : (o.capture_ordered ? kNative.name : kConversion.name);
            const MethodRule& method = method_rule(o.method);
            const std::int64_t tickets = o.method == kNative.name ? rule.native_tickets : rule.convert_tickets;
            const std::int64_t work_days = o.method == kNative.name ? rule.native_days : rule.convert_days;
            if (!cost_worth(conn, company_id, std::max<std::int64_t>(1, tickets * runtime / kReferenceRuntime), o.mastering_minor, e)) return false;
            if (!cost_worth(conn, company_id, std::max<std::int64_t>(1, rule.licence_tickets * licence_terms_bp(c.reputation) / 10'000), o.licence_minor, e))
            {
                return false;
            }
            if (!partner_free_at(conn, o.partner_id, rule.partner_teams, now, o.starts_at, e)) return false;
            o.ready_at = cal::start_of_day(o.starts_at) + work_days * kDay;
            std::int64_t expected = method.rating;
            {
                Sql q(conn,
                    "SELECT j.state,j.method,j.cost_minor,a.licence_minor,j.starts_at,j.due_at,j.reworks,v.presentation FROM mastering_job j "
                    "JOIN technology_agreement a ON a.id=j.agreement_id LEFT JOIN movie_version v ON v.id=j.output_version_id "
                    "WHERE j.project_id=? AND j.format_code=?;");
                q.i(project_id).t(rule.code);
                if (q.next())
                {
                    o.job_state = q.col_t(0);
                    o.method = q.col_t(1);
                    o.mastering_minor = q.col_i(2);
                    o.licence_minor = q.col_i(3);
                    o.starts_at = q.col_i(4);
                    o.job_due_at = o.ready_at = q.col_i(5);
                    o.reworks = q.col_i(6);
                    if (!q.col_null(7)) expected = o.rating = q.col_i(7);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            if (o.job_state == "approved") o.order_reason = "The master is approved.";
            else if (!o.job_state.empty()) o.order_reason = "The master is being made.";
            else if (!o.launched) o.order_reason = "This technology has not launched yet.";
            else if (!finished || out.runtime == 0) o.order_reason = "Masters are ordered once the film is finished.";
            else if (restore_first) o.order_reason = "A film this old is mastered from a restored print. Restore it first.";
            else if (out.runtime > rule.max_runtime || shows_per_screen_for_runtime(out.runtime + rule.extra_turnaround) == 0)
            {
                o.order_reason = "The film runs " + num(out.runtime) + " minutes; " + rule.name + " takes films up to " +
                                 num(std::min(rule.max_runtime, kMaxRuntimeMinutes - rule.extra_turnaround)) + ".";
            }
            o.can_order = o.order_reason.empty();

            FormatAmounts one{};
            one[f] = expected;
            o.audience_bp = premium_preferences(p.genre, one, home, p.second_genre)[f];
            out.formats.push_back(std::move(o));
        }
        return true;
    }

    OpResult op_order_capture(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, const std::string& format_code)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        studio_detail::ProjectInfo p;
        if (!studio_detail::load_film_project(conn, project_id, p, &e)) return from_error(e);
        if (p.id == 0) return OpResult::error("not_found", "Project not found.");
        if (p.company_id != actor) return OpResult::error("not_owner", "This project belongs to another studio.");
        const std::size_t f = format_index(format_code);
        if (f == kStandardFormat || f >= kFormatCount) return OpResult::error("invalid_command", "Unknown premium format.");
        FormatOptions options;
        if (!format_options(conn, actor, project_id, ctx.now(), options, &e)) return from_error(e);
        const FormatOption* o = find_option(options, f);
        if (o == nullptr) return OpResult::error("failed", "The format has no options for this project.");
        if (!o->can_capture)
        {
            return OpResult::error(o->capture_offered && !o->capture_ordered && o->launched ? "invalid_stage" : "invalid_command", o->capture_reason);
        }
        const FormatRule& rule = kFormats[f];
        const std::string key = "format:capture:" + num(project_id) + ":" + rule.code;
        const std::string memo = std::string(rule.name) + " cameras: " + p.title;
        if (!pc::pay_expense(conn, actor, options.currency, pc::kAccountFormats, o->capture_minor, key, project_group(project_id), memo, ctx.now(),
                             std::nullopt, nullptr, &e) ||
            !pay_partner(conn, actor, o->partner_id, o->capture_minor, key, memo, ctx.now(), &e))
        {
            return from_error(e);
        }
        Sql ins(conn, "INSERT INTO capture_plan(project_id,format_code,partner_id,rental_minor,currency_code,ordered_at) VALUES(?,?,?,?,?,?);");
        ins.i(project_id).t(rule.code).i(o->partner_id).i(o->capture_minor).t(options.currency).i(ctx.now());
        if (!ins.exec(&e)) return from_error(e);
        return OpResult::success(project_id, "{\"project_id\":" + num(project_id) + ",\"rental_minor\":" + num(o->capture_minor) + "}");
    }

    OpResult op_order_mastering(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, const std::string& format_code)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        studio_detail::ProjectInfo p;
        if (!studio_detail::load_film_project(conn, project_id, p, &e)) return from_error(e);
        if (p.id == 0) return OpResult::error("not_found", "Project not found.");
        if (p.company_id != actor) return OpResult::error("not_owner", "This project belongs to another studio.");
        const std::size_t f = format_index(format_code);
        if (f == kStandardFormat || f >= kFormatCount) return OpResult::error("invalid_command", "Unknown premium format.");
        const std::int64_t now = ctx.now();
        FormatOptions options;
        if (!format_options(conn, actor, project_id, now, options, &e)) return from_error(e);
        const FormatOption* o = find_option(options, f);
        if (o == nullptr) return OpResult::error("failed", "The format has no options for this project.");
        if (!o->can_order)
        {
            const bool stage = o->job_state.empty() && o->launched && p.stage != "release_ready" && p.stage != "released" && p.stage != "catalogue";
            return OpResult::error(stage ? "invalid_stage" : "invalid_command", o->order_reason);
        }
        const FormatRule& rule = kFormats[f];
        std::int64_t movie_id = 0, source_id = 0;
        {
            Sql q(conn,
                "SELECT mv.id,COALESCE((SELECT v.id FROM movie_version v WHERE v.movie_id=mv.id AND v.state='approved' AND v.method IN('original','restoration') "
                "ORDER BY v.edition='restored' DESC,v.id LIMIT 1),0) FROM movie mv WHERE mv.project_id=?;");
            q.i(project_id);
            if (q.next())
            {
                movie_id = q.col_i(0);
                source_id = q.col_i(1);
            }
            if (!q.ok()) return from_error(q.error());
        }
        if (movie_id != 0 && source_id == 0 && !theatrical_version(conn, movie_id, source_id, &e)) return from_error(e);
        if (movie_id == 0) return OpResult::error("invalid_stage", "The film has no approved version to master from.");

        Sql agr(conn,
            "INSERT INTO technology_agreement(project_id,format_code,partner_id,licensee_id,terms_version,fee_policy,licence_minor,currency_code,signed_at) "
            "VALUES(?,?,?,?,?,'fixed_licence',?,?,?);");
        agr.i(project_id).t(rule.code).i(o->partner_id).i(actor).t(kFormatsVersion).i(o->licence_minor).t(options.currency).i(now);
        if (!agr.exec(&e)) return from_error(e);
        const std::int64_t agreement_id = pc::last_insert_id(conn);
        Sql job(conn,
            "INSERT INTO mastering_job(agreement_id,project_id,movie_id,partner_id,format_code,method,source_version_id,cost_minor,currency_code,"
            "ordered_at,starts_at,due_at,state) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,'active');");
        job.i(agreement_id).i(project_id).i(movie_id).i(o->partner_id).t(rule.code).t(o->method).i(source_id).i(o->mastering_minor)
            .t(options.currency).i(now).i(o->starts_at).i(o->ready_at);
        if (!job.exec(&e)) return from_error(e);
        const std::int64_t job_id = pc::last_insert_id(conn);

        const std::string licence_key = "format:licence:" + num(agreement_id);
        const std::string master_key = "format:mastering:" + num(job_id);
        const std::string licence_memo = std::string(rule.name) + " licence: " + p.title;
        const std::string master_memo = std::string(rule.name) + " master: " + p.title;
        if (!pc::pay_expense(conn, actor, options.currency, pc::kAccountFormats, o->licence_minor, licence_key, project_group(project_id), licence_memo,
                             now, std::nullopt, nullptr, &e) ||
            !pc::pay_expense(conn, actor, options.currency, pc::kAccountFormats, o->mastering_minor, master_key, project_group(project_id), master_memo,
                             now, std::nullopt, nullptr, &e) ||
            !pay_partner(conn, actor, o->partner_id, o->licence_minor, licence_key, licence_memo, now, &e) ||
            !pay_partner(conn, actor, o->partner_id, o->mastering_minor, master_key, master_memo, now, &e))
        {
            return from_error(e);
        }
        if (!ctx.schedule(o->ready_at, kPriorityMasteringDue, kEventMasteringDue, job_id, "{}", &e)) return from_error(e);
        return OpResult::success(job_id, "{\"project_id\":" + num(project_id) + ",\"job_id\":" + num(job_id) + ",\"ready_at\":" + num(o->ready_at) +
                                             ",\"cost_minor\":" + num(o->licence_minor + o->mastering_minor) + "}");
    }

    // =====================================================================
    // Events
    // =====================================================================

    bool handle_mastering_due(EventContext& ctx, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        const std::int64_t job_id = ctx.event().subject_id.value_or(0);
        const std::int64_t now = ctx.event().due_minute;
        std::int64_t project_id = 0, movie_id = 0, source_id = 0, due_at = 0, reworks = 0, producer = 0;
        std::string format, method_name, title, partner;
        {
            Sql q(conn,
                "SELECT j.project_id,j.movie_id,j.source_version_id,j.due_at,j.reworks,a.licensee_id,j.format_code,j.method,mv.title,co.name "
                "FROM mastering_job j JOIN technology_agreement a ON a.id=j.agreement_id JOIN movie mv ON mv.id=j.movie_id "
                "JOIN company co ON co.id=j.partner_id WHERE j.id=? AND j.state='active';");
            q.i(job_id);
            if (!q.next()) return q.ok() ? true : q.fail_into(e);
            project_id = q.col_i(0);
            movie_id = q.col_i(1);
            source_id = q.col_i(2);
            due_at = q.col_i(3);
            reworks = q.col_i(4);
            producer = q.col_i(5);
            format = q.col_t(6);
            method_name = q.col_t(7);
            title = q.col_t(8);
            partner = q.col_t(9);
        }
        if (due_at > now) return true; // moved by a rework
        const FormatRule& rule = format_rule(format_index(format));
        const MethodRule& method = method_rule(method_name);
        const std::string payload = "{\"project_id\":" + num(project_id) + ",\"format\":\"" + format + "\"}";
        const bool mine = producer == ctx.state().player_company_id;
        if (reworks == 0 && uniform_i64(ctx.rng(), 0, 9'999) < method.rework_bp)
        {
            const std::int64_t due = now + kReworkDays * kDay;
            Sql u(conn, "UPDATE mastering_job SET reworks=1,due_at=? WHERE id=?;");
            u.i(due).i(job_id);
            if (!u.exec(e)) return false;
            if (!ctx.schedule(due, kPriorityMasteringDue, kEventMasteringDue, job_id, "{}", e)) return false;
            if (!mine) return true;
            return ctx.notify(producer, "format.rework", std::string(rule.name) + " master sent back: " + title,
                              partner + " wants changes to the " + rule.name + " master of " + title + " before approving it. The new delivery date is " +
                                  cal::format_minute(due) + ". There is no extra charge.",
                              payload, {}, false, e);
        }
        const std::int64_t rating =
            clampv(method.rating + (reworks > 0 ? kReworkGain : 0) + uniform_i64(ctx.rng(), -method.spread, method.spread), 0, 10'000);
        Sql ins(conn,
            "INSERT INTO movie_version(movie_id,language_code,runtime_minutes,format,state,approved_at,method,source_version_id,presentation) "
            "SELECT movie_id,language_code,runtime_minutes,?,'approved',?,?,id,? FROM movie_version WHERE id=?;");
        ins.t(format).i(now).t(method_name).i(rating).i(source_id);
        if (!ins.exec(e)) return false;
        const std::int64_t version_id = pc::last_insert_id(conn);
        Sql u(conn, "UPDATE mastering_job SET state='approved',output_version_id=? WHERE id=?;");
        u.i(version_id).i(job_id);
        if (!u.exec(e)) return false;
        (void)movie_id;
        if (!mine) return true;
        return ctx.notify(producer, "format.approved", std::string(rule.name) + " master approved: " + title,
                          partner + " approved the " + rule.name + " master of " + title + " with a presentation rating of " + num(rating / 100) +
                              ". Cinemas with " + rule.name + " screens can book it from their next programme week.",
                          payload, {}, false, e);
    }

    std::int64_t network_screens(std::uint32_t seed, std::int64_t circuit_id, std::int64_t circuit_screens, std::size_t f, std::int64_t year) noexcept
    {
        if (f == kStandardFormat || f >= kFormatCount || circuit_screens < kMinScreensForPremium) return 0;
        const FormatRule& rule = kFormats[f];
        if (year < rule.launch_year) return 0;
        core::random::RandomEngine rng(core::hash::derive_seed32(seed, "t6.circuit_format",
                                                                 static_cast<std::uint64_t>(circuit_id) * kFormatCount + static_cast<std::uint64_t>(f)));
        const bool carries = uniform_i64(rng, 0, 9'999) < rule.presence_bp;
        const std::int64_t spread = uniform_i64(rng, kSpreadLo, kSpreadHi);
        if (!carries) return 0;
        const std::int64_t adoption = std::min<std::int64_t>(10'000, (year - rule.launch_year + 1) * 10'000 / rule.ramp_years);
        const std::int64_t mature = circuit_screens * rule.screen_share_bp / 10'000 * spread / 10'000;
        return std::max<std::int64_t>(1, mature * adoption / 10'000);
    }

    namespace
    {
        /** Adds a row for every circuit and format whose premium screens have grown since the last one. */
        bool grow_networks(SqliteConnection& conn, std::uint32_t seed, std::int64_t at, std::string* e)
        {
            const std::int64_t year = cal::date_from_minute(at).year;
            std::map<std::int64_t, CircuitFormats> current;
            if (!latest_circuit_formats(conn, at, current, e)) return false;
            struct Row
            {
                std::int64_t id, screens, seats, busy;
            };
            std::vector<Row> circuits;
            bool real = false;
            if (!real_countries(conn, real, e)) return false;
            {
                Sql q(conn, "SELECT c.id,c.screens,c.avg_seats,m.code FROM cinema_circuit c JOIN market m ON m.id=c.market_id ORDER BY c.id;");
                while (q.next())
                {
                    // Where cinemas have many empty screens, special halls follow the visitors (ADR 0023).
                    const MarketTemplate* country = real ? find_market_template(q.col_t(3)) : nullptr;
                    circuits.push_back(Row{q.col_i(0), q.col_i(1), q.col_i(2), country == nullptr ? q.col_i(1) : busy_screens(q.col_i(1), *country)});
                }
                if (!q.ok()) return q.fail_into(e);
            }
            for (const Row& c : circuits)
            {
                std::int64_t room = c.screens * kMaxPremiumScreensPct / 100;
                for (std::size_t f = 1; f < kFormatCount; ++f)
                {
                    const std::int64_t have = current[c.id][f].screens;
                    const std::int64_t target = std::min(room, std::max(have, network_screens(seed, c.id, c.busy, f, year)));
                    room -= std::max(have, target);
                    if (target <= have) continue;
                    Sql ins(conn, "INSERT INTO circuit_format(circuit_id,format_code,effective_from,screens,avg_seats) VALUES(?,?,?,?,?);");
                    ins.i(c.id).t(kFormats[f].code).i(at).i(target).i(clampv(c.seats * kFormats[f].seats_bp / 10'000, 40, 900));
                    if (!ins.exec(e)) return false;
                }
            }
            return true;
        }
    }

    bool handle_format_network(EventContext& ctx, std::string* e)
    {
        const std::int64_t now = ctx.event().due_minute;
        if (!grow_networks(ctx.conn(), ctx.state().seed, now, e)) return false;
        const std::int64_t year = cal::date_from_minute(now).year;
        for (std::size_t f = 1; f < kFormatCount; ++f)
        {
            const FormatRule& rule = kFormats[f];
            if (rule.launch_year != year) continue;
            if (!ctx.notify(ctx.state().player_company_id, "format.launched", std::string("New screens: ") + rule.name,
                            std::string(rule.partner_name) + " has opened its first " + rule.name +
                                " screens. Studios can license the format from today, and more cinemas will add it each year.",
                            "{\"format\":\"" + std::string(rule.code) + "\"}", {}, false, e))
            {
                return false;
            }
        }
        return ctx.schedule(cal::start_of_next_year(now), kPriorityFormatNetwork, kEventFormatNetwork, std::nullopt, "{}", e);
    }

    void register_format_handlers(CareerCalendar& calendar)
    {
        calendar.register_handler(kEventMasteringDue, &handle_mastering_due);
        calendar.register_handler(kEventFormatNetwork, &handle_format_network);
    }

    // =====================================================================
    // NPC studios
    // =====================================================================

    bool npc_order_capture(StudioContext& ctx, std::int64_t company_id, std::int64_t project_id, std::int64_t risk_appetite, std::string* e)
    {
        if (risk_appetite < kNpcCaptureMinRisk) return true;
        studio_detail::ProjectInfo p;
        if (!studio_detail::load_project(ctx.conn(), project_id, p, e)) return false;
        BudgetTier tier = BudgetTier::Mid;
        parse_budget_tier(p.budget_tier, tier);
        if (p.id == 0 || tier_index(tier) < tier_index(BudgetTier::High)) return true;
        FormatOptions options;
        if (!format_options(ctx.conn(), company_id, project_id, ctx.now(), options, e)) return false;
        const FormatOption* best = nullptr;
        for (const FormatOption& o : options.formats)
        {
            if (!o.can_capture || o.fit_bp < 8'000 || o.home_screens == 0) continue;
            if (o.capture_minor > std::max<std::int64_t>(0, options.available_minor) / 10'000 * risk_appetite / 4) continue;
            if (best == nullptr || o.audience_bp * (o.home_price_bp - 10'000) > best->audience_bp * (best->home_price_bp - 10'000)) best = &o;
        }
        if (best == nullptr) return true;
        StudioArgs args;
        args.project_id = project_id;
        args.format = kFormats[best->index].code;
        (void)apply_studio_action(ctx, company_id, StudioAction::OrderCapture, args);
        return true;
    }

    bool npc_order_masters(StudioContext& ctx, std::int64_t company_id, std::int64_t project_id, std::int64_t risk_appetite, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        {
            // Decided once, when the film is finished.
            std::int64_t ordered = 0;
            Sql q(conn, "SELECT count(*) FROM technology_agreement WHERE project_id=?;");
            q.i(project_id);
            if (!q.one(ordered, e)) return false;
            if (ordered > 0) return true;
        }
        studio_detail::ProjectInfo p;
        if (!studio_detail::load_project(conn, project_id, p, e)) return false;
        BudgetTier tier = BudgetTier::Mid;
        parse_budget_tier(p.budget_tier, tier);
        if (p.id == 0 || tier_index(tier) < tier_index(BudgetTier::Mid)) return true;
        const std::int64_t wanted = tier_index(tier) >= tier_index(BudgetTier::Tentpole) ? 3 : (tier == BudgetTier::High ? 2 : 1);
        FormatOptions options;
        if (!format_options(conn, company_id, project_id, ctx.now(), options, e)) return false;
        struct Choice
        {
            std::int64_t value;
            std::int64_t cost;
            std::size_t index;
            bool committed; // cameras already rented
        };
        std::vector<Choice> choices;
        const std::int64_t budget_cap = p.production_budget / 100 * kNpcMaxCostPct;
        const std::int64_t cash_cap = std::max<std::int64_t>(0, options.available_minor) / 10'000 * risk_appetite / 3;
        for (const FormatOption& o : options.formats)
        {
            const std::int64_t cost = o.licence_minor + o.mastering_minor;
            if (!o.can_order || o.home_screens == 0 || cost <= 0) continue;
            if (!o.capture_ordered && (o.fit_bp < kNpcMinFitBp || cost > budget_cap)) continue;
            std::int64_t value = 0;
            if (!mul_div(o.audience_bp * (o.home_price_bp - 10'000), 1'000'000, cost, value)) continue;
            choices.push_back(Choice{value, cost, o.index, o.capture_ordered});
        }
        std::stable_sort(choices.begin(), choices.end(), [](const Choice& a, const Choice& b) {
            return a.committed != b.committed ? a.committed : a.value > b.value;
        });
        std::int64_t spent = 0, placed = 0;
        for (const Choice& c : choices)
        {
            if (placed >= wanted) break;
            if (spent + c.cost > cash_cap) continue;
            StudioArgs args;
            args.project_id = project_id;
            args.format = kFormats[c.index].code;
            if (!apply_studio_action(ctx, company_id, StudioAction::OrderMastering, args).ok) continue;
            spent += c.cost;
            ++placed;
        }
        return true;
    }

    // =====================================================================
    // Upgrade and new-career setup
    // =====================================================================

    bool ensure_premium_formats(SqliteConnection& conn, std::string* error_message)
    {
        if (!conn.execute("BEGIN IMMEDIATE;")) return fail(error_message, conn.last_error());
        auto abort = [&](const std::string& why)
        {
            conn.execute("ROLLBACK;");
            return fail(error_message, "Premium formats upgrade failed: " + why);
        };
        std::string e;
        {
            std::string config = "{\"formats\":{";
            for (std::size_t f = 1; f < kFormatCount; ++f)
            {
                const FormatRule& r = kFormats[f];
                config += std::string(f == 1 ? "" : ",") + "\"" + r.code + "\":{\"launch\":" + num(r.launch_year) + ",\"ramp_years\":" + num(r.ramp_years) +
                          ",\"screen_share_bp\":" + num(r.screen_share_bp) + ",\"presence_bp\":" + num(r.presence_bp) + ",\"seats_bp\":" + num(r.seats_bp) +
                          ",\"preference_bp\":" + num(r.preference_bp) + ",\"uplift_bp\":" + num(r.uplift_bp) + ",\"fit_bp\":[" + num(r.fit_bp[0]) + "," +
                          num(r.fit_bp[1]) + "," + num(r.fit_bp[2]) + "," + num(r.fit_bp[3]) + "],\"capture_bp\":" + num(r.capture_bp) +
                          ",\"licence_tickets\":" + num(r.licence_tickets) + ",\"master_tickets\":[" + num(r.native_tickets) + "," + num(r.convert_tickets) +
                          "],\"days\":[" + num(r.native_days) + "," + num(r.convert_days) + "],\"turnaround\":" + num(r.extra_turnaround) +
                          ",\"max_runtime\":" + num(r.max_runtime) + ",\"teams\":" + num(r.partner_teams) + "}";
            }
            config += "},\"demand\":\"split_not_added\",\"overflow\":\"to_standard\",\"max_premium_share_bp\":" + num(kMaxPremiumShareBp) +
                      ",\"max_premium_screens_pct\":" + num(kMaxPremiumScreensPct) + ",\"rating\":{\"native\":[" + num(kNativeRating) + "," + num(kNativeSpread) +
                      "],\"conversion\":[" + num(kConversionRating) + "," + num(kConversionSpread) + "],\"mastering\":[" + num(kMasteringRating) + "," +
                      num(kMasteringSpread) + "]},\"rework\":{\"bp\":[" + num(kNativeReworkBp) + "," + num(kConversionReworkBp) + "," + num(kMasteringReworkBp) +
                      "],\"days\":" + num(kReworkDays) + "},\"presentation_effect_pct\":" + num(kPresentationEffectPct) +
                      ",\"fee_policy\":\"fixed_licence\",\"licence_terms_bp\":\"12000-0.4*reputation\"}";
            Sql ins(conn, "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
            ins.i(kRuleFormats).t("premium_formats").t(kFormatsVersion).t("provisional").t(core::hash::to_hex64(core::hash::fnv1a64(config))).t(config);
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
        if (markets.empty()) return abort("the career has no markets");

        for (std::size_t f = 1; f < kFormatCount; ++f)
        {
            const FormatRule& rule = kFormats[f];
            std::int64_t have = 0;
            {
                Sql q(conn, "SELECT count(*) FROM format_partner WHERE format_code=?;");
                q.t(rule.code);
                if (!q.one(have, &e)) return abort(e);
            }
            if (have > 0) continue;
            core::random::RandomEngine rng(core::hash::derive_seed32(state.seed, "t6.format_partner", static_cast<std::uint64_t>(f)));
            const std::int64_t home = markets[uniform_index(rng, markets.size())];
            const std::int64_t reputation = uniform_i64(rng, 4'500, 8'500);
            const std::int32_t start_year = cal::date_from_minute(state.start_minute).year;
            const std::int32_t founded = static_cast<std::int32_t>(std::min<std::int64_t>(rule.launch_year - 5, start_year - uniform_i64(rng, 1, 10)));
            Sql co(conn,
                "INSERT INTO company(name,home_market_id,operating_currency,founded_at,status,is_player,reputation) "
                "SELECT ?,m.id,m.currency_code,?,'active',0,? FROM market m WHERE m.id=?;");
            co.t(rule.partner_name).i(cal::minute_from_date(cal::CivilDate{std::max(founded, cal::kMinSupportedYear), 3U, 1U})).i(reputation).i(home);
            if (!co.exec(&e)) return abort(e);
            const std::int64_t id = pc::last_insert_id(conn);
            Sql role(conn, "INSERT INTO company_role(company_id,role) VALUES(?,'technology');");
            role.i(id);
            if (!role.exec(&e)) return abort(e);
            studio_detail::CompanyInfo info;
            std::int64_t cash = 0;
            if (!studio_detail::load_company(conn, id, info, &e) || !cost_worth(conn, id, kPartnerCashTickets, cash, &e)) return abort(e);
            pc::LedgerPosting opening;
            opening.company_id = id;
            opening.currency_code = info.currency;
            opening.source_key = "opening:" + num(id);
            opening.business_group = "opening_balance";
            opening.memo = "Opening capital";
            opening.at_minute = state.current_minute;
            opening.lines = {{pc::kAccountCash, cash, 0}, {pc::kAccountEquity, 0, cash}};
            if (!pc::post_entry(conn, opening, nullptr, &e)) return abort(e);
            Sql fp(conn, "INSERT INTO format_partner(format_code,company_id,available_from) VALUES(?,?,?);");
            fp.t(rule.code).i(id).i(launch_minute(rule));
            if (!fp.exec(&e)) return abort(e);
        }

        for (std::int64_t m : markets)
        {
            for (std::size_t f = 1; f < kFormatCount; ++f)
            {
                core::random::RandomEngine rng(core::hash::derive_seed32(state.seed, "t6.market_format",
                                                                         static_cast<std::uint64_t>(m) * kFormatCount + static_cast<std::uint64_t>(f)));
                const std::int64_t uplift = kFormats[f].uplift_bp * uniform_i64(rng, kUpliftVariationLo, kUpliftVariationHi) / 10'000;
                const std::int64_t appetite = uniform_i64(rng, kAppetiteLo, kAppetiteHi);
                Sql ins(conn, "INSERT OR IGNORE INTO market_format(market_id,format_code,price_bp,appetite_bp,rule_version_id) VALUES(?,?,?,?,?);");
                ins.i(m).t(kFormats[f].code).i(10'000 + uplift).i(appetite).i(kRuleFormats);
                if (!ins.exec(&e)) return abort(e);
            }
        }

        std::int64_t pending = 0;
        {
            Sql q(conn, "SELECT count(*) FROM scheduled_event WHERE kind=? AND state='pending';");
            q.t(kEventFormatNetwork);
            if (!q.one(pending, &e)) return abort(e);
        }
        if (pending == 0)
        {
            // The first network opens with the career (or at the upgrade); it then grows every January.
            if (!grow_networks(conn, state.seed, cal::start_of_day(state.current_minute), &e)) return abort(e);
            if (!pc::schedule_event(conn, state, state.current_minute, cal::start_of_next_year(state.current_minute), kPriorityFormatNetwork,
                                    kEventFormatNetwork, std::nullopt, "{}", nullptr, &e) ||
                !pc::write_career_progress(conn, state, &e))
            {
                return abort(e);
            }
        }
        if (!conn.execute("COMMIT;")) return abort(conn.last_error());
        return true;
    }
}
