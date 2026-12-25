/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/internal.h"

#include <inttypes.h>
#include <stdio.h>

enum { REP_BASES, REP_UNITS, REP_PROJECTS, REP_FACTIONS };

static const char *const report_tabs[SMAC_UI_REP_TAB_COUNT] = {
    "Bases", "Units", "Projects", "Factions"
};

static const char *const report_buttons[SMAC_UI_REP_BTN_COUNT] = {
    "Prev", "Next", "Tab", "Jump", "Rename", "Close"
};

static uint8_t active_faction(const smac_world *w)
{
    uint8_t fac = w->active_faction;
    return fac > 0 && fac < SMAC_SIM_MAX_FACTIONS && w->factions[fac].active ? fac : 0;
}

/* Return the next matching world index, or -1 at the end of the tab. */
static int next_rep_item(const smac_world *w, uint8_t fac, uint8_t tab, int start)
{
    if (!fac) return -1;

    switch (tab) {
    case REP_BASES:
        for (int i = start; i < SMAC_SIM_MAX_BASES && (size_t)i < w->base_count; ++i)
            if (w->bases[i].alive && w->bases[i].faction_id == fac) return i;
        break;
    case REP_UNITS:
        for (int i = start; i < SMAC_SIM_MAX_UNITS && (size_t)i < w->unit_count; ++i)
            if (w->units[i].alive && w->units[i].faction_id == fac) return i;
        break;
    case REP_PROJECTS:
        if (!w->rules || !w->rules->facilities) break;
        for (int i = start; i < 128 && (size_t)i < w->rules->facility_count; ++i)
            if (w->rules->facilities[i].is_project) return i;
        break;
    case REP_FACTIONS:
        for (int i = start > 0 ? start : 1; i < SMAC_SIM_MAX_FACTIONS; ++i)
            if (w->factions[i].active) return i;
        break;
    }
    return -1;
}

static int count_rep_items(const smac_world *w, uint8_t fac, uint8_t tab)
{
    int count = 0;
    for (int i = next_rep_item(w, fac, tab, 0); i >= 0;
         i = next_rep_item(w, fac, tab, i + 1))
        ++count;
    return count;
}

static int nth_rep_item(const smac_world *w, uint8_t fac, uint8_t tab, int n)
{
    int i = next_rep_item(w, fac, tab, 0);
    while (i >= 0 && n-- > 0)
        i = next_rep_item(w, fac, tab, i + 1);
    return i;
}

static int clamp_index(int index, int low, int high)
{
    return index < low ? low : (index > high ? high : index);
}

static int last_index(int count)
{
    return count > 0 ? count - 1 : 0;
}

static int max_scroll(int count)
{
    return count > SMAC_UI_REP_VISIBLE_ROWS ? count - SMAC_UI_REP_VISIBLE_ROWS : 0;
}

static int keep_visible(int cursor, int scroll, int count)
{
    scroll = clamp_index(scroll, 0, max_scroll(count));
    return clamp_index(scroll, cursor - SMAC_UI_REP_VISIBLE_ROWS + 1, cursor);
}

static void clamp_reports(smac_ui_state *ui, int count)
{
    ui->rep_cursor = (uint16_t)clamp_index(ui->rep_cursor, 0, last_index(count));
    ui->rep_scroll = (uint16_t)keep_visible(ui->rep_cursor, ui->rep_scroll, count);
}

static int set_tab(smac_ui_state *ui, uint8_t tab)
{
    ui->rep_tab = tab;
    ui->rep_cursor = ui->rep_scroll = 0;
    return 1;
}

static int cycle_tab(smac_ui_state *ui, int dir)
{
    return set_tab(ui, (uint8_t)((ui->rep_tab + SMAC_UI_REP_TAB_COUNT + dir) %
                                  SMAC_UI_REP_TAB_COUNT));
}

void smac_ui_open_reports(smac_ui_state *ui, const smac_world *w, uint8_t tab)
{
    if (!ui || !w) return;
    ui->screen = SMAC_UI_SCREEN_REPORTS;
    set_tab(ui, tab < SMAC_UI_REP_TAB_COUNT ? tab : 0);
    ui->rep_focus_zone = ui->rep_btn_idx = 0;
    clamp_reports(ui, count_rep_items(w, active_faction(w), ui->rep_tab));
}

static int close_reports(smac_ui_state *ui)
{
    ui->screen = SMAC_UI_SCREEN_MAP;
    return 1;
}

static void clear_pointer(smac_ui_state *ui)
{
    ui->cursor_from_pointer = 0;
    ui->pointer_device = -1;
}

static int move_cursor(smac_ui_state *ui, int count, int dir)
{
    ui->rep_cursor = (uint16_t)clamp_index(ui->rep_cursor + dir, 0, last_index(count));
    clamp_reports(ui, count);
    return 1;
}

