# ADR 0013 — T6.2 television, music, merchandise and remake rights: four separate rights, advances and royalties (provisional)

- **Status:** Accepted as **provisional** (T6.2). Every fee, share, date and effect size below is a placeholder for balancing and playtesting. What this ADR fixes is the mechanism: each right is licensed separately and always exclusively, for a limited time; its price never changes after signing; and the same right cannot be sold twice for the same time and place.
- **Date:** 2026-12-23
- **Rule version:** `t6-ancillary-1` (id 22), in `engine/src/application/career/ancillary_rights.h`. Migration `010_ancillary_rights.sql`.
- **Names:** all networks, record labels, goods companies and executives are fictional. No trademark check has been done.
- **Remakes were removed in T7.2 (2026-12-25) at the owner's request.** Nobody can buy or sell the right to film a story again, and no new remake can be started. Everything below about remakes is history. In older careers open talks about a remake are closed, a remake right bought earlier ends without a refund, and a remake that was already started or shown stays an ordinary film.
- **Amounts in new careers since ADR 0019 (2026-12-24):** fees, advances, the smallest deal and the income of networks, labels and goods companies are 15 times as large. A remake costs 15 times the base price and at most 15 times the old maximum.

## Context

The GDD lists satellite, music, remake and merchandising rights next to streaming. ADR 0012 left them open. The confirmed rules still apply: producers keep their films, nobody buys a film outright, theatrical rights are not sold by state, and NPC studios follow the same rules as the player.

## Decision

### The four rights

| Right | Buyer | Where | Price | Term |
|---|---|---|---|---|
| Television (satellite) | One network | The network's own market | Fixed fee | 1 to 5 years |
| Music | One record label | Worldwide | Advance and a royalty of 10% to 30% | 5 to 10 years |
| Merchandise | One goods company | The markets chosen | Advance and a royalty of 5% to 15% | 1 to 3 years |
| Remake | One studio of another language | One language | Fixed fee, paid on signing | 2 to 4 years to greenlight the film |

They do not touch the streaming licences of ADR 0012: a film can stream and be on television in the same market. Television is worth less when the film already streams there.

### Talks and signing

- Talks work as in ADR 0012: offers are never changed, an answer is a new offer, each side makes at most three, and the last is final. A buyer answers in 2 to 6 days, an offer stands for 21 days, and after failed talks both sides wait 30 days.
- Signing turns the last offer into an agreement whose price, dates, scope and rule version cannot be changed, in the engine or by SQL.
- Two agreements for the same right in one film conflict when they overlap in time and share a market (for a remake: the language). The engine refuses the second and a database trigger refuses it again.
- Half of a fee or advance is paid on signing and half at the start. The buyer sets the whole amount aside.

### What a buyer pays

- Buyers judge a film from **public facts only**: audience score, admissions, cast, genre, age and how well known it is. Hidden quality is never read.
- Before a film opens, buyers expect the admissions a film of its budget usually finds, and offer 70%.
- Value falls 2.5% a month after the first release, down to a quarter.
- An advance is safe money for the studio, so it costs the buyer a quarter more than a royalty of the same size. A higher royalty therefore means a smaller advance.
- Networks, labels and goods companies have a yearly budget for films.

### What the audience does

- Viewers, albums and products follow the film itself, not the buyer's forecast. A royalty is a bet on the film; an advance is not.
- A royalty pays only the part that exceeds the advance. The advance is never paid back.
- A network shows a film about every four months, at most eight times. Each showing keeps 65% of the audience of the one before.
- Music and merchandise sell most when the film opens and fade afterwards. Statements arrive on the 1st of every month.
- A soundtrack that comes out before the opening makes the film better known, most of all for a musical.

### Cinemas and television

A network cannot show a film sooner than 56 days after it opens in cinemas in that market, or after its first showing anywhere. A release plan that would break a signed television agreement is refused.

### Remakes (removed in T7.2)

- Remake rights can be sold once audiences have seen the original, one language at a time.
- The player can also **buy** them, for foreign films released in the past five years.
- The new film keeps the genre of the original. Its first draft leans 30% on the original screenplay, and half of the people who know the original also notice the remake.
- Greenlighting uses the right up: one agreement, one film. If the date passes first, the right returns to the seller, who keeps the fee.

### NPC studios and buyers

NPC studios sell and buy these rights with the same commands and checks. Each month a studio has a 45% chance of offering one right and a 5% chance of looking for a film to remake. Buyers write to studios as well.

### Ledger

`4810` television, `4820` music, `4830` remake and `4840` merchandise rights income; `4900` company sales, `5900` film rights bought, `5950` company operations.

### What the player sees

- **Other Rights page:** Your Films, On Television, Buyers, and Who Holds What (and Remakes to Buy until T7.2).
- The offer dialog shows a likely range and says what stands in the way before anything is sent.
- Who holds which right, and what was on television, is public. Fees, advances, royalties and sales are private to the two sides.

## Consequences

- The fingerprint goldens change: `13957e8ead199a7f` (created) and `fc73a05315544f78` (one year). They are identical on Windows and the Pixel 7.
- A new MVP world has 16 more companies: two networks in each of the five markets, three labels and three goods companies.
- NPC studios earn a little more. In two 26-month worlds the rights a film sold came to about 10% of its budget.
- Rival films still open at the same rate: 5.4 in the first season on average over 40 worlds, before and after this change.

## Open items (owner approval needed)

1. All numbers above.
2. The 56-day wait for television, and whether television should be able to show a film that never opened in cinemas or on a platform. Today it waits until a first showing is planned.
3. Whether a hit soundtrack should raise a composer's or an actor's popularity. It does not today; the game has no composers.
4. Whether merchandise should be worth more within a franchise. **Answered in T6.3 (ADR 0014):** products of a well-liked series sell up to 30% better.
5. Buying television, music or merchandise rights as the player. The GDD does not ask for it.
