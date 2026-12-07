/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "render/voxel.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>

typedef struct {
    float x, y, depth;
} projected_voxel;

static projected_voxel project(const smac_cvr_voxel *v, const smac_cvr_frame *frame,
                               float scale, float cy, float sy)
{
    float x = v->x * scale, y = v->y * scale, z = v->z * scale;
    const float *m = frame->matrix;
    const float *t = frame->translation;
    float wx = m[0] * x + m[1] * y + m[2] * z + t[0];
    float wy = m[3] * x + m[4] * y + m[5] * z + t[1];
    float wz = m[6] * x + m[7] * y + m[8] * z + t[2];
    float rx = wx * cy - wy * sy;
    float ry = wx * sy + wy * cy;
    return (projected_voxel){rx, -wz * 0.8660254f + ry * 0.5f,
                             ry * 0.8660254f + wz * 0.5f};
}

static void voxel_half_extents(const smac_cvr_frame *frame, float scale,
                               float cy, float sy, float *hx, float *hy)
{
    const float *m = frame->matrix;
    float x = 0.0f, y = 0.0f;
    for (unsigned k = 0; k < 3; ++k) {
        float wx = m[k] * scale, wy = m[3 + k] * scale, wz = m[6 + k] * scale;
        x += 0.5f * fabsf(wx * cy - wy * sy);
        y += 0.5f * fabsf(-wz * 0.8660254f + (wx * sy + wy * cy) * 0.5f);
    }
    *hx = isfinite(x) ? x : 0.0f;
    *hy = isfinite(y) ? y : 0.0f;
}

static uint32_t voxel_color(const smac_cvr_palette *palette, const smac_cvr_voxel *v,
                            float cy, float sy, uint32_t faction_rgb)
{
    unsigned ni = v->normal_index & 2047u;
    float az = (float)(ni & 63u) * (6.2831853f / 64.0f);
    float el = ((float)((ni >> 6u) & 31u) / 31.0f - 0.5f) * 3.14159265f;
    float horizontal = cosf(el);
    float nx = cosf(az) * horizontal, ny = sinf(az) * horizontal;
    float dot = -0.42f * (nx * cy - ny * sy) + 0.48f * (nx * sy + ny * cy)
                + 0.77f * sinf(el);
    unsigned row = (unsigned)((fmaxf(-1.0f, fminf(1.0f, dot)) + 1.0f) * 7.5f);
    unsigned idx = palette->shade_index[row * 256u + v->color_index];
    uint32_t r = palette->rgb[idx * 3u];
    uint32_t g = palette->rgb[idx * 3u + 1u];
    uint32_t b = palette->rgb[idx * 3u + 2u];
    if (faction_rgb && ((v->color_index >= 144u && v->color_index <= 175u) ||
                        v->color_index == 245u)) {
        uint32_t lum = (r * 77u + g * 150u + b * 29u) >> 8u;
        uint32_t scale = lum * 255u / 176u;
        if (scale > 255u)
            scale = 255u;
        r = (((faction_rgb >> 16u) & 255u) * scale) >> 8u;
        g = (((faction_rgb >> 8u) & 255u) * scale) >> 8u;
        b = ((faction_rgb & 255u) * scale) >> 8u;
    }
    return (r << 24u) | (g << 16u) | (b << 8u) | 0xFFu;
}

void smac_voxel_sprite_free(smac_voxel_sprite *s)
{
    if (s) {
        free(s->rgba);
        *s = (smac_voxel_sprite){0};
    }
}

