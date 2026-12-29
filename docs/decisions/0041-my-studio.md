# ADR 0041 — My Studio: one page for everything that belongs to the player's studio

- **Status:** Accepted for development. The goals, their targets, the limits for badges and the look of the page are **provisional** and wait for the owner's approval.
- **Date:** 2026-12-29
- **Where:** `engine/src/application/career/my_studio.{h,cpp}` (`t7-studio-1`), `engine/src/persistence/career/career_queries.{h,cpp}`, `engine/src/bridge/greenlight_career.{h,cpp}`, `game/scripts/career/my_studio_page.gd`, `game/scripts/career/country_takings.gd`, `game/components/`. No migration; saves stay at schema 30.
- **Asked for by the owner:** "want to build your studio and films,achivements of films,box office,rights and all things of my studios,rank of my studio things i want build lke that".

## 1. One place

1. "My Studio" stands right after Home. The picture of the studio at the top left and the studio's own company profile lead there too.
2. It has six tabs: Overview, Films, Rank, Achievements, Box Office, Rights.
3. It shows and leads on. Selling, making and paying stay on the pages where they already are, so that nothing can be done in two ways.
4. Before the first film every tab says what will stand there and has a button to begin.

## 2. The rank

1. All active studios are compared by eight measures: total collection, this year, tickets sold, biggest film, films, audience score, prizes and reputation.
2. Every figure is public. The page knows nothing about a rival that the player could not read elsewhere.
3. Studios with the same figure share a place. Whoever has nothing yet has no place: otherwise every studio would be the first by prizes on the first day. A place by audience score needs three films with a score, so that one lucky film is not the best studio of the world.
4. The yearly place stays what it was: the place by ticket sales when the books of the year are closed.

## 3. Badges of films

A badge is worked out from public facts, for the films of every studio alike.

| Badge | When |
|---|---|
| Hit, Blockbuster | The verdict when the run is over |
| Club | 100 million, 250 million, 500 million, 1 billion or 2 billion dollars in all countries |
| Place of its year, of all time | Among the ten best by total collection, once there are enough films to compare with |
| Prizes, Best film prize | Won at awards and festivals |
| Records | Box office records |
| Loved by audiences | Audience score of 80 or more |
| Praised by critics | 75 or more from the critics |
| Sold in advance | A million tickets or more before the first day |
| Back in cinemas | It returned |

## 4. Achievements

1. There are 25 goals in five groups: films, box office, awards, rank and reputation, rights and companies. Each has several levels, 117 in all (fewer where a world has fewer countries than the last levels ask for).
2. A level says on which day it was reached and with which film. A film that is still in cinemas can reach a level before its day is written down.
3. Money is counted in dollars, at the rate of the day, so that a goal is as far away in India as in the United States.
4. **Goals bring nothing:** no money, no reputation, no advantage. They tell the story of the studio.
5. Rivals have no goals. The rule that rivals live by the same rules is not touched, because goals change nothing in the game.
6. A place of a year counts for a goal only in the better half of the table. In a world of seven studios the last one would be "among the ten best" otherwise.
7. The targets follow from two worlds after six years. A typical studio had collected 700 million dollars there, one film in ten more than 300 million, and one in twenty about 590 million. The first level of a goal is meant for the first films, the last one for a long career.

## 5. Nothing is stored

1. The report is worked out from what the career already knows, every time it is asked for. A save from an older version has its whole history at once.
2. Looking changes nothing: the same career has the same fingerprint before and after.
3. After time has moved on, the game looks for newly reached levels and says so in one sentence. A number stays beside "My Studio" until the page is opened. Where a studio has made hundreds of films a look takes longer; there it happens once a year.

## Why not

- **No rewards for goals.** They would become the thing to play for, and rivals would need them too.
- **No table of achievements in the save.** It could contradict the career, and older saves would begin empty.
- **No single score for a studio.** Any formula would hide what it is made of. The player chooses the measure.
- **No secret goals.** Everything that can be reached can be read.

## Open for the owner

- The goals, their targets and names, the limits for badges and the look of the page.
- Whether goals should ever bring something. That would be a new decision, because it touches the balance and the rule about rivals.
