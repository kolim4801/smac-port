/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "render/voxel.h"

#include <ctype.h>
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_PARTS = 8, CACHE_PIXEL_BUDGET = 1024 * 1024, MAX_SSAA_DIM = 256 };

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

static int name_contains_hint(const char name[SMAC_CVR_MAX_NAME], const char *hint)
{
    if (!hint || !*hint)
        return 0;
    for (size_t start = 0; start < SMAC_CVR_MAX_NAME && name[start]; ++start) {
        size_t i = start;
        const char *h = hint;
        while (*h && i < SMAC_CVR_MAX_NAME && name[i] &&
               tolower((unsigned char)name[i]) == tolower((unsigned char)*h)) {
            ++h;
            ++i;
        }
        if (!*h)
            return 1;
    }
    return 0;
}

static int frame_is_finite(const smac_cvr_frame *frame)
{
    if (!frame)
        return 0;
    for (size_t i = 0; i < 3; ++i)
        if (!isfinite(frame->translation[i]))
            return 0;
    for (size_t i = 0; i < 9; ++i)
        if (!isfinite(frame->matrix[i]))
            return 0;
    return 1;
}

static const smac_cvr_frame *find_hardpoint(const smac_cvr *chassis, uint32_t frame_index,
                                            const char *hint)
{
    const smac_cvr_frame *first = NULL;
    for (size_t i = 0; i < chassis->object_count; ++i) {
        const smac_cvr_object *obj = &chassis->objects[i];
        if (obj->lod_count)
            continue;
        const smac_cvr_frame *frame = smac_cvr_object_frame(chassis, obj, frame_index);
        if (!frame_is_finite(frame))
            continue;
        if (name_contains_hint(obj->name, hint))
            return frame;
        if (!first)
            first = frame;
    }
    return first;
}

static float row_dot(const float *row, const float v[3])
{
    return row[0] * v[0] + row[1] * v[1] + row[2] * v[2];
}

