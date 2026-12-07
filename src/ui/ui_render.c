/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/internal.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static const uint32_t steel = 0x101822FFu, edge = 0x3A5872FFu;
static const uint32_t focus = 0x48D0F0FFu, ink = 0xEDF4FFFFu;
static const uint32_t button_bg = 0x1C2A3AFFu;
static const uint32_t sea = 0x163A64FFu, land = 0x3A6838FFu;

typedef struct {
    smac_iso_assets *assets;
    uint32_t *fb;
    unsigned vw, vh;
} canvas;

static uint32_t scale_rgba(uint32_t rgba, unsigned pct)
{
    uint32_t r = (((rgba >> 24) & 0xFFu) * pct) / 100u;
    uint32_t g = (((rgba >> 16) & 0xFFu) * pct) / 100u;
    uint32_t b = (((rgba >> 8) & 0xFFu) * pct) / 100u;
    if (r > 255u) r = 255u;
    if (g > 255u) g = 255u;
    if (b > 255u) b = 255u;
    return (r << 24) | (g << 16) | (b << 8) | (rgba & 0xFFu);
}

void smac_ui_draw_panel(uint32_t *fb, unsigned vw, unsigned vh, smac_ui_rect r,
                       uint32_t bg_rgba, uint32_t border_rgba)
{
    if (!fb || r.w <= 0 || r.h <= 0) return;
    if (r.w >= 12 && r.h >= 12) {
        int64_t left = r.x + 3 < 0 ? 0 : (int64_t)r.x + 3;
        int64_t top = r.y + 3 < 0 ? 0 : (int64_t)r.y + 3;
        int64_t right = (int64_t)r.x + r.w - 3;
        int64_t bottom = (int64_t)r.y + r.h - 3;
        if (right > vw) right = vw;
        if (bottom > vh) bottom = vh;
        uint32_t odd_bg = scale_rgba(bg_rgba, 82u);
        for (int64_t y = top; y < bottom; ++y)
            for (int64_t x = left; x < right; ++x)
                fb[(size_t)y * vw + (size_t)x] = (y & 1) ? odd_bg : bg_rgba;

        smac_iso_draw_rect(fb, vw, vh, r.x, r.y, r.w, 1, 0x5B748AFFu);
        smac_iso_draw_rect(fb, vw, vh, r.x, r.y, 1, r.h, 0x5B748AFFu);
        smac_iso_draw_rect(fb, vw, vh, r.x, r.y + r.h - 1, r.w, 1, 0x0B131CFFu);
        smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 1, r.y, 1, r.h, 0x0B131CFFu);

        smac_iso_draw_rect(fb, vw, vh, r.x + 1, r.y + 1, r.w - 2, 1, 0x3A5066FFu);
        smac_iso_draw_rect(fb, vw, vh, r.x + 1, r.y + 1, 1, r.h - 2, 0x3A5066FFu);
        smac_iso_draw_rect(fb, vw, vh, r.x + 1, r.y + r.h - 2, r.w - 2, 1, 0x162230FFu);
        smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 2, r.y + 1, 1, r.h - 2, 0x162230FFu);

        smac_iso_draw_rect(fb, vw, vh, r.x + 2, r.y + 2, r.w - 4, 1, border_rgba);
        smac_iso_draw_rect(fb, vw, vh, r.x + 2, r.y + r.h - 3, r.w - 4, 1, border_rgba);
        smac_iso_draw_rect(fb, vw, vh, r.x + 2, r.y + 2, 1, r.h - 4, border_rgba);
        smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 3, r.y + 2, 1, r.h - 4, border_rgba);
        return;
    }
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y, r.w, r.h, bg_rgba);
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y, r.w, 1, border_rgba);
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y + r.h - 1, r.w, 1, border_rgba);
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y, 1, r.h, border_rgba);
    smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 1, r.y, 1, r.h, border_rgba);
}

static void panel(canvas c, smac_ui_rect r, uint32_t bg, uint32_t border)
{
    smac_ui_draw_panel(c.fb, c.vw, c.vh, r, bg, border);
}

static void draw_scanline_panel(uint32_t *fb, unsigned vw, unsigned vh, smac_ui_rect r,
                                uint32_t even_rgba, uint32_t odd_rgba)
{
    if (!fb || r.w <= 0 || r.h <= 0) return;
    int64_t left = r.x < 0 ? 0 : r.x;
    int64_t top = r.y < 0 ? 0 : r.y;
    int64_t right = (int64_t)r.x + r.w, bottom = (int64_t)r.y + r.h;
    if (right > vw) right = vw;
    if (bottom > vh) bottom = vh;
    for (int64_t y = top; y < bottom; ++y)
        for (int64_t x = left; x < right; ++x)
            fb[(size_t)y * vw + (size_t)x] = (y & 1) ? odd_rgba : even_rgba;
}

static void draw_label_ex(smac_iso_assets *assets, int font_role, uint32_t *fb,
                          unsigned vw, unsigned vh, smac_ui_rect r, const char *s,
                          int center, uint32_t rgba)
{
    int32_t height = 7;
    if (assets) {
        if (font_role == SMAC_ISO_FONT_TITLE && assets->has_title_font)
            height = assets->title_font.pixel_size;
        else if ((font_role == SMAC_ISO_FONT_TITLE || font_role == SMAC_ISO_FONT_BOLD) &&
                 assets->has_bold_font)
            height = assets->bold_font.pixel_size;
        else if (assets->has_font)
            height = assets->font.pixel_size;
    }
    if (height > r.h) { assets = NULL; height = 7; }
    if (r.w <= 0 || r.h < height || !s || !*s) return;
    char buf[192];
    size_t len = 0;
    while (len < sizeof buf - 1 && s[len]) ++len;
    while (len && ((unsigned char)s[len] & 0xC0) == 0x80) --len;
    memcpy(buf, s, len);
    buf[len] = '\0';
    while (len && smac_iso_measure_text_ex(assets, font_role, buf) > r.w) {
        do { --len; } while (len && ((unsigned char)buf[len] & 0xC0) == 0x80);
        buf[len] = '\0';
    }
    int32_t width = smac_iso_measure_text_ex(assets, font_role, buf);
    smac_iso_draw_text_ex(assets, font_role, fb, vw, vh,
                          r.x + (center ? (r.w - width) / 2 : 0),
                          r.y + (r.h - height) / 2, buf, rgba);
}

void smac_ui_draw_label(smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh,
                        smac_ui_rect r, const char *s, int center)
{
    int32_t height = assets && assets->has_font ? assets->font.pixel_size : 7;
    if (r.w <= 0 || r.h < height || !s || !*s) return;
    char buf[192];
    size_t len = 0;
    while (len < sizeof buf - 1 && s[len]) ++len;
    while (len && ((unsigned char)s[len] & 0xC0) == 0x80) --len;
    memcpy(buf, s, len);
    buf[len] = '\0';
    while (buf[0] != '\0' && smac_iso_measure_text(assets, buf) > r.w) {
        do { --len; } while (len && ((unsigned char)buf[len] & 0xC0) == 0x80);
        buf[len] = '\0';
    }
    int32_t width = smac_iso_measure_text(assets, buf);
    smac_iso_draw_text(assets, fb, vw, vh, r.x + (center ? (r.w - width) / 2 : 0),
                       r.y + (r.h - height) / 2, buf, ink);
}

static void label(canvas c, smac_ui_rect r, const char *s, int center)
{
    smac_ui_draw_label(c.assets, c.fb, c.vw, c.vh, r, s, center);
}

