#include "ui/internal.h"
#include <stdio.h>
#include <string.h>

void smac_ui_open_multiplayer(smac_ui_state *ui)
{
    ui->screen = SMAC_UI_SCREEN_MULTIPLAYER;
    ui->mp_focus_zone = 0;
    ui->mp_cursor = 0;
    ui->mp_btn_idx = 0;

    if (ui->mp_port == 0) {
        ui->mp_port = 7744;
    }

    if (!ui->mp_player_name[0]) {
        snprintf(ui->mp_player_name, sizeof(ui->mp_player_name), "Commander");
    }

    if (!ui->mp_host[0]) {
        snprintf(ui->mp_host, sizeof(ui->mp_host), "127.0.0.1");
    }

    snprintf(ui->mp_status, sizeof(ui->mp_status), "LAN TCP (%u) / PBEM Ready", (unsigned)ui->mp_port);
}

int smac_ui_handle_multiplayer_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt, const smac_ui_layout *lay, const smac_input_event *ev)
{
    (void)w;
    (void)seats_opt;

    if (ev->cmd == SMAC_CMD_CANCEL || ev->cmd == SMAC_CMD_NAV_BACK || ev->cmd == SMAC_CMD_MENU) {
        ui->screen = SMAC_UI_SCREEN_MAP;
        return 1;
    }

    if (ev->cmd == SMAC_CMD_CURSOR_RIGHT || ev->cmd == SMAC_CMD_CURSOR_DOWN) {
        if (ui->mp_btn_idx < SMAC_UI_MP_BTN_COUNT - 1) {
            ui->mp_btn_idx++;
            return 1;
        }
    } else if (ev->cmd == SMAC_CMD_CURSOR_LEFT || ev->cmd == SMAC_CMD_CURSOR_UP) {
        if (ui->mp_btn_idx > 0) {
            ui->mp_btn_idx--;
            return 1;
        }
    } else if (ev->cmd == SMAC_CMD_SELECT) {
        int clicked_idx = -1;
        if (ui->cursor_from_pointer) {
            for (int b = 0; b < SMAC_UI_MP_BTN_COUNT; ++b) {
                if (smac_ui_rect_contains(&lay->mp_btns[b], (int32_t)ev->x, (int32_t)ev->y)) {
                    clicked_idx = b;
                    break;
                }
            }
        } else {
            clicked_idx = ui->mp_btn_idx;
        }

        if (clicked_idx >= 0 && clicked_idx < SMAC_UI_MP_BTN_COUNT) {
            if (clicked_idx == SMAC_UI_MP_BTN_COUNT - 1) {
                ui->screen = SMAC_UI_SCREEN_MAP;
                return 1;
            } else {
                const char *btn_labels[] = {"Host LAN", "Discover", "Join LAN", "PBEM Save", "PBEM Load", "Close"};
                snprintf(ui->mp_status, sizeof(ui->mp_status), "Action: %s (Not implemented)", btn_labels[clicked_idx]);
                return 1;
            }
        }
    }

    return 0;
}

void smac_ui_render_multiplayer(const smac_ui_state *ui, const smac_ui_layout *lay, smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh)
{
    if (!ui || !lay || lay->mp_panel.w <= 0 || lay->mp_panel.h <= 0) {
        return;
    }

    const char *btn_labels[] = {"Host LAN", "Discover", "Join LAN", "PBEM Save", "PBEM Load", "Close"};
    char buf[256];

    smac_ui_draw_popup_chrome(assets, fb, vw, vh, lay->mp_panel);

    smac_ui_rect header_rect = {
        lay->mp_panel.x + 20,
        lay->mp_panel.y + 6,
        lay->mp_panel.w - 40,
        smac_ui_text_height(assets, SMAC_ISO_FONT_UI, (int)vw, (int)vh, 16)
    };
    smac_ui_draw_label_color(assets, fb, vw, vh, header_rect, "Multiplayer (LAN / PBEM)", 0, 0x8EAAD8FFu);

    snprintf(buf, sizeof(buf), "Player: %s", ui->mp_player_name);
    smac_ui_draw_label(assets, fb, vw, vh, lay->mp_rows[0], buf, 0);

    snprintf(buf, sizeof(buf), "Host: %s:%u", ui->mp_host, (unsigned)ui->mp_port);
    smac_ui_draw_label(assets, fb, vw, vh, lay->mp_rows[1], buf, 0);

    snprintf(buf, sizeof(buf), "Status: %s", ui->mp_status);
    smac_ui_draw_label(assets, fb, vw, vh, lay->mp_rows[2], buf, 0);

    snprintf(buf, sizeof(buf), "Peers: %d", ui->mp_peer_count);
    smac_ui_draw_label(assets, fb, vw, vh, lay->mp_rows[3], buf, 0);

    for (int i = 0; i < SMAC_UI_MP_BTN_COUNT; ++i) {
        smac_ui_draw_button(assets, fb, vw, vh, lay->mp_btns[i], btn_labels[i], (i == ui->mp_btn_idx));
    }
}
