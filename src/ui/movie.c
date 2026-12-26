/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/movie.h"
#include "fmt/txt.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(SMAC_MOVIE_MAX_SOURCE_BYTES <= SMAC_WVE_MAX_FILE_BYTES,
               "WVE limit must cover movie source cap");

typedef struct movie_audio_ctx {
    smac_movie_player *mp;
    uint32_t chunk_seq;
} movie_audio_ctx;

static void wve_audio_sink(void *user, const int16_t *samples,
                           size_t frame_count, uint32_t sample_rate,
                           uint16_t channels)
{
    movie_audio_ctx *ctx = user;
    if (!ctx || !ctx->mp || !samples || frame_count == 0u) return;

    smac_movie_player *mp = ctx->mp;
    mp->audio_frames += frame_count;
    if (!mp->audio) return;

    size_t offset = 0u;
    while (offset < frame_count) {
        size_t chunk = frame_count - offset;
        if (chunk > SMAC_MOVIE_MAX_AUDIO_SCRATCH_FRAMES)
            chunk = SMAC_MOVIE_MAX_AUDIO_SCRATCH_FRAMES;
        uint64_t tag = UINT64_C(0x4d4f564100000000) ^ (uint64_t)ctx->chunk_seq++;
        int interrupt = !mp->started_audio;
        if (smac_audio_queue_speech_pcm(mp->audio, tag,
                                        samples + offset * channels,
                                        chunk, sample_rate, channels,
                                        interrupt) == 0) {
            mp->started_audio = 1;
        }
        offset += chunk;
    }
}

static void pack_rgba_bytes(const unsigned char *raw, size_t pixels, uint32_t *dst)
{
    for (size_t i = 0u; i < pixels; ++i) {
        uint8_t px[4];
        memcpy(px, raw + i * 4u, 4u);
        dst[i] = ((uint32_t)px[0] << 24u) | ((uint32_t)px[1] << 16u) |
                 ((uint32_t)px[2] << 8u) | (uint32_t)px[3];
    }
}

void smac_movie_index_init(smac_movie_index *idx)
{
    if (!idx) return;
    memset(idx, 0, sizeof *idx);
}

int smac_movie_index_parse(smac_movie_index *idx, const uint8_t *data, size_t len)
{
    if (!idx || !data || len == 0u) return -1;
    smac_movie_index next;
    smac_movie_index_init(&next);

    smac_txt_doc doc = {0};
    if (smac_txt_parse(data, len, &doc) != 0) return -1;

    const smac_txt_section *sec = smac_txt_find_section(&doc, "PROJECTS");
    if (!sec) {
        smac_txt_free(&doc);
        return -1;
    }

    for (size_t i = 0u; i < sec->line_count && next.count < SMAC_MOVIE_MAX_ENTRIES; ++i) {
        char scratch[256];
        const char *fields[4];
        size_t nf = smac_txt_split_csv(sec->lines[i], scratch, sizeof scratch, fields, 4u);
        if (nf < 2u || !fields[0][0]) continue;
        int32_t proj_idx = -1;
        if (smac_txt_parse_i32(fields[1], &proj_idx) != 0 || proj_idx < 0) continue;

        char vpath[128];
        int has_ext = strchr(fields[0], '.') != NULL;
        int n = snprintf(vpath, sizeof vpath, "movies/%s%s", fields[0], has_ext ? "" : ".wve");
        if (n <= 0 || (size_t)n >= sizeof vpath) continue;
        uint64_t h = smac_audio_path_hash(vpath);
        if (!h) continue;
        next.entries[next.count++] = (smac_movie_entry){
            .project_index = proj_idx,
            .path_hash = h
        };
    }

    smac_txt_free(&doc);
    *idx = next;
    return 0;
}

int smac_movie_index_load(smac_movie_index *idx, const smac_vfs *vfs)
{
    if (!idx || !vfs) return -1;
    const char *path = smac_audio_find_vfs_by_hash(vfs, SMAC_MOVIE_INDEX_HASH);
    if (!path) return -1;
    uint8_t *buf = NULL;
    size_t len = 0u;
    if (smac_vfs_read_file(vfs, path, SMAC_TXT_MAX_FILE_BYTES, &buf, &len) != 0)
        return -1;
    int rc = smac_movie_index_parse(idx, buf, len);
    free(buf);
    return rc;
}

