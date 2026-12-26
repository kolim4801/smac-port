/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#include "ui/internal.h"

#include <dirent.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void clear_pointer(smac_ui_state *ui)
{
    ui->cursor_from_pointer = 0;
    ui->pointer_device = -1;
}

static int dialog_status(smac_ui_state *ui, const char *msg)
{
    snprintf(ui->status_msg, sizeof ui->status_msg, "%s", msg);
    return 1;
}

static int ascii_alnum(char ch)
{
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
           (ch >= '0' && ch <= '9');
}

static int join_save_slot_path(const smac_ui_state *ui, const char *raw_name,
                               char *out, size_t out_sz)
{
    if (!ui || !ui->save_dir[0] || !raw_name || !ascii_alnum(raw_name[0]))
        return -1;

    size_t len = strlen(raw_name);
    if (len > 40 || strstr(raw_name, "..")) return -1;
    for (size_t i = 0; i < len; ++i) {
        char ch = raw_name[i];
        if (!ascii_alnum(ch) && ch != '.' && ch != '_' && ch != '-') return -1;
    }

    const char *suffix = len >= 5 && strcmp(raw_name + len - 5, ".smac") == 0
                         ? "" : ".smac";
    char filename[49];
    int n = snprintf(filename, sizeof filename, "%s%s", raw_name, suffix);
    if (n < 0 || (size_t)n >= sizeof filename) return -1;

    n = snprintf(out, out_sz, "%s/%s", ui->save_dir, filename);
    return n >= 0 && (size_t)n < out_sz ? 0 : -1;
}

static int show_screen(smac_ui_state *ui, smac_ui_screen screen)
{
    ui->screen = screen;
    return 1;
}

static uint8_t step_index(uint8_t index, int count, int dir)
{
    return (uint8_t)((index + count + dir) % count);
}

static void draw_dialog_header(smac_iso_assets *assets, uint32_t *fb, unsigned vw,
                               unsigned vh, smac_ui_rect panel, const char *title)
{
    smac_ui_draw_popup_chrome(assets, fb, vw, vh, panel);
    smac_ui_rect header = {panel.x + 20, panel.y + 6, panel.w - 40,
        smac_ui_text_height(assets, SMAC_ISO_FONT_UI, vw, vh, 16)};
    smac_ui_draw_label_color(assets, fb, vw, vh, header, title, 0, 0x8EAAD8FFu);
}

static const char *const prefs_labels[SMAC_UI_PREFS_ROW_COUNT] = {
    "Minimap", "Map Grid", "Confirm Actions", "Auto-Save Turn", "Pause End Turn",
    "Tile Yields", "Colony Radius", "Display Shader", "UI Scale",
    "Smart AI", "Bugfix Rules", "Pad Prompts", "Split Screen", "Graphics"
};

static const char *const prefs_buttons[SMAC_UI_PREFS_BTN_COUNT] = {"Defaults", "Close"};

static void adjust_pref(smac_ui_state *ui, int dir)
{
    switch (ui->prefs_row) {
    case 0: ui->show_minimap = !ui->show_minimap; break;
    case 1:
        ui->prefs.show_grid = !ui->prefs.show_grid;
        ui->cam.hide_grid = !ui->prefs.show_grid;
        break;
    case 2:
        ui->prefs.confirm_actions = !ui->prefs.confirm_actions;
        if (!ui->prefs.confirm_actions) {
            ui->menu_confirm_retire = 0;
            ui->orders_confirm_disband = 0;
        }
        break;
    case 3: ui->prefs.autosave_turn = !ui->prefs.autosave_turn; break;
    case 4:
        ui->prefs.pause_end_turn = !ui->prefs.pause_end_turn;
        if (!ui->prefs.pause_end_turn) ui->confirm_end_turn = 0;
        break;
    case 5:
        ui->prefs.show_yields = !ui->prefs.show_yields;
        ui->cam.show_yields = ui->prefs.show_yields;
        break;
    case 6:
        ui->prefs.colony_preview = !ui->prefs.colony_preview;
        ui->cam.colony_preview = ui->prefs.colony_preview;
        break;
    case 7:
        ui->prefs.shader_mode = (uint8_t)((ui->prefs.shader_mode + 3 + (dir < 0 ? -1 : 1)) % 3);
        break;
    case 8: {
        int scales[4] = {100, 125, 150, 200};
        int idx = 0;
        for (int i = 0; i < 4; i++) {
            if (ui->prefs.ui_scale_pct == (uint8_t)scales[i]) {
                idx = i;
                break;
            }
        }
        idx = (idx + 4 + (dir < 0 ? -1 : 1)) % 4;
        ui->prefs.ui_scale_pct = (uint8_t)scales[idx];
        break;
    }
    case 9:
        ui->prefs.smart_ai = !ui->prefs.smart_ai;
        ui->pending_smart_ai = ui->prefs.smart_ai;
        break;
    case 10:
        ui->prefs.bugfix_rules = !ui->prefs.bugfix_rules;
        ui->pending_bugfix_rules = ui->prefs.bugfix_rules;
        break;
    case 11:
        ui->prefs.pad_glyph_style = (uint8_t)((ui->prefs.pad_glyph_style + 3 + (dir < 0 ? -1 : 1)) % 3);
        ui->pad_glyph_style = ui->prefs.pad_glyph_style;
        break;
    case 12: ui->prefs.split_screen = !ui->prefs.split_screen; break;
    case 13:
        ui->prefs.graphics_mode = (uint8_t)((ui->prefs.graphics_mode + 3 + (dir < 0 ? -1 : 1)) % 3);
        ui->cam.graphics_mode = ui->prefs.graphics_mode;
        break;
    }
}

