/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#include "ui/internal.h"

#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <process.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

static int set_status(smac_ui_state *ui, const char *status)
{
    snprintf(ui->status_msg, sizeof ui->status_msg, "%s", status);
    return 1;
}

void smac_ui_center_on(smac_ui_state *ui, const smac_world *w, int32_t tx, int32_t ty)
{
    if (!ui || !w || !w->axis_x || !w->axis_y) return;
    ui->pan_rem_x = ui->pan_rem_y = 0.0f;
    ui->cam_pan_step_x = ui->cam_pan_step_y = 0;
    if (ty < 0) ty = 0;
    if ((uint32_t)ty >= w->axis_y) ty = (int32_t)(w->axis_y - 1);
    tx = smac_world_wrap_x(w, tx);
    if (((int64_t)tx + ty) & 1) tx = smac_world_wrap_x(w, tx + 1);
    ui->cursor_x = tx;
    ui->cursor_y = ty;
    int32_t cy = ty;
    smac_ui_layout lay;
    smac_ui_compute_layout_for_ui(ui, ui->viewport_w, ui->viewport_h, &lay);
    uint32_t vis_h = (lay.has_console && lay.bottom_bar.y > 0) ? (uint32_t)lay.bottom_bar.y : ui->viewport_h;
    ui->cam.view_h = (lay.has_console && lay.bottom_bar.y > 0) ? (uint16_t)lay.bottom_bar.y : 0;
    if (w->axis_y >= 24 && vis_h >= 340) {
        int32_t hh = (ui->cam.tile_h ? ui->cam.tile_h : SMAC_ISO_DEFAULT_TILE_H) / 2;
        int32_t min_cy = hh > 0 ? (int32_t)(vis_h / 2) / hh - 2 : 0;
        if (min_cy < 0) min_cy = 0;
        if (min_cy >= (int32_t)(w->axis_y / 2)) min_cy = (int32_t)(w->axis_y / 2) - 1;
        int32_t max_cy = (int32_t)w->axis_y - 1 - min_cy;
        if (cy < min_cy) cy = min_cy;
        else if (cy > max_cy) cy = max_cy;
        if (((int64_t)tx + cy) & 1) {
            if (cy < (int32_t)w->axis_y - 1) ++cy;
            else --cy;
        }
    }
    if (ui->cam_smooth_enabled && ui->viewport_w > 0 &&
        w->axis_x >= 2 && w->axis_x % 2 == 0) {
        int32_t tw = ui->cam.tile_w ? ui->cam.tile_w : SMAC_ISO_DEFAULT_TILE_W;
        int32_t th = ui->cam.tile_h ? ui->cam.tile_h : SMAC_ISO_DEFAULT_TILE_H;
        int64_t wrap_px = (int64_t)(w->axis_x / 2u) * tw;
        int64_t dx_px = ((int64_t)tx - ui->cam.center_x) * (tw / 2) - ui->cam.pan_px_x;
        int64_t dy_px = ((int64_t)cy - ui->cam.center_y) * (th / 2) - ui->cam.pan_px_y;
        dx_px %= wrap_px;
        if (dx_px >= (wrap_px + 1) / 2) dx_px -= wrap_px;
        else if (dx_px < -(wrap_px / 2)) dx_px += wrap_px;

        /* Offset the center snap so the rendered view glides from its old position. */
        float gx = fminf(640.0f, fmaxf(-640.0f, -(float)dx_px));
        float gy = fminf(640.0f, fmaxf(-640.0f, -(float)dy_px));
        ui->cam_glide_x = fminf(640.0f, fmaxf(-640.0f, ui->cam_glide_x + gx));
        ui->cam_glide_y = fminf(640.0f, fmaxf(-640.0f, ui->cam_glide_y + gy));
        ui->cam_glide_prev_x = fminf(640.0f, fmaxf(-640.0f, ui->cam_glide_prev_x + gx));
        ui->cam_glide_prev_y = fminf(640.0f, fmaxf(-640.0f, ui->cam_glide_prev_y + gy));
        ui->disp_glide_px_x = (int32_t)lroundf(ui->cam_glide_x);
        ui->disp_glide_px_y = (int32_t)lroundf(ui->cam_glide_y);
    }
    ui->cam.center_x = tx;
    ui->cam.center_y = cy;
    ui->cam.pan_px_x = ui->cam.pan_px_y = 0;
}