uint64_t smac_movie_index_lookup(const smac_movie_index *idx, int32_t project_index)
{
    if (!idx || project_index < 0) return 0u;
    for (size_t i = 0u; i < idx->count; ++i) {
        if (idx->entries[i].project_index == project_index)
            return idx->entries[i].path_hash;
    }
    return 0u;
}

void smac_movie_init(smac_movie_player *mp)
{
    if (!mp) return;
    memset(mp, 0, sizeof *mp);
}

void smac_movie_close(smac_movie_player *mp)
{
    if (!mp) return;
    if (mp->kind == SMAC_MOVIE_WVE) smac_wve_close(&mp->wve);
    else if (mp->kind == SMAC_MOVIE_FLC) smac_flc_close(&mp->flc);
    free(mp->src_buf);
    free(mp->rgba_buf);
    free(mp->rgba32_buf);
    memset(mp, 0, sizeof *mp);
}

const uint8_t *smac_movie_frame_rgba32(const smac_movie_player *mp)
{
    if (!mp || !mp->active || !mp->width || !mp->height) return NULL;
    if (mp->kind == SMAC_MOVIE_WVE)
        return mp->wve.has_frame ? mp->wve.rgba : NULL;
    if (mp->kind == SMAC_MOVIE_FLC) return mp->rgba32_buf;
    return NULL;
}

static uint32_t delay_or_default(uint32_t d)
{
    return d > 0u ? d : SMAC_MOVIE_DEFAULT_DELAY_MS;
}

static int decode_wve_frame(smac_movie_player *mp)
{
    movie_audio_ctx ctx = {.mp = mp, .chunk_seq = mp->frames_shown};
    int rc = smac_wve_next_frame(&mp->wve, wve_audio_sink, &ctx);
    if (rc == SMAC_WVE_EOF) {
        mp->active = 0;
        mp->finished = 1;
        return 1;
    }
    if (rc != SMAC_WVE_OK || !mp->wve.has_frame || !mp->wve.rgba)
        return -1;

    mp->rgba_buf_synced = 0;
    mp->frame_delay_ms = delay_or_default(mp->wve.frame_delay_ms);
    ++mp->frames_shown;
    return 0;
}

static int decode_flc_frame(smac_movie_player *mp)
{
    if (!mp->flc.has_ring && mp->frames_shown >= mp->flc.frame_count) {
        mp->active = 0;
        mp->finished = 1;
        return 1;
    }
    if (smac_flc_next_frame(&mp->flc) != 0) return -1;
    size_t pixels = (size_t)mp->width * (size_t)mp->height;
    if (pixels > SIZE_MAX / 4u || pixels * 4u > mp->rgba32_cap_bytes) return -1;
    if (smac_flc_to_rgba32(&mp->flc, mp->rgba32_buf, pixels * 4u) != 0)
        return -1;
    mp->rgba_buf_synced = 0;
    mp->frame_delay_ms = delay_or_default(mp->flc.frame_delay_ms);
    ++mp->frames_shown;
    return 0;
}

int smac_movie_open_wve(smac_movie_player *mp, const uint8_t *data, size_t len,
                        smac_audio_engine *audio)
{
    if (!mp || !data || len < 16u || len > SMAC_MOVIE_MAX_SOURCE_BYTES) return -1;
    smac_movie_close(mp);

    mp->src_len = len;
    mp->audio = audio;

    if (smac_wve_open(data, len, &mp->wve) != SMAC_WVE_OK) {
        smac_movie_close(mp);
        return -1;
    }
    mp->kind = SMAC_MOVIE_WVE;
    size_t pixels = (size_t)mp->wve.width * (size_t)mp->wve.height;
    if (pixels == 0u || pixels > SMAC_MOVIE_MAX_FRAME_BYTES / sizeof(uint32_t)) {
        smac_movie_close(mp);
        return -1;
    }
    mp->width = mp->wve.width;
    mp->height = mp->wve.height;
    mp->mem_bytes = len;
    mp->active = 1;
    mp->paused = 0;
    mp->finished = 0;

    if (decode_wve_frame(mp) < 0) {
        smac_movie_close(mp);
        return -1;
    }
    return 0;
}

