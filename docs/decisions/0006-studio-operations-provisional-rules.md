# ADR 0006 — T3 studio operations: one command path, provisional rules

- **Status:** Accepted as **provisional** (T3). Every number below is a placeholder for balancing, not a design constant (GDD §24). The mechanisms are what this ADR fixes.
- **Date:** 2026-12-16
- **Ratings in new careers since ADR 0020 (2026-12-24):** the score of §6 and its parts are moved away from the middle when a film is finished. Reputation and fame move as fast as before.

## Context

ROADMAP T3 asks for autonomous studios that develop, cast, produce and market films through the same validated commands as the player, a balanced ledger with commitments, and an initial quality model that keeps quality separate from popularity and revenue. GDD §6–§9 describe the direction. TDD §10, §11 and §15 describe the mechanics, but leave weights and costs unresolved. T3 needs concrete values to be playable and testable. They are recorded here, versioned in `rule_version`, and labelled provisional in the UI.

## Decision

### 1. One command path for player and NPC studios

- Every studio action is a function in `studio_operations.cpp` taking an acting company id:
  - create project, accept or decline a pitch;
  - make or withdraw an offer, audition;
  - commission a script revision, greenlight, cancel, resume;
  - announce, release a trailer, run a campaign.
- Player commands call it through `CareerService::execute` (idempotent, revision-checked).
- NPC studios call the same functions from their monthly review event.
- Ownership, stage, funds, schedule and contract checks are inside the operation, so no caller can skip them. Tests call the operations as NPC and as player and expect identical rejections.
- NPC decisions read only public information:
  - popularity;
  - credits and past audience scores;
  - script estimates the studio has received;
  - its own finances.

  Hidden talent attributes and hidden quality are never inputs to a decision.
- There are no permanent rivals. A studio's behaviour comes only from its profile and situation.

### 2. Money (t3-fin-1)

- **Currency:** each studio spends in its operating currency. Projects, fees, budgets and campaigns are all in that currency.
- **No foreign exchange in T3:** campaigns are limited to markets that use the studio's currency. Asking fees for foreign talent are quoted with ticket-price parity: a fee is a number of cinema tickets in the studio's home market. (Replaced by ADR 0018: people from abroad now also look at what they would earn at home.) No money changes currency, so no FX entries exist yet.
- **Ledger accounts:**
  - Existing: Cash `1000`, Owner equity `3000`.
  - Added: expense accounts Talent fees `5100`, Production costs `5200`, Marketing `5300`, Development `5400`. They are created on first use.
- **Postings:** every payment is a posted, balanced entry (debit expense, credit cash). Its `business_group` is `project:<id>`, so all spending is traceable per project. Its `source_key` is unique, so a payment can never post twice.
- **Commitments:**
  - A commitment reserves cash but is not an expense.
  - Signing a contract commits its fee. Greenlight commits the production budget.
  - Available cash = cash − open commitment remaining.
  - A signing, greenlight, campaign or overrun that exceeds available cash is rejected with `insufficient_funds`.
- **Rounding:** instalments are fee × share, rounded down. The last instalment takes the remainder, so the parts always sum to the fee exactly.
- **Accounting simplification:** film costs are expensed when paid, not capitalised. Revenue arrives in T4. Until then studios only spend, so NPC studios slow down as cash runs low.

### 3. Development (t3-dev-1)

- **Budget tiers:** production budget, excluding talent fees, in tickets' worth at the home market's current price:

  | Tier | Tickets |
  |---|---:|
  | micro | 20,000 |
  | low | 60,000 |
  | mid | 150,000 |
  | high | 400,000 |
  | tentpole | 900,000 |

  **Since ADR 0019 (2026-12-24)** new careers multiply these amounts by 15, and prices of auditions, trailers and campaigns with them. A sixth class, mega (24,000,000 tickets), is new. Asking fees rise with the cube of popularity, and rival studios spend 30% of the budget on advertising. Careers from before keep the amounts here.

