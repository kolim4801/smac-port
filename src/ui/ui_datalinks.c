/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/internal.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static int clamp_index(int index, int low, int high)
{
    return index < low ? low : (index > high ? high : index);
}

static int last_index(int count)
{
    return count > 0 ? count - 1 : 0;
}

static int max_scroll(int count, int rows)
{
    return count > rows ? count - rows : 0;
}

static int keep_visible(int cursor, int scroll, int count, int rows)
{
    scroll = clamp_index(scroll, 0, max_scroll(count, rows));
    return clamp_index(scroll, cursor - rows + 1, cursor);
}

static int visible_cursor(int cursor, int scroll, int count, int rows)
{
    return clamp_index(cursor, scroll, clamp_index(scroll + rows - 1, 0, last_index(count)));
}

static uint8_t active_faction(const smac_world *w)
{
    return w && w->active_faction > 0 && w->active_faction < SMAC_SIM_MAX_FACTIONS &&
           w->factions[w->active_faction].active ? w->active_faction : 0;
}

static int close_screen(smac_ui_state *ui)
{
    ui->screen = SMAC_UI_SCREEN_MAP;
    return 1;
}

static void clear_pointer(smac_ui_state *ui)
{
    ui->cursor_from_pointer = 0;
    ui->pointer_device = -1;
}

static uint8_t wrap_index(int index, int dir, int count)
{
    return (uint8_t)((index + count + dir) % count);
}

static int scroll_direction(const smac_input_event *ev)
{
    if (ev->cmd == SMAC_CMD_ZOOM_IN || (ev->cmd == SMAC_CMD_PAN && ev->dy > 0.0f))
        return -1;
    if (ev->cmd == SMAC_CMD_ZOOM_OUT || (ev->cmd == SMAC_CMD_PAN && ev->dy < 0.0f))
        return 1;
    return 0;
}

static int tech_count(const smac_rules *rules)
{
    if (!rules || !rules->techs) return 0;
    return rules->tech_count < 128 ? (int)rules->tech_count : 128;
}

static int collect_research(const smac_world *w, uint8_t fac, int32_t out[128])
{
    int count = 0;
    int limit = tech_count(w->rules);
    for (int32_t t = 0; t < limit; ++t) {
        if (smac_world_can_research(w, fac, t)) out[count++] = t;
    }
    return count;
}

static void clamp_research(smac_ui_state *ui, int count)
{
    ui->research_cursor = (uint8_t)clamp_index(ui->research_cursor, 0, last_index(count));
    ui->research_scroll = (uint8_t)keep_visible(ui->research_cursor, ui->research_scroll,
                                               count, SMAC_UI_RESEARCH_VISIBLE_ROWS);
}

void smac_ui_open_research(smac_ui_state *ui, const smac_world *w)
{
    uint8_t fac = active_faction(w);
    if (!ui || !fac) return;
    ui->screen = SMAC_UI_SCREEN_RESEARCH;
    ui->research_focus_zone = ui->research_cursor = ui->research_scroll = ui->research_btn_idx = 0;

    int32_t techs[128];
    int count = collect_research(w, fac, techs);
    for (int i = 0; i < count; ++i) {
        if (techs[i] == w->factions[fac].research_target) {
            ui->research_cursor = (uint8_t)i;
            break;
        }
    }
    clamp_research(ui, count);
}

static int scroll_research(smac_ui_state *ui, int count, int dir)
{
    int rows = SMAC_UI_RESEARCH_VISIBLE_ROWS;
    int scroll = clamp_index(ui->research_scroll + dir, 0, max_scroll(count, rows));
    ui->research_scroll = (uint8_t)scroll;
    ui->research_cursor = (uint8_t)visible_cursor(ui->research_cursor, scroll, count, rows);
    return 1;
}

static int commit_research(smac_ui_state *ui, smac_world *w, uint8_t fac, int32_t tech)
{
    int result = tech >= 0 ? smac_world_set_research(w, fac, tech) : -1;
    if (result == 0) close_screen(ui);
    snprintf(ui->status_msg, sizeof ui->status_msg, "%s",
             result == 0 ? "Research target updated" : "Cannot set research");
    return 1;
}

