/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/internal.h"

#include <inttypes.h>
#include <stdio.h>

static const char *const mission_labels[SMAC_PROBE_MISSION_COUNT] = {
    "Infiltrate Datalinks", "Steal Technology", "Sabotage Facility",
    "Drain Energy", "Incite Drone Riots", "Assassinate Research",
    "Mind Control Base", "Genetic Plague", "Subvert Unit", "Free Captured Leader"
};

static int probe_faction_valid(const smac_world *w, uint8_t fac)
{
    return fac > 0 && fac < SMAC_SIM_MAX_FACTIONS && w->factions[fac].active;
}

static uint8_t collect_missions(const smac_world *w, uint32_t uid, int32_t tx, int32_t ty,
                                uint8_t out[SMAC_UI_PROBE_VISIBLE_MISSIONS])
{
    uint8_t count = 0;
    for (uint8_t m = 0; m < SMAC_PROBE_MISSION_COUNT && count < SMAC_UI_PROBE_VISIBLE_MISSIONS; ++m) {
        smac_probe_order ord = {
            .mission = m, .target_x = tx, .target_y = ty,
            .target_tech = -1, .target_facility = -1
        };
        if (smac_world_probe_cost(w, uid, &ord) >= 0) out[count++] = m;
    }
    return count;
}

static uint8_t find_target_faction(const smac_world *w, uint8_t fac, int32_t tx, int32_t ty)
{
    uint32_t id;
    if (smac_world_find_base_at(w, tx, ty, &id) == 0) {
        const smac_sim_base *b = smac_ui_find_base(w, id);
        return b && b->faction_id != fac && probe_faction_valid(w, b->faction_id) &&
               !(smac_world_diplo_flags(w, fac, b->faction_id) & SMAC_DIPLO_PACT)
               ? b->faction_id : 0;
    }
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && !u->transport_id && u->x == tx && u->y == ty &&
            u->faction_id != fac && probe_faction_valid(w, u->faction_id) &&
            !(smac_world_diplo_flags(w, fac, u->faction_id) & SMAC_DIPLO_PACT))
            return u->faction_id;
    }
    return 0;
}

static int frame_valid(const smac_world *w, uint8_t fac, uint8_t def, uint8_t frame)
{
    return frame != fac && frame != def && probe_faction_valid(w, frame) &&
           (smac_world_diplo_flags(w, fac, frame) & SMAC_DIPLO_COMMLINK);
}

static int supports_high_security(uint8_t mission)
{
    return mission == SMAC_PROBE_MIND_CONTROL || mission == SMAC_PROBE_SUBVERT_UNIT;
}

static smac_probe_order build_probe_order(const smac_ui_state *ui, const smac_world *w,
                                          const smac_sim_unit *u, uint8_t mission)
{
    smac_probe_order ord = {
        .mission = mission, .target_x = ui->probe_target_x, .target_y = ui->probe_target_y,
        .target_tech = mission == SMAC_PROBE_STEAL_TECH ? ui->probe_target_tech : -1,
        .target_facility = mission == SMAC_PROBE_SABOTAGE ? ui->probe_target_facility : -1,
        .target_faction = mission == SMAC_PROBE_FREE_LEADER ? ui->probe_target_faction : 0,
        .high_security = supports_high_security(mission) ? ui->probe_high_security : 0
    };
    if (u->morale >= 2 && ui->probe_frame_faction) {
        uint8_t def = find_target_faction(w, u->faction_id, ord.target_x, ord.target_y);
        if (frame_valid(w, u->faction_id, def, ui->probe_frame_faction))
            ord.frame_faction = ui->probe_frame_faction;
    }
    return ord;
}

static void reset_probe_opts(smac_ui_state *ui)
{
    ui->probe_target_tech = ui->probe_target_facility = -1;
    ui->probe_frame_faction = ui->probe_high_security = 0;
    ui->probe_target_faction = 0;
}

