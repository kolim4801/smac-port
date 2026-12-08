#define _POSIX_C_SOURCE 200809L
#include "ui/internal.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static void scan_mods_dir(const char *root, smac_ui_state *ui) {
    if (!root || root[0] == '\0') return;

    char mods_dir[512];
    int n = snprintf(mods_dir, sizeof mods_dir, "%s/Mods", root);
    if (n < 0 || (size_t)n >= sizeof mods_dir) return;

    DIR *d = opendir(mods_dir);
    if (!d) return;

    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        if (strchr(ent->d_name, '/') || strchr(ent->d_name, '\\')) continue;

        char full[640];
        int fn = snprintf(full, sizeof full, "%s/%s", mods_dir, ent->d_name);
        if (fn < 0 || (size_t)fn >= sizeof full) continue;

        struct stat st;
        if (stat(full, &st) == 0 && S_ISDIR(st.st_mode)) {
            int exists = 0;
            for (int i = 0; i < ui->mods_count; ++i) {
                if (strcmp(ui->mods_names[i], ent->d_name) == 0) {
                    exists = 1;
                    break;
                }
            }
            if (!exists && ui->mods_count < 16) {
                snprintf(ui->mods_names[ui->mods_count], 64, "%.63s", ent->d_name);
                ui->mods_count++;
            }
        }
    }
    closedir(d);
}

static int cmp_mod_name(const void *a, const void *b) {
    return strcmp((const char *)a, (const char *)b);
}

void smac_ui_open_mods(smac_ui_state *ui) {
    ui->mods_focus_zone = 0;
    ui->mods_cursor = 0;
    ui->mods_btn_idx = 0;
    ui->mods_count = 0;
    memset(ui->mods_enabled, 0, sizeof ui->mods_enabled);
    for (int i = 0; i < 16; ++i) {
        ui->mods_names[i][0] = '\0';
    }
    ui->screen = SMAC_UI_SCREEN_MODS;

    scan_mods_dir(ui->data_dir, ui);
    scan_mods_dir(ui->save_dir, ui);
    if (ui->mods_count > 1) {
        qsort(ui->mods_names, ui->mods_count, sizeof ui->mods_names[0], cmp_mod_name);
    }

    if (ui->save_dir[0] != '\0') {
        char cfg_path[640];
        int n = snprintf(cfg_path, sizeof cfg_path, "%s/mods.cfg", ui->save_dir);
        if (n > 0 && (size_t)n < sizeof cfg_path) {
            FILE *f = fopen(cfg_path, "r");
            if (f) {
                char line[128];
                int next_slot = 0;
                while (fgets(line, sizeof line, f)) {
                    size_t len = strlen(line);
                    while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) {
                        line[--len] = '\0';
                    }
                    if (len == 0) continue;
                    int found = -1;
                    for (int i = next_slot; i < ui->mods_count; ++i) {
                        if (strcmp(ui->mods_names[i], line) == 0) {
                            found = i;
                            break;
                        }
                    }
                    if (found >= 0) {
                        if (found > next_slot) {
                            char tmp[64];
                            memcpy(tmp, ui->mods_names[found], 64);
                            memmove(&ui->mods_names[next_slot + 1], &ui->mods_names[next_slot], (size_t)(found - next_slot) * 64u);
                            memcpy(ui->mods_names[next_slot], tmp, 64);
                        }
                        ui->mods_enabled[next_slot] = 1;
                        next_slot++;
                    }
                }
                fclose(f);
            }
        }
    }
}

