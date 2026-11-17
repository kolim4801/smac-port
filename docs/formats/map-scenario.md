# Map (.MP) and scenario (.SC) formats — first-hand notes

Provenance/build: owner's GOG Planetary Pack v1.1 installed tree
(`/srv/storage/games/smac-port/installed`, manifest
`manifests/gog-1.1-pracx-ddraw-en-installed.sha256`). Probe method: header
inspection via `od` (dumps not committed), `stat`, `find`, 2026-11-17.
No game executable was run.

## Samples

- `maps/planet.MP` (143667 B), `maps/xplanet.MP` (143667 B), `maps/planetx.MP`
  (363525 B), `maps/xplanetx.MP` (363525 B). The two same-size pairs have
  **distinct SHA-256 hashes** in the manifest — same container/size, different
  content (x-prefixed variants are separate files, not copies). Names suggest
  base/expansion-prefixed variants of two world sizes (80×80 and 128×128).
- 16 shipped scenarios under `scenarios/Alpha Centauri Scenarios/` (SP--/MP--
  series dirs), each a bundle directory (see below).

## Container/layout facts (observed)

- **.MP**: magic ASCII `TERRANMAP` + NUL (10 bytes); then a little-endian u32
  tag `0x0000051A`; two u32 map dimensions — planet.MP 80×80, planetx.MP
  128×128; further u32 header fields with observed values 27067, 3200, 56, 30,
  9, 21 (candidate meanings: seed, row stride/tile counts, landmark counts —
  unverified); then embedded NUL-terminated ASCII landmark names (`The Ruins`
  observed). Remainder is presumably the tile array plus landmark placement
  records (unverified).
- **.SC**: magic ASCII `TERRAN` + NUL (7 bytes); little-endian u32 tag
  `0x0000561A` (identical across both probed scenarios); then opaque binary
  state. Presumed full game-state container (units/bases/visibility/diplomacy);
  unverified. Note the shared `..1A` byte pattern with the MP tag — version
  family relationship is a hypothesis, not a finding.
- **Scenario bundle**: directory containing `<Name>.SC` plus `scenario.txt`
  (text in the same `#SECTION`/directive dialect as Script.txt; observed
  `#INTRO`, `#xs`, `#caption` and `$DATE4` substitution tokens) and optional
  overrides/replacements: own `alpha.txt` (2Build), `tutor.txt`, custom PCX
  (`ter1.pcx`, `Units.pcx`), author `Readme.txt` (prose — never copied into
  this repo).

## Endianness

Little-endian (u32 header fields).

## Bounds/invariants for the future reader

- Validate magic and tag before any parsing; fail closed on mismatch.
- Dimensions observed only as 80×80 and 128×128 — reader must treat any u32
  dimension as untrusted: bound against file size before allocation (threat
  model MASTER-PLAN §2 "guessing binary layout").
- Every offset/count field requires checked arithmetic once the field map is
  established.

## Unknowns

Complete header field map; tile encoding (terrain/altitude/features/river
bits); landmark record layout; RNG/seed retention for replay parity; scenario
events/objectives; relationship of `.SC` to the savegame container; editor
round-trip losslessness. Tracked as OPEN-005 / OPEN-017 / B-005.

## Follow-up slice

Full MP/SC field mapping with a C11 dumper under `tools/` plus synthetic
fixtures (owner-derived fixtures stay outside git); per-section census of
scenario.txt overrides.