static smac_cvr_frame mount_frame(const smac_cvr_frame *local, const smac_cvr_frame *dummy,
                                  const float offset[3], float part_scale)
{
    smac_cvr_frame result = *local;
    float scaled_translation[3];
    for (size_t i = 0; i < 3; ++i)
        scaled_translation[i] = local->translation[i] * part_scale;
    for (size_t i = 0; i < 3; ++i) {
        if (dummy) {
            const float *row = &dummy->matrix[3 * i];
            result.translation[i] = dummy->translation[i] + row_dot(row, scaled_translation);
            for (size_t j = 0; j < 3; ++j) {
                result.matrix[3 * i + j] = row[0] * local->matrix[j] +
                                           row[1] * local->matrix[3 + j] +
                                           row[2] * local->matrix[6 + j];
            }
        } else {
            result.translation[i] = scaled_translation[i] + (isfinite(offset[i]) ? offset[i] : 0.0f);
        }
    }
    return result;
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
                            const smac_cvr_frame *local, const smac_cvr_frame *dummy,
                            float cy, float sy, uint32_t faction_rgb, uint8_t quality)
{
    unsigned ni = v->normal_index & 2047u;
    unsigned ai = ni & 63u;
    unsigned ei = (ni >> 6u) & 31u;
    float horizontal = el_cos[ei];
    float n[3] = {az_cos[ai] * horizontal, az_sin[ai] * horizontal, el_sin[ei]};
    if (local) {
        float rotated[3];
        for (size_t i = 0; i < 3; ++i)
            rotated[i] = row_dot(&local->matrix[3 * i], n);
        if (dummy) {
            for (size_t i = 0; i < 3; ++i)
                n[i] = row_dot(&dummy->matrix[3 * i], rotated);
        } else {
            for (size_t i = 0; i < 3; ++i)
                n[i] = rotated[i];
        }
        float length = sqrtf(row_dot(n, n));
        if (length > 0.0f && isfinite(length)) {
            for (size_t i = 0; i < 3; ++i)
                n[i] /= length;
        } else {
            n[0] = az_cos[ai] * horizontal;
            n[1] = az_sin[ai] * horizontal;
            n[2] = el_sin[ei];
        }
    }
    float nx = n[0] * cy - n[1] * sy, ny = n[0] * sy + n[1] * cy, nz = n[2];
    float dot = -0.42f * nx + 0.48f * ny + 0.77f * nz;
    int trim = faction_rgb && ((v->color_index >= 144u && v->color_index <= 175u) ||
                              v->color_index == 245u);
    float sun = fmaxf(0.0f, dot);
    float sky = (nz + 1.0f) * 0.5f;
    float shade = (fminf(1.0f, fmaxf(-1.0f, dot)) + 1.0f) * 7.5f;
    float spec = 0.0f;
    if (quality) {
        /* The view vector has unit length to float precision. */
        const float view_y = -0.8660254f, view_z = 0.5f;
        const float light_length = sqrtf(0.42f * 0.42f + 0.48f * 0.48f + 0.77f * 0.77f);
        const float half[3] = {-0.42f / light_length, 0.48f / light_length + view_y,
                               0.77f / light_length + view_z};
        float nh = (nx * half[0] + ny * half[1] + nz * half[2]) / sqrtf(row_dot(half, half));
        spec = powf(fmaxf(nh, 0.0f), 16.0f) * 0.22f;
        sun = fmaxf(0.0f, dot / light_length);
        if (!trim) {
            float ground = fmaxf(0.0f, -nz) * 0.08f;
            float rim = fmaxf(0.0f, 1.0f - fabsf(ny * view_y + nz * view_z));
            shade = 15.0f * fminf(1.0f, 0.25f + 0.40f * sun + 0.20f * sky + ground +
                                  0.13f * rim * (0.25f + 0.75f * sky));
        }
    } else if (!trim) {
        float rim = fmaxf(0.0f, 1.0f - fabsf(0.8660254f * ny + 0.5f * nz));
        shade = 15.0f * (0.32f + 0.39f * sun + 0.19f * sky +
                         0.10f * rim * (0.25f + 0.75f * sky));
    }
    unsigned row = (unsigned)shade;
    unsigned idx = palette->shade_index[row * 256u + v->color_index];
    uint32_t r = palette->rgb[idx * 3u];
    uint32_t g = palette->rgb[idx * 3u + 1u];
    uint32_t b = palette->rgb[idx * 3u + 2u];
    if (trim) {
        uint32_t lum = (r * 77u + g * 150u + b * 29u) >> 8u;
        uint32_t scale = lum * 255u / 176u;
        if (scale > 255u)
            scale = 255u;
        if (quality)
            scale = 48u + scale * 207u / 255u;
        r = (((faction_rgb >> 16u) & 255u) * scale) >> 8u;
        g = (((faction_rgb >> 8u) & 255u) * scale) >> 8u;
        b = ((faction_rgb & 255u) * scale) >> 8u;
        if (quality) {
            float gleam = spec * 0.20f;
            r += (uint32_t)((255u - r) * gleam + 0.5f);
            g += (uint32_t)((255u - g) * gleam * 0.94f + 0.5f);
            b += (uint32_t)((255u - b) * gleam * 0.84f + 0.5f);
        }
    } else if (quality) {
        float warmth = 0.09f * sun - 0.08f * sky;
        r = (uint32_t)fminf(255.0f, r * (1.0f + warmth) + spec * 255.0f + 0.5f);
        g = (uint32_t)fminf(255.0f, g + spec * 240.0f + 0.5f);
        b = (uint32_t)fminf(255.0f, b * (1.0f - warmth) + spec * 214.0f + 0.5f);
    } else {
        float warmth = 0.05f * sun - 0.04f * sky;
        r = (uint32_t)fminf(255.0f, (float)r * (1.0f + warmth) + 0.5f);
        b = (uint32_t)fminf(255.0f, (float)b * (1.0f - warmth) + 0.5f);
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

static int has_model_frame(const smac_cvr *cvr, uint32_t frame_index)
{
    return cvr && cvr->objects && cvr->lods && cvr->voxels && cvr->frames &&
           cvr->object_count && frame_index < cvr->frame_count;
}

static int valid_parts(const smac_voxel_part *parts, size_t part_count)
{
    return parts && part_count >= 1 && part_count <= MAX_PARTS && parts[0].cvr;
}

static void apply_crevice_ao(uint32_t *rgba, const float *zbuf, int w, int h, float threshold)
{
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            size_t p = (size_t)y * w + x;
            if (!rgba[p])
                continue;
            unsigned occ = 0;
            for (int distance = 1; distance <= 2; ++distance) {
                for (int dy = -distance; dy <= distance; dy += distance) {
                    int sy = y + dy;
                    if (sy < 0 || sy >= h)
                        continue;
                    for (int dx = -distance; dx <= distance; dx += distance) {
                        int sx = x + dx;
                        if ((!dx && !dy) || sx < 0 || sx >= w)
                            continue;
                        float neighbor = zbuf[(size_t)sy * w + sx];
                        /* Larger depth wins the rasterizer's depth test. */
                        if (neighbor != -FLT_MAX && neighbor - zbuf[p] > threshold)
                            ++occ;
                    }
                }
            }
            if (!occ)
                continue;
            float shade = 1.0f - fminf(0.32f, occ * 0.045f);
            uint32_t color = rgba[p];
            uint32_t r = (uint32_t)((color >> 24u) * shade + 0.5f);
            uint32_t g = (uint32_t)(((color >> 16u) & 255u) * shade + 0.5f);
            uint32_t b = (uint32_t)(((color >> 8u) & 255u) * shade + 0.5f);
            rgba[p] = (r << 24u) | (g << 16u) | (b << 8u) | (color & 255u);
        }
    }
}