void smac_ui_draw_button(smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh,
                         smac_ui_rect r, const char *s, int selected)
{
    if (!fb || r.w <= 0 || r.h <= 0) return;
    uint32_t even_bg = selected ? 0x26445CFFu : 0x1A2A3BFFu;
    uint32_t odd_bg = scale_rgba(even_bg, 85u);
    int64_t left = r.x + 2 < 0 ? 0 : (int64_t)r.x + 2;
    int64_t top = r.y + 2 < 0 ? 0 : (int64_t)r.y + 2;
    int64_t right = (int64_t)r.x + r.w - 2;
    int64_t bottom = (int64_t)r.y + r.h - 2;
    if (right > vw) right = vw;
    if (bottom > vh) bottom = vh;
    for (int64_t y = top; y < bottom; ++y)
        for (int64_t x = left; x < right; ++x)
            fb[(size_t)y * vw + (size_t)x] = (y & 1) ? odd_bg : even_bg;

    uint32_t hi = selected ? focus : 0x64829CFFu;
    uint32_t lo = 0x0B131CFFu;
    uint32_t rim = selected ? focus : edge;
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y, r.w, 1, hi);
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y, 1, r.h, hi);
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y + r.h - 1, r.w, 1, lo);
    smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 1, r.y, 1, r.h, lo);
    if (r.w >= 6 && r.h >= 6) {
        smac_iso_draw_rect(fb, vw, vh, r.x + 1, r.y + 1, r.w - 2, 1, rim);
        smac_iso_draw_rect(fb, vw, vh, r.x + 1, r.y + r.h - 2, r.w - 2, 1, rim);
        smac_iso_draw_rect(fb, vw, vh, r.x + 1, r.y + 1, 1, r.h - 2, rim);
        smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 2, r.y + 1, 1, r.h - 2, rim);
    }
    draw_label_ex(assets, selected ? SMAC_ISO_FONT_BOLD : SMAC_ISO_FONT_UI,
                  fb, vw, vh, r, s, 1, selected ? 0xFFFFFFFFu : ink);
}

static void button(canvas c, smac_ui_rect r, const char *s, int selected)
{
    smac_ui_draw_button(c.assets, c.fb, c.vw, c.vh, r, s, selected);
}

static uint32_t faction_color(canvas c, uint8_t faction)
{
    return (smac_iso_faction_color_ex(c.assets, faction, SMAC_ISO_COLOR_PRIMARY) << 8) | 0xFFu;
}

static void draw_minimap(canvas c, smac_ui_rect r, const smac_world *w, uint8_t f,
                          const smac_iso_camera *cam, unsigned map_vh, uint32_t border_rgba)
{
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y, r.w, r.h, 0x060A10FFu);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y, r.w, 1, border_rgba);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y + r.h - 1, r.w, 1, border_rgba);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y, 1, r.h, border_rgba);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + r.w - 1, r.y, 1, r.h, border_rgba);
    int32_t width = r.w - 2, height = r.h - 2;
    uint32_t cols = w->axis_x / 2u, rows = w->axis_y;
    if (!cols || !rows || width <= 0 || height <= 0) return;
    int32_t x_start = r.x + 1 < 0 ? -(r.x + 1) : 0;
    int32_t x_end = (int64_t)r.x + 1 + width > (int64_t)c.vw ? (int32_t)c.vw - (r.x + 1) : width;
    int32_t y_start = r.y + 1 < 0 ? -(r.y + 1) : 0;
    int32_t y_end = (int64_t)r.y + 1 + height > (int64_t)c.vh ? (int32_t)c.vh - (r.y + 1) : height;
    for (int32_t y = y_start; y < y_end; ++y) {
        int32_t ty = (int32_t)((uint64_t)y * rows / height);
        int32_t odd = ty & 1;
        size_t row_off = (size_t)(r.y + 1 + y) * c.vw + (size_t)(r.x + 1);
        for (int32_t x = x_start; x < x_end; ++x) {
            int32_t tx = (int32_t)(2 * ((uint64_t)x * cols / width)) + odd;
            uint32_t color = 0x06080CFFu;
            if (!f || smac_world_tile_visible(w, tx, ty, f)) {
                const smac_sim_tile *t = smac_world_tile_at_const(w, tx, ty);
                color = t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX ? sea :
                        (t->items & SMAC_ITEM_FUNGUS) ? 0x7A2E58FFu : land;
            }
            c.fb[row_off + (size_t)x] = color;
        }
    }
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->x < 0 || (uint32_t)b->x >= w->axis_x ||
            (f && (!smac_world_tile_visible(w, b->x, b->y, f) ||
                   !smac_world_tile_in_sight(w, b->x, b->y, f)))) continue;
        /* Invert the pixel-to-tile sampling intervals to paint sampled bases. */
        int32_t x0 = (int32_t)(((uint64_t)(b->x / 2) * width + cols - 1) / cols);
        int32_t x1 = (int32_t)(((uint64_t)(b->x / 2 + 1) * width + cols - 1) / cols);
        int32_t y0 = (int32_t)(((uint64_t)b->y * height + rows - 1) / rows);
        int32_t y1 = (int32_t)(((uint64_t)(b->y + 1) * height + rows - 1) / rows);
        smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + 1 + x0, r.y + 1 + y0,
                           x1 - x0, y1 - y0, faction_color(c, b->faction_id));
    }
    int32_t tw = cam->tile_w ? cam->tile_w : SMAC_ISO_DEFAULT_TILE_W;
    int32_t th = cam->tile_h ? cam->tile_h : SMAC_ISO_DEFAULT_TILE_H;
    int32_t hw = tw / 2, hh = th / 2;
    if (hw <= 0 || hh <= 0) return;
    /* Project the flat camera footprint; split its edges at the world seam. */
    int64_t world_px = (int64_t)w->axis_x * hw;
    int64_t left_px = (int64_t)cam->center_x * hw + cam->pan_px_x - c.vw / 2;
    left_px = (left_px % world_px + world_px) % world_px;
    int32_t x0 = (int32_t)(left_px * width / world_px);
    int64_t footprint_w = ((int64_t)c.vw * width + world_px - 1) / world_px;
    if (footprint_w < 1) footprint_w = 1;
    if (footprint_w >= width) { footprint_w = width; x0 = 0; }
    int32_t box_w = (int32_t)footprint_w;
    int64_t world_py = (int64_t)rows * hh;
    int64_t top_px = (int64_t)cam->center_y * hh + cam->pan_px_y - map_vh / 2;
    int64_t bottom_px = top_px + map_vh;
    if (top_px < 0) top_px = 0;
    if (top_px >= world_py) top_px = world_py - 1;
    if (bottom_px < 0) bottom_px = 0;
    if (bottom_px >= world_py) bottom_px = world_py - 1;
    int32_t y0 = (int32_t)(top_px * height / world_py);
    int32_t y1 = (int32_t)(bottom_px * height / world_py);
    if (y1 < y0) y1 = y0;
    for (int32_t i = 0; i < box_w; ++i) {
        int32_t x = (x0 + i) % width;
        smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + 1 + x, r.y + 1 + y0, 1, 1, 0xE8F4FFFFu);
        smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + 1 + x, r.y + 1 + y1, 1, 1, 0xE8F4FFFFu);
    }
    int32_t x1 = (x0 + box_w - 1) % width;
    for (int32_t y = y0; y <= y1; ++y) {
        smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + 1 + x0, r.y + 1 + y, 1, 1, 0xE8F4FFFFu);
        smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + 1 + x1, r.y + 1 + y, 1, 1, 0xE8F4FFFFu);
    }
}

