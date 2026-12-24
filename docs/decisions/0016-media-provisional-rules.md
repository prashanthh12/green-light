# ADR 0016 — T6.6 news, rumours, talk and showcases: every story has a record, a rumour changes no fact (provisional)

- **Status:** Accepted as **provisional** (T6.6). Every percentage, price, limit and date below is a placeholder for balancing and playtesting. What this ADR fixes is the mechanism: every news item names the record it comes from and says how certain it is; a rumour changes no fact and is settled only by what is public by then; and a showcase is decided once and stored.
- **Date:** 2026-12-24
- **Rule version:** `t6-media-1` (id 25), in `engine/src/application/career/media.h`. Migration `013_media.sql`.
- **Names:** all outlets, studios, people and films are fictional. No trademark check has been done.
- **Amounts in new careers since ADR 0019 (2026-12-24):** showcases cost 15 times the tickets named here.
- **Ratings in new careers since ADR 0020 (2026-12-24):** critics read the wider quality score. The best films get 90 or more.

## Context

GDD §9 asks for announcements, showcases with several films, and leaks and rumours that come before a confirmation. It wants awareness, anticipation and what people think kept apart. §17 asks for news made from actual events, with facts, speculation and private knowledge kept apart, and for records and reactions. TDD §16 asks for news made from domain events, without repeats, with a reliability for each item, and says that rumours never change factual records. The roadmap gate for T6.6 is "tied to actual events; distinguish rumours from facts".

## Decision

### The news desk

- Once a day, after everything else that day, the news desk reads what the other modules recorded and writes it up. It never changes what it writes about. Only reviews, talk and rumours, described below, move how many people know a film and how much they look forward to it.
- Every item names the table and row it comes from. The same story about the same row can exist only once.
- Every item has one of three certainties, and the player always sees which:

| Certainty | Meaning | Examples |
|---|---|---|
| Announced | Those it is about said so themselves. | A new film, a cast, a trailer, an opening day, a licence, a showcase |
| Reported | Counted, measured or judged by others. | Openings, results, reviews, awards, records, milestones, the talk of the week |
| Rumour | People say so. Nobody has confirmed it. | A secret project, a name, a sequel, a deal |

- News about rivals contains only what is public: announced projects, released figures, signed licences without their price. An unannounced project never appears by name.
- The player gets a letter for news about their own studio that matters: reviews, a rumour, a milestone, the end of a showcase. The rest waits on the News page.

### Critics

- There are three outlets that everybody reads and one for each market. Each has its own interest (story, direction, acting or craft) and its own strictness, set once for each world.
- Their reviews appear two days before the first opening. Critics judge the finished film: 55% overall and 45% what the outlet cares about most, plus or minus 9 points.
- The average moves the hopes for the film by at most 5 points, and makes it a little better known. Reviews never change.
- Strictness is not shown to the player.

### Rumours

- Each week there is one chance for every 12 studios, and 60% of them become a rumour. In the two larger test worlds that is about 40 a year.
- About 65% come from somebody who knows, the rest are guesses. **The game never tells which.** A new project stays quiet for at least 14 days.
- A rumour can be about a secret project (only its genre), who works with a studio, a sequel, or a streaming deal.
- It is checked against **public** facts only. It ends as true, wrong, or forgotten after 120 to 365 days. It never says anything new about a secret.
- The studio it is about can deny it once, whether it is true or not:

| | It turns out to be true | It is wrong or forgotten |
|---|---|---|
| Nobody denied it | Awareness +2 | Anticipation −1.5 |
| The studio denied it | Anticipation −3, because people feel misled | Nothing |

- NPC studios deny 12% of recent rumours each week, true or not.

### What people say

- Every Monday the past week is counted for each film the public knows: how many people talk about it and in what mood. This is stored apart from awareness and anticipation.
- A film with news in the last 56 days gains about 0.1 points of awareness a week. After 182 days of silence it loses 0.4 points of anticipation a week, down to 12.
- In the test worlds this and the reviews raise tickets per film by about 7%.

### Showcases

A studio presents one to eight films on one day, 21 to 180 days ahead.

| Stage | Price (tickets of the home market) | At least | One film alone gains at home | Seen abroad |
|---|---|---|---|---|
| Online stream | 2,500 | 1 film | 4 points of awareness | 3 markets, 15% of the effect |
| Theatre | 12,000 | 2 films | 9 | 5 markets, 30% |
| Arena | 40,000 | 3 films | 16 | every market, 50% |

- A film can be revealed, shown in first pictures or in its trailer. A planned film of a series can be promised.
- Announcements and trailers follow the same rules as on any other day. An item that is no longer possible on the day is dropped, and the reason is kept. NPC studios keep a film back until their showcase.
- **More films share the attention.** The last one gets 25% more, the first 10% more.
- A reveal gets 9 points more applause if nobody expected it. A rumour about it before the show takes that away.
- A second showcase within a year draws fewer people: 40% right away, all of them after 365 days.
- What happened is decided and stored when the showcase is held. Watching it, skipping it and watching it again only read the result.
- The stage is paid for when it is booked, from the marketing account. A cancelled showcase is not refunded.
- NPC studios hold showcases through the same command.

### Records and milestones

- Records are kept for each market: the best first day, opening weekend, first run, and the busiest day in cinemas. They count **tickets**, not money, so inflation does not beat them. Whoever is first keeps the record until somebody sells more.
- A beaten record stays in the list. Records of the first year are written down without a story, because nearly every film sets one.
- Milestones are round numbers: films released, tickets sold by a studio or a film, films of a person, and a studio's first award.

## Consequences

- Schema 13. Saves from schema 12 upgrade when they are opened. News begins on that day; nothing is made up for the past, apart from the most successful film of each market.
- The career goldens change, because worlds now contain a daily news event, reviews, talk and showcases.
- A year of an MVP world needs about 5% more processor time than in T6.5.

## Open items (owner decisions)

1. Approval of every number above.
2. Critics read hidden quality, like juries (approved for T6.4) and audiences. Is that wanted? Their average is the first public hint of how good a film is.
3. Records count tickets and the first one keeps a tie. Should there also be records in money?
4. Whether the price of a showcase should count in the verdict on the films it showed. It does not now.
5. Whether a cancelled showcase should give part of the money back. It does not now.
6. Whether the 7% more tickets should stay or be taken out elsewhere.
7. Fan polls, interviews and further PR choices (GDD §17, proposed there) are not built. Denying a rumour is the only answer to the press.