static int prefs_button(smac_ui_state *ui)
{
    if (ui->prefs_btn_idx == 1) return show_screen(ui, SMAC_UI_SCREEN_MAP);
    ui->show_minimap = 0;
    ui->prefs = (smac_ui_prefs){.show_grid = 1, .confirm_actions = 1, .ui_scale_pct = 100, .graphics_mode = 2};
    ui->cam.graphics_mode = 2;
    ui->cam.hide_grid = 0; ui->cam.show_yields = 0; ui->cam.colony_preview = 0;
    ui->pad_glyph_style = 0; ui->pending_smart_ai = 0; ui->pending_bugfix_rules = 0;
    return dialog_status(ui, "Defaults restored");
}

void smac_ui_open_prefs(smac_ui_state *ui)
{
    if (!ui) return;
    ui->screen = SMAC_UI_SCREEN_PREFS;
    ui->prefs_focus_zone = ui->prefs_row = ui->prefs_btn_idx = 0;
}

static int select_pref_pointer(smac_ui_state *ui, const smac_ui_layout *lay,
                               const smac_input_event *ev)
{
    int32_t x = (int32_t)ev->x, y = (int32_t)ev->y;
    for (uint8_t row = 0; row < SMAC_UI_PREFS_ROW_COUNT; ++row) {
        int dir = smac_ui_rect_contains(&lay->prefs_prev[row], x, y) ? -1
                : smac_ui_rect_contains(&lay->prefs_next[row], x, y) ? 1 : 0;
        if (dir != 0) {
            ui->prefs_focus_zone = 0;
            ui->prefs_row = row;
            adjust_pref(ui, dir);
            return 1;
        }
    }
    for (uint8_t btn = 0; btn < SMAC_UI_PREFS_BTN_COUNT; ++btn) {
        if (smac_ui_rect_contains(&lay->prefs_btns[btn], x, y)) {
            ui->prefs_focus_zone = 1;
            ui->prefs_btn_idx = btn;
            return prefs_button(ui);
        }
    }
    return 0;
}

int smac_ui_handle_prefs_event(smac_ui_state *ui, const smac_ui_layout *lay,
                              const smac_input_event *ev)
{
    if (!ui || !lay || !ev) return 0;

    switch (ev->cmd) {
    case SMAC_CMD_CANCEL:
    case SMAC_CMD_NAV_BACK:
    case SMAC_CMD_MENU:
        return show_screen(ui, SMAC_UI_SCREEN_MAP);
    case SMAC_CMD_CONTEXT:
        clear_pointer(ui);
        ui->prefs_focus_zone ^= 1;
        return 1;
    case SMAC_CMD_CURSOR_UP:
    case SMAC_CMD_CURSOR_DOWN:
        clear_pointer(ui);
        if (ui->prefs_focus_zone == 0) {
            int dir = ev->cmd == SMAC_CMD_CURSOR_UP ? -1 : 1;
            ui->prefs_row = step_index(ui->prefs_row, SMAC_UI_PREFS_ROW_COUNT, dir);
        }
        return 1;
    case SMAC_CMD_CURSOR_LEFT:
    case SMAC_CMD_CURSOR_RIGHT:
        clear_pointer(ui);
        if (ui->prefs_focus_zone == 0)
            adjust_pref(ui, ev->cmd == SMAC_CMD_CURSOR_LEFT ? -1 : 1);
        else
            ui->prefs_btn_idx ^= 1;
        return 1;
    case SMAC_CMD_SELECT:
        if (ui->cursor_from_pointer) return select_pref_pointer(ui, lay, ev);
        if (ui->prefs_focus_zone == 1) return prefs_button(ui);
        adjust_pref(ui, 1);
        return 1;
    default:
        return 0;
    }
}

