# Roadmap — bounded implementation slices

Status as of 2026-12-26 (v1.0.3 Stable). `ROADMAP.md` is the canonical tracked slice tracker.
[MASTER-PLAN §8](docs/plan/MASTER-PLAN.md#8-roadmap-l0l5) owns milestone gates,
§1 owns feature scope, and §7 owns budgets. Verification covers 62 host x86_64
CTest targets in each of Release and ASan, ARM64 cross-build + `qemu-aarch64`,
MSI Claw `1920x1200@120Hz` Wayland/GLES2, and `check-clean`.

**Scope qualification:** local hotseat for up to 7 humans mixed with AI, verified lossless plaintext and obfuscated multiplayer legacy v86 `.sav`/`.SC` interchange, passworded PBEM and peer-hosted LAN, optional side-by-side split-screen, and an optional self-hosted TCP matchmaker (`--matchmaker`/`--lobby`, default port 7746); no hosted central service is operated by the project. Never claim unqualified
“full parity”. `L4-14`/`L5-07` physical Khadas VIM1S (`Linux vim1s-console 7.0.0+ #3 aarch64`, `[ONLINE]`) v0.2.2 physical Khadas VIM1S real owner-corpus checks (`test_perf_l2` `frame_p50=19.92ms`, `frame_p95=21.28ms`, `frame_p99=169.17ms` cold-frame spike / `perf_rc=1` on strict `p99 <= 50ms` desktop gate, `rss_mib=34.9`; live Panfrost Wayland GLES2 `smac`/`smax`; 10-minute / `607s`, `60/60` iteration sustained Wayland GLES2 + `--replay 300` `bd2acc471cbbc983` run at `43.8 -> 44.1 C`, peak `44.4 C`, `94 -> 123 MB` / `1935 MB` RAM) are **Verified**, and the `v0.3.1` (`e7e85a5`) 60-minute sustained thermal/memory soak is **Verified** (`3606s`, `291/291` passes, zero failures, peak `44.4 C`); earlier `L0-6` board bring-up, ARM64/QEMU and MSI Claw verification are complete ([VIM1S evidence](docs/VIM1S.md)).

## Dispatch contract

One agent/writer, one slice at a time, about **35 tool calls maximum per dispatch**
including review, verification and checkpoint. Reserve the final five calls for
checks and handover. Before starting, read AGENTS.md and the relevant P-*/OPEN
items. Respect any tighter watchdog time cap.

Each dispatch names inputs, exact files/symbols, one bounded output and a measurable
check. A series row is **not** one dispatch: instantiate `-a`, `-b`, etc. with a
specific format section, screen or rule family, normally one and never more than
three closely related cases. Census slices cover at most 20 records/commands each.
If a result reveals more work, record the remaining question as a new slice; do not
declare the gate passed. No late-stage row authorizes an unbounded rewrite.

For every slice, preserve pre-existing work, run `check-clean` and the relevant
targeted checks, and report measured results or the exact blocker. Commits obey
the repository review hook.

Paths for builds/temp are `build/` or `/srv/storage/tmp`, with
`TMPDIR=/srv/storage/tmp`. No Python. Proprietary fixtures, logs containing game
text and reference recordings stay outside git. A blocked owner-dependent slice
is not replaced by invented rules or substitute art.

## L0 — platform, rendering, input and determinism

L0 is asset-free; use original synthetic geometry/text and trivial test rules.

| Slice | Input / prerequisite | Bounded deliverable | Acceptance | Status |
|---|---|---|---|---|
| L0-01 | Current docs | C11 CMake/Ninja scaffold and one smoke executable | gcc/clang compile with warnings; no C++/Python | Done (edb99e7) |
| L0-02 | L0-01 | `check-clean`/test harness and clean package-file allowlist | Deliberate prohibited fixture detected; clean synthetic tree passes | Done (edb99e7) |
| L0-03 | L0-01 | SDL window/event lifecycle and error reporting | Open/close/resize/focus/suspend sequence without leaks | Done (2f315af) |
| L0-04 | L0-03 | Synthetic draw-list/GLES2 scene | Renderer name recorded, clipping/palette test scene correct | Done (6d164a6) |
| L0-05 | L0-04 | Software implementation of same scene | Matching ordering/colors/hit coordinates; no GPU required | Done (6d164a6) |
| L0-06 | L0-03, OWN-3 for physical test | Input identity feasibility note and one minimal Linux/SDL probe | Distinguish supported sources; document merged-device limitations | Partial (6d164a6 SDL2 seats; D-017/OPEN-014 policy) |
| L0-07 | L0-06 | Registered-seat/epoch authority state machine | Inactive/stale input rejected before focus and commands | Partial (6d164a6 synthetic authority gate; multi-human hotplug lock + physical isolation open under L0-06/L3-SIM/OWN-3) |
| L0-08 | L0-07 | Mouse/key, pad and touch action mapping on one synthetic screen | Same action trace; touch-generated mouse duplication suppressed | Partial (6d164a6 synthetic mouse/pad/touch action mapping green; physical multi-device gate open under L0-06/07/OWN-3) |
| L0-09 | L0-01 | Pure synthetic transition and specified seedable RNG | Fixed seed/input reproduces state; invalid command does not mutate | Done (6d164a6) |
| L0-10 | L0-09 | Native synthetic state encoder/replay checkpoint | Save/load continuation equals uninterrupted run | Done (6d164a6) |
| L0-11 | L0-10 | Cross-compiler/architecture replay comparison | x86_64 and native ARM64 hashes identical | Done (d42581f, bd2acc471cbbc983 match) |
| L0-12 | L0-04/05/09 | RSS/frame/round/startup instrumentation and proxy recipe | Repeatable synthetic metrics under §7 limits | Partial (perf_budgets_documented anchor + VIM1S §7 cgroup proxy recipe in place; real §7 measurements attach from L2 per VIM1S.md) |
| L0-13 | L0-05/08/12, OWN-2/3 | Real VIM1S renderer/input feasibility test | Both render paths, touch/pad/seat authority and target logs | Partial (d42581f KMSDRM/dummy smoke green; OWN-3 physical gate open) |

**L0 gate:** native build/replay checks, both render paths, authority filtering,
instrumented proxy and physical feasibility pass. Other asset-free slices can
continue while hardware is unavailable, but L0 physical acceptance stays blocked.

## L1 — owner intake, factual specifications and catalogues

Every slice below requires **OWN-1** in addition to listed dependencies. Write
facts-only notes first; reader implementation is a later dispatch using those notes.
No complete original archive is a public test fixture.

| Slice series | Additional prerequisite | One-dispatch scope | Acceptance | Status |
|---|---|---|---|---|
| L1-01 | None | Identify installer/installed edition, patch and language profile | Hash-labelled source; pristine and optional patch paths separated | Partial (8e1a4c8 1771-file manifest; optional extractor open) |
| L1-02 | L1-01 | Manifest generation/verification for one file class | Required/missing/modified classifications reproduce | Partial (8e1a4c8 1771-file manifest; optional extractor open) |
| L1-03 | L1-02 | Safe installed-tree import and immutable VFS root | Original unchanged; traversal/case-collision negative tests | Partial (read-only base+overlay VFS, SHA-256, negative traversal/symlink/special-file/case-collision tests, and 1,769-file owner manifest verify green; XDG copy-import helper open) |
| L1-04 | L1-01 | One menu/manual/catalogue census batch | ≤20 entries mapped to P-* and probes, with unknowns | Pending |
| L1-05 | L1-03/04 | One rules/faction/text section grammar and invariants | Independent input perturbation confirms prose specification | Done (section text grammar implemented in src/fmt/txt.{h,c}; CRLF, translator comments, CSV empty fields, and inline semicolons verified across alpha.txt, alphax.txt, and 14 factions) |
| L1-06 | L1-05 | Reader/interpreter for that section | Synthetic boundaries and private owner records agree | Done (complete data-driven alpha.txt/alphax.txt/14-faction rules loader & validator in src/rules/rules.{h,c} covering #RULES, #TERRAIN, #RESOURCEINFO, #WORLDBUILDER, #WORLDSIZE, #TIMECONTROLS, #TECHNOLOGY, #CHASSIS, #REACTORS, #WEAPONS, #DEFENSES, #ABILITIES, #UNITS, #FACILITIES, #CITIZENS, #SOCIO, #DIFF, #NATURAL, and #FACTIONS/#NEWFACTIONS) |
| L1-07 | L1-04 | Map topology or one map/scenario record family notes | Save/edit/reload observations identify stable fields/invariants | Done (standalone TERRANMAP .MP + embedded scenario/save map layout, odd-width abstract stride, staggered tile indexing, and verified 44-byte tile fields documented in docs/formats/map-scenario.md; individual item bit semantics and scenario.txt override census remain explicit under OPEN-005) |
| L1-08 | L1-07 | Corresponding bounded map/scenario reader | Counts/relationships match observations; truncation rejected | Done (bounded standalone/embedded map reader and tile accessors in src/fmt/map.{h,c} plus unified TERRAN v86 scenario reader in src/fmt/sav.{h,c}; 4-map .MP and 16-file .SC owner corpus tests green on x86_64 and ARM64) |
| L1-09 | L1-04 | One save version/record family notes | Phase/identity/RNG/password unknowns explicit; no byte dumps | Partial (6 SMAC/SMAX/hotseat .sav fixtures minted + manifest + verified v86 SMAC/SMAX header, MFaction, embedded map, replay, continent, prototype, vehicle, base, and exact trailer layout in docs/formats/savegame.md; obfuscated multiplayer cipher and framing implemented and verified across 6/6 owner .sav fixtures; password curtain UI validation, RNG seed, and per-faction state block fields remain separate open questions) |
| L1-10 | L1-09 | Corresponding save reader and native mapping | Private reference state matches; malformed inputs rejected | Partial (bounded pure-C11 TERRAN v86 exact-length reader smac_sav_decode and zero-allocation smac_sav_peek_header in src/fmt/sav.{h,c} plus synthetic and 22-file corpus tests in tests/test_sav.c green on x86_64 and ARM64; obfuscated multiplayer cipher and framing implemented with bit-exact export and verified across 6/6 owner .sav fixtures; password curtain UI validation remains separate UI policy) |
| L1-11 | L1-03 | PCX/palette transparency notes then separate decoder slice | Pixel/color/alpha probes match; bounded decoding | Done (bounded ZSoft v5 PCX decoder, external palette override, 256-bit multi-index transparency mask, sub-rect RGBA8888 extractor, and border-framed atlas-cell discovery in src/fmt/pcx.{h,c}; 760-file corpus + 8 cyan-bordered root atlases / 606 cells verified in tests/test_pcx.c on x86_64 and ARM64; logical per-cell sprite-ID tables remain tracked under OPEN-007/L2) |
| L1-12 | L1-03 | One CVR part/assembly/animation question | Prose geometry/ordering evidence; no inferred untested normals | Partial (complete 140-file CVR chunk, palette/shade, animation, LOD, sub-block, and step-first 3-byte voxel geometry grammar verified in docs/formats/graphics-pcx-cvr-fonts.md with 3,629,776/3,629,776 voxels strictly in-bounds; 11-bit normal LUT vector mapping, faction recolor, and multi-part hardpoint assembly remain explicitly open under OPEN-007 pending visual comparison) |
| L1-13 | L1-12 | Corresponding CVR reader/view probe | Private comparison passes; cache cost measured | Partial (bounded pure-C11 CVR reader in src/fmt/cvr.{h,c} and 140-file corpus test in tests/test_cvr.c green on x86_64 and ARM64; visual normal/lighting probe and VIM1S render/cache budget remain open under OPEN-007/L2) |
| L1-14 | L1-03 | WAV sample inventory/one encoding reader | Durations/channels match; truncated input rejected | Done (bounded C11 RIFF PCM WAV decoder in src/fmt/wav.{h,c} and 354-file fx/*.wav owner corpus test green on x86_64 and ARM64) |
| L1-14b | L1-03 | GOG `voices/*.mp3` header/variant census and D-015 runtime `dlopen` `libav*` notes | 154 MPEG-2 Layer III streams inventoried; missing-library fallback documented | Done (all 154/154 voices/*.mp3 MPEG-2 Layer III 22050 Hz mono 64 kbps streams, 150,280 MPEG frames / 86,561,280 PCM frames, 1 MusicMatch 2.50 trailer, and Debian 13 libav* metrics documented in docs/formats/audio-wav-amb-mp3.md and DECISIONS.md) |
| L1-14c | L1-14b | Bounded runtime `dlopen` `libav*` MP3 decoder and static-musl fallback (D-015) | All 154 owner MP3s decode cleanly; synthetic truncation rejected | Done (bounded runtime dlopen libav* MP3 decoder in src/fmt/av_dl.{h,c} and src/fmt/mp3.{h,c}, missing-library fallback, and 154-file corpus test in tests/test_mp3.c green on x86_64 and ARM64) |
| L1-15 | L1-03 | One AMB structure or scheduling experiment | Repeated event/transition observation; unknowns retained | Partial (verified 8-file prgm/kmap/trak/glbl + Type-1 SMF MIDI grammar and .dmp debug-log classification in docs/formats/audio-wav-amb-mp3.md; bounded pure-C11 reader in src/fmt/amb.{h,c} and 8-file corpus test in tests/test_amb.c green on x86_64 and ARM64; cue/crossfade runtime scheduling remains open under OPEN-008/L4) |
| L1-16 | L1-03 | Font/container/metrics inventory and dependency proposal. GOG includes `ALPHC___.TTF` and 4 `arialn*.ttf` files (D-016). | Rights/size/ARM cost documented before any extra dependency; Win32 metric probe criteria recorded | Done (all 5 root *.ttf SFNT streams inventoried in docs/formats/graphics-pcx-cvr-fonts.md and Debian 13 libfreetype6 2.13.3 metrics recorded in DECISIONS.md under D-016) |
| L1-16b | L1-16 | Runtime `dlopen` `libfreetype`/`libSDL2_ttf` glyph/metric probe vs Win32 renders (D-016) | Glyph advances and line layout match private Wine/Win32 reference renders; static-musl headless fallback builds | Done (1,425/1,425 ASCII glyph advances with max_diff = 0 px and 15/15 Win32 vertical line metrics matched via VDMX->OS/2->hhea; bounded runtime dlopen libfreetype6 TTF loader in src/fmt/ft_dl.{h,c} and src/fmt/ttf.{h,c} with missing-library fallback and smac_vfs 5-file corpus test in tests/test_ttf.c green on x86_64 and ARM64) |
| L1-17 | L1-03 | One movie header/codec/timing class and decoder proposal | Actual owner stream identified; no extension-only inference | Done (all 61/61 movies/*.wve streams, 28,160 TQI video frames, 41,451,025 stereo EA ADPCM audio frames, chunk histogram, and quirks documented in docs/formats/video-wve-flc.md and DECISIONS.md; bounded pure ISO C11 buffer streaming decoder (smac_wve_open) via runtime dlopen libav* in src/fmt/av_dl.{h,c} and src/fmt/wve.{h,c} with missing-library fallback and smac_vfs 61-file corpus test in tests/test_wve.c green on x86_64 and ARM64) |
| L1-17b | L1-03 | GOG root `*.flc` (`0xAF12`) header/frame/chunk census and native C11 notes (D-015) | All 37 FLC streams inventoried; bounds/timing unknowns explicit | Done (all 37/37 root *.flc streams, 1,173 frames, 1,210 frame chunks, subchunk set {4,7,15,16,18}, and encoder quirks inventoried in docs/formats/video-wve-flc.md) |
| L1-17c | L1-17b | Bounded native C11 FLC (`0xAF12`) decoder (D-015) | All 37 owner FLCs decode cleanly; synthetic malformed/truncated inputs rejected | Done (bounded streaming C11 FLC decoder in src/fmt/flc.{h,c} and 37-file / 1,210-chunk owner corpus test in tests/test_flc.c green on x86_64 and ARM64) |
| L1-18 | L1-04 | One original hotseat/setup/diplomacy probe | Player cap, handover and deferred proposal evidence recorded | Pending |
| L1-19 | L1-04 | Freeze one benchmark workload (base or expansion) | Private save/trace hash, entity counts, relevance and timing boundaries | Pending |
| L1-20 | Completed series | Catalogue and format completeness audit, one domain per dispatch | No unmapped required data/menu item; OPEN-012/016 resolved | Pending |

L1 series continue until all required surfaces have reviewed notes and bounded
readers. Installer extraction is its own optional L1-01 follow-up after a dependency
decision; installed-tree intake is sufficient to proceed. L1 cannot close with a
required format labelled “unknown” merely because easy text readers work.

## L2 — real-content vertical slice

All L2 real-content slices require OWN-1, relevant L1 formats and L0 foundations.
The first slice proves a complete small loop, not arbitrary placeholder gameplay.

| Slice series | Specific scope | Acceptance | Status |
|---|---|---|---|
| L2-01 | Load one reference map and rules profile into native state | Topology/IDs/fingerprint verified | Done (deterministic native world loader from .MP maps and .SC/.sav files with alpha.txt/alphax.txt rules fingerprint in src/sim/{world,init,economy}.c; verified on maps/planet.MP, Build.SC, and smax_t1_pre.sav) |
| L2-02 | Render map and one real assembled unit through both paths | Terrain/unit order and selection agree with probes | Done (continuous isometric heightfield map + Z-buffered CVR voxel renderer in src/render/{voxel,iso,iso_text}.c wired live into smacport via src/ui/session.c; bit-exact across soft and gles2) |
| L2-03 | Reference map selection/movement action and turn cursor | Owner-observed movement/visibility result reproduced | Done (tile selection, movement costs, fungus/sea restrictions, and exact 21-tile base sight radius calibrated and verified against smac_t1_pre.sav and tests/test_sim.c) |
| L2-04 | Found one base and resolve one production/resource cycle | Measured population/yields/support match reference | Done (base founding, HQ and faction facility grants, 50/50 energy rounding, GROWTH/INDUSTRY row scaling, and faction #BASES/#WATERBASES naming verified against orig SMAC Build/Base screens and smac_t1_pre.sav) |
| L2-05 | One conventional-combat path with seeded RNG | Native replay stable; observed combat contract satisfied | Done (seeded conventional + psi combat resolver with attack/defense bonuses, terrain modifiers, and deterministic replay verified in tests/test_sim.c) |
| L2-06 | Map/base screens, one screen per dispatch | Mouse/pad/touch equivalent actions without hidden required control | Done (interactive Map, Base Screen 21-slot worker + production picker, Minimap, Game Menu, and zero-leak 6-human Hotseat Handover curtain in src/ui/{game_ui,ui_screens,ui_render,layout}.c; identical action hash proven across mouse+kb, controller, and touch in tests/test_game_ui.c) |
| L2-07 | Native save/load at selected mid-turn/end-turn points | State and subsequent RNG/commands identical | Done (versioned SMACSIM canonical native save/load checkpoint with ruleset fingerprint and FNV-1a/64 integrity checksum in src/sim/persist.c; mid-turn/end-turn continuation hashes identical across x86_64 and ARM64) |
| L2-08 | Complete vertical trace and ARM proxy profile | Real assets, playable loop, §7 metrics and no unbounded caches | Done (live smacport --data-dir playable vertical slice across SMAC/SMAX maps and saves + CTest perf_l2 §7 gate measuring 800x600 pan p95/p99, command latency, round time, RSS, and <=1 MiB voxel cache on synthetic and owner worlds) |

**L2 gate:** one real scenario proceeds through map → base → movement/combat → turn
completion → save/reload, using all input modes and both renderers. Remaining
P-* rows are still planned, not implicitly complete.

## L3 — base game systems, AI and local multiplayer

Requires OWN-1, L2 and relevant factual probes. Each series is expanded to one rule
family, screen or command batch per dispatch; run boundary and interaction probes.

| Slice series | P-* coverage / bounded subtask families | Acceptance |
|---|---|---|
| L3-01 | P-02/03/07–10: world options, terrain, one landmark/event family | Done (seeded world generation, terrain and landmark yields, scenario overrides, planetary events, v7 persistence and v6 compatibility, and synthetic and owner-data coverage in tests/test_worldgen.c landed) |
| L3-02 | P-11/12/17: growth, specialists, drones, accounting, ecology separately | Normal/boundary/interaction outcomes reproduce (Slice 12 landed) |
| L3-03 | P-13: one facility/project effect class and its data records | Every record maps to tested semantic implementation (Slice 12 landed) |
| L3-04 | P-14/15: research and social-model families | All prerequisites/effects handled; UI and sim use same queries (Slice 12 landed) |
| L3-05 | P-16: one terraforming family and automation command | Completion timing, costs and resulting terrain validated (Slice 13 landed) |
| L3-06 | P-25/26: one component/movement/order family | Workshop legality, route and transport probes pass (Slice 13–14 landed) |
| L3-07 | P-27/28: one conventional/psi/native combat family | Deterministic resolution and reference observation matrix passes (Slice 15 landed) |
| L3-08 | P-18–20: one diplomacy/probe/council family | Relationships, trades/votes, consequences and delayed human responses persist (Slice 16a diplomacy/council + Slice 16b probe teams landed) |
| L3-09 | P-24: one AI decision family | Deterministic trace, original behavioral acceptance; no unofficial AI adoption (Slice 18 AI decision engine, governors, automation, and native life landed) |
| L3-10 | P-23: one ending/score/retirement flow | Trigger, state and report verified (Slice 19 victory conditions, scoring, endings, and retirement landed) |
| L3-11 | P-33–36/43: one screen or dialog family across all inputs | Every action reachable; focus and text-entry paths complete (Slice 20 L3-11a, Slice 21 L3-11b, and Slice 22 L3-11c all complete) |
| L3-12 | P-42: setup/adoption, curtain, save/resume, elimination and recovery separately | Inactive device has zero effect; no outgoing perspective leakage (Slice 23 hotseat setup/adoption, curtain redaction, shared vs dedicated seats, disconnect recovery, elimination/revival continuity, and 100-handover 6-human + mixed-AI traces landed) |
| L3-13 | P-04/06: one faction-specific rule/AI interaction | Data-driven differences and reference probes pass (Slice 24 all 29 base-ruleset faction modifiers including FUNGNUTRIENT/FUNGMINERALS/FUNGENERGY, DRONE/TALENT/NODRONE/RESEARCH, IMMUNITY/ROBUST/IMPUNITY/PENALTY, HURRY, ENERGY, numeric TECH, UNIT, POPULATION, FANATIC pre-2110 delay, TECHCOST, INTEREST, SHARETECH/TECHSHARE, MORALE, PSI, data-driven AI socio/alloc/habitation interactions, and tests/test_factions.c covering synthetic + all 7 real base factions landed) |
| L3-14 | Whole base trace / one regression cluster | Done. CTest runs `test_l3_gate` for two synthetic E2E runs across mouse/keyboard, controller, and touch plus the rare-case regression cluster. The worldgen CLI and 10-round owner trace are opt-in via `SMAC_OWNER_DIR`. Replay digest parity was verified between native x86_64 and ARM64 under `qemu-aarch64`. |

**L3 gate:** complete base-game simulation/UI with all difficulty/faction effects;
two end-to-end base runs per input mode plus targeted rare cases; six-human and
mixed-AI hotseat trace over 100 handovers. Physical input cases require OWN-3.
Presentation/editor work still assigned to L4 is explicitly incomplete.

## L4 — Alien Crossfire, authoring, media and VIM1S

Requires OWN-1 and relevant L3 systems. OWN-2 gates device performance; OWN-3 gates
physical touch/controller/device-isolation acceptance.

| Slice series | One-dispatch scope | Acceptance |
|---|---|---|
| L4-01 | P-05/06/21: one expansion faction/alien rule family | Done. `tests/test_expansion_factions.c` adds synthetic rule checks and opt-in owner coverage for seven expansion factions, arrival, diplomacy, economy, five-round replay, and native save round trips, with zero proprietary identifiers. |
| L4-02 | P-09/29: one expansion landmark/native/ogre/pod family | Done. Expansion landmarks, native sea/air units, immobile psi defense towers, psi artillery, lifecycle native transports, permanent-damage tiered heavy units, and expansion supply pod outcomes landed with synthetic and opt-in owner checks in tests/test_expansion_world.c. |
| L4-03 | P-30: expansion components, abilities, and payloads | Done. `tests/test_expansion_components.c` covers workshop prerequisites, legality, costs, and upgrade restrictions, Resonance/Pulse/Disruptor combat and artillery, expansion abilities, and Tectonic/Fungal payloads. Opt-in owner ruleset checks use numeric attributes and path hashes with zero proprietary identifiers. |
| L4-04 | P-31/32: one expansion facility/project/tech semantic family | Done. `tests/test_expansion_facilities.c` covers expansion sea and base facilities, missile defense intercept/combat bonuses, survey sight/sensor radius, continuous energy stockpiling, expansion secret projects, and opt-in base vs expansion catalogue and tech-tree parity using numeric checks and path hashes with zero proprietary identifiers. |
| L4-05 | P-22/23: liberation or Progenitor victory | Done. `tests/test_liberation_victory.c` covers captured-leader tracking on combat and mind-control elimination, HQ probe liberation and revival with allegiance diplomacy, tech transfer, council supreme-leader reset, revived hotseat turn-cursor continuity, alien victory/project restrictions, multi-generator alien victory, v8/v7 save compatibility, and opt-in expansion owner checks. |
| L4-06 | P-37: one map/scenario/faction editor command family | Done. `.MP` binary encode/decode round-trips and faction `.txt` authoring, serialization, and replacement. `src/sim/editor.c` provides map, entity, and scenario commands. `src/ui/ui_editor.c` supports editing, painting, undo, and playtesting across all input modes. Coverage in `tests/test_editor.c`, `tests/test_map.c`, and `tests/test_hotseat.c` uses zero proprietary identifiers. |
| L4-07 | P-38: one bundled tutorial/scenario/map, or one original customization construct | Done. Dialog/scenario/tutor script parsing; binary `.SC` objective/year import; odd-parity and unnamed-prototype loader fixes; scenario objective and time victory rules; VFS bundle overlays (`--overlay` and automatic bundle resolution); Native Save v10; opt-in 16-scenario / 4-map corpus verification in `tests/test_scenarios.c`, with zero proprietary identifiers. |
| L4-08 | P-41: one legacy import/export record family/version | Done. Lossless plaintext v86 `.sav`/`.SC` encoding (`smac_sav_encode`, `smac_sav_clone`) preserves raw container spans and post-NUL padding for bit-exact round-trip across all 16 owner scenarios and 4 plaintext fixtures; `smac_world_export_sav` synchronizes header, map tiles/landmarks, prototypes, living bases/units (with rebuilt per-tile stack links), and scenario metadata while atomically rejecting state loss across all 11 `SMAC_SAV_LOSS_*` categories; round-trip exports open cleanly in both original base and expansion executables; verified in `tests/test_sav_interchange.c` with zero proprietary identifiers. |
| L4-09 | P-39: one font/layout/palette/animation discrepancy | Done. Dual-face UI/bold and display title TTF loading; console-aware vertical viewport centering, metric elevation readout, square pop badges, vertical unit HP/order indicators, and wrapped minimap viewport rectangle; direct 56x56 terrain atlas and bunker/airbase/sensor extraction plus expansion console bezel selection and voxel faction-trim recoloring/contrast tuning; presentation-only multi-frame voxel animation and cursor pulse with unchanged sim RNG; verified privately against original captures and bit-exact across software and GLES2 renderers in `tests/test_visual_parity.c` with zero proprietary identifiers. |
| L4-10 | P-40: one speech/effect or AMB scheduling family | Done. `src/audio/` implements bounded 22,050 Hz stereo mixing, LRU sample cache (`<= 16 MiB`), 19 hash-mapped WAV SFX cues, sequential MP3/WAV speech queue with automatic AMB music ducking, 8-theme Type-1 AMB MIDI sequencer (`prgm`/`kmap`/`zone` one-shot `NOTE_OFF_IGNORED` and sustained release, `trak` stereo panning, `glbl` section transitions on isolated presentation RNG with zero sim RNG use), session/SDL2 wiring, and synthetic + opt-in corpus tests in `tests/test_audio.c` with zero proprietary identifiers. |
| L4-11 | P-40: one movie variant/trigger or playback lifecycle | Done. `src/ui/movie.{h,c}`, `src/ui/session.{h,c}`, and `src/main.c` implement clean-room `.wve` (`SMAC_WVE` + EA ADPCM audio sync into `smac_audio`) and `.flc` movie playback with FNV-1a hashed movie-index lookup, integer `frame_delay_ms` cadence accumulator, pause/resume/skip input controls under active-player authority, bounded memory (`<= 16 MiB` source + `<= 4 MiB` frame RGBA), secret-project/ending triggers without altering sim RNG, graceful missing/unavailable fallback, and synthetic + opt-in owner-corpus tests in `tests/test_movies.c` with zero proprietary identifiers. |
| L4-12 | P-43: one expansion/editor exceptional input flow | Done. `src/ui/ui_editor.c` adds Paint-mode console exit/grid/minimap touch controls without bezel bleed-through, and `tests/test_editor_input.c` verifies full touch-only (direct taps, drag-pan, pinch-zoom, long-press erase toggle, on-screen virtual keyboard, Undo/Playtest) and gamepad-only expansion editor workflows alongside strict seat device authority rejection with zero proprietary identifiers. |
| L4-13 | One measured performance bottleneck | Done. Eliminated per-frame `zrow`/`tile_base`/`tile_unit` `mmap`/page-fault overhead via opt-in `scratch_enabled` buffers on `smac_iso_assets` (`src/render/iso.{h,c}`, `iso_text.c`, `tests/test_perf_l2.c`), added early pass culling (`OBJECTS`/`HUD`), precomputed voxel trig LUTs and per-object 3x4 affine matrices in `src/render/voxel.c`, and added bounded printable-ASCII glyph bitmap caching (`<= 192 KiB`/slot) in `src/render/iso_text.c`. Owner `test_perf_l2` median (x86_64): `frame_p50` 1.88ms -> 1.31ms (-30.3%), `frame_p95` 2.29ms -> 1.73ms (-24.5%), cold Frame 0 `frame_p99` 30.58ms -> 15.93ms (-47.9%), `rss_mib=35.2`, `voxel_kib=28.0` (synthetic `frame_p50` 4.21ms -> 3.76ms, `frame_p95` 5.24ms -> 4.26ms); `replay=60 digest=bd2acc471cbbc983 ok` unchanged. |
| L4-14 | One target workload/renderer on real VIM1S | Physical Khadas VIM1S (`Linux vim1s-console 7.0.0+ #3 aarch64`, `[ONLINE]`) v0.2.2 owner-corpus checks (`test_perf_l2` `frame_p50=19.92ms`, `frame_p95=21.28ms`, `frame_p99=169.17ms` cold spike / `perf_rc=1` on desktop gate, `rss_mib=34.9`; live Panfrost Wayland GLES2 `smac`/`smax`) and 10-minute (`607s`, `60/60` iterations, `--replay 300` `bd2acc471cbbc983`, `43.8 -> 44.1 C`, peak `44.4 C`, `94 -> 123 MB` / `1935 MB` RAM) sustained telemetry are **Verified** alongside earlier v0.2.1 smoke checks (`--version` `0.2.1`, `--headless --ticks 60`), and the `v0.3.1` (`e7e85a5`) 60-minute sustained thermal/memory soak is **Verified** (`3606s`, `291/291` passes, zero failures, peak `44.4 C`). Verified post-`L4-13` ARM64 cross-build (`NEEDED` `[libm.so.6, libSDL2-2.0.so.0, libc.so.6]`), `qemu-aarch64` `39/39` non-display/non-perf CTest + `--replay 60` (`bd2acc471cbbc983`), and MSI Claw handheld (`Intel Core Ultra 7 258V`, `1920x1200@120Hz` Wayland/GLES2, `"Micro Star International Xbox36"`, `frame_p50=3.08ms`, `frame_p95=4.28ms`, `rss_mib=6.7`, thermals `45.0-48.0 C`; pre-`L4-13` owner run `p50=1.24ms`, `p95=1.34ms`, `rss_mib=35.6`) in `docs/VIM1S.md`. |

**L4 gate:** expansion functionality, authoring and original-format interchange,
complete presentation/media, actual target budgets and physical input acceptance.
An optional codec missing at runtime is not a passing media result. Any proposed
dependency must have its D-* justification before integration.

## L5 — exhaustive in-scope acceptance and packaging

| Slice series | Scope | Acceptance |
|---|---|---|
| L5-01 | One P-* domain/cross-reference catalogue audit | Done. `tests/test_catalogue_audit.c` verifies all 22 `smac_ui_screen` screens render non-blank and handle active input commands without stubs, all 16 `smac_command` inputs, `smac_unit_order` and terraforming/facility/social/research/specialist/score APIs, all 19 `smac_rules` families, all 12 format parsers (`.txt`, `.pcx`, `.cvr`, `.mp`, `.sav`, `.wav`, `.mp3`, `.amb`, `.wve`, `.flc`, `.ttf`, dialog script), and opt-in owner rules/catalogue minima (`SMAC_OWNER_DIR`), using zero proprietary identifiers. |
| L5-02 | One faction/difficulty/ruleset long-game trace | Done. `tests/test_long_game.c` runs deterministic 22-round multi-faction (`5`–`7` factions) AI traces across difficulties `{0, 3, 5}` and both base (`is_expansion = 0`) and expansion (`is_expansion = 1`) synthetic rulesets, verifies bit-exact Native Save v10 mid-game serialization/reload continuation and identical from-scratch replay digests (`smac_world_hash`), and exercises all five victory/ending paths (conquest, economic/corner market, diplomatic Supreme Leader vote, transcendence, and progenitor alien Subspace Generators) with zero proprietary identifiers. |
| L5-03 | One renderer/input-mode regression matrix batch | Done. `tests/test_parity_matrix.c` verifies deterministic software FNV-1a digests and bit-exact `SMAC_RENDER_SOFT` vs `SMAC_RENDER_GLES2` `memcmp` pixel parity across Map/Base/Menu/Socio/Workshop screens alongside equivalent gameplay/UI traces across `SMAC_DEV_MOUSE_KB`, `SMAC_DEV_CONTROLLER`, and `SMAC_DEV_TOUCH` (`smac_touch` tap/drag-pan/pinch-zoom) producing identical `smac_world_hash`, screen state, camera pan, and UI-routed turn progression to turn 2, plus default keyboard/controller binding translation, SDL mouse button/wheel/finger translation, and `SDL_TOUCH_MOUSEID` duplicate-mouse suppression, with zero proprietary identifiers. |
| L5-04 | One hotseat exceptional flow | Done. `tests/test_hotseat_flows.c` covers mixed human/AI turn advancement and neutral handovers, inactive-device and stale epoch/instance/generation rejection, controller disconnect/reconnect with screen restoration, and human elimination/HQ liberation revival across turn wrap-around. Synthetic rules and headless UI/world teardown permit LeakSanitizer with leak detection enabled. |
| L5-05 | One parser/persistence malformed-input class | Done. `tests/test_malformed.c` covers all 12 parsers and native persistence with bounded synthetic null/truncation, syntax/version, size/count, offset and payload corruption cases; verifies populated text/dialog/audio/map outputs, decoded samples, and native world hash/serialized bytes remain intact on errors. |
| L5-06 | One clean user-data import/update/packaging path | Done. `tools/package-release.sh` packages source and x86_64/optional ARM64 releases, verifies licence/docs presence and absence of game payload extensions in every archive, checks SHA-256 sums, and runs extracted offline replay/missing-data smoke tests plus optional owner-data boot with unchanged file hashes. |
| L5-07 | One final VIM1S workload / sustained run | Physical Khadas VIM1S (`Linux vim1s-console 7.0.0+ #3 aarch64`, `[ONLINE]`) v0.2.2 owner-corpus checks (`test_perf_l2` `frame_p50=19.92ms`, `frame_p95=21.28ms`, `frame_p99=169.17ms` cold spike, `rss_mib=34.9`; live Panfrost Wayland GLES2 `smac`/`smax`) and 10-minute (`607s`, `60/60` iterations, `--replay 300` `bd2acc471cbbc983`, `43.8 -> 44.1 C`, peak `44.4 C`, `94 -> 123 MB` / `1935 MB` RAM) sustained telemetry are **Verified** alongside earlier v0.2.1 smoke checks; the `v0.3.1` (`e7e85a5`) 60-minute sustained thermal/memory soak is **Verified** (`3606s`, `291/291` passes, zero failures, peak `44.4 C`) (ARM64 cross-build, QEMU verification, and MSI Claw handheld benchmarks recorded under L4-14 / docs/VIM1S.md). |
| L5-08 | Final scope/OPEN/docs audit, split by document if needed | Done (2026-12-07). Audited `README.md`, `ARCHITECTURE.md`, `ROADMAP.md`, and `LEGAL.md`; updated all 10 implemented C11 modules, owner-data/zero-payload policy, and explicit multiplayer qualification: local hotseat up to 6 humans mixed with AI + lossless plaintext legacy v86 `.sav`/`.SC` interchange; no online/network multiplayer server, split-screen, remote/PBEM modes or 7th human; no unqualified full-parity claim. Final full verification gate passed on current HEAD + working tree: `check-clean: clean`; host x86_64 Release CTest `50/50` non-perf + `2/2` perf (`52/52` total), including `SMAC_OWNER_DIR` `perf_l2`; host x86_64 ASan `-j2` CTest `52/52`; ARM64 cross-build `readelf -d` `NEEDED` `[libm.so.6, libSDL2-2.0.so.0, libc.so.6]`; ARM64 `qemu-aarch64` CTest `43/43` non-display/non-perf tests (`catalogue_audit`, `long_game`, `hotseat_flows`, `malformed` all green) plus `--replay 60` (`digest=bd2acc471cbbc983 ok`). The `test_malformed.c` non-libav WVE fix is verified across all targets. MSI Claw `1920x1200@120Hz` Wayland/GLES2 handheld evidence remains recorded. Physical Khadas VIM1S (`Linux vim1s-console 7.0.0+ #3 aarch64`, `[ONLINE]`) v0.2.1 smoke checks are verified; final 60-minute sustained thermal/memory acceptance remains open per `docs/VIM1S.md`. |

**L5 gate:** every in-scope inventory child verified, base and expansion playable
through all endings, all original authoring/data workflows supported, every screen
usable with each input method, device authority proven, budgets passed on VIM1S,
and no proprietary material distributed. A release is never called “full parity”
without the explicitly stated multiplayer scope qualification.

## v1.0.3 — Media Portability, Movie Routing & SMAX Edge-Case Parity

- Updated the installer marker; enabled optional Win32 `LoadLibraryExA` libav DLL loading without bundled codec DLLs. `mp3_unavailable` and `wve_unavailable` cover safe unavailable errors; built-in fallback decoders remain open.
- Raised the WVE source limit to 64 MiB while retaining the 16 MiB FLC limit, fixing opening movies and Transcendence, Progenitor, and Time ending routing.
- Hardened Progenitor victory and diplomacy rules, elimination and sunspot offer handling, legacy save lookup and export loss reporting, and borehole yields, with targeted regression tests.

## v1.0.2 — Stable QA Polish

- Updated the installer marker and formatted unit movement as whole numbers or fractions.
- Corrected Workshop DATA to show component stats and ability abbreviations.
- Legacy imports infer commlinks from sight and recover prototype prerequisite techs.
- Enhanced and Ultra use deep-space shading at off-map edges.

## v1.0.1 — Stable Release (20-Round Smoothness Overhaul)

- **S01–S06** (`242c5d9`): non-blocking vsync guard, phase-preserving deadlines, camera settle tails, and reusable voxel bake scratch buffers.
- **S07–S11** (`5fa54ef`): interpolated pan inertia, mouse-drag coalescing, radially clamped flick inertia, gamepad deadzone and curve, and pointer hover tracking during camera motion.
- **S12–S15** (`345ba78`): sub-tick combat effects and damped screen shake, smoother unit movement, atmospheric drift cadence, and proportional split-screen overview panning.
- **S16–S18** (`ed7ab1e`): master mute ramp, incremental AMB sample preloading, and non-blocking interrupting speech decode with skip de-clicking.
- **S19–S20** (`19f3142`): avoid full-screen diff scans during camera motion, save power when minimized or hidden, restore without a burst, and add `test_smoothness_v101()` regression coverage.

## v1.0.0 — Stable Release

Twenty audit rounds hardened original SMAC/SMAX rules parity, followed by 20 rounds each of smoothness and lossless performance improvements. See the [v1.0.0 release notes](README.md#whats-new-in-v100-stable) for details and x86_64 benchmarks. Verified across Linux x86_64 (60/60 CTest, ASan/UBSan/LSan 0 leaks), physical Khadas VIM1S ARM64 NEON (9-point real-Chiron benchmarks), Windows x64 (mingw-w64 + Wine), macOS arm64 (AppleClang 21.0 + sdl2-compat), and the clean-room POSIX installer (1,769-file GOG manifest verification, dry-run, prebuilt install, launch, and marker-guarded uninstall).

## v0.6.0 — Clean-room Feature Hooks

Design Workshop supports rename, preview, queue switching and the live `NEEDS PROTOTYPE (+50%)` indicator. Orders support unit upgrades, 100% crawler cash-in, artifact link and cash-in, and Psi Gate; disbanding recovers 50% of mineral cost. Bases gain Sell Facility (once per turn) and Nerve Stapling (10 turns). Deep Pressure Hull provides submarine stealth, and all 13 remaining Secret Project hooks are implemented. All four orbital satellites are repeatable, with a 50% Space Elevator build/hurry discount and Defense Pod interception. Native save format v12 loads v4–v11 saves.

## v0.5.0 — Cinematic HD-2D Graphics

Shipped the Cinematic HD-2D graphics overhaul and clean-room external HD pack loader. Physical Khadas VIM1S Ultra benchmarks exceeded 60 FPS at `800×600` and `1024×768`; at `1280×720`, Ultra measured `53.37 FPS`.

## v0.4.1 — Obfuscated Multiplayer .sav Codec & Full Win64 Verification

Clean-room plaintext and obfuscated multiplayer v86 `.sav`/`.SC` decoding and bit-exact lossless export are verified with synthetic cases, 16/16 owner `.SC` scenarios, and 6/6 owner `.sav` fixtures, including SMAX 2-human hotseat saves. The SMAC and SMAX codec supports per-chunk zero-preserving transforms and multiplayer framing; `real_sim_roundtrip` is verified. Full Windows `x64` (`mingw-w64`) Release build and Wine verification join Linux `x86_64`, ASan/UBSan/LSan, ARM64 NEON/VIM1S, and macOS `arm64` verification.

## v0.4.0 — 7th Human, Split-Screen & Self-Hosted Matchmaker

Seven human factions can play alongside AI, with optional side-by-side split-screen and strict per-faction fog-of-war isolation. The optional self-hosted TCP matchmaker/lobby uses `--matchmaker [PORT]` and `--lobby HOST[:PORT]` (default port `7746`); no hosted central service is operated by the project. Multi-platform verification will be recorded in release notes.

## v0.3.0 — Original 1999 Immersion & Parity Pack

Audio, clean-room script presentation, composite voxels, animated portraits, base views and secondary screen chrome are summarized in [README](README.md#whats-new-in-v030--original-1999-immersion--parity-pack). The opt-in AI and Council rule polishes retain the default `--replay 60` digest `bd2acc471cbbc983`; Linux Release CTest passed `58/58`, including `tests/test_immersion.c`. Slice F will record exact multi-platform and VIM1S checks; the `v0.3.1` 60-minute VIM1S soak is **Verified**.

## v0.2.0 — QoL, Mods, PlusAI/Scient, PBEM/LAN & Portability (2026-12-08)

| Slice | Scope | Status & Verification |
|---|---|---|
| QoL & Shaders | PRACX map QoL (`Y` yields, `Alt+B` colony border preview, zoom `0.5x..4x`, smooth camera), CRT/LCD shaders (`Shift+F11`), UI scale `100-150%`, 5-slot rolling AutoSave, `F12` PPM screenshots, quick-orders radial (`Q`), controller cheat-sheet | **Done.** Classic 1999 defaults remain `0`; host Release & ASan verified (`test_qol_mods`). |
| Mods & 48 Factions | 16-layer read-only `Mods/` VFS overlays (`--overlay`, Mod Manager UI) and 48-faction mix-and-match setup roster | **Done.** Zero proprietary or mod assets shipped in repository; `check-clean` clean. |
| Opt-in PlusAI & Scient | `--smart-ai` (`PlusAI`) and `--bugfix-rules` (Scient-style rule fixes), persisted in `SMACSIM` v11 (`v4..v10` backward-compatible) | **Done.** Verified in `test_smart_ai`; default `0` preserves `--replay 60` (`bd2acc471cbbc983`). |
| PBEM & LAN Multiplayer | Companion `smac_net` static library: passworded `.smacpbem` (`--pbem-export`/`--pbem-import`/`--pbem-pass`), LAN TCP `7744` / UDP `7745` (`--host`/`--join`), turn-sync verification & UI screen | **Done.** Verified in `test_pbem` & `test_net_mp`; bound by 6-human cap, no central server. |
| Windows x64 & macOS arm64 | `src/vfs/vfs_portable.c` (POSIX/Win32), Darwin `_DARWIN_C_SOURCE`/`.dylib` runtime loading, Windows `mingw-w64` cross-build (`SDL2.dll` + system DLLs), macOS `AppleClang` + `sdl2-compat` build | **Done.** Linux x86_64 `56/56` Release & ASan PASS; ARM64 `aarch64` `qemu-aarch64` PASS; macOS `arm64` `49/49` portable CTest PASS; Windows `x64` 0-warning build verified via `objdump`. Physical Khadas VIM1S (`Linux vim1s-console 7.0.0+ #3 aarch64`, `[ONLINE]`) smoke checks verified; `v0.3.1` 60-minute sustained thermal/memory soak under `L4-14`/`L5-07` is **Verified**. |

## v0.2.1 — Bugfix, Static Analyzer Hardening & Physical VIM1S Smoke (2026-12-08)

| Target | Verification & Status |
|---|---|
| Linux x86_64 | **PASS.** `56/56` Release & ASan PASS (both synthetic and `SMAC_OWNER_DIR`). |
| ARM64 / VIM1S | **PASS.** `47/47` non-display `qemu-aarch64` PASS + physical Khadas VIM1S (`Linux vim1s-console 7.0.0+ #3 aarch64`, `[ONLINE]`) Wayland/GLES2 & replay smoke PASS (`--version` `0.2.1`, `--headless --ticks 60`, `--replay 300` `bd2acc471cbbc983`, `--smart-ai --bugfix-rules`, live Panfrost Wayland GLES2 `backend gles2 @ 1024x768`, `43.8 -> 44.3 C`, `72 -> 106 MB` / `1935 MB` RAM). `v0.3.1` 60-minute sustained thermal/memory soak under `L4-14`/`L5-07` is **Verified**. |
| Windows x64 | **PASS.** (`x86_64-w64-mingw32-gcc -DSMAC_BUILD_TESTS=OFF`) 0-warning `SDL2.dll` + system DLLs. |
| macOS arm64 | **PASS.** (`AppleClang 21.0`) 0-warning `49/49` CTest PASS + `--replay 60`. |

## v0.2.2 — Win32 VFS Fix, Real-Corpus Wine & Physical VIM1S Sustained Run (2026-12-09)

| Target | Verification & Status |
|---|---|
| Linux x86_64 | **PASS.** `56/56` Release & ASan PASS (both synthetic and `SMAC_OWNER_DIR`). |
| ARM64 / VIM1S | **PASS.** `47/47` non-display `qemu-aarch64` PASS + physical Khadas VIM1S (`Linux vim1s-console 7.0.0+ #3 aarch64`, `[ONLINE]`) real owner-corpus checks (`test_perf_l2` `frame_p50=19.92ms`, `frame_p95=21.28ms`, `frame_p99=169.17ms` cold-frame spike / `perf_rc=1` on strict `p99 <= 50ms` desktop gate, `rss_mib=34.9`; live Panfrost Wayland GLES2 `smac`/`smax`) and 10-minute sustained Wayland GLES2 + `--replay 300` `bd2acc471cbbc983` run (`607s`, `60/60` iterations, `43.8 -> 44.1 C`, peak `44.4 C`, `94 -> 123 MB` / `1935 MB` RAM). `v0.3.1` 60-minute sustained thermal/memory soak under `L4-14`/`L5-07` is **Verified**. |
| Windows x64 | **PASS.** `vfs_win32_check_dir_handle` (opening each directory handle atomically with `FILE_FLAG_OPEN_REPARSE_POINT` and `GetFileInformationByHandle` to reject Windows symlinks, junctions `0xA0000003`, and in-tree reparse points without TOCTOU or `FindFirstFileA` trailing-slash issues, while permitting Wine mount points) verified; portable `remove()` in `tests/test_pbem.c` verified; Wine real GOG `smac`/`smax --smart-ai --bugfix-rules` & encrypted `--pbem-pass` round-trip verified. |
| macOS arm64 | **PASS.** (`AppleClang 21.0`) 0-warning `49/49` CTest PASS + `--replay 60`. |
