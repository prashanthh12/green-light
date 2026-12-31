# THE GREENLIGHT
## Game Design Document — v1.0 (working draft)

> Every masterpiece begins with a decision.

**Genre:** Interactive 2D cinema management and business simulation  
**Platforms:** Desktop and landscape mobile  
**Initial target:** Windows and Android (proposed)  
**Game mode:** Offline-first single-player (proposed)  
**Status:** Pre-development; no gameplay implementation completed.

## 1. Vision and design pillars

The player establishes and manages a film production house in a living global cinema industry. The objective is to create movies, build professional relationships, manage financial risk and establish a lasting cinematic legacy. The game has no mandatory victory condition; the player defines their ambitions.

- **Living world:** Other studios, talent, distributors, exhibitors and streaming companies act independently, using the same underlying gameplay and financial rules as the player.
- **Creative and commercial freedom:** Produce independent dramas, regional cinema, global blockbusters, franchises or experimental films.
- **Unpredictable outcomes:** Budget, star power and hype do not guarantee success. Small films may become sleeper blockbusters; expensive films may fail.
- **Realistic money:** budgets, pay and marketing follow the real film business, from micro films to mega films of about $300 million. The greatest hits can gross billions of dollars (ADR 0019, provisional numbers).
- **Honest ratings:** critics, audiences and juries use the whole scale. A typical film gets about 50 of 100, a bad one 20 or less, and only the very best get 90 or more (ADR 0020, provisional numbers).
- **Meaningful interaction:** Meetings, counteroffers, news, public announcements, live bookings, awards and decisions are gameplay, not decorative reports.
- **Collaboration:** No permanently assigned rival studios. Companies may collaborate on one project and compete for audiences or limited screening capacity on another.
- **Persistent legacy:** Movies, careers, financial results, awards and records remain in the world after release.

## 2. Career creation

Main menu: New Career, Continue, Load Career, Settings, Cinema Database and Exit (desktop). Load Career also goes back to earlier versions of a career, which the game keeps by itself, and deletes careers (T7.5, ADR 0030). Settings and Help open from here and from inside a career; a card on Home leads through the first film (T7.8, ADR 0033). Database editor is a future option.

New career flow:
1. Select production-house country and operating currency. Countries, continents, currencies, exchange rates and numbers of cinema screens are real; people and companies are invented (ADR 0017, 0018, 0023). Any of the nineteen countries can be home.
2. Enter studio name and founder details; select or create a logo.
3. Choose starting capital (presets or custom amount proposed).
4. Choose start year, database options and difficulty (proposed; rules pending).
5. Review setup and generate a seeded world: real countries with invented people, companies and films.
6. Enter studio headquarters and receive initial opportunities.

A studio's country determines its home market, not a restriction on where it can produce or release films. Store monetary amounts in their transaction currencies; reporting currency conversion must not alter historical cash flows.

## 3. Living cinema world

Each new career generates an internally consistent industry with established companies, actors, directors, writers, technicians, distributors, exhibitors, technology partners, OTT platforms, historical films, records, franchises and ongoing projects. Historical generation is a proposed extension of the confirmed autonomous world.

Companies have finances, reputation, capacity, preferences, relationships and independent strategies. They develop scripts, negotiate contracts, produce films, market them, release them, license streaming rights, form partnerships, build franchises and arrange re-releases without player involvement. They may expand or fail. The player can inspect publicly known projects, not confidential budgets or contracts unless disclosed or directly involved.

Implemented in T6.7 with provisional rules (ADR 0021): newcomers replace those who retire, a rival studio without money for a year closes, new ones open, and every New Year the books of the past year are closed with a place for each studio. The player's studio never closes until the owner decides how a career can end.

World generation must respect chronology, ages, debut dates, company founding dates, ownership, filmographies and franchise continuity. A deterministic seed is proposed for reproducibility.

## 4. Calendar and time

Time advances by player-controlled in-game intervals, not real-world elapsed time (proposed). Allow day/week/month advancement and finer release-day intervals. Process intervening events in chronological order; pause for important decisions according to preferences. Routine activities continue automatically as simulation time advances.

