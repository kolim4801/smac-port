/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/internal.h"
#include "audio/audio.h"
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK_AUDIO_CUE(name) \
    _Static_assert((int)SMAC_UI_CUE_##name == (int)SMAC_AUDIO_CUE_##name, "Audio cue mismatch: " #name)
CHECK_AUDIO_CUE(MENU_CLICK);
CHECK_AUDIO_CUE(BUTTON_CHANGE);
CHECK_AUDIO_CUE(EXPLOSION);
CHECK_AUDIO_CUE(BATTLE_A);
CHECK_AUDIO_CUE(BATTLE_B);
CHECK_AUDIO_CUE(INVALID_CMD);
CHECK_AUDIO_CUE(LOW_ENERGY);
CHECK_AUDIO_CUE(DRONE_RIOT);
CHECK_AUDIO_CUE(DRONE_RIOT_END);
CHECK_AUDIO_CUE(GOLDEN_AGE);
CHECK_AUDIO_CUE(GOLDEN_AGE_END);
CHECK_AUDIO_CUE(POD_RECOVERED);
CHECK_AUDIO_CUE(NATIVE_ATTACK);
CHECK_AUDIO_CUE(NEW_DATA);
CHECK_AUDIO_CUE(MISSION_OK);
CHECK_AUDIO_CUE(MISSION_ABORT);
CHECK_AUDIO_CUE(FACTION_GONE);
CHECK_AUDIO_CUE(COMBAT_REPORT);
CHECK_AUDIO_CUE(NEW_ORDERS);
#undef CHECK_AUDIO_CUE

static void push_audio_evt(smac_ui_state *ui, const smac_ui_audio_evt *evt)
{
    if (!ui) return;
    if (ui->audio_evt_count == SMAC_UI_AUDIO_EVT_CAP) {
        memmove(ui->audio_evts, ui->audio_evts + 1,
                (SMAC_UI_AUDIO_EVT_CAP - 1) * sizeof(ui->audio_evts[0]));
        --ui->audio_evt_count;
    }
    ui->audio_evts[ui->audio_evt_count++] = *evt;
}

void smac_ui_emit_audio_cue(smac_ui_state *ui, uint8_t cue)
{
    push_audio_evt(ui, &(smac_ui_audio_evt){.kind = SMAC_UI_AEVT_CUE, .cue = cue});
}

void smac_ui_emit_audio_battle(smac_ui_state *ui)
{
    push_audio_evt(ui, &(smac_ui_audio_evt){.kind = SMAC_UI_AEVT_BATTLE});
}

void smac_ui_emit_audio_speech(smac_ui_state *ui, const char *rel_path, int interrupt)
{
    if (!rel_path || !rel_path[0]) return;
    smac_ui_audio_evt evt = {.kind = SMAC_UI_AEVT_SPEECH_PATH, .interrupt = interrupt != 0};
    int len = snprintf(evt.path, sizeof(evt.path), "%s", rel_path);
    if (len >= 0 && (size_t)len < sizeof(evt.path)) push_audio_evt(ui, &evt);
}

void smac_ui_clear_audio_evts(smac_ui_state *ui)
{
    if (ui) ui->audio_evt_count = 0;
}

static int split_active(const smac_ui_state *ui, unsigned vw)
{
    return ui && ui->prefs.split_screen && ui->screen == SMAC_UI_SCREEN_MAP &&
           vw >= 640u && ui->viewer_faction != 0 && ui->viewer_faction < SMAC_SIM_MAX_FACTIONS;
}

int smac_ui_gpu_zoom_params(const smac_ui_state *ui, const smac_ui_layout *lay,
                            unsigned vw, unsigned vh, float alpha,
                            unsigned *out_map_h, float *out_zscale,
                            int *out_src_x, int *out_src_y,
                            int *out_src_w, int *out_src_h) {
    if (!ui || !vw || !vh || vw > (unsigned)INT_MAX || vh > (unsigned)INT_MAX ||
        split_active(ui, vw) || !ui->gpu_zoom_preview || !ui->cam_smooth_enabled || ui->screen != SMAC_UI_SCREEN_MAP ||
        ui->radial_open || ui->cheat_sheet_open || ui->editor_paint_mode ||
        !(ui->cam_zoom_tw > 0.0f) || ui->cam_zoom_base_tw < 40u) return 0;
    smac_ui_layout tmp_lay;
    if (!lay) {
        smac_ui_compute_layout_for_ui(ui, vw, vh, &tmp_lay);
        lay = &tmp_lay;
    }
    /* Only use GPU viewport zoom when the bottom console bezel owns all fixed
     * chrome (top_bar.h == 0; all buttons and minimap sit at y >= map_h). */
    if (!lay->has_console || lay->top_bar.h > 0 || lay->console_panel.y <= 0 ||
        (unsigned)lay->console_panel.y > vh)
        return 0;
    unsigned map_h = (unsigned)lay->console_panel.y;
    float a = isfinite(alpha) ? fmaxf(0.0f, fminf(1.0f, alpha)) : 1.0f;
    float disp_tw_f = ui->cam_zoom_prev_tw + (ui->cam_zoom_tw - ui->cam_zoom_prev_tw) * a;
    float z = disp_tw_f / (float)ui->cam_zoom_base_tw;
    if (!isfinite(z) || z < 1.0f) z = 1.0f;
    else if (z > 3.2f) z = 3.2f;
    int src_x = 0, src_y = 0, src_w = (int)vw, src_h = (int)map_h;
    if (z > 1.0001f && map_h > 0u) {
        float sw = (float)vw / z, sh = (float)map_h / z;
        float ax = fmaxf(0.0f, fminf(isfinite(ui->cam_zoom_anchor_x) ? ui->cam_zoom_anchor_x : 0.0f, (float)vw));
        float ay = fmaxf(0.0f, fminf(isfinite(ui->cam_zoom_anchor_y) ? ui->cam_zoom_anchor_y : 0.0f, (float)map_h));
        float sx = fmaxf(0.0f, fminf(ax - ax / z, (float)vw - sw));
        float sy = fmaxf(0.0f, fminf(ay - ay / z, (float)map_h - sh));
        src_x = (int)floorf(sx + 0.5f); src_y = (int)floorf(sy + 0.5f);
        src_w = (int)(sw + 0.5f); src_h = (int)(sh + 0.5f);
        if (src_x >= (int)vw) src_x = (int)vw - 1;
        if (src_y >= (int)map_h) src_y = (int)map_h - 1;
        if (src_w < 1) src_w = 1;
        if (src_h < 1) src_h = 1;
        if (src_w > (int)vw - src_x) src_w = (int)vw - src_x;
        if (src_h > (int)map_h - src_y) src_h = (int)map_h - src_y;
    }
    if (out_map_h) *out_map_h = map_h;
    if (out_zscale) *out_zscale = z;
    if (out_src_x) *out_src_x = src_x;
    if (out_src_y) *out_src_y = src_y;
    if (out_src_w) *out_src_w = src_w;
    if (out_src_h) *out_src_h = src_h;
    return 1;
}

void smac_ui_unzoom_map_point(const smac_ui_state *ui, const smac_ui_layout *lay,
                              unsigned vw, unsigned vh, int32_t px, int32_t py,
                              int32_t *out_x, int32_t *out_y) {
    if (out_x) *out_x = px;
    if (out_y) *out_y = py;
    unsigned map_h;
    float zscale;
    int src_x, src_y, src_w, src_h;
    if (smac_ui_gpu_zoom_params(ui, lay, vw, vh, ui ? ui->render_alpha : 1.0f,
                                &map_h, &zscale, &src_x, &src_y, &src_w, &src_h) &&
        zscale > 1.0001f && map_h > 0u && px >= 0 && py >= 0 &&
        (unsigned)px < vw && (unsigned)py < map_h) {
        if (out_x) *out_x = src_x + (int32_t)((uint64_t)(unsigned)px * (unsigned)src_w / vw);
        if (out_y) *out_y = src_y + (int32_t)((uint64_t)(unsigned)py * (unsigned)src_h / map_h);
    }
}

void smac_ui_display_camera(const smac_ui_state *ui, const smac_ui_layout *lay,
                            unsigned vw, unsigned vh, smac_iso_camera *out) {
    if (!ui || !out) return;
    smac_iso_camera cam = ui->cam;
    if (ui->cam_smooth_enabled) {
        cam.pan_px_x += ui->disp_glide_px_x;
        cam.pan_px_y += ui->disp_glide_px_y;
        if (ui->cam_zoom_tw > 0.0f) {
            float a = fmaxf(0.0f, fminf(1.0f, ui->render_alpha));
            float disp_tw_f = ui->cam_zoom_prev_tw + (ui->cam_zoom_tw - ui->cam_zoom_prev_tw) * a;
            int q;
            if (smac_ui_gpu_zoom_params(ui, lay, vw, vh, ui->render_alpha, NULL, NULL, NULL, NULL, NULL, NULL)) {
                q = (int)ui->cam_zoom_base_tw;
            } else {
                q = (int)lroundf(disp_tw_f / 4.0f) * 4;
            }
            if (q < 40) q = 40;
            if (q > 128) q = 128;
            if ((uint16_t)q != cam.tile_w) {
                int target_w = cam.tile_w ? cam.tile_w : SMAC_ISO_DEFAULT_TILE_W;
                int target_h = cam.tile_h ? cam.tile_h : SMAC_ISO_DEFAULT_TILE_H;
                int vis_h = (lay && lay->has_console && lay->bottom_bar.y > 0)
                                ? lay->bottom_bar.y : (int)vh;
                float vx = 0.0f, vy = 0.0f;
                if (ui->cam_zoom_anchor_x >= 0.0f && ui->cam_zoom_anchor_x < (float)vw &&
                    ui->cam_zoom_anchor_y >= 0.0f && ui->cam_zoom_anchor_y < (float)vh) {
                    vx = ui->cam_zoom_anchor_x - (float)(vw / 2u);
                    vy = ui->cam_zoom_anchor_y - (float)(vis_h / 2);
                }
                cam.pan_px_x = (int32_t)lroundf((vx + cam.pan_px_x) * (float)q / target_w - vx);
                cam.pan_px_y = (int32_t)lroundf((vy + cam.pan_px_y) * (float)(q / 2) / target_h - vy);
                cam.voxel_tile_w = (uint16_t)target_w;
                cam.tile_w = (uint16_t)q;
                cam.tile_h = (uint16_t)(q / 2);
                cam.elev_px = (uint16_t)(q / 8);
            }
        }
    }
    cam.view_h = (lay && lay->has_console && lay->bottom_bar.y > 0) ? (uint16_t)lay->bottom_bar.y : 0;
    *out = cam;
}
static int live_human(const smac_world *w, unsigned f) {
    return w && f > 0 && f < SMAC_SIM_MAX_FACTIONS && w->factions[f].active &&
           !w->factions[f].eliminated && w->factions[f].is_human;
}
static unsigned count_all_humans(const smac_world *w) {
    unsigned count = 0;
    for (unsigned f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f)
        if (w->factions[f].active && w->factions[f].is_human) ++count;
    return count;
}
static uint8_t ending_target_faction(const smac_world *w, uint8_t viewer) {
    if (viewer > 0 && viewer < SMAC_SIM_MAX_FACTIONS && w->factions[viewer].active &&
        (w->factions[viewer].is_human || w->victory_type == SMAC_VICTORY_RETIREMENT ||
         w->victory_type == SMAC_VICTORY_DEFEAT)) return viewer;
    if (live_human(w, w->active_faction)) return w->active_faction;
    uint8_t winner = w->victory_faction;
    if (winner > 0 && winner < SMAC_SIM_MAX_FACTIONS && w->factions[winner].active &&
        w->factions[winner].is_human) return winner;
    uint8_t first_human = 0;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        if (live_human(w, f)) return f;
        if (!first_human && w->factions[f].active && w->factions[f].is_human)
            first_human = f;
    }
    if (first_human) return first_human;
    if (winner > 0 && winner < SMAC_SIM_MAX_FACTIONS && w->factions[winner].active)
        return winner;
    return w->active_faction;
}
static int status(smac_ui_state *ui, const char *msg) {
    snprintf(ui->status_msg, sizeof ui->status_msg, "%s", msg);
    return 1;
}
static uint32_t friendly_base(const smac_world *w, int32_t x, int32_t y) {
    uint32_t id;
    const smac_sim_base *b = smac_world_find_base_at(w, x, y, &id) ? NULL : smac_ui_find_base(w, id);
    return b && b->faction_id == w->active_faction ? id : 0;
}
static const smac_sim_base *first_base(const smac_world *w) {
    for (size_t i = 0; i < w->base_count; ++i)
        if (w->bases[i].alive && w->bases[i].faction_id == w->active_faction) return &w->bases[i];
    return NULL;
}
static void select_first(smac_ui_state *ui, const smac_world *w) {
    ui->selected_unit_id = 0;
    smac_ui_select_next_unit(ui, w);
    if (!ui->selected_unit_id) {
        const smac_sim_base *b = first_base(w);
        smac_ui_center_on(ui, w, b ? b->x : (int32_t)(w->axis_x / 2),
                                b ? b->y : (int32_t)(w->axis_y / 2));
    }
}
static void snapshot_seats(smac_ui_state *ui, const smac_seats *seats) {
    if (ui && seats) {
        ui->has_seat_snapshot = 1;
        ui->seat_snapshot = *seats;
    }
}
static int can_confirm_seat(const smac_seats *seats, int dev_idx, unsigned player) {
    const smac_device *dev = smac_seats_device(seats, dev_idx);
    if (!dev || !player || player > SMAC_INPUT_MAX_PLAYERS) return 0;
    if (dev->player == player) return 1;
    if (smac_seats_has_player_device(seats, player)) return 0;
    return dev->player == 0 || dev->shared != 0;
}
void smac_ui_scrub_drafts(smac_ui_state *ui) {
    smac_ui_editor_scrub(ui);
    ui->base_confirm_sell = ui->base_confirm_staple = ui->base_sell_idx = 0;
    memset(ui->socio_draft, 0, sizeof ui->socio_draft);
    memset(ui->socio_alloc, 0, sizeof ui->socio_alloc);
    ui->socio_focus_zone = ui->socio_cat = ui->socio_slot = 0;
    ui->socio_alloc_row = ui->socio_btn_idx = 0;
    ui->ws_focus_zone = ui->ws_comp_row = ui->ws_btn_idx = 0;
    ui->ws_proto_cursor = ui->ws_proto_scroll = 0;
    ui->ws_rename_proto_id = UINT16_MAX;
    ui->ws_chassis = ui->ws_weapon = ui->ws_armor = ui->ws_reactor = 0;
    ui->ws_abil1 = ui->ws_abil2 = 0;
    ui->diplo_focus_zone = ui->diplo_fac_cursor = ui->diplo_param_row = ui->diplo_btn_idx = 0;
    ui->diplo_offer_kind = ui->diplo_give_ec_step = ui->diplo_want_ec_step = ui->diplo_maps_mode = 0;
    ui->diplo_give_tech = ui->diplo_want_tech = -1;
    ui->council_focus_zone = ui->council_cursor = ui->council_scroll = ui->council_btn_idx = 0;
    ui->orders_focus_zone = ui->orders_cursor = ui->orders_scroll = ui->orders_btn_idx = 0;
    ui->probe_unit_id = 0;
    ui->probe_target_x = ui->probe_target_y = 0;
    ui->probe_focus_zone = ui->probe_mission_cursor = ui->probe_opt_row = ui->probe_btn_idx = 0;
    ui->probe_frame_faction = ui->probe_high_security = ui->probe_target_faction = 0;
    ui->probe_target_tech = ui->probe_target_facility = -1;
    ui->research_focus_zone = ui->research_cursor = ui->research_scroll = ui->research_btn_idx = 0;
    ui->dl_focus_zone = ui->dl_category = ui->dl_btn_idx = 0;
    ui->dl_cursor = ui->dl_scroll = 0;
    ui->rep_focus_zone = ui->rep_tab = ui->rep_btn_idx = 0;
    ui->rep_cursor = ui->rep_scroll = 0;
    ui->prefs_focus_zone = ui->prefs_row = ui->prefs_btn_idx = 0;
    ui->files_focus_zone = ui->files_cursor = ui->files_scroll = ui->files_btn_idx = 0;
    ui->hotseat_focus_zone = ui->hotseat_cursor = ui->hotseat_scroll = ui->hotseat_btn_idx = 0;
    ui->files_confirm_name[0] = '\0';
    ui->menu_confirm_retire = 0;
    ui->orders_confirm_disband = 0;
    ui->confirm_end_turn = 0;
    ui->text_purpose = ui->text_return_screen = ui->text_focus_zone = 0;
    ui->text_key_row = ui->text_key_col = ui->text_btn_idx = 0;
    ui->text_target_id = 0;
    memset(ui->text_buf, 0, sizeof ui->text_buf);
}
static void clear_smooth_state(smac_ui_state *ui) {
    ui->anim_prev_progress_ms = 0;
    ui->cam_glide_x = ui->cam_glide_y = 0.0f;
    ui->cam_glide_prev_x = ui->cam_glide_prev_y = 0.0f;
    ui->disp_glide_px_x = ui->disp_glide_px_y = 0;
    ui->cam_vel_x = ui->cam_vel_y = 0.0f;
    ui->cam_pan_step_x = ui->cam_pan_step_y = 0;
    ui->pan_rem_x = ui->pan_rem_y = 0.0f;
    ui->cam_zoom_base_tw = 0u;
    ui->cam_zoom_tw = ui->cam_zoom_prev_tw = ui->cam_zoom_anchor_x = ui->cam_zoom_anchor_y = 0.0f;
    ui->hover_x = ui->hover_y = 0;
    ui->hover_valid = 0;
    ui->ai_move_anims_this_turn = 0;
    smac_ai_turn_slice_reset(&ui->ai_slice);
    ui->ai_turn_pending = ui->ai_native_pending = 0;
    ui->ai_turn_steps = 0;
    ui->ai_turn_seats = NULL;
}
static void curtain(smac_ui_state *ui, unsigned pending, smac_seats *seats) {
    ui->screen = SMAC_UI_SCREEN_HANDOVER;
    ui->pending_faction = (uint8_t)pending;
    ui->viewer_faction = 0;
    ui->bar_focus = ui->bar_index = 0;
    ui->selected_unit_id = ui->open_base_id = 0;
    ui->base_focus_zone = ui->base_radius_slot = ui->base_action_idx = ui->base_spec_slot = 0;
    ui->base_prod_cursor = ui->base_prod_scroll = 0;
    ui->menu_cursor = ui->ending_cursor = 0;
    ui->cursor_x = ui->cursor_y = 0;
    ui->cam.center_x = ui->cam.center_y = 0;
    ui->cam.pan_px_x = ui->cam.pan_px_y = 0;
    ui->pointer_x = ui->pointer_y = 0;
    ui->reconnect_return_screen = SMAC_UI_SCREEN_MAP;
    smac_ui_scrub_drafts(ui);
    ui->cursor_from_pointer = 0;
    ui->pointer_device = -1;
    ui->status_msg[0] = '\0';
    clear_smooth_state(ui);
    if (seats) smac_seats_set_active(seats, 0);
    snapshot_seats(ui, seats);
}
void smac_ui_enter_curtain(smac_ui_state *ui, unsigned pending, smac_seats *seats_opt) {
    if (ui) curtain(ui, pending, seats_opt);
}
int smac_ui_sync_seats(smac_ui_state *ui, const smac_world *w, smac_seats *seats_opt) {
    if (!ui || !w || !seats_opt) return 0;
    snapshot_seats(ui, seats_opt);
    if (ui->screen == SMAC_UI_SCREEN_HANDOVER || ui->screen == SMAC_UI_SCREEN_RECONNECT) return 0;
    if (!ui->viewer_faction || ui->viewer_faction >= SMAC_SIM_MAX_FACTIONS) return 0;
    const smac_sim_faction *fac = &w->factions[ui->viewer_faction];
    if (fac->is_human && fac->hotseat_seat > 0 && seats_opt->active_player == fac->hotseat_seat &&
        !smac_seats_has_player_device(seats_opt, fac->hotseat_seat)) {
        ui->reconnect_return_screen = (uint8_t)ui->screen;
        ui->pending_faction = ui->viewer_faction;
        ui->viewer_faction = 0;
        ui->screen = SMAC_UI_SCREEN_RECONNECT;
        ui->cursor_from_pointer = 0;
        ui->pointer_device = -1;
        smac_seats_set_active(seats_opt, 0);
        snapshot_seats(ui, seats_opt);
        return 1;
    }
    return 0;
}
void smac_ui_sync_ending(smac_ui_state *ui, const smac_world *w) {
    if (!ui || !w || !w->victory_type || w->game_continued) return;
    ui->screen = SMAC_UI_SCREEN_ENDING;
    ui->open_base_id = 0;
    ui->bar_focus = 0;
    ui->ending_cursor = smac_world_can_continue(w) ? 0 : 1;

    uint8_t f = ui->viewer_faction;
    if (f && f < SMAC_SIM_MAX_FACTIONS && w->factions[f].active &&
        (w->factions[f].is_human || w->victory_type == SMAC_VICTORY_RETIREMENT ||
         w->victory_type == SMAC_VICTORY_DEFEAT)) return;
    uint8_t first_human = 0;
    for (f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        if (w->factions[f].active && w->factions[f].is_human) {
            if (!first_human) first_human = f;
            if (!w->factions[f].eliminated) {
                ui->viewer_faction = f;
                return;
            }
        }
    }
    f = w->victory_faction;
    if (first_human) ui->viewer_faction = first_human;
    else if (f && f < SMAC_SIM_MAX_FACTIONS && w->factions[f].active)
        ui->viewer_faction = f;
    else ui->viewer_faction = w->active_faction;
}