static int research_button(smac_ui_state *ui, smac_world *w, uint8_t fac,
                           const int32_t techs[128], int count)
{
    switch (ui->research_btn_idx) {
    case 0: return scroll_research(ui, count, -1);
    case 1: return scroll_research(ui, count, 1);
    case 2: return commit_research(ui, w, fac, count ? techs[ui->research_cursor] : -1);
    case 3:
        smac_ui_open_datalinks(ui, w, 0, count ? (uint16_t)techs[ui->research_cursor] : 0);
        return 1;
    case 4: return close_screen(ui);
    default: return 0;
    }
}

static int handle_research_event(smac_ui_state *ui, smac_world *w,
                                 const smac_ui_layout *lay, const smac_input_event *ev)
{
    if (!ui || !lay || !ev) return 0;
    uint8_t fac = active_faction(w);
    if (!fac) return close_screen(ui);

    int32_t techs[128];
    int count = collect_research(w, fac, techs);
    clamp_research(ui, count);
    ui->research_btn_idx %= SMAC_UI_RESEARCH_BTN_COUNT;

    switch (ev->cmd) {
    case SMAC_CMD_CANCEL:
    case SMAC_CMD_NAV_BACK:
    case SMAC_CMD_MENU:
        return close_screen(ui);
    case SMAC_CMD_CONTEXT:
        clear_pointer(ui);
        ui->research_focus_zone ^= 1;
        return 1;
    case SMAC_CMD_ZOOM_IN:
    case SMAC_CMD_ZOOM_OUT:
    case SMAC_CMD_PAN:
        return scroll_research(ui, count, scroll_direction(ev));
    case SMAC_CMD_CURSOR_UP:
    case SMAC_CMD_CURSOR_DOWN:
        clear_pointer(ui);
        if (ui->research_focus_zone == 0) {
            int dir = ev->cmd == SMAC_CMD_CURSOR_UP ? -1 : 1;
            ui->research_cursor = (uint8_t)clamp_index(ui->research_cursor + dir,
                                                       0, last_index(count));
            clamp_research(ui, count);
        }
        return 1;
    case SMAC_CMD_CURSOR_LEFT:
    case SMAC_CMD_CURSOR_RIGHT:
        clear_pointer(ui);
        if (ui->research_focus_zone == 1) {
            int dir = ev->cmd == SMAC_CMD_CURSOR_LEFT ? -1 : 1;
            ui->research_btn_idx = wrap_index(ui->research_btn_idx, dir, SMAC_UI_RESEARCH_BTN_COUNT);
        }
        return 1;
    case SMAC_CMD_SELECT:
        if (ui->cursor_from_pointer) {
            int32_t x = (int32_t)ev->x, y = (int32_t)ev->y;
            for (int row = 0; row < SMAC_UI_RESEARCH_VISIBLE_ROWS; ++row) {
                int index = ui->research_scroll + row;
                if (index >= count) break;
                if (!smac_ui_rect_contains(&lay->research_rows[row], x, y)) continue;
                ui->research_focus_zone = 0;
                ui->research_cursor = (uint8_t)index;
                return commit_research(ui, w, fac, techs[index]);
            }
            for (uint8_t btn = 0; btn < SMAC_UI_RESEARCH_BTN_COUNT; ++btn) {
                if (!smac_ui_rect_contains(&lay->research_btns[btn], x, y)) continue;
                ui->research_focus_zone = 1;
                ui->research_btn_idx = btn;
                return research_button(ui, w, fac, techs, count);
            }
            return 0;
        }
        if (ui->research_focus_zone == 1) return research_button(ui, w, fac, techs, count);
        return commit_research(ui, w, fac, count ? techs[ui->research_cursor] : -1);
    default:
        return 0;
    }
}

static const char *tech_name(const smac_rules *rules, int32_t index)
{
    if (index == SMAC_PREQ_NONE) return "None";
    if (index == SMAC_PREQ_DISABLE) return "Disable";
    if (index >= 0 && index < tech_count(rules)) return rules->techs[index].name;
    return "Unknown";
}

static int32_t labs_per_turn(const smac_world *w, uint8_t fac)
{
    int64_t labs = 0;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *base = &w->bases[i];
        if (base->alive && base->faction_id == fac) labs += base->labs_out;
    }
    if (labs > INT32_MAX) return INT32_MAX;
    if (labs < INT32_MIN) return INT32_MIN;
    return (int32_t)labs;
}

static const smac_iso_sprite *tech_thumb(smac_iso_assets *assets, int32_t tech)
{
    char path[40];
    snprintf(path, sizeof path, "techs/tech%03" PRId32 ".pcx", tech);
    return smac_iso_assets_get_thumb_pcx(assets, NULL, path);
}

