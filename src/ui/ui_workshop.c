/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/internal.h"
#include "sim/internal.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static int workshop_faction_valid(uint8_t fac)
{
    return fac > 0 && fac < SMAC_SIM_MAX_FACTIONS;
}

static uint16_t collect_protos(const smac_world *w, uint8_t fac, uint16_t ids[128])
{
    uint16_t count = 0;
    if (!w->protos) return 0;
    for (uint16_t id = 0; id < 64 && id < w->proto_count; ++id) {
        const smac_sim_proto *p = &w->protos[id];
        if (p->active && smac_world_faction_has_tech(w, fac, p->preq_tech))
            ids[count++] = id;
    }
    for (uint16_t id = fac * 64; id < (fac + 1) * 64 && id < w->proto_count; ++id) {
        if (w->protos[id].active) ids[count++] = id;
    }
    return count;
}

static void build_spec(const smac_ui_state *ui, smac_proto_spec *out)
{
    *out = (smac_proto_spec){
        .chassis_id = ui->ws_chassis,
        .weapon_id = ui->ws_weapon,
        .armor_id = ui->ws_armor,
        .reactor_id = ui->ws_reactor,
        .ability_flags = (ui->ws_abil1 ? UINT32_C(1) << (ui->ws_abil1 - 1) : 0u) |
                         (ui->ws_abil2 ? UINT32_C(1) << (ui->ws_abil2 - 1) : 0u)
    };
}

static void load_proto_draft(smac_ui_state *ui, const smac_world *w, uint16_t pid)
{
    const smac_sim_proto *p = &w->protos[pid];
    ui->ws_chassis = p->chassis_id;
    ui->ws_weapon = p->weapon_id;
    ui->ws_armor = p->armor_id;
    ui->ws_reactor = p->reactor_id;
    ui->ws_abil1 = ui->ws_abil2 = 0;
    for (uint8_t bit = 0; bit < 32; ++bit) {
        if (!(p->ability_flags & (UINT32_C(1) << bit))) continue;
        if (!ui->ws_abil1) {
            ui->ws_abil1 = bit + 1;
        } else {
            ui->ws_abil2 = bit + 1;
            break;
        }
    }
}

void smac_ui_open_workshop(smac_ui_state *ui, const smac_world *w)
{
    if (!ui || !w || !workshop_faction_valid(w->active_faction)) return;
    uint16_t ids[128];
    ui->screen = SMAC_UI_SCREEN_WORKSHOP;
    ui->ws_focus_zone = ui->ws_comp_row = ui->ws_btn_idx = 0;
    ui->ws_proto_cursor = ui->ws_proto_scroll = 0;
    if (collect_protos(w, w->active_faction, ids)) {
        load_proto_draft(ui, w, ids[0]);
    } else {
        ui->ws_chassis = ui->ws_weapon = ui->ws_armor = ui->ws_reactor = 0;
        ui->ws_abil1 = ui->ws_abil2 = 0;
    }
}

typedef struct workshop_component {
    const char *name;
    int16_t preq;
} workshop_component;

static workshop_component component_at(const smac_rules *r, unsigned row, size_t value)
{
    if (row >= 4 && value == 0) return (workshop_component){"None", SMAC_PREQ_NONE};
    if (!r) return (workshop_component){0};

    switch (row) {
    case 0:
        if (r->chassis && value < r->chassis_count)
            return (workshop_component){r->chassis[value].name, r->chassis[value].preq_idx};
        break;
    case 1:
        if (r->weapons && value < r->weapon_count)
            return (workshop_component){r->weapons[value].name, r->weapons[value].preq_idx};
        break;
    case 2:
        if (r->defenses && value < r->defense_count)
            return (workshop_component){r->defenses[value].name, r->defenses[value].preq_idx};
        break;
    case 3:
        if (r->reactors && value < r->reactor_count)
            return (workshop_component){r->reactors[value].name, r->reactors[value].preq_idx};
        break;
    case 4: case 5:
        if (r->abilities && value <= 32 && value <= r->ability_count)
            return (workshop_component){r->abilities[value - 1].name,
                                        r->abilities[value - 1].preq_idx};
        break;
    }
    return (workshop_component){0};
}

