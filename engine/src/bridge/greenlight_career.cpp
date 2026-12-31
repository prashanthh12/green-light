#include "greenlight_career.h"

#include "../application/career/release_operations.h"

#include "../application/career/coproductions.h"
#include "../application/career/career_world_builder.h"
#include "../application/career/studio_rules.h"
#include "../application/career/world_data_pack.h"
#include "../core/calendar/civil_calendar.h"
#include "../core/platform/utf8_path.h"

#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <system_error>

using namespace godot;

namespace
{
    namespace ac = greenlight::application::career;
    namespace dc = greenlight::domain::career;
    namespace pc = greenlight::persistence::career;
    namespace cal = greenlight::core::calendar;
    namespace plat = greenlight::core::platform;

    std::string to_std(const String &s)
    {
        const CharString utf8 = s.utf8();
        return utf8.get_data() ? std::string(utf8.get_data()) : std::string();
    }

    String to_godot(const std::string &s)
    {
        return String::utf8(s.c_str());
    }

    String resolve_path(const String &path)
    {
        if (path.begins_with("user://") || path.begins_with("res://"))
        {
            return ProjectSettings::get_singleton()->globalize_path(path);
        }
        return path;
    }

    const char *kWeekdays[7] = {"Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"};
    const char *kMonths[12] = {"January", "February", "March", "April", "May", "June",
                               "July", "August", "September", "October", "November", "December"};

    const char *tier_key(dc::CapitalTier t)
    {
        switch (t)
        {
        case dc::CapitalTier::Indie: return "indie";
        case dc::CapitalTier::Established: return "established";
        case dc::CapitalTier::Major: return "major";
        case dc::CapitalTier::Custom: return "custom";
        }
        return "established";
    }

    std::string money_text(int64_t minor, int32_t scale, const std::string &symbol)
    {
        scale = std::clamp(scale, 0, 6);
        const bool negative = minor < 0;
        // Magnitude without overflow for INT64_MIN.
        const uint64_t magnitude = negative ? static_cast<uint64_t>(-(minor + 1)) + 1ULL : static_cast<uint64_t>(minor);
        uint64_t divisor = 1ULL;
        for (int32_t i = 0; i < scale; ++i) divisor *= 10ULL;
        const std::string whole = std::to_string(magnitude / divisor);
        std::string grouped;
        grouped.reserve(whole.size() + whole.size() / 3U);
        for (std::size_t i = 0; i < whole.size(); ++i)
        {
            if (i != 0U && (whole.size() - i) % 3U == 0U) grouped.push_back(',');
            grouped.push_back(whole[i]);
        }
        std::string out = negative ? "-" : "";
        // "$5", "R$5", but "INR 5" and "Ru 5": only letters keep their distance.
        if (!symbol.empty()) out += std::isalpha(static_cast<unsigned char>(symbol.back())) != 0 ? symbol + " " : symbol;
        out += grouped;
        if (scale > 0)
        {
            std::string frac = std::to_string(magnitude % divisor);
            while (frac.size() < static_cast<std::size_t>(scale)) frac.insert(frac.begin(), '0');
            out += "." + frac;
        }
        return out;
    }

    /** "$312.5M", "$1.24bn", and the way Indian film pages count: "\xE2\x82\xB9""432 crore", "\xE2\x82\xB9""45.2 lakh". Smaller amounts in full, without cents. */
    std::string short_money_text(int64_t minor, int32_t scale, const std::string &symbol)
    {
        int64_t unit = 1;
        for (int32_t i = 0; i < std::clamp(scale, 0, 6); ++i) unit *= 10;
        const int64_t whole = std::llabs(minor / unit);
        struct Step
        {
            int64_t from;
            const char *name;
        };
        const bool indian = symbol == "\xE2\x82\xB9";
        const Step steps[2] = {indian ? Step{10'000'000, " crore"} : Step{1'000'000'000, "bn"}, indian ? Step{100'000, " lakh"} : Step{1'000'000, "M"}};
        for (const Step &s : steps)
        {
            if (whole < s.from) continue;
            // Four figures at most, so 1.24 and 12.4 but 124 and 1,240.
            const int decimals = whole >= s.from * 100 ? 0 : (whole >= s.from * 10 ? 1 : 2);
            int64_t ten = 1;
            for (int i = 0; i < decimals; ++i) ten *= 10;
            const int64_t v = (whole / (s.from / 100) * ten / 10 + 5) / 10;
            std::string text = money_text((minor < 0 ? -1 : 1) * (v / ten), 0, symbol);
            if (decimals > 0)
            {
                std::string frac = std::to_string(v % ten);
                while (static_cast<int>(frac.size()) < decimals) frac.insert(frac.begin(), '0');
                while (!frac.empty() && frac.back() == '0') frac.pop_back();
                if (!frac.empty()) text += "." + frac;
            }
            return text + s.name;
        }
        return money_text(minor / unit, 0, symbol);
    }

    bool parse_setup(const Dictionary &d, dc::CareerSetup &out, std::string &error)
    {
        out = dc::CareerSetup();
        out.studio_name = to_std(String(d.get("studio_name", "")).strip_edges());
        out.founder_name = to_std(String(d.get("founder_name", "")).strip_edges());
        out.home_market_code = to_std(String(d.get("home_market_code", "IND")));
        out.start_year = static_cast<int32_t>(int64_t(d.get("start_year", int64_t(dc::kDefaultStartYear))));
        out.seed = static_cast<uint32_t>(int64_t(d.get("seed", int64_t(2026))) & 0xFFFFFFFFLL);
        out.custom_capital_tickets_worth = int64_t(d.get("custom_capital_tickets_worth", int64_t(0)));
        out.difficulty = to_std(String(d.get("difficulty", "standard")));

        const std::string tier = to_std(String(d.get("capital_tier", "established")));
        if (tier == "indie") out.capital_tier = dc::CapitalTier::Indie;
        else if (tier == "established") out.capital_tier = dc::CapitalTier::Established;
        else if (tier == "major") out.capital_tier = dc::CapitalTier::Major;
        else if (tier == "custom") out.capital_tier = dc::CapitalTier::Custom;
        else
        {
            error = "Unknown capital preset: " + tier;
            return false;
        }

        const std::string size = to_std(String(d.get("world_size", "standard")));
        if (size == "tiny") out.world_size = dc::WorldSize::Tiny;
        else if (size == "mvp") out.world_size = dc::WorldSize::Mvp;
        else if (size == "standard") out.world_size = dc::WorldSize::Standard;
        else if (size == "medium") out.world_size = dc::WorldSize::Medium;
        else
        {
            error = "Unknown world size: " + size;
            return false;
        }
        return ac::validate_career_setup(out, &error);
    }

    Dictionary minute_info(int64_t minute)
    {
        Dictionary d;
        const cal::CivilDateTime dt = cal::datetime_from_minute(minute);
        const uint32_t wd = cal::weekday_from_minute(minute);
        d["minute"] = minute;
        d["year"] = static_cast<int64_t>(dt.date.year);
        d["month"] = static_cast<int64_t>(dt.date.month);
        d["day"] = static_cast<int64_t>(dt.date.day);
        d["hour"] = static_cast<int64_t>(dt.hour);
        d["minute_of_hour"] = static_cast<int64_t>(dt.minute);
        d["weekday"] = static_cast<int64_t>(wd);
        d["weekday_name"] = String(kWeekdays[wd % 7U]);
        d["month_name"] = String(kMonths[(dt.date.month + 11U) % 12U]);
        d["date"] = to_godot(cal::format_date(dt.date));
        d["date_time"] = to_godot(cal::format_minute(minute));
        d["long_date"] = String(kWeekdays[wd % 7U]) + ", " + String::num_int64(dt.date.day) + " " +
                         String(kMonths[(dt.date.month + 11U) % 12U]) + " " + String::num_int64(dt.date.year);
        return d;
    }

    Dictionary summary_dict(const pc::CareerSummary &s)
    {
        Dictionary d;
        d["uuid"] = to_godot(s.uuid);
        d["studio_name"] = to_godot(s.studio_name);
        d["founder_name"] = to_godot(s.founder_name);
        d["start_minute"] = s.start_minute;
        d["current_minute"] = s.current_minute;
        d["current"] = minute_info(s.current_minute);
        d["revision"] = s.revision;
        d["player_company_id"] = s.player_company_id;
        d["home_market_id"] = s.home_market_id;
        d["home_market_name"] = to_godot(s.home_market_name);
        d["currency_code"] = to_godot(s.currency_code);
        d["currency_symbol"] = to_godot(s.currency_symbol);
        d["minor_scale"] = s.minor_scale;
        d["cash_minor"] = s.cash_minor;
        d["cash_text"] = to_godot(money_text(s.cash_minor, static_cast<int32_t>(s.minor_scale), s.currency_symbol));
        d["unread_inbox"] = s.unread_inbox;
        d["pending_decisions"] = s.pending_decisions;
        d["blocking_decisions"] = s.blocking_decisions;
        d["next_event_minute"] = s.next_event_minute;
        d["next_event_kind"] = to_godot(s.next_event_kind);
        d["next_event_date"] = s.next_event_minute >= 0 ? to_godot(cal::format_minute(s.next_event_minute)) : String();
        d["markets"] = s.markets;
        d["companies"] = s.companies;
        d["people"] = s.people;
        d["movies"] = s.movies;
        d["reputation"] = s.reputation;
        d["committed_minor"] = s.committed_minor;
        d["available_minor"] = s.cash_minor - s.committed_minor;
        d["available_text"] = to_godot(money_text(s.cash_minor - s.committed_minor, static_cast<int32_t>(s.minor_scale), s.currency_symbol));
        d["films_released"] = s.films_released;
        d["world_preset"] = to_godot(s.world_preset);
        d["seed"] = s.seed;
        return d;
    }

    Variant value_of(const pc::QueryValue &v)
    {
        switch (v.kind)
        {
        case pc::QueryValue::Kind::Int: return Variant(v.i);
        case pc::QueryValue::Kind::Text: return Variant(to_godot(v.s));
        case pc::QueryValue::Kind::Null:
        default: return Variant();
        }
    }
}

GreenlightCareer::GreenlightCareer() = default;

GreenlightCareer::~GreenlightCareer()
{
    shutdown();
}