static void downsample_2x(uint32_t *rgba, const uint32_t *ss_rgba, size_t w, size_t h)
{
    size_t rw = w * 2u;
    for (size_t y = 0; y < h; ++y) {
        for (size_t x = 0; x < w; ++x) {
            const uint32_t *sample = ss_rgba + 2u * y * rw + 2u * x;
            uint32_t r = 0, g = 0, b = 0, alpha = 0;
            for (size_t dy = 0; dy < 2; ++dy) {
                for (size_t dx = 0; dx < 2; ++dx) {
                    uint32_t color = sample[dy * rw + dx];
                    uint32_t a = color & 255u;
                    alpha += a;
                    r += (color >> 24u) * a;
                    g += ((color >> 16u) & 255u) * a;
                    b += ((color >> 8u) & 255u) * a;
                }
            }
            if (alpha) {
                /* Return straight RGB after filtering the premultiplied samples. */
                r = (r + alpha / 2u) / alpha;
                g = (g + alpha / 2u) / alpha;
                b = (b + alpha / 2u) / alpha;
                rgba[y * w + x] = (r << 24u) | (g << 16u) | (b << 8u) | ((alpha + 2u) / 4u);
            }
        }
    }
}

/* Scratch capacities are measured in bytes. */
static void *grow_scratch(void *buf, size_t *cap, size_t bytes)
{
    if (*cap >= bytes)
        return buf;
    void *grown = realloc(buf, bytes);
    if (grown)
        *cap = bytes;
    return grown;
}

