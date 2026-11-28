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
  content. The corpus covers two world sizes (80×80 and 128×128).
- 16 shipped scenarios under `scenarios/Alpha Centauri Scenarios/` (SP--/MP--
  series dirs), each a bundle directory (see below).

## Container/layout facts (observed)

- **.MP** byte layout (inclusive offsets):
  - `0..9`: ASCII `"TERRANMAP\0"` (10 bytes).
  - `10`: `0x1A`.
  - `11..14`: little-endian `u32` version (`5`).
  - `15..50`: nine little-endian `u32` fields in order: `axis_x`, `axis_y`,
    `seed`, `flags`, `size_code`, `area_tiles` (`(axis_x * axis_y) / 2`),
    `area_sq_root` (`floor(sqrt(area_tiles))`), `reserved`, `landmark_count`
    (`<= 64`).
  - `51..2610`: 64 fixed 40-byte landmark records (`i32le x`, `i32le y`,
    32-byte ASCII name buffer). Observed coordinates in active landmark slots
    `0 .. landmark_count - 1` lie within `-1 <= x < axis_x` and
    `-1 <= y < axis_y`. Two active slots in each of `planetx.MP` and
    `xplanetx.MP` have `x = -1, y = 127`.
  - `2611..2622`: three little-endian `u32` fields in order: `abstract_x`,
    `abstract_y`, and `abstract_tiles` (`(abstract_x * abstract_y) / 2`), observed
    as `16, 16, 128` for `80×80` (`planet.MP`, `xplanet.MP`) and `26, 26, 338`
    for `128×128` (`planetx.MP`, `xplanetx.MP`).
  - `2623..2738`: remaining 116 tail bytes (`header_tail` stores the full
    128-byte span `2611..2738`; `header_bytes == 2739`).
  - `2739 .. 2739 + area_tiles * 44 - 1`: `area_tiles` raw tile records of
    44 bytes each.
  - Trailing `abstract_area`: exact `abstract_tiles` bytes (`128` bytes on
    `planet.MP`/`xplanet.MP` with `30`/`34` landmarks; `338` bytes on
    `planetx.MP`/`xplanetx.MP` with `31`/`35` landmarks). The reader validates
    `abstract_x in 1..axis_x`, `abstract_y in 1..axis_y`,
    `abstract_tiles in 1..area_tiles`,
    `abstract_tiles == (abstract_x * abstract_y) / 2`, and exact total length
    `2739 + area_tiles * 44 + abstract_tiles`, rejecting any partial truncation
    or trailing bytes.
- **.SC**: across all 16 shipped scenario files, bytes `0..6` are ASCII
  `"TERRAN\0"` (7 bytes), byte `7` is `0x1A` (1 byte), and bytes `8..11` are
  little-endian `u32` version `86` (`0x00000056`), matching the 12-byte header
  observed in minted `.sav` files (`docs/formats/savegame.md`); then opaque
  binary state. Presumed full game-state container
  (units/bases/visibility/diplomacy); unverified.
- **Scenario bundle**: directory containing `<Name>.SC` plus `scenario.txt`
  (text in the same `#SECTION`/directive dialect as Script.txt; observed
  `#INTRO`, `#xs`, `#caption` and `$DATE4` substitution tokens) and optional
  overrides/replacements: own `alpha.txt` (2Build), `tutor.txt`, custom PCX
  (`ter1.pcx`, `Units.pcx`), author `Readme.txt` (prose — never copied into
  this repo).

## Endianness

Little-endian (u32 header fields).

## Reader bounds/invariants

- Validate magic, separator byte, and version before parsing the `.MP` header
  fields.
- Dimensions observed only as 80×80 and 128×128 — reader must treat any u32
  dimension as untrusted: bound against file size before allocation (threat
  model MASTER-PLAN §2 "guessing binary layout").
- Use checked arithmetic for offsets and counts.

## Unknowns

The exact engine semantics of the `-1` landmark coordinate sentinel remain
unverified.

The individual bitfields in each 44-byte tile record, the remaining 116 bytes
of `header_tail` (`2623..2738`), the byte values and semantics inside
`abstract_area`, and `.SC` scenario state records remain
unverified (`OPEN-005` / `OPEN-017` / `B-005`). Replay RNG/seed retention,
scenario events and objectives, the relationship of `.SC` to the savegame
container, and lossless editor round-trips also remain unverified.

## Follow-up slice

The bounded `.MP` container reader lives in `src/fmt/map.{h,c}` (`L1-08`
partial). Tile bitfield decoding and `.SC` container mapping remain for
follow-up slices, along with a per-section census of `scenario.txt` overrides.