void smac_ui_render_prefs(const smac_ui_state *ui, const smac_ui_layout *lay,
                          smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh)
{
    smac_ui_rect panel = lay->prefs_panel;
    if (panel.w <= 0 || panel.h <= 0) return;
    draw_dialog_header(assets, fb, vw, vh, panel, "Preferences");

    for (unsigned row = 0; row < SMAC_UI_PREFS_ROW_COUNT; ++row) {
        smac_ui_rect prev = lay->prefs_prev[row], next = lay->prefs_next[row];
        smac_ui_rect label = {panel.x + 20, prev.y, prev.x - panel.x - 24, prev.h};
        smac_ui_rect value = {prev.x + prev.w, prev.y, next.x - prev.x - prev.w, prev.h};
        int focused = ui->prefs_focus_zone == 0 && ui->prefs_row == row;
        char buf[32];
        const char *display;

        if (row < 7) {
            unsigned val = 0;
            switch (row) {
                case 0: val = ui->show_minimap; break;
                case 1: val = ui->prefs.show_grid; break;
                case 2: val = ui->prefs.confirm_actions; break;
                case 3: val = ui->prefs.autosave_turn; break;
                case 4: val = ui->prefs.pause_end_turn; break;
                case 5: val = ui->prefs.show_yields; break;
                case 6: val = ui->prefs.colony_preview; break;
            }
            display = val ? "On" : "Off";
        } else if (row == 7) {
            const char *modes[] = {"Sharp", "Integer", "CRT"};
            display = modes[ui->prefs.shader_mode % 3];
        } else if (row == 8) {
            snprintf(buf, sizeof buf, "%u%%", (unsigned)(ui->prefs.ui_scale_pct ? ui->prefs.ui_scale_pct : 100));
            display = buf;
        } else if (row == 9) {
            display = ui->prefs.smart_ai ? "PlusAI" : "Classic";
        } else if (row == 10) {
            display = ui->prefs.bugfix_rules ? "Community" : "Classic";
        } else if (row == 11) {
            const char *styles[] = {"Xbox", "PlayStation", "Nintendo"};
            display = styles[ui->prefs.pad_glyph_style % 3];
        } else if (row == 12) {
            display = ui->prefs.split_screen ? "On" : "Off";
        } else {
            const char *modes[] = {"Classic", "Enhanced", "Ultra"};
            display = modes[ui->prefs.graphics_mode % 3];
        }

        smac_ui_draw_label(assets, fb, vw, vh, label, prefs_labels[row], 0);
        smac_ui_draw_button(assets, fb, vw, vh, prev, "<", focused);
        smac_ui_draw_label(assets, fb, vw, vh, value, display, 1);
        smac_ui_draw_button(assets, fb, vw, vh, next, ">", focused);
    }
    for (unsigned btn = 0; btn < SMAC_UI_PREFS_BTN_COUNT; ++btn)
        smac_ui_draw_button(assets, fb, vw, vh, lay->prefs_btns[btn], prefs_buttons[btn],
                            ui->prefs_focus_zone == 1 && ui->prefs_btn_idx == btn);
}

static const char *const text_keymap[4] = {
    "ABCDEFGHIJ", "KLMNOPQRST", "UVWXYZ0123", "456789 -_."
};

static const char *const text_buttons[SMAC_UI_TEXT_BTN_COUNT] = {
    "Bksp", "Clear", "OK", "Cancel"
};

void smac_ui_open_text_entry(smac_ui_state *ui, uint8_t purpose, uint8_t return_screen,
                             uint32_t target_id, const char *initial)
{
    if (!ui) return;
    ui->screen = SMAC_UI_SCREEN_TEXT_ENTRY;
    ui->text_purpose = purpose;
    ui->text_return_screen = return_screen;
    ui->text_target_id = target_id;
    ui->text_focus_zone = ui->text_key_row = ui->text_key_col = ui->text_btn_idx = 0;

    if (!initial) initial = "";
    size_t len = 0;
    while (len < sizeof ui->text_buf - 1 && initial[len]) ++len;
    memmove(ui->text_buf, initial, len);
    ui->text_buf[len] = '\0';
}

