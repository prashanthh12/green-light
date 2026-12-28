# ADR 0034 — Genre mixes, named characters, and a cost that comes from the making (provisional)

- **Status:** Accepted for development. Every number is **provisional** and waits for the owner's approval. Decided by the owner (2026-12-26): **nobody chooses a budget when a film begins**, a film can mix genres, its cast is chosen at the start, characters have names, and the game shows how large a film is.
- **Date:** 2026-12-26
- **Where:** `engine/src/application/career/film_plan.{h,cpp}`, `casting_desk.{h,cpp}`, `genre_sql.h`, migration `025_film_plans.sql`, `game/scripts/career/new_film_page.gd`, `casting_page.gd`, `shoot_plan_section.gd`, `film_words.gd`.
- **Asked for by the owner:** "when creating a movie we have the options of mix of genre, and there only we can select how many cast we want", "for characters we have to give characters name", "we don't want budget selecting at start it not needed, the film making process should cost that much", "we have to know what's the scale kind things and make user friendly hiring casting page".

## Context

A new film asked for a budget class before anything else was known: no script, no cast, no idea of how it would be shot. The class then decided the cost, the look and the length of the shoot in one step. A film had one genre. Actors played "Lead 1". Hiring happened in a window with a plain table.

## Decision

### 1. Two genres

1. A film has a main genre and, if its studio likes, a second one. Any two can be mixed; the page names the ones that often go together.
2. **The main genre counts twice, the second once,** wherever the kind of a film matters: the taste of audiences and juries, the season, the price of rights, what people expect of effects.
3. **A mix is not always better.** Its audience is the average of both, so a genre that people do not like pulls the film down. Only where people like both genres (more than 65 of 100) the mix has a little more to offer: 15% of what the less liked one has above 65.
4. **Rivals think of a second genre for every other film,** and directors for every other idea. They leave it out when the audiences of the world like the main genre alone better. The first version mixed by chance alone. That makes the best-liked films less liked, and fewer films earned over $1 billion (41 instead of 61 in seven large worlds; part of it can be chance).

### 2. The cast at the start

The new film page asks for directors (1 or 2), leads (1 to 4) and supporting parts (0 to 8). The limits are those of ADR 0031. Parts can still be added and removed until the green light.

### 3. Characters

Every actor plays somebody. The player names the characters, or takes an idea of the game; a name can be changed until the film is shot. It appears in the credits. In a franchise the name belongs to the character of the series, so that the next film knows it. Rivals name theirs too. All names are invented.

### 4. The cost comes from the making

There is no budget to choose. Before the green light the player plans how the film is made:

| Part | Share of the cost of an even film | Levels |
|---|---|---|
| Crew and equipment, by the day | 45% | six, from a handful of people to several units |
| Sets, costumes and props | 30% | six |
| Places | 25% | six |
| Days | the crew costs more or less with them | half to twice the usual time |

- **The cost is the sum.** Fees of the team and visual effects come on top, as before.
- **The size is read from the cost:** tiny, small, medium, big, huge or giant. A film is as large as the largest size whose usual cost it reaches; 95% of it is enough. The page also says how much is missing to the next size, and how large such films usually are.
- **Money helps where the story needs it.** Each part has a weight for each genre: a fantasy lives from its sets (50 of 100), an adventure from its places (40), an animation from its crew (80). The same money spent elsewhere shows less.
- **Haste is dangerous:** each percent below the usual days makes accidents 0.2 percentage points likelier; each percent above makes them 0.05 points less likely.
- **The game suggests a plan:** the usual size for this kind of film, or a smaller one when the studio or its home cannot carry that. It works without touching anything.
- **Nothing is spent before the green light.** The question before it names the cost, what stays free, and what stays open.
- **Prices rise every month,** and the cost of a planned film with them. At the green light it is settled.

A plan keeps promises:

- Somebody who works for a share was promised a film of that size, so it cannot become smaller than it was then.
- Prices of effects companies follow the cost while they talk. After a contract is signed the film cannot grow.

**Rivals make their films alike in everything.** They choose a size as before, and it costs what it always did. An even plan of the player costs and looks exactly the same as a rival's film of that size, so nobody has an advantage from the rules.

### 5. The casting page

A page of its own instead of a window. On the left are all parts of the film, on the right the people who could take one:

- **Best Fit** puts fame (40%), what audiences thought of their films (35%) and films of this kind (25%) together, lowers it when the fee takes more than 40% of what the film costs, and puts whoever played the character before at the top. It is advice, not a rule of the simulation.
- Other orders are fame, fee and films of this kind. Name, country and a highest fee narrow the list. Busy people were left out unless asked for. Since ADR 0039 they are in the list, with the day the film would start with them.
- **How likely is a yes?** For four usual offers, and any other between 50% and 160% of the fee, the page says it in words. It is what a studio can expect of somebody whose ambition it does not know. Craft and ambition stay hidden.
- After an offer the page goes on to the next open part.

## Why not

- **No free choice of the money.** A field for an amount would be a budget at the start again, only later.
- **No plan for rivals.** They would need rules of their own for choosing well, and the industry would change. The owner wants the share of disasters and of films over $1 billion to stay as it is.
- **No third genre.** Two describe a film; three describe nothing, and the page would need another field.
- **No bonus for unusual mixes.** Whether a mix works is decided by what people like, not by a secret table.
- **No hidden value on the casting page.** A list sorted by craft would give away what auditions are for.

## What stays the same

- Films begun before this version keep their size and cost. Films in development can be planned from then on.
- Orders without the new choices (`budget_tier`, no second genre) still work. Tests and older tools use them.
- Fees, contracts, effects, shares, release and results follow the same rules as before.