static void cycle_component(smac_ui_state *ui, const smac_world *w, uint8_t fac,
                             unsigned row, int dir)
{
    uint8_t *const slots[] = {&ui->ws_chassis, &ui->ws_weapon, &ui->ws_armor,
                              &ui->ws_reactor, &ui->ws_abil1, &ui->ws_abil2};
    const smac_rules *r = w->rules;
    if (!r || row >= SMAC_UI_WS_COMP_COUNT) return;
    size_t abilities = r->ability_count < 32 ? r->ability_count : 32;
    const size_t counts[] = {r->chassis_count, r->weapon_count, r->defense_count,
                             r->reactor_count, abilities + 1, abilities + 1};
    size_t count = counts[row];
    if (!count) return;
    size_t value = *slots[row];
    uint8_t other = row == 4 ? ui->ws_abil2 : ui->ws_abil1;
    for (size_t step = 0; step < count; ++step) {
        if (value >= count) value = dir < 0 ? count - 1 : 0;
        else value = (value + (dir < 0 ? count - 1 : 1)) % count;
        if (row >= 4 && value && value == other) continue;
        workshop_component component = component_at(r, row, value);
        if (component.name && smac_world_faction_has_tech(w, fac, component.preq)) {
            *slots[row] = (uint8_t)value;
            return;
        }
    }
}

static void clamp_proto_list(smac_ui_state *ui, uint16_t count)
{
    uint16_t max_scroll = count > SMAC_UI_WS_VISIBLE_ROWS ? count - SMAC_UI_WS_VISIBLE_ROWS : 0;
    if (ui->ws_proto_cursor >= count) ui->ws_proto_cursor = count ? count - 1 : 0;
    if (ui->ws_proto_scroll > max_scroll) ui->ws_proto_scroll = max_scroll;
    if (ui->ws_proto_cursor < ui->ws_proto_scroll)
        ui->ws_proto_scroll = ui->ws_proto_cursor;
    else if (ui->ws_proto_cursor >= ui->ws_proto_scroll + SMAC_UI_WS_VISIBLE_ROWS)
        ui->ws_proto_scroll = ui->ws_proto_cursor - SMAC_UI_WS_VISIBLE_ROWS + 1;
}

static void move_proto_cursor(smac_ui_state *ui, uint16_t count, int dir)
{
    int cursor = ui->ws_proto_cursor + dir;
    ui->ws_proto_cursor = cursor < 0 ? 0 : (uint16_t)cursor;
    clamp_proto_list(ui, count);
}

static void scroll_proto_list(smac_ui_state *ui, uint16_t count, int dir)
{
    int scroll = ui->ws_proto_scroll + dir;
    if (scroll < 0 || scroll + SMAC_UI_WS_VISIBLE_ROWS > count) return;
    ui->ws_proto_scroll = (uint16_t)scroll;
    if (ui->ws_proto_cursor < scroll)
        ui->ws_proto_cursor = (uint16_t)scroll;
    else if (ui->ws_proto_cursor >= scroll + SMAC_UI_WS_VISIBLE_ROWS)
        ui->ws_proto_cursor = (uint16_t)(scroll + SMAC_UI_WS_VISIBLE_ROWS - 1);
}

static int workshop_status(smac_ui_state *ui, const char *message)
{
    snprintf(ui->status_msg, sizeof ui->status_msg, "%s", message);
    return 1;
}

static int close_workshop(smac_ui_state *ui)
{
    ui->screen = SMAC_UI_SCREEN_MAP;
    return 1;
}

static int proto_matches_spec(const smac_sim_proto *p, const smac_proto_spec *spec)
{
    return p->chassis_id == spec->chassis_id && p->weapon_id == spec->weapon_id &&
           p->armor_id == spec->armor_id && p->reactor_id == spec->reactor_id &&
           p->ability_flags == spec->ability_flags;
}

static uint16_t find_matching_proto(const smac_world *w, const uint16_t *ids, uint16_t count,
                                    const smac_proto_spec *spec, uint16_t skip)
{
    for (uint16_t i = 0; i < count; ++i) {
        if (ids[i] != skip && proto_matches_spec(&w->protos[ids[i]], spec)) return ids[i];
    }
    return UINT16_MAX;
}

