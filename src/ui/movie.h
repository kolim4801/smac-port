/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_UI_MOVIE_H
#define SMAC_UI_MOVIE_H

#include "audio/audio.h"
#include "fmt/flc.h"
#include "fmt/wve.h"
#include "render/iso.h"
#include "vfs/vfs.h"

#include <stddef.h>
#include <stdint.h>

#define SMAC_MOVIE_MAX_SOURCE_BYTES (64u * 1024u * 1024u)

enum {
    SMAC_MOVIE_MAX_FRAME_BYTES = 4u * 1024u * 1024u,
    SMAC_MOVIE_MAX_AUDIO_SCRATCH_FRAMES = 65536u,
    SMAC_MOVIE_MAX_ENTRIES = 64u,
    SMAC_MOVIE_DEFAULT_DELAY_MS = 67u
};

#define SMAC_MOVIE_INDEX_HASH      UINT64_C(0x4cd48c671c8a3ac3)
#define SMAC_MOVIE_HASH_OPENING    UINT64_C(0x80ac580ed0cd5675)
#define SMAC_MOVIE_HASH_OPENINGX   UINT64_C(0x228af3f5c3dc7c37)
#define SMAC_MOVIE_HASH_OPEN       UINT64_C(0xd5a160256ae42e63)
#define SMAC_MOVIE_HASH_VICTORY_A  UINT64_C(0x4c32e0572f0dcc86)
#define SMAC_MOVIE_HASH_VICTORY_B  UINT64_C(0x6724929975ba1ab9)
#define SMAC_MOVIE_HASH_DEFEAT_M   UINT64_C(0xfc1c19b3a7fb6a4a)
#define SMAC_MOVIE_HASH_DEFEAT_W   UINT64_C(0xd66ff6dbfc7432bc)
#define SMAC_MOVIE_HASH_DEFEAT_A   UINT64_C(0x6b0fdc35b38b1b9d)
#define SMAC_MOVIE_HASH_TRANSCEND  UINT64_C(0xa9a2e3a9e85ee881)
#define SMAC_MOVIE_HASH_THEYTRANSCEND UINT64_C(0x4a0cae3509c9ac87)

typedef enum smac_movie_kind {
    SMAC_MOVIE_NONE = 0,
    SMAC_MOVIE_WVE,
    SMAC_MOVIE_FLC
} smac_movie_kind;

typedef struct smac_movie_entry {
    int32_t project_index;
    uint64_t path_hash;
} smac_movie_entry;

typedef struct smac_movie_index {
    smac_movie_entry entries[SMAC_MOVIE_MAX_ENTRIES];
    size_t count;
} smac_movie_index;

typedef struct smac_movie_player {
    smac_movie_kind kind;
    smac_wve wve;
    smac_flc flc;
    uint8_t *src_buf;
    size_t src_len;
    uint32_t *rgba_buf;
    size_t rgba_cap_pixels;
    uint8_t *rgba32_buf;
    size_t rgba32_cap_bytes;
    int rgba_buf_synced;
    uint16_t width;
    uint16_t height;
    uint32_t frame_delay_ms;
    uint32_t accum_ms;
    uint32_t frames_shown;
    uint64_t audio_frames;
    size_t mem_bytes;
    int active;
    int paused;
    int finished;
    int started_audio;
    smac_audio_engine *audio;
} smac_movie_player;

void smac_movie_index_init(smac_movie_index *idx);
int smac_movie_index_parse(smac_movie_index *idx, const uint8_t *data, size_t len);
int smac_movie_index_load(smac_movie_index *idx, const smac_vfs *vfs);
uint64_t smac_movie_index_lookup(const smac_movie_index *idx, int32_t project_index);

void smac_movie_init(smac_movie_player *mp);
void smac_movie_close(smac_movie_player *mp);
const uint8_t *smac_movie_frame_rgba32(const smac_movie_player *mp);
int smac_movie_open_wve(smac_movie_player *mp, const uint8_t *data, size_t len,
                        smac_audio_engine *audio);
int smac_movie_open_flc(smac_movie_player *mp, const uint8_t *data, size_t len);
int smac_movie_open_vfs_hash(smac_movie_player *mp, const smac_vfs *vfs,
                             uint64_t path_hash, smac_audio_engine *audio);

int smac_movie_step(smac_movie_player *mp, uint32_t dt_ms);
void smac_movie_set_paused(smac_movie_player *mp, int paused);
void smac_movie_toggle_pause(smac_movie_player *mp);
void smac_movie_skip(smac_movie_player *mp);
int smac_movie_layout(const smac_movie_player *mp, unsigned vw, unsigned vh,
                      int32_t *out_dx, int32_t *out_dy, uint32_t *out_dw,
                      uint32_t *out_dh, uint32_t *out_bar_h);
void smac_movie_render_bar(const smac_movie_player *mp, uint32_t *bar_fb,
                           unsigned vw, unsigned bar_h, smac_iso_assets *assets);
int smac_movie_render(const smac_movie_player *mp, uint32_t *fb,
                      unsigned vw, unsigned vh, smac_iso_assets *assets);

#endif /* SMAC_UI_MOVIE_H */
