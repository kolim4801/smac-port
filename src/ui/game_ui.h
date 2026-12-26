/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_UI_GAME_UI_H
#define SMAC_UI_GAME_UI_H

#include "input/input.h"
#include "render/iso.h"
#include "sim/world.h"

#include <stddef.h>
#include <stdint.h>

typedef enum smac_ui_screen {
    SMAC_UI_SCREEN_MAP = 0,
    SMAC_UI_SCREEN_BASE,
    SMAC_UI_SCREEN_HANDOVER,
    SMAC_UI_SCREEN_MENU,
    SMAC_UI_SCREEN_ENDING,
    SMAC_UI_SCREEN_SOCIO,
    SMAC_UI_SCREEN_WORKSHOP,
    SMAC_UI_SCREEN_DIPLO,
    SMAC_UI_SCREEN_COUNCIL,
    SMAC_UI_SCREEN_ORDERS,
    SMAC_UI_SCREEN_PROBE,
    SMAC_UI_SCREEN_RESEARCH,
    SMAC_UI_SCREEN_DATALINKS,
    SMAC_UI_SCREEN_REPORTS,
    SMAC_UI_SCREEN_PREFS,
    SMAC_UI_SCREEN_TEXT_ENTRY,
    SMAC_UI_SCREEN_FILES,
    SMAC_UI_SCREEN_RECONNECT,
    SMAC_UI_SCREEN_HOTSEAT,
    SMAC_UI_SCREEN_EDITOR,
    SMAC_UI_SCREEN_TITLE,
    SMAC_UI_SCREEN_SETUP,
    SMAC_UI_SCREEN_MODS,
    SMAC_UI_SCREEN_MULTIPLAYER
} smac_ui_screen;

enum {
    SMAC_UI_BAR_NEXT_UNIT = 0,
    SMAC_UI_BAR_FOUND_BASE,
    SMAC_UI_BAR_OPEN_BASE,
    SMAC_UI_BAR_END_TURN,
    SMAC_UI_BAR_MENU,
    SMAC_UI_BAR_COUNT
};

enum {
    SMAC_UI_MENU_RESUME = 0,
    SMAC_UI_MENU_SAVE,
    SMAC_UI_MENU_LOAD,
    SMAC_UI_MENU_END_TURN,
    SMAC_UI_MENU_SOCIO,
    SMAC_UI_MENU_WORKSHOP,
    SMAC_UI_MENU_DIPLO,
    SMAC_UI_MENU_COUNCIL,
    SMAC_UI_MENU_ORDERS,
    SMAC_UI_MENU_RESEARCH,
    SMAC_UI_MENU_DATALINKS,
    SMAC_UI_MENU_REPORTS,
    SMAC_UI_MENU_PREFS,
    SMAC_UI_MENU_FILES,
    SMAC_UI_MENU_HOTSEAT,
    SMAC_UI_MENU_EDITOR,
    SMAC_UI_MENU_MODS,
    SMAC_UI_MENU_MULTIPLAYER,
    SMAC_UI_MENU_CORNER_MARKET,
    SMAC_UI_MENU_RETIRE,
    SMAC_UI_MENU_QUIT,
    SMAC_UI_MENU_COUNT
};

enum {
    SMAC_UI_BASE_ACT_CLOSE = 0,
    SMAC_UI_BASE_ACT_HURRY,
    SMAC_UI_BASE_ACT_SPEC,
    SMAC_UI_BASE_ACT_SPEC_SLOT,
    SMAC_UI_BASE_ACT_GOVERNOR,
    SMAC_UI_BASE_ACT_PREV_BASE,
    SMAC_UI_BASE_ACT_NEXT_BASE,
    SMAC_UI_BASE_ACT_SELL_FAC,
    SMAC_UI_BASE_ACT_STAPLE,
    SMAC_UI_BASE_ACT_COUNT
};

enum { SMAC_UI_WORKSHOP_BTN_COUNT = 6 };

typedef struct smac_ui_prefs {
    uint8_t show_grid;
    uint8_t confirm_actions;
    uint8_t autosave_turn;
    uint8_t pause_end_turn;
    uint8_t show_yields;
    uint8_t colony_preview;
    uint8_t shader_mode;
    uint8_t ui_scale_pct;
    uint8_t smart_ai;
    uint8_t bugfix_rules;
    uint8_t pad_glyph_style;
    uint8_t split_screen;
    uint8_t graphics_mode; /* 0 = Classic, 1 = Enhanced, 2 = Ultra */
} smac_ui_prefs;

