#ifndef GREENLIGHT_APPLICATION_CAREER_FRANCHISES_H
#define GREENLIGHT_APPLICATION_CAREER_FRANCHISES_H

#include "studio_operations.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/**
 * T6.3 franchises and cinematic universes (ADR 0014). Every value here is
 * PROVISIONAL.
 *
 * A franchise belongs to one studio and holds phases, characters and films. A
 * film of a franchise starts as a plan, which costs nothing, and becomes an
 * ordinary project when the studio starts it. From then on it follows every
 * rule other films follow; what the franchise adds is what the public brings
 * along: people know the earlier films, expect as much as the last ones
 * delivered, tire of films that follow too quickly, and care who plays whom.
 * Nothing here touches a film's quality.
 *
 * Another studio's characters need its permission, for one film and a fixed
 * fee. NPC studios found franchises, plan films and ask for permissions
 * through the same operations as the player.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRuleFranchise = 23;
    inline constexpr const char* kFranchiseVersion = "t6-franchise-1";

    enum class FilmRelation : std::uint8_t
    {
        Original = 0,
        Sequel = 1,
        Prequel = 2,
        SpinOff = 3,
        Crossover = 4,
        Reboot = 5
    };
    inline constexpr FilmRelation kAllRelations[] = {FilmRelation::Original,  FilmRelation::Sequel,    FilmRelation::Prequel,
                                                     FilmRelation::SpinOff, FilmRelation::Crossover, FilmRelation::Reboot};
    const char* relation_code(FilmRelation r) noexcept; // original, sequel, prequel, spin_off, crossover, reboot
    const char* relation_name(FilmRelation r) noexcept; // "Original", "Sequel", ..., "Spin-off"
    bool parse_relation(const std::string& code, FilmRelation& out) noexcept;

    // ------------------------------------------------------------ events
    inline constexpr const char* kEventCrossoverTurn = "franchise.turn";         // subject: crossover_talk; an NPC side answers
    inline constexpr const char* kEventCrossoverLapse = "franchise.lapse";       // subject: crossover_talk; the offer runs out
    inline constexpr const char* kEventCrossoverEnd = "franchise.permit_end";    // subject: crossover_permit
    inline constexpr std::int32_t kPriorityCrossoverLapse = 122;
    inline constexpr std::int32_t kPriorityCrossoverEnd = 123;
    inline constexpr std::int32_t kPriorityCrossoverTurn = 222;

    // ------------------------------------------------------------ limits
    inline constexpr std::size_t kMaxFranchiseName = 60U;
    inline constexpr std::size_t kMaxTheme = 240U;
    inline constexpr std::size_t kMaxCharacterName = 48U;
    inline constexpr std::int64_t kMaxPhases = 8;
    inline constexpr std::int64_t kMaxCharacters = 40;
    inline constexpr std::int64_t kMaxPlannedFilms = 12;

    // ------------------------------------------------------------ what the public brings along
    /** Standing (0..10000) before any film has been judged. */
    inline constexpr std::int64_t kNeutralStanding = 5'000;
    /** Share (%) of the people who know the best-known earlier film that hear of the new one at once. */
    inline constexpr std::int64_t kFranchiseKnownPct = 60;
    /** Anticipation gained or lost per point of standing above or below neutral (%). */
    inline constexpr std::int64_t kFranchiseHopesPct = 30;
    /** How much of both a film keeps, by how close it is to the films before it (%). */
    inline constexpr std::int64_t relation_pull_pct(FilmRelation r) noexcept
    {
        switch (r)
        {
        case FilmRelation::Sequel: return 100;
        case FilmRelation::Prequel: return 85;
        case FilmRelation::SpinOff: return 60;
        case FilmRelation::Crossover: return 110;
        case FilmRelation::Reboot: return 50;
        case FilmRelation::Original:
        default: return 0;
        }
    }
    /** A film announced as part of a public plan before it was started is waited for. */
    inline constexpr std::int64_t kPlannedHopes = 200;
    inline constexpr std::int64_t kDroppedPlanCost = 300; // standing lost when a public plan is dropped

    /** Audience fatigue: films of the same franchise that opened in a market during the two years before. */
    inline constexpr std::int64_t kFatigueDays = 730;
    inline constexpr std::int64_t kFatigueMax = 1'600;    // anticipation lost to a film that opened the same day
    inline constexpr std::int64_t kFatigueCap = 3'000;    // for all of them together
    inline constexpr std::int64_t kPartnerFatiguePct = 50; // films of the other franchise in a crossover
    inline constexpr std::int64_t relation_fatigue_pct(FilmRelation r) noexcept
    {
        return r == FilmRelation::SpinOff ? 70 : (r == FilmRelation::Crossover ? 60 : 100);
    }
    /** Loss for one earlier film that opened `days` before; a loved franchise tires people less. */
    inline constexpr std::int64_t fatigue_from(std::int64_t days, std::int64_t standing, FilmRelation relation) noexcept
    {
        if (days < 0 || days >= kFatigueDays) return 0;
        return kFatigueMax * (kFatigueDays - days) / kFatigueDays * relation_fatigue_pct(relation) / 100 * (15'000 - standing) / 10'000;
    }

    /** Who plays whom: changes in anticipation once the cast is known and fixed. */
    inline constexpr std::int64_t kReturningLead = 200;
    inline constexpr std::int64_t kRecastLead = 500;
    inline constexpr std::int64_t kRecastSupporting = 150;

    /** Weight (%) of a new verdict in the franchise's standing. */
    inline constexpr std::int64_t standing_weight_pct(FilmRelation r) noexcept
    {
        switch (r)
        {
        case FilmRelation::SpinOff: return 25;
        case FilmRelation::Crossover: return 30;
        case FilmRelation::Reboot: return 70;
        default: return 50;
        }
    }
    /** Standing after a film that audiences gave `score` (0..10000). A reboot first forgets half of the past. */
    std::int64_t standing_after(const std::optional<std::int64_t>& before, std::int64_t score, FilmRelation relation) noexcept;

    /** Goods of a well-liked series sell better than those of a single film: up to +30%. */
    std::int64_t franchise_goods_bp(const std::optional<std::int64_t>& standing, std::int64_t films) noexcept;

    // ------------------------------------------------------------ the scene after the credits
    inline constexpr std::int64_t kTeaserPct = 1;            // of the production budget
    inline constexpr std::int64_t kCameoFeePct = 20;         // of what the actor asks for a leading role
    inline constexpr std::int64_t kCameoBuzz = 150;
    inline constexpr std::int64_t kMaxBuzz = 600;
    /** Extra anticipation for the film it points at, from what audiences thought of the film that carries it. */
    std::int64_t teaser_buzz(std::int64_t score, bool cameo) noexcept;

    // ------------------------------------------------------------ crossovers with other studios
    inline constexpr std::int64_t kCrossoverMonths = 36;       // to greenlight the film
    inline constexpr std::int64_t kCrossoverBaseTickets = 2'000;
    inline constexpr std::int64_t kCrossoverAdmissionsBp = 150; // of everything the franchise sold
    inline constexpr std::int64_t kCrossoverMaxTickets = 60'000;
    inline constexpr std::int64_t kCrossoverOfferDays = 21;
    inline constexpr std::int64_t kCrossoverReplyLo = 3, kCrossoverReplyHi = 9;
    inline constexpr std::int64_t kCrossoverRounds = 2;        // offers from each side; the last one is final
    inline constexpr std::int64_t kCrossoverRetryDays = 90;
    /** Studios ask more of a partner whose name means little: 130% without any reputation, the fair fee from 30 points up. */
    inline constexpr std::int64_t crossover_trust_bp(std::int64_t reputation) noexcept
    {
        return 13'000 - (reputation < 0 ? 0 : (reputation > 3'000 ? 3'000 : reputation));
    }
    /** Fair fee in tickets for one film, from public figures. */
    std::int64_t crossover_value(std::int64_t admissions, const std::optional<std::int64_t>& standing, std::int64_t money_scale = 1) noexcept;

    // ------------------------------------------------------------ operations
    /** Founds a franchise, empty or around the studio's own finished film (its lead then plays `hero`). */
    OpResult op_create_franchise(StudioContext& ctx, std::int64_t actor, const std::string& name, const std::string& theme, std::int64_t movie_id,
                                 const std::string& hero);
    OpResult op_add_phase(StudioContext& ctx, std::int64_t actor, std::int64_t franchise_id, const std::string& name);
    /** Adds a character; with a film and a person it also records who played it there. */
    OpResult op_add_character(StudioContext& ctx, std::int64_t actor, std::int64_t franchise_id, const std::string& name, std::int64_t movie_id,
                              std::int64_t person_id);

    struct FilmPlan
    {
        std::int64_t franchise_id = 0;
        std::int64_t phase_id = 0;   // 0: none
        FilmRelation relation = FilmRelation::Sequel;
        std::int64_t follows_id = 0; // franchise_film; 0: the newest film
        std::int64_t partner_id = 0; // crossover
        std::string title;
        std::string genre;           // empty: those of the film it follows
        std::string second_genre;    // T7.9
    };
    /** A name without spaces around it; false when it is too long or holds control characters (T7.9). */
    bool clean_character_name(const std::string& raw, std::string& out);
    /**
     * T7.9 the name of a part in a film of a franchise: the character of that name plays, a new one is added. `series` says
     * whether the film belongs to a franchise at all; nothing happens when it does not.
     */
    OpResult name_franchise_part(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, std::int64_t role_id, const std::string& name, bool& series);
    OpResult op_plan_film(StudioContext& ctx, std::int64_t actor, const FilmPlan& plan);
    /** T7.10 a film that is still a plan: its title, genres and phase. What the public has been promised stays. */
    struct PlanChange
    {
        std::int64_t film_id = 0;
        std::string title;
        std::string genre;         // empty: the genres stay
        std::string second_genre;  // only with `genre`; empty: just one
        std::int64_t phase_id = 0; // 0: none
    };
    OpResult op_change_plan(StudioContext& ctx, std::int64_t actor, const PlanChange& change);
    OpResult op_announce_film(StudioContext& ctx, std::int64_t actor, std::int64_t film_id);
    OpResult op_drop_film(StudioContext& ctx, std::int64_t actor, std::int64_t film_id);
    /** Turns a plan into a project in development. */
    OpResult op_start_film(StudioContext& ctx, std::int64_t actor, std::int64_t film_id, const std::string& budget_tier, const std::string& logline);
    /** Decides which character a part is; 0 takes the character away. */
    OpResult op_cast_character(StudioContext& ctx, std::int64_t actor, std::int64_t role_id, std::int64_t character_id);
    OpResult op_tease_film(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, std::int64_t film_id, std::int64_t character_id);
    /** The asker's opening offer for a planned crossover, or either side's next offer in open talks. */
    OpResult op_offer_crossover(StudioContext& ctx, std::int64_t actor, std::int64_t film_id, std::int64_t talk_id, std::int64_t fee_minor);
    OpResult op_accept_crossover(StudioContext& ctx, std::int64_t actor, std::int64_t talk_id);
    OpResult op_decline_crossover(StudioContext& ctx, std::int64_t actor, std::int64_t talk_id);

    // ------------------------------------------------------------ inside the studio's own rules
    bool franchise_blocks_greenlight(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t now, std::string& reason, std::string* e);
    bool franchise_greenlit(StudioContext& ctx, std::int64_t project_id, std::string* e);
    /** Writes who played whom into the finished film. */
    bool franchise_film_finished(StudioContext& ctx, std::int64_t project_id, std::int64_t movie_id, std::string* e);
    /** What the public brings along, once the project has been announced. */
    bool franchise_announced(StudioContext& ctx, std::int64_t project_id, std::string* e);
    /** A cancelled project gives its place back to the plan. */
    bool franchise_cancelled(StudioContext& ctx, std::int64_t project_id, std::string* e);
    /** Bookings open: audiences that saw another film of the franchise not long ago are less curious. */
    bool franchise_opening(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t market_id, std::int64_t release_at, std::int64_t now,
                           std::int64_t& loss, std::int64_t& anticipation, std::string* e);
    /** The verdict of a completed run; `note` is a sentence for the producer's mail, or empty. */
    bool franchise_judged(persistence::sqlite::SqliteConnection& conn, std::int64_t movie_id, std::int64_t score, std::int64_t now, std::string& note, std::string* e);

    /** The person who last played the character that a part is; 0 when there is none. */
    bool franchise_performer(persistence::sqlite::SqliteConnection& conn, std::int64_t role_id, std::int64_t& person_id, std::string* e);

    // ------------------------------------------------------------ public outlook
    struct FranchiseOutlook
    {
        std::int64_t franchise_id = 0; // 0: not part of a franchise
        std::string franchise;
        std::string relation;
        std::optional<std::int64_t> standing;
        struct Market
        {
            std::int64_t market_id = 0;
            std::string name;
            std::int64_t fatigue = 0;   // anticipation lost (0..10000)
            std::string recent;         // the latest film of the franchise there, if within two years
            std::int64_t days_since = 0;
        };
        std::vector<Market> markets;
        // T7.10 the quarter it was promised for, and the anticipation lost to a film that opens much later (0: none)
        std::int64_t planned_for = 0;
        std::int64_t late_loss = 0;
    };
    /** How rested the audience is if the project (or, with project 0, the next sequel of a franchise) opens on `release_at`. */
    bool franchise_outlook(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t franchise_id, std::int64_t release_at, FranchiseOutlook& out,
                           std::string* e);

    struct CrossoverQuote
    {
        std::int64_t film_id = 0;
        std::int64_t partner_id = 0;
        std::string partner;
        std::int64_t owner_id = 0;
        std::string owner;
        bool own = false;            // no permission needed
        std::string currency;        // the owner's
        std::int64_t low_minor = 0;
        std::int64_t high_minor = 0;
        std::string own_currency;    // the asker's
        std::int64_t own_low_minor = 0;
        std::int64_t own_high_minor = 0;
        std::string problem;         // why no offer can be sent now; empty: it can
    };
    bool crossover_quote(persistence::sqlite::SqliteConnection& conn, std::int64_t actor, std::int64_t film_id, std::int64_t now, CrossoverQuote& out, std::string* e);

    // ------------------------------------------------------------ NPC studios, events, setup
    /** One monthly look at the studio's franchises; `started` when it opened a project. */
    bool npc_franchise_film(StudioContext& ctx, std::int64_t company_id, const std::string& budget_tier, bool& started, std::string* e);

    void register_franchise_handlers(CareerCalendar& calendar);

    /**
     * One-time, idempotent setup: the rule version and the series that existed
     * before the career began, found among the generated films of each studio.
     * In a world that nobody has seen yet the later films are also renamed
     * after the first; an upgraded save keeps every title. Own transaction.
     */
    bool ensure_franchises(persistence::sqlite::SqliteConnection& conn, bool new_world, std::string* error_message);
}

#endif
