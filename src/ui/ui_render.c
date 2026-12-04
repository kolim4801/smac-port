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

static void draw_panel(uint32_t *fb, unsigned vw, unsigned vh, smac_ui_rect r,
                       uint32_t bg_rgba, uint32_t border_rgba)
{
    if (r.w <= 0 || r.h <= 0) return;
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y, r.w, r.h, bg_rgba);
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y, r.w, 1, border_rgba);
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y + r.h - 1, r.w, 1, border_rgba);
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y, 1, r.h, border_rgba);
    smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 1, r.y, 1, r.h, border_rgba);
}

static void panel(canvas c, smac_ui_rect r, uint32_t bg, uint32_t border)
{
    draw_panel(c.fb, c.vw, c.vh, r, bg, border);
}

static void label(canvas c, smac_ui_rect r, const char *s, int center)
{
    int32_t height = c.assets->has_font ? c.assets->font.pixel_size : 7;
    if (r.w <= 0 || r.h < height || !s || !*s) return;
    char buf[192];
    size_t len = 0;
    while (len < sizeof buf - 1 && s[len]) ++len;
    while (len && ((unsigned char)s[len] & 0xC0) == 0x80) --len;
    memcpy(buf, s, len);
    buf[len] = '\0';
    while (buf[0] != '\0' && smac_iso_measure_text(c.assets, buf) > r.w) {
        do { --len; } while (len && ((unsigned char)buf[len] & 0xC0) == 0x80);
        buf[len] = '\0';
    }
    int32_t width = smac_iso_measure_text(c.assets, buf);
    smac_iso_draw_text(c.assets, c.fb, c.vw, c.vh, r.x + (center ? (r.w - width) / 2 : 0),
                       r.y + (r.h - height) / 2, buf, ink);
}

static void button(canvas c, smac_ui_rect r, const char *s, int selected)
{
    panel(c, r, button_bg, selected ? focus : edge);
    label(c, r, s, 1);
}

static uint32_t faction_color(uint8_t faction)
{
    return (smac_iso_faction_color(faction) << 8) | 0xFFu;
}

static void draw_minimap(canvas c, smac_ui_rect r, const smac_world *w, uint8_t f)
{
    panel(c, r, 0x080C12FFu, edge);
    int32_t width = r.w - 2, height = r.h - 2;
    uint32_t cols = w->axis_x / 2u, rows = w->axis_y;
    if (!cols || !rows) return;
    for (int32_t y = 0; y < height; ++y) {
        int32_t ty = (int32_t)((uint64_t)y * rows / height);
        for (int32_t x = 0; x < width; ++x) {
            int32_t tx = (int32_t)(2 * ((uint64_t)x * cols / width)) + (ty & 1);
            uint32_t color = 0x06080CFFu;
            if (smac_world_tile_visible(w, tx, ty, f)) {
                const smac_sim_tile *t = smac_world_tile_at_const(w, tx, ty);
                color = t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX ? sea :
                        (t->items & SMAC_ITEM_FUNGUS) ? 0x7A2E58FFu : land;
            }
            smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + 1 + x, r.y + 1 + y, 1, 1, color);
        }
    }
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->x < 0 || (uint32_t)b->x >= w->axis_x ||
            !smac_world_tile_visible(w, b->x, b->y, f) ||
            !smac_world_tile_in_sight(w, b->x, b->y, f)) continue;
        /* Invert the pixel-to-tile sampling intervals to paint sampled bases. */
        int32_t x0 = (int32_t)(((uint64_t)(b->x / 2) * width + cols - 1) / cols);
        int32_t x1 = (int32_t)(((uint64_t)(b->x / 2 + 1) * width + cols - 1) / cols);
        int32_t y0 = (int32_t)(((uint64_t)b->y * height + rows - 1) / rows);
        int32_t y1 = (int32_t)(((uint64_t)(b->y + 1) * height + rows - 1) / rows);
        smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + 1 + x0, r.y + 1 + y0,
                           x1 - x0, y1 - y0, faction_color(b->faction_id));
    }
}