static int rasterize_parts(const smac_voxel_part *parts, size_t part_count,
                           uint32_t frame_index, float yaw_deg, uint32_t faction_rgb,
                           uint16_t sprite_w, uint16_t sprite_h, uint8_t quality,
                           smac_voxel_sprite *out, smac_voxel_cache *scratch)
{
    if (!out || !has_model_frame(parts[0].cvr, frame_index) ||
        sprite_w < SMAC_VOXEL_MIN_SPRITE_DIM || sprite_w > SMAC_VOXEL_MAX_SPRITE_DIM ||
        sprite_h < SMAC_VOXEL_MIN_SPRITE_DIM || sprite_h > SMAC_VOXEL_MAX_SPRITE_DIM ||
        !isfinite(yaw_deg))
        return -1;

    typedef struct {
        float x, y, depth;
        uint32_t voxel_idx;
        uint8_t part_index;
    } proj_rec;
    typedef struct {
        const smac_cvr_lod *lod;
        const smac_cvr_frame *frame;
        size_t start, count;
        float hx, hy;
        uint8_t part_index;
    } obj_slice;
    const smac_cvr_frame *mounts[MAX_PARTS] = {0};
    obj_slice slices_stack[SMAC_CVR_MAX_OBJECTS];
    obj_slice *slices_heap = NULL;
    obj_slice *slices = slices_stack;
    proj_rec proj_stack[2048];
    proj_rec *proj_heap = NULL;
    proj_rec *proj_buf = proj_stack;
    float zbuf_stack[4096];
    float *zbuf_heap = NULL;
    float *zbuf = zbuf_stack;
    uint32_t *rgba = NULL;
    uint32_t *ss_rgba = NULL;

    /* Check the cap before doubling either dimension. */
    int samples = quality && sprite_w <= MAX_SSAA_DIM / 2 && sprite_h <= MAX_SSAA_DIM / 2 ? 2 : 1;
    int rw = sprite_w * samples, rh = sprite_h * samples;

    size_t object_count = 0;
    for (size_t k = 0; k < part_count; ++k) {
        const smac_cvr *cvr = parts[k].cvr;
        if (!has_model_frame(cvr, k ? 0u : frame_index))
            continue;
        if (cvr->object_count > SIZE_MAX - object_count)
            return -1;
        object_count += cvr->object_count;
    }
    if (object_count > SMAC_CVR_MAX_OBJECTS) {
        if (object_count > SIZE_MAX / sizeof(*slices_heap))
            return -1;
        size_t bytes = object_count * sizeof(*slices_heap);
        if (scratch) {
            slices = grow_scratch(scratch->scratch_slices, &scratch->scratch_slices_cap, bytes);
            if (!slices)
                return -1;
            scratch->scratch_slices = slices;
        } else {
            slices_heap = malloc(bytes);
            if (!slices_heap)
                return -1;
            slices = slices_heap;
        }
    }

    size_t total_voxels = 0, slice_count = 0;
    for (size_t k = 0; k < part_count; ++k) {
        const smac_cvr *cvr = parts[k].cvr;
        uint32_t part_frame = frame_index;
        if (k)
            part_frame = (cvr && cvr->frame_count > 0u) ? frame_index % cvr->frame_count : 0u;
        if (!has_model_frame(cvr, part_frame))
            continue;
        if (k)
            mounts[k] = find_hardpoint(parts[0].cvr, frame_index, parts[k].hardpoint_hint);
        for (size_t o = 0; o < cvr->object_count; ++o) {
            const smac_cvr_object *obj = &cvr->objects[o];
            if (!obj->lod_count || obj->lod_offset >= cvr->lod_count)
                continue;
            const smac_cvr_lod *lod = &cvr->lods[obj->lod_offset];
            if (!lod->voxel_count || lod->voxel_offset > cvr->voxel_count ||
                lod->voxel_count > cvr->voxel_count - lod->voxel_offset)
                continue;
            const smac_cvr_frame *frame = smac_cvr_object_frame(cvr, obj, part_frame);
            if (!frame)
                continue;
            if (lod->voxel_count - 1u > UINT32_MAX - lod->voxel_offset ||
                lod->voxel_count > SIZE_MAX - total_voxels)
                goto fail;
            slices[slice_count++] = (obj_slice){.lod = lod, .frame = frame, .part_index = (uint8_t)k};
            total_voxels += lod->voxel_count;
        }
    }
    if (!total_voxels || total_voxels > SIZE_MAX / sizeof(proj_rec))
        goto fail;
    if (total_voxels > sizeof proj_stack / sizeof proj_stack[0]) {
        size_t bytes = total_voxels * sizeof(*proj_heap);
        if (scratch) {
            proj_buf = grow_scratch(scratch->scratch_proj, &scratch->scratch_proj_cap, bytes);
            if (!proj_buf)
                goto fail;
            scratch->scratch_proj = proj_buf;
        } else {
            proj_heap = malloc(bytes);
            if (!proj_heap)
                goto fail;
            proj_buf = proj_heap;
        }
    }

    ensure_trig_lut();
    float rad = yaw_deg * (3.14159265358979323846f / 180.0f);
    float cy = cosf(rad), sy = sinf(rad);
    float min_x = FLT_MAX, min_y = FLT_MAX, max_x = -FLT_MAX, max_y = -FLT_MAX;
    float min_z = FLT_MAX, max_z = -FLT_MAX;
    size_t proj_used = 0;
    for (size_t o = 0; o < slice_count; ++o) {
        obj_slice *s = &slices[o];
        const smac_voxel_part *part = &parts[s->part_index];
        const smac_cvr_lod *lod = s->lod;
        const smac_cvr_frame *frame = s->frame;
        float scale = lod->voxel_scale;
        if (!(scale > 0.0f) || !isfinite(scale))
            scale = 1.0f;
        smac_cvr_frame mounted;
        if (s->part_index) {
            float part_scale = part->scale;
            if (!(part_scale > 0.0f) || !isfinite(part_scale))
                part_scale = 1.0f;
            mounted = mount_frame(frame, mounts[s->part_index], part->offset, part_scale);
            scale *= part_scale;
            if (!isfinite(scale) || !frame_is_finite(&mounted))
                continue;
            frame = &mounted;
        }
        voxel_half_extents(frame, scale, cy, sy, &s->hx, &s->hy);
        obj_xform xf;
        init_obj_xform(&xf, frame, scale, cy, sy);
        s->start = proj_used;
        for (size_t i = 0; i < lod->voxel_count; ++i) {
            uint32_t voxel_idx = (uint32_t)(lod->voxel_offset + i);
            projected_voxel point = project_xf(&part->cvr->voxels[voxel_idx], &xf);
            if (!isfinite(point.x) || !isfinite(point.y) || !isfinite(point.depth))
                continue;
            float px0 = point.x - s->hx, px1 = point.x + s->hx;
            float py0 = point.y - s->hy, py1 = point.y + s->hy;
            if (part_count > 1 && (!isfinite(px0) || !isfinite(px1) ||
                                   !isfinite(py0) || !isfinite(py1)))
                continue;
            if (px0 < min_x) min_x = px0;
            if (px1 > max_x) max_x = px1;
            if (py0 < min_y) min_y = py0;
            if (py1 > max_y) max_y = py1;
            if (samples == 2) {
                if (point.depth < min_z) min_z = point.depth;
                if (point.depth > max_z) max_z = point.depth;
            }
            proj_buf[proj_used++] = (proj_rec){point.x, point.y, point.depth, voxel_idx, s->part_index};
        }
        s->count = proj_used - s->start;
    }
    if (!proj_used)
        goto fail;

    float span_x = max_x - min_x, span_y = max_y - min_y;
    if (part_count > 1 && (!isfinite(span_x) || !isfinite(span_y)))
        goto fail;
    if (span_x < 1e-4f)
        span_x = 1.0f;
    if (span_y < 1e-4f)
        span_y = 1.0f;
    float fx = (sprite_w - 4) / span_x, fy = (sprite_h - 4) / span_y;
    float fit = (fx < fy ? fx : fy) * samples;
    float center_x = min_x * 0.5f + max_x * 0.5f;
    float center_y = min_y * 0.5f + max_y * 0.5f;
    size_t pixels = (size_t)rw * rh;
    rgba = calloc((size_t)sprite_w * sprite_h, sizeof(*rgba));
    if (!rgba)
        goto fail;
    if (samples == 2) {
        if (scratch) {
            size_t bytes = pixels * sizeof(*ss_rgba);
            ss_rgba = grow_scratch(scratch->scratch_ss, &scratch->scratch_ss_cap, bytes);
            if (ss_rgba) {
                scratch->scratch_ss = ss_rgba;
                memset(ss_rgba, 0, bytes);
            }
        } else {
            ss_rgba = calloc(pixels, sizeof(*ss_rgba));
        }
        if (!ss_rgba)
            goto fail;
    }
    uint32_t *render_rgba = ss_rgba ? ss_rgba : rgba;
    if (pixels > sizeof zbuf_stack / sizeof zbuf_stack[0]) {
        size_t bytes = pixels * sizeof(*zbuf_heap);
        if (scratch) {
            zbuf = grow_scratch(scratch->scratch_zbuf, &scratch->scratch_zbuf_cap, bytes);
            if (!zbuf)
                goto fail;
            scratch->scratch_zbuf = zbuf;
        } else {
            zbuf_heap = malloc(bytes);
            if (!zbuf_heap)
                goto fail;
            zbuf = zbuf_heap;
        }
    }
    for (size_t i = 0; i < pixels; ++i)
        zbuf[i] = -FLT_MAX;

    for (size_t o = 0; o < slice_count; ++o) {
        const obj_slice *s = &slices[o];
        if (!s->count)
            continue;
        float sx_half = (s->hx * fit > 0.0f) ? s->hx * fit : 0.0f;
        float sy_half = (s->hy * fit > 0.0f) ? s->hy * fit : 0.0f;
        const smac_cvr_frame *local = s->part_index ? s->frame : NULL;
        const smac_cvr_frame *dummy = mounts[s->part_index];
        for (size_t i = s->start; i < s->start + s->count; ++i) {
            const proj_rec rec = proj_buf[i];
            float x = (rec.x - center_x) * fit + rw * 0.5f;
            float y = (rec.y - center_y) * fit + rh * 0.5f;
            if (samples == 2) {
                /* Evaluate HD coverage at the center of each supersample. */
                x -= 0.5f;
                y -= 0.5f;
            }
            float lf = x - sx_half, rf = x + sx_half;
            float tf = y - sy_half, bf = y + sy_half;
            if (!(lf < (float)rw && rf >= 0.0f && tf < (float)rh && bf >= 0.0f))
                continue;
            int x0 = lf <= 0.0f ? 0 : (int)(samples == 2 ? ceilf(lf) : lf);
            int x1 = rf >= (float)(rw - 1) ? rw - 1 : (int)rf;
            int y0 = tf <= 0.0f ? 0 : (int)(samples == 2 ? ceilf(tf) : tf);
            int y1 = bf >= (float)(rh - 1) ? rh - 1 : (int)bf;
            uint32_t color = 0;
            for (int py = y0; py <= y1; ++py) {
                size_t row_off = (size_t)py * rw;
                for (int px = x0; px <= x1; ++px) {
                    size_t p = row_off + (size_t)px;
                    if (rec.depth > zbuf[p]) {
                        if (!color) {
                            const smac_cvr *cvr = parts[rec.part_index].cvr;
                            color = voxel_color(&cvr->palette, &cvr->voxels[rec.voxel_idx],
                                                local, dummy, cy, sy, faction_rgb, quality);
                        }
                        zbuf[p] = rec.depth;
                        render_rgba[p] = color;
                    }
                }
            }
        }
    }
    if (ss_rgba) {
        float threshold = (float)(((double)max_z - min_z) * 0.025f);
        apply_crevice_ao(ss_rgba, zbuf, rw, rh, threshold);
        downsample_2x(rgba, ss_rgba, sprite_w, sprite_h);
    }
    if (!scratch)
        free(ss_rgba);
    free(zbuf_heap);
    free(proj_heap);
    free(slices_heap);
    smac_voxel_sprite_free(out);
    *out = (smac_voxel_sprite){
        .width = sprite_w, .height = sprite_h,
        .anchor_x = (int16_t)(sprite_w / 2),
        .anchor_y = (int16_t)(sprite_h * 3 / 4),
        .rgba = rgba
    };
    return 0;

fail:
    if (!scratch)
        free(ss_rgba);
    free(rgba);
    free(zbuf_heap);
    free(proj_heap);
    free(slices_heap);
    return -1;
}

