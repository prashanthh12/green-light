# ADR 0008 — T4 distribution, exhibition, CineBook and box office: provisional rules and a TEST-ONLY settlement

- **Status:** Accepted as **provisional** (T4). The demand, exhibition and release numbers below are placeholders for balancing. The settlement split was a **TEST-ONLY fixture** until 2026-12-28; the owner has approved the same shares since (45% cinemas, 5% distributor, the rest for the studio, ADR 0040). The mechanisms (one command path, versioned immutable terms, exact integer money, per-currency books, no duplicate revenue) are what this ADR fixes.
- **Date:** 2026-12-17
- **Ratings in new careers since ADR 0020 (2026-12-24):** audiences judge on the whole scale from 0 to 100. A film that beats its hopes gains at most 40% of the room left to 100. Reputation moves by (audience score − 50) divided by 2.2.
- **Rule versions:** `t4-exh-1` (14), `t4-demand-1` (15), `test_fixed_45_5_50` (16, `test_only`), `t4-release-1` (17). Constants live in `engine/src/application/career/release_rules.h`.

## Context

ROADMAP T4 asks for the commercial vertical slice:

- distribution contracts with versioned terms;
- an exhibition network with shared screen capacity;
- CineBook advance bookings with hourly statistics;
- box office with word of mouth;
- settlement into a reconciled ledger.

The final theatrical split is **not approved** (ROADMAP T4.1, GDD §24). The ROADMAP allows a clearly labelled test-only policy that must never silently become a release default. The demand model also needs approval before final balancing (T4.3). This ADR records the provisional choices so they can be reviewed and replaced without changing the mechanisms.

## Decision

### 1. One command path, same rules for every studio

- `plan_release` and `cancel_release` are studio actions (13 and 14). They run through the same validated `apply_studio_action` path as every T3 action: player commands via `CareerService::execute`, NPC studios from their monthly review.
- **Ownership and lifecycle:**
  - The producer keeps the theatrical rights. There is no outright purchase.
  - Each market gets exactly one distributor per release, chosen by the producer. Several markets may use different distributors.
  - A studio cannot distribute its own film in T4.
- **What a distributor looks at:**
  - The forecast opening share of the market.
  - That forecast is built from awareness, anticipation, star power and genre fit, all public or the studio's own estimates.
  - Hidden quality is never an input.
- **When a distributor declines:**
  - It declines below a reputation-based minimum share.
  - The decline happens in the same operation for the player and for NPCs.
- **Release dates:**
  - Releases open on a Friday, 14–365 days ahead. Programme weeks run Friday to Thursday.
  - Withdrawal is allowed only before bookings open.
- **NPC releases:**
  - NPC studios plan a release only after their trailer is out.
  - They pick the first Friday at least 28 days ahead with fewer than two openings in their home market.
  - They add foreign markets according to budget tier and risk profile.

### 2. Distribution terms: versioned, immutable, TEST-ONLY

**Since 2026-12-28 (ADR 0040) these shares are the approved rule.** New contracts carry `fixed_45_5_50`, `test_only = 0` and rule version 42, and the labels are gone. What follows is how it was until then; contracts signed in that time stay as they are.

- `distribution_terms` rows are immutable (triggers). Amendments add a new revision and apply only to show days after the latest settled day (prospective only).
- Every T4 revision is stored with `test_only = 1`, `policy_code = 'test_fixed_45_5_50'`, and `params_json` that says "TEST-ONLY".
- **The split is a fixture taken from the TDD §15 accounting example. It is not a commercial rate:**

  | Party | Share |
  |---|---|
  | Exhibitor | 45% of net receipts |
  | Distributor | 5% of net receipts |
  | Producer | the remainder |

- The UI labels these terms TEST-ONLY wherever they appear:
  - the Plan Release dialog;
  - the run's market lines;
  - the receipts card;
  - the Settlements tab;
  - the Finances page.
- No 70%/50% or other illustrative percentage from the design discussions is implemented.
- **Replacing the fixture with an approved policy means:**
  - a new rule version and policy code with `test_only = 0`;
  - new terms revisions for new contracts;
  - removing the TEST-ONLY labels.

  Posted history stays untouched.

