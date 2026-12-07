/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "render/iso.h"
#include <stdio.h>
#include <stdlib.h>
#define SHROUD 0x000000FFu
#define SHROUD_GRID 0x0B1B2EFFu
enum { TERRAIN, OBJECTS, HUD };
typedef struct {
    uint32_t *fb;
    int32_t *zrow, row;
    int pass;
    unsigned vw, vh;
    unsigned map_vh;
    uint32_t anim_tick;
    int32_t tw, th, elev;
    int64_t sx, sy, cy;
} canvas;
static int camera_params(const smac_iso_camera *cam, canvas *c) {
    c->map_vh = (cam->view_h && cam->view_h < c->vh) ? cam->view_h : c->vh;
    c->anim_tick = cam->anim_tick;
    c->tw = cam->tile_w ? cam->tile_w : SMAC_ISO_DEFAULT_TILE_W;
    c->th = cam->tile_h ? cam->tile_h : SMAC_ISO_DEFAULT_TILE_H;
    c->elev = cam->elev_px <= 32 ? cam->elev_px : SMAC_ISO_DEFAULT_ELEV_PX;
    return c->tw < 16 || c->th < 8 || (c->tw & 1) || (c->th & 1) ? -1 : 0;
}
static int64_t min(int64_t a, int64_t b) { return a < b ? a : b; }
static int64_t max(int64_t a, int64_t b) { return a > b ? a : b; }
static void viewport_bounds(const smac_world *w, const smac_iso_camera *cam, const canvas *c,
                            int horiz_pad, int top_pad, int bot_pad, int32_t *ty_min,
                            int32_t *ty_max, int64_t *gx_min, int64_t *gx_max) {
    int max_elev = 4 * c->elev, hh = c->th / 2;
    int64_t origin_y = (int64_t)(c->map_vh / 2) - cam->pan_px_y;
    int64_t low = -origin_y - hh - bot_pad;
    int64_t high = (int64_t)c->vh - 1 - origin_y + hh + max_elev + top_pad;
    *ty_min = (int32_t)max(0, min(cam->center_y + low / hh + (low % hh > 0), w->axis_y));
    *ty_max = (int32_t)max(-1, min(cam->center_y + high / hh - (high % hh < 0), (int64_t)w->axis_y - 1));
    int64_t gx_center = (int64_t)cam->center_x + (2 * (int64_t)cam->pan_px_x) / c->tw;
    int64_t gx_half = ((int64_t)c->vw + 2 * (int64_t)horiz_pad) / c->tw + 4;
    *gx_min = gx_center - gx_half; *gx_max = gx_center + gx_half;
}
static int32_t wrapped_x(const smac_world *w, int64_t gx) {
    return smac_world_wrap_x(w, (int32_t)(gx % (int64_t)w->axis_x));
}
typedef struct { int x, y, flat_y; } point;
static int corner_elev(const smac_world *w, uint8_t viewer_faction,
                       int32_t tx, int32_t ty, int e, const int offsets[4][2]) {
    int sum = 0, n = 0;
    for (int i = 0; i < 4; ++i) {
        int64_t y = (int64_t)ty + offsets[i][1];
        if (y < 0 || y > INT32_MAX) continue;
        int32_t x = wrapped_x(w, (int64_t)tx + offsets[i][0]);
        const smac_sim_tile *t = smac_world_tile_at_const(w, x, (int32_t)y);
        if (!t) continue;
        if (viewer_faction > 0 && !smac_world_tile_visible(w, x, (int32_t)y, viewer_faction)) return 0;
        ++n;
        sum += (int)max(0, (int)t->altitude_level - SMAC_MAP_SEA_LEVEL_MAX);
    }
    return n ? sum * e / n : 0;
}
static void tile_corner_elevations(const smac_world *w, uint8_t viewer_faction,
                                   int32_t tx, int32_t ty, int e, int h[4]) {
    static const int offsets[4][4][2] = {
        {{0,0}, {-1,-1}, {1,-1}, {0,-2}}, {{0,0}, {1,-1}, {1,1}, {2,0}},
        {{0,0}, {-1,1}, {1,1}, {0,2}}, {{0,0}, {-1,-1}, {-1,1}, {-2,0}}
    };
    for (int corner = 0; corner < 4; ++corner)
        h[corner] = corner_elev(w, viewer_faction, tx, ty, e, offsets[corner]);
}
int smac_iso_tile_to_screen(const smac_world *w, const smac_iso_camera *cam,
                            uint8_t viewer_faction, int32_t tx, int32_t ty,
                            unsigned vw, unsigned vh, int32_t *out_sx, int32_t *out_sy) {
    canvas c = {.vw = vw, .vh = vh};
    if (!w || !w->tiles || !cam || !out_sx || !out_sy || !vw || !vh ||
        w->axis_x < 2 || w->axis_x % 2 || camera_params(cam, &c) ||
        !smac_world_tile_at_const(w, tx, ty)) return -1;
    int64_t dx = (int64_t)tx - cam->center_x;
    int64_t wrap_px = (int64_t)(w->axis_x / 2u) * c.tw;
    int64_t dx_px = (dx * (c.tw / 2) - (int64_t)cam->pan_px_x) % wrap_px;
    if (dx_px < -(wrap_px / 2)) dx_px += wrap_px;
    if (dx_px >= wrap_px - wrap_px / 2) dx_px -= wrap_px;
    int h[4]; tile_corner_elevations(w, viewer_faction, tx, ty, c.elev, h);
    int64_t sx = (int64_t)(vw / 2) + dx_px;
    unsigned map_vh = (cam->view_h && cam->view_h < vh) ? cam->view_h : vh;
    int64_t sy = (int64_t)(map_vh / 2) + ((int64_t)ty - (int64_t)cam->center_y) * (c.th / 2)
        - (int64_t)cam->pan_px_y - (h[1] + h[3]) / 2;
    if (sx < INT32_MIN || sx > INT32_MAX || sy < INT32_MIN || sy > INT32_MAX) return -1;
    *out_sx = (int32_t)sx; *out_sy = (int32_t)sy;
    return 0;
}
static int tile_mesh(const smac_world *w, const smac_iso_camera *cam, canvas *c,
                     int32_t x, int32_t y, uint8_t viewer_faction, int64_t gx,
                     point p[4], int horiz_pad) {
    int hw = c->tw / 2, hh = c->th / 2;
    c->sx = (int64_t)(c->vw / 2) + (gx - (int64_t)cam->center_x) * hw - cam->pan_px_x;
    c->sy = (int64_t)(c->map_vh / 2) + ((int64_t)y - cam->center_y) * hh - cam->pan_px_y;
    if (c->sx + hw + horiz_pad < 0 || c->sx - hw - horiz_pad >= c->vw) return -1;
    int h[4]; tile_corner_elevations(w, viewer_faction, x, y, c->elev, h);
    c->cy = c->sy - (h[1] + h[3]) / 2;
    p[0] = (point){0, -hh - h[0], -hh}; p[1] = (point){hw, -h[1], 0};
    p[2] = (point){0, hh - h[2], hh}; p[3] = (point){-hw, -h[3], 0};
    return 0;
}
static int64_t cross(point a, point b, int64_t x, int64_t y) {
    return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x);
}
static int contains(point a, point b, point d, int64_t x, int64_t y) {
    int64_t area = cross(a, b, d.x, d.y);
    int64_t u = cross(b, d, x, y), v = cross(d, a, x, y), w = cross(a, b, x, y);
    return area > 0 ? u >= 0 && v >= 0 && w >= 0 : area < 0 && u <= 0 && v <= 0 && w <= 0;
}
static int point_in_mesh(const point m[4], int64_t x, int64_t y) {
    return contains(m[0], m[1], m[3], x, y) || contains(m[2], m[3], m[1], x, y);
}
int smac_iso_pick_tile(const smac_world *w, const smac_iso_camera *cam,
                        uint8_t viewer_faction, unsigned vw, unsigned vh, int32_t px, int32_t py,
                        int32_t *out_tx, int32_t *out_ty) {
    canvas c = {.vw = vw, .vh = vh};
    if (!w || !w->tiles || !cam || !out_tx || !out_ty || !vw || !vh ||
        px < 0 || (uint32_t)px >= vw || py < 0 || (uint32_t)py >= vh ||
        w->axis_x < 2 || w->axis_x % 2 || w->axis_x > INT32_MAX || !w->axis_y || w->axis_y > INT32_MAX ||
        camera_params(cam, &c)) return -1;
    unsigned map_vh = (cam->view_h && cam->view_h < vh) ? cam->view_h : vh;
    c.map_vh = map_vh;
    int32_t ty_min, ty_max; int64_t gx_min, gx_max;
    viewport_bounds(w, cam, &c, 0, 0, 0, &ty_min, &ty_max, &gx_min, &gx_max);
    for (int32_t ty = ty_max; ty >= ty_min; --ty)
        for (int64_t gx = gx_max - ((gx_max + ty) & 1); gx >= gx_min; gx -= 2) {
            int32_t tx = wrapped_x(w, gx);
            point p[4];
            if (!smac_world_tile_at_const(w, tx, ty) || tile_mesh(w, cam, &c, tx, ty, viewer_faction, gx, p, 0)) continue;
            int64_t x = px - c.sx, y = py - c.sy;
            if (!point_in_mesh(p, x, y)) continue;
            *out_tx = tx; *out_ty = ty;
            return 0;
        }
    return -1;
}
static uint32_t shade_rgb(uint32_t rgba, int32_t num, int32_t den) {
    uint32_t color = 255u;
    for (unsigned shift = 8; shift <= 24; shift += 8) {
        int64_t v = (int64_t)((rgba >> shift) & 255u) * num / den;
        color |= (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v) << shift;
    }
    return color;
}
static enum smac_iso_biome pick_biome(const smac_sim_tile *t, int sight) {
    if (t->altitude_level <= 1) return SMAC_ISO_BIOME_DEEP_SEA;
    if (t->altitude_level == 2) return SMAC_ISO_BIOME_SHELF;
    if (sight && (t->items & SMAC_ITEM_FUNGUS)) return SMAC_ISO_BIOME_FUNGUS;
    if (t->rockiness >= 2) return SMAC_ISO_BIOME_ROCKY;
    if (t->rainfall_raw >= 0x80) return SMAC_ISO_BIOME_RAINY;
    if (t->rainfall_raw >= 0x40) return SMAC_ISO_BIOME_MOIST;
    if (t->rainfall_raw < 0x20) return SMAC_ISO_BIOME_ARID;
    return SMAC_ISO_BIOME_SOIL;
}
static void pixel(const canvas *c, int32_t x, int32_t y, uint32_t color) {
    int64_t px = c->sx + x, py = c->sy + y;
    if (px < 0 || px >= c->vw || py < 0 || py >= c->vh) return;
    size_t i = (size_t)py * c->vw + (size_t)px;
    if (c->pass == OBJECTS && c->zrow[i] > c->row) return;
    c->fb[i] = color;
    if (c->pass == TERRAIN) c->zrow[i] = c->row;
}
static void diamond(const canvas *c, int x, int y, int hw, int hh, uint32_t color) {
    for (int dy = -hh; dy <= hh; ++dy) {
        int span = hw - abs(dy) * hw / hh;
        for (int dx = -span; dx <= span; ++dx) pixel(c, x + dx, y + dy, color);
    }
}
static uint32_t mix_rgba(uint32_t a, uint32_t b, int32_t alpha_256)
{
    if (alpha_256 <= 0) return a;
    if (alpha_256 >= 256) return b;
    uint32_t inv = (uint32_t)(256 - alpha_256);
    uint32_t w = (uint32_t)alpha_256;
    uint32_t r = (((a >> 24) & 255u) * inv + ((b >> 24) & 255u) * w) >> 8;
    uint32_t g = (((a >> 16) & 255u) * inv + ((b >> 16) & 255u) * w) >> 8;
    uint32_t bl = (((a >> 8) & 255u) * inv + ((b >> 8) & 255u) * w) >> 8;
    return (r << 24) | (g << 16) | (bl << 8) | 255u;
}
static const smac_iso_swatch *valid_swatch(const smac_iso_assets *assets, enum smac_iso_biome b)
{
    if (!assets || !assets->has_biome[b]) return NULL;
    const smac_iso_swatch *s = &assets->biomes[b];
    return (s->rgba && s->width && s->height) ? s : NULL;
}
typedef struct {
    const smac_iso_swatch *swatch;
    uint32_t fill;
    uint8_t diff; /* 0 = same, 1 = biome blend, 2 = land/sea shoreline */
} blend_neighbor;
static uint32_t shade_mul256(uint32_t rgba, uint32_t m)
{
    if (m == 256u) return rgba;
    uint32_t r = (((rgba >> 24) & 255u) * m) >> 8;
    uint32_t g = (((rgba >> 16) & 255u) * m) >> 8;
    uint32_t b = (((rgba >> 8) & 255u) * m) >> 8;
    if (r > 255u) r = 255u;
    if (g > 255u) g = 255u;
    if (b > 255u) b = 255u;
    return (r << 24) | (g << 16) | (b << 8) | 255u;
}
static uint32_t sample_terrain_px(const smac_iso_swatch *s, uint32_t fill,
                                  int light, int64_t wx, int64_t wy)
{
    if (s) {
        int64_t sx = ((wx % s->width) + s->width) % s->width;
        int64_t sy = ((wy % s->height) + s->height) % s->height;
        uint32_t px = s->rgba[(size_t)sy * s->width + (size_t)sx];
        return light == 100 ? px : shade_rgb(px, light, 100);
    }
    return fill;
}
static void draw_tri(const canvas *c, point a, point b, point d, const smac_iso_swatch *s,
                     uint32_t fill, uint32_t edge_w, uint32_t edge_v,
                     const blend_neighbor *nb_w, const blend_neighbor *nb_v,
                     const blend_neighbor *nb_corner,
                     int light, int32_t tx, int32_t ty) {
    static const int8_t coast_wave[16] = {0, 2, 4, 5, 4, 2, 0, -2, -4, -5, -4, -2, 0, 1, -1, 0};
    int64_t area = cross(a, b, d.x, d.y);
    if (!area) return;
    if (area < 0) {
        point tmp = b; b = d; d = tmp;
        uint32_t te = edge_w; edge_w = edge_v; edge_v = te;
        const blend_neighbor *tn = nb_w; nb_w = nb_v; nb_v = tn;
        area = -area;
    }
    int64_t left = max(-c->sx, min(a.x, min(b.x, d.x)));
    int64_t right = min((int64_t)c->vw - c->sx - 1, max(a.x, max(b.x, d.x)));
    int64_t top = max(-c->sy, min(a.y, min(b.y, d.y)));
    int64_t bottom = min((int64_t)c->vh - c->sy - 1, max(a.y, max(b.y, d.y)));
    if (left > right || top > bottom) return;

    int64_t ab = max(abs(a.x - b.x), abs(a.y - b.y));
    int64_t da = max(abs(d.x - a.x), abs(d.y - a.y));
    int64_t u_row = cross(b, d, left, top);
    int64_t v_row = cross(d, a, left, top);
    int64_t w_row = cross(a, b, left, top);
    int64_t du_dx = b.y - d.y, dv_dx = d.y - a.y, dw_dx = a.y - b.y;
    int64_t du_dy = d.x - b.x, dv_dy = a.x - d.x, dw_dy = b.x - a.x;

    int has_blend = (nb_w && nb_w->diff) || (nb_v && nb_v->diff) || (nb_corner && nb_corner->diff);
    if (!s && !has_blend) {
        for (int64_t y = top; y <= bottom; ++y) {
            int64_t u = u_row, v = v_row, w = w_row;
            size_t fb_idx = (size_t)(c->sy + y) * c->vw + (size_t)(c->sx + left);
            for (int64_t x = left; x <= right; ++x, ++fb_idx) {
                if ((u | v | w) >= 0) {
                    /* Keep the outline inside the mesh and leave the shared diagonal unmarked. */
                    uint32_t color = (edge_w && w < ab) ? edge_w :
                                     (edge_v && v < da) ? edge_v : fill;
                    if (color) {
                        c->fb[fb_idx] = color;
                        c->zrow[fb_idx] = c->row;
                    }
                }
                u += du_dx; v += dv_dx; w += dw_dx;
            }
            u_row += du_dy; v_row += dv_dy; w_row += dw_dy;
        }
        return;
    }

    int64_t world_x = (int64_t)tx * (c->tw / 2);
    int64_t world_y = (int64_t)ty * (c->th / 2);
    uint32_t mul = (light == 100) ? 256u : (uint32_t)((light * 256 + 50) / 100);
    uint64_t inv_area = ((UINT64_C(1) << 24) + (uint64_t)area - 1u) / (uint64_t)area;
    int32_t fy_bias = c->th + 64;
    int64_t afy = (int64_t)a.flat_y + fy_bias;
    int64_t bfy = (int64_t)b.flat_y + fy_bias;
    int64_t dfy = (int64_t)d.flat_y + fy_bias;
    int32_t sw = s ? s->width : 1, sh = s ? s->height : 1;
    int32_t sx_start = s ? (int32_t)(((world_x + left) % sw + sw) % sw) : 0;
    int32_t base_sy = s ? (int32_t)((world_y % sh + sh) % sh) : 0;

    int64_t thresh_w_base = (nb_w && nb_w->diff) ? area * (nb_w->diff >= 2 ? 42 : 28) / 100 : 0;
    int64_t thresh_v_base = (nb_v && nb_v->diff) ? area * (nb_v->diff >= 2 ? 42 : 28) / 100 : 0;
    int64_t thresh_c = (nb_corner && nb_corner->diff) ? area * 66 / 100 : area + 1;
    int64_t thresh_w_band = thresh_w_base > 0 ? thresh_w_base + (area >> 4) : 0;
    int64_t thresh_v_band = thresh_v_base > 0 ? thresh_v_base + (area >> 4) : 0;
    uint64_t inv_tw = thresh_w_base > 0 ? (UINT64_C(128) << 16) / (uint64_t)thresh_w_base : 0u;
    uint64_t inv_tv = thresh_v_base > 0 ? (UINT64_C(128) << 16) / (uint64_t)thresh_v_base : 0u;
    uint64_t inv_tc = (nb_corner && nb_corner->diff && area > thresh_c)
                      ? (UINT64_C(128) << 16) / (uint64_t)(area - thresh_c) : 0u;
    int32_t nw_w = (nb_w && nb_w->swatch) ? nb_w->swatch->width : 1;
    int32_t nw_h = (nb_w && nb_w->swatch) ? nb_w->swatch->height : 1;
    int32_t nv_w = (nb_v && nb_v->swatch) ? nb_v->swatch->width : 1;
    int32_t nv_h = (nb_v && nb_v->swatch) ? nb_v->swatch->height : 1;
    int32_t nc_w = (nb_corner && nb_corner->swatch) ? nb_corner->swatch->width : 1;
    int32_t nc_h = (nb_corner && nb_corner->swatch) ? nb_corner->swatch->height : 1;
    int32_t base_sy_w = (nb_w && nb_w->swatch) ? (int32_t)((world_y % nw_h + nw_h) % nw_h) : 0;
    int32_t base_sy_v = (nb_v && nb_v->swatch) ? (int32_t)((world_y % nv_h + nv_h) % nv_h) : 0;
    int32_t base_sy_c = (nb_corner && nb_corner->swatch) ? (int32_t)((world_y % nc_h + nc_h) % nc_h) : 0;
    int32_t sx_w_start = (nb_w && nb_w->swatch) ? (int32_t)(((world_x + left) % nw_w + nw_w) % nw_w) : 0;
    int32_t sx_v_start = (nb_v && nb_v->swatch) ? (int32_t)(((world_x + left) % nv_w + nv_w) % nv_w) : 0;
    int32_t sx_c_start = (nb_corner && nb_corner->swatch) ? (int32_t)(((world_x + left) % nc_w + nc_w) % nc_w) : 0;

    for (int64_t y = top; y <= bottom; ++y) {
        int64_t u = u_row, v = v_row, w = w_row;
        int32_t sx = sx_start, sx_w = sx_w_start, sx_v = sx_v_start, sx_c = sx_c_start;
        int64_t wx = world_x + left;
        size_t fb_idx = (size_t)(c->sy + y) * c->vw + (size_t)(c->sx + left);
        for (int64_t x = left; x <= right; ++x, ++fb_idx, ++wx) {
            if ((u | v | w) >= 0) {
                uint32_t color;
                if (edge_w && w < ab) {
                    color = edge_w;
                } else if (edge_v && v < da) {
                    color = edge_v;
                } else if (fill) {
                    int64_t fy_num = u * afy + v * bfy + w * dfy;
                    int32_t flat_y = (int32_t)(((uint64_t)fy_num * inv_area) >> 24) - fy_bias;
                    if (s) {
                        int32_t sy = base_sy + flat_y;
                        while (sy < 0) sy += sh;
                        while (sy >= sh) sy -= sh;
                        color = shade_mul256(s->rgba[(size_t)sy * (size_t)sw + (size_t)sx], mul);
                    } else {
                        color = fill;
                    }
                    if (w < thresh_w_band) {
                        int32_t wy = (int32_t)world_y + flat_y;
                        int64_t tw = thresh_w_base + ((area * coast_wave[((wx >> 2) ^ (wy >> 1)) & 15]) >> 7);
                        if (tw > 0 && w < tw) {
                            int32_t alpha = (int32_t)(((uint64_t)(tw - w) * inv_tw) >> 16);
                            uint32_t nc = nb_w->fill;
                            if (nb_w->swatch) {
                                int32_t nsy = base_sy_w + flat_y;
                                while (nsy < 0) nsy += nw_h;
                                while (nsy >= nw_h) nsy -= nw_h;
                                nc = shade_mul256(nb_w->swatch->rgba[(size_t)nsy * (size_t)nw_w + (size_t)sx_w], mul);
                            }
                            color = mix_rgba(color, nc, alpha);
                        }
                    }
                    if (v < thresh_v_band) {
                        int32_t wy = (int32_t)world_y + flat_y;
                        int64_t tv = thresh_v_base + ((area * coast_wave[((wx >> 1) + (wy >> 2)) & 15]) >> 7);
                        if (tv > 0 && v < tv) {
                            int32_t alpha = (int32_t)(((uint64_t)(tv - v) * inv_tv) >> 16);
                            uint32_t nc = nb_v->fill;
                            if (nb_v->swatch) {
                                int32_t nsy = base_sy_v + flat_y;
                                while (nsy < 0) nsy += nv_h;
                                while (nsy >= nv_h) nsy -= nv_h;
                                nc = shade_mul256(nb_v->swatch->rgba[(size_t)nsy * (size_t)nv_w + (size_t)sx_v], mul);
                            }
                            color = mix_rgba(color, nc, alpha);
                        }
                    }
                    if (u > thresh_c && inv_tc) {
                        int32_t alpha = (int32_t)(((uint64_t)(u - thresh_c) * inv_tc) >> 16);
                        uint32_t nc = nb_corner->fill;
                        if (nb_corner->swatch) {
                            int32_t nsy = base_sy_c + flat_y;
                            while (nsy < 0) nsy += nc_h;
                            while (nsy >= nc_h) nsy -= nc_h;
                            nc = shade_mul256(nb_corner->swatch->rgba[(size_t)nsy * (size_t)nc_w + (size_t)sx_c], mul);
                        }
                        color = mix_rgba(color, nc, alpha);
                    }
                } else {
                    color = 0u;
                }
                if (color) {
                    c->fb[fb_idx] = color;
                    c->zrow[fb_idx] = c->row;
                }
            }
            u += du_dx; v += dv_dx; w += dw_dx;
            if (++sx == sw) sx = 0;
            if (++sx_w == nw_w) sx_w = 0;
            if (++sx_v == nv_w) sx_v = 0;
            if (++sx_c == nc_w) sx_c = 0;
        }
        u_row += du_dy; v_row += dv_dy; w_row += dw_dy;
    }
}
void smac_iso_draw_tile_preview(const smac_world *w, smac_iso_assets *assets,
                                int32_t tx, int32_t ty, uint8_t viewer_faction,
                                uint32_t *fb, unsigned vw, unsigned vh,
                                int32_t cx, int32_t cy, int32_t hw, int32_t hh)
{
    if (!w || !fb || !vw || !vh || hw < 4 || hh < 4) return;
    const smac_sim_tile *t = smac_world_tile_at_const(w, tx, ty);
    if (!t || (viewer_faction && !smac_world_tile_visible(w, tx, ty, viewer_faction))) return;
    int sight = !viewer_faction || smac_world_tile_in_sight(w, tx, ty, viewer_faction);
    enum smac_iso_biome b = pick_biome(t, sight);
    static const uint32_t prev_fallback[] = {
        0x15334EFFu, 0x286481FFu, 0x887150FFu, 0x697944FFu, 0x3E743FFFu, 0xB39558FFu, 0x777779FFu, 0x995061FFu};
    const smac_iso_swatch *sw = valid_swatch(assets, b);
    uint32_t fill = prev_fallback[b];
    for (int32_t dy = -hh; dy <= hh; ++dy) {
        int32_t span = hw - (int32_t)(llabs(dy) * hw / hh);
        int64_t py = (int64_t)cy + dy;
        if (py < 0 || py >= vh) continue;
        for (int32_t dx = -span; dx <= span; ++dx) {
            int64_t px = (int64_t)cx + dx;
            if (px < 0 || px >= vw) continue;
            uint32_t col = sample_terrain_px(sw, fill, 105, (int64_t)tx * 40 + dx, (int64_t)ty * 20 + dy);
            if (llabs(dx) >= span - 1 || llabs(dy) == hh) col = shade_rgb(col, 65, 100);
            fb[(size_t)py * vw + (size_t)px] = col;
        }
    }
}
static void improvement_pixel(const canvas *c, const point m[4], int x, int y, uint32_t color) {
    int64_t px = c->sx + x, py = c->cy + y;
    if (px < 0 || px >= c->vw || py < 0 || py >= c->vh ||
        !point_in_mesh(m, x, py - c->sy)) return;
    c->fb[(size_t)py * c->vw + (size_t)px] = color;
}
static void draw_magtube(const canvas *c, const point m[4], const smac_world *w,
                         int32_t x, int32_t y, uint8_t viewer_faction, int light) {
    uint32_t rail = shade_rgb(0xB9F6FFFFu, light, 100);
    int connected = 0;
    for (int dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
        int32_t nx, ny;
        if (smac_world_step(w, x, y, (smac_dir)dir, &nx, &ny)) continue;
        const smac_sim_tile *neighbor = smac_world_tile_at_const(w, nx, ny);
        if (!neighbor || !(neighbor->items & SMAC_ITEM_MAGTUBE) ||
            (viewer_faction && (!smac_world_tile_visible(w, nx, ny, viewer_faction) ||
                                !smac_world_tile_in_sight(w, nx, ny, viewer_faction)))) continue;
        connected = 1;
        /* Cardinal links meet at a corner, diagonal links at an edge midpoint. */
        int a = dir / 2, b = (a + (dir % 2)) % 4;
        int end_x = (m[a].x + m[b].x) / 2;
        int end_y = (m[a].y + m[b].y) / 2 + (int)(c->sy - c->cy);
        int length = (int)max(abs(end_x), abs(end_y));
        for (int i = 1; i <= length; ++i)
            improvement_pixel(c, m, end_x * i / length, end_y * i / length, rail);
    }
    int half_width = connected ? 0 : 1;
    for (int dx = -half_width; dx <= half_width; ++dx)
        improvement_pixel(c, m, dx, 0, rail);
}
static const struct {
    uint32_t flag;
    enum smac_iso_ter_sprite land, sea;
    struct { uint32_t color; int x, y, w, h; } marks[2];
} tile_objects[] = {
    {SMAC_ITEM_FARM, SMAC_TER_FARM, SMAC_TER_KELP, {{0x8AB54AFFu, -4, -2, 2, 1}, {0x76A447FFu, -3, 0, 2, 1}}},
    {SMAC_ITEM_ENRICHER, SMAC_TER_ENRICHER, SMAC_TER_ENRICHER, {{0xA9CB62FFu, -3, -1, 2, 1}}},
    {SMAC_ITEM_CONDENSER, SMAC_TER_CONDENSER, SMAC_TER_CONDENSER, {{0x81BFD4FFu, 1, -2, 2, 2}}},
    {SMAC_ITEM_MINE, SMAC_TER_MINE_LAND, SMAC_TER_MINE_SEA, {{0x292124FFu, 3, 1, 2, 2}}},
    {SMAC_ITEM_SOLAR, SMAC_TER_SOLAR_LAND, SMAC_TER_SOLAR_SEA, {{0xFFD269FFu, 4, -1, 2, 1}}},
    {SMAC_ITEM_MIRROR, SMAC_TER_MIRROR, SMAC_TER_MIRROR, {{0xFFD269FFu, 4, -1, 2, 1}}},
    {SMAC_ITEM_BOREHOLE, SMAC_TER_BOREHOLE, SMAC_TER_BOREHOLE, {{0xEF8039FFu, 1, 1, 3, 2}, {0x43251FFFu, 1, 1, 1, 1}}},
    {SMAC_ITEM_BUNKER, SMAC_TER_BUNKER, SMAC_TER_BUNKER, {{0x555F67FFu, -6, 3, 2, 1}, {0xC0C8CBFFu, -6, 2, 1, 1}}},
    {SMAC_ITEM_AIRBASE, SMAC_TER_AIRBASE, SMAC_TER_AIRBASE, {{0x555A65FFu, 6, 3, 3, 1}, {0xFFE5A1FFu, 6, 3, 1, 1}}},
    {SMAC_ITEM_SENSOR, SMAC_TER_SENSOR, SMAC_TER_SENSOR, {{0x34645EFFu, 0, -4, 1, 2}, {0x80FFC7FFu, 0, -6, 2, 1}}},
    {SMAC_ITEM_FOREST, SMAC_TER_COUNT, SMAC_TER_COUNT, {{0x24492FFFu, -4, 1, 2, 2}, {0x305F38FFu, -2, 0, 2, 2}}},
    {SMAC_ITEM_MONOLITH, SMAC_TER_MONOLITH, SMAC_TER_MONOLITH, {{0x94F4FFFFu, 0, -2, 2, 3}}},
    {SMAC_ITEM_SUPPLY_POD, SMAC_TER_POD_LAND, SMAC_TER_POD_SEA, {{0xDAE0E7FFu, -3, 1, 1, 1}}},
    {SMAC_ITEM_NUTRIENT_RES, SMAC_TER_NUTRIENT_LAND, SMAC_TER_NUTRIENT_SEA, {{0xB9FA68FFu, -2, 2, 1, 1}}},
    {SMAC_ITEM_MINERAL_RES, SMAC_TER_MINERAL_LAND, SMAC_TER_MINERAL_SEA, {{0xE2B8A7FFu, 0, 2, 1, 1}}},
    {SMAC_ITEM_ENERGY_RES, SMAC_TER_ENERGY_LAND, SMAC_TER_ENERGY_SEA, {{0xFFF078FFu, 2, 2, 1, 1}}}
};
static void draw_improvements(const canvas *c, const point m[4], const smac_iso_assets *assets,
                              const smac_sim_tile *t, uint32_t items, int light) {
    if (items & (SMAC_ITEM_RIVER | SMAC_ITEM_ROAD)) {
        for (int x = -6; x <= 6; ++x) {
            if (items & SMAC_ITEM_RIVER)
                improvement_pixel(c, m, x, x / 3, shade_rgb(0x4AB3E9FFu, light, 100));
            if (items & SMAC_ITEM_ROAD) {
                uint32_t gray = shade_rgb(0xABB0AEFFu, light, 100);
                improvement_pixel(c, m, x, x / 3 - 1, gray);
                improvement_pixel(c, m, x, -x / 3 + 1, gray);
            }
        }
    }
    int sea = t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
    for (size_t i = 0; i < sizeof tile_objects / sizeof tile_objects[0]; ++i) {
        if (!(items & tile_objects[i].flag)) continue;
        enum smac_iso_ter_sprite slot = sea ? tile_objects[i].sea : tile_objects[i].land;
        if (assets && slot != SMAC_TER_COUNT && assets->ter_sprites[slot].rgba) continue;
        for (size_t j = 0; j < sizeof tile_objects[i].marks / sizeof tile_objects[i].marks[0]; ++j) {
            if (!tile_objects[i].marks[j].color) break;
            uint32_t color = shade_rgb(tile_objects[i].marks[j].color, light, 100);
            int mx = tile_objects[i].marks[j].x, my = tile_objects[i].marks[j].y;
            int mw = tile_objects[i].marks[j].w, mh = tile_objects[i].marks[j].h;
            for (int dy = -mh; dy <= mh; ++dy) {
                int span = mw - abs(dy) * mw / mh;
                for (int dx = -span; dx <= span; ++dx)
                    improvement_pixel(c, m, mx + dx, my + dy, color);
            }
        }
    }
}
static void blit_world_sprite(const canvas *c, const smac_iso_sprite *sp, int light) {
    if (!sp || !sp->rgba || !sp->w || !sp->h || !c->tw || !c->th) return;
    uint32_t dst_w = (uint32_t)sp->w * (uint32_t)c->tw / 80u;
    uint32_t dst_h = (uint32_t)sp->h * (uint32_t)c->th / 40u;
    if (!dst_w || !dst_h) return;
    int32_t ax = (int32_t)sp->anchor_x * c->tw / 80;
    int32_t ay = (int32_t)sp->anchor_y * c->th / 40;
    int64_t left = c->sx - ax, top = c->cy - ay;
    int64_t x_end = min(dst_w, c->vw - left), y_end = min(dst_h, c->vh - top);
    int64_t x_start = max(0, -left);
    if (x_start >= x_end) return;
    for (int64_t iy = max(0, -top); iy < y_end; ++iy) {
        size_t src_row = (size_t)((uint64_t)iy * sp->h / dst_h) * sp->w;
        size_t dst_row = (size_t)(top + iy) * c->vw;
        for (int64_t ix = x_start; ix < x_end; ++ix) {
            size_t fb_idx = dst_row + (size_t)(left + ix);
            if (c->zrow[fb_idx] > c->row) continue;
            uint32_t rgba = sp->rgba[src_row + (size_t)((uint64_t)ix * sp->w / dst_w)];
            if ((rgba & 255u) >= 128u)
                c->fb[fb_idx] = light == 100 ? (rgba | 255u) : shade_rgb(rgba, light, 100);
        }
    }
}
static void draw_tile_objects(const canvas *c, const smac_iso_assets *assets,
                              const smac_sim_tile *t, uint32_t items, int light) {
    if (!assets) return;
    int sea = t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
    for (size_t i = 0; i < sizeof tile_objects / sizeof tile_objects[0]; ++i) {
        if (!(items & tile_objects[i].flag)) continue;
        enum smac_iso_ter_sprite slot = sea ? tile_objects[i].sea : tile_objects[i].land;
        if (slot != SMAC_TER_COUNT && assets->ter_sprites[slot].rgba)
            blit_world_sprite(c, &assets->ter_sprites[slot], light);
    }
}
static unsigned model_slot(const smac_world *w, const smac_sim_unit *u) {
    const smac_sim_proto *p = u->proto_id < w->proto_count ? &w->protos[u->proto_id] : NULL;
    if (p && p->plan == 8) return SMAC_ISO_MODEL_COLONY;
    if (p && p->plan == 9) return SMAC_ISO_MODEL_FORMER;
    if (!u->faction_id || (p && p->is_psi_weapon)) return SMAC_ISO_MODEL_NATIVE;
    if (p && p->triad == 2) return SMAC_ISO_MODEL_AIR;
    if (p && p->triad == 1) return SMAC_ISO_MODEL_FOIL;
    return p && p->speed >= 2 ? SMAC_ISO_MODEL_ROVER : SMAC_ISO_MODEL_INFANTRY;
}
static void draw_centered_label(const canvas *c, smac_iso_assets *a, int64_t y,
                                const char *label, uint32_t color, int font_role) {
    int32_t width = smac_iso_measure_text_ex(a, font_role, label);
    if (width < 0) return;
    int64_t x = c->sx - width / 2;
    if (x < INT32_MIN || x >= INT32_MAX || y < INT32_MIN || y >= INT32_MAX) return;
    smac_iso_draw_text_ex(a, font_role, c->fb, c->vw, c->vh, (int32_t)x + 1, (int32_t)y + 1, label, 0x04080EFFu);
    smac_iso_draw_text_ex(a, font_role, c->fb, c->vw, c->vh, (int32_t)x, (int32_t)y, label, color);
}
static void draw_base_and_units(const canvas *c, const smac_world *w, smac_iso_assets *a,
                                const smac_sim_base *b, const smac_sim_unit *u,
                                uint8_t viewer_faction, int hud) {
    if (b && !hud) {
        const smac_sim_tile *tile = smac_world_tile_at_const(w, b->x, b->y);
        int sea_base = tile && tile->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
        int def_tier = (b->facilities_mask[0] & (UINT64_C(1) << 4)) ? 2 :
                       (b->facilities_mask[0] & (UINT64_C(1) << 3)) ? 1 : 0;
        int row = (sea_base ? 3 : 0) + def_tier;
        int col = b->pop_size >= 13 ? 3 : b->pop_size >= 8 ? 2 : b->pop_size >= 4 ? 1 : 0;
        const smac_iso_sprite *sp = a && b->faction_id < 8 && a->faction_art[b->faction_id].loaded ?
            &a->faction_art[b->faction_id].base_sprites[row][col] : NULL;
        if (sp && sp->rgba) {
            blit_world_sprite(c, sp, 100);
        } else {
            uint32_t color = smac_iso_faction_color_ex(a, b->faction_id, SMAC_ISO_COLOR_PRIMARY) << 8 | 255u;
            diamond(c, 0, 1, 10, 4, color);
            for (int y = -9; y <= 0; ++y)
                for (int x = -8; x <= 8; ++x)
                    if (x * x + y * y <= 81)
                        pixel(c, x, y, x + y < -4 ? 0xAEDDE5FFu : 0x638896FFu);
        }
    } else if (b) {
        const char *pname = NULL;
        if (!viewer_faction || b->faction_id == viewer_faction) {
            if (b->prod_is_facility && w->rules && b->prod_id < w->rules->facility_count)
                pname = w->rules->facilities[b->prod_id].name;
            else if (!b->prod_is_facility && b->prod_id < w->proto_count)
                pname = w->protos[b->prod_id].name;
        }
        char name[sizeof b->name + 1], pop[12], prod[64];
        snprintf(name, sizeof name, "%.*s", (int)sizeof b->name, b->name);
        snprintf(pop, sizeof pop, "%u", (unsigned)b->pop_size);
        prod[0] = '\0';
        int pname_limit = (int)min(sizeof prod - 3, b->prod_is_facility ?
                                   sizeof w->rules->facilities[0].name : sizeof w->protos[0].name);
        if (pname && *pname) snprintf(prod, sizeof prod, "(%.*s)", pname_limit, pname);
        uint32_t text_rgba = smac_iso_faction_color_ex(a, b->faction_id, SMAC_ISO_COLOR_TEXT) << 8 | 255u;
        uint32_t badge_rgba = smac_iso_faction_color_ex(a, b->faction_id, SMAC_ISO_COLOR_PRIMARY) << 8 | 255u;
        uint32_t border_rgba = smac_iso_faction_color_ex(a, b->faction_id, SMAC_ISO_COLOR_BORDER) << 8 | 255u;
        int32_t line_h = smac_iso_font_line_height(a, SMAC_ISO_FONT_BOLD);
        int32_t pop_text_w = smac_iso_measure_text_ex(a, SMAC_ISO_FONT_BOLD, pop);
        int64_t pop_w = (int64_t)pop_text_w + 6, badge_h = (int64_t)line_h + 4;
        int64_t size = max(pop_w, badge_h);
        int64_t bx = c->sx - (int64_t)c->tw * 26 / 80, by = c->sy - (int64_t)c->th * 26 / 40;
        if (pop_text_w >= 0 && size <= INT32_MAX - 4 &&
            bx >= INT32_MIN + 2 && bx <= INT32_MAX - size - 2 &&
            by >= INT32_MIN + 2 && by <= INT32_MAX - size - 2) {
            smac_iso_draw_rect(c->fb, c->vw, c->vh, (int32_t)bx - 2, (int32_t)by - 2,
                               (int32_t)size + 4, (int32_t)size + 4, 0x080C10FFu);
            smac_iso_draw_rect(c->fb, c->vw, c->vh, (int32_t)bx - 1, (int32_t)by - 1,
                               (int32_t)size + 2, (int32_t)size + 2, border_rgba);
            smac_iso_draw_rect(c->fb, c->vw, c->vh, (int32_t)bx, (int32_t)by,
                               (int32_t)size, (int32_t)size, badge_rgba);
            smac_iso_draw_text_ex(a, SMAC_ISO_FONT_BOLD, c->fb, c->vw, c->vh,
                                  (int32_t)(bx + (size - pop_text_w) / 2),
                                  (int32_t)(by + (size - line_h) / 2), pop, 0xF5FAFFFFu);
        }
        int64_t name_y = c->sy + (int64_t)c->th * 16 / 40;
        draw_centered_label(c, a, name_y, name, text_rgba, SMAC_ISO_FONT_BOLD);
        if (prod[0]) draw_centered_label(c, a, name_y + line_h + 1, prod, text_rgba, SMAC_ISO_FONT_UI);
    }
    if (!u) return;
    unsigned slot = model_slot(w, u);
    uint32_t color = smac_iso_faction_color_ex(a, u->faction_id, SMAC_ISO_COLOR_VEHICLE);
    uint16_t uw = (uint16_t)max(32, min(96, (int64_t)c->tw * 3 / 4));
    uint16_t uh = (uint16_t)(uw * 3u / 4u);
    uint32_t frame_idx = (a && a->has_model[slot] && a->models[slot].frame_count > 1u && c->anim_tick > 0u) ?
        ((c->anim_tick / 6u + u->id) % a->models[slot].frame_count) : 0u;
    const smac_voxel_sprite *s = a && a->has_model[slot] ?
        smac_voxel_cache_get(&a->voxel_cache, slot + 1u, &a->models[slot], frame_idx, 1, color, uw, uh) : NULL;
    int offset = b ? -3 : 4;
    if (hud) {
        int hp = u->max_hp > 0 && u->hp > 0 ? (int)min(14, 14 * (int32_t)u->hp / u->max_hp) : 0;
        int bar_y = s ? offset - s->anchor_y : -16;
        int64_t bx = c->sx - 10, by = c->sy + bar_y;
        if (bx >= INT32_MIN && bx <= INT32_MAX - 14 &&
            by >= INT32_MIN && by <= INT32_MAX - 16 &&
            bx + 14 > 0 && bx < c->vw && by + 16 > 0 && by < c->vh) {
            int32_t x = (int32_t)bx, y = (int32_t)by;
            uint32_t hp_color = hp >= 10 ? 0x59DB65FFu : hp >= 5 ? 0xFFD34EFFu : 0xF55348FFu;
            smac_iso_draw_rect(c->fb, c->vw, c->vh, x, y, 4, 16, 0x080C10FFu);
            smac_iso_draw_rect(c->fb, c->vw, c->vh, x + 1, y + 1, 2, 14, 0x26202AFFu);
            smac_iso_draw_rect(c->fb, c->vw, c->vh, x + 1, y + 15 - hp, 2, hp, hp_color);
            smac_iso_draw_rect(c->fb, c->vw, c->vh, x + 5, y, 9, 11, 0x080C10FFu);
            uint32_t badge = smac_iso_faction_color_ex(a, u->faction_id, SMAC_ISO_COLOR_PRIMARY) << 8 | 255u;
            smac_iso_draw_rect(c->fb, c->vw, c->vh, x + 6, y + 1, 7, 9, badge);
            const char *order = u->order >= SMAC_ORDER_TERRAFORM_BASE ? "f" :
                u->order == SMAC_ORDER_HOLD ? "H" : u->order == SMAC_ORDER_SENTRY ? "L" : "-";
            int32_t width = smac_iso_measure_text_ex(a, SMAC_ISO_FONT_BOLD, order);
            int32_t height = smac_iso_font_line_height(a, SMAC_ISO_FONT_BOLD);
            int64_t text_x = bx + 5 + (9 - (int64_t)width) / 2;
            int64_t text_y = by + (11 - (int64_t)height) / 2;
            if (width >= 0 && text_x >= INT32_MIN && text_x <= INT32_MAX &&
                text_y >= INT32_MIN && text_y <= INT32_MAX)
                smac_iso_draw_text_ex(a, SMAC_ISO_FONT_BOLD, c->fb, c->vw, c->vh,
                                      (int32_t)text_x, (int32_t)text_y, order, 0xF5FAFFFFu);
        }
    } else if (s) {
        for (int y = 0; y < s->height; ++y)
            for (int x = 0; x < s->width; ++x) {
                uint32_t px = s->rgba[(size_t)y * s->width + x];
                if (px & 255u) pixel(c, x - s->anchor_x, y - s->anchor_y + offset, px);
            }
    } else {
        diamond(c, 0, 0, 7, 5, 0x18202DFFu);
        diamond(c, 0, 0, 5, 4, color << 8 | 255u);
    }
}
static int8_t tile_known_owner(const smac_world *w, int32_t x, int32_t y, uint8_t viewer_faction)
{
    const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
    if (!t || t->owner <= 0) return -1;
    if (!viewer_faction) return t->owner;
    if (!smac_world_tile_visible(w, x, y, viewer_faction)) return -1;
    if (t->owner == (int8_t)viewer_faction || smac_world_tile_in_sight(w, x, y, viewer_faction))
        return t->owner;
    return -1;
}