int smac_ui_select_next_unit(smac_ui_state *ui, const smac_world *w)
{
    size_t start = 0;
    while (ui->selected_unit_id && start < w->unit_count) {
        if (w->units[start++].id == ui->selected_unit_id) break;
    }
    const smac_sim_unit *next = NULL;
    for (size_t seen = 0, i = start; seen < w->unit_count; ++seen, ++i) {
        if (i == w->unit_count) i = 0;
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->faction_id != w->active_faction) continue;
        if (!next || u->moves_thirds > 0) next = u;
        if (u->moves_thirds > 0) break;
    }
    ui->selected_unit_id = next ? next->id : 0;
    if (!next) return set_status(ui, "No active units");
    const char *name = next->proto_id < w->proto_count
                           ? w->protos[next->proto_id].name : "Unit";
    smac_ui_center_on(ui, w, next->x, next->y);
    char moves[24];
    int thirds = next->moves_thirds;
    if (thirds % 3 == 0)
        snprintf(moves, sizeof moves, "%d", thirds / 3);
    else if (thirds < 3)
        snprintf(moves, sizeof moves, "%d/3", thirds);
    else
        snprintf(moves, sizeof moves, "%d %d/3", thirds / 3, thirds % 3);
    snprintf(ui->status_msg, sizeof ui->status_msg, "%.*s  Moves %s  HP %d/%d",
             (int)sizeof w->protos[0].name, name, moves,
             (int)next->hp, (int)next->max_hp);
    return 1;
}

#ifdef _WIN32
static int write_save_file(const char *path, const uint8_t *buf, size_t len)
{
    char tmp[sizeof ((smac_ui_state *)0)->save_path + 32];
    int n = snprintf(tmp, sizeof tmp, "%s.%d.tmp", path, _getpid());
    if (n < 0 || (size_t)n >= sizeof tmp) return -1;
    FILE *f = fopen(tmp, "wb");
    if (!f) return -1;
    if (len > 0 && fwrite(buf, 1, len, f) != len) {
        fclose(f);
        remove(tmp);
        return -1;
    }
    if (fclose(f) != 0) {
        remove(tmp);
        return -1;
    }
    if (!MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING)) {
        remove(tmp);
        return -1;
    }
    return 0;
}

static int read_save_file(const char *path, uint8_t **out_buf, size_t *out_len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return -1;
    }
    long sz = ftell(f);
    if (sz <= 0 || sz > (long)SMAC_SIM_MAX_NATIVE_BYTES) {
        fclose(f);
        return -1;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return -1;
    }
    uint8_t *buf = malloc((size_t)sz);
    if (!buf) {
        fclose(f);
        return -1;
    }
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        free(buf);
        fclose(f);
        return -1;
    }
    fclose(f);
    *out_buf = buf;
    *out_len = (size_t)sz;
    return 0;
}
#else
static int write_save_file(const char *path, const uint8_t *buf, size_t len)
{
    char tmp[sizeof ((smac_ui_state *)0)->save_path + 32];
    int fd = -1;
    for (unsigned attempt = 0; attempt < 64; ++attempt) {
        int n = snprintf(tmp, sizeof tmp, "%s.%lu.%u.tmp",
                         path, (unsigned long)getpid(), attempt);
        if (n < 0 || (size_t)n >= sizeof tmp) return -1;
        fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
        if (fd >= 0) break;
        if (errno != EEXIST) return -1;
    }
    if (fd < 0) return -1;

    size_t written = 0;
    while (written < len) {
        ssize_t n = write(fd, buf + written, len - written);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        written += (size_t)n;
    }
    if (close(fd) == 0 && written == len && rename(tmp, path) == 0) return 0;
    unlink(tmp);
    return -1;
}

static int read_save_file(const char *path, uint8_t **out_buf, size_t *out_len)
{
    int fd = open(path, O_RDONLY | O_NOFOLLOW);
    if (fd < 0) return -1;

    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) ||
        st.st_size <= 0 || st.st_size > SMAC_SIM_MAX_NATIVE_BYTES) {
        close(fd);
        return -1;
    }

    size_t len = (size_t)st.st_size;
    uint8_t *buf = malloc(len);
    if (!buf) {
        close(fd);
        return -1;
    }

    size_t received = 0;
    while (received < len) {
        ssize_t n = read(fd, buf + received, len - received);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        received += (size_t)n;
    }
    if (close(fd) != 0 || received != len) {
        free(buf);
        return -1;
    }
    *out_buf = buf;
    *out_len = len;
    return 0;
}
#endif