### 3. Exhibition network (t4-exh-1)

- **Circuits:**
  - Cinemas are aggregated into **circuits**, one row per exhibitor and market. Each circuit has a venue count, screens, average seats and the standard 2D format.
  - Each market's screen count is sized from its annual admissions (one screen per ~100,000 admissions a year).
  - **Replaced by ADR 0023 (2026-12-25):** in new careers every country has its real number of screens.
  - Seats per screen are 110–280 and screens per venue 3–10.
- **Show slots:**
  - Five 180-minute slots a day (09:00–24:00), or four 225-minute slots for long films.
  - Slots include 20 minutes of turnaround, so shows cannot overlap.
  - A film longer than 205 minutes cannot be released.
- **Weekly programme:** each Thursday, circuits allocate screens for the coming week. Screens follow forecast demand with 1.6× headroom, within these caps:
  - one film takes at most 50% of a circuit;
  - tracked films take at most 70%; the rest of the programme is unsimulated;
  - a circuit drops a film whose forecast occupancy is below 5%.
- **Sold-ticket floor:** screens for tickets already sold are reserved before anything else, so a booked show is never removed.
- **Provisional programme:** the Friday after the release date, a second programme covers the following week so CineBook can sell ahead.

### 4. Demand and CineBook (t4-demand-1)

**New careers share out an audience by `t6-demand-2` since ADR 0019 (2026-12-24).** The attraction of a film, awareness, bookings and revenue recognition below still hold. The formula for `demand`, the background term and the language factor changed, distributors ask for four times the share, and the size of a film counts. Careers from before keep the rule below.

- **Daily demand per film and market:**
  - `pool_day` = the market's annual admissions × weekday weight / 365.
  - `demand = pool_day × a / (3·Σa + B)`, where `a` is the film's attraction, `Σa` sums all tracked films playing, and `B` is a background term for unsimulated films and other outings.
  - `B = 500,000,000 × √(annual admissions / 1.47 billion)`.
- **Attraction** = awareness × appeal^2.5 × novelty × language × repeat viewing.
  - Before release, appeal weights anticipation 40%, star power 35% and genre fit 25%.
  - After release, word of mouth blends in through a 50,000-admission prior, and appeal becomes 45% word of mouth, 30% star power and 25% genre fit.
  - Weekly novelty decay is 8–45%: strong word of mouth slows it and poor word of mouth speeds it up.
  - Films people love earn repeat viewings.
  - Subtitled (foreign-language) audiences count at 45%.
- **Awareness:**
  - When bookings open, the distributor's push raises awareness to at least 25% + reputation/4.
  - Satisfied audiences spread awareness: 5 + (wom − 50%)/1% people per admission.
  - After the second week, awareness decays 0.5% a day.
- **Bookings (aggregated inventory per show day, no seat-level simulation):**
  - Cumulative advance curve: 3% booked 7 days ahead, rising to 100% on the day.
  - 1.5% of advance bookings are refunded the day before.
  - 2% of paid tickets are no-shows.
  - Sales are capped at capacity, so nothing is oversold.
- **Hourly statistics:**
  - Bookings are split over a 24-hour curve (exact largest-remainder apportionment) from booking open until the end of the opening weekend.
  - Hourly rows older than 14 days are deleted; `booking_day` keeps the daily totals.
  - CineBook shows an hour only once it has passed. The daily tick books a whole day at once, and `+1 Hour` reveals it hour by hour.
  - Since T6.8 this holds for every CineBook figure, not only the hourly list; ADR 0022 also adds extra shows, which change the seats of a day.
- **Revenue recognition (no double counting):**
  - Advance bookings are not revenue.
  - A show day is **recognised** once, the morning after it plays: admissions = sold − no-shows; gross = ticket sales after refunded cancellations (no-shows are not refunded); tax = gross × the market's ticket-tax rate; net = gross − tax.
  - Recognised and frozen show days cannot be edited or deleted (triggers).
  - Settlement reads only recognised days, and each day carries the id of the settlement that consumed it.