int smac_voxel_rasterize(const smac_cvr *cvr, uint32_t frame_index,
                         float yaw_deg, uint32_t faction_rgb,
                         uint16_t sprite_w, uint16_t sprite_h,
                         smac_voxel_sprite *out)
{
    return smac_voxel_rasterize_ex(cvr, frame_index, yaw_deg, faction_rgb,
                                   sprite_w, sprite_h, 0, out);
}

int smac_voxel_rasterize_ex(const smac_cvr *cvr, uint32_t frame_index,
                            float yaw_deg, uint32_t faction_rgb,
                            uint16_t sprite_w, uint16_t sprite_h, uint8_t quality,
                            smac_voxel_sprite *out)
{
    const smac_voxel_part part = {.cvr = cvr};
    return rasterize_parts(&part, 1, frame_index, yaw_deg, faction_rgb,
                           sprite_w, sprite_h, quality, out, NULL);
}

int smac_voxel_rasterize_composite(const smac_voxel_part *parts, size_t part_count,
                                   uint32_t frame_index, float yaw_deg,
                                   uint32_t faction_rgb, uint16_t sprite_w,
                                   uint16_t sprite_h, smac_voxel_sprite *out)
{
    return smac_voxel_rasterize_composite_ex(parts, part_count, frame_index, yaw_deg,
                                             faction_rgb, sprite_w, sprite_h, 0, out);
}

