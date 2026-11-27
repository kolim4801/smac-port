/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pcx: bounded ZSoft v5 8-bpp single-plane RLE PCX image decoder. */
#ifndef SMAC_FMT_PCX_H
#define SMAC_FMT_PCX_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
  uint16_t width;
  uint16_t height;
  uint8_t *pixels;
  uint8_t palette[768];
} smac_pcx_image;

/* Decode a ZSoft v5 8-bpp 1-plane PCX buffer with 0x0C + 768-byte VGA palette
 * trailer (width/height in 1..4096, pixels <= 16777216, bytes_per_line <= 8192,
 * buffer <= 32 MiB). RLE runs may span scanline boundaries in the contiguous planar
 * stream of height * bytes_per_line bytes. Padding columns >= width are discarded.
 * The RLE stream must terminate cleanly at the 0x0C palette marker.
 * Zeroes *out on entry and cleans up on error. Returns 0 on success. */
int smac_pcx_decode(const uint8_t *data, size_t len, smac_pcx_image *out);

void smac_pcx_free(smac_pcx_image *img);

/* Expand decoded palette indices into tight RGBA8888 (caller frees *out_rgba).
 * transparent_index == -1 yields opaque alpha 255; 0..255 maps matching pixels
 * to (0, 0, 0, 0); any other transparent_index returns -1. */
int smac_pcx_to_rgba32(const smac_pcx_image *img, int transparent_index,
                       uint8_t **out_rgba, size_t *out_len);

#endif