int smac_movie_open_flc(smac_movie_player *mp, const uint8_t *data, size_t len)
{
    if (!mp || !data || len < SMAC_FLC_HEADER_BYTES || len > SMAC_FLC_MAX_FILE_BYTES)
        return -1;
    smac_movie_close(mp);

    mp->src_buf = malloc(len);
    if (!mp->src_buf) return -1;
    memcpy(mp->src_buf, data, len);
    mp->src_len = len;

    if (smac_flc_open(mp->src_buf, len, &mp->flc) != 0) {
        smac_movie_close(mp);
        return -1;
    }
    mp->kind = SMAC_MOVIE_FLC;
    size_t pixels = (size_t)mp->flc.width * (size_t)mp->flc.height;
    if (pixels == 0u || pixels > SMAC_MOVIE_MAX_FRAME_BYTES / sizeof(uint32_t)) {
        smac_movie_close(mp);
        return -1;
    }
    mp->rgba32_buf = calloc(pixels, 4u);
    if (!mp->rgba32_buf) {
        smac_movie_close(mp);
        return -1;
    }
    mp->rgba32_cap_bytes = pixels * 4u;
    mp->width = mp->flc.width;
    mp->height = mp->flc.height;
    mp->mem_bytes = len + mp->rgba32_cap_bytes;
    mp->active = 1;
    mp->paused = 0;
    mp->finished = 0;

    if (decode_flc_frame(mp) != 0) {
        smac_movie_close(mp);
        return -1;
    }
    return 0;
}

int smac_movie_open_vfs_hash(smac_movie_player *mp, const smac_vfs *vfs,
                             uint64_t path_hash, smac_audio_engine *audio)
{
    if (!mp || !vfs || !path_hash) return -1;
    const char *path = smac_audio_find_vfs_by_hash(vfs, path_hash);
    if (!path) return -1;

    uint8_t *buf = NULL;
    size_t len = 0u;
    if (smac_vfs_read_file(vfs, path, SMAC_MOVIE_MAX_SOURCE_BYTES, &buf, &len) != 0)
        return -1;

    size_t plen = strlen(path);
    int is_flc = plen >= 4u &&
                 ((path[plen - 4u] == '.') &&
                  (path[plen - 3u] == 'f' || path[plen - 3u] == 'F') &&
                  (path[plen - 2u] == 'l' || path[plen - 2u] == 'L') &&
                  (path[plen - 1u] == 'c' || path[plen - 1u] == 'C'));
    int rc = is_flc ? smac_movie_open_flc(mp, buf, len)
                    : smac_movie_open_wve(mp, buf, len, audio);
    free(buf);
    return rc;
}

int smac_movie_step(smac_movie_player *mp, uint32_t dt_ms)
{
    if (!mp || !mp->active) return 0;
    if (mp->paused) return 1;

    mp->accum_ms += dt_ms;
    uint32_t guard = 0u;
    while (mp->active && mp->accum_ms >= delay_or_default(mp->frame_delay_ms) &&
           guard < 8u) {
        mp->accum_ms -= delay_or_default(mp->frame_delay_ms);
        ++guard;
        int rc = (mp->kind == SMAC_MOVIE_WVE)
                     ? decode_wve_frame(mp)
                     : decode_flc_frame(mp);
        if (rc < 0) {
            mp->active = 0;
            mp->finished = 1;
            return 0;
        }
        if (rc > 0) return 0;
    }
    return mp->active ? 1 : 0;
}

void smac_movie_set_paused(smac_movie_player *mp, int paused)
{
    if (mp && mp->active) mp->paused = paused ? 1 : 0;
}

void smac_movie_toggle_pause(smac_movie_player *mp)
{
    if (mp && mp->active) mp->paused = !mp->paused;
}

void smac_movie_skip(smac_movie_player *mp)
{
    if (!mp) return;
    if (mp->audio && mp->started_audio)
        smac_audio_clear_speech(mp->audio);
    smac_movie_close(mp);
    mp->finished = 1;
}