int smac_ui_open_probe(smac_ui_state *ui, const smac_world *w, uint32_t unit_id,
                       int32_t tx, int32_t ty)
{
    if (!ui || !w || !probe_faction_valid(w, w->active_faction)) return 0;
    const smac_sim_unit *u = smac_ui_find_unit(w, unit_id);
    if (!u || u->faction_id != w->active_faction) return 0;

    uint8_t missions[SMAC_UI_PROBE_VISIBLE_MISSIONS];
    tx = smac_world_wrap_x(w, tx);
    if (!collect_missions(w, unit_id, tx, ty, missions)) return 0;

    ui->probe_unit_id = unit_id;
    ui->probe_target_x = tx;
    ui->probe_target_y = ty;
    ui->screen = SMAC_UI_SCREEN_PROBE;
    ui->probe_focus_zone = ui->probe_mission_cursor = ui->probe_opt_row = ui->probe_btn_idx = 0;
    reset_probe_opts(ui);
    return 1;
}

static void cycle_opt(smac_ui_state *ui, const smac_world *w, const smac_sim_unit *u,
                       uint8_t mission, uint8_t row, int dir)
{
    if (row == 0) {
        if (mission == SMAC_PROBE_FREE_LEADER) {
            uint8_t val = ui->probe_target_faction;
            smac_probe_order check = build_probe_order(ui, w, u, mission);
            for (unsigned step = 0; step < SMAC_SIM_MAX_FACTIONS; ++step) {
                val = (uint8_t)((val + SMAC_SIM_MAX_FACTIONS + dir) % SMAC_SIM_MAX_FACTIONS);
                check.target_faction = val;
                if (val == 0 || smac_world_probe_cost(w, u->id, &check) >= 0) {
                    ui->probe_target_faction = val;
                    return;
                }
            }
            return;
        }
        int steal = mission == SMAC_PROBE_STEAL_TECH;
        if ((!steal && mission != SMAC_PROBE_SABOTAGE) || !w->rules) return;

        size_t count = steal ? w->rules->tech_count : w->rules->facility_count;
        int limit = count < 128 ? (int)count : 128;
        int16_t *slot = steal ? &ui->probe_target_tech : &ui->probe_target_facility;
        int value = *slot;
        smac_probe_order check = build_probe_order(ui, w, u, mission);
        for (;;) {
            value += dir;
            if (value < -1) value = limit - 1;
            if (value >= limit) value = -1;
            if (steal) check.target_tech = (int16_t)value;
            else check.target_facility = (int16_t)value;
            if (value == -1 || smac_world_probe_cost(w, u->id, &check) >= 0) {
                *slot = (int16_t)value;
                return;
            }
        }
    }
    if (row == 1) {
        if (u->morale < 2) {
            ui->probe_frame_faction = 0;
            return;
        }
        uint8_t fac = u->faction_id;
        uint8_t def = find_target_faction(w, fac, ui->probe_target_x, ui->probe_target_y);
        uint8_t f = ui->probe_frame_faction;
        do {
            f = (uint8_t)((f + SMAC_SIM_MAX_FACTIONS + dir) % SMAC_SIM_MAX_FACTIONS);
        } while (f && !frame_valid(w, fac, def, f));
        ui->probe_frame_faction = f;
    } else if (row == 2) {
        if (supports_high_security(mission)) ui->probe_high_security ^= 1;
        else ui->probe_high_security = 0;
    }
}

static void select_mission(smac_ui_state *ui, uint8_t cursor)
{
    if (ui->probe_mission_cursor != cursor) {
        ui->probe_mission_cursor = cursor;
        reset_probe_opts(ui);
    }
}

static int close_probe(smac_ui_state *ui)
{
    ui->screen = SMAC_UI_SCREEN_MAP;
    return 1;
}

static int probe_status(smac_ui_state *ui, const char *message)
{
    snprintf(ui->status_msg, sizeof ui->status_msg, "%s", message);
    return 1;
}

static int press_probe_button(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                               const smac_sim_unit *u, const uint8_t *missions, uint8_t count)
{
    if (ui->probe_btn_idx == 1) return close_probe(ui);
    if (ui->probe_mission_cursor >= count) {
        smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_INVALID_CMD);
        return probe_status(ui, "Cannot execute probe");
    }

    smac_probe_order ord = build_probe_order(ui, w, u, missions[ui->probe_mission_cursor]);
    smac_probe_result res;
    if (!smac_world_can_probe(w, u->id, &ord) ||
        smac_world_probe_action(w, u->id, &ord, &res) != 0) {
        smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_INVALID_CMD);
        return probe_status(ui, "Cannot execute probe");
    }

    smac_ui_emit_audio_cue(ui, res.succeeded ? SMAC_UI_CUE_MISSION_OK : SMAC_UI_CUE_MISSION_ABORT);
    if (!res.probe_survived && ui->selected_unit_id == ui->probe_unit_id)
        ui->selected_unit_id = 0;
    if (w->victory_type && !w->game_continued) {
        smac_ui_enter_ending(ui, w, seats_opt);
        return 1;
    }

    close_probe(ui);
    return probe_status(ui, res.succeeded ? "Probe mission succeeded" :
                        (res.intercepted ? "Probe intercepted" : "Probe mission failed"));
}