### 5. Settlement and the ledger

- **Timing:** every Thursday, each active contract settles all recognised, unsettled days, grouped by terms revision.
- **Exact allocation:**
  - Tax is the ticket tax in `market_exhibition`.
  - Gross, admissions, tax and the exhibitor share are apportioned to circuits by seats programmed, using largest-remainder rounding.
  - All multiply-divides use exact 128-bit arithmetic (`core/math/wide_arithmetic.h`, portable 32-bit limbs). An earlier 64-bit version overflowed on large markets and produced a negative journal line.
- **Settlement records:** `settlement` and `settlement_line` rows are immutable.
- **Simplified journals, one entry per party** (chosen for speed: settlement cost fell from 5.5 s to 3.4 s over two simulated years):
  - Exhibitor, per circuit: Dr Cash gross / Cr Cash (gross − share) / Cr `4300` Exhibition revenue share.
  - Distributor: Dr Cash (commission + producer share) / Cr Cash producer share / Cr `4200` Distribution commission.
  - Producer, same currency: Dr Cash / Cr `4100` Theatrical receipts.
  - Producer, foreign market:
    - in the market currency: Dr `1900` FX clearing / Cr `4100`;
    - in the home currency: Dr Cash / Cr `1900`.
  - Books are kept per currency. Foreign receipts therefore sit in that currency's `4100`, and in home currency they arrive through `1900`. The Finances page lists each account with its currency.
- **FX (replaced by ADR 0018, real exchange rates; older careers keep this rule):** ticket-price parity. The rate is the home market's average ticket price over the contract market's (both stored on the settlement). It is a game-world convention, not a real exchange rate.
- **Run completion:**
  - A run ends after 16 weeks, or when no circuit will programme it.
  - Costs are the producer's project spending in its home currency. The verdict compares producer receipts with costs: blockbuster ≥ 300%, hit ≥ 150%, average ≥ 100%, flop ≥ 50%, otherwise disaster.
  - The film moves to the catalogue stage.

### 6. Read models and privacy

- **Public (trade press):**
  - box office per day and the weekly chart;
  - screens and programmes;
  - audience score (word of mouth / 100);
  - the release calendar;
  - circuits and distributors.
- **Player only:**
  - producer receipts, costs, verdict;
  - awareness and anticipation estimates;
  - terms and settlements;
  - distribution quotes (`get_distribution_quote`). The quote refuses another studio's film.
- **Never exposed:** hidden quality, raw word-of-mouth satisfaction, and NPC private finances. RL-014 and GD-T4-006 check this.

### 7. Calibration (provisional)

- The settings above were chosen to produce the whole range of outcomes from one set of rules. Over two simulated MVP years with NPC studios only (RL-017), 44 runs completed:
  - median producer receipts at 95% of costs;
  - 5 blockbusters, 8 hits, 9 average, 14 flops, 8 disasters.
- Earlier attempts:
  - appeal³ with B = 830 M gave mostly disasters;
  - appeal² with B = 350 M gave a 230% median.
- These numbers depend on the split. The owner approved the same shares on 2026-12-28 (ADR 0040), so they did not move.

## Consequences

- The slice is playable and fully reconciled:
  - receipts equal settled producer shares and producer cash;
  - nothing is oversold;
  - each recognised day is settled exactly once.

  Until the settlement policy was approved (2026-12-28, ADR 0040) the build was labelled a **technical prototype** for revenue balance.
- **Open for approval:**
  - ~~the real settlement policy~~ decided on 2026-12-28: 45 / 5 / 50, the same every week (ADR 0040);
  - the demand model weights;
  - distributor acceptance;
  - screen sizing.
- **Simplifications to revisit:**
  - aggregated circuits instead of individual cinemas;
  - one distributor per market per release;
  - no distribution fees or P&A recoupment;
  - ticket-price-parity FX (done, ADR 0018);
  - per-party simplified journals instead of payables;
  - no premium formats (T6).
