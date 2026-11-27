# smac-port — Master Plan

Implementation baseline, **2026-11-27**. L0 host foundations and initial VIM1S KMSDRM/replay bring-up are in place (`edb99e7`..`d42581f`),
while `L0-06`–`L0-08`, `L0-12`, and `L0-13` remain partial (physical input/device gates and L2+ real-sim budgets still open).
Staged OWN-1 installed-tree intake (`8e1a4c8`) and initial L1 format notes (`e8851ce`..`5fbc452`) are in place;
gameplay modules (`vfs`, `fmt`, `rules`, `sim`, `ui`, `audio`) remain stubs.
[AGENTS.md](../../AGENTS.md) and [LEGAL.md](../../LEGAL.md) bind every milestone.

## 0. Requirements and scope precedence

* Preserve base **Alpha Centauri** and **Alien Crossfire** as distinct rulesets,
  including their content, editors, presentation and original customization.
* Owner-authorized additions: full touch, controller support and up to six human
  hotseat players. Mouse/keyboard remains the reference. No other additions without
  an owner-approved entry in [DECISIONS.md](../../DECISIONS.md), before work.
* Multiplayer is one shared screen, active player's adopted device only, with AI
  opponents permitted. No split screen, networking stack or online service.
  **This explicit requirement limits parity:** historical remote modes and a
  possible seventh human slot are recorded, not implemented (D-004). Never claim
  unqualified original multiplayer parity.
* No game code/assets/data in this repository. Owner-copy data is loaded at runtime.
  C11, SDL2, CMake/Ninja, clang/gcc; no Python or C++ core. One agent/writer per repo.
* Budgets in §7 are gates. All work is sliced. OWN-1 installed-tree intake is staged
  (`manifests/gog-1.1-pracx-ddraw-en-installed.sha256`, `8e1a4c8`); pristine-vs-PRACX
  patch separation, offline installer/manual intake, and census remain open under
  L1-01/L1-02 and OPEN-002.

## 1. Feature inventory — parity source of truth

### 1.1 Evidence and completion rule

Public facts and source URLs are in [research-notes](../formats/research-notes.md).
G01..G12 below refer to its gameplay evidence index; S01 identifies the GOG edition.
**All rows start PLANNED / owner verification pending.** Public sources establish
coverage domains, not an exhaustive enumeration of a particular installed build.
OWN-1 and OPEN-012 block the final inventory freeze; L0 host foundations are in place with `L0-06`–`L0-08`/`L0-12`/`L0-13` partial, and L1 format RE is active.

L1 must walk every menu/submenu, both manuals, bundled scenarios and all data
catalogues. Expand each P-* row into atomic probes with edition, installed-file
hash, source/observation, expected outcome, implementation slice and result. Every
data record must map to an implemented semantic handler and a probe; every visible
command must map to all three input methods. A broad “facilities supported” tick
cannot hide an unimplemented facility. Newly discovered capabilities extend this
inventory before implementation. Do not copy the original rule tables here.

L5 requires every in-scope row and its children verified in **both** rulesets where
applicable, no untriaged catalogue entries, and no unresolved parity-affecting OPEN
items. Scope exclusions are only those stated in §0/D-004. Proprietary catalogue
dumps and behavioral observations remain in private owner storage; publish only
facts, IDs, hashes and non-content test results.

### 1.2 Setup, factions and world

