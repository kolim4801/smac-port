/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/internal.h"

#include <stdio.h>

static const char *const hotseat_buttons[SMAC_UI_HOTSEAT_BTN_COUNT] = {
    "Prev", "Next", "Adopt", "Release", "Share", "Close"
};

static int collect_devices(const smac_seats *seats, int devs[SMAC_INPUT_MAX_DEVICES])
{
    int count = 0;
    if (seats) {
        for (int i = 0; i < SMAC_INPUT_MAX_DEVICES; ++i)
            if (seats->dev[i].in_use) devs[count++] = i;
    }
    return count;
}

static void clear_pointer(smac_ui_state *ui)
{
    ui->cursor_from_pointer = 0;
    ui->pointer_device = -1;
}

static void snapshot_seats(smac_ui_state *ui, const smac_seats *seats)
{
    ui->seat_snapshot = *seats;
    ui->has_seat_snapshot = 1;
}

static int max_scroll(int count)
{
    return count > SMAC_UI_HOTSEAT_VISIBLE_ROWS ? count - SMAC_UI_HOTSEAT_VISIBLE_ROWS : 0;
}

static void clamp_list(uint8_t *cursor, uint8_t *scroll, int count)
{
    int row = *cursor < count ? *cursor : (count ? count - 1 : 0);
    int top = max_scroll(count);
    if (*scroll < top) top = *scroll;
    if (row < top) top = row;
    if (row >= top + SMAC_UI_HOTSEAT_VISIBLE_ROWS)
        top = row - SMAC_UI_HOTSEAT_VISIBLE_ROWS + 1;
    *cursor = (uint8_t)row;
    *scroll = (uint8_t)top;
}

static int scroll_devices(smac_ui_state *ui, int count, int dir)
{
    int top = ui->hotseat_scroll + dir;
    int limit = max_scroll(count);
    if (top < 0) top = 0;
    if (top > limit) top = limit;

    int bottom = top + SMAC_UI_HOTSEAT_VISIBLE_ROWS - 1;
    if (bottom >= count) bottom = count ? count - 1 : 0;
    ui->hotseat_scroll = (uint8_t)top;
    if (ui->hotseat_cursor < top) ui->hotseat_cursor = (uint8_t)top;
    if (ui->hotseat_cursor > bottom) ui->hotseat_cursor = (uint8_t)bottom;
    return 1;
}

static int hotseat_status(smac_ui_state *ui, const char *msg)
{
    snprintf(ui->status_msg, sizeof ui->status_msg, "%s", msg);
    return 1;
}

static int close_hotseat(smac_ui_state *ui)
{
    ui->screen = SMAC_UI_SCREEN_MAP;
    return 1;
}

static int activate_button(smac_ui_state *ui, const smac_world *w, smac_seats *seats_opt,
                           const int devs[SMAC_INPUT_MAX_DEVICES], int count)
{
    int btn = ui->hotseat_btn_idx;
    switch (btn) {
    case 0: return scroll_devices(ui, count, -1);
    case 1: return scroll_devices(ui, count, 1);
    case 5: return close_hotseat(ui);
    case 2:
    case 3:
    case 4: break;
    default: return 0;
    }

    unsigned active = w->active_faction < SMAC_SIM_MAX_FACTIONS
                      ? w->factions[w->active_faction].hotseat_seat : 0;
    if (!seats_opt || !active || !count || ui->hotseat_cursor >= count)
        return hotseat_status(ui, "No device selected");

    int dev_idx = devs[ui->hotseat_cursor];
    const smac_device *dev = &seats_opt->dev[dev_idx];
    if (btn == 3) {
        if (dev->player != active) return hotseat_status(ui, "Not your device");
        smac_seats_adopt(seats_opt, dev_idx, 0);
        snapshot_seats(ui, seats_opt);
        if (!smac_seats_has_player_device(seats_opt, active)) {
            (void)smac_ui_sync_seats(ui, w, seats_opt);
            ui->reconnect_return_screen = SMAC_UI_SCREEN_MAP;
            return 1;
        }
        return hotseat_status(ui, "Device released");
    }

    if (dev->player != 0 && dev->player != active && (btn == 4 || !dev->shared))
        return hotseat_status(ui, "Device owned by another seat");
    if (btn == 2) {
        smac_seats_adopt(seats_opt, dev_idx, active);
        snapshot_seats(ui, seats_opt);
        return hotseat_status(ui, "Device adopted");
    }
    smac_seats_set_shared(seats_opt, dev_idx, !dev->shared);
    snapshot_seats(ui, seats_opt);
    return hotseat_status(ui, dev->shared ? "Device set shared" : "Device set dedicated");
}

