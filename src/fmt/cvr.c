/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/cvr.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const uint8_t *p;
    size_t len;
} cvr_span;

enum { SHADE_ENTRIES = SMAC_CVR_PALETTE_COLORS * SMAC_CVR_SHADE_LEVELS };

static uint16_t le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8u));
}

static int16_t le_s16(const uint8_t *p)
{
    uint16_t u = le16(p);
    return (u & 0x8000u) ? (int16_t)(-(int32_t)(uint16_t)~u - 1) : (int16_t)u;
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8u) |
           ((uint32_t)p[2] << 16u) | ((uint32_t)p[3] << 24u);
}

static int le_f32(const uint8_t *p, float *value)
{
    uint32_t bits = le32(p);
    if (sizeof *value != sizeof bits)
        return 0;
    memcpy(value, &bits, sizeof bits);
    return isfinite(*value);
}

static int chunk(cvr_span *parent, uint32_t id, cvr_span *payload)
{
    if (parent->len < 8u || le32(parent->p) != id)
        return 0;
    uint32_t size = le32(parent->p + 4u);
    if (size < 8u || size > parent->len)
        return 0;
    *payload = (cvr_span){parent->p + 8u, size - 8u};
    parent->p += size;
    parent->len -= size;
    return 1;
}

static int name_chunk(cvr_span *parent, uint32_t id, char *name, int empty_ok)
{
    cvr_span s;
    if (!chunk(parent, id, &s) || (!empty_ok && s.len == 0u) ||
        s.len >= SMAC_CVR_MAX_NAME)
        return 0;
    for (size_t i = 0; i < s.len; ++i) {
        if (s.p[i] < 0x20u || s.p[i] > 0x7eu)
            return 0;
    }
    memcpy(name, s.p, s.len);
    name[s.len] = '\0';
    return 1;
}

static int palette(cvr_span s, smac_cvr_palette *pal)
{
    cvr_span colors, high;
    if (!name_chunk(&s, 0x01010000u, pal->name, 0) ||
        !chunk(&s, 0x01020000u, &colors) || colors.len != 6914u)
        return 0;
    pal->start_index = colors.p[0];
    pal->color_count = colors.p[1];
    if (pal->color_count == 0u ||
        (uint32_t)pal->start_index + (uint32_t)pal->color_count > 256u)
        return 0;
    memcpy(pal->rgb, colors.p + 2u, sizeof pal->rgb);
    memcpy(pal->shade_index, colors.p + 2u + sizeof pal->rgb,
           sizeof pal->shade_index);
    if (s.len == 0u)
        return 1;
    if (!chunk(&s, 0x01030000u, &high) || high.len != 12292u || s.len != 0u)
        return 0;
    pal->has_highcolor_shade = 1;
    pal->highcolor_header[0] = le16(high.p);
    pal->highcolor_header[1] = le16(high.p + 2u);
    if (pal->highcolor_shade) {
        for (size_t i = 0; i < SHADE_ENTRIES; ++i)
            pal->highcolor_shade[i] = le16(high.p + 4u + 2u * i);
    }
    return 1;
}

static int decode_voxels(smac_cvr *cvr, const smac_cvr_lod *lod,
                         const uint8_t *rec, uint32_t count,
                         const int16_t start[3], const int16_t center[3],
                         const int16_t min[3], const int16_t dims[3])
{
    int32_t pos[3] = {start[0], start[1], start[2]};
    int sentinel = (lod->flags & SMAC_CVR_LOD_SENTINEL) != 0u;
    for (uint32_t k = 0; k < count; ++k, rec += 3u) {
        unsigned op = rec[0] >> 3u;
        if (sentinel && k == count - 1u)
            return op == 26u;
        if (op >= 26u || cvr->voxel_count >= SMAC_CVR_MAX_VOXELS)
            return 0;

        unsigned idx = op < 13u ? op : op + 1u;
        pos[0] += (int32_t)(idx / 9u) - 1;
        pos[1] += (int32_t)((idx / 3u) % 3u) - 1;
        pos[2] += (int32_t)(idx % 3u) - 1;

        int32_t world[3];
        for (size_t a = 0; a < 3u; ++a) {
            world[a] = pos[a] + center[a];
            if (pos[a] < min[a] || pos[a] >= (int32_t)min[a] + dims[a] ||
                world[a] < INT16_MIN || world[a] > INT16_MAX ||
                world[a] < lod->min_pos[a] ||
                world[a] >= (int32_t)lod->min_pos[a] + lod->dims[a])
                return 0;
        }
        if (cvr->voxels) {
            cvr->voxels[cvr->voxel_count] = (smac_cvr_voxel){
                .x = (int16_t)world[0],
                .y = (int16_t)world[1],
                .z = (int16_t)world[2],
                .normal_index = (uint16_t)(((uint16_t)(rec[0] & 7u) << 8u) | rec[1]),
                .color_index = rec[2]
            };
        }
        ++cvr->voxel_count;
    }
    return 1;
}

