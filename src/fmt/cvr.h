/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_FMT_CVR_H
#define SMAC_FMT_CVR_H

#include <stddef.h>
#include <stdint.h>

enum {
    SMAC_CVR_OK = 0,
    SMAC_CVR_ERR_INVALID = -1,
    SMAC_CVR_ERR_NOMEM = -2
};

enum {
    SMAC_CVR_MAX_FILE_BYTES = 4u * 1024u * 1024u,
    SMAC_CVR_MAX_NAME = 64u,
    SMAC_CVR_MAX_OBJECTS = 256u,
    SMAC_CVR_MAX_FRAMES = 256u,
    SMAC_CVR_MAX_LODS_PER_OBJECT = 16u,
    SMAC_CVR_MAX_TOTAL_LODS = 512u,
    SMAC_CVR_MAX_SUBBLOCKS = 1024u,
    SMAC_CVR_MAX_VOXELS = 1024u * 1024u,
    SMAC_CVR_PALETTE_COLORS = 256u,
    SMAC_CVR_SHADE_LEVELS = 24u
};

enum {
    SMAC_CVR_LOD_HAS_NEXT = 0x01u,
    SMAC_CVR_LOD_SUBBLOCKED = 0x02u,
    SMAC_CVR_LOD_SENTINEL = 0x08u
};

typedef struct smac_cvr_voxel {
    int16_t x, y, z;
    uint16_t normal_index; /* raw 11-bit index 0..2047; LUT mapping deferred to visual probe */
    uint8_t color_index;
    uint8_t reserved;
} smac_cvr_voxel;

typedef struct smac_cvr_lod {
    uint32_t flags;
    float voxel_scale;
    int16_t dims[3];
    int16_t min_pos[3];
    uint32_t subblock_count;
    uint32_t voxel_offset;
    uint32_t voxel_count;
} smac_cvr_lod;

typedef struct smac_cvr_frame {
    uint8_t flags;
    float translation[3];
    float matrix[9];
} smac_cvr_frame;

typedef struct smac_cvr_object {
    char name[SMAC_CVR_MAX_NAME];
    uint32_t lod_offset;
    uint32_t lod_count;
    uint32_t frame_offset;
} smac_cvr_object;

typedef struct smac_cvr_palette {
    char name[SMAC_CVR_MAX_NAME];
    uint8_t start_index;
    uint8_t color_count;
    uint8_t rgb[SMAC_CVR_PALETTE_COLORS * 3u];
    uint8_t shade_index[SMAC_CVR_SHADE_LEVELS * SMAC_CVR_PALETTE_COLORS];
    int has_highcolor_shade;
    uint16_t highcolor_header[2];
    uint16_t *highcolor_shade;
} smac_cvr_palette;

typedef struct smac_cvr {
    float version;
    char source_name[SMAC_CVR_MAX_NAME];
    char scene_name[SMAC_CVR_MAX_NAME];
    smac_cvr_palette palette;
    uint32_t frame_count;
    smac_cvr_object *objects;
    size_t object_count;
    smac_cvr_lod *lods;
    size_t lod_count;
    smac_cvr_voxel *voxels;
    size_t voxel_count;
    smac_cvr_frame *frames;
    size_t frame_count_total;
} smac_cvr;

/*
 * Accepts a little-endian CVR container with the `CVR\0` magic and a
 * complete record stream ending exactly at EOF. Record tags, lengths,
 * counts, and offsets must agree with the container layout. Requires
 * len <= SMAC_CVR_MAX_FILE_BYTES and all records within the limits above.
 * Names must fit with a terminating NUL.
 *
 * The palette color range beginning at start_index must fit in 256
 * entries. RGB triplets are indexed by palette entry, and the index
 * shade table has 24 rows of 256 entries. When present, the highcolor
 * shade table has a two-word header and 24 rows of 256 words. When
 * absent, has_highcolor_shade is zero and highcolor_shade is NULL.
 *
 * LOD chains must honor HAS_NEXT and SENTINEL and use only the flags
 * above. SUBBLOCKED payloads must contain the declared sub-blocks, each
 * bounded by its declared extent. Every single-block or sub-block run
 * must emit at least one voxel. The record count must be >= 2 when
 * SMAC_CVR_LOD_SENTINEL is set and >= 1 otherwise. Sentinel-only empty
 * runs are rejected. Decode packed voxels step-first,
 * applying each encoded step before using the resulting position for
 * that voxel. Sub-block steps start from the sub-block origin. Decoded
 * positions must fit their block and LOD bounds. In sub-blocked LODs,
 * the stepped local coordinate pos must lie within [smin, smin + sdims)
 * and the translated coordinate center + pos must lie within the LOD's
 * [min_pos, min_pos + dims), with inclusive lower and exclusive upper
 * bounds on every axis. Object LOD and frame
 * offsets and LOD voxel offsets are indices into the corresponding
 * result arrays. Each object has frame_count frames.
 *
 * `*out` must be zero-initialized ({0}) or hold a previously parsed `smac_cvr`.
 * The caller retains ownership of data and must keep it readable and
 * unchanged throughout the call. The result owns its arrays, including
 * the optional highcolor shade table, and borrows no input storage.
 * On success, frees prior allocations in `*out` and swaps in the new result.
 * On error, leaves `*out` and its allocations unchanged. Returns
 * SMAC_CVR_ERR_INVALID for invalid input or SMAC_CVR_ERR_NOMEM on allocation
 * failure.
 */
int smac_cvr_parse(const uint8_t *data, size_t len, smac_cvr *out);
void smac_cvr_free(smac_cvr *cvr);

/* Returns a borrowed pointer to the matching object, or NULL. */
const smac_cvr_object *smac_cvr_find_object(const smac_cvr *cvr, const char *name);

/* Returns a borrowed pointer to obj's frame at frame_index, or NULL. */
const smac_cvr_frame *smac_cvr_object_frame(const smac_cvr *cvr, const smac_cvr_object *obj, uint32_t frame_index);

#endif