static void save_mods_cfg(smac_ui_state *ui) {
    if (ui->save_dir[0] == '\0') {
        snprintf(ui->status_msg, sizeof ui->status_msg, "No save directory for mods.cfg");
        return;
    }
    char cfg_path[640];
    int n = snprintf(cfg_path, sizeof cfg_path, "%s/mods.cfg", ui->save_dir);
    if (n <= 0 || (size_t)n >= sizeof cfg_path) {
        snprintf(ui->status_msg, sizeof ui->status_msg, "Failed to save mods.cfg");
        return;
    }

    FILE *f = fopen(cfg_path, "w");
    if (!f) {
        snprintf(ui->status_msg, sizeof ui->status_msg, "Failed to save mods.cfg");
        return;
    }
    int err = 0;
    for (int i = 0; i < ui->mods_count; ++i) {
        if (ui->mods_enabled[i]) {
            if (fprintf(f, "%s\n", ui->mods_names[i]) < 0) {
                err = 1;
                break;
            }
        }
    }
    int bad = err || ferror(f);
    if (fclose(f) != 0) bad = 1;
    if (!bad) {
        ui->mods_apply_requested = 1;
        snprintf(ui->status_msg, sizeof ui->status_msg, "Mod stack saved (applied on launch)");
    } else {
        snprintf(ui->status_msg, sizeof ui->status_msg, "Failed to save mods.cfg");
    }
}

int smac_ui_handle_mods_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                              const smac_ui_layout *lay, const smac_input_event *ev) {
    (void)w; (void)seats_opt;

    if (ev->cmd == SMAC_CMD_CANCEL || ev->cmd == SMAC_CMD_NAV_BACK || ev->cmd == SMAC_CMD_MENU) {
        ui->screen = SMAC_UI_SCREEN_MAP;
        return 1;
    }

    if (ev->cmd == SMAC_CMD_CONTEXT) {
        ui->mods_focus_zone ^= 1;
        return 1;
    }

    if (ev->cmd == SMAC_CMD_CURSOR_UP || (ui->mods_focus_zone == 1 && ev->cmd == SMAC_CMD_CURSOR_LEFT)) {
        if (ui->mods_focus_zone == 0 && ui->mods_count > 0) {
            ui->mods_cursor = (uint8_t)((ui->mods_cursor + ui->mods_count - 1) % ui->mods_count);
        } else if (ui->mods_focus_zone == 1) {
            ui->mods_btn_idx = (uint8_t)((ui->mods_btn_idx + SMAC_UI_MODS_BTN_COUNT - 1) % SMAC_UI_MODS_BTN_COUNT);
        }
        return 1;
    }
    if (ev->cmd == SMAC_CMD_CURSOR_DOWN || (ui->mods_focus_zone == 1 && ev->cmd == SMAC_CMD_CURSOR_RIGHT)) {
        if (ui->mods_focus_zone == 0 && ui->mods_count > 0) {
            ui->mods_cursor = (uint8_t)((ui->mods_cursor + 1) % ui->mods_count);
        } else if (ui->mods_focus_zone == 1) {
            ui->mods_btn_idx = (uint8_t)((ui->mods_btn_idx + 1) % SMAC_UI_MODS_BTN_COUNT);
        }
        return 1;
    }

    if (ev->cmd == SMAC_CMD_SELECT) {
        int scroll = ui->mods_cursor >= SMAC_UI_MODS_VISIBLE_ROWS ? (int)ui->mods_cursor - SMAC_UI_MODS_VISIBLE_ROWS + 1 : 0;
        if (ui->cursor_from_pointer) {
            for (int i = 0; i < SMAC_UI_MODS_VISIBLE_ROWS; ++i) {
                int idx = scroll + i;
                if (idx < ui->mods_count && smac_ui_rect_contains(&lay->mods_rows[i], (int32_t)ev->x, (int32_t)ev->y)) {
                    ui->mods_focus_zone = 0;
                    ui->mods_cursor = (uint8_t)idx;
                    ui->mods_enabled[idx] ^= 1;
                    return 1;
                }
            }
            for (int b = 0; b < SMAC_UI_MODS_BTN_COUNT; ++b) {
                if (smac_ui_rect_contains(&lay->mods_btns[b], (int32_t)ev->x, (int32_t)ev->y)) {
                    ui->mods_focus_zone = 1;
                    ui->mods_btn_idx = (uint8_t)b;
                    goto execute_btn;
                }
            }
        } else {
            if (ui->mods_focus_zone == 0) {
                if (ui->mods_count > 0 && ui->mods_cursor < ui->mods_count) ui->mods_enabled[ui->mods_cursor] ^= 1;
            } else {
execute_btn:;
                int act = ui->mods_btn_idx;
                if (act == 0) { /* Toggle */
                    if (ui->mods_count > 0 && ui->mods_cursor < ui->mods_count) ui->mods_enabled[ui->mods_cursor] ^= 1;
                } else if (act == 1) { /* Up */
                    if (ui->mods_count > 0 && ui->mods_cursor > 0 && ui->mods_cursor < ui->mods_count) {
                        char tmp[64];
                        uint8_t tmpe = ui->mods_enabled[ui->mods_cursor];
                        memcpy(tmp, ui->mods_names[ui->mods_cursor], 64);
                        memcpy(ui->mods_names[ui->mods_cursor], ui->mods_names[ui->mods_cursor - 1], 64);
                        ui->mods_enabled[ui->mods_cursor] = ui->mods_enabled[ui->mods_cursor - 1];
                        memcpy(ui->mods_names[ui->mods_cursor - 1], tmp, 64);
                        ui->mods_enabled[ui->mods_cursor - 1] = tmpe;
                        ui->mods_cursor--;
                    }
                } else if (act == 2) { /* Down */
                    if (ui->mods_count > 0 && (int)ui->mods_cursor < (int)ui->mods_count - 1) {
                        char tmp[64];
                        uint8_t tmpe = ui->mods_enabled[ui->mods_cursor];
                        memcpy(tmp, ui->mods_names[ui->mods_cursor], 64);
                        memcpy(ui->mods_names[ui->mods_cursor], ui->mods_names[ui->mods_cursor + 1], 64);
                        ui->mods_enabled[ui->mods_cursor] = ui->mods_enabled[ui->mods_cursor + 1];
                        memcpy(ui->mods_names[ui->mods_cursor + 1], tmp, 64);
                        ui->mods_enabled[ui->mods_cursor + 1] = tmpe;
                        ui->mods_cursor++;
                    }
                } else if (act == 3) { /* Apply */
                    save_mods_cfg(ui);
                } else if (act == 4) { /* Close */
                    ui->screen = SMAC_UI_SCREEN_MAP;
                }
            }
            return 1;
        }
    }

    return 0;
}