void smac_ui_open_hotseat(smac_ui_state *ui, const smac_seats *seats_opt)
{
    if (!ui) return;
    clear_pointer(ui);
    if (seats_opt) snapshot_seats(ui, seats_opt);
    ui->screen = SMAC_UI_SCREEN_HOTSEAT;
    ui->hotseat_focus_zone = ui->hotseat_cursor = ui->hotseat_scroll = ui->hotseat_btn_idx = 0;
}

static int select_pointer(smac_ui_state *ui, const smac_ui_layout *lay,
                          const smac_input_event *ev, int count)
{
    int32_t x = (int32_t)ev->x, y = (int32_t)ev->y;
    for (int row = 0; row < SMAC_UI_HOTSEAT_VISIBLE_ROWS && ui->hotseat_scroll + row < count;
         ++row) {
        if (smac_ui_rect_contains(&lay->hotseat_rows[row], x, y)) {
            ui->hotseat_focus_zone = 0;
            ui->hotseat_cursor = (uint8_t)(ui->hotseat_scroll + row);
            return 1;
        }
    }
    for (uint8_t btn = 0; btn < SMAC_UI_HOTSEAT_BTN_COUNT; ++btn) {
        if (smac_ui_rect_contains(&lay->hotseat_btns[btn], x, y)) {
            ui->hotseat_focus_zone = 1;
            ui->hotseat_btn_idx = btn;
            return 1;
        }
    }
    return 0;
}

int smac_ui_handle_hotseat_event(smac_ui_state *ui, const smac_world *w,
                                 smac_seats *seats_opt, const smac_ui_layout *lay,
                                 const smac_input_event *ev)
{
    if (!ui || !w || !lay || !ev) return 0;
    if (ev->cmd == SMAC_CMD_CANCEL || ev->cmd == SMAC_CMD_NAV_BACK || ev->cmd == SMAC_CMD_MENU)
        return close_hotseat(ui);
    if (ev->cmd == SMAC_CMD_CONTEXT) {
        clear_pointer(ui);
        ui->hotseat_focus_zone ^= 1;
        return 1;
    }

    if (seats_opt) snapshot_seats(ui, seats_opt);
    const smac_seats *seats = seats_opt ? seats_opt :
                             (ui->has_seat_snapshot ? &ui->seat_snapshot : NULL);
    int devs[SMAC_INPUT_MAX_DEVICES];
    int count = collect_devices(seats, devs);
    clamp_list(&ui->hotseat_cursor, &ui->hotseat_scroll, count);

    switch (ev->cmd) {
    case SMAC_CMD_ZOOM_IN:
        return scroll_devices(ui, count, -1);
    case SMAC_CMD_ZOOM_OUT:
        return scroll_devices(ui, count, 1);
    case SMAC_CMD_PAN:
        if (ev->dy > 0.0f) return scroll_devices(ui, count, -1);
        if (ev->dy < 0.0f) return scroll_devices(ui, count, 1);
        return 1;
    case SMAC_CMD_CURSOR_UP:
    case SMAC_CMD_CURSOR_DOWN:
        clear_pointer(ui);
        if (ui->hotseat_focus_zone == 0) {
            if (ev->cmd == SMAC_CMD_CURSOR_UP && ui->hotseat_cursor > 0)
                --ui->hotseat_cursor;
            if (ev->cmd == SMAC_CMD_CURSOR_DOWN && ui->hotseat_cursor + 1 < count)
                ++ui->hotseat_cursor;
            clamp_list(&ui->hotseat_cursor, &ui->hotseat_scroll, count);
        }
        return 1;
    case SMAC_CMD_CURSOR_LEFT:
    case SMAC_CMD_CURSOR_RIGHT:
        clear_pointer(ui);
        if (ui->hotseat_focus_zone == 1) {
            int dir = ev->cmd == SMAC_CMD_CURSOR_LEFT ? -1 : 1;
            ui->hotseat_btn_idx = (uint8_t)((ui->hotseat_btn_idx + SMAC_UI_HOTSEAT_BTN_COUNT + dir)
                                            % SMAC_UI_HOTSEAT_BTN_COUNT);
        }
        return 1;
    case SMAC_CMD_SELECT:
        if (ui->cursor_from_pointer) {
            if (!select_pointer(ui, lay, ev, count)) return 0;
            if (ui->hotseat_focus_zone == 0) return 1;
        } else if (ui->hotseat_focus_zone == 0) {
            ui->hotseat_focus_zone = 1;
            ui->hotseat_btn_idx = count > 0 ? 2 : 5;
            return 1;
        }
        return activate_button(ui, w, seats_opt, devs, count);
    default:
        return 0;
    }
}