static void draw_thumbnail(uint32_t *fb, unsigned vw, unsigned vh,
                           smac_ui_rect frame, const smac_iso_sprite *sprite)
{
    smac_ui_draw_panel(fb, vw, vh, frame, 0x09131EFFu, 0x44647AFFu);
    smac_ui_draw_sprite_fit(fb, vw, vh, sprite,
        (smac_ui_rect){frame.x + 2, frame.y + 2, frame.w - 4, frame.h - 4});
}

void smac_ui_render_research(const smac_ui_state *ui, const smac_world *w,
                             const smac_ui_layout *lay, smac_iso_assets *assets,
                             uint32_t *fb, unsigned vw, unsigned vh)
{
    static const char *const buttons[SMAC_UI_RESEARCH_BTN_COUNT] = {
        "Prev", "Next", "Research", "Datalinks", "Close"
    };
    smac_ui_rect panel = lay->research_panel;
    uint8_t fac = active_faction(w);
    if (!fac || panel.w <= 0 || panel.h <= 0) return;

    const smac_sim_faction *f = &w->factions[fac];
    int32_t techs[128];
    int count = collect_research(w, fac, techs);
    int cursor = clamp_index(ui->research_cursor, 0, last_index(count));
    int scroll = keep_visible(cursor, ui->research_scroll, count, SMAC_UI_RESEARCH_VISIBLE_ROWS);
    char label[96];
    snprintf(label, sizeof label, "Research: %.36s  Labs:%" PRId32 " (+%" PRId32 "/t)",
             tech_name(w->rules, f->research_target), f->research_accum, labs_per_turn(w, fac));
    smac_ui_draw_tower_chrome(assets, fb, vw, vh, panel);
    smac_ui_rect header = {panel.x + 20, panel.y + 6, panel.w - 40,
        smac_ui_text_height(assets, SMAC_ISO_FONT_UI, vw, vh, 16)};
    int32_t thumb_h = lay->research_rows[0].y - header.y - 4;
    if (header.h > thumb_h) header.h = thumb_h;
    int32_t thumb_w = thumb_h * 4 / 3;
    if (thumb_w > header.w / 5) thumb_w = header.w / 5;
    if (assets && count && thumb_w >= 24 && thumb_h >= 16) {
        const smac_iso_sprite *thumb = tech_thumb(assets, techs[cursor]);
        if (thumb) {
            smac_ui_rect frame = {header.x + header.w - thumb_w, header.y, thumb_w, thumb_h};
            draw_thumbnail(fb, vw, vh, frame, thumb);
            header.w -= thumb_w + 6;
        }
    }
    smac_ui_draw_label_color(assets, fb, vw, vh, header, label, 0, 0x8EAAD8FFu);

    if (count == 0)
        smac_ui_draw_label(assets, fb, vw, vh, lay->research_rows[0], "No techs available", 0);
    for (int row = 0; row < SMAC_UI_RESEARCH_VISIBLE_ROWS && scroll + row < count; ++row) {
        int index = scroll + row;
        int32_t tech = techs[index];
        smac_ui_rect rect = lay->research_rows[row];
        int selected = index == cursor;
        snprintf(label, sizeof label, "%s%.63s", tech == f->research_target ? "> " : "",
                 tech_name(w->rules, tech));
        smac_ui_draw_panel(fb, vw, vh, rect, selected ? 0x7694CEFFu : 0x09131EFFu,
                           selected && ui->research_focus_zone == 0 ? 0xC6DCFCFFu : selected ? 0x344272FFu : 0x314E2CFFu);
        smac_ui_rect text_rect = {rect.x + 4, rect.y, rect.w - 8, rect.h};
        smac_ui_draw_label_color(assets, fb, vw, vh, text_rect, label, 0,
                                 selected ? 0x050910FFu : 0xB6D8E8FFu);
    }
    for (int btn = 0; btn < SMAC_UI_RESEARCH_BTN_COUNT; ++btn)
        smac_ui_draw_button(assets, fb, vw, vh, lay->research_btns[btn], buttons[btn],
                            ui->research_focus_zone == 1 && ui->research_btn_idx == btn);
}

enum datalinks_category {
    DL_TECHS, DL_FACILITIES, DL_CHASSIS, DL_WEAPONS, DL_ARMOR, DL_ABILITIES, DL_SOCIAL, DL_FACTIONS
};

static const char *const category_names[SMAC_UI_DL_CAT_COUNT] = {
    "Techs", "Facilities", "Chassis", "Weapons", "Armor", "Abilities", "Social", "Factions"
};