void smac_ui_render_mods(const smac_ui_state *ui, const smac_ui_layout *lay,
                         smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh) {
    smac_ui_rect panel = lay->mods_panel;
    if (panel.w <= 0 || panel.h <= 0) return;

    smac_ui_draw_popup_chrome(assets, fb, vw, vh, panel);
    smac_ui_rect header = {panel.x + 20, panel.y + 6, panel.w - 40,
                           smac_ui_text_height(assets, SMAC_ISO_FONT_UI, vw, vh, 16)};
    smac_ui_draw_label_color(assets, fb, vw, vh, header, "Mod Overlays", 0, 0x8EAAD8FFu);

    int scroll = ui->mods_cursor >= SMAC_UI_MODS_VISIBLE_ROWS ? (int)ui->mods_cursor - SMAC_UI_MODS_VISIBLE_ROWS + 1 : 0;
    for (int i = 0; i < SMAC_UI_MODS_VISIBLE_ROWS; ++i) {
        int idx = scroll + i;
        char buf[128];
        if (ui->mods_count == 0) {
            if (i == 0) {
                smac_ui_draw_button(assets, fb, vw, vh, lay->mods_rows[i], "No Mods/ folders found", 0);
            }
        } else if (idx < ui->mods_count) {
            snprintf(buf, sizeof buf, "[%s] %s", ui->mods_enabled[idx] ? "X" : " ", ui->mods_names[idx]);
            int focused = (ui->mods_focus_zone == 0 && ui->mods_cursor == idx);
            smac_ui_draw_button(assets, fb, vw, vh, lay->mods_rows[i], buf, focused);
        }
    }

    static const char *const btn_names[SMAC_UI_MODS_BTN_COUNT] = {
        "Toggle", "Up", "Down", "Apply", "Close"
    };
    for (int b = 0; b < SMAC_UI_MODS_BTN_COUNT; ++b) {
        int focused = (ui->mods_focus_zone == 1 && ui->mods_btn_idx == b);
        smac_ui_draw_button(assets, fb, vw, vh, lay->mods_btns[b], btn_names[b], focused);
    }
}