void smac_ui_enter_ending(smac_ui_state *ui, const smac_world *w, smac_seats *seats) {
    if (!ui || !w || !w->victory_type || w->game_continued) return;
    uint8_t target = ending_target_faction(w, ui->viewer_faction);
    int target_human = target > 0 && target < SMAC_SIM_MAX_FACTIONS &&
                       w->factions[target].active && w->factions[target].is_human;
    if (target_human && ui->viewer_faction != target &&
        (count_all_humans(w) >= 2 ||
         (ui->viewer_faction && ui->viewer_faction < SMAC_SIM_MAX_FACTIONS &&
          (!w->factions[ui->viewer_faction].is_human ||
           w->factions[ui->viewer_faction].eliminated)))) {
        curtain(ui, target, seats);
        return;
    }
    ui->viewer_faction = target;
    smac_ui_sync_ending(ui, w);
    if (seats) smac_seats_set_active(seats, target_human ? w->factions[target].hotseat_seat : 0);
    snapshot_seats(ui, seats);
}

void smac_ui_init(smac_ui_state *ui, const smac_world *w, smac_seats *seats,
                  unsigned vw, unsigned vh) {
    if (!ui) return;
    *ui = (smac_ui_state){.viewport_w = vw ? vw : 800, .viewport_h = vh ? vh : 600,
        .screen = SMAC_UI_SCREEN_MAP, .pointer_device = -1, .anim_tick = 0,
        .modal_art_id = -1, .ws_rename_proto_id = UINT16_MAX,
        .setup_world_size = 2, .setup_difficulty = 2,
        .cam = {.tile_w = SMAC_ISO_DEFAULT_TILE_W, .tile_h = SMAC_ISO_DEFAULT_TILE_H,
                .elev_px = SMAC_ISO_DEFAULT_ELEV_PX, .zoom_step = 2}};
    ui->render_alpha = 1.0f;
    ui->prefs = (smac_ui_prefs){.show_grid = 1, .confirm_actions = 1, .autosave_turn = 0,
                              .pause_end_turn = 0, .ui_scale_pct = 100, .graphics_mode = 2};
    ui->cam.hide_grid = 0;
    ui->cam.graphics_mode = 2;
    for (uint8_t i = 0; i < 7; ++i) ui->setup_roster[i] = i;
    if (w && w->rules && w->rules->faction_count >= 14 && w->rules->is_expansion) {
        for (uint8_t i = 0; i < 7; ++i) ui->setup_roster[i] = (uint8_t)(7u + i);
    }
    snapshot_seats(ui, seats);
    if (!w) return;
    if (w->victory_type && !w->game_continued) {
        smac_ui_enter_ending(ui, w, seats);
        return;
    }
    unsigned f = w->active_faction;
    if (f > 0 && f < SMAC_SIM_MAX_FACTIONS) {
        ui->setup_faction_idx = (uint8_t)(f - 1);
        ui->setup_difficulty = w->factions[f].difficulty;
    }
    if (!live_human(w, f)) {
        curtain(ui, 0, seats);
    } else if (smac_ui_count_humans(w) >= 2) {
        curtain(ui, f, seats);
    } else {
        ui->viewer_faction = w->active_faction;
        if (seats) smac_seats_set_active(seats, w->factions[f].hotseat_seat);
        select_first(ui, w);
        (void)smac_ui_sync_seats(ui, w, seats);
    }
}
int smac_ui_set_save_path(smac_ui_state *ui, const char *path) {
    if (!ui) return -1;
    if (!path || !*path) {
        ui->save_path[0] = '\0';
        return 0;
    }
    size_t n = strlen(path);
    if (n >= sizeof ui->save_path) return -1;
    memcpy(ui->save_path, path, n + 1);
    if (ui->save_dir[0] == '\0') {
        const char *slash = strrchr(path, '/');
        const char *bslash = strrchr(path, '\\');
        if (bslash && (!slash || bslash > slash)) slash = bslash;
        if (slash) {
            size_t parent_len = slash == path ? 1 : (size_t)(slash - path);
            if (parent_len == 2 && path[1] == ':' &&
                ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z'))) {
                parent_len = 3;
            }
            if (parent_len < sizeof ui->save_dir) {
                memcpy(ui->save_dir, path, parent_len);
                ui->save_dir[parent_len] = '\0';
            }
        }
    }
    return 0;
}
int smac_ui_set_save_dir(smac_ui_state *ui, const char *dir) {
    if (!ui) return -1;
    if (!dir || !*dir) {
        ui->save_dir[0] = '\0';
        return 0;
    }
    size_t n = strlen(dir);
    while (n > 1 && dir[n - 1] == '/') --n;
    if (n >= sizeof ui->save_dir) return -1;
    memcpy(ui->save_dir, dir, n);
    ui->save_dir[n] = '\0';
    return 0;
}
void smac_ui_free(smac_ui_state *ui) {
    if (!ui) return;
    free(ui->checkpoint_buf);
    smac_ui_editor_free_buffers(ui);
    smac_ui_multiplayer_free(ui);
    smac_ai_turn_slice_free(&ui->ai_slice);
    *ui = (smac_ui_state){0};
}
void smac_ui_resize(smac_ui_state *ui, unsigned vw, unsigned vh) {
    if (ui && vw && vh) { ui->viewport_w = vw; ui->viewport_h = vh; }
}
static int finish_ai_handover(smac_ui_state *ui, smac_world *w, smac_seats *seats) {
    if (w->victory_type && !w->game_continued) {
        smac_ui_enter_ending(ui, w, seats);
        return 0;
    }
    unsigned f = w->active_faction;
    if (!live_human(w, f)) {
        curtain(ui, 0, seats);
        return -1;
    }
    if (f != ui->viewer_faction &&
        (smac_ui_count_humans(w) >= 2 ||
         (ui->viewer_faction && ui->viewer_faction < SMAC_SIM_MAX_FACTIONS &&
          (!w->factions[ui->viewer_faction].is_human ||
           w->factions[ui->viewer_faction].eliminated)))) {
        curtain(ui, f, seats);
        return 0;
    }
    ui->viewer_faction = w->active_faction;
    ui->pending_faction = ui->open_base_id = 0;
    ui->screen = SMAC_UI_SCREEN_MAP;
    if (seats) smac_seats_set_active(seats, w->factions[f].hotseat_seat);
    select_first(ui, w);
    (void)smac_ui_sync_seats(ui, w, seats);
    return 0;
}

