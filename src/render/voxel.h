/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_RENDER_VOXEL_H
#define SMAC_RENDER_VOXEL_H

#include "fmt/cvr.h"

#include <stddef.h>
#include <stdint.h>

enum {
    SMAC_VOXEL_MIN_SPRITE_DIM = 8,
    SMAC_VOXEL_MAX_SPRITE_DIM = 128,
    SMAC_VOXEL_CACHE_CAPACITY = 64
};

typedef struct smac_voxel_sprite {
    uint16_t width;
    uint16_t height;
    int16_t anchor_x;
    int16_t anchor_y;
    uint32_t *rgba; /* 0xRRGGBBAA pixels, with 0 for transparent. */
} smac_voxel_sprite;

typedef struct smac_voxel_part {
    const smac_cvr *cvr;
    const char *hardpoint_hint; /* Optional case-insensitive substring of a chassis dummy name. */
    float offset[3];            /* Chassis-space translation when no dummy frame is usable. */
    float scale;                /* Nonpositive or nonfinite values use 1.0f. */
} smac_voxel_part;

/* *out must be zero-initialized ({0}) or previously initialized.
 * On error, *out and its pixel data are unchanged. */
int smac_voxel_rasterize(const smac_cvr *cvr, uint32_t frame_index,
                         float yaw_deg, uint32_t faction_rgb,
                         uint16_t sprite_w, uint16_t sprite_h,
                         smac_voxel_sprite *out);
/* Same output contract as smac_voxel_rasterize. Pass 1..8 parts with the chassis first. */
int smac_voxel_rasterize_composite(const smac_voxel_part *parts, size_t part_count,
                                   uint32_t frame_index, float yaw_deg,
                                   uint32_t faction_rgb, uint16_t sprite_w,
                                   uint16_t sprite_h, smac_voxel_sprite *out);
/* Quality 0 selects Classic. All nonzero values select HD lighting and 2x SSAA. */
int smac_voxel_rasterize_ex(const smac_cvr *cvr, uint32_t frame_index,
                            float yaw_deg, uint32_t faction_rgb,
                            uint16_t sprite_w, uint16_t sprite_h, uint8_t quality,
                            smac_voxel_sprite *out);
int smac_voxel_rasterize_composite_ex(const smac_voxel_part *parts, size_t part_count,
                                      uint32_t frame_index, float yaw_deg,
                                      uint32_t faction_rgb, uint16_t sprite_w,
                                      uint16_t sprite_h, uint8_t quality,
                                      smac_voxel_sprite *out);
void smac_voxel_sprite_free(smac_voxel_sprite *s);

typedef struct smac_voxel_cache_entry {
    uint64_t model_key;
    uint32_t frame_index;
    uint32_t faction_rgb;
    uint16_t sprite_w;
    uint16_t sprite_h;
    uint8_t facing_octant;
    uint8_t used;
    uint8_t quality;
    uint64_t last_used;
    smac_voxel_sprite sprite;
} smac_voxel_cache_entry;

typedef struct smac_voxel_cache {
    smac_voxel_cache_entry entries[SMAC_VOXEL_CACHE_CAPACITY];
    uint64_t tick;
    size_t count;
    void *scratch_slices;
    size_t scratch_slices_cap;
    void *scratch_proj;
    size_t scratch_proj_cap;
    uint32_t *scratch_ss;
    size_t scratch_ss_cap;
    float *scratch_zbuf;
    size_t scratch_zbuf_cap;
} smac_voxel_cache;

void smac_voxel_cache_init(smac_voxel_cache *c);
void smac_voxel_cache_free(smac_voxel_cache *c);
const smac_voxel_sprite *smac_voxel_cache_peek(smac_voxel_cache *c,
                                              uint64_t model_key,
                                              uint32_t frame_index,
                                              uint8_t facing_octant,
                                              uint32_t faction_rgb,
                                              uint16_t sprite_w,
                                              uint16_t sprite_h);
const smac_voxel_sprite *smac_voxel_cache_get(smac_voxel_cache *c,
                                             uint64_t model_key,
                                             const smac_cvr *cvr,
                                             uint32_t frame_index,
                                             uint8_t facing_octant,
                                             uint32_t faction_rgb,
                                             uint16_t sprite_w,
                                             uint16_t sprite_h);
/* model_key identifies the full composition in the shared cache. */
const smac_voxel_sprite *smac_voxel_cache_get_composite(smac_voxel_cache *c,
                                                        uint64_t model_key,
                                                        const smac_voxel_part *parts,
                                                        size_t part_count,
                                                        uint32_t frame_index,
                                                        uint8_t facing_octant,
                                                        uint32_t faction_rgb,
                                                        uint16_t sprite_w,
                                                        uint16_t sprite_h);

/* Cached quality uses the same Classic and HD modes as rasterization. */
const smac_voxel_sprite *smac_voxel_cache_peek_ex(smac_voxel_cache *c, uint64_t model_key,
                                                 uint32_t frame_index, uint8_t facing_octant,
                                                 uint32_t faction_rgb, uint16_t sprite_w,
                                                 uint16_t sprite_h, uint8_t quality);
const smac_voxel_sprite *smac_voxel_cache_get_ex(smac_voxel_cache *c, uint64_t model_key,
                                                const smac_cvr *cvr, uint32_t frame_index,
                                                uint8_t facing_octant, uint32_t faction_rgb,
                                                uint16_t sprite_w, uint16_t sprite_h,
                                                uint8_t quality);
const smac_voxel_sprite *smac_voxel_cache_get_composite_ex(
    smac_voxel_cache *c, uint64_t model_key, const smac_voxel_part *parts, size_t part_count,
    uint32_t frame_index, uint8_t facing_octant, uint32_t faction_rgb,
    uint16_t sprite_w, uint16_t sprite_h, uint8_t quality);

#endif