static int subblocks(smac_cvr *cvr, smac_cvr_lod *lod, cvr_span s,
                     uint32_t min_count)
{
    while (s.len != 0u) {
        if (s.len < 32u || lod->subblock_count >= SMAC_CVR_MAX_SUBBLOCKS)
            return 0;
        uint32_t count = le32(s.p + 24u);
        if (le32(s.p + 28u) != 0u || count < min_count ||
            count > (s.len - 32u) / 3u)
            return 0;

        int16_t center[3], min[3], dims[3], start[3];
        for (size_t a = 0; a < 3u; ++a) {
            center[a] = le_s16(s.p + 2u * a);
            min[a] = le_s16(s.p + 6u + 2u * a);
            dims[a] = le_s16(s.p + 12u + 2u * a);
            start[a] = le_s16(s.p + 18u + 2u * a);
            if (dims[a] <= 0)
                return 0;
        }
        if (!decode_voxels(cvr, lod, s.p + 32u, count, start, center, min, dims))
            return 0;
        size_t used = 32u + (size_t)count * 3u;
        s.p += used;
        s.len -= used;
        ++lod->subblock_count;
    }
    return lod->subblock_count != 0u;
}

static int lod_chain(cvr_span s, smac_cvr *cvr, smac_cvr_object *obj)
{
    if (s.len == 0u) return 0;
    while (s.len != 0u) {
        if (s.len < 42u || obj->lod_count >= SMAC_CVR_MAX_LODS_PER_OBJECT ||
            cvr->lod_count >= SMAC_CVR_MAX_TOTAL_LODS)
            return 0;
        const uint8_t *p = s.p;
        uint32_t size = le32(p + 12u);
        smac_cvr_lod lod = {.flags = le32(p), .voxel_offset = (uint32_t)cvr->voxel_count};
        if ((lod.flags & ~UINT32_C(0x0b)) != 0u || le32(p + 4u) != s.len ||
            !le_f32(p + 8u, &lod.voxel_scale) || lod.voxel_scale <= 0.0f ||
            size < 47u || size > s.len || le32(p + 16u) != size - 1u ||
            ((lod.flags & SMAC_CVR_LOD_HAS_NEXT) != 0u) != (size < s.len) ||
            memcmp(p + size - 5u, "\0\0\0\0\0", 5u) != 0)
            return 0;

        int16_t start[3];
        for (size_t a = 0; a < 3u; ++a) {
            lod.dims[a] = le_s16(p + 20u + 2u * a);
            lod.min_pos[a] = le_s16(p + 26u + 2u * a);
            start[a] = le_s16(p + 32u + 2u * a);
            if (lod.dims[a] <= 0)
                return 0;
        }
        uint32_t count = le32(p + 38u);
        uint32_t min_count = (lod.flags & SMAC_CVR_LOD_SENTINEL) ? 2u : 1u;
        if (lod.flags & SMAC_CVR_LOD_SUBBLOCKED) {
            if (!subblocks(cvr, &lod, (cvr_span){p + 42u, size - 47u}, min_count) ||
                cvr->voxel_count - lod.voxel_offset != count)
                return 0;
        } else {
            const int16_t center[3] = {0, 0, 0};
            if (count < min_count || count > (size - 47u) / 3u ||
                42u + count * 3u + 5u != size ||
                !decode_voxels(cvr, &lod, p + 42u, count, start, center,
                               lod.min_pos, lod.dims))
                return 0;
        }
        lod.voxel_count = (uint32_t)(cvr->voxel_count - lod.voxel_offset);
        if (cvr->lods)
            cvr->lods[cvr->lod_count] = lod;
        ++cvr->lod_count;
        ++obj->lod_count;
        s.p += size;
        s.len -= size;
    }
    return 1;
}

