/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "render/voxel.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>

typedef struct {
    float x, y, depth;
} projected_voxel;

typedef struct {
    float px[4], py[4], pd[4];
} obj_xform;

static void init_obj_xform(obj_xform *xf, const smac_cvr_frame *frame,
                           float scale, float cy, float sy)
{
    const float *m = frame->matrix;
    const float *t = frame->translation;
    float s0 = m[0] * scale, s1 = m[1] * scale, s2 = m[2] * scale;
    float s3 = m[3] * scale, s4 = m[4] * scale, s5 = m[5] * scale;
    float s6 = m[6] * scale, s7 = m[7] * scale, s8 = m[8] * scale;
    float rx0 = s0 * cy - s3 * sy, rx1 = s1 * cy - s4 * sy, rx2 = s2 * cy - s5 * sy;
    float rxt = t[0] * cy - t[1] * sy;
    float ry0 = s0 * sy + s3 * cy, ry1 = s1 * sy + s4 * cy, ry2 = s2 * sy + s5 * cy;
    float ryt = t[0] * sy + t[1] * cy;

    xf->px[0] = rx0; xf->px[1] = rx1; xf->px[2] = rx2; xf->px[3] = rxt;
    xf->py[0] = -s6 * 0.8660254f + ry0 * 0.5f;
    xf->py[1] = -s7 * 0.8660254f + ry1 * 0.5f;
    xf->py[2] = -s8 * 0.8660254f + ry2 * 0.5f;
    xf->py[3] = -t[2] * 0.8660254f + ryt * 0.5f;
    xf->pd[0] = ry0 * 0.8660254f + s6 * 0.5f;
    xf->pd[1] = ry1 * 0.8660254f + s7 * 0.5f;
    xf->pd[2] = ry2 * 0.8660254f + s8 * 0.5f;
    xf->pd[3] = ryt * 0.8660254f + t[2] * 0.5f;
}

static projected_voxel project_xf(const smac_cvr_voxel *v, const obj_xform *xf)
{
    float x = (float)v->x, y = (float)v->y, z = (float)v->z;
    return (projected_voxel){
        xf->px[0] * x + xf->px[1] * y + xf->px[2] * z + xf->px[3],
        xf->py[0] * x + xf->py[1] * y + xf->py[2] * z + xf->py[3],
        xf->pd[0] * x + xf->pd[1] * y + xf->pd[2] * z + xf->pd[3]
    };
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

static int trig_ready;
static float az_cos[64], az_sin[64], el_cos[32], el_sin[32];

static void ensure_trig_lut(void)
{
    if (trig_ready)
        return;
    for (unsigned i = 0; i < 64u; ++i) {
        float az = (float)i * (6.2831853f / 64.0f);
        az_cos[i] = cosf(az);
        az_sin[i] = sinf(az);
    }
    for (unsigned i = 0; i < 32u; ++i) {
        float el = ((float)i / 31.0f - 0.5f) * 3.14159265f;
        el_cos[i] = cosf(el);
        el_sin[i] = sinf(el);
    }
    trig_ready = 1;
}

static uint32_t voxel_color(const smac_cvr_palette *palette, const smac_cvr_voxel *v,
                            float cy, float sy, uint32_t faction_rgb)
{
    unsigned ni = v->normal_index & 2047u;
    unsigned ai = ni & 63u;
    unsigned ei = (ni >> 6u) & 31u;
    float horizontal = el_cos[ei];
    float nx = az_cos[ai] * horizontal, ny = az_sin[ai] * horizontal;
    float dot = -0.42f * (nx * cy - ny * sy) + 0.48f * (nx * sy + ny * cy)
                + 0.77f * el_sin[ei];
    if (dot < -1.0f) dot = -1.0f;
    if (dot > 1.0f) dot = 1.0f;
    unsigned row = (unsigned)((dot + 1.0f) * 7.5f);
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

    ensure_trig_lut();
    float rad = yaw_deg * (3.14159265358979323846f / 180.0f);
    float cy = cosf(rad), sy = sinf(rad);
    float min_x = FLT_MAX, min_y = FLT_MAX, max_x = -FLT_MAX, max_y = -FLT_MAX;
    size_t valid_count = 0;
    float center_x = 0.0f, center_y = 0.0f, fit = 0.0f;
    uint32_t *rgba = NULL;
    float zbuf_stack[4096];
    float *zbuf = NULL;
    float *zbuf_heap = NULL;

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
            obj_xform xf;
            init_obj_xform(&xf, frame, scale, cy, sy);
            float sx_half = (hx * fit > 0.0f) ? hx * fit : 0.0f;
            float sy_half = (hy * fit > 0.0f) ? hy * fit : 0.0f;

            for (size_t i = 0; i < lod->voxel_count; ++i) {
                const smac_cvr_voxel *v = &cvr->voxels[lod->voxel_offset + i];
                projected_voxel point = project_xf(v, &xf);
                if (!isfinite(point.x) || !isfinite(point.y) || !isfinite(point.depth))
                    continue;
                if (pass == 0) {
                    float px0 = point.x - hx, px1 = point.x + hx;
                    float py0 = point.y - hy, py1 = point.y + hy;
                    if (px0 < min_x) min_x = px0;
                    if (px1 > max_x) max_x = px1;
                    if (py0 < min_y) min_y = py0;
                    if (py1 > max_y) max_y = py1;
                    ++valid_count;
                    continue;
                }
                float x = (point.x - center_x) * fit + sprite_w * 0.5f;
                float y = (point.y - center_y) * fit + sprite_h * 0.5f;
                float lf = x - sx_half, rf = x + sx_half;
                float tf = y - sy_half, bf = y + sy_half;
                if (!(lf < (float)sprite_w && rf >= 0.0f && tf < (float)sprite_h && bf >= 0.0f))
                    continue;
                int x0 = lf <= 0.0f ? 0 : (int)lf;
                int x1 = rf >= (float)(sprite_w - 1) ? (int)(sprite_w - 1) : (int)rf;
                int y0 = tf <= 0.0f ? 0 : (int)tf;
                int y1 = bf >= (float)(sprite_h - 1) ? (int)(sprite_h - 1) : (int)bf;
                uint32_t color = 0;
                for (int py = y0; py <= y1; ++py) {
                    size_t row_off = (size_t)py * sprite_w;
                    for (int px = x0; px <= x1; ++px) {
                        size_t p = row_off + (size_t)px;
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
            float fx = (sprite_w - 4) / span_x, fy = (sprite_h - 4) / span_y;
            fit = fx < fy ? fx : fy;
            center_x = min_x * 0.5f + max_x * 0.5f;
            center_y = min_y * 0.5f + max_y * 0.5f;
            size_t pixels = (size_t)sprite_w * sprite_h;
            rgba = calloc(pixels, sizeof(*rgba));
            if (pixels <= sizeof zbuf_stack / sizeof zbuf_stack[0]) {
                zbuf = zbuf_stack;
            } else {
                zbuf_heap = malloc(pixels * sizeof(*zbuf_heap));
                zbuf = zbuf_heap;
            }
            if (!rgba || !zbuf) {
                free(rgba);
                free(zbuf_heap);
                return -1;
            }
            for (size_t i = 0; i < pixels; ++i)
                zbuf[i] = -FLT_MAX;
        }
    }
    free(zbuf_heap);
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
