/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_UI_INTERNAL_H
#define SMAC_UI_INTERNAL_H

#include "ui/game_ui.h"

enum {
    SMAC_UI_CUE_MENU_CLICK = 0,
    SMAC_UI_CUE_BUTTON_CHANGE = 1,
    SMAC_UI_CUE_EXPLOSION = 2,
    SMAC_UI_CUE_BATTLE_A = 3,
    SMAC_UI_CUE_BATTLE_B = 4,
    SMAC_UI_CUE_INVALID_CMD = 5,
    SMAC_UI_CUE_LOW_ENERGY = 6,
    SMAC_UI_CUE_DRONE_RIOT = 7,
    SMAC_UI_CUE_DRONE_RIOT_END = 8,
    SMAC_UI_CUE_GOLDEN_AGE = 9,
    SMAC_UI_CUE_GOLDEN_AGE_END = 10,
    SMAC_UI_CUE_POD_RECOVERED = 11,
    SMAC_UI_CUE_NATIVE_ATTACK = 12,
    SMAC_UI_CUE_NEW_DATA = 13,
    SMAC_UI_CUE_MISSION_OK = 14,
    SMAC_UI_CUE_MISSION_ABORT = 15,
    SMAC_UI_CUE_FACTION_GONE = 16,
    SMAC_UI_CUE_COMBAT_REPORT = 17,
    SMAC_UI_CUE_NEW_ORDERS = 18,
};

void smac_ui_emit_audio_cue(smac_ui_state *ui, uint8_t cue);
void smac_ui_emit_audio_battle(smac_ui_state *ui);
void smac_ui_emit_audio_speech(smac_ui_state *ui, const char *rel_path, int interrupt);
void smac_ui_clear_audio_evts(smac_ui_state *ui);
void smac_ui_open_modal(smac_ui_state *ui, uint8_t kind, int16_t art_id,
                        const char *title, const char *body);

