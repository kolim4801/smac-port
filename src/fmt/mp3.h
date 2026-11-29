/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_FMT_MP3_H
#define SMAC_FMT_MP3_H

#include <stddef.h>
#include <stdint.h>

enum {
    SMAC_MP3_OK = 0,
    SMAC_MP3_ERR_INVALID = -1,
    SMAC_MP3_ERR_UNAVAILABLE = -2,
    SMAC_MP3_ERR_NOMEM = -3,
    SMAC_MP3_MAX_FILE_BYTES = 16u * 1024u * 1024u,
    SMAC_MP3_MAX_FRAMES = 8u * 1024u * 1024u,
    SMAC_MP3_MAX_MPEG_FRAMES = 32768u,
    SMAC_MP3_MAX_MM_PAD = 16u,
    SMAC_MP3_MAX_MM_BYTES = 16384u
};

typedef struct smac_mp3 {
    uint32_t sample_rate;
    uint16_t channels;
    uint16_t bits_per_sample;
    size_t frame_count;
    int16_t *samples;
} smac_mp3;

/* Returns 1 if a runtime decoder loads successfully, or 0 otherwise. */
int smac_mp3_available(void);

/*
 * Decode an MP3 buffer with non-NULL data and out and a byte length len in
 * [4, SMAC_MP3_MAX_FILE_BYTES].
 *
 * An optional leading ID3v2 header starts with "ID3". Its major version
 * must be 2, 3, or 4, its minor version must differ from 0xFF, and its
 * flags byte must be 0 (any non-zero flag, including unsynchronization,
 * compression, extended headers, experimental flags, footers, or reserved
 * bits, fails closed with SMAC_MP3_ERR_INVALID). Each of the four synchsafe
 * size bytes must be < 0x80, and 10 + tag_size < len (at least one audio
 * frame must follow).
 *
 * A continuous MPEG Layer III stream begins immediately after the optional
 * tag, or at byte 0 without a tag. Mid-stream gaps and resync are forbidden.
 * Every frame must have the 11-bit sync pattern (0xFFE in the high 12 bits
 * with the adjacent version bit masked out), a valid MPEG version (ver != 1,
 * accepting MPEG-1, MPEG-2, and MPEG-2.5), layer == 1, bitrate_index in
 * [1, 14], sample_rate_index in [0, 2], and emphasis != 2 (reserved MPEG
 * emphasis fails closed). The sample_rate and channels
 * (1 or 2) must match frame 0, and off + frame_size <= len for each frame.
 * The MPEG frame count must be in [1, SMAC_MP3_MAX_MPEG_FRAMES]. The expected
 * PCM frame count (mpeg_frames * samples_per_frame) must be in
 * [1, SMAC_MP3_MAX_FRAMES], using 1152 samples per frame for MPEG-1 and
 * 576 for MPEG-2 and MPEG-2.5.
 *
 * At off, the byte offset after the last MPEG frame, only these endings
 * are accepted:
 * 1. Exact EOF (off == len).
 * 2. An exact 128-byte ID3v1 trailer ("TAG" at off and len - off == 128).
 * 3. A MusicMatch Jukebox 2.50 trailer with total length rem = len - off in
 *    [324, SMAC_MP3_MAX_MM_BYTES]:
 *    - pad in [0, SMAC_MP3_MAX_MM_PAD] leading 0x00 bytes before tag
 *      start mm = data + off + pad (len - (off + pad) >= 324).
 *    - Exact 30-byte header at mm: "18273645\0\0" followed by
 *      "1.010000\0\0" followed by "2.500000\0\0".
 *    - 226 ASCII space (0x20) bytes at mm + 30 .. mm + 255.
 *    - Structured body at [mm + 256, len - 68): zero or more records of
 *      (u16le flen + flen printable ASCII [0x20, 0x7E] bytes + 0x00 padding)
 *      parsed sequentially until the entire remaining span up to len - 68
 *      is a non-empty run of '-' (0x2D) padding bytes. Field lengths with
 *      a low byte of 0x2D, such as 45 bytes, are parsed as records.
 *    - Five little-endian uint32_t offsets o[0..4] at len - 68 satisfying
 *      off <= o[0] <= o[1] <= o[2] <= o[3] <= o[4] <= len - 68,
 *      o[3] in [off + pad, off + pad + 1], and o[4] - o[3] == 256.
 *    - Exact 48-byte footer at len - 48: 32-byte
 *      "Brava Software Inc.             " followed by 16-byte "2.50            ".
 *
 * Pure C11 container and framing validation runs before any runtime
 * decoder is loaded. Malformed, truncated, or unsupported containers
 * fail closed with SMAC_MP3_ERR_INVALID.
 *
 * Decoding uses dlopen() to load system libavcodec and libavutil at runtime
 * and uses the "mp3" or "mp3float" decoder with strict error detection
 * (AV_EF_CRCCHECK | AV_EF_EXPLODE). The decoder also rejects any decoded
 * frame with decode_error_flags != 0 or (flags & AV_FRAME_FLAG_CORRUPT) != 0.
 * Returns SMAC_MP3_ERR_UNAVAILABLE
 * if the decoder is unavailable or the build lacks SMAC_HAVE_LIBAV_HEADERS,
 * SMAC_MP3_ERR_NOMEM on allocation failure, and SMAC_MP3_OK on success.
 *
 * Output is host-endian signed 16-bit interleaved PCM. bits_per_sample is
 * 16, frame_count is in [1, SMAC_MP3_MAX_FRAMES], and samples contains
 * frame_count * channels samples. The total decoded PCM frame_count must
 * match the exact expected PCM frame count (the sum of
 * samples_per_frame across all validated MPEG frames). Concealed corruption
 * or dropped frames fail closed with SMAC_MP3_ERR_INVALID.
 *
 * *out must be zero-initialized ({0}) or hold a previously decoded
 * smac_mp3. On success, the decoder frees the prior out->samples and
 * replaces *out with the new audio. On any error, *out is left
 * byte-for-byte unchanged.
 */
int smac_mp3_decode(const uint8_t *data, size_t len, smac_mp3 *out);

void smac_mp3_free(smac_mp3 *mp3);

#endif /* SMAC_FMT_MP3_H */
