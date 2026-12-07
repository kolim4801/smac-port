/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/internal.h"

static int32_t min_i32(int32_t a, int32_t b)
{
    return a < b ? a : b;
}

static int32_t max_i32(int32_t a, int32_t b)
{
    return a > b ? a : b;
}

static void layout_socio(smac_ui_layout *out, int32_t W, int32_t H)
{
    int32_t w = min_i32(W - 16, 600), h = min_i32(H - 16, 420);
    if (w < 100 || h < 120) return;
    int32_t x = (W - w) / 2, y = (H - h) / 2;
    out->socio_panel = (smac_ui_rect){x, y, w, h};

    int32_t gap = 4;
    int32_t label_w = min_i32(104, w / 5);
    int32_t cell_w = (w - 24 - label_w - 3 * gap) / 4;
    int32_t row_h = min_i32(38, (h - 72) / (SMAC_RULES_SOCIO_CATEGORIES + 3));
    int32_t row_y = y + 32;
    for (int32_t cat = 0; cat < SMAC_RULES_SOCIO_CATEGORIES; ++cat) {
        for (int32_t slot = 0; slot < 4; ++slot) {
            out->socio_cells[cat][slot] = (smac_ui_rect){
                x + 12 + label_w + slot * (cell_w + gap), row_y, cell_w, row_h - gap
            };
        }
        row_y += row_h;
    }

    int32_t arrow_w = min_i32(32, w / 8);
    for (int32_t row = 0; row < 3; ++row) {
        out->socio_alloc_dec[row] = (smac_ui_rect){
            x + 12 + label_w, row_y, arrow_w, row_h - gap
        };
        out->socio_alloc_inc[row] = (smac_ui_rect){
            x + w - 12 - arrow_w, row_y, arrow_w, row_h - gap
        };
        row_y += row_h;
    }
    int32_t btn_w = min_i32(104, (w - 24 - gap) / 2);
    int32_t btn_y = y + h - 36;
    out->socio_apply_btn = (smac_ui_rect){x + w - 12 - 2 * btn_w - gap, btn_y, btn_w, 28};
    out->socio_close_btn = (smac_ui_rect){x + w - 12 - btn_w, btn_y, btn_w, 28};
}

static void layout_workshop(smac_ui_layout *out, int32_t W, int32_t H)
{
    int32_t w = min_i32(W - 16, 620), h = min_i32(H - 16, 420);
    if (w < 100 || h < 120) return;
    int32_t x = (W - w) / 2, y = (H - h) / 2;
    out->ws_panel = (smac_ui_rect){x, y, w, h};

    int32_t body_y = y + 36;
    int32_t body_h = h - 80;
    int32_t list_w = (w - 32) / 2;
    int32_t row_h = min_i32(32, body_h / SMAC_UI_WS_VISIBLE_ROWS);
    for (int32_t row = 0; row < SMAC_UI_WS_VISIBLE_ROWS; ++row) {
        out->ws_proto_rows[row] = (smac_ui_rect){
            x + 12, body_y + row * row_h, list_w, row_h - 2
        };
    }

    int32_t arrow_w = min_i32(28, list_w / 4);
    row_h = min_i32(38, body_h / SMAC_UI_WS_COMP_COUNT);
    for (int32_t row = 0; row < SMAC_UI_WS_COMP_COUNT; ++row) {
        int32_t row_y = body_y + row * row_h;
        out->ws_comp_prev[row] = (smac_ui_rect){
            x + 20 + list_w, row_y, arrow_w, row_h - 2
        };
        out->ws_comp_next[row] = (smac_ui_rect){
            x + w - 12 - arrow_w, row_y, arrow_w, row_h - 2
        };
    }

    int32_t gap = 4;
    int32_t btn_w = (w - 24 - (SMAC_UI_WS_BTN_COUNT - 1) * gap) / SMAC_UI_WS_BTN_COUNT;
    for (int32_t i = 0; i < SMAC_UI_WS_BTN_COUNT; ++i) {
        out->ws_btns[i] = (smac_ui_rect){
            x + 12 + i * (btn_w + gap), y + h - 36, btn_w, 28
        };
    }
}