static void draw_bars(canvas c, const smac_ui_layout *lay, const smac_ui_state *ui,
                      const smac_world *w, const smac_sim_faction *f)
{
    char s[192];
    smac_ui_rect top = lay->top_bar, bottom = lay->bottom_bar;
    panel(c, top, steel, edge);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, top.x + 1, top.y + 1,
                       top.w >= 8 ? 6 : top.w - 2, top.h - 2, faction_color(c, ui->viewer_faction));
    snprintf(s, sizeof s, "%s  MY %" PRIu32 "  E:%" PRId32 "  T:%" PRIu32,
             f && f->formal_name[0] ? f->formal_name : "Player", w->year,
             f ? f->energy_credits : 0, f ? f->tech_count : 0);
    label(c, (smac_ui_rect){top.x + 12, top.y + 1, top.w - 18, top.h - 2}, s, 0);
    const char *status = ui->editor_paint_mode && !ui->status_msg[0] ? "PAINT" : ui->status_msg;
    int32_t status_w = smac_iso_measure_text(c.assets, status);
    if (status_w && status_w + smac_iso_measure_text(c.assets, s) + 24 <= top.w)
        label(c, (smac_ui_rect){top.x + top.w - status_w - 6, top.y + 1,
                              status_w, top.h - 2}, status, 0);

    panel(c, bottom, steel, edge);
    const smac_sim_unit *u = smac_ui_find_unit(w, ui->selected_unit_id);
    int32_t x = ui->cursor_x, y = ui->cursor_y;
    smac_tile_yield yield;
    if (u && u->faction_id == ui->viewer_faction) {
        snprintf(s, sizeof s, "%s HP:%d/%d MV:%d",
                 u->proto_id < w->proto_count ? w->protos[u->proto_id].name : "Unit",
                 u->hp, u->max_hp, u->moves_thirds / 3);
    } else if (smac_world_tile_in_sight(w, x, y, ui->viewer_faction) &&
               smac_world_tile_yield(w, x, y, ui->viewer_faction, &yield) == 0) {
        snprintf(s, sizeof s, "Tile (%" PRId32 ",%" PRId32 ") N:%" PRId32
                 " M:%" PRId32 " E:%" PRId32, x, y, yield.nutrients, yield.minerals, yield.energy);
    } else if (smac_world_tile_visible(w, x, y, ui->viewer_faction)) {
        snprintf(s, sizeof s, "Tile (%" PRId32 ",%" PRId32 ") Explored", x, y);
    } else {
        strcpy(s, "Unexplored");
    }
    label(c, (smac_ui_rect){bottom.x + 6, bottom.y + 1,
                          lay->bar_buttons[0].x - bottom.x - 12, bottom.h - 2}, s, 0);
    for (unsigned i = 0; i < SMAC_UI_BAR_COUNT; ++i) {
        const char *bar_label = i == SMAC_UI_BAR_END_TURN && ui->confirm_end_turn
            ? "End Turn?" : smac_ui_bar_label(i);
        button(c, lay->bar_buttons[i], bar_label, ui->bar_focus && ui->bar_index == i);
    }
}

typedef struct {
    int32_t width, height, top;
    int32_t bezel_width, bezel_height;
} console_scale;

static int32_t console_x(console_scale scale, int32_t x)
{
    return (int32_t)((int64_t)x * scale.width / scale.bezel_width);
}

static int32_t console_y(console_scale scale, int32_t y)
{
    return scale.top + (int32_t)((int64_t)y * scale.height / scale.bezel_height);
}

static smac_ui_rect console_rect(console_scale scale, int32_t x, int32_t y,
                                int32_t right, int32_t bottom)
{
    int32_t left = console_x(scale, x), top = console_y(scale, y);
    return (smac_ui_rect){left, top, console_x(scale, right) - left,
                          console_y(scale, bottom) - top};
}

static void console_label_colored(canvas c, console_scale scale, int32_t x, int32_t y,
                                  int32_t right, int32_t bottom, const char *s,
                                  int font_role, uint32_t rgba, int center)
{
    smac_ui_rect r = console_rect(scale, x, y, right, bottom);
    draw_label_ex(c.assets, font_role, c.fb, c.vw, c.vh, r, s, center, rgba);
}

static void console_label(canvas c, console_scale scale, int32_t x, int32_t y,
                          int32_t right, int32_t bottom, const char *s)
{
    console_label_colored(c, scale, x, y, right, bottom, s,
                          SMAC_ISO_FONT_UI, 0x68CC6AFFu, 0);
}

static void draw_console_unit(canvas c, smac_ui_rect r, const smac_sim_unit *u,
                              const smac_sim_proto *p, const smac_ui_state *ui)
{
    unsigned slot = SMAC_ISO_MODEL_INFANTRY;
    if (p && p->plan == 8) slot = SMAC_ISO_MODEL_COLONY;
    else if (p && p->plan == 9) slot = SMAC_ISO_MODEL_FORMER;
    else if (!u->faction_id || (p && p->is_psi_weapon)) slot = SMAC_ISO_MODEL_NATIVE;
    else if (p && p->triad == 2) slot = SMAC_ISO_MODEL_AIR;
    else if (p && p->triad == 1) slot = SMAC_ISO_MODEL_FOIL;
    else if (p && p->speed >= 2) slot = SMAC_ISO_MODEL_ROVER;

    smac_iso_assets *a = c.assets;
    uint32_t frame_idx = (a && a->has_model[slot] && a->models[slot].frame_count > 1u && ui->anim_tick > 0u)
        ? ((ui->anim_tick / 6u + u->id) % a->models[slot].frame_count) : 0u;
    if (!a || !a->has_model[slot]) return;
    uint32_t rgb = smac_iso_faction_color_ex(a, u->faction_id, SMAC_ISO_COLOR_VEHICLE);
    const smac_voxel_sprite *s = smac_voxel_cache_get(&a->voxel_cache, slot + 1u,
                                                    &a->models[slot], frame_idx, 1, rgb, 56, 42);
    if (!s) return;
    smac_iso_sprite sprite = {.rgba = s->rgba, .w = s->width, .h = s->height};
    int32_t x = r.x + (r.w - (int32_t)s->width) / 2;
    int32_t y = r.y + (r.h - (int32_t)s->height) / 2;
    smac_iso_blit_sprite(c.fb, c.vw, c.vh, &sprite, x, y, s->width, s->height);
}

static const char *tile_terrain_desc(const smac_sim_tile *t)
{
    if (!t) return "";
    if (t->altitude_level <= 1) return "Ocean";
    if (t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX) return "Shelf";
    if (t->rockiness >= 2)
        return t->rainfall_raw >= 0x80u ? "Rocky & Rainy" :
               t->rainfall_raw >= 0x40u ? "Rocky & Moist" : "Rocky & Arid";
    if (t->rockiness == 1)
        return t->rainfall_raw >= 0x80u ? "Roll & Rainy" :
               t->rainfall_raw >= 0x40u ? "Roll & Moist" : "Roll & Arid";
    return t->rainfall_raw >= 0x80u ? "Flat & Rainy" :
           t->rainfall_raw >= 0x40u ? "Flat & Moist" : "Flat & Arid";
}

static const char *unit_morale_name(uint8_t morale)
{
    static const char *const names[] = {
        "Very Green", "Green", "Disciplined", "Hardened",
        "Veteran", "Commando", "Elite"
    };
    return names[morale < 7 ? morale : 6];
}

static const char *unit_order_desc(const smac_sim_unit *u)
{
    if (!u) return "";
    if (u->order >= SMAC_ORDER_TERRAFORM_BASE) return "Terraforming";
    switch (u->order) {
    case SMAC_ORDER_HOLD: return "Hold";
    case SMAC_ORDER_SENTRY: return "Sentry";
    case SMAC_ORDER_NONE: return "No Orders";
    default: return "Ready";
    }
}

static const char *tile_special_desc(const smac_sim_tile *t)
{
    if (!t) return NULL;
    if (t->items & SMAC_ITEM_BOREHOLE) return "Thermal Borehole";
    if (t->items & SMAC_ITEM_MONOLITH) return "Monolith";
    if (t->items & SMAC_ITEM_SUPPLY_POD) return "Unity Pod";
    if (t->items & SMAC_ITEM_FUNGUS) return "Xenofungus";
    if (t->items & SMAC_ITEM_SOLAR) return "Solar Collector";
    if (t->items & SMAC_ITEM_MINE) return "Mine";
    if (t->items & SMAC_ITEM_ENRICHER) return "Soil Enricher";
    if (t->items & SMAC_ITEM_FARM) return "Farm";
    if (t->items & SMAC_ITEM_FOREST) return "Forest";
    if (t->items & SMAC_ITEM_MAGTUBE) return "Mag Tube";
    if (t->items & SMAC_ITEM_ROAD) return "Road";
    if (t->items & SMAC_ITEM_RIVER) return "River";
    return NULL;
}

static void draw_crt_outline(canvas c, smac_ui_rect r, uint32_t border)
{
    if (r.w <= 1 || r.h <= 1) return;
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y, r.w, 1, border);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y + r.h - 1, r.w, 1, border);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y, 1, r.h, border);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + r.w - 1, r.y, 1, r.h, border);
}

static void draw_lavender_btn(canvas c, smac_ui_rect r, const char *s)
{
    if (r.w <= 0 || r.h <= 0) return;
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y, r.w, r.h, 0x7884BCFFu);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y, r.w, 1, 0xA4B0E4FFu);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y, 1, r.h, 0xA4B0E4FFu);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y + r.h - 1, r.w, 1, 0x343B64FFu);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + r.w - 1, r.y, 1, r.h, 0x343B64FFu);
    draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh, r, s, 1, 0x080C12FFu);
}