enum {
    SMAC_UI_TOP_BAR_H = 28,
    SMAC_UI_BOTTOM_BAR_H = 44,
    SMAC_UI_PROD_VISIBLE_ROWS = 10,
    SMAC_UI_WS_VISIBLE_ROWS = 8,
    SMAC_UI_WS_COMP_COUNT = 6,
    SMAC_UI_WS_BTN_COUNT = SMAC_UI_WORKSHOP_BTN_COUNT,
    SMAC_UI_DIPLO_VISIBLE_FACS = 6,
    SMAC_UI_DIPLO_PARAM_COUNT = 6,
    SMAC_UI_DIPLO_BTN_COUNT = 6,
    SMAC_UI_COUNCIL_VISIBLE_ROWS = 7,
    SMAC_UI_COUNCIL_BTN_COUNT = 5,
    SMAC_UI_ORDERS_VISIBLE_ROWS = 8,
    SMAC_UI_ORDERS_BTN_COUNT = 4,
    SMAC_UI_PROBE_VISIBLE_MISSIONS = 8,
    SMAC_UI_PROBE_OPT_COUNT = 3,
    SMAC_UI_PROBE_BTN_COUNT = 2,
    SMAC_UI_RESEARCH_VISIBLE_ROWS = 8,
    SMAC_UI_RESEARCH_BTN_COUNT = 5,
    SMAC_UI_DL_CAT_COUNT = 8,
    SMAC_UI_DL_VISIBLE_ROWS = 8,
    SMAC_UI_DL_BTN_COUNT = 5,
    SMAC_UI_REP_TAB_COUNT = 4,
    SMAC_UI_REP_VISIBLE_ROWS = 8,
    SMAC_UI_REP_BTN_COUNT = 6,
    SMAC_UI_PREFS_ROW_COUNT = 14,
    SMAC_UI_PREFS_BTN_COUNT = 2,
    SMAC_UI_MODS_VISIBLE_ROWS = 8,
    SMAC_UI_MODS_BTN_COUNT = 5,
    SMAC_UI_MP_VISIBLE_ROWS = 6,
    SMAC_UI_MP_BTN_COUNT = 6,
    SMAC_UI_FILES_VISIBLE_ROWS = 8,
    SMAC_UI_FILES_BTN_COUNT = 6,
    SMAC_UI_HOTSEAT_VISIBLE_ROWS = 8,
    SMAC_UI_HOTSEAT_BTN_COUNT = 6,
    SMAC_UI_EDITOR_TAB_COUNT = 4,
    SMAC_UI_EDITOR_ROW_COUNT = 6,
    SMAC_UI_EDITOR_BTN_COUNT = 6,
    SMAC_UI_TEXT_KEY_ROWS = 4,
    SMAC_UI_TEXT_KEY_COLS = 10,
    SMAC_UI_TEXT_BTN_COUNT = 4,
    SMAC_UI_TITLE_BTN_COUNT = 5,
    SMAC_UI_SETUP_FACTION_COUNT = 7,
    SMAC_UI_SETUP_BTN_COUNT = 2,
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
    smac_ui_rect base_map_box, base_dock_rect, base_gov_bar;
    smac_ui_rect base_tab_btns[3], base_res_box, base_energy_box;
    smac_ui_rect base_nutrient_box, base_commerce_box, base_facility_box;
    smac_ui_rect menu_panel;
    smac_ui_rect menu_items[SMAC_UI_MENU_COUNT];
    smac_ui_rect title_panel, title_buttons[SMAC_UI_TITLE_BTN_COUNT];
    smac_ui_rect setup_panel, setup_faction_cards[SMAC_UI_SETUP_FACTION_COUNT];
    smac_ui_rect setup_portrait, setup_logo, setup_bio, setup_mods;
    smac_ui_rect setup_world_prev, setup_world_next, setup_world_label;
    smac_ui_rect setup_difficulty_prev, setup_difficulty_next, setup_difficulty_label;
    smac_ui_rect setup_btns[SMAC_UI_SETUP_BTN_COUNT];
    smac_ui_rect socio_panel, socio_cells[SMAC_RULES_SOCIO_CATEGORIES][4];
    smac_ui_rect socio_alloc_dec[3], socio_alloc_inc[3], socio_apply_btn, socio_close_btn;
    smac_ui_rect ws_panel, ws_proto_rows[SMAC_UI_WS_VISIBLE_ROWS];
    smac_ui_rect ws_comp_prev[SMAC_UI_WS_COMP_COUNT], ws_comp_next[SMAC_UI_WS_COMP_COUNT];
    smac_ui_rect ws_btns[SMAC_UI_WORKSHOP_BTN_COUNT];
    smac_ui_rect diplo_panel, diplo_fac_rows[SMAC_UI_DIPLO_VISIBLE_FACS];
    smac_ui_rect diplo_param_prev[SMAC_UI_DIPLO_PARAM_COUNT], diplo_param_next[SMAC_UI_DIPLO_PARAM_COUNT];
    smac_ui_rect diplo_btns[SMAC_UI_DIPLO_BTN_COUNT];
    smac_ui_rect council_panel, council_rows[SMAC_UI_COUNCIL_VISIBLE_ROWS], council_btns[SMAC_UI_COUNCIL_BTN_COUNT];
    smac_ui_rect orders_panel, orders_rows[SMAC_UI_ORDERS_VISIBLE_ROWS], orders_btns[SMAC_UI_ORDERS_BTN_COUNT];
    smac_ui_rect probe_panel, probe_mission_rows[SMAC_UI_PROBE_VISIBLE_MISSIONS];
    smac_ui_rect probe_opt_prev[SMAC_UI_PROBE_OPT_COUNT], probe_opt_next[SMAC_UI_PROBE_OPT_COUNT];
    smac_ui_rect probe_btns[SMAC_UI_PROBE_BTN_COUNT];
    smac_ui_rect research_panel, research_rows[SMAC_UI_RESEARCH_VISIBLE_ROWS];
    smac_ui_rect research_btns[SMAC_UI_RESEARCH_BTN_COUNT];
    smac_ui_rect dl_panel, dl_rows[SMAC_UI_DL_VISIBLE_ROWS], dl_detail_box;
    smac_ui_rect dl_btns[SMAC_UI_DL_BTN_COUNT];
    smac_ui_rect rep_panel, rep_tabs[SMAC_UI_REP_TAB_COUNT];
    smac_ui_rect rep_rows[SMAC_UI_REP_VISIBLE_ROWS], rep_btns[SMAC_UI_REP_BTN_COUNT];
    smac_ui_rect prefs_panel, prefs_prev[SMAC_UI_PREFS_ROW_COUNT], prefs_next[SMAC_UI_PREFS_ROW_COUNT];
    smac_ui_rect prefs_btns[SMAC_UI_PREFS_BTN_COUNT];
    smac_ui_rect files_panel, files_rows[SMAC_UI_FILES_VISIBLE_ROWS], files_btns[SMAC_UI_FILES_BTN_COUNT];
    smac_ui_rect hotseat_panel, hotseat_rows[SMAC_UI_HOTSEAT_VISIBLE_ROWS], hotseat_btns[SMAC_UI_HOTSEAT_BTN_COUNT];
    smac_ui_rect mods_panel, mods_rows[SMAC_UI_MODS_VISIBLE_ROWS], mods_btns[SMAC_UI_MODS_BTN_COUNT];
    smac_ui_rect mp_panel, mp_rows[SMAC_UI_MP_VISIBLE_ROWS], mp_btns[SMAC_UI_MP_BTN_COUNT];
    smac_ui_rect editor_panel, editor_tabs[SMAC_UI_EDITOR_TAB_COUNT];
    smac_ui_rect editor_prev[SMAC_UI_EDITOR_ROW_COUNT], editor_next[SMAC_UI_EDITOR_ROW_COUNT];
    smac_ui_rect editor_btns[SMAC_UI_EDITOR_BTN_COUNT];
    smac_ui_rect text_panel, text_input_box, text_keys[SMAC_UI_TEXT_KEY_ROWS][SMAC_UI_TEXT_KEY_COLS];
    smac_ui_rect text_btns[SMAC_UI_TEXT_BTN_COUNT];
    smac_ui_rect handover_panel;
    smac_ui_rect handover_ready_btn;
    smac_ui_rect ending_panel, ending_continue_btn, ending_quit_btn;
    uint8_t has_console;
    uint8_t hi_res;
    smac_ui_rect console_panel;
    smac_ui_rect console_commlink_btn;
    smac_ui_rect console_m_btn;
    smac_ui_rect console_i_btn;
    smac_ui_rect console_globe_btn;
    smac_ui_rect console_grid_btn;
    smac_ui_rect console_tile_preview;
    smac_ui_rect console_stack_cards[6];
} smac_ui_layout;

