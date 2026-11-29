/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_FMT_WAV_H
#define SMAC_FMT_WAV_H

#include <stddef.h>
#include <stdint.h>

enum {
    SMAC_WAV_MAX_FILE_BYTES = 16u * 1024u * 1024u,
    SMAC_WAV_MAX_FRAMES = 8u * 1024u * 1024u,
    SMAC_WAV_MAX_LIST_DEPTH = 64u
};

typedef struct smac_wav {
    uint32_t sample_rate;
    uint16_t channels;
    uint16_t bits_per_sample;
    size_t frame_count;
    int16_t *samples;
} smac_wav;

/*
 * Accepts flat little-endian RIFF `WAVE` buffers of 44..SMAC_WAV_MAX_FILE_BYTES
 * bytes. Requires `riff_size + 8 == len` and a zero pad byte after each
 * odd-sized chunk.
 *
 * Requires exactly one top-level uncompressed PCM `fmt ` chunk (16 bytes,
 * or 18 bytes with `cbSize == 0`) for 8- or 16-bit mono or stereo at 22050
 * or 44100 Hz. It must strictly precede exactly one top-level `data` chunk,
 * which must be non-empty and block-aligned with at most SMAC_WAV_MAX_FRAMES
 * frames. Output is normalized to host-endian signed 16-bit interleaved PCM
 * (`frame_count * channels` samples).
 *
 * Skips non-sample top-level metadata chunks such as `LIST`/`INFO` and `smpl`.
 * Structurally validates non-`wavl` `LIST` and embedded `RIFF` container chunks
 * up to `SMAC_WAV_MAX_LIST_DEPTH` nested container levels (`1..64`). Deeper
 * nesting or malformed containers fail closed.
 * Rejects `LIST`/`wavl` wave lists, duplicate `fmt ` or `data` chunks, and
 * compressed or unknown encodings.
 *
 * `*out` must be zero-initialized ({0}) or hold a previously decoded `smac_wav`.
 * On success, frees prior allocations in `*out` and swaps in the new audio.
 * On error, leaves `*out` unchanged.
 */
int smac_wav_decode(const uint8_t *data, size_t len, smac_wav *out);
void smac_wav_free(smac_wav *wav);

#endif
