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

All 154 files were verified as MPEG-2 Layer III (`ver == 2`, `layer == 1`),
64 kbps CBR mono at 22,050 Hz. File sizes span `65,828..349,622` bytes. The
audit found zero ID3v2 headers and zero ID3v1 trailers.

Of the 154 files, 153 are pure concatenated MPEG-2 Layer III frame streams,
with 208 or 209 bytes per 576-sample frame. The remaining file appends an
8,204-byte MusicMatch Jukebox 2.50 metadata trailer that begins with 12 zero
bytes followed by `"18273645"` and ends with
`"Brava Software Inc.             2.50            "`. Across all files,
150,280 valid MPEG-2 Layer III frames yield 86,561,280 decoded PCM frames.
The longest clip is 963,648 PCM frames (43.70 s).

The bounded reader in `src/fmt/mp3.{h,c}` validates files in pure C11. It
accepts `4..SMAC_MP3_MAX_FILE_BYTES` bytes (16 MiB maximum), an optional valid
ID3v2 tag (`v2..v4`), and a strict contiguous stream of MPEG-1, MPEG-2, or
MPEG-2.5 Layer III frames with a constant sample rate and channel count,
rejecting reserved MPEG emphasis (`emph == 2`).
Optional leading ID3v2 headers require major version 2, 3, or 4, minor version != 0xFF, flags == 0, four synchsafe size bytes < 0x80, and 10 + tag_size < len (tags with non-zero flags such as extended headers, compression, unsynchronization, or footers fail closed).
It caps the stream at `SMAC_MP3_MAX_MPEG_FRAMES` (32,768 MPEG frames) and
`SMAC_MP3_MAX_FRAMES` (8M PCM frames). It accepts exact EOF, a 128-byte
`"TAG"` ID3v1 trailer, or a MusicMatch 2.50 trailer and rejects arbitrary
trailing data. A MusicMatch 2.50 trailer must be
`<= SMAC_MP3_MAX_MM_BYTES` (16 KiB), including `0..16` leading zero pad
bytes. The reader verifies the exact 30-byte header
(`"18273645\0\0"`, `"1.010000\0\0"`, `"2.500000\0\0"`) followed by
226 ASCII spaces, a structured metadata body of length-prefixed printable
ASCII records with NUL padding followed by a nonempty run of `'-'` bytes
(parsing records sequentially until the entire remaining suffix through
`len - 68` is `'-'` bytes, so field lengths ending in `0x2D` are handled safely),
a monotonic table of five little-endian 32-bit offsets satisfying `off <= o[0] <= o[1] <= o[2] <= o[3] <= o[4] <= len - 68`,
`o[3] in [off + pad, off + pad + 1]`, and `o[4] - o[3] == 256`, and the exact 48-byte footer with
`"Brava Software Inc."` and `"2.50"` space-padded to 32 and 16 bytes,
respectively.

The reader normalizes decoded audio to host-endian signed 16-bit interleaved
PCM. Per D-015, it uses `dlopen()` at runtime to load system `libavcodec` and
`libavutil` and selects the `"mp3"` or `"mp3float"` decoder. It returns
`SMAC_MP3_ERR_UNAVAILABLE` when `SMAC_HAVE_LIBAV_HEADERS` is disabled or the
runtime libraries are absent. Decoding enables strict
`AV_EF_CRCCHECK | AV_EF_EXPLODE` error detection, checks AVFrame decode_error_flags and AV_FRAME_FLAG_CORRUPT, and requires total decoded PCM
frames to equal the exact expected frame count from the validated MPEG headers,
failing closed with `SMAC_MP3_ERR_INVALID` on concealed errors or dropped frames.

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
