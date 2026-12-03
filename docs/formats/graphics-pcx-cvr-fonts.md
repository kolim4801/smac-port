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
- Unknowns: atlas grid semantics per sheet, transparent-index and
  palette-sharing rules, animation frame packing. OPEN-007.

## CVR (140 files — "Caviar" 3D unit models; principal RE risk)

- Magic ASCII `CVR\0`; little-endian; record stream with ASCII-tagged
  subrecords and embedded metadata: 3DS Max source names (observed examples:
  `BASIC.MAX`, `MB_Alien_Pod2.max`, `AlienVehicle3.max`), object/collection
  names (`Unnamed`, `cavcols`), float32 constants, and a per-file u32
  version-like id that varies across files.
- Unknowns: complete chunk grammar; vertex/color/normal encoding; animation
  and part-composition (recolor) semantics; decode/cache cost per unit on
  VIM1S (§7 budgets). Community tooling (Ford_Prefect's `.cvr` editor)
  self-reports incomplete knowledge — not adopted as specification.
- Follow-up slice L1-FMT-CVR: classify all 140 headers with a C11 dumper
  under `tools/`, then decode geometry in bounded slices.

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