static int datalinks_count(const smac_rules *rules, uint8_t cat)
{
    if (!rules) return 0;
    switch (cat) {
    case DL_TECHS: return tech_count(rules);
    case DL_FACILITIES: return rules->facilities ? (int)rules->facility_count : 0;
    case DL_CHASSIS: return rules->chassis ? (int)rules->chassis_count : 0;
    case DL_WEAPONS: return rules->weapons ? (int)rules->weapon_count : 0;
    case DL_ARMOR: return rules->defenses ? (int)rules->defense_count : 0;
    case DL_ABILITIES: return rules->abilities ? (int)rules->ability_count : 0;
    case DL_SOCIAL: return rules->socio_models ? (int)rules->socio_model_count : 0;
    case DL_FACTIONS: return rules->factions ? (int)rules->faction_count : 0;
    default: return 0;
    }
}

static void clamp_datalinks(smac_ui_state *ui, int count)
{
    ui->dl_cursor = (uint16_t)clamp_index(ui->dl_cursor, 0, last_index(count));
    ui->dl_scroll = (uint16_t)keep_visible(ui->dl_cursor, ui->dl_scroll,
                                         count, SMAC_UI_DL_VISIBLE_ROWS);
}

void smac_ui_open_datalinks(smac_ui_state *ui, const smac_world *w, uint8_t cat, uint16_t cursor)
{
    if (!ui || !w) return;
    ui->screen = SMAC_UI_SCREEN_DATALINKS;
    ui->dl_category = cat < SMAC_UI_DL_CAT_COUNT ? cat : 0;
    ui->dl_focus_zone = ui->dl_btn_idx = 0;
    ui->dl_cursor = cursor;
    ui->dl_scroll = 0;
    clamp_datalinks(ui, datalinks_count(w->rules, ui->dl_category));
}

static int scroll_datalinks(smac_ui_state *ui, int count, int dir)
{
    int rows = SMAC_UI_DL_VISIBLE_ROWS;
    int scroll = clamp_index(ui->dl_scroll + dir, 0, max_scroll(count, rows));
    ui->dl_scroll = (uint16_t)scroll;
    ui->dl_cursor = (uint16_t)visible_cursor(ui->dl_cursor, scroll, count, rows);
    return 1;
}

static int switch_category(smac_ui_state *ui, int dir)
{
    ui->dl_category = wrap_index(ui->dl_category, dir, SMAC_UI_DL_CAT_COUNT);
    ui->dl_cursor = ui->dl_scroll = 0;
    return 1;
}

static int datalinks_button(smac_ui_state *ui, int count)
{
    switch (ui->dl_btn_idx) {
    case 0: return scroll_datalinks(ui, count, -1);
    case 1: return scroll_datalinks(ui, count, 1);
    case 2: return switch_category(ui, -1);
    case 3: return switch_category(ui, 1);
    case 4: return close_screen(ui);
    default: return 0;
    }
}

