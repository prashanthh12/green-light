# ADR 0015 — T6.5 re-releases: separate runs, reasons to come again, new editions and proposals (provisional)

- **Status:** Accepted as **provisional** (T6.5). Every percentage, price, limit and date below is a placeholder for balancing and playtesting. What this ADR fixes is the mechanism: a return to cinemas is a run of its own; a finished run never changes; a lifetime total is always the sum of its runs; and every point of interest in an old film has a reason the player can read.
- **Date:** 2026-12-23
- **Rule version:** `t6-rereleases-1` (id 24), in `engine/src/application/career/rereleases.h`. Migration `012_rereleases.sql`.
- **Names:** all films, studios and distributors are fictional. No trademark check has been done.
- **Settlement:** a return is settled under the same policy as every other run. That was the test-only `test_fixed_45_5_50` of ADR 0008, and is the approved `fixed_45_5_50` with the same shares since 2026-12-28 (ADR 0040).
- **Amounts in new careers since ADR 0019 (2026-12-24):** prints, restorations and dubs cost 15 times the tickets named here. Distributors ask a fifth of the share they ask for a new film, and a return keeps the reach of the film's budget class.
- **Dubs since ADR 0038 (2026-12-28):** a film can be dubbed before it opens. A dub for a return has the same price, takes the same 21 days, and helps as much as the country is used to dubs (55 to 75% instead of 45%). The row "Dubbed version" below is history.
- **Limit in new careers since ADR 0020 (2026-12-24):** where a film has been shown, at most as many people come again as came the first time.

## Context

GDD §19 lets producers show old films again on anniversaries, before sequels, after awards, as restored, extended or premium versions and in marathons. It asks for a separate history for each run and for the original gross to stay unchanged. The roadmap gate for T6.5 is "separate runs and versions; original gross unchanged, lifetime totals reconciled".

## Decision

### A return is its own run

- A return uses the same tables, bookings, cinemas, taxes, settlements and contracts as a first run. It is marked `re_release`.
- A database trigger stops any change to a completed or withdrawn run. Lifetime totals are not stored: they are summed from the runs whenever somebody asks, so they cannot drift.
- A return gets **no verdict**. It does not move the studio's reputation, anyone's popularity or the standing of a franchise. It cannot enter awards, and it does not count as a new film of the studio or tire audiences of a series.
- A film can return to a market 180 days after its last run there has ended, on a Friday 14 to 365 days ahead, for at most 6 weeks. One return at a time.
- It can be withdrawn until bookings open.

### Why people come again

Interest is a share of the interest in a new film. It is the sum of the reasons below, between 1% and 85%. The same list is shown to the player, used for the forecast and kept with the run.

| Reason | Adds (percentage points) |
|---|---|
| Always a few | 3 |
| Never shown in this market | 25, less 1.5 for every year since the film opened, at least 9 |
| Memories | up to 0.4 for every year since it opened there, for 25 years |
| Anniversary within 60 days | up to 12; 18 for the 25th and the 50th |
| A new film of its series, from 84 days before to 56 days after | up to 15 |
| An award in the last year | up to 7, or 15 for the best film |
| Everybody talks about it | 6 to 20, gone after 120 days |
| Restored print / director's cut / premium master | 4 / 6 / 3 |
| Marathon | 5 |
| Left cinemas less than two years ago | a loss that shrinks to nothing |
| Shown again in the last five years | −9 for each return, fading |

- Memories, anniversaries and similar reasons count in full only for films that people liked.
- Interest falls by 35% every week, whatever people say about the film.
- While a platform streams the film or television has shown it lately, fewer people come. A licence that is already running does not forbid a return. A streaming premiere that was sold still does.

### Editions

| Edition | Price (tickets of the home market) | Time | Effect |
|---|---|---|---|
| Restored print | 6,000 for two hours of film | 60 days | For films older than 10 years. Picture and sound are rated about 86 instead of 65 or less. |
| Director's cut | 5,000, plus 20% of the director's present fee | 45 days | 5–15% longer. Audiences judge it afresh: between 5 points worse and 11 better. Standard screens only. |
| Dubbed version | 3,000 | 30 days | 80% of a market with that language can follow it, instead of 45% with subtitles. |

- The first version stays as it is. Each run records which version it showed.
- Premium masters can now be ordered for finished films. A film older than 20 years needs a restored print first. This answers open item 5 of ADR 0011.

### What a return costs, and who carries it

- New prints and posters cost 1,000 tickets, plus 40 for every 100 people the distributor expects: more cinemas need more prints. There is an upper limit for each market: 1,000 tickets plus 120 for every million tickets it sells in a year, and never more than 80,000. The money is set aside when the return is planned and paid when bookings open.
- **Added by ADR 0023 (2026-12-25):** the forecast expects other films to draw as many people as they did in that country in the last 182 days. Before, it reckoned with empty cinemas, and in a world ten years old nine of ten returns of rival studios lost money.
- The dialog compares this cost with what the expected audience would bring the producer, and says so when a loss is likely. A small return roughly breaks even. Only a large one, beyond the upper limit, earns real money.
- **Marathon:** two to four films of one series open together for two weeks. Each has a run, a contract and tickets of its own. Each pays 60% of the preparation, because they share posters.
- **Proposals:** a distributor may ask for a film when it sees a good reason. It **advances** the preparation. The advance is paid back out of the producer's receipts from that return only, as far as they reach. If the film earns less, the distributor bears the loss. The producer keeps the film and decides within 21 days.
- This advance concerns the cost of prints and posters. It does not buy any right to the film and does not change the split of the box office.

### Rivals and the world

- NPC studios bring films back, order restorations and hold marathons through the same commands, with the same refusals. They need an expected return of at least 1.2 times the cost.
- Each month a scene, a song or a line from an old and liked film may suddenly be shared everywhere. Any studio's film can be the one.
- A rival's costs, receipts, reasons, unfinished editions and proposals are never shown to the player. Its runs and tickets are public.

### Records

The film library, profiles and the new Back Catalogue page show every run, the lifetime total by market, and an all-time list for each market. Films from before the career count with their headline market, which is all that is recorded of them.

## Consequences

- Schema 12. Saves from schema 11 upgrade when they are opened, with every run, version and ledger entry unchanged.
- The career goldens change, because worlds now contain returns and one more monthly event.
- In two test worlds of 42 months, rivals brought back 21 and 22 films beside 151 and 133 new ones. No return sold more than its first run.

## Open items (owner decisions)

1. Approval of every number above.
2. The repayment order of an advance. It is now paid from the first receipts, before the producer earns anything.
3. Whether a very successful return should move reputation or popularity a little. It moves neither now.
4. Whether distributors should offer to share the cost of a restoration. Not built.
5. Extended versions made without the director, and singalong or fan screenings. Not built.
