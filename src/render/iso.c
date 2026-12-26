/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "render/iso.h"
#include "sim/internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SHROUD 0x000000FFu
#define SHROUD_GRID 0x081524FFu
#define HD_SHROUD 0x040712FFu
enum { TERRAIN, OBJECTS, HUD };
enum { horiz_pad = 140, top_pad = 48, bot_pad = 32 };
typedef struct {
    uint32_t *fb;
    int32_t *zrow, row;
    int pass;
    int write_zrow, anim_only, skip_east_px;
    int64_t skip_px_x, skip_px_y;
    unsigned vw, vh;
    unsigned map_vh, render_vh;
    uint32_t anim_tick;
    uint8_t anim_enabled;
    uint8_t graphics_mode;
    int32_t tw, th, elev, voxel_tw;
    int32_t tile_tx, tile_ty;
    int64_t sx, sy, cy;
    int64_t clip_x0, clip_x1, clip_y0, clip_y1;
    const smac_iso_tile_vtx *vtx;
    const uint8_t *sight_map;
    int max_h;
} canvas;
static unsigned render_height(const smac_iso_camera *cam, unsigned vh) {
    return (cam->clip_h && cam->clip_h < vh) ? cam->clip_h : vh;
}
static int camera_params(const smac_iso_camera *cam, canvas *c) {
    c->clip_x0 = c->clip_y0 = 0;
    c->clip_x1 = c->vw;
    c->render_vh = render_height(cam, c->vh);
    c->clip_y1 = c->render_vh;
    c->map_vh = (cam->view_h && cam->view_h < c->vh) ? cam->view_h : c->vh;
    c->anim_tick = cam->anim_tick;
    c->anim_enabled = (uint8_t)cam->anim_enabled;
    c->graphics_mode = cam->graphics_mode;
    c->tw = cam->tile_w ? cam->tile_w : SMAC_ISO_DEFAULT_TILE_W;
    c->voxel_tw = cam->voxel_tile_w ? cam->voxel_tile_w : c->tw;
    c->th = cam->tile_h ? cam->tile_h : SMAC_ISO_DEFAULT_TILE_H;
    c->elev = cam->elev_px <= 32 ? cam->elev_px : SMAC_ISO_DEFAULT_ELEV_PX;
    return c->tw < 16 || c->th < 8 || (c->tw & 1) || (c->th & 1) ? -1 : 0;
}
static int64_t min(int64_t a, int64_t b) { return a < b ? a : b; }
static int64_t max(int64_t a, int64_t b) { return a > b ? a : b; }
static void viewport_bounds(const smac_world *w, const smac_iso_camera *cam, const canvas *c,
                            int x_pad, int y_top_pad, int y_bot_pad, int32_t *ty_min,
                            int32_t *ty_max, int64_t *gx_min, int64_t *gx_max) {
    int max_elev = 4 * c->elev, hh = c->th / 2;
    int64_t origin_y = (int64_t)(c->map_vh / 2) - cam->pan_px_y;
    int64_t low = -origin_y - hh - y_bot_pad;
    int64_t high = (int64_t)c->render_vh - 1 - origin_y + hh + max_elev + y_top_pad;
    *ty_min = (int32_t)max(0, min(cam->center_y + low / hh + (low % hh > 0), w->axis_y));
    *ty_max = (int32_t)max(-1, min(cam->center_y + high / hh - (high % hh < 0), (int64_t)w->axis_y - 1));
    int64_t gx_center = (int64_t)cam->center_x + (2 * (int64_t)cam->pan_px_x) / c->tw;
    int64_t gx_half = ((int64_t)c->vw + 2 * (int64_t)x_pad) / c->tw + 4;
    *gx_min = gx_center - gx_half; *gx_max = gx_center + gx_half;
}
static void rect_bounds(const smac_world *w, const smac_iso_camera *cam, const canvas *c,
                        int64_t rx0, int64_t ry0, int64_t rx1, int64_t ry1,
                        int32_t *ty_min, int32_t *ty_max, int64_t *gx_min, int64_t *gx_max)
{
    viewport_bounds(w, cam, c, horiz_pad, top_pad, bot_pad, ty_min, ty_max, gx_min, gx_max);
    int hw = c->tw / 2, hh = c->th / 2;
    int64_t origin_y = (int64_t)(c->map_vh / 2) - cam->pan_px_y;
    int64_t low = ry0 - origin_y - hh - bot_pad;
    int64_t high = ry1 - 1 - origin_y + hh + max(4 * c->elev + top_pad, c->max_h);
    *ty_min = (int32_t)max(*ty_min, min(cam->center_y + (low / hh) + (low % hh > 0), w->axis_y));
    *ty_max = (int32_t)min(*ty_max, max(cam->center_y + (high / hh) - (high % hh < 0), -1));

    int64_t origin_x = (int64_t)(c->vw / 2) - cam->pan_px_x;
    low = rx0 - origin_x - hw - horiz_pad;
    high = rx1 - 1 - origin_x + hw + horiz_pad;
    *gx_min = max(*gx_min, cam->center_x + low / hw + (low % hw > 0));
    *gx_max = min(*gx_max, cam->center_x + high / hw - (high % hw < 0));
}
static int32_t wrapped_x(const smac_world *w, int64_t gx) {
    return smac_world_wrap_x(w, (int32_t)(gx % (int64_t)w->axis_x));
}
static int tile_in_sight(const smac_world *w, const uint8_t *map, int32_t x, int32_t y,
                         uint8_t viewer)
{
    if (!viewer) return 1;
    if (!map) return smac_world_tile_in_sight(w, x, y, viewer);
    size_t tile;
    return !smac_world_tile_index(w, x, y, &tile) && map[tile];
}
typedef struct { int x, y, flat_y; } point;
static const int corner_offsets[4][4][2] = {
    {{0,0}, {-1,-1}, {1,-1}, {0,-2}}, {{0,0}, {1,-1}, {1,1}, {2,0}},
    {{0,0}, {-1,1}, {1,1}, {0,2}}, {{0,0}, {-1,-1}, {-1,1}, {-2,0}}
};
static int tile_contour_val(const smac_sim_tile *t) {
    if (!t) return 30;
    if (t->altitude_level <= 2 && t->contour >= 60)
        return t->altitude_level == 0 ? 12 : t->altitude_level == 1 ? 30 : 50;
    if (t->contour > 0) return t->contour;
    return t->altitude_level == 0 ? 12 : t->altitude_level == 1 ? 30 :
           t->altitude_level == 2 ? 50 : 62 + (t->altitude_level - 3) * 20;
}
static const smac_sim_tile *relative_tile(const smac_world *w, int32_t tx, int32_t ty,
                                         int dx, int dy) {
    int64_t y = (int64_t)ty + dy;
    return y < 0 || y >= w->axis_y ? NULL :
        smac_world_tile_at_const(w, wrapped_x(w, (int64_t)tx + dx), (int32_t)y);
}
static int corner_elev(const smac_world *w, uint8_t viewer_faction,
                       int32_t tx, int32_t ty, int e, const int offsets[4][2]) {
    int sum = 0, n = 0;
    for (int i = 0; i < 4; ++i) {
        int64_t y = (int64_t)ty + offsets[i][1];
        if (y < 0 || y >= w->axis_y) continue;
        int32_t x = wrapped_x(w, (int64_t)tx + offsets[i][0]);
        if (viewer_faction > 0 && !smac_world_tile_visible(w, x, (int32_t)y, viewer_faction))
            return 0;
        const smac_sim_tile *t = smac_world_tile_at_const(w, x, (int32_t)y);
        if (!t) continue;
        ++n;
        sum += tile_contour_val(t);
    }
    int vc = n ? sum / n : 30;
    return vc > 60 ? ((vc - 60) * e + 10) / 20 : 0;
}
static void tile_corner_elevations(const smac_world *w, uint8_t viewer_faction,
                                   int32_t tx, int32_t ty, int e, int h[4]) {
    for (int corner = 0; corner < 4; ++corner)
        h[corner] = corner_elev(w, viewer_faction, tx, ty, e, corner_offsets[corner]);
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
                     point p[4], int x_pad, const smac_iso_tile_vtx *vtx) {
    int hw = c->tw / 2, hh = c->th / 2;
    c->sx = (int64_t)(c->vw / 2) + (gx - (int64_t)cam->center_x) * hw - cam->pan_px_x;
    c->sy = (int64_t)(c->map_vh / 2) + ((int64_t)y - cam->center_y) * hh - cam->pan_px_y;
    if (c->sx + hw + x_pad < 0 || c->sx - hw - x_pad >= c->vw) return -1;
    int h[4];
    if (vtx) {
        for (int k = 0; k < 4; ++k) h[k] = vtx->h[k];
    } else {
        tile_corner_elevations(w, viewer_faction, x, y, c->elev, h);
    }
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
            if (!smac_world_tile_at_const(w, tx, ty) || tile_mesh(w, cam, &c, tx, ty, viewer_faction, gx, p, 0, NULL)) continue;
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
    if (px < c->clip_x0 || px >= c->clip_x1 || py < c->clip_y0 || py >= c->clip_y1) return;
    size_t i = (size_t)py * c->vw + (size_t)px;
    if (c->zrow && c->pass == OBJECTS && c->zrow[i] > c->row) return;
    c->fb[i] = color;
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
static inline uint32_t lerp_channels(uint32_t a, uint32_t b, unsigned weight)
{
    const uint32_t lanes = 0x00FF00FFu;
    unsigned inv = 256u - weight;
    uint32_t rb = (a & lanes) * inv + (b & lanes) * weight;
    uint32_t ga = ((a >> 8) & lanes) * inv + ((b >> 8) & lanes) * weight;
    return ((rb >> 8) & lanes) | (ga & 0xFF00FF00u);
}
static inline uint32_t blend_rgba_alpha(uint32_t dst, uint32_t src, unsigned a)
{
    return lerp_channels(dst, src, a + (a >> 7)) | 255u;
}
static inline uint32_t bilerp_rgba(const uint32_t *top, const uint32_t *bottom,
                                   unsigned x, unsigned next_x, unsigned fx, unsigned fy)
{
    return lerp_channels(lerp_channels(top[x], top[next_x], fx),
                         lerp_channels(bottom[x], bottom[next_x], fx), fy);
}
static inline unsigned terrain_wrap_fp(int fp)
{
    enum { period = 56 * 256 };
    if ((unsigned)fp < period) return (unsigned)fp;
    fp %= period;
    return (unsigned)(fp < 0 ? fp + period : fp);
}
static inline uint32_t sample_terrain_bilerp(const uint32_t *cell, int u_fp, int v_fp)
{
    unsigned u = terrain_wrap_fp(u_fp), v = terrain_wrap_fp(v_fp);
    unsigned x = u >> 8, y = v >> 8;
    unsigned next_x = x == 55u ? 0u : x + 1u;
    unsigned next_y = y == 55u ? 0u : y + 1u;
    return bilerp_rgba(cell + y * 56u, cell + next_y * 56u, x, next_x,
                       u & 255u, v & 255u) | 255u;
}
static uint32_t sample_swatch_bilerp(const smac_iso_swatch *s, uint32_t fill, int u_fp, int v_fp)
{
    if (!s) return fill;
    if (s->width == 56u && s->height == 56u)
        return sample_terrain_bilerp(s->rgba, u_fp, v_fp);
    unsigned u = terrain_wrap_fp(u_fp), v = terrain_wrap_fp(v_fp);
    unsigned x = u >> 8, y = v >> 8;
    if (x >= s->width) x %= s->width;
    if (y >= s->height) y %= s->height;
    unsigned next_x = x + 1u == s->width ? 0u : x + 1u;
    unsigned next_y = y + 1u == s->height ? 0u : y + 1u;
    return bilerp_rgba(s->rgba + (size_t)y * s->width, s->rgba + (size_t)next_y * s->width,
                       x, next_x, u & 255u, v & 255u) | 255u;
}
static const smac_iso_swatch *valid_swatch(const smac_iso_assets *assets, enum smac_iso_biome b)
{
    if (!assets || !assets->has_biome[b]) return NULL;
    const smac_iso_swatch *s = &assets->biomes[b];
    return (s->rgba && s->width && s->height) ? s : NULL;
}
static const uint32_t fallback[SMAC_ISO_BIOME_COUNT] = {
    0x15334EFFu, 0x286481FFu, 0x887150FFu, 0x697944FFu,
    0x3E743FFFu, 0xB39558FFu, 0x777779FFu, 0x995061FFu
};
#define KNOWN_TERRAIN_ITEMS (SMAC_ITEM_RIVER | SMAC_ITEM_MONOLITH | SMAC_ITEM_BONUS_RES)
static uint32_t shade_mul256(uint32_t rgba, uint32_t m)
{
    if (m == 256u) return rgba | 255u;
    uint32_t r = (((rgba >> 24) & 255u) * m) >> 8;
    uint32_t g = (((rgba >> 16) & 255u) * m) >> 8;
    uint32_t b = (((rgba >> 8) & 255u) * m) >> 8;
    if (r > 255u) r = 255u;
    if (g > 255u) g = 255u;
    if (b > 255u) b = 255u;
    return (r << 24) | (g << 16) | (b << 8) | 255u;
}
static uint32_t sample_terrain_px(const smac_iso_swatch *s, uint32_t fill, int u, int v)
{
    if (!s) return fill;
    /* The original swatches are 56 square; tolerate smaller synthetic swatches. */
    unsigned x = (unsigned)u, y = (unsigned)v;
    if (x >= s->width) x %= s->width;
    if (y >= s->height) y %= s->height;
    return s->rgba[(size_t)y * s->width + x] | 255u;
}
static int tile_rain(const smac_sim_tile *t)
{
    if (!t) return 10;
    if (t->landmarks & SMAC_LM_JUNGLE) return 255;
    if (t->sav_climate > 0)
        return t->sav_climate == 1 ? 10 : t->sav_climate == 2 ? 92 : 248;
    return t->rainfall_raw < 0x40u ? 10 : t->rainfall_raw < 0x80u ? 92 : 248;
}
typedef struct { int contour, rain, shade, explored_w, sight_w; } terrain_vertex;
static int ridge_contour(const smac_world *w, uint8_t viewer, int64_t x, int64_t y, int fallback_c)
{
    if (y < 0 || y >= w->axis_y) return fallback_c;
    int32_t nx = wrapped_x(w, x);
    if (viewer && !smac_world_tile_visible(w, nx, (int32_t)y, viewer)) return fallback_c;
    const smac_sim_tile *t = smac_world_tile_at_const(w, nx, (int32_t)y);
    return t ? tile_contour_val(t) : fallback_c;
}
static int hill_shade(const smac_world *w, uint8_t viewer, int64_t x, int64_t y,
                      int contour, int slope, int diagonal_y)
{
    int nw = ridge_contour(w, viewer, x - 2, y - diagonal_y, contour);
    int se = ridge_contour(w, viewer, x + 2, y + diagonal_y, contour);
    int ridge = (int)max(0, min(nw - contour - 8, nw - se - 8));
    return (int)max(196, min(316, 256 + slope * 2 - min(44, ridge)));
}
static terrain_vertex corner_vertex(const smac_world *w, uint8_t viewer_faction,
                                     const smac_sim_tile *self_t, int32_t tx, int32_t ty, int k,
                                     uint8_t graphics_mode, int sight, const uint8_t *sight_map)
{
    static const int vertex_sum[4] = {-1, 1, 1, -1};
    int contours[4], sum = 0, rain = 0, n = 0, slope = 0;
    int explored_w = 255, sight_w = sight ? 255 : 0;
    for (int i = 0; i < 4; ++i) {
        int32_t nx = wrapped_x(w, (int64_t)tx + corner_offsets[k][i][0]);
        int64_t ny = (int64_t)ty + corner_offsets[k][i][1];
        if (ny < 0 || ny >= w->axis_y) {
            contours[i] = viewer_faction ? tile_contour_val(self_t) : -1;
            continue;
        }
        if (viewer_faction > 0 && !smac_world_tile_visible(w, nx, ny, viewer_faction)) {
            contours[i] = tile_contour_val(self_t);
            explored_w = sight_w = 0;
            continue;
        }
        if (graphics_mode && i && viewer_faction && sight_w &&
            !tile_in_sight(w, sight_map, nx, ny, viewer_faction))
            sight_w = 0;
        const smac_sim_tile *t = relative_tile(w, tx, ty, corner_offsets[k][i][0],
                                               corner_offsets[k][i][1]);
        contours[i] = t ? tile_contour_val(t) : -1;
        if (t) { sum += contours[i]; rain += tile_rain(t); ++n; }
    }
    terrain_vertex v = {n ? sum / n : tile_contour_val(self_t),
                        n ? rain / n : tile_rain(self_t), 256, explored_w, sight_w};
    for (int i = 0; i < 4; ++i) {
        int sign = corner_offsets[k][i][0] + corner_offsets[k][i][1] < vertex_sum[k] ? 1 : -1;
        slope += sign * (contours[i] < 0 ? v.contour : contours[i]);
    }
    v.shade = (int)max(196, min(316, 256 + slope * 3 / 2));
    if (graphics_mode) {
        static const int dx[4] = {0, 1, 0, -1}, dy[4] = {-1, 0, 1, 0};
        v.shade = hill_shade(w, viewer_faction, (int64_t)tx + dx[k], (int64_t)ty + dy[k],
                             v.contour, slope, 1);
    }
    return v;
}
static terrain_vertex center_vertex(const smac_world *w, uint8_t viewer_faction,
                                     const smac_sim_tile *t,
                                     int32_t tx, int32_t ty, uint8_t graphics_mode, int sight)
{
    static const int offsets[4][2] = {{-2,0}, {0,-2}, {2,0}, {0,2}};
    int contours[4];
    for (int i = 0; i < 4; ++i) {
        int32_t nx = wrapped_x(w, (int64_t)tx + offsets[i][0]);
        int64_t ny = (int64_t)ty + offsets[i][1];
        contours[i] = viewer_faction > 0 &&
            (ny < 0 || ny >= w->axis_y || !smac_world_tile_visible(w, nx, ny, viewer_faction))
            ? tile_contour_val(t)
            : tile_contour_val(relative_tile(w, tx, ty, offsets[i][0], offsets[i][1]));
    }
    int slope = contours[0] + contours[1] - contours[2] - contours[3];
    int contour = tile_contour_val(t);
    int shade = graphics_mode ? hill_shade(w, viewer_faction, tx, ty, contour, slope, 2) :
                                (int)max(196, min(316, 256 + slope * 3 / 2));
    return (terrain_vertex){contour, tile_rain(t), shade, 255, sight ? 255 : 0};
}
typedef struct { unsigned cell, rot; } blob_cell;
static unsigned rot1(unsigned m) { return ((m >> 1) | ((m & 1u) << 3)) & 15u; }
static blob_cell blob_15_lookup(unsigned edges, unsigned corners)
{
    static const uint8_t ce[15] = {0,1,3,3,5,7,7,7,7,15,15,15,15,15,15};
    static const uint8_t cc[15] = {0,0,0,1,0,0,1,2,3,0,8,9,10,11,15};
    unsigned gated = 0;
    for (unsigned i = 0; i < 4; ++i)
        if ((edges & ((1u << i) | (1u << ((i + 1) & 3u)))) ==
                     ((1u << i) | (1u << ((i + 1) & 3u)))) gated |= corners & (1u << i);
    corners = gated;
    for (unsigned rot = 0; rot < 4; ++rot) {
        for (unsigned cell = 0; cell < 15; ++cell)
            if (edges == ce[cell] && corners == cc[cell]) return (blob_cell){cell, rot};
        edges = rot1(edges); corners = rot1(corners);
    }
    return (blob_cell){0, 0};
}
static blob_cell neighbor_blob(const smac_sim_tile *const neighbors[8], const uint32_t items[8],
                               uint32_t flags, uint16_t lm_flags, int sea)
{
    unsigned edges = 0, corners = 0;
    for (unsigned i = 0; i < 4; ++i) {
        unsigned ed = 2 * i + 1, cd = (2 * i + 2) & 7u;
        if (neighbors[ed] && ((items[ed] & flags) || (neighbors[ed]->landmarks & lm_flags)) &&
            (neighbors[ed]->altitude_level <= 2) == sea) edges |= 1u << i;
        if (neighbors[cd] && ((items[cd] & flags) || (neighbors[cd]->landmarks & lm_flags)) &&
            (neighbors[cd]->altitude_level <= 2) == sea) corners |= 1u << i;
    }
    return blob_15_lookup(edges, corners);
}
static unsigned rotated_index(int u, int v, unsigned rot)
{
    switch (rot) {
    case 1: return (unsigned)((55 - u) * 56 + v);
    case 2: return (unsigned)((55 - v) * 56 + 55 - u);
    case 3: return (unsigned)(u * 56 + 55 - v);
    default: return (unsigned)(v * 56 + u);
    }
}
typedef struct {
    const uint32_t *rgba;
    unsigned rot;
    int green;
    int glow;
} terrain_overlay;
typedef struct {
    const smac_iso_assets *assets;
    const smac_iso_swatch *land, *shelf, *deep;
    uint32_t fill, edges[4], cursor, hover;
    unsigned col, border_mask, overlay_count;
    terrain_overlay overlays[14], sea_fungus;
    int explored, sight, grid, atlases;
    uint8_t graphics_mode;
    unsigned phase;
    int fungus_glow, borehole_glow;
    int64_t world_u, world_v;
} terrain_paint;
static void add_overlay(terrain_paint *paint, const uint32_t *rgba, unsigned rot, int green, int glow)
{
    if (rgba && paint->overlay_count < sizeof paint->overlays / sizeof paint->overlays[0])
        paint->overlays[paint->overlay_count++] = (terrain_overlay){rgba, rot, green, glow};
}
static uint32_t overlay_pixel(uint32_t color, const terrain_overlay *o, int u, int v, int alpha)
{
    if (!o->rgba) return color;
    uint32_t p = o->rgba[rotated_index(u, v, o->rot)];
    unsigned a = p & 255u;
    if (!a) return color;
    if (o->green) p = mix_rgba(p, 0x74AC4EFFu, 32);
    if (o->glow) p = mix_rgba(p, 0xF160E7FFu, o->glow);
    unsigned value = a * (unsigned)alpha + 127u;
    int m = (int)((value + 1u + ((value + 1u) >> 8)) >> 8);
    return mix_rgba(color, p, m);
}
static void terrain_overlays(terrain_paint *paint, const smac_world *w, const smac_sim_tile *t,
                              int32_t tx, int32_t ty, uint8_t viewer, uint32_t items,
                              const uint8_t *sight_map)
{
    if (!paint->atlases || (!items && !t->rockiness && !(t->landmarks & SMAC_LM_JUNGLE))) return;
    const smac_iso_assets *a = paint->assets;
    const smac_sim_tile *neighbors[8] = {0};
    uint32_t known[8] = {0};
    for (int dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir) {
        int32_t nx, ny;
        if (smac_world_step(w, tx, ty, (smac_dir)dir, &nx, &ny)) continue;
        const smac_sim_tile *nb = smac_world_tile_at_const(w, nx, ny);
        if (!nb || (viewer && !smac_world_tile_visible(w, nx, ny, viewer))) continue;
        neighbors[dir] = nb;
        known[dir] = tile_in_sight(w, sight_map, nx, ny, viewer) ?
                     nb->items : nb->items & KNOWN_TERRAIN_ITEMS;
    }
    int sea = t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
    if (sea && (items & SMAC_ITEM_FUNGUS)) {
        blob_cell b = neighbor_blob(neighbors, known, SMAC_ITEM_FUNGUS, 0, 1);
        paint->sea_fungus = (terrain_overlay){a->sea_fungus[b.cell], b.rot, 0, paint->fungus_glow};
    }
    if (t->rockiness) {
        unsigned rocky = (((tx >> 1) + ty) & 1) ? 2u : 0u;
        if (t->rockiness >= 2) ++rocky;
        add_overlay(paint, a->rocky_overlays[rocky], 0, 0, 0);
    }
    if (items & (SMAC_ITEM_FARM | SMAC_ITEM_ENRICHER)) {
        blob_cell b = neighbor_blob(neighbors, known, SMAC_ITEM_FARM | SMAC_ITEM_ENRICHER, 0, 0);
        add_overlay(paint, a->farm_blobs[b.cell], b.rot, (items & SMAC_ITEM_ENRICHER) != 0, 0);
    }
    if (items & SMAC_ITEM_RIVER) {
        unsigned mask = 0;
        static const unsigned dirs[4] = {SMAC_DIR_SE, SMAC_DIR_SW, SMAC_DIR_NW, SMAC_DIR_NE};
        for (unsigned bit = 0; bit < 4; ++bit) {
            unsigned d = dirs[bit];
            if (neighbors[d] && ((known[d] & SMAC_ITEM_RIVER) ||
                                 neighbors[d]->altitude_level <= 2)) mask |= 1u << bit;
        }
        add_overlay(paint, a->river_masks[mask], 0, 0, 0);
    }
    if (!sea && ((items & SMAC_ITEM_FOREST) || (t->landmarks & SMAC_LM_JUNGLE))) {
        blob_cell b = neighbor_blob(neighbors, known, SMAC_ITEM_FOREST, SMAC_LM_JUNGLE, 0);
        add_overlay(paint, a->forest_blobs[b.cell], b.rot, 0, 0);
    }
    if (items & (SMAC_ITEM_ROAD | SMAC_ITEM_MAGTUBE)) {
        int tube = (items & SMAC_ITEM_MAGTUBE) != 0;
        const uint32_t *const *spokes = tube ? (const uint32_t *const *)a->magtube_spokes :
                                                            (const uint32_t *const *)a->road_spokes;
        uint32_t flags = tube ? SMAC_ITEM_MAGTUBE | SMAC_ITEM_BASE :
                               SMAC_ITEM_ROAD | SMAC_ITEM_MAGTUBE | SMAC_ITEM_BASE;
        add_overlay(paint, spokes[0], 0, 0, 0);
        for (unsigned dir = SMAC_DIR_N; dir < SMAC_DIR_COUNT; ++dir)
            if (known[dir] & flags) add_overlay(paint, spokes[dir == SMAC_DIR_N ? 8 : dir], 0, 0, 0);
    }
    if (!sea && (items & SMAC_ITEM_FUNGUS)) {
        blob_cell b = neighbor_blob(neighbors, known, SMAC_ITEM_FUNGUS, 0, 0);
        add_overlay(paint, a->land_fungus[b.cell], b.rot, 0, paint->fungus_glow);
        if (a->land_fungus[b.cell]) paint->fungus_glow = 0;
    }
}
static terrain_paint terrain_material(const smac_iso_assets *a, const smac_sim_tile *t,
                                       int32_t tx, int32_t ty, int explored, int sight)
{
    enum smac_iso_biome b = pick_biome(t, sight);
    terrain_paint paint = {.assets = a, .land = valid_swatch(a, b),
        .shelf = valid_swatch(a, SMAC_ISO_BIOME_SHELF),
        .deep = valid_swatch(a, SMAC_ISO_BIOME_DEEP_SEA), .fill = fallback[b],
        .col = ((uint32_t)tx * 7u + (uint32_t)ty * 13u) & 3u,
        .explored = explored, .sight = sight,
        .atlases = a && a->has_terrain_atlases && !(a->hd_biome_mask & (1u << b)),
        .world_u = ((int64_t)tx + ty) / 2 * 56,
        .world_v = (-(int64_t)tx + ty) / 2 * 56};
    return paint;
}
static uint8_t water_mix_lut[221], rain_row_lut[256];
static uint16_t rain_alpha_lut[256];
static int terrain_lut_ready;
static void init_terrain_luts(void)
{
    for (unsigned d = 0; d <= 220u; ++d)
        water_mix_lut[d] = (uint8_t)(d * 184u / 220u);
    for (unsigned r = 0; r < 256u; ++r) {
        unsigned scaled = r * 7u, row = scaled / 255u, frac = scaled - row * 255u;
        rain_row_lut[r] = (uint8_t)row;
        rain_alpha_lut[r] = (uint16_t)((frac * 256u + 127u) / 255u);
    }
    terrain_lut_ready = 1;
}
static inline unsigned pulse16(unsigned phase)
{
    phase &= 15u;
    return phase <= 8u ? phase : 16u - phase;
}
static uint32_t terrain_color(const terrain_paint *paint, int u, int v, int u_fp, int v_fp,
                               int contour, int rain, int shade, int *water, int force_land)
{
    /* Map the 55-texel endpoint onto the next 56-texel cell's origin so the
     * noise agrees exactly on shared edges, including cylindrical wrap. */
    static const int8_t wave[8] = {0, 9, 13, 9, 0, -9, -13, -9};
    unsigned wu = (unsigned)paint->world_u + (unsigned)u + (u == 55);
    unsigned wv = (unsigned)paint->world_v + (unsigned)v + (v == 55);
    int cp = contour;
    if (!force_land)
        cp += wave[(wu + paint->phase) & 7u] + wave[(wv + paint->phase) & 7u];
    int hd = paint->graphics_mode >= 1u;
    *water = force_land ? 0 : cp < 960;
    uint32_t color;
    if (*water) {
        int depth = 960 - cp;
        uint32_t shelf = hd ? sample_swatch_bilerp(paint->shelf, fallback[SMAC_ISO_BIOME_SHELF], u_fp, v_fp) :
                              sample_terrain_px(paint->shelf, fallback[SMAC_ISO_BIOME_SHELF], u, v);
        uint32_t deep = hd ? sample_swatch_bilerp(paint->deep, fallback[SMAC_ISO_BIOME_DEEP_SEA], u_fp, v_fp) :
                             sample_terrain_px(paint->deep, fallback[SMAC_ISO_BIOME_DEEP_SEA], u, v);
        deep = (((((deep >> 24) & 255u) * 225u) >> 8) << 24) |
               (((((deep >> 16) & 255u) * 168u) >> 8) << 16) |
               (((((deep >> 8) & 255u) * 226u) >> 8) << 8) | 255u;
        if (hd) {
            deep = lerp_channels(deep, 0x141C54FFu, 104u);
            shelf = lerp_channels(shelf, 0x138F92FFu, 96u);
        }
        color = depth < 220 ? mix_rgba(deep, shelf, water_mix_lut[220 - depth]) : deep;
        if (depth >= 240) {
            uint32_t shade_m = depth >= 1392 ? 224u :
                256u - (((uint32_t)(depth - 240) * 1821u) >> 16);
            color = shade_mul256(color, shade_m);
        }
        if (paint->graphics_mode == 2u) {
            unsigned phase = paint->phase;
            if (depth < 256) {
                unsigned first = pulse16(wu + wv + phase * 3u);
                unsigned second = pulse16(wu * 2u - wv * 3u - phase * 5u);
                unsigned crest = first * second;
                color = lerp_channels(color, 0x88E7D7FFu, (crest * (256u - (unsigned)depth)) >> 9);
            }
            if (contour >= 916 && contour <= 960) {
                unsigned foam = pulse16(wu * 2u + wv + phase);
                unsigned shore = (unsigned)(contour - 916);
                color = lerp_channels(color, 0xC8F6EEFFu, (foam * shore) >> 3);
            }
            if (paint->fungus_glow && !paint->sea_fungus.rgba)
                color = lerp_channels(color, 0xAD54C2FFu, (unsigned)paint->fungus_glow);
        }
        color = overlay_pixel(color, &paint->sea_fungus, u, v, 92);
    } else {
        color = hd ? sample_swatch_bilerp(paint->land, paint->fill, u_fp, v_fp) :
                     sample_terrain_px(paint->land, paint->fill, u, v);
        if (paint->atlases) {
            int row = rain_row_lut[rain];
            const uint32_t *lo = paint->assets->land_swatches[row][paint->col];
            const uint32_t *hi = paint->assets->land_swatches[row < 7 ? row + 1 : row][paint->col];
            size_t idx = (size_t)v * 56 + (unsigned)u;
            if (lo) color = hd ? sample_terrain_bilerp(lo, u_fp, v_fp) : lo[idx] | 255u;
            if (hi && rain_alpha_lut[rain]) {
                uint32_t p = hd ? sample_terrain_bilerp(hi, u_fp, v_fp) : hi[idx];
                color = mix_rgba(color, p, rain_alpha_lut[rain]);
            }
        }
        if (!force_land && cp < 996) color = shade_mul256(color, 196);
        for (unsigned i = 0; i < paint->overlay_count; ++i)
            color = overlay_pixel(color, &paint->overlays[i], u, v, 256);
        color = shade_mul256(color, (uint32_t)shade);
        if (hd) {
            uint32_t hash = wu * 374761393u + wv * 668265263u;
            hash ^= hash >> 13;
            int grain = (int)(hash & 7u) - 3;
            int warmth = (shade - 256) / 8;
            uint32_t r = (uint32_t)max(0, min(255, (int)(color >> 24) + grain + warmth));
            uint32_t g = (uint32_t)max(0, min(255, (int)((color >> 16) & 255u) + grain));
            uint32_t b = (uint32_t)max(0, min(255, (int)((color >> 8) & 255u) + grain - warmth));
            color = (r << 24) | (g << 16) | (b << 8) | 255u;
            if (paint->fungus_glow)
                color = lerp_channels(color, 0xF160E7FFu, (unsigned)paint->fungus_glow);
            if (paint->borehole_glow) {
                int halo = 20 - abs(u - 28) - abs(v - 28);
                if (halo > 0) color = lerp_channels(color, 0xF7A34BFFu,
                                                   (unsigned)(halo * paint->borehole_glow) >> 4);
            }
        }
    }
    return hd || paint->sight ? color : shade_mul256(color, 174);
}
typedef struct { int64_t row, dx, dy; } terrain_plane;
static terrain_plane attribute_plane(point a, point b, point d, int av, int bv, int dv,
                                       int64_t area, int64_t left, int64_t top)
{
    terrain_plane p;
    /* Set up once per triangle. The pixel loop only adds fixed-point planes. */
    p.dx = (((int64_t)bv - av) * (d.y - a.y) - ((int64_t)dv - av) * (b.y - a.y)) * 65536 / area;
    p.dy = (((int64_t)dv - av) * (b.x - a.x) - ((int64_t)bv - av) * (d.x - a.x)) * 65536 / area;
    p.row = (int64_t)av * 65536 + p.dx * (left - a.x) + p.dy * (top - a.y);
    return p;
}
static int terrain_pixel_writable(const canvas *c, size_t idx, int64_t px, int64_t py)
{
    return !c->anim_only || (c->zrow && c->zrow[idx] == c->row &&
        !(c->skip_east_px && px == c->skip_px_x && py == c->skip_px_y));
}
static void draw_tri(const canvas *c, point a, point b, point d,
                      terrain_vertex va, terrain_vertex vb, terrain_vertex vd,
                      int bu, int bv, int du, int dv, const terrain_paint *paint, unsigned edge)
{
    int64_t area = cross(a, b, d.x, d.y);
    if (!area) return;
    if (area < 0) {
        point p = b; b = d; d = p;
        terrain_vertex v = vb; vb = vd; vd = v;
        int t = bu; bu = du; du = t; t = bv; bv = dv; dv = t;
        area = -area;
    }
    int64_t left = max(c->clip_x0 - c->sx, min(a.x, min(b.x, d.x)));
    int64_t right = min(c->clip_x1 - c->sx - 1, max(a.x, max(b.x, d.x)));
    int64_t top = max(c->clip_y0 - c->sy, min(a.y, min(b.y, d.y)));
    int64_t bottom = min(c->clip_y1 - c->sy - 1, max(a.y, max(b.y, d.y)));
    if (left > right || top > bottom) return;
    int64_t wa_row = cross(b, d, left, top), wb_row = cross(d, a, left, top), wd_row = cross(a, b, left, top);
    int64_t ax = b.y - d.y, bx = d.y - a.y, dx = a.y - b.y;
    int64_t ay = d.x - b.x, by = a.x - d.x, dy = b.x - a.x;
    int64_t edge_width = max(abs(b.x - d.x), abs(b.y - d.y));
    int is_hd = paint->graphics_mode >= 1u;
    int is_explored = paint->explored;
    int has_grid = (edge == 0 || edge == 3) && paint->grid;
    int has_border = (paint->border_mask & (1u << edge)) != 0;
    int has_cursor = paint->cursor != 0;
    int has_hover = paint->hover != 0;
    int has_edge_fx = has_grid || has_border || has_cursor || has_hover;
    uint32_t edge_col = has_border ? paint->edges[edge] : 0u;
    int all_sight_255 = is_hd && va.sight_w == 255 && vb.sight_w == 255 && vd.sight_w == 255;
    int all_exp_255 = is_hd && is_explored && va.explored_w == 255 && vb.explored_w == 255 && vd.explored_w == 255;
    int force_land = is_explored && (int)min(va.contour, min(vb.contour, vd.contour)) * 16 - 26 >= 996;
    terrain_plane up = {0}, vp = {0}, cp = {0}, rp = {0}, sp = {0}, ep = {0}, wp = {0};
    if (is_explored) {
        up = attribute_plane(a, b, d, 27 * 256, bu * 256, du * 256, area, left, top);
        vp = attribute_plane(a, b, d, 27 * 256, bv * 256, dv * 256, area, left, top);
        cp = attribute_plane(a, b, d, va.contour * 16, vb.contour * 16, vd.contour * 16, area, left, top);
        rp = attribute_plane(a, b, d, va.rain, vb.rain, vd.rain, area, left, top);
        sp = attribute_plane(a, b, d, va.shade, vb.shade, vd.shade, area, left, top);
    }
    if (is_hd) {
        if (!all_exp_255) ep = attribute_plane(a, b, d, va.explored_w, vb.explored_w, vd.explored_w, area, left, top);
        if (!all_sight_255) wp = attribute_plane(a, b, d, va.sight_w, vb.sight_w, vd.sight_w, area, left, top);
    }
    for (int64_t y = top; y <= bottom; ++y) {
        int64_t x_lo = 0, x_hi = right - left;
        const int64_t starts[3] = {wa_row, wb_row, wd_row};
        const int64_t steps[3] = {ax, bx, dx};
        for (unsigned e = 0; e < 3u && x_lo <= x_hi; ++e) {
            int64_t start = starts[e], step = steps[e];
            if (step == 0) {
                if (start < 0) x_hi = -1;
            } else if (step > 0 && start < 0) {
                uint64_t magnitude = (uint64_t)(-(start + 1)) + 1u;
                uint64_t need = magnitude / (uint64_t)step + (magnitude % (uint64_t)step != 0u);
                if (need > (uint64_t)x_hi) x_hi = -1;
                else if (need > (uint64_t)x_lo) x_lo = (int64_t)need;
            } else if (step < 0) {
                if (start < 0) x_hi = -1;
                else {
                    uint64_t magnitude = (uint64_t)(-(step + 1)) + 1u;
                    uint64_t lim = (uint64_t)start / magnitude;
                    if (lim < (uint64_t)x_hi) x_hi = (int64_t)lim;
                }
            }
        }
        int64_t u = up.row, v = vp.row, contour = cp.row, rain = rp.row, shade = sp.row;
        int64_t explored = ep.row, sight = wp.row;
        size_t idx = (size_t)(c->sy + y) * c->vw + (size_t)(c->sx + left);
        int64_t dash_rem = ((int64_t)c->tile_tx * (c->tw / 2) + left +
                            (int64_t)c->tile_ty * (c->th / 2) + y) % 6;
        if (dash_rem < 0) dash_rem += 6;
        unsigned dash = (unsigned)dash_rem;
        if (x_lo <= x_hi) {
            idx += (size_t)x_lo;
            dash = (dash + (unsigned)(x_lo % 6)) % 6u;
            u += x_lo * up.dx; v += x_lo * vp.dx; contour += x_lo * cp.dx;
            rain += x_lo * rp.dx; shade += x_lo * sp.dx;
            if (!all_exp_255) explored += x_lo * ep.dx;
            if (!all_sight_255) sight += x_lo * wp.dx;
            int64_t wa = wa_row + x_lo * ax;
            for (int64_t x = left + x_lo; x <= left + x_hi; ++x, ++idx) {
                if (terrain_pixel_writable(c, idx, c->sx + x, c->sy + y)) {
                    int outer = wa < edge_width, water = 0;
                    uint32_t color = SHROUD;
                    if (is_explored) {
                        int tu = (int)max(0, min(55, (u + 8388608) >> 24));
                        int tv = (int)max(0, min(55, (v + 8388608) >> 24));
                        color = terrain_color(paint, tu, tv, (int)(u >> 16), (int)(v >> 16), (int)((contour + 32768) >> 16),
                            (int)max(0, min(255, (rain + 32768) >> 16)),
                            (int)max(196, min(316, (shade + 32768) >> 16)), &water, force_land);
                        if (is_hd && !all_sight_255) {
                            int sw = (int)max(0, min(255, (sight + 32768) >> 16));
                            if (sw < 255) {
                                unsigned gray = ((color >> 24) * 77u + ((color >> 16) & 255u) * 150u +
                                                 ((color >> 8) & 255u) * 29u) >> 8;
                                uint32_t slate = ((gray * 3u / 5u) << 24) | ((gray * 3u / 4u) << 16) |
                                                 (min(255u, gray + 32u) << 8) | 255u;
                                color = mix_rgba(color, slate, (255 - sw) * 3 / 4);
                            }
                        }
                        if (outer && has_edge_fx) {
                            if (has_grid) color = mix_rgba(color, 0x04080EFFu, water ? 14 : 44);
                            if (has_border) {
                                if (dash < 3) color = edge_col;
                                else if (dash == 3) color = mix_rgba(color, 0x04080EFFu, 112);
                            }
                        }
                    } else if (outer && has_edge_fx && has_grid) color = SHROUD_GRID;
                    if (is_hd) {
                        if (!all_exp_255) {
                            int ew = is_explored ? (int)max(0, min(255, (explored + 32768) >> 16)) : 0;
                            if (ew < 255) {
                                uint32_t h = (uint32_t)(c->sx + x) * 374761393u + (uint32_t)(c->sy + y) * 668265263u;
                                h ^= h >> 13; h *= 1274126177u; h ^= h >> 16;
                                uint32_t shroud = (h & 1023u) == 0u ? 0x7987B5FFu : HD_SHROUD;
                                color = mix_rgba(shroud, color, ew + (ew >> 7));
                            }
                        }
                        if (has_border && is_explored &&
                            wa >= edge_width && wa < edge_width * 2)
                            color = mix_rgba(color, edge_col, 48);
                    }
                    if (outer && has_edge_fx) {
                        if (has_cursor) color = paint->cursor;
                        if (has_hover) color = mix_rgba(color, paint->hover, 115);
                    }
                    c->fb[idx] = color;
                    if (!c->anim_only && c->write_zrow) c->zrow[idx] = c->row;
                }
                wa += ax;
                if (++dash == 6u) dash = 0u;
                u += up.dx; v += vp.dx; contour += cp.dx; rain += rp.dx; shade += sp.dx;
                if (!all_exp_255) explored += ep.dx;
                if (!all_sight_255) sight += wp.dx;
        }
        }
        wa_row += ay; wb_row += by; wd_row += dy;
        up.row += up.dy; vp.row += vp.dy; cp.row += cp.dy; rp.row += rp.dy; sp.row += sp.dy;
        if (!all_exp_255) ep.row += ep.dy;
        if (!all_sight_255) wp.row += wp.dy;
    }
}
void smac_iso_draw_tile_preview(const smac_world *w, smac_iso_assets *assets,
                                int32_t tx, int32_t ty, uint8_t viewer_faction,
                                uint32_t *fb, unsigned vw, unsigned vh,
                                int32_t cx, int32_t cy, int32_t hw, int32_t hh)
{
    if (!w || !fb || !vw || !vh || hw < 4 || hh < 4) return;
    if (!terrain_lut_ready) init_terrain_luts();
    const smac_sim_tile *t = smac_world_tile_at_const(w, tx, ty);
    if (!t || (viewer_faction && !smac_world_tile_visible(w, tx, ty, viewer_faction))) return;
    int sight = !viewer_faction || smac_world_tile_in_sight(w, tx, ty, viewer_faction);
    terrain_paint paint = terrain_material(assets, t, tx, ty, 1, sight);
    uint32_t items = sight ? t->items : t->items & KNOWN_TERRAIN_ITEMS;
    terrain_overlays(&paint, w, t, tx, ty, viewer_faction, items, NULL);
    for (int64_t dy = max(-hh, -(int64_t)cy); dy <= min(hh, (int64_t)vh - cy - 1); ++dy) {
        int64_t span = hw - llabs(dy) * hw / hh;
        for (int64_t dx = max(-span, -(int64_t)cx); dx <= min(span, (int64_t)vw - cx - 1); ++dx) {
            int u = (int)max(0, min(55, 27 + dx * 55 / (2 * (int64_t)hw) + dy * 55 / (2 * (int64_t)hh)));
            int v = (int)max(0, min(55, 27 - dx * 55 / (2 * (int64_t)hw) + dy * 55 / (2 * (int64_t)hh)));
            int water;
            uint32_t col = terrain_color(&paint, u, v, u * 256, v * 256, tile_contour_val(t) * 16, tile_rain(t), 256, &water, 0);
            if (llabs(dx) >= span - 1 || llabs(dy) == hh) col = shade_mul256(col, 196);
            fb[(size_t)(cy + dy) * vw + (size_t)(cx + dx)] = col;
        }
    }
}
static void improvement_pixel(const canvas *c, const point m[4], int x, int y, uint32_t color) {
    int64_t px = c->sx + x, py = c->cy + y;
    if (px < c->clip_x0 || px >= c->clip_x1 || py < c->clip_y0 || py >= c->clip_y1 ||
        !point_in_mesh(m, x, py - c->sy)) return;
    size_t idx = (size_t)py * c->vw + (size_t)px;
    if (!terrain_pixel_writable(c, idx, px, py)) return;
    c->fb[idx] = color;
    if (!c->anim_only && c->write_zrow) c->zrow[idx] = c->row;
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
                                !tile_in_sight(w, c->sight_map, nx, ny, viewer_faction)))) continue;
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
    if (c->anim_enabled && c->anim_tick > 0 && (items & SMAC_ITEM_MONOLITH) &&
        (!assets || !assets->ter_sprites[SMAC_TER_MONOLITH].rgba))
        light = light * (94 + (int)((c->anim_tick / 4u) & 7u) * 2) / 100;
    if (assets && assets->has_terrain_atlases)
        items &= ~(SMAC_ITEM_RIVER | SMAC_ITEM_ROAD | SMAC_ITEM_FOREST |
                   SMAC_ITEM_FARM | SMAC_ITEM_ENRICHER);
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
            if (c->graphics_mode >= 1u) {
                if (dst_w != sp->w || dst_h != sp->h) {
                    uint64_t xf = (uint64_t)ix * (sp->w - 1u) * 256u / max(1u, dst_w - 1u);
                    uint64_t yf = (uint64_t)iy * (sp->h - 1u) * 256u / max(1u, dst_h - 1u);
                    unsigned x0 = (unsigned)(xf >> 8), y0 = (unsigned)(yf >> 8);
                    unsigned x1 = min(x0 + 1u, (unsigned)sp->w - 1u), y1 = min(y0 + 1u, (unsigned)sp->h - 1u);
                    unsigned fx = (unsigned)xf & 255u, fy = (unsigned)yf & 255u;
                    uint32_t samples[4] = {sp->rgba[(size_t)y0 * sp->w + x0], sp->rgba[(size_t)y0 * sp->w + x1],
                                           sp->rgba[(size_t)y1 * sp->w + x0], sp->rgba[(size_t)y1 * sp->w + x1]};
                    unsigned weights[4] = {(256u-fx)*(256u-fy), fx*(256u-fy), (256u-fx)*fy, fx*fy};
                    uint64_t alpha = 0, red = 0, green = 0, blue = 0;
                    for (unsigned i = 0; i < 4u; ++i) {
                        uint64_t w = (uint64_t)weights[i] * (samples[i] & 255u);
                        alpha += w; red += w * (samples[i] >> 24);
                        green += w * ((samples[i] >> 16) & 255u); blue += w * ((samples[i] >> 8) & 255u);
                    }
                    rgba = alpha ? (uint32_t)(red / alpha) << 24 | (uint32_t)(green / alpha) << 16 |
                                   (uint32_t)(blue / alpha) << 8 | (uint32_t)((alpha + 32768u) >> 16) : 0u;
                }
                unsigned alpha = rgba & 255u;
                if (alpha) {
                    uint32_t lit = light == 100 ? rgba : shade_rgb(rgba, light, 100);
                    c->fb[fb_idx] = blend_rgba_alpha(c->fb[fb_idx], lit, alpha);
                }
            } else if ((rgba & 255u) >= 128u)
                c->fb[fb_idx] = light == 100 ? (rgba | 255u) : shade_rgb(rgba, light, 100);
        }
    }
}
static void draw_tile_objects(const canvas *c, const smac_iso_assets *assets,
                              const smac_sim_tile *t, uint32_t items, int light) {
    if (!assets) return;
    if (c->anim_enabled && c->anim_tick > 0 && (items & SMAC_ITEM_MONOLITH))
        light = light * (94 + (int)((c->anim_tick / 4u) & 7u) * 2) / 100;
    int sea = t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
    for (size_t i = 0; i < sizeof tile_objects / sizeof tile_objects[0]; ++i) {
        if (!(items & tile_objects[i].flag)) continue;
        enum smac_iso_ter_sprite slot = sea ? tile_objects[i].sea : tile_objects[i].land;
        if (slot != SMAC_TER_COUNT && assets->ter_sprites[slot].rgba)
            blit_world_sprite(c, &assets->ter_sprites[slot], light);
    }
}
static const smac_sim_proto *unit_proto(const smac_world *w, const smac_sim_unit *u)
{
    return u->proto_id < w->proto_count ? &w->protos[u->proto_id] : NULL;
}

