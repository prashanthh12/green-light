# T6.10 — Hiring behind the camera, and visual effects

## Overview

A film can now hire a **DOP**, a **music director** and an **editor**, the same way it hires its cast. **Visual effects** are bought from companies: the studio asks for prices, compares, bargains and signs a contract.

- **Nobody has to be hired.** Without them the studio's own people do the work, and it shows.
- **Rival studios do the same**, with the same people, companies and prices.
- **Four new awards:** cinematography, music, editing and visual effects.

Rules: ADR 0024, rule version `t6-crew-1` (id 31), migration 018. All numbers are **provisional**.

## 1. What was built

| Area | Delivered |
|---|---|
| **People** | DOPs, music directors and editors in every country, with fame, fees, past films, careers, retirement and newcomers. A music director works on up to four films at a time. |
| **Quality** | Pictures, music, editing and effects are parts of a film of their own. A musical depends more on its music. |
| **Fame** | A well-known music director makes more people wait for the film, in India above all, and sells its soundtrack. |
| **VFX companies** | Invented companies with teams, reputation and past films. They name prices, answer one lower price, work, deliver on time or late, grow, close and open. |
| **Contract** | Paid in three parts. The whole price is set aside on signing. For late work a part of the price comes back. A film waits for its effects. |
| **Productions page** | "Hire…" for each job next to the cast, and a section "Visual effects": what audiences expect, usual prices, the offers, bargaining, the contract and the delivery. |
| **Other pages** | Home and Inbox say when prices are in. Talent and Companies have filters for the new jobs and companies. A film's page names its effects company; the company's page lists its work. The awards show has the new prizes. Industry shows who opened and closed. |
| **Older careers** | Get the people and companies when they are opened. A film already in production keeps its old rules. |

## 2. Faults found while building, and fixed

| Fault | Effect | Fix |
|---|---|---|
| Country codes in the rule for music had two letters, the game uses three. | A famous music director would have counted the same in India as anywhere else. | Three-letter codes. CW-003 covers it. |
| A finished effects contract could be deleted from the save. | A past payment would have lost its reason. | A trigger refuses it. |
| Offers from VFX companies were squeezed beside their buttons. | Text in a very narrow column. | The text has a line of its own. GD-T6-063 covers it. |
| One wrong line in the script for the page checks kept the whole game from loading. | Only the blue background appeared. It was noticed within minutes and never committed. | Corrected. The page checks now run without a window first. |

Four older checks depended on luck, and the new worlds showed it. None of them hid a fault in the game:

- **OT-014, OT-015** (what a streaming licence is worth) used an average that a few tiny hits could carry. They now use the middle value.
- **CO-009** (foreign films in Egypt) expected one within five months. It now waits up to half a year longer.
- **GD-T5-004** (rivals and their reputation) looked at one studio only, which could be one that had just brought an old film back; such a return does not move reputation. It now wants a record for every first run of every rival.
- **MD-011** (a surprise at a showcase) failed when somebody guessed the secret by chance. The test now keeps such a guess out of the world with the secret.

## 3. What the worlds look like

| | Four years, seed 2026 | Seven years, seed 77 |
|---|---:|---:|
| Films finished | 207 | 342 |
| Films that needed effects | 92 | 164 |
| of these, bought from a company | 84 | 141 |
| Delivered late | 21 | 46 |
| Average quality, of 100 | 50.8 | 56.5 |
| Effects companies opened / closed | 1 / 1 | 3 / 3 |

- 93% to 100% of the films of rival studios have a DOP, a music director and an editor.
- Effects cost about 5%, 14% or 25% of a film's budget.
- No studio failed because of the new costs in worlds of four to ten years.

## 4. Verification (2026-12-25)

| Suite | Windows x86_64 | Pixel 7 (ARM64) |
|---|---|---|
| CW (crew and effects), new | **14/14** | run later, with T7.5 |
| CO (countries) | **12/12** | run later, with T7.5 |
| CB (CineBook) | **11/11** | run later, with T7.5 |
| LT (the long term) | **16/16** | run later, with T7.5 |
| MD (news, rumours, showcases) | **17/17** | run later, with T7.5 |
| RR (re-releases) | **14/14** | run later, with T7.5 |
| FR (franchises) | **14/14** | run later, with T7.5 |
| AR (the other four rights) | **14/14** | run later, with T7.5 |
| OT (streaming) | **15/15** | run later, with T7.5 |
| CR (career) | **31/31** | run later, with T7.5 |
| ST (studio) | **18/18** | run later, with T7.5 |
| RL (release) | **21/21** | run later, with T7.5 |
| PF (premium formats) | **12/12** | run later, with T7.5 |
| AW (awards) | **10/10** | run later, with T7.5 |
| Godot smoke | **101/101** | run later, with T7.5 |

- **T1 foundation suites:** 187/187 on Windows.
- **Goldens:** created `4226d18bc7fbc250`, one year `2de9289957eb4d22`. They changed because every world now has more people and companies. A small world has 96 companies and 454 people.
- **Older saves:** every upgrade test compares a save before and after. Nothing changes except the new people, the new companies and the money these open with.
- **The smoke run in other worlds:** four of six worlds passed 101 of 101 (seeds 2036, 5, 7 and 11). Seeds 3 and 41 passed 100: no festival there ever got the three films it needs. The rules allow that, because the test world has only six rival studios.
- **Pages:** the new parts were looked at on pictures at 100% and 130%.
- **Timing on Windows:** the slowest month of seven years took 0.9 s in a small world on a quiet computer (budget 5 s). In ten-year worlds it took 2.9 to 5.0 s while two worlds ran at the same time.
- **Pixel 7:** not run at this step. All suites and page checks passed there on 2026-12-26 with the code of T7.5, and the worlds are the same as on Windows. That run found a mistake of this step: crew members had other birth dates on the phone. It was corrected in T7.5, see `T7_5_SAFE_SAVES.md`.

### New suite

| Test | Checks |
|---|---|
| CW-001 | Crew and effects companies in a new world; the same seed gives the same people. |
| CW-002 | An older save upgrades, and a film in the making keeps its rules. |
| CW-003 | The rules for quality, effects, music and until when somebody can be hired. |
| CW-004 | Hiring a DOP, a music director and an editor, and what they give a film. |
| CW-005 | How many films somebody works on at a time. |
| CW-006 | Asking for prices, and bargaining. |
| CW-007 | A contract from the signature to the finished film. |
| CW-008 | Late effects: the film waits and money comes back. |
| CW-009 | A cancelled film, a company without a free team, nobody to ask. |
| CW-010 | A famous music director makes people wait for a film. |
| CW-011 | Read models: nothing private or hidden. |
| CW-012, CW-013 | Rival studios hire crew and effects for four and for seven years. |
| CW-014 | Day by day, one jump and reopening give the same world. |

### New smoke checks

| Check | Covers |
|---|---|
| GD-T6-062 | Hiring the three jobs in the same dialog as the cast. |
| GD-T6-063 | Prices of effects companies on the page, in the inbox and on Home, at 100% and 130%. |
| GD-T6-064 | Bargaining, signing, and the money set aside. |
| GD-T6-065 | The finished film names its crew and its effects company; the lists show both. |

`--career-part=crew` or `--career-part=countries` runs only that part of the smoke test.

## 5. Open items

See ADR 0024. The main ones:

- approval of pay, quality shares, the effect of music in each country, and the prices and delays of effects;
- owning an effects company is an option for later.