static smac_ui_rect layout_screen_panel(int32_t W, int32_t H)
{
    int32_t w = min_i32(W - 16, 620), h = min_i32(H - 16, 420);
    return (smac_ui_rect){(W - w) / 2, (H - h) / 2, w, h};
}

static void layout_rows(smac_ui_rect area, smac_ui_rect *rows, int32_t count)
{
    int32_t pitch = min_i32(34, area.h / count);
    for (int32_t i = 0; i < count; ++i) {
        rows[i] = (smac_ui_rect){
            area.x, area.y + i * pitch, area.w, pitch - 2
        };
    }
}

static void layout_screen_rows(smac_ui_rect panel, int32_t width,
                               smac_ui_rect *rows, int32_t count)
{
    layout_rows((smac_ui_rect){panel.x + 12, panel.y + 36, width, panel.h - 80},
                rows, count);
}

static void layout_screen_arrows(smac_ui_rect panel, int32_t list_w,
                                 smac_ui_rect *prev, smac_ui_rect *next, int32_t count)
{
    int32_t arrow_w = 28;
    layout_screen_rows(panel, arrow_w, prev, count);
    for (int32_t i = 0; i < count; ++i) {
        prev[i].x += list_w + 8;
        next[i] = prev[i];
        next[i].x = panel.x + panel.w - 12 - arrow_w;
    }
}

static void layout_columns(smac_ui_rect area, smac_ui_rect *items, int32_t count)
{
    int32_t gap = 4;
    int32_t width = (area.w - (count - 1) * gap) / count;
    for (int32_t i = 0; i < count; ++i) {
        items[i] = (smac_ui_rect){
            area.x + i * (width + gap), area.y, width, area.h
        };
    }
}

static void layout_screen_buttons(smac_ui_rect panel, smac_ui_rect *buttons, int32_t count)
{
    layout_columns((smac_ui_rect){panel.x + 12, panel.y + panel.h - 36,
                                  panel.w - 24, 28}, buttons, count);
}

static void layout_diplo(smac_ui_layout *out, int32_t W, int32_t H)
{
    smac_ui_rect panel = layout_screen_panel(W, H);
    if (panel.w < 160 || panel.h < 120) return;
    out->diplo_panel = panel;
    int32_t list_w = (panel.w - 32) / 2;
    layout_screen_rows(panel, list_w, out->diplo_fac_rows, SMAC_UI_DIPLO_VISIBLE_FACS);
    layout_screen_arrows(panel, list_w, out->diplo_param_prev, out->diplo_param_next,
                         SMAC_UI_DIPLO_PARAM_COUNT);
    layout_screen_buttons(panel, out->diplo_btns, SMAC_UI_DIPLO_BTN_COUNT);
}

static void layout_council(smac_ui_layout *out, int32_t W, int32_t H)
{
    smac_ui_rect panel = layout_screen_panel(W, H);
    if (panel.w < 160 || panel.h < 120) return;
    out->council_panel = panel;
    layout_screen_rows(panel, panel.w - 24, out->council_rows, SMAC_UI_COUNCIL_VISIBLE_ROWS);
    layout_screen_buttons(panel, out->council_btns, SMAC_UI_COUNCIL_BTN_COUNT);
}

static void layout_orders(smac_ui_layout *out, int32_t W, int32_t H)
{
    smac_ui_rect panel = layout_screen_panel(W, H);
    if (panel.w < 160 || panel.h < 120) return;
    out->orders_panel = panel;
    layout_screen_rows(panel, panel.w - 24, out->orders_rows, SMAC_UI_ORDERS_VISIBLE_ROWS);
    layout_screen_buttons(panel, out->orders_btns, SMAC_UI_ORDERS_BTN_COUNT);
}