int smac_ui_do_save(smac_ui_state *ui, const smac_world *w)
{
    uint8_t *buf;
    size_t len;
    if (smac_world_save_native(w, &buf, &len) != 0) return set_status(ui, "Save failed");
    if (ui->save_path[0] != '\0' && write_save_file(ui->save_path, buf, len) != 0) {
        free(buf);
        return set_status(ui, "Save failed");
    }
    free(ui->checkpoint_buf);
    ui->checkpoint_buf = buf;
    ui->checkpoint_len = len;
    return set_status(ui, "Checkpoint saved");
}

int smac_ui_do_load(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt)
{
    if (ui->save_path[0] != '\0') {
        uint8_t *disk_buf;
        size_t disk_len;
        if (read_save_file(ui->save_path, &disk_buf, &disk_len) != 0)
            return set_status(ui, "No checkpoint");
        if (smac_world_load_native(disk_buf, disk_len, w->rules, w) != 0) {
            free(disk_buf);
            return set_status(ui, "Load failed");
        }
        free(ui->checkpoint_buf);
        ui->checkpoint_buf = disk_buf;
        ui->checkpoint_len = disk_len;
    } else {
        if (!ui->checkpoint_buf || !ui->checkpoint_len) return set_status(ui, "No checkpoint");
        if (smac_world_load_native(ui->checkpoint_buf, ui->checkpoint_len, w->rules, w) != 0)
            return set_status(ui, "Load failed");
    }
    ui->anim_prev_progress_ms = 0;
    ui->cam_glide_x = ui->cam_glide_y = 0.0f;
    ui->cam_glide_prev_x = ui->cam_glide_prev_y = 0.0f;
    ui->disp_glide_px_x = ui->disp_glide_px_y = 0;
    ui->cam_vel_x = ui->cam_vel_y = 0.0f;
    ui->ai_turn_pending = ui->ai_native_pending = 0;
    ui->ai_turn_steps = 0;
    ui->ai_turn_seats = NULL;
    ui->open_base_id = ui->selected_unit_id = ui->bar_focus = 0;
    ui->base_spec_slot = 0;
    smac_ui_scrub_drafts(ui);
    ui->cursor_from_pointer = 0;
    ui->prefs.smart_ai = w->smart_ai;
    ui->prefs.bugfix_rules = w->bugfix_rules;
    ui->pending_smart_ai = w->smart_ai;
    ui->pending_bugfix_rules = w->bugfix_rules;
    if (w->victory_type && !w->game_continued) {
        ui->viewer_faction = 0;
        smac_ui_enter_ending(ui, w, seats_opt);
        return 1;
    }
    if (w->active_faction < SMAC_SIM_MAX_FACTIONS &&
        !w->factions[w->active_faction].is_human) {
        smac_ui_advance_ai_and_handover(ui, w, seats_opt);
        if (w->victory_type && !w->game_continued) return 1;
    }
    unsigned f = w->active_faction;
    if (!f || f >= SMAC_SIM_MAX_FACTIONS || !w->factions[f].active ||
        !w->factions[f].is_human || w->factions[f].eliminated) {
        smac_ui_enter_curtain(ui, 0, seats_opt);
        return set_status(ui, "No active human faction");
    }
    if (smac_ui_count_humans(w) >= 2) {
        smac_ui_enter_curtain(ui, f, seats_opt);
        return 1;
    }
    ui->screen = SMAC_UI_SCREEN_MAP;
    ui->viewer_faction = w->active_faction;
    ui->pending_faction = 0;
    if (seats_opt) smac_seats_set_active(seats_opt, w->factions[f].hotseat_seat);
    smac_ui_select_next_unit(ui, w);
    if (ui->selected_unit_id == 0 && w->axis_x > 0 && w->axis_y > 0) {
        smac_ui_center_on(ui, w, (int32_t)(w->axis_x / 2), (int32_t)(w->axis_y / 2));
    }
    (void)smac_ui_sync_seats(ui, w, seats_opt);
    return set_status(ui, "Checkpoint loaded");
}

static int close_base(smac_ui_state *ui)
{
    ui->base_confirm_sell = ui->base_confirm_staple = ui->base_sell_idx = 0;
    ui->screen = SMAC_UI_SCREEN_MAP;
    ui->open_base_id = 0;
    return 1;
}

static int activate_base(smac_ui_state *ui, smac_world *w, uint8_t slot,
                         const smac_ui_prod_item *item)
{
    ui->base_confirm_sell = ui->base_confirm_staple = ui->base_sell_idx = 0;
    if (item)
        return set_status(ui, smac_world_set_base_prod(w, ui->open_base_id, item->is_facility, item->id) == 0
                     ? "Production updated" : "Production unavailable");
    return set_status(ui, smac_world_toggle_worked(w, ui->open_base_id, slot) == 0
                     ? "Worker updated" : "Tile unavailable");
}