static int scroll_reports(smac_ui_state *ui, int count, const smac_input_event *ev)
{
    int dir = 0;
    if (ev->cmd == SMAC_CMD_ZOOM_IN || (ev->cmd == SMAC_CMD_PAN && ev->dy > 0.0f))
        dir = -1;
    else if (ev->cmd == SMAC_CMD_ZOOM_OUT || (ev->cmd == SMAC_CMD_PAN && ev->dy < 0.0f))
        dir = 1;

    int scroll = clamp_index(ui->rep_scroll + dir, 0, max_scroll(count));
    int bottom = clamp_index(scroll + SMAC_UI_REP_VISIBLE_ROWS - 1, 0, last_index(count));
    ui->rep_scroll = (uint16_t)scroll;
    ui->rep_cursor = (uint16_t)clamp_index(ui->rep_cursor, scroll, bottom);
    return 1;
}

static int report_button(smac_ui_state *ui, smac_world *w, uint8_t fac, int count)
{
    switch (ui->rep_btn_idx) {
    case 0: return move_cursor(ui, count, -1);
    case 1: return move_cursor(ui, count, 1);
    case 2: return cycle_tab(ui, 1);
    case 3: {
        int i = nth_rep_item(w, fac, ui->rep_tab, ui->rep_cursor);
        if (i >= 0 && ui->rep_tab == REP_BASES) {
            const smac_sim_base *b = &w->bases[i];
            smac_ui_center_on(ui, w, b->x, b->y);
            smac_ui_open_base_screen(ui, b->id);
            return 1;
        }
        if (i >= 0 && ui->rep_tab == REP_UNITS) {
            const smac_sim_unit *u = &w->units[i];
            ui->selected_unit_id = u->id;
            smac_ui_center_on(ui, w, u->x, u->y);
            return close_reports(ui);
        }
        snprintf(ui->status_msg, sizeof ui->status_msg, "Cannot jump to item");
        return 1;
    }
    case 4:
        if (ui->rep_tab == REP_BASES) {
            int i = nth_rep_item(w, fac, REP_BASES, ui->rep_cursor);
            if (i >= 0) {
                const smac_sim_base *b = &w->bases[i];
                smac_ui_open_text_entry(ui, SMAC_UI_TEXT_RENAME_BASE, SMAC_UI_SCREEN_REPORTS,
                                        b->id, b->name);
                return 1;
            }
        }
        snprintf(ui->status_msg, sizeof ui->status_msg, "Select a base to rename");
        return 1;
    case 5: return close_reports(ui);
    default: return 0;
    }
}

static int select_pointer(smac_ui_state *ui, smac_world *w, const smac_ui_layout *lay,
                          const smac_input_event *ev, uint8_t fac, int count)
{
    int32_t x = (int32_t)ev->x, y = (int32_t)ev->y;
    for (uint8_t tab = 0; tab < SMAC_UI_REP_TAB_COUNT; ++tab) {
        if (smac_ui_rect_contains(&lay->rep_tabs[tab], x, y)) {
            ui->rep_focus_zone = 0;
            return set_tab(ui, tab);
        }
    }
    for (int row = 0; row < SMAC_UI_REP_VISIBLE_ROWS; ++row) {
        if (smac_ui_rect_contains(&lay->rep_rows[row], x, y)) {
            ui->rep_focus_zone = 0;
            ui->rep_cursor = (uint16_t)clamp_index(ui->rep_scroll + row, 0, last_index(count));
            return 1;
        }
    }
    for (uint8_t btn = 0; btn < SMAC_UI_REP_BTN_COUNT; ++btn) {
        if (smac_ui_rect_contains(&lay->rep_btns[btn], x, y)) {
            ui->rep_focus_zone = 1;
            ui->rep_btn_idx = btn;
            return report_button(ui, w, fac, count);
        }
    }
    return 0;
}