static int upgrade_protos(smac_ui_state *ui, smac_world *w, uint8_t fac, uint16_t pid,
                          const uint16_t *ids, uint16_t count, const smac_proto_spec *spec)
{
    if (pid == UINT16_MAX || !smac_world_proto_legal(w, fac, spec))
        return workshop_status(ui, "Cannot upgrade units");

    uint16_t target = find_matching_proto(w, ids, count, spec, pid);
    smac_sim_proto prev[64];
    int created = 0;
    size_t first = (size_t)fac * 64;
    if (target == UINT16_MAX) {
        if (!w->protos || proto_matches_spec(&w->protos[pid], spec) ||
            first + 64 > w->proto_count)
            return workshop_status(ui, "Cannot upgrade units");
        memcpy(prev, &w->protos[first], sizeof prev);
        if (smac_world_design_proto(w, fac, spec, &target) != 0)
            return workshop_status(ui, "Cannot upgrade units");
        created = 1;
    }

    uint32_t elig;
    int32_t total_cost;
    if (smac_world_upgrade_proto_preview(w, fac, pid, target, &elig, &total_cost) != 0) {
        workshop_status(ui, "Cannot upgrade units");
        goto fail;
    }
    if (!elig) {
        uint32_t queues = 0;
        for (size_t i = 0; i < w->base_count; ++i) {
            const smac_sim_base *b = &w->bases[i];
            if (b->alive && b->faction_id == fac && !b->prod_is_facility &&
                b->prod_id == pid && smac_sim_base_can_build(w, b, 0, target)) ++queues;
        }
        if (!queues) {
            workshop_status(ui, "No units at base/Nano Factory");
            goto fail;
        }
        if (smac_world_upgrade_proto(w, fac, pid, target) != 0) {
            workshop_status(ui, "Cannot upgrade units");
            goto fail;
        }
        snprintf(ui->status_msg, sizeof ui->status_msg, "Switched %" PRIu32 " base queue(s)", queues);
        return 1;
    }
    if (w->factions[fac].energy_credits < total_cost) {
        snprintf(ui->status_msg, sizeof ui->status_msg, "Need %" PRId32 " EC", total_cost);
        goto fail;
    }
    if (smac_world_upgrade_proto(w, fac, pid, target) != 0) {
        workshop_status(ui, "Cannot upgrade units");
        goto fail;
    }
    snprintf(ui->status_msg, sizeof ui->status_msg,
             "Upgraded %" PRIu32 " unit(s) (-%" PRId32 " EC)", elig, total_cost);
    return 1;
fail:
    if (created && target >= first && target < first + 64)
        w->protos[target] = prev[target - first];
    return 1;
}

static int workshop_action(smac_ui_state *ui, smac_world *w, uint8_t fac,
                            uint16_t ids[128], uint16_t count)
{
    uint16_t pid = ui->ws_proto_cursor < count ? ids[ui->ws_proto_cursor] : UINT16_MAX;
    smac_proto_spec spec;
    switch (ui->ws_btn_idx) {
    case 0: {
        uint16_t new_id;
        build_spec(ui, &spec);
        if (smac_world_design_proto(w, fac, &spec, &new_id) != 0)
            return workshop_status(ui, "Illegal design");
        count = collect_protos(w, fac, ids);
        for (uint16_t i = 0; i < count; ++i) {
            if (ids[i] == new_id) {
                ui->ws_proto_cursor = i;
                break;
            }
        }
        clamp_proto_list(ui, count);
        return workshop_status(ui, "Design created");
    }
    case 1: {
        if (pid == UINT16_MAX) return workshop_status(ui, "Cannot toggle obsolete");
        int obsolete = !(w->protos[pid].obsolete_mask & (1u << fac));
        if (smac_world_set_proto_obsolete(w, fac, pid, obsolete) != 0)
            return workshop_status(ui, "Cannot toggle obsolete");
        return workshop_status(ui, obsolete ? "Prototype obsolete" : "Prototype active");
    }
    case 2:
        if (pid == UINT16_MAX || smac_world_retire_proto(w, fac, pid) != 0)
            return workshop_status(ui, "Cannot retire prototype");
        clamp_proto_list(ui, collect_protos(w, fac, ids));
        return workshop_status(ui, "Prototype retired");
    case 3:
        build_spec(ui, &spec);
        return upgrade_protos(ui, w, fac, pid, ids, count, &spec);
    case 4:
        if (pid == UINT16_MAX || pid < 64 || pid / 64 != fac)
            return workshop_status(ui, "Cannot rename prototype");
        ui->ws_rename_proto_id = pid;
        smac_ui_open_text_entry(ui, SMAC_UI_TEXT_RENAME_PROTO, SMAC_UI_SCREEN_WORKSHOP,
                                pid, w->protos[pid].name);
        return 1;
    case 5:
        return close_workshop(ui);
    default:
        return 0;
    }
}