static void layout_probe(smac_ui_layout *out, int32_t W, int32_t H)
{
    smac_ui_rect panel = layout_screen_panel(W, H);
    if (panel.w < 160 || panel.h < 120) return;
    out->probe_panel = panel;
    int32_t list_w = (panel.w - 32) / 2;
    layout_screen_rows(panel, list_w, out->probe_mission_rows, SMAC_UI_PROBE_VISIBLE_MISSIONS);
    layout_screen_arrows(panel, list_w, out->probe_opt_prev, out->probe_opt_next,
                         SMAC_UI_PROBE_OPT_COUNT);
    layout_screen_buttons(panel, out->probe_btns, SMAC_UI_PROBE_BTN_COUNT);
}

static void layout_research(smac_ui_layout *out, int32_t W, int32_t H)
{
    smac_ui_rect panel = layout_screen_panel(W, H);
    if (panel.w < 160 || panel.h < 120) return;
    out->research_panel = panel;
    layout_screen_rows(panel, panel.w - 24, out->research_rows, SMAC_UI_RESEARCH_VISIBLE_ROWS);
    layout_screen_buttons(panel, out->research_btns, SMAC_UI_RESEARCH_BTN_COUNT);
}

static void layout_datalinks(smac_ui_layout *out, int32_t W, int32_t H)
{
    smac_ui_rect panel = layout_screen_panel(W, H);
    if (panel.w < 160 || panel.h < 120) return;
    out->dl_panel = panel;
    int32_t list_w = (panel.w - 32) / 2;
    layout_screen_rows(panel, list_w, out->dl_rows, SMAC_UI_DL_VISIBLE_ROWS);
    out->dl_detail_box = (smac_ui_rect){
        panel.x + 12 + list_w + 8, panel.y + 36, panel.w - 32 - list_w, panel.h - 76
    };
    layout_screen_buttons(panel, out->dl_btns, SMAC_UI_DL_BTN_COUNT);
}

static void layout_reports(smac_ui_layout *out, int32_t W, int32_t H)
{
    smac_ui_rect panel = layout_screen_panel(W, H);
    if (panel.w < 160 || panel.h < 120) return;
    out->rep_panel = panel;
    layout_screen_buttons(panel, out->rep_btns, SMAC_UI_REP_BTN_COUNT);

    int32_t tab_y = panel.y + 32;
    int32_t tab_h = H < 300 ? 20 : 26;
    int32_t rows_y = tab_y + tab_h + 4;
    int32_t rows_h = out->rep_btns[0].y - 4 - rows_y;
    layout_columns((smac_ui_rect){panel.x + 12, tab_y, panel.w - 24, tab_h},
                   out->rep_tabs, SMAC_UI_REP_TAB_COUNT);
    layout_rows((smac_ui_rect){panel.x + 12, rows_y, panel.w - 24, rows_h},
                out->rep_rows, SMAC_UI_REP_VISIBLE_ROWS);
}

static void layout_prefs(smac_ui_layout *out, int32_t W, int32_t H)
{
    smac_ui_rect panel = layout_screen_panel(W, H);
    if (panel.w < 160 || panel.h < 120) return;
    out->prefs_panel = panel;
    layout_screen_arrows(panel, (panel.w - 32) / 2, out->prefs_prev, out->prefs_next,
                         SMAC_UI_PREFS_ROW_COUNT);
    layout_screen_buttons(panel, out->prefs_btns, SMAC_UI_PREFS_BTN_COUNT);
}

static void layout_files(smac_ui_layout *out, int32_t W, int32_t H)
{
    smac_ui_rect panel = layout_screen_panel(W, H);
    if (panel.w < 160 || panel.h < 120) return;
    out->files_panel = panel;
    layout_screen_rows(panel, panel.w - 24, out->files_rows, SMAC_UI_FILES_VISIBLE_ROWS);
    layout_screen_buttons(panel, out->files_btns, SMAC_UI_FILES_BTN_COUNT);
}

