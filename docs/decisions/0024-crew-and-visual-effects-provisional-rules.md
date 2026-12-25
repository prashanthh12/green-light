# ADR 0024 — People behind the camera, and companies for visual effects

- **Status:** Accepted for development. On 2026-12-25 the owner asked for a DOP, a music director and an editor who can be hired like actors, and for VFX companies that are hired by contract. All numbers are **provisional**.
- **Date:** 2026-12-25
- **Rule version:** `t6-crew-1` (id 31), in `engine/src/application/career/crew.h`. Migration `018_crew_and_vfx.sql`: the schema is now 18.
- **Not decided here:** owning a VFX company. The concept names it as an option for later.

## Context

Until now a film had a director, a writer and actors. One hidden "technical" value stood for pictures, sound, editing and effects, and only the budget changed it.

## Decision

### The three jobs

A film can hire a **DOP** (director of photography), a **music director** and an **editor**. The code and the save call the music director `composer`, because "music director" is the Indian word for the job.

They are people like the cast. They have fame, a fee, a list of films, an age and a home; they answer offers, learn, retire, and newcomers follow them. How good somebody is stays hidden.

| | DOP | Music director | Editor |
|---|---|---|---|
| Fee, in ticket prices: least and most | 6,000 to 250,000 | 8,000 to 500,000 | 4,000 to 150,000 |
| Can be hired until | shooting starts | shooting ends | shooting ends |
| Films at a time | 1 | 4 | 1 |
| How many there are, for every 100 directors | 100 | 75 | 80 |

- **Nobody has to be hired.** Without one, the studio's own people do the work. That counts as a skill of 35 of 100.
- **No auditions.** These jobs are chosen by past work.

### What they do for a film

The quality of a film is now made of these parts:

| Part | Share | For a musical |
|---|---:|---:|
| Screenplay | 28% | 25% |
| Direction | 25% | 23% |
| Acting | 23% | 21% |
| Technical (what the budget pays for) | 8% | 7% |
| Pictures (DOP) | 6% | 6% |
| Music | 6% | 14% |
| Editing | 4% | 4% |

Visual effects take 3% to 14% on top, and screenplay, direction and acting give up as much.

**A famous music director makes people wait for a film**, like a star does. How much depends on the country: India 25%, Nigeria, Egypt, Indonesia and Turkey 15%, South Korea, Japan, Brazil and Mexico 10%, all others 6%. The name also raises what the soundtrack earns.

### Visual effects

A studio chooses how much of the film is effects:

| | Usual price, of the budget | Days of work | Teams |
|---|---:|---:|---:|
| Some | 3% | 45 | 1 |
| A lot | 10% | 80 | 2 |
| Huge | 22% | 125 | 4 |

Audiences expect effects by genre and budget: a lot in science fiction, fantasy and animation, huge ones from a tentpole budget up, some in a small action film, none in a small drama. A film with fewer than expected is judged worse. One without a company gets what its own people can do, about 25 to 45 of 100.

**The way to a contract**

1. The studio asks for prices, before shooting ends.
2. Up to four companies with enough free teams answer in 3 to 6 days. An offer stands for 30 days.
3. The studio can ask each company for one lower price. A little-known company goes down to about 82% of its price, a famous one to about 92%, and a busy one gives way less. An offer below 65% ends the talk.
4. The contract is paid 30% on signing, 40% when shooting starts and the rest on delivery. All of it is set aside at once.
5. The work starts with the first day of shooting. **The film cannot be finished before its effects are.**
6. A company can be late: the chance is 15% to 40%, by its hidden reliability, and 10% more when all its teams work. It is then 14 to 49 days late, longer for bigger work. The studio gets back 1% of the price a day, at most 15%.

**The companies**

- There is one for every three studios of a world, at least four. Each has 3 to 8 teams, a reputation, a skill and a reliability. Skill and reliability are hidden; past films, late films and reputation are public.
- A better reputation costs more: from 70% to 130% of the usual price.
- A company that had work for 60% of its teams grows by a team in the new year; one with less than 20% shrinks. One that is down to two teams and has had no work for three years closes, and a new one opens.
- Their names are invented.

### Awards

Four new categories: Best Cinematography, Best Music, Best Editing and Best Visual Effects. The last one goes to the film; its effects company gains reputation too. A category without anybody to name is left out, so an award night has five to nine winners.

### Rivals

Rival studios hire the same people and companies through the same actions, at the same prices. They pay at most 4% of the budget for one person behind the camera, and at most 12%, 20% or 32% for effects.

### Older careers

A save from before gets the people, the companies and their starting money when it is opened. A film that had its greenlight keeps the old rules until it is finished. Older films do not get credits they never had.

## Consequences

- Average quality of films rises by about 1 point of 100 (49.7 against 48.8, and 56.3 against 55.4, in two worlds of four years).
- 93% to 100% of the films of rival studios have all three people. About 85% of those that need effects buy them, and about 30% of those deliveries are late.
- Real shares of the budget: about 5%, 14% and 25%.
- Every new world is a different one than before, so the reference values changed.

## Open items for the owner

1. Pay for the three jobs, and how much each of them does for a film.
2. How much a music director's fame counts in each country.
3. Prices, days and lateness of effects, and how many companies there are.
4. Whether a studio may own an effects company later.