static unsigned model_slot(const smac_sim_proto *p, uint8_t faction_id) {
    if (p && p->plan == 8) return SMAC_ISO_MODEL_COLONY;
    if (p && p->plan == 9) return SMAC_ISO_MODEL_FORMER;
    if (!faction_id || (p && p->is_psi_weapon)) return SMAC_ISO_MODEL_NATIVE;
    if (p && p->triad == 2) return SMAC_ISO_MODEL_AIR;
    if (p && p->triad == 1) return SMAC_ISO_MODEL_FOIL;
    return p && p->speed >= 2 ? SMAC_ISO_MODEL_ROVER : SMAC_ISO_MODEL_INFANTRY;
}

static unsigned chassis_cvr_slot(const smac_world *w, const smac_sim_proto *p, uint8_t faction_id)
{
    unsigned triad = p ? p->triad : 0u;
    if (!faction_id || (p && p->is_psi_weapon))
        return triad == 1u ? 13u : triad == 2u ? 14u : 12u;
    if (!p) return 0u;
    if (p->plan == 8u) return 10u;
    if (p->plan == 9u) return 9u;
    if (p->plan == 11u) return 11u;

    /* Standard #CHASSIS indices also identify chassis in worlds without rules. */
    enum { HOVERTANK = 2, CRUISER = 4, COPTER = 6, GRAVSHIP = 7, MISSILE = 8 };
    if (triad == 2u) {
        const smac_rules *r = w ? w->rules : NULL;
        const smac_chassis *ch = r && r->chassis && p->chassis_id < r->chassis_count ?
            &r->chassis[p->chassis_id] : NULL;
        if (ch ? ch->missile : p->chassis_id == MISSILE) return 18u;
        if (ch ? ch->range == 1 : p->chassis_id == COPTER) return 6u;
        if (ch ? ch->range == 0 : p->chassis_id == GRAVSHIP) return 7u;
        return 5u;
    }
    if (triad == 1u) return p->chassis_id == CRUISER ? 4u : 3u;
    if (p->chassis_id == HOVERTANK) return 2u;
    return p->speed >= 2u ? 1u : 0u;
}

