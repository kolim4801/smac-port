/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "audio/audio.h"
#include "fmt/flc.h"
#include "fmt/txt.h"
#include "fmt/wve.h"
#include "ui/movie.h"
#include "ui/session.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond) do {                                                     \
    if (!(cond)) {                                                           \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond);             \
        goto cleanup;                                                        \
    }                                                                        \
} while (0)

enum {
    FLC_FRAME = 0xF1FA,
    FLC_COLOR_256 = 4,
    FLC_BLACK = 13,
    FLC_BYTE_RUN = 15,
    FLC_WIDTH = 5,
    FLC_HEIGHT = 3,
    FLC_HDR = SMAC_FLC_HEADER_BYTES,
    FLC_FHDR = 16,
    FLC_SHDR = 6
};

static void put_u16(uint8_t *dst, uint16_t v)
{
    dst[0] = (uint8_t)v;
    dst[1] = (uint8_t)(v >> 8);
}

static void put_u32(uint8_t *dst, uint32_t v)
{
    put_u16(dst, (uint16_t)v);
    put_u16(dst + 2, (uint16_t)(v >> 16));
}

static size_t subchunk(uint8_t *dst, uint16_t type, const uint8_t *pl, size_t plen)
{
    put_u32(dst, (uint32_t)(FLC_SHDR + plen));
    put_u16(dst + 4, type);
    if (plen != 0u) memcpy(dst + FLC_SHDR, pl, plen);
    return FLC_SHDR + plen;
}

static size_t build_synth_flc(uint8_t *buf, size_t cap)
{
    static const uint8_t rgb[] = {1, 0, 1, 3, 200, 120, 40, 200, 120, 40, 200, 120, 40};
    static const uint8_t runs[] = {1, 5, 1, 1, 5, 2, 1, 5, 3};
    if (cap < FLC_HDR + 256u) return 0u;
    memset(buf, 0, cap);

    size_t f1_off = FLC_HDR;
    size_t pos = f1_off + FLC_FHDR;
    pos += subchunk(buf + pos, FLC_COLOR_256, rgb, sizeof rgb);
    pos += subchunk(buf + pos, FLC_BYTE_RUN, runs, sizeof runs);
    put_u32(buf + f1_off, (uint32_t)(pos - f1_off));
    put_u16(buf + f1_off + 4, FLC_FRAME);
    put_u16(buf + f1_off + 6, 2u);
    put_u16(buf + f1_off + 8, 50u);

    size_t f2_off = pos;
    pos = f2_off + FLC_FHDR;
    pos += subchunk(buf + pos, FLC_BLACK, NULL, 0u);
    put_u32(buf + f2_off, (uint32_t)(pos - f2_off));
    put_u16(buf + f2_off + 4, FLC_FRAME);
    put_u16(buf + f2_off + 6, 1u);
    put_u16(buf + f2_off + 8, 50u);

    put_u32(buf, (uint32_t)pos);
    put_u16(buf + 4, SMAC_FLC_MAGIC);
    put_u16(buf + 6, 2u);
    put_u16(buf + 8, FLC_WIDTH);
    put_u16(buf + 10, FLC_HEIGHT);
    put_u16(buf + 12, 8u);
    put_u16(buf + 14, 3u);
    put_u32(buf + 16, 50u);
    put_u32(buf + 80, (uint32_t)f1_off);
    put_u32(buf + 84, (uint32_t)f2_off);
    return pos;
}

static int test_movie_index_parser(void)
{
    int result = 1;
    smac_movie_index idx;
    smac_movie_index_init(&idx);

    static const char script[] =
        "; index comment\r\n"
        "#PROJECTS\r\n"
        "clipAlpha, 0\r\n"
        "clipBeta, 1\r\n"
        "clipGamma, 7\r\n"
        "#END\r\n";
    CHECK(smac_movie_index_parse(&idx, (const uint8_t *)script, sizeof(script) - 1u) == 0);
    CHECK(idx.count == 3u);
    CHECK(smac_movie_index_lookup(&idx, 0) == smac_audio_path_hash("movies/clipalpha.wve"));
    CHECK(smac_movie_index_lookup(&idx, 1) == smac_audio_path_hash("movies/clipbeta.wve"));
    CHECK(smac_movie_index_lookup(&idx, 7) == smac_audio_path_hash("movies/clipgamma.wve"));
    CHECK(smac_movie_index_lookup(&idx, 99) == 0u);

    static const char bad_script[] = "#OTHER\r\na, 0\r\n";
    CHECK(smac_movie_index_parse(&idx, (const uint8_t *)bad_script, sizeof(bad_script) - 1u) != 0);
    CHECK(idx.count == 3u);
    result = 0;

cleanup:
    return result;
}