int smac_ui_advance_ai_and_handover(smac_ui_state *ui, smac_world *w, smac_seats *seats) {
    if (!ui || !w) return -1;
    if (w->victory_type && !w->game_continued) return finish_ai_handover(ui, w, seats);
    if (!live_human(w, w->active_faction) && seats) smac_seats_set_active(seats, 0);
    for (unsigned i = 0; i < SMAC_SIM_MAX_FACTIONS && !live_human(w, w->active_faction); ++i) {
        unsigned f = w->active_faction;
        if (!f || f >= SMAC_SIM_MAX_FACTIONS || !w->factions[f].active ||
            w->factions[f].eliminated) break;
        uint32_t prev_turn = w->turn;
        (void)smac_world_ai_take_turn(w, NULL);
        if (w->victory_type && !w->game_continued) break;
        if (smac_world_end_turn(w)) break;
        if (w->victory_type && !w->game_continued) break;
        if (w->turn != prev_turn) (void)smac_world_ai_run_native_turn(w, NULL);
        if (w->victory_type && !w->game_continued) break;
    }
    return finish_ai_handover(ui, w, seats);
}

typedef struct { smac_ui_state *ui; smac_world *w; } ai_fx_context;

static int ai_move_fx_cb(void *user, uint32_t unit_id, int32_t fx, int32_t fy, int32_t tx, int32_t ty) {
    ai_fx_context *ctx = user;
    smac_ui_state *ui = ctx->ui;
    smac_world *w = ctx->w;
    uint8_t viewer = ui->viewer_faction;
    smac_ui_layout lay;
    smac_ui_compute_layout_for_ui(ui, ui->viewport_w, ui->viewport_h, &lay);
    int32_t vis_h = (lay.has_console && lay.bottom_bar.y > 0) ? lay.bottom_bar.y : (int32_t)ui->viewport_h;
    smac_iso_camera cam;
    smac_ui_display_camera(ui, &lay, ui->viewport_w, ui->viewport_h, &cam);
    if (ui->ai_move_anims_this_turn >= 12u ||
        (!smac_world_tile_in_sight(w, fx, fy, viewer) && !smac_world_tile_in_sight(w, tx, ty, viewer))) return 0;
    int32_t x, y;
    int visible = smac_iso_tile_to_screen(w, &cam, viewer, fx, fy, ui->viewport_w, ui->viewport_h, &x, &y) == 0 &&
                  x >= 0 && x < (int32_t)ui->viewport_w && y >= 0 && y < vis_h;
    if (!visible) visible = smac_iso_tile_to_screen(w, &cam, viewer, tx, ty, ui->viewport_w, ui->viewport_h, &x, &y) == 0 &&
                            x >= 0 && x < (int32_t)ui->viewport_w && y >= 0 && y < vis_h;
    if (!visible) return 0;
    smac_ui_record_move_fx(ui, unit_id, fx, fy, tx, ty);
    ui->anim_duration_ms = 90;
    ++ui->ai_move_anims_this_turn;
    return 1;
}

int smac_ui_step_ai_turn(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt) {
    if (!ui || !w) return -1;
    if (!ui->ai_turn_pending) return 0;

    if (w->victory_type && !w->game_continued) goto finish;
    if (ui->ai_move_anim_enabled && ui->anim_unit_id != 0) return 1;
    ai_fx_context ctx = {ui, w};
    smac_ai_unit_move_cb move_cb = (ui->ai_move_anim_enabled && ui->cam_smooth_enabled &&
        ui->screen == SMAC_UI_SCREEN_MAP && ui->viewer_faction > 0 &&
        ui->ai_move_anims_this_turn < 12u) ? ai_move_fx_cb : NULL;
    if (ui->ai_native_pending) {
        (void)status(ui, "AI Turn: Planet...");
        int src = smac_world_ai_step_slice(w, &ui->ai_slice, 1, 8u, move_cb, &ctx, NULL);
        if (src < 0) goto finish;
        if (src == 0) { ui->ai_native_pending = 0; ui->ai_move_anims_this_turn = 0; }
    } else if (!live_human(w, w->active_faction)) {
        if (ui->ai_turn_steps >= SMAC_SIM_MAX_FACTIONS) goto finish;
        unsigned f = w->active_faction;
        if (!f || f >= SMAC_SIM_MAX_FACTIONS || !w->factions[f].active ||
            w->factions[f].eliminated) goto finish;
        const char *name = w->factions[f].formal_name;
        snprintf(ui->status_msg, sizeof ui->status_msg, "AI Turn: %.48s...",
                 name[0] ? name : "Faction");
        uint32_t prev_turn = w->turn;
        int src = smac_world_ai_step_slice(w, &ui->ai_slice, 0, 8u, move_cb, &ctx, NULL);
        if (src < 0) goto finish;
        if (src == 0) {
            ++ui->ai_turn_steps;
            ui->ai_move_anims_this_turn = 0;
            if (w->victory_type && !w->game_continued) goto finish;
            if (smac_world_end_turn(w) != 0) goto finish;
            if (w->turn != prev_turn) ui->ai_native_pending = 1;
        }
    }
    if (!(w->victory_type && !w->game_continued) &&
        (ui->ai_native_pending || (!live_human(w, w->active_faction) &&
                                   ui->ai_turn_steps < SMAC_SIM_MAX_FACTIONS))) return 1;

finish:
    smac_ai_turn_slice_reset(&ui->ai_slice);
    ui->ai_move_anims_this_turn = 0;
    ui->ai_turn_pending = ui->ai_native_pending = 0;
    ui->ai_turn_steps = 0;
    ui->ai_turn_seats = NULL;
    ui->status_msg[0] = '\0';
    (void)finish_ai_handover(ui, w, seats_opt);
    return 1;
}