void GreenlightCareer::_bind_methods()
{
    ClassDB::bind_method(D_METHOD("set_careers_dir", "dir_path"), &GreenlightCareer::set_careers_dir);
    ClassDB::bind_method(D_METHOD("get_careers_dir"), &GreenlightCareer::get_careers_dir);
    ClassDB::bind_method(D_METHOD("shutdown"), &GreenlightCareer::shutdown);

    ClassDB::bind_method(D_METHOD("list_careers"), &GreenlightCareer::list_careers);
    ClassDB::bind_method(D_METHOD("list_copies", "uuid"), &GreenlightCareer::list_copies);
    ClassDB::bind_method(D_METHOD("submit_return_to_copy", "uuid", "file"), &GreenlightCareer::submit_return_to_copy);
    ClassDB::bind_method(D_METHOD("submit_delete_copy", "uuid", "file"), &GreenlightCareer::submit_delete_copy);
    ClassDB::bind_method(D_METHOD("submit_delete_career", "uuid"), &GreenlightCareer::submit_delete_career);
    ClassDB::bind_method(D_METHOD("get_home_market_choices", "start_year"), &GreenlightCareer::get_home_market_choices);
    ClassDB::bind_method(D_METHOD("get_setup_limits"), &GreenlightCareer::get_setup_limits);
    ClassDB::bind_method(D_METHOD("validate_setup", "setup"), &GreenlightCareer::validate_setup);

    ClassDB::bind_method(D_METHOD("submit_create_career", "setup"), &GreenlightCareer::submit_create_career);
    ClassDB::bind_method(D_METHOD("submit_open_career", "uuid"), &GreenlightCareer::submit_open_career);
    ClassDB::bind_method(D_METHOD("submit_close_career"), &GreenlightCareer::submit_close_career);
    ClassDB::bind_method(
        D_METHOD("submit_advance", "command_id", "target_minute", "stop_on_inbox", "expected_revision"),
        &GreenlightCareer::submit_advance, DEFVAL(false), DEFVAL(int64_t(-1)));
    ClassDB::bind_method(
        D_METHOD("submit_resolve_decision", "command_id", "decision_id", "option_key", "expected_revision"),
        &GreenlightCareer::submit_resolve_decision, DEFVAL(int64_t(-1)));
    ClassDB::bind_method(
        D_METHOD("submit_mark_inbox_read", "command_id", "inbox_item_id"), &GreenlightCareer::submit_mark_inbox_read);
    ClassDB::bind_method(
        D_METHOD("submit_studio_command", "command_id", "action", "args", "expected_revision"),
        &GreenlightCareer::submit_studio_command, DEFVAL(int64_t(-1)));
    ClassDB::bind_method(D_METHOD("get_talent_quote", "person_id", "role_kind"), &GreenlightCareer::get_talent_quote);
    ClassDB::bind_method(D_METHOD("get_team_fame", "project_id"), &GreenlightCareer::get_team_fame);
    ClassDB::bind_method(D_METHOD("get_genre_outlook", "genre", "second_genre"), &GreenlightCareer::get_genre_outlook);
    ClassDB::bind_method(D_METHOD("get_character_ideas", "seed", "count", "gender"), &GreenlightCareer::get_character_ideas);
    ClassDB::bind_method(D_METHOD("get_shoot_plan", "project_id"), &GreenlightCareer::get_shoot_plan);
    ClassDB::bind_method(D_METHOD("get_shoot_quote", "project_id", "crew", "sets", "places", "days"), &GreenlightCareer::get_shoot_quote);
    ClassDB::bind_method(D_METHOD("get_casting", "role_id", "options"), &GreenlightCareer::get_casting);
    ClassDB::bind_method(D_METHOD("get_share_quote", "role_id", "person_id"), &GreenlightCareer::get_share_quote);
    ClassDB::bind_method(D_METHOD("get_studio_catalogue"), &GreenlightCareer::get_studio_catalogue);
    ClassDB::bind_method(D_METHOD("get_distribution_quote", "project_id", "market_id", "distributor_id"),
                         &GreenlightCareer::get_distribution_quote);
    ClassDB::bind_method(D_METHOD("get_award_entry_options", "award_event_id"), &GreenlightCareer::get_award_entry_options);
    ClassDB::bind_method(D_METHOD("get_format_options", "project_id"), &GreenlightCareer::get_format_options);
    ClassDB::bind_method(D_METHOD("get_dub_options", "project_id"), &GreenlightCareer::get_dub_options);
    ClassDB::bind_method(D_METHOD("get_film_outlook", "project_id"), &GreenlightCareer::get_film_outlook);
    ClassDB::bind_method(D_METHOD("get_license_quote", "args"), &GreenlightCareer::get_license_quote);
    ClassDB::bind_method(D_METHOD("get_rights_quote", "args"), &GreenlightCareer::get_rights_quote);
    ClassDB::bind_method(D_METHOD("get_wishes"), &GreenlightCareer::get_wishes);
    ClassDB::bind_method(D_METHOD("get_wish_parts", "person_id"), &GreenlightCareer::get_wish_parts);
    ClassDB::bind_method(D_METHOD("get_phase_choices", "phase_id"), &GreenlightCareer::get_phase_choices);
    ClassDB::bind_method(D_METHOD("quarter_text", "minute"), &GreenlightCareer::quarter_text);
    ClassDB::bind_method(D_METHOD("get_franchise_outlook", "project_id", "franchise_id", "release_at"), &GreenlightCareer::get_franchise_outlook);
    ClassDB::bind_method(D_METHOD("get_rerelease_outlook", "args"), &GreenlightCareer::get_rerelease_outlook);
    ClassDB::bind_method(D_METHOD("get_edition_options", "movie_id"), &GreenlightCareer::get_edition_options);
    ClassDB::bind_method(D_METHOD("get_clash_outlook", "market_id", "week_from"), &GreenlightCareer::get_clash_outlook);
    ClassDB::bind_method(D_METHOD("get_showcase_options"), &GreenlightCareer::get_showcase_options);
    ClassDB::bind_method(D_METHOD("get_crossover_quote", "film_id"), &GreenlightCareer::get_crossover_quote);
    ClassDB::bind_method(D_METHOD("get_partner_terms", "project_id", "studio_id", "cost_bp", "income_bp"), &GreenlightCareer::get_partner_terms);
    ClassDB::bind_method(D_METHOD("get_partner_limits"), &GreenlightCareer::get_partner_limits);
    ClassDB::bind_method(D_METHOD("get_effects_options", "project_id"), &GreenlightCareer::get_effects_options);
    ClassDB::bind_method(D_METHOD("get_publicity_options", "project_id"), &GreenlightCareer::get_publicity_options);
    ClassDB::bind_method(D_METHOD("get_studio_money", "amount_minor"), &GreenlightCareer::get_studio_money);
    ClassDB::bind_method(D_METHOD("get_finance_report", "period"), &GreenlightCareer::get_finance_report);
    ClassDB::bind_method(D_METHOD("get_film_finance", "project_id"), &GreenlightCareer::get_film_finance);
    ClassDB::bind_method(D_METHOD("get_finance_forecast"), &GreenlightCareer::get_finance_forecast);
    ClassDB::bind_method(D_METHOD("get_finance_months"), &GreenlightCareer::get_finance_months);
    ClassDB::bind_method(D_METHOD("get_my_studio"), &GreenlightCareer::get_my_studio);
    ClassDB::bind_method(D_METHOD("get_film_badges", "movie_id"), &GreenlightCareer::get_film_badges);
    ClassDB::bind_method(D_METHOD("get_businesses"), &GreenlightCareer::get_businesses);
    ClassDB::bind_method(D_METHOD("get_founding_quote", "role", "market_id", "size"), &GreenlightCareer::get_founding_quote);
    ClassDB::bind_method(D_METHOD("submit_export", "destination_path"), &GreenlightCareer::submit_export);
    ClassDB::bind_method(
        D_METHOD("submit_import", "source_path", "replace_existing"), &GreenlightCareer::submit_import, DEFVAL(false));
    ClassDB::bind_method(D_METHOD("request_cancel"), &GreenlightCareer::request_cancel);
    ClassDB::bind_method(
        D_METHOD("poll_completed_jobs", "max_count"), &GreenlightCareer::poll_completed_jobs, DEFVAL(16));

    ClassDB::bind_method(D_METHOD("get_snapshot"), &GreenlightCareer::get_snapshot);
    ClassDB::bind_method(D_METHOD("query_page", "request"), &GreenlightCareer::query_page);

    ClassDB::bind_method(D_METHOD("new_command_id", "prefix"), &GreenlightCareer::new_command_id);
    ClassDB::bind_method(D_METHOD("describe_minute", "minute"), &GreenlightCareer::describe_minute);
    ClassDB::bind_method(D_METHOD("add_days", "minute", "days"), &GreenlightCareer::add_days);
    ClassDB::bind_method(D_METHOD("add_months", "minute", "months"), &GreenlightCareer::add_months);
    ClassDB::bind_method(D_METHOD("start_of_next_month", "minute"), &GreenlightCareer::start_of_next_month);
    ClassDB::bind_method(
        D_METHOD("format_money", "amount_minor", "minor_scale", "symbol"), &GreenlightCareer::format_money);
    ClassDB::bind_method(D_METHOD("format_money_short", "amount_minor", "minor_scale", "symbol"), &GreenlightCareer::format_money_short);
}

bool GreenlightCareer::set_careers_dir(const String &dir_path)
{
    const String resolved = resolve_path(dir_path);
    const std::string utf8 = to_std(resolved);
    if (utf8.empty()) return false;
    std::error_code ec;
    const std::filesystem::path root = plat::path_from_utf8(utf8);
    std::filesystem::create_directories(root, ec);
    if (!std::filesystem::is_directory(root, ec)) return false;
    shutdown();
    runtime_ = std::make_unique<ac::CareerRuntime>(root, ac::CopyRules());
    careers_dir_ = resolved;
    return true;
}

String GreenlightCareer::get_careers_dir() const
{
    return careers_dir_;
}

void GreenlightCareer::shutdown()
{
    if (runtime_)
    {
        runtime_->shutdown();
        runtime_.reset();
    }
}

Array GreenlightCareer::list_careers() const
{
    Array out;
    if (!runtime_) return out;
    for (const ac::CareerListing &l : ac::CareerService::list_careers(runtime_->careers_root()))
    {
        Dictionary d;
        d["uuid"] = to_godot(l.uuid);
        d["studio_name"] = to_godot(l.studio_name);
        d["founder_name"] = to_godot(l.founder_name);
        d["world_preset"] = to_godot(l.world_preset);
        d["current_minute"] = l.current_minute;
        d["current_date"] = to_godot(l.current_date);
        d["modified_unix"] = l.modified_unix;
        d["size_bytes"] = l.size_bytes;
        d["readable"] = l.readable;
        d["error"] = to_godot(l.error);
        d["copies"] = l.copies;
        d["copies_bytes"] = l.copies_bytes;
        out.push_back(d);
    }
    return out;
}

Array GreenlightCareer::list_copies(const String &uuid) const
{
    Array out;
    if (!runtime_) return out;
    for (const ac::SaveCopy &c : ac::CareerService::list_copies(runtime_->careers_root(), to_std(uuid)))
    {
        Dictionary d;
        d["file"] = to_godot(c.file);
        d["kind"] = String(ac::copy_kind_name(c.kind));
        d["made_unix"] = c.made_unix;
        d["size_bytes"] = c.size_bytes;
        d["readable"] = c.readable;
        d["studio_name"] = to_godot(c.studio_name);
        d["current_minute"] = c.current_minute;
        d["current_date"] = to_godot(c.current_date);
        out.push_back(d);
    }
    return out;
}

Array GreenlightCareer::get_home_market_choices(int32_t start_year) const
{
    Array out;
    for (const ac::HomeMarketChoice &c : ac::list_home_market_choices(start_year))
    {
        Dictionary d;
        d["code"] = to_godot(c.code);
        d["name"] = to_godot(c.name);
        d["continent"] = to_godot(c.continent);
        d["currency_code"] = to_godot(c.currency_code);
        d["currency_name"] = to_godot(c.currency_name);
        d["currency_symbol"] = to_godot(c.currency_symbol);
        d["minor_scale"] = static_cast<int64_t>(c.minor_scale);
        d["avg_ticket_price_minor"] = c.avg_ticket_price_minor;
        d["per_dollar_micro"] = c.per_dollar_micro;
        d["screens"] = c.screens;
        d["ticket_price_text"] =
            to_godot(money_text(c.avg_ticket_price_minor, static_cast<int32_t>(c.minor_scale), c.currency_symbol));
        Array presets;
        for (const ac::CapitalPreset &p : c.capital_presets)
        {
            Dictionary pd;
            pd["tier"] = String(tier_key(p.tier));
            pd["tier_name"] = String(dc::capital_tier_name(p.tier));
            pd["tickets_worth"] = p.tickets_worth;
            pd["amount_minor"] = p.amount_minor;
            pd["amount_text"] = to_godot(money_text(p.amount_minor, static_cast<int32_t>(c.minor_scale), c.currency_symbol));
            presets.push_back(pd);
        }
        d["capital_presets"] = presets;
        out.push_back(d);
    }
    return out;
}

Dictionary GreenlightCareer::get_setup_limits() const
{
    Dictionary d;
    d["min_start_year"] = static_cast<int64_t>(dc::kMinStartYear);
    d["max_start_year"] = static_cast<int64_t>(dc::kMaxStartYear);
    d["default_start_year"] = static_cast<int64_t>(dc::kDefaultStartYear);
    d["max_name_length"] = static_cast<int64_t>(dc::kMaxStudioNameLength);
    d["min_custom_tickets_worth"] = dc::kMinCustomTicketsWorth;
    d["max_custom_tickets_worth"] = dc::kMaxCustomTicketsWorth;
    d["default_seed"] = int64_t(2026);
    PackedStringArray tiers;
    tiers.push_back("indie");
    tiers.push_back("established");
    tiers.push_back("major");
    tiers.push_back("custom");
    d["capital_tiers"] = tiers;
    PackedStringArray sizes;
    sizes.push_back("tiny");
    sizes.push_back("mvp");
    sizes.push_back("standard");
    sizes.push_back("medium");
    d["world_sizes"] = sizes;
    d["default_world_size"] = String("standard");
    // Presets, capital values and world sizes are provisional until the
    // economy rules are approved (ROADMAP T2, DATABASE_DESIGN rule_version).
    d["provisional"] = true;
    return d;
}

Dictionary GreenlightCareer::validate_setup(const Dictionary &setup) const
{
    Dictionary d;
    dc::CareerSetup parsed;
    std::string error;
    const bool ok = parse_setup(setup, parsed, error);
    d["ok"] = ok;
    d["error"] = to_godot(error);
    return d;
}

int64_t GreenlightCareer::submit(ac::CareerJob job)
{
    if (!runtime_) return 0;
    return static_cast<int64_t>(runtime_->submit(std::move(job)));
}

int64_t GreenlightCareer::submit_create_career(const Dictionary &setup)
{
    ac::CareerJob job;
    job.kind = ac::CareerJobKind::Create;
    std::string error;
    if (!parse_setup(setup, job.setup, error)) return 0;
    return submit(std::move(job));
}

int64_t GreenlightCareer::submit_open_career(const String &uuid)
{
    ac::CareerJob job;
    job.kind = ac::CareerJobKind::Open;
    job.uuid = to_std(uuid);
    return submit(std::move(job));
}

int64_t GreenlightCareer::submit_close_career()
{
    ac::CareerJob job;
    job.kind = ac::CareerJobKind::Close;
    return submit(std::move(job));
}

int64_t GreenlightCareer::submit_advance(const String &command_id, int64_t target_minute, bool stop_on_inbox,
                                         int64_t expected_revision)
{
    ac::CareerJob job;
    job.kind = ac::CareerJobKind::Command;
    job.command.command_id = to_std(command_id);
    job.command.kind = ac::CommandKind::AdvanceTo;
    job.command.target_minute = target_minute;
    job.command.stop_on_inbox = stop_on_inbox;
    job.command.expected_revision = expected_revision;
    return submit(std::move(job));
}

int64_t GreenlightCareer::submit_resolve_decision(const String &command_id, int64_t decision_id,
                                                  const String &option_key, int64_t expected_revision)
{
    ac::CareerJob job;
    job.kind = ac::CareerJobKind::Command;
    job.command.command_id = to_std(command_id);
    job.command.kind = ac::CommandKind::ResolveDecision;
    job.command.entity_id = decision_id;
    job.command.option_key = to_std(option_key);
    job.command.expected_revision = expected_revision;
    return submit(std::move(job));
}

int64_t GreenlightCareer::submit_mark_inbox_read(const String &command_id, int64_t inbox_item_id)
{
    ac::CareerJob job;
    job.kind = ac::CareerJobKind::Command;
    job.command.command_id = to_std(command_id);
    job.command.kind = ac::CommandKind::MarkInboxRead;
    job.command.entity_id = inbox_item_id;
    return submit(std::move(job));
}