| ID | Required coverage / acceptance scope | Evidence | Delivery |
|---|---|---|---|
| P-01 | Base/expansion selection; new/quick game; tutorial/scenario/load; credits/exit; persisted setup choices | G01, G02 | L2–L5 |
| P-02 | All shipped world presets and random-world parameters; custom dimensions, existing-map selection, starting knowledge and rule toggles; generation seed retained | G01, G11 | L2–L3 |
| P-03 | Every difficulty and its human/AI modifiers; victory toggles, research choice and scenario overrides; no imported unofficial rebalance | G12, G11 | L3 |
| P-04 | All seven base factions: Gaia's Stepdaughters, Human Hive, University of Planet, Morgan Industries, Spartan Federation, Lord's Believers, Peacekeeping Forces | G03 | L3 |
| P-05 | All seven expansion factions: Cybernetic Consciousness, Nautilus Pirates, Free Drones, Data Angels, Cult of Planet, Manifold Caretakers, Manifold Usurpers; names/aliases verified from owner data | G03, G10 | L4 |
| P-06 | Faction/leader customization and loading; starting conditions, advantages, penalties, social preferences/aversions, AI personalities and art/text associations for every faction | G12 | L3–L4 |
| P-07 | Land/ocean world, elevation/depth, rainfall, rockiness, climate, rivers, fungus, forests, resources and terrain-dependent yields; map wrapping/polar edges and visibility probed | G07, G11 | L2–L3 |
| P-08 | All base landmarks: Freshwater Sea, Garland Crater, Geothermal Shallows, Great Dunes, Monsoon Jungle, Mount Planet, New Sargasso, Pholus Ridge, Sunny Mesa, Ruins, Uranium Flats, Nessus Canyon | G07 | L3 |
| P-09 | Expansion landmarks: Borehole Cluster, Unity Wreckage, Manifold Nexus, Fossil Field Ridge; placement, control, discoveries and effects, including faction-specific behavior | G07 | L4 |
| P-10 | Exploration/fog, pods, artifacts and monolith interactions; random discoveries/events and their rule toggles; Planet interludes and endgame triggers | G11 | L3–L4 |

### 1.3 Simulation, economy, technology and diplomacy

| ID | Required coverage / acceptance scope | Evidence | Delivery |
|---|---|---|---|
| P-11 | Land/sea founding, population growth/starvation, population limits, worked squares, specialists, talents/drones, riots, Golden Ages and faction-specific population effects | G06 | L2–L3 |
| P-12 | Nutrient/mineral/energy accounting; support, inefficiency, economy/psych/labs allocation, commerce, maintenance, stockpiles, hurry costs and production queues | G05, G06 | L2–L3 |
| P-13 | Every base facility and Secret Project, prerequisites, uniqueness, costs, effects, obsolescence, sale/destruction/capture and presentation triggers; orbital facilities and defenses | G06 | L3–L4 |
| P-14 | Entire base and expansion tech graphs loaded from data: IDs, prerequisites, availability, unlocks, costs, research progress, discovery/trade/theft; blind and directed research | G05 | L3–L4 |
| P-15 | Social Engineering: Politics, Economics, Values, Future Society; all available models, defaults and restrictions; resulting Economy, Efficiency, Support, Talent, Morale, Police, Growth, Planet, Probe, Industry and Research effects, as supported by each ruleset | G04 | L3 |
| P-16 | Every terraforming order: farms, mines, solar collectors, forests, fungus planting/removal, roads/tubes, sensors, bunkers, airbases, condensers, mirrors, boreholes, enrichers, aquifers, leveling and elevation changes; kelp/platform/harness and seafloor equivalents | G07 | L3 |
| P-17 | Terraforming prerequisites, time and stacked workers; ecological damage, fungus spread/native response, sea-level/climate changes and resulting displacement of improvements/bases | G06, G07, G11 | L3–L4 |
| P-18 | Commlink contacts; truce/treaty/pact/vendetta; trade, gifts, demands, loans, maps/tech/energy/base exchanges as available; reputation, ideological tensions, surrender and pact effects | G09 | L3 |
| P-19 | Planetary Council: eligibility/contact requirements, elections, votes, proposals, diplomacy surrounding votes, charter/atrocity consequences and global measures | G09 | L3 |
| P-20 | Probe movement and missions: infiltration, theft, sabotage, subversion/mind control, countermeasures and consequences; all choices/targeting documented from owner build | G01, G10 | L3–L4 |
| P-21 | Progenitor systems: arrival, communication requirements, mutual conflict, energy-grid economy, conquest differences, diplomacy/council/victory restrictions and faction art | G02 | L4 |
| P-22 | Expansion probe enhancements and captured-leader liberation, including return of eliminated factions; restore all dependent diplomatic/base state | G10 | L4 |
| P-23 | Conquest, diplomatic, economic and transcendence outcomes; cooperative rules, score/time endings, retirement/defeat and reports; Progenitor reinforcements victory and restrictions | G09, G11 | L3–L4 |
| P-24 | AI for all factions/difficulties: settlement, economy, research, diplomacy, council, unit design, movement, combat, probes and native life; player automation/governors; original strengths and weaknesses are the reference | G06, G08, G12 | L3–L5 |

P-14 is a **whole-catalogue requirement**, not permission to hardcode a selection of
techs. L1 records counts and semantic classes separately for each edition; a
cross-reference traversal must account for every unlock. P-13 and P-16 use the same
coverage rule. Constants exposed by the source data always come from that data.

