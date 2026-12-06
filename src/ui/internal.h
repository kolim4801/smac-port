/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_UI_INTERNAL_H
#define SMAC_UI_INTERNAL_H

#include "ui/game_ui.h"

enum {
    SMAC_UI_TOP_BAR_H = 28,
    SMAC_UI_BOTTOM_BAR_H = 44,
    SMAC_UI_PROD_VISIBLE_ROWS = 10,
    SMAC_UI_WS_VISIBLE_ROWS = 8,
    SMAC_UI_WS_COMP_COUNT = 6,
    SMAC_UI_WS_BTN_COUNT = 5,
    SMAC_UI_CONSOLE_REF_W = 1024,
    SMAC_UI_CONSOLE_REF_H = 257,
};

typedef struct smac_ui_rect {
    int32_t x;
    int32_t y;
    int32_t w;
    int32_t h;
} smac_ui_rect;

typedef struct smac_ui_prod_item {
    uint8_t is_facility;
    uint16_t id;
    int32_t cost_rows;
    char name[40];
} smac_ui_prod_item;

typedef struct smac_ui_layout {
    smac_ui_rect top_bar;
    smac_ui_rect bottom_bar;
    smac_ui_rect bar_buttons[SMAC_UI_BAR_COUNT];
    smac_ui_rect minimap;
    smac_ui_rect base_panel;
    smac_ui_rect base_slots[SMAC_SIM_BASE_RADIUS_TILES];
    smac_ui_rect base_prod_rows[SMAC_UI_PROD_VISIBLE_ROWS];
    smac_ui_rect base_close_btn;
    smac_ui_rect base_actions[SMAC_UI_BASE_ACT_COUNT], base_info_box;
    smac_ui_rect menu_panel;
    smac_ui_rect menu_items[SMAC_UI_MENU_COUNT];
    smac_ui_rect socio_panel, socio_cells[SMAC_RULES_SOCIO_CATEGORIES][4];
    smac_ui_rect socio_alloc_dec[3], socio_alloc_inc[3], socio_apply_btn, socio_close_btn;
    smac_ui_rect ws_panel, ws_proto_rows[SMAC_UI_WS_VISIBLE_ROWS];
    smac_ui_rect ws_comp_prev[SMAC_UI_WS_COMP_COUNT], ws_comp_next[SMAC_UI_WS_COMP_COUNT];
    smac_ui_rect ws_btns[SMAC_UI_WS_BTN_COUNT];
    smac_ui_rect handover_panel;
    smac_ui_rect handover_ready_btn;
    smac_ui_rect ending_panel, ending_continue_btn, ending_quit_btn;
    uint8_t has_console;
    smac_ui_rect console_panel;
} smac_ui_layout;

void smac_ui_compute_layout(unsigned vw, unsigned vh, smac_ui_layout *out);
void smac_ui_compute_layout_for_ui(const smac_ui_state *ui, unsigned vw, unsigned vh,
                                    smac_ui_layout *out);
int smac_ui_rect_contains(const smac_ui_rect *r, int32_t px, int32_t py);
const smac_sim_unit *smac_ui_find_unit(const smac_world *w, uint32_t unit_id);
const smac_sim_base *smac_ui_find_base(const smac_world *w, uint32_t base_id);
size_t smac_ui_count_prod(const smac_world *w, uint32_t base_id);
int smac_ui_get_prod(const smac_world *w, uint32_t base_id, size_t index,
                     smac_ui_prod_item *out);
unsigned smac_ui_count_humans(const smac_world *w);
const char *smac_ui_bar_label(unsigned idx);
const char *smac_ui_menu_label(unsigned idx);

void smac_ui_center_on(smac_ui_state *ui, const smac_world *w, int32_t tx, int32_t ty);
int smac_ui_select_next_unit(smac_ui_state *ui, const smac_world *w);
int smac_ui_do_save(smac_ui_state *ui, const smac_world *w);
int smac_ui_do_load(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt);
int smac_ui_end_turn_and_advance(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt);
int smac_ui_handle_base_event(smac_ui_state *ui, smac_world *w,
                              const smac_ui_layout *lay, const smac_input_event *ev);
int smac_ui_handle_menu_event(smac_ui_state *ui, smac_world *w,
                              smac_seats *seats_opt, const smac_ui_layout *lay,
                              const smac_input_event *ev);
void smac_ui_sync_ending(smac_ui_state *ui, const smac_world *w);
void smac_ui_enter_ending(smac_ui_state *ui, const smac_world *w, smac_seats *seats_opt);
int smac_ui_handle_ending_event(smac_ui_state *ui, smac_world *w,
                                smac_seats *seats_opt, const smac_ui_layout *lay,
                                const smac_input_event *ev);

void smac_ui_draw_panel(uint32_t *fb, unsigned vw, unsigned vh, smac_ui_rect r,
                        uint32_t bg_rgba, uint32_t border_rgba);
void smac_ui_draw_label(smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh,
                        smac_ui_rect r, const char *text, int centered);
void smac_ui_draw_button(smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh,
                         smac_ui_rect r, const char *text, int focused);
void smac_ui_open_socio(smac_ui_state *ui, const smac_world *w);
int smac_ui_handle_socio_event(smac_ui_state *ui, smac_world *w,
                               const smac_ui_layout *lay, const smac_input_event *ev);
void smac_ui_render_socio(const smac_ui_state *ui, const smac_world *w,
                          const smac_ui_layout *lay, smac_iso_assets *assets,
                          uint32_t *fb, unsigned vw, unsigned vh);
void smac_ui_open_workshop(smac_ui_state *ui, const smac_world *w);
int smac_ui_handle_workshop_event(smac_ui_state *ui, smac_world *w,
                                  const smac_ui_layout *lay, const smac_input_event *ev);
void smac_ui_render_workshop(const smac_ui_state *ui, const smac_world *w,
                             const smac_ui_layout *lay, smac_iso_assets *assets,
                             uint32_t *fb, unsigned vw, unsigned vh);

#endif
