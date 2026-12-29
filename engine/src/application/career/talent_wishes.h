#ifndef GREENLIGHT_APPLICATION_CAREER_TALENT_WISHES_H
#define GREENLIGHT_APPLICATION_CAREER_TALENT_WISHES_H

#include "studio_operations.h"
#include "world_data_pack.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/**
 * T7.10 the wishlist: people the player's studio wants to work with (ADR 0035).
 *
 * It is a private list and changes nothing in the world. It shows what
 * everybody may know (fame, films, what somebody asks for, until when they
 * work elsewhere), finds the parts of the studio's own films that somebody
 * could take, and a letter says when somebody on it is free again or is about
 * to stop working. An offer goes the usual way, with the usual rules.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kMostWishes = 100;

    OpResult op_add_wish(StudioContext& ctx, std::int64_t actor, std::int64_t person_id);
    OpResult op_remove_wish(StudioContext& ctx, std::int64_t actor, std::int64_t person_id);

    /** Once a day, for the player's studio: who is free again, and who will soon stop working. */
    bool look_after_wishes(StudioContext& ctx, std::string* error_message);

    struct Wish
    {
        std::int64_t person_id = 0;
        std::string name, market_code, market_name;
        std::string profession;               // what they are known for
        std::string professions;              // everything they do, separated by commas
        Gender gender = Gender::Any;          // T7.11
        std::string genres, specialities;     // what they are at home in: codes separated by commas, and as people read it (T7.11)
        std::int64_t age = 0;
        std::int64_t fame = 0, fame_then = 0; // 0..10000 at home: today, and on the day they were added
        std::int64_t added_at = 0;
        std::int64_t asks_minor = 0;          // for the work they are known for, without a share
        std::int64_t earned_minor = 0;        // in their whole career, in the player's money (T7.16)
        std::int64_t films = 0, score = -1;   // the public has seen, and what audiences thought of them on average
        std::int64_t with_you = 0;
        std::int64_t busy_until = 0;          // 0: free
        std::int64_t leaves_at = 0;           // 0: goes on
        bool retired = false;
        std::int64_t parts = 0;               // of the studio's own films they could be asked for now
    };
    bool wish_list(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t now, std::vector<Wish>& out, std::string* error_message);

    /** A part of one of the studio's own films that this person could play or do. */
    struct WishPart
    {
        std::int64_t role_id = 0, project_id = 0;
        std::string title, role_kind, character;
        std::int64_t number = 1;           // the second lead has number 2
        std::int64_t of_kind = 1;          // how many such parts the film has
        Gender part = Gender::Any;         // whom it is written for (T7.11)
        std::int64_t home_bp = 0;          // how much of the film they know from home (T7.11)
        std::int64_t from = 0, until = 0;  // when they are needed
        std::int64_t busy_until = 0;       // T7.14: works on another film until then, and the film would wait; 0: free when they are needed
        std::int64_t starts_at = 0;        // when the film would begin with them
        std::int64_t later_days = 0;       // than it would without them
        std::int64_t asks_minor = 0;
        std::string problem;               // why they cannot be asked now
    };
    bool wish_parts(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t now, std::int64_t person_id, std::vector<WishPart>& out, std::string* error_message);
}

#endif
