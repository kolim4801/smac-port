# Roadmap — bounded implementation slices

Planning baseline, 2026-11-17. [MASTER-PLAN §8](docs/plan/MASTER-PLAN.md#8-roadmap-l0l5)
owns milestone gates; §1 owns feature scope and §7 owns budgets. This document
expands dispatches. **Nothing below is marked implemented.** FMT-0 is the public
survey delivered by this documentation pass; owner-file RE has not started.

## Dispatch contract

One agent/writer, one slice at a time, about **35 tool calls maximum per dispatch**
including review, verification and checkpoint. Reserve the final five calls for
checks and handover. Before starting, read AGENTS.md, the organizer's live
CHECKLIST.md and the relevant P-*/OPEN items. Respect any tighter watchdog time cap.

Each dispatch names inputs, exact files/symbols, one bounded output and a measurable
check. A series row is **not** one dispatch: instantiate `-a`, `-b`, etc. with a
specific format section, screen or rule family, normally one and never more than
three closely related cases. Census slices cover at most 20 records/commands each.
If a result reveals more work, record the remaining question as a new slice; do not
declare the gate passed. No late-stage row authorizes an unbounded rewrite.

For every slice: preserve pre-existing work; run the relevant targeted checks;
run `check-clean` once that target exists; report measured results or the exact
blocker. The future L0 gate must create `check-clean`; this planning pass cannot
claim it ran. Future commits obey the repository review hook. This document does
not authorize staging/committing during the docs-only bootstrap task.

Paths for builds/temp are `build/` or `/srv/storage/tmp`, with
`TMPDIR=/srv/storage/tmp`. No Python. Proprietary fixtures, logs containing game
text and reference recordings stay outside git. A blocked owner-dependent slice
is not replaced by invented rules or substitute art.

## L0 — platform, rendering, input and determinism

L0 is asset-free; use original synthetic geometry/text and trivial test rules.

| Slice | Input / prerequisite | Bounded deliverable | Acceptance |
|---|---|---|---|
| L0-01 | Current docs | C11 CMake/Ninja scaffold and one smoke executable | gcc/clang compile with warnings; no C++/Python |
| L0-02 | L0-01 | `check-clean`/test harness and clean package-file allowlist | Deliberate prohibited fixture detected; clean synthetic tree passes |
| L0-03 | L0-01 | SDL window/event lifecycle and error reporting | Open/close/resize/focus/suspend sequence without leaks |
| L0-04 | L0-03 | Synthetic draw-list/GLES2 scene | Renderer name recorded, clipping/palette test scene correct |
| L0-05 | L0-04 | Software implementation of same scene | Matching ordering/colors/hit coordinates; no GPU required |
| L0-06 | L0-03, OWN-3 for physical test | Input identity feasibility note and one minimal Linux/SDL probe | Distinguish supported sources; document merged-device limitations |
| L0-07 | L0-06 | Registered-seat/epoch authority state machine | Inactive/stale input rejected before focus and commands |
| L0-08 | L0-07 | Mouse/key, pad and touch action mapping on one synthetic screen | Same action trace; touch-generated mouse duplication suppressed |
| L0-09 | L0-01 | Pure synthetic transition and specified seedable RNG | Fixed seed/input reproduces state; invalid command does not mutate |
| L0-10 | L0-09 | Native synthetic state encoder/replay checkpoint | Save/load continuation equals uninterrupted run |
| L0-11 | L0-10 | Cross-compiler/architecture replay comparison | x86_64 and native ARM64 hashes identical |
| L0-12 | L0-04/05/09 | RSS/frame/round/startup instrumentation and proxy recipe | Repeatable synthetic metrics under §7 limits |
| L0-13 | L0-05/08/12, OWN-2/3 | Real VIM1S renderer/input feasibility test | Both render paths, touch/pad/seat authority and target logs |

**L0 gate:** native build/replay checks, both render paths, authority filtering,
instrumented proxy and physical feasibility pass. Other asset-free slices can
continue while hardware is unavailable, but L0 physical acceptance stays blocked.

## L1 — owner intake, factual specifications and catalogues

Every slice below requires **OWN-1** in addition to listed dependencies. Write
facts-only notes first; reader implementation is a later dispatch using those notes.
No complete original archive is a public test fixture.

| Slice series | Additional prerequisite | One-dispatch scope | Acceptance |
|---|---|---|---|
| L1-01 | None | Identify installer/installed edition, patch and language profile | Hash-labelled source; pristine and optional patch paths separated |
| L1-02 | L1-01 | Manifest generation/verification for one file class | Required/missing/modified classifications reproduce |
| L1-03 | L1-02 | Safe installed-tree import and immutable VFS root | Original unchanged; traversal/case-collision negative tests |
| L1-04 | L1-01 | One menu/manual/catalogue census batch | ≤20 entries mapped to P-* and probes, with unknowns |
| L1-05 | L1-03/04 | One rules/faction/text section grammar and invariants | Independent input perturbation confirms prose specification |
| L1-06 | L1-05 | Reader/interpreter for that section | Synthetic boundaries and private owner records agree |
| L1-07 | L1-04 | Map topology or one map/scenario record family notes | Save/edit/reload observations identify stable fields/invariants |
| L1-08 | L1-07 | Corresponding bounded map/scenario reader | Counts/relationships match observations; truncation rejected |
| L1-09 | L1-04 | One save version/record family notes | Phase/identity/RNG/password unknowns explicit; no byte dumps |
| L1-10 | L1-09 | Corresponding save reader and native mapping | Private reference state matches; malformed inputs rejected |
| L1-11 | L1-03 | PCX/palette transparency notes then separate decoder slice | Pixel/color/alpha probes match; bounded decoding |
| L1-12 | L1-03 | One CVR part/assembly/animation question | Prose geometry/ordering evidence; no inferred untested normals |
| L1-13 | L1-12 | Corresponding CVR reader/view probe | Private comparison passes; cache cost measured |
| L1-14 | L1-03 | WAV sample inventory/one encoding reader | Durations/channels match; truncated input rejected |
| L1-15 | L1-03 | One AMB structure or scheduling experiment | Repeated event/transition observation; unknowns retained |
| L1-16 | L1-03 | Font/container/metrics inventory and dependency proposal | Rights/size/ARM cost documented before any extra dependency |
| L1-17 | L1-03 | One movie header/codec/timing class and decoder proposal | Actual owner stream identified; no extension-only inference |
| L1-18 | L1-04 | One original hotseat/setup/diplomacy probe | Player cap, handover and deferred proposal evidence recorded |
| L1-19 | L1-04 | Freeze one benchmark workload (base or expansion) | Private save/trace hash, entity counts, relevance and timing boundaries |
| L1-20 | Completed series | Catalogue and format completeness audit, one domain per dispatch | No unmapped required data/menu item; OPEN-012/016 resolved |

L1 series continue until all required surfaces have reviewed notes and bounded
readers. Installer extraction is its own optional L1-01 follow-up after a dependency
decision; installed-tree intake is sufficient to proceed. L1 cannot close with a
required format labelled “unknown” merely because easy text readers work.

## L2 — real-content vertical slice

All L2 real-content slices require OWN-1, relevant L1 formats and L0 foundations.
The first slice proves a complete small loop, not arbitrary placeholder gameplay.

| Slice series | Specific scope | Acceptance |
|---|---|---|
| L2-01 | Load one reference map and rules profile into native state | Topology/IDs/fingerprint verified |
| L2-02 | Render map and one real assembled unit through both paths | Terrain/unit order and selection agree with probes |
| L2-03 | Reference map selection/movement action and turn cursor | Owner-observed movement/visibility result reproduced |
| L2-04 | Found one base and resolve one production/resource cycle | Measured population/yields/support match reference |
| L2-05 | One conventional-combat path with seeded RNG | Native replay stable; observed combat contract satisfied |
| L2-06 | Map/base screens, one screen per dispatch | Mouse/pad/touch equivalent actions without hidden required control |
| L2-07 | Native save/load at selected mid-turn/end-turn points | State and subsequent RNG/commands identical |
| L2-08 | Complete vertical trace and ARM proxy profile | Real assets, playable loop, §7 metrics and no unbounded caches |

**L2 gate:** one real scenario proceeds through map → base → movement/combat → turn
completion → save/reload, using all input modes and both renderers. Remaining
P-* rows are still planned, not implicitly complete.

## L3 — base game systems, AI and local multiplayer

Requires OWN-1, L2 and relevant factual probes. Each series is expanded to one rule
family, screen or command batch per dispatch; run boundary and interaction probes.

| Slice series | P-* coverage / bounded subtask families | Acceptance |
|---|---|---|
| L3-01 | P-02/03/07–10: world options, terrain, one landmark/event family | Seeded generation and scenario overrides match documented behavior |
| L3-02 | P-11/12/17: growth, specialists, drones, accounting, ecology separately | Normal/boundary/interaction outcomes reproduce |
| L3-03 | P-13: one facility/project effect class and its data records | Every record maps to tested semantic implementation |
| L3-04 | P-14/15: research and social-model families | All prerequisites/effects handled; UI and sim use same queries |
| L3-05 | P-16: one terraforming family and automation command | Completion timing, costs and resulting terrain validated |
| L3-06 | P-25/26: one component/movement/order family | Workshop legality, route and transport probes pass |
| L3-07 | P-27/28: one conventional/psi/native combat family | Deterministic resolution and reference observation matrix passes |
| L3-08 | P-18–20: one diplomacy/probe/council family | Relationships, trades/votes, consequences and delayed human responses persist |
| L3-09 | P-24: one AI decision family | Deterministic trace, original behavioral acceptance; no unofficial AI adoption |
| L3-10 | P-23: one ending/score/retirement flow | Trigger, state and report verified |
| L3-11 | P-33–36/43: one screen or dialog family across all inputs | Every action reachable; focus and text-entry paths complete |
| L3-12 | P-42: setup/adoption, curtain, save/resume, elimination and recovery separately | Inactive device has zero effect; no outgoing perspective leakage |
| L3-13 | P-04/06: one faction-specific rule/AI interaction | Data-driven differences and reference probes pass |
| L3-14 | Whole base trace / one regression cluster | Complete game and targeted replay; ARM before/after metrics |

**L3 gate:** complete base-game simulation/UI with all difficulty/faction effects;
two end-to-end base runs per input mode plus targeted rare cases; six-human and
mixed-AI hotseat trace over 100 handovers. Physical input cases require OWN-3.
Presentation/editor work still assigned to L4 is explicitly incomplete.

## L4 — Alien Crossfire, authoring, media and VIM1S

Requires OWN-1 and relevant L3 systems. OWN-2 gates device performance; OWN-3 gates
physical touch/controller/device-isolation acceptance.

| Slice series | One-dispatch scope | Acceptance |
|---|---|---|
| L4-01 | P-05/06/21: one expansion faction/Progenitor rule family | Arrival, communication, economy and restrictions verified |
| L4-02 | P-09/29: one expansion landmark/native/ogre/pod family | Generation, interaction and combat observations match |
| L4-03 | P-30: one expansion component/ability/payload | Workshop restrictions and effects tested |
| L4-04 | P-31/32: one expansion facility/project/tech semantic family | Entire runtime catalogues accounted for; base ruleset unaffected |
| L4-05 | P-22/23: liberation or Progenitor victory | Revived factions/turn cursor and victory constraints validated |
| L4-06 | P-37: one map/scenario/faction editor command family | Author, save, reload and playtest; all input modes |
| L4-07 | P-38: one bundled tutorial/scenario/map, or one original customization construct | Scenario rules/objectives/overrides and completion observed |
| L4-08 | P-41: one legacy import/export record family/version | Original executable opens round-trip output; state loss rejected |
| L4-09 | P-39: one font/layout/palette/animation discrepancy | Private visual/metric comparison passes on both renderers |
| L4-10 | P-40: one speech/effect or AMB scheduling family | Cue/transition observations reproduced without sim RNG use |
| L4-11 | P-40: one movie variant/trigger or playback lifecycle | Source cadence, audio sync, skip/resume and bounded memory |
| L4-12 | P-43: one expansion/editor exceptional input flow | Touch/pad-only completion and authority tests |
| L4-13 | One measured performance bottleneck | Relevant §7 before/after improvement with replay unchanged |
| L4-14 | One target workload/renderer on real VIM1S | §7 metrics including memory, thermals and sustained media |

**L4 gate:** expansion functionality, authoring and original-format interchange,
complete presentation/media, actual target budgets and physical input acceptance.
An optional codec missing at runtime is not a passing media result. Any proposed
dependency must have its D-* justification before integration.

## L5 — exhaustive in-scope acceptance and packaging

| Slice series | Scope | Acceptance |
|---|---|---|
| L5-01 | One P-* domain/cross-reference catalogue audit | Every record/command/probe accounted for; no placeholder handlers |
| L5-02 | One faction/difficulty/ruleset long-game trace | Replays stable, AI/ending observations and save/resume pass |
| L5-03 | One renderer/input-mode regression matrix batch | Same available actions, visuals and rule outcomes |
| L5-04 | One hotseat exceptional flow | Mixed AI, simultaneous device noise, disconnects, elimination/revival, no leak |
| L5-05 | One parser/persistence malformed-input class | Bounded failure with original data/save intact |
| L5-06 | One clean user-data import/update/packaging path | Offline owner-data discovery; no game payload in archive; licences present |
| L5-07 | One final VIM1S workload / sustained run | All §7 limits and no thermal or memory drift |
| L5-08 | Final scope/OPEN/docs audit, split by document if needed | All acceptance blockers resolved; local-only exclusions visible |

**L5 gate:** every in-scope inventory child verified, base and expansion playable
through all endings, all original authoring/data workflows supported, every screen
usable with each input method, device authority proven, budgets passed on VIM1S,
and no proprietary material distributed. A release is never called “full parity”
without the explicitly stated multiplayer scope qualification.
