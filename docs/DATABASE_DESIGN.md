# THE GREENLIGHT
## Database Design Document (DDD) — v1.0

> Every masterpiece begins with a decision.

**Status:** Working draft — pre-development  
**Baseline:** `docs/GDD.md` v1.0 and `docs/TDD.md` v1.0  
**Database:** SQLite, embedded in the C++20 simulation engine  
**Presentation:** Godot 4 / GDScript through GDExtension  
**Targets:** Windows and Android landscape first (proposed); macOS, Linux and iOS later.

## 1. Purpose and scope

The database is the persistent memory of each fictional cinema world: its companies, people, projects, contracts, screenings, bookings, money, history and scheduled activities. It must support the player and autonomous companies using the same underlying rules. It is not a replacement for the C++ simulation engine. The engine calculates and validates outcomes; SQLite records committed facts and serves queries; Godot presents authorized read models.

This document defines the relational model, integrity rules, reference SQL, indexing, migration and save strategy. The core reference DDL is executable for a foundation prototype; advanced module dictionaries are proposed logical schemas, to be converted into migrations when their gameplay rules are approved. No production schema, game implementation or device performance is claimed complete.

### Non-negotiable design constraints

- Producers retain ownership subject to explicit co-production/IP agreements. No outright theatrical acquisition or state-wise theatrical rights sale. Geography is used for operations and analytics.
- Multiple distributors can work on one movie; a screening is counted only once. Signed terms and historical settlements cannot be rewritten retroactively.
- Movie quality, popularity, ticket demand, admissions, gross, net, producer receipts, cash and profit are distinct concepts.
- Advance ticket sales never become a second source of box office gross. Refunds and reversals preserve history.
- A movie may have multiple versions and release runs; re-releases do not replace the original.
- Player and NPC companies share tables and command validation. No special rival table.
- Deferred formulas (distribution, sleeper protection, quality, demand, awards) must remain configurable and versioned, not fixed by database defaults.

## 2. Storage architecture

```mermaid
flowchart TD
    UI[Godot scenes and dashboards] --> BR[GDExtension bridge]
    BR --> APP[C++ application service]
    APP --> DOM[Domain policies and event engine]
    APP --> REP[Repository interfaces]
    REP --> DB[(Career SQLite database)]
    DB --> READ[Authorized paginated read models]
    READ --> BR
```

One authoritative SQLite database per career; a separate small local save index/settings store is optional. No server is needed for core offline play. Save files contain the seed, logical clock, rules versions, RNG state, scheduled events, command deduplication and full persistent world. Use Godot's writable `user://` directory resolved to a native path by the bridge, not packaged assets. C++ repositories use prepared statements. Only the simulation worker writes; Godot never issues direct SQL. Read-only connections or immutable snapshots expose the last committed revision. Do not keep long-lived read transactions.

Suggested layout (not user-visible path contracts):

```text
user://careers/<career_uuid>/career.sqlite3
user://careers/<career_uuid>/career.sqlite3.ready      a checked save on its way to that place (T7.5)
user://careers/<career_uuid>/backups/<kind>_<UTC>.sqlite3   earlier versions
user://settings.cfg
repository/database/migrations/
repository/database/seed_data/
```

## 3. Naming, types and units

| Concept | Convention |
|---|---|
| Tables / columns | singular snake_case |
| Primary keys | INTEGER PRIMARY KEY; stable within a career; never recycle published IDs |
| External save identity | career UUID, distinct from local integer entity IDs |
| Foreign keys | `<entity>_id`; index frequently joined child keys |
| Money | signed 64-bit INTEGER minor units + currency FK; checked arithmetic with wider intermediates |
| Percentages | integer basis points (10,000 = 100%); not a default share |
| Ratings / indicators | explicitly documented fixed-point scale, e.g. 0–10,000 |
| Time | integer simulation minutes from a versioned epoch; intervals `[start,end)` |
| Local cinema time | UTC-like simulation minute plus market timezone rules; no host timezone dependence |
| Boolean | INTEGER CHECK IN (0,1) |
| JSON | versioned TEXT for bounded extension payloads; never opaque substitutes for core foreign keys or ledger lines |
| Text | Unicode UTF-8; localized titles and names separate from identity |
| Unknown values | NULL when unknown/not applicable, not misleading zero |

Store real creation/backup timestamps separately from simulated time. Never sum unconverted currency amounts; historical FX uses directional rational quotes, not current exchange rates. Use a documented rounding rule and record residuals. Foreign key actions default to restrict/no action; historical records must not cascade away when a studio fails or a person retires. Archive or mark inactive instead.

## 4. High-level ER diagram

```mermaid
erDiagram
    CAREER ||--o{ COMPANY : contains
    CAREER ||--o{ SCHEDULED_EVENT : schedules
    MARKET ||--o{ COMPANY : home
    MARKET ||--o{ CINEMA : locates
    COMPANY ||--o{ PROJECT : leads
    PROJECT ||--o{ SCRIPT_REVISION : develops
    PROJECT ||--o{ PROJECT_ROLE : defines
    PERSON ||--o{ TALENT_CONTRACT : signs
    PROJECT ||--o{ TALENT_CONTRACT : hires
    PROJECT ||--o| MOVIE : produces
    MOVIE ||--o{ MOVIE_VERSION : masters
    MOVIE ||--o{ RELEASE_RUN : releases
    RELEASE_RUN ||--o{ SCREENING : schedules
    CINEMA ||--o{ SCREEN : contains
    SCREEN ||--o{ SCREENING : hosts
    MOVIE_VERSION ||--o{ SCREENING : plays
    SCREENING ||--o{ TICKET_INVENTORY : offers
    TICKET_INVENTORY ||--o{ BOOKING_BUCKET : records
    SCREENING ||--o| SCREENING_RECEIPT : recognizes
    SCREENING ||--o{ SCREENING_ASSIGNMENT : allocates
    DISTRIBUTION_CONTRACT ||--o{ SCREENING_ASSIGNMENT : covers
    SCREENING_RECEIPT ||--o{ SETTLEMENT_LINE : allocates
    COMPANY ||--o{ ACCOUNT : owns
    JOURNAL_ENTRY ||--o{ JOURNAL_LINE : posts
    ACCOUNT ||--o{ JOURNAL_LINE : receives
    MOVIE ||--o{ RIGHTS_GRANT : licenses
    AWARD_EVENT ||--o{ AWARD_NOMINATION : contains
```

Cardinalities are conceptual; the executable core uses shared company identities, versioned agreements and assignment rows. There is one career per database, so most world tables do not repeat career_id. The diagrams use domain names rather than claiming every advanced table is implemented.

## 5. Data groups and release phases

| Group | Core tables / planned extensions | Gate (TDD) |
|---|---|---|
| Career | career, rule_version, rng_state, scheduled_event, processed_command | T0–T2 |
| World | currency, market, location, company, company_role, person, profession, market_snapshot, fx_rate | T2 |
| Development | project, script_revision, project_role, talent_contract, project_partner, task, reservation | T3 |
| Film library | movie, movie_version, movie_credit, quality_assessment, genre/language links | T3 |
| Distribution | distribution_contract, distribution_terms, exhibition_contract, screening_assignment | T4 |
| Exhibition | cinema, screen, format, screen_format, release_run, screening | T4 |
| CineBook | ticket_inventory, booking_bucket, screening_receipt, demand and daily aggregates | T4 |
| Finance | account, journal_entry, journal_line, settlement_line, commitment | T3–T4 |
| Media | inbox_item, decision, news_item, campaign, announcement | T3–T6 |
| Advanced | rights_grant, streaming_report, franchise, character, award_event, nominations | T6 |

