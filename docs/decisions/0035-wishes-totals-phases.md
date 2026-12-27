# ADR 0035 — A wishlist, the total collection, phases of a franchise, and shares only in sequels (provisional)

- **Status:** Accepted for development. Every number is **provisional** and waits for the owner's approval. Decided by the owner (2026-12-27): people can be put on a wishlist and get offers for the player's films; a film has one total for all countries together; films of a franchise can mix genres; phases can be announced; **nobody asks for a share of a first film, only big stars do, and only in films of a franchise that go on from another.**
- **Date:** 2026-12-27
- **Where:** `engine/src/application/career/talent_wishes.{h,cpp}`, `film_collections.{h,cpp}`, `franchise_phases.{h,cpp}`, `film_shares.{h,cpp}`, `franchises.{h,cpp}`, migration `026_wishes_totals_phases.sql`, `game/scripts/career/talent_page.gd`, `phase_show.gd`, `franchises_page.gd`, `box_office_page.gd`.
- **Asked for by the owner:** "i want the talents can be wishlisted and offer for our movies", "total gross in all countries like total collection", "in franchise also genre mixing", "announcing the phase kind things", "at first actor didn't ask shares, for the franchise movie or sequel only if they were that big stars they ask shares".

## Context

Good people were found, forgotten and searched for again. A film's earnings were shown country by country, each in its own money, and pages showed the home country only. Phases were a word beside a planned film and did nothing. The genre of a planned film could not be mixed or changed. Famous people asked for a share in any film (ADR 0032), also in the first one of a studio nobody knew.

## Decision

### 1. The wishlist

1. A studio can note down up to 100 people. The list was a tab on the Talent page and has had a page of its own since T7.11 (ADR 0036). People get on it from the Talent page, from their profile, or with the star on the casting page.
2. It shows what everybody may know: fame now and on the day they were added, films, what they ask today, and until when they work elsewhere. Craft and ambition stay hidden.
3. It shows the open parts of the studio's own films that suit somebody. **Offer…** leads to the casting page with that person open. The offer itself is an ordinary one.
4. A letter comes when somebody on the list is free again, and when somebody is about to stop working.
5. **The list changes nothing in the world.** Nobody knows about it, and nobody asks for more because of it.

### 2. The total collection

1. The total of a film is what it sold in all countries together, tickets with tax, in the money of the player's country and in dollars.
2. **When a run ends, it is added up once, at the exchange rates of that day.** This figure never changes again, so an old film does not earn more because a currency moved. A run that is still on counts at the rates of today.
3. Films from before the career have one country, and count at the rates of the first day.
4. A film that comes back to cinemas adds a second run. The total holds all runs.
5. It is on every page that shows what films earn: Box Office (a list of its own, "All Countries"), Your Releases, the film's page, Film Library, Back Catalogue, Franchises, filmographies and companies. The page of a run also shows which countries the money came from.

The money that reaches the studio is another figure and did not change. It is in Finances.

### 3. Genres in a franchise

A planned film has one genre or two, by the rules of ADR 0034. Title, genres and phase can be changed until the film is started. After a film was announced its title stays, because people know it.

### 4. Phases

1. A phase holds 2 to 8 films of one franchise. The player plans them, then announces all of them at once. Each film gets a quarter of a year, at least 270 days and at most 10 years ahead. A film cannot come before the one it follows.
2. The announcement is an evening on a stage, a story in the news and a letter. It can be watched again.
3. **People look forward to every film of an announced phase:** 1.5 points of anticipation more than to a film announced alone.
4. **A promise binds.** The quarters cannot be changed. A film may open early. One that opens more than 180 days after the end of its quarter loses 4 points of anticipation. The release page says so before a date is chosen. Dropping a film costs standing, as for every announced film.
5. A phase is over when its last film was shown or dropped. When every film came as promised, the franchise gains 2 points of standing.
6. **Rivals announce phases too.** A rival whose series has two films and at least 65 points of standing makes a whole phase of its next film in 35 of 100 cases. It starts each film at most 540 days before its quarter, and a film that is ready early waits for the quarter.

### 5. Shares

This replaces parts of ADR 0032:

| | Before | Now |
|---|---|---|
| In which films | every film | only in films that go on from another: sequels, prequels, spin-offs, crossovers and reboots |
| Who | fame of at least 60 | fame of at least 70 |
| From the first day | fame of at least 85 | the same |
| How many ask | 30 of 100, and up to 40 more for the ambitious | the same, and 20 more for those who were in the series before |

- In a first film people with a name can still answer an offer with another **fee**.
- The limit of 5% for all shares of a film stays. A studio still never offers a share by itself.
- Rivals follow the same rules.

## Why not

- **No bonus for being on the list.** The list helps the player to remember, not to win.
- **No offer without a part.** A contract needs dates, and dates come from a film. An option on somebody's time is a deal of its own and waits for the owner.
- **No total at the rates of today for old films.** Records would move every month without a ticket being sold.
- **No changing of quarters.** Then a promise would cost nothing and mean nothing.
- **No penalty for early films.** Nobody complains that a film they wait for comes sooner.

## What stays the same

- Films and contracts from before this version keep their terms, shares included.
- What cinemas, distributors and studios get of a ticket did not change.
- The share of disasters and of films over $1 billion is the owner's decision. It was measured before and after (report T7.10).
