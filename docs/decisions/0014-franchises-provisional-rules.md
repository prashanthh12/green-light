# ADR 0014 — T6.3 franchises: planned films, characters, tired audiences and crossovers (provisional)

- **Status:** Accepted as **provisional** (T6.3). Every percentage, fee, limit and date below is a placeholder for balancing and playtesting. What this ADR fixes is the mechanism: a plan is not a project and costs nothing; a character is not the actor who plays it; a franchise changes what audiences expect, never how good a film is; and another studio's characters need that studio's permission.
- **Date:** 2026-12-23
- **Rule version:** `t6-franchise-1` (id 23), in `engine/src/application/career/franchises.h`. Migration `011_franchises.sql`.
- **Names:** all franchises, characters and films are fictional. No trademark check has been done.
- **Amounts in new careers since ADR 0019 (2026-12-24):** the base price of a crossover and its maximum are 15 times as large. Rival studios pay a returning lead up to 37.5% of the budget; what that means for sequels is measured there.

## Context

GDD §15 asks for universes with a title, theme, characters, continuity and phases; for sequels, prequels, spin-offs, crossovers and reboots; for characters kept apart from actors; and for franchise reputation and audience fatigue. It also says that planned films are not automatically funded, and that other studios build franchises and can agree on crossovers.

## Decision

### A franchise and its films

- A franchise belongs to one studio. It can begin empty or with one of the studio's finished films. The star of that film then plays its hero. A remake from before T7.2 cannot begin a franchise, because its story belongs to another studio.
- It holds up to 8 phases, 40 characters and 12 planned films.
- **A plan costs nothing.** It reserves no money, books nobody and can be dropped. Starting a planned film creates an ordinary project, which needs a script, a cast, a budget and a greenlight like any other.
- Films are listed in the order of the story or in the order of release. A prequel comes before the film it leads up to. A reboot starts a new continuity from the first film.
- A plan can be announced. The film is then awaited a little more, but dropping it afterwards costs 3 points of standing.

### What the audience brings along

A franchise has a **standing** from 0 to 100: what audiences thought of its films, with recent ones counting more. None of this touches a film's quality.

| Relation | Carries over from earlier films | Tires the audience | Weight of its verdict in the standing |
|---|---|---|---|
| Sequel | 100% | 100% | 50% |
| Prequel | 85% | 100% | 50% |
| Spin-off | 60% | 70% | 25% |
| Crossover | 110% | 60% | 30% |
| Reboot | 50% | 100% | 70%, after half of the past is forgotten |

- **Known sooner:** 60% of the people who know the best-known earlier film hear of the new one when it is announced.
- **Hopes:** 30% of the distance between the standing and 50 is added to anticipation, or taken away from it.
- **Fatigue:** a film loses anticipation in each market where another film of the franchise opened less than two years before. The loss is about 16 points for one that opened the same day, fades to nothing over the two years, and is at most 30 points for all films together. A loved franchise tires people less.
- **Cast:** the same lead in the same part adds 2 points. A new actor costs 5 points for a lead and 1.5 for a supporting part.
- **Merchandise** of a well-liked series sells up to 30% better from its second film on. This answers open item 4 of ADR 0013.

### Characters and credits

- A part can be linked to a character of the franchise. When the film is finished, who played whom is stored for good. Later films, recasts and reboots never change it.
- The cast list of a new film shows who played the character last.

### The scene after the credits

Between its greenlight and its final cut, a film can get a scene that points at one planned film of its own franchise. The scene costs 1% of the budget, and an appearance by a known character costs another 20% of what the actor would ask for a lead. If audiences liked the film, the planned one starts with up to 6 more points of anticipation. If they did not, the scene does nothing.

### Crossovers

- A crossover between two franchises of the same studio needs no permission.
- With another studio's franchise it needs a permission: **one film, a fixed fee, 36 months to greenlight it.** The owner keeps its franchise and its characters.
- The owner values the permission from public figures: 1.5% of everyone who saw the series, more for a well-liked one, and never more than the price of 60,000 tickets.
- A studio with little reputation pays more: 130% of the fair fee with none at all, the fair fee from 30 points up. No studio is refused for its reputation alone.
- Each side makes at most two offers and the last is final. An answer takes 3 to 9 days, an offer stands for 21 days, and after failed talks the asker waits 90 days.
- The whole fee is paid on signing. A signed permission cannot be changed, in the engine or by SQL. If the film is not greenlit in time, the permission ends and the fee stays with the owner.

### NPC studios

NPC studios use the same commands and checks. When a studio looks for its next film, it continues one of its series with a chance of 40%, or turns a hit into a series with a chance of 15%. It lets audiences rest for 300 days first, and restarts a series that has been silent for eight years. NPC studios also ask each other, and the player, for crossovers.

### Series from before the career

Each new world has series that began before the player arrived: about one for every 70 historical films, made of well-liked films of one studio and genre. Their later films are named after the first. **An older save keeps every title** and only gains the links between films.

### Ledger

`4850` crossover income. The studio that pays books the fee as a cost of the film.

### What the player sees

- **Franchises page:** Your Franchises, Industry, Crossovers.
- The dialogs say what a choice will do before it is made: the likely price of a crossover, the standing lost by dropping an announced film, and the anticipation lost on the chosen opening date.
- Standing, released films, characters and who played them are public. Plans that were not announced, and what a crossover cost, are known only to the studios involved.

## Consequences

- The fingerprint goldens change: `a75574b622645478` (created) and `5dcbd0c2a3aab15e` (one year). They are identical on Windows and the Pixel 7.
- In two worlds played for 42 months, 20 of 176 and 10 of 161 new films belonged to a series. One world saw three crossovers between NPC studios, the other none.
- Rival studios do not release fewer films: in 52 worlds the busiest market had 1.5 qualifying films on average in its first award season, before and after this change.

## Open items (owner approval needed)

1. All numbers above.
2. **The price of a crossover for a small studio.** In the test career the permission cost N$990,000 for a film with a budget of N$274,000. The fee follows the size of the other franchise, not the size of the film. That may be right for a famous one, or a small studio may need another way, such as a share of the income.
3. Distributors do not count tired audiences in their forecast. The release dialog says so. Should they?
4. Selling or licensing a whole franchise to another studio. The GDD mentions rights ownership but no sale, so it is not built.
5. Speculation in the media about cameos and scenes after the credits belongs to T6.6.
