/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/internal.h"

#include <inttypes.h>
#include <stdio.h>

enum order_kind {
    ORDER_CLEAR, ORDER_HOLD, ORDER_SENTRY, ORDER_AUTOMATE, ORDER_FOUND,
    ORDER_HOME, ORDER_BOARD, ORDER_UNLOAD, ORDER_AIRDROP, ORDER_BOMBARD,
    ORDER_PLANET_BUSTER, ORDER_PAYLOAD, ORDER_PROBE, ORDER_TERRAFORM, ORDER_CONVOY,
    ORDER_UPGRADE, ORDER_CASH_CRAWLER, ORDER_LINK_ARTIFACT, ORDER_CASH_ARTIFACT, ORDER_PSI_GATE,
    ORDER_DISBAND
};

enum { TERRAFORM_SLOTS = 19, MAX_ORDERS = SMAC_SIM_MAX_BASES + 128 + 64 };

typedef struct {
    enum order_kind kind;
    uint32_t arg_u32;
    uint8_t arg_u8;
    char label[64];
    int32_t tx, ty;
} order_item;

static const smac_sim_unit *resolve_orders_unit(const smac_ui_state *ui, const smac_world *w)
{
    const smac_sim_unit *u = smac_ui_find_unit(w, ui->selected_unit_id);
    if (u && u->faction_id == w->active_faction) return u;

    uint32_t uid;
    if (smac_world_find_unit_at(w, ui->cursor_x, ui->cursor_y, w->active_faction, &uid))
        return NULL;
    u = smac_ui_find_unit(w, uid);
    return u && u->faction_id == w->active_faction ? u : NULL;
}

static const smac_sim_proto *orders_proto(const smac_world *w, const smac_sim_unit *u)
{
    return u->proto_id < w->proto_count ? &w->protos[u->proto_id] : NULL;
}

static int probe_target_valid(const smac_world *w, uint32_t uid, int32_t tx, int32_t ty)
{
    smac_probe_order check = {
        .target_x = tx, .target_y = ty, .target_tech = -1, .target_facility = -1
    };
    for (uint8_t mission = 0; mission < SMAC_PROBE_MISSION_COUNT; ++mission) {
        check.mission = mission;
        if (smac_world_probe_cost(w, uid, &check) >= 0) return 1;
    }
    return 0;
}

static int find_probe_target(const smac_ui_state *ui, const smac_world *w,
                             const smac_sim_unit *u, int32_t *tx, int32_t *ty)
{
    int32_t xs[SMAC_DIR_NW - SMAC_DIR_N + 1], ys[SMAC_DIR_NW - SMAC_DIR_N + 1];
    int count = 0;
    for (smac_dir dir = SMAC_DIR_N; dir <= SMAC_DIR_NW; ++dir) {
        if (smac_world_step(w, u->x, u->y, dir, &xs[count], &ys[count])) continue;
        if (xs[count] == ui->cursor_x && ys[count] == ui->cursor_y) {
            if (probe_target_valid(w, u->id, xs[count], ys[count])) {
                *tx = xs[count];
                *ty = ys[count];
                return 1;
            }
        } else {
            ++count;
        }
    }
    for (int i = 0; i < count; ++i) {
        if (probe_target_valid(w, u->id, xs[i], ys[i])) {
            *tx = xs[i];
            *ty = ys[i];
            return 1;
        }
    }
    return 0;
}