static uint8_t base_spec_count(const smac_sim_base *base)
{
    uint8_t cap = (uint8_t)(sizeof base->specialist_types);
    return base->specialist_count < cap ? base->specialist_count : cap;
}

static uint8_t clamp_spec_slot(smac_ui_state *ui, const smac_sim_base *base)
{
    uint8_t sc = base_spec_count(base);
    if (!sc || ui->base_spec_slot >= sc) ui->base_spec_slot = 0;
    return ui->base_spec_slot;
}

static int cycle_specialist(smac_ui_state *ui, smac_world *w, const smac_sim_base *base)
{
    uint8_t sc = base_spec_count(base);
    if (!sc) {
        ui->base_spec_slot = 0;
        return set_status(ui, "No specialists");
    }
    uint8_t slot = clamp_spec_slot(ui, base);
    size_t count = w->rules ? w->rules->citizen_count : 0;
    if (!count) return set_status(ui, "No alternate specialist");
    if (count > UINT8_MAX + 1u) count = UINT8_MAX + 1u;
    size_t current = base->specialist_types[slot];
    for (size_t step = 1; step < count; ++step) {
        uint8_t next = (uint8_t)((current + step) % count);
        if (smac_world_specialist_legal(w, base->faction_id, next) &&
            smac_world_set_specialist(w, base->id, slot, next) == 0) {
            snprintf(ui->status_msg, sizeof ui->status_msg,
                     "Specialist %u/%u updated", (unsigned)slot + 1u, (unsigned)sc);
            return 1;
        }
    }
    return set_status(ui, "No alternate specialist");
}

static int select_next_specialist_slot(smac_ui_state *ui, const smac_world *w,
                                       const smac_sim_base *base)
{
    uint8_t sc = base_spec_count(base);
    if (!sc) {
        ui->base_spec_slot = 0;
        return set_status(ui, "No specialists");
    }
    uint8_t slot = (uint8_t)((clamp_spec_slot(ui, base) + 1u) % sc);
    ui->base_spec_slot = slot;
    uint8_t citizen = base->specialist_types[slot];
    const char *cname = w->rules && w->rules->citizens && citizen < w->rules->citizen_count &&
                        w->rules->citizens[citizen].singular[0]
        ? w->rules->citizens[citizen].singular : NULL;
    if (cname) {
        snprintf(ui->status_msg, sizeof ui->status_msg,
                 "Specialist %u/%u: %s", (unsigned)slot + 1u, (unsigned)sc, cname);
    } else {
        snprintf(ui->status_msg, sizeof ui->status_msg,
                 "Specialist %u/%u", (unsigned)slot + 1u, (unsigned)sc);
    }
    return 1;
}

static int cycle_base(smac_ui_state *ui, const smac_world *w, const smac_sim_base *base,
                      int previous)
{
    size_t count = w->base_count;
    size_t idx = (size_t)(base - w->bases);
    size_t step = previous ? count - 1 : 1;
    do {
        idx = (idx + step) % count;
    } while (!w->bases[idx].alive || w->bases[idx].faction_id != w->active_faction);

    const smac_sim_base *next = &w->bases[idx];
    ui->open_base_id = next->id;
    ui->base_prod_cursor = ui->base_prod_scroll = 0;
    ui->base_spec_slot = ui->base_sell_idx = 0;
    smac_ui_center_on(ui, w, next->x, next->y);
    return set_status(ui, next->name);
}

static int sell_base_facility(smac_ui_state *ui, smac_world *w, const smac_sim_base *base,
                              int cycle)
{
    const smac_rules *rules = w->rules;
    if (!rules || !rules->facilities) return set_status(ui, "No sellable facility");

    uint16_t sellable[64 * (sizeof base->facilities_mask / sizeof base->facilities_mask[0])];
    size_t count = 0;
    size_t slots = 64 * (sizeof base->facilities_mask / sizeof base->facilities_mask[0]);
    for (uint16_t fid = 1; fid < slots && fid < rules->facility_count; ++fid) {
        int32_t candidate_refund;
        if (smac_world_can_sell_facility(w, base->id, fid, &candidate_refund))
            sellable[count++] = fid;
    }
    if (!count) {
        ui->base_confirm_sell = ui->base_sell_idx = 0;
        return set_status(ui, "No sellable facility");
    }
    if (ui->base_sell_idx >= count) ui->base_sell_idx = 0;
    if (cycle) ui->base_sell_idx = (uint8_t)((ui->base_sell_idx + 1u) % count);
    uint16_t selected = sellable[ui->base_sell_idx];
    int32_t refund = 0;
    (void)smac_world_can_sell_facility(w, base->id, selected, &refund);
    if (cycle || (!ui->base_confirm_sell && (ui->prefs.confirm_actions || count > 1))) {
        ui->base_confirm_sell = 1;
        if (count > 1)
            snprintf(ui->status_msg, sizeof ui->status_msg, "Sell %.18s (+%" PRId32 " EC)? [C=Next]",
                     rules->facilities[selected].name, refund);
        else
            snprintf(ui->status_msg, sizeof ui->status_msg, "Sell %.18s (+%" PRId32 " EC)?",
                     rules->facilities[selected].name, refund);
        return 1;
    }
    ui->base_confirm_sell = ui->base_sell_idx = 0;
    if (smac_world_sell_facility(w, base->id, selected) != 0)
        return set_status(ui, "Cannot sell facility");
    snprintf(ui->status_msg, sizeof ui->status_msg, "Sold %.20s (+%" PRId32 " EC)",
             rules->facilities[selected].name, refund);
    return 1;
}

