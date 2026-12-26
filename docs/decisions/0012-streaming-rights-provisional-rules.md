# ADR 0012 — T6.2 streaming licences: immutable offers, fixed fees and rights that cannot overlap (provisional)

- **Status:** Accepted as **provisional** (T6.2). Every fee, share, date and effect size below is a placeholder for balancing and playtesting. What this ADR fixes is the mechanism: a licence is limited in time, markets and languages, its fee never changes after signing, and two licences that overlap are refused when either is exclusive.
- **Date:** 2026-12-23
- **Rule version:** `t6-streaming-1` (id 21), in `engine/src/application/career/streaming_rights.h`. Migration `009_streaming_rights.sql`.
- **Names:** all platform and executive names are fictional. No trademark check has been done.
- **Amounts in new careers since ADR 0019 (2026-12-24):** what a view and a subscription are worth, the smallest deal and the platforms' money for films are 15 times as large.

## Context

The roadmap's T6.2 gate asks for negotiable offers; territory, language, window and exclusivity; performance and expiry; and the refusal of overlapping exclusive rights. The GDD adds that signed fixed fees stay binding after an unexpected success, that a theatrical flop can become a streaming success, that licences expire and may be renewed or sold elsewhere, and that producers keep ownership of their films.

## Decision

### Offers and talks

- A negotiation is a list of offers. An offer is never changed or deleted; an answer is a new one.
- Terms: platform, markets, languages, start date, 6 to 60 months, exclusive or shared, payment plan, optional bonus of up to 30% of the fee, and the fee.
- Either side may open. A platform answers in 2 to 6 days: it accepts, makes a counter-offer or declines. An offer stands for 21 days.
- A studio makes at most three offers in one negotiation. The platform's answer to the third is final. After failed talks the studio waits 30 days before asking that platform about the same film again.
- NPC studios and platforms use the same commands and checks as the player.

### Signing

- Signing turns the last offer into a `rights_grant`. Its fee, dates, markets, languages and rule version cannot be changed afterwards, in the engine or by SQL.
- Two grants for one film conflict when they overlap in time, in a market **and** in a language, and at least one is exclusive. The engine refuses the second, and database triggers refuse it again.
- A renewal is a new grant.
- Payment: all on signing, half on signing and half at the start, or four instalments from the start. The platform sets aside the whole fee when it signs, so it cannot spend money it owes.

### What a platform pays

- A platform values a film from **public facts only**: audience score, admissions, cast, genre, age and how well known it is. Hidden quality is never read.
- A studio may arrange a **private screening** of a film the public has not judged. It passes on only the studio's own test-screening estimate and costs 200 tickets. An unseen film is otherwise valued at 70%.
- Shared rights are worth 55% of exclusive ones, and less again for each platform that already has the film.
- Value falls 3.5% a month after the first release, down to a quarter.
- Each platform has a film budget that follows its subscribers.

### Cinemas

- A film cannot stream in a market sooner than 28 days after its cinema opening there.
- The standard window is 56 days. An announced shorter one costs cinemas 0.5% of the audience for each day missing, up to 14%.
- Once it streams, a film keeps 40% of its cinema audience in that market.
- An exclusive first showing on a platform is a **premiere**, worth 50% more. No cinema may show the film before then, and it cannot compete at a festival that opens after it started streaming.

### Audience

- Viewing follows the film's real appeal, not the platform's forecast. A flop can become a streaming hit, and a hit can disappoint.
- Views, viewing time and completions are reported every Monday for 26 weeks, then monthly.
- The bonus is decided after 12 weeks, at 120% of the platform's own forecast.

### The streaming era

Platforms open in 2007. A career that starts earlier has the page but no platforms. Subscribers grow with each market over 18 years.

### Ledger

`4600` streaming licence income, `4700` subscriptions, `5700` content licences, `5800` platform operations.

### What the player sees

- **Streaming page:** Your Films (offers, licences, weekly viewing), Weekly Chart, Platforms, and Who Streams What.
- The offer dialog shows a likely fee range and says what stands in the way before anything is sent.
- Rivals' fees, payments, bonuses, talks and licence dates stay private, on the calendar and in the header as well.

## Consequences

- The fingerprint goldens change: `56e83f872da24afd` (created) and `625e9af4ba74a1a9` (one year). They are identical on Windows and the Pixel 7.
- NPC studios have a new source of income. In two 26-month worlds the average licence fee was 43% and 41% of the film's budget.
- Two-year comparisons on four seeds found no steady change in cinemas: ticket sales moved up to about 8% in either direction.
- Viewing averaged about 105% of the platforms' forecasts, and ranged from 56% to 180%.

## Open items (owner approval needed)

1. All numbers above.
2. The length of the theatrical window and what a short one costs cinemas.
3. The private screening rule, and what it lets a platform know.
4. Other ancillary rights: satellite, music, remake and merchandising. Built afterwards; see ADR 0013. (Remakes were removed again in T7.2.)
5. Platform commissions and series. The GDD keeps them optional. (Since T7.4 the player can found a platform; see ADR 0029.)
6. Whether streaming success should raise a studio's reputation or an actor's popularity. It does not today.