- **Roles:** a project is created with roles for 1 director, 1 writer, 2 lead actors and 2 supporting actors. Greenlight needs a signed director, writer and first lead, plus a delivered script.
- **Script drafts:**
  - A first draft arrives 30–60 days after the writer signs.
  - Hidden draft quality = writer craft ± 1,500.
  - The studio sees an estimate band ±600 around a noisy reading of it.
  - A revision costs 20% of the writer's fee. It arrives in 20–40 days and moves quality a third of the way toward the writer's craft, ±600/900, so it can get worse.
  - At most 3 revisions per project.
- **Pitches:**
  - Each month a few available directors pitch a project (title, genre, narration, suggested tier) to a studio chosen by reputation.
  - A declined pitch is offered to another studio, up to 3 studios, then it expires.
  - Accepting a pitch creates the project and sends offers to the director, and to the writer if one is attached, at their asking fees.
- **Auditions:**
  - Cost: 300 tickets.
  - Result: a private suitability estimate for one actor and role, as a band of ±800 around a noisy reading of craft and screen presence.

### 4. Talent market (t3-talent-1)

- **Asking fee** (in tickets):
  - Lead actor: 2,000 + 6 × popularity + 1 × craft-tier proxy.
  - Director: 3,000 + 4 × popularity.
  - Writer: 800 + 1.5 × popularity.
  - Supporting actor: 40% of the lead figure.
  - Popularity is the home-market value, 0–10,000. The craft proxy is public: it is computed from credits and past audience scores.
- **Offer response:**
  - The person answers 2–7 days later.
  - They decline if the offered window overlaps an exclusive reservation, or if the studio can't commit the fee at that moment.
  - Otherwise they accept when this score is ≥ 0:
    `fee-ratio score (offer/asking − 1, capped at +50%) + (reputation − 5000)/5 + 1000 − (ambition − 5000)/10 + noise ±1500`
- **Contract:** signing creates the contract, an exclusive reservation and the fee commitment, and pays 25% of the fee.
- **Instalments:** 50% at the start of shooting, the remaining 25% at completion.
- **Reservation windows:**
  - Director: pre-production start to post-production end.
  - Actors: shooting start − 7 days to shooting end + 14 days.
  - Writer: development only, not exclusive.
- **Offers only in development:** offers can be made while the project is in development. Pending offers are withdrawn when the project is greenlit, because the team is fixed then.
- **Since ADR 0039 (2026-12-28)** an offer to somebody busy is for the first days when they are free and the film waits for them, signed people keep their days free until the green light, and a film waits a year at most. What is said here about overlapping offers and the 120 days is history.
- **Schedule at greenlight:**
  - Greenlight re-plans every exclusive reservation around one production start.
  - That start is today if the whole signed team is free. Otherwise it is the earliest date, at most 120 days away, when no reservation clashes.
  - Pre-production begins at greenlight either way. A later start only lengthens it.
  - If no start within the limit works, the greenlight is rejected with `schedule_conflict`, naming the first person who is booked elsewhere.
  - Without this rule, a team signed at different times could never be greenlit once the plan slipped: in a 2-year MVP run, 53 NPC projects stalled and were cancelled (ST-005, ST-017).
- **Cancellation:**
  - Before shooting: the remaining instalments are cancelled.
  - After shooting starts: the remaining instalments are paid in full (pay-or-play).

### 5. Production (t3-prod-1)

- **Tasks:** pre-production → shooting → post-production, each depending on the previous one.
- **Durations** (days), with higher tiers sitting toward the top of each range:
  - Pre-production: 21–45.
  - Shooting: 28–70.
  - Post-production: 35–90.
- **Budget split:** pre-production 15%, shooting 55%, post-production 20%, contingency 10%. Each stage's share is paid when the stage starts.
- **Incidents:**
  - At each stage end, an incident happens with probability 25% − director reliability/500, minimum 5%.
  - It delays the stage by 3–15 days and costs the stage's daily rate × days, taken from contingency first.
  - The delay extends the affected reservations when that causes no conflict. Otherwise there is no delay and the cost becomes an overtime charge.
  - If available cash can't cover a cost beyond contingency, the project is suspended until the studio resumes it.
