/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_UI_SESSION_H
#define SMAC_UI_SESSION_H

#include "audio/audio.h"
#include "fmt/scenario_txt.h"
#include "rules/rules.h"
#include "sim/world.h"
#include "ui/game_ui.h"
#include "ui/movie.h"
#include "vfs/vfs.h"

#include <stdint.h>

typedef struct smac_session_cfg {
    const char *data_dir;       /* owner installed tree root */
    const char *overlay_dir;
    const char *const *overlay_dirs;
    size_t overlay_dir_count;
    const char *map_rel;        /* optional relative .MP path inside data_dir */
    const char *scenario_rel;   /* optional relative .SC/.sav path inside data_dir (or absolute path if starts with '/') */
    const char *save_path;      /* optional disk path for Save/Load checkpoints */
    uint8_t use_expansion;      /* 0 = base ruleset, 1 = expansion ruleset */
    uint8_t human_mask;         /* bitmask of human factions (bits 1..7; 0 = auto from save or 0x02 for maps) */
    uint8_t has_seed;
    uint64_t seed;              /* deterministic RNG seed */
    unsigned vw;
    unsigned vh;
    uint8_t use_worldgen;
    smac_world_gen_opts gen_opts;
    uint8_t has_start_screen;
    uint8_t reveal_map;
    uint8_t start_screen;      /* smac_ui_screen; ignored unless has_start_screen */
    uint8_t smart_ai;
    uint8_t bugfix_rules;
} smac_session_cfg;

typedef struct smac_session {
    smac_vfs *vfs;
    smac_rules rules;
    smac_dialog_script scenario_script;
    smac_dialog_script tutor_script;
    smac_world world;
    smac_iso_assets assets;
    smac_ui_state ui;
    smac_audio_engine audio;
    smac_movie_index movie_index;
    smac_movie_player movie;
    uint64_t project_movies_shown;
    uint8_t ending_movie_shown;
    uint32_t *fb;
    unsigned vw;
    unsigned vh;
    int loaded;
} smac_session;

int smac_session_open(smac_session *s, const smac_session_cfg *cfg, smac_seats *seats_opt);
void smac_session_close(smac_session *s);
int smac_session_resize(smac_session *s, unsigned vw, unsigned vh);
int smac_session_format_scenario_msg(const smac_session *s, smac_scenario_msg_kind kind,
                                     uint8_t faction_id, char *out, size_t out_cap);
int smac_session_render(smac_session *s);
int smac_session_render_interp(smac_session *s, double alpha);
int smac_session_write_ppm(const smac_session *s, const char *path);
int smac_session_play_cue(smac_session *s, smac_audio_cue cue);
size_t smac_session_mix_audio(smac_session *s, int16_t *out_stereo, size_t frames);
int smac_session_play_intro_movie(smac_session *s);
int smac_session_play_project_movie(smac_session *s, int32_t project_index);
int smac_session_play_ending_movie(smac_session *s);
int smac_session_tick(smac_session *s, uint32_t dt_ms);
int smac_session_handle_event(smac_session *s, smac_seats *seats,
                              const smac_input_event *ev);

#endif