static int handle_datalinks_event(smac_ui_state *ui, const smac_world *w,
                                  const smac_ui_layout *lay, const smac_input_event *ev)
{
    if (!ui || !w || !lay || !ev) return 0;
    if (ui->dl_category >= SMAC_UI_DL_CAT_COUNT) ui->dl_category = 0;
    int count = datalinks_count(w->rules, ui->dl_category);
    clamp_datalinks(ui, count);
    ui->dl_btn_idx %= SMAC_UI_DL_BTN_COUNT;

    switch (ev->cmd) {
    case SMAC_CMD_CANCEL:
    case SMAC_CMD_NAV_BACK:
    case SMAC_CMD_MENU:
        return close_screen(ui);
    case SMAC_CMD_CONTEXT:
        clear_pointer(ui);
        ui->dl_focus_zone ^= 1;
        return 1;
    case SMAC_CMD_ZOOM_IN:
    case SMAC_CMD_ZOOM_OUT:
    case SMAC_CMD_PAN:
        return scroll_datalinks(ui, count, scroll_direction(ev));
    case SMAC_CMD_CURSOR_UP:
    case SMAC_CMD_CURSOR_DOWN:
        clear_pointer(ui);
        if (ui->dl_focus_zone == 0) {
            int dir = ev->cmd == SMAC_CMD_CURSOR_UP ? -1 : 1;
            ui->dl_cursor = (uint16_t)clamp_index(ui->dl_cursor + dir, 0, last_index(count));
            clamp_datalinks(ui, count);
        }
        return 1;
    case SMAC_CMD_CURSOR_LEFT:
    case SMAC_CMD_CURSOR_RIGHT: {
        clear_pointer(ui);
        int dir = ev->cmd == SMAC_CMD_CURSOR_LEFT ? -1 : 1;
        if (ui->dl_focus_zone == 0) return switch_category(ui, dir);
        ui->dl_btn_idx = wrap_index(ui->dl_btn_idx, dir, SMAC_UI_DL_BTN_COUNT);
        return 1;
    }
    case SMAC_CMD_SELECT:
        if (ui->cursor_from_pointer) {
            int32_t x = (int32_t)ev->x, y = (int32_t)ev->y;
            for (int row = 0; row < SMAC_UI_DL_VISIBLE_ROWS; ++row) {
                int index = ui->dl_scroll + row;
                if (index >= count) break;
                if (!smac_ui_rect_contains(&lay->dl_rows[row], x, y)) continue;
                ui->dl_focus_zone = 0;
                ui->dl_cursor = (uint16_t)index;
                return 1;
            }
            for (uint8_t btn = 0; btn < SMAC_UI_DL_BTN_COUNT; ++btn) {
                if (!smac_ui_rect_contains(&lay->dl_btns[btn], x, y)) continue;
                ui->dl_focus_zone = 1;
                ui->dl_btn_idx = btn;
                return datalinks_button(ui, count);
            }
            return 0;
        }
        return ui->dl_focus_zone == 0 ? switch_category(ui, 1) : datalinks_button(ui, count);
    default:
        return 0;
    }
}

static const char *datalinks_entry_name(const smac_rules *r, uint8_t cat, int idx)
{
    if (idx < 0 || idx >= datalinks_count(r, cat)) return "--";

    const char *name;
    switch (cat) {
    case DL_TECHS: name = r->techs[idx].name; break;
    case DL_FACILITIES: name = r->facilities[idx].name; break;
    case DL_CHASSIS: name = r->chassis[idx].name; break;
    case DL_WEAPONS: name = r->weapons[idx].name; break;
    case DL_ARMOR: name = r->defenses[idx].name; break;
    case DL_ABILITIES: name = r->abilities[idx].name; break;
    case DL_SOCIAL: name = r->socio_models[idx].name; break;
    case DL_FACTIONS:
        name = r->factions[idx].formal_name[0] ? r->factions[idx].formal_name
                                             : r->factions[idx].file_stem;
        break;
    default: return "--";
    }
    return name[0] ? name : "--";
}

static void datalinks_social_ratings(const smac_socio_model *model, char line[96])
{
    static const char *const stats[SMAC_RULES_SOCIO_EFFECTS] = {
        "ECON", "EFFIC", "SUPP", "TAL", "MORL", "POL", "GROW", "PLAN", "PRB", "IND", "RES"
    };
    size_t used = 0;
    for (int i = 0; i < SMAC_RULES_SOCIO_EFFECTS; ++i) {
        if (!model->deltas[i]) continue;
        size_t remaining = 96 - used;
        int written = snprintf(line + used, remaining, "%s%s:%+d",
                               used ? " " : "", stats[i], model->deltas[i]);
        if (written < 0 || (size_t)written >= remaining) {
            line[used] = '\0';
            break;
        }
        used += (size_t)written;
    }
}

