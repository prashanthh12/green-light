# THE GREENLIGHT
## Technical Design Document — v1.0 (working draft)

> Every masterpiece begins with a decision.

| Field | Value |
|---|---|
| Design baseline | GDD.md v1.0 |
| Genre | Interactive 2D cinema management simulation |
| Architecture | Offline-first, modular native simulation with Godot presentation (proposed) |
| Initial platforms | Windows x64 and Android ARM64 (proposed) |
| Future platforms | iOS, macOS, Linux |
| Mobile orientation | Landscape |
| Status | Pre-development; architecture not yet implemented or benchmarked |

## 1. Purpose and scope

This document translates the GDD into implementable module boundaries, interfaces, scheduling, persistence, correctness requirements and test plans. The GDD controls gameplay intent; the TDD controls implementation. The separate DATABASE_DESIGN.md will define the complete relational schema, and ROADMAP.md will define delivery milestones. Technical choices below are proposed unless explicitly described as confirmed gameplay constraints.

The core game must operate without a server, paid AI API or network connection. The player and autonomous companies use the same business rules. Rendering, notifications and presentation must never determine financial or simulation outcomes. The final UI design is deferred; Blue Eclipse remains the approved palette.

### Non-goals for the first playable version

- Full global world population, per-person audience simulation, online multiplayer or cloud synchronization.
- Player-owned cinema chains or OTT platforms, web series and a database editor.
- Final distribution revenue percentages, guaranteed box office outcomes or fixed rival studios.
- Photorealistic 3D graphics or real-world brand licensing.

## 2. Candidate technology stack

| Component | Technology / approach |
|---|---|
| Game engine | Godot 4, stable release pinned after compatibility testing |
| Presentation | GDScript, Control nodes, CanvasItem, Theme resources |
| Simulation | C++20, standard library, standalone domain core |
| Bridge | GDExtension and compatible godot-cpp version |
| Rendering | Compatibility renderer initially; test Mobile renderer if useful |
| Animation/audio | AnimationPlayer, Tween, AudioStreamPlayer |
| Persistence | SQLite through native C/C++ API, prepared statements |
| Native builds | SCons for GDExtension; CMake or SCons for standalone core/tests, choose one after spike |
| Tests | GoogleTest, Google Benchmark, Godot integration tests |
| Utilities | Python for seed generation, validation and analysis |
| Version control | Git, GitHub, CI builds |

Pin Godot, godot-cpp, SQLite, compiler and Android SDK/NDK versions in a toolchain manifest after the first build spike. Do not assume arbitrary versions are compatible. Published component benchmarks motivate this candidate stack but do not establish end-to-end performance.

## 3. Layered architecture

```mermaid
flowchart TD
    UI[Godot 2D scenes and GDScript] --> BR[GDExtension bridge]
    BR --> APP[Application commands and queries]
    APP --> CORE[Pure C++ simulation domain]
    APP --> REP[Repository interfaces]
    CORE --> EV[Domain events and rules]
    REP --> SQL[SQLite adapter]
    EV --> APP
    APP --> VIEW[Read models and event summaries]
    VIEW --> BR
```

| Layer | Owns | Must not own |
|---|---|---|
| Presentation | Controls, charts, scene transitions, audio, input | Authoritative state, business formulas |
| Bridge | Variant conversion, command dispatch, progress signals | Business decisions, SQL |
| Application | Command validation, orchestration, transaction boundaries, queries | Rendering |
| Domain | Entities, policies, simulation clock, deterministic events | Godot types, filesystem, SQL |
| Persistence | Repositories, migrations, snapshots, transactions | Gameplay decisions |
| Tooling | Seed data, benchmarks, diagnostics | Required runtime services |

Dependencies point inward toward domain interfaces. The core compiles and runs as a standalone testable library without Godot. Use explicit dependency injection for repositories, random streams and policies; avoid a global mutable singleton for game state.

## 4. Repository layout

```text
the-greenlight/
  docs/
    GDD.md
    TDD.md
    DATABASE_DESIGN.md
    ROADMAP.md
    decisions/
  game/
    project.godot
    scenes/
    scripts/
    components/
    themes/
    assets/
    native/
      greenlight.gdextension
      bin/                 # generated native libraries
  engine/
    include/greenlight/
    src/domain/
    src/application/
    src/persistence/
    src/bridge/
    tests/
    benchmarks/
    SConstruct
  database/
    migrations/
    seed_data/
  tools/
    world_generator/
    data_validator/
    economy_balancer/
  .github/workflows/
  README.md
  .gitignore
```

Keep generated binaries, local careers, build caches and credentials out of Git. Commit migrations, source assets, version manifests and small reproducible test fixtures.

## 5. Simulation module catalogue

| Module | Inputs | Outputs / responsibilities |
|---|---|---|
| World | Seed, era, market config | Consistent starting world, historical records and ongoing projects |
| Calendar | Commands, scheduled events | Logical time, event queue, pause reasons |
| Economy | Market indicators, history | Inflation, FX, ticket affordability, capacity growth |
| Talent | Offers, preferences, availability | Contracts, careers, popularity, filmography |
| Studio AI | Finances, opportunities, staff | Projects, negotiations, collaborations, independent strategies |
| Development | Concepts, scripts, talent, IP | Script revisions, greenlight decisions |
| Production | Task dependencies, staff, costs | Progress, delays, approved movie versions |
| Marketing | Campaigns, announcements | Awareness, anticipation, sentiment, purchase intent |
| Distribution | Demand, partner networks, contracts | Distribution agreements, coverage, expansion requests |
| Exhibition | Screens, runtime, constraints | Scheduled compatible screenings and capacity |
| Booking | Demand, inventory, prices | Sales, cancellations, hourly summaries |
| Box office | Valid screenings, reviews | Gross/net, attendance, word of mouth, records |
| Finance | Costs, contracts, receipts | Ledger entries, liabilities, receivables, settlements |
| Premium formats | Technology availability, versions | Mastering tasks, compatible screening options, format fees |
| OTT | Platform budgets, rights, performance | Offers, licenses, streaming reports, bonuses |
| Franchise | IP, characters, chronology | Planned phases, continuity, releases |
| Media | Domain events, disclosure permissions | News, rumours, inbox, social reactions |
| Awards | Eligible films, voting rules | Nominations, results, career achievements |
| Legacy | Completed runs, rights, demand revival | Re-release proposals, archive, lifetime records |

Cross-module interactions use explicit application orchestration or typed domain events, not arbitrary mutation of another module's state. Circular economic feedback occurs on scheduled future ticks, not recursive immediate calls.

## 6. Identity and domain model

Use stable integer identifiers within each career, typed IDs in C++, and separate identity from display names. Store dates as integer simulation minutes from a defined epoch; markets carry local offsets/time-zone rules for show scheduling. Version configuration, rule sets and save schemas independently.

