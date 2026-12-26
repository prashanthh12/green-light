# ADR 0031 — Cast size the player chooses (provisional)

- **Status:** Accepted for development. Every number is **provisional** and waits for the owner's approval.
- **Date:** 2026-12-26
- **Where:** `engine/src/application/career/cast_size.{h,cpp}`, `studio_operations.{h,cpp}`, `studio_ai.cpp`, migration `023_cast_size.sql`, `game/scripts/career/productions_page.gd`.
- **Asked for by the owner:** "for a film not only 2 lead 2 support we can have multiple, directors and lead can ask some box office share". The shares are a step of their own (ADR 0032).

## Context

Every film had one director, two leads and two supporting parts. Nobody could make a film with one actor or with a large ensemble.

## Decision

| Part | Before | Now | Needed for a greenlight |
|---|---|---|---|
| Directors | 1 | 1 to 2 | the first |
| Leads | 2 | 1 to 4 | the first |
| Supporting parts | 2 | 0 to 8 | none |

1. **A new film starts as before**, with one director, two leads and two supporting parts. Until the greenlight its studio adds or removes parts. A part somebody has signed for, or has an offer for, cannot be removed.
2. **An open part costs nothing and does no harm.** The film is made without it.
3. **Quality depends on how good people are, not on how many.** Two directors count as their average. The first lead counts twice, every other lead once. Supporting actors count as their average.
4. **More stars make more people hear about a film.** The first director and the first two leads count as before, as their average fame. Every other name adds a part of its own fame, the most famous first: 12%, 7%, 4%, 3%, 2%, then 1% each. A supporting actor counts there with 40% of their fame, and the two most famous supporting actors add nothing, so a cast of the usual size pulls exactly as many people as before.
5. **The price is money and time.** Everybody asks for a fee of their own, and everybody has to be free on the same dates.
6. **Rival studios use the same parts.** They choose the size of a cast when they start a film:

| Size of the film | 1 / 2 / 3 / 4 leads (%) | Supporting parts |
|---|---|---|
| Micro | 30 / 55 / 12 / 3 | 0 to 3 |
| Low | 28 / 55 / 13 / 4 | 1 to 3 |
| Mid | 18 / 57 / 18 / 7 | 1 to 4 |
| High | 10 / 55 / 24 / 11 | 2 to 5 |
| Tentpole | 6 / 46 / 30 / 18 | 2 to 6 |
| Mega | 4 / 40 / 32 / 24 | 3 to 8 |

   Four films in a hundred have two directors. A rival pays a large cast about as much in all as a usual one: what it pays one person at most falls with the number of people.
7. **A sequel starts with the parts its characters had** in the film before.

## Why not

- **No bonus for quality from a large cast.** Otherwise eight cheap actors would make every film better.
- **No penalty for a small cast.** A film with one actor can be as good as any other.
- **Directors are few.** In a large world there are about a hundred for 140 films a year. That is why rivals seldom use two.

## What stays the same

- Fees, answers to offers, dates and instalments.
- Films of finished careers and of careers begun before: a cast of the usual size counts as it always did.
- The share of films that lose a lot of money and of films over $1 billion is the owner's decision. It was measured before and after (report T7.6).