static void draw_console_left(canvas c, console_scale scale, const smac_ui_layout *lay,
                              const smac_ui_state *ui, const smac_world *w, uint8_t id)
{
    char s[192];
    int32_t x = ui->cursor_x, y = ui->cursor_y;
    const smac_sim_unit *u = smac_ui_find_unit(w, ui->selected_unit_id);
    const smac_sim_tile *tile = smac_world_tile_at_const(w, x, y);
    int explored = tile && (!id || smac_world_tile_visible(w, x, y, id));
    int in_sight = explored && (!id || smac_world_tile_in_sight(w, x, y, id));
    smac_tile_yield yield;
    draw_crt_outline(c, console_rect(scale, 9, 64, 125, 242), 0x284C54FFu);
    draw_crt_outline(c, console_rect(scale, 129, 64, 240, 242), 0x284C54FFu);

    if (u && (!id || u->faction_id == id)) {
        const smac_sim_proto *p = u->proto_id < w->proto_count ? &w->protos[u->proto_id] : NULL;
        draw_console_unit(c, console_rect(scale, 24, 66, 122, 128), u, p, ui);
        smac_ui_rect hp = console_rect(scale, 13, 68, 18, 108);
        smac_iso_draw_rect(c.fb, c.vw, c.vh, hp.x, hp.y, hp.w, hp.h, 0x080C10FFu);
        if (hp.w > 2 && hp.h > 2) {
            int32_t hp_h = u->max_hp > 0 ? (int32_t)((int64_t)(hp.h - 2) * u->hp / u->max_hp) : 0;
            if (hp_h < 0) hp_h = 0;
            if (hp_h > hp.h - 2) hp_h = hp.h - 2;
            smac_iso_draw_rect(c.fb, c.vw, c.vh, hp.x + 1, hp.y + 1,
                               hp.w - 2, hp.h - 2, 0x18301AFFu);
            smac_iso_draw_rect(c.fb, c.vw, c.vh, hp.x + 1, hp.y + hp.h - 1 - hp_h,
                               hp.w - 2, hp_h, 0x94EE96FFu);
        }
        const char *order = u->order >= SMAC_ORDER_TERRAFORM_BASE ? "f" :
                            u->order == SMAC_ORDER_HOLD ? "H" :
                            u->order == SMAC_ORDER_SENTRY ? "L" : "-";
        smac_ui_rect ob = console_rect(scale, 20, 68, 33, 82);
        smac_iso_draw_rect(c.fb, c.vw, c.vh, ob.x, ob.y, ob.w, ob.h, 0x080C10FFu);
        if (ob.w > 2 && ob.h > 2)
            smac_iso_draw_rect(c.fb, c.vw, c.vh, ob.x + 1, ob.y + 1,
                               ob.w - 2, ob.h - 2, faction_color(c, u->faction_id));
        draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh, ob, order, 1, 0xF5FAFFFFu);

        console_label_colored(c, scale, 12, 132, 124, 148, p ? p->name : "Unit",
                              SMAC_ISO_FONT_UI, 0x94EE96FFu, 0);
        if (p) {
            snprintf(s, sizeof s, "(%d-%d-%u)", p->offense, p->defense, (unsigned)p->speed);
            console_label(c, scale, 12, 148, 124, 164, s);
        }
        console_label_colored(c, scale, 12, 164, 124, 180, unit_morale_name(u->morale),
                              SMAC_ISO_FONT_UI, 0xDCA850FFu, 0);
        const char *home = (u->home_base_id >= 0 && (size_t)u->home_base_id < w->base_count &&
                            w->bases[u->home_base_id].alive)
                           ? w->bases[u->home_base_id].name : "Independent";
        console_label(c, scale, 12, 180, 124, 196, home);
        if (u->moves_thirds % 3)
            snprintf(s, sizeof s, "Moves: %d %d/3", u->moves_thirds / 3, u->moves_thirds % 3);
        else
            snprintf(s, sizeof s, "Moves: %d", u->moves_thirds / 3);
        console_label(c, scale, 12, 196, 124, 212, s);
        console_label_colored(c, scale, 12, 212, 124, 228, unit_order_desc(u),
                              SMAC_ISO_FONT_UI, 0x7CD8C8FFu, 0);
    } else {
        console_label_colored(c, scale, 12, 82, 124, 98, "No Active Unit",
                              SMAC_ISO_FONT_UI, 0x78A898FFu, 1);
        console_label(c, scale, 12, 102, 124, 118, "Select unit or");
        console_label(c, scale, 12, 118, 124, 134, "click map tile");
    }

    if (explored) {
        smac_ui_rect pv = lay->console_tile_preview;
        smac_iso_draw_tile_preview(w, c.assets, x, y, id, c.fb, c.vw, c.vh,
                                   pv.x + pv.w / 2, pv.y + pv.h / 2,
                                   pv.w / 2 - 6, pv.h / 2 - 4);
        console_label_colored(c, scale, 134, 138, 236, 154, tile_terrain_desc(tile),
                              SMAC_ISO_FONT_UI, 0x94EE96FFu, 0);
        int32_t elev_m = tile->contour ? ((int32_t)tile->contour - 60) * 50 :
                                       ((int32_t)tile->altitude_level - 3) * 1000;
        snprintf(s, sizeof s, "Elev: %" PRId32 "m", elev_m);
        console_label(c, scale, 134, 154, 236, 170, s);
        if (in_sight && smac_world_tile_yield(w, x, y, id, &yield) == 0) {
            snprintf(s, sizeof s, "N:%" PRId32 " M:%" PRId32 " E:%" PRId32,
                     yield.nutrients, yield.minerals, yield.energy);
            console_label(c, scale, 134, 170, 236, 186, s);
        } else {
            console_label(c, scale, 134, 170, 236, 186, "Fog of war");
        }
        const char *spec = tile_special_desc(tile);
        if (spec)
            console_label_colored(c, scale, 134, 186, 236, 202, spec,
                                  SMAC_ISO_FONT_UI, 0xDCA850FFu, 0);
        snprintf(s, sizeof s, "(%" PRId32 ",%" PRId32 ")", x, y);
        console_label_colored(c, scale, 134, 222, 236, 238, s,
                              SMAC_ISO_FONT_UI, 0x94EE96FFu, 1);
    } else {
        console_label_colored(c, scale, 134, 96, 236, 114, "Unexplored",
                              SMAC_ISO_FONT_UI, 0x78A898FFu, 1);
    }
}

static uint32_t gather_tile_stack(const smac_world *w, int32_t x, int32_t y,
                                  uint8_t viewer_faction, uint8_t map_viewer,
                                  const smac_sim_base **out_base,
                                  const smac_sim_unit **out_units, size_t max_units)
{
    *out_base = NULL;
    uint32_t count = 0;
    if (!w || (map_viewer && !smac_world_tile_visible(w, x, y, map_viewer))) return 0;
    int in_sight = !map_viewer || smac_world_tile_in_sight(w, x, y, map_viewer);
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (b->alive && b->x == x && b->y == y &&
            (!viewer_faction || b->faction_id == viewer_faction || in_sight)) {
            *out_base = b;
            break;
        }
    }
    for (size_t i = 0; i < w->unit_count && count < max_units; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->x != x || u->y != y) continue;
        if (viewer_faction && u->faction_id != viewer_faction && !in_sight) continue;
        out_units[count++] = u;
    }
    return count;
}