static void draw_bars(canvas c, const smac_ui_layout *lay, const smac_ui_state *ui,
                      const smac_world *w, const smac_sim_faction *f)
{
    char s[192];
    smac_ui_rect top = lay->top_bar, bottom = lay->bottom_bar;
    panel(c, top, steel, edge);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, top.x + 1, top.y + 1,
                       top.w >= 8 ? 6 : top.w - 2, top.h - 2, faction_color(ui->viewer_faction));
    snprintf(s, sizeof s, "%s  MY %" PRIu32 "  E:%" PRId32 "  T:%" PRIu32,
             f && f->formal_name[0] ? f->formal_name : "Player", w->year,
             f ? f->energy_credits : 0, f ? f->tech_count : 0);
    label(c, (smac_ui_rect){top.x + 12, top.y + 1, top.w - 18, top.h - 2}, s, 0);
    int32_t status_w = smac_iso_measure_text(c.assets, ui->status_msg);
    if (status_w && status_w + smac_iso_measure_text(c.assets, s) + 24 <= top.w)
        label(c, (smac_ui_rect){top.x + top.w - status_w - 6, top.y + 1,
                              status_w, top.h - 2}, ui->status_msg, 0);

    panel(c, bottom, steel, edge);
    const smac_sim_unit *u = smac_ui_find_unit(w, ui->selected_unit_id);
    int32_t x = ui->cursor_x, y = ui->cursor_y;
    smac_tile_yield yield;
    if (u && u->faction_id == ui->viewer_faction) {
        snprintf(s, sizeof s, "%s HP:%d/%d MV:%d",
                 u->proto_id < w->proto_count ? w->protos[u->proto_id].name : "Unit",
                 u->hp, u->max_hp, u->moves_thirds / 3);
    } else if (smac_world_tile_visible(w, x, y, ui->viewer_faction) &&
               smac_world_tile_yield(w, x, y, ui->viewer_faction, &yield) == 0) {
        snprintf(s, sizeof s, "Tile (%" PRId32 ",%" PRId32 ") N:%" PRId32
                 " M:%" PRId32 " E:%" PRId32, x, y, yield.nutrients, yield.minerals, yield.energy);
    } else {
        strcpy(s, "Unexplored");
    }
    label(c, (smac_ui_rect){bottom.x + 6, bottom.y + 1,
                          lay->bar_buttons[0].x - bottom.x - 12, bottom.h - 2}, s, 0);
    for (unsigned i = 0; i < SMAC_UI_BAR_COUNT; ++i)
        button(c, lay->bar_buttons[i], smac_ui_bar_label(i), ui->bar_focus && ui->bar_index == i);
}

static void prod_row(canvas c, smac_ui_rect r, const char *s, int selected)
{
    panel(c, r, button_bg, selected ? focus : edge);
    label(c, (smac_ui_rect){r.x + 4, r.y + 1, r.w - 8, r.h - 2}, s, 0);
}

static void draw_base(canvas c, const smac_ui_layout *lay, const smac_ui_state *ui,
                      const smac_world *w, const smac_sim_base *b)
{
    char s[192];
    smac_ui_rect p = lay->base_panel;
    panel(c, p, 0x121B28FFu, 0x5288B0FFu);
    snprintf(s, sizeof s, "%s  Pop:%u  N:%" PRId32 "(%" PRId32 ") M:%" PRId32
             "(%" PRId32 ") E:%" PRId32 " Ec:%" PRId32 " Lb:%" PRId32,
             b->name, (unsigned)b->pop_size, b->nutrients_net, b->nutrients_stored,
             b->minerals_net, b->minerals_stored, b->energy_net, b->economy_out, b->labs_out);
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
    button(c, lay->base_close_btn, "Close", ui->base_focus_zone == 2);
}

int smac_ui_render(smac_ui_state *ui, const smac_world *w, smac_iso_assets *assets,
                   uint32_t *fb, unsigned vw, unsigned vh)
{
    if (!ui || !w || !assets || !fb || vw == 0 || vh == 0) return -1;
    if (vw > SIZE_MAX / sizeof *fb / vh) return -1;
    smac_ui_layout lay;
    smac_ui_compute_layout(vw, vh, &lay);
    canvas c = {assets, fb, vw, vh};
    uint8_t id = ui->screen == SMAC_UI_SCREEN_HANDOVER ? ui->pending_faction : ui->viewer_faction;
    const smac_sim_faction *f = id < SMAC_SIM_MAX_FACTIONS ? &w->factions[id] : NULL;
    if (ui->screen == SMAC_UI_SCREEN_HANDOVER) {
        for (size_t i = 0; i < (size_t)vw * vh; ++i) fb[i] = 0x141A24FFu;
        smac_ui_rect p = lay.handover_panel;
        char s[SMAC_RULES_MAX_NAME + 24];
        snprintf(s, sizeof s, "%s  Seat %u", f && f->formal_name[0] ? f->formal_name : "Player",
                 f ? (unsigned)f->hotseat_seat : 0u);
        panel(c, p, 0x202836FFu, 0x586579FFu);
        label(c, (smac_ui_rect){p.x, p.y + 12, p.w, 24}, "HOTSEAT HANDOVER", 1);
        label(c, (smac_ui_rect){p.x, p.y + 46, p.w, 24}, s, 1);
        label(c, (smac_ui_rect){p.x, p.y + 80, p.w, 24}, "Confirm to begin turn", 1);
        button(c, lay.handover_ready_btn, "READY", 0);
        return 0;
    }
    if (smac_iso_render_world(w, assets, &ui->cam, id, ui->cursor_x, ui->cursor_y, fb, vw, vh))
        return -1;
    draw_bars(c, &lay, ui, w, f);
    if (ui->show_minimap) draw_minimap(c, lay.minimap, w, id);
    if (ui->screen == SMAC_UI_SCREEN_BASE) {
        const smac_sim_base *b = smac_ui_find_base(w, ui->open_base_id);
        if (b && b->faction_id == id) draw_base(c, &lay, ui, w, b);
    } else if (ui->screen == SMAC_UI_SCREEN_MENU) {
        smac_ui_rect p = lay.menu_panel;
        panel(c, p, steel, edge);
        label(c, (smac_ui_rect){p.x, p.y + 1, p.w, lay.menu_items[0].y - p.y - 1}, "GAME MENU", 1);
        for (unsigned i = 0; i < SMAC_UI_MENU_COUNT; ++i)
            button(c, lay.menu_items[i], smac_ui_menu_label(i), ui->menu_cursor == i);
    }
    return 0;
}