static int frames(cvr_span s, smac_cvr *cvr)
{
    cvr_span flags, translations, matrices;
    size_t count = cvr->frame_count;
    if (!chunk(&s, 0x04040301u, &flags) || flags.len != count ||
        !chunk(&s, 0x04040302u, &translations) || translations.len != count * 12u ||
        !chunk(&s, 0x04040303u, &matrices) || matrices.len != count * 36u ||
        s.len != 0u)
        return 0;
    for (size_t i = 0; i < count; ++i) {
        smac_cvr_frame frame = {.flags = flags.p[i]};
        for (size_t a = 0; a < 3u; ++a) {
            if (!le_f32(translations.p + i * 12u + a * 4u, &frame.translation[a]))
                return 0;
        }
        for (size_t a = 0; a < 9u; ++a) {
            if (!le_f32(matrices.p + i * 36u + a * 4u, &frame.matrix[a]))
                return 0;
        }
        if (cvr->frames)
            cvr->frames[cvr->frame_count_total] = frame;
        ++cvr->frame_count_total;
    }
    return 1;
}

static int object(cvr_span s, smac_cvr *cvr, smac_cvr_object *obj)
{
    cvr_span wrapper, model, animation;
    obj->lod_offset = (uint32_t)cvr->lod_count;
    obj->frame_offset = (uint32_t)cvr->frame_count_total;
    if (!name_chunk(&s, 0x04040100u, obj->name, 1))
        return 0;
    if (s.len >= 8u && le32(s.p) == 0x04040200u) {
        if (!chunk(&s, 0x04040200u, &wrapper) ||
            !chunk(&wrapper, 0x04040201u, &model) || wrapper.len != 0u ||
            !lod_chain(model, cvr, obj))
            return 0;
    }
    return chunk(&s, 0x04040300u, &animation) && s.len == 0u &&
           frames(animation, cvr);
}

static int count_chunk(cvr_span *s, uint32_t id, uint32_t cap, uint32_t *count)
{
    cvr_span v;
    if (!chunk(s, id, &v) || v.len != 4u)
        return 0;
    *count = le32(v.p);
    return *count != 0u && *count <= cap;
}

static int scene(cvr_span s, smac_cvr *cvr)
{
    uint32_t count;
    if (!name_chunk(&s, 0x04010000u, cvr->scene_name, 0) ||
        !count_chunk(&s, 0x04020000u, SMAC_CVR_MAX_OBJECTS, &count) ||
        !count_chunk(&s, 0x04030000u, SMAC_CVR_MAX_FRAMES, &cvr->frame_count))
        return 0;
    cvr->object_count = count;
    for (size_t i = 0; i < count; ++i) {
        cvr_span record;
        smac_cvr_object obj = {0};
        if (!chunk(&s, 0x04040000u, &record) || !object(record, cvr, &obj))
            return 0;
        if (cvr->objects)
            cvr->objects[i] = obj;
    }
    return s.len == 0u;
}

static int parse_snapshot(const uint8_t *snap, size_t len, smac_cvr *cvr)
{
    if (memcmp(snap, "CVR\0", 4u) != 0 || le32(snap + 4u) != len)
        return 0;
    cvr_span top = {snap + 8u, len - 8u};
    cvr_span version, pal, model;
    if (!chunk(&top, 0x01000000u, &version) || version.len != 4u)
        return 0;
    uint32_t raw = le32(version.p);
    if ((raw != 0x41200000u && raw != 0x4121999au) ||
        !le_f32(version.p, &cvr->version))
        return 0;
    return name_chunk(&top, 0x02000000u, cvr->source_name, 0) &&
           chunk(&top, 0x03000000u, &pal) && palette(pal, &cvr->palette) &&
           chunk(&top, 0x04000000u, &model) && top.len == 0u && scene(model, cvr);
}