void smac_ui_render_hotseat(const smac_ui_state *ui, const smac_ui_layout *lay,
                            smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh)
{
    smac_ui_rect panel = lay->hotseat_panel;
    if (panel.w <= 0 || panel.h <= 0) return;
    smac_ui_draw_popup_chrome(assets, fb, vw, vh, panel);
    smac_ui_rect header = {panel.x + 20, panel.y + 6, panel.w - 40,
        smac_ui_text_height(assets, SMAC_ISO_FONT_UI, vw, vh, 16)};
    smac_ui_draw_label_color(assets, fb, vw, vh, header, "Hotseat Seats", 0, 0x8EAAD8FFu);

    const smac_seats *seats = ui->has_seat_snapshot ? &ui->seat_snapshot : NULL;
    int devs[SMAC_INPUT_MAX_DEVICES];
    int count = collect_devices(seats, devs);
    uint8_t cursor = ui->hotseat_cursor, scroll = ui->hotseat_scroll;
    clamp_list(&cursor, &scroll, count);

    if (count == 0)
        smac_ui_draw_label(assets, fb, vw, vh, lay->hotseat_rows[0], "No devices registered", 0);
    for (int row = 0; row < SMAC_UI_HOTSEAT_VISIBLE_ROWS && scroll + row < count; ++row) {
        int index = scroll + row;
        const smac_device *dev = &seats->dev[devs[index]];
        const char *kind = dev->kind == SMAC_DEV_CONTROLLER ? "[PAD]" :
                           dev->kind == SMAC_DEV_TOUCH ? "[TCH]" : "[M/K]";
        const char *shared = dev->shared ? " (Shared)" : "";
        char label[80];
        if (dev->player)
            snprintf(label, sizeof label, "%s %.*s -> Seat %u%s", kind, (int)sizeof dev->name,
                     dev->name, dev->player, shared);
        else
            snprintf(label, sizeof label, "%s %.*s Unowned%s", kind, (int)sizeof dev->name,
                     dev->name, shared);
        smac_ui_draw_button(assets, fb, vw, vh, lay->hotseat_rows[row], label,
                            ui->hotseat_focus_zone == 0 && cursor == index);
    }
    for (unsigned btn = 0; btn < SMAC_UI_HOTSEAT_BTN_COUNT; ++btn)
        smac_ui_draw_button(assets, fb, vw, vh, lay->hotseat_btns[btn], hotseat_buttons[btn],
                            ui->hotseat_focus_zone == 1 && ui->hotseat_btn_idx == btn);
}