typedef enum smac_ui_text_purpose {
    SMAC_UI_TEXT_NONE = 0,
    SMAC_UI_TEXT_RENAME_BASE,
    SMAC_UI_TEXT_SAVE_SLOT,
    SMAC_UI_TEXT_EDITOR_BASE,
    SMAC_UI_TEXT_EDITOR_SAVE,
    SMAC_UI_TEXT_EDITOR_MAP_EXPORT,
    SMAC_UI_TEXT_EDITOR_FACTION_NAME,
    SMAC_UI_TEXT_EDITOR_LEADER_NAME,
    SMAC_UI_TEXT_EDITOR_FACTION_SAVE,
    SMAC_UI_TEXT_RENAME_PROTO
} smac_ui_text_purpose;

enum { SMAC_UI_AUDIO_EVT_CAP = 16 };

typedef enum smac_ui_audio_evt_kind {
    SMAC_UI_AEVT_CUE = 0,
    SMAC_UI_AEVT_BATTLE,
    SMAC_UI_AEVT_SPEECH_PATH
} smac_ui_audio_evt_kind;

typedef struct smac_ui_audio_evt {
    uint8_t kind;
    uint8_t cue; /* Matches smac_audio_cue values 0..18 in src/audio/audio.h. */
    uint8_t interrupt;
    char path[40];
} smac_ui_audio_evt;

