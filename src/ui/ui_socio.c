/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/internal.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static int32_t preview_alloc_cap(const smac_world *w, uint8_t fac,
                                 const uint8_t draft[SMAC_RULES_SOCIO_CATEGORIES])
{
    int32_t eff = smac_world_preview_social(w, fac, draft, SMAC_SOCIO_EFFIC);
    return eff <= -3 ? 50 : eff >= 2 ? 100 : 80 + eff * 10;
}

static void normalize_alloc(uint8_t alloc[3], int32_t cap)
{
    static const unsigned order[] = {2, 0, 1};
    int32_t remaining = 100;
    for (unsigned i = 0; i < 3; ++i) {
        int32_t value = alloc[i] / 10 * 10;
        alloc[i] = (uint8_t)(value < cap ? value : cap);
        remaining -= alloc[i];
    }
    for (unsigned i = 0; i < 3 && remaining != 0; ++i) {
        unsigned row = order[i];
        int32_t room = remaining > 0 ? cap - alloc[row] : alloc[row];
        int32_t needed = remaining > 0 ? remaining : -remaining;
        int32_t change = needed < room ? needed : room;
        if (remaining < 0) change = -change;
        alloc[row] = (uint8_t)(alloc[row] + change);
        remaining -= change;
    }
}

static void adjust_alloc(smac_ui_state *ui, const smac_world *w, uint8_t fac, int32_t delta)
{
    unsigned row = ui->socio_alloc_row;
    uint8_t *alloc = ui->socio_alloc;
    int32_t cap = preview_alloc_cap(w, fac, ui->socio_draft);
    normalize_alloc(alloc, cap);
    int32_t value = alloc[row] + delta;
    if (value < 0 || value > cap) return;
    for (unsigned step = 1; step < 3; ++step) {
        unsigned other = (row + step) % 3;
        int32_t balance = alloc[other] - delta;
        if (balance < 0 || balance > cap) continue;
        alloc[row] = (uint8_t)value;
        alloc[other] = (uint8_t)balance;
        return;
    }
}

static int socio_status(smac_ui_state *ui, const char *msg)
{
    snprintf(ui->status_msg, sizeof ui->status_msg, "%s", msg);
    return 1;
}

static int close_socio(smac_ui_state *ui)
{
    ui->screen = SMAC_UI_SCREEN_MAP;
    return 1;
}

static int pick_model(smac_ui_state *ui, const smac_world *w, uint8_t fac)
{
    if (!smac_world_socio_model_legal(w, fac, ui->socio_cat, ui->socio_slot))
        return socio_status(ui, "Model unavailable");
    ui->socio_draft[ui->socio_cat] = ui->socio_slot;
    normalize_alloc(ui->socio_alloc, preview_alloc_cap(w, fac, ui->socio_draft));
    ui->status_msg[0] = '\0';
    return 1;
}

static int apply_socio(smac_ui_state *ui, smac_world *w, uint8_t fac)
{
    int32_t cost = smac_world_socio_change_cost(w, fac, ui->socio_draft);
    if (cost < 0) return socio_status(ui, "Social engineering rejected");
    if (cost > 0) {
        if (cost > w->factions[fac].energy_credits)
            return socio_status(ui, "Insufficient credits");
        if (smac_world_set_socio(w, fac, ui->socio_draft) != 0)
            return socio_status(ui, "Social engineering rejected");
    }
    int32_t cap = smac_world_alloc_cap(w, fac);
    if (cap < 0) return socio_status(ui, "Allocation rejected");
    uint8_t *alloc = ui->socio_alloc;
    normalize_alloc(alloc, cap);
    if (smac_world_set_alloc(w, fac, alloc[0], alloc[1], alloc[2]) != 0)
        return socio_status(ui, "Allocation rejected");
    close_socio(ui);
    return socio_status(ui, "Social engineering applied");
}

void smac_ui_open_socio(smac_ui_state *ui, const smac_world *w)
{
    if (!ui || !w || w->active_faction >= SMAC_SIM_MAX_FACTIONS) return;
    const smac_sim_faction *f = &w->factions[w->active_faction];
    ui->screen = SMAC_UI_SCREEN_SOCIO;
    memcpy(ui->socio_draft, f->socio, sizeof ui->socio_draft);
    ui->socio_alloc[0] = f->alloc_econ;
    ui->socio_alloc[1] = f->alloc_psych;
    ui->socio_alloc[2] = f->alloc_labs;
    ui->socio_focus_zone = ui->socio_cat = ui->socio_slot = ui->socio_alloc_row = ui->socio_btn_idx = 0;
}