### 1.4 Units, combat and expansion content

| ID | Required coverage / acceptance scope | Evidence | Delivery |
|---|---|---|---|
| P-25 | Design Workshop and full component combinations: chassis, weapons/equipment, armor, reactors, abilities; prototype cost, upgrades, obsolescence/retirement, naming and automatic designs | S01, G08 | L2–L4 |
| P-26 | Ground/sea/air movement; paths, terrain/roads/tubes, zones of control, transports/cargo, fuel/range, patrol/hold/sentry, repair, disband, home-base changes and unit transfers | G08 | L2–L3 |
| P-27 | Conventional attacks, modifiers, morale/lifecycle, damage/reactors, retreat, collateral effects and base capture; artillery, naval, air/interception, amphibious/drop operations and strategic weapons | G08 | L2–L4 |
| P-28 | Psi combat independent of conventional equipment ratings where applicable; Planet/morale/ability modifiers, native capture, breeding and release; mind worms, Isles of the Deep and Locusts of Chiron | G11, G08 | L3 |
| P-29 | SMAX native entities: spore launchers, sealurks, fungal towers; Battle Ogres and expansion pod outcomes; growth/spawning/movement/combat distinctions | G02, G11 | L4 |
| P-30 | SMAX resonance/string weapons, pulse/resonance armor, tectonic/fungal payloads; Soporific Gas Pods, Dissociative Wave, Marine Detachment, Fuel Nanocells, Algorithmic Enhancement | G02 | L4 |
| P-31 | SMAX facilities: Aquafarm, Brood Pit, Covert Ops Center, Flechette Defense System, Geosynchronous Survey Pod, Subsea Trunkline, Subspace Generator, Thermocline Transducer; projects Cloudbase Academy, Manifold Harmonics, Nethack Terminus, Planetary Energy Grid | G02 | L4 |
| P-32 | SMAX tech additions and changed prerequisites: Progenitor Psych, Field Modulation, Adaptive Economics, Adaptive Doctrine, Bioadaptive Resonance, N-Space Compression, Sentient Resonance, Secrets of the Manifold, String Resonance; reconcile manual/data naming under OPEN-012 | G02, G05 | L4 |

These names identify coverage, not copied numerical content. Every component's
restrictions and interactions need controlled probes. A ruleset switch must affect
availability **and semantics**, not just hide the expansion faction portraits.

### 1.5 Screens, editors, presentation and persistence

| ID | Required coverage / acceptance scope | Evidence | Delivery |
|---|---|---|---|
| P-33 | World map, minimap, status/data panels, zoom, selection and context menus; Game/Action/Terraform/Scenario/Map/HQ/Commlink/Help command families | G01 | L2–L5 |
| P-34 | Base screen: citizens/worked tiles, production/queues, facilities, supported/present units, resource detail and governor controls | G06 | L2–L3 |
| P-35 | Research/tech browser, Social Engineering, Workshop, diplomacy/council, faction/base/unit/project reports and Datalinks navigation | G01, G05 | L3–L4 |
| P-36 | All preferences, warnings, automation, audio/video and map-display settings; shortcuts, modal choices, naming/text entry, confirmation/error dialogs and save/load browsers | G01 | L3–L5 |
| P-37 | Original map and scenario editors: terrain/world parameters, entities/factions, scenario rules/objectives, state editing, load/save and playtesting; faction editor functionality and shipped tools inventoried under OWN-1 | G01, G02 | L4–L5 |
| P-38 | Every bundled tutorial/scenario/premade map and original text-based customization; scenario-specific overlays, briefings, objectives, events and endings where present | G01, G11 | L4–L5 |
| P-39 | All terrain/UI/faction art, unit composition/animation, palettes, selection effects, fonts and original information density; no substitute assets in release | Research §3 | L2–L5 |
| P-40 | Effects, speech, dynamic faction music, volume/options and event timing; video introduction/project/endgame playback with audio and skip behavior | Research §3 | L4 |
| P-41 | Manual/automatic saves, resume/reload, original save/map/scenario interoperability, editor outputs and data/version identity; private passwords/handover persistence where applicable | Research §§3–4 | L2–L5 |
| P-42 | Hotseat setup and human diplomacy, privacy curtain, six-human plus AI configurations, faction elimination/revival and every handover boundary | Research §4; owner D-004 | L0, L3–L5 |
| P-43 | Full touch access to every command/screen/editor/text field; controller-only equivalent; mouse/keyboard parity and adopted-device authority | Owner D-003/D-004 | L0–L5 |
| P-44 | Original remote/network-only modes and controls, PBEM transfer and seventh human slot: historical inventory only, explicitly excluded by owner local-only scope | Research §4 | Excluded D-004 |