static int cancel_text_entry(smac_ui_state *ui)
{
    if (ui->text_purpose == SMAC_UI_TEXT_RENAME_PROTO)
        ui->ws_rename_proto_id = UINT16_MAX;
    return show_screen(ui, ui->text_return_screen <= SMAC_UI_SCREEN_EDITOR
                           ? (smac_ui_screen)ui->text_return_screen : SMAC_UI_SCREEN_MAP);
}

static int submit_text_entry(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt)
{
    switch (ui->text_purpose) {
    case SMAC_UI_TEXT_RENAME_BASE:
        if (smac_world_rename_base(w, ui->text_target_id, ui->text_buf) != 0)
            return dialog_status(ui, "Invalid base name");
        ui->screen = (smac_ui_screen)ui->text_return_screen;
        return dialog_status(ui, "Base renamed");
    case SMAC_UI_TEXT_RENAME_PROTO:
        if (smac_world_rename_proto(w, w->active_faction, (uint16_t)ui->text_target_id,
                                    ui->text_buf) != 0)
            return dialog_status(ui, "Cannot rename prototype");
        ui->ws_rename_proto_id = UINT16_MAX;
        ui->screen = (smac_ui_screen)ui->text_return_screen;
        return dialog_status(ui, "Prototype renamed");
    case SMAC_UI_TEXT_SAVE_SLOT: {
        char new_path[sizeof ui->save_path], old_path[sizeof ui->save_path];
        if (join_save_slot_path(ui, ui->text_buf, new_path, sizeof new_path) != 0)
            return dialog_status(ui, "Invalid save name");

        memcpy(old_path, ui->save_path, sizeof old_path);
        strcpy(ui->save_path, new_path);
        (void)smac_ui_do_save(ui, w);
        if (strcmp(ui->status_msg, "Checkpoint saved") != 0) {
            memcpy(ui->save_path, old_path, sizeof old_path);
            ui->screen = SMAC_UI_SCREEN_TEXT_ENTRY;
            return dialog_status(ui, "Save failed");
        }
        ui->screen = SMAC_UI_SCREEN_FILES;
        return dialog_status(ui, "File saved");
    }
    case SMAC_UI_TEXT_EDITOR_BASE:
    case SMAC_UI_TEXT_EDITOR_SAVE:
    case SMAC_UI_TEXT_EDITOR_MAP_EXPORT:
    case SMAC_UI_TEXT_EDITOR_FACTION_NAME:
    case SMAC_UI_TEXT_EDITOR_LEADER_NAME:
    case SMAC_UI_TEXT_EDITOR_FACTION_SAVE:
        return smac_ui_editor_submit_text(ui, w, seats_opt);
    default:
        return show_screen(ui, SMAC_UI_SCREEN_MAP);
    }
}

static int text_button(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt)
{
    switch (ui->text_btn_idx) {
    case 0: {
        size_t len = strlen(ui->text_buf);
        if (len > 0) ui->text_buf[len - 1] = '\0';
        return 1;
    }
    case 1:
        ui->text_buf[0] = '\0';
        return 1;
    case 2:
        return submit_text_entry(ui, w, seats_opt);
    case 3:
        return cancel_text_entry(ui);
    default:
        return 0;
    }
}

static int append_text_key(smac_ui_state *ui)
{
    size_t len = strlen(ui->text_buf);
    size_t max_len = 40;
    switch (ui->text_purpose) {
    case SMAC_UI_TEXT_RENAME_PROTO:
        max_len = sizeof(((smac_sim_proto *)0)->name) - 1;
        break;
    case SMAC_UI_TEXT_RENAME_BASE:
    case SMAC_UI_TEXT_EDITOR_BASE:
        max_len = SMAC_SIM_NAME_BYTES - 1;
        break;
    case SMAC_UI_TEXT_EDITOR_FACTION_NAME:
    case SMAC_UI_TEXT_EDITOR_LEADER_NAME:
        max_len = SMAC_RULES_MAX_NAME - 1;
        break;
    }
    if (len < max_len && len < sizeof ui->text_buf - 1) {
        ui->text_buf[len] = text_keymap[ui->text_key_row][ui->text_key_col];
        ui->text_buf[len + 1] = '\0';
    }
    return 1;
}