static int staple_base_drones(smac_ui_state *ui, smac_world *w, const smac_sim_base *base)
{
    uint8_t confirmed = ui->base_confirm_staple;
    ui->base_confirm_staple = 0;
    if (!smac_world_can_nerve_staple(w, base->id))
        return set_status(ui, "Cannot nerve-staple drones");
    if (ui->prefs.confirm_actions && !confirmed) {
        ui->base_confirm_staple = 1;
        return set_status(ui, "Press Staple again to confirm");
    }
    return set_status(ui, smac_world_nerve_staple(w, base->id) == 0
                     ? "Drones nerve-stapled (10t)" : "Cannot nerve-staple drones");
}

static int activate_base_action(smac_ui_state *ui, smac_world *w, uint8_t action)
{
    if (action != SMAC_UI_BASE_ACT_SELL_FAC) ui->base_confirm_sell = ui->base_sell_idx = 0;
    if (action != SMAC_UI_BASE_ACT_STAPLE) ui->base_confirm_staple = 0;
    if (action == SMAC_UI_BASE_ACT_CLOSE) return close_base(ui);
    const smac_sim_base *base = smac_ui_find_base(w, ui->open_base_id);
    if (!base) return close_base(ui);
    switch (action) {
    case SMAC_UI_BASE_ACT_HURRY: {
        int failed = smac_world_hurry_prod(w, base->id);
        smac_ui_emit_audio_cue(ui, failed ? SMAC_UI_CUE_INVALID_CMD : SMAC_UI_CUE_MENU_CLICK);
        return set_status(ui, failed ? "Cannot hurry production" : "Production hurried");
    }
    case SMAC_UI_BASE_ACT_SPEC:
        return cycle_specialist(ui, w, base);
    case SMAC_UI_BASE_ACT_SPEC_SLOT:
        return select_next_specialist_slot(ui, w, base);
    case SMAC_UI_BASE_ACT_GOVERNOR:
        return set_status(ui, smac_world_ai_govern_base(w, base->id,
                          SMAC_GOV_BUILD | SMAC_GOV_CITIZENS | SMAC_GOV_PROD) == 0
                          ? "Governor applied" : "Governor failed");
    case SMAC_UI_BASE_ACT_PREV_BASE: case SMAC_UI_BASE_ACT_NEXT_BASE:
        return cycle_base(ui, w, base, action == SMAC_UI_BASE_ACT_PREV_BASE);
    case SMAC_UI_BASE_ACT_SELL_FAC:
        return sell_base_facility(ui, w, base, 0);
    case SMAC_UI_BASE_ACT_STAPLE:
        return staple_base_drones(ui, w, base);
    default: return 0;
    }
}

