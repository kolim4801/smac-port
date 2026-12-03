/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/pcx.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

enum {
  PCX_HEADER_SIZE = 128,
  PCX_PALETTE_TRAILER = 769,
  PCX_PALETTE_BYTES = 768,
  PCX_MAX_DIM = 4096,
  PCX_MAX_BPL = 8192
};

#define PCX_MAX_PIXELS 16777216ULL
#define PCX_MAX_FILE_BYTES (32u * 1024u * 1024u)

static uint16_t u16le(const uint8_t *bytes)
{
  return (uint16_t)((uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8u));
}

int smac_pcx_decode(const uint8_t *data, size_t len, smac_pcx_image *out)
{
  if (out == NULL)
    return -1;
  memset(out, 0, sizeof *out);

  if (data == NULL || len < PCX_HEADER_SIZE + PCX_PALETTE_TRAILER ||
      len > PCX_MAX_FILE_BYTES)
    return -1;
  if (data[0] != 0x0Au || data[1] != 5u || data[2] != 1u ||
      data[3] != 8u || data[65] != 1u)
    return -1;

  uint16_t xmin = u16le(data + 4);
  uint16_t ymin = u16le(data + 6);
  uint16_t xmax = u16le(data + 8);
  uint16_t ymax = u16le(data + 10);
  uint16_t bpl = u16le(data + 66);

  if (xmax < xmin || ymax < ymin)
    return -1;
  uint32_t w = (uint32_t)xmax - (uint32_t)xmin + 1u;
  uint32_t h = (uint32_t)ymax - (uint32_t)ymin + 1u;
  if (w == 0u || w > PCX_MAX_DIM || h == 0u || h > PCX_MAX_DIM ||
      (uint64_t)w * (uint64_t)h > PCX_MAX_PIXELS ||
      (uint64_t)w * (uint64_t)h > SIZE_MAX)
    return -1;
  if ((uint32_t)bpl < w || bpl > PCX_MAX_BPL)
    return -1;
  if ((uint64_t)h * (uint64_t)bpl > (uint64_t)SIZE_MAX)
    return -1;
  size_t total_bytes = (size_t)h * (size_t)bpl;

  size_t pos = PCX_HEADER_SIZE;
  size_t rle_end = len - PCX_PALETTE_TRAILER;
  if (data[rle_end] != 0x0Cu)
    return -1;

  size_t px_count = (size_t)w * (size_t)h;
  uint8_t *pixels = malloc(px_count);
  if (pixels == NULL)
    return -1;

  uint32_t y = 0u, col = 0u;
  size_t decoded = 0u;
  while (decoded < total_bytes) {
    if (pos >= rle_end)
      goto fail;
    uint8_t b = data[pos++];
    uint32_t run = 1u;
    uint8_t val = b;
    if ((b & 0xC0u) == 0xC0u) {
      run = (uint32_t)(b & 0x3Fu);
      if (run == 0u || pos >= rle_end)
        goto fail;
      val = data[pos++];
    }
    if ((size_t)run > total_bytes - decoded)
      goto fail;
    decoded += (size_t)run;

    uint32_t rem = run;
    while (rem > 0u) {
      uint32_t avail = (uint32_t)bpl - col;
      uint32_t take = (rem < avail) ? rem : avail;
      if (col < w) {
        uint32_t vis = w - col;
        if (take < vis)
          vis = take;
        memset(pixels + (size_t)y * (size_t)w + (size_t)col, val, (size_t)vis);
      }
      col += take;
      rem -= take;
      if (col == (uint32_t)bpl) {
        col = 0u;
        y++;
      }
    }
  }
  if (pos != rle_end)
    goto fail;

  memcpy(out->palette, data + len - PCX_PALETTE_BYTES, PCX_PALETTE_BYTES);
  out->width = (uint16_t)w;
  out->height = (uint16_t)h;
  out->pixels = pixels;
  return 0;

fail:
  free(pixels);
  return -1;
}

void smac_pcx_free(smac_pcx_image *img)
{
  if (img == NULL)
    return;
  free(img->pixels);
  memset(img, 0, sizeof *img);
}

int smac_pcx_to_rgba32(const smac_pcx_image *img, int transparent_index,
                       uint8_t **out_rgba, size_t *out_len)
{
  if (out_rgba == NULL || out_len == NULL)
    return -1;
  if (transparent_index < -1 || transparent_index > 255) {
    *out_rgba = NULL;
    *out_len = 0u;
    return -1;
  }

  uint8_t mask[32] = {0};
  if (transparent_index >= 0)
    smac_pcx_mask_set(mask, (uint8_t)transparent_index);
  return smac_pcx_extract_rgba32(img, NULL, NULL,
                                 transparent_index >= 0 ? mask : NULL,
                                 out_rgba, out_len);
}

