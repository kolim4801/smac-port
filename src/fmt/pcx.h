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

typedef struct {
  uint16_t x;
  uint16_t y;
  uint16_t width;
  uint16_t height;
} smac_pcx_rect;

static inline void smac_pcx_mask_set(uint8_t mask[32], uint8_t index) {
  mask[index >> 3u] |= (uint8_t)(1u << (index & 7u));
}

/* Expand rect (or the full image if rect is NULL) into tight RGBA8888.
 * The caller frees *out_rgba. On success, returns 0 and sets *out_len to the
 * extracted width times the extracted height times 4. Uses palette_override
 * when non-NULL, otherwise img->palette. Pixels whose palette index bit is
 * set in transparent_mask, when non-NULL, become (0, 0, 0, 0). All other
 * pixels get alpha 255.
 * On invalid image or rect, overflow, or allocation failure, sets
 * *out_rgba = NULL and *out_len = 0 and returns -1. */
int smac_pcx_extract_rgba32(const smac_pcx_image *img, const smac_pcx_rect *rect,
                           const uint8_t palette_override[768],
                           const uint8_t transparent_mask[32],
                           uint8_t **out_rgba, size_t *out_len);

/* Find all minimal axis-aligned interior rectangles (x, y, w, h) with
 * w >= min_width, h >= min_height, x >= 1, y >= 1, x + w < img->width,
 * and y + h < img->height. The 1-pixel perimeter (rows y - 1 and y + h
 * over columns x - 1 through x + w, and columns x - 1 and x + w over rows
 * y - 1 through y + h, including all four corners) consists solely of
 * border_index. The top interior row (row y, columns x through x + w - 1)
 * and left interior column (column x, rows y through y + h - 1) contain
 * no border_index.
 * On success, writes up to max_cells to out_cells when non-NULL in row-major
 * (y, x) order, always writes the total found count to *out_count, and
 * returns 0. Returns -1 if img is invalid, min_width or min_height is zero,
 * out_count is NULL, or max_cells > 0 and out_cells is NULL. */
int smac_pcx_find_atlas_cells(const smac_pcx_image *img, uint8_t border_index,
                             uint16_t min_width, uint16_t min_height,
                             smac_pcx_rect *out_cells, size_t max_cells,
                             size_t *out_count);

#endif
