# ADR 0009 — T5 career outcomes: releases change the world (provisional)

- **Status:** Accepted as **provisional** (T5). Numbers are placeholders for balancing. The mechanism is what this ADR fixes: one public record per film, reputation and popularity that move only from public outcomes, and the same rule for every studio.
- **Date:** 2026-12-17
- **Rule version:** `t5-outcome-1` (id 18), in `engine/src/application/career/career_outcomes.h`. Migration `006_career_outcomes.sql`.

## Context

Up to T4, the T2 world generator set popularity and reputation once and nothing changed them afterwards. A film could gross a fortune or flop without any effect on:

- the studio's standing;
- the talent's asking fees;
- what NPC studios cast next;
- the Film Library.

T5 asks for one uninterrupted career where results matter and the player can go on to the next film.

## Decision

When a theatrical run completes, the same transaction applies `apply_release_outcome`:

1. **Public record.** One immutable `film_result` row per film:
   - The headline market is the producer's home market if the film played there. Otherwise it is the market with the most admissions.
   - The row records that market's gross and admissions, the total admissions, the number of markets, and the audience score.
   - The audience score is admissions-weighted word of mouth / 100.
   - A `public_release` view combines `historical_release` and `film_result`. Track records (talent fees), NPC casting, the Film Library and filmographies all read this view, so generated history and simulated releases count the same way.
2. **Studio reputation** (0–10000):
   - Change = verdict term + (audience score − 50) × 3.
   - Verdict terms: blockbuster +350, hit +180, average +40, flop −120, disaster −250.
   - A floor of 5.0 stops declines but never lifts a studio already below it.
   - Each change is logged in `reputation_history`, unique per run. It is public, as the trade press would report it.
3. **Talent popularity** in each market where the film played, for every credited person:
   - Move = (reception × seen + reach) × role weight.
   - Reception = (score − 50) × 8.
   - Reach = up to +3.0 points, reaching the maximum when the film sold 5% of that market's yearly admissions.
   - Seen = the same share, from 25% to 100%: reception counts where people saw the film.
   - Role weights: lead 100%, second lead 80%, director 70%, supporting 50%, writer 30%.
   - The new rating is a new `person_popularity` row at the completion minute. History is kept.
4. **Inputs.** Nothing reads hidden quality. Only verdict, audience score and admissions are used, and these are the same public outcomes the player sees.
5. **Idempotence.** The function is idempotent per run. Re-applying it changes nothing.

### Player-facing (T5 MVP)

- **Home dashboard:**
  - reputation, with the last change and its cause;
  - available cash after reserved budgets;
  - films released and in the works;
  - a **Next steps** list read from the player's own read models: pitches, casting, drafts, greenlight, production stages, releases to plan, CineBook and runs in cinemas, an idle studio, and a cash warning when available funds no longer cover a micro-budget film.
- **Completion mail:** reports receipts and costs in formatted money, the audience score, the reputation change and the top popularity moves.
- **Film Library:** a "Your films" filter.

### No hard game over in the MVP

The rules already prevent spending money the studio does not have:

- commitments reserve cash;
- productions suspend instead of overspending;
- offers and greenlights check available funds.

A studio that runs out of money cannot start anything new and is warned on Home. Ending a career (bankruptcy, takeover) is a design decision left for approval. **T6.7 (ADR 0021):** rival studios now close after a year without money. The player's studio still never does, and the decision is still open. **T7.2 (ADR 0027):** offices and staff cost money every month, and the player can borrow. Unpaid bills and late payments wait and are paid when there is money. Even then the player's studio does not close.

## Consequences

- The career loop closes: release → result → reputation and fees → next project. NPC studios move under the same rule.
  - In a two-year NPC run (RL-017), 46 reputation changes ranged from −3.0 to +4.0 points.
  - Strong studios rose and weak ones sank, with no runaway in two years.
- **Open for approval:**
  - the weights;
  - whether distributors and exhibitors should also gain or lose reputation;
  - popularity spill-over to markets where the film did not play;
  - long-term drift (ageing, retirement — T6.7);
  - an explicit insolvency or game-over rule.