int smac_voxel_rasterize_composite_ex(const smac_voxel_part *parts, size_t part_count,
                                      uint32_t frame_index, float yaw_deg,
                                      uint32_t faction_rgb, uint16_t sprite_w,
                                      uint16_t sprite_h, uint8_t quality,
                                      smac_voxel_sprite *out)
{
    if (!valid_parts(parts, part_count))
        return -1;
    return rasterize_parts(parts, part_count, frame_index, yaw_deg, faction_rgb,
                           sprite_w, sprite_h, quality, out, NULL);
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
    free(c->scratch_slices);
    free(c->scratch_proj);
    free(c->scratch_ss);
    free(c->scratch_zbuf);
    smac_voxel_cache_init(c);
}

static int cache_entry_matches(const smac_voxel_cache_entry *entry, uint64_t model_key,
                               uint32_t frame_index, uint8_t facing_octant,
                               uint32_t faction_rgb, uint16_t sprite_w, uint16_t sprite_h,
                               uint8_t quality)
{
    return entry->used && entry->model_key == model_key && entry->frame_index == frame_index &&
           entry->facing_octant == facing_octant && entry->faction_rgb == faction_rgb &&
           entry->sprite_w == sprite_w && entry->sprite_h == sprite_h && entry->quality == quality;
}

