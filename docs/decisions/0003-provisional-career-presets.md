# ADR 0003 — Provisional career presets, fictional markets and currency codes

- **Status:** Accepted as **provisional** (T2.2). Economy tuning will replace these values; the mechanism stays.
- **Date:** 2026-12-14
- **Points 1 and 2 are replaced by ADR 0017 (2026-12-24):** countries, continents and currencies are real now. The rest of this decision stands.

## Context

ROADMAP T2.2 needs initial career presets (country, currency, language/market, studio name, budget, start date) before implementation, and defaults stay provisional. The game uses fictional names and brands only. Real currency codes and country names must not appear.

## Decision

1. **Five curated fictional markets** (data pack `t2-datapack-1`): Varunadesh (VRD), Novaterra (NVT), Tenkai (TNK), Valmeria (VLM) and Solvante (SLV). Each has its own language, fixed UTC offset (`fixed:+05:30` style keys), population, admissions per capita, 2026 ticket price, inflation, demand and typical runtimes. Larger worlds add procedural markets.
2. **Fictional currency codes** come from the ISO 3166 user-assigned range: `Q` followed by `M`–`Z` (QVR, QND, QTR, QWK, QSP). They can never collide with a real ISO 4217 code. Minor-unit scale is per currency; the Tenkai Ryo has scale 0.
3. **Starting capital is "N cinema tickets' worth"** in the home market's start-year ticket price, so presets mean the same thing in every market and era:
   - Indie: 150,000 tickets
   - Established: 600,000 tickets (default)
   - Major: 2,500,000 tickets
   - Custom: 20,000 – 50,000,000 tickets
   - **Replaced by ADR 0019 (2026-12-24):** 15 times as much in new careers. Indie 2,250,000, Established 9,000,000 (default), Major 37,500,000, Custom 300,000 – 750,000,000.

   Past or future start years scale the 2026 price by the market's inflation, using integer compounding.
4. **Start years 1970–2060**, default 2026. A career starts on 1 January at 00:00.
5. **World sizes:**
   - Tiny is a test fixture.
   - MVP matches the ROADMAP initial world fixture: 5 markets, 25 studios, 200 actors, 50 directors, 75 writers, 15 distributors, 20 exhibitors, 5 OTT and 500 historical films.
   - Medium is a scale step.
   - **Changed by ADR 0023 (2026-12-25):** the normal world of a new career is now Standard, with nineteen countries. The five-country world is called Small. Any country can be home.
6. **Rule versions:** every preset, generation and calendar rule is recorded in `rule_version` with `status='provisional'`. Only the `standard` difficulty exists. The unapproved 70% / 50% distribution splits are not implemented anywhere.

## Consequences

- The UI states that presets, markets and currencies are provisional.
- Rebalancing changes data-pack values and bumps rule versions. Existing careers keep the rule versions they were created with.
- A studio logo is not part of T2. It is deferred to the UI art pass.