static smac_ui_rect workshop_button_rect(const smac_ui_layout *lay, unsigned btn)
{
    return lay->ws_btns[btn];
}

static int select_pointer(smac_ui_state *ui, smac_world *w, uint8_t fac,
                          const smac_ui_layout *lay, uint16_t ids[128], uint16_t count,
                          int32_t x, int32_t y)
{
    for (uint16_t row = 0; row < SMAC_UI_WS_VISIBLE_ROWS; ++row) {
        uint16_t index = ui->ws_proto_scroll + row;
        if (index >= count) break;
        if (!smac_ui_rect_contains(&lay->ws_proto_rows[row], x, y)) continue;
        ui->ws_focus_zone = 0;
        ui->ws_proto_cursor = index;
        load_proto_draft(ui, w, ids[index]);
        return 1;
    }
    for (uint8_t row = 0; row < SMAC_UI_WS_COMP_COUNT; ++row) {
        int prev = smac_ui_rect_contains(&lay->ws_comp_prev[row], x, y);
        if (!prev && !smac_ui_rect_contains(&lay->ws_comp_next[row], x, y)) continue;
        ui->ws_focus_zone = 1;
        ui->ws_comp_row = row;
        cycle_component(ui, w, fac, row, prev ? -1 : 1);
        return 1;
    }
    for (uint8_t btn = 0; btn < SMAC_UI_WORKSHOP_BTN_COUNT; ++btn) {
        smac_ui_rect rect = workshop_button_rect(lay, btn);
        if (!smac_ui_rect_contains(&rect, x, y)) continue;
        ui->ws_focus_zone = 2;
        ui->ws_btn_idx = btn;
        return workshop_action(ui, w, fac, ids, count);
    }
    return 0;
}

static int handle_workshop_event(smac_ui_state *ui, smac_world *w,
                                  const smac_ui_layout *lay, const smac_input_event *ev)
{
    if (!ui || !w || !lay || !ev) return 0;
    uint8_t fac = w->active_faction;
    if (!workshop_faction_valid(fac)) return close_workshop(ui);
    uint16_t ids[128];
    uint16_t count = collect_protos(w, fac, ids);
    clamp_proto_list(ui, count);

    switch (ev->cmd) {
    case SMAC_CMD_CANCEL: case SMAC_CMD_NAV_BACK: case SMAC_CMD_MENU:
        return close_workshop(ui);
    case SMAC_CMD_CONTEXT:
        ui->ws_focus_zone = (ui->ws_focus_zone + 1) % 3;
        return 1;
    case SMAC_CMD_ZOOM_IN: case SMAC_CMD_ZOOM_OUT:
        scroll_proto_list(ui, count, ev->cmd == SMAC_CMD_ZOOM_IN ? -1 : 1);
        return 1;
    case SMAC_CMD_PAN:
        if (ev->dy != 0.0f) scroll_proto_list(ui, count, ev->dy > 0.0f ? -1 : 1);
        return 1;
    case SMAC_CMD_CURSOR_UP: case SMAC_CMD_CURSOR_DOWN:
    case SMAC_CMD_CURSOR_LEFT: case SMAC_CMD_CURSOR_RIGHT: {
        int vertical = ev->cmd == SMAC_CMD_CURSOR_UP || ev->cmd == SMAC_CMD_CURSOR_DOWN;
        int dir = ev->cmd == SMAC_CMD_CURSOR_UP || ev->cmd == SMAC_CMD_CURSOR_LEFT ? -1 : 1;
        ui->cursor_from_pointer = 0;
        if (ui->ws_focus_zone == 0) {
            if (vertical) move_proto_cursor(ui, count, dir);
        } else if (ui->ws_focus_zone == 1) {
            if (vertical)
                ui->ws_comp_row = (ui->ws_comp_row + SMAC_UI_WS_COMP_COUNT + dir)
                                  % SMAC_UI_WS_COMP_COUNT;
            else
                cycle_component(ui, w, fac, ui->ws_comp_row, dir);
        } else if (!vertical) {
            ui->ws_btn_idx = (ui->ws_btn_idx + SMAC_UI_WORKSHOP_BTN_COUNT + dir)
                             % SMAC_UI_WORKSHOP_BTN_COUNT;
        }
        return 1;
    }
    case SMAC_CMD_SELECT:
        if (ui->cursor_from_pointer)
            return select_pointer(ui, w, fac, lay, ids, count, (int32_t)ev->x, (int32_t)ev->y);
        if (ui->ws_focus_zone == 0) {
            if (count) load_proto_draft(ui, w, ids[ui->ws_proto_cursor]);
        } else if (ui->ws_focus_zone == 1) {
            cycle_component(ui, w, fac, ui->ws_comp_row, 1);
        } else {
            return workshop_action(ui, w, fac, ids, count);
        }
        return 1;
    default:
        return 0;
    }
}