Important aggregates: Career, Studio, Person, Project, Movie, MovieVersion, ReleaseRun, Contract, Cinema, Screen, Screening, BookingBucket, Market, Franchise, AwardEvent, LedgerTransaction and InboxDecision. A project is not automatically a released movie; one movie may have multiple versions and runs. A physical screen can support multiple formats, but each screening has exactly one actual format category for reporting.

### Project lifecycle

```mermaid
stateDiagram-v2
    [*] --> Development
    Development --> PreProduction: Greenlight
    PreProduction --> Shooting: Readiness validated
    Shooting --> PostProduction: Principal photography complete
    PostProduction --> ReleaseReady: Required versions approved
    ReleaseReady --> Released: First screening
    Released --> Catalogue: Run closes
    Catalogue --> Released: New release run
```

The diagram is a simplified primary lifecycle. Marketing, licensing, mastering and distribution are independent workstreams with their own state and can overlap shooting/post-production. Re-release creates a new run rather than resetting previous history. Suspension, cancellation and revival are proposed transitions requiring explicit validation. Multiple active territorial runs may coexist.

## 7. Command and query API

Proposed bridge surface (names illustrative; all commands return structured errors rather than silent failures):

```cpp
// Pure C++ interface sketch, not compilable implementation.
struct CommandEnvelope {
    CommandId id;
    CareerId career;
    uint64_t expected_revision;
    CommandPayload payload;
};
struct CommandResult {
    bool ok;
    ErrorCode error;
    uint64_t revision;
    std::vector<EventSummary> events;
};
class GameService {
public:
    CommandResult execute(const CommandEnvelope& command);
    QueryResult query(const QueryRequest& request) const;
    AdvanceResult advance_until(SimTime target, const PausePolicy& policy);
};
```

| Command family | Examples |
|---|---|
| Career | CreateCareer, LoadCareer, ExportSave, AdvanceTime |
| Development | RequestNarration, CommissionScript, GreenlightProject |
| Talent | MakeOffer, CounterOffer, SignContract |
| Production | ApproveTask, ApproveBudgetChange, ResolveIncident |
| Marketing | ScheduleAnnouncement, LaunchTrailer, ApproveCampaign |
| Release | SelectPartners, SignDistributionAgreement, ScheduleRelease |
| Exhibition | ProposeAdditionalShows, ApproveExpansion |
| OTT | SubmitLicenseOffer, AcceptLicense, SchedulePremiere |
| Legacy | ProposeRerelease, SubmitFestivalEntry |

All commands validate ownership/authority, funds, dates, prerequisites, contract conflicts and revision. Retries with the same command ID must not duplicate transactions. Queries use pagination, filters and stable sorting; never expose mutable engine objects to UI. Return public vs private read models based on player permissions. Commands and queries use batch DTOs to limit bridge overhead. DTOs use typed fields and explicit units; reject invalid enums and malformed data at the boundary.

Godot bridge example methods: `submit_command(Dictionary)`, `request_page(Dictionary)`, `advance_async(int, Dictionary)`, `request_cancel()`. Signals: `simulation_progress`, `simulation_finished`, `decision_required`, `command_completed`, `engine_error`. These are planned interface names, not existing APIs.

## 8. Deterministic calendar and event processing

Represent events with event ID, due logical minute, priority, sequence number, type, entity references and payload version. Order by `(due_time, priority, sequence)`; persist the next sequence and queue. Events at identical times follow an explicit dependency priority. A scheduled event cannot move the clock backwards.

```text
advance_until(target):
  validate target and current career state
  while next_event.time <= target:
    if cancellation requested: stop at last committed boundary
    take next due-time batch in deterministic order
    begin transaction
    apply required events and validate invariants
    schedule future events and update clock/state
    persist ledger, queue and RNG state atomically
    commit; publish summaries
    if unresolved blocking decision: return PAUSED
  persist advancement to target (unless paused)
  return COMPLETED
```

Process only applicable events; skip periods with no required work. Hourly booking buckets are used around active release windows, daily production and screening updates, periodic economy/AI reviews and actual scheduled award dates. Advancing a month must process the same relevant events as advancing one day at a time with identical decisions. Pause at a well-defined event boundary; never apply later events past an unresolved blocking choice. Repeated events must have bounded work and cannot schedule an infinite same-time loop.

### Determinism

Use a documented, versioned PRNG algorithm with explicitly defined integer sampling and stream derivation from career seed, module, entity and event identifiers. Draw one random number per statement: inside one sum or call each compiler may choose its own order (ADR 0002). Do not rely on unordered container iteration or platform-dependent standard random distribution implementations for replay. Persist stream states or deterministic counters. Use fixed-point or integer arithmetic for money and threshold-sensitive calculations; document floating-point tolerances elsewhere. Stable sorting and deterministic merging of worker results are required. Cross-platform replay parity is a test goal, not yet demonstrated.

## 9. Procedural world generation

Generate configuration and reference data first, then markets/companies, people, historical events, credits/franchises, present-day projects and scheduled events. Generate plausible history chronologically, either through simplified historical simulation or constrained generation. Validate dates, ownership, filmographies, available capital, age and schedules before publishing the career. A failed generation must not leave a partially valid save.

Countries, continents, languages and currencies are real and come from the data pack with their ISO codes (`world_data_pack.cpp`, ADR 0017). For people and companies, use fictional names from curated language-aware pools with unique IDs (duplicate display names may exist). Seed input, generator version and data-pack hashes are saved. Start with GDD MVP sizes: 5 markets, 25 studios, 200 actors, 50 directors, 75 writers, 15 distributors, 20 exhibitors, 5 OTT platforms and 500 historical movies. These are proposed test fixtures, not hard caps.

Since T6.9 (ADR 0023) a normal career uses `WorldSize::Standard` with all nineteen countries of the data pack; the sizes are in `WorldCounts::for_size` (`career_types.h`). `MarketTemplate` holds what belongs to a country: real screens, visits, prices, taxes, how open it is to other languages and how far its own language travels. Several countries may share a currency: it is written once and `exchange_rate` holds one rate for it. Money is converted by currency, while audiences are compared by the ticket price of each country (`tickets_counted_in` in `exchange_rates.cpp`). A career without rule 30 keeps the network, the pay and the taste it was made with (`real_countries` in `studio_operations.cpp`).

## 10. Autonomous industry decisions

Use rule-based utility scoring with constrained actions, not paid language-model APIs. Generate feasible actions first, score them using preferences, expected return, risk, reputation, available funds and schedule, then choose through seeded uncertainty. Estimates must not read hidden future box office outcomes. The player and NPC actions enter the same validation and execution path.

Studios may independently originate projects, negotiate, co-produce, release, expand, license and re-release films. Distributor and exhibitor decisions follow their own capacity and economic objectives. Use periodic planning events and event-triggered reassessment. Prevent overspending, double-booking, incompatible licensing and infinite negotiation loops. Public news exposes only allowed facts or explicitly labelled rumours. No permanent rivalry flags.

## 11. Production and talent scheduling