## 2. RE methodology and threat model

Black-box first: identify build hashes; inventory menus/data; make single-variable
experiments; save before/after; repeat with controlled seeds; record observed
inputs/results and confidence. Use manual claims to propose probes, not to overrule
the executable silently. Distinguish base, expansion, official patch and optional
community patch behavior. OPEN-013 records disagreements and bug-parity decisions.

Disassembly/debugging, if necessary, stays in private owner storage and is used only
to establish facts. No original code, pseudocode translation, address-labelled
function maps, assembly, byte dumps or binary patches enter the repo or are linked
as implementation material. Public-project README/licence links establish prior
art; their source is not an implementation reference. Implementers use reviewed
prose specifications. One writer works at a time; private RE and implementation
must have an explicit notes-review boundary, even when performed sequentially by
one person. This process is not a claim of legally certified organizational separation.

| Threat | Control and evidence |
|---|---|
| Copying original/community code through notes | Prose behavior/layout facts only, source provenance per assertion, reject pseudocode and algorithm transcription |
| Copying game text/art into fixtures or docs | Synthetic public fixtures; owner-derived fixtures outside git and releases; only hashes/counts/results published; LEGAL §5 is not asset redistribution permission |
| Patch behavior mistaken for original | Hash-labelled reference profiles; compare pristine GOG launch path and patch state before recording an expected result |
| Guessing binary layout or AI rules | Hypothesis plus OPEN item; controlled perturbation and independent repeated observations before reader/behavior implementation |
| Hostile or malformed assets/saves | Checked lengths/arithmetic, bounded counts/allocations, path containment, no script access to OS/network, negative synthetic fixtures |
| Leaking another human's turn | Authority filter before UI dispatch, perspective-filtered views and sounds, epoch-bound queues and a neutral handover screen |

Every future format note records provenance/build, container/layout facts,
endianness, bounds/invariants, encodings, unknowns, probe method and dependent P-*
rows. Private reference images/audio may support visual comparison; they are never
committed. Each performance change gets §7 measurements. Before future commits the
repository review hook uses `/usr/local/bin/aio-review-gate` (`gemini-flex -> codex-oauth -> openai-flex -> agy`).
A confirmed `VERDICT: FAIL` blocks the commit, and outages produce warnings.
The 1:1 original comparison harness (DECISIONS D-018) uses a native x86_64 Wine rig with Xorg dummy on `aio-rs` at `/srv/storage/tmp/smac-mint/` and a Mac Lima x86_64 VM via `aio-remote exec mac`, both kept outside git.

## 3. Engine architecture proposal

See [ARCHITECTURE.md](../../ARCHITECTURE.md) for contracts and save strategy.

| Module | Responsibility / dependency boundary |
|---|---|
| `src/core` | Fixed-width types, checked containers, allocators, IDs, explicit arithmetic/RNG, canonical hashes, diagnostics |
| `src/platform` | SDL2 lifecycle, clocks, filesystem adapter, device discovery, OS input identity and suspend/resume |
| `src/render` | Backend-neutral draw list, palettes, glyphs, cached unit views, GLES2 and software composition |
| `src/fmt` | Independent bounded readers/writers for documented text, graphics, audio/video and legacy persistence |
| `src/sim` | Authoritative state, command application, turn phases, AI, visibility and emitted presentation events |
| `src/rules` | Runtime text parsing/interpretation, typed catalogues, prerequisites and semantic rule evaluation |
| `src/ui` | Screens, focus, dialogs, view models and player-visible information; no direct sim mutation |
| `src/input` | Physical-device ownership, handover epoch, mouse/pad/touch mappings to common commands |
| `src/vfs` | Verified read-only game roots, scenario/mod overlay precedence, writable user output separation |
| `src/audio` | Bounded mixing, speech/effects, dynamic music interpretation, movie audio synchronization |