namespace
{
    /** T6.2 licence terms: starts_at (sim minute), months, markets [id, ...], languages [code, ...], exclusive, payment_plan, bonus_bp. */
    void read_license_args(const Dictionary &args, ac::StudioArgs &a)
    {
        a.platform_id = int64_t(args.get("platform_id", int64_t(0)));
        a.negotiation_id = int64_t(args.get("negotiation_id", int64_t(0)));
        a.starts_at = int64_t(args.get("starts_at", int64_t(0)));
        a.months = int64_t(args.get("months", int64_t(0)));
        a.exclusive = bool(args.get("exclusive", true));
        a.payment_plan = to_std(String(args.get("payment_plan", "")));
        a.bonus_bp = int64_t(args.get("bonus_bp", int64_t(0)));
        const Array markets = args.get("markets", Array());
        for (int64_t i = 0; i < markets.size(); ++i) a.markets.push_back(int64_t(markets[i]));
        const Array languages = args.get("languages", Array());
        for (int64_t i = 0; i < languages.size(); ++i) a.languages.push_back(to_std(String(languages[i])));
        // Television, music and merchandise rights: kind, buyer_id, royalty_bp.
        a.rights_kind = to_std(String(args.get("rights_kind", "")));
        a.buyer_id = int64_t(args.get("buyer_id", int64_t(0)));
        a.royalty_bp = int64_t(args.get("royalty_bp", int64_t(0)));
    }

    /** T6.3 franchises: names travel in title, a theme in logline. */
    void read_franchise_args(const Dictionary &args, ac::StudioArgs &a)
    {
        a.franchise_id = int64_t(args.get("franchise_id", int64_t(0)));
        a.film_id = int64_t(args.get("film_id", int64_t(0)));
        a.follows_id = int64_t(args.get("follows_id", int64_t(0)));
        a.partner_id = int64_t(args.get("partner_id", int64_t(0)));
        a.phase_id = int64_t(args.get("phase_id", int64_t(0)));
        a.character_id = int64_t(args.get("character_id", int64_t(0)));
        a.relation = to_std(String(args.get("relation", "")));
        a.hero = to_std(String(args.get("hero", "")));
    }

    /** T6.5 re-releases: a marathon's name travels in title, a dub's language in languages. */
    void read_rerelease_args(const Dictionary &args, ac::StudioArgs &a)
    {
        a.version_id = int64_t(args.get("version_id", int64_t(0)));
        a.proposal_id = int64_t(args.get("proposal_id", int64_t(0)));
        a.edition = to_std(String(args.get("edition", "")));
        const Array movies = args.get("movies", Array());
        for (int64_t i = 0; i < movies.size(); ++i) a.movies.push_back(int64_t(movies[i]));
    }

    /** T6.6 showcases and rumours: a showcase's name travels in title and its day in release_at. */
    void read_media_args(const Dictionary &args, ac::StudioArgs &a)
    {
        a.scale = to_std(String(args.get("scale", "")));
        a.showcase_id = int64_t(args.get("showcase_id", int64_t(0)));
        a.rumour_id = int64_t(args.get("rumour_id", int64_t(0)));
        const Array items = args.get("items", Array());
        for (int64_t i = 0; i < items.size(); ++i)
        {
            const Dictionary item = items[i];
            a.items.emplace_back(to_std(String(item.get("kind", ""))), int64_t(item.get("id", int64_t(0))));
        }
    }
}

int64_t GreenlightCareer::submit_studio_command(const String &command_id, const String &action, const Dictionary &args,
                                                int64_t expected_revision)
{
    ac::CareerJob job;
    job.kind = ac::CareerJobKind::Command;
    job.command.command_id = to_std(command_id);
    job.command.kind = ac::CommandKind::Studio;
    job.command.expected_revision = expected_revision;
    if (!ac::parse_studio_action(to_std(action), job.command.studio_action)) return 0;
    ac::StudioArgs &a = job.command.studio;
    a.project_id = int64_t(args.get("project_id", int64_t(0)));
    a.role_id = int64_t(args.get("role_id", int64_t(0)));
    a.person_id = int64_t(args.get("person_id", int64_t(0)));
    a.pitch_id = int64_t(args.get("pitch_id", int64_t(0)));
    a.offer_id = int64_t(args.get("offer_id", int64_t(0)));
    a.market_id = int64_t(args.get("market_id", int64_t(0)));
    a.amount_minor = int64_t(args.get("amount_minor", int64_t(0)));
    a.weeks = int64_t(args.get("weeks", int64_t(0)));
    a.title = to_std(String(args.get("title", "")));
    a.genre = to_std(String(args.get("genre", "")));
    a.budget_tier = to_std(String(args.get("budget_tier", "")));
    a.logline = to_std(String(args.get("logline", "")));
    // T4 release planning: release_at (sim minute) and assignments [{market_id, distributor_id}, ...].
    a.release_at = int64_t(args.get("release_at", int64_t(0)));
    // T6.4 award and festival entries (campaign in amount_minor).
    a.award_event_id = int64_t(args.get("award_event_id", int64_t(0)));
    a.movie_id = int64_t(args.get("movie_id", int64_t(0)));
    // T6.1 premium formats (screen_format.code).
    a.format = to_std(String(args.get("format", "")));
    read_license_args(args, a);
    read_franchise_args(args, a);
    read_rerelease_args(args, a);
    read_media_args(args, a);
    // T6.10 visual effects: level for ask_effects, bid_id for accept_effects and bargain_effects (with amount_minor).
    a.level = int64_t(args.get("level", int64_t(0)));
    a.bid_id = int64_t(args.get("bid_id", int64_t(0)));
    // T6.11 publicity: material and release_at (0: now) for plan_publicity, item_id for something already planned.
    a.material = to_std(String(args.get("material", "")));
    a.item_id = int64_t(args.get("item_id", int64_t(0)));
    // T7.2 loans: amount_minor and months for take_loan; loan_id and amount_minor (0: everything) for repay_loan; amount_minor for pay_owners.
    a.loan_id = int64_t(args.get("loan_id", int64_t(0)));
    // T7.4: the company for sell_business, grow_business and train_business; role and size for found_business, with title and market_id.
    a.business_id = int64_t(args.get("business_id", int64_t(0)));
    a.business_role = to_std(String(args.get("business_role", "")));
    a.role_kind = to_std(String(args.get("role_kind", "")));
    // T7.7: a share beside the fee (make_offer and answer_counter with answer "terms"); answer: accept, refuse or terms.
    a.share_bp = int64_t(args.get("share_bp", int64_t(0)));
    a.share_from = to_std(String(args.get("share_from", "")));
    a.answer = to_std(String(args.get("answer", "")));
    // T7.19: offer_partnership with project_id and studio_id (or negotiation_id for a new offer), cost_bp, and the part of the income in share_bp.
    a.studio_id = int64_t(args.get("studio_id", int64_t(0)));
    a.cost_bp = int64_t(args.get("cost_bp", int64_t(0)));
    // T7.9: a new film with a second genre, its parts and its characters; plan_shoot with three sizes and days; name_character with role_id and title.
    a.second_genre = to_std(String(args.get("second_genre", "")));
    a.directors = int64_t(args.get("directors", int64_t(-1)));
    a.leads = int64_t(args.get("leads", int64_t(-1)));
    a.supporting = int64_t(args.get("supporting", int64_t(-1)));
    const Array characters = args.get("characters", Array());
    for (int64_t i = 0; i < characters.size(); ++i) a.characters.push_back(to_std(String(characters[i])));
    // T7.11: whom the parts of a new film are written for, beside the characters; for set_part_gender one, with role_id.
    const Array genders = args.get("genders", Array());
    for (int64_t i = 0; i < genders.size(); ++i) a.genders.push_back(to_std(String(genders[i])));
    a.crew_level = int64_t(args.get("crew", int64_t(0)));
    a.sets_level = int64_t(args.get("sets", int64_t(0)));
    a.places_level = int64_t(args.get("places", int64_t(0)));
    a.days = int64_t(args.get("days", int64_t(0)));
    a.business_size = int64_t(args.get("business_size", int64_t(0)));
    const Array assignments = args.get("assignments", Array());
    for (int64_t i = 0; i < assignments.size(); ++i)
    {
        const Dictionary entry = assignments[i];
        a.assignments.emplace_back(int64_t(entry.get("market_id", int64_t(0))), int64_t(entry.get("distributor_id", int64_t(0))));
    }
    // T7.10 announce_phase: phase_id and films [{film_id, planned_for}, ...], each for the first day of a quarter.
    const Array films = args.get("films", Array());
    for (int64_t i = 0; i < films.size(); ++i)
    {
        const Dictionary entry = films[i];
        a.assignments.emplace_back(int64_t(entry.get("film_id", int64_t(0))), int64_t(entry.get("planned_for", int64_t(0))));
    }
    return submit(std::move(job));
}

Dictionary GreenlightCareer::get_talent_quote(int64_t person_id, const String &role_kind)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    int64_t fee = 0;
    std::string error;
    const bool ok = runtime_->talent_quote_for_player(person_id, to_std(role_kind), fee, error);
    d["ok"] = ok;
    d["fee_minor"] = fee;
    d["error"] = to_godot(error);
    return d;
}

Dictionary GreenlightCareer::get_share_quote(int64_t role_id, int64_t person_id)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    ac::ShareQuote q;
    std::string error;
    d["ok"] = runtime_->share_quote_for_player(role_id, person_id, q, error);
    d["error"] = to_godot(error);
    d["possible"] = q.possible;
    d["why_not"] = to_godot(q.why_not);
    d["fame"] = q.fame;
    d["asking_minor"] = q.asking_minor;
    d["least_fee_minor"] = q.least_fee_minor;
    d["most_bp"] = ac::kMostSharesBp;
    d["step_bp"] = ac::kShareStepBp;
    d["room_bp"] = q.room_bp;
    d["usual_bp"] = q.usual_bp;
    d["worth_of_percent_minor"] = q.worth_of_percent_minor;
    d["worth_of_first_day_percent_minor"] = q.worth_of_first_day_percent_minor;
    return d;
}

Dictionary GreenlightCareer::get_team_fame(int64_t project_id)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    int64_t main = 0, more = 0;
    std::string error;
    d["ok"] = runtime_->team_fame_for_player(project_id, main, more, error);
    d["main"] = main;
    d["more"] = more;
    d["error"] = to_godot(error);
    return d;
}

namespace
{
Array three(const std::array<std::int64_t, 3> &v)
{
    Array a;
    for (const std::int64_t x : v) a.push_back(int64_t(x));
    return a;
}

void put_quote(Dictionary &d, const ac::PlanQuote &q)
{
    d["crew"] = q.plan.level[0];
    d["sets"] = q.plan.level[1];
    d["places"] = q.plan.level[2];
    d["days"] = q.plan.days;
    d["parts"] = three(q.part_minor); // crew, sets, places
    d["total_minor"] = q.total_minor;
    d["size"] = String(ac::budget_tier_name(q.size));
    d["size_index"] = ac::tier_index(q.size);
    d["next_size"] = q.next.has_value() ? String(ac::budget_tier_name(*q.next)) : String();
    d["more_minor"] = q.more_minor;
    d["look_bp"] = q.look_bp;
    d["haste_bp"] = q.haste_bp;
    d["usual_days"] = q.usual_days;
    d["fewest_days"] = q.fewest_days;
    d["most_days"] = q.most_days;
    d["pre_days"] = q.pre_days;
    d["post_days"] = q.post_days;
    d["effects_expected"] = q.effects;
    d["problem"] = to_godot(q.problem);
}
}

Dictionary GreenlightCareer::get_genre_outlook(const String &genre, const String &second_genre)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_) return d;
    ac::GenreOutlook o;
    std::string error;
    d["ok"] = runtime_->genre_outlook_for_player(to_std(genre), to_std(second_genre), o, error);
    d["error"] = to_godot(error);
    d["usual_size"] = String(ac::budget_tier_name(o.usual));
    d["suggested_size"] = String(ac::budget_tier_name(o.suggested));
    d["suggested_index"] = ac::tier_index(o.suggested);
    d["low_minor"] = o.low_minor;
    d["high_minor"] = o.high_minor;
    d["taste"] = o.taste;
    d["effects_expected"] = o.effects;
    d["needs_pct"] = three(o.weights);
    Array well;
    for (const std::string &g : o.goes_well) well.push_back(to_godot(g));
    d["goes_well"] = well;
    return d;
}

Array GreenlightCareer::get_character_ideas(int64_t seed, int64_t count, const String &gender)
{
    Array out;
    if (!runtime_) return out;
    std::vector<ac::CharacterIdea> ideas;
    std::string error;
    ac::Gender wanted = ac::Gender::Any;
    if (!ac::parse_gender(to_std(gender), wanted) || !runtime_->character_ideas_for_player(static_cast<std::uint32_t>(seed), wanted, static_cast<std::size_t>(std::clamp<int64_t>(count, 0, 40)), ideas, error)) return out;
    for (const ac::CharacterIdea &i : ideas)
    {
        Dictionary d;
        d["name"] = to_godot(i.name);
        d["gender"] = String(ac::gender_code(i.gender));
        out.push_back(d);
    }
    return out;
}

Dictionary GreenlightCareer::get_shoot_plan(int64_t project_id)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_) return d;
    ac::PlanView v;
    ac::PlanQuote q;
    std::string error;
    d["ok"] = runtime_->plan_view_for_player(project_id, v, error) && runtime_->plan_quote_for_player(project_id, v.plan, q, error);
    d["error"] = to_godot(error);
    put_quote(d, q);
    d["chosen"] = v.chosen;
    d["most_level"] = v.most_level;
    d["promised"] = v.least_tickets > 0;
    d["effects_signed"] = v.effects_signed;
    d["usual_size"] = String(ac::budget_tier_name(v.usual));
    d["usual_index"] = ac::tier_index(v.usual);
    d["needs_pct"] = three(v.weights);
    d["fees_minor"] = v.fees_minor;
    d["effects_minor"] = v.effects_minor;
    d["available_minor"] = v.available_minor;
    return d;
}

