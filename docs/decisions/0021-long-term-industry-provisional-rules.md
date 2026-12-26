# ADR 0021 — T6.7 the industry over many years: people age and leave, studios close and open, countries change (provisional)

- **Status:** Accepted as **provisional** (T6.7). Every percentage, age, limit and date below is a placeholder for balancing and playtesting. What this ADR fixes is the mechanism: nothing happens at random without a record, whoever leaves has a successor, no value can run away or stand still for ever, and the player's studio is never closed.
- **Date:** 2026-12-24
- **Rule version:** `t6-longterm-1` (id 28), in `engine/src/application/career/long_term.h`. Migration `016_long_term_industry.sql`.
- **Names:** all people, studios and films are fictional. Countries are real (ADR 0017). Their population growth is a rounded estimate, and how their cinema-going develops is invented.

## Context

The roadmap asks for "evolving markets, talent entry/ageing/retirement as approved, company progression; prevent runaway or stagnant economy". Until now a career could be played for decades, but the world did not age with it. Four worlds with 25 rival studios, played for ten years with the old rules, showed what goes wrong:

| | At the start | After about ten years, old rules |
|---|---|---|
| Stars (popularity of 80 or more) | 5 to 8 | 26 to 33, still rising |
| Popularity of the 20 best known | 78 | 97 |
| Average age of actors | 38 | 47 |
| Average age of directors | 53 | 62 |
| New people, new studios, closed studios | – | none |

## Decision

### People

Once a year, on 1 January:

- **They learn.** Craft moves towards a person's hidden potential: 3% of what is missing, and 5% more for each film of the year (two at most). Actors gain presence on screen with every film until they are 50.
- **They pass their best.** After 60 (actors), 66 (directors) or 68 (writers) craft falls by 12 points of 10,000 for every year past that age, at most 150 a year.
- **Fame fades.** A share of the *square* of the rating is lost, so who has most loses most: 3% with a film in the last year, 9% without one, 20% after a longer absence. Nobody falls below 5 of 100.
- **They stop.** From the best age on, the chance is 3% plus 1.2% for every further year. Who has had no film for four years leaves with 7%, after eight years with 16%, unless they are famous. At 88 everybody stops.
- **Stars say goodbye.** Who has 60 of 100 or more at home announces it a year ahead. Who has stopped takes no new work, but finishes everything signed. Only then are they retired. That is final.
- **Some change sides.** An actor or writer of 32 or older with at least six films starts to direct with a chance of 1% a year.

Once a month newcomers arrive. A quarter of the missing places in each country and profession is filled. How many places there are follows the size of the country's cinema market, with the square root: a market that doubles has room for 41% more people. Newcomers come from acting school, the stage, short films, television, music, modelling, film school, commercials, novels or journalism. Where they come from decides how much they can already do and who knows them.

### Studios

- **Plans follow money and success.** Each New Year a rival studio plans one more film at a time (six at most) if it can pay for six of its usual size, has used its plan, and at most half of last year's films flopped. It plans one fewer if it can hardly pay for two, or if all of last year's films (two or more) flopped. (Since ADR 0027 a studio that could pay for twelve of its usual films plans more unless all of last year's failed.) A studio that did nothing for a year although it could takes more risk.
- **Closing.** A rival studio with nothing in the works that cannot pay for even the smallest film for 365 days closes. Its films keep its name, its contracts are finished first, and it can never come back. (ADR 0027 adds two more reasons: debts open for half a year, and owners who give up after a row of failures. It also gives three in ten new studios six times the usual money.)
- **Founding.** For every studio a country lacks, one opens with a chance of 15% a month. In 40% of these cases somebody known, 35 or older, founds it. Its money is that of a small studio in a new world, and it plays by the same rules as every other studio.
- **Names fade.** Each New Year every studio loses reputation in the same way as people lose fame: 3% of the square, or 9% after a calendar year without a film in cinemas. Nothing is lost below 10 of 100. **This also holds for the player.**
- **The player's studio never closes.** Whether a career can end is still an owner decision (ADR 0009).

### Countries

- **Population** follows a yearly rate for each country, which slows down a little every year.
- **Cinema-going** follows a course for three to seven years: growing (1 to 3.5% a year), steady (±0.4%) or shrinking (0.8 to 2.8%). Then a new course is taken. The further a country is from its start, the more likely it comes back. Visits per person stay between 60% and 160% of the start.
- **Inflation and demand** still move at random every month, but are now drawn back to the country's own level. Before, nothing held them. (Since T7.1 a country's own level of inflation nears 3%, half of the way in ten years; see ADR 0026.)
- **Cinemas** build or close screens on the first Friday of a year, 6% of a chain at most, towards what the audience can fill. Premium screens stay. (Since ADR 0023 the target is the real number of screens, times how many visits there are compared with the start.)
- The player sees the course a country is on, but not how long it lasts.

