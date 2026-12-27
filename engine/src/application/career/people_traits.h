#ifndef GREENLIGHT_APPLICATION_CAREER_PEOPLE_TRAITS_H
#define GREENLIGHT_APPLICATION_CAREER_PEOPLE_TRAITS_H

#include "studio_operations.h"
#include "world_data_pack.h"

#include <cstdint>
#include <string>
#include <vector>

/**
 * T7.11 who people are and what they are at home in (ADR 0036). Every number here is PROVISIONAL.
 *
 * - Everybody is a woman or a man. It follows from the first name, and changes
 *   nothing about fame, fees, skill or how a career goes.
 * - A part in front of the camera is written for a woman, for a man, or for
 *   anybody. Only somebody it is written for can be asked to play it.
 * - Everybody is at home in one or two kinds of film, and can learn a third
 *   with films of it that audiences liked. The public knows this.
 * - In a film of such a kind they work a little better than elsewhere, in
 *   every job. The same holds for rival studios, and they look for it.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRulePeople = 39;
    inline constexpr const char* kPeopleVersion = "t7-people-1";

    inline constexpr std::int64_t kMostSpecialities = 3;
    inline constexpr std::int64_t kSecondSpecialityPct = 60;       // of the people begin with two
    inline constexpr std::int64_t kLearnFilms = 3, kLearnScore = 60; // so many films of a kind, liked so much on average, make somebody at home in it
    inline constexpr std::int64_t kAtHomeCraft = 250, kElsewhereCraft = 150; // what is added to somebody's skill, and what is taken from it: with the people rivals find, films stay about as good as they were
    inline constexpr std::int64_t kNpcAtHomeMerit = 400;           // how much rivals prefer somebody who is at home in their film

    /** How much of a film somebody knows from home (0..10000): of two genres the first counts twice as much as the second. */
    std::int64_t at_home_bp(const std::vector<std::string>& specialities, const std::string& genre, const std::string& second) noexcept;
    /** Somebody's skill in such a film. */
    std::int64_t craft_in_film(std::int64_t craft, std::int64_t home_bp) noexcept;

    bool load_specialities(persistence::sqlite::SqliteConnection& conn, std::int64_t person_id, std::vector<std::string>& out, std::string* error_message);
    /** Replaces somebody's skill by what it is worth in a film of these genres. */
    bool fit_craft_to_film(persistence::sqlite::SqliteConnection& conn, std::int64_t person_id, const std::string& genre, const std::string& second, std::int64_t& craft, std::string* error_message);
    /** "action,thriller" -> {"action", "thriller"} */
    std::vector<std::string> split_codes(const std::string& list);

    /** Everything above for somebody who has just appeared in the world. */
    bool give_traits(persistence::sqlite::SqliteConnection& conn, std::uint32_t career_seed, std::int64_t person_id, std::int64_t now, std::string* error_message);
    /** A woman or a man, from the first name; where that fits both, a dice of the career decides. */
    Gender gender_of(std::uint32_t career_seed, std::int64_t person_id, const std::string& name, std::uint32_t name_style);

    struct Learned
    {
        std::int64_t person_id = 0;
        std::string name, genre_name;
        bool wished = false; // on the wishlist of the company that was asked for
    };
    /** A film has finished its run: who has now made enough good films of its kind to be at home there. */
    bool learn_from_film(persistence::sqlite::SqliteConnection& conn, std::int64_t movie_id, std::int64_t now, std::int64_t wishlist_of, std::vector<Learned>& out, std::string* error_message);

    // ------------------------------------------------------------ parts
    /** Who a part is for: "female", "male", or empty for anybody. Possible while the film is planned and nobody has been asked. */
    OpResult op_set_part_gender(StudioContext& ctx, std::int64_t actor, std::int64_t role_id, const std::string& gender);
    /** Why this person cannot play it: it is written for somebody else. Empty when they can, and for every job behind the camera. */
    std::string part_problem(Gender part, Gender person);
    bool part_problem(persistence::sqlite::SqliteConnection& conn, std::int64_t role_id, std::int64_t person_id, std::string& out, std::string* error_message);
    /** Why the person who has this part, or was offered it, could not play a character. Empty when they can. */
    bool character_problem(persistence::sqlite::SqliteConnection& conn, std::int64_t role_id, std::int64_t character_id, std::string& out, std::string* error_message);
    /** Parts of a franchise's characters are for whoever could be that character; a character nobody has played yet follows its part. role_id 0: all parts of the film. */
    bool parts_follow_characters(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t role_id, std::string* error_message);
    /** A rival writes a part anew for the other half of the actors: for the person it wants, or because it found nobody. A character of a series becomes a part for anybody. */
    bool rewrite_rival_part(StudioContext& ctx, std::int64_t role_id, std::int64_t home_market_id, std::string* error_message);

    // ------------------------------------------------------------ setup
    /** Everybody in careers from before, and in a new world. Runs its own transaction. */
    bool ensure_people_traits(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
