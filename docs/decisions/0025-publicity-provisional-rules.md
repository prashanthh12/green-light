# ADR 0025 — Posters, teasers, songs and trailers

- **Status:** Accepted for development. On 2026-12-25 the owner approved the plan (first look poster, teaser, songs, two trailers, each on a day the studio chooses) and asked for it to be built. All numbers are **provisional**.
- **Date:** 2026-12-25
- **Rule version:** `t6-publicity-1` (id 32), in `engine/src/application/career/publicity.h`. Migration `019_publicity.sql`: the schema is now 19.
- **Not decided here:** posters and trailers made for other countries; whether a hit makes its music director more famous.

## Context

Until now a studio could do one thing before a campaign: release one trailer, at once, when the film was finished. The owner asked for the steps real films go through, with dates the player chooses.

## Decision

### Five things to show

| | Can come out | Price: share of the budget, least in tickets | What it does |
|---|---|---:|---|
| **First look poster** | once the film is announced | 0.1%, 200 | A few more people know the film. Famous names help. |
| **Teaser** | after 30% of the shooting days | 0.5%, 600 | Makes people curious. The DOP's pictures and known faces count. It shows too little to do harm. |
| **Songs** | the first 45 days after the music director signs, then one every 30 days; all of them once the film is finished | 0.4% each, 500 | See below. |
| **Trailer** | 14 days after the last day of shooting, and not before the visual effects are done | 2%, 2,000 (as before) | Many people hear of the film. They see what it is like: a good film gains, a weak one loses. |
| **Final trailer** | 56 to 3 days before a planned opening, two weeks after the first trailer | 1%, 1,500 | Fewer people than the first one, but close to the opening. |

- **Nothing before the announcement**, and nothing after the opening.
- **Step by step.** When the teaser is out, the poster has lost its point; when the trailer is out, so has the teaser. A plan for an earlier step is then called off. Songs come whenever they are ready.
- A film without a music director has no songs of its own.

### The day

- The studio shows something **at once** or chooses a day, up to 400 days ahead. It can move the day or call it off, free of charge.
- The price is paid on the day. Without the money nothing comes out, and a letter says so.
- When the shoot or the effects are late, a planned teaser or trailer **waits until it is ready**. A letter names the new day.
- The page suggests a day. The studio's own people aim for this long before the opening: teaser 130 days, songs 100 to 12, trailer 75, final trailer 24. They look for a quiet day in that week.

### Attention

Teasers and trailers that come out in the same country around the same day share the attention: a rival's counts whole on the same day and half on the day before or after. A teaser counts half as much as a trailer. A well-known film loses less than an unknown one, and nobody gets less than half. The days that rival studios have chosen are public.

### Forgetting

After **56 days** without a teaser, a song, a trailer, a showcase or a campaign, people begin to forget a film: 3% of those who knew it, every week, and they look forward to it a little less. Something new stops that. A poster is not enough to be talked about, so nobody forgets it either.

### Songs

- **How many:** five where film music counts most (India), four or three where it counts a lot, two elsewhere, and one more for a musical.
- **How good:** the skill of the music director for 55%, luck for the rest. A reaction of 75 of 100 or more is a **hit**: twice as many people come to know the film.
- **How much it does** depends on how much music counts in the country (ADR 0024) and on the genre. The first song is heard most.
- **Rights:** good songs raise what the music rights are worth, by at most 50%; bad ones lower it by at most 10%. A soundtrack that comes out before the film brings new people only for the songs nobody has heard yet.
- The player can name each song. Other names come from a list of plain words; no real song is meant.

### Rivals

Rival studios use the same actions, days and prices. A large film is announced earlier and shows more: from a mid budget up a poster and a final trailer, from a high budget up always a teaser (half of the mid ones too), songs where music counts. Each decides up to a month ahead and avoids crowded days. A film that is kept for a showcase stays secret until then.

**Festivals.** A festival only takes films that nobody has seen. Before a rival studio plans the opening of a finished film, it looks at the festivals that open within 91 days. The more it cares about quality, the more often it enters the film there. Such a film opens in cinemas after closing night.

### News

The papers write about posters, teasers and trailers. They write about a song when it is a hit, when it is the player's, or when people at home like it.

### Older careers

A save from before keeps all its numbers. A film in the making can use everything that is still possible at its stage. A trailer that came out before stays the first trailer.

## Consequences

- Before the opening about 8% more people know a film than under the old rules (average of four worlds of four years), because the first trailer comes earlier and other things are shown.
- The audience of a film in those worlds: 14.9, 21.0, 16.3 and 16.2 million people before, 13.9, 21.2, 15.9 and 17.1 million now. The average went from 17.1 to 17.0 million. The box office stays as it was.
- Studios open a finished film sooner: after about 72 days instead of 96, because the first trailer no longer waits for the finished film.
- Without the festival rule above it would be 61 days, and only 7 of 48 festivals would find the three films they need. With it 36 of 48 are held; it was 33 of 48 before.
- One song in about thirteen is a hit.
- Every new world plays differently than before, so the reference values changed.

## Open items for the owner

1. The prices of the five things, and how many people each of them reaches.
2. The number of songs, and how rare a hit is.
3. How fast people forget, how much attention is shared, and how long rivals keep a film for a festival.
4. Publicity made for other countries. Now it is shown in the studio's home country only; elsewhere campaigns do that work.
5. Whether a hit makes its music director more famous.
