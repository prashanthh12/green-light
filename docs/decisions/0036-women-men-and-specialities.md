# ADR 0036 — Women and men, what people specialise in, and the wishlist as a page (provisional)

- **Status:** Accepted for development. Every number is **provisional** and waits for the owner's approval.
- **Date:** 2026-12-27
- **Where:** `engine/src/application/career/people_traits.{h,cpp}`, `world_data_pack.{h,cpp}` (names), `film_plan.{h,cpp}`, `casting_desk.{h,cpp}`, `studio_ai.cpp`, migration `027_gender_and_specialities.sql`, `game/scripts/career/wishlist_page.gd`, `talent_page.gd`, `casting_page.gd`, `new_film_page.gd`, `profile_dialog.gd`.
- **Asked for by the owner:** "now the casts gender is not added please add that with specialization of casts profiles with wishlist menu".

## Context

People had a name, an age, a country, fame and hidden skill, but no gender, and nothing said which films suit them. The casting page counted somebody's films of a kind, and that count changed nothing. The wishlist (ADR 0035) was a tab on the Talent page and easy to miss.

## Decision

### 1. Women and men

1. Everybody is a woman or a man. It follows from the first name. Where a name fits both, a dice of the career decides, always the same way.
2. **Gender changes nothing about fame, fees, skill or how a career goes.**
3. It stands on the profile, in the Talent list, on the casting page and on the wishlist.

### 2. Who a part is written for

1. A part in front of the camera is for a woman, for a man, or for anyone. The player chooses this beside the name of the character, for a new film or later when casting, until somebody has been asked. If the player chooses nothing, a part is for anyone.
2. Only somebody it is written for can be asked to play it. Casting shows only them. Somebody found by name or on the wishlist is shown with the reason why not.
3. "Suggest Names" gives names of women and men and sets the choice to match. What the player chose stays, and the name follows it.
4. Work behind the camera is always for anyone.
5. A character of a series stays who it is. If both women and men have already played a character, the part is for anyone.
6. Rivals write their parts for women and men too, about half and half. As in reality, a rival writes a part anew for the person it wants most, with a new name. A character of a series stays who it is.

### 3. Specialities

1. Everybody is at home in one or two genres: those they made most and best films of, or, for newcomers, something films are often made of. 60 of 100 people begin with two. Everybody can see this.
2. **In a film of such a genre people work a little better than elsewhere, in every job.** At home somebody's skill counts 2.5 points of 100 more, elsewhere 1.5 points less. Rivals find a little less than half of their people at home, so films are about as good on average as before. In a film with two genres the first counts twice as much as the second.
3. **People learn.** Three films of another genre, liked by audiences with 60 of 100 on average, make somebody at home there too. Nobody has more than three specialities, and nobody loses one. A letter tells the player when somebody on the wishlist has learned one.
4. An audition already shows the effect, because it judges somebody in this part.
5. Rivals prefer people who are at home in their film a little, by the same rules. Fame and good films still count more.
6. "Knows the Genre" on the casting page puts people first who are at home in the genres of the film, then those who made most films of them. "Specialists only" leaves out everybody else.

### 4. The wishlist as a page

The wishlist has its own entry in the menu, under Talent. It can show one profession, women or men, one speciality, or only those who are free now, in five orders. Its rules (ADR 0035) did not change.

## Why not

- **No fee for a speciality.** Fees follow fame. If a specialist cost more, the page would only say the same thing twice.
- **No penalty that keeps somebody out of a genre.** A great actor is still better than a weak one who is at home there. The choice should be interesting, not obvious.
- **No gender for a part by itself.** The game does not decide for the player who a character is.
- **No changing of the characters of old films.** Films from before keep their names. Their characters get a gender only when somebody plays them again.

## What stays the same

- Fame, fees, answers to offers, dates and shares.
- Careers from before: everybody gets a gender and specialities when the career is opened (schema 27). Films that are finished keep their scores.
- The share of disasters and of films over $1 billion is the owner's decision. It was measured before and after (report T7.11).