Dictionary GreenlightCareer::get_shoot_quote(int64_t project_id, int64_t crew, int64_t sets, int64_t places, int64_t days)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_) return d;
    ac::PlanQuote q;
    std::string error;
    d["ok"] = runtime_->plan_quote_for_player(project_id, ac::ShootPlan{{crew, sets, places}, days}, q, error);
    d["error"] = to_godot(error);
    put_quote(d, q);
    return d;
}

Dictionary GreenlightCareer::get_casting(int64_t role_id, const Dictionary &options)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_) return d;
    ac::CastingSearch s;
    s.role_id = role_id;
    if (!ac::parse_casting_order(to_std(String(options.get("order", "fit"))), s.order)) s.order = ac::CastingOrder::BestFit;
    s.name = to_std(String(options.get("name", "")));
    s.market_id = int64_t(options.get("market_id", int64_t(0)));
    s.most_fee_minor = int64_t(options.get("most_fee_minor", int64_t(0)));
    s.only_free = bool(options.get("only_free", false));
    ac::parse_gender(to_std(String(options.get("gender", ""))), s.gender);
    s.only_at_home = bool(options.get("only_at_home", false));
    s.from_age = int64_t(options.get("from_age", int64_t(0)));
    s.to_age = int64_t(options.get("to_age", int64_t(0)));
    s.least_earned_minor = int64_t(options.get("least_earned_minor", int64_t(0)));
    s.most_earned_minor = int64_t(options.get("most_earned_minor", int64_t(0)));
    s.only_wished = bool(options.get("only_wished", false));
    s.count = int64_t(options.get("count", int64_t(24)));
    ac::CastingDesk c;
    std::string error;
    d["ok"] = runtime_->casting_desk_for_player(s, c, error);
    d["error"] = to_godot(error);
    d["role_id"] = c.role_id;
    d["project_id"] = c.project_id;
    d["role_kind"] = to_godot(c.role_kind);
    d["character"] = to_godot(c.character);
    d["part_gender"] = String(ac::gender_code(c.part));
    d["from"] = c.from;
    d["until"] = c.until;
    d["starts_at"] = c.starts_at;
    d["available_minor"] = c.available_minor;
    d["making_minor"] = c.making_minor;
    d["audition_minor"] = c.audition_minor;
    d["problem"] = to_godot(c.problem);
    d["more"] = c.more;
    PackedInt64Array chances; // of a yes, for offers from chances_from_pct on in steps of chances_step_pct
    for (const std::int64_t chance : c.chances) chances.push_back(chance);
    d["chances_bp"] = chances;
    d["chances_from_pct"] = int64_t(ac::kOfferFromPct);
    d["chances_step_pct"] = int64_t(ac::kOfferStepPct);
    Array people;
    for (const ac::Candidate &x : c.people)
    {
        Dictionary p;
        p["person_id"] = x.person_id;
        p["name"] = to_godot(x.name);
        p["market_code"] = to_godot(x.market_code);
        p["market_name"] = to_godot(x.market_name);
        p["gender"] = String(ac::gender_code(x.gender));
        p["specialities"] = to_godot(x.specialities);
        p["home_bp"] = x.home_bp;
        p["age"] = x.age;
        p["fame"] = x.fame;
        p["asks_minor"] = x.asks_minor;
        p["earned_minor"] = x.earned_minor;
        p["films"] = x.films;
        p["score"] = x.score;
        p["kind_films"] = x.kind_films;
        p["kind_score"] = x.kind_score;
        p["with_you"] = x.with_you;
        p["share_likely"] = x.share_likely;
        p["returning"] = x.returning;
        p["wished"] = x.wished;
        p["busy_until"] = x.busy_until;
        p["starts_at"] = x.starts_at;
        p["later_days"] = x.later_days;
        p["fit"] = x.fit;
        p["problem"] = to_godot(x.problem);
        people.push_back(p);
    }
    d["people"] = people;
    return d;
}

Dictionary GreenlightCareer::get_distribution_quote(int64_t project_id, int64_t market_id, int64_t distributor_id)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    ac::DistributionQuote q;
    std::string error;
    const bool ok = runtime_->distribution_quote_for_player(project_id, market_id, distributor_id, q, error);
    d["ok"] = ok;
    d["eligible"] = q.eligible;
    d["accepts"] = q.accepts;
    d["forecast_share_bp"] = q.forecast_share_bp;
    d["required_share_bp"] = q.required_share_bp;
    d["push_awareness"] = q.push_awareness;
    d["shown_in"] = to_godot(q.shown_in);
    d["dub_ready_at"] = q.dub_ready_at;
    d["dub_ready_at_date"] = q.dub_ready_at > 0 ? to_godot(greenlight::core::calendar::format_minute(q.dub_ready_at)) : String();
    d["dubbed_share_bp"] = q.dubbed_share_bp;
    d["reason"] = to_godot(q.reason);
    d["error"] = to_godot(error);
    return d;
}

Dictionary GreenlightCareer::get_award_entry_options(int64_t award_event_id)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    ac::AwardEntryOptions o;
    std::string error;
    const bool ok = runtime_->award_entry_options_for_player(award_event_id, o, error);
    d["ok"] = ok;
    d["error"] = to_godot(error);
    d["award_event_id"] = o.award_event_id;
    d["open"] = o.open;
    d["entries_close_at"] = o.entries_close_at;
    d["campaigns_allowed"] = o.campaigns_allowed;
    d["currency_code"] = to_godot(o.currency);
    d["fee_minor"] = o.fee_minor;
    d["campaign_half_minor"] = o.campaign_half_minor;
    d["campaign_max_minor"] = o.campaign_max_minor;
    d["campaign_max_bonus"] = o.campaign_max_bonus;
    Array films;
    for (const ac::AwardEntryOption &f : o.films)
    {
        Dictionary fd;
        fd["movie_id"] = f.movie_id;
        fd["title"] = to_godot(f.title);
        fd["entered"] = f.entered;
        fd["campaign_minor"] = f.campaign_minor;
        fd["blocked"] = to_godot(f.blocked);
        films.push_back(fd);
    }
    d["films"] = films;
    return d;
}

Dictionary GreenlightCareer::get_format_options(int64_t project_id)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    ac::FormatOptions o;
    std::string error;
    const bool ok = runtime_->format_options_for_player(project_id, o, error);
    d["ok"] = ok;
    d["error"] = to_godot(error);
    d["project_id"] = o.project_id;
    d["title"] = to_godot(o.title);
    d["stage"] = to_godot(o.stage);
    d["runtime_minutes"] = o.runtime;
    d["currency_code"] = to_godot(o.currency);
    d["available_minor"] = o.available_minor;
    Array formats;
    for (const ac::FormatOption &f : o.formats)
    {
        const ac::FormatRule &rule = ac::format_rule(f.index);
        Dictionary fd;
        fd["code"] = String(rule.code);
        fd["name"] = String(rule.name);
        fd["partner_id"] = f.partner_id;
        fd["partner_name"] = to_godot(f.partner_name);
        fd["launched"] = f.launched;
        fd["fit_pct"] = f.fit_bp / 100;
        fd["audience_pct"] = double(f.audience_bp) / 100.0;
        fd["home_screens"] = f.home_screens;
        fd["home_price_bp"] = f.home_price_bp;
        fd["capture_offered"] = f.capture_offered;
        fd["capture_ordered"] = f.capture_ordered;
        fd["can_capture"] = f.can_capture;
        fd["capture_minor"] = f.capture_minor;
        fd["capture_reason"] = to_godot(f.capture_reason);
        fd["method"] = to_godot(f.method);
        fd["licence_minor"] = f.licence_minor;
        fd["mastering_minor"] = f.mastering_minor;
        fd["total_minor"] = f.licence_minor + f.mastering_minor;
        fd["ready_at"] = f.ready_at;
        fd["ready_at_date"] = to_godot(greenlight::core::calendar::format_minute(f.ready_at));
        fd["can_order"] = f.can_order;
        fd["order_reason"] = to_godot(f.order_reason);
        fd["job_state"] = to_godot(f.job_state);
        fd["reworks"] = f.reworks;
        fd["rating"] = f.rating / 100;
        formats.push_back(fd);
    }
    d["formats"] = formats;
    return d;
}

Dictionary GreenlightCareer::get_license_quote(const Dictionary &args)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    ac::StudioArgs a;
    read_license_args(args, a);
    ac::LicenseQuote q;
    std::string error;
    const bool ok = runtime_->license_quote_for_player(int64_t(args.get("movie_id", int64_t(0))), a.platform_id, ac::license_terms_from(a), q, error);
    d["ok"] = ok;
    d["error"] = to_godot(error);
    d["movie_id"] = q.movie_id;
    d["title"] = to_godot(q.title);
    d["language_code"] = to_godot(q.language_code);
    d["language_name"] = to_godot(q.language_name);
    d["platform_id"] = q.platform_id;
    d["platform_name"] = to_godot(q.platform_name);
    d["executive"] = to_godot(q.executive);
    d["currency_code"] = to_godot(q.currency);
    d["earliest_start"] = q.earliest_start;
    d["earliest_start_date"] = to_godot(greenlight::core::calendar::format_minute(q.earliest_start));
    d["problem"] = to_godot(q.problem);
    d["low_minor"] = q.low_minor;
    d["high_minor"] = q.high_minor;
    d["views_12_weeks"] = q.views_12_weeks;
    d["bonus_target"] = q.bonus_target;
    d["premiere"] = q.premiere;
    d["screening_useful"] = q.screening_useful;
    d["screened"] = q.screened;
    d["screening_minor"] = q.screening_minor;
    d["open_negotiation_id"] = q.open_negotiation_id;
    d["own"] = q.own;
    d["can_pay_minor"] = q.can_pay_minor;
    Array markets;
    for (const ac::LicenseMarketOption &m : q.markets)
    {
        Dictionary md;
        md["market_id"] = m.market_id;
        md["name"] = to_godot(m.name);
        md["language_code"] = to_godot(m.language_code);
        md["language_name"] = to_godot(m.language_name);
        md["subscribers"] = m.subscribers;
        md["earliest_start"] = m.earliest_start;
        md["blocked"] = to_godot(m.blocked);
        markets.push_back(md);
    }
    d["markets"] = markets;
    return d;
}

Dictionary GreenlightCareer::get_rights_quote(const Dictionary &args)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    ac::StudioArgs a;
    read_license_args(args, a);
    ac::RightsKind kind = ac::RightsKind::Satellite;
    if (!ac::parse_rights_kind(a.rights_kind, kind))
    {
        d["error"] = String("Unknown kind of right.");
        return d;
    }
    ac::RightsQuote q;
    std::string error;
    const bool ok = runtime_->rights_quote_for_player(kind, int64_t(args.get("movie_id", int64_t(0))), a.buyer_id, ac::rights_terms_from(a), q, error);
    d["ok"] = ok;
    d["error"] = to_godot(error);
    d["kind"] = to_godot(q.kind);
    d["movie_id"] = q.movie_id;
    d["title"] = to_godot(q.title);
    d["language_code"] = to_godot(q.language_code);
    d["language_name"] = to_godot(q.language_name);
    d["selling"] = q.selling;
    d["other_id"] = q.other_id;
    d["other_name"] = to_godot(q.other_name);
    d["executive"] = to_godot(q.executive);
    d["currency_code"] = to_godot(q.currency);
    d["earliest_start"] = q.earliest_start;
    d["earliest_start_date"] = to_godot(greenlight::core::calendar::format_minute(q.earliest_start));
    d["problem"] = to_godot(q.problem);
    d["low_minor"] = q.low_minor;
    d["high_minor"] = q.high_minor;
    d["expected_units"] = q.expected_units;
    d["expected_receipts_minor"] = q.expected_receipts_minor;
    d["expected_royalty_minor"] = q.expected_royalty_minor;
    d["unseen"] = q.unseen;
    d["own"] = q.own;
    d["can_pay_minor"] = q.can_pay_minor;
    d["open_talk_id"] = q.open_talk_id;
    return d;
}

Dictionary GreenlightCareer::get_franchise_outlook(int64_t project_id, int64_t franchise_id, int64_t release_at)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    ac::FranchiseOutlook o;
    std::string error;
    d["ok"] = runtime_->franchise_outlook_for_player(project_id, franchise_id, release_at, o, error);
    d["error"] = to_godot(error);
    d["franchise_id"] = o.franchise_id;
    d["franchise"] = to_godot(o.franchise);
    d["relation"] = to_godot(o.relation);
    d["standing"] = o.standing.has_value() ? Variant(int64_t(*o.standing)) : Variant();
    Array markets;
    for (const ac::FranchiseOutlook::Market &m : o.markets)
    {
        Dictionary md;
        md["market_id"] = m.market_id;
        md["name"] = to_godot(m.name);
        md["fatigue"] = m.fatigue;
        md["recent"] = to_godot(m.recent);
        md["days_since"] = m.days_since;
        markets.push_back(md);
    }
    d["markets"] = markets;
    d["planned_for"] = o.planned_for;
    d["planned_for_text"] = o.planned_for != 0 ? to_godot(ac::quarter_text(o.planned_for)) : String();
    d["late_loss"] = o.late_loss;
    return d;
}