Core migrations should precede advanced modules; development is incremental, not a requirement to create every table before the first playable build.

## 6. Career and deterministic simulation

`career` is a singleton: UUID, seed, epoch, current minute, revision, next event sequence, active rule version, player studio, reporting currency. Store schema version separately through migration history and `PRAGMA user_version`. `rule_version` stores immutable configuration identity, hash and canonical config. `rng_state` stores PRNG algorithm/version and state or counter per named stream. Do not use platform-dependent random sampling if replay parity is required.

`scheduled_event` contains due minute, priority, stable sequence, event type, payload version and payload, optional entity IDs, and state. Process in `(due_minute, priority, sequence)` order; persist event changes and next sequence with the simulation revision. The engine rejects events in the past and unbounded same-time loops. `processed_command` stores command ID, request fingerprint, result and committed revision; a retry must not repeat money or bookings. Same ID with different request is rejected. Blocking decisions are persisted before pausing. Advancing a week must equal advancing equivalent days given the same decisions and rules.

## 7. World, companies and talent

Use `company` as the shared legal/business identity. `company_role` allows studio, distributor, exhibitor, OTT or technology roles without duplicating accounts or company identity. Initially only the player production house is controlled; owning other business types remains optional. Company role eligibility is validated by C++ commands. Home market does not restrict operational markets. Locations represent country subdivisions/cities without creating theatrical state-rights ownership.

`person` represents a human independently of their profession; `person_profession` allows actor/director/writer/technician combinations. Popularity is market-specific, craft skill and preferences may be hidden. Store historical attributes via snapshots rather than overwriting film history. Relationships are not permanent rivals; a relationship can evolve. Debut, birth, founding and contract chronology are validated against the game clock. Filmographies derive from credits, not duplicate lists.

## 8. Movie development, production and quality

A project may be pitched, declined, revised, greenlit, paused or cancelled before it produces a movie. It holds the lead company, stage and schedule. Script revisions and cast roles are separate records. Multiple companies can co-produce, with funding, ownership, profit and creative rights independently defined. Tasks and dependencies permit shooting, marketing and post-production to overlap. Talent reservations enforce exclusive time blocks; nonexclusive work may coexist when rules permit. Prevent dependency cycles.

A movie is the permanent catalogue identity, created at an approved milestone (exact milestone pending). A project produces at most one movie in v1; sequel/spin-off uses a different project. A movie version includes language, duration, technical format and approval state. Credits distinguish person and character. Quality assessment is an internal, versioned evaluation, not an audience score or a guaranteed commercial result. Keep attributes and component scores independent of the eventual formula. Public critic/audience reviews are separate. A provisional scoring policy must be labelled as such.

## 9. Distribution, exhibition and premium formats

```mermaid
erDiagram
    MOVIE ||--o{ RELEASE_RUN : has
    RELEASE_RUN ||--o{ DISTRIBUTION_CONTRACT : partners
    DISTRIBUTION_CONTRACT ||--o{ DISTRIBUTION_TERMS : revisions
    RELEASE_RUN ||--o{ EXHIBITION_CONTRACT : books
    RELEASE_RUN ||--o{ SCREENING : includes
    SCREEN ||--o{ SCREENING : hosts
    SCREENING ||--o{ SCREENING_ASSIGNMENT : shares
    DISTRIBUTION_TERMS ||--o{ SCREENING_ASSIGNMENT : terms
```

A distribution contract is an operational agreement between a producer and distributor for a release run, not a transfer of theatrical IP. Network coverage and screen allocation are separate. A signed terms revision contains effective interval, policy version, canonical parameter payload, signatures/approval evidence, expense and fee basis. The C++ policy supports fixed, weekly, performance-triggered, floor, milestone or renegotiation models once approved. No 70/50 or other default is selected here. Existing assignments retain the terms used at settlement; amendments apply prospectively to eligible screenings only, unless an explicit lawful in-game correction is posted.

Exhibition agreements are separate and define exhibitor obligations and compensation. Each screening uses one exhibition agreement and one or more distribution assignments; allocation weights must sum to 10,000 before activation. Allocation weights split the attributable distribution work/receipts and are NOT the exhibitor/producer revenue percentage. C++ validates party roles, dates, run identity, eligibility and signed terms. A future direct-release case would need an explicit policy/assignment model rather than fake distributor revenue.

Physical screens belong to cinemas, not movies. `screen_format` lists capabilities and `movie_version` declares the actual delivery format. Each screening has one reporting format through its version; combinations such as premium 3D are distinct categories. Luxury seats are a tier/amenity, not necessarily a separate format. Capacity and compatibility changes affect future shows; preserve booked inventory and historical snapshots. Use `[starts_at, blocked_until)` including runtime and turnaround; no overlapping shows on a physical screen. A theatre's operating calendar and certification rules are engine validations. Re-release creates a new `release_run`, including compatible masters, renewed contracts and release dates.