static int build_orders(const smac_ui_state *ui, const smac_world *w,
                        const smac_sim_unit *u, order_item items[MAX_ORDERS])
{
    int count = 0;
    const smac_sim_proto *p = orders_proto(w, u);
    uint32_t uid = u->id;
    if (u->order != SMAC_ORDER_NONE)
        items[count++] = (order_item){.kind = ORDER_CLEAR, .label = "Clear Orders"};
    items[count++] = (order_item){.kind = ORDER_HOLD, .label = "Hold"};
    items[count++] = (order_item){.kind = ORDER_SENTRY, .label = "Sentry"};
    items[count++] = (order_item){.kind = ORDER_AUTOMATE, .label = "Automate Unit"};
    if (p && p->plan == 8)
        items[count++] = (order_item){.kind = ORDER_FOUND, .label = "Found Base"};

    uint32_t bid;
    if (!smac_world_find_base_at(w, u->x, u->y, &bid)) {
        const smac_sim_base *base = smac_ui_find_base(w, bid);
        if (base && base->faction_id == u->faction_id)
            items[count++] = (order_item){.kind = ORDER_HOME, .label = "Set Home Base"};
    }

    if (!u->transport_id && u->moves_thirds > 0) {
        for (size_t i = 0; i < w->unit_count; ++i) {
            const smac_sim_unit *t = &w->units[i];
            if (!t->alive || t->faction_id != u->faction_id ||
                t->x != u->x || t->y != u->y) continue;
            if (t->id != uid && smac_world_can_board_transport(w, uid, t->id)) {
                items[count++] = (order_item){
                    .kind = ORDER_BOARD, .arg_u32 = t->id, .label = "Board Transport"
                };
                break;
            }
        }
    }
    for (size_t i = 0; i < w->unit_count; ++i) {
        if (w->units[i].alive && w->units[i].transport_id == uid) {
            items[count++] = (order_item){.kind = ORDER_UNLOAD, .label = "Unload Transport"};
            break;
        }
    }

    int32_t tx = ui->cursor_x, ty = ui->cursor_y;
    if (smac_world_can_airdrop(w, uid, tx, ty))
        items[count++] = (order_item){.kind = ORDER_AIRDROP, .label = "Airdrop to Cursor",
                                      .tx = tx, .ty = ty};
    if (smac_world_can_bombard(w, uid, tx, ty))
        items[count++] = (order_item){.kind = ORDER_BOMBARD, .label = "Bombard Cursor",
                                      .tx = tx, .ty = ty};
    if (smac_world_can_launch_planet_buster(w, uid, tx, ty))
        items[count++] = (order_item){.kind = ORDER_PLANET_BUSTER, .label = "Planet Buster Cursor",
                                      .tx = tx, .ty = ty};
    if (smac_world_can_launch_payload(w, uid, tx, ty))
        items[count++] = (order_item){.kind = ORDER_PAYLOAD, .label = "Launch Payload at Cursor",
                                      .tx = tx, .ty = ty};
    if (find_probe_target(ui, w, u, &tx, &ty))
        items[count++] = (order_item){.kind = ORDER_PROBE, .label = "Probe Mission...",
                                      .tx = tx, .ty = ty};

    if (p && p->plan == 9 && w->rules && w->rules->terrain) {
        const smac_sim_tile *t = smac_world_tile_at_const(w, u->x, u->y);
        int sea = t && t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
        for (uint8_t slot = 0; slot < TERRAFORM_SLOTS && slot < w->rules->terrain_count; ++slot) {
            if (!smac_world_can_terraform(w, uid, slot)) continue;
            int32_t turns = smac_world_terraform_turns(w, uid, slot);
            int32_t ec = smac_world_terraform_cost(w, uid, slot);
            const char *name = sea && w->rules->terrain[slot].sea_name[0] ?
                w->rules->terrain[slot].sea_name : w->rules->terrain[slot].name;
            order_item *item = &items[count++];
            *item = (order_item){.kind = ORDER_TERRAFORM, .arg_u8 = slot};
            snprintf(item->label, sizeof item->label, "%.28s (%" PRId32 "t, %" PRId32 "EC)",
                     name, turns, ec);
        }
    }
    if (p && p->plan == 10) {
        static const struct {
            smac_unit_order order;
            const char *resource;
        } convoy[] = {
            {SMAC_ORDER_CONVOY_NUTRIENTS, "Nutrients"},
            {SMAC_ORDER_CONVOY_MINERALS, "Minerals"},
            {SMAC_ORDER_CONVOY_ENERGY, "Energy"}
        };
        for (size_t i = 0; i < sizeof convoy / sizeof convoy[0]; ++i) {
            int32_t amt = 0;
            if (!smac_world_can_convoy(w, uid, convoy[i].order, &amt)) continue;
            order_item *item = &items[count++];
            *item = (order_item){.kind = ORDER_CONVOY, .arg_u8 = (uint8_t)convoy[i].order};
            snprintf(item->label, sizeof item->label, "Convoy %s (+%" PRId32 ")",
                     convoy[i].resource, amt);
        }
    }

    int32_t mins;
    if (smac_world_can_cash_crawler(w, uid, &mins)) {
        order_item *item = &items[count++];
        *item = (order_item){.kind = ORDER_CASH_CRAWLER};
        snprintf(item->label, sizeof item->label, "Cash Crawler (+%" PRId32 " min)", mins);
    }
    if (smac_world_can_link_artifact(w, uid))
        items[count++] = (order_item){.kind = ORDER_LINK_ARTIFACT, .label = "Link Artifact (Free Tech)"};
    if (smac_world_can_cash_artifact(w, uid, &mins)) {
        order_item *item = &items[count++];
        *item = (order_item){.kind = ORDER_CASH_ARTIFACT};
        snprintf(item->label, sizeof item->label, "Cash Artifact (+%" PRId32 " min)", mins);
    }

    for (size_t id = 0; w->protos && id < w->proto_count && count < MAX_ORDERS - 1; ++id) {
        if (!w->protos[id].active || (id >= 64 && id / 64 != u->faction_id)) continue;
        int32_t cost = smac_world_upgrade_cost(w, uid, (uint16_t)id);
        if (cost < 0) continue;
        order_item *item = &items[count++];
        *item = (order_item){.kind = ORDER_UPGRADE, .arg_u32 = (uint32_t)id};
        snprintf(item->label, sizeof item->label, "Upgrade -> %.32s (%" PRId32 "EC)",
                 w->protos[id].name, cost);
    }

    for (size_t i = 0; i < w->base_count && count < MAX_ORDERS - 1; ++i) {
        const smac_sim_base *dst = &w->bases[i];
        if (!dst->alive || dst->faction_id != u->faction_id ||
            !smac_world_can_psi_gate(w, uid, dst->id)) continue;
        order_item *item = &items[count++];
        *item = (order_item){.kind = ORDER_PSI_GATE, .arg_u32 = dst->id};
        snprintf(item->label, sizeof item->label, "Psi Gate -> %.32s", dst->name);
    }

    items[count++] = (order_item){.kind = ORDER_DISBAND, .label = "Disband Unit"};
    return count;
}