### The books

On 1 January the past year is closed: for each country its people, visits, prices, screens, films, tickets, box office and most seen film; for each studio its films, tickets, box office, reputation, best film and place. Closed books cannot be changed. The player gets a letter with the studio's place, the best of the year, who left and who came, and what changed in every country.

News reports retirements, farewells, newcomers with a name, studios that open or close, and countries where cinema-going turned. The player gets a letter when somebody they worked with stops. A rival's money and plans never appear.

### Money in the ledger

A question about a balance used to add up every entry the account ever had, so each year took longer than the last. Every account now has a running total, written by the same database trigger that posts an entry. The journal stays the truth: the total always equals the sum of the posted lines, and importing a save checks that.

## Consequences

- Schema 16. Older saves upgrade when they are opened: from that day people age, retire and arrive. The size of the industry is counted on that day and becomes its normal size. Nothing is made up for the past.
- The career goldens change, because every world now has these events.
- Two of the player's habits cost something new: a year without a film in cinemas costs reputation, and a star may announce the last year of a career.

## What ten years look like

MVP worlds without a player's film, from 2026 to the end of 2035: three under the old rules (seeds 2026, 7, 91) and four under these (the same and 512).

| | Start | 2035, old rules | 2035, new rules |
|---|---|---|---|
| Average age of actors | 37–39 | 46–47 | 37–39 |
| Average age of directors | 52–57 | 61–64 | 50–53 |
| Actors with a popularity of 80 or more | 1–10 | 26–33 | 9–14 |
| Average popularity of the 20 best known | 76–81 | 95–97 | 81–86 |
| Newcomers and retirements in ten years | – | none | 89–102 and 84–100 |
| Studios with a reputation of 95 or more | – | 2–5 | 1–2 |
| Studios opened and closed | – | none | 1–3 and 0–1 |
| Films released in the year | 53–66 (2027) | 44–59 | 54–72 |
| Box office in the year, billion dollars | 5.6–9.9 (2027) | 11.7–13.9 | 13.6–18.0 |
| Share of the largest studio | 23–40% (2027) | 25–43% | 23–40% |

- Of all films, 57 to 60% lost money, against 61 to 63% before.
- **Growth has a ceiling.** Rich studios make more films with the largest budgets, so 1.7 to 2.2 times as many tickets were sold in 2035 as in 2027 (1.5 to 2.0 times under the old rules). Two worlds were played on to the end of 2045. From about 2039 sales stayed between 2.0 and 2.5 billion tickets a year, 83 to 93% of all the visits those populations would make.
- **Fame still creeps up in a long career.** In the same two worlds 19 and 23 actors had a popularity of 80 or more in 2044, against 12 and 9 in 2035. Fewer than after ten years of the old rules, but more than at the start. The reputation of the middle studio fell to 10 and 17, while the best stayed near 100. Both belong to the balancing in T7.
- Inflation averaged 3 to 4% over all countries. Demand stayed level, where it used to sink slowly.
- **One studio can still dominate.** In one world the same studio led eight of ten years and took up to 60% of the box office in one of them. In the others the lead changed between three or four studios.
- A ten-year save takes 136 to 176 MB. An archive policy belongs to T7.

## Open items (owner decisions)

1. Approval of every number above.
2. Whether the player's career can end when the money runs out, and how (ADR 0009). It cannot now.
3. Whether people should die, take breaks or come back. They only retire, and that is final.
4. Whether studios should have running costs, loans, investors or dividends. Without them a rich studio stays rich, and few studios close.
5. Whether the player should be able to take over a studio or its films when it closes. The films stay with the closed studio now.
6. Reputation of distributors and cinema chains does not fade, and none of them opens or closes.
7. Films that only streamed do not count as a year in cinemas for a studio, and not as being seen for a person.