typedef struct smac_ui_state {
    smac_ui_screen screen;
    smac_iso_camera cam;
    uint32_t anim_tick;
    int32_t cursor_x;
    int32_t cursor_y;
    uint32_t selected_unit_id;
    uint32_t open_base_id;
    uint8_t viewer_faction;      /* 0 while on handover curtain */
    uint8_t pending_faction;     /* human faction waiting behind curtain */
    uint8_t bar_focus;           /* 0 = map cursor, 1 = bottom action bar */
    uint8_t bar_index;           /* 0..SMAC_UI_BAR_COUNT-1 */
    uint8_t base_focus_zone;     /* 0 = 21-slot radius, 1 = prod list, 2 = actions */
    uint8_t base_radius_slot;    /* 0..20 */
    uint16_t base_prod_cursor;
    uint16_t base_prod_scroll;
    uint8_t base_action_idx;
    uint8_t base_spec_slot, base_sell_idx;
    uint8_t base_confirm_sell, base_confirm_staple;
    uint8_t base_view_mode;     /* 0 = Radius Map, 1 = Aerial View, 2 = Psych/Overview */
    uint8_t socio_draft[SMAC_RULES_SOCIO_CATEGORIES];
    uint8_t socio_alloc[3];
    uint8_t socio_focus_zone, socio_cat, socio_slot, socio_alloc_row, socio_btn_idx;
    uint8_t ws_focus_zone, ws_comp_row, ws_btn_idx;
    uint16_t ws_proto_cursor, ws_proto_scroll;
    uint16_t ws_rename_proto_id; /* UINT16_MAX when no rename is pending. */
    uint8_t ws_chassis, ws_weapon, ws_armor, ws_reactor, ws_abil1, ws_abil2;
    uint8_t diplo_focus_zone, diplo_fac_cursor, diplo_param_row, diplo_btn_idx;
    uint8_t diplo_offer_kind, diplo_give_ec_step, diplo_want_ec_step, diplo_maps_mode;
    int16_t diplo_give_tech, diplo_want_tech;
    char diplo_flavour[192];
    uint8_t modal_open;
    uint8_t modal_kind;       /* 0=none, 1=tech, 2=project/facility, 3=interlude */
    int16_t modal_art_id;     /* tech or facility index, or -1 */
    char modal_title[96];
    char modal_body[8193]; /* SMAC_DIALOG_BODY_MAX_BYTES + 1 */
    uint16_t modal_scroll_line;
    uint16_t modal_max_scroll;
    uint32_t interludes_shown_mask;
    uint8_t council_focus_zone, council_cursor, council_scroll, council_btn_idx;
    uint8_t orders_focus_zone, orders_btn_idx;
    uint16_t orders_cursor, orders_scroll;
    uint32_t probe_unit_id;
    int32_t probe_target_x, probe_target_y;
    uint8_t probe_focus_zone, probe_mission_cursor, probe_opt_row, probe_btn_idx;
    uint8_t probe_frame_faction, probe_high_security, probe_target_faction;
    int16_t probe_target_tech, probe_target_facility;
    uint8_t research_focus_zone, research_cursor, research_scroll, research_btn_idx;
    uint8_t dl_focus_zone, dl_category, dl_btn_idx;
    uint16_t dl_cursor, dl_scroll;
    uint8_t rep_focus_zone, rep_tab, rep_btn_idx;
    uint16_t rep_cursor, rep_scroll;
    smac_ui_prefs prefs;
    uint8_t prefs_focus_zone, prefs_row, prefs_btn_idx;
    uint8_t files_focus_zone, files_btn_idx;
    uint16_t files_cursor, files_scroll;
    char files_confirm_name[48];
    uint8_t hotseat_focus_zone, hotseat_cursor, hotseat_scroll, hotseat_btn_idx;
    uint8_t reconnect_return_screen;
    uint8_t has_seat_snapshot;
    smac_seats seat_snapshot;
    uint8_t text_purpose, text_return_screen, text_focus_zone, text_key_row, text_key_col, text_btn_idx;
    uint32_t text_target_id;
    char text_buf[64];
    uint8_t menu_cursor;         /* 0..SMAC_UI_MENU_COUNT-1 */
    uint8_t title_cursor;
    uint8_t setup_focus_zone;    /* 0 = factions, 1 = size, 2 = difficulty, 3 = buttons */
    uint8_t setup_faction_idx;   /* 0..6, corresponding to faction slots 1..7 */
    uint8_t setup_world_size;
    uint8_t setup_difficulty;
    uint8_t setup_btn_idx;       /* 0 = Launch, 1 = Back */
    uint8_t menu_confirm_retire;
    uint8_t orders_confirm_disband;
    uint8_t confirm_end_turn;
    uint8_t ending_cursor;       /* 0 = Continue, 1 = Quit */
    uint8_t cursor_from_pointer; /* 1 after pointer/touch, 0 after directional step */
    uint8_t show_minimap;
    uint8_t quit_requested;
    uint32_t viewport_w;
    uint32_t viewport_h;
    uint16_t console_bezel_w;
    uint16_t console_bezel_h;
    int32_t pointer_x;
    int32_t pointer_y;
    int pointer_device;         /* seat device owning pointer mode, -1 = none */
    uint8_t *checkpoint_buf;
    size_t checkpoint_len;
    char save_path[256];        /* non-empty path persists checkpoints across sessions */
    char save_dir[256];
    uint8_t editor_tab, editor_focus_zone, editor_row, editor_btn_idx;
    uint8_t editor_paint_mode, editor_omniscient;
    uint8_t reveal_map;
    uint8_t editor_brush_kind, editor_brush_radius, editor_brush_val, editor_brush_erase;
    uint8_t editor_target_faction, editor_diplo_stance, editor_fac_ai_row;
    uint16_t editor_proto_idx, editor_facility_idx;
    int16_t editor_tech_idx;
    char editor_base_name[SMAC_SIM_NAME_BYTES];
    uint8_t *editor_undo_buf;
    size_t editor_undo_len;
    uint8_t *editor_redo_buf;
    size_t editor_redo_len;
    char editor_last_map_file[48];
    char editor_last_faction_file[48];
    char status_msg[96];
    uint32_t anim_unit_id;
    int32_t anim_from_x, anim_from_y, anim_to_x, anim_to_y;
    uint16_t anim_progress_ms, anim_duration_ms;
    uint8_t fx_active, fx_is_psi, fx_ticks_left;
    int32_t fx_from_x, fx_from_y, fx_to_x, fx_to_y;
    char fx_banner[64];
    uint8_t fx_weapon_kind, fx_shake_ticks;
    uint32_t facing_unit_id;
    int32_t facing_fx, facing_fy, facing_tx, facing_ty;
    uint8_t facing_pending;
    uint8_t radial_open, radial_cursor;
    uint8_t cheat_sheet_open, pad_glyph_style;
    uint8_t autosave_slot, screenshot_requested;
    uint8_t pending_smart_ai, pending_bugfix_rules;
    uint8_t setup_roster[7];
    uint8_t mods_focus_zone, mods_cursor, mods_btn_idx, mods_count, mods_apply_requested;
    uint8_t mods_enabled[16];
    char mods_names[16][64];
    char data_dir[256];
    uint8_t mp_focus_zone, mp_cursor, mp_btn_idx, mp_mode, mp_connected, mp_ready, mp_peer_count;
    uint16_t mp_port;
    char mp_host[64], mp_player_name[32], mp_status[96], mp_peers[7][48];
    void *mp_ctx;
    float render_alpha;
    uint8_t cam_smooth_enabled;
    float cam_glide_x, cam_glide_y, cam_glide_prev_x, cam_glide_prev_y;
    int32_t disp_glide_px_x, disp_glide_px_y;
    float cam_vel_x, cam_vel_y;
    int32_t cam_pan_step_x, cam_pan_step_y;
    uint16_t anim_prev_progress_ms;
    uint8_t async_ai_turns;
    uint8_t ai_turn_pending;
    uint8_t ai_native_pending;
    uint8_t ai_turn_steps;
    smac_seats *ai_turn_seats; /* Borrowed seat registry for pending AI steps. */
    float cam_zoom_tw, cam_zoom_prev_tw, cam_zoom_anchor_x, cam_zoom_anchor_y;
    int32_t hover_x, hover_y;
    uint8_t hover_valid;
    uint8_t ai_move_anim_enabled;
    uint8_t ai_move_anims_this_turn;
    smac_ai_turn_slice ai_slice;
    float pan_rem_x, pan_rem_y;
    uint8_t gpu_shader_active;
    uint8_t gpu_zoom_preview;
    uint16_t cam_zoom_base_tw;
    /* Presentation-only audio events, oldest first. */
    smac_ui_audio_evt audio_evts[SMAC_UI_AUDIO_EVT_CAP];
    uint8_t audio_evt_count;
    int32_t split_cam_x, split_cam_y;
    uint8_t split_cam_init;
} smac_ui_state;