int smac_ui_handle_base_event(smac_ui_state *ui, smac_world *w,
                              const smac_ui_layout *lay, const smac_input_event *ev)
{
    const smac_sim_base *base = smac_ui_find_base(w, ui->open_base_id);
    if (!base || base->faction_id != w->active_faction || base->faction_id != ui->viewer_faction)
        return close_base(ui);
    (void)clamp_spec_slot(ui, base);
    size_t nprod = smac_ui_count_prod(w, base->id);
    size_t rows = 0;
    for (size_t i = 0; i < SMAC_UI_PROD_VISIBLE_ROWS; ++i)
        if (lay->base_prod_rows[i].h > 0) ++rows;
    if (!rows) rows = 1;
    size_t cursor = ui->base_prod_cursor < nprod ? ui->base_prod_cursor : (nprod ? nprod - 1 : 0);
    size_t max_scroll = nprod > rows ? nprod - rows : 0;
    size_t scroll = ui->base_prod_scroll < max_scroll ? ui->base_prod_scroll : max_scroll;
    ui->base_prod_cursor = (uint16_t)cursor;
    if (cursor < scroll) scroll = cursor;
    if (cursor >= scroll + rows) scroll = cursor - rows + 1;
    ui->base_prod_scroll = (uint16_t)scroll;
    switch (ev->cmd) {
    case SMAC_CMD_CANCEL: case SMAC_CMD_NAV_BACK:
        if (ui->base_confirm_sell) {
            ui->base_confirm_sell = ui->base_sell_idx = 0;
            return set_status(ui, "Sell cancelled");
        }
        return close_base(ui);
    case SMAC_CMD_MENU:
        return close_base(ui);
    case SMAC_CMD_CONTEXT:
        if (ui->base_confirm_sell) return sell_base_facility(ui, w, base, 1);
        ui->base_focus_zone = (ui->base_focus_zone + 1) % 3;
        smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_BUTTON_CHANGE);
        return 1;
    case SMAC_CMD_ZOOM_IN: case SMAC_CMD_ZOOM_OUT: {
        int dir = ev->cmd == SMAC_CMD_ZOOM_OUT ? -1 : 1;
        ui->base_confirm_sell = ui->base_confirm_staple = ui->base_sell_idx = 0;
        ui->base_view_mode = (uint8_t)((ui->base_view_mode + (dir < 0 ? 2 : 1)) % 3);
        smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_BUTTON_CHANGE);
        return 1;
    }
    case SMAC_CMD_PAN:
        if (ev->dy > 8.0f) {
            if (scroll > 0) --scroll;
        } else if (ev->dy < -8.0f) {
            if (scroll < max_scroll) ++scroll;
        }
        if (cursor < scroll) cursor = scroll;
        if (cursor >= scroll + rows) cursor = scroll + rows - 1;
        if (cursor != ui->base_prod_cursor) smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_BUTTON_CHANGE);
        ui->base_prod_scroll = (uint16_t)scroll;
        ui->base_prod_cursor = (uint16_t)cursor;
        return 1;
    case SMAC_CMD_CURSOR_UP: case SMAC_CMD_CURSOR_DOWN:
    case SMAC_CMD_CURSOR_LEFT: case SMAC_CMD_CURSOR_RIGHT: {
        int back = ev->cmd == SMAC_CMD_CURSOR_UP || ev->cmd == SMAC_CMD_CURSOR_LEFT;
        uint8_t focus = ui->base_focus_zone, action = ui->base_action_idx;
        uint8_t radius = ui->base_radius_slot;
        ui->cursor_from_pointer = 0;
        if (ui->base_focus_zone == 0) {
            unsigned slot = ui->base_radius_slot;
            unsigned last = SMAC_SIM_BASE_RADIUS_TILES - 1;
            if (back) ui->base_radius_slot = slot > 1 ? slot - 1 : last;
            else ui->base_radius_slot = slot < last ? slot + 1 : 1;
        } else if (ui->base_focus_zone == 1) {
            if (ev->cmd == SMAC_CMD_CURSOR_LEFT) ui->base_focus_zone = 0;
            if (ev->cmd == SMAC_CMD_CURSOR_RIGHT) ui->base_focus_zone = 2;
            if (ev->cmd == SMAC_CMD_CURSOR_UP && cursor > 0) --cursor;
            if (ev->cmd == SMAC_CMD_CURSOR_DOWN && cursor + 1 < nprod) ++cursor;
            ui->base_prod_cursor = (uint16_t)cursor;
            if (cursor < scroll) ui->base_prod_scroll = (uint16_t)cursor;
            if (cursor >= scroll + rows) ui->base_prod_scroll = (uint16_t)(cursor - rows + 1);
        } else if (ev->cmd == SMAC_CMD_CURSOR_UP) {
            ui->base_focus_zone = 1;
        } else if (ev->cmd == SMAC_CMD_CURSOR_LEFT || ev->cmd == SMAC_CMD_CURSOR_RIGHT) {
            unsigned step = back ? SMAC_UI_BASE_ACT_COUNT - 1 : 1;
            ui->base_action_idx = (ui->base_action_idx + step) % SMAC_UI_BASE_ACT_COUNT;
        }
        if (focus != ui->base_focus_zone || action != ui->base_action_idx ||
            radius != ui->base_radius_slot || cursor != (size_t)ui->base_prod_cursor)
            smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_BUTTON_CHANGE);
        return 1;
    }
    case SMAC_CMD_SELECT: {
        smac_ui_prod_item item;
        if (!ui->cursor_from_pointer) {
            if (ui->base_focus_zone == 2) return activate_base_action(ui, w, ui->base_action_idx);
            if (ui->base_focus_zone == 0) {
                if (ui->base_view_mode != 0) return 1;
                return activate_base(ui, w, ui->base_radius_slot ? ui->base_radius_slot : 1, NULL);
            }
            return cursor < nprod && smac_ui_get_prod(w, base->id, cursor, &item) == 0
                 ? activate_base(ui, w, 0, &item) : 1;
        }
        for (uint8_t action = 0; action < SMAC_UI_BASE_ACT_COUNT; ++action) {
            if (!smac_ui_rect_contains(&lay->base_actions[action], (int32_t)ev->x, (int32_t)ev->y))
                continue;
            if (ui->base_focus_zone != 2 || ui->base_action_idx != action)
                smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_BUTTON_CHANGE);
            ui->base_focus_zone = 2;
            ui->base_action_idx = action;
            return activate_base_action(ui, w, ui->base_action_idx);
        }
        for (int i = 0; i < 3; ++i) {
            if (!smac_ui_rect_contains(&lay->base_tab_btns[i], (int32_t)ev->x, (int32_t)ev->y))
                continue;
            ui->base_confirm_sell = ui->base_confirm_staple = ui->base_sell_idx = 0;
            ui->base_view_mode = (uint8_t)i;
            smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_BUTTON_CHANGE);
            return 1;
        }
        int slot = ui->base_view_mode == 0
            ? smac_ui_base_pick_slot(lay, w, base, (int32_t)ev->x, (int32_t)ev->y) : -1;
        if (slot > 0) {
            if (ui->base_radius_slot != slot) smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_BUTTON_CHANGE);
            ui->base_radius_slot = (uint8_t)slot;
            return activate_base(ui, w, (uint8_t)slot, NULL);
        }
        for (size_t row = 0; row < SMAC_UI_PROD_VISIBLE_ROWS; ++row) {
            if (!smac_ui_rect_contains(&lay->base_prod_rows[row], (int32_t)ev->x, (int32_t)ev->y))
                continue;
            size_t idx = scroll + row;
            if (idx >= nprod || smac_ui_get_prod(w, base->id, idx, &item) != 0) return 1;
            if (ui->base_prod_cursor != idx) smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_BUTTON_CHANGE);
            ui->base_prod_cursor = (uint16_t)idx;
            return activate_base(ui, w, 0, &item);
        }
        return 0;
    }
    default: return 0;
    }
}