void smac_ui_compute_layout(unsigned vw, unsigned vh, smac_ui_layout *out);
void smac_ui_compute_layout_for_ui(const smac_ui_state *ui, unsigned vw, unsigned vh,
                                    smac_ui_layout *out);
int smac_ui_rect_contains(const smac_ui_rect *r, int32_t px, int32_t py);
smac_iso_camera smac_ui_base_map_camera(const smac_ui_layout *lay,
                                        const smac_sim_base *base);
int smac_ui_base_pick_slot(const smac_ui_layout *lay, const smac_world *w,
                           const smac_sim_base *base, int32_t px, int32_t py);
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
void smac_ui_scrub_drafts(smac_ui_state *ui);
int smac_ui_do_load(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt);
int smac_ui_end_turn_and_advance(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt);
int smac_ui_request_end_turn(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt);
int smac_ui_handle_base_event(smac_ui_state *ui, smac_world *w,
                              const smac_ui_layout *lay, const smac_input_event *ev);
int smac_ui_handle_menu_event(smac_ui_state *ui, smac_world *w,
                              smac_seats *seats_opt, const smac_ui_layout *lay,
                              const smac_input_event *ev);
void smac_ui_sync_ending(smac_ui_state *ui, const smac_world *w);
void smac_ui_enter_curtain(smac_ui_state *ui, unsigned pending, smac_seats *seats_opt);
void smac_ui_open_hotseat(smac_ui_state *ui, const smac_seats *seats_opt);
int smac_ui_handle_hotseat_event(smac_ui_state *ui, const smac_world *w,
                                 smac_seats *seats_opt, const smac_ui_layout *lay,
                                 const smac_input_event *ev);
void smac_ui_render_hotseat(const smac_ui_state *ui, const smac_ui_layout *lay,
                            smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh);