No network module. SDL types, wall clocks, audio callbacks and GPU objects never
enter authoritative simulation state. Proposed flow: verified files → readers →
immutable rules/resources → state; adopted input → ordered commands → sim →
perspective-filtered UI/render/audio events. AI uses the same validated command
path, with deterministic scheduling.

**Determinism:** a transition is a pure function of saved state plus ordered inputs.
State identifies the exact rules/assets manifest, ruleset/engine compatibility
version, RNG algorithm/state, turn phase, faction cursor, queued diplomatic actions
and any unfinished deterministic work. Fixed ordering, fixed-width checked integer
operations and explicit rounding are mandatory. No floating-point decisions, hash
iteration order, wall-time cutoffs or platform `rand()` in rules/AI. Seeded native
replays must hash identically on x86_64/ARM64 and after save/reload. Reproducing the
original RNG stream for legacy saves is separate OPEN-006/013 work.

Rendering targets SDL2's `opengles2` driver on ARM and its software driver as a
first-class fallback ([SDL documentation](https://wiki.libsdl.org/SDL2/SDL_HINT_RENDER_DRIVER)).
The game may need CPU composition of decoded Caviar units into cached images;
representation is OPEN-007 until measured. No Vulkan/desktop-GL-only design.
Keep animation time separate from turn resolution. Dirty regions, bounded caches
and lazy decoding are performance strategies, not permission to omit effects.

## 4. Input workstreams

All screen actions get stable semantic IDs. UI focus traversal, pointer hit-testing
and touch targets invoke the same actions; all produce equivalent ordered commands.
Mouse/keyboard behavior and available information are the reference. Pinch/drag
must never accidentally move a unit; destructive actions need distinct confirmation.

| Screen/task | Mouse + keyboard | Controller-only | Touch-first |
|---|---|---|---|
| Map/exploration | Original selection, scrolling, zoom, shortcuts/context actions | Tile focus, pan/zoom, unit cycling, command palette | Tap select/inspect; drag pan; pinch zoom; long-press context plus visible equivalent |
| Movement/terraform/combat | Orders and target selection | Select order, target, confirm/cancel; inspect combat info | Explicit order/target/confirm; path preview; all attack/probe/terraform choices reachable |
| Base and production | Citizen assignment, queues, detail windows | Focus grid/list, move/reorder controls, detail access | Large hit areas, scrollable queues, explicit add/remove/reorder; no precision drag requirement |
| Social Engineering/research | Full options and previews | Panel/tab navigation and confirm | Tap models/categories, readable effects and costs, explicit apply/cancel |
| Diplomacy/council | Full proposal/response trees | Complete choice/quantity and vote entry | Scrollable choices, quantity controls, messages and voting without hover |
| Workshop/reports/Datalinks | Full component/browser actions | Component focus and linked navigation | Tap components/links, scroll detail, predictable back navigation |
| Menus/settings/save/name fields | Reference dialogs/shortcuts | Focus and on-screen text entry | Touch keyboard, file selection and numeric entry; no physical keyboard required |
| Editors/tutorials/movies | Original editing and playback actions | Palette/focus placement, text entry, playtest and skip | Brush/placement controls, pinch/pan arbitration, text entry, playtest and skip |

No screen may require hover, right-click or a keyboard-only shortcut to reveal a
unique action. Device-adapted layout exposes the same information and rules, without
new gameplay assistance. Test tap slop, long-press cancellation, multi-touch loss,
controller repeat/dead zones, text-input focus, held keys, unplug/replug and screen
transitions. Final gate: complete both-rule-set games, editors and all exceptional
dialogs using each input mode alone; compare command/replay outcomes.

## 5. Hotseat workstream

Up to **six humans**, with AI factions filling remaining original faction slots.
Do not expand the simulation to fourteen simultaneous factions because fourteen
are selectable. Slot counts and original selection constraints are verified under
OPEN-011/012. One shared screen and one authoritative adopted device/seat for the
active human; all other player devices are ignored before gameplay/UI dispatch.

Proposed handover: finish active orders → resolve deterministic phase → redact
outgoing view/audio → discard pending input/repeats/text/touches → increment
ownership epoch → neutral next-player curtain → receive confirmation from that
player's registered device → reveal only that faction's view. Device registration
happens in setup. Sharing one physical device between players is allowed through
this explicit curtain; arbitrary events never adopt a device during a turn.

Device changes require the current player's authorized handover/rebind flow. On
disconnect, freeze player commands and show a neutral reconnect flow; never grant
authority to whichever idle controller happens to move. Recovery identity/prompt
design is OPEN-014 and must satisfy exclusivity before L3 acceptance. OS window
close/suspend is lifecycle control, not a back door for gameplay commands.

Save active faction, phase, pending diplomatic proposals, seat assignments and
handover state; revalidate physical connections after loading. Clear focus, camera
reveals, notifications, tooltips, previous-frame textures and queued speech at
handover. Save thumbnails/logs must not expose another faction. AI turns have no
player authority. Elimination, leader liberation, resignation, victory and save/load
must not strand the turn cursor. Human-human diplomacy is deferred to recipient
turns according to the original hotseat model; no inactive-device response bypass.

SDL2 keyboard events lack physical keyboard IDs
([API definition](https://wiki.libsdl.org/SDL2/SDL_KeyboardEvent)). L0 must determine
a Linux device-identity path (e.g. direct evdev via existing kernel interfaces,
with OS seat permissions) or constrain setup to one deliberately shared
keyboard/mouse seat. Multiple distinguishable keyboard/mouse seats cannot be
promised without that backend. If a configuration cannot enforce authority, reject
it clearly; do not silently merge devices. OWN-3/OPEN-014 cover physical-device tests.

Acceptance: six humans, human/AI mixtures, shared and separate devices, at least 100
handover boundaries; inject inactive-device events during every screen and dialog;
zero gameplay/UI effects, zero wrong-perspective reveals. Exercise stale queued
input, duplicate touch-generated mouse events, disconnects and resume.

## 6. Data, scripts, audio and video pipeline

1. **OWN-1 intake:** owner provides a lawful installed tree or offline GOG installer
   outside git. Record edition/language/build and optional patch state. Hash installer
   and installed files with SHA-256; classify required/optional/user-generated files.
2. **Immutable source:** verify then copy/reflink into an XDG user data location;
   never modify the original install. Installer extraction method/dependency remains
   OPEN-002; an already installed tree avoids making an extractor mandatory.
3. **VFS:** normalize paths, resolve legacy case behavior deterministically, reject
   traversal/collisions, and define scenario/faction overrides from documented
   original behavior. Modified user data is a separately fingerprinted profile;
   never describe it as a verified pristine installation.
4. **Runtime interpretation:** parse alpha/alphax, faction and dialog/help/tutorial
   text into typed records and bounded template/control constructs. No general-purpose
   scripting language is assumed. Preserve section order, IDs, encodings, defaults
   and precedence where observed. Fail with filename/section diagnostics on unsupported
   constructs; never silently drop a rule. No forked tech tree or faction constants.
5. **Resources:** decode verified PCX/CVR and fonts lazily; caches are private and
   keyed by input hash plus decoder version. The font census includes `ALPHC___.TTF`,
   `arialn.fot`, and the four `arialn*.ttf` fonts. D-016 specifies `dlopen` for
   `libfreetype`/`libSDL2_ttf` and a static-musl fallback. Verify rights, metrics and
   layout under OPEN-009.
6. **Audio:** document WAV encodings, speech triggers and AMB music sequencing. The GOG
   `voices/*.mp3` set contains 154 MPEG-2 Layer III files, decoded under D-015 via runtime `dlopen` of system `libav*` (zero bundled codecs, static-musl fallback). Separate
   presentation RNG from simulation RNG. Bound decoded samples and voice queues;
   preserve cue priority and all required musical behavior at the gate.
7. **Video:** D-015 specifies native C11 decoding for the 37 root `*.flc` files
   (`0xAF12`) and `dlopen` of system `libav*` for the 61 `movies/*.wve` files (`SCHl`).
   Verify container and codec variants, stream timing and audio in both games under
   OPEN-010. LEGAL §6 forbids bundled optional
   runtime codecs and static LGPL linkage. Missing playback may be a diagnosed
   development configuration, but a release claiming parity must play all required
   media. Preconverted replacement movies are not the default parity solution.

Reader tests use author-created synthetic inputs publicly and private derived
owner fixtures locally. Data identity is persisted with saves/replays; reload
cannot substitute a different rules profile silently.

## 7. VIM1S budgets — acceptance criteria

Khadas specifies 2 GB RAM, S905Y4/four Cortex-A35 cores and Mali-G31 MP2
([vendor specification](https://dl.khadas.com/products/vim1s/specs/vim1s-specs.pdf)).
Linux driver/kernel/display viability is OPEN-015, not inferred from the GPU name.
The following are **initial engineering limits, not measured results**. They are
binding regression/acceptance targets under D-006; relaxation requires owner approval.

| Measurement | Required limit |
|---|---|
| Gameplay RSS, including resource/renderer/audio caches | Steady ≤192 MiB; process peak ≤320 MiB, including load and movies |
| Total attributable memory, including GPU allocations/page cache | ≤512 MiB; no swap in acceptance run |
| Cold launch to usable menu / cold saved-game load | ≤5 s / ≤5 s on target local storage, excluding first-time import/hash scan |
| Standard late-game full round, all AI decisions | p95 ≤2 s; maximum ≤4 s, animation excluded |
| Largest shipped-map stress round | p95 ≤5 s; maximum ≤10 s; no omitted units/rules or time-budget AI degradation |
| Interactive command application outside end-turn | p95 ≤50 ms; maximum ≤100 ms |
| GLES2 animation and active map pan, 1280×720 | ≥30 fps; frame p95 ≤33.3 ms, p99 ≤50 ms; 60 fps stretch, not acceptance |
| Software path animation and pan, 800×600 | ≥30 fps; frame p95 ≤33.3 ms, p99 ≤50 ms; same visible features and readable layouts |
| Video playback | Source cadence; <1% dropped frames, A/V skew ≤80 ms; no audio underruns during 30-minute run |
| Main-thread uninterrupted work | ≤50 ms; turn computation can yield presentation without changing simulation order |
| Idle CPU, static menu/map after settling | ≤2% of one core; redraw on change, timer wakeups only as required |
| Stripped engine / installed overhead excluding game data | ≤12 MiB / ≤100 MiB; generated disk cache capped at 128 MiB separately |

Measurement contract: L0 synthetic workload; L1 freezes private, hashed base/SMAX
early-, mid- and late-game saves plus largest shipped-map stress fixtures, exact
entity counts and ordered command traces (OPEN-016). Timed end-turn means all
remaining faction/native/economy work until the next human becomes actionable.
Do not use an empty map as a late-game benchmark. Run 30 cold starts/loads and at
least 100 rounds, report p50/p95/max, and capture frame percentiles over 10 minutes.

First run native ARM64 on a proxy restricted to two CPU cores, `cpu.max` equivalent
to two cores, `memory.max=512 MiB`, no swap; record host CPU, clocks, governor, kernel,
compiler, build flags, renderer, storage and data hashes. CPU quotas do **not** make
a faster host an A35, and x86 emulation is not acceptance evidence. Confirm on real
VIM1S at L0 viability and L4/L5 gates (OWN-2); record thermals/throttling and repeated
hot runs. Check RSS plus GPU/system counters because RSS alone misses GPU memory.
Performance-relevant changes require reproducible before/after evidence before
merging. Improve data structures/caches rather than weakening rules or AI.

## 8. Roadmap L0–L5

Detailed slices and dependencies are in [ROADMAP.md](../../ROADMAP.md). Each dispatch
is one bounded subtask with a maximum of about **35 tool calls**, verification and
handover included. Large rows are mandatory parameterized series, never one giant
worker assignment. `ROADMAP.md` is the canonical tracked slice list.

| Gate | Scope | Acceptance / blockers |
|---|---|---|
| L0 — Native foundations | C11 build/test harness, platform, both render paths, input identity/authority, synthetic deterministic state/save/replay, perf instrumentation | Both Linux architectures build; both renderers draw synthetic scene; replay hashes match; inactive inputs rejected; ARM proxy plus real-device viability (OWN-2/3 for physical gates) |
| L1 — Reference and formats | OWN-1 manifests, menu/catalogue census, notes and bounded text/map/save/graphics/audio/font/video readers in separate slices | Provenance complete; all required format surfaces documented or explicitly unresolved; no unresolved required format at L1 close; inventory and workload frozen |
| L2 — Playable vertical slice | One real map/base/unit chain, movement, economy, combat, persistence and one complete turn; all input modes | Same scenario actions work on mouse, pad and touch; native save/reload replay matches; both renderers and ARM proxy budgets pass; not claimed full game |
| L3 — Base game and hotseat | Full base rules, AI, diplomacy/research/council/endings, screens, automation and six-human flow | All base simulation/UI probes pass; two complete games per input mode, replayable hotseat with AI; no placeholder rule handlers |
| L4 — Expansion and presentation | All expansion deltas, editors/scenarios, media/fonts, legacy interchange and target optimization | Expansion content/behavior matrix passes, all media plays, original authoring/load workflows pass; real VIM1S budgets; physical input gates |
| L5 — Complete in-scope parity | Catalogue-by-catalogue audit, long games, uncommon dialogs, malformed-data checks, installation/release packaging and docs | Every in-scope P-* child verified; both rulesets/renderers/input modes; no proprietary payloads; explicit local-only scope; all acceptance blockers resolved |

## 9. Risks and open questions

IDs are global across all seven documents. Closing an item requires evidence,
affected inventory rows and a resulting decision/probe; “implemented” alone is not
evidence. A blocker does not authorize a lower-fidelity substitute.

| ID | Unresolved question / required evidence | Gate |
|---|---|---|
| OWN-1 | Installed-tree intake staged (`8e1a4c8`, 1,771-file manifest); pristine-vs-PRACX patch separation, offline installer/manual intake, and census remain open under L1-01/L1-02 and OPEN-002. | L1-01/02 partial; blocks final inventory freeze |
| OWN-2 | Real VIM1S with usable Linux image, local storage, display and measurement access | L0 physical viability; L4/L5 acceptance |
| OWN-3 | Touch display and enough identifiable controllers/keyboard/mouse configurations for six-human isolation/recovery testing | L0 feasibility; L3–L5 input acceptance |
| OPEN-001 | Public rights attribution versus complete asset/mark chain; owner package notices and EULA | L1 attribution audit |
| OPEN-002 | Exact GOG build, language/content/patch level, extractor strategy and manifest categories | L1 |
| OPEN-003 | Historical clone/patch licences, provenance and current source availability; no dependency/reuse assumed | Survey follow-up; before any use |
| OPEN-004 | Text grammars/encodings, section semantics, script substitutions and scenario overrides; hardcoded versus data-driven behavior | L1/L3 |
| OPEN-005 | Legacy map/scenario layout, events/objectives, topology and editor output compatibility | L1/L4 |
| OPEN-006 | Save versions/layout/RNG/password/state mapping; safe original-format read/write and native migration | L1/L4 |
| OPEN-007 | PCX palette semantics, CVR geometry/animation/composition and cache costs | L1/L2/L4 |
| OPEN-008 | D-015 sets the runtime `dlopen` `libav*` MP3 decoder baseline (consistent with D-012/LEGAL §6). Complete the audio census and verify WAV variants, speech triggers, AMB semantics, music selection/transitions and original audio behavior. | L1/L4 |
| OPEN-009 | D-016 sets the font renderer baseline. Complete the font census and verify rights, metrics, layout data, localization and fallback rendering. | L1/L4 |
| OPEN-010 | D-015 sets the FLC/WVE decoder baseline. Complete the media census and verify container variants, codecs, timing, audio and dependency size/licence costs. | L1/L4 |
| OPEN-011 | Final original player limits, connection modes and hotseat handover/diplomacy/password semantics | L1/L3; historical remote facts only |
| OPEN-012 | Complete build-specific menu/content census, names/counts and original faction/editor constraints | L1 inventory freeze |
| OPEN-013 | Original RNG/AI/rounding/update order, manual-versus-build conflicts and bugs; define observable parity probes without importing unofficial fixes | L2–L5 |
| OPEN-014 | D-017 sets the input design baseline. Verify physical input identity and safe reconnect/rebind for SDL2/Linux seats and check shared-device privacy limits. | L0 design; L3/L5 physical gate |
| OPEN-015 | Target Linux GLES2/software/KMSDRM or window-system viability and permissions; sustained thermals | L0/L4 |
| OPEN-016 | Representative workload hashes/entity counts, worst cases and reproducible performance protocol | L1 freeze; all performance gates |
| OPEN-017 | Save/editor export losslessness, unknown-field handling and original executable round-trip acceptance set | L1 design; L4/L5 |

Principal schedule risks: CVR and dynamic music RE; original save interchange;
undocumented AI/bug behavior; scenario/editor breadth; strict device ownership;
GLES driver and software composition costs. Resolve them with early probes and
small slices. No concurrent agent writers, no copied implementation and no hidden
scope cuts are acceptable schedule shortcuts.