static int select_text_pointer(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                               const smac_ui_layout *lay, const smac_input_event *ev)
{
    int32_t x = (int32_t)ev->x, y = (int32_t)ev->y;
    for (uint8_t row = 0; row < SMAC_UI_TEXT_KEY_ROWS; ++row) {
        for (uint8_t col = 0; col < SMAC_UI_TEXT_KEY_COLS; ++col) {
            if (smac_ui_rect_contains(&lay->text_keys[row][col], x, y)) {
                ui->text_focus_zone = 0;
                ui->text_key_row = row;
                ui->text_key_col = col;
                return append_text_key(ui);
            }
        }
    }
    for (uint8_t btn = 0; btn < SMAC_UI_TEXT_BTN_COUNT; ++btn) {
        if (smac_ui_rect_contains(&lay->text_btns[btn], x, y)) {
            ui->text_focus_zone = 1;
            ui->text_btn_idx = btn;
            return text_button(ui, w, seats_opt);
        }
    }
    return 0;
}

int smac_ui_handle_text_entry_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                                   const smac_ui_layout *lay, const smac_input_event *ev)
{
    if (!ui || !w || !lay || !ev) return 0;

    switch (ev->cmd) {
    case SMAC_CMD_CANCEL:
    case SMAC_CMD_NAV_BACK:
    case SMAC_CMD_MENU:
        return cancel_text_entry(ui);
    case SMAC_CMD_CONTEXT:
        clear_pointer(ui);
        ui->text_focus_zone ^= 1;
        return 1;
    case SMAC_CMD_CURSOR_UP:
    case SMAC_CMD_CURSOR_DOWN:
    case SMAC_CMD_CURSOR_LEFT:
    case SMAC_CMD_CURSOR_RIGHT: {
        clear_pointer(ui);
        int vertical = ev->cmd == SMAC_CMD_CURSOR_UP || ev->cmd == SMAC_CMD_CURSOR_DOWN;
        int dir = ev->cmd == SMAC_CMD_CURSOR_UP || ev->cmd == SMAC_CMD_CURSOR_LEFT ? -1 : 1;
        if (ui->text_focus_zone == 1)
            ui->text_btn_idx = step_index(ui->text_btn_idx, SMAC_UI_TEXT_BTN_COUNT, dir);
        else if (vertical)
            ui->text_key_row = step_index(ui->text_key_row, SMAC_UI_TEXT_KEY_ROWS, dir);
        else
            ui->text_key_col = step_index(ui->text_key_col, SMAC_UI_TEXT_KEY_COLS, dir);
        return 1;
    }
    case SMAC_CMD_SELECT:
        if (ui->cursor_from_pointer) return select_text_pointer(ui, w, seats_opt, lay, ev);
        return ui->text_focus_zone == 0 ? append_text_key(ui) : text_button(ui, w, seats_opt);
    default:
        return 0;
    }
}

void smac_ui_render_text_entry(const smac_ui_state *ui, const smac_ui_layout *lay,
                               smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh)
{
    smac_ui_rect panel = lay->text_panel;
    if (panel.w <= 0 || panel.h <= 0) return;
    const char *title;
    switch (ui->text_purpose) {
    case SMAC_UI_TEXT_RENAME_BASE: title = "Rename Base"; break;
    case SMAC_UI_TEXT_RENAME_PROTO: title = "Rename Prototype"; break;
    case SMAC_UI_TEXT_EDITOR_BASE: title = "Scenario Base Name"; break;
    case SMAC_UI_TEXT_EDITOR_SAVE: title = "Scenario Save Name"; break;
    case SMAC_UI_TEXT_EDITOR_MAP_EXPORT: title = "Map Export Filename"; break;
    case SMAC_UI_TEXT_EDITOR_FACTION_NAME: title = "Faction Name"; break;
    case SMAC_UI_TEXT_EDITOR_LEADER_NAME: title = "Faction Leader Name"; break;
    case SMAC_UI_TEXT_EDITOR_FACTION_SAVE: title = "Faction Save Filename"; break;
    default: title = "Save Slot Name"; break;
    }
    draw_dialog_header(assets, fb, vw, vh, panel, title);

    char input[sizeof ui->text_buf + 1];
    snprintf(input, sizeof input, "%s_", ui->text_buf);
    smac_ui_draw_panel(fb, vw, vh, lay->text_input_box, 0x09131EFFu, 0x314E2CFFu);
    smac_ui_draw_label(assets, fb, vw, vh, lay->text_input_box, input, 0);

    for (unsigned row = 0; row < SMAC_UI_TEXT_KEY_ROWS; ++row) {
        for (unsigned col = 0; col < SMAC_UI_TEXT_KEY_COLS; ++col) {
            char key[] = {text_keymap[row][col], '\0'};
            int focused = ui->text_focus_zone == 0 &&
                          ui->text_key_row == row && ui->text_key_col == col;
            smac_ui_draw_button(assets, fb, vw, vh, lay->text_keys[row][col], key, focused);
        }
    }
    for (unsigned btn = 0; btn < SMAC_UI_TEXT_BTN_COUNT; ++btn)
        smac_ui_draw_button(assets, fb, vw, vh, lay->text_btns[btn], text_buttons[btn],
                            ui->text_focus_zone == 1 && ui->text_btn_idx == btn);
}

