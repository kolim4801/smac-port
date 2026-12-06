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

int smac_ui_handle_socio_event(smac_ui_state *ui, smac_world *w,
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
    smac_ui_draw_panel(fb, vw, vh, p, 0x101822FFu, 0x3A5872FFu);
    int32_t cost = smac_world_socio_change_cost(w, fac, ui->socio_draft);
    char quote[16] = "--";
    if (cost >= 0) snprintf(quote, sizeof quote, "%" PRId32, cost);
    snprintf(s, sizeof s, "Upheaval %s  Credits %" PRId32 "  Efficiency cap %" PRId32 "%%",
             quote, f->energy_credits, preview_alloc_cap(w, fac, ui->socio_draft));
    smac_ui_draw_label(assets, fb, vw, vh, (smac_ui_rect){p.x + 12, p.y + 2, p.w - 24, 28}, s, 0);

    for (uint8_t cat = 0; cat < SMAC_RULES_SOCIO_CATEGORIES; ++cat) {
        smac_ui_rect first = lay->socio_cells[cat][0];
        smac_ui_rect heading = {p.x + 12, first.y, first.x - p.x - 16, first.h};
        smac_ui_draw_label(assets, fb, vw, vh, heading, categories[cat], 0);
        for (uint8_t slot = 0; slot < 4; ++slot) {
            size_t idx = (size_t)cat * 4 + slot;
            const char *name = w->rules && w->rules->socio_models && idx < w->rules->socio_model_count
                ? w->rules->socio_models[idx].name : "";
            snprintf(s, sizeof s, "%s%s%s%s", ui->socio_draft[cat] == slot ? ">" : "",
                     f->socio[cat] == slot ? "*" : "",
                     smac_world_socio_model_legal(w, fac, cat, slot) ? "" : "-", name);
            smac_ui_draw_button(assets, fb, vw, vh, lay->socio_cells[cat][slot], s,
                                ui->socio_focus_zone == 0 && ui->socio_cat == cat && ui->socio_slot == slot);
        }
    }
    for (unsigned row = 0; row < 3; ++row) {
        smac_ui_rect dec = lay->socio_alloc_dec[row], inc = lay->socio_alloc_inc[row];
        int focused = ui->socio_focus_zone == 1 && ui->socio_alloc_row == row;
        smac_ui_rect heading = {p.x + 12, dec.y, dec.x - p.x - 16, dec.h};
        smac_ui_rect value = {dec.x + dec.w, dec.y, inc.x - dec.x - dec.w, dec.h};
        smac_ui_draw_label(assets, fb, vw, vh, heading, allocations[row], 0);
        smac_ui_draw_button(assets, fb, vw, vh, dec, "-", focused);
        smac_ui_draw_button(assets, fb, vw, vh, inc, "+", focused);
        snprintf(s, sizeof s, "%u%%", (unsigned)ui->socio_alloc[row]);
        smac_ui_draw_label(assets, fb, vw, vh, value, s, 1);
    }
    size_t len = 0;
    for (size_t i = 0; i < sizeof ratings / sizeof ratings[0]; ++i) {
        int32_t rating = smac_world_preview_social(w, fac, ui->socio_draft, ratings[i].stat);
        int n = snprintf(s + len, sizeof s - len, "%s%s%+" PRId32,
                         i ? " " : "", ratings[i].name, rating);
        if (n < 0 || (size_t)n >= sizeof s - len) break;
        len += (size_t)n;
    }
    smac_ui_rect last = lay->socio_alloc_inc[2];
    int32_t preview_y = last.y + last.h;
    smac_ui_rect preview = {p.x + 12, preview_y, p.w - 24, lay->socio_apply_btn.y - preview_y};
    smac_ui_draw_label(assets, fb, vw, vh, preview, s, 0);
    smac_ui_draw_button(assets, fb, vw, vh, lay->socio_apply_btn, "Apply",
                        ui->socio_focus_zone == 2 && ui->socio_btn_idx == 0);
    smac_ui_draw_button(assets, fb, vw, vh, lay->socio_close_btn, "Close",
                        ui->socio_focus_zone == 2 && ui->socio_btn_idx == 1);
}