int smac_ui_end_turn_and_advance(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt) {
    if (!ui) return -1;
    ui->confirm_end_turn = 0;
    if (!w) return -1;
    uint32_t prev_turn = w->turn;
    if (smac_world_end_turn(w) != 0) return -1;
    if (ui->prefs.autosave_turn && ui->save_path[0] != '\0')
        (void)smac_ui_do_save(ui, w);
    if (ui->prefs.autosave_turn && ui->save_dir[0] != '\0') {
        char old_path[sizeof ui->save_path], old_msg[sizeof ui->status_msg];
        memcpy(old_path, ui->save_path, sizeof old_path);
        memcpy(old_msg, ui->status_msg, sizeof old_msg);
        ui->autosave_slot = (uint8_t)((ui->autosave_slot % 3u) + 1u);
        if (snprintf(ui->save_path, sizeof ui->save_path, "%s/autosave_%u.smacsim",
                     ui->save_dir, (unsigned)ui->autosave_slot) < (int)sizeof ui->save_path) {
            (void)smac_ui_do_save(ui, w);
        }
        memcpy(ui->save_path, old_path, sizeof ui->save_path);
        memcpy(ui->status_msg, old_msg, sizeof ui->status_msg);
    }
    if (ui->async_ai_turns && (!w->victory_type || w->game_continued)) {
        int need_native = w->turn != prev_turn;
        int need_ai = !live_human(w, w->active_faction);
        if (need_native || need_ai) {
            /* Active player 0 = neutral mode (smac_seats_authoritative returns 1 for all devices);
             * bumping epoch drops stale pre-turn events while the ai_turn_pending allowlist permits camera-only input. */
            if (seats_opt) smac_seats_set_active(seats_opt, 0);
            ui->ai_turn_seats = seats_opt;
            ui->ai_turn_pending = 1;
            smac_ai_turn_slice_reset(&ui->ai_slice);
            ui->ai_move_anims_this_turn = 0;
            ui->ai_turn_steps = 0;
            ui->ai_native_pending = (uint8_t)need_native;
            (void)status(ui, need_native ? "AI Turn: Planet..." : "AI Turn: ...");
            return 0;
        }
    }
    if (w->turn != prev_turn && (!w->victory_type || w->game_continued)) {
        if (seats_opt) smac_seats_set_active(seats_opt, 0);
        (void)smac_world_ai_run_native_turn(w, NULL);
    }
    return smac_ui_advance_ai_and_handover(ui, w, seats_opt);
}

int smac_ui_request_end_turn(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt) {
    if (!ui || !w) return 0;
    if (ui->prefs.pause_end_turn && !ui->confirm_end_turn) {
        int has_moves = 0;
        for (size_t i = 0; i < w->unit_count; ++i) {
            const smac_sim_unit *u = &w->units[i];
            if (u->alive && u->faction_id == w->active_faction && u->moves_thirds > 0) {
                has_moves = 1;
                break;
            }
        }
        ui->confirm_end_turn = 1;
        ui->screen = SMAC_UI_SCREEN_MAP;
        return status(ui, has_moves ? "Units have moves - press End Turn again"
                                    : "End turn paused - press End Turn again");
    }
    ui->confirm_end_turn = 0;
    ui->screen = SMAC_UI_SCREEN_MAP;
    (void)smac_ui_end_turn_and_advance(ui, w, seats_opt);
    return 1;
}

static int open_base(smac_ui_state *ui, uint32_t id) {
    if (!id) return status(ui, "No base");
    ui->screen = SMAC_UI_SCREEN_BASE;
    ui->open_base_id = id;
    ui->base_focus_zone = ui->base_prod_cursor = ui->base_prod_scroll = 0;
    ui->base_action_idx = 0;
    ui->base_spec_slot = ui->base_sell_idx = 0;
    ui->base_radius_slot = 1;
    ui->base_confirm_sell = ui->base_confirm_staple = 0;
    return 1;
}
void smac_ui_open_base_screen(smac_ui_state *ui, uint32_t base_id) {
    (void)open_base(ui, base_id);
}
static int bar_action(smac_ui_state *ui, smac_world *w, smac_seats *seats, unsigned idx) {
    uint32_t uid = ui->selected_unit_id, bid;
    const smac_sim_unit *u = smac_ui_find_unit(w, uid);
    switch (idx) {
    case SMAC_UI_BAR_NEXT_UNIT:
        ui->confirm_end_turn = 0;
        smac_ui_select_next_unit(ui, w);
        break;
    case SMAC_UI_BAR_FOUND_BASE:
        ui->confirm_end_turn = 0;
        if (!uid) smac_world_find_unit_at(w, ui->cursor_x, ui->cursor_y, w->active_faction, &uid);
        if (smac_world_found_base(w, uid, NULL, &bid)) return status(ui, "Cannot found base");
        ui->selected_unit_id = 0;
        return status(ui, "Base founded");
    case SMAC_UI_BAR_OPEN_BASE: {
        ui->confirm_end_turn = 0;
        bid = friendly_base(w, ui->cursor_x, ui->cursor_y);
        if (!bid && u) bid = friendly_base(w, u->x, u->y);
        const smac_sim_base *b = bid ? NULL : first_base(w);
        return open_base(ui, b ? b->id : bid);
    }
    case SMAC_UI_BAR_END_TURN:
        return smac_ui_request_end_turn(ui, w, seats);
    case SMAC_UI_BAR_MENU:
        ui->screen = SMAC_UI_SCREEN_MENU;
        ui->menu_cursor = 0;
        ui->menu_confirm_retire = 0;
        break;
    }
    return 1;
}
static int activate_tile(smac_ui_state *ui, smac_world *w, smac_seats *seats, int32_t x, int32_t y) {
    ui->confirm_end_turn = 0;
    uint32_t id;
    const smac_sim_unit *u = smac_ui_find_unit(w, ui->selected_unit_id);
    for (smac_dir dir = SMAC_DIR_N; u && u->faction_id == w->active_faction && dir < SMAC_DIR_COUNT; ++dir) {
        int32_t nx, ny;
        if (smac_world_step(w, u->x, u->y, dir, &nx, &ny) || nx != x || ny != y) continue;
        if (smac_ui_open_probe(ui, w, u->id, x, y)) return 1;
        smac_combat_result combat = {0};
        int32_t fx = u->x, fy = u->y; uint32_t moved_id = u->id;
        const smac_sim_proto *mp = u->proto_id < w->proto_count ? &w->protos[u->proto_id] : NULL;
        int is_psi = mp && mp->is_psi_weapon;
        int native_attack = is_psi || u->faction_id == 0;
        const smac_sim_tile *dst = smac_world_tile_at_const(w, x, y);
        smac_combat_result odds;
        if (!native_attack && dst && (dst->items & SMAC_ITEM_UNIT) &&
            smac_world_combat_odds(w, moved_id, x, y, 0, &odds) == 0) {
            const smac_sim_unit *def = smac_ui_find_unit(w, odds.defender_id);
            native_attack = def && (!def->faction_id ||
                (def->proto_id < w->proto_count && w->protos[def->proto_id].is_psi_armor));
        }
        uint8_t weapon_kind = mp && (mp->offense >= 99 || strstr(mp->name, "Buster") ||
                                     strstr(mp->name, "Planet")) ? 4 :
                              is_psi || native_attack ? 3 :
                              mp && (mp->ability_flags & SMAC_ABIL_HEAVY_ARTILLERY) ? 2 :
                              mp && mp->offense >= 4 ? 1 : 0;
        if (!smac_world_move_unit(w, u->id, dir, &combat)) {
            ui->facing_unit_id = moved_id;
            ui->facing_fx = fx; ui->facing_fy = fy;
            ui->facing_tx = x; ui->facing_ty = y;
            ui->facing_pending = 1;
            if (combat.happened) {
                smac_ui_emit_audio_battle(ui);
                if (native_attack) smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_NATIVE_ATTACK);
                if (combat.attacker_hp_left <= 0 || combat.defender_hp_left <= 0)
                    smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_EXPLOSION);
                smac_ui_record_combat_fx_ex(ui, fx, fy, x, y, is_psi, weapon_kind,
                    combat.base_captured ? "BASE CAPTURED" :
                    !smac_ui_find_unit(w, moved_id) ? "UNIT LOST" : "COMBAT WON");
                if (ui->fx_banner[0]) smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_COMBAT_REPORT);
            } else {
                smac_ui_record_move_fx(ui, moved_id, fx, fy, x, y);
            }
            if (combat.pod_outcome != SMAC_POD_NONE)
                smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_POD_RECOVERED);
            if (w->victory_type && !w->game_continued) {
                smac_ui_enter_ending(ui, w, seats);
                return 1;
            }
            u = smac_ui_find_unit(w, ui->selected_unit_id);
            if (!u) ui->selected_unit_id = 0;
            smac_ui_center_on(ui, w, u ? u->x : x, u ? u->y : y);
            return status(ui, !u ? "Unit lost" : combat.base_captured ? "Base captured" :
                              combat.happened ? "Combat won" : "Unit moved");
        }
        smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_INVALID_CMD);
        if (u->moves_thirds > 0) return status(ui, "Move blocked");
        break;
    }
    if (!smac_world_find_unit_at(w, x, y, w->active_faction, &id) && id != ui->selected_unit_id) {
        ui->selected_unit_id = id;
        smac_ui_center_on(ui, w, x, y);
        return status(ui, "Unit selected");
    }
    if ((id = friendly_base(w, x, y))) return open_base(ui, id);
    ui->cursor_x = x;
    ui->cursor_y = y;
    smac_tile_yield yield;
    if (!smac_world_tile_visible(w, x, y, ui->viewer_faction))
        return status(ui, "Unexplored");
    if (!smac_world_tile_in_sight(w, x, y, ui->viewer_faction) ||
        smac_world_tile_yield(w, x, y, ui->viewer_faction, &yield))
        return status(ui, "Explored (fog)");
    snprintf(ui->status_msg, sizeof ui->status_msg, "Nutrients %" PRId32 "  Minerals %" PRId32
             "  Energy %" PRId32, yield.nutrients, yield.minerals, yield.energy);
    return 1;
}
static void pan(smac_iso_camera *cam, const smac_world *w, int32_t dx, int32_t dy) {
    if (!w->axis_x || !w->axis_y || !cam->tile_w || !cam->tile_h) return;
    int64_t px = (int64_t)cam->pan_px_x + dx, py = (int64_t)cam->pan_px_y + dy;
    int64_t sx = px / cam->tile_w, sy = py / cam->tile_h;
    int64_t new_x = cam->center_x + 2 * sx, target_y = cam->center_y + 2 * sy;
    int64_t max_y = (int64_t)w->axis_y - 1, tile_h = cam->tile_h;
    int64_t new_y = target_y < 0 ? 0 : target_y > max_y ? max_y : target_y;
    cam->pan_px_x = (int32_t)(px % cam->tile_w);
    cam->pan_px_y = (int32_t)(new_y == target_y ? py % tile_h :
                             py < -tile_h ? -tile_h : py > tile_h ? tile_h : py);
    if ((new_x + new_y) & 1) { ++new_x; cam->pan_px_x -= cam->tile_w / 2; }
    cam->center_x = smac_world_wrap_x(w, (int32_t)(new_x % w->axis_x));
    cam->center_y = (int32_t)new_y;
}
static void pan_float(smac_ui_state *ui, const smac_world *w, float dx, float dy,
                      int32_t *out_ix, int32_t *out_iy) {
    if (out_ix) *out_ix = 0;
    if (out_iy) *out_iy = 0;
    if (!ui || !w || !isfinite(dx) || !isfinite(dy)) return;
    ui->pan_rem_x += dx;
    ui->pan_rem_y += dy;
    int32_t ix = (int32_t)lroundf(ui->pan_rem_x);
    int32_t iy = (int32_t)lroundf(ui->pan_rem_y);
    ui->pan_rem_x -= (float)ix;
    ui->pan_rem_y -= (float)iy;
    if (ix || iy) {
        int32_t old_cx = ui->cam.center_x, old_cy = ui->cam.center_y;
        int32_t old_px = ui->cam.pan_px_x, old_py = ui->cam.pan_px_y;
        pan(&ui->cam, w, ix, iy);
        int32_t tw = ui->cam.tile_w ? ui->cam.tile_w : SMAC_ISO_DEFAULT_TILE_W;
        int32_t th = ui->cam.tile_h ? ui->cam.tile_h : SMAC_ISO_DEFAULT_TILE_H;
        int64_t adx = ((int64_t)ui->cam.center_x - old_cx) * (tw / 2) + ((int64_t)ui->cam.pan_px_x - old_px);
        int64_t ady = ((int64_t)ui->cam.center_y - old_cy) * (th / 2) + ((int64_t)ui->cam.pan_px_y - old_py);
        if (w->axis_x >= 2 && (w->axis_x % 2u) == 0u) {
            int64_t wrap_px = (int64_t)(w->axis_x / 2u) * tw;
            adx %= wrap_px;
            if (adx >= (wrap_px + 1) / 2) adx -= wrap_px;
            else if (adx < -(wrap_px / 2)) adx += wrap_px;
        }
        if (out_ix) *out_ix = (int32_t)adx;
        if (out_iy) *out_iy = (int32_t)ady;
    }
}
static int update_pointer_hover(smac_ui_state *ui, const smac_world *w, int32_t px, int32_t py) {
    int32_t hx = 0, hy = 0;
    int valid = 0;
    if (ui->cam_smooth_enabled && ui->screen == SMAC_UI_SCREEN_MAP && !ui->radial_open &&
        !ui->cheat_sheet_open && !ui->editor_paint_mode && !ui->ai_turn_pending) {
        smac_ui_layout lay;
        smac_ui_compute_layout_for_ui(ui, ui->viewport_w, ui->viewport_h, &lay);
        int32_t bx = px, by = py;
        smac_ui_unzoom_map_point(ui, &lay, ui->viewport_w, ui->viewport_h, px, py, &bx, &by);
        if (px >= 0 && px < (int32_t)ui->viewport_w && py >= 0 && py < (int32_t)ui->viewport_h &&
            bx >= 0 && bx < (int32_t)ui->viewport_w && by >= lay.top_bar.h && by < lay.bottom_bar.y &&
            !(!split_active(ui, ui->viewport_w) && ui->show_minimap && smac_ui_rect_contains(&lay.minimap, bx, by))) {
            smac_iso_camera cam;
            unsigned pick_vw = ui->viewport_w;
            if (split_active(ui, ui->viewport_w))
                pick_vw /= 2u;
            smac_ui_display_camera(ui, &lay, ui->viewport_w, ui->viewport_h, &cam);
            if (bx < (int32_t)pick_vw)
                valid = smac_iso_pick_tile(w, &cam, ui->viewer_faction, pick_vw, ui->viewport_h, bx, by, &hx, &hy) == 0;
        }
    }
    int changed = valid != ui->hover_valid || (valid && (hx != ui->hover_x || hy != ui->hover_y));
    ui->hover_valid = (uint8_t)valid;
    if (valid) { ui->hover_x = hx; ui->hover_y = hy; }
    return changed;
}
int smac_ui_tick_camera(smac_ui_state *ui, const smac_world *w) {
    /* Redraw when the last interpolated pan step expires. */
    int dirty = ui->cam_pan_step_x != 0 || ui->cam_pan_step_y != 0;
    ui->cam_pan_step_x = ui->cam_pan_step_y = 0;
    ui->cam_zoom_prev_tw = ui->cam_zoom_tw;
    ui->cam_glide_prev_x = ui->cam_glide_x;
    ui->cam_glide_prev_y = ui->cam_glide_y;
    if (!ui->cam_smooth_enabled) {
        ui->cam_zoom_tw = ui->cam_zoom_prev_tw = 0.0f;
        ui->cam_zoom_base_tw = 0u;
        ui->pan_rem_x = ui->pan_rem_y = 0.0f;
        ui->disp_glide_px_x = ui->disp_glide_px_y = 0;
        return 0;
    }
    if (ui->screen != SMAC_UI_SCREEN_MAP || ui->radial_open || ui->cheat_sheet_open) {
        ui->cam_vel_x = ui->cam_vel_y = 0.0f;
        return 0;
    }

    if (ui->cam_zoom_tw > 0.0f) {
        float target = (float)(ui->cam.tile_w ? ui->cam.tile_w : SMAC_ISO_DEFAULT_TILE_W);
        ui->cam_zoom_tw += (target - ui->cam_zoom_tw) * 0.38f;
        if (fabsf(ui->cam_zoom_tw - target) < 1.0f) {
            ui->cam_zoom_tw = 0.0f;
            ui->cam_zoom_base_tw = 0u;
            dirty = 1;
        } else if (!smac_ui_gpu_zoom_params(ui, NULL, ui->viewport_w, ui->viewport_h, 1.0f, NULL, NULL, NULL, NULL, NULL, NULL)) {
            dirty = 1;
        }
    }
    if (ui->cam_glide_x != 0.0f || ui->cam_glide_y != 0.0f) {
        ui->cam_glide_x *= 0.76f;
        ui->cam_glide_y *= 0.76f;
        if (fabsf(ui->cam_glide_x) < 0.25f) ui->cam_glide_x = 0.0f;
        if (fabsf(ui->cam_glide_y) < 0.25f) ui->cam_glide_y = 0.0f;
        dirty = 1;
    }
    if (ui->cam_glide_x == 0.0f && ui->cam_glide_y == 0.0f &&
        ui->cam_glide_prev_x == 0.0f && ui->cam_glide_prev_y == 0.0f)
        ui->disp_glide_px_x = ui->disp_glide_px_y = 0;
    if (ui->cam_vel_x != 0.0f || ui->cam_vel_y != 0.0f) {
        int32_t ix = 0, iy = 0;
        pan_float(ui, w, ui->cam_vel_x, ui->cam_vel_y, &ix, &iy);
        ui->cam_pan_step_x = ix;
        ui->cam_pan_step_y = iy;
        ui->cam_vel_x *= 0.80f;
        ui->cam_vel_y *= 0.80f;
        if (fabsf(ui->cam_vel_x) < 0.25f) ui->cam_vel_x = 0.0f;
        if (fabsf(ui->cam_vel_y) < 0.25f) ui->cam_vel_y = 0.0f;
        dirty = 1;
    }
    if ((dirty || ui->cam_zoom_tw > 0.0f) && ui->cursor_from_pointer)
        dirty |= update_pointer_hover(ui, w, ui->pointer_x, ui->pointer_y);
    return dirty;
}
static void emit_setup_faction_audio(smac_ui_state *ui, const smac_rules *rules, uint8_t slot)
{
    smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_BUTTON_CHANGE);
    uint8_t faction = ui->setup_roster[slot];
    if (!rules || !rules->factions || faction >= rules->faction_count) return;
    const char *stem = rules->factions[faction].file_stem;
    if (stem[0]) {
        char path[sizeof(ui->audio_evts[0].path)];
        snprintf(path, sizeof(path), "voices/%s.mp3", stem);
        smac_ui_emit_audio_speech(ui, path, 1);
    }
}

