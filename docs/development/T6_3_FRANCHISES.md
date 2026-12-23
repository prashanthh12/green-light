# T6.3 — Franchises and cinematic universes

## Overview

A studio can now build a series around its films:

- **Found a franchise**, empty or around a finished film.
- **Plan** sequels, prequels, spin-offs, crossovers and reboots, and group them in phases. A plan costs nothing until the film is started.
- **Keep characters.** A character is separate from the actor. The game remembers who played whom, and audiences notice when a lead is replaced.
- **Watch the audience.** People who know the earlier films hear of the next one sooner. They also remember a bad one, and tire of films that follow too quickly.
- **Introduce the next film** in a scene after the credits.
- **Agree on a crossover** with another studio, for one film and a fixed fee.

Rival studios do the same, and each new world has series that began before the player arrived.

Rules: ADR 0014, rule version `t6-franchise-1` (id 23). **Every number is provisional.**

## 1. What was built

| Area | Delivered |
|---|---|
| **Schema** (migration 011) | **Series:** `franchise`, `franchise_phase`, `franchise_film`, `franchise_standing`.<br>**Characters:** `story_character`, `project_character`, `character_appearance`, `franchise_teaser`.<br>**Crossovers:** `crossover_talk`, `crossover_offer`, `crossover_permit`.<br>Triggers keep finished films, standings, appearances, offers and signed permissions from being changed or deleted. |
| **World** | Series among the historical films. Older saves receive them when they are opened, with every title unchanged. |
| **Ledger** | Account `4850`. |
| **Calendar** | `franchise.turn`, `franchise.lapse`, `franchise.permit_end`. |
| **Studio actions** | Found a franchise, add a phase or character, plan, announce, drop and start a film, choose a character for a part, add a scene after the credits, and offer, accept or decline a crossover. NPC studios use the same actions. |
| **Productions** | A project knows its franchise. Its parts can be characters. A crossover cannot be greenlit without a permission. |
| **Cinemas** | Fatigue is counted per market when bookings open. The verdict after the run moves the standing. |
| **Merchandise** | Products of a well-liked series sell better. |
| **Franchises page** | Your Franchises, Industry, Crossovers; dialogs to found, plan, start, drop, ask and sign. |
| **Other screens** | The character of each part and who played it last (Productions), a warning in the release dialog, the scene after the credits, a Character column on film and talent profiles, next steps on Home, mail and calendar names. |
| **Read models** | `franchises`, `franchise_films`, `franchise_characters`, `franchise_parts`, `franchise_phases`, `franchise_history`, `franchise_candidates`, `crossover_talks`. |
| **Bridge** | `get_franchise_outlook(project_id, franchise_id, release_at)`, `get_crossover_quote(film_id)`; the catalogue lists the limits and costs. |

## 2. Faults found while building, and fixed

| Fault | Effect | Fix |
|---|---|---|
| Rivals refused every studio with a reputation below 15. | A new player could not make a crossover at all, and was not told when that would change. | Nobody is refused for reputation. A little-known studio pays up to 30% more. |
| A reboot grew out of the newest film. | A plan for a sequel could no longer be dropped once a reboot was planned. | A reboot follows the first film. |
| Lists were wider than their panel at 130%. | They had to be scrolled sideways. | Fewer and narrower columns, with a check for all three tabs at 100% and 130%. |
| The poster in the list differed from the one beside it. | One franchise seemed to have two posters. | Both now use the title of the first film. |
| Standing was rounded in the list only. | 46.5 in one place, 47 in the other. | One decimal in both. |

## 3. Verification (2026-12-23)

| Suite | Windows x86_64 | Pixel 7 (ARM64) |
|---|---|---|
| FR (franchises), new | **14/14** | **14/14** |
| AR (the other four rights) | **14/14** | **14/14** |
| OT (streaming) | **15/15** | **15/15** |
| CR (career) | **28/28** | **28/28** |
| ST (studio) | **17/17** | **17/17** |
| RL (release) | **17/17** | **17/17** |
| PF (premium formats) | **12/12** | **12/12** |
| AW (awards) | **10/10** | **10/10** |
| Godot smoke | **72/72** | **72/72** |

- **Goldens:** created `a75574b622645478`, one year `5dcbd0c2a3aab15e`. Identical on both.
- **Timing:** with the studio suite running alone, a day took 14.9 ms (95th percentile) on Windows and 23.1 ms on the Pixel 7. The slowest month took 0.58 s and 0.78 s, against a budget of 5 s. Straight after 12 minutes of full load the hot phone needed 35.2 ms for a day and 0.88 s for the slowest month.
- **Phone app:** run under `com.greenlight.game.t2smoke`, 76 s, screenshots at 2400 × 1080, then uninstalled.
- **Changed test inputs:** the award tests AW-005 and AW-008 need a world whose busiest market has at least three films in its first season. The new rules change which films rivals make, so these tests now start from seed 42 (four films) instead of 53 (two). In 52 worlds the average did not change (1.5 films).
- **Limits of the long tests:** FR-013 and FR-014 play 42 months. In the second world only three films of a series finished their run in that time, which is also the least the test accepts.
- **Not run:** the T1 foundation suites and the timing benchmarks. This work does not change that code.

### Franchise suite

| Test | Checks |
|---|---|
| FR-001 | Series from before the career, named after their first film. Reopening adds nothing. |
| FR-002 | Fatigue, standing, merchandise, scene and crossover price rules. |
| FR-003 | A schema 10 save upgrades with every title kept and finds its old series. |
| FR-004 | Founding a franchise, characters and phases. A remake starts none. |
| FR-005 | Plans cost nothing, keep the order of the story and can be dropped. |
| FR-006 | A plan becomes a project with its characters, and back when it is cancelled. |
| FR-007 | Audiences know the world, miss a replaced lead and wait for a promised film. |
| FR-008 | A sequel too soon: fatigue, the verdict, permanent credits, a scene after the credits. |
| FR-009 | Crossovers need permission: offers, fees, use, refusal, silence, and rivals who ask. |
| FR-010 | A permission runs out. |
| FR-011 | Read models, and what rivals keep to themselves. |
| FR-012 | Daily steps, one long jump and a reopened save give the same world. |
| FR-013, FR-014 | Two worlds of NPC studios build series for 42 months. |

### New smoke checks

| Check | Covers |
|---|---|
| GD-T6-029 | The page explains itself and lists the series of other studios. Their secret plans stay private. |
| GD-T6-030 | A franchise is founded around a finished film. Its lead is on record as the hero. |
| GD-T6-031 | Films are planned at no cost, in the order of the story. Dropping an announced one costs the standing that the question names. |
| GD-T6-032 | A planned film starts as a project. The cast list says who played the part before. |
| GD-T6-033 | A low crossover offer is answered with a price, and signing pays exactly that. |
| GD-T6-034 | The scene after the credits costs what the dialog shows. |
| GD-T6-035 | The release dialog warns about tired audiences. After its run the sequel moves the standing. |
| GD-T6-036 | Mail and Home open the page, the calendar names every event, and everything fits at both sizes. |

## 4. Open items

See ADR 0014. The main ones are approval of the numbers and the price of a crossover for a small studio.