/* Part 2: File Save/Load Browser */

static const char *const files_buttons[SMAC_UI_FILES_BTN_COUNT] = {
    "Prev", "Next", "Save As", "Load", "Delete", "Close"
};

static int cmp_save_name(const void *a, const void *b)
{
    return strcmp(a, b);
}

static int selected_file_path(const smac_ui_state *ui, const char *name,
                              char *out, size_t out_sz)
{
    int n = snprintf(out, out_sz, "%s/%s", ui->save_dir, name);
    if (n < 0 || (size_t)n >= out_sz) return -1;

    struct stat st;
#ifdef _WIN32
    return stat(out, &st) == 0 && S_ISREG(st.st_mode) ? 0 : -1;
#else
    return lstat(out, &st) == 0 && S_ISREG(st.st_mode) ? 0 : -1;
#endif
}

typedef struct {
    char (*names)[48];
    size_t count;
    size_t cap;
} save_list;

static void free_save_list(save_list *list)
{
    free(list->names);
    *list = (save_list){0};
}

static int is_save_filename(const char *name, size_t len)
{
    return name && name[0] != '.' && len >= 6 && len < 48 &&
           !strchr(name, '/') && !strchr(name, '\\') && strcmp(name + len - 5, ".smac") == 0;
}

static int collect_save_files(const smac_ui_state *ui, save_list *out)
{
    *out = (save_list){0};
    if (!ui || !ui->save_dir[0]) return 0;
    DIR *dir = opendir(ui->save_dir);
    if (!dir) return 0;

    struct dirent *entry;
    while (out->count < UINT16_MAX && (entry = readdir(dir)) != NULL) {
        const char *name = entry->d_name;
        size_t len = strlen(name);
        if (!is_save_filename(name, len)) continue;

        char path[512];
        if (selected_file_path(ui, name, path, sizeof path) != 0) continue;
        if (out->count == out->cap) {
            size_t cap = out->cap > UINT16_MAX / 2 ? UINT16_MAX : out->cap * 2;
            if (cap == 0) cap = 32;
            char (*names)[48] = NULL;
            if (cap <= SIZE_MAX / sizeof *names)
                names = realloc(out->names, cap * sizeof *names);
            if (!names) {
                free_save_list(out);
                closedir(dir);
                return -1;
            }
            out->names = names;
            out->cap = cap;
        }
        memcpy(out->names[out->count], name, len + 1);
        ++out->count;
    }
    closedir(dir);
    if (out->count > 1)
        qsort(out->names, out->count, sizeof out->names[0], cmp_save_name);
    return 0;
}

static size_t max_file_scroll(size_t count)
{
    return count > SMAC_UI_FILES_VISIBLE_ROWS ? count - SMAC_UI_FILES_VISIBLE_ROWS : 0;
}

static void clamp_files(uint16_t *cursor, uint16_t *scroll, size_t count)
{
    size_t top = max_file_scroll(count);
    if (*scroll < top) top = *scroll;
    size_t row = *cursor < count ? *cursor : (count ? count - 1 : 0);
    if (row < top) top = row;
    if (row >= top + SMAC_UI_FILES_VISIBLE_ROWS)
        top = row - SMAC_UI_FILES_VISIBLE_ROWS + 1;
    *cursor = (uint16_t)row;
    *scroll = (uint16_t)top;
}