static void datalinks_details(const smac_world *w, uint8_t fac, uint8_t cat, int idx,
                              char lines[4][96])
{
    const smac_rules *r = w->rules;
    for (int i = 0; i < 4; ++i) lines[i][0] = '\0';
    if (idx < 0 || idx >= datalinks_count(r, cat)) return;

    const char *name = datalinks_entry_name(r, cat, idx);
    snprintf(lines[0], sizeof lines[0], "%s", name);
    switch (cat) {
    case DL_TECHS: {
        const smac_tech *tech = &r->techs[idx];
        snprintf(lines[1], sizeof lines[1], "Preqs: %.41s, %.41s",
                 tech_name(r, tech->preq1_idx), tech_name(r, tech->preq2_idx));
        snprintf(lines[2], sizeof lines[2], "Flags: 0x%" PRIX32, tech->flags);
        const char *status = "Locked";
        if (fac && smac_world_faction_has_tech(w, fac, (int16_t)idx))
            status = "Known";
        else if (fac && smac_world_can_research(w, fac, idx))
            status = "Available";
        snprintf(lines[3], sizeof lines[3], "%s", status);
        break;
    }
    case DL_FACILITIES: {
        const smac_facility *facility = &r->facilities[idx];
        if (facility->is_project)
            snprintf(lines[0], sizeof lines[0], "[Project] %s", name);
        snprintf(lines[1], sizeof lines[1], "Preq: %.48s  Cost: %" PRId32 "  Maint: %" PRId32,
                 tech_name(r, facility->preq_idx), facility->cost, facility->maint);
        if (facility->free_tech_idx >= 0)
            snprintf(lines[2], sizeof lines[2], "Free tech: %s", tech_name(r, facility->free_tech_idx));
        snprintf(lines[3], sizeof lines[3], "%.80s", facility->desc);
        break;
    }
    case DL_CHASSIS: {
        const smac_chassis *chassis = &r->chassis[idx];
        snprintf(lines[1], sizeof lines[1], "Preq: %.48s  Speed: %" PRId32 "  Triad: %" PRId32,
                 tech_name(r, chassis->preq_idx), chassis->speed, chassis->triad);
        snprintf(lines[2], sizeof lines[2], "Range: %" PRId32 "  Cargo: %" PRId32 "  Cost: %" PRId32,
                 chassis->range, chassis->cargo, chassis->cost);
        break;
    }
    case DL_WEAPONS: {
        const smac_weapon *weapon = &r->weapons[idx];
        snprintf(lines[1], sizeof lines[1], "Preq: %.48s  Off: %" PRId32 "  Mode: %" PRId32,
                 tech_name(r, weapon->preq_idx), weapon->offense, weapon->mode);
        snprintf(lines[2], sizeof lines[2], "Cost: %" PRId32, weapon->cost);
        break;
    }
    case DL_ARMOR: {
        const smac_defense *armor = &r->defenses[idx];
        snprintf(lines[1], sizeof lines[1], "Preq: %.48s  Def: %" PRId32 "  Mode: %" PRId32,
                 tech_name(r, armor->preq_idx), armor->defense, armor->mode);
        snprintf(lines[2], sizeof lines[2], "Cost: %" PRId32, armor->cost);
        break;
    }
    case DL_ABILITIES: {
        const smac_ability *ability = &r->abilities[idx];
        snprintf(lines[1], sizeof lines[1], "Preq: %s  Cost: %" PRId32,
                 tech_name(r, ability->preq_idx), ability->cost);
        snprintf(lines[2], sizeof lines[2], "Flags: 0x%" PRIX32, ability->flags);
        snprintf(lines[3], sizeof lines[3], "%.80s", ability->desc);
        break;
    }
    case DL_SOCIAL: {
        static const char *const categories[SMAC_RULES_SOCIO_CATEGORIES] = {
            "Politics", "Economics", "Values", "Future"
        };
        const smac_socio_model *model = &r->socio_models[idx];
        int category = model->category_idx;
        if (category >= 0 && category < SMAC_RULES_SOCIO_CATEGORIES)
            snprintf(lines[0], sizeof lines[0], "%s: %s", categories[category], name);
        snprintf(lines[1], sizeof lines[1], "Preq: %s", tech_name(r, model->preq_idx));
        datalinks_social_ratings(model, lines[2]);
        break;
    }
    case DL_FACTIONS: {
        const smac_faction *faction = &r->factions[idx];
        snprintf(lines[1], sizeof lines[1], "Leader: %s", faction->leader_name);
        snprintf(lines[2], sizeof lines[2], "Favored: %.18s/%.18s  Aversion: %.18s/%.18s",
                 faction->favored.category, faction->favored.model,
                 faction->aversion.category, faction->aversion.model);
        if (faction->mod_count > 0 && faction->mod_count <= SMAC_RULES_MAX_MODS)
            snprintf(lines[3], sizeof lines[3], "Mod: %s %s",
                     faction->mods[0].kind, faction->mods[0].value);
        break;
    }
    }
}

