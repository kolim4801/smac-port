# Video: WVE, FLC — first-hand notes

Provenance/build — owner's GOG Planetary Pack v1.1 installed tree
(`/srv/storage/games/smac-port/installed`, manifest
`manifests/gog-1.1-pracx-ddraw-en-installed.sha256`). L1-17 completed the WVE
census and full decode verification for 61/61 streams. L1-17b/c verified
37/37 FLC streams.

## `movies/*.wve` (61 files)

All 61/61 streams are flat little-endian EA chunk files ranging from
1,093,064 to 30,260,454 B. The census found zero unknown tags and zero
trailing bytes after `SCEl`. The reader caps each stream at
`SMAC_WVE_MAX_CHUNKS = 65,536`.

| EA chunk | Count | Corpus observations |
| --- | ---: | --- |
| `SCHl` | 61 | Always chunk 0, with size 40 in all 61 files. Preflight requires size ≥13 and a `"PT\0\0"` header followed by TLVs, a `0xFF` terminator, and zero-only padding. |
| `SCCl` | 61 | Size ≥12. The little-endian `u32` payload matches the exact `SCDl` count in 61/61 files. |
| `pIQT` | 28,160 | Size ≥12 (observed max chunk size 20,476 B). The `[u16le width][u16le height]` fields match decoded frame dimensions in 61/61 files. |
| `SCDl` | 28,214 | EA ADPCM audio packets (observed max chunk size 1,670 B). |
| `SCEl` | 61 | Always the final chunk, ending at EOF. |

Observed resolutions are even and range from 320×192 to 592×288. The full
set is 320×192, 320×240, 400×192, 400×208, and 592×288. Stream indices vary
across files, so the reader selects streams strictly by
`codecpar->codec_type` and uses the resulting indices for packet routing.

- Video uses `AV_CODEC_ID_TQI` (`"eatqi"`) at `15/1` fps
  (`time_base = 1/15`). The reader converts full-range BT.601 `YUV420P`
  to RGBA32.
- Audio uses `AV_CODEC_ID_ADPCM_EA` (`"adpcm_ea"`) at 22,050 Hz with two
  stereo channels and `AV_SAMPLE_FMT_S16` or `AV_SAMPLE_FMT_S16P` output.

The corpus decoded 28,160 video frames and 41,451,025 stereo audio frames
with zero frame errors or corrupt flags under
`AV_EF_CRCCHECK | AV_EF_EXPLODE`.

1. In 48/61 movies, the final SCDl audio chunk declares a non-28-aligned LE u32 sample count count1 (0 < count1 < count2, count2 - count1 < 28, where (size - 12) % 30 == 0 and count2 = ((size - 12) / 30) * 28). Decoding a temporary packet copy with bytes 0..3 set to count2 and trimming delivered stereo PCM output to count1 decodes all 46,837 declared samples in those 48 final packets (recovering the 609 non-28-aligned tail samples and matching the exact container SCDl sample sum of 41,451,025) with zero warnings/errors and maintains <= 66.67 ms A/V delta across all 60/61 paired movies, while mid-stream mismatches and missing/extra SCDl packets continue to fail closed.
2. In 60/61 movies, `|video_ms - audio_ms| <= 80 ms`. Three movies contain
   more `SCDl` than `pIQT` chunks. One carries 56 extra `SCDl` chunks and
   has 3,729.02 ms of trailing audio after the final video frame. The reader
   flushes and delivers trailing audio before returning `SMAC_WVE_EOF`.

Callers supply bytes from `smac_vfs_read_file` to `smac_wve_open(data, len, out)`. Pure ISO C11 preflight validates the buffer interval `[data, data + len)` and requires `len` in `[16, SMAC_WVE_MAX_FILE_BYTES]` inclusive.
Chunk 0 must be `SCHl` with `size >= 13` and payload prefix `"PT\0\0"`.
Preflight bounds-checks the TLVs, requires a `0xFF` terminator, and permits only zero padding after it.
When `SCCl > 0`, the `0xFD` audio group must contain `0x82 = 2` (stereo) and `0x83 = 7` (EA ADPCM). If present in the group, `0x84` must specify a sample rate in `1..192000` Hz.
Preflight reconciles the declared and actual audio packet counts at the end of the buffer.
Each raw `SCDl` packet must satisfy `size > 20` and `(size - 20) % 30 == 0`.
The declared sample count `count1` must match the block capacity
`count2 = ((size - 20) / 30) * 28`, with `0 < count1 < count2` allowed only
in the final audio packet. These checks run before loading `libav*`, so malformed
`SCDl` containers return `SMAC_WVE_ERR_INVALID` even when `libavformat` is unavailable.
After validation, the reader makes an owned snapshot with `malloc` and `memcpy`, then loads codecs through `src/fmt/av_dl.{h,c}` under D-015 using runtime libraries
without bundling or static linkage. With the `"ea"` demuxer, the reader
streams decoded frames and PCM chunks from the snapshot via a bounded
read-only custom `AVIOContext` (`AVFMT_FLAG_CUSTOM_IO`) with reads and seeks
clamped to `[0, len]`. The reader skips
`avformat_find_stream_info`. Packets flagged `AV_PKT_FLAG_CORRUPT` fail closed before decoder submission.
Audio PCM for a packet is delivered atomically only after confirming exactly one valid frame and no trailing receive error. Callback re-entrancy into `wve` is forbidden, and a guard defers close during callbacks. Demuxer limits are `max_streams = 8`,
`probesize = 262144`, `max_analyze_duration = 500000`, and
`max_index_size = 1048576`. Reader limits are `SMAC_WVE_MAX_FILE_BYTES = 64 MiB`,
`SMAC_WVE_MAX_DIM = 1024`, `SMAC_WVE_MAX_PIXELS = 1M`, `SMAC_WVE_MAX_VIDEO_FRAMES = 16384`,
`SMAC_WVE_MAX_VIDEO_CHUNK_BYTES = 1 MiB`, `SMAC_WVE_MAX_META_CHUNK_BYTES = 64 KiB`,
`SMAC_WVE_MAX_AUDIO_CHUNK_BYTES = 128 KiB`, and `SMAC_WVE_MAX_AUDIO_CHUNK_SAMPLES = 65536`. On open, `out->rgba` is zero-initialized before frame 0. Before delivering PCM, the reader
requires 2-channel stereo EA ADPCM and `(size - 12) % 30 == 0` for every demuxed `SCDl`
packet. It checks the declared sample count `count1` against the block capacity
of `((size - 12) / 30) * 28` samples and the decoded frame sample count. A valid container returns
`SMAC_WVE_ERR_UNAVAILABLE` when `libav*` is absent.

Mapping `movlist.txt` (`#PROJECTS`) entries to movie trigger rules remains
an L4 wiring census item.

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

## Dependencies

OPEN-010 container census and decoder work is complete for 37/37 FLC and
61/61 WVE streams. Remaining work is runtime UI and audio integration and
L4 playback budget verification at source cadence (§7). The budget requires
less than 1% dropped frames and A/V sync within 80 ms on paired movies.