Represent production as a dependency graph of tasks with estimated duration, required crew/equipment, resource reservations, budget and progress. Tasks may run concurrently only when dependencies and resource availability allow. Validate permits, signed contracts and approved funds before relevant work starts. Delays propagate to dependent tasks and release readiness. A budget overrun creates an expense or approval request according to delegation policy, not a silent cash adjustment.

Talent commitments use time intervals, availability and agreed travel/rest buffers where modelled. Prevent overlapping incompatible work. Store contract revisions and payment milestones. Script, role suitability, chemistry and performance contribute to hidden quality; exact weights are unresolved. Reports provide imperfect estimates, not guaranteed scores. Version all balancing parameters.

## 12. Distribution and exhibition engine

Confirmed constraints: no outright theatrical rights purchases; no state-wise rights selling; ownership stays with the producer subject to co-production/IP agreements; multiple share-based distribution partners may collaborate. Geography remains available for analytics and operational coverage.

Model distribution contracts separately from exhibition agreements. Each screening references one accountable distribution assignment or an explicit allocation among partners whose weights sum to 100%. Deduplicate physical screens by ID; compute show counts separately. Partner coverage is potential access, not confirmed capacity. Validate signed contract dates, non-overlap/exclusivity scopes and amendments prospectively.

Scheduling: filter cinemas by market, compatible movie version, available time, certification and contract eligibility. Allocate shows based on expected demand, expected exhibitor contribution, operating costs and existing commitments. Enforce runtime plus turnaround, local operating hours and physical capacity. Preserve already-booked screenings unless an explicit cancellation/refund process runs. Dynamic expansion can add future shows and partner agreements where permitted.

### Settlement policy boundary

**Decided by the owner on 2026-12-28 (ADR 0040):** `fixed_45_5_50`, the same shares every week. `kExhibitorBp` and `kDistributorBp` in `release_rules.h` are the only place that holds them, and the pages read them from the catalogue (`exhibitor_bp`, `distributor_bp`). The boundary below stays, so that another policy could be added for new contracts.

```cpp
// Illustrative interface; no production revenue percentages are selected.
class ITheatricalSettlementPolicy {
public:
    virtual SettlementBreakdown calculate(
        const ScreeningReceipts& receipts,
        const ContractSnapshot& terms,
        const PerformanceContext& context) const = 0;
    virtual ~ITheatricalSettlementPolicy() = default;
};
```

Support versioned policies for fixed shares, weekly shares, demand triggers, floors, marginal tiers and renegotiation without hardcoding any as final. Until T7.16 the game used a labelled test-only split to verify accounting. The 70%/50% examples are not approved. Contract snapshots must define bases, rounding, effective periods, fee order and expenses. Historical settlements must not change when rules are updated. New partner joining, lead distributor and sleeper-hit protection are proposed mechanics awaiting approval.

## 13. CineBook and audience simulation

Store aggregate inventory by screening and ticket tier, with timestamped sales/cancellations. A booking operation checks remaining capacity atomically. Sales rate is constrained by demand, ticket affordability, availability, time to show and conversion probability. Audience cohorts are aggregated by market, language, genre affinity, price sensitivity and other approved attributes; no individual human simulation required.

Hourly report: sum valid booking activity in the trailing 60 simulation minutes (define gross bookings and net bookings separately). Also expose trailing 24 hours, cumulative sales, sold-out shows, advance gross and occupancy. Filters aggregate the same underlying records across city, country, language and format. Seat-map previews may derive stable seat patterns from counts and seed; they are illustrative, not additional sales. Keep booked tickets and attended admissions distinct.

At screening completion, recognize valid ticket receipts once, account for refunds and no-shows according to policy, and update admissions/reviews. Advance cash collection is a separate event from recognition. A cancellation after recognition creates an explicit reversal rather than deleting history.

CineBook became a page of its own in T6.8 (`cinebook.{h,cpp}`, `cinebook_rules.h`, ADR 0022). It adds no event: the daily box office step (`release.daily`) records the round numbers of advance sales, lets the cinema chains answer requests for extra shows before it books the day, and lets rival studios ask afterwards. Extra shows are kept per agreement, day and format in `extra_show`, and every weekly programme adds them again, so a new programme cannot lose them. The step still books a whole day at once: `show_day` remembers what the last booking added, and every CineBook query takes off the share of the hours that have not passed (`BookingClock` in `career_queries.cpp`). `clash_outlook` runs the demand model of the box office on public inputs, once with all films of a week and once without each rival; it only reads. Show times and the seat map are drawn by the page from the totals of a day.

Crew and visual effects (T6.10, `crew.{h,cpp}`, ADR 0024) use what the cast already has: a DOP, a music director and an editor are rows of `project_role` with the same offers, contracts, bookings and careers. `role_can_be_filled` says until when. `compute_crew_quality` takes the older `compute_quality` for story, direction and acting and adds the new parts; films planned under older rules keep the older function. Four events belong to effects: `effects.bids`, `effects.reply`, `effects.delivery` (before the end of a production stage on the same day) and `effects.year`. The end of post-production asks `effects_waited_for` and moves to the delivery day when the work is late. Rival studios call the same operations as the player.

Posters, teasers, songs and trailers (T6.11, `publicity.{h,cpp}`, ADR 0025) are one operation, `plan_publicity`: with a day it writes a plan and schedules `publicity.release` for 10:00 of that day, without one it shows the item at once. `window_of` is the only place that knows when something can be shown; the operation, the event, the page and the rivals all ask it. An item that is moved keeps its row and gets another event; an event whose item has another day, or is out, does nothing. When something is not ready on its day, the event moves the item to the first possible morning. `release_trailer` from T3 is now the same operation for the trailer. Forgetting happens in the weekly talk of `media.cpp`, which asks `hype_fades`. Rival studios plan in `npc_publicity`, called from the monthly review, up to a month ahead. Before a rival plans the opening of a finished film, `npc_premiere` (awards) enters some of them at a festival that opens within 91 days; `npc_plan_release` then picks a day after closing night.

## 14. Box office and word-of-mouth model

Proposed calculation pipeline, not finalized balancing formulas:

```text
market audience pool + awareness + genre/celebrity appeal
  -> potential demand adjusted for price, availability and competition
  -> allocate demand among feasible screenings (bounded by capacity)
  -> ticket receipts and attendance
  -> audience satisfaction based on movie quality and expectations
  -> smoothed recommendations and repeat-viewing demand
  -> next-period demand and exhibitor schedule review
```

Use a shared audience pool per market/time window so same-day clashes do not manufacture independent demand without limit. Distinguish unmet demand from sold tickets. Word of mouth should affect future demand, not rewrite earlier receipts. Smooth noisy early ratings, account for sample size, and allow uncertainty and regional differences. No hardcoded blockbuster verdict based on budget; no artificial gross cap. Track original runs, reruns, format, territory, admissions and lifetime aggregates without double counting.

Gross = sum valid ticket receipts for screenings (defined fee scope). Net = gross minus applicable ticket taxes. Producer receipts follow the signed settlement policy, not gross. Profit includes applicable expenses and other recognized revenue. Record cash settlement independently. Exact tax/fee bases and quality/demand calibration remain open.

