#include "finance_reports.h"

#include "businesses.h"
#include "crew.h"
#include "film_facts.h"
#include "film_shares.h"
#include "studio_economy.h"
#include "table_rows.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/math/wide_arithmetic.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"
#include "../../persistence/career/genre_sql.h"

#include <algorithm>
#include <limits>
#include <map>
#include <set>
#include <string_view>
#include <unordered_set>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    namespace cal = core::calendar;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace rights_detail;
    using namespace studio_detail;
    using namespace table_rows;

    // The order here is the order on the pages.
    const std::array<FinanceLine, kFinanceLines> kFinanceLineTable = {{
        {"cinemas_home", "cinemas", "At home", "Cinemas", FinanceKind::Income},
        {"cinemas_abroad", "cinemas", "In other countries", "Cinemas", FinanceKind::Income},
        {"cinemas_again", "cinemas", "Films that came back", "Cinemas", FinanceKind::Income},
        {"streaming_fee", "streaming", "Licence fees", "Streaming", FinanceKind::Income},
        {"streaming_bonus", "streaming", "Bonuses for many viewers", "Streaming", FinanceKind::Income},
        {"tv", "television", "TV rights", "Television", FinanceKind::Income},
        {"music_advance", "music", "Advances", "Music", FinanceKind::Income},
        {"music_royalty", "music", "Royalties", "Music", FinanceKind::Income},
        {"merchandise_advance", "merchandise", "Guarantees", "Merchandise", FinanceKind::Income},
        {"merchandise_royalty", "merchandise", "Royalties", "Merchandise", FinanceKind::Income},
        {"prizes", "prizes", "Prize money", "Awards", FinanceKind::Income},
        {"characters", "characters", "Characters lent to other studios", "Franchises", FinanceKind::Income},
        {"partners_paid", "partners", "Their part of the costs of your films", "Partners", FinanceKind::Income},
        {"partner_income", "partners", "Your part of the income of their films", "Partners", FinanceKind::Income},
        {"companies_profit", "companies", "Profit they sent", "Your companies", FinanceKind::Income},
        {"companies_gain", "companies", "Sold for more than they cost", "Your companies", FinanceKind::Income},
        {"income_other", "income_other", "Other income", "Other", FinanceKind::Income},

        {"people_direction", "people", "Directors", "Cast and crew", FinanceKind::Expense},
        {"people_cast", "people", "Actors", "Cast and crew", FinanceKind::Expense},
        {"people_writing", "people", "Writers", "Cast and crew", FinanceKind::Expense},
        {"people_camera", "people", "Directors of photography", "Cast and crew", FinanceKind::Expense},
        {"people_music", "people", "Music directors", "Cast and crew", FinanceKind::Expense},
        {"people_editing", "people", "Editors", "Cast and crew", FinanceKind::Expense},
        {"film_shares", "shares", "Shares of directors and leads", "Shares of your films", FinanceKind::Expense},
        {"partners_part", "partners_costs", "Their part of the income of your films", "Partners", FinanceKind::Expense},
        {"partner_costs", "partners_costs", "Your part of the costs of their films", "Partners", FinanceKind::Expense},
        {"making_before", "making", "Pre-production", "Production", FinanceKind::Expense},
        {"making_shooting", "making", "Shooting", "Production", FinanceKind::Expense},
        {"making_after", "making", "Post-production", "Production", FinanceKind::Expense},
        {"making_problems", "making", "Problems on set", "Production", FinanceKind::Expense},
        {"effects", "effects", "Visual effects", "Visual effects", FinanceKind::Expense},
        {"ads_campaigns", "marketing", "Advertising", "Marketing", FinanceKind::Expense},
        {"ads_trailers", "marketing", "Teasers and trailers", "Marketing", FinanceKind::Expense},
        {"ads_songs", "marketing", "Posters and songs", "Marketing", FinanceKind::Expense},
        {"ads_showcases", "marketing", "Showcases", "Marketing", FinanceKind::Expense},
        {"ads_prints", "marketing", "Prints and posters for films that come back", "Marketing", FinanceKind::Expense},
        {"scripts", "development", "New drafts of scripts", "Scripts and auditions", FinanceKind::Expense},
        {"auditions", "development", "Auditions", "Scripts and auditions", FinanceKind::Expense},
        {"awards_entries", "awards", "Entries", "Awards and festivals", FinanceKind::Expense},
        {"awards_campaigns", "awards", "Campaigns", "Awards and festivals", FinanceKind::Expense},
        {"formats_cameras", "formats", "Cameras", "Premium formats", FinanceKind::Expense},
        {"formats_masters", "formats", "Masters", "Premium formats", FinanceKind::Expense},
        {"formats_licences", "formats", "Licences", "Premium formats", FinanceKind::Expense},
        {"editions", "editions", "Restorations, director's cuts and dubs", "New editions", FinanceKind::Expense},
        {"rights", "rights", "Characters borrowed from other studios", "Rights", FinanceKind::Expense},
        {"running", "running", "Offices and staff", "Offices and staff", FinanceKind::Expense},
        {"interest", "interest", "Interest on loans", "Interest", FinanceKind::Expense},
        {"companies_losses", "companies_costs", "Losses you paid for", "Your companies", FinanceKind::Expense},
        {"companies_loss", "companies_costs", "Sold for less than they cost", "Your companies", FinanceKind::Expense},
        {"costs_other", "costs_other", "Other costs", "Other", FinanceKind::Expense},

        {"capital", "funding", "Money the studio began with", "Owners and bank", FinanceKind::Funding},
        {"loan_taken", "funding", "Loans taken", "Owners and bank", FinanceKind::Funding},
        {"loan_repaid", "funding", "Loans paid back", "Owners and bank", FinanceKind::Funding},
        {"owners", "funding", "Profit for the owners", "Owners and bank", FinanceKind::Funding},
        {"companies_founded", "investing", "Companies founded", "Companies of your own", FinanceKind::Funding},
        {"companies_grown", "investing", "Teams, screens, artists and training", "Companies of your own", FinanceKind::Funding},
        {"companies_sold", "investing", "Companies sold: what they had cost", "Companies of your own", FinanceKind::Funding},
        {"companies_other", "investing", "Other", "Companies of your own", FinanceKind::Funding},
        {"funding_other", "funding_other", "Other", "Other", FinanceKind::Funding},
        // Two spare codes that older books may still need.
        {"remake_rights", "income_other", "Remake rights (older careers)", "Other", FinanceKind::Income},
        {"operations", "costs_other", "Running other businesses", "Other", FinanceKind::Expense},
        {"commission", "income_other", "Distribution and cinemas", "Other", FinanceKind::Income},
    }};

    const std::array<PlannedPart, kPlannedParts> kPlannedPartTable = {{
        {"people", "Cast and crew"},
        {"before", "Pre-production"},
        {"shooting", "Shooting"},
        {"after", "Post-production"},
        {"problems", "Problems on set"},
        {"effects", "Visual effects"},
        {"ads", "Advertising"},
    }};

    namespace
    {
        constexpr std::int64_t kDay = kMinutesPerDay;
        constexpr std::int64_t kWeek = 7 * kDay;

        /** Where a cost stands in the table above; kPlannedParts when nobody agreed on it before (trailers, songs, premium formats, awards). */
        std::size_t planned_part(const FinanceLine& line)
        {
            const std::string_view code = line.code;
            return std::string_view(line.section) == "people" ? 0U : code == "making_before" ? 1U : code == "making_shooting" ? 2U : code == "making_after" ? 3U : code == "making_problems" ? 4U
                 : code == "effects"                          ? 5U : code == "ads_campaigns" ? 6U : kPlannedParts;
        }

        std::uint8_t line_index(std::string_view code)
        {
            for (std::size_t i = 0; i < kFinanceLines; ++i)
            {
                if (code == kFinanceLineTable[i].code) return static_cast<std::uint8_t>(i);
            }
            return 255;
        }

        bool starts(const std::string& s, std::string_view with) { return s.compare(0, with.size(), with) == 0; }
        bool has(const std::string& s, std::string_view part) { return s.find(part) != std::string::npos; }

        struct Clues
        {
            std::string code, key, role, task, item;
            bool returning = false, at_home = true;
        };

        /** Which line of the reports a line of the books belongs to. */
        const char* line_of(const Clues& c, std::int64_t credit_minus_debit)
        {
            const std::string& k = c.code;
            if (k == pc::kAccountTheatricalRevenue || k == pc::kAccountFxClearing) return c.returning ? "cinemas_again" : c.at_home ? "cinemas_home" : "cinemas_abroad";
            if (k == pc::kAccountStreamingRevenue) return has(c.key, ":bonus:") ? "streaming_bonus" : "streaming_fee";
            if (k == pc::kAccountTelevisionRights) return "tv";
            if (k == pc::kAccountMusicRights) return has(c.key, ":royalty:") ? "music_royalty" : "music_advance";
            if (k == pc::kAccountMerchandiseRights) return has(c.key, ":royalty:") ? "merchandise_royalty" : "merchandise_advance";
            if (k == pc::kAccountAwardPrizes) return "prizes";
            if (k == pc::kAccountCrossovers) return "characters";
            if (k == pc::kAccountPartnersPaid) return "partners_paid";
            if (k == pc::kAccountPartnerIncome) return "partner_income";
            if (k == pc::kAccountPartnersPart) return "partners_part";
            if (k == pc::kAccountPartnerCosts) return "partner_costs";
            if (k == "4830") return "remake_rights";
            if (k == pc::kAccountDistributionRevenue || k == pc::kAccountExhibitionRevenue) return "commission";
            if (k == pc::kAccountTalentFees)
            {
                return c.role == "director" ? "people_direction" : c.role == "writer" ? "people_writing" : c.role == "cinematographer" ? "people_camera" : c.role == "composer" ? "people_music"
                     : c.role == "editor"   ? "people_editing"   : "people_cast";
            }
            if (k == pc::kAccountProduction)
            {
                return starts(c.key, "incident:") ? "making_problems" : c.task == "preproduction" ? "making_before" : c.task == "postproduction" ? "making_after" : "making_shooting";
            }
            if (k == pc::kAccountEffects) return "effects";
            if (k == pc::kAccountFilmShares) return "film_shares";
            if (k == pc::kAccountMarketing)
            {
                if (starts(c.key, "showcase:")) return "ads_showcases";
                if (starts(c.key, "rerelease:") || has(c.key, ":advance:")) return "ads_prints";
                if (c.item == "poster" || c.item == "song") return "ads_songs";
                if (starts(c.key, "trailer:") || starts(c.key, "publicity:")) return "ads_trailers";
                return "ads_campaigns";
            }
            if (k == pc::kAccountDevelopment) return starts(c.key, "audition:") ? "auditions" : "scripts";
            if (k == pc::kAccountAwards) return has(c.key, ":campaign") ? "awards_campaigns" : "awards_entries";
            if (k == pc::kAccountFormats) return starts(c.key, "format:capture:") ? "formats_cameras" : starts(c.key, "format:licence:") ? "formats_licences" : "formats_masters";
            if (k == pc::kAccountEditions) return "editions";
            if (k == pc::kAccountRightsPurchases) return "rights";
            if (k == pc::kAccountRunningCosts || k == pc::kAccountUnpaidBills) return "running";
            if (k == pc::kAccountInterest) return "interest";
            if (k == pc::kAccountPlatformOperations || k == pc::kAccountCompanyOperations) return "operations";
            if (k == pc::kAccountEquity) return "capital";
            if (k == pc::kAccountOwners) return "owners";
            if (k == pc::kAccountCompanyProfit) return "companies_profit";
            if (k == pc::kAccountCompanyGainOnSale) return "companies_gain";
            if (k == pc::kAccountCompanyLosses) return "companies_losses";
            if (k == pc::kAccountCompanyLossOnSale) return "companies_loss";
            if (k == pc::kAccountOwnedCompanies) return credit_minus_debit > 0 ? "companies_sold" : has(c.key, ":founded") ? "companies_founded" : "companies_grown";
            // The bank: the loan itself, a part paid back, or interest that could not be paid and is owed as well.
            if (k == pc::kAccountBankLoans) return credit_minus_debit < 0 ? "loan_repaid" : std::count(c.key.begin(), c.key.end(), ':') == 1 ? "loan_taken" : "interest";
            return !k.empty() && k[0] == '4' ? "income_other" : !k.empty() && k[0] == '5' ? "costs_other" : "funding_other";
        }

        /** Accounts that are income or a cost; the others only move money. */
        bool counts(const std::string& code) { return !code.empty() && (code[0] == '4' || code[0] == '5' || code == pc::kAccountFxClearing); }

        std::int64_t share_of(std::int64_t a, std::int64_t b, std::int64_t c) noexcept
        {
            std::int64_t out = 0;
            if (a <= 0 || b <= 0 || c <= 0) return 0;
            return core::math::mul_div_floor(a, b, c, out) ? out : 0;
        }

        std::int64_t month_start(std::int64_t minute)
        {
            const cal::CivilDate d = cal::date_from_minute(minute);
            return cal::minute_from_date(cal::CivilDate{d.year, d.month, 1U});
        }

        std::int64_t year_start(std::int64_t minute) { return cal::minute_from_date(cal::CivilDate{cal::date_from_minute(minute).year, 1U, 1U}); }

        struct Span
        {
            std::int64_t from = 0, to = 0, before_from = 0, before_to = 0;
            std::string step;
        };

        /** The time a report covers and the one it is compared with: as many days of the month, year or twelve months before. */
        bool span_of(const std::string& period, std::int64_t now, std::int64_t first, Span& s)
        {
            const std::int64_t end = cal::start_of_day(now) + kDay;
            s.to = end;
            if (period == "month")
            {
                s.from = month_start(now);
                s.before_from = cal::add_months(s.from, -1);
                s.before_to = std::min(s.from, s.before_from + (end - s.from));
                s.step = "day";
            }
            else if (period == "year")
            {
                s.from = year_start(now);
                s.before_from = cal::add_months(s.from, -12);
                s.before_to = std::min(s.from, cal::add_months(cal::start_of_day(now), -12) + kDay);
                s.step = "month";
            }
            else if (period == "last_year")
            {
                s.to = year_start(now);
                s.from = cal::add_months(s.to, -12);
                s.before_to = s.from;
                s.before_from = cal::add_months(s.from, -12);
                s.step = "month";
            }
            else if (period == "twelve")
            {
                s.from = cal::add_months(cal::start_of_next_month(now), -12);
                s.before_from = cal::add_months(s.from, -12);
                s.before_to = std::min(s.from, cal::add_months(cal::start_of_day(now), -12) + kDay);
                s.step = "month";
            }
            else if (period == "all")
            {
                s.from = month_start(std::min(first, now));
                s.step = end - s.from > 3 * 366 * kDay ? "year" : "month";
                if (s.step == "year") s.from = year_start(s.from);
            }
            else
            {
                return false;
            }
            return true;
        }

        std::int64_t next_step(std::int64_t at, const std::string& step)
        {
            return step == "day" ? at + kDay : step == "month" ? cal::add_months(at, 1) : cal::add_months(at, 12);
        }

        const char* role_name(const std::string& role)
        {
            return role == "director" ? "Director" : role == "writer" ? "Writer" : role == "lead_actor" ? "Lead role" : role == "supporting_actor" ? "Supporting role"
                 : role == "cinematographer" ? "Director of photography" : role == "composer" ? "Music director" : "Editor";
        }
    }

    // =====================================================================
    // Reading the books
    // =====================================================================

    void FinanceBooks::reset()
    {
        company_ = home_market_ = last_entry_ = 0;
        currency_.clear();
        bookings_.clear();
        bookings_.shrink_to_fit();
    }

    bool FinanceBooks::update(SqliteConnection& conn, std::int64_t company_id, std::string* e)
    {
        if (company_id != company_)
        {
            reset();
            CompanyInfo c;
            if (!load_company(conn, company_id, c, e)) return false;
            if (c.id == 0) return fail(e, "Company not found.");
            company_ = company_id;
            home_market_ = c.home_market_id;
            currency_ = c.currency;
        }
        std::int64_t newest = 0;
        if (!conn.query_int64("SELECT COALESCE(max(id),0) FROM journal_entry;", newest)) return fail(e, conn.last_error());
        if (newest == last_entry_) return true;
        // The first time by company, later only the newest entries by their number.
        const std::string what =
            "SELECT je.id,je.at_minute,je.source_key,a.code,l.credit_minor-l.debit_minor,pr.role_kind,pt.kind,pi.kind,rr.kind,"
            "COALESCE(rr.project_id,CASE WHEN je.business_group GLOB 'project:*' THEN CAST(substr(je.business_group,9) AS INTEGER) END,ff.project_id,mv.project_id,cx.project_id,0),COALESCE(dc.market_id,0),"
            "s.gross_minor,s.fx_numerator,s.fx_denominator,s.tax_minor,s.distributor_minor FROM journal_entry je JOIN journal_line l ON l.entry_id=je.id JOIN account a ON a.id=l.account_id "
            "LEFT JOIN talent_contract tc ON tc.id=CASE WHEN je.source_key GLOB 'fee:*' THEN CAST(substr(je.source_key,5) AS INTEGER) END LEFT JOIN project_role pr ON pr.id=tc.project_role_id "
            "LEFT JOIN production_task pt ON pt.id=CASE WHEN je.source_key GLOB 'task:*' THEN CAST(substr(je.source_key,6) AS INTEGER) END "
            "LEFT JOIN publicity_item pi ON pi.id=CASE WHEN je.source_key GLOB 'publicity:*' THEN CAST(substr(je.source_key,11) AS INTEGER) END "
            "LEFT JOIN release_run rr ON rr.id=CASE WHEN je.business_group GLOB 'release:*' THEN CAST(substr(je.business_group,9) AS INTEGER) END "
            "LEFT JOIN settlement s ON s.id=CASE WHEN je.source_key GLOB 'settle:*' THEN CAST(substr(je.source_key,8) AS INTEGER) END LEFT JOIN distribution_contract dc ON dc.id=s.contract_id "
            "LEFT JOIN crossover_permit cp ON cp.id=CASE WHEN je.source_key GLOB 'crossover:*:paid' THEN CAST(substr(je.source_key,11) AS INTEGER) END LEFT JOIN franchise_film ff ON ff.id=cp.film_id "
            "LEFT JOIN coproduction cx ON cx.id=CASE WHEN je.business_group GLOB 'partners:*' THEN CAST(substr(je.business_group,10) AS INTEGER) END "
            "LEFT JOIN award_result ar ON ar.category_id=CASE WHEN je.source_key GLOB 'award_prize:*' THEN CAST(substr(je.source_key,13) AS INTEGER) END "
            "LEFT JOIN award_nomination an ON an.id=ar.nomination_id LEFT JOIN movie mv ON mv.id=an.movie_id ";
        const std::string sql = last_entry_ == 0 ? what + "WHERE je.company_id=?1 AND je.id>?2 AND je.currency_code=?3 AND je.state='posted' AND a.code<>'1000' ORDER BY je.id,l.line_no;"
                                                 : what + "WHERE +je.company_id=?1 AND je.id>?2 AND je.currency_code=?3 AND je.state='posted' AND a.code<>'1000' ORDER BY je.id,l.line_no;";
        Sql q(conn, sql.c_str());
        q.i(company_).i(last_entry_).t(currency_);
        std::size_t entry_begins = bookings_.size();
        std::int64_t entry = 0;
        while (q.next())
        {
            const std::int64_t id = q.col_i(0);
            if (id != entry)
            {
                entry = id;
                entry_begins = bookings_.size();
            }
            Clues c;
            c.key = q.col_t(2);
            c.code = q.col_t(3);
            c.role = q.col_t(5);
            c.task = q.col_t(6);
            c.item = q.col_t(7);
            c.returning = q.col_t(8) == "re_release";
            const std::int64_t amount = q.col_i(4), market = q.col_i(10);
            c.at_home = market == 0 || market == home_market_;
            const std::uint8_t line = line_index(line_of(c, amount));
            if (line >= kFinanceLines) return fail(e, "A booking has no line in the reports: " + c.code + " " + c.key);
            Booking* b = nullptr;
            for (std::size_t i = entry_begins; i < bookings_.size(); ++i)
            {
                if (bookings_[i].line == line) b = &bookings_[i];
            }
            if (b == nullptr)
            {
                bookings_.emplace_back();
                b = &bookings_.back();
                b->entry = id;
                b->at = q.col_i(1);
                b->line = line;
                b->project = q.col_i(9);
                b->market = market;
            }
            b->cash += amount;
            if (counts(c.code)) b->result += amount;
            if (c.code == pc::kAccountTheatricalRevenue || c.code == pc::kAccountFxClearing)
            {
                b->gross += share_of(q.col_i(11), q.col_i(12), q.col_i(13));
                b->tax += share_of(q.col_i(14), q.col_i(12), q.col_i(13));
                b->distributors += share_of(q.col_i(15), q.col_i(12), q.col_i(13));
            }
        }
        if (!q.ok())
        {
            // Half an answer would be counted twice the next time.
            reset();
            return q.fail_into(e);
        }
        last_entry_ = newest;
        return true;
    }

    void FinanceBooks::add_tickets(TicketMoney& to, const Booking& b) noexcept
    {
        if (b.gross <= 0) return;
        to.gross_minor += b.gross;
        to.tax_minor += b.tax;
        to.distributors_minor += b.distributors;
        to.studio_minor += b.result;
        to.cinemas_minor += b.gross - b.tax - b.distributors - b.result; // the rest, so that not a coin is missing after changing money
    }

    void FinanceBooks::months(std::int64_t now, std::vector<FinanceMonth>& out) const
    {
        out.clear();
        std::int64_t first = now;
        for (const Booking& b : bookings_) first = std::min(first, b.at);
        for (std::int64_t at = month_start(first); at <= now; at = cal::add_months(at, 1)) out.push_back({at, 0, 0});
        for (const Booking& b : bookings_)
        {
            const FinanceKind kind = kFinanceLineTable[b.line].kind;
            if (kind == FinanceKind::Funding || b.at > now) continue;
            const auto it = std::upper_bound(out.begin(), out.end(), b.at, [](std::int64_t at, const FinanceMonth& m) { return at < m.from_at; });
            if (kind == FinanceKind::Income) std::prev(it)->income_minor += b.result;
            else std::prev(it)->expense_minor -= b.result;
        }
    }

    // =====================================================================
    // Income, expenses and cash of a time
    // =====================================================================

    bool FinanceBooks::report(SqliteConnection& conn, std::int64_t now, const std::string& period, FinanceReport& out, std::string* e) const
    {
        out = {};
        out.currency = currency_;
        Span s;
        std::int64_t first = now;
        for (const Booking& b : bookings_) first = std::min(first, b.at);
        if (!span_of(period, now, first, s)) return fail(e, "Unknown period.");
        out.step = s.step;
        out.from_at = s.from;
        out.to_at = s.to;
        out.before_from_at = s.before_from;
        out.before_to_at = s.before_to;
        out.has_before = s.before_to > s.before_from && first < s.before_to;

        for (std::int64_t at = s.from; at < s.to; at = next_step(at, s.step))
        {
            FinanceBucket b;
            b.from_at = at;
            b.to_at = std::min(s.to, next_step(at, s.step));
            out.buckets.push_back(std::move(b));
        }
        std::array<FinanceAmount, kFinanceLines> lines{};
        std::vector<std::array<std::int64_t, kFinanceLines>> per(out.buckets.size());
        for (auto& p : per) p.fill(0);
        std::map<std::int64_t, FinanceShare> films, countries;
        for (const Booking& b : bookings_)
        {
            if (b.at < s.from) out.cash_start_minor += b.cash;
            const FinanceKind kind = kFinanceLineTable[b.line].kind;
            if (b.at >= s.before_from && b.at < s.before_to)
            {
                lines[b.line].before_minor += b.result;
                if (kind == FinanceKind::Income) out.income_before_minor += b.result;
                if (kind == FinanceKind::Expense) out.expense_before_minor -= b.result;
            }
            if (b.at < s.from || b.at >= s.to) continue;
            const auto it = std::upper_bound(out.buckets.begin(), out.buckets.end(), b.at, [](std::int64_t at, const FinanceBucket& x) { return at < x.from_at; });
            const std::size_t k = static_cast<std::size_t>(it - out.buckets.begin()) - 1U;
            FinanceBucket& bucket = out.buckets[k];
            FinanceAmount& line = lines[b.line];
            const std::int64_t in = std::max<std::int64_t>(0, b.cash), paid = std::max<std::int64_t>(0, -b.cash);
            line.result_minor += b.result;
            line.cash_in_minor += in;
            line.cash_out_minor += paid;
            bucket.cash_in_minor += in;
            bucket.cash_out_minor += paid;
            per[k][b.line] += b.result;
            if (kind == FinanceKind::Funding) continue;
            add_tickets(out.tickets, b);
            FinanceShare& film = films[b.project];
            if (kind == FinanceKind::Income)
            {
                bucket.income_minor += b.result;
                film.income_minor += b.result;
                if (std::string_view(kFinanceLineTable[b.line].section) == "cinemas") countries[b.market != 0 ? b.market : home_market_].income_minor += b.result;
            }
            else
            {
                bucket.expense_minor -= b.result;
                film.expense_minor -= b.result;
            }
        }
        out.cash_end_minor = out.cash_start_minor;
        for (std::size_t k = 0; k < out.buckets.size(); ++k)
        {
            FinanceBucket& b = out.buckets[k];
            out.income_minor += b.income_minor;
            out.expense_minor += b.expense_minor;
            out.cash_in_minor += b.cash_in_minor;
            out.cash_out_minor += b.cash_out_minor;
            out.cash_end_minor += b.cash_in_minor - b.cash_out_minor;
            b.cash_end_minor = out.cash_end_minor;
            for (std::size_t i = 0; i < kFinanceLines; ++i)
            {
                if (per[k][i] == 0) continue;
                const char* section = kFinanceLineTable[i].section;
                const auto at = std::find_if(b.sections.begin(), b.sections.end(), [&](const auto& x) { return std::string_view(x.first) == section; });
                if (at == b.sections.end()) b.sections.emplace_back(section, per[k][i]);
                else at->second += per[k][i];
            }
        }
        for (std::size_t i = 0; i < kFinanceLines; ++i)
        {
            FinanceAmount& a = lines[i];
            if (a.result_minor == 0 && a.cash_in_minor == 0 && a.cash_out_minor == 0 && a.before_minor == 0) continue;
            a.line = &kFinanceLineTable[i];
            out.lines.push_back(a);
        }
        for (auto& [id, share] : films)
        {
            share.id = id;
            if (id != 0)
            {
                Sql q(conn, "SELECT COALESCE((SELECT title FROM movie WHERE project_id=p.id),p.working_title) FROM project p WHERE p.id=?;");
                q.i(id);
                if (q.next()) share.name = q.col_t(0);
                if (!q.ok()) return q.fail_into(e);
            }
            out.films.push_back(share);
        }
        for (auto& [id, share] : countries)
        {
            share.id = id;
            Sql q(conn, "SELECT name FROM market WHERE id=?;");
            q.i(id);
            if (q.next()) share.name = q.col_t(0);
            if (!q.ok()) return q.fail_into(e);
            out.countries.push_back(share);
        }
        const auto most = [](const FinanceShare& a, const FinanceShare& b) { return a.income_minor > b.income_minor; };
        std::stable_sort(out.films.begin(), out.films.end(), most);
        std::stable_sort(out.countries.begin(), out.countries.end(), most);
        return true;
    }

    // =====================================================================
    // Films
    // =====================================================================

    bool FinanceBooks::films(SqliteConnection& conn, std::vector<FilmFinance>& out, std::string* e) const
    {
        out.clear();
        std::map<std::int64_t, std::size_t> at;
        Sql q(conn,
            "SELECT p.id,COALESCE(mv.id,0),COALESCE(mv.title,p.working_title)," GREENLIGHT_GENRE_NAMES("p", ", ") ",p.stage,COALESCE(pl.production_budget_minor,0),r.verdict,CASE WHEN r.status IN('playing','completed') THEN r.release_at END,"
            "COALESCE((SELECT sum(k.remaining_minor) FROM commitment k WHERE k.project_id=p.id AND k.company_id=?1 AND k.status='open'),0) FROM project p JOIN genre g ON g.code=p.genre_code "
            "LEFT JOIN movie mv ON mv.project_id=p.id LEFT JOIN project_plan pl ON pl.project_id=p.id LEFT JOIN release_run r ON r.project_id=p.id AND r.kind='original' AND r.status<>'cancelled' "
            "WHERE p.lead_company_id=?1 AND p.origin='career' ORDER BY p.id;");
        q.i(company_);
        while (q.next())
        {
            FilmFinance f;
            f.project_id = q.col_i(0);
            f.movie_id = q.col_i(1);
            f.title = q.col_t(2);
            f.genre = q.col_t(3);
            f.stage = q.col_t(4);
            f.budget_minor = q.col_i(5);
            f.verdict = q.col_t(6);
            f.released_at = q.col_opt(7);
            f.set_aside_minor = q.col_i(8);
            at[f.project_id] = out.size();
            out.push_back(std::move(f));
        }
        if (!q.ok()) return q.fail_into(e);
        // What was agreed: contracts of people who stayed, the budget of every stage, what is left of the budget for problems, effects, and advertising week by week.
        Sql plan(conn,
            "SELECT p.id,0,(SELECT COALESCE(sum(t.fee_minor),0) FROM talent_contract t WHERE t.project_id=p.id AND t.status<>'terminated') FROM project p WHERE p.lead_company_id=?1 AND p.origin='career' "
            "UNION ALL SELECT p.id,CASE k.kind WHEN 'preproduction' THEN 1 WHEN 'shooting' THEN 2 ELSE 3 END,k.budget_minor FROM project p JOIN production_task k ON k.project_id=p.id WHERE p.lead_company_id=?1 AND p.origin='career' "
            "UNION ALL SELECT p.id,4,l.production_budget_minor-(SELECT sum(k.budget_minor) FROM production_task k WHERE k.project_id=p.id) FROM project p JOIN project_plan l ON l.project_id=p.id "
            "WHERE p.lead_company_id=?1 AND p.origin='career' AND EXISTS(SELECT 1 FROM production_task k WHERE k.project_id=p.id) "
            "UNION ALL SELECT p.id,5,x.price_minor FROM project p JOIN effects_contract x ON x.project_id=p.id AND x.status<>'cancelled' WHERE p.lead_company_id=?1 AND p.origin='career' "
            "UNION ALL SELECT p.id,6,g.budget_minor FROM project p JOIN campaign g ON g.project_id=p.id AND g.kind='campaign' WHERE p.lead_company_id=?1 AND p.origin='career';");
        plan.i(company_);
        while (plan.next())
        {
            const auto it = at.find(plan.col_i(0));
            if (it != at.end()) out[it->second].planned[static_cast<std::size_t>(plan.col_i(1))] += std::max<std::int64_t>(0, plan.col_i(2));
        }
        if (!plan.ok()) return plan.fail_into(e);
        std::vector<bool> spent(out.size(), false), earned(out.size(), false);
        for (const Booking& b : bookings_)
        {
            const auto it = at.find(b.project);
            if (it == at.end()) continue;
            FilmFinance& f = out[it->second];
            const FinanceLine& line = kFinanceLineTable[b.line];
            if (line.kind == FinanceKind::Income) f.income_minor += b.result;
            if (line.kind == FinanceKind::Expense) f.cost_minor -= b.result;
            if (std::string_view(line.section) == "cinemas") f.cinemas_minor += b.result;
            if (const std::size_t part = planned_part(line); part < kPlannedParts) f.paid[part] -= b.result;
            f.gross_minor += b.gross;
            spent[it->second] = spent[it->second] || f.cost_minor > 0;
            earned[it->second] = earned[it->second] || (line.kind == FinanceKind::Income && b.result > 0 && std::string_view(line.section) != "partners"); // what a partner pays before is not earned
            if (!spent[it->second] || !earned[it->second] || f.profit_minor() < 0) f.even_at.reset();
            else if (!f.even_at.has_value()) f.even_at = b.at;
        }
        return true;
    }

    bool FinanceBooks::film(SqliteConnection& conn, std::int64_t project_id, std::int64_t now, FilmFinanceDetail& out, std::string* e) const
    {
        out = {};
        std::vector<FilmFinance> all;
        if (!films(conn, all, e)) return false;
        const auto f = std::find_if(all.begin(), all.end(), [&](const FilmFinance& x) { return x.project_id == project_id; });
        if (f == all.end()) return fail(e, "Your studio has no such film.");
        out.film = *f;
        std::array<FinanceAmount, kFinanceLines> lines{};
        std::map<std::int64_t, std::int64_t> months; // month -> result
        std::map<std::int64_t, FinanceShare> countries;
        for (const Booking& b : bookings_)
        {
            if (b.project != project_id) continue;
            lines[b.line].result_minor += b.result;
            lines[b.line].cash_in_minor += std::max<std::int64_t>(0, b.cash);
            lines[b.line].cash_out_minor += std::max<std::int64_t>(0, -b.cash);
            add_tickets(out.tickets, b);
            months[month_start(b.at)] += b.result;
            if (std::string_view(kFinanceLineTable[b.line].section) == "cinemas") countries[b.market != 0 ? b.market : home_market_].income_minor += b.result;
        }
        for (std::size_t i = 0; i < kFinanceLines; ++i)
        {
            if (lines[i].cash_in_minor == 0 && lines[i].cash_out_minor == 0 && lines[i].result_minor == 0) continue;
            lines[i].line = &kFinanceLineTable[i];
            out.lines.push_back(lines[i]);
        }
        std::int64_t sum = 0;
        if (!months.empty())
        {
            for (std::int64_t m = months.begin()->first; m <= months.rbegin()->first; m = cal::add_months(m, 1))
            {
                const auto it = months.find(m);
                if (it != months.end()) sum += it->second;
                out.total.emplace_back(std::min(cal::start_of_next_month(m) - 1, now), sum);
            }
        }
        for (auto& [id, share] : countries)
        {
            share.id = id;
            Sql q(conn, "SELECT name FROM market WHERE id=?;");
            q.i(id);
            if (q.next()) share.name = q.col_t(0);
            if (!q.ok()) return q.fail_into(e);
            out.countries.push_back(share);
        }
        std::stable_sort(out.countries.begin(), out.countries.end(), [](const FinanceShare& a, const FinanceShare& b) { return a.income_minor > b.income_minor; });
        return true;
    }

    // =====================================================================
    // What is agreed
    // =====================================================================

    bool finance_dues(SqliteConnection& conn, std::int64_t company_id, std::int64_t now, std::vector<FinanceDue>& out, std::string* e)
    {
        out.clear();
        const std::string title = "COALESCE((SELECT title FROM movie WHERE project_id=p.id),p.working_title)";
        {
            // T7.7: shares that were earned while the studio had no money.
            const std::string sql = "SELECT s.project_id," + title + ",h.name,s.earned_minor-s.paid_minor FROM film_share s JOIN talent_contract k ON k.id=s.contract_id AND k.status<>'terminated' "
                                    "JOIN project p ON p.id=s.project_id JOIN person h ON h.id=s.person_id WHERE s.company_id=? AND s.earned_minor>s.paid_minor ORDER BY s.contract_id;";
            Sql q(conn, sql.c_str());
            q.i(company_id);
            while (q.next())
            {
                FinanceDue d;
                d.kind = "share";
                d.project_id = q.col_i(0);
                d.film = q.col_t(1);
                d.party = q.col_t(2);
                d.detail = "Share of the film, as soon as there is money";
                d.amount_minor = q.col_i(3);
                d.due_at = d.last_at = now;
                out.push_back(std::move(d));
            }
            if (!q.ok()) return q.fail_into(e);
        }
        // The planned days of a film that has no production tasks yet: from its plan.
        const std::string shoots = "COALESCE((SELECT t.planned_start FROM production_task t WHERE t.project_id=p.id AND t.kind='shooting'),l.planned_preproduction_at+l.preproduction_days*1440)";
        const std::string wraps =
            "COALESCE((SELECT t.planned_end FROM production_task t WHERE t.project_id=p.id AND t.kind='postproduction'),l.planned_preproduction_at+(l.preproduction_days+l.shooting_days+l.postproduction_days)*1440)";
        const auto add = [&](FinanceDue d) {
            if (d.amount_minor <= 0) return;
            if (d.due_at.has_value()) d.due_at = std::max(*d.due_at, now);
            d.last_at = std::max(d.last_at, d.due_at.value_or(0));
            out.push_back(std::move(d));
        };
        {
            const std::string sql = "SELECT o.project_id," + title + ",h.name,r.role_kind,o.milestone,o.amount_minor,CASE o.milestone WHEN 'signing' THEN ?2 WHEN 'shooting_start' THEN " + shoots + " ELSE " + wraps +
                                    " END FROM payment_obligation o JOIN project p ON p.id=o.project_id JOIN project_plan l ON l.project_id=p.id JOIN talent_contract c ON c.id=o.contract_id JOIN person h ON h.id=c.person_id "
                                    "JOIN project_role r ON r.id=c.project_role_id WHERE o.company_id=?1 AND o.status='due' ORDER BY o.id;";
            Sql q(conn, sql.c_str());
            q.i(company_id).i(now);
            while (q.next())
            {
                FinanceDue d;
                d.kind = "fee";
                d.set_aside = true;
                d.project_id = q.col_i(0);
                d.film = q.col_t(1);
                d.party = q.col_t(2);
                const std::string when = q.col_t(4);
                d.detail = std::string(role_name(q.col_t(3))) + (when == "signing" ? ", on signing" : when == "shooting_start" ? ", when shooting starts" : ", when the film is finished");
                d.amount_minor = q.col_i(5);
                d.due_at = q.col_i(6);
                add(std::move(d));
            }
            if (!q.ok()) return q.fail_into(e);
        }
        {
            // The budget: the stages that have not begun, and what is left for problems on set.
            const std::string sql = "SELECT k.project_id," + title + ",k.remaining_minor,(SELECT COALESCE(sum(t.budget_minor),0) FROM production_task t WHERE t.project_id=p.id AND t.state='planned') FROM commitment k "
                                    "JOIN project p ON p.id=k.project_id WHERE k.company_id=? AND k.status='open' AND k.source_key='budget:'||k.project_id ORDER BY k.id;";
            Sql q(conn, sql.c_str());
            q.i(company_id);
            while (q.next())
            {
                const std::int64_t project = q.col_i(0), left = q.col_i(2), planned = std::min(left, q.col_i(3));
                std::int64_t open = planned;
                Sql t(conn, "SELECT kind,budget_minor,planned_start FROM production_task WHERE project_id=? AND state='planned' ORDER BY id;");
                t.i(project);
                while (t.next())
                {
                    FinanceDue d;
                    d.kind = "budget";
                    d.set_aside = true;
                    d.project_id = project;
                    d.film = q.col_t(1);
                    d.detail = t.col_t(0) == "shooting" ? "Shooting" : t.col_t(0) == "postproduction" ? "Post-production" : "Pre-production";
                    d.amount_minor = std::min(open, t.col_i(1));
                    d.due_at = t.col_i(2);
                    open -= d.amount_minor;
                    add(std::move(d));
                }
                if (!t.ok()) return t.fail_into(e);
                FinanceDue d;
                d.kind = "reserve";
                d.certain = false;
                d.set_aside = true;
                d.project_id = project;
                d.film = q.col_t(1);
                d.detail = "Only if something goes wrong; the rest is free again when the film is finished";
                d.amount_minor = left - planned;
                add(std::move(d));
            }
            if (!q.ok()) return q.fail_into(e);
        }
        {
            const std::string sql = "SELECT k.project_id," + title + ",c.name,k.status,k.price_minor,k.paid_minor,k.work_days,k.due_at," + shoots +
                                    " FROM effects_contract k JOIN project p ON p.id=k.project_id JOIN project_plan l ON l.project_id=p.id JOIN company c ON c.id=k.house_id "
                                    "WHERE k.company_id=? AND k.status IN('signed','working') ORDER BY k.id;";
            Sql q(conn, sql.c_str());
            q.i(company_id);
            while (q.next())
            {
                FinanceDue d;
                d.kind = "effects";
                d.set_aside = true;
                d.project_id = q.col_i(0);
                d.film = q.col_t(1);
                d.party = q.col_t(2);
                std::int64_t left = q.col_i(4) - q.col_i(5), delivery = q.col_i(7);
                if (q.col_t(3) == "signed")
                {
                    const std::int64_t begins = std::max(now, q.col_i(8));
                    FinanceDue start = d;
                    start.detail = "When the work starts";
                    start.amount_minor = std::min(left, q.col_i(4) * kHousePayStartPct / 100);
                    start.due_at = begins;
                    left -= start.amount_minor;
                    delivery = begins + q.col_i(6) * kDay;
                    add(std::move(start));
                }
                d.detail = "On delivery";
                d.amount_minor = left;
                d.due_at = delivery;
                add(std::move(d));
            }
            if (!q.ok()) return q.fail_into(e);
        }
        {
            const std::string sql = "SELECT k.project_id," + title + ",m.name,k.budget_minor-k.spent_minor,k.weeks-k.weeks_run,k.started_at+(k.weeks_run+1)*10080 FROM campaign k JOIN project p ON p.id=k.project_id "
                                    "JOIN market m ON m.id=k.market_id WHERE k.company_id=? AND k.status='active' AND k.kind='campaign' ORDER BY k.id;";
            Sql q(conn, sql.c_str());
            q.i(company_id);
            while (q.next())
            {
                FinanceDue d;
                d.kind = "campaign";
                d.set_aside = true;
                d.project_id = q.col_i(0);
                d.film = q.col_t(1);
                d.party = q.col_t(2);
                d.amount_minor = q.col_i(3);
                d.payments = std::max<std::int64_t>(1, q.col_i(4));
                d.detail = d.payments == 1 ? "Advertising, the last week" : "Advertising, every week";
                d.due_at = q.col_i(5);
                d.last_at = q.col_i(5) + (d.payments - 1) * kWeek;
                add(std::move(d));
            }
            if (!q.ok()) return q.fail_into(e);
        }
        {
            const std::string sql = "SELECT r.project_id," + title + ",k.remaining_minor,r.booking_opens_at FROM commitment k JOIN release_run r ON r.id=CAST(substr(k.source_key,11) AS INTEGER) JOIN project p ON p.id=r.project_id "
                                    "WHERE k.company_id=? AND k.status='open' AND k.source_key GLOB 'rerelease:*' ORDER BY k.id;";
            Sql q(conn, sql.c_str());
            q.i(company_id);
            while (q.next())
            {
                FinanceDue d;
                d.kind = "prints";
                d.set_aside = true;
                d.project_id = q.col_i(0);
                d.film = q.col_t(1);
                d.detail = "Prints and posters, when tickets go on sale again";
                d.amount_minor = q.col_i(2);
                d.due_at = q.col_i(3);
                add(std::move(d));
            }
            if (!q.ok()) return q.fail_into(e);
        }
        {
            Sql q(conn, "SELECT unpaid_minor FROM studio_finance WHERE company_id=? AND unpaid_minor>0;");
            q.i(company_id);
            if (q.next())
            {
                FinanceDue d;
                d.kind = "bills";
                d.detail = "Offices and staff of past months";
                d.amount_minor = q.col_i(0);
                d.due_at = cal::start_of_next_month(now);
                add(std::move(d));
            }
            if (!q.ok()) return q.fail_into(e);
        }
        {
            // The next payment of each loan by itself, then the rest of it in one row.
            std::vector<LoanPayment> plan;
            if (!loan_payments(conn, company_id, now, cal::add_months(now, 12 * 11), plan, e)) return false;
            std::map<std::int64_t, FinanceDue> rest;
            std::set<std::int64_t> seen;
            for (const LoanPayment& p : plan)
            {
                if (p.total() <= 0) continue;
                FinanceDue d;
                d.party = "The bank";
                if (seen.insert(p.loan_id).second)
                {
                    d.kind = "loan";
                    d.detail = p.part_minor > 0 ? "Next payment of a loan: interest and a part" : "Next payment of a loan: interest";
                    d.amount_minor = p.total();
                    d.due_at = p.at;
                    add(std::move(d));
                    continue;
                }
                const auto [it, fresh] = rest.try_emplace(p.loan_id, std::move(d));
                FinanceDue& r = it->second;
                if (fresh)
                {
                    r.kind = "loan_rest";
                    r.payments = 0;
                    r.due_at = p.at;
                }
                ++r.payments;
                r.last_at = p.at;
                r.amount_minor += p.total();
                r.detail = "The rest of the loan with its interest, every month";
            }
            for (auto& [id, d] : rest) add(std::move(d));
        }
        {
            const std::string sql = "SELECT p.id,mv.title,c.name,y.amount_minor,y.due_at,y.kind FROM license_payment y JOIN rights_grant g ON g.id=y.grant_id JOIN movie mv ON mv.id=g.movie_id JOIN project p ON p.id=mv.project_id "
                                    "JOIN company c ON c.id=g.grantee_id WHERE g.grantor_id=? AND y.state='scheduled' ORDER BY y.due_at,y.id;";
            Sql q(conn, sql.c_str());
            q.i(company_id);
            while (q.next())
            {
                FinanceDue d;
                d.kind = "streaming";
                d.incoming = true;
                d.project_id = q.col_i(0);
                d.film = q.col_t(1);
                d.party = q.col_t(2);
                d.amount_minor = q.col_i(3);
                d.due_at = q.col_i(4);
                d.detail = q.col_t(5) == "bonus" ? "Bonus for many viewers" : "Licence fee";
                add(std::move(d));
            }
            if (!q.ok()) return q.fail_into(e);
        }
        {
            Sql q(conn, "SELECT p.id,mv.title,c.name,g.bonus_minor FROM rights_grant g JOIN movie mv ON mv.id=g.movie_id JOIN project p ON p.id=mv.project_id JOIN company c ON c.id=g.grantee_id "
                        "WHERE g.grantor_id=? AND g.bonus_state='pending' AND g.state<>'expired' ORDER BY g.id;");
            q.i(company_id);
            while (q.next())
            {
                FinanceDue d;
                d.kind = "bonus";
                d.incoming = true;
                d.certain = false;
                d.project_id = q.col_i(0);
                d.film = q.col_t(1);
                d.party = q.col_t(2);
                d.amount_minor = q.col_i(3);
                d.detail = "Only if enough people watch the film";
                add(std::move(d));
            }
            if (!q.ok()) return q.fail_into(e);
        }
        {
            Sql q(conn, "SELECT p.id,mv.title,c.name,y.amount_minor,y.due_at,g.kind,y.kind FROM ancillary_payment y JOIN ancillary_grant g ON g.id=y.grant_id JOIN movie mv ON mv.id=g.movie_id JOIN project p ON p.id=mv.project_id "
                        "JOIN company c ON c.id=g.grantee_id WHERE g.grantor_id=? AND y.state='scheduled' ORDER BY y.due_at,y.id;");
            q.i(company_id);
            while (q.next())
            {
                FinanceDue d;
                const std::string kind = q.col_t(5);
                d.kind = kind == "satellite" ? "television" : kind;
                d.incoming = true;
                d.project_id = q.col_i(0);
                d.film = q.col_t(1);
                d.party = q.col_t(2);
                d.amount_minor = q.col_i(3);
                d.due_at = q.col_i(4);
                d.detail = q.col_t(6) == "royalty" ? "Royalties" : kind == "satellite" ? "TV rights" : kind == "music" ? "Advance" : kind == "merchandise" ? "Guarantee" : "Fee";
                add(std::move(d));
            }
            if (!q.ok()) return q.fail_into(e);
        }
        {
            // T7.19: what is set aside for the film of a partner, and what one side could not pay yet.
            Sql q(conn, "SELECT x.project_id," "COALESCE((SELECT title FROM movie WHERE project_id=p.id),p.working_title)" ",c.name,k.remaining_minor FROM commitment k JOIN coproduction x ON x.id=CAST(substr(k.source_key,10) AS INTEGER) "
                        "JOIN project p ON p.id=x.project_id JOIN company c ON c.id=x.lead_id WHERE k.company_id=? AND k.status='open' AND k.source_key GLOB 'partners:*' ORDER BY k.id;");
            q.i(company_id);
            while (q.next())
            {
                FinanceDue d;
                d.kind = "partner";
                d.set_aside = true;
                d.certain = false;
                d.project_id = q.col_i(0);
                d.film = q.col_t(1);
                d.party = q.col_t(2);
                d.detail = "Your part of its costs; what is not needed is free again after its time in cinemas";
                d.amount_minor = q.col_i(3);
                add(std::move(d));
            }
            if (!q.ok()) return q.fail_into(e);
            Sql w(conn, "SELECT x.project_id,COALESCE((SELECT title FROM movie WHERE project_id=p.id),p.working_title),c.name,x.owed_to_lead_minor,x.owed_to_partner_minor FROM coproduction x JOIN project p ON p.id=x.project_id "
                        "JOIN company c ON c.id=x.partner_id WHERE x.lead_id=? AND x.status IN('running','ending') AND (x.owed_to_lead_minor<>0 OR x.owed_to_partner_minor<>0) ORDER BY x.id;");
            w.i(company_id);
            while (w.next())
            {
                FinanceDue d;
                d.kind = "partner";
                d.project_id = w.col_i(0);
                d.film = w.col_t(1);
                d.party = w.col_t(2);
                d.due_at = cal::start_of_next_month(now);
                const std::int64_t costs = w.col_i(3);
                FinanceDue in = d, out_part = d;
                in.incoming = costs > 0;
                in.detail = costs > 0 ? "Their part of the costs, as soon as they have the money" : "Money for costs that was not needed, back to them";
                in.amount_minor = costs > 0 ? costs : -costs;
                in.certain = costs < 0; // nobody knows when the other studio has money again
                add(std::move(in));
                out_part.detail = "Their part of the income";
                out_part.amount_minor = w.col_i(4);
                add(std::move(out_part));
            }
            if (!w.ok()) return w.fail_into(e);
        }
        std::stable_sort(out.begin(), out.end(), [](const FinanceDue& a, const FinanceDue& b) {
            if (a.due_at.has_value() != b.due_at.has_value()) return a.due_at.has_value();
            return a.due_at.value_or(0) < b.due_at.value_or(0);
        });
        return true;
    }

    // =====================================================================
    // The forecast
    // =====================================================================

    bool FinanceBooks::forecast(SqliteConnection& conn, std::int64_t now, FinanceForecast& out, std::string* e) const
    {
        out = {};
        out.currency = currency_;
        for (const Booking& b : bookings_) out.cash_minor += b.cash;
        for (std::int32_t k = 0; k < kForecastMonths; ++k)
        {
            ForecastMonth m;
            m.from_at = k == 0 ? cal::start_of_day(now) : out.months.back().to_at;
            m.to_at = cal::start_of_next_month(m.from_at);
            out.months.push_back(m);
        }
        const std::int64_t end = out.months.back().to_at;
        const auto month_of = [&](std::int64_t at) -> ForecastMonth* {
            if (at >= end) return nullptr;
            for (ForecastMonth& m : out.months)
            {
                if (at < m.to_at) return &m;
            }
            return nullptr;
        };

        std::vector<FinanceDue> dues;
        if (!finance_dues(conn, company_, now, dues, e)) return false;
        for (const FinanceDue& d : dues)
        {
            if (d.kind == "reserve") out.reserve_minor += d.amount_minor;
            if (d.kind == "bonus") out.bonus_minor += d.amount_minor;
            if (!d.certain || !d.due_at.has_value() || d.kind == "loan" || d.kind == "loan_rest") continue; // loans month by month, below
            const std::int64_t part = d.amount_minor / d.payments;
            for (std::int64_t k = 0; k < d.payments; ++k)
            {
                const std::int64_t at = d.payments == 1 ? *d.due_at : *d.due_at + (d.last_at - *d.due_at) * k / (d.payments - 1);
                ForecastMonth* m = month_of(at);
                if (m == nullptr) break;
                (d.incoming ? m->agreed_in_minor : m->agreed_out_minor) += k + 1 == d.payments ? d.amount_minor - part * (d.payments - 1) : part;
            }
        }
        RunningCosts costs;
        std::vector<LoanPayment> loans;
        if (!running_costs(conn, company_, now, costs, e) || !loan_payments(conn, company_, now, end - 1, loans, e)) return false;
        for (std::size_t k = 1; k < out.months.size(); ++k) out.months[k].running_minor = costs.total(); // on the first of a month
        for (const LoanPayment& p : loans)
        {
            if (ForecastMonth* m = month_of(p.at)) m->loans_minor += p.total();
        }

        // What cinemas usually pay back of the costs of a film: the studio's own last films, and a few usual ones.
        {
            std::int64_t sum = kUsualReturnFilms * kUsualReturnPct;
            Sql q(conn, "SELECT producer_receipts_minor,costs_minor FROM release_run WHERE producer_id=? AND kind='original' AND status='completed' AND costs_minor>0 ORDER BY ended_at DESC,id DESC LIMIT ?;");
            q.i(company_).i(kReturnFilms);
            while (q.next())
            {
                std::int64_t pct = kReturnMostPct;
                core::math::mul_div_floor(q.col_i(0), 100, q.col_i(1), pct);
                sum += std::min(kReturnMostPct, pct);
                ++out.return_films;
            }
            if (!q.ok()) return q.fail_into(e);
            out.return_pct = sum / (kUsualReturnFilms + out.return_films);
        }
        // T7.7: what directors and leads get of it, after the costs or from the first day.
        struct Shares
        {
            std::int64_t after_costs_bp = 0, first_day_bp = 0;
            FilmMoney film;
            std::int64_t due() const { return share_of(std::max<std::int64_t>(0, film.income_minor - film.costs_minor), after_costs_bp, 10'000) + share_of(film.income_minor, first_day_bp, 10'000); }
        };
        std::map<std::int64_t, Shares> shares;
        {
            Sql q(conn, "SELECT DISTINCT r.project_id,(SELECT COALESCE(sum(CASE WHEN s.share_from='costs' THEN s.share_bp ELSE 0 END),0) FROM film_share s JOIN talent_contract k ON k.id=s.contract_id WHERE s.project_id=r.project_id AND k.status<>'terminated'),"
                        "(SELECT COALESCE(sum(CASE WHEN s.share_from='first_day' THEN s.share_bp ELSE 0 END),0) FROM film_share s JOIN talent_contract k ON k.id=s.contract_id WHERE s.project_id=r.project_id AND k.status<>'terminated') "
                        "FROM release_run r WHERE r.producer_id=? AND r.kind='original' AND r.status IN('planned','booking','playing') AND EXISTS(SELECT 1 FROM film_share s WHERE s.project_id=r.project_id);");
            q.i(company_);
            while (q.next())
            {
                Shares s;
                s.after_costs_bp = q.col_i(1);
                s.first_day_bp = q.col_i(2);
                shares[q.col_i(0)] = s;
            }
            if (!q.ok()) return q.fail_into(e);
            for (auto& [project, s] : shares)
            {
                if (!film_money(conn, project, s.film, e)) return false;
            }
        }
        std::map<std::int64_t, std::int64_t> parts; // T7.19: what a partner gets of a film
        {
            Sql q(conn, "SELECT project_id,income_bp FROM coproduction WHERE lead_id=? AND status='running';");
            q.i(company_);
            while (q.next()) parts[q.col_i(0)] = q.col_i(1);
            if (!q.ok()) return q.fail_into(e);
        }
        const auto spread = [&](ForecastFilm& f, std::int64_t begins, std::size_t from_week, std::int64_t whole) {
            Shares& s = shares[f.project_id];
            // `whole` is what all sixteen weeks bring; only the weeks still to come are counted.
            for (std::size_t w = from_week; w < kReceiptWeekBp.size(); ++w)
            {
                const std::int64_t at = begins + static_cast<std::int64_t>(w + 1U) * kWeek, ticket_money = share_of(whole, kReceiptWeekBp[w], 10'000);
                if (at < now) continue;
                const std::int64_t before = s.due();
                s.film.income_minor += ticket_money;
                const std::int64_t given = s.due() - before, partner = share_of(ticket_money - given, parts[f.project_id], 10'000), amount = ticket_money - given - partner;
                f.shares_minor += given;
                f.partner_minor += partner;
                f.expected_minor += amount;
                if (ForecastMonth* m = month_of(at)) m->cinemas_minor += amount;
            }
        };
        std::map<std::int64_t, std::int64_t> cost, last_paid, last_week; // by film: costs, the day cinemas last paid, and what they paid in the week up to it
        for (const Booking& b : bookings_)
        {
            const FinanceLine& line = kFinanceLineTable[b.line];
            if (line.kind == FinanceKind::Expense && std::string_view(line.section) != "partners_costs") cost[b.project] -= b.result;
            if (std::string_view(line.section) == "cinemas") last_paid[b.project] = std::max(last_paid[b.project], b.at);
        }
        for (const Booking& b : bookings_)
        {
            if (std::string_view(kFinanceLineTable[b.line].section) == "cinemas" && b.at > last_paid[b.project] - kWeek) last_week[b.project] += b.result;
        }
        {
            const std::string sql =
                "SELECT r.project_id,mv.title,r.release_at,r.status,COALESCE((SELECT sum(k.remaining_minor) FROM commitment k WHERE k.project_id=r.project_id AND k.company_id=?1 AND k.status='open'),0) "
                "FROM release_run r JOIN movie mv ON mv.id=r.movie_id WHERE r.producer_id=?1 AND r.kind='original' AND r.status IN('planned','booking','playing') ORDER BY r.release_at,r.id;";
            Sql q(conn, sql.c_str());
            q.i(company_);
            while (q.next())
            {
                ForecastFilm f;
                f.project_id = q.col_i(0);
                f.title = q.col_t(1);
                f.release_at = q.col_i(2);
                f.playing = q.col_t(3) == "playing";
                const std::int64_t paid = last_paid.count(f.project_id) != 0U ? last_paid[f.project_id] : 0;
                if (f.playing && paid > f.release_at)
                {
                    // From what the last week brought: the weeks of a film follow each other in much the same way.
                    const std::size_t week = static_cast<std::size_t>(std::clamp<std::int64_t>((paid - f.release_at) / kWeek - 1, 0, static_cast<std::int64_t>(kReceiptWeekBp.size()) - 1));
                    spread(f, f.release_at, week + 1U, share_of(last_week[f.project_id], 10'000, kReceiptWeekBp[week]));
                }
                else
                {
                    spread(f, std::max(f.release_at, cal::start_of_day(now) - kWeek), 0U, share_of(cost[f.project_id] + q.col_i(4), out.return_pct, 100));
                }
                out.films.push_back(std::move(f));
            }
            if (!q.ok()) return q.fail_into(e);
        }
        {
            Sql q(conn, "SELECT count(*) FROM project p WHERE p.lead_company_id=?1 AND p.origin='career' AND p.stage IN('preproduction','shooting','postproduction','release_ready','suspended') "
                        "AND NOT EXISTS(SELECT 1 FROM release_run r WHERE r.project_id=p.id AND r.status IN('planned','booking','playing'));");
            q.i(company_);
            if (!q.one(out.undated_films, e)) return false;
        }
        {
            // Royalties: a usual month of the last year.
            std::int64_t sum = 0;
            const std::int64_t since = cal::add_months(now, -12);
            for (const Booking& b : bookings_)
            {
                const std::string_view code = kFinanceLineTable[b.line].code;
                if (b.at >= since && (code == "music_royalty" || code == "merchandise_royalty")) sum += b.result;
            }
            for (std::size_t k = 1; k < out.months.size(); ++k) out.months[k].royalties_minor = std::max<std::int64_t>(0, sum) / 12;
        }
        std::int64_t companies = 0; // on the first of a month
        if (!businesses_monthly(conn, company_, now, companies, e)) return false;
        for (std::size_t k = 1; k < out.months.size(); ++k) out.months[k].businesses_minor = companies;
        std::int64_t agreed = out.cash_minor, expected = out.cash_minor;
        for (ForecastMonth& m : out.months)
        {
            const std::int64_t sure = m.agreed_in_minor - m.agreed_out_minor - m.running_minor - m.loans_minor;
            agreed += sure;
            expected += sure + m.cinemas_minor + m.royalties_minor + m.businesses_minor;
            m.balance_agreed_minor = agreed;
            m.balance_expected_minor = expected;
        }
        return true;
    }

    // =====================================================================
    // Tables
    // =====================================================================

    bool FinanceBooks::handles(const std::string& kind) { return kind == "finance_films" || kind == "finance_dues" || kind == "finance_entries"; }

    bool FinanceBooks::page(SqliteConnection& conn, std::int64_t now, const pc::PageRequest& r, pc::QueryPage& out, std::string* e) const
    {
        out = {};
        out.offset = r.offset;
        if (r.offset < 0 || r.limit < 1 || r.limit > 500) return fail(e, "Invalid page window (offset >= 0, limit 1..500).");
        if (r.text.size() > 64U) return fail(e, "Search text is too long.");
        const auto unsorted = [&] { return fail(e, "Unsupported sort '" + r.sort + "' for " + r.kind + "."); };
        const std::string wanted = lower(r.text);
        if (r.kind == "finance_films")
        {
            std::vector<FilmFinance> rows;
            if (!films(conn, rows, e)) return false;
            // A film that went straight to streaming never had a first day in cinemas.
            const auto shown = [](const FilmFinance& f) { return f.released_at.has_value() || f.stage == "released" || f.stage == "catalogue"; };
            rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const FilmFinance& f) {
                if (f.income_minor == 0 && f.cost_minor == 0 && f.set_aside_minor == 0) return true;
                if ((r.role == "released" && !shown(f)) || (r.role == "making" && shown(f))) return true;
                return !wanted.empty() && lower(f.title).find(wanted) == std::string::npos;
            }), rows.end());
            const std::string sort = r.sort.empty() ? "released" : r.sort;
            const bool asc = r.sort.empty() ? false : r.ascending;
            const auto rate = [](const FilmFinance& f) {
                std::int64_t bp = 0;
                const std::int64_t p = f.profit_minor();
                if (f.cost_minor <= 0 || !core::math::mul_div_floor(p < 0 ? -p : p, 10'000, f.cost_minor, bp)) return std::int64_t{0};
                return p < 0 ? -bp : bp;
            };
            if (sort == "released") window(rows, [](const FilmFinance& f) { return f.released_at.value_or(std::numeric_limits<std::int64_t>::max()); }, asc, r, out);
            else if (sort == "title") window(rows, [](const FilmFinance& f) { return lower(f.title); }, asc, r, out);
            else if (sort == "gross") window(rows, [](const FilmFinance& f) { return f.gross_minor; }, asc, r, out);
            else if (sort == "income") window(rows, [](const FilmFinance& f) { return f.income_minor; }, asc, r, out);
            else if (sort == "cost") window(rows, [](const FilmFinance& f) { return f.cost_minor; }, asc, r, out);
            else if (sort == "profit") window(rows, [](const FilmFinance& f) { return f.profit_minor(); }, asc, r, out);
            else if (sort == "return") window(rows, rate, asc, r, out);
            else return unsorted();
            for (const FilmFinance& f : rows)
            {
                pc::QueryRow row;
                put(row, "project_id", f.project_id);
                put(row, "movie_id", f.movie_id);
                put(row, "title", f.title);
                put(row, "genre_name", f.genre);
                put(row, "stage", f.stage);
                put(row, "verdict", f.verdict);
                put_day(row, "released_at", f.released_at);
                put(row, "currency_code", currency_);
                put(row, "budget_minor", f.budget_minor);
                put(row, "planned_minor", f.planned_minor());
                put(row, "paid_minor", f.paid_minor());
                put(row, "gross_minor", f.gross_minor);
                put(row, "cinemas_minor", f.cinemas_minor);
                put(row, "income_minor", f.income_minor);
                put(row, "cost_minor", f.cost_minor);
                put(row, "profit_minor", f.profit_minor());
                put(row, "set_aside_minor", f.set_aside_minor);
                row.emplace_back("return_bp", f.cost_minor > 0 && shown(f) ? number(rate(f)) : pc::QueryValue{});
                put_day(row, "even_at", f.even_at);
                out.rows.push_back(std::move(row));
            }
        }
        else if (r.kind == "finance_dues")
        {
            std::vector<FinanceDue> rows;
            if (!finance_dues(conn, company_, now, rows, e)) return false;
            rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const FinanceDue& d) {
                if ((r.role == "in" && !d.incoming) || (r.role == "out" && d.incoming)) return true;
                return !wanted.empty() && lower(d.film + "\n" + d.party + "\n" + d.detail).find(wanted) == std::string::npos;
            }), rows.end());
            const std::string sort = r.sort.empty() ? "due" : r.sort;
            const bool asc = r.sort.empty() ? true : r.ascending;
            if (sort == "due") window(rows, [&](const FinanceDue& d) { return d.due_at.value_or(asc ? std::numeric_limits<std::int64_t>::max() : -1); }, asc, r, out);
            else if (sort == "amount") window(rows, [](const FinanceDue& d) { return d.amount_minor; }, asc, r, out);
            else if (sort == "film") window(rows, [](const FinanceDue& d) { return lower(d.film); }, asc, r, out);
            else return unsorted();
            for (const FinanceDue& d : rows)
            {
                pc::QueryRow row;
                put(row, "kind", d.kind);
                put(row, "incoming", d.incoming ? 1 : 0);
                put(row, "certain", d.certain ? 1 : 0);
                put(row, "set_aside", d.set_aside ? 1 : 0);
                put_day(row, "due_at", d.due_at);
                put_day(row, "last_at", d.payments > 1 ? std::optional<std::int64_t>(d.last_at) : std::nullopt);
                put(row, "payments", d.payments);
                put(row, "currency_code", currency_);
                put(row, "amount_minor", d.amount_minor);
                put(row, "project_id", d.project_id);
                put(row, "film", d.film);
                put(row, "party", d.party);
                put(row, "detail", d.detail);
                out.rows.push_back(std::move(row));
            }
        }
        else if (r.kind == "finance_entries")
        {
            struct Row
            {
                Booking b;
                std::int64_t balance = 0;
            };
            Span s;
            s.from = std::numeric_limits<std::int64_t>::min();
            s.to = std::numeric_limits<std::int64_t>::max();
            if (!r.format.empty() && r.format != "all" && !span_of(r.format, now, now, s)) return fail(e, "Unknown period.");
            std::unordered_set<std::int64_t> found, found_films;
            if (!wanted.empty())
            {
                std::string like = "%";
                for (char c : r.text)
                {
                    if (c == '%' || c == '_' || c == '\\') like += '\\';
                    like += c;
                }
                like += "%";
                Sql q(conn, "SELECT id FROM journal_entry WHERE company_id=?1 AND currency_code=?2 AND memo LIKE ?3 ESCAPE '\\';");
                q.i(company_).t(currency_).t(like);
                while (q.next()) found.insert(q.col_i(0));
                if (!q.ok()) return q.fail_into(e);
                Sql f(conn, "SELECT p.id FROM project p LEFT JOIN movie m ON m.project_id=p.id WHERE p.lead_company_id=?1 AND COALESCE(m.title,p.working_title) LIKE ?2 ESCAPE '\\';");
                f.i(company_).t(like);
                while (f.next()) found_films.insert(f.col_i(0));
                if (!f.ok()) return f.fail_into(e);
            }
            std::vector<Row> rows;
            std::int64_t balance = 0;
            for (const Booking& b : bookings_)
            {
                balance += b.cash;
                const FinanceLine& line = kFinanceLineTable[b.line];
                if (b.at < s.from || b.at >= s.to || (r.state == "in" && b.cash <= 0) || (r.state == "out" && b.cash >= 0)) continue;
                if ((!r.role.empty() && r.role != line.section) || (r.entity_id > 0 && b.project != r.entity_id)) continue;
                if (!wanted.empty() && found.count(b.entry) == 0U && found_films.count(b.project) == 0U) continue;
                rows.push_back({b, balance});
            }
            const std::string sort = r.sort.empty() ? "at" : r.sort;
            const bool asc = r.sort.empty() ? false : r.ascending;
            if (sort == "at")
            {
                // As the books have them; the newest first when descending.
                if (!asc) std::reverse(rows.begin(), rows.end());
                window(rows, [](const Row&) { return 0; }, true, r, out);
            }
            else if (sort == "in") window(rows, [](const Row& x) { return std::max<std::int64_t>(0, x.b.cash); }, asc, r, out);
            else if (sort == "out") window(rows, [](const Row& x) { return std::max<std::int64_t>(0, -x.b.cash); }, asc, r, out);
            else return unsorted();
            for (const Row& x : rows)
            {
                const FinanceLine& line = kFinanceLineTable[x.b.line];
                pc::QueryRow row;
                Sql q(conn, "SELECT je.memo,(SELECT COALESCE(m.title,p.working_title) FROM project p LEFT JOIN movie m ON m.project_id=p.id WHERE p.id=?2),(SELECT name FROM market WHERE id=?3),"
                            "(SELECT s.period_to FROM settlement s WHERE s.id=CASE WHEN je.source_key GLOB 'settle:*' THEN CAST(substr(je.source_key,8) AS INTEGER) END) FROM journal_entry je WHERE je.id=?1;");
                q.i(x.b.entry).i(x.b.project).i(x.b.market);
                std::string memo, film;
                if (q.next())
                {
                    memo = q.col_t(0);
                    film = q.col_t(1);
                    // The books say when a settlement was made up to the minute; people want to know where and up to which day.
                    if (std::string_view(line.section) == "cinemas" && q.col_opt(3).has_value()) memo = q.col_t(2) + ": tickets up to " + cal::format_date(cal::date_from_minute(q.col_i(3)));
                }
                if (!q.ok()) return q.fail_into(e);
                put(row, "id", x.b.entry);
                put_day(row, "at", x.b.at);
                put(row, "memo", memo);
                put(row, "section", line.section);
                put(row, "section_name", line.section_name);
                put(row, "line_name", line.name);
                put(row, "project_id", x.b.project);
                put(row, "film", film);
                put(row, "currency_code", currency_);
                row.emplace_back("in_minor", x.b.cash > 0 ? number(x.b.cash) : pc::QueryValue{});
                row.emplace_back("out_minor", x.b.cash < 0 ? number(-x.b.cash) : pc::QueryValue{});
                put(row, "result_minor", x.b.result);
                put(row, "balance_minor", x.balance);
                out.rows.push_back(std::move(row));
            }
        }
        else
        {
            return fail(e, "Unknown query kind '" + r.kind + "'.");
        }
        out.ok = true;
        return true;
    }
}