static int select_probe_pointer(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                                 const smac_ui_layout *lay, const smac_sim_unit *u,
                                 const uint8_t *missions, uint8_t count, int32_t x, int32_t y)
{
    for (uint8_t i = 0; i < count; ++i) {
        if (smac_ui_rect_contains(&lay->probe_mission_rows[i], x, y)) {
            ui->probe_focus_zone = 0;
            select_mission(ui, i);
            return 1;
        }
    }
    for (uint8_t i = 0; i < SMAC_UI_PROBE_OPT_COUNT; ++i) {
        int prev = smac_ui_rect_contains(&lay->probe_opt_prev[i], x, y);
        if (prev || smac_ui_rect_contains(&lay->probe_opt_next[i], x, y)) {
            ui->probe_focus_zone = 1;
            ui->probe_opt_row = i;
            if (ui->probe_mission_cursor < count)
                cycle_opt(ui, w, u, missions[ui->probe_mission_cursor], i, prev ? -1 : 1);
            return 1;
        }
    }
    for (uint8_t i = 0; i < SMAC_UI_PROBE_BTN_COUNT; ++i) {
        if (smac_ui_rect_contains(&lay->probe_btns[i], x, y)) {
            ui->probe_focus_zone = 2;
            ui->probe_btn_idx = i;
            return press_probe_button(ui, w, seats_opt, u, missions, count);
        }
    }
    return 0;
}

int smac_ui_handle_probe_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                               const smac_ui_layout *lay, const smac_input_event *ev)
{
    const smac_sim_unit *u = smac_ui_find_unit(w, ui->probe_unit_id);
    if (!u) {
        if (ev->cmd == SMAC_CMD_SELECT) smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_INVALID_CMD);
        return close_probe(ui);
    }
    uint8_t missions[SMAC_UI_PROBE_VISIBLE_MISSIONS];
    uint8_t count = collect_missions(w, u->id, ui->probe_target_x, ui->probe_target_y, missions);
    if (!count) {
        if (ev->cmd == SMAC_CMD_SELECT) smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_INVALID_CMD);
        return close_probe(ui);
    }

    switch (ev->cmd) {
    case SMAC_CMD_CANCEL: case SMAC_CMD_NAV_BACK: case SMAC_CMD_MENU:
        return close_probe(ui);
    case SMAC_CMD_CONTEXT:
        ui->cursor_from_pointer = 0;
        ui->pointer_device = -1;
        ui->probe_focus_zone = (uint8_t)((ui->probe_focus_zone + 1) % 3);
        return 1;
    case SMAC_CMD_CURSOR_UP: case SMAC_CMD_CURSOR_DOWN: {
        int dir = ev->cmd == SMAC_CMD_CURSOR_UP ? -1 : 1;
        ui->cursor_from_pointer = 0;
        ui->pointer_device = -1;
        if (ui->probe_focus_zone == 0) {
            int cursor = ui->probe_mission_cursor + dir;
            if (ui->probe_mission_cursor >= count) cursor = count - 1;
            if (cursor >= 0 && cursor < count) select_mission(ui, (uint8_t)cursor);
        } else if (ui->probe_focus_zone == 1) {
            ui->probe_opt_row = (uint8_t)((ui->probe_opt_row + SMAC_UI_PROBE_OPT_COUNT + dir)
                                         % SMAC_UI_PROBE_OPT_COUNT);
        }
        return 1;
    }
    case SMAC_CMD_CURSOR_LEFT: case SMAC_CMD_CURSOR_RIGHT: {
        int dir = ev->cmd == SMAC_CMD_CURSOR_LEFT ? -1 : 1;
        ui->cursor_from_pointer = 0;
        ui->pointer_device = -1;
        if (ui->probe_focus_zone == 1 && ui->probe_mission_cursor < count)
            cycle_opt(ui, w, u, missions[ui->probe_mission_cursor], ui->probe_opt_row, dir);
        else if (ui->probe_focus_zone == 2)
            ui->probe_btn_idx = (uint8_t)((ui->probe_btn_idx + SMAC_UI_PROBE_BTN_COUNT + dir)
                                         % SMAC_UI_PROBE_BTN_COUNT);
        return 1;
    }
    case SMAC_CMD_SELECT:
        if (ui->cursor_from_pointer)
            return select_probe_pointer(ui, w, seats_opt, lay, u, missions, count,
                                        (int32_t)ev->x, (int32_t)ev->y);
        if (ui->probe_focus_zone == 2)
            return press_probe_button(ui, w, seats_opt, u, missions, count);
        ++ui->probe_focus_zone;
        return 1;
    default:
        return 0;
    }
}