## 15. Financial engine and currency

Use signed 64-bit integer minor units per currency with checked arithmetic and wider intermediates for multiplication; reject overflow. Store currency code and currency-specific scale. Store FX as explicit rational or fixed-point quote with date, source market and direction. Never add different currencies without conversion. Preserve original amounts and historical conversion rates; reporting currency changes do not alter ledger history. All conversions go through `exchange_rates.cpp` with the stored monthly rate (ADR 0018).

Use balanced journal entries per currency; cross-currency transfers use explicit FX clearing legs and rounding/realized FX entries as needed. Track cash, receivables, payables, committed budgets, expenses and revenue separately. Reservations are not cash expenses. Each recognition/settlement has a unique business key. Ensure distributions reconcile to the eligible receipt base including taxes/fees/rounding and each entity's applicable accounts. Reversals reference original entries. Financial entries are immutable after commit.

Example invariant: net receipts of 100 monetary units distributed as 45 exhibitor, 5 distributor, 50 producer reconcile exactly to 100. These are the approved shares since T7.16 (ADR 0040). Co-production profit allocations are separate from funding shares and theatrical settlement.

## 16. Premium formats, OTT and other systems

Premium formats: separate physical screen capabilities, movie masters, format category, technology partner and optional fees. Mastering jobs create approved versions with delivery requirements. A screen may show different formats at different times; never double count a premium screening under both standard and premium totals. Technology availability depends on the simulated era. Premium conversion is not a guaranteed return. Implemented in T6.1 (`premium_formats.{h,cpp}`, ADR 0011): demand is split between formats after it is computed, and licences are fixed fees until a settlement policy is approved.

OTT: model offers, counteroffers, rights grants, content budgets, start/end dates, territories, languages, exclusivity and theatrical windows. Validate overlapping incompatible grants; scope rights by actual market/language sets and interval overlap. Streaming metrics and bonus obligations derive from qualified performance according to contract definitions. Fixed signed licenses do not reprice automatically. Renewals create new contracts. Other ancillary rights are separate rights types. Streaming is implemented in T6.2 (ADR 0012, `streaming_rights.h`), as are television, music and merchandise rights (ADR 0013, `ancillary_rights.h`). Both read a film's public facts through `film_facts.h`.

Franchises: separate characters from performers; store film chronology and release chronology separately. Planned phases do not create spending until authorized. Crossovers require appropriate IP permissions. Track public announcements independently of internal plans. Implemented in T6.3 (`franchises.{h,cpp}`, ADR 0014): a franchise changes awareness and anticipation through audience snapshots of their own source, and never a film's quality. Fatigue is computed per market when bookings open.

Awards: schedule eligibility, submission, nomination and voting events. Persist results before ceremony playback; skip/replay cannot reroll winners. News: generate templates from domain events, deduplicate, classify source reliability and visibility. Rumours reference plausible but unverified information and never mutate factual records. Re-releases: new ReleaseRun linked to the same Movie and compatible version, rights and scheduling validation required. Implemented in T6.5 (`rereleases.{h,cpp}`, ADR 0015): returns share `book_run`, the daily market and settlement with first runs. Interest in an old film is computed in one place and stored with its reasons. Lifetime totals are read from the view `movie_market_run` and never stored.

News was implemented in T6.6 (`media.{h,cpp}`, ADR 0016). One daily event (`media.daily`, priority 900, after everything else) reads what the other modules recorded that day and writes it up. `news_item` is unique for each template and source row, so the same story cannot appear twice. Rumours keep whether they came from a leak or a guess in a private column, are settled against public facts only, and never change other tables. Showcases announce films through the ordinary studio commands, and their outcome is stored when they are held. The desk moves awareness and anticipation only through audience snapshots of its own sources (`reviews`, `talk`, `rumour`, `showcase`).

The long term was implemented in T6.7 (`long_term.{h,cpp}`, ADR 0021). Three events drive it: `industry.year` on 1 January (priority 140, after the monthly market review of the same minute) closes the books of the past year, writes the player's letter, and lets people, reputations, plans and countries take their yearly step; `industry.generations` on the first of every month lets people leave and arrive and studios close and open; `industry.screens` on the first Friday of a year changes the size of cinema chains before the week is programmed. The rules themselves are pure functions with their own tests, so that sixty years of a country can be checked without a world. Studios and people that stop are never deleted: every query that offers work asks for those who still take it.

## 17. SQLite persistence and save model

One authoritative database per career is proposed, plus a small save index/settings store. Use Godot's writable user directory resolved through the bridge; never save to packaged assets. Enable foreign keys for every connection, use prepared statements, explicit transactions and indexes based on measured queries. Evaluate WAL mode on actual devices; one writer owns state, readers use separate connections or immutable read models. Configure busy timeout and avoid long-lived read transactions. Serialize write commands through the simulation service.

| Data group | Candidate tables |
|---|---|
| Career metadata | career, schema_version, rule_version, rng_state, scheduled_event, processed_command |
| World | market, currency, fx_rate, studio, person, relationship |
| Production | project, script, role, talent_contract, task, resource_reservation, movie, movie_version, credit |
| Distribution | distributor, distribution_contract, exhibition_contract, cinema, screen, release_run, screening, screening_assignment |
| Booking | ticket_inventory, booking_bucket, screening_receipt, daily_box_office |
| Finance | account, journal_entry, journal_line, settlement, commitment |
| OTT and IP | platform, license, rights_grant, streaming_report, franchise, character |
| Media/legacy | inbox_item, decision, news_item, award_event, award_result, record |

This is an entity inventory, not final DDL. The database design document must define exact columns, unique constraints, foreign keys, indices and migration order. Historical aggregates can be materialized but must be rebuildable from authoritative records or retained summaries under a documented archival policy.

Save/restore: commit at event boundaries, on manual save and before safe exit. Use SQLite backup API or coordinated checkpoint/close for exports; do not copy only a live WAL database file. Store save format version, rules hash, world seed and current logical time. Validate imported saves, restrict paths, limit data size and run integrity checks. Back up before migrations; failed migration leaves original intact. Unsupported newer versions are rejected clearly. Earlier versions rotate as ADR 0030 says (implemented in T7.5). Test interrupted writes, disk-full handling and process termination on Android. Never promise zero data loss beyond the last successful commit.

**The archive (T7.1, `archive.{h,cpp}`, migration `020_archive.sql`, ADR 0026).** A career writes a row for every day, country and format of every film. `archive_month` runs at the end of the market review on the first of each month and condenses what rivals' films, licences and books had before the cut, `archive_rule.detail_from`: the first of January one full year back. It moves only in January, and by at most three years, so an older save catches up in steps. Each run, licence and company has its month (id modulo 12). The step uses no random numbers and adds no event, because both would change the world: a career with the archive and one without it are the same in everything that is not condensed (LC-002). It never touches the player's studio.