typedef struct {
    const smac_cvr *cvr;
    uint64_t key;
} proto_voxel_chassis;

static proto_voxel_chassis select_voxel_chassis(const smac_world *w, const smac_iso_assets *a,
                                               const smac_sim_proto *p, uint8_t faction_id)
{
    if (a) {
        unsigned slot = chassis_cvr_slot(w, p, faction_id);
        if (a->has_chassis_cvr[slot])
            return (proto_voxel_chassis){&a->chassis_cvrs[slot],
                                        SMAC_ISO_COMPOSITE_KEY_BIT | ((uint64_t)slot << 16)};
        slot = model_slot(p, faction_id);
        if (a->has_model[slot])
            return (proto_voxel_chassis){&a->models[slot], slot + 1u};
    }
    return (proto_voxel_chassis){0};
}

static uint64_t proto_voxel_key(const smac_iso_assets *a, const smac_sim_proto *p, uint64_t key)
{
    if (!(key & SMAC_ISO_COMPOSITE_KEY_BIT) || !p)
        return key;

    unsigned weapon = 0, special = 0;
    if (!p->is_psi_weapon && p->plan < 7u && p->weapon_id < 15u &&
        a->has_weapon_cvr[p->weapon_id])
        weapon = p->weapon_id + 1u;
    else if ((p->ability_flags & SMAC_ABIL_AAA) && a->has_weapon_cvr[15])
        weapon = 16u;

    static const uint32_t special_abilities[SMAC_ISO_SPECIAL_CVR_COUNT] = {
        SMAC_ABIL_DROP_PODS, SMAC_ABIL_ANTIGRAV, SMAC_ABIL_AIR_SUPERIORITY,
        SMAC_ABIL_CARRIER_DECK, SMAC_ABIL_COMM_JAMMER, SMAC_ABIL_FUNGICIDE_TANKS,
        SMAC_ABIL_HEAVY_TRANSPORT, SMAC_ABIL_SLOW_UNIT | SMAC_ABIL_SOPORIFIC
    };
    for (unsigned i = 0; i < SMAC_ISO_SPECIAL_CVR_COUNT; ++i) {
        if ((p->ability_flags & special_abilities[i]) && a->has_special_cvr[i]) {
            special = i + 1u;
            break;
        }
    }
    return key | ((uint64_t)weapon << 8) | special;
}

