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

- The eight owner files span 464–17,142 bytes (464, 3359, 9445, 11543, 13295,
  14238, 16754, 17142). All parse to exact EOF with zero trailing bytes.
- `fx/mset1.dmp` and `app/fx/gset1.dmp` are plain-text, authoring-only debug
  logs that record note-on triggers (key, channel, sample path).

All eight files follow this order. Each container chunk starts with a four-byte
ASCII tag and a little-endian `u32` payload length. Container integers below
are little-endian.

1. `prgm` (1–14 per file, 73 total) contains seven `int32_t` fields.
   `midi_program` is unique per file and in 0–127, followed by six parameter,
   flag, and release fields. The fields are followed by either one NUL-terminated
   printable ASCII direct `.wav` path (4) or two NUL-terminated strings,
   `name` and `keymap_name` (69). All 69 keymap references resolve in the same
   file. The earlier `prgm5` observation included the low payload-length byte
   `0x35` (53 bytes).
2. `kmap` (1–13 per file, 77 total) contains three `u32` header fields, a
   NUL-terminated `name`, `u32 num_zones` (at least 1), and
   `u32 zone_hdr_size` (12). Each zone contains `u32 hi_key`, `u32 lo_key`,
   `u32 flags`, and a NUL-terminated `wav_path`. All 279 zones satisfy
   `0 <= lo_key <= hi_key <= 127`. A trailing `u32 release_ms` follows the
   zones. One file has two keymaps with the same name. Lookups use the first match.
3. `trak` (0–27 per file, 90 total) has a 12-byte payload of three
   `int32_t` fields, `track_index`, `flags`, and `param`. The index is
   unique per file and in `0..midi_track_count - 1`.
4. `glbl` (one per file) contains four `u32` header fields. `f0` is 12,
   `entry_size` is 32 in seven files and 36 in one, `entry_count` is 2–31,
   and `mode` is 2. The entries occupy `entry_count * entry_size` bytes.
   In all eight files, `chunk_len == 16 + entry_count * entry_size`.
5. The embedded Standard MIDI File has one `MThd` and `ntrks` `MTrk` chunks
   ending at exact EOF. It is type 1 (`format == 1`), with `ntrks` of 3–31
   (174 total) and `division == 120` PPQN. All 174 tracks parse through
   `FF 2F 00` End-of-Track. The corpus contains 7,172 Note-On events with
   velocity greater than zero, 157 Program-Change events, 17 Tempo meta events,
   and zero SysEx events.

Of 283 referenced `.wav` paths, 220 exist in `fx/` and 63 point to unshipped
samples in unused zones. The parser validates container and MIDI structure and
accepts absent optional zone samples.

The bounded pure C11 reader in `src/fmt/amb.{h,c}` limits input to 1 MiB,
sets `SMAC_AMB_MAX_NAME = 128`, and caps programs and keymaps at 128 each,
zones at 1024, and track definitions, global entries, and MIDI tracks at 256
each. It copies the caller buffer into an internal temporary buffer before the two-pass parse so both passes see identical bytes (callers must still keep the input buffer stable during `smac_amb_parse`) and fails closed, leaving `*out` unchanged on error.
By contract (matching all eight owner files), tempo-map and header meta events
(Sequence Number `0x00`, Set Tempo `0x51`, SMPTE Offset `0x54`, and Time
Signature `0x58`) are accepted only in track 0, with Sequence Number
(`>= 2` bytes) and SMPTE Offset appearing at most once at tick 0 before any
MIDI or SysEx event.
Coverage in `tests/test_amb.c`
includes synthetic round-trip and corruption cases and all eight owner files.

**OPEN-008** blocks L4 dynamic music playback pending cue/trigger mapping to
game states, transition and crossfade semantics, `glbl` word meanings, and
isolation of presentation RNG from simulation RNG (MASTER-PLAN §6.6).

## Dependencies

OPEN-008 (audio), OPEN-012 (census); blocks L4 audio parity.