Dictionary GreenlightCareer::get_wishes()
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_) return d;
    std::vector<ac::Wish> wishes;
    std::string error;
    d["ok"] = runtime_->wishes_for_player(wishes, error);
    d["error"] = to_godot(error);
    d["most"] = int64_t(ac::kMostWishes);
    Array people;
    for (const ac::Wish &x : wishes)
    {
        Dictionary p;
        p["person_id"] = x.person_id;
        p["name"] = to_godot(x.name);
        p["market_code"] = to_godot(x.market_code);
        p["market_name"] = to_godot(x.market_name);
        p["profession"] = to_godot(x.profession);
        p["professions"] = to_godot(x.professions);
        p["gender"] = String(ac::gender_code(x.gender));
        p["genres"] = to_godot(x.genres);
        p["specialities"] = to_godot(x.specialities);
        p["age"] = x.age;
        p["fame"] = x.fame;
        p["fame_then"] = x.fame_then;
        p["added_at"] = x.added_at;
        p["asks_minor"] = x.asks_minor;
        p["earned_minor"] = x.earned_minor;
        p["films"] = x.films;
        p["score"] = x.score;
        p["with_you"] = x.with_you;
        p["busy_until"] = x.busy_until;
        p["leaves_at"] = x.leaves_at;
        p["retired"] = x.retired;
        p["parts"] = x.parts;
        people.push_back(p);
    }
    d["people"] = people;
    return d;
}

Dictionary GreenlightCareer::get_wish_parts(int64_t person_id)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_) return d;
    std::vector<ac::WishPart> parts;
    std::string error;
    d["ok"] = runtime_->wish_parts_for_player(person_id, parts, error);
    d["error"] = to_godot(error);
    Array out;
    for (const ac::WishPart &x : parts)
    {
        Dictionary p;
        p["role_id"] = x.role_id;
        p["project_id"] = x.project_id;
        p["title"] = to_godot(x.title);
        p["role_kind"] = to_godot(x.role_kind);
        p["character"] = to_godot(x.character);
        p["number"] = x.number;
        p["of_kind"] = x.of_kind;
        p["part_gender"] = String(ac::gender_code(x.part));
        p["home_bp"] = x.home_bp;
        p["from"] = x.from;
        p["until"] = x.until;
        p["busy_until"] = x.busy_until;
        p["starts_at"] = x.starts_at;
        p["later_days"] = x.later_days;
        p["asks_minor"] = x.asks_minor;
        p["problem"] = to_godot(x.problem);
        out.push_back(p);
    }
    d["parts"] = out;
    return d;
}

Dictionary GreenlightCareer::get_phase_choices(int64_t phase_id)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_) return d;
    std::vector<ac::PhaseFilm> films;
    std::string error;
    std::int64_t now = 0;
    d["ok"] = runtime_->phase_choices_for_player(phase_id, films, now, error);
    d["error"] = to_godot(error);
    d["fewest"] = int64_t(ac::kPhaseFewestFilms);
    d["most"] = int64_t(ac::kPhaseMostFilms);
    d["late_days"] = int64_t(ac::kPhaseLateDays);
    Array out;
    std::int64_t first = 0;
    for (const ac::PhaseFilm &x : films)
    {
        Dictionary p;
        p["film_id"] = x.film_id;
        p["title"] = to_godot(x.title);
        p["relation"] = to_godot(x.relation);
        p["state"] = to_godot(x.state);
        p["in_phase"] = x.in_phase;
        p["follows_id"] = x.follows_id;
        p["planned_for"] = x.planned_for;
        p["soonest"] = x.soonest;
        p["problem"] = to_godot(x.problem);
        out.push_back(p);
        if (first == 0 || x.soonest < first) first = x.soonest;
    }
    d["films"] = out;
    Array quarters; // every quarter a film can be promised for
    const std::int64_t last = now + ac::kPhaseYears * 365 * 1440;
    for (std::int64_t q = first; first != 0 && q <= last; q = ac::next_quarter(q))
    {
        Dictionary p;
        p["at"] = q;
        p["text"] = to_godot(ac::quarter_text(q));
        quarters.push_back(p);
    }
    d["quarters"] = quarters;
    return d;
}

String GreenlightCareer::quarter_text(int64_t minute) const
{
    return to_godot(ac::quarter_text(minute));
}

Dictionary GreenlightCareer::get_rerelease_outlook(const Dictionary &args)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    ac::ReturnRequest request;
    request.movie_id = int64_t(args.get("movie_id", int64_t(0)));
    request.version_id = int64_t(args.get("version_id", int64_t(0)));
    request.release_at = int64_t(args.get("release_at", int64_t(0)));
    const Array movies = args.get("movies", Array());
    for (int64_t i = 0; i < movies.size(); ++i) request.marathon.push_back(int64_t(movies[i]));
    ac::RereleaseOutlook o;
    std::string error;
    d["ok"] = runtime_->rerelease_outlook_for_player(request, o, error);
    d["error"] = to_godot(error);
    d["movie_id"] = o.movie_id;
    d["title"] = to_godot(o.title);
    d["version_id"] = o.version_id;
    d["edition"] = to_godot(o.edition);
    d["runtime"] = o.runtime;
    d["print_rating"] = o.print_rating;
    d["weeks"] = o.weeks;
    d["currency_code"] = to_godot(o.currency);
    d["available_minor"] = o.available_minor;
    d["problem"] = to_godot(o.problem);
    Array markets;
    for (const ac::RereleaseOutlook::Market &m : o.markets)
    {
        Dictionary md;
        md["market_id"] = m.market_id;
        md["name"] = to_godot(m.name);
        md["shown_before"] = m.shown_before;
        md["interest_bp"] = m.interest_bp;
        md["problem"] = to_godot(m.problem);
        md["foreign"] = m.foreign;
        md["dubbed"] = m.dubbed;
        Array reasons;
        for (const ac::InterestReason &r : m.reasons)
        {
            Dictionary rd;
            rd["reason"] = to_godot(r.code);
            rd["interest_bp"] = r.interest_bp;
            rd["detail"] = to_godot(r.detail);
            reasons.push_back(rd);
        }
        md["reasons"] = reasons;
        Array distributors;
        for (const ac::RereleaseOutlook::Distributor &x : m.distributors)
        {
            Dictionary xd;
            xd["id"] = x.id;
            xd["name"] = to_godot(x.name);
            xd["reputation"] = x.reputation;
            xd["accepts"] = x.accepts;
            xd["admissions"] = x.admissions;
            xd["cost_minor"] = x.cost_minor;
            xd["earns_minor"] = x.earns_minor;
            xd["reason"] = to_godot(x.reason);
            distributors.push_back(xd);
        }
        md["distributors"] = distributors;
        markets.push_back(md);
    }
    d["markets"] = markets;
    return d;
}

Dictionary GreenlightCareer::get_clash_outlook(int64_t market_id, int64_t week_from)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    ac::ClashOutlook o;
    std::string error;
    d["ok"] = runtime_->clash_outlook_for_player(market_id, week_from, o, error);
    d["error"] = to_godot(error);
    d["market_id"] = o.market_id;
    d["week_from"] = o.week_from;
    d["visits"] = o.visits;
    d["screens"] = o.screens;
    d["problem"] = to_godot(o.problem);
    auto named = [](const std::vector<std::pair<std::string, std::int64_t>> &list) {
        Array out;
        for (const auto &[name, screens] : list)
        {
            Dictionary nd;
            nd["name"] = to_godot(name);
            nd["screens"] = screens;
            out.push_back(nd);
        }
        return out;
    };
    d["premium_screens"] = named(o.premium_screens);
    Array films;
    for (const ac::ClashFilm &f : o.films)
    {
        Dictionary fd;
        fd["run_id"] = f.run_id;
        fd["project_id"] = f.project_id;
        fd["movie_id"] = f.movie_id;
        fd["title"] = to_godot(f.title);
        fd["genre_name"] = to_godot(f.genre);
        fd["studio_name"] = to_godot(f.studio);
        fd["is_mine"] = f.is_mine;
        fd["returning"] = f.returning;
        fd["opens_here"] = f.opens_here;
        fd["status"] = to_godot(f.status);
        fd["release_at"] = f.release_at;
        fd["tickets_low"] = f.tickets_low;
        fd["tickets_high"] = f.tickets_high;
        fd["alone_low"] = f.alone_low;
        fd["alone_high"] = f.alone_high;
        fd["lost_pct"] = f.lost_pct;
        fd["costs_mine_pct"] = f.costs_mine_pct;
        fd["screens"] = f.screens;
        fd["seats"] = f.seats;
        fd["premium"] = named(f.premium);
        PackedInt64Array advance;
        for (std::int64_t v : f.advance) advance.push_back(v);
        fd["advance"] = advance;
        films.push_back(fd);
    }
    d["films"] = films;
    return d;
}

Dictionary GreenlightCareer::get_edition_options(int64_t movie_id)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    ac::EditionOptions o;
    std::string error;
    d["ok"] = runtime_->edition_options_for_player(movie_id, o, error);
    d["error"] = to_godot(error);
    d["movie_id"] = o.movie_id;
    d["title"] = to_godot(o.title);
    d["currency_code"] = to_godot(o.currency);
    d["available_minor"] = o.available_minor;
    Array editions;
    for (const ac::EditionOption &x : o.editions)
    {
        Dictionary xd;
        xd["edition"] = String(ac::edition_code(x.kind));
        xd["language_code"] = to_godot(x.language_code);
        xd["name"] = to_godot(x.name);
        xd["state"] = to_godot(x.state);
        xd["can_order"] = x.can_order;
        xd["reason"] = to_godot(x.reason);
        xd["cost_minor"] = x.cost_minor;
        xd["ready_at"] = x.ready_at;
        xd["ready_at_date"] = to_godot(greenlight::core::calendar::format_minute(x.ready_at));
        xd["rating"] = x.rating;
        editions.push_back(xd);
    }
    d["editions"] = editions;
    return d;
}

// T7.14: when a film that has not begun could begin with a green light today.
Dictionary GreenlightCareer::get_film_outlook(int64_t project_id)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_) return d;
    ac::FilmOutlook o;
    std::string error;
    d["ok"] = runtime_->film_outlook_for_player(project_id, o, error);
    d["error"] = to_godot(error);
    d["waiting"] = o.waiting;
    d["starts_at"] = o.today.at; // 0: not within a year
    d["waits_for"] = to_godot(o.waits_for);
    d["waits_until"] = o.today.until;
    d["shoot_at"] = o.shoot_at;
    d["finished_at"] = o.finished_at;
    return d;
}

Dictionary GreenlightCareer::get_dub_options(int64_t project_id)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    ac::DubOptions o;
    std::string error;
    d["ok"] = runtime_->dub_options_for_player(project_id, o, error);
    d["error"] = to_godot(error);
    d["project_id"] = o.project_id;
    d["movie_id"] = o.movie_id;
    d["title"] = to_godot(o.title);
    d["stage"] = to_godot(o.stage);
    d["currency_code"] = to_godot(o.currency);
    d["available_minor"] = o.available_minor;
    d["opens_at"] = o.opens_at;
    d["reason"] = to_godot(o.reason);
    d["work_days"] = ac::kDubWorkDays;
    Array languages;
    for (const ac::DubOption &x : o.languages)
    {
        Dictionary xd;
        xd["language_code"] = to_godot(x.language_code);
        xd["name"] = to_godot(x.name);
        xd["state"] = to_godot(x.state);
        xd["can_order"] = x.can_order;
        xd["reason"] = to_godot(x.reason);
        xd["cost_minor"] = x.cost_minor;
        xd["ready_at"] = x.ready_at;
        xd["ready_at_date"] = to_godot(greenlight::core::calendar::format_minute(x.ready_at));
        xd["rating"] = x.rating / 100;
        xd["extra_tickets"] = x.extra_tickets;
        xd["earns_minor"] = x.earns_minor;
        xd["worth_it"] = x.worth_it;
        Array places;
        for (const ac::DubPlace &p : x.places)
        {
            Dictionary pd;
            pd["market_id"] = p.market_id;
            pd["name"] = to_godot(p.name);
            pd["habit"] = String(ac::dub_habit_code(p.habit));
            pd["event"] = p.event;
            pd["opens"] = p.opens;
            pd["subtitled_pct"] = p.subtitled_bp / 100;
            pd["dubbed_pct"] = p.dubbed_bp / 100;
            pd["extra_tickets"] = p.extra_tickets;
            places.push_back(pd);
        }
        xd["places"] = places;
        languages.push_back(xd);
    }
    d["languages"] = languages;
    return d;
}

Dictionary GreenlightCareer::get_showcase_options()
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    ac::ShowcaseOptions o;
    std::string error;
    d["ok"] = runtime_->showcase_options_for_player(o, error);
    d["error"] = to_godot(error);
    d["currency_code"] = to_godot(o.currency);
    d["available_minor"] = o.available_minor;
    d["earliest"] = o.earliest;
    d["latest"] = o.latest;
    d["earliest_date"] = to_godot(greenlight::core::calendar::format_minute(o.earliest));
    d["rest_bp"] = o.rest_bp;
    d["problem"] = to_godot(o.problem);
    Array scales;
    for (const ac::ShowcaseOptions::Scale &s : o.scales)
    {
        Dictionary sd;
        sd["scale"] = to_godot(s.code);
        sd["cost_minor"] = s.cost_minor;
        sd["min_items"] = s.min_items;
        sd["viewers"] = s.viewers;
        sd["markets"] = s.markets;
        scales.push_back(sd);
    }
    d["scales"] = scales;
    Array items;
    for (const ac::ShowcaseOption &x : o.items)
    {
        Dictionary xd;
        xd["kind"] = to_godot(x.kind);
        xd["id"] = x.id;
        xd["title"] = to_godot(x.title);
        xd["genre_name"] = to_godot(x.genre);
        xd["stage"] = to_godot(x.stage);
        xd["pull"] = x.pull;
        xd["rumoured"] = x.rumoured;
        xd["ready_at"] = x.ready_at.value_or(0);
        xd["ready_at_date"] = x.ready_at.has_value() ? to_godot(greenlight::core::calendar::format_minute(*x.ready_at)) : String();
        xd["finished_at"] = x.finished_at.value_or(0);
        xd["finished_at_date"] = x.finished_at.has_value() ? to_godot(greenlight::core::calendar::format_minute(*x.finished_at)) : String();
        items.push_back(xd);
    }
    d["items"] = items;
    return d;
}