static int scroll_files(smac_ui_state *ui, size_t count, int dir)
{
    ui->files_confirm_name[0] = '\0';
    size_t top = ui->files_scroll;
    if (dir < 0 && top > 0) --top;
    if (dir > 0 && top < max_file_scroll(count)) ++top;
    size_t bottom = top + SMAC_UI_FILES_VISIBLE_ROWS - 1;
    if (bottom >= count) bottom = count ? count - 1 : 0;
    ui->files_scroll = (uint16_t)top;
    if (ui->files_cursor < top) ui->files_cursor = (uint16_t)top;
    if (ui->files_cursor > bottom) ui->files_cursor = (uint16_t)bottom;
    return 1;
}

void smac_ui_open_files(smac_ui_state *ui)
{
    if (!ui) return;
    clear_pointer(ui);
    ui->screen = SMAC_UI_SCREEN_FILES;
    ui->files_confirm_name[0] = '\0';
    ui->files_focus_zone = ui->files_cursor = ui->files_scroll = ui->files_btn_idx = 0;
}

static int files_button(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                        save_list *list)
{
    char full[512];

    if (ui->files_btn_idx < 4 || ui->files_btn_idx == 5)
        ui->files_confirm_name[0] = '\0';
    switch (ui->files_btn_idx) {
    case 0:
        return scroll_files(ui, list->count, -1);
    case 1:
        return scroll_files(ui, list->count, 1);
    case 2:
        if (!ui->save_dir[0]) return dialog_status(ui, "No save directory");
        smac_ui_open_text_entry(ui, SMAC_UI_TEXT_SAVE_SLOT, SMAC_UI_SCREEN_FILES, 0, "slot1");
        return 1;
    case 3: {
        if (ui->files_cursor >= list->count ||
            selected_file_path(ui, list->names[ui->files_cursor], full, sizeof full) != 0)
            return dialog_status(ui, "No file selected");

        size_t path_len = strlen(full) + 1;
        if (path_len > sizeof ui->save_path) return dialog_status(ui, "Load failed");

        char old_path[sizeof ui->save_path];
        memcpy(old_path, ui->save_path, sizeof old_path);
        memcpy(ui->save_path, full, path_len);
        (void)smac_ui_do_load(ui, w, seats_opt);
        if (!strcmp(ui->status_msg, "No checkpoint") || !strcmp(ui->status_msg, "Load failed")) {
            memcpy(ui->save_path, old_path, sizeof old_path);
            ui->screen = SMAC_UI_SCREEN_FILES;
        }
        return 1;
    }
    case 4:
        if (ui->files_cursor >= list->count ||
            selected_file_path(ui, list->names[ui->files_cursor], full, sizeof full) != 0)
            return dialog_status(ui, "No file selected");
        if (strcmp(ui->files_confirm_name, list->names[ui->files_cursor]) != 0) {
            snprintf(ui->files_confirm_name, sizeof ui->files_confirm_name, "%s",
                     list->names[ui->files_cursor]);
            return dialog_status(ui, "Press Delete again to confirm");
        }
        ui->files_confirm_name[0] = '\0';
        if (unlink(full) != 0) return dialog_status(ui, "Delete failed");
        free_save_list(list);
        (void)collect_save_files(ui, list);
        clamp_files(&ui->files_cursor, &ui->files_scroll, list->count);
        return dialog_status(ui, "File deleted");
    case 5:
        return show_screen(ui, SMAC_UI_SCREEN_MAP);
    default:
        return 0;
    }
}

static int select_file_pointer(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                               const smac_ui_layout *lay, const smac_input_event *ev,
                               save_list *list)
{
    int32_t x = (int32_t)ev->x, y = (int32_t)ev->y;
    for (size_t row = 0; row < SMAC_UI_FILES_VISIBLE_ROWS; ++row) {
        size_t index = ui->files_scroll + row;
        if (index < list->count && smac_ui_rect_contains(&lay->files_rows[row], x, y)) {
            ui->files_confirm_name[0] = '\0';
            ui->files_focus_zone = 0;
            ui->files_cursor = (uint16_t)index;
            return 1;
        }
    }
    for (uint8_t btn = 0; btn < SMAC_UI_FILES_BTN_COUNT; ++btn) {
        if (smac_ui_rect_contains(&lay->files_btns[btn], x, y)) {
            ui->files_focus_zone = 1;
            ui->files_btn_idx = btn;
            return files_button(ui, w, seats_opt, list);
        }
    }
    return 0;
}