static uint16_t unit_sprite_width(int32_t tw)
{
    return (uint16_t)max(32, min(96, (int64_t)tw * 3 / 4));
}

static uint32_t unit_voxel_frame(const smac_cvr *cvr, const smac_sim_unit *u, uint32_t tick)
{
    return cvr && cvr->frame_count > 1u && tick > 0u ?
        (tick / 6u + u->id) % cvr->frame_count : 0u;
}

static int32_t wrap_delta_x(int32_t dx, int32_t axis_x)
{
    if (axis_x >= 2) {
        dx %= axis_x;
        if (dx > axis_x / 2) dx -= axis_x;
        else if (dx < -axis_x / 2) dx += axis_x;
    }
    return dx;
}

void smac_iso_set_unit_facing(smac_iso_assets *a, uint32_t unit_id,
                              int32_t from_x, int32_t from_y, int32_t to_x, int32_t to_y)
{
    if (!a) return;
    smac_iso_unit_facing *f = &a->unit_facings[unit_id & 255u];
    int64_t dx = (int64_t)to_x - from_x, dy = (int64_t)to_y - from_y;
    if (a->facing_axis_x >= 2) dx %= a->facing_axis_x;
    if (dx >= INT32_MIN && dx <= INT32_MAX)
        dx = wrap_delta_x((int32_t)dx, a->facing_axis_x);
    uint8_t direction = f->used && f->unit_id == unit_id ? f->facing : 1u;
    if (dx || dy) {
        if (dx == 0) direction = dy < 0 ? 0u : 4u;
        else if (dy == 0) direction = dx > 0 ? 2u : 6u;
        else direction = dy < 0 ? (dx > 0 ? 1u : 7u) : (dx > 0 ? 3u : 5u);
    }
    f->unit_id = unit_id;
    f->facing = direction;
    f->used = 1u;
    f->last_x = INT16_MIN;
    f->last_y = INT16_MIN;
}

uint8_t smac_iso_get_unit_facing(smac_iso_assets *a, const smac_sim_unit *u)
{
    if (!a || !u) return 1u;
    smac_iso_unit_facing *f = &a->unit_facings[u->id & 255u];
    if (!f->used || f->unit_id != u->id) {
        smac_iso_set_unit_facing(a, u->id, u->x, u->y, u->x, u->y);
    } else if (f->last_x != INT16_MIN &&
               (f->last_x != u->x || f->last_y != u->y)) {
        int32_t dx = wrap_delta_x((int32_t)u->x - f->last_x, a->facing_axis_x);
        smac_iso_set_unit_facing(a, u->id, (int32_t)u->x - dx, f->last_y, u->x, u->y);
    }
    if (f->last_x == INT16_MIN && f->last_y == INT16_MIN) {
        f->last_x = u->x;
        f->last_y = u->y;
    }
    return f->facing;
}

const smac_voxel_sprite *smac_iso_resolve_proto_voxel_ex(
    const smac_world *w, smac_iso_assets *a, smac_voxel_cache *cache,
    const smac_sim_proto *p, uint8_t faction_id, uint32_t frame_idx,
    uint8_t facing_octant, uint32_t faction_rgb, uint16_t uw, uint16_t uh,
    int allow_bake, uint8_t quality)
{
    quality = quality ? 1u : 0u;
    proto_voxel_chassis chassis = select_voxel_chassis(w, a, p, faction_id);
    if (!cache || !chassis.cvr)
        return NULL;
    uint64_t key = proto_voxel_key(a, p, chassis.key);
    if (!allow_bake || a->voxel_bake_budget) {
        const smac_voxel_sprite *sprite =
            smac_voxel_cache_peek_ex(cache, key, frame_idx, facing_octant, faction_rgb, uw, uh, quality);
        if (sprite)
            return sprite;
        if (!allow_bake || a->voxel_bakes_this_frame >= a->voxel_bake_budget) {
            if (allow_bake)
                a->voxel_bake_deferred = 1u;
            return frame_idx > 0u ?
                smac_voxel_cache_peek_ex(cache, key, 0u, facing_octant, faction_rgb, uw, uh, quality) : NULL;
        }
        ++a->voxel_bakes_this_frame;
    }

    if (!(key & SMAC_ISO_COMPOSITE_KEY_BIT))
        return smac_voxel_cache_get_ex(cache, key, chassis.cvr, frame_idx, facing_octant,
                                       faction_rgb, uw, uh, quality);

    smac_voxel_part parts[3] = {{.cvr = chassis.cvr}};
    size_t count = 1;
    unsigned weapon = (unsigned)((key >> 8) & 0xffu);
    unsigned special = (unsigned)(key & 0xffu);
    if (weapon) {
        parts[count++] = (smac_voxel_part){
            .cvr = &a->weapon_cvrs[weapon - 1u], .hardpoint_hint = "gun", .offset = {0, 0, 8}
        };
    }
    if (special) {
        parts[count++] = (smac_voxel_part){
            .cvr = &a->special_cvrs[special - 1u], .hardpoint_hint = "pod", .offset = {0, -6, 6}
        };
    }
    return smac_voxel_cache_get_composite_ex(cache, key, parts, count, frame_idx, facing_octant,
                                            faction_rgb, uw, uh, quality);
}

const smac_voxel_sprite *smac_iso_resolve_proto_voxel(
    const smac_world *w, smac_iso_assets *a, smac_voxel_cache *cache,
    const smac_sim_proto *p, uint8_t faction_id, uint32_t frame_idx,
    uint8_t facing_octant, uint32_t faction_rgb, uint16_t uw, uint16_t uh, int allow_bake)
{
    return smac_iso_resolve_proto_voxel_ex(w, a, cache, p, faction_id, frame_idx,
                                          facing_octant, faction_rgb, uw, uh, allow_bake, 0u);
}

