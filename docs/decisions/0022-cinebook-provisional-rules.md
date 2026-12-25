# ADR 0022 — T6.8 CineBook: extra shows, advance sales, clashes and what a ticket service may show (provisional)

- **Status:** Accepted as **provisional** (T6.8). Every percentage and limit below is a placeholder for balancing and playtesting. What this ADR fixes is the mechanism: extra shows take nothing from another film, every chain decides for itself from public bookings, no figure shows an hour that has not passed, and forecasts never read hidden quality.
- **Date:** 2026-12-25
- **Rule version:** `t6-cinebook-1` (id 29), in `engine/src/application/career/cinebook_rules.h`. Migration `017_cinebook.sql`.
- **Names:** CineBook is a working name for a fictional ticket service. The name must be checked before a release, like all others.

## Context

Since T4 the simulation books tickets day by day and hour by hour, but a player saw little of it: a chart and a few lines for the player's own films, on the Box Office page. The game concept (GDD 12) describes CineBook as a service of the game's world: rankings of all films, people who are interested, shows and seats, extra shows when halls fill up, and the films of one week compared.

Three ten-year worlds showed what extra shows could do. In 40 to 50% of all runs per country at least one day sold out in some format. Standard 2D shows mostly sold out on the first Saturday or Sunday, premium halls much more often. The demand left over was about 0.5% of all tickets. Extra shows can matter to one film without changing the economy.

## Decision

### Extra shows

- **When.** A hall plays its films between nine in the morning and midnight. A chain can add one show before that and one after it. Both lie outside the ordinary day, so no other film loses a screen and no two shows overlap.
- **Who asks.** The studio that made the film, for one country or for all, as soon as tickets are on sale. Asking is free, and **no price is negotiated**. The studio can ask again two days later.
- **Who answers.** Every cinema chain, for itself, the next morning. It looks at each day and format on sale and works out how full the day will be if bookings keep their usual pace.
  - From about 90% of the seats it adds one show in each hall, from about 125% two.
  - Chains differ by up to 8 points either way, always the same for one film.
  - The reputation of the film's distributor in that country counts for up to 5 points.
- **Limits.** Only halls that play the film anyway, and at most half of a chain's halls early or late on one day, for all films together.
- **Afterwards.** The new seats are on sale the same morning. A new weekly programme keeps the promise as far as the film keeps its halls. Tickets for these shows are settled like all others, with the chain that played them.
- **Rivals.** A rival studio asks in the same way when a day ahead is on course to sell out. The player is told once per film that seats are running out, and decides.

### What CineBook shows

- **Every film on sale or dated, whoever made it:** people interested, tickets in the last hour, in the last 24 hours and altogether, advance sale, how full the next day is, sold-out shows, and what the tickets are worth.
- **People interested** are counted until a film opens: one in a thousand of a year's visits to the cinema for a film that everybody knows and wants, and fewer in step with how known and wanted it is.
- **The hour of the day.** The simulation books a whole day at midnight. CineBook only shows the share that belongs to the hours that have passed, in every figure.
- **Between a studio and the cinemas.** Extra shows are public. Who asked, and what a chain answered, is shown for the player's own films only.
- **Never shown:** hidden quality, a rival's awareness figures, or the demand the simulation works with.

### Advance sales

Tickets sold before the opening day, less those given back. When a film passes a round number (10,000 up to 50 million, all countries together), the hour is recorded and the player gets a letter for their own film. The record list keeps the best advance sales, in all countries or in one.

### Clashes

For one country and one week from a Friday, every film that opens then, still draws at least 2% of the week's visits, or belongs to the player:

- how many tickets it can expect, as a range of 20% either way;
- how many fewer that is than if it played alone;
- how many more tickets the player's film would sell without it;
- its screens and premium screens, and its advance sale day by day.

The forecast uses the demand model of the box office with public inputs: how known and wanted a film is, its stars, its genre, its size, and its audience score once it has opened. A film whose tickets are not on sale yet is counted with the advertising its distributor will do.

### Shows and seats

The simulation counts tickets per day and format, not per show or seat. The show times and the seat map are drawn from those totals and always add up to them. The page says so.

## Differences from the concept

- **No filter by city.** The game has countries and cinema chains, but no cities. CineBook lists every chain in a country instead.
- **No change of the release date from here.** A planned release can be withdrawn and planned again until bookings open. Moving one country's date belongs to staggered releases, a later step.

## Consequences

- Schema 17. In older saves the tickets held and the advance sale of every run, finished ones too, are counted from the bookings the save already has. Milestones and extra shows begin on the day the save is opened.
- The one-year golden changes, because rival studios now ask for extra shows.
- One more daily step looks at sold-out days, and each show day keeps what the last booking added.

## Open

Approval of all numbers; whether cinemas should ask for something in return for extra shows; cities; the name.