static int select_pointer(smac_ui_state *ui, smac_world *w, uint8_t fac,
                          const smac_ui_layout *lay, int32_t x, int32_t y)
{
    for (uint8_t cat = 0; cat < SMAC_RULES_SOCIO_CATEGORIES; ++cat) {
        for (uint8_t slot = 0; slot < 4; ++slot) {
            if (!smac_ui_rect_contains(&lay->socio_cells[cat][slot], x, y)) continue;
            ui->socio_focus_zone = 0;
            ui->socio_cat = cat;
            ui->socio_slot = slot;
            return pick_model(ui, w, fac);
        }
    }
    for (uint8_t row = 0; row < 3; ++row) {
        int dec = smac_ui_rect_contains(&lay->socio_alloc_dec[row], x, y);
        if (!dec && !smac_ui_rect_contains(&lay->socio_alloc_inc[row], x, y)) continue;
        ui->socio_focus_zone = 1;
        ui->socio_alloc_row = row;
        adjust_alloc(ui, w, fac, dec ? -10 : 10);
        return 1;
    }
    if (smac_ui_rect_contains(&lay->socio_apply_btn, x, y)) {
        ui->socio_focus_zone = 2;
        ui->socio_btn_idx = 0;
        return apply_socio(ui, w, fac);
    }
    if (smac_ui_rect_contains(&lay->socio_close_btn, x, y)) return close_socio(ui);
    return 0;
}

static int handle_socio_event(smac_ui_state *ui, smac_world *w,
                               const smac_ui_layout *lay, const smac_input_event *ev)
{
    if (!ui || !w || !lay || !ev) return 0;
    uint8_t fac = w->active_faction;
    if (fac >= SMAC_SIM_MAX_FACTIONS) return close_socio(ui);
    switch (ev->cmd) {
    case SMAC_CMD_CANCEL: case SMAC_CMD_NAV_BACK: case SMAC_CMD_MENU:
        return close_socio(ui);
    case SMAC_CMD_CONTEXT:
        ui->socio_focus_zone = (ui->socio_focus_zone + 1) % 3;
        return 1;
    case SMAC_CMD_CURSOR_UP: case SMAC_CMD_CURSOR_DOWN:
    case SMAC_CMD_CURSOR_LEFT: case SMAC_CMD_CURSOR_RIGHT: {
        int vertical = ev->cmd == SMAC_CMD_CURSOR_UP || ev->cmd == SMAC_CMD_CURSOR_DOWN;
        int back = ev->cmd == SMAC_CMD_CURSOR_UP || ev->cmd == SMAC_CMD_CURSOR_LEFT;
        ui->cursor_from_pointer = 0;
        if (ui->socio_focus_zone == 0) {
            if (vertical)
                ui->socio_cat = (ui->socio_cat + (back ? SMAC_RULES_SOCIO_CATEGORIES - 1 : 1))
                                % SMAC_RULES_SOCIO_CATEGORIES;
            else
                ui->socio_slot = (ui->socio_slot + (back ? 3 : 1)) % 4;
        } else if (ui->socio_focus_zone == 1) {
            if (vertical) ui->socio_alloc_row = (ui->socio_alloc_row + (back ? 2 : 1)) % 3;
            else adjust_alloc(ui, w, fac, back ? -10 : 10);
        } else if (!vertical) {
            ui->socio_btn_idx ^= 1;
        }
        return 1;
    }
    case SMAC_CMD_SELECT:
        if (ui->cursor_from_pointer)
            return select_pointer(ui, w, fac, lay, (int32_t)ev->x, (int32_t)ev->y);
        if (ui->socio_focus_zone == 0) return pick_model(ui, w, fac);
        if (ui->socio_focus_zone == 1) {
            ui->socio_alloc_row = (ui->socio_alloc_row + 1) % 3;
            return 1;
        }
        return ui->socio_btn_idx == 0 ? apply_socio(ui, w, fac) : close_socio(ui);
    default:
        return 0;
    }
}