const smac_voxel_sprite *smac_voxel_cache_peek(smac_voxel_cache *c,
                                              uint64_t model_key,
                                              uint32_t frame_index,
                                              uint8_t facing_octant,
                                              uint32_t faction_rgb,
                                              uint16_t sprite_w,
                                              uint16_t sprite_h)
{
    return smac_voxel_cache_peek_ex(c, model_key, frame_index, facing_octant,
                                    faction_rgb, sprite_w, sprite_h, 0);
}

const smac_voxel_sprite *smac_voxel_cache_peek_ex(smac_voxel_cache *c, uint64_t model_key,
                                                 uint32_t frame_index, uint8_t facing_octant,
                                                 uint32_t faction_rgb, uint16_t sprite_w,
                                                 uint16_t sprite_h, uint8_t quality)
{
    if (!c)
        return NULL;
    facing_octant &= 7u;
    faction_rgb &= 0x00FFFFFFu;
    quality = quality ? 1u : 0u;
    for (size_t i = 0; i < SMAC_VOXEL_CACHE_CAPACITY; ++i) {
        smac_voxel_cache_entry *entry = &c->entries[i];
        if (cache_entry_matches(entry, model_key, frame_index, facing_octant,
                                faction_rgb, sprite_w, sprite_h, quality)) {
            entry->last_used = ++c->tick;
            return &entry->sprite;
        }
    }
    return NULL;
}

static size_t sprite_bytes(const smac_voxel_sprite *sprite)
{
    return (size_t)sprite->width * sprite->height * sizeof(*sprite->rgba);
}

static void trim_cache(smac_voxel_cache *c, const smac_voxel_cache_entry *keep)
{
    size_t bytes = 0;
    for (size_t i = 0; i < SMAC_VOXEL_CACHE_CAPACITY; ++i)
        if (c->entries[i].used)
            bytes += sprite_bytes(&c->entries[i].sprite);

    while (bytes > CACHE_PIXEL_BUDGET) {
        smac_voxel_cache_entry *oldest = NULL;
        for (size_t i = 0; i < SMAC_VOXEL_CACHE_CAPACITY; ++i) {
            smac_voxel_cache_entry *entry = &c->entries[i];
            if (entry->used && entry != keep && (!oldest || entry->last_used < oldest->last_used))
                oldest = entry;
        }
        if (!oldest)
            break;
        bytes -= sprite_bytes(&oldest->sprite);
        smac_voxel_sprite_free(&oldest->sprite);
        *oldest = (smac_voxel_cache_entry){0};
        --c->count;
    }
}