static void draw_stack_card(canvas c, smac_ui_rect r, const smac_ui_state *ui,
                            const smac_world *w, const smac_sim_base *b,
                            const smac_sim_unit *u, int is_colony_action, int focused)
{
    uint32_t bg = (u && u->id == ui->selected_unit_id) ? 0x132638FFu :
                  (b || u || is_colony_action) ? 0x0A1520FFu : 0x060C14FFu;
    uint32_t rim = focused ? focus : (u && u->id == ui->selected_unit_id) ? 0xDCA850FFu : 0x264854FFu;
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y, r.w, r.h, bg);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y, r.w, 1, rim);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y + r.h - 1, r.w, 1, rim);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y, 1, r.h, rim);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + r.w - 1, r.y, 1, r.h, rim);

    if (b) {
        unsigned tier = (unsigned)(b->pop_size / 3u);
        if (tier > 5u) tier = 5u;
        const smac_iso_sprite *bsp = (b->faction_id < 8 && c.assets)
            ? &c.assets->faction_art[b->faction_id].base_sprites[tier][0] : NULL;
        int32_t area_h = r.h - 15;
        if (bsp && bsp->rgba && bsp->w && bsp->h && area_h > 8) {
            uint32_t dw = (uint32_t)(r.w - 12);
            uint32_t dh = (uint32_t)(area_h - 4);
            smac_iso_blit_sprite(c.fb, c.vw, c.vh, bsp,
                                 r.x + (r.w - (int32_t)dw) / 2,
                                 r.y + 2 + (area_h - (int32_t)dh) / 2, dw, dh);
        } else {
            smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + 12, r.y + 8, r.w - 24, area_h - 12,
                               faction_color(c, b->faction_id));
        }
        char pop[16];
        snprintf(pop, sizeof pop, "%u", (unsigned)b->pop_size);
        smac_ui_rect pb = {r.x + 3, r.y + 3, 14, 12};
        smac_iso_draw_rect(c.fb, c.vw, c.vh, pb.x, pb.y, pb.w, pb.h, faction_color(c, b->faction_id));
        draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh, pb, pop, 1, 0xFFFFFFFFu);
        draw_label_ex(c.assets, SMAC_ISO_FONT_UI, c.fb, c.vw, c.vh,
                      (smac_ui_rect){r.x + 2, r.y + r.h - 14, r.w - 4, 13},
                      b->name, 1, 0x94EE96FFu);
    } else if (u) {
        const smac_sim_proto *p = u->proto_id < w->proto_count ? &w->protos[u->proto_id] : NULL;
        unsigned slot = SMAC_ISO_MODEL_INFANTRY;
        if (p && p->plan == 8) slot = SMAC_ISO_MODEL_COLONY;
        else if (p && p->plan == 9) slot = SMAC_ISO_MODEL_FORMER;
        else if (!u->faction_id || (p && p->is_psi_weapon)) slot = SMAC_ISO_MODEL_NATIVE;
        else if (p && p->triad == 2) slot = SMAC_ISO_MODEL_AIR;
        else if (p && p->triad == 1) slot = SMAC_ISO_MODEL_FOIL;
        else if (p && p->speed >= 2) slot = SMAC_ISO_MODEL_ROVER;
        if (c.assets && c.assets->has_model[slot]) {
            uint32_t rgb = smac_iso_faction_color_ex(c.assets, u->faction_id, SMAC_ISO_COLOR_VEHICLE);
            uint32_t fidx = (c.assets->models[slot].frame_count > 1u && ui->anim_tick > 0u)
                ? ((ui->anim_tick / 6u + u->id) % c.assets->models[slot].frame_count) : 0u;
            const smac_voxel_sprite *vs = smac_voxel_cache_get(
                &c.assets->voxel_cache, slot + 1u, &c.assets->models[slot], fidx, 1, rgb, 38, 28);
            if (vs) {
                smac_iso_sprite sp = {.rgba = vs->rgba, .w = vs->width, .h = vs->height};
                smac_iso_blit_sprite(c.fb, c.vw, c.vh, &sp,
                                     r.x + (r.w - (int32_t)vs->width) / 2,
                                     r.y + ((r.h - 15) - (int32_t)vs->height) / 2,
                                     vs->width, vs->height);
            }
        }
        smac_ui_rect hp = {r.x + 3, r.y + 4, 3, r.h - 20};
        if (hp.h > 4) {
            int32_t fill_h = u->max_hp > 0 ? (int32_t)((int64_t)hp.h * u->hp / u->max_hp) : 0;
            if (fill_h > hp.h) fill_h = hp.h;
            smac_iso_draw_rect(c.fb, c.vw, c.vh, hp.x, hp.y, hp.w, hp.h, 0x1A2E20FFu);
            smac_iso_draw_rect(c.fb, c.vw, c.vh, hp.x, hp.y + hp.h - fill_h, hp.w, fill_h, 0x94EE96FFu);
        }
        draw_label_ex(c.assets, SMAC_ISO_FONT_UI, c.fb, c.vw, c.vh,
                      (smac_ui_rect){r.x + 2, r.y + r.h - 14, r.w - 4, 13},
                      p ? p->name : "Unit", 1,
                      u->id == ui->selected_unit_id ? 0xFFFFFFFFu : 0x68CC6AFFu);
    } else if (is_colony_action) {
        draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh,
                      (smac_ui_rect){r.x + 4, r.y + 8, r.w - 8, 18},
                      "FOUND", 1, 0xDCA850FFu);
        draw_label_ex(c.assets, SMAC_ISO_FONT_UI, c.fb, c.vw, c.vh,
                      (smac_ui_rect){r.x + 4, r.y + 28, r.w - 8, 18},
                      "BASE", 1, 0x94EE96FFu);
    }
}