static void cycle_setup_roster(smac_ui_state *ui, const smac_rules *r, int dir)
{
    if (!ui || !r || !r->faction_count) return;
    uint8_t slot = ui->setup_faction_idx < 7 ? ui->setup_faction_idx : 0;
    size_t n = r->faction_count;
    size_t cand = (ui->setup_roster[slot] + n + (dir < 0 ? n - 1 : 1)) % n;
    for (size_t i = 0; i < n; ++i) {
        int taken = 0;
        for (int j = 0; j < 7 && j < (int)n; ++j) {
            if (j != slot && ui->setup_roster[j] == cand) { taken = 1; break; }
        }
        if (!taken) {
            if (ui->setup_roster[slot] != cand) {
                ui->setup_roster[slot] = (uint8_t)cand;
                emit_setup_faction_audio(ui, r, slot);
            }
            return;
        }
        cand = (cand + n + (dir < 0 ? n - 1 : 1)) % n;
    }
}
static int launch_setup(smac_ui_state *ui, smac_world *w, smac_seats *seats)
{
    if (!w->rules || ui->setup_faction_idx >= SMAC_UI_SETUP_FACTION_COUNT ||
        ui->setup_roster[ui->setup_faction_idx] >= w->rules->faction_count)
        return status(ui, "Faction unavailable");
    smac_world_gen_opts opts = {.world_size_idx = ui->setup_world_size,
        .difficulty = ui->setup_difficulty, .ocean_level = 1, .erosion_level = 1,
        .cloud_cover = 1, .native_life = 1, .game_rules = SMAC_RULE_DEFAULT_VICTORY};
    opts.has_faction_roster = (w->rules->faction_count >= 7) ? 1 : 0;
    for (int i = 0; i < 7; ++i) {
        opts.faction_roster[i] = (ui->setup_roster[i] < w->rules->faction_count)
            ? ui->setup_roster[i] : (uint8_t)(i % w->rules->faction_count);
    }
    if (opts.has_faction_roster) {
        for (int i = 0; i < 7; ++i) {
            for (int j = 0; j < i; ++j) {
                if (opts.faction_roster[i] == opts.faction_roster[j]) {
                    for (uint8_t k = 0; k < w->rules->faction_count; ++k) {
                        int used = 0;
                        for (int m = 0; m < 7; ++m) {
                            if (m != i && opts.faction_roster[m] == k) { used = 1; break; }
                        }
                        if (!used) { opts.faction_roster[i] = k; break; }
                    }
                }
            }
        }
    }
    uint8_t humans = (uint8_t)(1u << (ui->setup_faction_idx + 1));
    if (smac_world_init_generated(w, w->rules, &opts, w->rng.s[0], humans) != 0)
        return status(ui, "World generation failed");
    w->smart_ai = ui->prefs.smart_ai ? 1u : 0u;
    w->bugfix_rules = ui->prefs.bugfix_rules ? 1u : 0u;
    free(ui->checkpoint_buf);
    ui->checkpoint_buf = NULL;
    ui->checkpoint_len = 0;
    smac_ui_scrub_drafts(ui);
    ui->viewer_faction = ui->pending_faction = 0;
    ui->selected_unit_id = ui->open_base_id = 0;
    ui->bar_focus = ui->editor_paint_mode = 0;
    ui->cursor_from_pointer = 0;
    ui->pointer_device = -1;
    clear_smooth_state(ui);
    (void)smac_ui_advance_ai_and_handover(ui, w, seats);
    return 1;
}

static int title_action(smac_ui_state *ui, smac_world *w, smac_seats *seats)
{
    switch (ui->title_cursor) {
    case 0: return launch_setup(ui, w, seats);
    case 1:
        ui->screen = SMAC_UI_SCREEN_SETUP;
        ui->setup_focus_zone = ui->setup_btn_idx = 0;
        return 1;
    case 2: return smac_ui_do_load(ui, w, seats);
    case 3: smac_ui_open_hotseat(ui, seats); return 1;
    case 4: ui->quit_requested = 1; return 1;
    default: return 0;
    }
}

static void adjust_setup(smac_ui_state *ui, int dir)
{
    uint8_t *value = ui->setup_focus_zone == 0 ? &ui->setup_faction_idx
        : ui->setup_focus_zone == 1 ? &ui->setup_world_size
        : ui->setup_focus_zone == 2 ? &ui->setup_difficulty : &ui->setup_btn_idx;
    int count = ui->setup_focus_zone == 0 ? SMAC_UI_SETUP_FACTION_COUNT
        : ui->setup_focus_zone == 1 ? 5
        : ui->setup_focus_zone == 2 ? SMAC_RULES_DIFF_LEVELS : SMAC_UI_SETUP_BTN_COUNT;
    *value = (uint8_t)((*value + count + dir) % count);
}

