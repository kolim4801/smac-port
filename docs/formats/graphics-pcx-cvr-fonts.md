# Graphics: PCX, CVR, fonts — first-hand notes

Provenance/build: owner's GOG Planetary Pack v1.1 installed tree
(`/srv/storage/games/smac-port/installed`, manifest
`manifests/gog-1.1-pracx-ddraw-en-installed.sha256`). Probe method: header
inspection via `od`/`file`/`stat` (dumps not committed), 2026-11-17.

## PCX (760 files)

- Status: `759/760` `.pcx` files align RLE runs per scanline. The remaining
  `1/760` (`Color Blind Palette/hof_5_3.pcx.pcx`, 240×119, `bpl=240`) spans a
  63-byte RLE run across scanlines `117->118`, ending cleanly at `28,560`
  planar bytes and the exact `0x0C` palette offset. `smac_pcx_decode` decodes
  bounded continuous planar RLE across all `760/760` `.pcx` files and rejects
  plane overflow (`height * bytes_per_line`) and trailing pre-palette bytes.
  Decoder APIs in `src/fmt/pcx.h` / `src/fmt/pcx.c` also include
  `smac_pcx_to_rgba32` and `smac_pcx_free`. Corpus headers and palette trailers
  were verified across all `760/760` files (`manuf=0x0A`, `ver=5`, `enc=1`,
  `bpp=8`, `nplanes=1`, `0x0C` + 768-byte VGA palette at `EOF-769`).
- Standard ZSoft PCX: header version 5, single plane, 8 bpp; 256-entry VGA
  palette trailer verified on probed files (palette-lead byte 0x0C at
  EOF−769 followed by 768 RGB bytes); standard PCX RLE body.
- Dimensions from header xmin/ymin/xmax/ymax (probed: 200×120 thumbnail,
  441×167 sheet) — compute w = xmax−xmin+1, h = ymax−ymin+1 with bounds
  checks against bytes-per-line before decoding.
- Inventory: root UI/terrain/unit sprites (including `_sm` small variants),
  numbered sequences `facs/fac000.pcx…`, `techs/tech000.pcx…`,
  `projs/proj000.pcx…`, plus scenario-bundled custom PCX.
- `Alternative Art/` and `Color Blind Palette/` ship complete same-name
  replacement sets (user-copy goodies). The VFS must accept user-replaced
  files as a separately fingerprinted profile (MASTER-PLAN §6.3), never as a
  pristine installation.
- The 475 core PCX files contain 19 distinct palettes, excluding the optional
  `Alternative Art/`, `Color Blind Palette/`, and `tmp/` directories. The shared
  base palette reserves indices `252..255` as sentinel keys:
  - `255` (magenta `(255,0,255)` or dark purple `(100,16,156)`) is the primary
    sprite transparency key.
  - `254` (cyan `(24,184,228)`) marks 1–2 px sprite-atlas cell borders.
  - `253` (violet `(152,24,228)`) is the sheet background and secondary
    transparency key.
  - `252` (dark purple `(100,16,156)`) is the terrain mask and clip key.

  Indices `239..251` vary between terrain and unit/UI sheets and serve as
  faction, recolor, and accent slots. `Icons.pcx` uses border index `236` and
  interior transparency index `253`.
- `smac_pcx_find_atlas_cells` with `border_index = 254` and a minimum cell size
  of 8×8 finds 606 framed cells across eight install-root sprite sheets:
  `Units.pcx` (64 cells of 100×75 px), `ter1.pcx` (55), `ter1wreck.pcx` (41),
  `texture.pcx` (113), `console_x.pcx` (47), `console_x2.pcx` (47), `XF.pcx` (80),
  and `xi.pcx` (159). `smac_pcx_extract_rgba32` extracts sub-rectangles as RGBA8888
  with an external `palette_override` and a 256-bit multi-index
  `transparent_mask` (`tests/test_pcx.c`).
- Remaining `OPEN-007` unknowns are the per-cell logical sprite-ID lookup tables
  for each atlas sheet and the exact faction recolor ramp indices used during
  live Wine/Win32 rendering.

## CVR