Rules for new code:
- A detail of a rival older than a full calendar year may be gone. Read totals (`release_market`, `film_result`, the cash in `account_total`) or weeks (`release_week`) instead. A rival's accounts of income and costs start again when a year is closed: its result goes to the owner's equity.
- A payment stays in the books as long as a film may still ask for it: all of them until its first run is over, and advertising, formats and editions since its last run. New questions of this kind belong in `close_books`.
- A query about one film, person or buyer needs an index that leads to its rows. Without one it reads everything a hundred years have left. For "the latest value of each", ask for the latest; do not read the whole history.
- Many rows are changed or deleted with one statement (`IN(SELECT value FROM json_each(?))`), not one by one. Inside a minute's undo point every statement keeps its own copy of the pages it changes (ADR 0007).
- Money is a 64-bit number of minor units. A total over many years or many companies in one currency has to be checked against a hundred years of rising prices (LC-011).

**The economy of a studio (T7.2, `studio_economy.{h,cpp}`, migration `021_studio_economy.sql`, ADR 0027).** The step for the first of a month (`handle_generations`) first lets every studio pay offices, staff, interest and parts of loans (`studios_pay_their_month`), then closes studios that cannot go on. The step for the first of January ends with `owners_take_profit`. Rivals use the same functions as the player's commands `take_loan`, `repay_loan` and `pay_owners`.

Rules for new code:
- Free money is `available_cash`: what budgets have set aside is never used for bills or for the bank.
- What cannot be paid is written down (`studio_finance.unpaid_minor`, `loan.overdue_minor`), never as negative cash.
- What is owed equals the books at every moment: open loans the account `2100`, open bills `2200`, all payments to owners `3100` (EC tests).
- A studio closes only through `close_studio`, which settles its debts first. The player's studio never does (ADR 0009).
- Do not join `public_release` or `movie_market_run` to a list of films: SQLite then reads the views as a whole. Ask for the value of each film in a subquery.

**Finance reports (T7.3, `finance_reports.{h,cpp}`, ADR 0028).** `FinanceBooks` keeps the bookings of the player's studio in memory and gives each of them one line of `kFinanceLineTable`. The runtime holds it beside the reading connection, reads only entries with a higher id than the last one, and empties it when another career is opened. `get_finance_report`, `get_film_finance` and `get_finance_forecast` answer from it; the tables `finance_films`, `finance_dues` and `finance_entries` go through `query_page` like all others. Nothing is written.

Rules for new code:
- A new kind of payment needs a line in `kFinanceLineTable` and a rule in `FinanceBooks::update`, or the FN tests find it under "Other".
- A new kind of commitment needs a row in `finance_dues`: what is listed as set aside must equal `open_commitments`.
- Foreign receipts are booked twice, in both currencies. Reports read only entries in the studio's own currency, where account `1900` is income from cinemas abroad.

**Companies the player founds (T7.4, `businesses.{h,cpp}`, migration `022_owned_businesses.sql`, ADR 0029).** `load_businesses` gives every effects company, cinema chain, founded label and founded platform a usual year and a worth in tickets; with a `plan` it adds the company somebody thinks of founding, so that the quote and the real company follow the same rules. `founding_quote` makes the price in money. On 1 January `businesses_close_year` writes down what each of them took. On the first of every month `businesses_settle_month` settles all founded companies, before studios pay their own offices. The commands are `found_business`, `sell_business`, `grow_business` and `train_business`; `op_found_business` refuses everybody but the player. `get_businesses`, `get_founding_quote` and the table kind `business_months` answer the pages.

**Cast size (T7.6, `cast_size.{h,cpp}`, migration `023_cast_size.sql`, ADR 0031).** `kPartRanges` has the fewest, the usual and the most parts of each kind. The commands `add_part` and `drop_part` change them until the greenlight; a dropped part keeps its row with `dropped_at`, and comes back when a part is added again. `fame_of` turns the names of a team into what they pull in one country; `project_fame` and `movie_fame` read them from contracts and from credits, and announcements, publicity, the press and releases all ask these two. `choose_rival_cast` draws the parts of a rival's film. `get_team_fame` and `get_studio_catalogue().parts` answer the page.

**Film shares (T7.7, `film_shares.{h,cpp}`, migration `024_film_shares.sql`, ADR 0032).** `make_offer` takes a fee and refuses a share, because only the person who was asked can bring one up. `answer_counter` takes `share_bp` and `share_from` for new terms; `check_share` refuses more than that person asked for and more than the film has left. `share_room` is 500 less all signed shares and all that people have asked for or been offered in talks. `share_worth` turns a share into money of today, from the budget and what films of that size usually earn; `judge_offer` adds it to the fee and judges the sum like a fee. `counter_to` is a pure function that says which terms somebody names instead. An offer with a counter stays `pending`; `answer_counter` accepts, refuses or sends new terms, and the event `talent.counter_lapses` ends the talks after ten days. `pay_shares` runs after the settlements of a Thursday. It compares what a film has earned so far with what was paid (`earned_minor`, `paid_minor`), so running it twice pays once. Payments are booked on account 5150 in the group `release:<run>`, outside the costs a film is judged by. Rivals use the same functions in `cast_role`; the player's page reads `get_share_quote`.

**Film plans and casting (T7.9, `film_plan.{h,cpp}`, `casting_desk.{h,cpp}`, `genre_sql.h`, migration `025_film_plans.sql`, ADR 0034).** `op_new_film` makes a project with its genres, parts and character names in one command; `budget_tier` is optional and only for tests and older callers. `ShootPlan` holds the levels of crew, sets and places and the days; `plan_tickets` turns it into a cost, `size_of_cost` reads the size (`budget_tier`) from that cost, and `look_of_plan` weighs the parts by what the genre needs. Only films of the player have a row in `shoot_plan`. A film without one is made alike in everything (`even_plan`), which gives exactly the figures from before. `op_plan_shoot` and `quote_plan` share `plan_problem`, so the page never promises what the command refuses. `plans_at_todays_prices` follows the prices every month until the green light. `mixed(main, second)` in `studio_rules.h` counts the main genre twice; `mixed_taste_sql` says the same in SQL. `casting_desk` only reads: it never shows craft or ambition, and its chances come from `chance_of_yes_bp`, which averages over every ambition a person could have. The pages ask through `get_genre_outlook`, `get_character_ideas`, `get_shoot_plan`, `get_shoot_quote` and `get_casting`; the commands are `create_project`, `plan_shoot` and `name_character`. In the productions page `_open_view` shows a page (`new_film_page.gd`, `casting_page.gd`) in place of the list, and `close_view` goes back.