int smac_movie_layout(const smac_movie_player *mp, unsigned vw, unsigned vh,
                      int32_t *out_dx, int32_t *out_dy, uint32_t *out_dw,
                      uint32_t *out_dh, uint32_t *out_bar_h)
{
    if (!mp || !mp->active || !mp->width || !mp->height || !vw || !vh ||
        !out_dx || !out_dy || !out_dw || !out_dh || !out_bar_h) return -1;

    int32_t bar_h = vh >= 400u ? 28 : 18;
    int32_t avail_w = (int32_t)vw;
    int32_t avail_h = (int32_t)vh - bar_h;
    if (avail_h < 16) { avail_h = (int32_t)vh; bar_h = 0; }

    int32_t dw = avail_w;
    int32_t dh = (int32_t)((int64_t)dw * mp->height / mp->width);
    if (dh > avail_h) {
        dh = avail_h;
        dw = (int32_t)((int64_t)dh * mp->width / mp->height);
    }
    if (dw <= 0) dw = 1;
    if (dh <= 0) dh = 1;

    *out_dx = ((int32_t)vw - dw) / 2;
    *out_dy = (avail_h - dh) / 2;
    *out_dw = (uint32_t)dw;
    *out_dh = (uint32_t)dh;
    *out_bar_h = (uint32_t)bar_h;
    return 0;
}

void smac_movie_render_bar(const smac_movie_player *mp, uint32_t *bar_fb,
                           unsigned vw, unsigned bar_h, smac_iso_assets *assets)
{
    if (!mp || !bar_fb || !vw || !bar_h) return;
    smac_iso_draw_rect(bar_fb, vw, bar_h, 0, 0, (int32_t)vw, (int32_t)bar_h, 0x04070BFFu);
    if (assets && bar_h >= 12u) {
        const char *hint = mp->paused
            ? "PAUSED - P / START: Resume   ESC / CLICK / B: Skip"
            : "ESC / CLICK / B: Skip   P / START: Pause";
        int32_t tw = smac_iso_measure_text_ex(assets, SMAC_ISO_FONT_UI, hint);
        int32_t tx = ((int32_t)vw - tw) / 2;
        if (tx < 4) tx = 4;
        smac_iso_draw_text_ex(assets, SMAC_ISO_FONT_UI, bar_fb, vw, bar_h,
                              tx, 6, hint, 0x90B8C8FFu);
    }
}

int smac_movie_render(const smac_movie_player *mp, uint32_t *fb,
                      unsigned vw, unsigned vh, smac_iso_assets *assets)
{
    int32_t dx, dy;
    uint32_t dw, dh, bar_h;
    if (!mp || !fb || vw == 0u || vh == 0u) return -1;
    smac_iso_draw_rect(fb, vw, vh, 0, 0, (int32_t)vw, (int32_t)vh, 0x04070BFFu);
    const uint8_t *raw = smac_movie_frame_rgba32(mp);
    if (!raw || smac_movie_layout(mp, vw, vh, &dx, &dy, &dw, &dh, &bar_h) != 0)
        return 0;
    size_t pixels = (size_t)mp->width * (size_t)mp->height;
    uint32_t *tmp = NULL;
    uint32_t *rgba = mp->rgba_buf;
    if (!rgba || !mp->rgba_buf_synced || mp->rgba_cap_pixels < pixels) {
        if (pixels > SIZE_MAX / sizeof *tmp) return 0;
        tmp = malloc(pixels * sizeof *tmp);
        if (!tmp) return 0;
        pack_rgba_bytes(raw, pixels, tmp);
        rgba = tmp;
    }
    smac_iso_sprite frame = {
        .rgba = rgba,
        .w = mp->width,
        .h = mp->height
    };
    smac_iso_blit_sprite(fb, vw, vh, &frame, dx, dy, (uint32_t)dw, (uint32_t)dh);
    free(tmp);

    if (bar_h)
        smac_movie_render_bar(mp, fb + (size_t)(vh - bar_h) * vw, vw, bar_h, assets);
    return 0;
}
