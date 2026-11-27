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
  *out_rgba = NULL;
  *out_len = 0u;

  if (img == NULL || img->pixels == NULL ||
      img->width < 1u || img->width > PCX_MAX_DIM ||
      img->height < 1u || img->height > PCX_MAX_DIM ||
      transparent_index < -1 || transparent_index > 255)
    return -1;

  uint64_t pixel_count = (uint64_t)img->width * (uint64_t)img->height;
  if (pixel_count > PCX_MAX_PIXELS || pixel_count > SIZE_MAX / 4u)
    return -1;

  size_t px_count = (size_t)pixel_count;
  size_t len = px_count * 4u;
  uint8_t *rgba = malloc(len);
  if (rgba == NULL)
    return -1;

  for (size_t i = 0u; i < px_count; ++i) {
    uint8_t idx = img->pixels[i];
    uint8_t *pixel = rgba + i * 4u;
    if (transparent_index >= 0 && (int)idx == transparent_index) {
      memset(pixel, 0, 4u);
    } else {
      memcpy(pixel, img->palette + (size_t)idx * 3u, 3u);
      pixel[3] = 255u;
    }
  }

  *out_rgba = rgba;
  *out_len = len;
  return 0;
}