int smac_ui_open_orders(smac_ui_state *ui, const smac_world *w)
{
    if (!ui || !w) return 0;
    const smac_sim_unit *u = resolve_orders_unit(ui, w);
    if (!u) return 0;
    ui->selected_unit_id = u->id;
    ui->screen = SMAC_UI_SCREEN_ORDERS;
    ui->orders_confirm_disband = 0;
    ui->orders_focus_zone = ui->orders_cursor = ui->orders_scroll = ui->orders_btn_idx = 0;
    return 1;
}

static int orders_status(smac_ui_state *ui, const char *message)
{
    snprintf(ui->status_msg, sizeof ui->status_msg, "%s", message);
    return 1;
}

static int close_orders(smac_ui_state *ui)
{
    ui->screen = SMAC_UI_SCREEN_MAP;
    ui->orders_confirm_disband = 0;
    return 1;
}

static int execute_order(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                         uint32_t uid, const order_item *item)
{
    const char *success = "Order applied";
    const char *failure = "Order failed";
    int result;

    if ((item->kind != ORDER_DISBAND || ui->orders_confirm_disband != 1) &&
        (item->kind != ORDER_CASH_CRAWLER || ui->orders_confirm_disband != 2))
        ui->orders_confirm_disband = 0;
    switch (item->kind) {
    case ORDER_CLEAR:
        result = smac_world_set_unit_order(w, uid, SMAC_ORDER_NONE);
        break;
    case ORDER_HOLD:
        result = smac_world_set_unit_order(w, uid, SMAC_ORDER_HOLD);
        break;
    case ORDER_SENTRY:
        result = smac_world_set_unit_order(w, uid, SMAC_ORDER_SENTRY);
        break;
    case ORDER_AUTOMATE:
        result = smac_world_ai_automate_unit(w, uid);
        break;
    case ORDER_FOUND: {
        uint32_t bid;
        result = smac_world_found_base(w, uid, NULL, &bid);
        success = "Base founded";
        failure = "Cannot found base";
        break;
    }
    case ORDER_HOME:
        result = smac_world_set_home_base(w, uid);
        success = "Home base set";
        failure = "Cannot set home base";
        break;
    case ORDER_BOARD:
        result = smac_world_board_transport(w, uid, item->arg_u32);
        success = "Transport boarded";
        failure = "Cannot board transport";
        break;
    case ORDER_UNLOAD:
        result = smac_world_unload_transport(w, uid);
        success = "Transport unloaded";
        failure = "Cannot unload transport";
        break;
    case ORDER_AIRDROP:
        result = smac_world_airdrop_unit(w, uid, item->tx, item->ty);
        success = "Airdrop complete";
        failure = "Cannot airdrop";
        break;
    case ORDER_BOMBARD:
        result = smac_world_bombard(w, uid, item->tx, item->ty, NULL);
        success = "Bombardment complete";
        failure = "Cannot bombard";
        break;
    case ORDER_PLANET_BUSTER:
        result = smac_world_launch_planet_buster(w, uid, item->tx, item->ty, NULL);
        success = "Planet buster launched";
        failure = "Cannot launch planet buster";
        break;
    case ORDER_PAYLOAD:
        result = smac_world_launch_payload(w, uid, item->tx, item->ty, NULL);
        success = "Payload launched";
        failure = "Cannot launch payload";
        break;
    case ORDER_PROBE:
        if (smac_ui_open_probe(ui, w, uid, item->tx, item->ty)) return 1;
        failure = "Cannot open probe mission";
        result = -1;
        break;
    case ORDER_TERRAFORM:
        result = smac_world_start_terraform(w, uid, item->arg_u8);
        success = "Terraform started";
        failure = "Cannot terraform";
        break;
    case ORDER_CONVOY:
        result = smac_world_set_unit_order(w, uid, (smac_unit_order)item->arg_u8);
        success = "Convoy started";
        failure = "Cannot convoy here";
        break;
    case ORDER_UPGRADE:
        result = smac_world_upgrade_unit(w, uid, (uint16_t)item->arg_u32);
        success = "Unit upgraded";
        failure = "Cannot upgrade unit";
        break;
    case ORDER_CASH_CRAWLER:
        if (ui->prefs.confirm_actions && !ui->orders_confirm_disband) {
            ui->orders_confirm_disband = 2;
            return orders_status(ui, "Press Cash Crawler again to confirm");
        }
        ui->orders_confirm_disband = 0;
        result = smac_world_disband_unit(w, uid);
        success = "Crawler cashed";
        failure = "Cannot cash crawler";
        break;
    case ORDER_LINK_ARTIFACT:
        result = smac_world_link_artifact(w, uid);
        success = "Artifact linked";
        failure = "Cannot link artifact";
        break;
    case ORDER_CASH_ARTIFACT:
        result = smac_world_cash_artifact(w, uid);
        success = "Artifact cashed";
        failure = "Cannot cash artifact";
        break;
    case ORDER_PSI_GATE:
        result = smac_world_psi_gate_unit(w, uid, item->arg_u32);
        success = "Psi Gate transit complete";
        failure = "Cannot use Psi Gate";
        break;
    case ORDER_DISBAND:
        if (ui->prefs.confirm_actions && !ui->orders_confirm_disband) {
            ui->orders_confirm_disband = 1;
            return orders_status(ui, "Press Disband again to confirm");
        }
        ui->orders_confirm_disband = 0;
        result = smac_world_disband_unit(w, uid);
        success = "Unit disbanded";
        failure = "Cannot disband";
        break;
    default:
        result = -1;
        break;
    }

    smac_ui_emit_audio_cue(ui, result ? SMAC_UI_CUE_INVALID_CMD : SMAC_UI_CUE_NEW_ORDERS);
    if (result != 0) return orders_status(ui, failure);
    if (w->victory_type && !w->game_continued) {
        smac_ui_enter_ending(ui, w, seats_opt);
        return 1;
    }
    if (!smac_ui_find_unit(w, uid)) ui->selected_unit_id = 0;
    close_orders(ui);
    return orders_status(ui, success);
}