static void draw_console(canvas c, const smac_ui_layout *lay, const smac_ui_state *ui,
                         const smac_world *w, const smac_sim_faction *f, uint8_t id,
                         uint8_t map_viewer)
{
    const smac_iso_sprite *bezel = &c.assets->console_bezel;
    int32_t by = lay->console_panel.y;
    uint32_t bh = (uint32_t)lay->console_panel.h;
    console_scale scale = {(int32_t)c.vw, (int32_t)bh, by, SMAC_UI_CONSOLE_REF_W, SMAC_UI_CONSOLE_REF_H};
    const smac_ui_rect backings[] = {
        console_rect(scale, 5, 57, 243, 250),
        console_rect(scale, 244, 67, 779, 250),
        console_rect(scale, 780, 57, 1018, 250)
    };
    for (size_t i = 0; i < sizeof backings / sizeof backings[0]; ++i) {
        smac_ui_rect r = backings[i];
        draw_scanline_panel(c.fb, c.vw, c.vh, r, 0x060C14FFu, 0x0A1420FFu);
    }
    smac_iso_blit_sprite(c.fb, c.vw, c.vh, bezel, 0, by, c.vw, bh);
    draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh,
                  lay->bar_buttons[SMAC_UI_BAR_MENU], "MENU", 1,
                  (ui->bar_focus && ui->bar_index == SMAC_UI_BAR_MENU) ? 0x48D0F0FFu : 0xDCA850FFu);
    draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh,
                  lay->console_commlink_btn, "COMMLINK", 1, 0xDCA850FFu);

    draw_console_left(c, scale, lay, ui, w, id);

    draw_crt_outline(c, console_rect(scale, 258, 72, 496, 168), 0x284C54FFu);
    draw_crt_outline(c, console_rect(scale, 502, 72, 728, 168), 0x284C54FFu);
    smac_ui_rect swatch = console_rect(scale, 264, 78, 276, 90);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, swatch.x, swatch.y, swatch.w, swatch.h,
                       faction_color(c, id));
    char s[192];
    int32_t credits = f ? f->energy_credits : 0;
    snprintf(s, sizeof s, "M.Y. %" PRIu32 "  %s", w->year,
             f && f->formal_name[0] ? f->formal_name : "Player");
    console_label_colored(c, scale, 282, 76, 492, 92, s,
                          SMAC_ISO_FONT_UI, 0x94EE96FFu, 0);
    uint8_t ae = f ? f->alloc_econ : 50u;
    uint8_t ap = f ? f->alloc_psych : 0u;
    uint8_t al = f ? f->alloc_labs : 50u;
    if (ap > 0u)
        snprintf(s, sizeof s, "Econ: %u%%  Psych: %u%%  Labs: %u%%",
                 (unsigned)ae, (unsigned)ap, (unsigned)al);
    else
        snprintf(s, sizeof s, "Econ: %u%%  Labs: %u%%",
                 (unsigned)ae, (unsigned)al);
    console_label(c, scale, 264, 96, 492, 114, s);
    snprintf(s, sizeof s, "Energy: %" PRId32 " EC   Techs: %" PRIu32,
             credits, f ? f->tech_count : 0);
    console_label(c, scale, 264, 116, 492, 134, s);

    int has_movable = 0;
    size_t fac_bases = 0, fac_units = 0;
    for (size_t i = 0; i < w->base_count; ++i)
        if (w->bases[i].alive && w->bases[i].faction_id == id) ++fac_bases;
    for (size_t i = 0; i < w->unit_count; ++i) {
        if (w->units[i].alive && w->units[i].faction_id == id) {
            ++fac_units;
            if (w->units[i].moves_thirds > 0 && w->units[i].order == SMAC_ORDER_NONE)
                has_movable = 1;
        }
    }
    snprintf(s, sizeof s, "Bases: %zu   Active Units: %zu", fac_bases, fac_units);
    console_label(c, scale, 264, 136, 492, 154, s);

    if (ui->status_msg[0]) {
        console_label_colored(c, scale, 508, 78, 724, 102, ui->status_msg,
                              SMAC_ISO_FONT_UI, 0x94EE96FFu, 0);
    } else if (ui->editor_paint_mode) {
        console_label_colored(c, scale, 508, 78, 724, 102, "EDITOR PAINT MODE",
                              SMAC_ISO_FONT_BOLD, 0xDCA850FFu, 0);
    } else {
        console_label(c, scale, 508, 78, 724, 98,
                      has_movable ? "Awaiting unit orders" : "All units ordered");
        if (f && f->research_target >= 0 && w->rules && w->rules->techs &&
            (uint32_t)f->research_target < w->rules->tech_count) {
            snprintf(s, sizeof s, "Research: %s", w->rules->techs[f->research_target].name);
            console_label_colored(c, scale, 508, 100, 724, 120, s,
                                  SMAC_ISO_FONT_UI, 0x7CD8C8FFu, 0);
        }
    }
    draw_lavender_btn(c, lay->console_m_btn, "M");
    draw_lavender_btn(c, lay->console_i_btn, "I");

    smac_ui_rect hdiv = console_rect(scale, 250, 176, 774, 178);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, hdiv.x, hdiv.y, hdiv.w, hdiv.h > 0 ? hdiv.h : 1, 0x1E3A46FFu);

    const smac_sim_base *tile_base = NULL;
    const smac_sim_unit *stack_units[6] = {0};
    uint32_t stack_cnt = gather_tile_stack(w, ui->cursor_x, ui->cursor_y, id, map_viewer,
                                           &tile_base, stack_units, 6);
    const smac_sim_unit *sel_u = smac_ui_find_unit(w, ui->selected_unit_id);
    const smac_sim_proto *sel_p = (sel_u && sel_u->faction_id == id && sel_u->proto_id < w->proto_count)
                                  ? &w->protos[sel_u->proto_id] : NULL;
    for (unsigned k = 0; k < 6u; ++k) {
        const smac_sim_base *cb = (k == 0u) ? tile_base : NULL;
        const smac_sim_unit *cu = NULL;
        if (!cb) {
            uint32_t uidx = tile_base ? (k - 1u) : k;
            if (uidx < stack_cnt) cu = stack_units[uidx];
        }
        int colony_btn = (!tile_base && k == 1u && !cu && sel_p && sel_p->plan == 8);
        int is_focused = ui->bar_focus &&
            ((k == 0u && ui->bar_index == SMAC_UI_BAR_OPEN_BASE) ||
             (k == 1u && ui->bar_index == SMAC_UI_BAR_FOUND_BASE));
        draw_stack_card(c, lay->console_stack_cards[k], ui, w, cb, cu, colony_btn, is_focused);
    }

    smac_ui_rect et_r = lay->bar_buttons[SMAC_UI_BAR_END_TURN];
    int et_lit = ui->confirm_end_turn || !has_movable ||
                 (ui->bar_focus && ui->bar_index == SMAC_UI_BAR_END_TURN);
    const smac_iso_sprite *et_sp = et_lit && c.assets->btn_turn_lit.rgba ? &c.assets->btn_turn_lit :
                                   c.assets->btn_turn_dim.rgba ? &c.assets->btn_turn_dim : NULL;
    if (et_sp) {
        smac_iso_blit_sprite(c.fb, c.vw, c.vh, et_sp, et_r.x, et_r.y,
                             (uint32_t)et_r.w, (uint32_t)et_r.h);
        if (ui->confirm_end_turn) {
            smac_ui_draw_panel(c.fb, c.vw, c.vh, et_r, 0x381C08FFu, 0xFFD848FFu);
            draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh,
                          et_r, "END TURN?", 1, 0xFFD848FFu);
        } else {
            draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh,
                          et_r, "TURN COMPLETE", 1, et_lit ? 0xFFE070FFu : 0xDCA850FFu);
            if (ui->bar_focus && ui->bar_index == SMAC_UI_BAR_END_TURN) {
                smac_iso_draw_rect(c.fb, c.vw, c.vh, et_r.x, et_r.y, et_r.w, 1, focus);
                smac_iso_draw_rect(c.fb, c.vw, c.vh, et_r.x, et_r.y + et_r.h - 1, et_r.w, 1, focus);
            }
        }
    } else {
        button(c, et_r, ui->confirm_end_turn ? "End Turn?" : "TURN COMPLETE", et_lit);
    }

    if (ui->show_minimap)
        draw_minimap(c, lay->minimap, w, map_viewer, &ui->cam,
                     lay->bottom_bar.y > 0 ? (unsigned)lay->bottom_bar.y : c.vh,
                     0x060A10FFu);
    else
        draw_crt_outline(c, lay->minimap, 0x284C54FFu);

    smac_ui_rect rdiv = console_rect(scale, 786, 207, 1012, 208);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, rdiv.x, rdiv.y, rdiv.w, rdiv.h > 0 ? rdiv.h : 1, 0x284C54FFu);

    snprintf(s, sizeof s, "Mission Year %" PRIu32, w->year);
    console_label_colored(c, scale, 786, 211, 900, 227, s,
                          SMAC_ISO_FONT_UI, 0x94EE96FFu, 0);
    snprintf(s, sizeof s, "Energy: %" PRId32, credits);
    console_label_colored(c, scale, 786, 227, 900, 243, s,
                          SMAC_ISO_FONT_UI, 0x68CC6AFFu, 0);

    const smac_iso_sprite *gl_sp = &c.assets->btn_globe[ui->show_minimap ? 1 : 0];
    if (gl_sp->rgba && gl_sp->w && gl_sp->h)
        smac_iso_blit_sprite(c.fb, c.vw, c.vh, gl_sp, lay->console_globe_btn.x,
                             lay->console_globe_btn.y,
                             (uint32_t)lay->console_globe_btn.w,
                             (uint32_t)lay->console_globe_btn.h);
    else
        button(c, lay->console_globe_btn, "G", ui->show_minimap);

    const smac_iso_sprite *gr_sp = &c.assets->btn_grid[ui->prefs.show_grid ? 1 : 0];
    if (gr_sp->rgba && gr_sp->w && gr_sp->h)
        smac_iso_blit_sprite(c.fb, c.vw, c.vh, gr_sp, lay->console_grid_btn.x,
                             lay->console_grid_btn.y,
                             (uint32_t)lay->console_grid_btn.w,
                             (uint32_t)lay->console_grid_btn.h);
    else
        button(c, lay->console_grid_btn, "#", ui->prefs.show_grid);
}

static void prod_row(canvas c, smac_ui_rect r, const char *s, int selected)
{
    panel(c, r, button_bg, selected ? focus : edge);
    label(c, (smac_ui_rect){r.x + 4, r.y + 1, r.w - 8, r.h - 2}, s, 0);
}

static void draw_base_info(canvas c, smac_ui_rect r, const smac_world *w,
                           const smac_sim_base *b)
{
    if (r.h < 12) return;
    size_t present = 0, supported = 0, facilities = 0, projects = 0;
    size_t base_idx = (size_t)(b - w->bases);
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->faction_id != b->faction_id) continue;
        if (u->x == b->x && u->y == b->y) ++present;
        if (u->home_base_id >= 0 && (size_t)u->home_base_id == base_idx) ++supported;
    }
    for (size_t id = 0; id < 64 * (sizeof b->facilities_mask / sizeof b->facilities_mask[0]); ++id) {
        if (!(b->facilities_mask[id / 64] & (UINT64_C(1) << (id % 64)))) continue;
        if (w->rules && w->rules->facilities && id < w->rules->facility_count &&
            w->rules->facilities[id].is_project) ++projects;
        else ++facilities;
    }
    int32_t commerce = smac_world_base_commerce(w, b->id);
    int32_t text_h = c.assets && c.assets->has_font ? c.assets->font.pixel_size : 7;
    char s[160];
    if (r.h >= 2 * text_h) {
        snprintf(s, sizeof s, "Commerce:%" PRId32 " Ineff:%" PRId32 " Eco:%" PRId32 " Spec:%u",
                 commerce, b->energy_ineff, b->eco_damage, (unsigned)b->specialist_count);
        label(c, (smac_ui_rect){r.x, r.y, r.w, text_h}, s, 0);
        r.y += text_h;
        r.h = text_h;
        snprintf(s, sizeof s, "Present:%zu Supported:%zu Fac/Proj:%zu/%zu",
                 present, supported, facilities, projects);
    } else {
        snprintf(s, sizeof s, "Com:%" PRId32 " Ineff:%" PRId32 " Eco:%" PRId32
                 " Sp:%u P/S:%zu/%zu F/P:%zu/%zu", commerce, b->energy_ineff, b->eco_damage,
                 (unsigned)b->specialist_count, present, supported, facilities, projects);
    }
    label(c, r, s, 0);
}