int smac_ui_handle_files_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                              const smac_ui_layout *lay, const smac_input_event *ev)
{
    if (!ui || !w || !lay || !ev) return 0;

    if (ev->cmd == SMAC_CMD_CANCEL || ev->cmd == SMAC_CMD_NAV_BACK || ev->cmd == SMAC_CMD_MENU) {
        ui->files_confirm_name[0] = '\0';
        return show_screen(ui, SMAC_UI_SCREEN_MAP);
    }
    if (ev->cmd == SMAC_CMD_CONTEXT) {
        ui->files_confirm_name[0] = '\0';
        clear_pointer(ui);
        ui->files_focus_zone ^= 1;
        return 1;
    }

    save_list list;
    (void)collect_save_files(ui, &list);
    size_t count = list.count;
    clamp_files(&ui->files_cursor, &ui->files_scroll, count);

    int handled = 1;
    switch (ev->cmd) {
    case SMAC_CMD_ZOOM_IN:
        scroll_files(ui, count, -1);
        break;
    case SMAC_CMD_ZOOM_OUT:
        scroll_files(ui, count, 1);
        break;
    case SMAC_CMD_PAN:
        ui->files_confirm_name[0] = '\0';
        if (ev->dy > 0.0f) scroll_files(ui, count, -1);
        if (ev->dy < 0.0f) scroll_files(ui, count, 1);
        break;
    case SMAC_CMD_CURSOR_UP:
    case SMAC_CMD_CURSOR_DOWN:
        ui->files_confirm_name[0] = '\0';
        clear_pointer(ui);
        if (ui->files_focus_zone == 0) {
            if (ev->cmd == SMAC_CMD_CURSOR_UP && ui->files_cursor > 0)
                --ui->files_cursor;
            if (ev->cmd == SMAC_CMD_CURSOR_DOWN && (size_t)ui->files_cursor + 1 < count)
                ++ui->files_cursor;
            clamp_files(&ui->files_cursor, &ui->files_scroll, count);
        }
        break;
    case SMAC_CMD_CURSOR_LEFT:
    case SMAC_CMD_CURSOR_RIGHT:
        ui->files_confirm_name[0] = '\0';
        clear_pointer(ui);
        if (ui->files_focus_zone == 1) {
            int dir = ev->cmd == SMAC_CMD_CURSOR_LEFT ? -1 : 1;
            ui->files_btn_idx = step_index(ui->files_btn_idx, SMAC_UI_FILES_BTN_COUNT, dir);
        }
        break;
    case SMAC_CMD_SELECT:
        if (ui->cursor_from_pointer) {
            handled = select_file_pointer(ui, w, seats_opt, lay, ev, &list);
        } else if (ui->files_focus_zone == 0) {
            ui->files_focus_zone = 1;
            ui->files_btn_idx = count > 0 ? 3 : 2;
        } else {
            handled = files_button(ui, w, seats_opt, &list);
        }
        break;
    default:
        handled = 0;
        break;
    }
    free_save_list(&list);
    return handled;
}

void smac_ui_render_files(const smac_ui_state *ui, const smac_ui_layout *lay,
                          smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh)
{
    smac_ui_rect panel = lay->files_panel;
    if (panel.w <= 0 || panel.h <= 0) return;

    char title[sizeof "Save/Load Files  Dir: " + 48];
    snprintf(title, sizeof title, "Save/Load Files  Dir: %.48s",
             ui->save_dir[0] ? ui->save_dir : "None");
    draw_dialog_header(assets, fb, vw, vh, panel, title);

    save_list list;
    (void)collect_save_files(ui, &list);
    size_t count = list.count;
    uint16_t cursor = ui->files_cursor, scroll = ui->files_scroll;
    clamp_files(&cursor, &scroll, count);

    if (count == 0) {
        const char *empty = ui->save_dir[0] ? "No saved files" : "Set save directory first";
        smac_ui_draw_label(assets, fb, vw, vh, lay->files_rows[0], empty, 0);
    }
    for (size_t row = 0; row < SMAC_UI_FILES_VISIBLE_ROWS && scroll + row < count; ++row) {
        size_t index = scroll + row;
        smac_ui_draw_button(assets, fb, vw, vh, lay->files_rows[row], list.names[index],
                            ui->files_focus_zone == 0 && cursor == index);
    }
    for (unsigned btn = 0; btn < SMAC_UI_FILES_BTN_COUNT; ++btn) {
        const char *label = btn == 4 && ui->files_confirm_name[0] != '\0'
            ? "Confirm?" : files_buttons[btn];
        smac_ui_draw_button(assets, fb, vw, vh, lay->files_btns[btn], label,
                            ui->files_focus_zone == 1 && ui->files_btn_idx == btn);
    }
    free_save_list(&list);
}