**Wishlist, total collection and phases (T7.10, `talent_wishes.{h,cpp}`, `film_collections.{h,cpp}`, `franchise_phases.{h,cpp}`, migration `026_wishes_totals_phases.sql`, ADR 0035).** `add_wish` and `remove_wish` are studio commands; `look_after_wishes` writes the letters once a day for the player's studio only. `wish_parts` uses the same questions as `make_offer` (free dates, one part for each person, still working), so a part it offers is one the command accepts. `record_collection` runs in the step that ends a run, with the rates of that day; `ensure_collections` does the same for films from before the career and for every finished run of an older save, each at the rates of its own last day. The query `collections` and the columns `total_minor`, `total_cents` and `total_currency` of the other queries add finished runs to those that are still on. `op_announce_phase` checks all films before it changes one; `promise_of` is the only place that knows what coming late costs, and the release page and the opening both ask it. `settle_phase` runs when a film was judged or dropped. Rivals plan phases in `franchises.cpp` and start each film `kNpcPhaseStartDays` (540) before its quarter; `npc_plan_release` keeps a film that is ready until its quarter comes near. Who can ask for a share is decided in `share_quote`: only films with a `relation` other than `original`, and only from `kShareFame` on.

**Women and men, and specialities (T7.11, `people_traits.{h,cpp}`, migration `027_gender_and_specialities.sql`, ADR 0036).** The name lists know which first names are for women, for men or for both; `gender_of` asks them and falls back to a dice of its own (`t7.gender`), so nobody else's dice moves. `ensure_people_traits` gives gender and specialities to everybody who has none, in a new world and in an older save, and rule version 39 marks that it was done; `give_traits` does the same for a newcomer. `fit_craft_to_film` is the only place that knows what a speciality is worth: the script draft, the shoot, the crew's work and auditions ask it. `learn_from_film` runs right after a film was judged. `set_part_gender` is a studio command; `make_offer` and `audition` refuse the wrong people with `part_problem`, and the casting page and the wishlist show the same reason. `parts_follow_characters` keeps parts and characters of a series in step. Rivals choose among people who can play the part and add `kNpcAtHomeMerit` for those who are at home; `rewrite_rival_part` runs when nobody fits. The commands' canonical form got the genders of a new film only when some are given, so older commands keep their ids.

**Release performance (T7.12, `career_queries.cpp`, `career_calendar.{h,cpp}`, `career_profile.gd`, migration `028_faster_lookups.sql`, ADR 0037).** `query_page` finds the ids of a page first and computes the other columns only for those rows (`row_keys()` lists the kinds that have an id). `GREENLIGHT_RESULT_OF` and `showings_of` ask for one film what the views answer for all. `advance_until` takes `at_end`, which writes the record of the command into the last transaction of the step. The exported game measures itself with `-- --career-profile` and the options `--profile-dir=` (a folder with careers) or `--profile-size=tiny|mvp|standard`, `--profile-seed=`, `--profile-months=` and `--profile-out=`.

**Dubbed versions (T7.13, `dubbing.{h,cpp}`, migration `029_dubbed_releases.sql`, ADR 0038).** `language_factor` in `release_operations.cpp` is the only place that turns subtitles or a dub into an audience; quotes, plans and the running release ask it. `film_dubs` lists every dub of a film with the day it is ready, however it was ordered. `op_order_dubs` pays, writes one `project_dub` for each language and schedules one `film.dubs_due`; the handler and the end of post-production both call `finish_dubs`, so an early dub waits for its film. `update_run_languages` changes `language_bp` and `shown_in` of a planned or running release when a dub will be ready on its opening day, or is ready now. `dub_outlook` estimates the extra tickets with `expected_tickets`, which `forecast_return` uses too: public facts only, the running release if there is one, otherwise the best-regarded distributor that would take the film. `npc_order_dubs` runs right before a rival plans its release and sends the same command as the player. The commands' canonical form got the languages only for `order_dubs`, so older commands keep their ids. Each dub has a dice of its own (`t7.dub`). The pages ask through `get_dub_options`, and `get_distribution_quote` says how a country would see the film and what a dub would make of its forecast.

**Dates of a film that has not begun (T7.14, `film_dates.{h,cpp}`, ADR 0039).** `FilmDates` is the only place that answers when a film can begin. `load` reads what everybody who has signed does elsewhere, `with` adds one more person, and `from` finds the first start on which no reservation clashes. Offers, the casting page, the wishlist, the film's page and the green light all ask it. `keep_film_dates` writes the answer: `project_plan.planned_preproduction_at` and every reservation of the film except the writer's. It runs when somebody signs and in `move_waiting_films`, the daily pass over films in development whose planned day has passed; that pass goes from the company to its films by index and reads nothing that grows with the years. An offer keeps the day it named, and `load_open_offer` declines it with `schedule_conflict` when the first common day has moved more than `kLaterThanAskedDays` since. No table and no migration: older careers are put right by the first daily pass.

**Earnings, auditions and film profiles (T7.16, `talent_earnings.{h,cpp}`, `film_profile.gd`, migration `030_talent_earnings.sql`, ADR 0040).** `pay_obligation` and the payment of a film share call `note_earning`, the only place that adds to `person_earning`, at the rate of that day. `ensure_talent_earnings` fills the table once: earlier films by `earlier_pay_bp`, everything paid since from the bills; rule version 41 marks that it was done. Lists, profiles, the casting page and the wishlist read the same sum, and `earning_steps` names the amounts of the filter in the player's money. `op_audition` keeps what was seen of acting, presence and genre; it draws the small shift between them from a dice of its own (`t7.audition`), so nobody else's dice moves. The query `movie_standing` works out the four places of a film from the same totals as `collections`. In the game `FilmProfile` builds the page of a film from public queries, and `PagedTable.film_in` is the only place that knows which column of which list names a film; a press on the poster in a row opens it, a press beside it selects the row.

**My Studio (T7.17, `my_studio.{h,cpp}`, `my_studio_page.gd`, ADR 0041).** `my_studio` answers one question for one page: films, badges, goals and rights of the player's studio. It only reads, stores nothing and has no part in the simulation. A goal is a list of steps (day, amount, film) that `Goals::add` walks through in the order of days, as a sum, a best or a lowest value; that gives the level, its day and its film without a table for them. The list `studio_board` compares all active studios by public facts and names their place for eight measures; `studio_films` and `studio_countries` are the films and countries of any studio. `read_film_places` ranks all films in the engine, because window functions over all films took a second in a world of a hundred years. In the game `hq_screen.gd` keeps the report for one state of the career, so the page and the notice about new goals read it once. A tab is built when it is first shown and again when the career has moved on. `GoalCard`, `BadgeChip`, `LeagueRow` and `PlaceChart` are the pieces the page adds; `country_takings.gd` draws the map with its list here and in the profile of a film.

**Release calendar (T7.18, `release_calendar_page.gd`, `upcoming_lists.gd`, `opening_day.gd`).** `coming_films` joins the planned cinema runs with the streaming premieres of films no cinema has shown, one row for each opening. `coming_fridays` makes the next 52 Fridays with a recursive query and counts the runs of each. In `career_queries.cpp` the helpers `opening` and `platform_premiere` give any list of projects the same day. `opening_day.gd` turns such a row into words, and `PagedTable` columns may bring a function `say` that replaces a value by words. The day a film should be finished is the end of the running stage plus the length of the stages after it, so a delay moves it.