Dictionary GreenlightCareer::get_crossover_quote(int64_t film_id)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    ac::CrossoverQuote q;
    std::string error;
    d["ok"] = runtime_->crossover_quote_for_player(film_id, q, error);
    d["error"] = to_godot(error);
    d["film_id"] = q.film_id;
    d["partner_id"] = q.partner_id;
    d["partner"] = to_godot(q.partner);
    d["owner_id"] = q.owner_id;
    d["owner"] = to_godot(q.owner);
    d["own"] = q.own;
    d["currency_code"] = to_godot(q.currency);
    d["low_minor"] = q.low_minor;
    d["high_minor"] = q.high_minor;
    d["own_currency"] = to_godot(q.own_currency);
    d["own_low_minor"] = q.own_low_minor;
    d["own_high_minor"] = q.own_high_minor;
    d["problem"] = to_godot(q.problem);
    return d;
}

Dictionary GreenlightCareer::get_partner_terms(int64_t project_id, int64_t studio_id, int64_t cost_bp, int64_t income_bp)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    ac::PartnerQuote q;
    std::string error;
    d["ok"] = runtime_->partner_terms_for_player(project_id, studio_id, ac::PartnerTerms{cost_bp, income_bp}, q, error);
    d["error"] = to_godot(error);
    d["project_id"] = q.project_id;
    d["title"] = to_godot(q.title);
    d["side"] = to_godot(q.side);
    d["currency_code"] = to_godot(q.currency);
    d["problem"] = to_godot(q.problem);
    d["budget_minor"] = q.budget_minor;
    d["expected_costs_minor"] = q.expected_costs_minor;
    d["partner_pays_minor"] = q.partner_pays_minor;
    d["most_minor"] = q.most_minor;
    d["set_aside_minor"] = q.set_aside_minor;
    d["available_minor"] = q.available_minor;
    d["earns_back_minor"] = q.earns_back_minor;
    d["feeling"] = to_godot(q.feeling);
    return d;
}

Dictionary GreenlightCareer::get_partner_limits()
{
    Dictionary d;
    d["step_bp"] = ac::kPartnerStepBp;
    d["cost_least_bp"] = ac::kPartnerCostLoBp;
    d["cost_most_bp"] = ac::kPartnerCostHiBp;
    d["income_least_bp"] = ac::kPartnerIncomeLoBp;
    d["income_most_bp"] = ac::kPartnerIncomeHiBp;
    d["apart_bp"] = ac::kPartnerApartBp;
    d["rounds"] = ac::kPartnerRounds;
    d["offer_days"] = ac::kPartnerOfferDays;
    d["retry_days"] = ac::kPartnerRetryDays;
    d["months_to_begin"] = ac::kPartnerMonthsToBegin;
    d["years"] = ac::kPartnerYears;
    return d;
}

Dictionary GreenlightCareer::get_effects_options(int64_t project_id)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    ac::EffectsOptions o;
    std::string error;
    d["ok"] = runtime_->effects_options_for_player(project_id, o, error);
    d["error"] = to_godot(error);
    d["project_id"] = o.project_id;
    d["chosen"] = o.chosen;
    d["expected"] = o.expected;
    d["currency_code"] = to_godot(o.currency);
    d["problem"] = to_godot(o.problem);
    Array choices;
    for (const ac::EffectsChoice &c : o.choices)
    {
        Dictionary cd;
        cd["level"] = c.level;
        cd["low_minor"] = c.low_minor;
        cd["high_minor"] = c.high_minor;
        cd["days"] = c.days;
        cd["houses"] = c.houses;
        choices.push_back(cd);
    }
    d["choices"] = choices;
    return d;
}

Dictionary GreenlightCareer::get_publicity_options(int64_t project_id)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    const auto maybe = [](const std::optional<std::int64_t> &v) { return v.has_value() ? Variant(int64_t(*v)) : Variant(); };
    ac::PublicityOptions o;
    std::string error;
    d["ok"] = runtime_->publicity_options_for_player(project_id, o, error);
    d["error"] = to_godot(error);
    d["project_id"] = o.project_id;
    d["currency_code"] = to_godot(o.currency);
    d["problem"] = to_godot(o.problem);
    d["songs_total"] = o.songs_total;
    d["music_bp"] = o.music_bp;
    d["composer"] = to_godot(o.composer);
    d["opening_at"] = maybe(o.opening_at);
    d["finished_at"] = o.finished_at;
    d["remembered_until"] = maybe(o.remembered_until);
    d["forgetting"] = o.forgetting;
    Array items;
    for (const ac::PublicityOption &x : o.items)
    {
        Dictionary i;
        i["kind"] = to_godot(x.kind);
        i["number"] = x.number;
        i["title"] = to_godot(x.title);
        i["status"] = to_godot(x.status);
        i["item_id"] = x.item_id;
        i["earliest"] = x.earliest;
        i["latest"] = maybe(x.latest);
        i["release_at"] = maybe(x.release_at);
        i["cost_minor"] = x.cost_minor;
        i["suggested_at"] = x.suggested_at;
        i["problem"] = to_godot(x.problem);
        i["waits_for"] = to_godot(x.waits_for);
        items.push_back(i);
    }
    d["items"] = items;
    Array rivals;
    for (const ac::PublicityRival &r : o.rivals)
    {
        Dictionary rd;
        rd["release_at"] = r.release_at;
        rd["title"] = to_godot(r.title);
        rd["studio"] = to_godot(r.studio);
        rd["kind"] = to_godot(r.kind);
        rivals.push_back(rd);
    }
    d["rivals"] = rivals;
    Dictionary crowded; // start of the day -> share of the attention left
    for (const auto &[day, share] : o.crowded) crowded[int64_t(day)] = int64_t(share);
    d["crowded"] = crowded;
    return d;
}

namespace
{
    Array finance_lines(const std::vector<ac::FinanceAmount> &lines)
    {
        static const char *kinds[] = {"income", "expense", "funding"};
        Array out;
        for (const ac::FinanceAmount &a : lines)
        {
            Dictionary r;
            r["code"] = String(a.line->code);
            r["name"] = String(a.line->name);
            r["section"] = String(a.line->section);
            r["section_name"] = String(a.line->section_name);
            r["kind"] = String(kinds[static_cast<int>(a.line->kind)]);
            r["result_minor"] = a.result_minor;
            r["cash_in_minor"] = a.cash_in_minor;
            r["cash_out_minor"] = a.cash_out_minor;
            r["before_minor"] = a.before_minor;
            out.push_back(r);
        }
        return out;
    }

    Dictionary ticket_money(const ac::TicketMoney &t)
    {
        Dictionary r;
        r["gross_minor"] = t.gross_minor;
        r["tax_minor"] = t.tax_minor;
        r["cinemas_minor"] = t.cinemas_minor;
        r["distributors_minor"] = t.distributors_minor;
        r["studio_minor"] = t.studio_minor;
        return r;
    }

    Array finance_shares(const std::vector<ac::FinanceShare> &shares)
    {
        Array out;
        for (const ac::FinanceShare &s : shares)
        {
            Dictionary r;
            r["id"] = s.id;
            r["name"] = to_godot(s.name);
            r["income_minor"] = s.income_minor;
            r["expense_minor"] = s.expense_minor;
            out.push_back(r);
        }
        return out;
    }
}

Dictionary GreenlightCareer::get_finance_report(const String &period)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    ac::FinanceReport f;
    std::string error;
    d["ok"] = runtime_->finance_report_for_player(to_std(period), f, error);
    d["error"] = to_godot(error);
    d["currency_code"] = to_godot(f.currency);
    d["step"] = to_godot(f.step);
    d["from_at"] = f.from_at;
    d["to_at"] = f.to_at;
    d["before_from_at"] = f.before_from_at;
    d["before_to_at"] = f.before_to_at;
    d["has_before"] = f.has_before;
    d["income_minor"] = f.income_minor;
    d["expense_minor"] = f.expense_minor;
    d["income_before_minor"] = f.income_before_minor;
    d["expense_before_minor"] = f.expense_before_minor;
    d["cash_start_minor"] = f.cash_start_minor;
    d["cash_end_minor"] = f.cash_end_minor;
    d["cash_in_minor"] = f.cash_in_minor;
    d["cash_out_minor"] = f.cash_out_minor;
    Array buckets;
    for (const ac::FinanceBucket &b : f.buckets)
    {
        Dictionary r;
        r["from_at"] = b.from_at;
        r["to_at"] = b.to_at;
        r["income_minor"] = b.income_minor;
        r["expense_minor"] = b.expense_minor;
        r["cash_in_minor"] = b.cash_in_minor;
        r["cash_out_minor"] = b.cash_out_minor;
        r["cash_end_minor"] = b.cash_end_minor;
        Dictionary sections;
        for (const auto &s : b.sections) sections[String(s.first)] = s.second;
        r["sections"] = sections;
        buckets.push_back(r);
    }
    d["buckets"] = buckets;
    d["lines"] = finance_lines(f.lines);
    d["films"] = finance_shares(f.films);
    d["countries"] = finance_shares(f.countries);
    d["tickets"] = ticket_money(f.tickets);
    return d;
}

namespace
{
    Array badge_list(const std::vector<ac::FilmBadge> &badges)
    {
        Array out;
        for (const ac::FilmBadge &b : badges)
        {
            Dictionary d;
            d["code"] = to_godot(b.code);
            d["text"] = to_godot(b.text);
            d["detail"] = to_godot(b.detail);
            d["at"] = b.at;
            d["weight"] = b.weight;
            out.push_back(d);
        }
        return out;
    }
}

/** T7.17 everything about the player's own studio: films with their badges, goals and rights. */
Dictionary GreenlightCareer::get_my_studio()
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    const auto maybe = [](const std::optional<std::int64_t> &v) { return v.has_value() ? Variant(int64_t(*v)) : Variant(); };
    ac::MyStudio s;
    std::string error;
    d["ok"] = runtime_->my_studio_for_player(s, error);
    d["error"] = to_godot(error);
    d["currency_code"] = to_godot(s.currency);
    Array films;
    for (const ac::StudioFilm &f : s.films)
    {
        Dictionary r;
        r["movie_id"] = f.movie_id;
        r["project_id"] = f.project_id;
        r["run_id"] = f.run_id;
        r["title"] = to_godot(f.title);
        r["genre"] = to_godot(f.genre);
        r["genre_name"] = to_godot(f.genre_name);
        r["franchise_name"] = to_godot(f.franchise);
        r["opened_at"] = f.opened_at;
        r["year"] = f.year;
        r["year_place"] = f.year_place;
        r["year_films"] = f.year_films;
        r["playing"] = f.playing;
        r["total_minor"] = f.total_minor;
        r["total_cents"] = f.total_cents;
        r["admissions"] = f.admissions;
        r["countries"] = f.countries;
        r["audience_score"] = maybe(f.audience_score);
        r["critics"] = maybe(f.critics);
        r["verdict"] = to_godot(f.verdict);
        r["nominations"] = f.nominations;
        r["prizes"] = f.prizes;
        r["returns"] = f.returns;
        r["income_minor"] = maybe(f.income_minor);
        r["cost_minor"] = maybe(f.cost_minor);
        r["badges"] = badge_list(f.badges);
        films.push_back(r);
    }
    d["films"] = films;
    Array goals;
    for (const ac::StudioGoal &g : s.goals)
    {
        Dictionary r;
        r["code"] = to_godot(g.code);
        r["group"] = to_godot(g.group);
        r["name"] = to_godot(g.name);
        r["unit"] = to_godot(g.unit);
        r["value"] = g.value;
        r["reached"] = g.reached();
        Array levels;
        for (const ac::GoalLevel &l : g.levels)
        {
            Dictionary x;
            x["target"] = l.target;
            x["text"] = to_godot(l.text);
            x["reached"] = l.reached;
            x["reached_at"] = maybe(l.reached_at);
            x["movie_id"] = l.movie_id;
            x["title"] = to_godot(l.title);
            levels.push_back(x);
        }
        r["levels"] = levels;
        goals.push_back(r);
    }
    d["goals"] = goals;
    Array rights;
    for (const ac::RightsFilm &f : s.rights)
    {
        Dictionary r;
        r["movie_id"] = f.movie_id;
        r["project_id"] = f.project_id;
        r["title"] = to_godot(f.title);
        r["genre"] = to_godot(f.genre);
        r["finished_at"] = f.finished_at;
        r["earned_minor"] = f.earned_minor();
        for (std::size_t k = 0; k < ac::kRightKinds; ++k)
        {
            const ac::FilmRight &x = f.rights[k];
            Dictionary y;
            y["state"] = to_godot(x.state);
            y["holders"] = to_godot(x.holders);
            y["deals"] = x.deals;
            y["countries"] = x.countries;
            y["offers"] = x.offers;
            y["starts_at"] = maybe(x.starts_at);
            y["until_at"] = maybe(x.until_at);
            y["earned_minor"] = x.earned_minor;
            r[String(ac::kRightKindCodes[k])] = y;
        }
        rights.push_back(r);
    }
    d["rights"] = rights;
    Dictionary sum, earned;
    std::int64_t all = 0;
    for (std::size_t k = 0; k < ac::kRightKinds; ++k)
    {
        earned[String(ac::kRightKindCodes[k])] = s.sum.earned_minor[k];
        all += s.sum.earned_minor[k];
    }
    sum["earned"] = earned;
    sum["earned_minor"] = all;
    sum["year_minor"] = s.sum.year_minor;
    sum["coming_minor"] = s.sum.coming_minor;
    sum["running"] = s.sum.running;
    sum["signed_ever"] = s.sum.signed_ever;
    sum["offers"] = s.sum.offers;
    sum["ending"] = s.sum.ending;
    Array years;
    for (const auto &y : s.sum.years)
    {
        Dictionary x;
        x["year"] = y.first;
        x["earned_minor"] = y.second;
        years.push_back(x);
    }
    sum["years"] = years;
    d["rights_sum"] = sum;
    return d;
}