void smac_ui_enter_ending(smac_ui_state *ui, const smac_world *w, smac_seats *seats_opt);
int smac_ui_handle_ending_event(smac_ui_state *ui, smac_world *w,
                                smac_seats *seats_opt, const smac_ui_layout *lay,
                                const smac_input_event *ev);

void smac_ui_draw_panel(uint32_t *fb, unsigned vw, unsigned vh, smac_ui_rect r,
                        uint32_t bg_rgba, uint32_t border_rgba);
void smac_ui_draw_label(smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh,
                        smac_ui_rect r, const char *text, int centered);
void smac_ui_draw_label_color(smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh,
                              smac_ui_rect r, const char *text, int centered, uint32_t rgba);
int32_t smac_ui_text_height(const smac_iso_assets *assets, int role,
                            unsigned vw, unsigned vh, int32_t reference);
int32_t smac_ui_scale_px(int32_t reference, unsigned vw, unsigned vh);
void smac_ui_draw_crop(uint32_t *fb, unsigned vw, unsigned vh, const smac_iso_sprite *sprite,
                       smac_ui_rect source, smac_ui_rect dest);
void smac_ui_draw_sprite_fit(uint32_t *fb, unsigned vw, unsigned vh,
                             const smac_iso_sprite *sprite, smac_ui_rect dest);
void smac_ui_draw_button(smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh,
                         smac_ui_rect r, const char *text, int focused);
void smac_ui_draw_tower_chrome(smac_iso_assets *assets, uint32_t *fb,
                               unsigned vw, unsigned vh, smac_ui_rect r);
void smac_ui_draw_popup_chrome(smac_iso_assets *assets, uint32_t *fb,
                               unsigned vw, unsigned vh, smac_ui_rect r);
void smac_ui_draw_lavender_btn_ex(smac_iso_assets *assets, uint32_t *fb,
                                  unsigned vw, unsigned vh, smac_ui_rect r,
                                  const char *text, int active,
                                  uint32_t text_rgba);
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

void smac_ui_open_diplo(smac_ui_state *ui, const smac_world *w);
int smac_ui_handle_diplo_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                               const smac_ui_layout *lay, const smac_input_event *ev);
uint8_t smac_ui_diplo_target(const smac_ui_state *ui, const smac_world *w);
void smac_ui_render_diplo(const smac_ui_state *ui, const smac_world *w,
                          const smac_ui_layout *lay, smac_iso_assets *assets,
                          uint32_t *fb, unsigned vw, unsigned vh);
void smac_ui_open_council(smac_ui_state *ui, const smac_world *w);
int smac_ui_handle_council_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                                 const smac_ui_layout *lay, const smac_input_event *ev);
void smac_ui_render_council(const smac_ui_state *ui, const smac_world *w,
                            const smac_ui_layout *lay, smac_iso_assets *assets,
                            uint32_t *fb, unsigned vw, unsigned vh);
int smac_ui_open_orders(smac_ui_state *ui, const smac_world *w);
int smac_ui_handle_orders_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                                const smac_ui_layout *lay, const smac_input_event *ev);
void smac_ui_render_orders(const smac_ui_state *ui, const smac_world *w,
                            const smac_ui_layout *lay, smac_iso_assets *assets,
                            uint32_t *fb, unsigned vw, unsigned vh);
int smac_ui_open_probe(smac_ui_state *ui, const smac_world *w, uint32_t unit_id,
                       int32_t tx, int32_t ty);
int smac_ui_handle_probe_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                               const smac_ui_layout *lay, const smac_input_event *ev);
void smac_ui_render_probe(const smac_ui_state *ui, const smac_world *w,
                          const smac_ui_layout *lay, smac_iso_assets *assets,
                          uint32_t *fb, unsigned vw, unsigned vh);

void smac_ui_open_base_screen(smac_ui_state *ui, uint32_t base_id);
void smac_ui_open_research(smac_ui_state *ui, const smac_world *w);
int smac_ui_handle_research_event(smac_ui_state *ui, smac_world *w,
                                 const smac_ui_layout *lay, const smac_input_event *ev);
void smac_ui_render_research(const smac_ui_state *ui, const smac_world *w,
                             const smac_ui_layout *lay, smac_iso_assets *assets,
                             uint32_t *fb, unsigned vw, unsigned vh);
