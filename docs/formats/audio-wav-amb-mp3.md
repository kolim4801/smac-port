# Audio: WAV, MP3, AMB — first-hand notes

Provenance/build: owner's GOG Planetary Pack v1.1 installed tree
(`/srv/storage/games/smac-port/installed`, manifest
`manifests/gog-1.1-pracx-ddraw-en-installed.sha256`). Probe method: `file`
census and `od` header inspection (dumps not committed), 2026-11-17.

## Sound effects — `fx/*.wav` (354 files)

All RIFF little-endian, Microsoft PCM:

| Count | Encoding |
|---|---|
| 349 | 16-bit mono 22050 Hz |
| 3 | 16-bit mono 44100 Hz |
| 2 | 16-bit stereo 22050 Hz |

The full-corpus audit verified all 354/354 files:

- Exact RIFF sizes (`riff_size + 8 == file_len`).
- 16-byte `fmt ` chunks with `format_tag == 1` (PCM),
  `block_align == channels * (bits / 8)`, and
  `byte_rate == sample_rate * block_align`.
- Aligned, non-empty `data` chunks (0 unaligned, 0 empty).
- Optional standard `LIST` and `smpl` metadata subchunks with padding to
  2-byte boundaries.

The bounded pure-C11 RIFF PCM decoder in `src/fmt/wav.{h,c}` normalizes
8-bit unsigned and 16-bit little-endian PCM to host-endian signed 16-bit
interleaved PCM. Its limits are `SMAC_WAV_MAX_FILE_BYTES = 16 MiB` and
`SMAC_WAV_MAX_FRAMES = 8M`. It passes synthetic round-trip and boundary
tests and decodes all 354/354 owner `.wav` files.

Reader contract: require a flat little-endian RIFF `WAVE` container from
44 bytes through 16 MiB, with `riff_size + 8 == file_len` and a zero pad byte
after each odd-sized chunk. A single top-level PCM `fmt ` chunk (16 bytes,
or 18 bytes with `cbSize == 0`) specifies 8- or 16-bit PCM, mono or stereo,
at 22050 or 44100 Hz. It must precede a single non-empty, block-aligned
top-level `data` chunk with at most 8M frames. The reader skips non-sample
metadata such as `smpl` and structurally validates non-`wavl` `LIST` and
embedded `RIFF` container chunks up to `SMAC_WAV_MAX_LIST_DEPTH = 64` nested
levels. Deeper nesting, `LIST`/`wavl` wave lists, duplicate `fmt ` or `data`
chunks, and compressed or unknown encodings fail closed. Cue/trigger mapping
to game events needs the command census
(OPEN-012).

## Voices — `voices/*.mp3` (154 files)

MPEG-2 Layer III (v2 headers; 22.05 kHz belongs to MPEG-2, not MPEG-1;
probed files 64 kbps, mono). This GOG edition stores voice-over as MP3 where
the 1999 release used WAV — an edition-specific container. A native decode
path (public-domain decoder as new dependency, or dynamically loaded system
codec) requires a DECISIONS entry with size/licence justification
(AGENTS.md rule 4; LEGAL §6 forbids bundled optional codecs and static LGPL
linkage).

## Dynamic music — `fx/*.amb` (8 files)

- Files: `mset1`, `pset1`, `uset2`, `ustart`, `gset1`, `sset1`, `bset1`,
  `aset1` — one program set per theme group (faction-initial naming).
- Companion files `fx/*.dmp` (2 files, e.g. `gset1.dmp` matching `gset1.amb`)
  — role unknown (candidate: sample dump/index cache).
- Container (observed): begins with ASCII tag `prgm5`; record-oriented with
  little-endian u32 headers; embeds DOS-style relative paths (`fx\alien
  beat`) and `.prgm` program names — chained program/stream records for the
  dynamic music scheduler. This is a sequencer format, not a playlist.
- Unknowns: full grammar; cue/trigger mapping; transition/crossfade rules;
  RNG in music selection — presentation RNG must stay separate from the
  simulation RNG (MASTER-PLAN §6.6). OPEN-008.
- Follow-up slice L1-FMT-AMB: C11 dumper under `tools/`, grammar + cue
  semantics, `.dmp` role.

## Dependencies

OPEN-008 (audio), OPEN-012 (census); blocks L4 audio parity.