static void draw_contact_shadow(const canvas *c, int cx, int cy, int rx, int ry, unsigned strength)
{
    if (rx <= 0 || ry <= 0) return;
    for (int y = -ry; y <= ry; ++y) for (int x = -rx; x <= rx; ++x) {
        int64_t d = (int64_t)x * x * ry * ry + (int64_t)y * y * rx * rx;
        int64_t limit = (int64_t)rx * rx * ry * ry;
        if (d >= limit) continue;
        int64_t px = c->sx + cx + x, py = c->sy + cy + y;
        if (px < c->clip_x0 || px >= c->clip_x1 || py < c->clip_y0 || py >= c->clip_y1 ||
            px < 0 || px >= c->vw || py < 0 || py >= c->vh) continue;
        size_t i = (size_t)py * c->vw + (size_t)px;
        if (c->zrow && c->pass == OBJECTS && c->zrow[i] > c->row) continue;
        unsigned alpha = (unsigned)((uint64_t)strength * (uint64_t)(limit - d) / (uint64_t)limit);
        c->fb[i] = blend_rgba_alpha(c->fb[i], 0x090D20FFu, min(alpha, 255u));
    }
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
        if (c->graphics_mode >= 1u)
            draw_contact_shadow(c, 0, 4, c->tw * 24 / 80, c->th * 12 / 40, 96u);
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
        if (b->faction_id == (viewer_faction ? viewer_faction : w->active_faction)) {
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
        int64_t pop_w = (int64_t)pop_text_w + 4, badge_h = (int64_t)line_h + 2;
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
    const smac_sim_proto *p = unit_proto(w, u);
    proto_voxel_chassis chassis = select_voxel_chassis(w, a, p, u->faction_id);
    if (c->pass == OBJECTS && chassis.cvr && chassis.cvr->frame_count > 1u)
        a->last_frame_has_unit_anim = 1u;
    uint32_t color = smac_iso_faction_color_ex(a, u->faction_id, SMAC_ISO_COLOR_VEHICLE);
    uint16_t uw = unit_sprite_width(c->voxel_tw);
    uint16_t uh = (uint16_t)(uw * 3u / 4u);
    uint32_t frame_idx = unit_voxel_frame(chassis.cvr, u, c->anim_tick);
    uint8_t facing = c->graphics_mode >= 1u ? smac_iso_get_unit_facing(a, u) : 1u;
    const smac_voxel_sprite *s = chassis.cvr ?
        smac_iso_resolve_proto_voxel_ex(w, a, &a->voxel_cache, p, u->faction_id, frame_idx,
                                        facing, color, uw, uh, 1, c->graphics_mode >= 1u ? 1u : 0u) : NULL;
    int offset = b ? -3 : 4;
    if (c->graphics_mode >= 1u && p) {
        int bob = (int)pulse16(c->anim_tick / 4u) - 4;
        if (p->triad == 2u) offset += -10 + bob / 2;
        else if (p->triad == 1u) offset += bob / 4;
    }
    if (c->graphics_mode >= 1u && !hud)
        draw_contact_shadow(c, 0, b ? -3 : 4, c->tw * (p && p->triad == 2u ? 18 : 14) / 80,
                            c->th * (p && p->triad == 2u ? 8 : 6) / 40,
                            p && p->triad == 2u ? 55u : 80u);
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
                if (px & 255u) {
                    int dx = x - s->anchor_x, dy = y - s->anchor_y + offset;
                    if (c->graphics_mode >= 1u) {
                        int64_t sx = c->sx + dx, sy = c->sy + dy;
                        if (sx >= c->clip_x0 && sx < c->clip_x1 && sy >= c->clip_y0 && sy < c->clip_y1 &&
                            sx >= 0 && sx < c->vw && sy >= 0 && sy < c->vh) {
                            size_t i = (size_t)sy * c->vw + (size_t)sx;
                            if (!c->zrow || c->pass != OBJECTS || c->zrow[i] <= c->row)
                                c->fb[i] = blend_rgba_alpha(c->fb[i], px, px & 255u);
                        }
                    } else pixel(c, dx, dy, px);
                }
            }
    } else {
        diamond(c, 0, 0, 7, 5, 0x18202DFFu);
        diamond(c, 0, 0, 5, 4, color << 8 | 255u);
    }
}
void smac_iso_draw_unit_at(const smac_world *w, smac_iso_assets *assets,
                           const smac_iso_camera *cam, const smac_sim_unit *u,
                           uint32_t *fb, unsigned vw, unsigned vh,
                           int32_t sx, int32_t sy, int32_t clip_max_y,
                           int32_t depth_row)
{
    if (!w || !cam || !u || !fb || !vw || !vh || clip_max_y <= 0) return;
    if ((unsigned)clip_max_y > vh) clip_max_y = (int32_t)vh;
    canvas c = {
        .fb = fb, .vw = vw, .vh = (unsigned)clip_max_y,
        .sx = sx, .sy = sy, .cy = sy, .pass = OBJECTS,
    };
    if (camera_params(cam, &c)) return;
    c.vh = c.map_vh = c.render_vh;
    if (assets && assets->zrow_active && assets->zrow_vw == vw && assets->zrow_vh <= vh) {
        /* This canvas only reads terrain depth during OBJECTS and HUD. */
        c.zrow = (int32_t *)assets->zrow_active;
        if (assets->zrow_vh < c.vh) c.vh = assets->zrow_vh;
        c.clip_y1 = c.vh;
        c.row = depth_row;
    }
    draw_base_and_units(&c, w, assets, NULL, u, 0, 0);
    c.pass = HUD;
    if (!c.zrow || (assets && sx >= 0 && (unsigned)sx < vw && sy >= 0 &&
                    (unsigned)sy < c.vh && (unsigned)sy < assets->zrow_vh &&
                    c.zrow[(size_t)sy * vw + (size_t)sx] <= depth_row))
        draw_base_and_units(&c, w, assets, NULL, u, 0, 1);
}

static int8_t tile_known_owner(const smac_world *w, int32_t x, int32_t y, uint8_t viewer_faction,
                               const uint8_t *sight_map)
{
    const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
    if (!t || t->owner <= 0) return -1;
    if (!viewer_faction) return t->owner;
    if (!smac_world_tile_visible(w, x, y, viewer_faction)) return -1;
    if (t->owner == (int8_t)viewer_faction || tile_in_sight(w, sight_map, x, y, viewer_faction))
        return t->owner;
    return -1;
}

static int reserve_world_scratch(smac_iso_assets *assets, size_t count, size_t tile_count)
{
    if (count > assets->zrow_cap) {
        assets->zrow_active = NULL;
        int32_t *nb = realloc(assets->zrow_scratch, count * sizeof *nb);
        if (!nb) return -1;
        assets->zrow_scratch = nb;
        assets->zrow_cap = count;
    }
    if (tile_count > assets->tile_cap) {
        assets->entity_grid_valid = 0;
        int32_t *nb_base = realloc(assets->tile_base_scratch, tile_count * sizeof *nb_base);
        if (!nb_base) return -1;
        assets->tile_base_scratch = nb_base;
        int32_t *nb_unit = realloc(assets->tile_unit_scratch, tile_count * sizeof *nb_unit);
        if (!nb_unit) return -1;
        assets->tile_unit_scratch = nb_unit;
        assets->tile_cap = tile_count;
    }
    return 0;
}

static uint64_t mix64(uint64_t h, uint64_t v)
{
    h ^= v;
    h *= UINT64_C(0x100000001b3);
    return h ^ (h >> 32);
}

static int32_t unit_sub_detect_radius(const smac_world *w, const smac_sim_unit *u, int32_t sight)
{
    if (u->transport_id) return 0;
    if (sight > 1 && (smac_sim_unit_abilities(w, u) &
                      (SMAC_ABIL_DEEP_RADAR | SMAC_ABIL_SUBMARINE | SMAC_ABIL_CLOAKING)))
        return sight;
    return 1;
}

static uint64_t compute_terrain_world_hash(const smac_world *w, uint8_t viewer_faction)
{
    uint64_t h = UINT64_C(14695981039346656037);
#define MIX(v) (h = mix64(h, (uint64_t)(v)))
    MIX(w->axis_x); MIX(w->axis_y); MIX(w->tile_count); MIX(viewer_faction);
    for (size_t i = 0; i < w->tile_count; ++i) {
        const smac_sim_tile *t = &w->tiles[i];
        uint64_t w0 = (uint64_t)t->altitude_level | ((uint64_t)t->contour << 8) |
            ((uint64_t)t->rainfall_raw << 16) | ((uint64_t)t->rockiness << 24) |
            ((uint64_t)t->sav_climate << 32) | ((uint64_t)(uint8_t)t->owner << 40) |
            ((uint64_t)t->visibility_mask << 48);
        uint64_t w1 = (uint64_t)t->items | ((uint64_t)t->landmarks << 32);
        MIX(w0); MIX(w1);
    }
    if (viewer_faction) {
        for (size_t i = 0; i < w->base_count; ++i) {
            const smac_sim_base *b = &w->bases[i];
            if (!b->alive || b->faction_id != viewer_faction) continue;
            MIX((uint64_t)(uint32_t)b->x | ((uint64_t)(uint32_t)b->y << 32));
            MIX(b->facilities_mask[0]); MIX(b->facilities_mask[1]);
            MIX(smac_sim_base_has_facility_named(w, b, "Geosynchronous Survey Pod"));
        }
        for (size_t i = 0; i < w->unit_count; ++i) {
            const smac_sim_unit *u = &w->units[i];
            if (!u->alive || u->faction_id != viewer_faction) continue;
            MIX((uint64_t)(uint32_t)u->x | ((uint64_t)(uint32_t)u->y << 32));
            MIX(u->proto_id);
            int32_t sight = smac_sim_unit_sight_radius(w, u);
            MIX(sight); MIX(unit_sub_detect_radius(w, u, sight));
        }
    }
#undef MIX
    return h;
}
uint64_t smac_iso_world_terrain_hash(const smac_world *w, uint8_t viewer_faction)
{
    return compute_terrain_world_hash(w, viewer_faction);
}
static int reserve_terrain_cache(smac_iso_assets *assets, size_t count)
{
    if (count > assets->terrain_fb_cap) {
        uint32_t *fb = realloc(assets->terrain_fb, count * sizeof *fb);
        if (!fb) return -1;
        assets->terrain_fb = fb;
        assets->terrain_cache_valid = 0;
        assets->zrow_active = NULL;
        int32_t *zrow = realloc(assets->terrain_zrow, count * sizeof *zrow);
        if (!zrow) return -1;
        assets->terrain_zrow = zrow;
        assets->terrain_fb_cap = count;
    }
    return 0;
}
static int prepare_tile_vtx_cache(const smac_world *w, smac_iso_assets *assets,
                                  uint8_t viewer, int elev, uint64_t whash, uint8_t graphics_mode)
{
    if (assets->vtx_graphics_mode != graphics_mode) assets->vtx_cache_valid = 0;
    if (!w->tile_count) return 0;
    if (w->tile_count > SIZE_MAX / sizeof *assets->tile_vtx_cache) return -1;
    if (w->tile_count > assets->tile_vtx_cap) {
        smac_iso_tile_vtx *v = realloc(assets->tile_vtx_cache, w->tile_count * sizeof *v);
        if (!v) return -1;
        memset(v + assets->tile_vtx_cap, 0, (w->tile_count - assets->tile_vtx_cap) * sizeof *v);
        assets->tile_vtx_cache = v;
        assets->tile_vtx_cap = w->tile_count;
        assets->vtx_cache_valid = 0;
    }
    if (assets->vtx_cache_valid && assets->vtx_world_hash == whash &&
        assets->vtx_viewer == viewer && assets->vtx_elev == (uint16_t)elev &&
        assets->vtx_gen != 0) return 0;
    if (++assets->vtx_gen == 0) {
        assets->vtx_gen = 1u;
        memset(assets->tile_vtx_cache, 0, assets->tile_vtx_cap * sizeof *assets->tile_vtx_cache);
    }
    assets->vtx_world_hash = whash; assets->vtx_viewer = viewer;
    assets->vtx_elev = (uint16_t)elev; assets->vtx_graphics_mode = graphics_mode; assets->vtx_cache_valid = 1u;
    return 0;
}
static const smac_iso_tile_vtx *get_tile_vtx(const smac_world *w, smac_iso_assets *assets,
                                             size_t tile, int32_t tx, int32_t ty, uint8_t viewer,
                                             const canvas *c)
{
    if (!assets || !assets->tile_vtx_cache || !assets->vtx_gen || tile >= assets->tile_vtx_cap) return NULL;
    smac_iso_tile_vtx *v = &assets->tile_vtx_cache[tile];
    if (v->gen == assets->vtx_gen) return v;
    const smac_sim_tile *t = &w->tiles[tile];
    int h[4];
    tile_corner_elevations(w, viewer, tx, ty, c->elev, h);
    for (int k = 0; k < 4; ++k) v->h[k] = (int16_t)h[k];
    v->explored = (uint8_t)(!viewer || smac_world_tile_visible(w, tx, ty, viewer));
    v->sight = (uint8_t)(v->explored && tile_in_sight(w, c->sight_map, tx, ty, viewer));
    if (v->explored) {
        for (int k = 0; k < 4; ++k) {
            terrain_vertex a = corner_vertex(w, viewer, t, tx, ty, k, c->graphics_mode,
                                             v->sight, c->sight_map);
            v->vc_contour[k] = (int16_t)a.contour; v->vc_rain[k] = (int16_t)a.rain; v->vc_shade[k] = (int16_t)a.shade;
            v->vc_explored_w[k] = (uint8_t)a.explored_w; v->vc_sight_w[k] = (uint8_t)a.sight_w;
        }
        terrain_vertex a = center_vertex(w, viewer, t, tx, ty, c->graphics_mode, v->sight);
        v->center_contour = (int16_t)a.contour; v->center_rain = (int16_t)a.rain; v->center_shade = (int16_t)a.shade;
        v->explored_w = (uint8_t)a.explored_w; v->sight_w = (uint8_t)a.sight_w;
    }
    v->gen = assets->vtx_gen;
    return v;
}
static void draw_terrain_tile(const smac_world *w, const smac_iso_assets *assets,
                              const smac_iso_camera *cam, canvas *c, uint8_t viewer_faction,
                              size_t tile, int32_t tx, int32_t ty, const point p[4],
                              const smac_iso_tile_vtx *vtx, int32_t cursor_x, int32_t cursor_y,
                              int32_t hover_x, int32_t hover_y)
{
    const smac_sim_tile *t = &w->tiles[tile];
    int explored = vtx ? vtx->explored : (!viewer_faction || smac_world_tile_visible(w, tx, ty, viewer_faction));
    int sight = vtx ? vtx->sight : (explored && tile_in_sight(w, c->sight_map, tx, ty, viewer_faction));
    c->row = ty;
    uint32_t vis_items = !explored ? 0 : sight ? t->items : (t->items & KNOWN_TERRAIN_ITEMS);
    int light = (int)max(55, min(145, 100 + (p[3].y - p[1].y) * 4 + (c->th + p[0].y - p[2].y) * 3));
    if (!sight) light = light * 68 / 100;
    terrain_paint paint = terrain_material(assets, t, tx, ty, explored, sight);
    paint.graphics_mode = c->graphics_mode;
    paint.phase = c->anim_enabled ? c->anim_tick / 6u : 0u;
    if (c->graphics_mode == 2u) {
        int glow = 24 + (int)pulse16(paint.phase) * 4;
        paint.fungus_glow = (vis_items & SMAC_ITEM_FUNGUS) ? glow : 0;
        paint.borehole_glow = (vis_items & SMAC_ITEM_BOREHOLE) ? glow : 0;
    }
    paint.grid = !cam->hide_grid;
    terrain_vertex vc[4] = {{30,28,256,0,0},{30,28,256,0,0},{30,28,256,0,0},{30,28,256,0,0}}, vcenter = vc[0];
    if (explored) {
        for (int k = 0; k < 4; ++k) {
            if (vtx)
                vc[k] = (terrain_vertex){vtx->vc_contour[k], vtx->vc_rain[k], vtx->vc_shade[k],
                                         vtx->vc_explored_w[k], vtx->vc_sight_w[k]};
            else
                vc[k] = corner_vertex(w, viewer_faction, t, tx, ty, k, c->graphics_mode, sight, c->sight_map);
        }
        vcenter = vtx ? (terrain_vertex){vtx->center_contour, vtx->center_rain, vtx->center_shade, vtx->explored_w, vtx->sight_w} : center_vertex(w, viewer_faction, t, tx, ty, c->graphics_mode, sight);
        terrain_overlays(&paint, w, t, tx, ty, viewer_faction, vis_items, c->sight_map);
    }
    if (tx == cursor_x && ty == cursor_y) {
        unsigned phase = (cam->anim_tick / 4u) & 7u;
        int brightness = 72 + (int)(phase <= 4u ? phase : 8u - phase) * 7;
        paint.cursor = cam->anim_tick ? shade_rgb(0xFFD848FFu, brightness, 100) : 0xFFD848FFu;
    } else if (explored) {
        int8_t own = tile_known_owner(w, tx, ty, viewer_faction, c->sight_map);
        if (own > 0) {
            /* Subtriangle edge order: NE, SE, SW, NW. */
            static const int eoff[4][2] = {{1, -1}, {1, 1}, {-1, 1}, {-1, -1}};
            for (int ei = 0; ei < 4; ++ei) {
                int32_t nx = wrapped_x(w, (int64_t)tx + eoff[ei][0]);
                if (tile_known_owner(w, nx, ty + eoff[ei][1], viewer_faction, c->sight_map) != own) {
                    paint.border_mask |= (1u << ei);
                    paint.edges[ei] = shade_rgb((smac_iso_faction_color_ex(assets, (uint8_t)own,
                        SMAC_ISO_COLOR_BORDER) << 8) | 255u, sight ? 105 : 74, 100);
                }
            }
        }
    }
    if (tx == hover_x && ty == hover_y && !(tx == cursor_x && ty == cursor_y))
        paint.hover = 0x7CE0F8FFu;
    point center = {0, (int)(((int64_t)p[0].y + p[1].y + p[2].y + p[3].y) / 4), 0};
    c->tile_tx = tx; c->tile_ty = ty;
    draw_tri(c, center, p[0], p[1], vcenter, vc[0], vc[1],  0,  0, 55,  0, &paint, 0); /* NE */
    draw_tri(c, center, p[1], p[2], vcenter, vc[1], vc[2], 55,  0, 55, 55, &paint, 1); /* SE */
    draw_tri(c, center, p[2], p[3], vcenter, vc[2], vc[3], 55, 55,  0, 55, &paint, 2); /* SW */
    draw_tri(c, center, p[3], p[0], vcenter, vc[3], vc[0],  0, 55,  0,  0, &paint, 3); /* NW */
    draw_improvements(c, p, assets, t, vis_items, light);
    if (!(assets && assets->has_terrain_atlases) && (vis_items & SMAC_ITEM_MAGTUBE))
        draw_magtube(c, p, w, tx, ty, viewer_faction, light);
}