static int test_flc_lifecycle_and_cadence(void)
{
    int result = 1;
    uint8_t buf[512];
    uint32_t fb[64u * 48u];
    smac_movie_player mp;
    smac_movie_init(&mp);

    size_t flen = build_synth_flc(buf, sizeof buf);
    CHECK(flen > SMAC_FLC_HEADER_BYTES);
    CHECK(smac_movie_open_flc(&mp, buf, flen) == 0);
    CHECK(mp.active == 1 && mp.paused == 0 && mp.finished == 0);
    CHECK(mp.frames_shown == 1u && mp.width == FLC_WIDTH && mp.height == FLC_HEIGHT);
    CHECK(mp.mem_bytes <= SMAC_MOVIE_MAX_SOURCE_BYTES + SMAC_MOVIE_MAX_FRAME_BYTES);

    CHECK(smac_movie_render(&mp, fb, 64u, 48u, NULL) == 0);
    int saw_nonbg = 0;
    for (size_t i = 0u; i < 64u * 48u; ++i) {
        if (fb[i] != 0x04070BFFu) {
            saw_nonbg = 1;
            break;
        }
    }
    CHECK(saw_nonbg == 1);

    CHECK(smac_movie_step(&mp, 20u) == 1 && mp.frames_shown == 1u);
    smac_movie_toggle_pause(&mp);
    CHECK(mp.paused == 1);
    CHECK(smac_movie_step(&mp, 200u) == 1 && mp.frames_shown == 1u);
    smac_movie_toggle_pause(&mp);
    CHECK(mp.paused == 0);
    CHECK(smac_movie_step(&mp, 30u) == 1 && mp.frames_shown == 2u);
    CHECK(smac_movie_step(&mp, 50u) == 0 && mp.active == 0 && mp.finished == 1);

    CHECK(smac_movie_open_flc(&mp, buf, flen) == 0);
    smac_movie_skip(&mp);
    CHECK(mp.active == 0 && mp.finished == 1);

    CHECK(smac_movie_open_flc(&mp, buf, SMAC_MOVIE_MAX_SOURCE_BYTES + 1u) != 0);
    CHECK(smac_movie_open_flc(&mp, buf, SMAC_FLC_MAX_FILE_BYTES + 1u) != 0);
    CHECK(smac_movie_open_wve(&mp, buf, SMAC_MOVIE_MAX_SOURCE_BYTES + 1u, NULL) != 0);
    result = 0;

cleanup:
    smac_movie_close(&mp);
    return result;
}

static size_t build_synth_wve(uint8_t *out, size_t cap)
{
    static const uint8_t schl[28] = {
        'S', 'C', 'H', 'l', 28, 0, 0, 0, 'P', 'T', 0, 0, 0xFD,
        0x82, 1, 2, 0x83, 1, 7, 0x84, 2, 0x56, 0x22, 0xFF, 0, 0, 0, 0
    };
    static const uint8_t sccl[12] = {'S', 'C', 'C', 'l', 12, 0, 0, 0, 2, 0, 0, 0};
    static const uint8_t piqt[24] = {
        'p', 'I', 'Q', 'T', 24, 0, 0, 0, 16, 0, 16, 0, 1, 0, 0, 0,
        0x20, 0x22, 0xA5, 0x94, 0, 0, 0, 0
    };
    static const uint8_t adpcm_hdr[10] = {
        0x00, 0x04, 0x00, 0x04, 0x00, 0xFC, 0x00, 0xFC, 0x00, 0x44
    };
    static const uint8_t scel[8] = {'S', 'C', 'E', 'l', 8, 0, 0, 0};

    size_t need = sizeof schl + sizeof sccl + 50u + sizeof piqt + 50u + sizeof scel;
    if (cap < need) return 0u;
    size_t p = 0u;
    memcpy(out + p, schl, sizeof schl); p += sizeof schl;
    memcpy(out + p, sccl, sizeof sccl); p += sizeof sccl;

    memcpy(out + p, "SCDl", 4u);
    put_u32(out + p + 4u, 50u);
    put_u32(out + p + 8u, 28u);
    memcpy(out + p + 12u, adpcm_hdr, sizeof adpcm_hdr);
    memset(out + p + 22u, 0x1Fu, 28u);
    p += 50u;

    memcpy(out + p, piqt, sizeof piqt); p += sizeof piqt;

    memcpy(out + p, "SCDl", 4u);
    put_u32(out + p + 4u, 50u);
    put_u32(out + p + 8u, 15u);
    memcpy(out + p + 12u, adpcm_hdr, sizeof adpcm_hdr);
    memset(out + p + 22u, 0x1Fu, 28u);
    p += 50u;

    memcpy(out + p, scel, sizeof scel); p += sizeof scel;
    return p;
}