static int handle_title_setup_event(smac_ui_state *ui, smac_world *w, smac_seats *seats,
                                    const smac_ui_layout *lay, const smac_input_event *ev)
{
    int title = ui->screen == SMAC_UI_SCREEN_TITLE;
    int back = ev->cmd == SMAC_CMD_CURSOR_UP || ev->cmd == SMAC_CMD_CURSOR_LEFT;
    switch (ev->cmd) {
    case SMAC_CMD_CANCEL: case SMAC_CMD_NAV_BACK: case SMAC_CMD_MENU:
        if (title) ui->title_cursor = SMAC_UI_TITLE_BTN_COUNT - 1;
        else ui->screen = SMAC_UI_SCREEN_TITLE;
        return 1;
    case SMAC_CMD_CONTEXT:
        ui->cursor_from_pointer = 0;
        if (title) ui->title_cursor = (ui->title_cursor + 1) % SMAC_UI_TITLE_BTN_COUNT;
        else ui->setup_focus_zone = (ui->setup_focus_zone + 1) % 4;
        return 1;
    case SMAC_CMD_CURSOR_UP: case SMAC_CMD_CURSOR_DOWN:
    case SMAC_CMD_CURSOR_LEFT: case SMAC_CMD_CURSOR_RIGHT:
        ui->cursor_from_pointer = 0;
        if (title)
            ui->title_cursor = (ui->title_cursor + (back ? SMAC_UI_TITLE_BTN_COUNT - 1 : 1))
                               % SMAC_UI_TITLE_BTN_COUNT;
        else if (ev->cmd == SMAC_CMD_CURSOR_UP || ev->cmd == SMAC_CMD_CURSOR_DOWN)
            ui->setup_focus_zone = (ui->setup_focus_zone + (back ? 3 : 1)) % 4;
        else {
            uint8_t prev = ui->setup_faction_idx;
            adjust_setup(ui, back ? -1 : 1);
            if (ui->setup_faction_idx != prev)
                emit_setup_faction_audio(ui, w->rules, ui->setup_faction_idx);
        }
        return 1;
    case SMAC_CMD_ZOOM_IN: case SMAC_CMD_ZOOM_OUT:
        if (!title) {
            cycle_setup_roster(ui, w->rules, ev->cmd == SMAC_CMD_ZOOM_IN ? 1 : -1);
            return 1;
        }
        return 0;
    case SMAC_CMD_SELECT:
        if (ui->cursor_from_pointer) {
            int32_t x = (int32_t)ev->x, y = (int32_t)ev->y;
            if (title) {
                for (uint8_t i = 0; i < SMAC_UI_TITLE_BTN_COUNT; ++i) {
                    if (!smac_ui_rect_contains(&lay->title_buttons[i], x, y)) continue;
                    ui->title_cursor = i;
                    return title_action(ui, w, seats);
                }
            } else {
                for (uint8_t i = 0; i < SMAC_UI_SETUP_FACTION_COUNT; ++i) {
                    if (!smac_ui_rect_contains(&lay->setup_faction_cards[i], x, y)) continue;
                    if (ui->setup_focus_zone == 0 && ui->setup_faction_idx == i &&
                        w->rules && w->rules->faction_count > 7) {
                        cycle_setup_roster(ui, w->rules, 1);
                    } else {
                        ui->setup_focus_zone = 0;
                        uint8_t prev = ui->setup_faction_idx;
                        ui->setup_faction_idx = i;
                        if (i != prev) emit_setup_faction_audio(ui, w->rules, i);
                    }
                    return 1;
                }
                const smac_ui_rect *arrows[] = {&lay->setup_world_prev, &lay->setup_world_next,
                    &lay->setup_difficulty_prev, &lay->setup_difficulty_next};
                for (unsigned i = 0; i < 4; ++i) {
                    if (!smac_ui_rect_contains(arrows[i], x, y)) continue;
                    ui->setup_focus_zone = (uint8_t)(1 + i / 2);
                    adjust_setup(ui, (i & 1) ? 1 : -1);
                    return 1;
                }
                for (uint8_t i = 0; i < SMAC_UI_SETUP_BTN_COUNT; ++i) {
                    if (!smac_ui_rect_contains(&lay->setup_btns[i], x, y)) continue;
                    ui->setup_focus_zone = 3;
                    ui->setup_btn_idx = i;
                    if (!i) return launch_setup(ui, w, seats);
                    ui->screen = SMAC_UI_SCREEN_TITLE;
                    return 1;
                }
            }
            return 0;
        }
        if (title) return title_action(ui, w, seats);
        if (ui->setup_focus_zone < 3) {
            ui->setup_focus_zone = (ui->setup_focus_zone + 1) % 4;
            return 1;
        }
        if (!ui->setup_btn_idx) return launch_setup(ui, w, seats);
        ui->screen = SMAC_UI_SCREEN_TITLE;
        return 1;
    default: return 0;
    }
}

static int ci_contains(const char *s, const char *sub) {
    if (!s || !sub) return 0;
    size_t sub_len = strlen(sub);
    if (!sub_len) return 1;
    for (; *s; s++) {
        size_t i = 0;
        for (; i < sub_len && s[i]; i++) {
            char c1 = s[i], c2 = sub[i];
            if (c1 >= 'A' && c1 <= 'Z') c1 = (char)(c1 + ('a' - 'A'));
            if (c2 >= 'A' && c2 <= 'Z') c2 = (char)(c2 + ('a' - 'A'));
            if (c1 != c2) break;
        }
        if (i == sub_len) return 1;
    }
    return 0;
}

static int apply_radial_order(smac_ui_state *ui, smac_world *w) {
    uint32_t uid = ui->selected_unit_id;
    if (!uid) {
        if (ui->radial_cursor % 8u == 1) smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_INVALID_CMD);
        return status(ui, "No selected unit");
    }
    switch (ui->radial_cursor % 8u) {
    case 0:
        smac_ui_select_next_unit(ui, w);
        return 1;
    case 1: {
        int failed = smac_world_set_unit_order(w, uid, SMAC_ORDER_HOLD);
        smac_ui_emit_audio_cue(ui, failed ? SMAC_UI_CUE_INVALID_CMD : SMAC_UI_CUE_NEW_ORDERS);
        return status(ui, failed ? "Order failed" : "Hold");
    }
    case 2:
        return smac_world_ai_automate_unit(w, uid) ? status(ui, "Cannot automate") : status(ui, "Automated");
    case 3:
    case 4:
    case 5:
        if (w->rules && w->rules->terrain) {
            uint8_t slot_idx = (uint8_t)(ui->radial_cursor % 8u);
            const char *target_sub = slot_idx == 3 ? "road" : (slot_idx == 4 ? "farm" : "mine");
            const char *alt_sub = slot_idx == 4 ? "kelp" : NULL;
            for (uint32_t slot = 0; slot < w->rules->terrain_count; slot++) {
                const char *name = w->rules->terrain[slot].name;
                const char *sea_name = w->rules->terrain[slot].sea_name;
                int match = (name && (ci_contains(name, target_sub) || (alt_sub && ci_contains(name, alt_sub)))) ||
                            (sea_name && (ci_contains(sea_name, target_sub) || (alt_sub && ci_contains(sea_name, alt_sub))));
                if (match && smac_world_can_terraform(w, uid, (uint8_t)slot)) {
                    return smac_world_start_terraform(w, uid, (uint8_t)slot) == 0 ? status(ui, "Terraforming started") : status(ui, "Cannot terraform");
                }
            }
        }
        return status(ui, "Cannot terraform");
    case 6: {
        uint32_t bid = 0;
        if (!smac_world_found_base(w, uid, NULL, &bid)) {
            ui->selected_unit_id = 0;
            return status(ui, "Base founded");
        }
        return status(ui, "Cannot found base");
    }
    case 7:
        if (!smac_world_disband_unit(w, uid)) {
            ui->selected_unit_id = 0;
            return status(ui, "Unit disbanded");
        }
        return status(ui, "Cannot disband");
    default:
        return 0;
    }
}

