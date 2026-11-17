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

- Autodesk FLIC container: first u32 LE equals the file size (verified against
  `stat` on the probed file), magic 0xAF12 — **FLC** (0xAF11 is the older FLI
  type, 320×200-classic; 0xAF12 the configurable-resolution FLC type; mapping
  per the compuphase FLIC spec and ffmpeg `flic.c`, where 0xAF12 also selects
  millisecond speed ticks) — then u16 frame count (30 observed), width/height
  (351×403 observed, normal for FLC), depth 8, and a speed field whose
  probed value 71 is milliseconds/frame for the 0xAF12 type.
- Playback implies a native FLI/FLC chunk player (standard chunk set,
  8 bpp palette animation).
- Unknowns: per-frame palette handling, usage contexts (in-game FX vs menu
  loops), interaction with the PRACX/ddraw rendering path.

## Follow-up slice L1-FMT-AV

Chunk census across all 61 WVE + 37 FLC (magic/block-tag histogram via a C11
tool under `tools/`), frame-timing and audio-interleave probes, then the
codec DECISIONS entry.

## Dependencies

OPEN-010; blocks L4 video parity (§7 playback budget: source cadence, <1%
dropped frames, A/V skew ≤80 ms).