int smac_cvr_parse(const uint8_t *data, size_t len, smac_cvr *out)
{
    if (!data || !out || len < 8u || len > SMAC_CVR_MAX_FILE_BYTES)
        return SMAC_CVR_ERR_INVALID;
    uint8_t *snap = malloc(len);
    if (!snap)
        return SMAC_CVR_ERR_NOMEM;
    memcpy(snap, data, len);

    smac_cvr tmp = {0};
    int result = SMAC_CVR_ERR_INVALID;
    if (parse_snapshot(snap, len, &tmp)) {
        tmp.objects = calloc(tmp.object_count, sizeof *tmp.objects);
        tmp.frames = calloc(tmp.frame_count_total, sizeof *tmp.frames);
        if (tmp.lod_count)
            tmp.lods = calloc(tmp.lod_count, sizeof *tmp.lods);
        if (tmp.voxel_count)
            tmp.voxels = calloc(tmp.voxel_count, sizeof *tmp.voxels);
        if (tmp.palette.has_highcolor_shade)
            tmp.palette.highcolor_shade = calloc(SHADE_ENTRIES,
                                                  sizeof *tmp.palette.highcolor_shade);
        if (!tmp.objects || !tmp.frames || (tmp.lod_count && !tmp.lods) ||
            (tmp.voxel_count && !tmp.voxels) ||
            (tmp.palette.has_highcolor_shade && !tmp.palette.highcolor_shade)) {
            result = SMAC_CVR_ERR_NOMEM;
        } else {
            tmp.lod_count = 0;
            tmp.voxel_count = 0;
            tmp.frame_count_total = 0;
            if (parse_snapshot(snap, len, &tmp))
                result = SMAC_CVR_OK;
        }
    }

    free(snap);
    if (result == SMAC_CVR_OK) {
        smac_cvr_free(out);
        *out = tmp;
    } else {
        smac_cvr_free(&tmp);
    }
    return result;
}

void smac_cvr_free(smac_cvr *cvr)
{
    if (!cvr)
        return;
    free(cvr->objects);
    free(cvr->lods);
    free(cvr->voxels);
    free(cvr->frames);
    free(cvr->palette.highcolor_shade);
    *cvr = (smac_cvr){0};
}

const smac_cvr_object *smac_cvr_find_object(const smac_cvr *cvr, const char *name)
{
    if (!cvr || !name || !cvr->objects || cvr->object_count > SMAC_CVR_MAX_OBJECTS)
        return NULL;
    for (size_t i = 0; i < cvr->object_count; ++i) {
        if (memchr(cvr->objects[i].name, '\0', SMAC_CVR_MAX_NAME) &&
            strncmp(cvr->objects[i].name, name, SMAC_CVR_MAX_NAME) == 0)
            return &cvr->objects[i];
    }
    return NULL;
}

const smac_cvr_frame *smac_cvr_object_frame(const smac_cvr *cvr,
                                          const smac_cvr_object *obj,
                                          uint32_t frame_index)
{
    if (!cvr || !obj || !cvr->objects || !cvr->frames ||
        cvr->object_count > SMAC_CVR_MAX_OBJECTS ||
        cvr->frame_count == 0u || cvr->frame_count > SMAC_CVR_MAX_FRAMES ||
        frame_index >= cvr->frame_count ||
        cvr->frame_count_total != cvr->object_count * cvr->frame_count)
        return NULL;

    for (size_t i = 0; i < cvr->object_count; ++i) {
        if (&cvr->objects[i] == obj) {
            size_t offset = i * cvr->frame_count;
            if (obj->frame_offset != offset)
                return NULL;
            return &cvr->frames[offset + frame_index];
        }
    }
    return NULL;
}