static void render_terrain_rect(const smac_world *w, smac_iso_assets *assets,
                                const smac_iso_camera *cam, canvas *c, uint8_t viewer_faction,
                                int32_t cursor_x, int32_t cursor_y, int32_t hover_x, int32_t hover_y,
                                int64_t rx0, int64_t ry0, int64_t rx1, int64_t ry1, int write_zrow)
{
    rx0 = max(0, rx0); ry0 = max(0, ry0); rx1 = min(c->vw, rx1); ry1 = min(c->render_vh, ry1);
    if (rx0 >= rx1 || ry0 >= ry1) return;
    c->clip_x0 = rx0; c->clip_x1 = rx1; c->clip_y0 = ry0; c->clip_y1 = ry1; c->pass = TERRAIN;
    c->anim_only = 0; c->skip_east_px = 0; c->write_zrow = write_zrow;
    if (write_zrow) {
        uint32_t backdrop = c->graphics_mode >= 1u ? HD_SHROUD : SHROUD;
        for (int64_t y = ry0; y < ry1; ++y)
            for (int64_t x = rx0; x < rx1; ++x) {
                size_t i = (size_t)y * c->vw + (size_t)x;
                c->fb[i] = backdrop; c->zrow[i] = INT32_MIN;
            }
    }
    int32_t ty_min, ty_max; int64_t gx_min, gx_max;
    rect_bounds(w, cam, c, rx0, ry0, rx1, ry1, &ty_min, &ty_max, &gx_min, &gx_max);
    for (int32_t ty = ty_min; ty <= ty_max; ++ty)
        for (int64_t gx = gx_min + ((gx_min + ty) & 1); gx <= gx_max; gx += 2) {
            int32_t tx = wrapped_x(w, gx); size_t tile; point p[4];
            if (smac_world_tile_index(w, tx, ty, &tile)) continue;
            const smac_iso_tile_vtx *vtx = c->vtx ? get_tile_vtx(w, assets, tile, tx, ty, viewer_faction, c) : NULL;
            if (tile_mesh(w, cam, c, tx, ty, viewer_faction, gx, p, horiz_pad, vtx)) continue;
            draw_terrain_tile(w, assets, cam, c, viewer_faction, tile, tx, ty, p, vtx,
                              cursor_x, cursor_y, hover_x, hover_y);
        }
}

static int assets_all_ter_sprites_loaded(const smac_iso_assets *a)
{
    if (!a || !a->has_terrain_atlases) return 0;
    for (unsigned i = 0; i < SMAC_TER_COUNT; ++i)
        if (!a->ter_sprites[i].rgba) return 0;
    return 1;
}

static uint8_t terrain_anim_phase(const smac_iso_camera *cam, const smac_iso_assets *assets)
{
    if (!cam->anim_enabled || !cam->anim_tick) return 0u;
    unsigned water = (cam->anim_tick / 6u) & 15u;
    unsigned mono = assets_all_ter_sprites_loaded(assets) ? 0u : (cam->anim_tick / 4u) & 7u;
    return (uint8_t)(water | (mono << 4));
}

static int tile_is_animated(const smac_world *w, const smac_iso_assets *assets,
                            const smac_iso_tile_vtx *vtx, size_t tile, int32_t tx, int32_t ty,
                            uint8_t viewer_faction, const canvas *c, int water_changed, int mono_changed)
{
    int explored = vtx ? vtx->explored :
        (!viewer_faction || smac_world_tile_visible(w, tx, ty, viewer_faction));
    if (!explored) return 0;

    const smac_sim_tile *t = &w->tiles[tile];
    int sight = vtx ? vtx->sight : tile_in_sight(w, c->sight_map, tx, ty, viewer_faction);
    uint32_t vis_items = sight ? t->items : (t->items & KNOWN_TERRAIN_ITEMS);
    if (water_changed) {
        if (c->graphics_mode == 2u && (vis_items & (SMAC_ITEM_FUNGUS | SMAC_ITEM_BOREHOLE))) return 1;
        int min_c = vtx ? vtx->center_contour : center_vertex(w, viewer_faction, t, tx, ty, c->graphics_mode, sight).contour;
        for (int k = 0; k < 4; ++k)
            min_c = (int)min(min_c, vtx ? vtx->vc_contour[k] :
                             corner_vertex(w, viewer_faction, t, tx, ty, k, c->graphics_mode,
                                           sight, c->sight_map).contour);
        if (min_c < 64) return 1;
    }
    if (mono_changed) {
        if ((!assets || !assets->ter_sprites[SMAC_TER_MONOLITH].rgba) &&
            (vis_items & SMAC_ITEM_MONOLITH)) return 1;
    }
    return 0;
}

static void render_terrain_animated_rect(const smac_world *w, smac_iso_assets *assets,
                                         const smac_iso_camera *cam, canvas *c, uint8_t viewer_faction,
                                         int64_t rx0, int64_t ry0, int64_t rx1, int64_t ry1,
                                         int water_changed, int mono_changed)
{
    rx0 = max(0, rx0); ry0 = max(0, ry0); rx1 = min(c->vw, rx1); ry1 = min(c->render_vh, ry1);
    if (rx0 >= rx1 || ry0 >= ry1 || (!water_changed && !mono_changed)) return;
    c->clip_x0 = rx0; c->clip_x1 = rx1; c->clip_y0 = ry0; c->clip_y1 = ry1; c->pass = TERRAIN;
    c->anim_only = 1; c->write_zrow = 0;
    int32_t ty_min, ty_max; int64_t gx_min, gx_max;
    rect_bounds(w, cam, c, rx0, ry0, rx1, ry1, &ty_min, &ty_max, &gx_min, &gx_max);
    for (int32_t ty = ty_min; ty <= ty_max; ++ty)
        for (int64_t gx = gx_min + ((gx_min + ty) & 1); gx <= gx_max; gx += 2) {
            int32_t tx = wrapped_x(w, gx); size_t tile; point p[4];
            if (smac_world_tile_index(w, tx, ty, &tile)) continue;
            const smac_iso_tile_vtx *vtx = c->vtx ? get_tile_vtx(w, assets, tile, tx, ty, viewer_faction, c) : NULL;
            if (!tile_is_animated(w, assets, vtx, tile, tx, ty, viewer_faction, c, water_changed, mono_changed))
                continue;
            if (tile_mesh(w, cam, c, tx, ty, viewer_faction, gx, p, horiz_pad, vtx)) continue;

            c->skip_east_px = 0;
            int32_t etx = wrapped_x(w, gx + 2);
            size_t etile;
            if (!smac_world_tile_index(w, etx, ty, &etile)) {
                const smac_iso_tile_vtx *evtx = c->vtx ?
                    get_tile_vtx(w, assets, etile, etx, ty, viewer_faction, c) : NULL;
                if (!tile_is_animated(w, assets, evtx, etile, etx, ty, viewer_faction, c,
                                      water_changed, mono_changed)) {
                    c->skip_east_px = 1;
                    c->skip_px_x = c->sx + c->tw / 2;
                    c->skip_px_y = c->sy + p[1].y;
                }
            }
            draw_terrain_tile(w, assets, cam, c, viewer_faction, tile, tx, ty, p, vtx,
                              -1, -1, -1, -1);
        }
    c->anim_only = 0; c->skip_east_px = 0;
}

static const uint8_t *get_sight_map_hashed(const smac_world *w, smac_iso_assets *assets,
                                           uint8_t viewer_faction, uint64_t whash);

void smac_iso_prewarm(const smac_world *w, smac_iso_assets *assets,
                      const smac_iso_camera *cam, uint8_t viewer_faction, unsigned vw, unsigned vh)
{
    if (!w || !assets || !cam)
        return;
    if (!terrain_lut_ready) init_terrain_luts();
    smac_iso_prewarm_fonts(assets);

    uint16_t uw = unit_sprite_width(cam->tile_w ? cam->tile_w : SMAC_ISO_DEFAULT_TILE_W);
    uint16_t uh = (uint16_t)(uw * 3u / 4u);
    enum { max_pairs = 20 };
    struct { uint64_t key; uint32_t color; } seen[max_pairs];
    size_t pairs = 0;
    uint8_t bake_budget = assets->voxel_bake_budget;
    assets->voxel_bake_budget = 0;
    for (size_t i = 0; i < w->unit_count && pairs < max_pairs &&
                       assets->voxel_cache.count < max_pairs; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive)
            continue;
        const smac_sim_proto *p = unit_proto(w, u);
        proto_voxel_chassis chassis = select_voxel_chassis(w, assets, p, u->faction_id);
        if (!chassis.cvr)
            continue;
        uint64_t key = proto_voxel_key(assets, p, chassis.key);
        uint32_t color = smac_iso_faction_color_ex(assets, u->faction_id, SMAC_ISO_COLOR_VEHICLE);
        size_t j = 0;
        while (j < pairs && (seen[j].key != key || seen[j].color != color))
            ++j;
        if (j < pairs)
            continue;
        seen[pairs].key = key;
        seen[pairs].color = color;
        ++pairs;
        (void)smac_iso_resolve_proto_voxel(w, assets, &assets->voxel_cache, p, u->faction_id,
                                           0u, 1u, color, uw, uh, 1);
    }
    assets->voxel_bake_budget = bake_budget;
    uint8_t console_fac = viewer_faction ? viewer_faction : w->active_faction;
    enum { max_console = 6 };
    unsigned console_seen[max_console];
    size_t console_count = 0;
    for (size_t i = 0; i < w->unit_count && console_count < max_console &&
                       assets->ui_voxel_cache.count + 2u <= 32u; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->faction_id != console_fac)
            continue;
        unsigned slot = model_slot(unit_proto(w, u), u->faction_id);
        if (!assets->has_model[slot])
            continue;
        size_t j = 0;
        while (j < console_count && console_seen[j] != slot)
            ++j;
        if (j < console_count)
            continue;
        console_seen[console_count++] = slot;
        uint32_t color = smac_iso_faction_color_ex(assets, u->faction_id, SMAC_ISO_COLOR_VEHICLE);
        (void)smac_voxel_cache_get(&assets->ui_voxel_cache, slot + 1u, &assets->models[slot],
                                   0u, 1, color, 56u, 42u);
        (void)smac_voxel_cache_get(&assets->ui_voxel_cache, slot + 1u, &assets->models[slot],
                                   0u, 1, color, 38u, 28u);
    }
    canvas tc = {.vw = vw, .vh = vh};
    if (assets->scratch_enabled && vw && vh && vw <= SIZE_MAX / sizeof(uint32_t) / vh &&
        w->tile_count <= SIZE_MAX / sizeof(int32_t) && !camera_params(cam, &tc)) {
        size_t terrain_count = (size_t)vw * tc.render_vh;
        size_t scratch_count = terrain_count;
        if (!assets->terrain_cache_disabled && w->tiles && w->axis_x >= 2 &&
            !(w->axis_x % 2) && w->axis_x <= INT32_MAX && w->axis_y <= INT32_MAX &&
            !reserve_terrain_cache(assets, terrain_count)) {
            uint64_t whash = compute_terrain_world_hash(w, viewer_faction);
            tc.sight_map = get_sight_map_hashed(w, assets, viewer_faction, whash);
            if (!prepare_tile_vtx_cache(w, assets, viewer_faction, tc.elev, whash, tc.graphics_mode)) {
                tc.fb = assets->terrain_fb; tc.zrow = assets->terrain_zrow;
                tc.vtx = assets->tile_vtx_cache; tc.max_h = 10 * tc.elev + top_pad;
                render_terrain_rect(w, assets, cam, &tc, viewer_faction, -1, -1, -1, -1,
                                    0, 0, vw, tc.render_vh, 1);
                assets->cache_ox = (int64_t)cam->center_x * (tc.tw / 2) + cam->pan_px_x;
                assets->cache_oy = (int64_t)cam->center_y * (tc.th / 2) + cam->pan_px_y;
                assets->terrain_world_hash = whash; assets->cache_vw = vw; assets->cache_vh = vh;
                assets->cache_render_vh = tc.render_vh;
                assets->cache_map_vh = tc.map_vh; assets->cache_tw = (uint16_t)tc.tw; assets->cache_th = (uint16_t)tc.th;
                assets->cache_elev = (uint16_t)tc.elev; assets->cache_viewer = viewer_faction;
                assets->cache_hide_grid = cam->hide_grid; assets->cache_anim_phase = terrain_anim_phase(cam, assets);
                assets->cache_graphics_mode = tc.graphics_mode;
                assets->cache_assets_gen = assets->terrain_assets_gen; assets->terrain_cache_valid = 1u;
                scratch_count = 0;
            }
        }
        (void)reserve_world_scratch(assets, scratch_count, w->tile_count);
    }
}

static int is_enemy_sub(const smac_world *w, const smac_sim_unit *u, uint8_t viewer_faction)
{
    return viewer_faction && u->faction_id != viewer_faction && smac_sim_unit_is_submarine(w, u);
}

static void mark_hex_radius(const smac_world *w, uint8_t *map, int32_t cx, int32_t cy, int32_t r)
{
    /* Distance rounds down for a center off the staggered grid. */
    int32_t reach = 2 * r + (((uint32_t)cx + (uint32_t)cy) & 1u);
    for (int32_t dy = -reach; dy <= reach; ++dy) {
        int64_t y = (int64_t)cy + dy;
        if (y < 0 || y >= w->axis_y || y > INT32_MAX) continue;
        for (int32_t dx = -reach; dx <= reach; ++dx) {
            int32_t x = wrapped_x(w, (int64_t)cx + dx);
            size_t tile;
            if (!smac_world_tile_index(w, x, (int32_t)y, &tile) &&
                smac_sim_distance(w, cx, cy, x, (int32_t)y) <= r)
                map[tile] = 1;
        }
    }
}