int smac_pcx_extract_rgba32(const smac_pcx_image *img, const smac_pcx_rect *rect,
                           const uint8_t palette_override[768],
                           const uint8_t transparent_mask[32],
                           uint8_t **out_rgba, size_t *out_len)
{
  if (out_rgba == NULL || out_len == NULL)
    return -1;
  *out_rgba = NULL;
  *out_len = 0u;
  if (img == NULL || img->pixels == NULL ||
      img->width < 1u || img->width > PCX_MAX_DIM ||
      img->height < 1u || img->height > PCX_MAX_DIM)
    return -1;

  smac_pcx_rect r = rect ? *rect : (smac_pcx_rect){0u, 0u, img->width, img->height};
  if (r.width < 1u || r.height < 1u ||
      (uint32_t)r.x + (uint32_t)r.width > (uint32_t)img->width ||
      (uint32_t)r.y + (uint32_t)r.height > (uint32_t)img->height)
    return -1;

  uint64_t pixel_count = (uint64_t)r.width * (uint64_t)r.height;
  if (pixel_count > PCX_MAX_PIXELS || pixel_count > SIZE_MAX / 4u)
    return -1;

  size_t len = (size_t)pixel_count * 4u;
  uint8_t *rgba = malloc(len);
  if (rgba == NULL)
    return -1;

  const uint8_t *pal = palette_override ? palette_override : img->palette;
  uint8_t *pixel = rgba;
  for (size_t row = 0u; row < r.height; ++row) {
    const uint8_t *src = img->pixels + (size_t)(r.y + row) * img->width + r.x;
    for (size_t col = 0u; col < r.width; ++col, pixel += 4u) {
      uint8_t idx = src[col];
      if (transparent_mask != NULL &&
          (transparent_mask[idx >> 3u] & (1u << (idx & 7u)))) {
        memset(pixel, 0, 4u);
      } else {
        memcpy(pixel, pal + (size_t)idx * 3u, 3u);
        pixel[3] = 255u;
      }
    }
  }

  *out_rgba = rgba;
  *out_len = len;
  return 0;
}

int smac_pcx_find_atlas_cells(const smac_pcx_image *img, uint8_t border_index,
                             uint16_t min_width, uint16_t min_height,
                             smac_pcx_rect *out_cells, size_t max_cells,
                             size_t *out_count)
{
  if (out_count == NULL)
    return -1;
  *out_count = 0u;
  if (img == NULL || img->pixels == NULL ||
      img->width < 1u || img->width > PCX_MAX_DIM ||
      img->height < 1u || img->height > PCX_MAX_DIM ||
      min_width < 1u || min_height < 1u || (max_cells > 0u && out_cells == NULL))
    return -1;

  if ((uint32_t)img->width < (uint32_t)min_width + 2u ||
      (uint32_t)img->height < (uint32_t)min_height + 2u)
    return 0;

  size_t w = img->width;
  size_t h = img->height;
  const uint8_t *pixels = img->pixels;
  size_t found = 0u;
  for (size_t y = 1u; y < h - 1u; ++y) {
    const uint8_t *top = pixels + (y - 1u) * w;
    const uint8_t *row = top + w;
    for (size_t x = 1u; x < w - 1u; ++x) {
      if (row[x] == border_index || top[x - 1u] != border_index ||
          top[x] != border_index || row[x - 1u] != border_index)
        continue;

      size_t x2 = x;
      while (x2 < w && row[x2] != border_index && top[x2] == border_index)
        ++x2;
      if (x2 == w || row[x2] != border_index || top[x2] != border_index ||
          x2 - x < min_width)
        continue;

      size_t y2 = y;
      while (y2 < h && pixels[y2 * w + x] != border_index &&
             pixels[y2 * w + x - 1u] == border_index)
        ++y2;
      if (y2 == h || y2 - y < min_height)
        continue;

      const uint8_t *bottom = pixels + y2 * w;
      if (bottom[x] != border_index || bottom[x - 1u] != border_index ||
          bottom[x2] != border_index)
        continue;

      size_t cx = x;
      while (cx < x2 && bottom[cx] == border_index)
        ++cx;
      if (cx != x2)
        continue;

      size_t cy = y;
      while (cy < y2 && pixels[cy * w + x2] == border_index)
        ++cy;
      if (cy != y2)
        continue;

      if (found < max_cells)
        out_cells[found] = (smac_pcx_rect){
          (uint16_t)x, (uint16_t)y, (uint16_t)(x2 - x), (uint16_t)(y2 - y)
        };
      ++found;
    }
  }

  *out_count = found;
  return 0;
}