static int handle_active_screen_event(smac_ui_state *ui, smac_world *w, smac_seats *seats,
                                      const smac_input_event *ev, const smac_device *dev) {
    if (ui->screen != SMAC_UI_SCREEN_MAP || (ev->cmd != SMAC_CMD_CURSOR && ev->device != ui->pointer_device) ||
        (ev->cmd >= SMAC_CMD_CURSOR_UP && ev->cmd <= SMAC_CMD_CURSOR_RIGHT)) ui->hover_valid = 0;
    if (ev->cmd == SMAC_CMD_CURSOR || (dev && dev->kind == SMAC_DEV_TOUCH &&
        (ev->cmd == SMAC_CMD_SELECT || ev->cmd == SMAC_CMD_CONTEXT))) {
        ui->pointer_x = (int32_t)ev->x; ui->pointer_y = (int32_t)ev->y;
        ui->cursor_from_pointer = 1;
        ui->pointer_device = ev->device;
        if (ev->cmd == SMAC_CMD_CURSOR)
            return update_pointer_hover(ui, w, (int32_t)ev->x, (int32_t)ev->y);
    } else if (ev->device != ui->pointer_device) {
        ui->cursor_from_pointer = 0;
        ui->pointer_device = -1;
    }
    smac_ui_layout lay;
    smac_ui_compute_layout_for_ui(ui, ui->viewport_w, ui->viewport_h, &lay);
    if (ui->screen == SMAC_UI_SCREEN_ENDING)
        return smac_ui_handle_ending_event(ui, w, seats, &lay, ev);
    if (ui->screen == SMAC_UI_SCREEN_TITLE || ui->screen == SMAC_UI_SCREEN_SETUP)
        return handle_title_setup_event(ui, w, seats, &lay, ev);
    if (ui->screen == SMAC_UI_SCREEN_MODS) return smac_ui_handle_mods_event(ui, w, seats, &lay, ev);
    if (ui->screen == SMAC_UI_SCREEN_MULTIPLAYER) return smac_ui_handle_multiplayer_event(ui, w, seats, &lay, ev);
    if (!ui->ai_turn_pending && !live_human(w, w->active_faction)) return 0;
    if (ui->screen == SMAC_UI_SCREEN_BASE) return smac_ui_handle_base_event(ui, w, &lay, ev);
    if (ui->screen == SMAC_UI_SCREEN_MENU) return smac_ui_handle_menu_event(ui, w, seats, &lay, ev);
    if (ui->screen == SMAC_UI_SCREEN_SOCIO) return smac_ui_handle_socio_event(ui, w, &lay, ev);
    if (ui->screen == SMAC_UI_SCREEN_WORKSHOP) return smac_ui_handle_workshop_event(ui, w, &lay, ev);
    if (ui->screen == SMAC_UI_SCREEN_DIPLO)
        return smac_ui_handle_diplo_event(ui, w, seats, &lay, ev);
    if (ui->screen == SMAC_UI_SCREEN_COUNCIL)
        return smac_ui_handle_council_event(ui, w, seats, &lay, ev);
    if (ui->screen == SMAC_UI_SCREEN_ORDERS)
        return smac_ui_handle_orders_event(ui, w, seats, &lay, ev);
    if (ui->screen == SMAC_UI_SCREEN_PROBE)
        return smac_ui_handle_probe_event(ui, w, seats, &lay, ev);
    if (ui->screen == SMAC_UI_SCREEN_RESEARCH)
        return smac_ui_handle_research_event(ui, w, &lay, ev);
    if (ui->screen == SMAC_UI_SCREEN_DATALINKS)
        return smac_ui_handle_datalinks_event(ui, w, &lay, ev);
    if (ui->screen == SMAC_UI_SCREEN_REPORTS)
        return smac_ui_handle_reports_event(ui, w, &lay, ev);
    if (ui->screen == SMAC_UI_SCREEN_PREFS) {
        uint8_t prev_sa = ui->prefs.smart_ai, prev_bf = ui->prefs.bugfix_rules;
        int rc = smac_ui_handle_prefs_event(ui, &lay, ev);
        if (w && (ui->prefs.smart_ai != prev_sa || ui->prefs.bugfix_rules != prev_bf)) {
            w->smart_ai = ui->prefs.smart_ai ? 1u : 0u;
            w->bugfix_rules = ui->prefs.bugfix_rules ? 1u : 0u;
        }
        return rc;
    }
    if (ui->screen == SMAC_UI_SCREEN_TEXT_ENTRY)
        return smac_ui_handle_text_entry_event(ui, w, seats, &lay, ev);
    if (ui->screen == SMAC_UI_SCREEN_FILES)
        return smac_ui_handle_files_event(ui, w, seats, &lay, ev);
    if (ui->screen == SMAC_UI_SCREEN_HOTSEAT)
        return smac_ui_handle_hotseat_event(ui, w, seats, &lay, ev);
    if (ui->screen == SMAC_UI_SCREEN_EDITOR)
        return smac_ui_handle_editor_event(ui, w, seats, &lay, ev);
    if (ui->screen == SMAC_UI_SCREEN_MAP && ui->editor_paint_mode)
        return smac_ui_handle_editor_map_event(ui, w, seats, &lay, ev);
    if (ui->cheat_sheet_open && (ev->cmd == SMAC_CMD_CANCEL || ev->cmd == SMAC_CMD_NAV_BACK)) {
        ui->cheat_sheet_open = 0;
        return 1;
    }
    if (ui->radial_open) {
        if (ev->cmd == SMAC_CMD_CURSOR_UP || ev->cmd == SMAC_CMD_CURSOR_LEFT) {
            ui->radial_cursor = (uint8_t)((ui->radial_cursor + 7u) % 8u);
            return 1;
        }
        if (ev->cmd == SMAC_CMD_CURSOR_DOWN || ev->cmd == SMAC_CMD_CURSOR_RIGHT) {
            ui->radial_cursor = (uint8_t)((ui->radial_cursor + 1u) % 8u);
            return 1;
        }
        if (ev->cmd == SMAC_CMD_SELECT) {
            ui->radial_open = 0;
            return apply_radial_order(ui, w);
        }
        if (ev->cmd == SMAC_CMD_CANCEL || ev->cmd == SMAC_CMD_NAV_BACK || ev->cmd == SMAC_CMD_MENU) {
            ui->radial_open = 0;
            return 1;
        }
    }
    switch (ev->cmd) {
    case SMAC_CMD_MENU: return bar_action(ui, w, seats, SMAC_UI_BAR_MENU);
    case SMAC_CMD_MAP_TOGGLE: ui->show_minimap = !ui->show_minimap; return 1;
    case SMAC_CMD_CANCEL: case SMAC_CMD_NAV_BACK:
        if (ui->confirm_end_turn) {
            ui->confirm_end_turn = 0;
            return status(ui, "End turn cancelled");
        }
        if (ui->bar_focus) { ui->bar_focus = 0; return 1; }
        if (ui->selected_unit_id) { ui->selected_unit_id = 0; return 1; }
        return 0;
    case SMAC_CMD_PAN:
        pan_float(ui, w, ev->dx, ev->dy, NULL, NULL);
        if (ui->cam_smooth_enabled) {
            float tvx = ev->dx * 0.5f;
            float tvy = ev->dy * 0.5f;
            float vx = ui->cam_vel_x * 0.45f + tvx * 0.55f;
            float vy = ui->cam_vel_y * 0.45f + tvy * 0.55f;
            if (!isfinite(vx) || !isfinite(vy)) {
                vx = vy = 0.0f;
            } else {
                float mag = hypotf(vx, vy);
                if (mag > 32.0f) {
                    vx *= 32.0f / mag;
                    vy *= 32.0f / mag;
                }
            }
            ui->cam_vel_x = vx;
            ui->cam_vel_y = vy;
        }
        return 1;
    case SMAC_CMD_ZOOM: case SMAC_CMD_ZOOM_IN: case SMAC_CMD_ZOOM_OUT: {
        int32_t old_tw = ui->cam.tile_w ? ui->cam.tile_w : SMAC_ISO_DEFAULT_TILE_W;
        int32_t old_th = ui->cam.tile_h ? ui->cam.tile_h : SMAC_ISO_DEFAULT_TILE_H;
        smac_iso_camera prev_disp_cam = {0};
        int32_t anchor_bx = 0, anchor_by = 0;
        int was_gpu_zoom = smac_ui_gpu_zoom_params(ui, &lay, ui->viewport_w, ui->viewport_h,
                                                   ui->render_alpha, NULL, NULL, NULL, NULL, NULL, NULL);
        if (was_gpu_zoom && ui->viewport_w > 0 && ui->viewport_h > 0 &&
            isfinite(ev->x) && isfinite(ev->y) && ev->x >= 0.0f && ev->x < (float)ui->viewport_w &&
            ev->y >= 0.0f && ev->y < (float)ui->viewport_h) {
            smac_ui_display_camera(ui, &lay, ui->viewport_w, ui->viewport_h, &prev_disp_cam);
            smac_ui_unzoom_map_point(ui, &lay, ui->viewport_w, ui->viewport_h,
                                     (int32_t)ev->x, (int32_t)ev->y, &anchor_bx, &anchor_by);
        } else was_gpu_zoom = 0;
        float width = ui->cam.tile_w;
        if (ev->cmd == SMAC_CMD_ZOOM) {
            width *= ev->zoom;
            int q = !(width >= 40.0f) ? 40 : width >= 128.0f ? 128 : (int)lroundf(width / 4.0f) * 4;
            static const int presets[] = {40, 60, 80, 104, 128};
            int nearest = 0;
            for (int i = 1; i < 5; ++i)
                if (abs(q - presets[i]) < abs(q - presets[nearest])) nearest = i;
            ui->cam.tile_w = (uint16_t)q;
            ui->cam.tile_h = (uint16_t)(q / 2);
            ui->cam.elev_px = (uint16_t)(q / 8);
            ui->cam.zoom_step = (uint8_t)nearest;
        } else {
            int step = (int)ui->cam.zoom_step + (ev->cmd == SMAC_CMD_ZOOM_IN ? 1 : -1);
            if (step < 0) step = 0;
            if (step > 4) step = 4;
            smac_ui_set_zoom_step(&ui->cam, (uint8_t)step);
        }
        if (ui->cam_smooth_enabled && ui->cam.tile_w != old_tw) {
            if (ui->gpu_zoom_preview && !ui->editor_paint_mode && lay.has_console && lay.top_bar.h == 0 && lay.console_panel.y > 0) {
                uint16_t base = (uint16_t)(old_tw < ui->cam.tile_w ? old_tw : ui->cam.tile_w);
                if (ui->cam_zoom_base_tw >= 40u && ui->cam_zoom_base_tw < base)
                    base = ui->cam_zoom_base_tw;
                ui->cam_zoom_base_tw = base;
            } else {
                ui->cam_zoom_base_tw = 0u;
            }
            ui->cam_zoom_tw = ui->cam_zoom_tw > 0.0f ? ui->cam_zoom_tw : (float)old_tw;
            ui->cam_zoom_prev_tw = ui->cam_zoom_tw;
            ui->cam_zoom_anchor_x = ev->x;
            ui->cam_zoom_anchor_y = ev->y;
        }
        if (ui->cam_smooth_enabled && ui->cam.tile_w != old_tw && ui->viewport_w > 0 && ui->viewport_h > 0) {
            int32_t vis_h = (lay.has_console && lay.bottom_bar.y > 0)
                               ? lay.bottom_bar.y : (int32_t)ui->viewport_h;
            float vx = 0.0f, vy = 0.0f;
            if (isfinite(ev->x) && isfinite(ev->y) && ev->x >= 0.0f && ev->x < (float)ui->viewport_w &&
                ev->y >= 0.0f && ev->y < (float)ui->viewport_h) {
                vx = ev->x - (float)(ui->viewport_w / 2u);
                vy = ev->y - (float)(vis_h / 2);
            }
            float dx, dy;
            if (was_gpu_zoom && prev_disp_cam.tile_w > 0 && prev_disp_cam.tile_h > 0) {
                float disp_pan_x = (float)prev_disp_cam.pan_px_x - (float)ui->disp_glide_px_x * ((float)prev_disp_cam.tile_w / (float)old_tw);
                float disp_pan_y = (float)prev_disp_cam.pan_px_y - (float)ui->disp_glide_px_y * ((float)prev_disp_cam.tile_h / (float)old_th);
                float bvx = (float)anchor_bx - (float)(ui->viewport_w / 2u);
                float bvy = (float)anchor_by - (float)(vis_h / 2);
                float new_pan_x = (bvx + disp_pan_x) * ((float)ui->cam.tile_w / (float)prev_disp_cam.tile_w) - vx;
                float new_pan_y = (bvy + disp_pan_y) * ((float)ui->cam.tile_h / (float)prev_disp_cam.tile_h) - vy;
                dx = new_pan_x - (float)ui->cam.pan_px_x;
                dy = new_pan_y - (float)ui->cam.pan_px_y;
            } else {
                dx = (vx + ui->cam.pan_px_x) * ((float)ui->cam.tile_w / old_tw - 1.0f);
                dy = (vy + ui->cam.pan_px_y) * ((float)ui->cam.tile_h / old_th - 1.0f);
            }
            pan(&ui->cam, w, (int32_t)lroundf(dx), (int32_t)lroundf(dy));
        }
        return 1;
    }
    case SMAC_CMD_CONTEXT:
        ui->cursor_from_pointer = 0;
        ui->pointer_device = -1;
        ui->bar_focus = !ui->bar_focus;
        return 1;
    case SMAC_CMD_CURSOR_UP: case SMAC_CMD_CURSOR_DOWN:
    case SMAC_CMD_CURSOR_LEFT: case SMAC_CMD_CURSOR_RIGHT: {
        static const smac_dir dirs[] = {SMAC_DIR_NW, SMAC_DIR_SE, SMAC_DIR_SW, SMAC_DIR_NE};
        smac_dir dir = dirs[ev->cmd - SMAC_CMD_CURSOR_UP];
        ui->cursor_from_pointer = 0;
        ui->pointer_device = -1;
        if (ui->bar_focus) {
            int delta = dir == SMAC_DIR_NW || dir == SMAC_DIR_SW ? -1 : 1;
            ui->bar_index = (ui->bar_index + SMAC_UI_BAR_COUNT + delta) % SMAC_UI_BAR_COUNT;
        } else {
            int32_t x = ui->cursor_x, y = ui->cursor_y;
            smac_dir fallback = dir == SMAC_DIR_NW || dir == SMAC_DIR_SW ? SMAC_DIR_W : SMAC_DIR_E;
            if (smac_world_step(w, x, y, dir, &x, &y)) smac_world_step(w, x, y, fallback, &x, &y);
            smac_ui_center_on(ui, w, x, y);
        }
        return 1;
    }
    case SMAC_CMD_SELECT: {
        if (!ui->cursor_from_pointer)
            return ui->bar_focus ? bar_action(ui, w, seats, ui->bar_index) :
                   activate_tile(ui, w, seats, ui->cursor_x, ui->cursor_y);
        ui->pointer_x = (int32_t)ev->x;
        ui->pointer_y = (int32_t)ev->y;
        int32_t px = ui->pointer_x, py = ui->pointer_y, x, y;
        int32_t bx = px, by = py;
        smac_ui_unzoom_map_point(ui, &lay, ui->viewport_w, ui->viewport_h, px, py, &bx, &by);
        if (lay.has_console) {
            if (smac_ui_rect_contains(&lay.console_commlink_btn, px, py)) {
                ui->confirm_end_turn = 0;
                smac_ui_open_diplo(ui, w);
                return 1;
            }
            if (smac_ui_rect_contains(&lay.console_m_btn, px, py))
                return bar_action(ui, w, seats, SMAC_UI_BAR_MENU);
            if (smac_ui_rect_contains(&lay.console_i_btn, px, py)) {
                ui->confirm_end_turn = 0;
                smac_ui_open_datalinks(ui, w, 0, 0);
                return 1;
            }
            if (smac_ui_rect_contains(&lay.console_grid_btn, px, py)) {
                ui->confirm_end_turn = 0;
                ui->prefs.show_grid = !ui->prefs.show_grid;
                ui->cam.hide_grid = !ui->prefs.show_grid;
                return status(ui, ui->prefs.show_grid ? "Grid on" : "Grid off");
            }
            if (smac_ui_rect_contains(&lay.console_globe_btn, px, py)) {
                ui->confirm_end_turn = 0;
                ui->show_minimap = !ui->show_minimap;
                return 1;
            }
            for (unsigned k = 0; k < 6u; ++k) {
                if (!smac_ui_rect_contains(&lay.console_stack_cards[k], px, py)) continue;
                uint32_t tbid = friendly_base(w, ui->cursor_x, ui->cursor_y);
                const smac_sim_unit *stack[6] = {0};
                uint32_t scnt = 0;
                if (smac_world_tile_visible(w, ui->cursor_x, ui->cursor_y, ui->viewer_faction)) {
                    for (size_t ui_idx = 0; ui_idx < w->unit_count && scnt < 6u; ++ui_idx) {
                        const smac_sim_unit *su = &w->units[ui_idx];
                        if (su->alive && su->faction_id == ui->viewer_faction &&
                            su->x == ui->cursor_x && su->y == ui->cursor_y)
                            stack[scnt++] = su;
                    }
                }
                if (k == 0u) {
                    if (tbid || !scnt || stack[0]->id == ui->selected_unit_id)
                        return bar_action(ui, w, seats, SMAC_UI_BAR_OPEN_BASE);
                    ui->selected_unit_id = stack[0]->id;
                    return status(ui, "Unit selected");
                }
                uint32_t uidx = tbid ? (k - 1u) : k;
                if (uidx < scnt) {
                    const smac_sim_unit *su = stack[uidx];
                    const smac_sim_proto *sp = su->proto_id < w->proto_count ? &w->protos[su->proto_id] : NULL;
                    if (su->id != ui->selected_unit_id) {
                        ui->selected_unit_id = su->id;
                        return status(ui, "Unit selected");
                    }
                    if (k == 1u && !tbid && sp && sp->plan == 8)
                        return bar_action(ui, w, seats, SMAC_UI_BAR_FOUND_BASE);
                    return 1;
                }
                if (k == 1u && !tbid)
                    return bar_action(ui, w, seats, SMAC_UI_BAR_FOUND_BASE);
                return 0;
            }
        }
        for (unsigned i = 0; i < SMAC_UI_BAR_COUNT; ++i)
            if (smac_ui_rect_contains(&lay.bar_buttons[i], px, py)) return bar_action(ui, w, seats, i);
        if (!split_active(ui, ui->viewport_w) && ui->show_minimap && smac_ui_rect_contains(&lay.minimap, bx, by)) {
            int32_t width = lay.minimap.w - 2, height = lay.minimap.h - 2;
            uint32_t cols = w->axis_x / 2u, rows = w->axis_y;
            if (width > 0 && height > 0 && cols && rows) {
                int32_t mx = bx - (lay.minimap.x + 1);
                int32_t my = by - (lay.minimap.y + 1);
                if (mx < 0) mx = 0;
                else if (mx >= width) mx = width - 1;
                if (my < 0) my = 0;
                else if (my >= height) my = height - 1;
                int32_t ty = (int32_t)((uint64_t)my * rows / (uint32_t)height);
                int32_t tx = (int32_t)(2u * ((uint64_t)mx * cols / (uint32_t)width)) + (ty & 1);
                smac_ui_center_on(ui, w, tx, ty);
            }
            return 1;
        }
        smac_iso_camera cam;
        unsigned pick_vw = ui->viewport_w;
        if (split_active(ui, ui->viewport_w)) {
            pick_vw /= 2u;
            if (bx >= (int32_t)pick_vw) return 0;
        }
        smac_ui_display_camera(ui, &lay, ui->viewport_w, ui->viewport_h, &cam);
        if (px < 0 || px >= (int32_t)ui->viewport_w || py < 0 || py >= (int32_t)ui->viewport_h ||
            by < lay.top_bar.h || by >= lay.bottom_bar.y ||
            smac_iso_pick_tile(w, &cam, ui->viewer_faction, pick_vw,
                               ui->viewport_h, bx, by, &x, &y)) return 0;
        return activate_tile(ui, w, seats, x, y);
    }
    default: return 0;
    }
}