static int test_wve_audio_sync_and_fallback(void)
{
    int result = 1;
    uint8_t wve_buf[256];
    int16_t pcm[256];
    smac_audio_engine audio;
    smac_movie_player mp;

    smac_audio_init(&audio, NULL, UINT64_C(0x1234));
    smac_movie_init(&mp);
    size_t wlen = build_synth_wve(wve_buf, sizeof wve_buf);
    CHECK(wlen > 0u);

    int avail = smac_wve_available();
    const char *req = getenv("SMAC_REQUIRE_LIBAV");
    if (req && strcmp(req, "1") == 0) CHECK(avail == 1);

    int rc = smac_movie_open_wve(&mp, wve_buf, wlen, &audio);
    if (!avail) {
        CHECK(rc != 0 && mp.active == 0);
        result = 0;
        goto cleanup;
    }

    CHECK(rc == 0);
    CHECK(mp.active == 1 && mp.width == 16u && mp.height == 16u);
    CHECK(mp.audio_frames == 28u && mp.started_audio == 1);

    size_t mixed = smac_audio_mix(&audio, pcm, 64u);
    CHECK(mixed == 64u);
    int nonzero = 0;
    for (size_t i = 0u; i < 64u * 2u; ++i) {
        if (pcm[i] != 0) {
            nonzero = 1;
            break;
        }
    }
    CHECK(nonzero == 1);

    CHECK(smac_movie_step(&mp, 100u) == 0);
    CHECK(mp.active == 0 && mp.finished == 1 && mp.audio_frames == 43u);

    CHECK(smac_movie_open_wve(&mp, wve_buf, wlen, &audio) == 0);
    smac_movie_skip(&mp);
    CHECK(mp.active == 0 && mp.finished == 1);
    CHECK(!audio.speech_playing && audio.speech_count == 0u);
    result = 0;

cleanup:
    smac_movie_close(&mp);
    smac_audio_free(&audio);
    return result;
}

static int vfs_has_playable_movie(const smac_vfs *vfs, const uint64_t *hashes, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        const char *path = smac_vfs_find_by_hash(vfs, hashes[i]);
        uint8_t *buf = NULL;
        size_t len = 0;
        if (!path || smac_vfs_read_file(vfs, path, SMAC_MOVIE_MAX_SOURCE_BYTES,
                                        &buf, &len) != 0) continue;
        smac_wve exp = {0};
        int playable = smac_wve_open(buf, len, &exp) == SMAC_WVE_OK &&
                       smac_wve_next_frame(&exp, NULL, NULL) == SMAC_WVE_OK;
        smac_wve_close(&exp);
        free(buf);
        if (playable) return 1;
    }
    return 0;
}

static int movie_matches_expected_vfs(const smac_session *s, const uint64_t *candidates, size_t count)
{
    const smac_wve *actual = &s->movie.wve;
    if (s->movie.kind != SMAC_MOVIE_WVE || actual->has_frame != 1) return 0;
    for (size_t i = 0; i < count; ++i) {
        const char *path = smac_vfs_find_by_hash(s->vfs, candidates[i]);
        uint8_t *exp_buf = NULL;
        size_t exp_len = 0;
        if (!path || smac_vfs_read_file(s->vfs, path, SMAC_MOVIE_MAX_SOURCE_BYTES,
                                        &exp_buf, &exp_len) != 0) continue;
        smac_wve exp = {0};
        int playable = smac_wve_open(exp_buf, exp_len, &exp) == SMAC_WVE_OK &&
                       smac_wve_next_frame(&exp, NULL, NULL) == SMAC_WVE_OK;
        int matches = playable && actual->width == exp.width && actual->height == exp.height &&
                      actual->expected_video_frames == exp.expected_video_frames &&
                      memcmp(actual->rgba, exp.rgba, (size_t)exp.width * exp.height * 4u) == 0;
        smac_wve_close(&exp);
        free(exp_buf);
        if (playable) return matches;
    }
    return 0;
}

