# T7.15 — The pages of a film

## Overview

The owner asked: "make the visuals better of this game specially Creating movie, Casting, and Releasing should be displayed and film profile".

These pages were forms and tables. They now show the film itself. No rule of the game, no number and no save has changed; everything on the pages comes from the same answers of the engine as before.

## 1. What was built

| Part | What it does |
|---|---|
| **One way through the making** | Seven steps, from the idea to the cinemas, stand at the head of every page about a film of one's own. |
| **The film's picture** | The head of each page shows the poster, the title and the picture of the film behind them. |
| **New Film** | The poster changes while one types and chooses. Genres are chosen on a wall of pictures. "Taste at home" shows how much people at home like the mix. Each character is a card with an outline of a woman, a man or either. |
| **Faces** | Everybody has a headshot, drawn from who they are. It is the same everywhere and gets older with them. Hardly any two people look alike. |
| **Casting** | The parts show who has them, and how many are filled. People are cards with a headshot, fame, what audiences think of them, and their fee. |
| **Plan Release** | A page instead of a window. A calendar shows the coming Fridays and how many films open at home on each; amber ones are of the same genre. A map of the world shows where the film opens; a press on a country opens there or leaves it out. Below, each country says what its distributor expects. |
| **Film profile** | The scores of audiences and critics as rings, headshots of cast and crew that lead to their profiles, and a map of where the money came from. |
| **Home and first steps** | "Plan Release" leads straight to the page. |

The pictures are drawn by the game itself. No picture file was added.

## 2. Found on the way

- **Casting could not get narrower again.** Its wide form needed more room than the point at which it changed to the narrow one. When the interface was made larger, the page stayed too wide (GD-T7-041, GD-T7-047).
- **Long text on New Film held the page open** in the same way at 130% (GD-T7-052).
- **"a English dub"** in the release plan is now "an English dub".
- **A bar without a meaning.** Some distributors take any film. The bar that compares the forecast with what they need looked nearly full there; it is left out now.
- **Test runs with pictures stood still for minutes.** It looked as if days no longer passed, but the engine had finished: the save of a run that never went on held every command. The run waited for its window to draw a frame, and a minimised window draws none. The run now draws the picture itself. The game never waited like this: the same 19 countries take 16 seconds in a window, minimised or not.

## 3. Tests

The tests of the old window now ask the page the same questions. New are:

| Test | Checks |
|---|---|
| GD-T7-061 | The calendar counts the films of every Friday as the engine does, each light on the map says what its distributor answers, and a press on a country opens or leaves it |
| GD-T7-062 | Of 400 people at least 396 look different; a headshot stays the same and gets older |
| GD-T7-063 | The profile of a film has a headshot for everybody who made it; each opens that person and leads back |
| GD-T7-064 | Only in runs with pictures: they go on when the window is minimised, and a picture shows the page of that moment |

GD-T7-059 and GD-T7-060 belong to T7.14.

Results on Windows, together with T7.14: 168/168 page checks in the worlds 3, 5 and 7 without a window. Before the two were brought together, the parts about films also passed in world 11, and world 5 ran in a window with pictures, 165/165, before GD-T7-063 was added. T1.8: 10/10. The engine was not changed, so its own tests were not run again.

## 4. Open

- The look awaits the owner's approval.
- The Pixel 7 has not shown these pages yet.