static void layout_hotseat(smac_ui_layout *out, int32_t W, int32_t H)
{
    smac_ui_rect panel = layout_screen_panel(W, H);
    if (panel.w < 160 || panel.h < 120) return;
    out->hotseat_panel = panel;
    layout_screen_rows(panel, panel.w - 24, out->hotseat_rows, SMAC_UI_HOTSEAT_VISIBLE_ROWS);
    layout_screen_buttons(panel, out->hotseat_btns, SMAC_UI_HOTSEAT_BTN_COUNT);
}

static void layout_editor(smac_ui_layout *out, int32_t W, int32_t H)
{
    smac_ui_rect panel = layout_screen_panel(W, H);
    if (panel.w < 160 || panel.h < 120) return;
    out->editor_panel = panel;
    layout_screen_buttons(panel, out->editor_btns, SMAC_UI_EDITOR_BTN_COUNT);

    int32_t tab_y = panel.y + 32;
    int32_t tab_h = H < 300 ? 20 : 26;
    int32_t rows_y = tab_y + tab_h + 4;
    int32_t rows_h = out->editor_btns[0].y - 4 - rows_y;
    int32_t list_w = (panel.w - 32) / 2;
    int32_t arrow_w = 28;
    layout_columns((smac_ui_rect){panel.x + 12, tab_y, panel.w - 24, tab_h},
                   out->editor_tabs, SMAC_UI_EDITOR_TAB_COUNT);
    layout_rows((smac_ui_rect){panel.x + 12 + list_w + 8, rows_y, arrow_w, rows_h},
                out->editor_prev, SMAC_UI_EDITOR_ROW_COUNT);
    for (int32_t i = 0; i < SMAC_UI_EDITOR_ROW_COUNT; ++i) {
        out->editor_next[i] = out->editor_prev[i];
        out->editor_next[i].x = panel.x + panel.w - 12 - arrow_w;
    }
}

static void layout_text_entry(smac_ui_layout *out, int32_t W, int32_t H)
{
    smac_ui_rect panel = layout_screen_panel(W, H);
    if (panel.w < 160 || panel.h < 120) return;
    out->text_panel = panel;
    layout_screen_buttons(panel, out->text_btns, SMAC_UI_TEXT_BTN_COUNT);

    int32_t x = panel.x + 12, width = panel.w - 24;
    int32_t input_y = panel.y + 30;
    int32_t input_h = H < 300 ? 22 : 28;
    int32_t keys_y = input_y + input_h + 4;
    int32_t keys_h = out->text_btns[0].y - 4 - keys_y;
    int32_t gap = 4;
    int32_t key_h = (keys_h - (SMAC_UI_TEXT_KEY_ROWS - 1) * gap) / SMAC_UI_TEXT_KEY_ROWS;
    out->text_input_box = (smac_ui_rect){x, input_y, width, input_h};
    for (int32_t row = 0; row < SMAC_UI_TEXT_KEY_ROWS; ++row) {
        layout_columns((smac_ui_rect){x, keys_y + row * (key_h + gap), width, key_h},
                       out->text_keys[row], SMAC_UI_TEXT_KEY_COLS);
    }
}