- **Completion:**
  - The movie, a 2D version in the project language, and the credits are created.
  - A hidden quality assessment with components is recorded, plus a private screening-report estimate for the owner.
  - Final instalments are paid, reservations are released, unspent contingency is released, and the stage becomes `release_ready`.

### 6. Quality model (t3-quality-1)

Weights: screenplay 30%, direction 30%, acting 25%, technical 15%.

- **Screenplay:** the final draft's hidden quality.
- **Direction:** director craft 80% + reliability 20%.
- **Acting:** leads 75% (craft 60% + screen presence 40%, billing-weighted 2:1) + supporting 25% (craft).
- **Technical:**
  - 60%: budget adequacy, `10000 × budget / (budget + genre norm)`, which saturates. The genre norm is 150,000 tickets' worth; action, sci-fi and fantasy use 1.5×.
  - 40%: director craft.
- **Final score:** weighted sum ± 500 noise, − 150 per incident, clamped to 0–10,000.

Budget feeds only the technical component and saturates, so money can't buy quality on its own. Quality is stored separately from popularity, awareness and (in T4) revenue.

### 7. Marketing (t3-mkt-1)

- **Announce:** free, once per project. Starting awareness in the home market = 300 + average popularity of the director and leads / 20. The project then appears in Industry Productions.
- **Trailer:**
  - Once per project, when the film is finished (`release_ready`), because the effect reads the film's hidden quality.
  - Cost: 2% of the production budget, minimum 2,000 tickets.
  - Effect: anticipation changes by (quality − 5,000)/5 ± 800. A trailer can lower anticipation.
- **Campaign:**
  - Inputs: a market using the studio's currency, a budget and 1–12 weeks.
  - Each week, budget/weeks is paid and awareness rises by `(10000 − awareness) × spend / (spend + 25,000 tickets) / 2`, with diminishing returns.
  - Anticipation rises by a fifth of that gain.
  - Every tick stores an audience snapshot, which is the campaign history.
- Awareness and anticipation are separate stored metrics. No campaign guarantees success.

### 8. NPC studio behaviour (t3-ai-1)

- **Profile:** each NPC studio has one, derived from the seed and company id:
  - risk appetite 2,000–8,000;
  - quality focus 3,000–9,000;
  - two preferred genres;
  - slate target of 1–4 active projects.
- **Monthly review**, studios in id order:
  1. Answer each pending pitch.
     - Accept when below the slate target, the tier is affordable within the risk-appetite share, and the genre is one of the studio's two preferences. Any other genre is accepted on a 30% roll.
     - Otherwise decline, and the pitch moves on to another studio.
  2. Make offers for open roles. Required roles come first; optional roles wait until the core team is signed.
     - Merit blends the public track record and home-market popularity, weighted by the studio's quality focus.
     - A cost penalty is subtracted, scaled by how much of the studio's fee cap the asking fee uses.
     - Unavailable people are skipped. The offer is the asking fee plus 2–8%, depending on risk appetite.
  3. Request a rewrite when the script estimate's midpoint is below 80% of the studio's quality focus, and only while one more rewrite can still finish before the 240-day limit.
  4. Greenlight when the core team is signed, a script is delivered and no rewrite is pending. Funds and schedule are checked by the greenlight itself.
  5. Cancel projects still in development after 240 days. Resume a suspended project, or cancel it if it can't be resumed.
  6. Start a new project when below the slate target and cash allows. The budget may use up to the risk-appetite share of available cash. A studio that is still looking for a director on a development project does not start another one.
- **Choices:** casting ranks every feasible candidate, then makes a seeded weighted pick (3 : 2 : 1) among the best three who are available.

## Consequences

- Observed with these values (MVP world, 2 years, seed 2026, ST-005): 86 NPC films finished by 25 studios, 19 projects cancelled in development, and none after greenlight.

- The career fingerprint now covers the T3 tables and NPC activity. The golden values in CR-025 change and are re-verified on Windows and the Pixel 7.
- Saves from T2 upgrade through migration 004. On open, a one-time bootstrap adds the T3 rule versions, NPC profiles and the first industry review event.
- Exact percentages, fees and probabilities are expected to change. They live in `studio_rules.h` and the `rule_version` rows, never inline in callers.