static const smac_iso_sprite *datalinks_thumb(const smac_world *w, smac_iso_assets *assets,
                                            uint8_t cat, int idx)
{
    if (cat == DL_TECHS) return tech_thumb(assets, idx);
    if (cat == DL_FACILITIES) {
        const smac_facility *facilities = w->rules->facilities;
        char path[40];
        if (facilities[idx].is_project) {
            int first = 0;
            while (first < idx && !facilities[first].is_project) ++first;
            snprintf(path, sizeof path, "projs/proj%03d.pcx", idx - first);
            const smac_iso_sprite *project = smac_iso_assets_get_thumb_pcx(assets, NULL, path);
            if (project) return project;
        }
        snprintf(path, sizeof path, "facs/fac%03d.pcx", idx);
        return smac_iso_assets_get_thumb_pcx(assets, NULL, path);
    }
    if (cat == DL_FACTIONS) {
        const char *stem = w->rules->factions[idx].file_stem;
        /* Rules entries need not have the same order as world faction IDs. */
        for (uint8_t f = 1; stem[0] && f < SMAC_SIM_MAX_FACTIONS; ++f) {
            if (strcmp(stem, w->factions[f].file_stem) != 0) continue;
            const smac_iso_faction_art *art = &assets->faction_art[f];
            if (art->portrait_dl.rgba) return &art->portrait_dl;
            if (art->logo.rgba) return &art->logo;
        }
    }
    return NULL;
}

static smac_iso_sprite datalinks_voxel(const smac_ui_state *ui, const smac_world *w,
                                     smac_iso_assets *assets, uint8_t cat, int idx,
                                     smac_ui_rect frame)
{
    const smac_rules *r = w->rules;
    if (idx > UINT8_MAX || !r->chassis || !r->chassis_count)
        return (smac_iso_sprite){0};
    smac_sim_proto draft = {
        .chassis_id = cat == DL_CHASSIS ? (uint8_t)idx : 0,
        .weapon_id = cat == DL_WEAPONS ? (uint8_t)idx : 0
    };
    const smac_chassis *ch = &r->chassis[draft.chassis_id];
    draft.triad = (uint8_t)ch->triad;
    draft.speed = (uint8_t)clamp_index(ch->speed, 0, UINT8_MAX);
    uint8_t fac = active_faction(w);
    if (!fac) fac = 1;
    uint8_t facing = (uint8_t)((ui->anim_tick / 8u) & 7u);
    uint32_t rgb = smac_iso_faction_color_ex(assets, fac, SMAC_ISO_COLOR_VEHICLE);
    uint16_t width = (uint16_t)clamp_index(frame.w - 4, SMAC_VOXEL_MIN_SPRITE_DIM,
                                          SMAC_VOXEL_MAX_SPRITE_DIM);
    uint16_t height = (uint16_t)clamp_index(frame.h - 4, SMAC_VOXEL_MIN_SPRITE_DIM,
                                           SMAC_VOXEL_MAX_SPRITE_DIM);
    uint8_t bake_budget = assets->voxel_bake_budget;
    assets->voxel_bake_budget = 0;
    const smac_voxel_sprite *voxel = smac_iso_resolve_proto_voxel(
        w, assets, &assets->ui_voxel_cache, &draft, fac, 0u, facing, rgb, width, height, 1);
    assets->voxel_bake_budget = bake_budget;
    if (!voxel) return (smac_iso_sprite){0};
    return (smac_iso_sprite){.rgba = voxel->rgba, .w = voxel->width, .h = voxel->height};
}

