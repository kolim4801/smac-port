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

Reader contract: accept PCM 8/16-bit, mono/stereo, 22050/44100 Hz; fail
closed on compressed/unknown fmt chunks. Cue/trigger mapping to game events
needs the command census (OPEN-012).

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