The probe covered all 140 install-root `.cvr` files (7,914–884,165 B each,
12,781,985 B total). Each starts with the 4-byte ASCII magic `CVR\0` and
a little-endian `u32 file_size` equal to the exact file length in 140/140
files. Hierarchical little-endian chunks follow, each with a `{u32 id, u32 size}`
header. The size includes the 8-byte header.

All 140 files have this exact top-level chunk sequence:

1. `0x01000000` (12 B) holds an IEEE-754 `float32` version. Version `10.0f`
   (`0x41200000`) occurs in 38 files and `10.1f` (`0x4121999a`) in 102.
2. `0x02000000` (15–33 B) holds a printable ASCII source name without a NUL
   terminator.
3. `0x03000000` contains the palette name (`0x01010000`) and palette data
   (`0x01020000`). The 6,914-byte data payload holds `u8 start_index` (1 or
   10), `u8 color_count` (245), a 256×RGB palette (768 B), and a 24×256
   indexed shade LUT (6,144 B). Optional chunk `0x01030000` occurs in 39
   files. Its 12,292-byte payload holds two LE `u16` header words and a
   24×256 table of LE `u16` shade values.
4. `0x04000000` contains the scene name (`0x04010000`), `u32 object_count`
   (`0x04020000`, 1–58, 536 total), and `u32 frame_count` (`0x04030000`,
   1–36, 987 summed across files, 7,672 object-frames). These are followed by
   `object_count` object containers (`0x04040000`), each with the following
   children.

   - `0x04040100` holds a printable ASCII object name. One retail object has
     a zero-byte name.
   - Optional `0x04040200` occurs in 440/536 objects. The other 96 are
     dummy or hardpoint nodes, including those in 11 skeleton-only files
     with zero meshes. Its single `0x04040201` subchunk contains 1–5 chained
     LOD blocks (448 total). Each starts with a 42-byte header, in order:
     `u32 flags`, `u32 remaining_bytes`, finite positive `float32 voxel_scale`,
     `u32 lod_size`, `u32 lod_size_minus_1`, `s16 dims[3]` (all positive),
     `s16 min_pos[3]`, `s16 start[3]`, and `u32 nvox`. Each LOD ends with
     five zero bytes. Flag bits are `0x01` (next LOD), `0x02` (sub-blocked),
     and `0x08` (trailing `op == 26` sentinel).
     - With `0x02` clear, a single block contains `nvox` 3-byte records
       (`42 + nvox * 3 + 5 == lod_size`).
     - With `0x02` set, the LOD contains consecutive sub-blocks (562 total,
       at most 159 per LOD). Each has a 32-byte header containing
       `s16 center[3]`, `s16 smin[3]`, `s16 sdims[3]`, `s16 sstart[3]`,
       `u32 snv`, and `u32 reserved` (zero), followed by `snv` 3-byte records.
       The emitted voxel counts across its sub-blocks sum to `nvox`.
     - Each record packs the 5-bit delta opcode `op = b0 >> 3` (0–26),
       the 11-bit raw normal index `((b0 & 7) << 8) | b1` (0–2047), and
       the 8-bit `color_index = b2`. For `op < 26`, compute
       `idx = op < 13 ? op : op + 1`, step by
       `(idx / 9 - 1, (idx / 3) % 3 - 1, idx % 3 - 1)`, then emit
       `center + pos`. With `0x08` set, the final record in every run is an
       `op == 26` sentinel (595 total) and emits no voxel. All 3,629,776
       emitted voxels (3,624,320 in LOD 0) satisfy the coordinate bounds.
       In sub-blocked LODs, the stepped local coordinate `pos` lies strictly
       within the sub-block's `[smin, smin + sdims)`, and the translated
       coordinate `center + pos` lies strictly within the LOD's
       `[min_pos, min_pos + dims)`. In single-block LODs, `pos` lies strictly
       within `[min_pos, min_pos + dims)`.
   - `0x04040300` contains exactly three animation subchunks.
     `0x04040301` holds `frame_count` flag bytes, `0x04040302` holds
     `frame_count * 12` B of finite `float[3]` translations, and
     `0x04040303` holds `frame_count * 36` B of finite `float[9]` 3×3 matrices.