static void draw_base(canvas c, const smac_ui_layout *lay, const smac_ui_state *ui,
                      const smac_world *w, const smac_sim_base *b)
{
    char s[192];
    smac_ui_rect p = lay->base_panel;
    panel(c, p, 0x121B28FFu, 0x5288B0FFu);
    snprintf(s, sizeof s, "%s  Pop:%u  N:%" PRId32 "(%" PRId32 ") M:%" PRId32
             "(%" PRId32 ") E:%" PRId32 " Ec:%" PRId32 " Lb:%" PRId32
             " Ps:%" PRId32 " Drones:%u Talents:%u%s%s",
             b->name, (unsigned)b->pop_size, b->nutrients_net, b->nutrients_stored,
             b->minerals_net, b->minerals_stored, b->energy_net, b->economy_out, b->labs_out,
             b->psych_out, (unsigned)b->drones, (unsigned)b->talents,
             b->state_flags & SMAC_BASE_FLAG_RIOT ? " RIOT" : "",
             b->state_flags & SMAC_BASE_FLAG_GOLDEN_AGE ? " GA" : "");
    label(c, (smac_ui_rect){p.x + 10, p.y + 4, p.w - 20, 42}, s, 0);
    for (uint8_t i = 0; i < SMAC_SIM_BASE_RADIUS_TILES; ++i) {
        int32_t dx, dy;
        if (smac_world_base_radius_offset(i, &dx, &dy) != 0) continue;
        int32_t x = b->x + dx, y = b->y + dy;
        const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
        uint32_t bg = !t ? 0x080C12FFu : t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX ? sea :
                      t->rockiness == 2 ? 0x695032FFu : land;
        uint32_t border = i == 0 || (b->worked_mask & (1u << i)) ? 0xF0C840FFu : edge;
        if (ui->base_focus_zone == 0 && ui->base_radius_slot == i) border = 0x50E8FFFFu;
        smac_ui_rect r = lay->base_slots[i];
        panel(c, r, bg, border);
        smac_tile_yield yield;
        if (t && smac_world_tile_yield(w, x, y, b->faction_id, &yield) == 0) {
            snprintf(s, sizeof s, "%s%" PRId32 "/%" PRId32 "/%" PRId32,
                     i == 0 ? "B " : "", yield.nutrients, yield.minerals, yield.energy);
            label(c, r, s, 1);
        }
    }
    size_t nprod = smac_ui_count_prod(w, b->id);
    for (unsigned row = 0; row < SMAC_UI_PROD_VISIBLE_ROWS; ++row) {
        size_t idx = (size_t)ui->base_prod_scroll + row;
        if (idx >= nprod) break;
        if (lay->base_prod_rows[row].h <= 0) continue;
        smac_ui_prod_item item;
        if (smac_ui_get_prod(w, b->id, idx, &item) != 0) continue;
        int active = item.is_facility == b->prod_is_facility && item.id == b->prod_id;
        snprintf(s, sizeof s, "%s%s (%" PRId32 ")", active ? "> " : "", item.name, item.cost_rows);
        prod_row(c, lay->base_prod_rows[row], s, ui->base_focus_zone == 1 && ui->base_prod_cursor == idx);
    }
    draw_base_info(c, lay->base_info_box, w, b);
    static const char *const actions[SMAC_UI_BASE_ACT_COUNT] = {
        "Close", "Hurry", "Spec", "Slot", "Gov", "Prev Base", "Next Base"
    };
    for (unsigned i = 0; i < SMAC_UI_BASE_ACT_COUNT; ++i) {
        const char *name = actions[i];
        int32_t hcost;
        if (i == SMAC_UI_BASE_ACT_HURRY && smac_world_hurry_cost(w, b->id, &hcost) == 0) {
            snprintf(s, sizeof s, "Hurry (%" PRId32 ")", hcost);
            name = s;
        } else if (i == SMAC_UI_BASE_ACT_SPEC_SLOT && b->specialist_count > 0) {
            uint8_t sc = b->specialist_count < (uint8_t)(sizeof b->specialist_types)
                ? b->specialist_count : (uint8_t)(sizeof b->specialist_types);
            uint8_t slot = ui->base_spec_slot < sc ? ui->base_spec_slot : 0;
            snprintf(s, sizeof s, "Slot %u/%u", (unsigned)slot + 1u, (unsigned)sc);
            name = s;
        }
        button(c, lay->base_actions[i], name, ui->base_focus_zone == 2 && ui->base_action_idx == i);
    }
}

static void draw_ending(canvas c, const smac_ui_layout *lay, const smac_ui_state *ui,
                        const smac_world *w, uint8_t id)
{
    static const char *const titles[SMAC_VICTORY_COUNT] = {
        [SMAC_VICTORY_CONQUEST] = "CONQUEST VICTORY",
        [SMAC_VICTORY_DIPLOMATIC] = "DIPLOMATIC VICTORY",
        [SMAC_VICTORY_ECONOMIC] = "ECONOMIC VICTORY",
        [SMAC_VICTORY_TRANSCENDENCE] = "TRANSCENDENCE VICTORY",
        [SMAC_VICTORY_COOPERATIVE] = "COOPERATIVE VICTORY",
        [SMAC_VICTORY_TIME] = "MANDATORY RETIREMENT",
        [SMAC_VICTORY_RETIREMENT] = "FACTION RETIRED",
        [SMAC_VICTORY_DEFEAT] = "DEFEAT",
        [SMAC_VICTORY_PROGENITOR] = "PROGENITOR VICTORY",
        [SMAC_VICTORY_SCENARIO] = "SCENARIO VICTORY",
    };
    const char *title = w->victory_type < SMAC_VICTORY_COUNT ? titles[w->victory_type] : NULL;
    if (smac_world_is_cooperative_victory(w)) title = titles[SMAC_VICTORY_COOPERATIVE];
    smac_ui_rect p = lay->ending_panel;
    int32_t row_h = (p.h - 62) / 13;
    smac_ui_rect row = {p.x + 12, p.y + 8, p.w - 24, row_h};
    char s[SMAC_RULES_MAX_NAME + 48];
    panel(c, p, steel, edge);
    draw_label_ex(c.assets, SMAC_ISO_FONT_TITLE, c.fb, c.vw, c.vh,
                  row, title ? title : "DEFEAT", 1, ink);
    row.y += row_h;

    uint8_t winner = w->victory_faction;
    if (winner && winner < SMAC_SIM_MAX_FACTIONS) {
        const char *name = w->factions[winner].formal_name;
        snprintf(s, sizeof s, "%s %s", w->victory_winners_mask ? "Winner" : "Faction",
                 name[0] ? name : "Unknown");
        label(c, row, s, 1);
    }
    row.y += row_h;
    smac_score_report score;
    if (smac_world_compute_score(w, id, &score) == 0) {
        const char *name = w->factions[id].formal_name;
        snprintf(s, sizeof s, "Score for %s", name[0] ? name : "Player");
        label(c, row, s, 1);
        row.y += row_h;
        snprintf(s, sizeof s, "Citizens %" PRId32, score.own_citizens);
        label(c, row, s, 0);
        row.y += row_h;
        snprintf(s, sizeof s, "Pact/Other/Surr %" PRId32 "/%" PRId32 "/%" PRId32,
                 score.pact_citizens, score.other_citizens, score.surrendered_citizens);
        label(c, row, s, 0);
        const struct { const char *name; int32_t value; } breakdown[] = {
            {"Commerce", score.commerce_points},
            {"Techs", score.tech_points},
            {"Transcendent", score.transcendent_points},
            {"Projects", score.project_points},
            {"Victory Bonus", score.victory_bonus},
            {"Iron Man", score.iron_man_bonus},
            {"Total Score", score.total_score},
            {"Rating %", score.rating_percent},
        };
        for (size_t i = 0; i < sizeof breakdown / sizeof breakdown[0]; ++i) {
            row.y += row_h;
            snprintf(s, sizeof s, "%s %" PRId32, breakdown[i].name, breakdown[i].value);
            label(c, row, s, 0);
        }
    }
    int can_continue = smac_world_can_continue(w);
    if (can_continue) button(c, lay->ending_continue_btn, "Continue", ui->ending_cursor == 0);
    button(c, lay->ending_quit_btn, "Quit", !can_continue || ui->ending_cursor == 1);
}

