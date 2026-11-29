# Video: WVE, FLC — first-hand notes

Provenance/build: owner's GOG Planetary Pack v1.1 installed tree
(`/srv/storage/games/smac-port/installed`, manifest
`manifests/gog-1.1-pracx-ddraw-en-installed.sha256`). Probe method: header
inspection via `od`/`stat` (dumps not committed), 2026-11-17.

## `movies/*.wve` (61 files)

- Observed header: ASCII magic `SCHl` followed by a `PT`-tagged block —
  consistent with the EA chunked multimedia family (stream header + tagged
  blocks), little-endian. This matches the public "EA TQI video + EA ADPCM
  audio" lead (research-notes §3) but codec identity is **not yet verified by
  decode**; treat as container-level finding only.
- Sample: faction victory movie 1420672 B. `movlist.txt` (`#PROJECTS`
  section) maps game IDs to movie files — full trigger table needs census.
- Unknowns: chunk grammar; codec variants across all 61 files (histogram
  pending); frame timing; audio interleaving/sync; native decoder vs
  dynamically loaded codec decision with size/licence cost (OPEN-010;
  LEGAL §6: no bundled optional codecs, no static LGPL; preconverted
  replacement movies are not the default parity solution).

## Root `*.flc` (37 files)

L1-17b/c verified all 37/37 root `*.flc` streams. Every header has
`header.size == file_len` (maximum 1,764,936 bytes), magic `0xAF12`,
`depth == 8`, `flags == 3`, `has_ring == 1`, and valid `oframe1` and
`oframe2` offsets. Width is odd in 31/37 streams, and the maximum resolution
is 1024×768. Header `speed` ranges from 20 to 100 ms/frame, with nonzero
per-frame `delay` overrides in 84 `0xF1FA` chunks.

The corpus contains 21 `0xF100` prefix chunks, all strictly before frame 0,
and 1,210 `0xF1FA` chunks covering 1,173 declared frames and 37 ring chunks.
In 31 streams, explicit delta/run ring chunks reproduce frame 0 pixels and
palette bit for bit. The other 6 streams have empty 16-byte final ring chunks
with `0` subchunks. For these streams, `smac_flc_next_frame` resets staging
state and re-decodes frame chunk 0. All 37/37 streams loop back to frame 0
bit-exactly and replay subsequent frames cleanly.

| Observed subchunk | Type | Count |
| --- | ---: | ---: |
| `COLOR_256` | 4 | 37 |
| `DELTA_FLC` / SS2 | 7 | 813 |
| `BYTE_RUN` | 15 | 37 |
| `LITERAL` | 16 | 269 |
| `PSTAMP` | 18 | 29 |

These are the only subchunk types observed. The native decoder also supports
`COLOR_64` (11), `DELTA_FLI` (12), and `BLACK` (13).

1. All 269 odd-pixel `LITERAL` (16) subchunks store `width * height` pixels
   plus one trailing pad byte in the enclosing `0xF1FA` chunk and record
   `subchunk.size = 6 + (width * height - 1)`.
2. In `DELTA_FLC` (7), packet `code == 0` is a valid x-skip-only no-op
   (156 occurrences). The `0x8000` opcode sets the odd-width trailing pixel
   (8,890 occurrences). The `0x4000` opcode is absent from the corpus and the
   decoder rejects it.
3. Odd-width DELTA_FLC (7) word-aligned scanline rounding: 1,088 packets across the 37 streams (1,062 copy and 26 repeat) reach width + 1 with a 0x00 trailing pad byte discarded beyond column width - 1 (0 packets exceed width + (width & 1)).

The bounded native C11 streaming decoder in `src/fmt/flc.{h,c}` handles
both encoder quirks and decodes frames atomically. Its limits are
`SMAC_FLC_MAX_DIM = 2048`, `SMAC_FLC_MAX_PIXELS = 4M`,
`SMAC_FLC_MAX_FRAMES = 1024`, `SMAC_FLC_MAX_SUBCHUNKS = 16`, and
`SMAC_FLC_MAX_FILE_BYTES = 16 MiB`.
`smac_flc_to_rgba32` fails closed before frame 0. Verification covered
synthetic round-trip and boundary cases and all 37/37 owner streams.

## Follow-up slice L1-FMT-AV

The FLC census and native decoder are complete (L1-17b/c). OPEN-010 now
covers only the 61 `movies/*.wve` streams. Remaining work includes the chunk
census (magic/block-tag histogram via a C11 tool under `tools/`), frame-timing
and audio-interleave probes, and the codec DECISIONS entry.

## Dependencies

OPEN-010; blocks L4 video parity (§7 playback budget: source cadence, <1%
dropped frames, A/V skew ≤80 ms).