The pure C11 reader in `src/fmt/cvr.{h,c}` caps files at 4 MiB, objects and
frames at 256 each, LODs at 16 per object and 512 per file, sub-blocks at
1,024 per LOD, and voxels at 1 million per file. Every single-block or
sub-block run must emit at least one voxel, requiring `count >= 2` records
when `SMAC_CVR_LOD_SENTINEL` is set and `count >= 1` otherwise. The reader
rejects sentinel-only empty runs. It copies the caller's
input before the two-pass parse. The caller must keep the input stable
throughout the call. The reader fails closed and leaves `*out` unchanged on
error. `tests/test_cvr.c` verifies synthetic round-trip and corruption cases
and all 140/140 owner files.

`OPEN-007` tracks the spherical or LUT mapping from the 11-bit normal index
(0–2047) to a unit vector, the lighting equation, the faction-color recolor
palette range, the multi-part chassis/weapon/armor hardpoint assembly order,
and VIM1S render/cache cost (§7 budgets). Per `L1-12`, the raw normal index
is retained pending a verified mapping.

## Fonts

- The L1-16/16b census covers five install-root TTFs. `ALPHC___.TTF` is
  39,048 B, and the four Arial Narrow faces (`arialn*.ttf`, regular, bold,
  italic and bold italic) range from 123,976 to 130,180 B. The engine ignores
  `.fot` and the web fonts under `tmp/`. Keep the TTFs out of git and
  distributions and load them only from the owner VFS.
- All five use SFNT version `0x00010000` and contain one scalable face each
  with `UPEM = 2048`. `ALPHC___.TTF` has 227 glyphs and 16 tables, with no
  `VDMX`. Each Arial Narrow face has 657–658 glyphs and 18 tables, including
  `VDMX`, `hdmx` and `kern`. Coverage is 95/95 for printable ASCII and
  95–96/96 for Latin-1.
- The Win32 GDI probe (`CreateFontA(-px, ... NONANTIALIASED_QUALITY)`)
  matched all 1,425/1,425 ASCII glyph advances (5 fonts × {12, 16, 20} px ×
  95 characters) using FreeType `FT_LOAD_NO_HINTING | FT_LOAD_NO_AUTOHINT | FT_LOAD_NO_BITMAP | FT_LOAD_NO_SVG`
  to avoid executing font bytecode programs and rounding with
  `(advance.x + 32) >> 6` (`max_diff = 0` px).
- All 15/15 Win32 vertical line metric sets (`tmAscent`, `tmDescent`,
  `tmHeight`) matched exactly. At 12, 16 and 20 px respectively, `VDMX`
  (ratio `1:1` or `0:0`) gives `13+3=16`, `16+4=20` and `19+5=24` for each
  Arial Narrow face. With `VDMX` absent, rounded `OS/2` `usWinAscent` and
  `usWinDescent` give `11+3=14`, `14+3=17` and `18+4=22` for `ALPHC___.TTF`.
  The loader uses `hhea` as a fallback.
- `src/fmt/ft_dl.{h,c}` and `src/fmt/ttf.{h,c}` implement pure ISO C11 SFNT
  preflight before runtime `dlopen("libfreetype.so.6")`, an owned snapshot
  buffer, and `GRAY` and `MONO` rasterization. A missing library returns
  `SMAC_TTF_ERR_UNAVAILABLE`. `tests/test_ttf.c` provides opt-in corpus coverage.

## Non-engine graphics in the tree (classify, ignore in engine)

- `00000407.016`/`00000407.256` (and 409 twins): 640×480 4/8-bpp Windows BMP
  installer branding; `tmp/` holds 97 PNG/JPG web leftovers;
  `goggame-1207658936.info` (JSON), `goggame-1207658936.ico`, `Manual.pdf`
  (252 pages), `app/webcache.zip` — GOG scaffolding/goodies, not game assets.

## Dependencies

OPEN-007 remains open and blocks the L2 rendering slice and L4 media parity.
OPEN-009 was resolved under D-016 / L1-16/16b.
