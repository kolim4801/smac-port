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
    `abstract_y`, and `abstract_tiles`. All four observed standalone `.MP`
    maps have even abstract widths and satisfy `(abstract_x * abstract_y) / 2`
    with integer division: 16×16 gives 128 tiles for 80×80 worlds, and 26×26
    gives 338 tiles for 128×128 worlds. Odd-width standalone `.MP` maps remain
    unobserved.
  - `2623..2738`: remaining 116 tail bytes (`header_tail` stores the full
    128-byte span `2611..2738`; `header_bytes == 2739`).
  - `2739 .. 2739 + area_tiles * 44 - 1`: `area_tiles` raw tile records of
    44 bytes each. For staggered coordinates with `0 <= x < axis_x`,
    `0 <= y < axis_y`, and even `x + y`, the tile index is
    `index = y * (axis_x / 2) + (x / 2)` with integer division.

    | Field | Verified interpretation |
    | --- | --- |
    | `raw[0] >> 5` | Altitude level, `0..2` sea and `3..7` land |
    | `raw[1]` | Contour |
    | `raw[3]` | Region |
    | `raw[4]` | Faction visibility bitmask |
    | `raw[5] >> 6` | Rockiness, `0..2` |
    | `raw[6]` | Raw rainfall/climate byte |
    | `(int8_t)raw[7]` | Territory owner, `-1` or `1..7` |
    | `le32(raw + 8)` | Terrain items bitmask |
    | `le16(raw + 12)` | Landmark bitmask, `0x0dff` in SMAC and `0xfdff` in SMAX |
    | `raw[16..43]` | Seven consecutive `le32` remembered-items masks in faction order `1..7` |

    Individual terrain item bit meanings and the roles of bytes `2`, `14`,
    and `15` remain open for future probes.
  - Trailing `abstract_area`: exact `abstract_tiles` bytes (`128` bytes on
    `planet.MP`/`xplanet.MP` with `30`/`34` landmarks; `338` bytes on
    `planetx.MP`/`xplanetx.MP` with `31`/`35` landmarks). The reader validates
    `abstract_x in 1..axis_x`, `abstract_y in 1..axis_y`,
    `abstract_tiles in 1..area_tiles`,
    `abstract_tiles == (abstract_x * abstract_y) / 2`, and exact total length
    `2739 + area_tiles * 44 + abstract_tiles`, rejecting any partial truncation
    or trailing bytes.
- Embedded `.SC` and `.sav` map payloads use `smac_map_decode_body`, which
  validates `abstract_tiles == ((abstract_x + 1) / 2) * abstract_y` with
  integer division. This agrees with the standalone formula for all even
  widths and matches the observed 13×13 scenario maps (91 tiles).
- **.SC**: all 16 shipped scenario files use the same uncompressed
  `TERRAN\0\x1A` container with little-endian `u32` version `86` as
  single-player SMAC `.sav` files. See [savegame.md](savegame.md).
  - The embedded map starts at file offset `79,372` (`moff`) and omits the
    15-byte standalone `.MP` prefix. Seven `MFaction` descriptors start at
    `moff - 10,080` with a stride of 1,436 bytes.
  - Immediately after the embedded map is a `16,000`-byte fixed block, followed
    by the little-endian `u32 replay_bytes` length (a multiple of 8) and
    `replay_bytes` bytes of replay data. Next come `128` continent records
    (`128 * 28` bytes), then `512 * 52` bytes of prototype records and a
    `4,096`-byte trailing block (`30,720` bytes total for the prototype block).
    Vehicle records and 304-byte base records follow. Vehicle records allow
    odd-parity coordinates, observed in four scenario files.
  - All 16 files set `scenario_flags` bit `0x00000040`, indicating a 256-byte
    scenario path prefix in the trailer. The trailer totals 11,056 bytes in
    the 12 files with `game_rules & 0x00004000` set and 912 bytes in the four
    files with that bit clear.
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
- Standalone map dimensions observed as 80×80 and 128×128. Treat any u32
  dimension as untrusted: bound against file size before allocation (threat
  model MASTER-PLAN §2 "guessing binary layout").
- Use checked arithmetic for offsets and counts.

## Unknowns

The exact engine semantics of the `-1` landmark coordinate sentinel remain
unverified.

The remaining 116 bytes of `header_tail` (`2623..2738`) and the byte values
and semantics inside `abstract_area` remain unverified
(`OPEN-005` / `OPEN-017` / `B-005`). Replay RNG/seed retention and scenario
events and objectives also remain open.

## Follow-up slice

The standalone and embedded map body reader and tile accessors live in
`src/fmt/map.{h,c}`. The unified `TERRAN` v86 `.SC`/`.sav` reader lives in
`src/fmt/sav.{h,c}`.

The per-section census of `scenario.txt` overrides, remaining terrain item bit
meanings, and lossless editor round-trips remain open.
