/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "render/iso.h"
#include <stdio.h>
#include <stdlib.h>
#define SHROUD 0x060A10FFu
enum { TERRAIN, OBJECTS, HUD };
typedef struct {
    uint32_t *fb;
    int32_t *zrow, row;
    int pass;
    unsigned vw, vh;
    int32_t tw, th, elev;
    int64_t sx, sy, cy;
} canvas;
static int camera_params(const smac_iso_camera *cam, canvas *c) {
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
    int64_t origin_y = (int64_t)(c->vh / 2) - cam->pan_px_y;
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
    canvas c;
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
    int64_t sy = (int64_t)(vh / 2) + ((int64_t)ty - (int64_t)cam->center_y) * (c.th / 2)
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
    c->sy = (int64_t)(c->vh / 2) + ((int64_t)y - cam->center_y) * hh - cam->pan_px_y;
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
static void draw_tri(const canvas *c, point a, point b, point d, const smac_iso_swatch *s,
                     uint32_t fill, uint32_t edge, int light, int32_t tx, int32_t ty) {
    int64_t area = cross(a, b, d.x, d.y);
    if (!area) return;
    int64_t left = max(-c->sx, min(a.x, min(b.x, d.x))), right = min(c->vw - c->sx - 1, max(a.x, max(b.x, d.x)));
    int64_t top = max(-c->sy, min(a.y, min(b.y, d.y))), bottom = min(c->vh - c->sy - 1, max(a.y, max(b.y, d.y)));
    int64_t ab = max(abs(a.x - b.x), abs(a.y - b.y)), da = max(abs(d.x - a.x), abs(d.y - a.y));
    int64_t world_x = (int64_t)tx * (c->tw / 2), world_y = (int64_t)ty * (c->th / 2);
    for (int64_t y = top; y <= bottom; ++y)
        for (int64_t x = left; x <= right; ++x) {
            int64_t u = cross(b, d, x, y), v = cross(d, a, x, y), w = cross(a, b, x, y);
            if (area > 0 ? u < 0 || v < 0 || w < 0 : u > 0 || v > 0 || w > 0) continue;
            /* Keep the outline inside the mesh and leave the shared diagonal unmarked. */
            int border = edge && (llabs(v) < da || llabs(w) < ab);
            uint32_t color = border ? edge : fill;
            if (!border && fill && s) {
                int64_t sx = ((world_x + x) % s->width + s->width) % s->width;
                int64_t flat_y = (u * a.flat_y + v * b.flat_y + w * d.flat_y + area * (c->th / 2)) / area - c->th / 2;
                int64_t sy = ((world_y + flat_y) % s->height + s->height) % s->height;
                color = shade_rgb(s->rgba[(size_t)sy * s->width + (size_t)sx], light, 100);
            }
            if (color) pixel(c, (int)x, (int)y, color);
        }
}
static void improvement_pixel(const canvas *c, const point m[4], int x, int y, uint32_t color) {
    int64_t px = c->sx + x, py = c->cy + y;
    if (px < 0 || px >= c->vw || py < 0 || py >= c->vh ||
        !point_in_mesh(m, x, py - c->sy)) return;
    c->fb[(size_t)py * c->vw + (size_t)px] = color;
}
static void draw_improvements(const canvas *c, const point m[4], uint32_t items, int light) {
    static const struct { uint32_t flag, color; int x, y, w, h; } marks[] = {
        {SMAC_ITEM_FARM, 0x8AB54AFFu, -4, -2, 2, 1}, {SMAC_ITEM_FARM, 0x76A447FFu, -3, 0, 2, 1},
        {SMAC_ITEM_MINE, 0x292124FFu, 3, 1, 2, 2}, {SMAC_ITEM_SOLAR | SMAC_ITEM_MIRROR, 0xFFD269FFu, 4, -1, 2, 1},
        {SMAC_ITEM_FOREST, 0x24492FFFu, -4, 1, 2, 2}, {SMAC_ITEM_FOREST, 0x305F38FFu, -2, 0, 2, 2},
        {SMAC_ITEM_MONOLITH, 0x94F4FFFFu, 0, -2, 2, 3}, {SMAC_ITEM_BOREHOLE, 0xEF8039FFu, 1, 1, 3, 2},
        {SMAC_ITEM_BOREHOLE, 0x43251FFFu, 1, 1, 1, 1}, {SMAC_ITEM_SUPPLY_POD, 0xDAE0E7FFu, -3, 1, 1, 1},
        {SMAC_ITEM_NUTRIENT_RES, 0xB9FA68FFu, -2, 2, 1, 1}, {SMAC_ITEM_MINERAL_RES, 0xE2B8A7FFu, 0, 2, 1, 1},
        {SMAC_ITEM_ENERGY_RES, 0xFFF078FFu, 2, 2, 1, 1}
    };
    for (int x = -6; x <= 6; ++x) {
        if (items & SMAC_ITEM_RIVER)
            improvement_pixel(c, m, x, x / 3, shade_rgb(0x4AB3E9FFu, light, 100));
        if (items & SMAC_ITEM_ROAD) {
            uint32_t gray = shade_rgb(0xABB0AEFFu, light, 100);
            improvement_pixel(c, m, x, x / 3 - 1, gray);
            improvement_pixel(c, m, x, -x / 3 + 1, gray);
        }
    }
    for (size_t i = 0; i < sizeof marks / sizeof marks[0]; ++i) {
        if (!(items & marks[i].flag)) continue;
        uint32_t color = shade_rgb(marks[i].color, light, 100);
        for (int dy = -marks[i].h; dy <= marks[i].h; ++dy) {
            int span = marks[i].w - abs(dy) * marks[i].w / marks[i].h;
            for (int dx = -span; dx <= span; ++dx)
                improvement_pixel(c, m, marks[i].x + dx, marks[i].y + dy, color);
        }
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
static void draw_base_and_units(const canvas *c, const smac_world *w, smac_iso_assets *a,
                                const smac_sim_base *b, const smac_sim_unit *u, int hud) {
    if (b && !hud) {
        diamond(c, 0, 1, 10, 4, smac_iso_faction_color(b->faction_id) << 8 | 255u);
        for (int y = -9; y <= 0; ++y)
            for (int x = -8; x <= 8; ++x)
                if (x * x + y * y <= 81)
                    pixel(c, x, y, x + y < -4 ? 0xAEDDE5FFu : 0x638896FFu);
    } else if (b) {
        char name[sizeof b->name + 1], pop[12];
        snprintf(name, sizeof name, "%.*s", (int)sizeof b->name, b->name);
        snprintf(pop, sizeof pop, "%u", (unsigned)b->pop_size);
        int badge = smac_iso_measure_text(a, pop) + 4, width = badge + smac_iso_measure_text(a, name) + 6;
        int line_h = a && a->has_font && a->font.line_height > 0 ? a->font.line_height : 7;
        int badge_h = line_h + 4;
        int64_t left = c->sx - width / 2, top = c->sy + 6;
        if (left >= INT32_MIN && left <= INT32_MAX - width &&
            top >= INT32_MIN && top <= INT32_MAX - badge_h) {
            smac_iso_draw_rect(c->fb, c->vw, c->vh, (int32_t)left, (int32_t)top, width, badge_h, 0x08101BD8u);
            smac_iso_draw_rect(c->fb, c->vw, c->vh, (int32_t)left, (int32_t)top, badge, badge_h,
                               smac_iso_faction_color(b->faction_id) << 8 | 255u);
            smac_iso_draw_text(a, c->fb, c->vw, c->vh, (int32_t)left + 2, (int32_t)top + 2, pop, 0xF5FAFFFFu);
            smac_iso_draw_text(a, c->fb, c->vw, c->vh, (int32_t)left + badge + 3, (int32_t)top + 2, name, 0xF5FAFFFFu);
        }
    }
    if (!u) return;
    unsigned slot = model_slot(w, u);
    uint32_t color = smac_iso_faction_color(u->faction_id);
    const smac_voxel_sprite *s = a && a->has_model[slot] ?
        smac_voxel_cache_get(&a->voxel_cache, slot + 1u, &a->models[slot], 0, 1, color, 48, 36) : NULL;
    int offset = b ? -3 : 4;
    if (hud) {
        int hp = u->max_hp > 0 && u->hp > 0 ? 14 * u->hp / u->max_hp : 0;
        int bar_y = s ? offset - 2 - s->anchor_y : -7;
        for (int x = 0; x < 14; ++x)
            pixel(c, x - 7, bar_y, x >= hp ? 0x26202AFFu : hp >= 10 ? 0x59DB65FFu : hp >= 5 ? 0xFFD34EFFu : 0xF55348FFu);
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
    int32_t *zrow = malloc(count * sizeof *zrow);
    int32_t *tile_base = w->tile_count ? malloc(w->tile_count * sizeof *tile_base) : NULL;
    int32_t *tile_unit = w->tile_count ? malloc(w->tile_count * sizeof *tile_unit) : NULL;
    if (!zrow || (w->tile_count && (!tile_base || !tile_unit))) {
        free(tile_unit);
        free(tile_base);
        free(zrow);
        return -1;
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
    for (size_t i = 0; i < count; ++i) { fb[i] = SHROUD; zrow[i] = INT32_MIN; }
    static const uint32_t fallback[] = {
        0x15334EFFu, 0x286481FFu, 0x887150FFu, 0x697944FFu, 0x3E743FFFu, 0xB39558FFu, 0x777779FFu, 0x995061FFu};
    for (c.pass = TERRAIN; c.pass <= HUD; ++c.pass)
        for (int32_t ty = ty_min; ty <= ty_max; ++ty)
            for (int64_t gx = gx_min + ((gx_min + ty) & 1); gx <= gx_max; gx += 2) {
                int32_t tx = wrapped_x(w, gx);
                size_t tile;
                point p[4];
                if (smac_world_tile_index(w, tx, ty, &tile) ||
                    tile_mesh(w, cam, &c, tx, ty, viewer_faction, gx, p, horiz_pad)) continue;
                const smac_sim_tile *t = &w->tiles[tile];
                c.row = ty;
                int explored = !viewer_faction || smac_world_tile_visible(w, tx, ty, viewer_faction);
                int sight = explored && (!viewer_faction || smac_world_tile_in_sight(w, tx, ty, viewer_faction));
                if (c.pass != TERRAIN) {
                    if (sight && (c.pass == OBJECTS ||
                        (c.sx >= 0 && c.sx < vw && c.cy >= 0 && c.cy < vh &&
                         zrow[(size_t)c.cy * vw + (size_t)c.sx] <= ty))) {
                        c.sy = c.cy;
                        int32_t bi = tile_base[tile], ui = tile_unit[tile];
                        const smac_sim_base *base = bi < 0 ? NULL : &w->bases[bi];
                        const smac_sim_unit *unit = ui < 0 ? NULL : &w->units[ui];
                        draw_base_and_units(&c, w, assets, base, unit, c.pass == HUD);
                    }
                    continue;
                }
                int light = max(55, min(145, 100 + (p[3].y - p[1].y) * 4 + (c.th + p[0].y - p[2].y) * 3));
                if (!sight) light = light * 52 / 100;
                enum smac_iso_biome b = pick_biome(t, sight);
                const smac_iso_swatch *s = explored && assets && assets->has_biome[b] ? &assets->biomes[b] : NULL;
                if (s && (!s->rgba || !s->width || !s->height)) s = NULL;
                uint32_t fill = explored ? shade_rgb(fallback[b], light, 100) : SHROUD;
                uint32_t edge = t->owner > 0 && (sight || t->owner == (int8_t)viewer_faction) ?
                    smac_iso_faction_color((uint8_t)t->owner) << 8 | 255u : 0x101822FFu;
                edge = explored ? shade_rgb(edge, light, 100) : 0;
                if (tx == cursor_x && ty == cursor_y) edge = 0xFFD848FFu;
                draw_tri(&c, p[0], p[1], p[3], s, fill, edge, light, tx, ty);
                draw_tri(&c, p[2], p[3], p[1], s, fill, edge, light, tx, ty);
                if (explored)
                    draw_improvements(&c, p, sight ? t->items :
                                      (t->items & (SMAC_ITEM_RIVER | SMAC_ITEM_MONOLITH | SMAC_ITEM_BONUS_RES)), light);
            }
    free(tile_unit);
    free(tile_base);
    free(zrow);
    return 0;
}
