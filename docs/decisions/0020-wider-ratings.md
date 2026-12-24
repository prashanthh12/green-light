# ADR 0020 — Ratings use the whole scale

- **Status:** Accepted. The owner decided on 2026-12-24 that the best films score 90 or more with critics, audiences and juries ("Change the ratings"). Every number below is **provisional**.
- **Date:** 2026-12-24
- **Rule version:** `t6-ratings-1` (rule 27), in `engine/src/application/career/studio_rules.h`. No migration.
- **Builds on:** the quality model of ADR 0006 §6 (`t3-quality-1`), which still makes the score. Critics are described in ADR 0016, juries in ADR 0010, the audience score in ADR 0008.

## Context

A film's quality is an average of four parts, and each part is made by several people. Averages of many numbers end up in the middle. In three normal worlds the best of 303 films had 71 of 100 from critics and 79 from audiences. No film reached 80.

## Decision

### The scale

A finished film gets its score as before. Then the score, and each of its four parts by itself, moves away from the middle:

- 2.2 times as far from 50, up to a distance of 20 points (70 becomes 94, 30 becomes 6).
- The last 30 points at each end share what is left, so only a perfect film gets 100.

| Before | 20 | 30 | 40 | 50 | 60 | 65 | 70 | 80 | 100 |
|---|---|---|---|---|---|---|---|---|---|
| Now | 4 | 6 | 28 | 50 | 72 | 83 | 94 | 96 | 100 |

A better film is never rated lower than a worse one. Each part moves by itself, so a weak film with a large budget still looks expensive.

### Who uses it

- **Critics, juries, audiences, streaming services and buyers of other rights** all read this score, so all of them use the wider scale. Their own rules are the same as before.
- **A happy surprise** (a film that beats its hopes) adds at most 40% of the room that is left to 100. Otherwise every great film would get 100 from audiences.
- **Old films** in a new world are rated on the same scale. What they earned does not change.
- **Reputation and fame** move by the audience score divided by 2.2. Studios and stars rise and fall as fast as before.
- **Ticket sales** use the audience score by the same formulas as before. Loved films play longer and bad ones shorter. The calculated limits of ADR 0019 stay the same, because they were already made for films with a score near 100.

### Films that return to cinemas

A return's audience was a share of what a new film with the same ratings would draw. With better ratings, a loved old film that few people saw at first could draw three times as many people as in its first run (22.0 million after 7.5 million in one test world).

Now a return has a natural limit: in a country where the film has been shown, **at most as many people come again as came the first time**. Interest falls as that number is used up. The forecast in the plan follows the same rule. Countries that never showed the film have no such limit.

### Existing careers

Careers from before ADR 0019 (without a row in `economy`) keep the old scale and the old rule for returns. Films that were already finished keep their scores in every career.

## Measured

Three normal worlds, 36 months, no player, 301 films with ratings (before the change: 303 films in the same worlds).

| | Worst | Typical film | Best 5% from | Best film | Before: typical, best 5%, best |
|---|---|---|---|---|---|
| Critics | 6 | 51 | 78 | **92** | 48, 60, 71 |
| Audience | 4 | 60 | 90 | **96** | 56, 69, 79 |

- **Loved by both** (85 or more from critics and audiences): 4 films of 301. Before the change there were none.
- **Bad films:** 12 got less than 20 from critics, 8 from audiences.
- **Juries** score the films they consider at 72 in the middle and up to 100 (before: 62 and 87).
- **Reputation and fame** of studios and people spread as before.
- **By budget**, critics give a typical micro film 48, a mid film 50, a tentpole 67 and a mega film 78. The best small films got 80 (micro) and 76 (low).
- **Earnings:** the biggest hit took $2.08 billion, eight films took more than $1 billion. The typical film took $24.5 million. None of 75 studios closed.

| Budget | Films | Median gross | Best gross | Lost money in cinemas |
|---|---|---|---|---|
| Micro | 43 | $3.9 million | $233 million | 51% |
| Low | 110 | $12.6 million | $464 million | 70% |
| Mid | 84 | $27.8 million | $601 million | 55% |
| High | 40 | $212 million | $996 million | 42% |
| Tentpole | 14 | $234 million | $1.32 billion | 42% |
| Mega | 10 | $710 million | $2.08 billion | none |

- **Returns to cinemas:** the largest drew 98% of its first audience in that country, a typical one 11 to 35%. Without the limit it was up to 292%.

## Verification

**Windows (2026-12-24):**

- All ten native suites: 164/164. T1 foundation suites: 187/187. Game test (smoke): 85/85.
- **New tests:** ST-018 checks the scale and plays the same very good team in a new career (95 of 100) and in one from before the change (75). RR-004 checks that a loved film with a small first run cannot draw more people the second time.
- **Goldens:** created `908160590fdb8139`, one year `3a16fa2c322178d0`.
- **Speed:** a year takes 7.8 to 8.1 seconds in CR-027 (7.8 before).

**Tests that were changed:**

- **RR-013 and RR-014** are stricter: no return may be seen by more people than the first run in the same country. Before, one exception was allowed.
- **OT-014 and OT-015** compare the fee for a streaming premiere with everything a film cost, its people included, instead of its budget alone. On average the fees must stay below the costs, and no film may get more than 1.6 times its costs. One average film had crossed the old limit. That also happened in worlds from before the change, so the ratings are not the reason.
- **RL-015** expects the reputation rule above.
- **RR-007** compares a print with the one the film had, instead of a fixed age. **RR-008** compared products of two amounts that no longer fit into 64 bits; it compares ratios now.
- **FR-007** keeps the star free after their current job, because rivals booked them one film after another. **AR-003** keeps old films out of cinemas in its older save.

**Pixel 7 (2026-12-24):** game test 85/85 with this build. The ten native suites still have to finish there. The build before it, with the economy of ADR 0019, passed everything.

## Open items (owner decisions)

1. The spread (2.2) and how many films should reach 90.
2. **Money buys more points than before.** Technical work is the part that depends on the budget, and its effect on the score is 2.2 times as large. Critics now give mega films about 30 points more than micro films, and none of the ten mega films lost money. Expensive flops should probably be more common.
3. Whether a cult film may break the limit for returns once in a while.