int smac_ui_handle_reports_event(smac_ui_state *ui, smac_world *w,
                                const smac_ui_layout *lay, const smac_input_event *ev)
{
    if (!ui || !w || !lay || !ev) return 0;
    if (ui->rep_tab >= SMAC_UI_REP_TAB_COUNT) set_tab(ui, 0);
    uint8_t fac = active_faction(w);
    int count = count_rep_items(w, fac, ui->rep_tab);
    clamp_reports(ui, count);
    ui->rep_btn_idx %= SMAC_UI_REP_BTN_COUNT;

    switch (ev->cmd) {
    case SMAC_CMD_CANCEL:
    case SMAC_CMD_NAV_BACK:
    case SMAC_CMD_MENU:
        return close_reports(ui);
    case SMAC_CMD_CONTEXT:
        clear_pointer(ui);
        ui->rep_focus_zone ^= 1;
        return 1;
    case SMAC_CMD_ZOOM_IN:
    case SMAC_CMD_ZOOM_OUT:
    case SMAC_CMD_PAN:
        return scroll_reports(ui, count, ev);
    case SMAC_CMD_CURSOR_UP:
    case SMAC_CMD_CURSOR_DOWN:
        clear_pointer(ui);
        if (ui->rep_focus_zone == 0)
            return move_cursor(ui, count, ev->cmd == SMAC_CMD_CURSOR_UP ? -1 : 1);
        return 1;
    case SMAC_CMD_CURSOR_LEFT:
    case SMAC_CMD_CURSOR_RIGHT: {
        clear_pointer(ui);
        int dir = ev->cmd == SMAC_CMD_CURSOR_LEFT ? -1 : 1;
        if (ui->rep_focus_zone == 0) return cycle_tab(ui, dir);
        ui->rep_btn_idx = (uint8_t)((ui->rep_btn_idx + SMAC_UI_REP_BTN_COUNT + dir) %
                                    SMAC_UI_REP_BTN_COUNT);
        return 1;
    }
    case SMAC_CMD_SELECT:
        if (ui->cursor_from_pointer) return select_pointer(ui, w, lay, ev, fac, count);
        return ui->rep_focus_zone == 0 ? cycle_tab(ui, 1) : report_button(ui, w, fac, count);
    default:
        return 0;
    }
}

static const char *faction_stance(const smac_world *w, uint8_t fac, uint8_t other)
{
    if (fac == other) return "Self";
    uint16_t flags = smac_world_diplo_flags(w, fac, other);
    if (!(flags & SMAC_DIPLO_COMMLINK)) return "Unknown";
    if (flags & SMAC_DIPLO_VENDETTA) return "Vendetta";
    if (flags & SMAC_DIPLO_PACT) return "Pact";
    if (flags & SMAC_DIPLO_TREATY) return "Treaty";
    if (flags & SMAC_DIPLO_TRUCE) return "Truce";
    return "Contact";
}

static void project_label(const smac_world *w, uint8_t fac, int i, char *label, size_t size)
{
    const smac_facility *project = &w->rules->facilities[i];
    for (size_t j = 0; j < w->base_count && j < SMAC_SIM_MAX_BASES; ++j) {
        const smac_sim_base *b = &w->bases[j];
        if (b->alive && (b->facilities_mask[i / 64] & (1ULL << (i % 64)))) {
            snprintf(label, size, "%.28s: Built %.20s (%.*s)", project->name, b->name,
                     SMAC_RULES_MAX_NAME,
                     b->faction_id < SMAC_SIM_MAX_FACTIONS ?
                         w->factions[b->faction_id].formal_name : "Unknown");
            return;
        }
    }
    snprintf(label, size, "%.28s: %s", project->name,
             smac_world_faction_has_tech(w, fac, project->preq_idx) ? "Avail" : "Locked");
}

static void report_label(const smac_world *w, uint8_t fac, uint8_t tab, int i,
                         char *label, size_t size)
{
    switch (tab) {
    case REP_BASES: {
        const smac_sim_base *b = &w->bases[i];
        snprintf(label, size, "%.32s  Pop:%u  (%d,%d)", b->name, (unsigned)b->pop_size,
                 (int)b->x, (int)b->y);
        break;
    }
    case REP_UNITS: {
        const smac_sim_unit *u = &w->units[i];
        const char *name = u->proto_id < w->proto_count ? w->protos[u->proto_id].name : "Unit";
        snprintf(label, size, "%.32s  HP:%d/%d  (%d,%d)", name, (int)u->hp, (int)u->max_hp,
                 (int)u->x, (int)u->y);
        break;
    }
    case REP_PROJECTS:
        project_label(w, fac, i, label, size);
        break;
    case REP_FACTIONS: {
        uint8_t other = (uint8_t)i;
        const smac_sim_faction *f = &w->factions[other];
        const char *stance = faction_stance(w, fac, other);
        if (fac == other || smac_world_has_infiltration(w, fac, other))
            snprintf(label, size, "%.28s  %.8s  EC:%" PRId32 " T:%" PRIu32,
                     f->formal_name, stance, f->energy_credits, f->tech_count);
        else
            snprintf(label, size, "%.28s  %.8s  EC:-- T:--", f->formal_name, stance);
        break;
    }
    }
}