int smac_voxel_rasterize(const smac_cvr *cvr, uint32_t frame_index,
                         float yaw_deg, uint32_t faction_rgb,
                         uint16_t sprite_w, uint16_t sprite_h,
                         smac_voxel_sprite *out)
{
    if (!cvr || !out || !cvr->objects || !cvr->lods || !cvr->voxels || !cvr->frames ||
        !cvr->object_count || !cvr->frame_count || frame_index >= cvr->frame_count ||
        sprite_w < SMAC_VOXEL_MIN_SPRITE_DIM || sprite_w > SMAC_VOXEL_MAX_SPRITE_DIM ||
        sprite_h < SMAC_VOXEL_MIN_SPRITE_DIM || sprite_h > SMAC_VOXEL_MAX_SPRITE_DIM ||
        !isfinite(yaw_deg))
        return -1;

    float rad = yaw_deg * (3.14159265358979323846f / 180.0f);
    float cy = cosf(rad), sy = sinf(rad);
    float min_x = FLT_MAX, min_y = FLT_MAX, max_x = -FLT_MAX, max_y = -FLT_MAX;
    size_t valid_count = 0;
    float center_x = 0.0f, center_y = 0.0f, fit = 0.0f;
    uint32_t *rgba = NULL;
    float *zbuf = NULL;

    for (unsigned pass = 0; pass < 2; ++pass) {
        for (size_t o = 0; o < cvr->object_count; ++o) {
            const smac_cvr_object *obj = &cvr->objects[o];
            if (!obj->lod_count || obj->lod_offset >= cvr->lod_count)
                continue;
            const smac_cvr_lod *lod = &cvr->lods[obj->lod_offset];
            if (lod->voxel_offset > cvr->voxel_count ||
                lod->voxel_count > cvr->voxel_count - lod->voxel_offset)
                continue;
            const smac_cvr_frame *frame = smac_cvr_object_frame(cvr, obj, frame_index);
            if (!frame)
                continue;
            float scale = lod->voxel_scale;
            if (!(scale > 0.0f) || !isfinite(scale))
                scale = 1.0f;
            float hx, hy;
            voxel_half_extents(frame, scale, cy, sy, &hx, &hy);
            float sx_half = fmaxf(0.0f, hx * fit), sy_half = fmaxf(0.0f, hy * fit);

            for (size_t i = 0; i < lod->voxel_count; ++i) {
                const smac_cvr_voxel *v = &cvr->voxels[lod->voxel_offset + i];
                projected_voxel point = project(v, frame, scale, cy, sy);
                if (!isfinite(point.x) || !isfinite(point.y) || !isfinite(point.depth))
                    continue;
                if (pass == 0) {
                    min_x = fminf(min_x, point.x - hx);
                    max_x = fmaxf(max_x, point.x + hx);
                    min_y = fminf(min_y, point.y - hy);
                    max_y = fmaxf(max_y, point.y + hy);
                    ++valid_count;
                    continue;
                }
                float x = (point.x - center_x) * fit + sprite_w * 0.5f;
                float y = (point.y - center_y) * fit + sprite_h * 0.5f;
                float left = floorf(x - sx_half), right = floorf(x + sx_half);
                float top = floorf(y - sy_half), bottom = floorf(y + sy_half);
                if (!(left < sprite_w && right >= 0.0f && top < sprite_h && bottom >= 0.0f))
                    continue;
                int x0 = (int)fmaxf(left, 0.0f), x1 = (int)fminf(right, sprite_w - 1);
                int y0 = (int)fmaxf(top, 0.0f), y1 = (int)fminf(bottom, sprite_h - 1);
                uint32_t color = 0;
                for (int py = y0; py <= y1; ++py) {
                    for (int px = x0; px <= x1; ++px) {
                        size_t p = (size_t)py * sprite_w + (size_t)px;
                        if (point.depth > zbuf[p]) {
                            if (!color)
                                color = voxel_color(&cvr->palette, v, cy, sy, faction_rgb);
                            zbuf[p] = point.depth;
                            rgba[p] = color;
                        }
                    }
                }
            }
        }
        if (pass == 0) {
            if (!valid_count)
                return -1;
            float span_x = max_x - min_x, span_y = max_y - min_y;
            if (span_x < 1e-4f)
                span_x = 1.0f;
            if (span_y < 1e-4f)
                span_y = 1.0f;
            fit = fminf((sprite_w - 4) / span_x, (sprite_h - 4) / span_y);
            center_x = min_x * 0.5f + max_x * 0.5f;
            center_y = min_y * 0.5f + max_y * 0.5f;
            size_t pixels = (size_t)sprite_w * sprite_h;
            rgba = calloc(pixels, sizeof(*rgba));
            zbuf = malloc(pixels * sizeof(*zbuf));
            if (!rgba || !zbuf) {
                free(rgba);
                free(zbuf);
                return -1;
            }
            for (size_t i = 0; i < pixels; ++i)
                zbuf[i] = -FLT_MAX;
        }
    }
    free(zbuf);
    smac_voxel_sprite_free(out);
    *out = (smac_voxel_sprite){
        .width = sprite_w, .height = sprite_h,
        .anchor_x = (int16_t)(sprite_w / 2),
        .anchor_y = (int16_t)(sprite_h * 3 / 4),
        .rgba = rgba
    };
    return 0;
}

void smac_voxel_cache_init(smac_voxel_cache *c)
{
    if (c)
        *c = (smac_voxel_cache){0};
}

void smac_voxel_cache_free(smac_voxel_cache *c)
{
    if (!c)
        return;
    for (size_t i = 0; i < SMAC_VOXEL_CACHE_CAPACITY; ++i)
        smac_voxel_sprite_free(&c->entries[i].sprite);
    smac_voxel_cache_init(c);
}

const smac_voxel_sprite *smac_voxel_cache_get(smac_voxel_cache *c,
                                             uint64_t model_key,
                                             const smac_cvr *cvr,
                                             uint32_t frame_index,
                                             uint8_t facing_octant,
                                             uint32_t faction_rgb,
                                             uint16_t sprite_w,
                                             uint16_t sprite_h)
{
    if (!c)
        return NULL;
    facing_octant &= 7u;
    faction_rgb &= 0x00FFFFFFu;

    size_t unused = SMAC_VOXEL_CACHE_CAPACITY, oldest = 0;
    for (size_t i = 0; i < SMAC_VOXEL_CACHE_CAPACITY; ++i) {
        smac_voxel_cache_entry *entry = &c->entries[i];
        if (!entry->used) {
            if (unused == SMAC_VOXEL_CACHE_CAPACITY)
                unused = i;
        } else if (entry->model_key == model_key && entry->frame_index == frame_index &&
                   entry->facing_octant == facing_octant && entry->faction_rgb == faction_rgb &&
                   entry->sprite_w == sprite_w && entry->sprite_h == sprite_h) {
            entry->last_used = ++c->tick;
            return &entry->sprite;
        } else if (entry->last_used < c->entries[oldest].last_used) {
            oldest = i;
        }
    }

    smac_voxel_sprite tmp = {0};
    if (smac_voxel_rasterize(cvr, frame_index, (float)facing_octant * 45.0f,
                             faction_rgb, sprite_w, sprite_h, &tmp) != 0)
        return NULL;
    size_t slot = unused == SMAC_VOXEL_CACHE_CAPACITY ? oldest : unused;
    smac_voxel_cache_entry *entry = &c->entries[slot];
    if (!entry->used)
        ++c->count;
    smac_voxel_sprite_free(&entry->sprite);
    *entry = (smac_voxel_cache_entry){
        .model_key = model_key, .frame_index = frame_index, .faction_rgb = faction_rgb,
        .sprite_w = sprite_w, .sprite_h = sprite_h, .facing_octant = facing_octant,
        .used = 1, .last_used = ++c->tick, .sprite = tmp
    };
    return &entry->sprite;
}