**Implemented (T6.1, migration `008_premium_formats.sql`, provisional rules `t6-formats-1`, ADR 0011):**
- `screen_format`: standard 2D and six premium formats. `format_partner` holds the fictional technology company and launch date of each.
- `market_format`: ticket price and appetite per market and format.
- `circuit_format`: a circuit's premium screens over time. They are part of the circuit's screens; a change is a new row.
- `capture_plan`: native cameras rented before the shoot.
- `technology_agreement`: one fixed-fee licence per film and format; immutable and never deleted. No share of receipts.
- `mastering_job`: the work, its due date and whether it was sent back. An approved job points to its `movie_version`.
- `movie_version`: gained `method`, `source_version_id` and `presentation` (the partner's rating).
- `programme_week`, `show_day`, `booking_hour` and `booking_day`: the format is part of the key. A film's total is the sum of its format rows, so nothing is counted twice.
- `settlement_format`: each format's share of a settlement. The rows add up to its gross, tax and net; immutable.
- Ledger accounts: `5600 Premium formats` and `4500 Technology licensing`.

**Implemented (T6.2, migration `009_streaming_rights.sql`, provisional rules `t6-streaming-1`, ADR 0012):**
- `market_streaming`, `platform_profile`, `platform_market`, `platform_subscribers`: streaming in each market, each platform's executive, tastes and launch, where it operates, and its subscribers over time.
- `license_screening`: private screenings of unseen films.
- `license_negotiation`, `license_offer`, `license_offer_market`, `license_offer_language`: the talks. Offers are immutable; an answer is a new revision.
- `rights_grant`, `rights_market`, `rights_language`: a signed licence and its scope. A grant is written as a draft, given its scope, then signed; from then on it cannot be changed or deleted. A trigger refuses a signature that overlaps another licence in time, market and language when either is exclusive.
- `license_payment`: the whole schedule, written at signing. Amounts are fixed.
- `streaming_title`, `streaming_report`: totals per licence and market, and the immutable weekly and monthly reports behind them.
- Ledger accounts: `4600`, `4700`, `5700` and `5800`.

**Implemented (T6.2, migration `010_ancillary_rights.sql`, provisional rules `t6-ancillary-1`, ADR 0013):**
- `ancillary_buyer`: networks (one market each), record labels and goods companies, with their executive, tastes and reach. `company_role` gained `television`, `music` and `merchandise`.
- `ancillary_talk`, `ancillary_offer`, `ancillary_offer_market`: the talks about one right. Offers are immutable. A film has at most one open talk per right and buyer.
- `ancillary_grant`, `ancillary_market`: a signed agreement and its markets. Like a streaming licence it is written as a draft, given its scope and signed, and cannot be changed or deleted afterwards. States: `signed`, `active`, `ended`. Rows of the kind `remake` (and the state `used`) only exist in careers from before T7.2 and have no effect any more.
- `ancillary_payment`: both halves of the fee or advance and every royalty payment.
- `ancillary_performance`, `ancillary_statement`, `tv_airing`: totals per agreement, and the immutable monthly statements and showings behind them.
- `remake_project`: unused since T7.2, when remakes were removed at the owner's request; it stays so that older careers open. A remake made before that is an ordinary film.
- `audience_snapshot`: gained the source `soundtrack`.
- Ledger accounts: `4810`, `4820`, `4830`, `4840`, `4900`, `5900` and `5950`.

## 10. CineBook and theatrical accounting

```mermaid
flowchart LR
    S[Scheduled screening] --> I[Ticket inventory by tier]
    I --> B[Hourly sales and cancellation buckets]
    B --> R[Recognized screening receipts]
    R --> A[Settlement allocations]
    A --> L[Balanced financial journal]
    R --> D[Daily and lifetime box office views]
```

No individual seat/customer rows are required across the global world. Per-tier inventory has capacity, active booked count, price and currency; booking buckets contain incremental sales/cancellations and amounts per simulation minute (coalesce at the same minute). Store minute detail near active releases for exact trailing-60-minute reporting; older detail may be rolled up under the archival policy. Report gross sales and net sales distinctly. Amounts are actual historical prices, so price changes do not alter old bookings. Cancellation refunds reference booking provenance; the engine checks refund eligibility and amount. Seat maps may be generated deterministically from counts; they are not separate sales. Attendance/no-shows remain distinct from bookings.

Screening completion recognizes valid receipts once. Advance cash receipts can post separately to an advance liability; recognition reclassifies rather than collecting money again. Gross minus ticket taxes equals net; fees outside gross are separate. Record correction/reversal entries without erasing the original. An initial receipt is unique by screening, subsequent corrections use unique business keys and signed delta records. Cancelled shows require explicit refunds and cannot be silently deleted. Aggregates group by market, local business day, movie, run, language, format and currency, then convert only for reporting. No arbitrary box office maximum; checked arithmetic protects storage limits.

## 11. Finance and settlement

Use double-entry accounting per company and currency. Each journal entry belongs to one company and one currency; lines use the same company/currency accounts. Positive debit and credit columns are mutually exclusive. Post only when total debits equal credits; posting is immutable. A reversal is a new balanced entry referencing the original. Intercompany settlement links payer/payee entries via a common business key; cross-currency transactions use explicit FX clearing and historical quote references. Store obligations and actual payments separately. Committed budgets reserve funds but are not themselves expenses.

Illustrative test-only receipt: 100 units gross, 10 tax, 90 net. A hypothetical allocation of 40 exhibitor + 5 distributor + 45 producer reconciles to 90. This is a worked example, not the shares of the game; those are 45% / 5% / the rest since T7.16 (ADR 0040). In the exhibitor's books, advance sale: debit cash 100, credit advance liability 100. On recognition debit advance liability 100, credit tax payable 10, distributor/producer payable 50, exhibitor earned revenue 40 (illustrative agency accounting). Remittance debits payables and credits cash. Producer books its own receivable/revenue and subsequent cash settlement. Actual principal/agent treatment, fee base and tax rules must be selected before production balancing.

`settlement_line` records the signed allocation amount, recipient, kind, source receipt/correction, policy revision and calculation trace. Sum eligible allocations against the defined base before settlement is posted. Tax allocations outside net must not be counted again. Co-producer and talent profit participation follow separate contracts. Profit calculations use recognized revenue minus applicable costs, never worldwide gross. Use immutable source keys for idempotent recognition and settlement. Do not recalculate history when tuning formulas.

## 12. Advanced logical schema (planned migrations)

Notation: `id` is INTEGER PK unless a composite key is shown. `->` denotes FK. All timestamps are simulation minutes, all amounts use minor units with explicit currency, and `version` fields refer to the applicable policy/schema. These dictionaries specify proposed columns and business keys; exact SQL for advanced tables is deferred to their module design. Core SQL below does not implement these tables.

| Table | Proposed columns / keys and relationships | Integrity / purpose |
|---|---|---|
| location | id, market_id -> market, parent_id -> location, kind, name, timezone_key | Acyclic hierarchy; city/state analytics only |
| market_snapshot | market_id, at_minute (PK), population, income_minor, currency_code, inflation_bp, demand_index, ott_adoption_bp | Historical indicators; valid bounds |
| fx_rate | id, base_currency, quote_currency, at_minute, numerator, denominator, source; UNIQUE(base,quote,time,source) | Positive rational quote, no floating money |
| person_attribute | person_id, attribute_key, at_minute (PK), value, visibility, rule_version_id | Hidden/public skill snapshots |
| person_popularity | person_id, market_id, at_minute (PK), rating | Market-specific fame |
| relationship | id, from_company/person, to_company/person, type, strength, at_minute | Use typed endpoint link tables or checked FK alternatives, not dangling polymorphic IDs |
| company_market | company_id, market_id, role (PK), capacity, reputation | Operational network access, not rights sale |
| project_pitch | id, project_id, from_person_id, to_company_id, status, proposed_at, responded_at | Multiple pitches; accepted authority validated |
| project_partner | project_id, company_id (PK), funding_terms_id, ownership_bp, profit_bp, authority_terms | Separate capital and profit allocations |
| project_role | id, project_id, role_name, character_id nullable, requirements | Multiple roles per film |
| talent_offer | id, project_role_id, person_id, revision, status, fee_minor, currency_code, payload_version, payload | Immutable offer revisions |
| talent_contract | id, project_id, project_role_id, person_id, company_id, signed_at, start_at, end_at, fee_minor, currency_code, terms_version | Multi-film options and bonuses via child terms |
| resource_reservation | id, person_id, project_id, starts_at, ends_at, exclusive, state | Prevent incompatible overlap |
| production_task | id, project_id, kind, state, planned_start, planned_end, actual_start, actual_end, cost_commitment_id | Independent workstreams |
| task_dependency | task_id, prerequisite_id (PK) | DAG enforced by engine |
| production_incident | id, project_id, task_id, event_id, kind, resolution, cost_minor, currency_code | Delays and consequences |
| language / genre | code PK, display_name | Reference dictionaries; film/project many-to-many links |
| movie_credit | id, movie_id, person_id, role_kind, character_id, billing_order | Stable credits, filmography query |
| quality_assessment | id, movie_id or version_id (one required), rule_version_id, assessed_at, overall_score, visibility | Hidden quality separate from demand |
| quality_component | assessment_id, attribute_key (PK), score | Flexible quality weights |
| certification | id, movie_version_id, market_id, classification, status, approved_at | Market-specific eligibility |
| campaign | id, project_id, market_id, channel, start_at, end_at, budget_minor, currency_code | Marketing spends link to ledger |
| announcement | id, project_id, company_id, kind, scheduled_at, published_at, visibility | Actual publication separate from plan |
| audience_snapshot | movie_id, market_id, at_minute (PK), awareness, anticipation, sentiment, purchase_intent, satisfaction, sample_count | Distinct demand inputs |
| demand_bucket | id, movie_id, market_id, time_bucket, cohort_key, potential, unmet, rule_version_id | Shared audience pool validated in engine |
| distributor_network | distributor_id, exhibitor_id, market_id (PK), strength | Potential access only |
| format_partner | format_id, company_id (PK), available_from, available_until | Fictional tech partners; era availability |
| mastering_job | id, project_id, source_version_id, output_version_id, partner_id, task_id, state | Conversion costs/approval |
| technology_agreement | id, movie_id, company_id, format_id, start_at, end_at, terms_version, fee_policy | Separate from distribution |
| operating_hours | id, cinema_id, weekday, local_start_minute, local_end_minute, effective_from | Local schedule rules |
| release_market | run_id, market_id (PK), starts_at, ends_at, status | Staggered expansion without rights sale |
| booking_interest | movie_id, market_id, at_minute (PK), interested_count | Not ticket sales |
| refund_event | id, inventory_id, booking_source_key, at_minute, quantity, amount_minor, reason | Prevent excessive refund |
| daily_box_office | run_id, market_id, local_day, format_id, language_code, currency_code (PK), gross_minor, tax_minor, admissions, shows | Rebuildable summary with corrections |
| commitment | id, company_id, project_id, source_key, amount_minor, currency_code, remaining_minor, status | Budget reservations, not expenses |
| settlement_payment | id, settlement_line_id, paid_at, amount_minor, currency_code, journal_entry_id | Partial payments supported |
| rights_grant | id, movie_id, grantor_id, grantee_id, rights_kind, starts_at, ends_at, exclusive, agreement_version | Streaming only (other rights: `ancillary_grant`); no theatrical outright rights sale |
| rights_market / rights_language | grant_id, market_id or language_code (PK) | Explicit scope sets; no implicit wildcard ambiguity |
| license_offer | id, movie_id, platform_id, producer_id, revision, status, amount_minor, currency_code, terms | Offers/counteroffers |
| license_payment | id, grant_id, due_at, amount_minor, currency_code, status, source_key | Fixed fees, bonuses and renewal obligations |
| streaming_report | grant_id, market_id, period_start, period_end (PK), views, viewing_minutes, completions | Contract-qualified metrics |
| franchise | id, name, theme, owner_id, origin, standing | One owner; crossovers use `crossover_permit` |
| franchise_phase | id, franchise_id, ordinal, name | UNIQUE franchise + ordinal |
| franchise_film | id, franchise_id, phase_id, relation, follows_id, partner_id, continuity, story_order, project_id nullable | A plan until it has a project; story vs release chronology |
| story_character | id, franchise_id, name | Separate from performer |
| character_appearance | movie_id, character_id, person_id, role_kind (PK) | Recasts/cameos/crossovers |
| inbox_item | id, company_id, source_event_id, kind, visibility, created_at, read_at, payload_version, payload | Deduplicate appropriate source event |
| decision | id, inbox_item_id, blocking, status, resolved_at, command_id | Pause until resolved if required |
| news_item | id, source_event_id, published_at, reliability, visibility, template_key, rendered_text | Rumours do not mutate facts |
| social_summary | movie_id, market_id, time_bucket (PK), sentiment, mentions, engagement | Aggregate reactions |
| award_event | id, organizer_id, edition, scheduled_at, eligibility_rule_version, status | Persist results before playback |
| award_category | id, award_event_id, name, subject_kind, rules_version | Distinct categories |
| award_submission | id, category_id, movie_id, company_id, submitted_at, status | Eligibility validation |
| award_nomination | id, category_id, movie_id, person_id nullable, credit_id nullable | Typed candidate identity |
| award_result | id, category_id, nomination_id, rank, finalized_at | Unique ranks as policy permits; no reroll |
| industry_record | id, record_kind, scope_key, movie_id, run_id, achieved_at, value, currency_code nullable | Derived from validated facts; tie policy pending |

**Implemented (T6.3, migration `011_franchises.sql`, provisional rules `t6-franchise-1`, ADR 0014):**
- `franchise`, `franchise_phase`: a series with one owner. Names are unique. `standing` is empty until a film has been judged.
- `franchise_film`: a planned film, and the project it became. Once the film is finished, its place in the franchise is fixed; a cancelled project turns back into a plan. A dropped plan stays on record.
- `franchise_standing`: the immutable history of the standing, one row per verdict or dropped announcement.
- `story_character`, `project_character`, `character_appearance`: the characters, the part each one has in a project, and the permanent record of who played whom.
- `franchise_teaser`: the scene after the credits, at most one per project.
- `crossover_talk`, `crossover_offer`, `crossover_permit`: talks, immutable offers and signed permissions. A film has at most one open talk and one active permission.
- `audience_snapshot` and `project_plan` were rebuilt to allow the new sources and the new origin.
- Ledger account: `4850`.

**Implemented (T6.5, migration `012_rereleases.sql`, provisional rules `t6-rereleases-1`, ADR 0015):**
- `release_run`: gained the kind `re_release`, `marathon_id` and `print_rating`. A film has exactly one original run. A completed or withdrawn run, and its rows in `release_market`, can no longer be changed.
- `release_market`: gained `interest_bp`, the interest in a returning film compared with a new one (10000 for a first run).
- `rerelease_reason`: why people come again, for each run and market. The parts add up to the interest.
- `movie_version`: gained `edition` (original, restored, director's cut) and the methods `restoration`, `recut` and `dub`.
- `edition_job`: a restoration, director's cut or dub being made.
- `marathon`: films of one series that return together. Each has its own run.
- `rerelease_proposal`: a distributor's wish to show a film again, the advance it offers, and how much has been paid back. Once answered, only that amount can grow.
- `viral_moment`: an old film that everybody talks about.
- `movie_market_run` (view): every run in every market, with the headline market of films from before the career. Lifetime totals are summed from it and never stored.
- `audience_snapshot` was rebuilt to allow the new source.
- Ledger account: `5650`.

**Implemented (T6.6, migration `013_media.sql`, provisional rules `t6-media-1`, ADR 0016):**
- `news_item`: a story with its topic, how certain it is (official, reported, rumour), and the table and row it comes from. The same story about the same row exists once. Published news never changes.
- `press_outlet`: the critics of the world and of each market. What each cares about is known; how strict it is stays private.
- `press_review`: one review for each outlet and film.
- `rumour`: what people say about a studio's plans, when it was denied, and how it ended. Whether it was a leak or a guess is private. No column names a project the public does not know.
- `showcase`, `showcase_item`, `showcase_effect`: a planned or held showcase, its line-up with the reactions, and what each film gained in each market. Fixed once it was held.
- `social_summary`: for each week, market and film, how many people talked about it and in what mood. It replaces the version sketched above: films are followed from their announcement on, so it refers to projects.
- `industry_record`: the most tickets sold, by market. A new record is a new row that points to the one it beat.
- `milestone`: round numbers and firsts of studios, films and people.
- `audience_snapshot` was rebuilt to allow the new sources.
- There is no `announcement` table. Publication is recorded where it happens: in `project_plan`, `campaign`, `release_run`, `franchise_film` and `showcase`.

**Implemented (migration `014_exchange_rates.sql`, provisional rules `t6-fx-1`, ADR 0018):**
- `exchange_rate`: how much of a currency one US dollar buys, in millionths, for each month. Rows are never changed or deleted. A career made before schema 14 has none and goes on comparing ticket prices.
- Contracts and settlements still store both amounts, so an old deal never depends on today's rate.

**Implemented (migration `015_economy.sql`, provisional rules `t6-economy-1` and `t6-demand-2`, ADR 0019):**
- `economy`: one row with the size of money (`money_scale`, 15). Prices in the rules are counted in tickets and multiplied by it. A career made before schema 15 has no row, which means 1.
- `project_plan` was rebuilt to allow the budget class `mega`.
- `market_exhibition.rule_version_id` says which audience rule a career plays by: 15 (`t4-demand-1`) or 26 (`t6-demand-2`).

**Implemented (T6.7, migration `016_long_term_industry.sql`, provisional rules `t6-longterm-1`, ADR 0021):**
- `person.stops_at`, `person.retired_at`, `company.closed_at`: when somebody takes no new work, when they are retired, and when a studio closed. Triggers keep the retired retired and the closed closed.
- `studio_profile.trouble_since`: since when a rival studio cannot pay for the smallest film.
- `industry_base`: how many people of each profession and how many studios each country had when counting began. Newcomers and new studios keep the industry near that size.
- `market_course`: where a country's cinema-going is heading, from when until when. A course that was taken never changes.
- `industry_change`: newcomers, farewells, retirements, new professions, studios that opened, closed or changed their plans. Changes of plans are private.
- `market_year`, `studio_year`: the closed books of a year. Never changed.
- `account_total`: what every ledger account holds, written by the trigger that posts an entry. The journal stays the truth, and importing a save compares both.
- `reputation_history` allows the reasons `passing_year` and `quiet_year`; `news_item` allows the topic `industry`.

**Implemented (T6.8, migration `017_cinebook.sql`, provisional rules `t6-cinebook-1`, ADR 0022):**
- `extra_show_request`: a studio asks the cinemas of one country for more shows. One open request for each run and country; an answered one never changes.
- `extra_show_answer`: what every chain said (`agreed`, `not_full`, `no_halls`, `already_added`), with shows and seats.
- `extra_show`: the halls a chain opens early or late for a film on one day, in one format, with one or two shows each.
- `booking_milestone`: round numbers of advance tickets and the hour they were passed.
- `show_day`: `extra_shows` and `extra_seats` are part of `shows` and `capacity`; `latest_sold` and `latest_cancelled` are what the last daily booking added, so that figures can follow the hour.
- `release_market`: `booked_total`, `booked_gross_minor`, `advance_sold`, `advance_gross_minor`. They always equal the sums of `booking_day`; older saves fill them from it.
- `release_run.seats_short_at`: when the studio was told that seats run out.

**Implemented (T6.9, no migration, provisional rules `t6-countries-1`, ADR 0023):**
- A `rule_version` with id 30 marks a career whose countries have their real number of screens. Careers without it keep the cinemas, pay and taste they were made with.
- Several markets may share a row of `currency`, and therefore one row of `exchange_rate` per month. Nothing identifies a market by its currency.
- `is_player`, `visits` and `screens` in the read model `markets` are worked out from the tables above; nothing new is stored.
- The career connection has settings of its own (`SqliteDatabaseConfig::career()`, ADR 0007): 96 MB of page cache, a log that is copied into the save on a thread of its own every 8,000 pages (`WalCheckpointer`, T7.1), and one query plan for each statement whatever its values. WAL and `synchronous=FULL` stay.

**Implemented (T6.10, migration `018_crew_and_vfx.sql`, provisional rules `t6-crew-1`, ADR 0024):**
- `project_role`, `movie_credit`, `person_profession`, `industry_base` and `industry_change` allow `cinematographer`, `composer` and `editor`; `award_category` allows `best_cinematography`, `best_music`, `best_editing` and `best_effects`; `company_role` allows `effects`. These tables were rebuilt to widen their checks; every row keeps its id.
- `effects_house`: teams, hidden skill and hidden reliability of a company for visual effects. No read model of the player shows the last two.
- `project_plan.effects_level`: how much of a film is effects, 0 to 3.
- `effects_request`: a studio asks for prices. One open request for each film.
- `effects_bid`: what one company named, the lower price it was asked for (once) and its answer.
- `effects_contract`: price, days, first day, due day, days late, what was paid and what came back. A film has at most one that is not cancelled. A finished contract never changes and cannot be deleted.
- `commitment` keys `effects:<contract>` hold the part of the price that is not paid yet.

**Implemented (T6.11, migration `019_publicity.sql`, provisional rules `t6-publicity-1`, ADR 0025):**
- `publicity_item`: one row for each poster, teaser, song, trailer and final trailer of a film: its day, status (`planned`, `released`, `cancelled`), cost, how people took it, the share of the day's attention, the rival it shared the day with, how many more people know the film, and for a song its title, its music director and its listeners. A film has each of them once (songs: one for each number) that is not called off. A row that came out or was called off never changes, and none can be deleted.
- `audience_snapshot.source` allows `poster`, `teaser` and `song`; the table was rebuilt to widen its check, and every row keeps its id.
- `project_plan.trailer_at` and the `trailer` rows of `campaign` are written as before, for the first and (campaign only) the final trailer.
- The read model `publicity` shows rivals' items only when they are out, and never what they cost or how many people they won. The days of rivals' planned teasers and trailers come from `get_publicity_options`.

**Implemented (T6.4, migration `007_awards.sql`, provisional rules `t6-awards-1`, ADR 0010 and its addendum):**
- `award_body`: scope `national` (one per market), `international` (exactly one, no market) or `festival` (three, hosted by the largest markets).
- `award_event`: one edition per body and year. It holds:
  - the eligibility window and the reminder, entries-close, nomination, festival opening and ceremony dates, with checks on their order;
  - its status: `open`, `nominated`, `complete` or `skipped`.
- `award_category`: adds `grand_prize` and `jury_prize` for festivals.
- `award_entry`: plays the planned `award_submission` role. One row per edition and film, with the fee, the campaign and the currency; immutable and never deleted. Only entered films are judged.
- `award_nomination`: holds the hidden jury score; immutable.
- `award_result`:
  - one winner per category, with `prize_minor` and `prize_currency_code`;
  - a trigger requires the winner to be a nominee of its category;
  - immutable, so playback cannot reroll a result.
- `reputation_history`: gained the reasons `award_nomination`, `award_win`, `festival_selection` and `festival_prize`.
- `audience_snapshot`: gained the source `festival` for festival buzz.
- Ledger accounts: `4400 Award prizes` and `5500 Awards and festivals`.

Rights scopes: overlapping time intervals + intersecting market sets + intersecting language sets + incompatible exclusivity are rejected by C++ within the write transaction. A renewal is a new grant. A fixed signed license does not automatically reprice. Festival entries and premieres use event/submission records; series, owned OTT/cinemas and cloud sync remain future options. News uses authorized visibility; offline saves are not intended to be tamper-proof.

## 13. Core reference DDL

The companion `schema_core.sql` is a fresh-database reference for T0–T4, not a migration to run against an existing career. It deliberately omits advanced dictionaries above and some domain guards that require cross-row C++ validation. It uses SQLite foreign keys, row constraints, indexes and a small number of triggers. See section 14 for transaction-level rules. The engine must pin/test the chosen SQLite build. The schema creates no production balancing data or fictional world. A fresh initialization command must insert reference rows and the singleton career in a transaction.


## 14. Constraints and transaction boundaries

| Invariant | Enforcement in core / planned engine |
|---|---|
| Valid foreign references | SQLite FK on every connection |
| Unique entity and source keys | PK / UNIQUE |
| Nonnegative capacity, bounded inventory | CHECK per row; C++ checks total tier capacity against screening snapshot |
| Physical screen overlap | Core SQL insert/update triggers; engine also checks runtime and turnaround |
| Valid version and release identity | Composite FK; engine checks approval, compatible screen, market certification |
| Distributor terms belong to assigned run | Composite FK; engine checks role, signed/effective dates and sum of weights |
| No exclusive OTT overlap | Engine transaction validation and the `rights_grant_no_overlap` trigger (T6.2) |
| The same television, music or merchandise right is not sold twice | Engine transaction validation and the `ancillary_grant_no_overlap` trigger (T6.2) |
| No overlapping incompatible talent contracts | Engine transaction validation in future module |
| Balanced journal | Core posting trigger; C++ checked arithmetic before posting |
| Posted ledger immutable | Core triggers on entries and lines |
| Receipts and signed terms immutable | C++ repository append-only policy; additional guards planned |
| Once-only recognition | UNIQUE screening receipt and source keys; corrections use explicit delta rows |
| Correct settlement amount | Engine checks totals against source receipt/correction and versioned fee basis |
| No duplicate commands | Command ID + fingerprint persisted with result |
| No future events processed past blocking decision | Calendar service and atomic event transactions |

SQL does not automatically enforce every gameplay rule. Never expose raw write access to the UI. A command validates the expected revision, opens a write transaction, validates affected rows, performs all changes including ledger/event/PRNG updates, increments revision, records the command result, commits, then publishes a read-model notification. On any error roll back everything. Use `BEGIN IMMEDIATE` for authoritative writes where appropriate. Balances are read from `account_total`, never by adding up the journal again (T6.7). Commands that post a journal must create draft entry and lines, check balance and mark posted in the same transaction; never commit partial drafts as financial truth. Explicitly prevent source-key reuse with mismatched payloads. Core reference schema is not a substitute for these services.

Booking operation: atomically update inventory only if `booked + quantity <= capacity`, then upsert the correct timestamp bucket within the same transaction; validate price, screening state and time. Refund decrements active bookings only where eligible and records the amount and provenance; full refund provenance table is a planned extension. Use checked C++ arithmetic, not unchecked SQL multiplication for large monetary values. On recognition, freeze valid amounts and attendance, insert receipt once, create reconciled settlement allocations, and post journal entries. Use separate payment events for cash. All modifications occur in one authoritative transaction per event boundary.

## 15. Query design and indexes

| Query | Access path |
|---|---|
| Active productions by studio | project(lead_company_id, stage, id) |
| Movie title browse | movie(title COLLATE NOCASE, id); Unicode-aware search to be tested |
| Movie release history | release_run(movie_id, starts_at) |
| Screen availability | screening(screen_id, starts_at, blocked_until), active rows |
| Run screening timeline | screening(run_id, starts_at) |
| Live booking leaderboard | booking_bucket(at_minute, inventory_id), join inventory and screening; rollup when measured |
| Next scheduled event | partial event index on pending due_minute, priority, sequence |
| Company ledger | journal_entry(company_id, at_minute, id) and journal_line(account_id, entry_id) |
| Distributor/recipient settlement history | settlement_line(recipient_id, receipt_id) |
| Filmography | planned movie_credit(person_id, movie_id) |
| Talent availability | planned reservation(person_id, starts_at, ends_at) |
| Rights conflict | planned rights_grant(movie_id, rights_kind, starts_at, ends_at) plus scope indexes |
| Daily market dashboard | planned daily_box_office composite key and market/day index |

Add child FK indexes based on actual delete/join patterns and use EXPLAIN QUERY PLAN. SQLite NOCASE is not full Unicode case folding; use normalized search keys or a tested Unicode search extension if needed. Use keyset pagination with stable IDs; avoid loading entire world into Godot. FTS5 is optional subject to compile support. Build summaries from committed authoritative records, not animated UI counters. Never multiply join rows by joining several many-to-many dimensions before aggregating.

Example trailing-hour sales (raw minute buckets, current revision):

```sql
SELECT r.movie_id, SUM(b.sales) AS gross_bookings,
       SUM(b.sales-b.cancellations) AS net_bookings
FROM booking_bucket b
JOIN ticket_inventory i ON i.id=b.inventory_id
JOIN screening s ON s.id=i.screening_id
JOIN release_run r ON r.id=s.run_id
WHERE b.at_minute > :now_minute-60 AND b.at_minute <= :now_minute
GROUP BY r.movie_id
ORDER BY gross_bookings DESC, r.movie_id;
```

Example lifetime gross per original currency, including corrections without fan-out:

```sql
WITH totals AS (
  SELECT id, screening_id, currency_code, gross_minor FROM screening_receipt
), corrections AS (
  SELECT receipt_id, SUM(gross_delta_minor) AS delta FROM receipt_correction GROUP BY receipt_id
)
SELECT s.movie_id, t.currency_code,
       SUM(t.gross_minor+COALESCE(c.delta,0)) AS lifetime_gross_minor
FROM totals t JOIN screening s ON s.id=t.screening_id
LEFT JOIN corrections c ON c.receipt_id=t.id
GROUP BY s.movie_id,t.currency_code;
```

For original versus re-release filter/join the run kind; for worldwide reporting convert using an approved historical FX convention. At extreme amounts use checked wider accumulators outside SQL if needed. No mixed-currency total is valid by itself.

## 16. Save, restore and migrations

- Enable `PRAGMA foreign_keys=ON` before transactions on every connection. Test journal mode, busy timeout and durability configuration on Windows/Android; do not weaken durability blindly. WAL is a candidate, not mandatory.
- Commit world state at event boundaries; autosave is the last committed state, not a second independent simulation snapshot. Manual save flushes through the same service.
- For export and backups, use SQLite Backup API or coordinated close/checkpoint; never copy only the live main file while a WAL may hold committed changes. Include career UUID, schema/rule versions and manifest. Export to temporary file and atomically publish only after successful validation where filesystem permits.
- Validate imported save size, path, schema version, integrity, foreign keys, required rules and invariants before activation. Reject newer unsupported versions; do not execute untrusted SQL scripts. Earlier versions are kept by themselves (T7.5, ADR 0030, provisional): the last three made while playing and two of each other kind, at most 1 GB of a kind, none that would leave less than 300 MB free. The kind is in the name of the file: `auto_`, `pre_migration_`, `replaced_`, `before_return_`, `damaged_`. Each copy goes through the same checks as an imported file before it counts.
- A career's file is never written over. The present one is moved aside, then the new one takes its place; the next start finishes what was interrupted. A leftover `-wal` is moved with its own file or removed, so that it never meets another save.
- Schema migrations are numbered, reviewed SQL plus engine data transforms where needed. Record version/checksum/application time in migration history (planned table) and `user_version`. Backup before applying; transactional migration updates schema and version together. Test upgrades from supported versions; never migrate the only copy. Rule versions are independent from schema versions. New rules must not silently reprice past contracts.

Suggested migration sequence:

| Migration | Scope | Gate |
|---|---|---|
| 001 | Reference data, career metadata, identity, event queue | T0–T2 |
| 002 | Production, talent, tasks and credits | T3 |
| 003 | Accounts, journal, commitments | T3 |
| 004 | Release runs, formats, screens, contracts and allocations | T4 |
| 005 | Booking, receipts, corrections, settlement and reporting | T4 |
| 006+ | Media, licensing, premium expansion, franchises, awards and legacy | T6 |

The companion SQL is a consolidated reference at schema version 1, not these final numbered migrations. Split and version it before first production save; do not run the listed migrations on top of the consolidated reference unchanged.

## 17. Data volume and performance

Use aggregates rather than a row per audience member or seat. Minute booking buckets are retained where live reporting requires them; historical detail can be rolled into daily summaries only after a documented retention/reconciliation policy is approved. Keep financial entries, receipt provenance and contractual history sufficient to audit all totals. Completed screenings may move to compressed historical summaries only if authoritative source/rebuild rules preserve lifetime and run totals and required financial traceability. No deletion policy is finalized. Historical world generation must use the same integrity constraints as live play.

The TDD proposes MVP and larger stress-test fixtures, including up to 200,000 screen records and one million financial records in a large-world test. Use incremental dataset sizes and fixed seeds. Measure median/p95 query latency, write throughput, database growth, peak memory, frame time and sustained Android battery/thermal behaviour. MVP targets from TDD: p95 search <=100 ms Windows / <=200 ms Android; career load <=3 s / <=5 s; peak memory aspirational <=1 GB / <=500 MB. These targets are not achieved measurements. Avoid one connection/thread per company; one writer, bounded readers. Batch writes and index only demonstrated access paths. Test real low/mid-range devices before committing maximum world size.

**Implemented (T7.1, migration `020_archive.sql`, ADR 0026):** the retention rule this section asks for. Only details of rival companies older than a full calendar year are condensed; how long they stay is provisional.
- `archive_rule`: one row. `keep_years` (1; 0 means for ever) and `detail_from`, the first minute whose details are complete. The line only moves forward.
- `release_week`: one row for each run, country, week from Friday and format, with the sums of its days. Never changed or deleted.
- `archived_run`, `archived_licence` (with the minute until which its weeks became one row for each country) and `closed_books` (company, currency, minute): what has been condensed. Triggers accept only what lies before `detail_from`, and never the player's studio.
- The settlements of a contract become one with the source key `archive:<contract>`; the entries of a company become one closing entry a year in the group `archive`, dated the last minute of that year, with what is left on every account. A second entry (source key ending in `:result`) moves income, costs and the exchange of currencies to the owner's equity `3000`, so these accounts do not grow for a hundred years. A payment or audition that named one of them names the closing entry now.
- The triggers that keep days, settlements, reports and entries from being deleted still do. They let a row go only when what it belongs to is marked as condensed, and `line_condensed` takes the line off `account_total`, so a balance is the sum of its lines at every moment.
- New indexes answer "who points to this row" for the rows that are deleted (`journal_reversal`, `obligation_entry`, `audition_entry`, `inbox_event`, `extra_show_request_shows`) and questions about one film or buyer (`release_run_by_project`, `rights_grant_by_spending`, `ancillary_grant_by_spending`).
- Freed pages are used again; the file does not shrink.

**The economy of a studio (T7.2, migration `021_studio_economy.sql`, ADR 0027):**
- `studio_finance`: at most one row for a studio: bills it could not pay (`unpaid_minor`, `unpaid_since`) and, for a rival, since when its owners are closing it (`closing_since`).
- `loan`: amount, rate, dates and number of parts, all fixed when it is taken; what is still owed, what is late, the interest charged so far; `open`, `repaid` or `written_off`. Triggers keep the terms and the row itself.
- `owner_payment`: profit taken out of a studio. Never changed or deleted.
- New accounts: `2100` bank loans, `2200` unpaid bills, `3100` profit to the owners, `5960` interest, `5970` offices and staff. Entries belong to the group `money:<company>`. Source keys: `loan:<id>`, `loan:<id>:<year>-<month>`, `running:<company>:<year>-<month>`, `owners:<id>`, `closing:<company>:…`.
- `industry_change.detail` says why a studio closed (`owners`) and which new one is `wealthy`.
- New indexes for questions that read a whole career: `pitch_by_previous`, `offer_by_role`, `award_result_by_day`.

**Companies the player founds (T7.4, migration `022_owned_businesses.sql`, ADR 0029):**
- `business_year`: what every effects company, cinema chain and founded label took in a full year, in tickets, with its size in that year and without the films of its own owner. Three years of it make a usual year.
- `music_label`: how many artists a founded label has. The large labels of the world have no row.
- `ownership`: who founded a company when and for how much, what was spent on it since, what it sent and what its owner paid for it, up to which entry its books are settled, and its open bills. A company has at most one open ownership (`ownership_now`). Triggers keep the terms, make an ended ownership final, and never let a row go. A founded company is an ordinary `company` with its role, and with a row in `effects_house`, `cinema_circuit`, `music_label` and `ancillary_buyer`, or `platform_profile` and `platform_market`.
- `business_month`: the statement of one company and one month, in its own currency and in that of its owner. It never changes and never goes.
- New accounts: `1500` companies owned, `4310` snacks, drinks and records, `4750` profit of companies, `4760` and `5990` gain or loss when one is sold, `5980` losses of companies. What members of a founded platform pay goes to `4700` like that of all platforms. Entries belong to the group `business:<ownership>`. Source keys: `business:<ownership>:founded`, `:opening`, `:<minute>`, `:<minute>:owner`, `:grown:…`, `:trained:…`, `:sold`, `:lost`, `:bills`.
- An older career gets its last full year from the books when it is opened.

**Cast size (T7.6, migration `023_cast_size.sql`, ADR 0031):**
- `project_role.dropped_at`: when a part of a planned film was taken out. The row stays, so that the same part can come back. No contract, waiting offer or character belongs to a dropped part.
- A film can have several rows of the kinds `director`, `lead_actor` and `supporting_actor`, told apart by `billing_order`.

**Film shares (T7.7, migration `024_film_shares.sql`, ADR 0032):**

- `talent_offer.share_bp`, `share_from` (`costs` or `first_day`) and `round`: what is offered beside the fee, and the how-manieth offer it is. In the first round the share is 0 until both sides have agreed.
- `offer_counter(offer_id, round, …)`: the terms somebody named instead, the offer they answer, whether that person signs for it when the studio refuses (`takes_offer`), and how it ended (`accepted`, `refused`, `new_terms`, `lapsed`, `withdrawn`). At most one waits per offer. A trigger ends it when the offer ends in another way.
- `film_share(contract_id, …)`: who gets how much of a film, with what was earned and what was paid so far. Triggers refuse more than 5% for one film, changed terms, and money taken back.
- Account `5150` "Film shares". The key of a payment is `share:<contract>:<minute>`.

**Film plans (T7.9, migration `025_film_plans.sql`, ADR 0034):**

- `second_genre_code` in `project`, `movie`, `project_pitch` and `franchise_film`: empty for films of one genre, never the same as the main one.
- `project_role.character_name` and `movie_credit.character_name`: who an actor plays. In a franchise the character itself is known (`project_character`), and these stay empty.
- `shoot_plan(project_id, …)`: the levels of crew, sets and places (0 to 5), the days, when the player chose them (`planned_at`, empty while it is only a suggestion), and `least_tickets`, the size promised to people who work for a share. Films of rivals have no row. The cost and the size stay in `project_plan` and `project.budget_minor`.

**Wishlist, total collection and phases (T7.10, migration `026_wishes_totals_phases.sql`, ADR 0035):**

- `talent_wish(company_id, person_id, …)`: who is on the list, since when, how famous they were then, and whether they were busy yesterday, so that a letter comes once when they are free again.
- `run_collection(movie_id, run_id, …)`: what one run sold in all countries together, in the money of the player's country (`total_minor`), in dollars (`dollar_cents`), and how much of it in the studio's own country (`home_minor`). Written once, when the run ends, at the rates of that day; triggers refuse any change. `run_id` is empty for films from before the career. A run that is still on has no row and is added up when it is read.
- `franchise_phase.announced_at`, `ended_at` and `outcome` (`kept`, `broken` or `given_up`), and `franchise_film.planned_for`, the first day of the promised quarter.
- `franchise_standing.reason` also knows `phase_kept`.

**Women and men, and specialities (T7.11, migration `027_gender_and_specialities.sql`, ADR 0036):**

- `person.gender` (`female` or `male`): set for everybody when a career is made or opened. `project_role.part_gender`: who a part is written for, empty for anyone. `story_character.gender`: who a character of a series is, empty until somebody played it or the player chose.
- `person_speciality(person_id, genre_code, place, since)`: one to three genres for each person, `place` 1 first. Rows are only added.

**Faster lookups (T7.12, migration `028_faster_lookups.sql`, ADR 0037):** four indexes and no new data. `commitment_open_by_project` (what a film has still to pay), `scheduled_event_by_subject` (the event of one edition or deal), `exhibition_agreement_showing` (chains that show something now) and `news_item_front` (a page of the news). The views `public_release` and `movie_market_run` are for questions about all films. For one film, `career_queries.cpp` asks the tables behind them.

**Dubbed versions before a film opens (T7.13, migration `029_dubbed_releases.sql`, ADR 0038):**

- `project_dub(project_id, language_code, …)`: a dub ordered for a film that is being edited or is in its first run, with its cost, the day it was ordered and the day it is due. `state` is `active`, `done` or `cancelled`. A finished one points to its `movie_version` (method `dub`); triggers refuse any later change. Each language once for a film.
- `release_market.shown_in`: how a country sees the film (`original`, `subtitles` or `dub`). Empty for releases that were planned before this was written down.
- `edition_job` still holds the dubs that are ordered for old films. `film_dubs` in `dubbing.cpp` reads both together.

**Earnings and what an audition showed (T7.16, migration `030_talent_earnings.sql`, ADR 0040):**

- `person_earning(person_id, before_minor, earned_minor, currency_code, rule_version_id)`: what somebody earned in their career, in the money of the player's country. `before_minor` is an estimate for films from before the career and never changes; `earned_minor` grows with every fee and share on the day it is paid. Whoever never earned anything has no row.
- `audition.saw_acting`, `saw_presence`, `saw_kind` (0..10000): what the studio saw. Empty for auditions held before this was written down.
- `distribution_terms`: new contracts carry the approved `fixed_45_5_50` with `test_only = 0` and rule version 42. Rows with `test_only = 1` and rule version 16 were signed before 2026-12-28 and keep the same shares. The column stays for them and for tests.

**My Studio (T7.17, ADR 0041):** nothing is stored. The read models `studio_board`, `studio_films` and `studio_countries` and the report `my_studio` are worked out from films, runs, reviews, awards, records, agreements and the closed years. Saves stay at schema 30.

**Release calendar (T7.18):** nothing is stored. The read models `coming_films` and `coming_fridays` are worked out from planned runs and signed streaming licences. Saves stay at schema 30.

**Co-productions (T7.19, migration `031_co_productions.sql`, ADR 0042):**

- `partner_talk(project_id, lead_id, partner_id, opened_at, mood_bp, status, awaiting, closed_at, reason)`: talks of two studios about one film. `status` is open, signed, declined, withdrawn or expired; at most one row of a film is open. `mood_bp` is how much the rival likes the other studio and is never shown.
- `partner_offer(talk_id, revision, from_side, is_final, cost_bp, income_bp, created_at, expires_at)`: every offer of both sides. Rows never change.
- `coproduction(talk_id, project_id, lead_id, partner_id, signed_at, cost_bp, income_bp, most_minor, status, started_at, ends_at, ended_at, end_reason, entry_cursor, costs_minor, income_minor, stars_minor, paid_minor, paid_partner_minor, received_minor, received_partner_minor, owed_to_lead_minor, owed_to_partner_minor, payments, …)`: the deal and its sums, in the money of the lead; the columns with `partner` in the money of the partner. A trigger keeps the terms fixed. `entry_cursor` is the last journal entry that has been read, so that every entry counts once. `owed_to_lead_minor` may be below zero: then the partner has paid more than was needed.
- Journal entries of a deal have the business group and the commitment the key `partners:<id>`. New accounts: 4870 and 5160 for the lead, 5170 and 4880 for the partner.
- `reputation_history` has a second row for the run of a shared film, with rule version 43, for the partner.

## 18. Verification and test scenarios

| Test | Expected result |
|---|---|
| Duplicate career command | Same committed result, no new money or bookings |
| Invalid FK | Write rejected |
| Overlapping screening | Rejected; adjacent half-open intervals allowed |
| Oversold tier or physical capacity | Rejected atomically |
| Two distributors share one screening | Exactly one gross receipt; allocation sums to 10,000 bp |
| Amendment mid-run | Prior signed terms and receipts retained |
| Sleeper hit | New future screens/terms possible without rewriting past history |
| Cancellation/refund | Inventory and receipt correction reconcile; history retained |
| Re-release | New run; lifetime gross combines runs exactly once |
| Mixed currencies | No unconverted aggregate; original amount preserved |
| Unbalanced ledger | Posting rejected |
| Mutation of posted journal | Rejected; reversal is new entry |
| OTT exclusivity conflict | Rejected by the engine and by the database (OT-006) |
| Save interrupted/disk full | Last successful commit remains recoverable; verify on device |
| Award replay | Stored result unchanged |
| Same seed + same commands | Equivalent world state after save/reload |

The reference SQL has been smoke-tested in the local Python SQLite runtime for schema creation and selected integrity constraints; see `schema_validation.txt` for actual scope. This is not a native Godot integration test, gameplay benchmark, migration test suite or proof of mobile compatibility.

## 19. Deferred decisions and extensibility

| Topic | Database accommodation | Resolve before |
|---|---|---|
| Distributor percentages / sleeper protection | Versioned signed terms, policy references, future assignments | Distribution implementation/balancing |
| Movie quality weights | Assessment/component rows and versioned configuration | Production implementation |
| Box office demand formula | Independent demand, quality, bookings and receipts | Release engine balancing |
| Tax, expense and fee ordering | Explicit policy snapshot and allocation trace | Financial settlement implementation |
| OTT valuation | Versioned offers, grants and performance metrics | OTT implementation |
| Award scoring | Versioned eligibility and persisted results | Awards implementation |
| Maximum world size / archive policy | Implemented with a provisional rule (T7.1, ADR 0026) | Owner approval of how long details stay; measurements on the Pixel 7 |
| Brand names, UI, cloud sync | Separate assets/settings, no hardcoded brands | Relevant future modules |

Do not store 70%/50% as defaults; no such final rule was approved. Future changes require GDD/TDD/DDD updates and migrations where necessary. The proposed shared-company model, singleton career, minor-unit amounts, allocation weights, separate correction records and consolidated SQL are technical design choices for review, not new confirmed gameplay mechanics.

## 20. Repository and next gate

```text
the-greenlight/
  docs/
    GDD.md
    TDD.md
    DATABASE_DESIGN.md
    ROADMAP.md                 # next document
    decisions/
  database/
    reference/schema_core.sql  # prototype only
    migrations/               # to be implemented
    seed_data/
  engine/
    src/persistence/
    tests/
    benchmarks/
```

Suggested commit: `docs: add database design and reference SQLite schema`

Next: development roadmap and T0 integration spike. Create a tiny fresh career database, call native C++ from Godot, write/read a record, verify a transaction and export/reload on Windows and physical Android. Then implement versioned migrations, repositories, deterministic world generation and benchmarks. Advanced schemas will be specified and tested at their module gates, rather than forcing unresolved gameplay design into the first database build.
