# ADR 0038 — Films are dubbed before they open (provisional)

- **Status:** Accepted for development. Every number is **provisional** and waits for the owner's approval.
- **Date:** 2026-12-28
- **Where:** `engine/src/application/career/dubbing.{h,cpp}`, `release_operations.{h,cpp}`, `rereleases.cpp`, `studio_operations.cpp`, migration `029_dubbed_releases.sql`, `game/scripts/career/dubs_section.gd`, `dubs_dialog.gd`, `productions_page.gd`, `box_office_page.gd`.
- **Asked for by the owner:** "at now we only dub after completion of movie, so i want dubbed version to their language it gives more tickets solds".
- **Replaces:** the price, the time and the effect of a dub in ADR 0015 (rule 24).

## Context

A film could be dubbed only years after its first release, for a return to cinemas (ADR 0015). In its first and most important run every country with another language read subtitles. Only the largest films were an exception: distributors dub those themselves (ADR 0019). A player who wanted to sell a film abroad could do nothing about the language.

## Decision

### 1. When

1. A film can be dubbed from the day its editing begins until its run in cinemas is over. Voices need a picture to speak to, so nothing can be ordered during the shoot.
2. A dub takes 21 days. If the film is still being edited then, its dubs are finished together with it.
3. After the run, dubs belong to the Back Catalogue as before, with the same price and the same time.

### 2. What it does

In a country with another language only a part of the people who care for a foreign film come to see it:

| The country | Subtitles | Dubbed |
|---|---|---|
| Used to dubs: Germany, France, Italy, Spain, Russia, Brazil, Mexico | 45% | 75% |
| Used to both: India, Japan, China, Turkey | 45% | 65% |
| Used to subtitles: the United States, the United Kingdom, Canada, Australia, Nigeria, South Korea, Indonesia, Egypt | 45% | 55% |

1. How much a country likes films from elsewhere (ADR 0019) counts as before, on top of this.
2. A dub that is ready on the opening day counts from the first booking on. A later one counts from the day it is ready.
3. A better forecast can also win a distributor who would not take the film with subtitles.
4. **Events stay as they were.** Where a film is as large as films get, the distributors dub it themselves and 75% can follow it. For such countries nothing can be ordered. A dub a studio orders never does more than that.

The first group follows published surveys (see Sources). There are no reliable figures for cinemas in Japan, China, Turkey, South Korea, Indonesia and Egypt. Where these countries stand is our choice.

### 3. What it costs

1. Two hours of film cost what 1,000 tickets of the largest country that speaks the language cost, times 15 in careers with realistic amounts. That is about $160,000 for German and $54,000 for Portuguese in 2026. Longer films cost more in proportion.
2. The studio pays at once. If the film is cancelled, the dub is cancelled with it and the money is spent.
3. Distributors do not share the cost, and nobody asks for a share of the film because of it.

### 4. What the player sees

1. For every language: the countries, how many more people can follow the film, how many more tickets that should be, what it costs and what it should bring. The list begins with what pays best.
2. The estimate uses only what the public knows. It does not know how good the film is. A film people love sells more than the estimate, one they dislike less.
3. "Pays off" means that a dub should bring at least 1.2 times its price.

### 5. Rivals

A rival orders dubs when it plans a release, for the countries where the film opens. It uses the same estimate and the same command as the player. It orders a dub that pays off and costs no more than a twentieth of its free cash.

## Why not

- **No free dubs by the distributor for every film.** Then there would be nothing to decide, and all films would sell more everywhere.
- **No dub as good as a film of the country itself.** Even a perfect dub is a film from elsewhere.
- **No larger effect.** With 80% and 68% in the first two rows, small films lost more of their audience to dubbed films from abroad (report T7.13, section 5).
- **No choice of voice actors.** It would add a second casting for every language without changing much for the audience.
- **No quality of the dub in the ticket sales.** Each dub has a rating that is shown, as for other editions. It changes nothing yet.

## What stays the same

- Settlement terms, taxes, screens, and how long films run.
- How releases from before were shown is not known. They keep their audience, and their countries say nothing about it.
- The share of disasters and of films over $1 billion is the owner's decision. It was measured before and after (report T7.13).

## Sources

- [3Play Media: subtitling and dubbing](https://www.3playmedia.com/blog/subtitling-vs-dubbing/), with a survey by [Morning Consult](https://pro.morningconsult.com/trend-setters/subtitles-dubbing-streaming)
- [Preply: which countries prefer subtitles or dubs](https://preply.com/en/blog/subbing-vs-dubbing-by-country)
- [Statista: preferences by country](https://statista.com/statistics/1289864/subtitles-dubbing-audience-preference-by-country)

The surveys ask about watching at home, not about cinemas. The percentages in section 2 are not from them.