void smac_ui_compute_layout_for_ui(const smac_ui_state *ui, unsigned vw, unsigned vh,
                                    smac_ui_layout *out)
{
    if (!out) return;
    *out = (smac_ui_layout){0};
    if (!vw || !vh) return;

    int32_t W = (int32_t)(vw > 4096u ? 4096u : vw);
    int32_t H = (int32_t)(vh > 4096u ? 4096u : vh);
    out->top_bar = (smac_ui_rect){0, 0, W, SMAC_UI_TOP_BAR_H};
    int32_t bottom_y = max_i32(0, H - SMAC_UI_BOTTOM_BAR_H);
    out->bottom_bar = (smac_ui_rect){0, bottom_y, W, SMAC_UI_BOTTOM_BAR_H};

    const int32_t gap = 6;
    int32_t available = W - 12 - (SMAC_UI_BAR_COUNT - 1) * gap;
    int32_t bw = W >= 640 ? 84 : max_i32(0, available / SMAC_UI_BAR_COUNT);
    int32_t bx = W - 6 - SMAC_UI_BAR_COUNT * bw - (SMAC_UI_BAR_COUNT - 1) * gap;
    for (int32_t i = 0; i < SMAC_UI_BAR_COUNT; ++i) {
        out->bar_buttons[i] = (smac_ui_rect){
            bx + i * (bw + gap), bottom_y + 4, bw, SMAC_UI_BOTTOM_BAR_H - 8
        };
    }

    int32_t mw = W >= 640 ? 148 : 96;
    int32_t mh = H >= 400 ? 96 : 64;
    out->minimap = (smac_ui_rect){W - mw - 8, SMAC_UI_TOP_BAR_H + 8, mw, mh};

    int32_t pw = min_i32(W - 16, 600);
    int32_t ph = min_i32(H - 16, 400);
    int32_t px = (W - pw) / 2;
    int32_t py = (H - ph) / 2;
    out->base_panel = (smac_ui_rect){px, py, pw, ph};

    int32_t abh = H < 300 ? 22 : 28;
    int32_t aby = py + ph - abh - 8;
    int32_t agap = W < 640 ? 4 : gap;
    int32_t abw = (pw - 24 - (SMAC_UI_BASE_ACT_COUNT - 1) * agap) / SMAC_UI_BASE_ACT_COUNT;
    for (int32_t i = 0; i < SMAC_UI_BASE_ACT_COUNT; ++i) {
        out->base_actions[i] = (smac_ui_rect){px + 12 + i * (abw + agap), aby, abw, abh};
    }
    out->base_close_btn = out->base_actions[SMAC_UI_BASE_ACT_CLOSE];

    int32_t grid_y = py + 52;
    int32_t cell_w = (pw / 2 - 28) / 5;
    int32_t cell_h = max_i32(12, min_i32(34, (aby - grid_y - 48) / 5));
    for (uint8_t slot = 0; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
        int32_t dx, dy;
        if (smac_world_base_radius_offset(slot, &dx, &dy) != 0) continue;
        int32_t col = (dx + dy) / 2 + 2;
        int32_t row = (dx - dy) / 2 + 2;
        out->base_slots[slot] = (smac_ui_rect){
            px + 14 + col * (cell_w + 2), grid_y + row * (cell_h + 2),
            cell_w, cell_h
        };
    }
    int32_t info_y = grid_y + 5 * (cell_h + 2) + 2;
    out->base_info_box = (smac_ui_rect){
        px + 14, info_y, pw / 2 - 16, max_i32(0, aby - 4 - info_y)
    };

    int32_t rx = px + pw / 2 + 12;
    int32_t rw = pw / 2 - 24;
    int32_t row_h = max_i32(14, (aby - (py + 54)) / SMAC_UI_PROD_VISIBLE_ROWS);
    int32_t prod_y = max_i32(grid_y - 2,
                            min_i32(py + 54, aby - 3 - SMAC_UI_PROD_VISIBLE_ROWS * row_h));
    for (int32_t i = 0; i < SMAC_UI_PROD_VISIBLE_ROWS; ++i) {
        int32_t row_y = prod_y + i * row_h;
        if (row_y + row_h >= aby - 2) break;
        out->base_prod_rows[i] = (smac_ui_rect){rx, row_y, rw, row_h};
    }

    int32_t cols = 2;
    int32_t rows = (SMAC_UI_MENU_COUNT + cols - 1) / cols;
    mw = min_i32(W - 16, W >= 520 ? 460 : 304);
    mh = min_i32(H - 16, 420);
    int32_t mx = (W - mw) / 2, my = (H - mh) / 2;
    out->menu_panel = (smac_ui_rect){mx, my, mw, mh};
    int32_t mgap = H < 360 ? 2 : gap;
    int32_t item_h = max_i32(16, min_i32(34,
        (mh - 32 - (rows - 1) * mgap) / rows));
    int32_t col_w = (mw - 24 - (cols - 1) * mgap) / cols;
    int32_t menu_y = my + 24;
    for (int32_t i = 0; i < SMAC_UI_MENU_COUNT; ++i) {
        int32_t col = i / rows, row = i % rows;
        out->menu_items[i] = (smac_ui_rect){
            mx + 12 + col * (col_w + mgap), menu_y + row * (item_h + mgap), col_w, item_h
        };
    }
    layout_socio(out, W, H);
    layout_workshop(out, W, H);
    layout_diplo(out, W, H);
    layout_council(out, W, H);
    layout_orders(out, W, H);
    layout_probe(out, W, H);
    layout_research(out, W, H);
    layout_datalinks(out, W, H);
    layout_reports(out, W, H);
    layout_prefs(out, W, H);
    layout_files(out, W, H);
    layout_text_entry(out, W, H);
    layout_hotseat(out, W, H);
    layout_editor(out, W, H);

    int32_t hw = min_i32(W - 24, 420);
    int32_t hh = min_i32(H - 24, 180);
    int32_t hx = (W - hw) / 2;
    int32_t hy = (H - hh) / 2;
    out->handover_panel = (smac_ui_rect){hx, hy, hw, hh};
    out->handover_ready_btn = (smac_ui_rect){hx + (hw - 160) / 2, hy + hh - 52, 160, 40};

    int32_t ew = min_i32(W - 24, 480);
    int32_t eh = min_i32(H - 24, 340);
    int32_t ex = (W - ew) / 2;
    int32_t ey = (H - eh) / 2;
    int32_t btn_w = min_i32((ew - 36) / 2, 160);
    out->ending_panel = (smac_ui_rect){ex, ey, ew, eh};
    out->ending_continue_btn = (smac_ui_rect){ex + 12, ey + eh - 46, btn_w, 34};
    out->ending_quit_btn = (smac_ui_rect){ex + ew - btn_w - 12, ey + eh - 46, btn_w, 34};

    if (ui && ui->console_bezel_w && ui->console_bezel_h && W >= 640 && H >= 480) {
        uint32_t bh = (uint32_t)((uint64_t)ui->console_bezel_h * (uint32_t)W / ui->console_bezel_w);
        if (bh > (uint32_t)H / 2u) bh = (uint32_t)H / 2u;
        int32_t by = H - (int32_t)bh;
        int32_t console_top = by + (int32_t)((int64_t)57 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H);
        out->has_console = 1;
        out->console_panel = (smac_ui_rect){0, by, W, (int32_t)bh};
        out->top_bar = (smac_ui_rect){0, 0, W, 0};
        out->bottom_bar = (smac_ui_rect){0, console_top, W, H - console_top};
        /* Scale virtual 1024x257 console coordinates cleanly to active viewport. */
        out->bar_buttons[SMAC_UI_BAR_MENU] = (smac_ui_rect){
            (int32_t)((int64_t)10 * W / SMAC_UI_CONSOLE_REF_W),
            by + (int32_t)((int64_t)14 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H),
            (int32_t)((int64_t)114 * W / SMAC_UI_CONSOLE_REF_W),
            (int32_t)((int64_t)24 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H)
        };
        out->console_commlink_btn = (smac_ui_rect){
            (int32_t)((int64_t)894 * W / SMAC_UI_CONSOLE_REF_W),
            by + (int32_t)((int64_t)14 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H),
            (int32_t)((int64_t)118 * W / SMAC_UI_CONSOLE_REF_W),
            (int32_t)((int64_t)24 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H)
        };
        out->bar_buttons[SMAC_UI_BAR_END_TURN] = (smac_ui_rect){
            (int32_t)((int64_t)788 * W / SMAC_UI_CONSOLE_REF_W),
            by + (int32_t)((int64_t)62 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H),
            (int32_t)((int64_t)222 * W / SMAC_UI_CONSOLE_REF_W),
            (int32_t)((int64_t)24 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H)
        };
        out->bar_buttons[SMAC_UI_BAR_NEXT_UNIT] = (smac_ui_rect){
            (int32_t)((int64_t)8 * W / SMAC_UI_CONSOLE_REF_W),
            by + (int32_t)((int64_t)62 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H),
            (int32_t)((int64_t)118 * W / SMAC_UI_CONSOLE_REF_W),
            (int32_t)((int64_t)120 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H)
        };
        out->console_tile_preview = (smac_ui_rect){
            (int32_t)((int64_t)130 * W / SMAC_UI_CONSOLE_REF_W),
            by + (int32_t)((int64_t)62 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H),
            (int32_t)((int64_t)110 * W / SMAC_UI_CONSOLE_REF_W),
            (int32_t)((int64_t)72 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H)
        };
        out->console_m_btn = (smac_ui_rect){
            (int32_t)((int64_t)734 * W / SMAC_UI_CONSOLE_REF_W),
            by + (int32_t)((int64_t)74 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H),
            (int32_t)((int64_t)20 * W / SMAC_UI_CONSOLE_REF_W),
            (int32_t)((int64_t)20 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H)
        };
        out->console_i_btn = (smac_ui_rect){
            (int32_t)((int64_t)734 * W / SMAC_UI_CONSOLE_REF_W),
            by + (int32_t)((int64_t)144 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H),
            (int32_t)((int64_t)20 * W / SMAC_UI_CONSOLE_REF_W),
            (int32_t)((int64_t)20 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H)
        };
        for (int i = 0; i < 6; ++i) {
            out->console_stack_cards[i] = (smac_ui_rect){
                (int32_t)((int64_t)(258 + i * 85) * W / SMAC_UI_CONSOLE_REF_W),
                by + (int32_t)((int64_t)188 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H),
                (int32_t)((int64_t)82 * W / SMAC_UI_CONSOLE_REF_W),
                (int32_t)((int64_t)56 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H)
            };
        }
        out->bar_buttons[SMAC_UI_BAR_OPEN_BASE] = out->console_stack_cards[0];
        out->bar_buttons[SMAC_UI_BAR_FOUND_BASE] = out->console_stack_cards[1];
        int32_t mx0 = (int32_t)((int64_t)788 * W / SMAC_UI_CONSOLE_REF_W);
        int32_t mx1 = (int32_t)((int64_t)1010 * W / SMAC_UI_CONSOLE_REF_W);
        int32_t my0 = by + (int32_t)((int64_t)90 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H);
        int32_t my1 = by + (int32_t)((int64_t)202 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H);
        out->minimap = (smac_ui_rect){mx0, my0, mx1 - mx0, my1 - my0};
        out->console_globe_btn = (smac_ui_rect){
            (int32_t)((int64_t)904 * W / SMAC_UI_CONSOLE_REF_W),
            by + (int32_t)((int64_t)212 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H),
            (int32_t)((int64_t)54 * W / SMAC_UI_CONSOLE_REF_W),
            (int32_t)((int64_t)32 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H)
        };
        out->console_grid_btn = (smac_ui_rect){
            (int32_t)((int64_t)959 * W / SMAC_UI_CONSOLE_REF_W),
            by + (int32_t)((int64_t)212 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H),
            (int32_t)((int64_t)54 * W / SMAC_UI_CONSOLE_REF_W),
            (int32_t)((int64_t)32 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H)
        };
    }
}

