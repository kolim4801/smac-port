# Backlog

Status as of 2026-11-27. The L0 foundations, VIM1S bring-up, OWN-1 manifest and
initial L1 format notes are in place. All unverified items remain open.
[MASTER-PLAN §1](docs/plan/MASTER-PLAN.md#1-feature-inventory--parity-source-of-truth)
defines coverage, and [ROADMAP](ROADMAP.md) defines dispatches.
Expand series into ≤35-tool-call tasks before dispatch. Dependencies below are in
addition to the normal roadmap predecessors.

Tags: `[PARITY]` original behavior/content; `[INPUT]` authorized device support;
`[HOTSEAT]` authorized local multiplayer; `[FMT]` format work; `[PERF]` resource gate;
`[LEGAL]` provenance/distribution. `P0` blocks foundations/reference work; `P1` blocks
feature completion; `P2` blocks final acceptance. Priority is not permission to omit.

v0.3.0 advances B-004, B-006 and B-007 with script presentation, composite voxels and live audio/theme wiring; it does not close their remaining format and behavior questions. Slice F will record multi-platform/VIM1S checks; the 60-minute VIM1S soak (B-021) remains **Open**. v0.4.1 implemented and verified plaintext and obfuscated multiplayer legacy v86 `.sav`/`.SC` decoding, bit-exact encoding and lossless world export across synthetic tests, 16/16 owner `.SC` scenarios and 6/6 owner `.sav` fixtures (B-005); password curtain prompt validation remains separate UI policy.

| ID / priority | Tags and required outcome | Depends on | Roadmap / inventory |
|---|---|---|---|
| B-001 / P0 | [LEGAL][FMT] Freeze exact GOG build, optional patch state, manual/content manifest. Partial: 8e1a4c8 manifest; extractor/manual census open | OWN-1, OPEN-002 | L1-01/02; all P-* |
| B-002 / P0 | [PARITY] Finish menu, command and data-record census in bounded batches | OWN-1, OPEN-012 | L1-04/20; all P-* |
| B-003 / P0 | [INPUT][HOTSEAT] Resolve per-device keyboard/mouse identity and safe rebind recovery. In progress: 6d164a6 SDL2 seats + D-017 | OWN-3, OPEN-014 | L0-06/07; P-42/43 |
| B-004 / P0 | [FMT] Text grammars, encoded strings, substitution/control rules and override precedence | OWN-1, OPEN-004 | L1-05/06; P-06/14/35/38 |
| B-005 / P1 | [FMT][PARITY] Legacy map/scenario and save mapping, RNG/phase retention and lossless export | OWN-1, OPEN-005/006/017 | L1-07–10, L4-08; P-37/38/41 |
| B-006 / P1 | [FMT][PERF] CVR components/animation, palette behavior and bounded view caches | OWN-1, OPEN-007 | L1-11–13, L2-02; P-25/39 |
| B-007 / P1 | [FMT][PARITY] Dynamic music grammar, samples, transitions and faction-specific cue behavior | OWN-1, OPEN-008 | L1-14/15, L4-10; P-40 |
| B-008 / P1 | [FMT][LEGAL] Font metrics/layout and decoder choice with licence/size review | OWN-1, OPEN-009 | L1-16, L4-09; P-33–39 |
| B-009 / P1 | [FMT][LEGAL][PERF] Owner WVE variants, native/runtime decoder decision, playback/skip/audio sync | OWN-1, OPEN-010 | L1-17, L4-11; P-40 |
| B-010 / P1 | [PARITY] All research/social/facility/project semantic classes and interactions | OWN-1, OPEN-013 | L3-03/04, L4-04; P-13–15/31/32 |
| B-011 / P1 | [PARITY] Climate, terraforming/ecology, landmark and random-event boundary cases | OWN-1, OPEN-013 | L3-01/02/05, L4-02; P-07–10/16/17 |
| B-012 / P1 | [PARITY] Conventional/psi/native combat, movement/transport, abilities and strategic payloads | OWN-1, OPEN-013 | L3-06/07, L4-03; P-25–30 |
| B-013 / P1 | [PARITY] Probe actions, human/AI diplomacy, council and atrocity effects | OWN-1, OPEN-011/013 | L3-08; P-18–20 |
| B-014 / P1 | [PARITY] Faction personalities, difficulty behavior, governors and unit automation | OWN-1, OPEN-013 | L3-09/13; P-03–06/24 |
| B-015 / P1 | [PARITY] Alien arrival/communication/economy/restrictions and leader liberation | OWN-1, OPEN-013 | L4-01/05; P-21/22 |
| B-016 / P1 | [PARITY] Every victory/defeat/retirement flow and score, including cooperative restrictions | OWN-1, OPEN-013 | L3-10, L4-05; P-23 |
| B-017 / P1 | [PARITY][INPUT] All map/scenario/faction authoring functions and shipped tutorial/scenario workflows | OWN-1, OPEN-005/012 | L4-06/07; P-37/38 |
| B-018 / P1 | [INPUT] Workshop/reports/Datalinks and every exceptional dialog/text field on touch and pad | OWN-1/3 | L3-11, L4-12; P-33–36/43 |
| B-019 / P1 | [HOTSEAT] Six-human/mixed-AI privacy, pending diplomacy, save/load, elimination/revival | OWN-1/3, OPEN-011/014 | L3-12, L5-04; P-42 |
| B-020 / P0 | [PERF] Freeze representative workloads and target Linux renderer viability. In progress: d42581f VIM1S bring-up; L1-19 freeze open | OWN-1/2, OPEN-015/016 | L0-13, L1-19 |
| B-021 / P2 | [PERF] Real VIM1S sustained memory/latency/animation/audio measurements on both paths | OWN-2 | L4-13/14, L5-07 |
| B-022 / P2 | [LEGAL][FMT] Private fixture exclusion, malicious lengths/paths, interrupted atomic writes | OWN-1 for private validation | L5-05/06; P-41 |
| B-023 / P2 | [PARITY] Exhaustive rule-record/command audit and cross-platform replay across both rulesets | OWN-1/2/3 | L5-01–03/08; all in-scope P-* |
| B-024 / P2 | [LEGAL] Recheck prior-art licence/provenance gaps and attribution notices | OPEN-001/003 | L1 attribution, L5-08 |

## Scope controls

This historical scope baseline predates the owner-approved opt-in QoL, AI, PBEM and peer-hosted LAN additions recorded in [DECISIONS](DECISIONS.md). v0.4.0/v0.4.1 also incorporate the owner-approved 7-human, side-by-side split-screen and optional self-hosted matchmaker additions. No backlog item itself authorizes new factions, balance changes, expanded world/entity
limits, improved AI, online play, networking, split screen, a seventh human player,
cloud integration or substituted/upscaled content. Historical patch features are
research leads, not automatically requirements. Original text/faction/scenario
customization remains in scope; copying community mods into the repo does not.

New discoveries extend P-* and receive an appropriate B-* entry. New product ideas
wait for an explicit owner decision. An unknown marked OPEN-* remains a release
blocker when it affects an in-scope feature; it is not an exemption.
