/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_UI_PORTRAIT_FLC_H
#define SMAC_UI_PORTRAIT_FLC_H

#include "fmt/flc.h"
#include "render/iso.h"
#include "vfs/vfs.h"

typedef struct smac_portrait_flc {
    uint8_t *raw;
    size_t raw_len;
    smac_flc flc;
    uint32_t *rgba; /* Packed 0xRRGGBBAA matching smac_iso_sprite. */
    uint16_t w;
    uint16_t h;
    uint32_t accum_ms;
    char stem[32];
    uint8_t active;
} smac_portrait_flc;

void smac_portrait_flc_init(smac_portrait_flc *p);
void smac_portrait_flc_close(smac_portrait_flc *p);

/* Loads "<stem>.flc" case-insensitively (up to 4 MiB) and decodes frame 0.
 * Returns 0 on success or if that stem is already active, or -1 on failure. */
int smac_portrait_flc_open_vfs(smac_portrait_flc *p, const smac_vfs *vfs, const char *stem);

/* Advances by at most one frame per call. Returns 1 on a new frame, 0 otherwise. */
int smac_portrait_flc_step(smac_portrait_flc *p, uint32_t dt_ms);

/* Returns 1 with a borrowed view, or 0 with an empty view if inactive. */
int smac_portrait_flc_sprite(const smac_portrait_flc *p, smac_iso_sprite *out);

#endif /* SMAC_UI_PORTRAIT_FLC_H */
