#ifndef GREENLIGHT_CAREER_BRIDGE_H
#define GREENLIGHT_CAREER_BRIDGE_H

#include "../application/career/career_runtime.h"

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>

#include <cstdint>
#include <memory>
#include <string>

namespace godot
{
    /**
     * T2 career bridge (TDD §18): the only surface Godot uses for careers.
     *
     * Every mutation is an asynchronous job executed by the native
     * CareerRuntime worker (single SQLite writer). GDScript submits jobs,
     * polls results each frame, renders immutable snapshots and reads
     * paginated, whitelisted read models. No SQL, no hidden attributes and no
     * file paths outside the careers directory cross this boundary.
     */
    class GreenlightCareer : public RefCounted
    {
        GDCLASS(GreenlightCareer, RefCounted)

    protected:
        static void _bind_methods();

    public:
        GreenlightCareer();
        ~GreenlightCareer() override;

        // Lifecycle
        bool set_careers_dir(const String &dir_path);
        String get_careers_dir() const;
        void shutdown();

        // Career library and setup (synchronous, read-only)
        Array list_careers() const;
        // T7.5: earlier versions of a career, newest first, with their dates.
        Array list_copies(const String &uuid) const;
        Array get_home_market_choices(int32_t start_year) const;
        Dictionary get_setup_limits() const;
        Dictionary validate_setup(const Dictionary &setup) const;

        // Asynchronous jobs: each returns a job id, or 0 when not accepted.
        int64_t submit_create_career(const Dictionary &setup);
        int64_t submit_open_career(const String &uuid);
        int64_t submit_close_career();
        int64_t submit_advance(const String &command_id, int64_t target_minute, bool stop_on_inbox = false,
                               int64_t expected_revision = -1);
        int64_t submit_resolve_decision(const String &command_id, int64_t decision_id, const String &option_key,
                                        int64_t expected_revision = -1);
        int64_t submit_mark_inbox_read(const String &command_id, int64_t inbox_item_id);
        /** T3 studio action for the player (same validated path as NPC studios); 0 if the action name is unknown. */
        int64_t submit_studio_command(const String &command_id, const String &action, const Dictionary &args,
                                      int64_t expected_revision);
        Dictionary get_talent_quote(int64_t person_id, const String &role_kind);
        Dictionary get_team_fame(int64_t project_id);
        // T7.9: a new film, how it is made, and who could play in it
        Dictionary get_genre_outlook(const String &genre, const String &second_genre);
        Array get_character_ideas(int64_t seed, int64_t count, const String &gender);
        Dictionary get_shoot_plan(int64_t project_id);
        Dictionary get_shoot_quote(int64_t project_id, int64_t crew, int64_t sets, int64_t places, int64_t days);
        Dictionary get_casting(int64_t role_id, const Dictionary &options);
        Dictionary get_share_quote(int64_t role_id, int64_t person_id);
        Dictionary get_studio_catalogue() const;
        /** T4: would this distributor take the film in this market (public forecast only)? */
        Dictionary get_distribution_quote(int64_t project_id, int64_t market_id, int64_t distributor_id);
        Dictionary get_award_entry_options(int64_t award_event_id);
        /** T6.1: premium cameras and masters for one of the player's projects, with prices, dates and reasons. */
        Dictionary get_format_options(int64_t project_id);
        Dictionary get_dub_options(int64_t project_id);
        Dictionary get_film_outlook(int64_t project_id);
        Dictionary get_license_quote(const Dictionary &args);
        Dictionary get_rights_quote(const Dictionary &args);
        Dictionary get_franchise_outlook(int64_t project_id, int64_t franchise_id, int64_t release_at);
        // T7.10: the wishlist, the parts of the player's films somebody on it could take, and what a phase can be announced with.
        Dictionary get_wishes();
        Dictionary get_wish_parts(int64_t person_id);
        Dictionary get_phase_choices(int64_t phase_id);
        String quarter_text(int64_t minute) const;
        /** args: movie_id, version_id (0: best print), release_at, movies [id, ...] of a marathon. */
        Dictionary get_rerelease_outlook(const Dictionary &args);
        Dictionary get_edition_options(int64_t movie_id);
        /** T6.8: the films of one week (from a Friday) in one country, side by side. */
        Dictionary get_clash_outlook(int64_t market_id, int64_t week_from);
        Dictionary get_showcase_options();
        Dictionary get_crossover_quote(int64_t film_id);
        Dictionary get_partner_terms(int64_t project_id, int64_t studio_id, int64_t cost_bp, int64_t income_bp);
        /** T7.19: what can be agreed at all, and for how long. */
        Dictionary get_partner_limits();
        Dictionary get_effects_options(int64_t project_id);
        Dictionary get_publicity_options(int64_t project_id);
        Dictionary get_studio_money(int64_t amount_minor);
        Dictionary get_finance_report(const String &period);
        Dictionary get_film_finance(int64_t project_id);
        Dictionary get_finance_forecast();
        Dictionary get_finance_months();
        Dictionary get_my_studio();
        Array get_film_badges(int64_t movie_id);
        Dictionary get_businesses();
        Dictionary get_founding_quote(const String &role, int64_t market_id, int64_t size);
        int64_t submit_export(const String &destination_path);
        int64_t submit_import(const String &source_path, bool replace_existing = false);
        // T7.5: these need the career to be closed. `file` is a name list_copies gave.
        int64_t submit_return_to_copy(const String &uuid, const String &file);
        int64_t submit_delete_copy(const String &uuid, const String &file);
        int64_t submit_delete_career(const String &uuid);
        void request_cancel();
        Array poll_completed_jobs(int32_t max_count = 16);

        // Read side
        Dictionary get_snapshot() const;
        Dictionary query_page(const Dictionary &request);

        // Helpers
        String new_command_id(const String &prefix);
        Dictionary describe_minute(int64_t minute) const;
        int64_t add_days(int64_t minute, int64_t days) const;
        int64_t add_months(int64_t minute, int32_t months) const;
        int64_t start_of_next_month(int64_t minute) const;
        String format_money(int64_t amount_minor, int32_t minor_scale, const String &symbol) const;
        String format_money_short(int64_t amount_minor, int32_t minor_scale, const String &symbol) const;

    private:
        int64_t submit(greenlight::application::career::CareerJob job);

        std::unique_ptr<greenlight::application::career::CareerRuntime> runtime_;
        String careers_dir_;
        uint64_t command_counter_ = 0ULL;
    };
}

#endif