Proposed cadence: hourly booking and live release updates; daily project progress and box office; weekly demand and business review; monthly economic and operating accounts; yearly ageing, historical summaries and selected awards. Actual events occur on their scheduled dates rather than being forced into these intervals.

## 5. Economy and financial management

Each market has population, cinema demand, income, inflation, ticket prices, screen capacity, exchange rates, taxes, OTT adoption and technology availability. Markets evolve over time. Studio accounts track cash, committed costs, receivables, liabilities, production spending, marketing and contractual revenues. Separate cash received, accrued earnings, gross revenue and profit. Model local currency settlements and conversion consistently.

Implemented in T6.7 with provisional rules (ADR 0021): population grows at a rate for each country, cinema-going grows, holds or shrinks for some years at a time within limits, inflation and demand return to the country's own level, that level of inflation slowly nears 3% (T7.1, provisional), and cinemas build or close screens. Income, taxes and technology availability are not modelled.

Implemented in T6.9 with provisional rules (ADR 0023): a normal world has nineteen countries with their real number of cinema screens, 198,168 of about 220,000 in the world. No single film gets all of them: at most half of a chain's standard screens. People ask for what the cinemas of their country can pay, and countries differ in how much they like films from abroad.

Financing, loans, investor agreements and co-productions are proposed options. Co-production contracts distinguish funding contribution, ownership, IP rights, profit shares, creative authority, credits and decision rights. Never assume equal ownership just because two studios contribute equally.

## 6. Talent and careers

Actors, directors, writers and technicians have independent careers and availability. Suggested attributes include acting or craft skill, genre suitability, market-specific popularity, professionalism, ambition, remuneration, creative preferences, reliability, relationships and hidden potential. Talent can accept or reject projects based on story, role, fee, schedule and personal preferences. Everybody is a woman or a man, and at home in one to three genres; a part in front of the camera is written for a woman, a man or anyone (ADR 0036). The player keeps a wishlist of people, on a page of its own (ADR 0035).

Auditions, screen tests and chemistry reports help evaluate candidates without revealing exact hidden outcomes. Contracts may include fees, instalments, profit participation, billing, dates, creative approval and multi-film options. Scheduling conflicts must be respected. Newcomers can become stars; veterans can decline, retire or change professions. Implemented in T6.7 with provisional rules (ADR 0021): people learn and fade, stars announce a year ahead that they will stop, and what is signed is always finished. A return from retirement is not built. Filmographies and awards update from actual simulated events.

## 7. Movie development and greenlight