int smac_iso_render_world(const smac_world *w, smac_iso_assets *assets, const smac_iso_camera *cam,
                          uint8_t viewer_faction, int32_t cursor_x, int32_t cursor_y,
                          uint32_t *fb, unsigned vw, unsigned vh) {
    canvas c = {.fb = fb, .vw = vw, .vh = vh};
    if (!w || !w->tiles || !cam || !fb || !vw || !vh || vw > SIZE_MAX / sizeof *fb / vh ||
        w->axis_x < 2 || w->axis_x % 2 || w->axis_x > INT32_MAX || w->axis_y > INT32_MAX ||
        w->tile_count > SIZE_MAX / sizeof(int32_t) ||
        w->base_count > (size_t)INT32_MAX + 1u || w->unit_count > (size_t)INT32_MAX + 1u ||
        camera_params(cam, &c)) return -1;
    int32_t ty_min, ty_max; int64_t gx_min, gx_max;
    const int horiz_pad = 140, top_pad = 48, bot_pad = 32;
    viewport_bounds(w, cam, &c, horiz_pad, top_pad, bot_pad, &ty_min, &ty_max, &gx_min, &gx_max);
    size_t count = (size_t)vw * vh;
    int use_scratch = (assets != NULL && assets->scratch_enabled);
    int32_t *zrow = NULL;
    int32_t *tile_base = NULL;
    int32_t *tile_unit = NULL;
    if (use_scratch) {
        if (count > assets->zrow_cap) {
            int32_t *nb = realloc(assets->zrow_scratch, count * sizeof *nb);
            if (!nb) return -1;
            assets->zrow_scratch = nb;
            assets->zrow_cap = count;
        }
        if (w->tile_count > assets->tile_cap) {
            int32_t *nb_base = realloc(assets->tile_base_scratch, w->tile_count * sizeof *nb_base);
            if (!nb_base) return -1;
            assets->tile_base_scratch = nb_base;
            int32_t *nb_unit = realloc(assets->tile_unit_scratch, w->tile_count * sizeof *nb_unit);
            if (!nb_unit) return -1;
            assets->tile_unit_scratch = nb_unit;
            assets->tile_cap = w->tile_count;
        }
        zrow = assets->zrow_scratch;
        tile_base = w->tile_count ? assets->tile_base_scratch : NULL;
        tile_unit = w->tile_count ? assets->tile_unit_scratch : NULL;
    } else {
        zrow = malloc(count * sizeof *zrow);
        tile_base = w->tile_count ? malloc(w->tile_count * sizeof *tile_base) : NULL;
        tile_unit = w->tile_count ? malloc(w->tile_count * sizeof *tile_unit) : NULL;
        if (!zrow || (w->tile_count && (!tile_base || !tile_unit))) {
            free(tile_unit);
            free(tile_base);
            free(zrow);
            return -1;
        }
    }
    for (size_t i = 0; i < w->tile_count; ++i) tile_base[i] = tile_unit[i] = -1;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        size_t tile;
        if (b->alive && b->x >= 0 && (uint32_t)b->x < w->axis_x &&
            !smac_world_tile_index(w, b->x, b->y, &tile) && tile_base[tile] < 0)
            tile_base[tile] = (int32_t)i;
    }
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        size_t tile;
        if (!u->alive || u->x < 0 || (uint32_t)u->x >= w->axis_x ||
            smac_world_tile_index(w, u->x, u->y, &tile)) continue;
        int32_t old = tile_unit[tile];
        if (old < 0 || (viewer_faction && u->faction_id == viewer_faction &&
                        w->units[old].faction_id != viewer_faction))
            tile_unit[tile] = (int32_t)i;
    }
    c.zrow = zrow;
    for (size_t i = 0; i < count; ++i) fb[i] = SHROUD;
    for (size_t i = 0; i < count; ++i) zrow[i] = INT32_MIN;
    static const uint32_t fallback[] = {
        0x15334EFFu, 0x286481FFu, 0x887150FFu, 0x697944FFu, 0x3E743FFFu, 0xB39558FFu, 0x777779FFu, 0x995061FFu};
    for (c.pass = TERRAIN; c.pass <= HUD; ++c.pass)
        for (int32_t ty = ty_min; ty <= ty_max; ++ty)
            for (int64_t gx = gx_min + ((gx_min + ty) & 1); gx <= gx_max; gx += 2) {
                int32_t tx = wrapped_x(w, gx);
                size_t tile;
                point p[4];
                if (smac_world_tile_index(w, tx, ty, &tile)) continue;
                const smac_sim_tile *t = &w->tiles[tile];
                int explored = !viewer_faction || smac_world_tile_visible(w, tx, ty, viewer_faction);
                if (c.pass == OBJECTS && !explored) continue;
                int sight = explored && (!viewer_faction || smac_world_tile_in_sight(w, tx, ty, viewer_faction));
                if (c.pass == HUD && !sight) continue;
                if (tile_mesh(w, cam, &c, tx, ty, viewer_faction, gx, p, horiz_pad)) continue;
                c.row = ty;
                uint32_t vis_items = !explored ? 0 : sight ? t->items :
                    t->items & (SMAC_ITEM_RIVER | SMAC_ITEM_MONOLITH | SMAC_ITEM_BONUS_RES);
                int light = max(55, min(145, 100 + (p[3].y - p[1].y) * 4 + (c.th + p[0].y - p[2].y) * 3));
                if (!sight) light = light * 52 / 100;
                if (c.pass != TERRAIN) {
                    c.sy = c.cy;
                    if (c.pass == OBJECTS && vis_items)
                        draw_tile_objects(&c, assets, t, vis_items, light);
                    if (sight && (c.pass == OBJECTS ||
                        (c.sx >= 0 && c.sx < vw && c.cy >= 0 && c.cy < vh &&
                         zrow[(size_t)c.cy * vw + (size_t)c.sx] <= ty))) {
                        int32_t bi = tile_base[tile], ui = tile_unit[tile];
                        const smac_sim_base *base = bi < 0 ? NULL : &w->bases[bi];
                        const smac_sim_unit *unit = ui < 0 ? NULL : &w->units[ui];
                        draw_base_and_units(&c, w, assets, base, unit, viewer_faction, c.pass == HUD);
                    }
                    continue;
                }
                enum smac_iso_biome b = pick_biome(t, sight);
                const smac_iso_swatch *s = explored ? valid_swatch(assets, b) : NULL;
                uint32_t fill = explored ? shade_rgb(fallback[b], light, 100) : SHROUD;
                uint32_t grid = cam->hide_grid ? 0u : (explored ? shade_rgb(0x101822FFu, light, 100) : SHROUD_GRID);
                uint32_t edges[4] = {grid, grid, grid, grid};
                blend_neighbor nb[4] = {0}, cnb[2] = {0};
                if (explored) {
                    static const int eoff[4][2] = {{1, -1}, {-1, -1}, {-1, 1}, {1, 1}};
                    static const int coff[2][2] = {{0, -2}, {0, 2}};
                    int cur_sea = t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
                    for (int ei = 0; ei < 4; ++ei) {
                        int64_t ngy = (int64_t)ty + eoff[ei][1];
                        if (ngy < 0 || ngy >= (int64_t)w->axis_y) continue;
                        int32_t ntx = wrapped_x(w, gx + eoff[ei][0]);
                        const smac_sim_tile *nt = smac_world_tile_at_const(w, ntx, (int32_t)ngy);
                        if (!nt || (viewer_faction && !smac_world_tile_visible(w, ntx, (int32_t)ngy, viewer_faction)))
                            continue;
                        int nsight = !viewer_faction || smac_world_tile_in_sight(w, ntx, (int32_t)ngy, viewer_faction);
                        enum smac_iso_biome nb_biome = pick_biome(nt, nsight);
                        int nsea = nt->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
                        if (nsea != cur_sea)
                            nb[ei].diff = 2u;
                        else if (s && nb_biome != b)
                            nb[ei].diff = 1u;
                        if (nb[ei].diff) {
                            nb[ei].swatch = valid_swatch(assets, nb_biome);
                            nb[ei].fill = shade_rgb(fallback[nb_biome], light, 100);
                        }
                    }
                    for (int ci = 0; ci < 2; ++ci) {
                        int64_t ngy = (int64_t)ty + coff[ci][1];
                        if (ngy < 0 || ngy >= (int64_t)w->axis_y) continue;
                        int32_t ntx = wrapped_x(w, gx + coff[ci][0]);
                        const smac_sim_tile *nt = smac_world_tile_at_const(w, ntx, (int32_t)ngy);
                        if (!nt || (viewer_faction && !smac_world_tile_visible(w, ntx, (int32_t)ngy, viewer_faction)))
                            continue;
                        int nsea = nt->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
                        if (nsea != cur_sea) {
                            int nsight = !viewer_faction || smac_world_tile_in_sight(w, ntx, (int32_t)ngy, viewer_faction);
                            enum smac_iso_biome nb_biome = pick_biome(nt, nsight);
                            cnb[ci].diff = 2u;
                            cnb[ci].swatch = valid_swatch(assets, nb_biome);
                            cnb[ci].fill = shade_rgb(fallback[nb_biome], light, 100);
                        }
                    }
                }
                if (tx == cursor_x && ty == cursor_y) {
                    unsigned phase = (cam->anim_tick / 4u) & 7u;
                    int brightness = 72 + (int)(phase <= 4u ? phase : 8u - phase) * 7;
                    uint32_t cursor = cam->anim_tick ? shade_rgb(0xFFD848FFu, brightness, 100) : 0xFFD848FFu;
                    for (int i = 0; i < 4; ++i) edges[i] = cursor;
                } else if (explored) {
                    int8_t own = tile_known_owner(w, tx, ty, viewer_faction);
                    if (own > 0) {
                        /* Triangle edge order: NE, NW, SW, SE. */
                        static const int offsets[4][2] = {{1, -1}, {-1, -1}, {-1, 1}, {1, 1}};
                        uint32_t border = shade_rgb(smac_iso_faction_color_ex(assets, (uint8_t)own,
                                                            SMAC_ISO_COLOR_BORDER) << 8 | 255u, light, 100);
                        for (int i = 0; i < 4; ++i) {
                            int32_t nx = wrapped_x(w, (int64_t)tx + offsets[i][0]);
                            if (tile_known_owner(w, nx, ty + offsets[i][1], viewer_faction) != own)
                                edges[i] = border;
                        }
                    }
                }
                draw_tri(&c, p[0], p[1], p[3], s, fill, edges[0], edges[1],
                         &nb[0], &nb[1], &cnb[0], light, tx, ty);
                draw_tri(&c, p[2], p[3], p[1], s, fill, edges[2], edges[3],
                         &nb[2], &nb[3], &cnb[1], light, tx, ty);
                draw_improvements(&c, p, assets, t, vis_items, light);
                if (vis_items & SMAC_ITEM_MAGTUBE)
                    draw_magtube(&c, p, w, tx, ty, viewer_faction, light);
            }
    if (!use_scratch) {
        free(tile_unit);
        free(tile_base);
        free(zrow);
    }
    return 0;
}