int smac_ui_render(smac_ui_state *ui, const smac_world *w, smac_iso_assets *assets,
                   uint32_t *fb, unsigned vw, unsigned vh)
{
    if (!ui || !w || !assets || !fb || vw == 0 || vh == 0) return -1;
    if (vw > SIZE_MAX / sizeof *fb / vh) return -1;
    smac_ui_layout lay;
    ui->console_bezel_w = (assets->console_bezel.rgba && assets->console_bezel.w &&
                           assets->console_bezel.h) ? assets->console_bezel.w : 0;
    ui->console_bezel_h = ui->console_bezel_w ? assets->console_bezel.h : 0;
    smac_ui_compute_layout_for_ui(ui, vw, vh, &lay);
    canvas c = {assets, fb, vw, vh};
    int reconnect = ui->screen == SMAC_UI_SCREEN_RECONNECT;
    uint8_t id = (ui->screen == SMAC_UI_SCREEN_HANDOVER || reconnect)
                     ? ui->pending_faction : ui->viewer_faction;
    uint8_t map_viewer = (ui->editor_omniscient &&
                          (ui->screen == SMAC_UI_SCREEN_EDITOR || ui->editor_paint_mode)) ? 0 : id;
    const smac_sim_faction *f = id < SMAC_SIM_MAX_FACTIONS ? &w->factions[id] : NULL;
    if (ui->screen == SMAC_UI_SCREEN_ENDING) {
        for (size_t i = 0; i < (size_t)vw * vh; ++i) fb[i] = 0x141A24FFu;
        draw_ending(c, &lay, ui, w, id);
        return 0;
    }
    if (ui->screen == SMAC_UI_SCREEN_HANDOVER || reconnect) {
        for (size_t i = 0; i < (size_t)vw * vh; ++i) fb[i] = 0x141A24FFu;
        smac_ui_rect p = lay.handover_panel;
        char s[SMAC_RULES_MAX_NAME + 24];
        snprintf(s, sizeof s, "%s  Seat %u", f && f->formal_name[0] ? f->formal_name : "Player",
                 f ? (unsigned)f->hotseat_seat : 0u);
        panel(c, p, 0x202836FFu, 0x586579FFu);
        label(c, (smac_ui_rect){p.x, p.y + 12, p.w, 24},
              reconnect ? "DEVICE DISCONNECTED" : "HOTSEAT HANDOVER", 1);
        label(c, (smac_ui_rect){p.x, p.y + 46, p.w, 24}, s, 1);
        label(c, (smac_ui_rect){p.x, p.y + 80, p.w, 24},
              reconnect ? "Reconnect device and press SELECT" : "Confirm to begin turn", 1);
        button(c, lay.handover_ready_btn, reconnect ? "RECONNECT" : "READY", 0);
        return 0;
    }
    smac_iso_camera cam = ui->cam;
    cam.hide_grid = !ui->prefs.show_grid;
    cam.view_h = (lay.has_console && lay.bottom_bar.y > 0) ? (uint16_t)lay.bottom_bar.y : 0;
    cam.anim_tick = ui->anim_tick;
    if (smac_iso_render_world(w, assets, &cam, map_viewer, ui->cursor_x, ui->cursor_y, fb, vw, vh))
        return -1;
    if (lay.has_console && assets->console_bezel.rgba) {
        draw_console(c, &lay, ui, w, f, id, map_viewer);
    } else {
        draw_bars(c, &lay, ui, w, f);
        if (ui->show_minimap) draw_minimap(c, lay.minimap, w, map_viewer, &cam, vh, edge);
    }
    if (ui->screen == SMAC_UI_SCREEN_BASE) {
        const smac_sim_base *b = smac_ui_find_base(w, ui->open_base_id);
        if (b && b->faction_id == id) draw_base(c, &lay, ui, w, b);
    } else if (ui->screen == SMAC_UI_SCREEN_SOCIO) {
        smac_ui_render_socio(ui, w, &lay, assets, fb, vw, vh);
    } else if (ui->screen == SMAC_UI_SCREEN_WORKSHOP) {
        smac_ui_render_workshop(ui, w, &lay, assets, fb, vw, vh);
    } else if (ui->screen == SMAC_UI_SCREEN_DIPLO) {
        smac_ui_render_diplo(ui, w, &lay, assets, fb, vw, vh);
    } else if (ui->screen == SMAC_UI_SCREEN_COUNCIL) {
        smac_ui_render_council(ui, w, &lay, assets, fb, vw, vh);
    } else if (ui->screen == SMAC_UI_SCREEN_ORDERS) {
        smac_ui_render_orders(ui, w, &lay, assets, fb, vw, vh);
    } else if (ui->screen == SMAC_UI_SCREEN_PROBE) {
        smac_ui_render_probe(ui, w, &lay, assets, fb, vw, vh);
    } else if (ui->screen == SMAC_UI_SCREEN_RESEARCH) {
        smac_ui_render_research(ui, w, &lay, assets, fb, vw, vh);
    } else if (ui->screen == SMAC_UI_SCREEN_DATALINKS) {
        smac_ui_render_datalinks(ui, w, &lay, assets, fb, vw, vh);
    } else if (ui->screen == SMAC_UI_SCREEN_REPORTS) {
        smac_ui_render_reports(ui, w, &lay, assets, fb, vw, vh);
    } else if (ui->screen == SMAC_UI_SCREEN_PREFS) {
        smac_ui_render_prefs(ui, &lay, assets, fb, vw, vh);
    } else if (ui->screen == SMAC_UI_SCREEN_TEXT_ENTRY) {
        smac_ui_render_text_entry(ui, &lay, assets, fb, vw, vh);
    } else if (ui->screen == SMAC_UI_SCREEN_FILES) {
        smac_ui_render_files(ui, &lay, assets, fb, vw, vh);
    } else if (ui->screen == SMAC_UI_SCREEN_HOTSEAT) {
        smac_ui_render_hotseat(ui, &lay, assets, fb, vw, vh);
    } else if (ui->screen == SMAC_UI_SCREEN_EDITOR) {
        smac_ui_render_editor(ui, w, &lay, assets, fb, vw, vh);
    } else if (ui->screen == SMAC_UI_SCREEN_MENU) {
        smac_ui_rect p = lay.menu_panel;
        panel(c, p, steel, edge);
        draw_label_ex(c.assets, SMAC_ISO_FONT_TITLE, c.fb, c.vw, c.vh,
                      (smac_ui_rect){p.x, p.y + 1, p.w, lay.menu_items[0].y - p.y - 1},
                      "GAME MENU", 1, ink);
        for (unsigned i = 0; i < SMAC_UI_MENU_COUNT; ++i) {
            const char *menu_label = smac_ui_menu_label(i);
            char buf[48];
            if (i == SMAC_UI_MENU_RETIRE && ui->menu_confirm_retire) {
                menu_label = "Confirm Retire?";
            } else if (i == SMAC_UI_MENU_END_TURN && ui->confirm_end_turn) {
                menu_label = "Confirm End Turn";
            } else if (i == SMAC_UI_MENU_CORNER_MARKET && smac_world_can_corner_market(w, id)) {
                snprintf(buf, sizeof buf, "Corner Market (%" PRId32 ")", smac_world_corner_market_cost(w, id));
                menu_label = buf;
            }
            button(c, lay.menu_items[i], menu_label, ui->menu_cursor == i);
        }
    }
    return 0;
}