void smac_ui_compute_layout(unsigned vw, unsigned vh, smac_ui_layout *out)
{
    smac_ui_compute_layout_for_ui(NULL, vw, vh, out);
}

int smac_ui_rect_contains(const smac_ui_rect *r, int32_t px, int32_t py)
{
    return r && r->w > 0 && r->h > 0 &&
           px >= r->x && (int64_t)px < (int64_t)r->x + r->w &&
           py >= r->y && (int64_t)py < (int64_t)r->y + r->h;
}

const smac_sim_unit *smac_ui_find_unit(const smac_world *w, uint32_t unit_id)
{
    if (!w) return NULL;
    for (size_t i = 0; i < w->unit_count; ++i) {
        if (w->units[i].alive && w->units[i].id == unit_id) return &w->units[i];
    }
    return NULL;
}

const smac_sim_base *smac_ui_find_base(const smac_world *w, uint32_t base_id)
{
    if (!w) return NULL;
    for (size_t i = 0; i < w->base_count; ++i) {
        if (w->bases[i].alive && w->bases[i].id == base_id) return &w->bases[i];
    }
    return NULL;
}

static void set_prod_item(smac_ui_prod_item *item, uint8_t is_facility,
                          uint16_t id, int32_t cost, const char *name, size_t name_size)
{
    *item = (smac_ui_prod_item){.is_facility = is_facility, .id = id, .cost_rows = cost};
    for (size_t i = 0; i < name_size && i < sizeof(item->name) - 1 && name[i]; ++i) {
        item->name[i] = name[i];
    }
}