void smac_ui_render_datalinks(const smac_ui_state *ui, const smac_world *w,
                              const smac_ui_layout *lay, smac_iso_assets *assets,
                              uint32_t *fb, unsigned vw, unsigned vh)
{
    static const char *const buttons[SMAC_UI_DL_BTN_COUNT] = {
        "Prev", "Next", "Cat <", "Cat >", "Close"
    };
    smac_ui_rect panel = lay->dl_panel;
    if (panel.w <= 0 || panel.h <= 0) return;

    uint8_t cat = ui->dl_category < SMAC_UI_DL_CAT_COUNT ? ui->dl_category : 0;
    int count = datalinks_count(w->rules, cat);
    int cursor = clamp_index(ui->dl_cursor, 0, last_index(count));
    int scroll = keep_visible(cursor, ui->dl_scroll, count, SMAC_UI_DL_VISIBLE_ROWS);
    char label[96];
    snprintf(label, sizeof label, "Datalinks: %s (%d/%d)", category_names[cat],
             count ? cursor + 1 : 0, count);
    smac_ui_draw_tower_chrome(assets, fb, vw, vh, panel);
    smac_ui_rect header = {panel.x + 20, panel.y + 6, panel.w - 40,
        smac_ui_text_height(assets, SMAC_ISO_FONT_UI, vw, vh, 16)};
    smac_ui_draw_label_color(assets, fb, vw, vh, header, label, 0, 0x8EAAD8FFu);

    for (int row = 0; row < SMAC_UI_DL_VISIBLE_ROWS && scroll + row < count; ++row) {
        int index = scroll + row;
        int selected = index == cursor;
        smac_ui_rect rect = lay->dl_rows[row];
        smac_ui_draw_panel(fb, vw, vh, rect, selected ? 0x7694CEFFu : 0x09131EFFu,
                           selected && ui->dl_focus_zone == 0 ? 0xC6DCFCFFu : selected ? 0x344272FFu : 0x314E2CFFu);
        smac_ui_rect text_rect = {rect.x + 4, rect.y, rect.w - 8, rect.h};
        smac_ui_draw_label_color(assets, fb, vw, vh, text_rect,
                                 datalinks_entry_name(w->rules, cat, index), 0,
                                 selected ? 0x050910FFu : 0xB6D8E8FFu);
    }

    smac_ui_rect box = lay->dl_detail_box;
    smac_ui_rect detail = {box.x + 3, box.y + 3, box.w - 6, box.h - 6};
    smac_ui_draw_panel(fb, vw, vh, detail, 0x09131EFFu, 0x314E2CFFu);
    if (assets && assets->holobook_bg.rgba && detail.w > 4 && detail.h > 4) {
        smac_ui_rect accent = {detail.x + 2, detail.y + 2, detail.w - 4, detail.h - 4};
        smac_ui_draw_sprite_fit(fb, vw, vh, &assets->holobook_bg, accent);
        smac_iso_draw_rect(fb, vw, vh, accent.x, accent.y, accent.w, accent.h, 0x09131EDCu);
    }
    int32_t art_w = detail.w / 3;
    int32_t art_h = art_w < detail.h - 8 ? art_w : detail.h - 8;
    smac_ui_rect frame = {detail.x + detail.w - art_w - 4, detail.y + 4, art_w, art_h};
    int32_t art_bottom = detail.y;
    if (assets && count && art_w >= 24 && art_h >= 20) {
        smac_iso_sprite model = {0};
        const smac_iso_sprite *thumb;
        if (cat == DL_CHASSIS || cat == DL_WEAPONS) {
            model = datalinks_voxel(ui, w, assets, cat, cursor, frame);
            thumb = model.rgba ? &model : NULL;
        } else {
            thumb = datalinks_thumb(w, assets, cat, cursor);
        }
        if (thumb) {
            draw_thumbnail(fb, vw, vh, frame, thumb);
            art_bottom = frame.y + frame.h;
        }
    }
    char lines[4][96];
    datalinks_details(w, cat == DL_TECHS ? active_faction(w) : 0, cat, cursor, lines);
    int32_t line_h = detail.h / 4;
    for (int i = 0; i < 4; ++i) {
        smac_ui_rect line = {detail.x + 4, detail.y + i * line_h,
                             detail.w - 8, line_h};
        if (line.y < art_bottom) line.w -= art_w + 4;
        smac_ui_draw_label(assets, fb, vw, vh, line, lines[i], 0);
    }

    for (int btn = 0; btn < SMAC_UI_DL_BTN_COUNT; ++btn)
        smac_ui_draw_button(assets, fb, vw, vh, lay->dl_btns[btn], buttons[btn],
                            ui->dl_focus_zone == 1 && ui->dl_btn_idx == btn);
}

int smac_ui_handle_research_event(smac_ui_state *ui, smac_world *w,
    const smac_ui_layout *lay, const smac_input_event *ev)
{
    if (!ui) return 0;
    const unsigned old[] = {ui->research_focus_zone, ui->research_cursor, ui->research_btn_idx};
    int result = handle_research_event(ui, w, lay, ev);
    if (old[0] != ui->research_focus_zone || old[1] != ui->research_cursor || old[2] != ui->research_btn_idx)
        smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_BUTTON_CHANGE);
    return result;
}

int smac_ui_handle_datalinks_event(smac_ui_state *ui, const smac_world *w,
    const smac_ui_layout *lay, const smac_input_event *ev)
{
    if (!ui) return 0;
    const unsigned old[] = {ui->dl_focus_zone, ui->dl_category, ui->dl_cursor, ui->dl_btn_idx};
    int result = handle_datalinks_event(ui, w, lay, ev);
    if (old[0] != ui->dl_focus_zone || old[1] != ui->dl_category || old[2] != ui->dl_cursor || old[3] != ui->dl_btn_idx)
        smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_BUTTON_CHANGE);
    return result;
}