static const uint8_t *get_sight_map_hashed(const smac_world *w, smac_iso_assets *assets,
                                           uint8_t viewer_faction, uint64_t whash)
{
    if (!w || !assets || !viewer_faction || viewer_faction >= SMAC_SIM_MAX_FACTIONS ||
        !w->tile_count || !w->tiles || w->axis_x < 2 || (w->axis_x & 1u) ||
        w->axis_x > INT32_MAX || w->axis_y > INT32_MAX) return NULL;
    if (assets->sight_valid && assets->sight_map && assets->sight_map_cap >= w->tile_count &&
        assets->sight_world_hash == whash && assets->sight_viewer == viewer_faction)
        return assets->sight_map;
    if (w->tile_count > assets->sight_map_cap) {
        uint8_t *map = realloc(assets->sight_map, w->tile_count);
        if (!map) return NULL;
        assets->sight_map = map;
        assets->sight_map_cap = w->tile_count;
    }
    uint8_t *map = assets->sight_map;
    memset(map, 0, w->tile_count);
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && u->faction_id == viewer_faction)
            mark_hex_radius(w, map, u->x, u->y, smac_sim_unit_sight_radius(w, u));
    }
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->faction_id != viewer_faction) continue;
        for (uint8_t slot = 0; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
            int32_t dx, dy;
            size_t tile;
            smac_sim_base_radius_offset(slot, &dx, &dy);
            int32_t x = wrapped_x(w, (int64_t)b->x + dx);
            int64_t y = (int64_t)b->y + dy;
            if (y >= 0 && y < w->axis_y && !smac_world_tile_index(w, x, (int32_t)y, &tile))
                map[tile] = 1;
        }
        if (smac_sim_base_has_facility_named(w, b, "Geosynchronous Survey Pod"))
            mark_hex_radius(w, map, b->x, b->y, 3);
    }
    size_t cols = w->axis_x / 2u;
    for (size_t i = 0; i < w->tile_count; ++i) {
        if (!(w->tiles[i].items & SMAC_ITEM_SENSOR) || w->tiles[i].owner != (int8_t)viewer_faction)
            continue;
        size_t y = i / cols;
        if (y < w->axis_y)
            mark_hex_radius(w, map, (int32_t)(2 * (i % cols) + (y & 1u)), (int32_t)y, 2);
    }
    assets->sight_world_hash = whash;
    assets->sight_viewer = viewer_faction;
    assets->sight_valid = 1;
    return map;
}

const uint8_t *smac_iso_get_sight_map(const smac_world *w, smac_iso_assets *assets,
                                      uint8_t viewer_faction)
{
    if (!w || !assets || !viewer_faction || !w->tile_count || !w->tiles) return NULL;
    return get_sight_map_hashed(w, assets, viewer_faction, compute_terrain_world_hash(w, viewer_faction));
}

static void build_sub_detect_map(const smac_world *w, uint8_t viewer_faction, uint8_t *map)
{
    memset(map, 0, w->tile_count);
    for (size_t i = 0; i < w->tile_count; ++i)
        if ((w->tiles[i].items & SMAC_ITEM_SENSOR) && w->tiles[i].owner == (int8_t)viewer_faction)
            map[i] = 1;
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->faction_id != viewer_faction || u->transport_id) continue;
        int32_t r = unit_sub_detect_radius(w, u, smac_sim_unit_sight_radius(w, u));
        mark_hex_radius(w, map, u->x, u->y, r);
    }
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->faction_id != viewer_faction) continue;
        int32_t r = smac_sim_base_has_facility_named(w, b, "Geosynchronous Survey Pod") ? 2 : 1;
        mark_hex_radius(w, map, b->x, b->y, r);
    }
}

static const uint8_t *get_sub_detect_map_hashed(const smac_world *w, smac_iso_assets *assets,
                                                uint8_t viewer_faction, uint64_t whash)
{
    if (!assets || !viewer_faction || !w->tile_count) return NULL;
    if (assets->sub_detect_valid && assets->sub_detect_map && assets->sub_detect_cap >= w->tile_count &&
        assets->sub_detect_world_hash == whash && assets->sub_detect_viewer == viewer_faction)
        return assets->sub_detect_map;
    if (w->tile_count > assets->sub_detect_cap) {
        uint8_t *map = realloc(assets->sub_detect_map, w->tile_count);
        if (!map) return NULL;
        assets->sub_detect_map = map;
        assets->sub_detect_cap = w->tile_count;
    }
    uint8_t *map = assets->sub_detect_map;
    build_sub_detect_map(w, viewer_faction, map);
    assets->sub_detect_world_hash = whash;
    assets->sub_detect_viewer = viewer_faction;
    assets->sub_detect_valid = 1;
    return map;
}

int smac_iso_prebake_idle_unit(const smac_world *w, smac_iso_assets *assets,
                               const smac_iso_camera *cam, uint8_t viewer_faction, unsigned vw, unsigned vh)
{
    canvas c = {.vw = vw, .vh = vh};
    if (assets && w) assets->facing_axis_x = (int32_t)w->axis_x;
    if (!w || !assets || !cam || !vw || !vh || !w->tiles || w->axis_x < 2 ||
        (w->axis_x & 1u) || camera_params(cam, &c)) return 0;
    uint16_t uw = unit_sprite_width(c.voxel_tw), uh = (uint16_t)(uw * 3u / 4u);
    uint64_t whash = viewer_faction ? compute_terrain_world_hash(w, viewer_faction) : 0;
    const uint8_t *sight_map = get_sight_map_hashed(w, assets, viewer_faction, whash);
    const uint8_t *sub_detect = NULL;
    int sub_detect_built = 0;
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        int32_t sx, sy;
        if (!u->alive || (viewer_faction &&
            (!smac_world_tile_visible(w, u->x, u->y, viewer_faction) ||
             !tile_in_sight(w, sight_map, u->x, u->y, viewer_faction))) ||
            smac_iso_tile_to_screen(w, cam, viewer_faction, u->x, u->y, vw, vh, &sx, &sy) ||
            sx < 0 || (uint64_t)sx > vw || sy < 0 || (uint64_t)sy > c.render_vh) continue;
        if (is_enemy_sub(w, u, viewer_faction)) {
            size_t tile;
            if (!sub_detect_built) {
                sub_detect = get_sub_detect_map_hashed(w, assets, viewer_faction, whash);
                sub_detect_built = 1;
            }
            if (!sub_detect || smac_world_tile_index(w, u->x, u->y, &tile) || !sub_detect[tile])
                continue;
        }
        const smac_sim_proto *p = unit_proto(w, u);
        proto_voxel_chassis chassis = select_voxel_chassis(w, assets, p, u->faction_id);
        if (!chassis.cvr) continue;
        uint32_t color = smac_iso_faction_color_ex(assets, u->faction_id, SMAC_ISO_COLOR_VEHICLE);
        uint32_t frame_idx = unit_voxel_frame(chassis.cvr, u, c.anim_tick);
        uint64_t key = proto_voxel_key(assets, p, chassis.key);
        uint8_t quality = cam->graphics_mode ? 1u : 0u;
        uint8_t facing = cam->graphics_mode ? smac_iso_get_unit_facing(assets, u) : 1u;
        if (!smac_voxel_cache_peek_ex(&assets->voxel_cache, key, frame_idx, facing, color, uw, uh, quality)) {
            uint8_t bake_budget = assets->voxel_bake_budget;
            assets->voxel_bake_budget = 0;
            const smac_voxel_sprite *sprite =
                smac_iso_resolve_proto_voxel_ex(w, assets, &assets->voxel_cache, p, u->faction_id,
                                                frame_idx, facing, color, uw, uh, 1, quality);
            assets->voxel_bake_budget = bake_budget;
            if (sprite) return 1;
        }
    }
    return 0;
}