Array GreenlightCareer::get_film_badges(int64_t movie_id)
{
    std::vector<ac::FilmBadge> badges;
    std::string error;
    if (runtime_) runtime_->film_badges_for_player(movie_id, badges, error);
    return badge_list(badges);
}

Dictionary GreenlightCareer::get_film_finance(int64_t project_id)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    const auto maybe = [](const std::optional<std::int64_t> &v) { return v.has_value() ? Variant(int64_t(*v)) : Variant(); };
    ac::FilmFinanceDetail f;
    std::string error;
    d["ok"] = runtime_->film_finance_for_player(project_id, f, error);
    d["error"] = to_godot(error);
    d["project_id"] = f.film.project_id;
    d["movie_id"] = f.film.movie_id;
    d["title"] = to_godot(f.film.title);
    d["genre_name"] = to_godot(f.film.genre);
    d["stage"] = to_godot(f.film.stage);
    d["verdict"] = to_godot(f.film.verdict);
    d["released_at"] = maybe(f.film.released_at);
    d["budget_minor"] = f.film.budget_minor;
    d["gross_minor"] = f.film.gross_minor;
    d["cinemas_minor"] = f.film.cinemas_minor;
    d["income_minor"] = f.film.income_minor;
    d["cost_minor"] = f.film.cost_minor;
    d["profit_minor"] = f.film.profit_minor();
    d["set_aside_minor"] = f.film.set_aside_minor;
    d["even_at"] = maybe(f.film.even_at);
    d["lines"] = finance_lines(f.lines);
    Array total;
    for (const auto &t : f.total)
    {
        Dictionary r;
        r["at"] = t.first;
        r["total_minor"] = t.second;
        total.push_back(r);
    }
    d["total"] = total;
    d["countries"] = finance_shares(f.countries);
    d["tickets"] = ticket_money(f.tickets);
    Array plan;
    for (std::size_t i = 0; i < ac::kPlannedParts; ++i)
    {
        if (f.film.planned[i] == 0 && f.film.paid[i] == 0) continue;
        Dictionary r;
        r["code"] = String(ac::kPlannedPartTable[i].code);
        r["name"] = String(ac::kPlannedPartTable[i].name);
        r["planned_minor"] = f.film.planned[i];
        r["paid_minor"] = f.film.paid[i];
        plan.push_back(r);
    }
    d["plan"] = plan;
    d["planned_minor"] = f.film.planned_minor();
    d["paid_minor"] = f.film.paid_minor();
    return d;
}

Dictionary GreenlightCareer::get_finance_months()
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    std::vector<ac::FinanceMonth> months;
    std::string error;
    d["ok"] = runtime_->finance_months_for_player(months, error);
    d["error"] = to_godot(error);
    Array out;
    for (const ac::FinanceMonth &m : months)
    {
        const cal::CivilDate day = cal::date_from_minute(m.from_at);
        Dictionary r;
        r["year"] = day.year;
        r["month"] = int64_t(day.month);
        r["income_minor"] = m.income_minor;
        r["expense_minor"] = m.expense_minor;
        out.push_back(r);
    }
    d["months"] = out;
    return d;
}

Dictionary GreenlightCareer::get_finance_forecast()
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    ac::FinanceForecast f;
    std::string error;
    d["ok"] = runtime_->finance_forecast_for_player(f, error);
    d["error"] = to_godot(error);
    d["currency_code"] = to_godot(f.currency);
    d["cash_minor"] = f.cash_minor;
    d["return_pct"] = f.return_pct;
    d["return_films"] = f.return_films;
    d["reserve_minor"] = f.reserve_minor;
    d["bonus_minor"] = f.bonus_minor;
    d["undated_films"] = f.undated_films;
    Array months;
    for (const ac::ForecastMonth &m : f.months)
    {
        Dictionary r;
        r["from_at"] = m.from_at;
        r["to_at"] = m.to_at;
        r["agreed_in_minor"] = m.agreed_in_minor;
        r["agreed_out_minor"] = m.agreed_out_minor;
        r["running_minor"] = m.running_minor;
        r["loans_minor"] = m.loans_minor;
        r["cinemas_minor"] = m.cinemas_minor;
        r["royalties_minor"] = m.royalties_minor;
        r["businesses_minor"] = m.businesses_minor;
        r["balance_agreed_minor"] = m.balance_agreed_minor;
        r["balance_expected_minor"] = m.balance_expected_minor;
        months.push_back(r);
    }
    d["months"] = months;
    Array films;
    for (const ac::ForecastFilm &x : f.films)
    {
        Dictionary r;
        r["project_id"] = x.project_id;
        r["title"] = to_godot(x.title);
        r["release_at"] = x.release_at;
        r["expected_minor"] = x.expected_minor;
        r["shares_minor"] = x.shares_minor;
        r["partner_minor"] = x.partner_minor;
        r["playing"] = x.playing;
        films.push_back(r);
    }
    d["films"] = films;
    return d;
}

Dictionary GreenlightCareer::get_businesses()
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    const auto maybe = [](const std::optional<std::int64_t> &v) { return v.has_value() ? Variant(int64_t(*v)) : Variant(); };
    ac::BusinessesView v;
    std::string error;
    d["ok"] = runtime_->businesses_for_player(v, error);
    d["error"] = to_godot(error);
    d["currency_code"] = to_godot(v.currency);
    d["available_minor"] = v.available_minor;
    Array owned;
    for (const ac::OwnedBusiness &x : v.owned)
    {
        const ac::Business &b = x.company;
        Dictionary r;
        r["id"] = b.id;
        r["ownership_id"] = b.ownership_id;
        r["name"] = to_godot(b.name);
        r["role"] = String(ac::business_rules(b.kind).role);
        r["market_id"] = b.home;
        r["market_name"] = to_godot(b.market_name);
        r["local_currency"] = to_godot(b.currency);
        r["reputation"] = b.reputation;
        r["size"] = b.size;
        r["busy"] = b.busy;
        r["skill"] = b.skill;
        r["reliability"] = b.reliability;
        r["country_size"] = b.country_size;
        r["step"] = b.step;
        r["members"] = b.members;
        r["titles"] = b.titles;
        r["own_titles"] = b.own_titles;
        r["countries"] = to_godot(b.countries);
        r["next_country"] = to_godot(b.next_country);
        r["founded_at"] = x.founded_at;
        r["cost_minor"] = x.cost_minor;
        r["invested_minor"] = x.invested_minor;
        r["covered_minor"] = x.covered_minor;
        r["received_minor"] = x.received_minor;
        r["usual_profit_minor"] = x.usual_profit_minor;
        r["sale_minor"] = x.sale_minor;
        r["cash_local_minor"] = x.cash_local_minor;
        r["unpaid_local_minor"] = x.unpaid_local_minor;
        r["unpaid_since"] = maybe(x.unpaid_since);
        r["lost_at"] = maybe(x.lost_at);
        r["work_local_minor"] = x.twelve_work_minor;
        r["own_local_minor"] = x.twelve_own_minor;
        r["extra_local_minor"] = x.twelve_extra_minor;
        r["fixed_local_minor"] = x.twelve_fixed_minor;
        r["running_local_minor"] = x.twelve_running_minor;
        r["profit_minor"] = x.twelve_profit_minor;
        r["sent_minor"] = x.twelve_sent_minor;
        r["paid_minor"] = x.twelve_covered_minor;
        r["grow_minor"] = x.grow_minor;
        r["grow_problem"] = to_godot(x.grow_problem);
        r["train_minor"] = x.train_minor;
        r["train_problem"] = to_godot(x.train_problem);
        owned.push_back(r);
    }
    d["owned"] = owned;
    Array past;
    for (const ac::PastBusiness &p : v.past)
    {
        Dictionary r;
        r["id"] = p.company_id;
        r["name"] = to_godot(p.name);
        r["role"] = to_godot(p.role);
        r["reason"] = to_godot(p.reason);
        r["founded_at"] = p.founded_at;
        r["ended_at"] = p.ended_at;
        r["cost_minor"] = p.cost_minor;
        r["invested_minor"] = p.invested_minor;
        r["covered_minor"] = p.covered_minor;
        r["received_minor"] = p.received_minor;
        r["sold_minor"] = p.sold_minor;
        past.push_back(r);
    }
    d["past"] = past;
    Array months;
    for (const ac::BusinessMonth &m : v.months)
    {
        Dictionary r;
        r["from_at"] = m.from_at;
        r["to_at"] = m.to_at;
        r["profit_minor"] = m.profit_minor;
        r["sent_minor"] = m.sent_minor;
        r["covered_minor"] = m.covered_minor;
        months.push_back(r);
    }
    d["months"] = months;
    return d;
}

Dictionary GreenlightCareer::get_founding_quote(const String &role, int64_t market_id, int64_t size)
{
    Dictionary d;
    d["ok"] = false;
    ac::BusinessKind kind = ac::BusinessKind::Effects;
    if (!runtime_ || !ac::parse_business_kind(to_std(role), kind))
    {
        d["error"] = String(runtime_ ? "Unknown kind of company." : "Careers directory is not set.");
        return d;
    }
    ac::FoundingQuote q;
    std::string error;
    d["ok"] = runtime_->founding_for_player(kind, market_id, size, q, error);
    d["error"] = to_godot(error);
    d["role"] = to_godot(q.role);
    d["currency_code"] = to_godot(q.currency);
    d["market_id"] = q.market_id;
    d["market_name"] = to_godot(q.market_name);
    d["name"] = to_godot(q.name);
    d["size"] = q.size;
    d["size_least"] = q.size_least;
    d["size_most"] = q.size_most;
    d["size_step"] = q.size_step;
    d["country_size"] = q.country_size;
    d["countries"] = to_godot(q.countries);
    d["available_minor"] = q.available_minor;
    d["cost_minor"] = q.cost_minor;
    d["till_minor"] = q.till_minor;
    d["month_minor"] = q.month_minor;
    d["income_minor"] = q.income_minor;
    d["profit_minor"] = q.profit_minor;
    d["growth_pct"] = q.growth_pct;
    d["problem"] = to_godot(q.problem);
    return d;
}

