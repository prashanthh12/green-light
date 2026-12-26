# T7.6 — Casts of any size

## Overview

The player chooses how many people direct and act in a film: one or two directors, one to four leads, and up to eight supporting parts. Before, it was always one, two and two. The rules and their reasons are in ADR 0031. **All numbers are provisional.**

## 1. What was built

| Part | What it does |
|---|---|
| **Productions page** | "Add Second Director", "Add Lead" and "Add Supporting Part" right under the cast, and "Remove" on every open part that is not needed. |
| **Fame of the names** | A line under the cast says how famous its names are together at home, and how much of that comes from the extra stars. |
| **Audience** | Every extra star makes a few more people hear about the film, each one less than the one before. |
| **Quality** | Follows how good people are. A second director or a fifth actor makes a film neither better nor worse by being there. |
| **Rival studios** | Larger films get larger casts. A large cast costs a rival about as much in all as a usual one. |
| **Sequels** | Start with the parts their characters had. |
| **Credits** | All directors of a film are named on every page, "A & B". |
| **Save format** | Schema 23. Older careers open as before; their planned films can grow and shrink. |

## 2. Decided on the way

- **Two supporting actors add no fame, as before.** Otherwise every film with the usual cast would suddenly pull more people, in old careers too. Fame starts with the third one.
- **Large casts must not make films dearer for rivals.** The leads of a film share what two were paid. With full pay for each of them, a film with four leads could spend its whole budget on them.
- **Rivals seldom use two directors.** Directors are few: in a tiny world ten of them work for all studios.

## 3. Verification (2026-12-26)

| Suite | Windows x86_64 | Pixel 7 (ARM64) |
|---|---|---|
| CT (cast size), new | 10/10 | 10/10 |
| All other career suites | 306/306 | 306/306 |
| Godot smoke, seeds 5, 7, 11, 3, 21 and 1 | 134/134 in four of them (see below) | 137/137 (seed 5) |

- **The phone** was tested together with T7.7, so its page checks include three for film shares.
- **A new world** is the same as before in every table, except for the new rule and the version of the save.
- **Goldens** (CR-025) are new: created `10f7cbb44a24e4e5`, one year `85240d15cdcea173`. Rivals choose other casts, so everything after the first day goes its own way.
- **Pages** were looked at on pictures at 100% and 130%.

### The industry before and after

Five worlds of the usual size, five years each, with the same seeds:

| | Before | After |
|---|---|---|
| Films with a greenlight | 1,471 | 1,495 |
| Disasters | 25.2% | 26.7% |
| Flops | 29.8% | 27.1% |
| Hits | 18.6% | 19.8% |
| Blockbusters | 8.9% | 9.2% |
| Films from micro to mega | 17 / 28 / 34 / 12 / 5 / 3% | 17 / 28 / 33 / 13 / 6 / 3% |
| Days from the idea to the greenlight | 141 | 142 |

Three large worlds, compared after six years:

| | Before | After |
|---|---|---|
| Films with a greenlight | 2,109 | 2,107 |
| Disasters | 30.0% | 29.0% |
| Flops | 25.1% | 25.8% |
| Hits | 18.8% | 17.6% |
| Blockbusters | 7.9% | 8.8% |
| Studios that closed | 8 | 15 |

The success of films is nearly the same. More studios closed, which can be chance with so few. The long comparison in the report of T7.7 looks at this again.

### Two seeds with failed checks

- **Seed 5:** one check expected that a cinema runs out of seats in exactly this world. The world is another one now, and that did not happen. Nothing was wrong with the game.
- **Seed 7:** the career stopped because of an older bug with two loans. It was repaired with T7.7, and its report describes it.

### New tests

| Test | Checks |
|---|---|
| CT-001 | What the names of a team pull: the usual cast as before, every further star less than the one before, never above 100. |
| CT-002 | Adding and removing parts, the limits, and every refusal: signed, offered, needed, another studio's film, after the greenlight. |
| CT-003 | A film with two directors, four leads and eight supporting actors: credits, all 45 instalments, quality from the averages. |
| CT-004 | A film with one actor. |
| CT-005 | One, two and three more stars: more people wait for the film, by exactly what the rule says. |
| CT-006 | 500 days of rivals: casts within the limits of each size, and no more pay in all. |
| CT-007 | A sequel starts with all the parts its characters need; a removed part frees its character. |
| CT-008 | A save of schema 22: films are as famous as they were, a planned film can grow and shrink. |
| CT-009 | The same orders give the same world, in steps of 7 or 60 days; an order that arrives twice counts once. |
| CT-010 | The pages: parts in the order of the credits, both directors by name. |
| GD-T7-027 to GD-T7-029 | The buttons, their limits, removing, a third lead from the usual dialog, at 100% and 130%. |

Some older tests looked at one particular world, which is another one now. They were made to hold in any world: ST-006, LC-008, PB-004, EC-011 and EC-012.