static int clamp_index(int index, int low, int high)
{
    return index < low ? low : (index > high ? high : index);
}

static int max_orders_scroll(int count)
{
    return count > SMAC_UI_ORDERS_VISIBLE_ROWS ? count - SMAC_UI_ORDERS_VISIBLE_ROWS : 0;
}

static void clamp_orders_list(uint16_t *cursor, uint16_t *scroll, int count)
{
    int last = count - 1;
    *cursor = (uint16_t)clamp_index(*cursor, 0, last);
    int first_visible = clamp_index(*scroll, 0, max_orders_scroll(count));
    *scroll = (uint16_t)clamp_index(first_visible, *cursor - SMAC_UI_ORDERS_VISIBLE_ROWS + 1,
                                   *cursor);
}

static int scroll_orders(smac_ui_state *ui, int count, int dir)
{
    ui->orders_confirm_disband = 0;
    int scroll = clamp_index(ui->orders_scroll + dir, 0, max_orders_scroll(count));
    int last_visible = clamp_index(scroll + SMAC_UI_ORDERS_VISIBLE_ROWS - 1, scroll, count - 1);
    ui->orders_scroll = (uint16_t)scroll;
    ui->orders_cursor = (uint16_t)clamp_index(ui->orders_cursor, scroll, last_visible);
    return 1;
}