static int test_owner_corpus_and_session(const char *owner_dir)
{
    int result = 1;
    smac_session s = {0};
    smac_faction *saved_custom = NULL;
    int custom_saved = 0;
    smac_seats seats;
    smac_seats_init(&seats);
    int dev = smac_seats_register(&seats, SMAC_DEV_MOUSE_KB, "mouse+kb",
                                  SMAC_SEAT_MOUSE_INSTANCE);
    CHECK(dev >= 0);

    smac_session_cfg cfg = {
        .data_dir = owner_dir,
        .vw = 800u,
        .vh = 600u,
        .human_mask = 0x02u,
        .seed = UINT64_C(0x534d4143),
        .has_seed = 1
    };
    CHECK(smac_session_open(&s, &cfg, &seats) == 0);
    CHECK(s.movie_index.count >= 30u);

    smac_rng rng_before = s.world.rng;
    if (smac_wve_available()) {
        if (vfs_has_playable_movie(s.vfs, (const uint64_t[]){SMAC_MOVIE_HASH_OPENING, SMAC_MOVIE_HASH_OPENINGX, SMAC_MOVIE_HASH_OPEN}, 3)) {
            CHECK(smac_session_play_intro_movie(&s) == 0);
        } else {
            CHECK(smac_session_play_project_movie(&s, 0) == 0);
        }
        CHECK(s.movie.active == 1);
        CHECK(smac_session_render(&s) == 0);
        smac_input_event pause_ev = {.cmd = SMAC_CMD_MENU, .device = dev};
        CHECK(smac_session_handle_event(&s, &seats, &pause_ev) > 0);
        CHECK(s.movie.paused == 1);
        smac_input_event skip_ev = {.cmd = SMAC_CMD_CANCEL, .device = dev};
        CHECK(smac_session_handle_event(&s, &seats, &skip_ev) > 0);
        CHECK(s.movie.active == 0);

        const uint8_t saved_type = s.world.victory_type;
        const uint8_t saved_faction = s.world.victory_faction;
        const uint8_t saved_winners = s.world.victory_winners_mask;
        const uint8_t saved_viewer = s.ui.viewer_faction;
        char saved_stem[sizeof s.world.factions[2].file_stem];
        memcpy(saved_stem, s.world.factions[2].file_stem, sizeof saved_stem);
        s.ui.viewer_faction = 1;
        const smac_faction *viewer = smac_world_faction_rules(&s.world, 1);
        CHECK(viewer != NULL);
        char path[sizeof viewer->file_stem + sizeof "movies/.wve"];
        int n = snprintf(path, sizeof path, "movies/%s.wve", viewer->file_stem);
        CHECK(n > 0 && (size_t)n < sizeof path);
        uint64_t viewer_clip = smac_vfs_path_hash(path);
        uint64_t defeat = (viewer->leader_gender[0] == 'F' || viewer->leader_gender[0] == 'f')
                        ? SMAC_MOVIE_HASH_DEFEAT_W : SMAC_MOVIE_HASH_DEFEAT_M;
        for (size_t i = 0; i < viewer->mod_count && i < SMAC_RULES_MAX_MODS; ++i)
            if (smac_txt_ieq(viewer->mods[i].kind, "ALIEN")) defeat = SMAC_MOVIE_HASH_DEFEAT_A;
        CHECK(SMAC_MOVIE_HASH_TRANSCEND == smac_vfs_path_hash("movies/transcend.wve"));
        CHECK(SMAC_MOVIE_HASH_THEYTRANSCEND == smac_vfs_path_hash("movies/theytranscend.wve"));
        s.world.victory_type = SMAC_VICTORY_TRANSCENDENCE;
        s.world.victory_faction = 1; s.world.victory_winners_mask = (uint8_t)(1u << 1);
        if (vfs_has_playable_movie(s.vfs, (const uint64_t[]){SMAC_MOVIE_HASH_TRANSCEND, viewer_clip}, 2)) {
            CHECK(smac_session_play_ending_movie(&s) == 0 && s.movie.active == 1);
            CHECK(movie_matches_expected_vfs(&s, (const uint64_t[]){
                SMAC_MOVIE_HASH_TRANSCEND, viewer_clip}, 2));
            smac_movie_close(&s.movie);
        }
        s.world.victory_faction = 2; s.world.victory_winners_mask = (uint8_t)(1u << 2);
        if (vfs_has_playable_movie(s.vfs, (const uint64_t[]){SMAC_MOVIE_HASH_THEYTRANSCEND, defeat, SMAC_MOVIE_HASH_DEFEAT_M}, 3)) {
            CHECK(smac_session_play_ending_movie(&s) == 0 && s.movie.active == 1);
            CHECK(movie_matches_expected_vfs(&s, (const uint64_t[]){SMAC_MOVIE_HASH_THEYTRANSCEND, defeat, SMAC_MOVIE_HASH_DEFEAT_M}, 3));
            smac_movie_close(&s.movie);
        }
        CHECK(SMAC_MOVIE_HASH_VICTORY_B == smac_vfs_path_hash("movies/close_ct.wve"));
        CHECK(SMAC_MOVIE_HASH_VICTORY_A == smac_vfs_path_hash("movies/close_us.wve"));
        s.world.victory_type = SMAC_VICTORY_PROGENITOR;
        s.ui.viewer_faction = 2;
        s.world.victory_faction = 2; s.world.victory_winners_mask = (uint8_t)(1u << 2);
        const uint64_t caretake_clip = smac_vfs_path_hash("movies/caretake.wve");
        const uint64_t usurper_clip = smac_vfs_path_hash("movies/usurper.wve");
        saved_custom = s.world.custom_factions[2];
        custom_saved = 1;
        s.world.custom_factions[2] = NULL;
        if (vfs_has_playable_movie(s.vfs, (const uint64_t[]){SMAC_MOVIE_HASH_VICTORY_B, caretake_clip}, 2)) {
            strcpy(s.world.factions[2].file_stem, "caretake");
            CHECK(smac_session_play_ending_movie(&s) == 0 && s.movie.active == 1);
            CHECK(s.movie.wve.width > 0);
            CHECK(movie_matches_expected_vfs(&s, (const uint64_t[]){
                SMAC_MOVIE_HASH_VICTORY_B, caretake_clip}, 2));
            smac_movie_close(&s.movie);
        }
        if (vfs_has_playable_movie(s.vfs, (const uint64_t[]){SMAC_MOVIE_HASH_VICTORY_A, usurper_clip}, 2)) {
            strcpy(s.world.factions[2].file_stem, "usurper");
            CHECK(smac_session_play_ending_movie(&s) == 0 && s.movie.active == 1);
            CHECK(s.movie.wve.width > 0);
            CHECK(movie_matches_expected_vfs(&s, (const uint64_t[]){
                SMAC_MOVIE_HASH_VICTORY_A, usurper_clip}, 2));
            smac_movie_close(&s.movie);
        }
        s.ui.viewer_faction = 1;
        s.world.victory_type = SMAC_VICTORY_TIME;
        s.world.victory_faction = 1; s.world.victory_winners_mask = (uint8_t)(1u << 1);
        if (vfs_has_playable_movie(s.vfs, (const uint64_t[]){viewer_clip}, 1)) {
            CHECK(smac_session_play_ending_movie(&s) == 0 && s.movie.active == 1);
            CHECK(movie_matches_expected_vfs(&s, (const uint64_t[]){viewer_clip}, 1));
            smac_movie_close(&s.movie);
        }
        s.world.victory_faction = 2; s.world.victory_winners_mask = (uint8_t)(1u << 2);
        if (vfs_has_playable_movie(s.vfs, (const uint64_t[]){defeat, SMAC_MOVIE_HASH_DEFEAT_M}, 2)) {
            CHECK(smac_session_play_ending_movie(&s) == 0 && s.movie.active == 1);
            CHECK(movie_matches_expected_vfs(&s, (const uint64_t[]){defeat, SMAC_MOVIE_HASH_DEFEAT_M}, 2));
            smac_movie_close(&s.movie);
        }
        s.world.victory_type = saved_type;
        s.world.victory_faction = saved_faction;
        s.world.victory_winners_mask = saved_winners;
        s.ui.viewer_faction = saved_viewer;
        memcpy(s.world.factions[2].file_stem, saved_stem, sizeof saved_stem);
    }
    CHECK(memcmp(&s.world.rng, &rng_before, sizeof rng_before) == 0);
    result = 0;

cleanup:
    if (custom_saved) s.world.custom_factions[2] = saved_custom;
    smac_session_close(&s);
    return result;
}

int main(void)
{
    if (test_movie_index_parser() != 0) return 1;
    if (test_flc_lifecycle_and_cadence() != 0) return 1;
    if (test_wve_audio_sync_and_fallback() != 0) return 1;

    const char *owner_dir = getenv("SMAC_OWNER_DIR");
    if (owner_dir && *owner_dir) {
        if (test_owner_corpus_and_session(owner_dir) != 0) return 1;
    }
    return 0;
}