typedef struct smac_ui_layout smac_ui_layout;
void smac_ui_display_camera(const smac_ui_state *ui, const smac_ui_layout *lay,
                            unsigned vw, unsigned vh, smac_iso_camera *out);
int smac_ui_gpu_zoom_params(const smac_ui_state *ui, const smac_ui_layout *lay,
                            unsigned vw, unsigned vh, float alpha,
                            unsigned *out_map_h, float *out_zscale,
                            int *out_src_x, int *out_src_y,
                            int *out_src_w, int *out_src_h);
void smac_ui_unzoom_map_point(const smac_ui_state *ui, const smac_ui_layout *lay,
                              unsigned vw, unsigned vh, int32_t px, int32_t py,
                              int32_t *out_x, int32_t *out_y);

void smac_ui_init(smac_ui_state *ui, const smac_world *w, smac_seats *seats_opt,
                  unsigned vw, unsigned vh);
void smac_ui_free(smac_ui_state *ui);
void smac_ui_resize(smac_ui_state *ui, unsigned vw, unsigned vh);
int smac_ui_sync_seats(smac_ui_state *ui, const smac_world *w, smac_seats *seats_opt);
int smac_ui_set_save_path(smac_ui_state *ui, const char *path);
int smac_ui_set_save_dir(smac_ui_state *ui, const char *dir);

/* Advances non-human AI factions until a human faction is active; if multi-human
 * hotseat switched players (or initial multi-human start), engages neutral
 * handover curtain so zero previous/next perspective leaks before confirmation. */
int smac_ui_advance_ai_and_handover(smac_ui_state *ui, smac_world *w,
                                   smac_seats *seats_opt);
int smac_ui_step_ai_turn(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt);
int smac_ui_tick_camera(smac_ui_state *ui, const smac_world *w);

/* Processes one normalized smac_input_event through seat-authority enforcement.
 * Returns 1 if UI/world state changed, 0 if ignored/no-op, -1 on invalid args. */
int smac_ui_handle_event(smac_ui_state *ui, smac_world *w,
                         smac_seats *seats_opt, const smac_input_event *ev);

/* Renders active screen (or neutral redacted handover curtain) into RGBA8888 fb. */
int smac_ui_render(smac_ui_state *ui, const smac_world *w,
                   smac_iso_assets *assets, uint32_t *fb,
                   unsigned vw, unsigned vh);

#endif