int smac_ui_handle_menu_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                              const smac_ui_layout *lay, const smac_input_event *ev)
{
    switch (ev->cmd) {
    case SMAC_CMD_CANCEL: case SMAC_CMD_NAV_BACK: case SMAC_CMD_MENU:
        ui->menu_confirm_retire = 0;
        break;
    case SMAC_CMD_CURSOR_UP: case SMAC_CMD_CURSOR_DOWN: {
        unsigned step = ev->cmd == SMAC_CMD_CURSOR_UP ? SMAC_UI_MENU_COUNT - 1 : 1;
        ui->menu_confirm_retire = 0;
        ui->cursor_from_pointer = 0;
        ui->menu_cursor = (ui->menu_cursor + step) % SMAC_UI_MENU_COUNT;
        smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_BUTTON_CHANGE);
        return 1;
    }
    case SMAC_CMD_SELECT:
        if (ui->cursor_from_pointer) {
            uint8_t i = 0;
            while (i < SMAC_UI_MENU_COUNT &&
                   !smac_ui_rect_contains(&lay->menu_items[i], (int32_t)ev->x, (int32_t)ev->y)) ++i;
            if (i == SMAC_UI_MENU_COUNT) return 0;
            if (ui->menu_cursor != i) smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_BUTTON_CHANGE);
            ui->menu_cursor = i;
        }
        if (ui->menu_cursor != SMAC_UI_MENU_RETIRE) ui->menu_confirm_retire = 0;
        if (ui->menu_cursor != SMAC_UI_MENU_END_TURN) ui->confirm_end_turn = 0;
        switch (ui->menu_cursor) {
        case SMAC_UI_MENU_RESUME: break;
        case SMAC_UI_MENU_SAVE: smac_ui_do_save(ui, w); break;
        case SMAC_UI_MENU_LOAD: return smac_ui_do_load(ui, w, seats_opt);
        case SMAC_UI_MENU_END_TURN:
            return smac_ui_request_end_turn(ui, w, seats_opt);
        case SMAC_UI_MENU_SOCIO: smac_ui_open_socio(ui, w); return 1;
        case SMAC_UI_MENU_WORKSHOP: smac_ui_open_workshop(ui, w); return 1;
        case SMAC_UI_MENU_DIPLO: smac_ui_open_diplo(ui, w); return 1;
        case SMAC_UI_MENU_COUNCIL: smac_ui_open_council(ui, w); return 1;
        case SMAC_UI_MENU_RESEARCH: smac_ui_open_research(ui, w); return 1;
        case SMAC_UI_MENU_DATALINKS: smac_ui_open_datalinks(ui, w, 0, 0); return 1;
        case SMAC_UI_MENU_REPORTS: smac_ui_open_reports(ui, w, 0); return 1;
        case SMAC_UI_MENU_PREFS: smac_ui_open_prefs(ui); return 1;
        case SMAC_UI_MENU_FILES: smac_ui_open_files(ui); return 1;
        case SMAC_UI_MENU_HOTSEAT: smac_ui_open_hotseat(ui, seats_opt); return 1;
        case SMAC_UI_MENU_EDITOR: smac_ui_open_editor(ui, w); return 1;
        case SMAC_UI_MENU_MODS: smac_ui_open_mods(ui); return 1;
        case SMAC_UI_MENU_MULTIPLAYER: smac_ui_open_multiplayer(ui); return 1;
        case SMAC_UI_MENU_ORDERS:
            if (!smac_ui_open_orders(ui, w)) {
                ui->screen = SMAC_UI_SCREEN_MAP;
                return set_status(ui, "No selected unit");
            }
            return 1;
        case SMAC_UI_MENU_CORNER_MARKET:
            ui->screen = SMAC_UI_SCREEN_MAP;
            if (smac_world_corner_market(w) != 0)
                return set_status(ui, smac_world_can_corner_market(w, w->active_faction)
                                      ? "Insufficient energy credits"
                                      : "Cannot corner market");
            return set_status(ui, "Cornering Global Energy Market");
        case SMAC_UI_MENU_RETIRE:
            if (ui->prefs.confirm_actions && !ui->menu_confirm_retire) {
                ui->menu_confirm_retire = 1;
                return set_status(ui, "Press Retire again to confirm");
            }
            ui->menu_confirm_retire = 0;
            if (smac_world_retire(w, w->active_faction) != 0)
                return set_status(ui, "Cannot retire");
            if (w->victory_type && !w->game_continued) {
                smac_ui_enter_ending(ui, w, seats_opt);
                return 1;
            }
            (void)smac_ui_advance_ai_and_handover(ui, w, seats_opt);
            return 1;
        case SMAC_UI_MENU_QUIT: ui->quit_requested = 1; return 1;
        default: return 1;
        }
        break;
    default: return 0;
    }
    ui->screen = SMAC_UI_SCREEN_MAP;
    return 1;
}