int smac_iso_render_world(const smac_world *w, smac_iso_assets *assets, const smac_iso_camera *cam,
                          uint8_t viewer_faction, int32_t cursor_x, int32_t cursor_y,
                          uint32_t *fb, unsigned vw, unsigned vh) {
    if (assets && w) assets->facing_axis_x = (int32_t)w->axis_x;
    if (assets) {
        assets->voxel_bakes_this_frame = 0u;
        assets->voxel_bake_deferred = 0u;
        assets->last_frame_has_water_anim = 0u;
        assets->last_frame_has_mono_anim = 0u;
        assets->last_frame_has_unit_anim = 0u;
        assets->last_frame_cursor_visible = 0u;
    }
    canvas c = {.fb = fb, .vw = vw, .vh = vh};
    if (!w || !w->tiles || !cam || !fb || !vw || !vh || vw > SIZE_MAX / sizeof *fb / vh ||
        w->axis_x < 2 || w->axis_x % 2 || w->axis_x > INT32_MAX || w->axis_y > INT32_MAX ||
        w->tile_count > SIZE_MAX / sizeof(int32_t) ||
        w->base_count > (size_t)INT32_MAX + 1u || w->unit_count > (size_t)INT32_MAX + 1u ||
        camera_params(cam, &c)) return -1;
    if (!terrain_lut_ready) init_terrain_luts();
    int32_t ty_min, ty_max; int64_t gx_min, gx_max;
    c.max_h = 4 * c.elev + top_pad; c.vtx = NULL;
    viewport_bounds(w, cam, &c, horiz_pad, top_pad, bot_pad, &ty_min, &ty_max, &gx_min, &gx_max);
    unsigned render_vh = c.render_vh;
    size_t terrain_count = (size_t)vw * render_vh;
    int32_t hover_x = cam->hover_valid ? cam->hover_x : -1;
    int32_t hover_y = cam->hover_valid ? cam->hover_y : -1;
    int use_scratch = (assets != NULL && assets->scratch_enabled);
    uint64_t whash = compute_terrain_world_hash(w, viewer_faction);
    const uint8_t *sight_map = get_sight_map_hashed(w, assets, viewer_faction, whash);
    c.sight_map = sight_map;
    int32_t *zrow = NULL;
    int32_t *tile_base = NULL;
    int32_t *tile_unit = NULL;
    if (use_scratch) {
        if (reserve_world_scratch(assets, 0, w->tile_count)) return -1;
        tile_base = w->tile_count ? assets->tile_base_scratch : NULL;
        tile_unit = w->tile_count ? assets->tile_unit_scratch : NULL;
    } else {
        tile_base = w->tile_count ? malloc(w->tile_count * sizeof *tile_base) : NULL;
        tile_unit = w->tile_count ? malloc(w->tile_count * sizeof *tile_unit) : NULL;
        if (w->tile_count && (!tile_base || !tile_unit)) {
            free(tile_unit);
            free(tile_base);
            return -1;
        }
    }
    const uint8_t *sub_detect = NULL;
    uint8_t *sub_detect_owned = NULL;
    int sub_detect_built = 0;
    uint64_t entity_hash = mix64(mix64(mix64(whash, w->tile_count), w->base_count), w->unit_count);
    if (use_scratch) {
        for (size_t i = 0; i < w->base_count; ++i) {
            const smac_sim_base *b = &w->bases[i];
            if (!b->alive) continue;
            entity_hash = mix64(entity_hash, i);
            entity_hash = mix64(entity_hash, (uint64_t)(uint32_t)b->x | ((uint64_t)(uint32_t)b->y << 32));
            entity_hash = mix64(entity_hash, b->faction_id);
        }
        for (size_t i = 0; i < w->unit_count; ++i) {
            const smac_sim_unit *u = &w->units[i];
            if (!u->alive) continue;
            entity_hash = mix64(entity_hash, i);
            entity_hash = mix64(entity_hash, (uint64_t)(uint32_t)u->x | ((uint64_t)(uint32_t)u->y << 32));
            entity_hash = mix64(entity_hash, u->id);
            entity_hash = mix64(entity_hash, u->faction_id);
            entity_hash = mix64(entity_hash, u->proto_id);
            entity_hash = mix64(entity_hash, u->transport_id);
        }
    }
    if (w->tile_count && tile_base && tile_unit &&
        (!use_scratch || !assets->entity_grid_valid || assets->entity_grid_hash != entity_hash ||
         assets->entity_grid_viewer != viewer_faction || assets->entity_grid_hide_unit != cam->hide_unit_id)) {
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
        if (cam->hide_unit_id && u->id == cam->hide_unit_id) continue;
        size_t tile;
        if (!u->alive || u->x < 0 || (uint32_t)u->x >= w->axis_x ||
            smac_world_tile_index(w, u->x, u->y, &tile)) continue;
        if (is_enemy_sub(w, u, viewer_faction)) {
            if (!sub_detect_built) {
                if (assets) {
                    sub_detect = get_sub_detect_map_hashed(w, assets, viewer_faction, whash);
                } else {
                    sub_detect_owned = malloc(w->tile_count);
                    if (sub_detect_owned) {
                        build_sub_detect_map(w, viewer_faction, sub_detect_owned);
                        sub_detect = sub_detect_owned;
                    }
                }
                sub_detect_built = 1;
            }
            if (!sub_detect || !sub_detect[tile] ||
                !tile_in_sight(w, sight_map, u->x, u->y, viewer_faction)) continue;
        }
        int32_t old = tile_unit[tile];
        if (old < 0 || (viewer_faction && u->faction_id == viewer_faction &&
                        w->units[old].faction_id != viewer_faction))
            tile_unit[tile] = (int32_t)i;
    }
        if (use_scratch) {
            assets->entity_grid_hash = entity_hash;
            assets->entity_grid_viewer = viewer_faction;
            assets->entity_grid_hide_unit = cam->hide_unit_id;
            assets->entity_grid_valid = !sub_detect_built || sub_detect != NULL;
        }
    }
    int terrain_done = 0;
    if (use_scratch && !assets->terrain_cache_disabled) {
        if (!reserve_terrain_cache(assets, terrain_count) &&
            !prepare_tile_vtx_cache(w, assets, viewer_faction, c.elev, whash, c.graphics_mode)) {
            c.vtx = assets->tile_vtx_cache;
            c.max_h = 10 * c.elev + top_pad;
            int64_t cam_ox = (int64_t)cam->center_x * (c.tw / 2) + cam->pan_px_x;
            int64_t cam_oy = (int64_t)cam->center_y * (c.th / 2) + cam->pan_px_y;
            uint8_t phase = terrain_anim_phase(cam, assets);
            int geom_match = assets->terrain_cache_valid && assets->terrain_world_hash == whash &&
                assets->cache_vw == vw && assets->cache_vh == vh && assets->cache_render_vh == render_vh &&
                assets->cache_map_vh == c.map_vh && assets->cache_tw == c.tw && assets->cache_th == c.th &&
                assets->cache_elev == c.elev && assets->cache_viewer == viewer_faction &&
                assets->cache_hide_grid == cam->hide_grid && assets->cache_graphics_mode == c.graphics_mode &&
                assets->cache_assets_gen == assets->terrain_assets_gen;
            int phase_changed = geom_match && (assets->cache_anim_phase != phase);
            canvas tc = c; tc.fb = assets->terrain_fb; tc.zrow = assets->terrain_zrow;
            int redraw = !geom_match;
            int64_t ax0 = 0, ay0 = 0, ax1 = vw, ay1 = render_vh;
            if (geom_match) {
                int64_t wrap_px = (int64_t)(w->axis_x / 2u) * c.tw;
                int64_t sx = cam_ox - assets->cache_ox, sy = cam_oy - assets->cache_oy;
                if ((int64_t)vw < wrap_px) {
                    sx %= wrap_px;
                    if (sx < -(wrap_px / 2)) sx += wrap_px;
                    if (sx >= wrap_px - wrap_px / 2) sx -= wrap_px;
                }
                if (sx || sy) {
                    if (llabs(sx) < (int64_t)vw && llabs(sy) < (int64_t)render_vh) {
                        int64_t x0 = max(0, -sx), x1 = min(vw, (int64_t)vw - sx);
                        int64_t y0 = max(0, -sy), y1 = min(render_vh, (int64_t)render_vh - sy);
                        ax0 = x0; ay0 = y0; ax1 = x1; ay1 = y1;
                        for (int64_t j = 0; j < y1 - y0; ++j) {
                            int64_t y = sy >= 0 ? y0 + j : y1 - 1 - j;
                            size_t dst = (size_t)y * vw + (size_t)x0;
                            size_t src = (size_t)(y + sy) * vw + (size_t)(x0 + sx);
                            memmove(tc.fb + dst, tc.fb + src, (size_t)(x1 - x0) * sizeof *tc.fb);
                            memmove(tc.zrow + dst, tc.zrow + src, (size_t)(x1 - x0) * sizeof *tc.zrow);
                        }
                        if (sy > 0) render_terrain_rect(w, assets, cam, &tc, viewer_faction, -1, -1, -1, -1, 0, render_vh - sy, vw, render_vh, 1);
                        if (sy < 0) render_terrain_rect(w, assets, cam, &tc, viewer_faction, -1, -1, -1, -1, 0, 0, vw, -sy, 1);
                        if (sx > 0) render_terrain_rect(w, assets, cam, &tc, viewer_faction, -1, -1, -1, -1, vw - sx, y0, vw, y1, 1);
                        if (sx < 0) render_terrain_rect(w, assets, cam, &tc, viewer_faction, -1, -1, -1, -1, 0, y0, -sx, y1, 1);
                    } else redraw = 1;
                }
                if (!redraw && phase_changed) {
                    int water_changed = ((assets->cache_anim_phase & 0x0Fu) != (phase & 0x0Fu));
                    int mono_changed = (((assets->cache_anim_phase >> 4) & 0x0Fu) != ((phase >> 4) & 0x0Fu));
                    render_terrain_animated_rect(w, assets, cam, &tc, viewer_faction, ax0, ay0, ax1, ay1, water_changed, mono_changed);
                }
            }
            if (redraw) render_terrain_rect(w, assets, cam, &tc, viewer_faction, -1, -1, -1, -1, 0, 0, vw, render_vh, 1);
            assets->cache_ox = cam_ox; assets->cache_oy = cam_oy;
            assets->terrain_world_hash = whash; assets->cache_vw = vw; assets->cache_vh = vh;
            assets->cache_render_vh = render_vh; assets->cache_map_vh = c.map_vh;
            assets->cache_tw = (uint16_t)c.tw; assets->cache_th = (uint16_t)c.th;
            assets->cache_elev = (uint16_t)c.elev; assets->cache_viewer = viewer_faction;
            assets->cache_hide_grid = cam->hide_grid; assets->cache_anim_phase = phase;
            assets->cache_graphics_mode = c.graphics_mode;
            assets->cache_assets_gen = assets->terrain_assets_gen; assets->terrain_cache_valid = 1u;
            memcpy(fb, tc.fb, terrain_count * sizeof *fb);
            zrow = assets->terrain_zrow; c.zrow = zrow; c.write_zrow = 0;
            for (int target = 0; target < 2; ++target) {
                int32_t tx = target ? hover_x : cursor_x, ty = target ? hover_y : cursor_y;
                size_t tile;
                if (target && (!cam->hover_valid || (hover_x == cursor_x && hover_y == cursor_y))) continue;
                if (tx < 0 || ty < 0 || ty < ty_min || ty > ty_max ||
                    !smac_world_tile_at_const(w, tx, ty) || smac_world_tile_index(w, tx, ty, &tile)) continue;
                for (int64_t gx = gx_min; gx <= gx_max; ++gx) {
                    if (wrapped_x(w, gx) != tx || ((gx + ty) & 1)) continue;
                    point p[4];
                    const smac_iso_tile_vtx *cvtx = c.vtx ? get_tile_vtx(w, assets, tile, tx, ty, viewer_faction, &c) : NULL;
                    if (tile_mesh(w, cam, &c, tx, ty, viewer_faction, gx, p, horiz_pad, cvtx)) continue;
                    int64_t py0 = min(min(p[0].y, p[1].y), min(p[2].y, p[3].y));
                    int64_t py1 = max(max(p[0].y, p[1].y), max(p[2].y, p[3].y));
                    render_terrain_rect(w, assets, cam, &c, viewer_faction, cursor_x, cursor_y, hover_x, hover_y,
                        max(0, c.sx - c.tw / 2 - 2), max(0, c.sy + py0 - 2),
                        min(vw, c.sx + c.tw / 2 + 3), min(render_vh, c.sy + py1 + 3), 0);
                }
            }
            terrain_done = 1;
        }
    }
    if (!terrain_done) {
        if (use_scratch) {
            if (reserve_world_scratch(assets, terrain_count, w->tile_count)) return -1;
            zrow = assets->zrow_scratch;
        } else {
            zrow = malloc(terrain_count * sizeof *zrow);
            if (!zrow) { free(sub_detect_owned); free(tile_unit); free(tile_base); return -1; }
        }
        c.zrow = zrow;
        render_terrain_rect(w, assets, cam, &c, viewer_faction, cursor_x, cursor_y, hover_x, hover_y, 0, 0, vw, render_vh, 1);
    }
    if (assets) {
        assets->zrow_active = terrain_done ? assets->terrain_zrow : (use_scratch ? assets->zrow_scratch : NULL);
        assets->zrow_vw = vw; assets->zrow_vh = render_vh;
    }
    c.clip_x0 = 0; c.clip_y0 = 0; c.clip_x1 = vw; c.clip_y1 = render_vh;
    for (c.pass = OBJECTS; c.pass <= HUD; ++c.pass)
        for (int32_t ty = ty_min; ty <= ty_max; ++ty)
            for (int64_t gx = gx_min + ((gx_min + ty) & 1); gx <= gx_max; gx += 2) {
                int32_t tx = wrapped_x(w, gx);
                size_t tile;
                point p[4];
                if (smac_world_tile_index(w, tx, ty, &tile)) continue;
                const smac_sim_tile *t = &w->tiles[tile];
                const smac_iso_tile_vtx *vtx = c.vtx ? get_tile_vtx(w, assets, tile, tx, ty, viewer_faction, &c) : NULL;
                int explored = vtx ? vtx->explored : (!viewer_faction || smac_world_tile_visible(w, tx, ty, viewer_faction));
                int sight = vtx ? vtx->sight : (explored && tile_in_sight(w, sight_map, tx, ty, viewer_faction));
                if (c.pass == OBJECTS && assets && (cam->anim_enabled || (tx == cursor_x && ty == cursor_y))) {
                    if (!tile_mesh(w, cam, &c, tx, ty, viewer_faction, gx, p, horiz_pad, vtx)) {
                        if (cursor_x >= 0 && cursor_y >= 0 && tx == cursor_x && ty == cursor_y)
                            assets->last_frame_cursor_visible = 1u;
                        if (cam->anim_enabled && explored) {
                            if (tile_is_animated(w, assets, vtx, tile, tx, ty, viewer_faction, &c, 1, 0))
                                assets->last_frame_has_water_anim = 1u;
                            if (sight && (t->items & SMAC_ITEM_MONOLITH))
                                assets->last_frame_has_mono_anim = 1u;
                        }
                    }
                }
                if (c.pass == OBJECTS && !explored) continue;
                if (c.pass == HUD && !sight) continue;
                if (tile_mesh(w, cam, &c, tx, ty, viewer_faction, gx, p, horiz_pad, vtx)) continue;
                c.row = ty;
                uint32_t vis_items = !explored ? 0 : sight ? t->items : (t->items & KNOWN_TERRAIN_ITEMS);
                int light = max(55, min(145, 100 + (p[3].y - p[1].y) * 4 + (c.th + p[0].y - p[2].y) * 3));
                if (!sight) light = light * 68 / 100;
                {
                    c.sy = c.cy;
                    if (c.pass == OBJECTS && vis_items)
                        draw_tile_objects(&c, assets, t, vis_items, light);
                    if (sight && tile_base && tile_unit && (c.pass == OBJECTS ||
                        (c.sx >= 0 && c.sx < vw && (unsigned)c.cy < render_vh &&
                         zrow[(size_t)c.cy * vw + (size_t)c.sx] <= ty))) {
                        int32_t bi = tile_base[tile], ui = tile_unit[tile];
                        const smac_sim_base *base = bi < 0 ? NULL : &w->bases[bi];
                        const smac_sim_unit *unit = ui < 0 ? NULL : &w->units[ui];
                        draw_base_and_units(&c, w, assets, base, unit, viewer_faction, c.pass == HUD);
                    }
                    continue;
                }
            }
    unsigned overlay_vh = c.map_vh < render_vh ? c.map_vh : render_vh;
    if (cam->show_yields != 0) {
        uint8_t y_faction = viewer_faction ? viewer_faction : w->active_faction;
        for (int32_t ty = ty_min; ty <= ty_max; ++ty)
            for (int64_t gx = gx_min + ((gx_min + ty) & 1); gx <= gx_max; gx += 2) {
                int32_t tx = wrapped_x(w, gx);
                size_t tile;
                point p[4];
                if (smac_world_tile_index(w, tx, ty, &tile)) continue;
                const smac_iso_tile_vtx *vtx = c.vtx ? get_tile_vtx(w, assets, tile, tx, ty, viewer_faction, &c) : NULL;
                int explored = vtx ? vtx->explored : (!viewer_faction || smac_world_tile_visible(w, tx, ty, viewer_faction));
                if (!explored || (tile_base && tile_base[tile] >= 0)) continue;
                if (tile_mesh(w, cam, &c, tx, ty, viewer_faction, gx, p, horiz_pad, vtx)) continue;
                if (c.sx < 16 || c.sx >= (int64_t)vw - 16 || c.cy < 8 || c.cy >= (int64_t)overlay_vh - 12) continue;
                smac_tile_yield y;
                if (smac_world_tile_yield(w, tx, ty, y_faction, &y) != 0) continue;
                int n = y.nutrients > 8 ? 8 : (y.nutrients < 0 ? 0 : y.nutrients);
                int m = y.minerals > 8 ? 8 : (y.minerals < 0 ? 0 : y.minerals);
                int e = y.energy > 8 ? 8 : (y.energy < 0 ? 0 : y.energy);
                int total = n + m + e;
                int64_t py = c.cy + 2;
                if (total > 0 && py - 1 >= 0 && py + 2 < (int64_t)overlay_vh) {
                    int span = total * 3 - 1;
                    int64_t px0 = c.sx - span / 2;
                    for (int dy = -1; dy <= 2; ++dy) {
                        int64_t ry = py + dy;
                        for (int dx = -1; dx <= span; ++dx) {
                            int64_t rx = px0 + dx;
                            if (rx >= 0 && rx < (int64_t)vw)
                                fb[(size_t)ry * vw + (size_t)rx] = 0x0A1016FFu;
                        }
                    }
                    int idx = 0;
                    for (int k = 0; k < total; ++k, ++idx) {
                        uint32_t col = idx < n ? 0x68E464FFu : (idx < n + m ? 0xF09B42FFu : 0xFFE860FFu);
                        int64_t px = px0 + idx * 3;
                        for (int dy = 0; dy < 2; ++dy)
                            for (int dx = 0; dx < 2; ++dx)
                                if (px + dx >= 0 && px + dx < (int64_t)vw)
                                    fb[(size_t)(py + dy) * vw + (size_t)(px + dx)] = col;
                    }
                }
                if (c.tw >= 72 && assets && (y.nutrients + y.minerals + y.energy) > 0) {
                    char buf[32];
                    snprintf(buf, sizeof buf, "%d/%d/%d", (int)y.nutrients, (int)y.minerals, (int)y.energy);
                    int32_t tw_px = smac_iso_measure_text_ex(assets, SMAC_ISO_FONT_UI, buf);
                    int32_t th_px = smac_iso_font_line_height(assets, SMAC_ISO_FONT_UI);
                    int32_t tx_px = (int32_t)c.sx - (int32_t)(tw_px / 2);
                    int32_t ty_px = (int32_t)py + 4;
                    if (tw_px >= 0 && ty_px + th_px < (int32_t)overlay_vh) {
                        smac_iso_draw_text_ex(assets, SMAC_ISO_FONT_UI, fb, vw, overlay_vh, tx_px + 1, ty_px + 1, buf, 0x000000FFu);
                        smac_iso_draw_text_ex(assets, SMAC_ISO_FONT_UI, fb, vw, overlay_vh, tx_px, ty_px, buf, 0xF0F4F8FFu);
                    }
                }
            }
    }
    if (cam->colony_preview != 0 && w->axis_x > 0 && w->axis_y > 0) {
        int32_t hw = c.tw / 2, hh = c.th / 2;
        if (hw > 0 && hh > 0) {
            for (uint32_t slot = 0; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
                int32_t dx = 0, dy = 0;
                if (smac_world_base_radius_offset(slot, &dx, &dy) != 0) continue;
                int32_t tx = wrapped_x(w, (int64_t)cursor_x + dx);
                int32_t ty = cursor_y + dy;
                if (ty < 0 || (uint32_t)ty >= w->axis_y) continue;
                int overlap = 0;
                for (size_t bi = 0; bi < w->base_count && !overlap; ++bi) {
                    const smac_sim_base *b = &w->bases[bi];
                    if (!b->alive) continue;
                    if (abs(ty - b->y) > 4) continue;
                    for (uint32_t bslot = 0; bslot < SMAC_SIM_BASE_RADIUS_TILES; ++bslot) {
                        int32_t bdx = 0, bdy = 0;
                        if (smac_world_base_radius_offset(bslot, &bdx, &bdy) != 0) continue;
                        if (b->y + bdy == ty && wrapped_x(w, (int64_t)b->x + bdx) == tx) {
                            overlap = 1;
                            break;
                        }
                    }
                }
                int32_t sx = 0, sy = 0;
                if (smac_iso_tile_to_screen(w, cam, viewer_faction, tx, ty, vw, vh, &sx, &sy) != 0) continue;
                if (sy >= (int32_t)overlay_vh) continue;
                uint32_t col = overlap ? 0xFFB038FFu : 0x4CF0B8FFu;
                for (int32_t ox = -hw; ox <= hw; ++ox) {
                    int32_t oy = (hw - abs(ox)) * hh / hw;
                    int32_t px = sx + ox;
                    if (px < 0 || px >= (int32_t)vw) continue;
                    int32_t py_top = sy - oy, py_bot = sy + oy;
                    if (py_top >= 0 && py_top < (int32_t)overlay_vh)
                        fb[(size_t)py_top * vw + (size_t)px] = col;
                    if (py_bot >= 0 && py_bot < (int32_t)overlay_vh)
                        fb[(size_t)py_bot * vw + (size_t)px] = col;
                }
            }
        }
    }
    free(sub_detect_owned);
    if (!use_scratch) {
        free(tile_unit);
        free(tile_base);
        if (!terrain_done) free(zrow);
    }
    return 0;
}