void smac_ui_open_datalinks(smac_ui_state *ui, const smac_world *w, uint8_t cat,
                            uint16_t cursor);
int smac_ui_handle_datalinks_event(smac_ui_state *ui, const smac_world *w,
                                  const smac_ui_layout *lay, const smac_input_event *ev);
void smac_ui_render_datalinks(const smac_ui_state *ui, const smac_world *w,
                              const smac_ui_layout *lay, smac_iso_assets *assets,
                              uint32_t *fb, unsigned vw, unsigned vh);
void smac_ui_open_reports(smac_ui_state *ui, const smac_world *w, uint8_t tab);
int smac_ui_handle_reports_event(smac_ui_state *ui, smac_world *w,
                                const smac_ui_layout *lay, const smac_input_event *ev);
void smac_ui_render_reports(const smac_ui_state *ui, const smac_world *w,
                            const smac_ui_layout *lay, smac_iso_assets *assets,
                            uint32_t *fb, unsigned vw, unsigned vh);
void smac_ui_open_prefs(smac_ui_state *ui);
int smac_ui_handle_prefs_event(smac_ui_state *ui, const smac_ui_layout *lay,
                              const smac_input_event *ev);
void smac_ui_render_prefs(const smac_ui_state *ui, const smac_ui_layout *lay,
                          smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh);
void smac_ui_open_files(smac_ui_state *ui);
int smac_ui_handle_files_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                              const smac_ui_layout *lay, const smac_input_event *ev);
void smac_ui_render_files(const smac_ui_state *ui, const smac_ui_layout *lay,
                          smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh);
void smac_ui_open_text_entry(smac_ui_state *ui, uint8_t purpose, uint8_t return_screen,
                             uint32_t target_id, const char *initial);
int smac_ui_handle_text_entry_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                                   const smac_ui_layout *lay, const smac_input_event *ev);
void smac_ui_render_text_entry(const smac_ui_state *ui, const smac_ui_layout *lay,
                               smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh);

void smac_ui_open_editor(smac_ui_state *ui, const smac_world *w);
int smac_ui_handle_editor_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                                const smac_ui_layout *lay, const smac_input_event *ev);
int smac_ui_handle_editor_map_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                                    const smac_ui_layout *lay, const smac_input_event *ev);
void smac_ui_render_editor(const smac_ui_state *ui, const smac_world *w,
                           const smac_ui_layout *lay, smac_iso_assets *assets,
                           uint32_t *fb, unsigned vw, unsigned vh);
int smac_ui_editor_submit_text(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt);
void smac_ui_editor_free_buffers(smac_ui_state *ui);
void smac_ui_editor_scrub(smac_ui_state *ui);

void smac_ui_apply_shader_fb(uint32_t *fb, unsigned vw, unsigned vh, uint8_t shader_mode);
void smac_ui_record_move_fx(smac_ui_state *ui, uint32_t unit_id, int32_t fx, int32_t fy, int32_t tx, int32_t ty);
void smac_ui_record_combat_fx(smac_ui_state *ui, int32_t fx, int32_t fy, int32_t tx, int32_t ty, int is_psi, const char *banner);
void smac_ui_record_combat_fx_ex(smac_ui_state *ui, int32_t fx, int32_t fy, int32_t tx, int32_t ty, int is_psi, uint8_t weapon_kind, const char *banner);
void smac_ui_set_zoom_step(smac_iso_camera *cam, uint8_t step);
void smac_ui_open_mods(smac_ui_state *ui);
int smac_ui_handle_mods_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt, const smac_ui_layout *lay, const smac_input_event *ev);
void smac_ui_render_mods(const smac_ui_state *ui, const smac_ui_layout *lay, smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh);
void smac_ui_open_multiplayer(smac_ui_state *ui);
int smac_ui_handle_multiplayer_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt, const smac_ui_layout *lay, const smac_input_event *ev);
void smac_ui_render_multiplayer(const smac_ui_state *ui, const smac_ui_layout *lay, smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh);
void smac_ui_multiplayer_tick(smac_ui_state *ui, smac_world *w);
void smac_ui_multiplayer_free(smac_ui_state *ui);

#endif