static int draft_needs_prototyping(const smac_world *w, uint8_t fac, const smac_proto_spec *spec)
{
    const smac_sim_faction *f = &w->factions[fac];
    return !smac_sim_faction_has_freeproto(w, fac) &&
           !(spec->chassis_id < 32 && spec->weapon_id < 64 && spec->armor_id < 32 &&
             (f->tried_chassis_mask & (UINT32_C(1) << spec->chassis_id)) &&
             (f->tried_weapon_mask & (UINT64_C(1) << spec->weapon_id)) &&
             (f->tried_armor_mask & (UINT32_C(1) << spec->armor_id)));
}

static void draw_workshop_radar(const smac_ui_state *ui, const smac_world *w,
                                const smac_ui_layout *lay, smac_iso_assets *assets,
                                uint32_t *fb, unsigned vw, unsigned vh, const char *name,
                                uint16_t draft_id, const smac_proto_spec *spec)
{
    smac_ui_rect left = lay->ws_comp_next[0], right = lay->ws_comp_prev[3];
    int32_t pad = smac_ui_scale_px(12, vw, vh);
    int32_t line_h = smac_ui_text_height(assets, SMAC_ISO_FONT_UI, vw, vh, 18);
    int32_t cost_h = smac_ui_text_height(assets, SMAC_ISO_FONT_UI, vw, vh, 16);
    int32_t cost_y = line_h + 5, data_y = cost_y + cost_h + 4;
    smac_ui_rect radar = {left.x + left.w + pad,
                         lay->ws_panel.y + smac_ui_scale_px(34, vw, vh),
                         right.x - left.x - left.w - 2 * pad,
                         lay->ws_proto_rows[0].y - lay->ws_panel.y - smac_ui_scale_px(42, vw, vh)};
    if (radar.w <= 0 || radar.h <= 0) return;
    smac_ui_draw_panel(fb, vw, vh, radar, 0x061014FFu, 0x314E2CFFu);
    if (assets && assets->workshop_bg.rgba)
        smac_iso_blit_sprite(fb, vw, vh, &assets->workshop_bg,
                             radar.x + 3, radar.y + 3,
                             (uint32_t)(radar.w - 6), (uint32_t)(radar.h - 6));
    smac_ui_draw_label_color(assets, fb, vw, vh,
        (smac_ui_rect){radar.x + 6, radar.y + 4, radar.w - 12, line_h}, name, 1, 0xEACB78FFu);
    char text[96];
    uint8_t fac = w->active_faction;
    int needs_proto = draft_id == UINT16_MAX ? draft_needs_prototyping(w, fac, spec)
                                            : smac_sim_proto_needs_prototyping(w, fac, draft_id);
    const char *prototype_status = needs_proto ? "NEEDS PROTOTYPE (+50%)" : "PROTOTYPE COMPLETE";
    if (!smac_world_proto_legal(w, fac, spec)) prototype_status = "ILLEGAL DESIGN";
    snprintf(text, sizeof text, "COST: %" PRId32 "   %s",
             smac_world_proto_cost(w, spec), prototype_status);
    smac_ui_draw_label_color(assets, fb, vw, vh,
        (smac_ui_rect){radar.x + 6, radar.y + cost_y, radar.w - 12, cost_h}, text, 1, 0x94DCC2FFu);

    const smac_rules *r = w->rules;
    const smac_chassis *ch = r && r->chassis && ui->ws_chassis < r->chassis_count
        ? &r->chassis[ui->ws_chassis] : NULL;
    const smac_weapon *wp = r && r->weapons && ui->ws_weapon < r->weapon_count
        ? &r->weapons[ui->ws_weapon] : NULL;
    const smac_defense *ar = r && r->defenses && ui->ws_armor < r->defense_count
        ? &r->defenses[ui->ws_armor] : NULL;
    const uint8_t abilities[] = {ui->ws_abil1, ui->ws_abil2};
    int32_t reactor_power = r && r->reactors && ui->ws_reactor < r->reactor_count
        ? r->reactors[ui->ws_reactor].power : (int)ui->ws_reactor + 1;
    const int32_t stats[] = {wp ? wp->offense : 0, ar ? ar->defense : 0,
                             ch ? ch->speed : 0, reactor_power};
    const char *const stat_labels[] = {!wp ? "-" : wp->offense < 0 ? "Psi" : NULL,
                                      !ar ? "-" : ar->defense < 0 ? "Psi" : NULL,
                                      NULL, NULL};
    static const char *const keys[] = {"W", "A", "C", "R", "SP1", "SP2"};
    int32_t pitch = (radar.h - data_y - line_h - 1) / 7;
    if (pitch > cost_h) pitch = cost_h;
    int32_t data_w = radar.w - 16;
    if (pitch > 0) {
        smac_ui_draw_label_color(assets, fb, vw, vh,
            (smac_ui_rect){radar.x + 8, radar.y + data_y, data_w, pitch}, "DATA", 0, 0x9ABFD6FFu);
        for (unsigned i = 0; i < 6; ++i) {
            if (i < 4) {
                if (stat_labels[i])
                    snprintf(text, sizeof text, "%s: %s", keys[i], stat_labels[i]);
                else
                    snprintf(text, sizeof text, "%s: %" PRId32, keys[i], stats[i]);
            } else {
                unsigned value = abilities[i - 4];
                const char *label = "-";
                if (value && r && r->abilities && value <= r->ability_count) {
                    const smac_ability *ability = &r->abilities[value - 1];
                    label = ability->abbrev[0] ? ability->abbrev : ability->name;
                }
                snprintf(text, sizeof text, "%s: %.5s", keys[i], label);
            }
            smac_ui_draw_label_color(assets, fb, vw, vh,
                (smac_ui_rect){radar.x + 8, radar.y + data_y + (int32_t)(i + 1) * pitch, data_w, pitch},
                text, 0, 0x9ABFD6FFu);
        }
    }
    if (assets && radar.h >= 80) {
        smac_sim_proto draft = {0};
        draft.chassis_id = ui->ws_chassis;
        draft.weapon_id = ui->ws_weapon;
        draft.armor_id = ui->ws_armor;
        draft.reactor_id = ui->ws_reactor;
        if (ch) {
            draft.triad = (uint8_t)ch->triad;
            draft.speed = (uint8_t)(ch->speed < 0 ? 0 : ch->speed > UINT8_MAX ? UINT8_MAX : ch->speed);
        }
        if (wp) {
            draft.is_psi_weapon = wp->offense < 0;
            draft.offense = (int16_t)(wp->offense < 0 ? 0 : wp->offense > INT16_MAX ? INT16_MAX : wp->offense);
            if (wp->offense == 0 &&
                (wp->mode == 8 || wp->mode == 9 || wp->mode == 11))
                draft.plan = (uint8_t)wp->mode;
            else if (ch && ch->missile) {
                if (wp->offense == 99)
                    draft.plan = 5;
                else if (wp->offense == 0 && (wp->mode == 13 || wp->mode == 14))
                    draft.plan = (uint8_t)wp->mode;
            }
        }
        if (r && r->abilities) {
            for (size_t i = 0; i < sizeof abilities / sizeof abilities[0]; ++i) {
                uint8_t ability = abilities[i];
                if (ability && ability <= 32 && ability <= r->ability_count)
                    draft.ability_flags |= UINT32_C(1) << (ability - 1);
            }
        }

        int32_t max_w = smac_ui_scale_px(128, vw, vh);
        int32_t max_h = smac_ui_scale_px(104, vw, vh);
        int32_t model_h = radar.h - data_y - line_h - 5;
        int32_t disp_w = radar.w > max_w ? max_w : radar.w - 8;
        int32_t disp_h = model_h > max_h ? max_h : model_h;
        int32_t req_w = disp_w, req_h = disp_h;
        if (vw > 1024 || vh > 768) {
            max_h = smac_ui_scale_px(96, vw, vh);
            if (max_w > radar.w - 8) max_w = radar.w - 8;
            if (max_h > model_h) max_h = model_h;
            if (max_w <= 0 || max_h <= 0) return;
            disp_w = max_w;
            disp_h = max_h;
            req_w = max_w < 128 ? max_w : 128;
            req_h = max_h < 96 ? max_h : 96;
            /* Fit the cache request with the display box's aspect ratio. */
            if (req_w * max_h > req_h * max_w)
                req_w = req_h * max_w / max_h;
            else
                req_h = req_w * max_h / max_w;
        }
        uint8_t facing = (uint8_t)((ui->anim_tick / 8u) & 7u);
        uint32_t rgb = smac_iso_faction_color_ex(assets, w->active_faction, SMAC_ISO_COLOR_VEHICLE);
        const smac_voxel_sprite *voxel = NULL;
        if (req_w > 0 && req_h > 0) {
            uint8_t bake_budget = assets->voxel_bake_budget;
            assets->voxel_bake_budget = 0;
            voxel = smac_iso_resolve_proto_voxel(
                w, assets, &assets->ui_voxel_cache, &draft, w->active_faction, 0u,
                facing, rgb, (uint16_t)req_w, (uint16_t)req_h, 1);
            assets->voxel_bake_budget = bake_budget;
        }
        if (voxel) {
            smac_iso_sprite sprite = {.rgba = voxel->rgba, .w = voxel->width, .h = voxel->height};
            smac_iso_blit_sprite(fb, vw, vh, &sprite, radar.x + (radar.w - disp_w) / 2,
                                 radar.y + data_y + (model_h - disp_h) / 2, disp_w, disp_h);
        }
    }
    snprintf(text, sizeof text, "%" PRId32 "-%" PRId32 "-%" PRId32,
             wp ? wp->offense : 0, ar ? ar->defense : 0, ch ? ch->speed : 0);
    smac_ui_draw_label_color(assets, fb, vw, vh,
        (smac_ui_rect){radar.x + 6, radar.y + radar.h - line_h - 4, radar.w - 12, line_h},
        text, 1, 0xAECFDEFFu);
}