**Co-productions (T7.19, `coproductions.{h,cpp}`, `partnerships_page.gd`, `partner_dialog.gd`, `partner_section.gd`, migration `031_co_productions.sql`, ADR 0042).** Three commands (`offer_partnership`, `accept_partnership`, `decline_partnership`) serve the player and rivals. `settle` is the only place that decides who owes what: it reads the journal entries of the film after `entry_cursor`, adds what is reserved for it, compares both parts with what was paid, and `pay_both` moves the money as far as there is some. It runs at the green light, every month after `businesses_settle_month` and before the studios pay their month, when a film is given up and when one of the two closes. `op_greenlight` asks `partners_block_greenlight` first and books the partner's part before it checks the cash, so a film too large for one studio can begin. `foreign_taste` takes the partner's country into account in the running release, in forecasts and in estimates for dubs. `npc_find_partner` runs right before a rival's green light with dice of the film itself, so the answer is the same in every month; two rivals settle their talks at once, talks with the player go through `partners.turn` and `partners.lapse`. `partner_quote` gives the pages every figure, and never what the other studio has in the bank or in mind. The finance reports join entries of `partners:<id>` to the film; what a partner pays towards the costs does not count as earned when a film breaks even.

**Safe saves (T7.5, `save_copies.{h,cpp}`, `sqlite_trouble.h`, ADR 0030).** `CopyKeeper` is a thread with a connection of its own. `open_career` starts it and every command asks it, which costs nothing until the next copy is due. It reads the career in one transaction, copies it in small steps that rest as long as they took, lets go of the career, checks the copy with `validate_career_content`, and only then trims older ones. `close_career` cancels it. `return_to_copy`, `import_career` and `finish_interrupted_saves` share one way to exchange a save: `career.sqlite3.ready`, the old file moved aside, the new one put in place. `sqlite_trouble.h` keeps the first trouble with the disk or the file on its way up, per thread, because errors travel as text and a rollback clears what the connection says. `CareerService::guarded` turns it into a code and plain words. The jobs `ReturnToCopy`, `DeleteCopy` and `DeleteCareer` run on the worker; the snapshot has the state of the last copy and the free room of the device. Tests use `engine/tests/support/fault_disk.h`, an SQLite file system that is full, loses its power or fails on purpose.

The player's platform lives in `streaming_rights.{h,cpp}` like all others. `Platform.owner` marks it. `move_own_shares` moves its members every quarter with its films, `count_subscribers` lets the others share what is left, `budget_left` limits what its people spend, and `book_subscriptions` leaves its books to the monthly statement.

Rules for new code:
- A statement counts the entries of a company that came after the last one (`ownership.settled_entry`), never by time alone: two things can happen in the same minute.
- What a company pays in any other way (the advance of a label, a film for the platform) is found by `spent_since` as long as it is booked on an expense account.
- Income from films of the owner never counts for the price (`kOwnFilms`): otherwise a studio could pay its own company and sell it for more.
- Whatever makes a company larger or better must cost at least what it adds to its price (`step_cost`, `train_cost`; BZ-008).
- A letter to the player is unique for its event, company and kind. Collect what several companies have to say in one month (`Letters`).
- What a rule of the game takes from a company nobody owns is not booked. Do not compare the cash of owned and other companies.
- Charts are `money_chart.gd` (over time) and `share_bars.gd` (ranked parts). Money that comes is `ICE_PASS`, money that goes `BORDER_SOFT`; a loss is `CORAL_ERR`.

## 18. Threading and responsiveness

Godot main thread owns scene tree, UI and audio. A dedicated simulation worker owns authoritative state and serialized database writes. A third thread only copies the write-ahead log into the save while a career is open (`WalCheckpointer`, ADR 0007); it reads and writes no game state of its own. Optional worker pool computes independent read-only proposals from immutable snapshots; merge outputs deterministically before committing. Never mutate scene nodes from native worker threads. Queue progress and completion events to the main thread using a safe polling/dispatch mechanism. Do not block rendering while advancing time.

Pause/cancel requests are cooperative at transaction boundaries. Disable conflicting player commands while simulation runs; permit read-only views from the last committed snapshot. Backpressure limits pending UI notifications. Batch bridge messages and coalesce noncritical progress updates. No uncontrolled thread-per-studio model. Profile before parallelizing; SQLite single-writer constraints and synchronization may dominate.

## 19. Godot presentation and cross-platform design

Use reusable Control scenes for shell/navigation, inbox, contract editor, project timeline, charts, market tables, film/person profiles, CineBook seat maps and ceremony scenes. Responsive containers, collapsible sidebar and scrollable panels adapt to landscape phones and desktop. Do not shrink desktop text into unreadable mobile layouts. Support touch, mouse, keyboard, safe areas, different aspect ratios, text scaling and reduced motion. Orientation locked to landscape on mobile; validate Android lifecycle and future iOS orientation behaviour.

Blue Eclipse tokens: background `#0F0E47`, panels `#272757`, controls `#505081`, accents `#8686AC`; no green theme. Text reaches 4.5 to 1 on pages, cards and windows (checked by GD-T7-038). Animated counters interpolate presentation values from committed reports; never change actual collections. Award and showcase playback consumes stored results. Virtualize/paginate large lists, avoid thousands of persistent Control nodes and avoid continuous redraw of static charts. Use pooled widgets only where profiling supports it.

**Pages of a film (T7.15).** `film_hero.gd` is the head of every page about a film: poster, title and its key art, which fades in once. `film_words.gd` knows the seven steps of the making for `stage_track.gd`. `release_page.gd` replaces the Plan Release dialog; `opening_days.gd` draws the Fridays with the films of `release_calendar`, `world_map.gd` one light for each country, and both only pass on what was pressed. `portrait_art.gd` makes a headshot as SVG from a person's id, gender and age, so nothing is saved or shipped; `print_of` keeps the textures, and `who` asks `person_profile` once for each person and year. Nothing on these pages moves by itself, so an idle page is not drawn again.

**Settings, help, sound and access (T7.8, ADR 0033).** `app_root.gd` owns one `settings_dialog.gd`, one `help_dialog.gd` (words in `help_topics.gd`), the `sounds.gd` node and `spoken_names.gd`; screens call `app.open_settings()` and `app.open_help(page)`. `ui_settings.gd` keeps everything for the device in `user://settings.cfg`, with one copy in memory. `sounds.gd` makes its tones as `AudioStreamWAV` in a worker task at the start, plays them on the buses `Buttons`, `Messages` and `Shows`, and connects itself to every button that enters the tree. `spoken_names.gd` gives fields, choices and tables an `accessibility_name` from the label beside them; picture buttons name themselves. `first_steps.gd` works out the way of the first film from the read models `projects` and `releases`. `app_root.set_insets()` keeps `_layer` clear of `DisplayServer.get_display_safe_area()` on phones, looked at once a second because turning the phone round sends no event; backdrops grow back under it (`bleed`). `quit_on_go_back` is off: the back gesture and Esc call `go_back()` of the window on top or of the screen.

## 20. Performance and benchmark plan

