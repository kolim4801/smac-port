/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_FMT_HD_IMG_H
#define SMAC_FMT_HD_IMG_H

#include <stddef.h>
#include <stdint.h>

enum { SMAC_HD_IMG_MAX_DIM = 4096u, SMAC_HD_IMG_MAX_BYTES = 32u * 1024u * 1024u };

typedef struct smac_hd_image {
  uint32_t *rgba; /* Top-down rows, with each pixel stored as 0xRRGGBBAA. */
  uint32_t width;
  uint32_t height;
} smac_hd_image;

/* Decode PNG, BMP, or TGA from memory or a file. Returns 0 on success and
 * -1 on error, clearing *out on error. Free any prior image before reuse. */
int smac_hd_img_decode(const uint8_t *data, size_t len, smac_hd_image *out);
int smac_hd_img_load_file(const char *path, smac_hd_image *out);
void smac_hd_img_free(smac_hd_image *img);

#endif