static int activate_orders_button(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                                  uint32_t uid, const order_item *items, int count)
{
    switch (ui->orders_btn_idx) {
    case 0: return scroll_orders(ui, count, -1);
    case 1: return scroll_orders(ui, count, 1);
    case 2: return execute_order(ui, w, seats_opt, uid, &items[ui->orders_cursor]);
    case 3: return close_orders(ui);
    default: return 0;
    }
}

int smac_ui_handle_orders_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                                 const smac_ui_layout *lay, const smac_input_event *ev)
{
    if (!ui || !w || !lay || !ev) return 0;
    if (ev->cmd == SMAC_CMD_CANCEL || ev->cmd == SMAC_CMD_NAV_BACK || ev->cmd == SMAC_CMD_MENU)
        return close_orders(ui);

    const smac_sim_unit *u = resolve_orders_unit(ui, w);
    if (!u) {
        if (ev->cmd == SMAC_CMD_SELECT) smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_INVALID_CMD);
        return close_orders(ui);
    }
    ui->selected_unit_id = u->id;
    order_item items[MAX_ORDERS];
    int count = build_orders(ui, w, u, items);
    clamp_orders_list(&ui->orders_cursor, &ui->orders_scroll, count);
    ui->orders_btn_idx %= SMAC_UI_ORDERS_BTN_COUNT;

    switch (ev->cmd) {
    case SMAC_CMD_CONTEXT:
        ui->cursor_from_pointer = 0;
        ui->pointer_device = -1;
        ui->orders_focus_zone ^= 1;
        return 1;
    case SMAC_CMD_ZOOM_IN:
        return scroll_orders(ui, count, -1);
    case SMAC_CMD_ZOOM_OUT:
        return scroll_orders(ui, count, 1);
    case SMAC_CMD_PAN:
        if (ev->dy != 0.0f) return scroll_orders(ui, count, ev->dy > 0.0f ? -1 : 1);
        return 1;
    case SMAC_CMD_CURSOR_UP:
    case SMAC_CMD_CURSOR_DOWN:
        ui->cursor_from_pointer = 0;
        ui->pointer_device = -1;
        if (ui->orders_focus_zone == 0) {
            ui->orders_confirm_disband = 0;
            int dir = ev->cmd == SMAC_CMD_CURSOR_UP ? -1 : 1;
            ui->orders_cursor = (uint16_t)clamp_index(ui->orders_cursor + dir, 0, count - 1);
            clamp_orders_list(&ui->orders_cursor, &ui->orders_scroll, count);
        }
        return 1;
    case SMAC_CMD_CURSOR_LEFT:
    case SMAC_CMD_CURSOR_RIGHT:
        ui->cursor_from_pointer = 0;
        ui->pointer_device = -1;
        if (ui->orders_focus_zone == 1) {
            int dir = ev->cmd == SMAC_CMD_CURSOR_LEFT ? -1 : 1;
            ui->orders_btn_idx = (uint8_t)((ui->orders_btn_idx + SMAC_UI_ORDERS_BTN_COUNT + dir)
                                          % SMAC_UI_ORDERS_BTN_COUNT);
        }
        return 1;
    case SMAC_CMD_SELECT:
        if (ui->cursor_from_pointer) {
            int32_t x = (int32_t)ev->x, y = (int32_t)ev->y;
            for (int row = 0; row < SMAC_UI_ORDERS_VISIBLE_ROWS; ++row) {
                int index = ui->orders_scroll + row;
                if (index >= count) break;
                if (!smac_ui_rect_contains(&lay->orders_rows[row], x, y)) continue;
                ui->orders_focus_zone = 0;
                ui->orders_cursor = (uint16_t)index;
                return execute_order(ui, w, seats_opt, u->id, &items[index]);
            }
            for (uint8_t btn = 0; btn < SMAC_UI_ORDERS_BTN_COUNT; ++btn) {
                if (!smac_ui_rect_contains(&lay->orders_btns[btn], x, y)) continue;
                ui->orders_focus_zone = 1;
                ui->orders_btn_idx = btn;
                return activate_orders_button(ui, w, seats_opt, u->id, items, count);
            }
            return 0;
        }
        if (ui->orders_focus_zone == 1)
            return activate_orders_button(ui, w, seats_opt, u->id, items, count);
        return execute_order(ui, w, seats_opt, u->id, &items[ui->orders_cursor]);
    default:
        return 0;
    }
}