Dictionary GreenlightCareer::get_studio_money(int64_t amount_minor)
{
    Dictionary d;
    d["ok"] = false;
    if (!runtime_)
    {
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    const auto maybe = [](const std::optional<std::int64_t> &v) { return v.has_value() ? Variant(int64_t(*v)) : Variant(); };
    ac::StudioMoney m;
    std::string error;
    d["ok"] = runtime_->studio_money_for_player(amount_minor, m, error);
    d["error"] = to_godot(error);
    d["currency_code"] = to_godot(m.currency);
    d["cash_minor"] = m.cash_minor;
    d["available_minor"] = m.available_minor;
    d["office_minor"] = m.costs.office_minor;
    d["staff_minor"] = m.costs.staff_minor;
    d["month_minor"] = m.costs.total();
    d["films_a_year_minor"] = m.costs.films_a_year_minor;
    d["unpaid_minor"] = m.unpaid_minor;
    d["unpaid_since"] = maybe(m.unpaid_since);
    d["limit_minor"] = m.bank.limit_minor;
    d["owed_minor"] = m.bank.owed_minor;
    d["free_minor"] = m.bank.free_minor;
    d["least_minor"] = m.bank.least_minor;
    d["bank_problem"] = to_godot(m.bank.problem);
    d["owners_minor"] = m.owners_minor;
    d["owners_most_minor"] = m.owners_most_minor;
    d["owners_problem"] = to_godot(m.owners_problem);
    Array loans;
    for (const ac::LoanRow &l : m.loans)
    {
        Dictionary r;
        r["id"] = l.id;
        r["amount_minor"] = l.amount_minor;
        r["balance_minor"] = l.balance_minor;
        r["rate_bp"] = l.rate_bp;
        r["taken_at"] = l.taken_at;
        r["first_part_at"] = l.first_part_at;
        r["ends_at"] = l.ends_at;
        r["interest_minor"] = l.interest_minor;
        r["overdue_minor"] = l.overdue_minor;
        r["next_minor"] = l.next_minor;
        r["status"] = to_godot(l.status);
        r["closed_at"] = maybe(l.closed_at);
        loans.push_back(r);
    }
    d["loans"] = loans;
    Array quotes;
    for (const ac::LoanQuote &q : m.quotes)
    {
        Dictionary r;
        r["amount_minor"] = q.amount_minor;
        r["months"] = q.months;
        r["rate_bp"] = q.rate_bp;
        r["interest_month_minor"] = q.interest_month_minor;
        r["part_minor"] = q.part_minor;
        r["interest_total_minor"] = q.interest_total_minor;
        r["first_part_at"] = q.first_part_at;
        r["ends_at"] = q.ends_at;
        quotes.push_back(r);
    }
    d["quotes"] = quotes;
    Array months;
    for (const std::int64_t n : ac::kLoanMonths) months.push_back(int64_t(n));
    d["loan_months"] = months;
    return d;
}

Dictionary GreenlightCareer::get_studio_catalogue() const
{
    Dictionary d;
    Array genres;
    for (const ac::GenreInfo &g : ac::genre_catalogue())
    {
        Dictionary gd;
        gd["code"] = String(g.code);
        gd["name"] = String(g.name);
        genres.push_back(gd);
    }
    d["genres"] = genres;
    Array tiers;
    std::vector<std::pair<std::string, std::int64_t>> budgets;
    std::string budget_error;
    if (runtime_) runtime_->budgets_for_player(budgets, budget_error);
    for (const auto &b : budgets)
    {
        Dictionary td;
        td["key"] = to_godot(b.first);
        td["cost_minor"] = b.second;
        tiers.push_back(td);
    }
    d["budget_tiers"] = tiers;
    d["max_campaign_weeks"] = ac::kCampaignMaxWeeks;
    // T7.16: amounts that part people by what they earned in their career.
    std::array<std::int64_t, 3> steps{};
    std::string steps_error;
    PackedInt64Array earning_steps;
    if (runtime_ && runtime_->earning_steps_for_player(steps, steps_error))
    {
        for (const std::int64_t step : steps) earning_steps.push_back(step);
    }
    d["earning_steps"] = earning_steps;
    // T4 release rules (ADR 0008), and how the ticket money is split after tax (ADR 0040).
    Dictionary release;
    release["min_lead_days"] = ac::kMinReleaseLeadDays;
    release["max_lead_days"] = ac::kMaxReleaseLeadDays;
    release["booking_window_days"] = ac::kBookingWindowDays;
    release["max_run_weeks"] = ac::kMaxRunWeeks;
    release["release_weekday"] = int64_t(ac::kWeekdayFriday);
    release["settlement_policy"] = String(ac::kSettlementPolicyCode);
    release["exhibitor_bp"] = ac::kExhibitorBp;
    release["distributor_bp"] = ac::kDistributorBp;
    d["release"] = release;
    // T6.2 television, music and merchandise rights (ADR 0013): the terms a studio can choose from.
    Dictionary rights;
    for (ac::RightsKind k : ac::kAllRights)
    {
        const ac::TermLimits &limits = ac::term_limits(k);
        Dictionary rd;
        rd["name"] = String(ac::rights_kind_name(k));
        rd["months_min"] = limits.months_lo;
        rd["months_max"] = limits.months_hi;
        rd["months_default"] = limits.months_default;
        rd["royalty_min_bp"] = limits.royalty_lo;
        rd["royalty_max_bp"] = limits.royalty_hi;
        rd["royalty_default_bp"] = limits.royalty_default;
        rights[String(ac::rights_kind_code(k))] = rd;
    }
    d["rights"] = rights;
    // T6.3 franchises (ADR 0014).
    Dictionary franchise;
    Array relations;
    for (ac::FilmRelation r : ac::kAllRelations)
    {
        Dictionary rd;
        rd["code"] = String(ac::relation_code(r));
        rd["name"] = String(ac::relation_name(r));
        relations.push_back(rd);
    }
    franchise["relations"] = relations;
    franchise["max_phases"] = ac::kMaxPhases;
    franchise["max_planned_films"] = ac::kMaxPlannedFilms;
    franchise["fatigue_days"] = ac::kFatigueDays;
    franchise["neutral_standing"] = ac::kNeutralStanding;
    franchise["crossover_months"] = ac::kCrossoverMonths;
    franchise["crossover_rounds"] = ac::kCrossoverRounds;
    franchise["teaser_pct"] = ac::kTeaserPct;
    franchise["cameo_fee_pct"] = ac::kCameoFeePct;
    franchise["dropped_cost"] = ac::kDroppedPlanCost;
    d["franchise"] = franchise;
    // T7.6 how many people direct and act in a film (ADR 0031).
    Dictionary parts;
    for (const ac::PartRange &r : ac::kPartRanges)
    {
        Dictionary range;
        range["least"] = r.least;
        range["usual"] = r.usual;
        range["most"] = r.most;
        parts[String(r.role_kind)] = range;
    }
    d["parts"] = parts;
    // T6.10 visual effects (ADR 0024).
    Dictionary effects;
    effects["signing_pct"] = ac::kHousePaySigningPct;
    effects["start_pct"] = ac::kHousePayStartPct;
    effects["penalty_pct"] = ac::kPenaltyPctPerDay;
    effects["penalty_most_pct"] = ac::kPenaltyMostPct;
    effects["valid_days"] = ac::kBidValidDays;
    d["effects"] = effects;
    // T6.11 publicity (ADR 0025).
    Dictionary publicity;
    publicity["remembered_days"] = ac::kHypeDays;
    publicity["hit"] = ac::kHitSong;
    d["publicity"] = publicity;
    // T6.5 re-releases (ADR 0015).
    Dictionary legacy;
    legacy["weeks"] = ac::kReturnWeeks;
    legacy["marathon_weeks"] = ac::kMarathonWeeks;
    legacy["marathon_min"] = ac::kMinMarathonFilms;
    legacy["marathon_max"] = ac::kMaxMarathonFilms;
    legacy["marathon_name_max"] = int64_t(ac::kMaxMarathonName);
    legacy["rest_days"] = ac::kRestDays;
    legacy["restore_years"] = ac::kRestoreYears;
    legacy["premium_restore_years"] = ac::kPremiumRestoreYears;
    legacy["subtitled_bp"] = ac::kForeignLanguageBp;
    legacy["dubbed_least_bp"] = ac::dubbed_audience_bp(ac::DubHabit::Subtitles); // by what a country is used to (T7.13)
    legacy["dubbed_most_bp"] = ac::dubbed_audience_bp(ac::DubHabit::Dubbed);
    legacy["proposal_days"] = ac::kProposalDays;
    legacy["producer_bp"] = 10'000 - ac::kExhibitorBp - ac::kDistributorBp;
    d["legacy"] = legacy;
    // T6.6 showcases (ADR 0016).
    Dictionary media;
    media["max_items"] = ac::kMaxShowcaseItems;
    media["name_min"] = int64_t(ac::kMinShowcaseName);
    media["name_max"] = int64_t(ac::kMaxShowcaseName);
    media["min_days"] = ac::kShowcaseMinDays;
    media["max_days"] = ac::kShowcaseMaxDays;
    media["review_days"] = ac::kReviewLeadDays;
    media["heard_gain"] = ac::kRumourHeard;
    media["denial_cost"] = ac::kRumourDenialCost;
    media["letdown_cost"] = ac::kRumourLetdown;
    media["rest_days"] = ac::kShowcaseRestDays;
    d["media"] = media;
    // Budgets, fees, schedules and quality weights are provisional (ADR 0006).
    d["provisional"] = true;
    return d;
}

int64_t GreenlightCareer::submit_export(const String &destination_path)
{
    ac::CareerJob job;
    job.kind = ac::CareerJobKind::Export;
    job.path = to_std(resolve_path(destination_path));
    if (job.path.empty()) return 0;
    std::error_code ec;
    std::filesystem::create_directories(plat::path_from_utf8(job.path).parent_path(), ec);
    return submit(std::move(job));
}

int64_t GreenlightCareer::submit_import(const String &source_path, bool replace_existing)
{
    ac::CareerJob job;
    job.kind = ac::CareerJobKind::Import;
    job.path = to_std(resolve_path(source_path));
    job.replace_existing = replace_existing;
    if (job.path.empty()) return 0;
    return submit(std::move(job));
}

void GreenlightCareer::request_cancel()
{
    if (runtime_) runtime_->request_cancel();
}

int64_t GreenlightCareer::submit_return_to_copy(const String &uuid, const String &file)
{
    ac::CareerJob job;
    job.kind = ac::CareerJobKind::ReturnToCopy;
    job.uuid = to_std(uuid);
    job.path = to_std(file);
    return submit(std::move(job));
}

int64_t GreenlightCareer::submit_delete_copy(const String &uuid, const String &file)
{
    ac::CareerJob job;
    job.kind = ac::CareerJobKind::DeleteCopy;
    job.uuid = to_std(uuid);
    job.path = to_std(file);
    return submit(std::move(job));
}

int64_t GreenlightCareer::submit_delete_career(const String &uuid)
{
    ac::CareerJob job;
    job.kind = ac::CareerJobKind::DeleteCareer;
    job.uuid = to_std(uuid);
    return submit(std::move(job));
}

Array GreenlightCareer::poll_completed_jobs(int32_t max_count)
{
    Array out;
    if (!runtime_) return out;
    for (const ac::CareerJobResult &r : runtime_->poll(static_cast<std::size_t>(std::max<int32_t>(1, max_count))))
    {
        Dictionary d;
        d["job_id"] = static_cast<int64_t>(r.job_id);
        d["kind"] = String(ac::career_job_kind_name(r.kind));
        d["ok"] = r.ok;
        d["status"] = to_godot(r.status);
        d["error_code"] = to_godot(r.error_code);
        d["error"] = to_godot(r.error);
        d["technical"] = to_godot(r.technical);
        d["uuid"] = to_godot(r.uuid);
        d["elapsed_ms"] = r.elapsed_ms;
        if (r.kind == ac::CareerJobKind::Command)
        {
            d["duplicate"] = r.command.duplicate;
            d["revision"] = r.command.revision;
            d["current_minute"] = r.command.current_minute;
            d["current_date"] = to_godot(cal::format_minute(r.command.current_minute));
            d["events_processed"] = r.command.events_processed;
            d["entity_id"] = r.command.entity_id;
            d["detail_json"] = to_godot(r.command.detail_json);
        }
        out.push_back(d);
    }
    return out;
}

Dictionary GreenlightCareer::get_snapshot() const
{
    Dictionary d;
    if (!runtime_)
    {
        d["open"] = false;
        d["busy"] = false;
        return d;
    }
    const ac::CareerRuntimeSnapshot s = runtime_->snapshot();
    d["open"] = s.open;
    d["busy"] = s.busy;
    d["running_job"] = to_godot(s.running_job);
    d["progress_minute"] = s.progress_minute;
    d["progress_date"] = to_godot(cal::format_minute(s.progress_minute));
    d["progress_events"] = s.progress_events;
    if (s.open) d["summary"] = summary_dict(s.summary);
    d["copy_state"] = String(ac::copy_state_name(s.copy.state));
    d["copies_made"] = s.copy.made;
    d["free_bytes"] = s.free_bytes;
    return d;
}

Dictionary GreenlightCareer::query_page(const Dictionary &request)
{
    Dictionary d;
    if (!runtime_)
    {
        d["ok"] = false;
        d["error"] = String("Careers directory is not set.");
        return d;
    }
    pc::PageRequest r;
    r.kind = to_std(String(request.get("kind", "")));
    r.offset = int64_t(request.get("offset", int64_t(0)));
    r.limit = static_cast<int32_t>(int64_t(request.get("limit", int64_t(50))));
    r.sort = to_std(String(request.get("sort", "")));
    r.ascending = bool(request.get("ascending", true));
    r.market_id = int64_t(request.get("market_id", int64_t(0)));
    r.role = to_std(String(request.get("role", "")));
    r.text = to_std(String(request.get("text", "")));
    r.state = to_std(String(request.get("state", "")));
    r.entity_id = int64_t(request.get("entity_id", int64_t(0)));
    r.format = to_std(String(request.get("format", "")));
    r.language = to_std(String(request.get("language", "")));
    r.gender = to_std(String(request.get("gender", "")));
    r.genre = to_std(String(request.get("genre", "")));
    r.from_age = int64_t(request.get("from_age", int64_t(0)));
    r.to_age = int64_t(request.get("to_age", int64_t(0)));
    r.least_earned_minor = int64_t(request.get("least_earned_minor", int64_t(0)));
    r.most_earned_minor = int64_t(request.get("most_earned_minor", int64_t(0)));

    const pc::QueryPage page = runtime_->page(r);
    d["ok"] = page.ok;
    d["error"] = to_godot(page.error);
    d["total"] = page.total;
    d["offset"] = page.offset;
    PackedStringArray columns;
    if (!page.rows.empty())
    {
        for (const auto &kv : page.rows.front()) columns.push_back(to_godot(kv.first));
    }
    d["columns"] = columns;
    Array rows;
    for (const pc::QueryRow &row : page.rows)
    {
        Dictionary rd;
        for (const auto &kv : row) rd[to_godot(kv.first)] = value_of(kv.second);
        rows.push_back(rd);
    }
    d["rows"] = rows;
    return d;
}

String GreenlightCareer::new_command_id(const String &prefix)
{
    std::string p;
    for (char c : to_std(prefix))
    {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
                        c == '_' || c == '.';
        if (ok && p.size() < 20U) p.push_back(c);
    }
    if (p.empty()) p = "cmd";
    // 8 random hex digits (per session) + a counter: unique per intent, <= 64 chars.
    const std::string salt = ac::CareerService::generate_uuid().substr(0, 8);
    ++command_counter_;
    return to_godot(p + "-" + salt + "-" + std::to_string(command_counter_));
}

Dictionary GreenlightCareer::describe_minute(int64_t minute) const
{
    return minute_info(minute);
}

int64_t GreenlightCareer::add_days(int64_t minute, int64_t days) const
{
    return minute + days * cal::kCalMinutesPerDay;
}

int64_t GreenlightCareer::add_months(int64_t minute, int32_t months) const
{
    return cal::add_months(minute, months);
}

int64_t GreenlightCareer::start_of_next_month(int64_t minute) const
{
    return cal::start_of_next_month(minute);
}

String GreenlightCareer::format_money_short(int64_t amount_minor, int32_t minor_scale, const String &symbol) const
{
    return to_godot(short_money_text(amount_minor, minor_scale, to_std(symbol)));
}

String GreenlightCareer::format_money(int64_t amount_minor, int32_t minor_scale, const String &symbol) const
{
    return to_godot(money_text(amount_minor, minor_scale, to_std(symbol)));
}