void smac_ui_render_reports(const smac_ui_state *ui, const smac_world *w,
                            const smac_ui_layout *lay, smac_iso_assets *assets,
                            uint32_t *fb, unsigned vw, unsigned vh)
{
    /* Report.pcx has seven 29x35 icon cells per state, three states. */
    static const int32_t badge_cols[SMAC_UI_REP_TAB_COUNT] = {2, 4, 0, 1};
    smac_ui_rect panel = lay->rep_panel;
    if (panel.w <= 0 || panel.h <= 0) return;

    uint8_t tab = ui->rep_tab < SMAC_UI_REP_TAB_COUNT ? ui->rep_tab : 0;
    uint8_t fac = active_faction(w);
    int count = count_rep_items(w, fac, tab);
    int cursor = clamp_index(ui->rep_cursor, 0, last_index(count));
    int scroll = keep_visible(cursor, ui->rep_scroll, count);
    char label[64 + SMAC_RULES_MAX_NAME];

    smac_ui_draw_tower_chrome(assets, fb, vw, vh, panel);
    smac_ui_rect header = {panel.x + 20, panel.y + 6, panel.w - 40,
        smac_ui_text_height(assets, SMAC_ISO_FONT_UI, vw, vh, 26)};
    int32_t header_h = lay->rep_tabs[0].y - header.y - 2;
    if (header.h > header_h) header.h = header_h;
    snprintf(label, sizeof label, "REPORTS  %.8s %d/%d   EC: %" PRId32 "   M.Y. %" PRIu32,
             report_tabs[tab], count ? cursor + 1 : 0, count,
             w->factions[fac].energy_credits, w->year);
    int32_t text_w = smac_iso_measure_text_ex(assets, SMAC_ISO_FONT_UI, label);
    int32_t size = header.h < 24 ? header.h : 24;
    int has_icons = assets && assets->report_icons.rgba &&
        assets->report_icons.w >= 204 && assets->report_icons.h >= 105;
    if (assets && fac && assets->faction_art[fac].logo.rgba &&
        size >= 12 && header.w - text_w >= size + 6) {
        smac_ui_draw_sprite_fit(fb, vw, vh, &assets->faction_art[fac].logo,
            (smac_ui_rect){header.x, header.y + (header.h - size) / 2, size, size});
        header.x += size + 6;
        header.w -= size + 6;
    }
    int32_t accent_w = size * 23 / 28;
    if (has_icons && size >= 12 && header.w - text_w >= accent_w + 6) {
        smac_ui_draw_crop(fb, vw, vh, &assets->report_icons,
            (smac_ui_rect){3 + 29 * badge_cols[tab], 38, 23, 28},
            (smac_ui_rect){header.x + header.w - accent_w,
                header.y + (header.h - size) / 2, accent_w, size});
        header.w -= accent_w + 6;
    }
    smac_ui_draw_label_color(assets, fb, vw, vh, header, label, 0, 0x90C8E8FFu);

    for (int t = 0; t < SMAC_UI_REP_TAB_COUNT; ++t) {
        smac_ui_rect r = lay->rep_tabs[t];
        int selected = t == tab;
        smac_ui_draw_lavender_btn_ex(assets, fb, vw, vh, r, "", selected, 0x050910FFu);
        smac_ui_rect text = {r.x + 5, r.y + 2, r.w - 10, r.h - 4};
        if (has_icons && text.w >= 60 && text.h >= 12) {
            int32_t badge_h = text.h < 24 ? text.h : 24;
            smac_ui_draw_crop(fb, vw, vh, &assets->report_icons,
                (smac_ui_rect){3 + 29 * badge_cols[t], 3 + (selected ? 35 : 70), 23, 28},
                (smac_ui_rect){text.x, text.y + (text.h - badge_h) / 2, badge_h * 23 / 28, badge_h});
            text.x += badge_h; text.w -= badge_h;
        }
        smac_ui_draw_label_color(assets, fb, vw, vh, text, report_tabs[t], 1,
                                 0x050910FFu);
    }

    int i = nth_rep_item(w, fac, tab, scroll);
    for (int row = 0; row < SMAC_UI_REP_VISIBLE_ROWS; ++row) {
        smac_ui_rect rect = lay->rep_rows[row];
        int selected = i >= 0 && scroll + row == cursor;
        smac_ui_draw_panel(fb, vw, vh, rect,
                           selected ? 0x7694CEFFu : (row & 1 ? 0x09131EFFu : 0x0D1924FFu),
                           selected && ui->rep_focus_zone == 0 ? 0xC6DCFCFFu : selected ? 0x344272FFu : 0x314E2CFFu);
        if (i >= 0) {
            report_label(w, fac, tab, i, label, sizeof label);
            rect.x += 6; rect.w -= 12;
            smac_ui_draw_label_color(assets, fb, vw, vh, rect, label, 0,
                                     selected ? 0x050910FFu : 0xB2CEDBFFu);
            i = next_rep_item(w, fac, tab, i + 1);
        }
    }

    for (int btn = 0; btn < SMAC_UI_REP_BTN_COUNT; ++btn)
        smac_ui_draw_button(assets, fb, vw, vh, lay->rep_btns[btn], report_buttons[btn],
                            ui->rep_focus_zone == 1 && ui->rep_btn_idx == btn);
}
