#include "career_runtime.h"

#include "../../core/platform/utf8_path.h"
#include <chrono>
#include <future>
#include <map>
#include <utility>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    using persistence::sqlite::SqliteConnection;

    const char* career_job_kind_name(CareerJobKind kind) noexcept
    {
        switch (kind)
        {
        case CareerJobKind::Create: return "create";
        case CareerJobKind::Open: return "open";
        case CareerJobKind::Close: return "close";
        case CareerJobKind::Command: return "command";
        case CareerJobKind::Export: return "export";
        case CareerJobKind::Import: return "import";
        case CareerJobKind::ReturnToCopy: return "return_to_copy";
        case CareerJobKind::DeleteCopy: return "delete_copy";
        case CareerJobKind::DeleteCareer: return "delete_career";
        }
        return "unknown";
    }

    CareerRuntime::CareerRuntime(std::filesystem::path careers_root, std::optional<CopyRules> copy_rules)
        : root_(std::move(careers_root)), service_(std::make_unique<CareerService>(root_))
    {
        if (copy_rules.has_value()) service_->keep_copies(*copy_rules);
        worker_ = std::thread([this]() { worker_loop(); });
    }

    CareerRuntime::~CareerRuntime()
    {
        shutdown();
    }

    std::uint64_t CareerRuntime::submit(CareerJob job)
    {
        std::uint64_t id = 0ULL;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_ || pending_.size() >= kMaxPending) return 0ULL;
            id = next_id_++;
            pending_.push_back(Pending{id, std::move(job)});
        }
        cv_.notify_one();
        return id;
    }

    std::vector<CareerJobResult> CareerRuntime::poll(std::size_t max_count)
    {
        std::vector<CareerJobResult> out;
        std::lock_guard<std::mutex> lock(mutex_);
        while (!completed_.empty() && out.size() < max_count)
        {
            out.push_back(std::move(completed_.front()));
            completed_.pop_front();
        }
        return out;
    }

    void CareerRuntime::request_cancel() noexcept
    {
        cancel_.store(true, std::memory_order_relaxed);
    }

    void CareerRuntime::shutdown()
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_ && !worker_.joinable()) return;
            stopping_ = true;
        }
        cancel_.store(true, std::memory_order_relaxed);
        cv_.notify_all();
        if (worker_.joinable()) worker_.join();
        std::lock_guard<std::mutex> lock(reader_mutex_);
        reader_.close();
        reader_uuid_.clear();
    }

    CareerRuntimeSnapshot CareerRuntime::snapshot() const
    {
        CareerRuntimeSnapshot s;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            s = snapshot_;
        }
        s.copy = service_->copy_keeper().report(); // it works on its own, between the jobs
        return s;
    }

    bool CareerRuntime::ensure_reader_locked(std::string& error)
    {
        std::string uuid;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            uuid = published_uuid_;
        }
        if (uuid.empty())
        {
            reader_.close();
            reader_uuid_.clear();
            error = "No career is open.";
            return false;
        }
        if (reader_uuid_ != uuid || !reader_.is_open())
        {
            reader_.close();
            reader_uuid_.clear();
            books_.reset(); // another career, or the same one put back from a copy
            const std::filesystem::path db = root_ / uuid / "career.sqlite3";
            if (!reader_.open(core::platform::utf8_from_path(db), false) || !reader_.execute("PRAGMA query_only=1;") ||
                !reader_.execute("PRAGMA busy_timeout=2000;"))
            {
                error = "Unable to open read connection: " + reader_.last_error();
                reader_.close();
                return false;
            }
            reader_uuid_ = uuid;
        }
        return true;
    }

    pc::QueryPage CareerRuntime::page(const pc::PageRequest& request)
    {
        std::lock_guard<std::mutex> lock(reader_mutex_);
        std::string error;
        if (!ensure_reader_locked(error))
        {
            pc::QueryPage failed;
            failed.error = error;
            return failed;
        }
        if (FinanceBooks::handles(request.kind))
        {
            pc::QueryPage page;
            if (!with_books_locked([&](SqliteConnection& conn, std::int64_t now, std::string* e) { return books_.page(conn, now, request, page, e); }, error))
            {
                page.ok = false;
                page.error = error;
            }
            return page;
        }
        return pc::query_page(reader_, request);
    }

    bool CareerRuntime::talent_quote_for_player(std::int64_t person_id, const std::string& role_kind, std::int64_t& out_fee_minor,
                                                std::string& error)
    {
        std::int64_t player = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
        }
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!ensure_reader_locked(error)) return false;
        if (player <= 0)
        {
            error = "No player studio.";
            return false;
        }
        // Read-only: the quote uses public popularity, track record and the current ticket price.
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        const bool ok = talent_quote(reader_, person_id, player, role_kind, out_fee_minor, &error);
        reader_.execute("COMMIT;");
        return ok;
    }

    bool CareerRuntime::share_quote_for_player(std::int64_t role_id, std::int64_t person_id, ShareQuote& out, std::string& error)
    {
        std::int64_t player = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
        }
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!ensure_reader_locked(error)) return false;
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        const bool ok = share_quote(reader_, player, role_id, person_id, out, &error);
        reader_.execute("COMMIT;");
        return ok;
    }

    bool CareerRuntime::genre_outlook_for_player(const std::string& genre, const std::string& second, GenreOutlook& out, std::string& error)
    {
        std::lock_guard<std::mutex> lock(reader_mutex_);
        return read_for_player_locked([&](SqliteConnection& c, std::int64_t player, std::int64_t, std::string* e) { return genre_outlook(c, player, genre, second, out, e); }, error);
    }

    bool CareerRuntime::plan_view_for_player(std::int64_t project_id, PlanView& out, std::string& error)
    {
        std::lock_guard<std::mutex> lock(reader_mutex_);
        return read_for_player_locked([&](SqliteConnection& c, std::int64_t player, std::int64_t, std::string* e) { return plan_view(c, player, project_id, out, e); }, error);
    }

    bool CareerRuntime::plan_quote_for_player(std::int64_t project_id, const ShootPlan& plan, PlanQuote& out, std::string& error)
    {
        std::lock_guard<std::mutex> lock(reader_mutex_);
        return read_for_player_locked([&](SqliteConnection& c, std::int64_t player, std::int64_t, std::string* e) { return quote_plan(c, player, project_id, plan, out, e); }, error);
    }

    bool CareerRuntime::wishes_for_player(std::vector<Wish>& out, std::string& error)
    {
        std::lock_guard<std::mutex> lock(reader_mutex_);
        return read_for_player_locked([&](SqliteConnection& c, std::int64_t player, std::int64_t now, std::string* e) { return wish_list(c, player, now, out, e); }, error);
    }

    bool CareerRuntime::wish_parts_for_player(std::int64_t person_id, std::vector<WishPart>& out, std::string& error)
    {
        std::lock_guard<std::mutex> lock(reader_mutex_);
        return read_for_player_locked([&](SqliteConnection& c, std::int64_t player, std::int64_t now, std::string* e) { return wish_parts(c, player, now, person_id, out, e); }, error);
    }

    bool CareerRuntime::phase_choices_for_player(std::int64_t phase_id, std::vector<PhaseFilm>& out, std::int64_t& now_out, std::string& error)
    {
        std::lock_guard<std::mutex> lock(reader_mutex_);
        return read_for_player_locked(
            [&](SqliteConnection& c, std::int64_t player, std::int64_t now, std::string* e)
            {
                now_out = now;
                return phase_choices(c, player, now, phase_id, out, e);
            },
            error);
    }

    bool CareerRuntime::film_outlook_for_player(std::int64_t project_id, FilmOutlook& out, std::string& error)
    {
        std::lock_guard<std::mutex> lock(reader_mutex_);
        return read_for_player_locked([&](SqliteConnection& c, std::int64_t player, std::int64_t now, std::string* e) { return film_outlook(c, player, project_id, now, out, e); }, error);
    }

    bool CareerRuntime::casting_desk_for_player(const CastingSearch& search, CastingDesk& out, std::string& error)
    {
        std::lock_guard<std::mutex> lock(reader_mutex_);
        return read_for_player_locked([&](SqliteConnection& c, std::int64_t player, std::int64_t now, std::string* e) { return casting_desk(c, player, now, search, out, e); }, error);
    }

    bool CareerRuntime::character_ideas_for_player(std::uint32_t seed, Gender wanted, std::size_t count, std::vector<CharacterIdea>& out, std::string& error)
    {
        std::lock_guard<std::mutex> lock(reader_mutex_);
        return read_for_player_locked(
            [&](SqliteConnection& c, std::int64_t player, std::int64_t, std::string* e)
            {
                studio_detail::CompanyInfo studio;
                if (!studio_detail::load_company(c, player, studio, e)) return false;
                out = character_ideas(seed, name_style_of_market(c, studio.home_market_id), count, wanted);
                return true;
            },
            error);
    }

    bool CareerRuntime::team_fame_for_player(std::int64_t project_id, std::int64_t& out_main, std::int64_t& out_more, std::string& error)
    {
        out_main = out_more = 0;
        std::int64_t player = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
        }
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!ensure_reader_locked(error)) return false;
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        studio_detail::CompanyInfo studio;
        studio_detail::ProjectInfo film;
        TeamFame names;
        bool ok = studio_detail::load_company(reader_, player, studio, &error) && studio_detail::load_project(reader_, project_id, film, &error);
        if (ok && (studio.id == 0 || film.id == 0 || film.company_id != player))
        {
            error = "Project not found.";
            ok = false;
        }
        ok = ok && project_fame(reader_, project_id, studio.home_market_id, names, &error);
        reader_.execute("COMMIT;");
        out_main = names.main;
        out_more = names.total() - names.main;
        return ok;
    }

    bool CareerRuntime::earning_steps_for_player(std::array<std::int64_t, 3>& out, std::string& error)
    {
        out = {};
        std::lock_guard<std::mutex> lock(reader_mutex_);
        return ensure_reader_locked(error) && earning_steps(reader_, out, &error);
    }

    bool CareerRuntime::budgets_for_player(std::vector<std::pair<std::string, std::int64_t>>& out, std::string& error)
    {
        out.clear();
        std::int64_t player = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
        }
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!ensure_reader_locked(error)) return false;
        if (player <= 0)
        {
            error = "No player studio.";
            return false;
        }
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        std::int64_t scale = kOldMoneyScale;
        bool ok = money_scale(reader_, scale, &error);
        for (BudgetTier t : kAllTiers)
        {
            std::int64_t cost = 0;
            if (t == BudgetTier::Mega && !realistic(scale)) continue;
            ok = ok && cost_worth(reader_, player, tier_tickets(t), cost, &error);
            if (ok) out.emplace_back(budget_tier_name(t), cost);
        }
        reader_.execute("COMMIT;");
        return ok;
    }

    bool CareerRuntime::award_entry_options_for_player(std::int64_t award_event_id, AwardEntryOptions& out, std::string& error)
    {
        std::int64_t player = 0, now = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
            now = snapshot_.summary.current_minute;
        }
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!ensure_reader_locked(error)) return false;
        if (player <= 0)
        {
            error = "No player studio.";
            return false;
        }
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        const bool ok = award_entry_options(reader_, player, now, award_event_id, out, &error);
        reader_.execute("COMMIT;");
        return ok;
    }

    bool CareerRuntime::format_options_for_player(std::int64_t project_id, FormatOptions& out, std::string& error)
    {
        std::int64_t player = 0, now = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
            now = snapshot_.summary.current_minute;
        }
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!ensure_reader_locked(error)) return false;
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        const bool ok = player > 0 && format_options(reader_, player, project_id, now, out, &error);
        reader_.execute("COMMIT;");
        if (ok && out.project_id == 0) error = "Premium formats are shown for your own projects only.";
        return ok && out.project_id != 0;
    }

    bool CareerRuntime::dub_options_for_player(std::int64_t project_id, DubOptions& out, std::string& error)
    {
        std::int64_t player = 0, now = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
            now = snapshot_.summary.current_minute;
        }
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!ensure_reader_locked(error)) return false;
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        const bool ok = player > 0 && dub_options(reader_, player, project_id, now, {}, out, &error);
        reader_.execute("COMMIT;");
        if (ok && out.project_id == 0) error = "Dubs are shown for your own films only.";
        return ok && out.project_id != 0;
    }

    bool CareerRuntime::license_quote_for_player(std::int64_t movie_id, std::int64_t platform_id, const LicenseTerms& terms, LicenseQuote& out,
                                                 std::string& error)
    {
        std::int64_t player = 0, now = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
            now = snapshot_.summary.current_minute;
        }
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!ensure_reader_locked(error)) return false;
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        const bool ok = player > 0 && license_quote(reader_, player, movie_id, platform_id, terms, now, out, &error);
        reader_.execute("COMMIT;");
        return ok;
    }

    bool CareerRuntime::rights_quote_for_player(RightsKind kind, std::int64_t movie_id, std::int64_t buyer_id, const RightsTerms& terms, RightsQuote& out, std::string& error)
    {
        std::int64_t player = 0, now = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
            now = snapshot_.summary.current_minute;
        }
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!ensure_reader_locked(error)) return false;
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        const bool ok = player > 0 && rights_quote(reader_, player, kind, movie_id, buyer_id, terms, now, out, &error);
        reader_.execute("COMMIT;");
        return ok;
    }

    bool CareerRuntime::franchise_outlook_for_player(std::int64_t project_id, std::int64_t franchise_id, std::int64_t release_at, FranchiseOutlook& out, std::string& error)
    {
        std::int64_t player = 0, now = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
            now = snapshot_.summary.current_minute;
        }
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!ensure_reader_locked(error)) return false;
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        const bool ok = player > 0 && franchise_outlook(reader_, project_id, franchise_id, std::max(release_at, now), out, &error);
        reader_.execute("COMMIT;");
        return ok;
    }

    bool CareerRuntime::rerelease_outlook_for_player(const ReturnRequest& request, RereleaseOutlook& out, std::string& error)
    {
        std::int64_t player = 0, now = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
            now = snapshot_.summary.current_minute;
        }
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!ensure_reader_locked(error)) return false;
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        const bool ok = player > 0 && rerelease_outlook(reader_, player, request, now, out, &error);
        reader_.execute("COMMIT;");
        return ok;
    }

    bool CareerRuntime::clash_outlook_for_player(std::int64_t market_id, std::int64_t week_from, ClashOutlook& out, std::string& error)
    {
        std::int64_t player = 0, now = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
            now = snapshot_.summary.current_minute;
        }
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!ensure_reader_locked(error)) return false;
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        const bool ok = player > 0 && clash_outlook(reader_, player, market_id, week_from, now, out, &error);
        reader_.execute("COMMIT;");
        return ok;
    }

    bool CareerRuntime::edition_options_for_player(std::int64_t movie_id, EditionOptions& out, std::string& error)
    {
        std::int64_t player = 0, now = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
            now = snapshot_.summary.current_minute;
        }
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!ensure_reader_locked(error)) return false;
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        const bool ok = player > 0 && edition_options(reader_, player, movie_id, now, out, &error);
        reader_.execute("COMMIT;");
        return ok;
    }

    bool CareerRuntime::showcase_options_for_player(ShowcaseOptions& out, std::string& error)
    {
        std::int64_t player = 0, now = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
            now = snapshot_.summary.current_minute;
        }
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!ensure_reader_locked(error)) return false;
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        const bool ok = player > 0 && showcase_options(reader_, player, now, out, &error);
        reader_.execute("COMMIT;");
        return ok;
    }

    bool CareerRuntime::partner_terms_for_player(std::int64_t project_id, std::int64_t studio_id, const PartnerTerms& terms, PartnerQuote& out, std::string& error)
    {
        std::int64_t player = 0, now = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
            now = snapshot_.summary.current_minute;
        }
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!ensure_reader_locked(error)) return false;
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        const bool ok = player > 0 && partner_quote(reader_, player, project_id, studio_id, terms, now, out, &error);
        reader_.execute("COMMIT;");
        return ok;
    }

    bool CareerRuntime::crossover_quote_for_player(std::int64_t film_id, CrossoverQuote& out, std::string& error)
    {
        std::int64_t player = 0, now = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
            now = snapshot_.summary.current_minute;
        }
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!ensure_reader_locked(error)) return false;
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        const bool ok = player > 0 && crossover_quote(reader_, player, film_id, now, out, &error);
        reader_.execute("COMMIT;");
        return ok;
    }

    bool CareerRuntime::effects_options_for_player(std::int64_t project_id, EffectsOptions& out, std::string& error)
    {
        std::int64_t player = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
        }
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!ensure_reader_locked(error)) return false;
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        const bool ok = player > 0 && effects_options(reader_, player, project_id, out, &error);
        reader_.execute("COMMIT;");
        return ok;
    }

    bool CareerRuntime::publicity_options_for_player(std::int64_t project_id, PublicityOptions& out, std::string& error)
    {
        std::int64_t player = 0;
        std::int64_t now = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
            now = snapshot_.summary.current_minute;
        }
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!ensure_reader_locked(error)) return false;
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        const bool ok = player > 0 && publicity_options(reader_, player, project_id, now, out, &error);
        reader_.execute("COMMIT;");
        return ok;
    }

    bool CareerRuntime::studio_money_for_player(std::int64_t amount_minor, StudioMoney& out, std::string& error)
    {
        std::int64_t player = 0;
        std::int64_t now = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
            now = snapshot_.summary.current_minute;
        }
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!ensure_reader_locked(error)) return false;
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        const bool ok = player > 0 && studio_money(reader_, player, now, amount_minor, out, &error);
        reader_.execute("COMMIT;");
        return ok;
    }

    bool CareerRuntime::with_books_locked(const std::function<bool(SqliteConnection&, std::int64_t, std::string*)>& read, std::string& error)
    {
        std::int64_t player = 0;
        std::int64_t now = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
            now = snapshot_.summary.current_minute;
        }
        if (!ensure_reader_locked(error)) return false;
        if (player <= 0)
        {
            error = "No player studio.";
            return false;
        }
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        const bool ok = books_.update(reader_, player, &error) && read(reader_, now, &error);
        reader_.execute("COMMIT;");
        return ok;
    }

    bool CareerRuntime::read_for_player_locked(const std::function<bool(SqliteConnection&, std::int64_t, std::int64_t, std::string*)>& read, std::string& error)
    {
        std::int64_t player = 0;
        std::int64_t now = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
            now = snapshot_.summary.current_minute;
        }
        if (!ensure_reader_locked(error)) return false;
        if (player <= 0)
        {
            error = "No player studio.";
            return false;
        }
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        const bool ok = read(reader_, player, now, &error);
        reader_.execute("COMMIT;");
        return ok;
    }

    bool CareerRuntime::businesses_for_player(BusinessesView& out, std::string& error)
    {
        std::lock_guard<std::mutex> lock(reader_mutex_);
        return read_for_player_locked([&](SqliteConnection& conn, std::int64_t player, std::int64_t now, std::string* e) { return businesses_view(conn, player, now, out, e); }, error);
    }

    bool CareerRuntime::founding_for_player(BusinessKind kind, std::int64_t market_id, std::int64_t size, FoundingQuote& out, std::string& error)
    {
        std::lock_guard<std::mutex> lock(reader_mutex_);
        return read_for_player_locked([&](SqliteConnection& conn, std::int64_t player, std::int64_t now, std::string* e) { return founding_quote(conn, player, now, kind, market_id, size, out, e); }, error);
    }

    bool CareerRuntime::finance_report_for_player(const std::string& period, FinanceReport& out, std::string& error)
    {
        std::lock_guard<std::mutex> lock(reader_mutex_);
        return with_books_locked([&](SqliteConnection& conn, std::int64_t now, std::string* e) { return books_.report(conn, now, period, out, e); }, error);
    }

    bool CareerRuntime::film_finance_for_player(std::int64_t project_id, FilmFinanceDetail& out, std::string& error)
    {
        std::lock_guard<std::mutex> lock(reader_mutex_);
        return with_books_locked([&](SqliteConnection& conn, std::int64_t now, std::string* e) { return books_.film(conn, project_id, now, out, e); }, error);
    }

    bool CareerRuntime::my_studio_for_player(MyStudio& out, std::string& error)
    {
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!read_for_player_locked([&](SqliteConnection& c, std::int64_t player, std::int64_t now, std::string* e) { return my_studio(c, player, now, out, e); }, error)) return false;
        std::vector<FilmFinance> money;
        if (!with_books_locked([&](SqliteConnection& conn, std::int64_t, std::string* e) { return books_.films(conn, money, e); }, error)) return false;
        std::map<std::int64_t, const FilmFinance*> by_project;
        for (const FilmFinance& f : money) by_project.emplace(f.project_id, &f);
        for (StudioFilm& f : out.films)
        {
            const auto m = by_project.find(f.project_id);
            if (m == by_project.end()) continue;
            f.income_minor = m->second->income_minor;
            f.cost_minor = m->second->cost_minor;
        }
        return true;
    }

    bool CareerRuntime::film_badges_for_player(std::int64_t movie_id, std::vector<FilmBadge>& out, std::string& error)
    {
        std::lock_guard<std::mutex> lock(reader_mutex_);
        return read_for_player_locked([&](SqliteConnection& c, std::int64_t, std::int64_t, std::string* e) { return film_badges(c, movie_id, out, e); }, error);
    }

    bool CareerRuntime::finance_months_for_player(std::vector<FinanceMonth>& out, std::string& error)
    {
        std::lock_guard<std::mutex> lock(reader_mutex_);
        return with_books_locked([&](SqliteConnection&, std::int64_t now, std::string*) { books_.months(now, out); return true; }, error);
    }

    bool CareerRuntime::finance_forecast_for_player(FinanceForecast& out, std::string& error)
    {
        std::lock_guard<std::mutex> lock(reader_mutex_);
        return with_books_locked([&](SqliteConnection& conn, std::int64_t now, std::string* e) { return books_.forecast(conn, now, out, e); }, error);
    }

    bool CareerRuntime::distribution_quote_for_player(std::int64_t project_id, std::int64_t market_id, std::int64_t distributor_id,
                                                      DistributionQuote& out, std::string& error)
    {
        std::int64_t player = 0;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            player = snapshot_.summary.player_company_id;
        }
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!ensure_reader_locked(error)) return false;
        if (!reader_.execute("BEGIN;"))
        {
            error = reader_.last_error();
            return false;
        }
        // Audience interest in a rival's film is private: quotes are for the player's own films only.
        std::int64_t owner = 0;
        const std::string sql = "SELECT COALESCE((SELECT lead_company_id FROM project WHERE id=" + std::to_string(project_id) + "),0);";
        if (!reader_.query_int64(sql.c_str(), owner) || player <= 0 || owner != player)
        {
            reader_.execute("COMMIT;");
            error = "Quotes are only available for your own films.";
            return false;
        }
        const bool ok = quote_distribution(reader_, project_id, market_id, distributor_id, out, &error);
        reader_.execute("COMMIT;");
        return ok;
    }

    bool CareerRuntime::run_on_worker(const std::function<void(CareerService&)>& fn)
    {
        auto done = std::make_shared<std::promise<void>>();
        std::future<void> finished = done->get_future();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_) return false;
            worker_calls_.push_back([fn, done](CareerService& service) {
                fn(service);
                done->set_value();
            });
        }
        cv_.notify_one();
        finished.wait();
        return true;
    }

    void CareerRuntime::publish_snapshot(bool busy, const std::string& running)
    {
        CareerRuntimeSnapshot next;
        next.busy = busy;
        next.running_job = running;
        next.open = service_->is_open();
        std::error_code ec;
        const std::filesystem::space_info space = std::filesystem::space(root_, ec);
        if (!ec) next.free_bytes = static_cast<std::int64_t>(space.available);
        if (next.open)
        {
            std::string ignored;
            if (!service_->summary(next.summary, &ignored)) next.summary = pc::CareerSummary();
            next.progress_minute = next.summary.current_minute;
        }
        std::lock_guard<std::mutex> lock(snapshot_mutex_);
        snapshot_ = std::move(next);
        published_uuid_ = service_->is_open() ? service_->open_uuid() : std::string();
    }

    void CareerRuntime::worker_loop()
    {
        for (;;)
        {
            Pending job;
            std::function<void(CareerService&)> call;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait(lock, [this]() { return stopping_ || !pending_.empty() || !worker_calls_.empty(); });
                if (!worker_calls_.empty())
                {
                    call = std::move(worker_calls_.front());
                    worker_calls_.pop_front();
                }
                else if (!pending_.empty() && !stopping_)
                {
                    job = std::move(pending_.front());
                    pending_.pop_front();
                }
                else if (stopping_)
                {
                    break;
                }
            }

            if (call)
            {
                call(*service_);
                publish_snapshot(false, std::string());
                continue;
            }

            CareerJobResult result = run_job(job.id, job.job);
            {
                std::lock_guard<std::mutex> lock(mutex_);
                // Bounded: Godot polls every frame, so dropping the oldest result is a last resort.
                if (completed_.size() >= kMaxCompleted) completed_.pop_front();
                completed_.push_back(std::move(result));
            }
        }

        // Drain unexecuted calls so no caller of run_on_worker waits forever.
        std::deque<std::function<void(CareerService&)>> leftover;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            leftover.swap(worker_calls_);
        }
        for (auto& call : leftover) call(*service_);

        {
            std::lock_guard<std::mutex> lock(reader_mutex_);
            reader_.close();
            reader_uuid_.clear();
        }
        service_->close_career();
        publish_snapshot(false, std::string());
    }

    CareerJobResult CareerRuntime::run_job(std::uint64_t id, const CareerJob& job)
    {
        const auto started = std::chrono::steady_clock::now();
        CareerJobResult result;
        result.job_id = id;
        result.kind = job.kind;

        // A cancel only targets work that is running; a fresh job starts clean.
        cancel_.store(false, std::memory_order_relaxed);
        publish_snapshot(true, career_job_kind_name(job.kind));

        // Lifecycle jobs replace or rename the database file: release the UI
        // reader first (Windows cannot rename over an open file).
        if (job.kind != CareerJobKind::Command)
        {
            std::lock_guard<std::mutex> lock(reader_mutex_);
            reader_.close();
            reader_uuid_.clear();
        }

        std::string error;
        switch (job.kind)
        {
        case CareerJobKind::Create:
        {
            std::string uuid;
            result.ok = service_->create_career(job.setup, uuid, &error);
            result.uuid = uuid;
            break;
        }
        case CareerJobKind::Open:
            result.ok = service_->open_career(job.uuid, &error);
            result.uuid = job.uuid;
            break;
        case CareerJobKind::Close:
            service_->close_career();
            result.ok = true;
            break;
        case CareerJobKind::Command:
        {
            const AdvanceProgress progress = [this](std::int64_t reached, std::int64_t events) {
                std::lock_guard<std::mutex> lock(snapshot_mutex_);
                snapshot_.progress_minute = reached;
                snapshot_.progress_events = events;
            };
            result.command = service_->execute(job.command, &cancel_, progress);
            result.ok = result.command.ok;
            result.status = result.command.status;
            result.error_code = result.command.error_code;
            error = result.command.error;
            result.uuid = service_->open_uuid();
            break;
        }
        case CareerJobKind::Export:
            result.ok = service_->export_career(job.path, &error);
            result.uuid = service_->open_uuid();
            break;
        case CareerJobKind::Import:
        {
            const ImportResult imported = service_->import_career(job.path, job.replace_existing);
            result.ok = imported.ok;
            result.uuid = imported.uuid;
            error = imported.error;
            break;
        }
        case CareerJobKind::ReturnToCopy:
            result.ok = service_->return_to_copy(job.uuid, job.path, &error);
            result.uuid = job.uuid;
            break;
        case CareerJobKind::DeleteCopy:
            result.ok = service_->delete_copy(job.uuid, job.path, &error);
            result.uuid = job.uuid;
            break;
        case CareerJobKind::DeleteCareer:
            result.ok = service_->delete_career(job.uuid, &error);
            result.uuid = job.uuid;
            break;
        }
        if (!result.ok)
        {
            if (result.error_code.empty()) result.error_code = trouble_code(service_->last_trouble());
            result.technical = service_->last_technical();
        }

        if (result.status.empty()) result.status = result.ok ? "completed" : "failed";
        result.error = error;
        cancel_.store(false, std::memory_order_relaxed);
        publish_snapshot(false, std::string());
        result.elapsed_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        return result;
    }
}