void smac_ui_render_orders(const smac_ui_state *ui, const smac_world *w,
                           const smac_ui_layout *lay, smac_iso_assets *assets,
                           uint32_t *fb, unsigned vw, unsigned vh)
{
    static const char *const buttons[SMAC_UI_ORDERS_BTN_COUNT] = {
        "Prev", "Next", "Execute", "Close"
    };
    smac_ui_rect panel = lay->orders_panel;
    if (panel.w <= 0 || panel.h <= 0) return;
    const smac_sim_unit *u = resolve_orders_unit(ui, w);
    if (!u) return;

    order_item items[MAX_ORDERS];
    int count = build_orders(ui, w, u, items);
    uint16_t cursor = ui->orders_cursor, scroll = ui->orders_scroll;
    clamp_orders_list(&cursor, &scroll, count);

    const smac_sim_proto *p = orders_proto(w, u);
    char label[64];
    snprintf(label, sizeof label, "%.32s  (%d,%d)  M:%d/3",
             p && p->name[0] ? p->name : "Unit", (int)u->x, (int)u->y, (int)u->moves_thirds);
    smac_ui_draw_popup_chrome(assets, fb, vw, vh, panel);
    smac_ui_rect header = {panel.x + 20, panel.y + 6, panel.w - 40,
        smac_ui_text_height(assets, SMAC_ISO_FONT_UI, vw, vh, 16)};
    int32_t header_h = lay->orders_rows[0].y - header.y - 2;
    if (header.h > header_h) header.h = header_h;
    int32_t frame_w = smac_ui_scale_px(44, vw, vh);
    int32_t frame_h = smac_ui_scale_px(26, vw, vh);
    if (assets && p && header_h >= frame_h &&
        header.w - smac_iso_measure_text_ex(assets, SMAC_ISO_FONT_UI, label) >= frame_w + 6) {
        uint8_t facing = (uint8_t)((ui->anim_tick / 8u) & 7u);
        uint32_t rgb = smac_iso_faction_color_ex(assets, u->faction_id, SMAC_ISO_COLOR_VEHICLE);
        uint8_t bake_budget = assets->voxel_bake_budget;
        assets->voxel_bake_budget = 0;
        const smac_voxel_sprite *voxel = smac_iso_resolve_proto_voxel(
            w, assets, &assets->ui_voxel_cache, p, u->faction_id, 0u, facing, rgb, 40, 22, 1);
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
    smac_ui_draw_label_color(assets, fb, vw, vh, header, label, 0, 0x8EAAD8FFu);

    for (int row = 0; row < SMAC_UI_ORDERS_VISIBLE_ROWS && scroll + row < count; ++row) {
        int index = scroll + row;
        int selected = index == cursor;
        smac_ui_rect rect = lay->orders_rows[row];
        smac_ui_draw_panel(fb, vw, vh, rect, selected ? 0x7694CEFFu : 0x09131EFFu,
                           selected && ui->orders_focus_zone == 0 ? 0xC6DCFCFFu : selected ? 0x344272FFu : 0x314E2CFFu);
        const char *row_label = items[index].kind == ORDER_DISBAND && ui->orders_confirm_disband == 1
            ? "Confirm Disband?" : items[index].kind == ORDER_CASH_CRAWLER && ui->orders_confirm_disband == 2
            ? "Confirm Cash Crawler?" : items[index].label;
        rect.x += 4;
        rect.w -= 8;
        smac_ui_draw_label_color(assets, fb, vw, vh, rect, row_label, 0, selected ? 0x050910FFu : 0xB6D8E8FFu);
    }
    for (int btn = 0; btn < SMAC_UI_ORDERS_BTN_COUNT; ++btn) {
        smac_ui_draw_button(assets, fb, vw, vh, lay->orders_btns[btn], buttons[btn],
                            ui->orders_focus_zone == 1 && ui->orders_btn_idx == btn);
    }
}