size_t smac_ui_count_prod(const smac_world *w, uint32_t base_id)
{
    if (!w) return 0;
    size_t n = 0;
    for (size_t i = 0; i < w->proto_count; ++i) {
        if (smac_world_base_can_build(w, base_id, 0, (uint16_t)i) == 1) ++n;
    }
    if (!w->rules || !w->rules->facilities) return n;
    for (size_t i = 0; i < w->rules->facility_count && i < 128; ++i) {
        if (smac_world_base_can_build(w, base_id, 1, (uint16_t)i) == 1) ++n;
    }
    return n;
}

int smac_ui_get_prod(const smac_world *w, uint32_t base_id, size_t index,
                     smac_ui_prod_item *out)
{
    if (!w || !out) return -1;
    for (size_t i = 0; i < w->proto_count; ++i) {
        if (smac_world_base_can_build(w, base_id, 0, (uint16_t)i) != 1) continue;
        if (index-- != 0) continue;
        const smac_sim_proto *proto = &w->protos[i];
        set_prod_item(out, 0, (uint16_t)i, proto->cost, proto->name, sizeof(proto->name));
        return 0;
    }
    if (!w->rules || !w->rules->facilities) return -1;
    for (size_t i = 0; i < w->rules->facility_count && i < 128; ++i) {
        if (smac_world_base_can_build(w, base_id, 1, (uint16_t)i) != 1) continue;
        if (index-- != 0) continue;
        const smac_facility *fac = &w->rules->facilities[i];
        set_prod_item(out, 1, (uint16_t)i, fac->cost, fac->name, sizeof(fac->name));
        return 0;
    }
    return -1;
}

unsigned smac_ui_count_humans(const smac_world *w)
{
    if (!w) return 0;
    unsigned count = 0;
    for (unsigned i = 1; i < SMAC_SIM_MAX_FACTIONS; ++i) {
        if (w->factions[i].active && !w->factions[i].eliminated &&
            w->factions[i].is_human) ++count;
    }
    return count;
}

const char *smac_ui_bar_label(unsigned idx)
{
    static const char *const labels[] = {"Next", "Found", "Base", "End Turn", "Menu"};
    return idx < SMAC_UI_BAR_COUNT ? labels[idx] : NULL;
}

const char *smac_ui_menu_label(unsigned idx)
{
    static const char *const labels[] = {
        "Resume", "Save", "Load", "End Turn", "Social Eng.", "Design Workshop",
        "Commlink", "Council", "Unit Orders", "Research", "Datalinks", "Reports",
        "Preferences", "Save/Load Files", "Hotseat Seats", "Scenario Editor",
        "Corner Market", "Retire", "Quit"
    };
    return idx < SMAC_UI_MENU_COUNT ? labels[idx] : NULL;
}
