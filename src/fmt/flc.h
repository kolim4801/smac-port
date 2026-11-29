/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_FMT_FLC_H
#define SMAC_FMT_FLC_H

#include <stddef.h>
#include <stdint.h>

enum {
    SMAC_FLC_HEADER_BYTES = 128u,
    SMAC_FLC_MAGIC = 0xAF12u,
    SMAC_FLC_MAX_DIM = 2048u,
    SMAC_FLC_MAX_PIXELS = 4u * 1024u * 1024u,
    SMAC_FLC_MAX_FRAMES = 1024u,
    SMAC_FLC_MAX_SUBCHUNKS = 16u,
    SMAC_FLC_MAX_FILE_BYTES = 16u * 1024u * 1024u
};

/*
 * The container is flat, non-recursive Autodesk FLC and accepts only 0xAF12
 * (0xAF11 is rejected). header.size must equal len exactly, with len in
 * [128, SMAC_FLC_MAX_FILE_BYTES]. The depth must be 8. Width and height
 * must each be in [1, SMAC_FLC_MAX_DIM], and width * height must be at most
 * SMAC_FLC_MAX_PIXELS. frame_count must be in [1, SMAC_FLC_MAX_FRAMES].
 *
 * The top-level chunk stream may begin with one 0xF100 (PREFIX) chunk of
 * at least 16 bytes (opaque metadata skipped), strictly before the first
 * frame. It must then contain exactly frame_count 0xF1FA chunks, or
 * frame_count + 1 with a final ring chunk. Each 0xF1FA chunk is at least
 * 16 bytes and contains at most SMAC_FLC_MAX_SUBCHUNKS subchunks. Exceeding
 * that limit fails closed. The chunk stream must end exactly at len.
 * When nonzero, oframe1 and oframe2 must match the
 * offsets of 0xF1FA chunks 0 and 1, respectively. Nonzero width and height
 * overrides in a 0xF1FA chunk must match the corresponding header values.
 * Unknown top-level chunks fail closed.
 * A ring chunk with delay == 0 uses frame 0's delay override if nonzero,
 * otherwise it uses speed_ms.
 *
 * Supported frame subchunks:
 *   COLOR_256 (4).
 *   DELTA_FLC/SS2 (7). 0xC000 line skips must precede any 0x8000 opcode.
 *       At most one 0x8000 opcode may appear per line, immediately before
 *       the packet-count word. It sets the last byte of the current line.
 *       code == 0 is an x-skip no-op, and 0x4000 is rejected.
 *       For odd widths, 16-bit word-aligned copy/repeat packets
 *       may reach width + 1, with the trailing pad byte beyond column
 *       width - 1 discarded. Packets exceeding width + (width & 1) fail closed.
 *   COLOR_64 (11). Color components must be <= 63.
 *   DELTA_FLI/LC (12).
 *   BLACK (13).
 *   BYTE_RUN (15).
 *   LITERAL (16). Accepts the standard plen == w*h form, its padded
 *       form, and the Autodesk odd-pixel trailing-subchunk quirk
 *       with plen == w*h - 1 followed by the final pixel and 1-byte even pad
 *       within the enclosing frame chunk (6 + w*h + 1 remaining bytes).
 *   PSTAMP (18). Skipped.
 * Unknown or truncated subchunks fail closed.
 */
typedef struct smac_flc {
    const uint8_t *data;
    size_t data_len;
    uint16_t width;
    uint16_t height;
    uint16_t frame_count;
    uint16_t flags;
    uint32_t speed_ms;
    uint32_t frame_delay_ms;
    int has_ring;
    int has_frame;
    uint16_t last_subchunks;
    size_t total_chunks;
    size_t *frame_offsets;
    size_t next_chunk;
    uint16_t current_frame;
    uint8_t *pixels;
    uint8_t palette[768];
} smac_flc;

/*
 * Pass a zero-initialized ({0}) or closed smac_flc as out. The caller
 * retains ownership of data and must keep it alive until smac_flc_close.
 * On failure, out is unchanged.
 */
int smac_flc_open(const uint8_t *data, size_t len, smac_flc *out);

/*
 * When the final ring chunk is an empty 16-byte chunk with zero subchunks,
 * smac_flc_next_frame resets the staging framebuffer and palette and
 * re-decodes frame chunk 0 so frame 0 and subsequent loop deltas remain exact.
 * On failure, flc is unchanged. This guarantee covers every byte of the
 * smac_flc object and the framebuffer pointed to by flc->pixels.
 */
int smac_flc_next_frame(smac_flc *flc);

void smac_flc_reset(smac_flc *flc);
void smac_flc_close(smac_flc *flc);

/* Fails closed when has_frame == 0. */
int smac_flc_to_rgba32(const smac_flc *flc, uint8_t *out_rgba, size_t out_bytes);

#endif /* SMAC_FMT_FLC_H */