void smac_ui_render_workshop(const smac_ui_state *ui, const smac_world *w,
                             const smac_ui_layout *lay, smac_iso_assets *assets,
                             uint32_t *fb, unsigned vw, unsigned vh)
{
    static const char *const buttons[SMAC_UI_WORKSHOP_BTN_COUNT] = {
        "Create", "Obsolete", "Retire", "Upgrade", "Rename", "Close"
    };
    static const char *const components[] = {"Chassis", "Weapon", "Shielding", "Reactor",
                                             "Special Ability 1", "Special Ability 2"};
    const uint8_t values[] = {ui->ws_chassis, ui->ws_weapon, ui->ws_armor, ui->ws_reactor,
                              ui->ws_abil1, ui->ws_abil2};
    uint8_t fac = w->active_faction;
    smac_ui_rect panel = lay->ws_panel;
    if (!workshop_faction_valid(fac) || panel.w <= 0 || panel.h <= 0) return;

    int wide = vw >= 760 && vh >= 520;
    smac_ui_draw_tower_chrome(assets, fb, vw, vh, panel);
    char label[128];
    smac_proto_spec spec;
    build_spec(ui, &spec);
    snprintf(label, sizeof label, "DESIGN WORKSHOP   Credits %" PRId32 "   %s   COST: %" PRId32,
             w->factions[fac].energy_credits,
             smac_world_proto_legal(w, fac, &spec) ? "Legal" : "Illegal",
             smac_world_proto_cost(w, &spec));
    smac_ui_draw_label_color(assets, fb, vw, vh,
        (smac_ui_rect){panel.x + 20, panel.y + 5, panel.w - 40,
            smac_ui_text_height(assets, SMAC_ISO_FONT_UI, vw, vh, 28)}, label, 1, 0x8EAAD8FFu);

    uint16_t ids[128];
    uint16_t count = collect_protos(w, fac, ids);
    if (wide) {
        uint16_t draft_id = ui->ws_proto_cursor < count ? ids[ui->ws_proto_cursor] : UINT16_MAX;
        if (draft_id == UINT16_MAX || !proto_matches_spec(&w->protos[draft_id], &spec))
            draft_id = find_matching_proto(w, ids, count, &spec, UINT16_MAX);
        const char *name = draft_id != UINT16_MAX ? w->protos[draft_id].name : label;
        if (draft_id == UINT16_MAX) {
            workshop_component ch = component_at(w->rules, 0, ui->ws_chassis);
            workshop_component wp = component_at(w->rules, 1, ui->ws_weapon);
            snprintf(label, sizeof label, "%s %s", wp.name ? wp.name : "--", ch.name ? ch.name : "--");
        }
        draw_workshop_radar(ui, w, lay, assets, fb, vw, vh, name, draft_id, &spec);
    }
    for (unsigned row = 0; row < SMAC_UI_WS_VISIBLE_ROWS; ++row) {
        unsigned index = ui->ws_proto_scroll + row;
        if (index >= count) break;
        const smac_sim_proto *p = &w->protos[ids[index]];
        snprintf(label, sizeof label, "%.32s %d-%d-%u %u%s", p->name,
                 (int)p->offense, (int)p->defense, (unsigned)p->speed, (unsigned)p->cost,
                 p->obsolete_mask & (1u << fac) ? " [OBS]" : "");
        smac_ui_rect rect = lay->ws_proto_rows[row];
        int selected = index == ui->ws_proto_cursor;
        smac_ui_draw_panel(fb, vw, vh, rect, selected ? 0x7694CEFFu : 0x09131EFFu,
                           selected ? (ui->ws_focus_zone == 0 ? 0xC6DCFCFFu : 0x344272FFu) : 0x314E2CFFu);
        rect.x += 5; rect.w -= 10;
        smac_ui_draw_label_color(assets, fb, vw, vh, rect, label, 0,
                                 selected ? 0x050910FFu : 0xA4CEECFFu);
    }

    for (unsigned row = 0; row < SMAC_UI_WS_COMP_COUNT; ++row) {
        smac_ui_rect prev = lay->ws_comp_prev[row], next = lay->ws_comp_next[row];
        smac_ui_rect value = {prev.x + prev.w, prev.y, next.x - prev.x - prev.w, prev.h};
        int focused = ui->ws_focus_zone == 1 && row == ui->ws_comp_row;
        workshop_component component = component_at(w->rules, row, values[row]);
        int32_t title_h = smac_ui_scale_px(18, vw, vh);
        smac_ui_rect card = {prev.x - 4, prev.y - (wide ? title_h : 0),
                            next.x + next.w - prev.x + 8, prev.h + (wide ? title_h + 4 : 0)};
        smac_ui_draw_panel(fb, vw, vh, card, 0x09131EFFu, focused ? 0x48D0F0FFu : 0x314E2CFFu);
        if (wide) {
            smac_ui_draw_label_color(assets, fb, vw, vh,
                (smac_ui_rect){card.x + 4, card.y + 2, card.w - 8,
                    smac_ui_text_height(assets, SMAC_ISO_FONT_UI, vw, vh, 16)}, components[row], 1, 0x8EAAD8FFu);
            snprintf(label, sizeof label, "%s", component.name ? component.name : "--");
        } else snprintf(label, sizeof label, "%s: %s", components[row], component.name ? component.name : "--");
        smac_ui_draw_button(assets, fb, vw, vh, prev, "<", focused);
        value.x += 3; value.w -= 6;
        smac_ui_draw_label_color(assets, fb, vw, vh, value, label, 1, 0xA2C8D8FFu);
        smac_ui_draw_button(assets, fb, vw, vh, next, ">", focused);
    }
    for (unsigned btn = 0; btn < SMAC_UI_WORKSHOP_BTN_COUNT; ++btn)
        smac_ui_draw_button(assets, fb, vw, vh, workshop_button_rect(lay, btn), buttons[btn],
                            ui->ws_focus_zone == 2 && btn == ui->ws_btn_idx);
}

int smac_ui_handle_workshop_event(smac_ui_state *ui, smac_world *w,
    const smac_ui_layout *lay, const smac_input_event *ev)
{
    if (!ui) return 0;
    const unsigned old[] = {ui->ws_focus_zone, ui->ws_proto_cursor, ui->ws_comp_row, ui->ws_btn_idx};
    int result = handle_workshop_event(ui, w, lay, ev);
    if (old[0] != ui->ws_focus_zone || old[1] != ui->ws_proto_cursor || old[2] != ui->ws_comp_row || old[3] != ui->ws_btn_idx)
        smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_BUTTON_CHANGE);
    return result;
}