static const char *probe_target_label(const smac_world *w, const smac_probe_order *ord)
{
    if (ord->mission == SMAC_PROBE_FREE_LEADER && ord->target_faction > 0 &&
        ord->target_faction < SMAC_SIM_MAX_FACTIONS)
        return w->factions[ord->target_faction].leader_name[0]
               ? w->factions[ord->target_faction].leader_name : "Leader";
    const smac_rules *r = w ? w->rules : NULL;
    if (r && r->techs && ord->target_tech >= 0 && (size_t)ord->target_tech < r->tech_count)
        return r->techs[ord->target_tech].name;
    if (r && r->facilities && ord->target_facility >= 0 &&
        (size_t)ord->target_facility < r->facility_count)
        return r->facilities[ord->target_facility].name;
    return "Auto";
}

void smac_ui_render_probe(const smac_ui_state *ui, const smac_world *w,
                          const smac_ui_layout *lay, smac_iso_assets *assets,
                          uint32_t *fb, unsigned vw, unsigned vh)
{
    static const char *const opt_labels[] = {"Target", "Frame", "Security"};
    static const char *const btn_labels[] = {"Execute", "Close"};
    smac_ui_rect panel = lay->probe_panel;
    if (panel.w <= 0 || panel.h <= 0) return;

    uint8_t missions[SMAC_UI_PROBE_VISIBLE_MISSIONS];
    const smac_sim_unit *u = smac_ui_find_unit(w, ui->probe_unit_id);
    uint8_t count = u ? collect_missions(w, u->id, ui->probe_target_x,
                                         ui->probe_target_y, missions) : 0;
    smac_probe_order selected = {.target_tech = -1, .target_facility = -1};
    int32_t cost = -1;
    if (ui->probe_mission_cursor < count) {
        selected = build_probe_order(ui, w, u, missions[ui->probe_mission_cursor]);
        cost = smac_world_probe_cost(w, u->id, &selected);
    }

    char label[SMAC_RULES_MAX_NAME + 96], cost_label[32] = "--";
    if (cost >= 0) snprintf(cost_label, sizeof cost_label, "%" PRId32 "EC", cost);
    int32_t credits = probe_faction_valid(w, w->active_faction)
                      ? w->factions[w->active_faction].energy_credits : 0;
    const char *security = selected.high_security ? "2x" : "Std";
    snprintf(label, sizeof label, "Credits %" PRId32 "  Target (%" PRId32 ",%" PRId32
             ")  Cost %s  Sec:%s", credits, ui->probe_target_x, ui->probe_target_y,
             cost_label, security);
    smac_ui_draw_popup_chrome(assets, fb, vw, vh, panel);
    smac_ui_rect header = {panel.x + 20, panel.y + 6, panel.w - 40,
        smac_ui_text_height(assets, SMAC_ISO_FONT_UI, vw, vh, 32)};
    int32_t header_h = lay->probe_mission_rows[0].y - header.y - 2;
    if (header.h > header_h) header.h = header_h;
    if (assets && u) {
        int32_t text_w = smac_iso_measure_text_ex(assets, SMAC_ISO_FONT_UI, label);
        int32_t logo_size = smac_ui_scale_px(24, vw, vh);
        uint8_t target_fac = find_target_faction(w, u->faction_id, ui->probe_target_x,
                                                 ui->probe_target_y);
        if (target_fac && assets->faction_art[target_fac].logo.rgba &&
            header_h >= logo_size && header.w - text_w >= logo_size + 6) {
            smac_ui_draw_sprite_fit(fb, vw, vh, &assets->faction_art[target_fac].logo,
                (smac_ui_rect){header.x + header.w - logo_size,
                    header.y + (header.h - logo_size) / 2, logo_size, logo_size});
            header.w -= logo_size + 6;
        }
        int32_t frame_w = smac_ui_scale_px(44, vw, vh);
        int32_t frame_h = smac_ui_scale_px(26, vw, vh);
        if (u->proto_id < w->proto_count && header_h >= frame_h &&
            header.w - text_w >= frame_w + 6) {
            uint8_t facing = (uint8_t)((ui->anim_tick / 8u) & 7u);
            uint32_t rgb = smac_iso_faction_color_ex(assets, u->faction_id, SMAC_ISO_COLOR_VEHICLE);
            uint8_t bake_budget = assets->voxel_bake_budget;
            assets->voxel_bake_budget = 0;
            const smac_voxel_sprite *voxel = smac_iso_resolve_proto_voxel(
                w, assets, &assets->ui_voxel_cache, &w->protos[u->proto_id],
                u->faction_id, 0u, facing, rgb, 40, 22, 1);
            assets->voxel_bake_budget = bake_budget;
            if (voxel) {
                smac_ui_rect frame = {header.x + header.w - frame_w, header.y, frame_w, frame_h};
                smac_ui_draw_panel(fb, vw, vh, frame, 0x09131EFFu, 0x314E2CFFu);
                smac_iso_sprite sprite = {.rgba = voxel->rgba, .w = voxel->width, .h = voxel->height};
                smac_ui_draw_sprite_fit(fb, vw, vh, &sprite,
                    (smac_ui_rect){frame.x + 2, frame.y + 2, frame.w - 4, frame.h - 4});
                header.w -= frame_w + 6;
            }
        }
    }
    smac_ui_draw_label_color(assets, fb, vw, vh, header, label, 0, 0x8EAAD8FFu);

    for (uint8_t i = 0; i < count; ++i) {
        int chosen = i == ui->probe_mission_cursor;
        smac_probe_order ord = chosen ? selected : (smac_probe_order){
            .mission = missions[i], .target_x = ui->probe_target_x,
            .target_y = ui->probe_target_y, .target_tech = -1, .target_facility = -1
        };
        int32_t row_cost = chosen ? cost : smac_world_probe_cost(w, u->id, &ord);
        if (row_cost >= 0)
            snprintf(label, sizeof label, "%s (%" PRId32 "EC)", mission_labels[ord.mission], row_cost);
        else
            snprintf(label, sizeof label, "%s", mission_labels[ord.mission]);
        smac_ui_rect rect = lay->probe_mission_rows[i];
        smac_ui_draw_panel(fb, vw, vh, rect, chosen ? 0x7694CEFFu : 0x09131EFFu,
                           chosen && ui->probe_focus_zone == 0 ? 0xC6DCFCFFu : chosen ? 0x344272FFu : 0x314E2CFFu);
        rect.x += 4;
        rect.w -= 8;
        smac_ui_draw_label_color(assets, fb, vw, vh, rect, label, 0, chosen ? 0x050910FFu : 0xB6D8E8FFu);
    }

    char frame_label[24] = "None";
    if (selected.frame_faction)
        snprintf(frame_label, sizeof frame_label, "Faction %u", (unsigned)selected.frame_faction);
    const char *const values[] = {probe_target_label(w, &selected), frame_label, security};
    for (uint8_t i = 0; i < SMAC_UI_PROBE_OPT_COUNT; ++i) {
        smac_ui_rect prev = lay->probe_opt_prev[i], next = lay->probe_opt_next[i];
        int focused = ui->probe_focus_zone == 1 && ui->probe_opt_row == i;
        smac_ui_draw_button(assets, fb, vw, vh, prev, "<", focused);
        smac_ui_draw_button(assets, fb, vw, vh, next, ">", focused);
        smac_ui_rect value = {prev.x + prev.w, prev.y, next.x - prev.x - prev.w, prev.h};
        snprintf(label, sizeof label, "%s: %s", opt_labels[i], values[i]);
        if (value.w > 0) smac_ui_draw_label(assets, fb, vw, vh, value, label, 1);
    }
    for (uint8_t i = 0; i < SMAC_UI_PROBE_BTN_COUNT; ++i)
        smac_ui_draw_button(assets, fb, vw, vh, lay->probe_btns[i], btn_labels[i],
                            ui->probe_focus_zone == 2 && ui->probe_btn_idx == i);
}
