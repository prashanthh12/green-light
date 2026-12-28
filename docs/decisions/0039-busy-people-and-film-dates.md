# ADR 0039 — A film waits for busy people, and signed people wait for the film (provisional)

- **Status:** Accepted for development. Every number is **provisional** and waits for the owner's approval.
- **Date:** 2026-12-28
- **Where:** `engine/src/application/career/film_dates.{h,cpp}`, `studio_operations.cpp`, `studio_ai.cpp`, `casting_desk.{h,cpp}`, `talent_wishes.{h,cpp}`, `media.cpp`, `game/scripts/career/casting_page.gd`, `productions_page.gd`, `wishlist_page.gd`. No migration.
- **Asked for by the owner:** "in movie casting some talents cant be hire because they always shows actors busy and fix that glitchs", and on the cause: "once i sign them im start the green light later after signing".
- **Replaces:** "Schedule at greenlight" and the refusal of overlapping offers in ADR 0006 (section 4), and the hiding of busy people in ADR 0034.

## Context

Nobody works on two films at once. Two parts of that rule did not fit together:

1. **Busy was a hard no.** An offer was refused if somebody had other work on the days the film was planned for, even if they were free a week later. Popular people are booked again before their film is over. In the owner's career, directors were out of reach in 45% to 81% of all months, and 49 of 313 of them for three years without a break.
2. **Signing kept the wrong days free.** The days of a contract were set when somebody signed. If the green light came later, those days passed, and nobody noticed. Other studios booked the people, although they had a contract and had been paid a first part of their fee. The film then could not begin: the green light waited 120 days at most, and by then somebody else was booked again.

## Decision

### 1. Somebody busy can be asked

1. An offer to somebody who works on another film is for the first days when they **and everybody who has signed** are free. The whole film then starts on that day.
2. A film waits a year at most, counted from today. Whoever is booked for longer cannot be asked.
3. The day is named before the offer is made: on the casting page, on the wishlist and on a profile.
4. An offer moves nothing. The film moves when the person signs, and a letter says to which day.
5. If the answer comes and the person can only start more than 30 days later than they were asked for, because they took other work meanwhile, they decline. A film is never moved further than the player agreed to.
6. This holds until the green light. After it the days of a film are settled, and only somebody who is free on them can still join (camera, editor).

### 2. Whoever has signed waits for the film

1. There is one plan for the whole film. With every signature all contracts get the days that belong to it.
2. When the planned day passes without a green light, the plan moves four weeks on, with everybody's days. Nobody else can take them. This goes on for as long as the film is being prepared.
3. If somebody has other work then, the plan moves to the first day when all are free, and the player gets a letter. This also frees films in careers from before that were stuck.

### 3. The green light

1. It can be given at any time once the script and the three needed people are there. Pre-production begins at once and lasts until everybody is free, a year at most (before: 120 days).
2. The film's page and the question before the green light say who the film waits for, and when the cameras roll.

### 4. Rivals

Rivals have the same rules: their signed people wait for them too. By their own choice they ask only people who are free, and give the green light only when the wait is 120 days or shorter, as before.

## Numbers

| Name | Value | Meaning |
|---|---|---|
| `kFilmWaitsDays` | 365 days | The longest a film waits for its people |
| `kLaterThanAskedDays` | 30 days | How much later than asked somebody still signs |
| `kHeldDays` | 28 days | How far the plan moves when its day has passed |
| `kRivalWaitsDays` | 120 days | The longest wait a rival chooses |
| `kWaitMeritPerDay`, `kWaitMostMerit` | 10 a day, 2,000 at most (of 10,000) | What waiting takes from the place in the list "Best fit" |

## Why not

- **No pause between two films.** It would make people free more often, but only for whoever asks on the right day, and it would slow down every studio.
- **No buying somebody out of another film.** It would take people away from rivals in the middle of their work. It may come later as a feature of its own.
- **No end to the waiting of signed people.** They have a contract and have been paid a first part of it. Whether they should lose patience some day is open (see below).
- **No overlapping work** for actors, directors, camera and editors. Writers and music directors could always do several films.

## Open for the owner

- Should people who have signed leave some day if the film never begins, or ask for more money?
- Should the player be able to let somebody go, for instance the one person everybody waits for?