void smac_ui_render_socio(const smac_ui_state *ui, const smac_world *w,
                          const smac_ui_layout *lay, smac_iso_assets *assets,
                          uint32_t *fb, unsigned vw, unsigned vh)
{
    static const char *const categories[] = {"Politics", "Economics", "Values", "Future"};
    static const char *const allocations[] = {"Econ", "Psych", "Labs"};
    static const struct { const char *name; smac_socio_stat stat; } ratings[] = {
        {"ECON", SMAC_SOCIO_ECONOMY}, {"EFFIC", SMAC_SOCIO_EFFIC}, {"SUPP", SMAC_SOCIO_SUPPORT},
        {"MORL", SMAC_SOCIO_MORALE}, {"POL", SMAC_SOCIO_POLICE}, {"GROW", SMAC_SOCIO_GROWTH},
        {"PLAN", SMAC_SOCIO_PLANET}, {"PRB", SMAC_SOCIO_PROBE}, {"IND", SMAC_SOCIO_INDUSTRY},
        {"RES", SMAC_SOCIO_RESEARCH}
    };
    uint8_t fac = w->active_faction;
    smac_ui_rect p = lay->socio_panel;
    if (fac >= SMAC_SIM_MAX_FACTIONS || p.w <= 0 || p.h <= 0) return;
    const smac_sim_faction *f = &w->factions[fac];
    char s[192];
    smac_ui_draw_tower_chrome(assets, fb, vw, vh, p);
    int32_t cost = smac_world_socio_change_cost(w, fac, ui->socio_draft);
    char quote[16] = "--";
    if (cost >= 0) snprintf(quote, sizeof quote, "%" PRId32, cost);
    snprintf(s, sizeof s, "Upheaval %s  Credits %" PRId32 "  Efficiency cap %" PRId32 "%%",
             quote, f->energy_credits, preview_alloc_cap(w, fac, ui->socio_draft));
    smac_ui_draw_label_color(assets, fb, vw, vh,
        (smac_ui_rect){p.x + 20, p.y + 6, p.w - 40,
            smac_ui_text_height(assets, SMAC_ISO_FONT_UI, vw, vh, 28)}, s, 0, 0x90C8E8FFu);

    for (uint8_t cat = 0; cat < SMAC_RULES_SOCIO_CATEGORIES; ++cat) {
        smac_ui_rect first = lay->socio_cells[cat][0];
        smac_ui_rect heading = {p.x + 20, first.y, first.x - (p.x + 20) - 4, first.h};
        /* socwin: 27-pixel rating cells; silver emblems on the black backing.
           Police, economy, morale and research represent the four categories. */
        static const int32_t emblem_rows[] = {4, 0, 3, 9};
        if (assets && assets->socio_icons.rgba && assets->socio_icons.w >= 243 &&
            assets->socio_icons.h >= 271 && heading.w >= 70 && heading.h >= 16) {
            int32_t size = heading.h < 24 ? heading.h : 24;
            smac_ui_draw_crop(fb, vw, vh, &assets->socio_icons,
                (smac_ui_rect){217, 1 + 27 * emblem_rows[cat], 25, 25},
                (smac_ui_rect){heading.x, heading.y + (heading.h - size) / 2, size, size});
            heading.x += size + 3; heading.w -= size + 3;
        }
        smac_ui_draw_label_color(assets, fb, vw, vh, heading, categories[cat], 0, 0x8EAAD8FFu);
        for (uint8_t slot = 0; slot < 4; ++slot) {
            size_t idx = (size_t)cat * 4 + slot;
            const char *name = w->rules && w->rules->socio_models && idx < w->rules->socio_model_count
                ? w->rules->socio_models[idx].name : "";
            int active = f->socio[cat] == slot;
            int draft = ui->socio_draft[cat] == slot;
            int focused = ui->socio_focus_zone == 0 && ui->socio_cat == cat && ui->socio_slot == slot;
            int legal = smac_world_socio_model_legal(w, fac, cat, slot);
            smac_ui_rect cell = lay->socio_cells[cat][slot];
            smac_ui_draw_panel(fb, vw, vh, cell, active ? 0x7694CEFFu : 0x09131EFFu,
                               draft ? 0x48D0F0FFu : active ? 0xC6DCFCFFu : 0x314E2CFFu);
            if (active)
                smac_iso_draw_rect(fb, vw, vh, cell.x + 4, cell.y + cell.h - 5,
                                   cell.w - 8, 1, 0xEACB78FFu);
            if (focused)
                smac_iso_draw_rect(fb, vw, vh, cell.x + 4, cell.y + 4, 2, cell.h - 8, 0xC3F5FFFFu);
            cell.x += 7; cell.w -= 14;
            smac_ui_draw_label_color(assets, fb, vw, vh, cell, name, 1,
                                     active ? 0x050910FFu : legal ? 0xA6D6D5FFu : 0x697A85FFu);
        }
    }
    for (unsigned row = 0; row < 3; ++row) {
        smac_ui_rect dec = lay->socio_alloc_dec[row], inc = lay->socio_alloc_inc[row];
        int focused = ui->socio_focus_zone == 1 && ui->socio_alloc_row == row;
        smac_ui_rect heading = {p.x + 20, dec.y, dec.x - (p.x + 20) - 4, dec.h};
        smac_ui_rect value = {dec.x + dec.w, dec.y, inc.x - dec.x - dec.w, dec.h};
        smac_ui_draw_label_color(assets, fb, vw, vh, heading, allocations[row], 0, 0x8EAAD8FFu);
        smac_ui_draw_button(assets, fb, vw, vh, dec, "-", focused);
        smac_ui_draw_button(assets, fb, vw, vh, inc, "+", focused);
        smac_ui_draw_panel(fb, vw, vh, value, 0x09131EFFu, focused ? 0x48D0F0FFu : 0x314E2CFFu);
        smac_ui_rect meter = {value.x + 5, value.y + 5, value.w - 10, value.h - 10};
        unsigned percent = ui->socio_alloc[row] > 100 ? 100 : ui->socio_alloc[row];
        int32_t fill = meter.w * (int32_t)percent / 100;
        static const uint32_t meter_colors[] = {0x816C30FFu, 0x664F7FFFu, 0x316A72FFu};
        for (int32_t x = 0; x < fill; x += 5)
            smac_iso_draw_rect(fb, vw, vh, meter.x + x, meter.y,
                               fill - x < 4 ? fill - x : 4, meter.h, meter_colors[row]);
        snprintf(s, sizeof s, "%u%%", (unsigned)ui->socio_alloc[row]);
        smac_ui_draw_label_color(assets, fb, vw, vh, value, s, 1, 0xD5E8DDFFu);
    }
    smac_ui_rect last = lay->socio_alloc_inc[2];
    int32_t preview_y = last.y + last.h + 2;
    int32_t preview_h = lay->socio_apply_btn.y - preview_y - 2;
    int32_t rating_rows = preview_h >= 2 * smac_ui_text_height(assets, SMAC_ISO_FONT_UI, vw, vh, 14) ? 2 : 1;
    int32_t rating_cols = 10 / rating_rows;
    int32_t rating_w = (p.w - 40) / rating_cols;
    for (size_t i = 0; i < sizeof ratings / sizeof ratings[0]; ++i) {
        int32_t rating = smac_world_preview_social(w, fac, ui->socio_draft, ratings[i].stat);
        snprintf(s, sizeof s, "%s %+" PRId32, ratings[i].name, rating);
        smac_ui_rect badge = {p.x + 20 + (int32_t)(i % (size_t)rating_cols) * rating_w,
            preview_y + (int32_t)(i / (size_t)rating_cols) * (preview_h / rating_rows),
            rating_w - 2, preview_h / rating_rows};
        smac_ui_draw_panel(fb, vw, vh, badge, 0x09131EFFu, 0x314E2CFFu);
        badge.x += 3; badge.w -= 6;
        smac_ui_draw_label_color(assets, fb, vw, vh, badge, s, 1,
            rating > 0 ? 0x94DCC2FFu : rating < 0 ? 0xED8D80FFu : 0xBAC5D0FFu);
    }
    smac_ui_draw_button(assets, fb, vw, vh, lay->socio_apply_btn, "Apply",
                        ui->socio_focus_zone == 2 && ui->socio_btn_idx == 0);
    smac_ui_draw_button(assets, fb, vw, vh, lay->socio_close_btn, "Close",
                        ui->socio_focus_zone == 2 && ui->socio_btn_idx == 1);
}

int smac_ui_handle_socio_event(smac_ui_state *ui, smac_world *w,
    const smac_ui_layout *lay, const smac_input_event *ev)
{
    if (!ui) return 0;
    const unsigned old[] = {ui->socio_focus_zone, ui->socio_cat, ui->socio_slot, ui->socio_alloc_row, ui->socio_btn_idx};
    int result = handle_socio_event(ui, w, lay, ev);
    if (old[0] != ui->socio_focus_zone || old[1] != ui->socio_cat || old[2] != ui->socio_slot || old[3] != ui->socio_alloc_row || old[4] != ui->socio_btn_idx)
        smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_BUTTON_CHANGE);
    return result;
}