Create standalone C++ benchmarks and a Godot integration test scene. Use fixed seeds, release builds, identical datasets and recorded toolchain versions. Test at least one low/mid-range Android device and the development Windows PC; record device model, OS, CPU, RAM, thermal state and renderer. Compare multiple runs, median and p95, not a single fastest run. Measure correctness alongside speed.

| Test workload | Proposed initial acceptance target |
|---|---|
| MVP world generation | <= 30 s Android |
| One in-game day, MVP | p95 <= 1 s Android; <= 0.5 s Windows |
| One month, MVP | <= 15 s Android; <= 5 s Windows, absent blocking decisions |
| Typical dashboard interaction | 60 FPS target, p95 frame time near/below 16.7 ms on reference devices |
| Paginated database search | p95 <= 200 ms Android; <= 100 ms Windows |
| Career load, MVP | <= 5 s Android; <= 3 s Windows |
| Peak process memory, MVP | aspirational <= 500 MB Android; <= 1 GB Windows |
| Long run | 10-year automated smoke test, then 100-year stress test |

Large-world fixture: 500 studios, 5,000 actors, 1,000 directors, 25,000 historical movies, 1,000 active projects, 400 distributors, 60 platforms, 195 markets, up to 200,000 screen records and 1 million financial records. These are benchmark inputs, not release commitments. Run increasing sizes, measure CPU, memory, database growth, frame-time spikes, sustained battery/thermal effects and calendar throughput. No individual seat/person loops across the entire world; aggregate background markets while preserving the same rules and accounting. Optimize event frequency, indexes, batch writes and data layout based on traces. Benchmark targets are proposed, not achieved.

## 21. Testing strategy

| Level | Required cases |
|---|---|
| Unit | Money rounding/overflow, RNG, demand bounds, task dependencies, contract evaluation |
| Property/invariant | No oversold seats, no duplicate screenings, balanced ledger, no double recognition, valid rights |
| Determinism | Same seed/commands give equivalent state; day vs week advancement; save/reload parity |
| Integration | C++ bridge, SQLite transactions, migrations, create/load/export career |
| Scenario | Low-budget sleeper hit, opening blockbuster, flop, multi-distributor release, clash, OTT expiry, rerun |
| NPC parity | Autonomous and player companies execute identical validated rules |
| UI | Landscape scaling, filters, event pause, accessible controls, ceremony replay without reroll |
| Recovery | Disk full, interrupted save, invalid import, cancelled simulation, duplicate command |
| Stress | Decades of history, growing databases, prolonged play and low-memory devices |

Use deterministic fixtures to force rare scenarios for testing, not scripted outcomes in normal careers. For gameplay balancing, run many independent seeds and inspect distributions of profitability, concentration, screen utilization and bankruptcies. Validate hidden information is not leaked through public queries. Use sanitizers on supported desktop builds and native crash diagnostics. Require regression tests for financial and persistence defects.

## 22. Build and release pipeline

1. Install a pinned stable Godot 4 release and export templates; select matching godot-cpp revision.
2. Configure Windows C++ compiler, SCons and standalone test build; compile a minimal GDExtension.
3. Configure Android SDK/NDK/JDK versions required by the chosen Godot release; build native ARM64 library and package it with SQLite.
4. Run a smoke scene that executes a native calculation, creates a writable database and reloads a record on Windows and a physical Android device.
5. CI runs standalone unit tests, data validation, native library build and integration smoke tests where supported. Store benchmark baselines as artifacts with configuration metadata.
6. Package debug builds for internal testing, then optimized signed release builds. Keep signing secrets outside repository; test release builds before publishing.

Future platform exports require platform-specific native libraries and signing, including a macOS/Xcode environment for iOS. Exact toolchain versions and deployment instructions must be verified against the selected engine release. Do not assume desktop native binaries work on mobile.

## 23. Security, reliability and diagnostics

Offline-first does not eliminate malformed files or local data risks. Validate imported data, use parameterized SQL, bound lengths/counts, restrict file access and avoid executing user-provided scripts in data packs. Keep logs local and omit personal identifiers or credentials. Provide clear failure messages and safe recovery. Optional crash reporting/cloud sync must be explicitly designed later. Debug tools may expose internal state only in development or clearly labelled sandbox modes.

## 24. Implementation milestones and exit gates

| Gate | Deliverable | Exit criteria |
|---|---|---|
| T0 | Toolchain spike | Native call and SQLite read/write on Windows and Android |
| T1 | Benchmark harness | Reproducible seeded workload, timing/memory baseline |
| T2 | World/calendar/save | Valid seeded world, chronological events, save/reload parity |
| T3 | Autonomous studios and production | Player and NPC complete projects with contracts and expenses |
| T4 | Release vertical slice | Show scheduling, bookings, word of mouth, provisional settlement and reconciled ledger |
| T5 | First playable | One complete career movie loop, usable landscape UI and stable saves |
| T6 | Advanced modules | OTT, premium formats, franchises, awards, reruns, richer media incrementally |
| T7 | Optimization and release readiness | Device profiling, long-run tests, balancing, signed builds |

This is a technical dependency order, not a time estimate. The distribution policy was approved on 2026-12-28 (ADR 0040); a test-only policy with the same shares served technical validation before. UI prototypes may be built throughout, while final visual polish remains deferred.

## 25. Decision and risk register

| Item | Status / mitigation |
|---|---|
| Godot + GDScript + C++20 + SQLite | Candidate selected; confirm with T0/T1 |
| Offline-first, Windows/Android first | Proposed; no backend required for MVP |
| Mobile landscape and Blue Eclipse | Confirmed |
| Same rules for autonomous and player studios | Confirmed; shared command path |
| No fixed rivals or outright/state-wise theatrical sales | Confirmed; schema and validation constraints |
| Exact revenue sharing and sleeper protection | Deferred; policy interface only |
| Demand/quality formulas, economy parameters | Open; versioned configuration and simulation tests. Implemented provisionally as `t6-demand-2` and `t6-economy-1` (ADR 0019) and `t6-ratings-1` (ADR 0020); older careers keep `t4-demand-1` and `t3-quality-1` |
| Native compilation and ABI compatibility | Risk; early Android integration test |
| Large world memory/database growth | Risk; aggregates, profiling and archival policy |
| Deterministic multithreading | Risk; stable merge and replay tests |
| Cross-platform save compatibility | Target; test schema/PRNG/rules parity |
| Brand names, trademarks and content assets | Deferred; fictional defaults and licensed assets |
| Final UI, cloud sync, owned businesses, series | Deferred or optional |

## 26. Next documents and immediate action

Next: DATABASE_DESIGN.md (ER relationships, DDL, constraints, indexes, migrations and ledger schema), then ROADMAP.md (prioritized backlog, dependencies and acceptance criteria). The first coding task is the T0 native integration spike, not the complete game. Keep an architecture decision record for each significant change and update the GDD when gameplay rules change.

**Completion note:** This is a technical design working draft derived from GDD v1.0. No code, benchmark results, final settlement policy, complete SQL schema or platform compatibility tests are claimed as completed. All interfaces, targets and technical algorithms are proposed designs requiring implementation and validation.