void smac_ui_open_modal(smac_ui_state *ui, uint8_t kind, int16_t art_id,
                        const char *title, const char *body)
{
    snprintf(ui->modal_title, sizeof ui->modal_title, "%s", title ? title : "");
    snprintf(ui->modal_body, sizeof ui->modal_body, "%s", body ? body : "");
    ui->modal_scroll_line = 0;
    ui->modal_max_scroll = 0;
    ui->modal_kind = kind;
    ui->modal_art_id = art_id;
    ui->modal_open = 1;
}

int smac_ui_handle_event(smac_ui_state *ui, smac_world *w, smac_seats *seats, const smac_input_event *ev) {
    if (!ui || !w || !ev) return -1;
    /* Recheck queued origins at this boundary too: callers may retain events
     * after dequeue across handovers or device adoption/replacement. Epoch 0
     * preserves the existing unstamped, synchronous caller convention. */
    if (seats && ev->epoch) {
        const smac_device *origin = smac_seats_device(seats, ev->device);
        if (!origin || ev->epoch != seats->epoch || ev->player != origin->player ||
            ev->instance != origin->instance || ev->generation != origin->generation)
            return 0;
    }
    (void)smac_ui_sync_seats(ui, w, seats);
    const smac_device *dev = seats ? smac_seats_device(seats, ev->device) : NULL;
    if (ui->screen == SMAC_UI_SCREEN_HANDOVER || ui->screen == SMAC_UI_SCREEN_RECONNECT) {
        if (ev->cmd != SMAC_CMD_SELECT) return 0;
        unsigned f = ui->pending_faction;
        int ending = w->victory_type && !w->game_continued;
        if (ending) {
            if (!f || f >= SMAC_SIM_MAX_FACTIONS || !w->factions[f].active ||
                !w->factions[f].is_human) return 0;
        } else if (!live_human(w, f) || f != w->active_faction) return 0;
        unsigned player = w->factions[f].hotseat_seat;
        if (seats && player) {
            if (!can_confirm_seat(seats, ev->device, player)) return 0;
            if (dev->player != player) smac_seats_adopt(seats, ev->device, player);
            smac_seats_set_active(seats, player);
            snapshot_seats(ui, seats);
        }
        ui->cursor_from_pointer = 0;
        ui->pointer_device = -1;
        ui->viewer_faction = (uint8_t)f;
        ui->pending_faction = 0;
        if (ui->screen == SMAC_UI_SCREEN_RECONNECT) {
            if (ending) {
                smac_ui_sync_ending(ui, w);
            } else {
                uint8_t screen = ui->reconnect_return_screen;
                ui->screen = screen <= SMAC_UI_SCREEN_MULTIPLAYER &&
                             screen != SMAC_UI_SCREEN_HANDOVER && screen != SMAC_UI_SCREEN_RECONNECT
                                 ? (smac_ui_screen)screen : SMAC_UI_SCREEN_MAP;
            }
        } else {
            ui->bar_focus = 0;
            if (ending) {
                smac_ui_sync_ending(ui, w);
            } else {
                uint8_t screen = ui->reconnect_return_screen;
                ui->screen = screen <= SMAC_UI_SCREEN_MULTIPLAYER &&
                             screen != SMAC_UI_SCREEN_HANDOVER && screen != SMAC_UI_SCREEN_RECONNECT
                                 ? (smac_ui_screen)screen : SMAC_UI_SCREEN_MAP;
                if (ui->screen != SMAC_UI_SCREEN_BASE) ui->open_base_id = 0;
                select_first(ui, w);
            }
        }
        return 1;
    }
    if (seats && seats->active_player && (!smac_seats_authoritative(seats, ev->device) ||
        ev->player != seats->active_player)) return 0;

    if (ui->modal_open) {
        int scroll_delta;
        switch (ev->cmd) {
        case SMAC_CMD_CURSOR_UP:
        case SMAC_CMD_ZOOM_IN:
            scroll_delta = -1;
            break;
        case SMAC_CMD_CURSOR_DOWN:
        case SMAC_CMD_ZOOM_OUT:
            scroll_delta = 1;
            break;
        case SMAC_CMD_PAN:
            scroll_delta = (ev->dy < 0) - (ev->dy > 0);
            break;
        case SMAC_CMD_SELECT:
        case SMAC_CMD_CANCEL:
        case SMAC_CMD_NAV_BACK:
        case SMAC_CMD_MENU:
            ui->modal_open = 0;
            smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_MENU_CLICK);
            return 1;
        default:
            return 0;
        }
        if (scroll_delta < 0 && ui->modal_scroll_line > 0) {
            --ui->modal_scroll_line;
            return 1;
        }
        if (scroll_delta > 0 && ui->modal_scroll_line < ui->modal_max_scroll) {
            ++ui->modal_scroll_line;
            return 1;
        }
        return 0;
    }
    if (ui->ai_turn_pending) {
        switch (ev->cmd) {
        case SMAC_CMD_PAN:
        case SMAC_CMD_ZOOM:
        case SMAC_CMD_ZOOM_IN:
        case SMAC_CMD_ZOOM_OUT:
        case SMAC_CMD_MAP_TOGGLE:
        case SMAC_CMD_CURSOR:
            break;
        default:
            return 0;
        }
    }

    int rc = handle_active_screen_event(ui, w, seats, ev, dev);
    if (ui->screen != SMAC_UI_SCREEN_MAP) ui->hover_valid = 0;
    if (rc > 0) {
        snapshot_seats(ui, seats);
        if (!ui->ai_turn_pending &&
            ui->screen != SMAC_UI_SCREEN_HANDOVER && ui->screen != SMAC_UI_SCREEN_ENDING &&
            ui->screen != SMAC_UI_SCREEN_RECONNECT) {
            if (w->victory_type && !w->game_continued)
                smac_ui_enter_ending(ui, w, seats);
            else if (ui->viewer_faction != w->active_faction || !live_human(w, w->active_faction))
                (void)smac_ui_advance_ai_and_handover(ui, w, seats);
            else
                (void)smac_ui_sync_seats(ui, w, seats);
        }
    }
    return rc;
}