Projects originate from studio concepts, writer scripts, director narrations, actor proposals, adaptations, sequels or commissioned originals. Remakes are not part of the game (owner's decision, T7.2). Directors may independently develop a screenplay and approach multiple studios. The player can request a narration, review a script, negotiate terms, request revisions, approve development or decline. A declined project can succeed elsewhere.

**A new film (owner's decision, T7.9):** the player chooses a title, one genre or a mix of two, and how many people direct and act, and names the characters. **There is no budget to choose.** What a film costs follows from how it is made: crew, sets, places and days of shooting, planned before the green light. The game shows at every step how large the film is, from tiny to giant, and what such films usually cost.

Project record: working title, concept, one or two genres, language, intended audience, script status, director, roles and characters, how it is made and what that costs, schedule, rights and creative goals. Script quality is uncertain; reports represent estimates, not guaranteed outcomes. Greenlight commits approved funds and moves the project toward pre-production.

## 8. Movie production lifecycle

| Stage | Key decisions and activities | Exit condition |
|---|---|---|
| Development | Concept, script drafts, how many people direct and act (one or two directors, one to four leads, up to eight supporting parts), the characters, casting, how the film is made and so what it costs, rights | Approved project |
| Pre-production | Supporting cast, crew, locations, sets, rehearsals, equipment, permits, scheduling, budget | Essential readiness checks met |
| Shooting | Scene progress, crew morale, expenses, delays, reshoots, schedule conflicts | Principal photography complete |
| Post-production | Editing, VFX, dubbing, music, sound, colour, mastering, screening, certification | Release-ready version approved |
| Marketing & distribution | Trailer, campaign, exhibitors, distributors, release planning | Required release agreements and deliverables ready |
| Exhibition | Bookings, screenings, reviews, word of mouth, expansion | Run ends or is extended |
| Streaming & legacy | OTT release, settlements, awards, renewals, re-releases | Catalogue remains available |

Activities may overlap: post-production can begin during shooting, marketing can begin before completion, and distribution/OTT negotiations can occur early. The player manages key creative and financial decisions; routine crew activity is automated. Production incidents may include weather, schedule conflicts, overruns, technical failures and delays. Suspension, cancellation or revival are proposed options.

## 9. Marketing, announcements and showcases

Announce projects, casting, titles, first looks, teasers, songs, trailers and release dates. Choose announcement timing and marketing spending by channel and market. Studios can organize showcases with multiple movie or franchise announcements. Leaks and rumours may precede confirmation. Media and fan reactions affect awareness, anticipation, sentiment, expectations and purchase intent; these are distinct metrics. Excess promotion may cause fatigue (proposed). Trailers can help or harm interest. No campaign guarantees success.

Implemented in T6.6 with provisional rules (ADR 0016): showcases with one to eight films, critics' reviews before the opening, weekly talk about each film, and rumours a studio can deny. Fatigue from too much promotion exists only for showcases. Songs and teasers of their own are not built.

## 10. Distribution and exhibition

**Confirmed direction:** No outright theatrical rights purchases and no state-wise rights selling. Producers retain ownership and collaborate with one or more distribution partners on share-based agreements. State-wise analytics remain available. All autonomous studios have the same opportunities.

Distributors have coverage, exhibitor relationships, finances, marketing capability and reputation. They negotiate exhibition, delivery, release dates, additional shows, local promotion and settlement. Exhibitors operate cinemas, screens and showtimes independently and evaluate expected returns. Multiple partners may cover different networks without buying state rights. Avoid duplicate screen and ticket counting; assign each screening to one accountable agreement or an explicit shared settlement allocation.

**Decided by the owner (2026-12-28):** after ticket tax the cinemas keep 45%, the distributor 5% and the studio 50%. It is the same in every week and every country, for the player and for rivals (T7.16, ADR 0040). Options discussed before that, none of which is in the game, were fixed percentages, weekly changes (e.g. 70% first week / 50% second week), performance-linked shares, minimum floors, milestone tiers, peak-demand protection, short renewals, decreasing marginal commissions and mid-run renegotiation. The 70% example was once read as the combined producer/distributor share after ticket taxes, before distributor commission; it was never approved. Do not implement these percentages.

New partners joining successful films, lead distributor coordination, exclusivity scope and expense recovery remain proposed. Contracts must be honoured; amendments require agreement or a pre-agreed adjustment mechanism. Exhibitors and distributors must have viable economics and may refuse terms. Producer earnings continue with movie performance, not a fixed acquisition price.

## 11. Cinema scheduling and screen formats

Exhibitors schedule screenings based on runtime, cleaning intervals, opening hours, technical compatibility, demand and contract commitments. A physical screen can host multiple movies or formats at different times. Capacity is finite; no overlapping shows or duplicate counting.

Support standard 2D, 3D, large-format (IMAX-inspired), premium projection/audio, motion/environmental effects, panoramic formats and specialist film exhibition. Luxury seating is an exhibition attribute, not necessarily a distinct mastering format. Fictional technology companies are proposed for the default world.

Premium workflows may involve specialized cameras, rentals, mastering, conversion, approval and additional costs. Producers can negotiate technology partnerships and premium slots. Limited availability creates release-date trade-offs. Successful smaller films may later receive compatible premium remasters, subject to feasibility and demand. Track format-specific bookings, collections and records. Premium ticket prices are market-dependent; no automatic revenue multiplier or guaranteed benefit. Technology and screen networks evolve over time.

## 12. Release and CineBook

Support regional, domestic, international, staggered, limited, festival and direct-streaming releases; hybrid windows are subject to agreements. Markets have different languages, localization, certification, ticket prices, time zones and release dates. Distribution partners coordinate expansion.

CineBook (working fictional name) is an in-game ticket booking service inspired by real booking platforms. Show interested counts, booking opening time, tickets in the last hour and last 24 hours, cumulative bookings, advance gross, occupancy, sold-out shows, rankings, cancellations, city/country/language/format filters and theatre seat-map previews. Data applies to the player's films and other studios' films. The release centre can advance time through hourly updates and display milestones, reviews and requests for additional shows.

Bookings cannot exceed available seats. A ticket booked in advance is recognized in the appropriate screening's theatrical collection, not counted again as an additional revenue source. Refunds and cancellations adjust records. Seat maps may be generated from aggregate booking counts for performance.

Implemented in T6.8 with provisional rules (ADR 0022): CineBook is a page of its own with rankings of every film on sale, shows and seats of a day, extra shows that each cinema chain grants or refuses, the films of one week side by side, and records of advance sales. The game has no cities, so CineBook lists cinema chains instead of a city filter. Staggered releases, and moving the date of one country, are not built yet.

## 13. Box office and word of mouth

Demand depends on awareness, star power, genre, audience fit, release timing, pricing, accessibility, marketing, competition, reviews and satisfaction. Hidden movie quality is not equal to popularity. After release, audience reactions and recommendations influence future demand. Cinemas can add or reduce future shows within contract limits; international distribution can expand if viable.

Core accounting invariant: gross collection equals the sum of valid screening ticket receipts (excluding separately tracked fees if defined). Net collection deducts applicable ticket taxes. Contractual settlement distributes net receipts among exhibitors, distributors and producers, with any agreed expenses and format fees explicitly accounted for. Recognize revenue once and transfer cash on settlement dates. Exact formula awaits section 10 decisions.

No arbitrary ₹2,000 crore or $3 billion ceiling. High collections must emerge from demand, repeat attendance, ticket prices, market capacity, distribution and time. Support front-loaded hits, steady films, sleeper hits, flops, cult films and international breakouts. Commercial verdicts are based on costs and contractual receipts, not gross alone. Track local, global, original-run and lifetime records; inflation-adjusted and admissions records are proposed.

## 14. OTT and ancillary licensing

Independent streaming platforms have subscribers, markets, content budgets, preferences and acquisition executives. Fictional equivalents inspired by Netflix, Prime Video and Hotstar are proposed. Players initiate or receive offers before or after theatrical release, arrange screenings and negotiate licensing fees, duration, territory, languages, exclusivity, theatrical windows, payment timing and optional performance bonuses. Signed fixed fees remain binding after unexpected theatrical success.

Streaming performance includes views, viewing hours, completion and rankings where data is available. Track country-level popularity and contract-specific bonuses. A theatrical flop can become a streaming success. Contracts expire and may be renewed or sold to other platforms when rights permit. Prevent overlapping incompatible exclusive grants. OTT original commissions are proposed; series and player-owned platforms remain optional. Satellite, music, merchandising and other ancillary rights are possible later systems, separate from theatrical distribution.

## 15. Franchises and cinematic universes

Create a universe with a title, theme, characters, continuity and planned phases. Plan films, sequels, prequels, spin-offs, crossovers and reboots. Planned projects are not automatically funded or greenlit. Track actor versus character identity, casting continuity, rights ownership, story timeline, franchise reputation and audience fatigue. Cameos and post-credit scenes may generate speculation. Other studios independently develop franchises and can collaborate on crossovers where agreements permit.

Implemented in T6.3 with provisional rules (ADR 0014). A crossover with another studio needs its permission for one film, for a fixed fee. Selling a whole franchise is not built. Rumours about sequels came with T6.6.

**Phases (T7.10):** the player plans the films of a phase and announces all of them at once, each for a quarter of a year. People look forward to them, and the promise binds: a film that comes much too late disappoints, and a phase that came as promised makes the franchise a little better liked. Rivals announce phases by the same rules (ADR 0035).

## 16. Movie clashes and historic release days

Multiple movies can release on the same day. Compare advance bookings, available screens, forecasts, audience overlap, format availability and daily collections. Producers can maintain, move or stagger release dates or negotiate additional shows. Multiple movies may succeed; a smaller third film can outperform highly anticipated releases. Record historic combined box office days without assigning permanent rivals.

Records of each market (first day, opening weekend, first run and the busiest day of all cinemas) were added in T6.6. They count tickets, not money (ADR 0016).

## 17. Interactive industry, news and social media

Producer inbox delivers proposals, contract responses, production reports, crises, distributor requests and opportunities. Important decisions can pause time. Meetings support branching dialogue and counteroffers with actual game-state consequences. News and social feeds report announcements, rumours, casting discussions, trailer reactions, records and negotiations. Distinguish verified facts from speculation, private knowledge and public information. Fan polls, interviews and studio PR choices are proposed. Generate news from actual events rather than inventing contradictory world states.

Implemented in T6.6 with provisional rules (ADR 0016). Every story names the record it comes from and is marked as announced, reported or a rumour. A rumour changes no fact and is settled only by what is public. Fan polls and interviews are not built.

## 18. Awards and festivals

Regional, national and international awards and festivals have eligibility rules, dates, categories, submissions and jury or public voting processes. Results depend on performances, film quality, eligibility and relevant preferences; campaigning may affect visibility. Interactive ceremonies feature nominations, winner reveals, music and 2D effects with skip options. Preserve award history and career achievements. Festival premieres may generate acquisitions or publicity. No award is guaranteed by budget or player status.

## 19. Movie library, re-releases and legacy

Maintain permanent movie profiles, original and subsequent release runs, contracts, credits, reviews, awards, box office history and franchise links. Demand may revive through anniversaries, viral scenes, sequels, nostalgia or festival attention. Producers or partners can propose re-releases, restorations, director's cuts, premium versions, new language releases and marathons. Respect existing rights and streaming windows. Track separate run collections and lifetime totals without double counting. Repeat releases may face audience fatigue. No fixed re-release count cap is proposed.

Implemented in T6.5 with provisional rules (ADR 0015). A return to cinemas is a run of its own: the first run keeps its figures and its verdict, and lifetime totals are the sum of all runs. Distributors can propose a return and advance the preparation. Reviews in the press came with T6.6 and are part of a film's profile.

## 20. Studio management and progression

Track studio reputation, balance, active projects, partnerships, catalogue and achievements. Hire creative, casting, production, finance, legal, marketing and distribution staff (proposed). Delegation can automate routine approvals within limits while preserving player control over key decisions. New business opportunities include rights auctions, film markets and co-productions. The player can found visual effects companies, a music label, cinema chains and a streaming platform (asked for by the owner; implemented in T7.4 with provisional rules, ADR 0029): they earn on their own, cost money when they do not, and help the player's films. For every film the player chooses between the own company and others. Rivals cannot found companies; the independent companies of the world work for everybody. Distributors, television channels, film libraries or other studios are a possible future expansion.

## 21. Interface and presentation

Interactive 2D presentation, not purely text. Desktop and mobile share the same gameplay; mobile is landscape. Use responsive layouts, collapsible navigation, readable tables, touch targets, animated counters, charts, seat maps, franchise trees, award scenes, sound and transitions. All important entities should link to their profiles. Provide search, filters, accessible contrast, reduced motion and event skip options (proposed).

Approved Blue Eclipse palette: `#0F0E47`, `#272757`, `#505081`, `#8686AC`. No green UI theme. Exact typography, logo and final screen designs are deferred. Proposed navigation: Home, Inbox, Calendar, Productions, Talent, Industry Productions, Production Houses, Partnerships, Distribution, Exhibitors, CineBook, Box Office, OTT, Franchises, News, Awards, Finances, World and History.

## 22. Technical direction (candidate, not benchmark-proven)

Godot 4 for 2D presentation, GDScript for UI, C++20 for simulation, GDExtension for native integration, SQLite for persistent data, SCons for native builds, Python for tools, Git for version control. Compatibility renderer initially; validate on devices. Separate simulation logic from UI. Use seeded randomness, event scheduling, aggregated audience demand, indexed queries, batch transactions and immutable financial records where appropriate. Keep saves local, with earlier versions of each career beside it (T7.5); export and import work, and cloud sync is a proposed later feature.

A project-specific benchmark must verify Windows and Android native builds, database persistence, long-term simulation correctness, memory, frame times and calendar advancement. Published component benchmarks do not prove whole-game performance. Technical details belong in the TDD.

## 23. First playable milestone

Build a smaller world (proposed: 5 markets, 25 studios, 200 actors, 50 directors, 75 writers, 15 distributors, 20 exhibitors, 5 OTT companies and 500 historical movies). World size is a test configuration, not a final cap. (Since T6.9 this is the "Small" world; a normal one has nineteen countries, ADR 0023.) Complete one end-to-end movie cycle with basic autonomous studios, proposals, contracts, production, marketing, release, bookings, word of mouth, settlement and save/load. Use a simple share-based prototype only after defining or explicitly labeling provisional settlement rules. Add advanced formats, OTT depth, franchises, ceremonies and other interactions incrementally.

Acceptance: the player can create a career, complete a movie, see other studios act independently, observe different outcomes from different choices/seeds, reconcile all financial records, and save/reload without state corruption. Desktop and landscape Android builds must be tested.

## 24. Decision register

| Decision | Status |
|---|---|
| Title: The Greenlight; Blue Eclipse, no green | Confirmed |
| Desktop and landscape mobile; interactive 2D | Confirmed |
| New career world generation; autonomous studios/talent; evolving markets | Confirmed |
| No fixed rival studios; co-production and collaboration | Confirmed; co-productions implemented in T7.19 with provisional numbers (ADR 0042) |
| Full movie lifecycle, international release, re-release | Core direction |
| Cinematic universes, showcases, interactive news/social, awards, clashes | Confirmed feature direction |
| Unpredictable sleeper hits, large global collection potential | Confirmed |
| Hourly booking tracker and OTT negotiations | Confirmed feature direction |
| CineBook: rankings, extra shows, clash comparison, advance-sale records | Implemented with provisional rules (T6.8, ADR 0022); numbers and the name await approval |
| Share-based multi-distributor partnerships; no outright or state-wise rights sale | Confirmed |
| Exact distribution/exhibition settlement and sleeper protection | Deferred / unresolved |
| Streaming licences | Implemented with provisional rules (T6.2, ADR 0012); numbers await approval |
| Television (satellite), music and merchandise rights | Implemented with provisional rules (T6.2, ADR 0013); numbers await approval |
| Franchises, characters and crossovers | Implemented with provisional rules (T6.3, ADR 0014); numbers await approval |
| Re-releases, restored prints, director's cuts, dubs and marathons | Implemented with provisional rules (T6.5, ADR 0015); numbers await approval |
| News, reviews, rumours, talk, showcases, records and milestones | Implemented with provisional rules (T6.6, ADR 0016); numbers await approval |
| Premium screen formats | Implemented with provisional rules (T6.1, ADR 0011); numbers and negotiated premium slots await approval |
| New talent, ageing, retirement, studios that open and close, countries that change | Implemented with provisional rules (T6.7, ADR 0021); numbers await approval |
| Nineteen countries with real cinema screens; a film never gets all screens | Confirmed by the owner (T6.9, ADR 0023); pay, taste and taxes of each country are provisional |
| DOP, music director and editor hired like the cast; visual effects by contract from companies | Implemented with provisional rules (T6.10, ADR 0024); numbers await approval |
| First look poster, teaser, songs and two trailers, each on a day the studio chooses | Approved by the owner; implemented with provisional numbers (T6.11, ADR 0025) |
| Careers of a hundred years: rivals' old details become weekly and yearly sums, the player's studio keeps everything | Implemented with a provisional rule (T7.1, ADR 0026); how long details stay awaits approval |
| Offices and staff every month, bank loans, profit for the owners; rivals borrow, make films of all sizes and close | Asked for by the owner; implemented with provisional numbers (T7.2, ADR 0027) |
| Finances in ten sections: overview, income, expenses, film finances, cash flow, commitments, subsidiaries, transactions, forecast, bank | Asked for by the owner; implemented (T7.3, ADR 0028); the forecast's numbers are provisional |
| Founding a visual effects company, a music label, a cinema chain and a streaming platform; for every film the player chooses between the own company and others | Asked for by the owner; implemented with provisional numbers (T7.4, ADR 0029). Distributors, television channels, libraries and whole studios: open |
| Only the player founds companies; rivals do not | Confirmed by the owner (2026-12-26), as an exception to equal rules for rivals |
| One or two directors, one to four leads and up to eight supporting parts, chosen by the player (T7.6) | Implemented with provisional rules (ADR 0031); numbers await approval |
| Famous directors and leads can ask for a lower fee and a share of what the film earns in cinemas, 5% of a film at most for all together; the player accepts, refuses or answers with new terms; a studio never offers a share by itself (T7.7) | Implemented with provisional rules (ADR 0032); the 5% and who brings up a share are decided, other numbers await approval |
| Nobody asks for a share of a first film; only big stars do, and only in films of a franchise that go on from another (T7.10) | Decided by the owner (2026-12-27); from which fame on is provisional (ADR 0035) |
| Settings, a help text for every page, first steps, sounds the game makes itself, keys and names for screen readers (T7.8) | Implemented (ADR 0033); words, sounds and volumes await approval. Music: open |
| A film mixes one or two genres, its cast is chosen at the start and its characters have names; no budget is chosen, the cost follows from crew, sets, places and days (T7.9) | Decided by the owner (2026-12-26); implemented with provisional numbers (ADR 0034) |
| A wishlist of people with offers from it; one total for all countries together; mixed genres and announced phases in franchises (T7.10) | Asked for by the owner (2026-12-27); implemented with provisional numbers (ADR 0035) |
| Everybody is a woman or a man, parts are written for either or for anyone; everybody specialises in one to three genres and works a little better there; the wishlist is a page of its own (T7.11) | Asked for by the owner (2026-12-27); implemented with provisional numbers (ADR 0036) |
| A film can be dubbed while it is edited, for the languages of other countries, and then sells more tickets there from its first day; how much depends on what a country is used to (T7.13) | Asked for by the owner (2026-12-28); implemented with provisional numbers (ADR 0038) |
| Somebody who works on another film can be asked, and the film waits for them, a year at most; whoever has signed keeps the days of the film free until the green light, however late it comes (T7.14) | Asked for by the owner (2026-12-28); implemented with provisional numbers (ADR 0039) |
| Making a film is shown as one way of seven steps, from the idea to the cinemas; films have their picture on every page about them, everybody has a face, and a release is planned on a calendar and a map (T7.15) | Asked for by the owner (2026-12-28); implemented, the look awaits approval |
| Talents can be filtered by age and by what they earned in their career; an audition gives a lasting result that says how well somebody fits the part; every film leads to its profile, which shows its whole life (T7.16) | Asked for by the owner (2026-12-28); implemented with provisional numbers (ADR 0040) |
| Tickets are split 45% cinemas, 5% distributor, 50% studio after ticket tax (T7.16) | **Decided by the owner (2026-12-28)** (ADR 0040) |
| One page for the player's studio: its films with badges, its rank among all studios, goals with the day they were reached, box office and rights; goals bring no advantage (T7.17) | Asked for by the owner (2026-12-29); implemented with provisional targets (ADR 0041) |
| A release calendar and lists of coming films, by film and by Friday; the planned day of a film stands on every page about it (T7.18) | Asked for by the owner (2026-12-31); implemented, no rule changed |
| Two studios make a film together: one leads and keeps the film, the other pays 10% to 50% of the costs for a part of the income; settled every month for ten years; rivals do it by the same rules (T7.19) | Confirmed as an idea; implemented with provisional numbers (ADR 0042) |
| Share of disasters (about 4 in 10) and of films over $1 billion | Confirmed by the owner: it stays, because this is a game |
| Whether the player's career can end | Open owner decision (ADR 0009, ADR 0021) |
| Historical world depth, calendar controls | Proposed details |
| Godot + GDScript + C++ + SQLite | Selected candidate; benchmark pending |
| Offline-first, initial platform order, world sizes, difficulty | Proposed |
| Series, owned OTT/cinemas, cloud sync, database editor | Optional / future |
| Final UI, brand licensing, trademark clearance | Deferred |

All illustrative company names, costs, percentages, screen counts and fictional examples from design discussions are placeholders, not simulation constants. This draft consolidates design direction, not completed software or finalized balancing.

## 25. Next documents

- `TDD.md` — architecture, module boundaries, engine APIs, deterministic simulation, profiling and build pipeline.
- `DATABASE_DESIGN.md` — entities, relationships, constraints, migrations and save model.
- `ROADMAP.md` — milestone backlog, dependencies and acceptance tests.

Maintain the decision register as the design evolves. Update this document when a mechanic is approved or changed.