int smac_ui_handle_ending_event(smac_ui_state *ui, smac_world *w,
                                smac_seats *seats_opt, const smac_ui_layout *lay,
                                const smac_input_event *ev)
{
    int can_continue = smac_world_can_continue(w);
    int resume = can_continue;
    switch (ev->cmd) {
    case SMAC_CMD_CURSOR_LEFT: case SMAC_CMD_CURSOR_RIGHT:
    case SMAC_CMD_CURSOR_UP: case SMAC_CMD_CURSOR_DOWN:
        ui->cursor_from_pointer = 0;
        ui->pointer_device = -1;
        if (can_continue || ui->ending_cursor != 1)
            smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_BUTTON_CHANGE);
        ui->ending_cursor = can_continue ? !ui->ending_cursor : 1;
        return 1;
    case SMAC_CMD_CANCEL: case SMAC_CMD_NAV_BACK:
        break;
    case SMAC_CMD_SELECT:
        if (ui->cursor_from_pointer) {
            int32_t x = (int32_t)ev->x, y = (int32_t)ev->y;
            resume = can_continue && smac_ui_rect_contains(&lay->ending_continue_btn, x, y);
            if (!resume && !smac_ui_rect_contains(&lay->ending_quit_btn, x, y)) return 0;
        } else {
            resume = can_continue && ui->ending_cursor == 0;
        }
        break;
    default: return 0;
    }
    if (!resume) {
        ui->quit_requested = 1;
        return 1;
    }
    if (smac_world_continue_after_victory(w) != 0) return 0;
    (void)smac_ui_advance_ai_and_handover(ui, w, seats_opt);
    if (ui->screen == SMAC_UI_SCREEN_MAP) return set_status(ui, "Continuing game");
    return 1;
}