static const smac_voxel_sprite *cache_get_parts(smac_voxel_cache *c, uint64_t model_key,
                                                const smac_voxel_part *parts, size_t part_count,
                                                uint32_t frame_index, uint8_t facing_octant,
                                                uint32_t faction_rgb, uint16_t sprite_w,
                                                uint16_t sprite_h, uint8_t quality,
                                                int enforce_budget)
{
    if (!c)
        return NULL;
    facing_octant &= 7u;
    faction_rgb &= 0x00FFFFFFu;
    quality = quality ? 1u : 0u;

    size_t unused = SMAC_VOXEL_CACHE_CAPACITY, oldest = 0;
    for (size_t i = 0; i < SMAC_VOXEL_CACHE_CAPACITY; ++i) {
        smac_voxel_cache_entry *entry = &c->entries[i];
        if (!entry->used) {
            if (unused == SMAC_VOXEL_CACHE_CAPACITY)
                unused = i;
        } else if (cache_entry_matches(entry, model_key, frame_index, facing_octant,
                                       faction_rgb, sprite_w, sprite_h, quality)) {
            entry->last_used = ++c->tick;
            if (enforce_budget)
                trim_cache(c, entry);
            return &entry->sprite;
        } else if (entry->last_used < c->entries[oldest].last_used) {
            oldest = i;
        }
    }

    smac_voxel_sprite tmp = {0};
    if (rasterize_parts(parts, part_count, frame_index, (float)facing_octant * 45.0f,
                        faction_rgb, sprite_w, sprite_h, quality, &tmp, c) != 0)
        return NULL;
    size_t slot = unused == SMAC_VOXEL_CACHE_CAPACITY ? oldest : unused;
    smac_voxel_cache_entry *entry = &c->entries[slot];
    if (!entry->used)
        ++c->count;
    smac_voxel_sprite_free(&entry->sprite);
    *entry = (smac_voxel_cache_entry){
        .model_key = model_key, .frame_index = frame_index, .faction_rgb = faction_rgb,
        .sprite_w = sprite_w, .sprite_h = sprite_h, .facing_octant = facing_octant,
        .used = 1, .quality = quality, .last_used = ++c->tick, .sprite = tmp
    };
    if (enforce_budget)
        trim_cache(c, entry);
    return &entry->sprite;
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
    return smac_voxel_cache_get_ex(c, model_key, cvr, frame_index, facing_octant,
                                   faction_rgb, sprite_w, sprite_h, 0);
}

const smac_voxel_sprite *smac_voxel_cache_get_ex(smac_voxel_cache *c, uint64_t model_key,
                                                const smac_cvr *cvr, uint32_t frame_index,
                                                uint8_t facing_octant, uint32_t faction_rgb,
                                                uint16_t sprite_w, uint16_t sprite_h,
                                                uint8_t quality)
{
    const smac_voxel_part part = {.cvr = cvr};
    return cache_get_parts(c, model_key, &part, 1, frame_index, facing_octant,
                           faction_rgb, sprite_w, sprite_h, quality, quality != 0);
}

const smac_voxel_sprite *smac_voxel_cache_get_composite(smac_voxel_cache *c,
                                                        uint64_t model_key,
                                                        const smac_voxel_part *parts,
                                                        size_t part_count,
                                                        uint32_t frame_index,
                                                        uint8_t facing_octant,
                                                        uint32_t faction_rgb,
                                                        uint16_t sprite_w,
                                                        uint16_t sprite_h)
{
    return smac_voxel_cache_get_composite_ex(c, model_key, parts, part_count, frame_index,
                                             facing_octant, faction_rgb, sprite_w, sprite_h, 0);
}

const smac_voxel_sprite *smac_voxel_cache_get_composite_ex(
    smac_voxel_cache *c, uint64_t model_key, const smac_voxel_part *parts, size_t part_count,
    uint32_t frame_index, uint8_t facing_octant, uint32_t faction_rgb,
    uint16_t sprite_w, uint16_t sprite_h, uint8_t quality)
{
    if (!valid_parts(parts, part_count))
        return NULL;
    return cache_get_parts(c, model_key, parts, part_count, frame_index, facing_octant,
                           faction_rgb, sprite_w, sprite_h, quality, 1);
}
