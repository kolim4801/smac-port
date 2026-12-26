/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "fmt/wve.h"
#include "fmt/fmt.h"
#include "fmt/txt.h"
#include "vfs/vfs.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond) do {                                                     \
    if (!(cond)) {                                                           \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond);             \
        return 1;                                                            \
    }                                                                        \
} while (0)

static int check_availability(int available, int is_owner)
{
    const char *req = getenv("SMAC_REQUIRE_LIBAV");
    const char *disable_libav = getenv("SMAC_DISABLE_LIBAV");
    int require_libav = req != NULL && strcmp(req, "1") == 0;
    int disabled = disable_libav != NULL && strcmp(disable_libav, "1") == 0;
    if (require_libav && disabled)
        return 0;
    if (require_libav)
        return available == 1;
    if (disabled)
        return available == 0;
    if (is_owner) {
        const char *allow = getenv("SMAC_ALLOW_UNAVAILABLE_OWNER");
        if (allow == NULL || strcmp(allow, "1") != 0)
            return available == 1;
    }
#ifndef SMAC_BUILD_LIBAV_FORMAT
    return available == 0;
#else
    return available == 0 || available == 1;
#endif
}

static uint16_t rd_u16le(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd_u32le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr_u16le(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void wr_u32le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static int append_chunk(uint8_t *buf, size_t *len, size_t cap,
                        const char tag[4], uint32_t declared_size,
                        const uint8_t *payload, size_t payload_len)
{
    if (*len > cap || cap - *len < 8 || payload_len > cap - *len - 8)
        return 0;

    uint8_t *chunk = buf + *len;
    memcpy(chunk, tag, 4);
    wr_u32le(chunk + 4, declared_size);
    if (payload_len != 0)
        memcpy(chunk + 8, payload, payload_len);
    *len += 8 + payload_len;
    return 1;
}

static int append_schl(uint8_t *buf, size_t *len, size_t cap)
{
    const uint8_t payload[8] = {'P', 'T', 0, 0, 0xFF, 0, 0, 0};
    return append_chunk(buf, len, cap, "SCHl", 16, payload, sizeof payload);
}

static int append_schl_av(uint8_t *buf, size_t *len, size_t cap)
{
    const uint8_t payload[20] = {
        'P', 'T', 0, 0, 0xFD, 0x82, 1, 2, 0x83, 1, 7,
        0x84, 2, 0x56, 0x22, 0xFF, 0, 0, 0, 0
    };
    return append_chunk(buf, len, cap, "SCHl", 28, payload, sizeof payload);
}

static int append_piqt(uint8_t *buf, size_t *len, size_t cap,
                       uint16_t w, uint16_t h)
{
    uint8_t payload[4];
    wr_u16le(payload, w);
    wr_u16le(payload + 2, h);
    return append_chunk(buf, len, cap, "pIQT", 12, payload, sizeof payload);
}

static int append_sccl(uint8_t *buf, size_t *len, size_t cap, uint32_t count)
{
    uint8_t payload[4];
    wr_u32le(payload, count);
    return append_chunk(buf, len, cap, "SCCl", 12, payload, sizeof payload);
}

static int expect_open_error_unchanged(const uint8_t *data, size_t len,
                                       int expected_rc)
{
    smac_wve w;
    memset(&w, 0xA5, sizeof w);
    w.priv = NULL;
    smac_wve before;
    memcpy(&before, &w, sizeof w);

    int rc = smac_wve_open(data, len, &w);
    int unchanged = memcmp(&w, &before, sizeof w) == 0;
    if (rc == SMAC_WVE_OK)
        smac_wve_close(&w);
    return rc == expected_rc && unchanged;
}

#define CLEANUP_CHECK(cond) do {                                             \
    if (!(cond)) {                                                           \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond);             \
        goto cleanup;                                                        \
    }                                                                        \
} while (0)

typedef struct {
    size_t frames;
    int bad;
} synth_audio_ctx;

static void synth_audio_cb(void *user, const int16_t *samples,
                           size_t frames, uint32_t sample_rate, uint16_t channels)
{
    synth_audio_ctx *ctx = user;
    ctx->frames += frames;
    if (sample_rate != 22050u || channels != 2u || samples == NULL) {
        ctx->bad = 1;
        return;
    }
    for (size_t i = 0; i < frames; ++i) {
        if (samples[2 * i] != 256 || samples[2 * i + 1] != -256)
            ctx->bad = 1;
    }
}

static void fill_synth_scdl(uint8_t out[50], uint32_t count1)
{
    static const uint8_t adpcm_header[] = {
        0x00, 0x04, 0x00, 0x04, 0x00, 0xFC, 0x00, 0xFC, 0x00, 0x44
    };
    memcpy(out, "SCDl", 4);
    wr_u32le(out + 4, 50);
    wr_u32le(out + 8, count1);
    memcpy(out + 12, adpcm_header, sizeof adpcm_header);
    memset(out + 12 + sizeof adpcm_header, 0x1F, 28);
}

static int test_callback_reentrancy(const uint8_t *data, size_t len);

static int test_synthetic_playable(int available)
{
    static const uint8_t piqt_16x16[24] = {
        'p', 'I', 'Q', 'T', 24, 0, 0, 0, 16, 0, 16, 0, 1, 0, 0, 0,
        0x20, 0x22, 0xA5, 0x94, 0, 0, 0, 0
    };
    static const uint8_t expected_pixel[4] = {0, 135, 0, 255};
    uint8_t play[28 + 12 + 50 + sizeof piqt_16x16 + 50 + 8];
    uint8_t vidonly[16 + 12 + 50 + sizeof piqt_16x16 + 8];
    uint8_t *play_copy = NULL;
    int result = 1;
    smac_wve w = {0};
    synth_audio_ctx sctx = {0};

    size_t len = 0;
    CLEANUP_CHECK(append_schl_av(play, &len, sizeof play));
    CLEANUP_CHECK(append_sccl(play, &len, sizeof play, 2));
    uint8_t *first_scdl = play + len;
    fill_synth_scdl(first_scdl, 28);
    len += 50;
    memcpy(play + len, piqt_16x16, sizeof piqt_16x16);
    len += sizeof piqt_16x16;
    uint8_t *last_scdl = play + len;
    fill_synth_scdl(last_scdl, 15);
    len += 50;
    CLEANUP_CHECK(append_chunk(play, &len, sizeof play, "SCEl", 8, NULL, 0));
    uint8_t mid_partial[sizeof play];
    memcpy(mid_partial, play, len);
    fill_synth_scdl(mid_partial + (first_scdl - play), 15);
    fill_synth_scdl(mid_partial + (last_scdl - play), 28);
    CLEANUP_CHECK(expect_open_error_unchanged(mid_partial, len,
                                      SMAC_WVE_ERR_INVALID));

    size_t tlen = 0;
    CLEANUP_CHECK(append_schl(vidonly, &tlen, sizeof vidonly));
    CLEANUP_CHECK(append_sccl(vidonly, &tlen, sizeof vidonly, 1));
    fill_synth_scdl(vidonly + tlen, 28);
    tlen += 50;
    memcpy(vidonly + tlen, piqt_16x16, sizeof piqt_16x16);
    tlen += sizeof piqt_16x16;
    CLEANUP_CHECK(append_chunk(vidonly, &tlen, sizeof vidonly, "SCEl", 8, NULL, 0));
    CLEANUP_CHECK(expect_open_error_unchanged(vidonly, tlen,
                                      SMAC_WVE_ERR_INVALID));

    uint8_t mono_audio[28 + 12 + 50 + sizeof piqt_16x16 + 8];
    tlen = 0;
    CLEANUP_CHECK(append_schl_av(mono_audio, &tlen, sizeof mono_audio));
    mono_audio[15] = 1;
    CLEANUP_CHECK(append_sccl(mono_audio, &tlen, sizeof mono_audio, 1));
    fill_synth_scdl(mono_audio + tlen, 28);
    tlen += 50;
    memcpy(mono_audio + tlen, piqt_16x16, sizeof piqt_16x16);
    tlen += sizeof piqt_16x16;
    CLEANUP_CHECK(append_chunk(mono_audio, &tlen, sizeof mono_audio, "SCEl", 8, NULL, 0));
    CLEANUP_CHECK(expect_open_error_unchanged(mono_audio, tlen,
                                      SMAC_WVE_ERR_INVALID));

    if (!available) {
        CLEANUP_CHECK(expect_open_error_unchanged(play, len, SMAC_WVE_ERR_UNAVAILABLE));
        result = 0;
        goto cleanup;
    }

    play_copy = malloc(len);
    CLEANUP_CHECK(play_copy != NULL);
    memcpy(play_copy, play, len);
    CLEANUP_CHECK(smac_wve_open(play_copy, len, &w) == SMAC_WVE_OK);
    memset(play_copy, 0xAA, len);
    free(play_copy);
    play_copy = NULL;
    CLEANUP_CHECK(w.width == 16 && w.height == 16 && w.fps_num == 15 &&
                  w.fps_den == 1 && w.audio_sample_rate == 22050 &&
                  w.audio_channels == 2 && w.expected_video_frames == 1);
    CLEANUP_CHECK(w.has_frame == 0 && w.rgba != NULL);
    for (size_t i = 0; i < 16u * 16u * 4u; ++i)
        CLEANUP_CHECK(w.rgba[i] == 0u);
    CLEANUP_CHECK(smac_wve_next_frame(&w, synth_audio_cb, &sctx) == SMAC_WVE_OK);
    CLEANUP_CHECK(w.has_frame == 1 && w.decoded_video_frames == 1u &&
                  (w.frame_delay_ms == 66u || w.frame_delay_ms == 67u));
    CLEANUP_CHECK(w.rgba != NULL);
    const uint8_t *rgba = (const uint8_t *)w.rgba;
    for (size_t i = 0; i < 256; ++i)
        CLEANUP_CHECK(memcmp(rgba + i * sizeof expected_pixel, expected_pixel,
                             sizeof expected_pixel) == 0);
    CLEANUP_CHECK(smac_wve_next_frame(&w, synth_audio_cb, &sctx) == SMAC_WVE_EOF);
    CLEANUP_CHECK(w.decoded_audio_frames == 43u && sctx.frames == 43u && !sctx.bad);
    CLEANUP_CHECK(smac_wve_next_frame(&w, synth_audio_cb, &sctx) == SMAC_WVE_EOF);
    smac_wve_close(&w);
    CLEANUP_CHECK(w.priv == NULL && w.rgba == NULL);
    CLEANUP_CHECK(test_callback_reentrancy(play, len) == 0);

    uint8_t corrupt_piqt[28 + 12 + 12 + 8];
    len = 0;
    CLEANUP_CHECK(append_schl_av(corrupt_piqt, &len, sizeof corrupt_piqt));
    CLEANUP_CHECK(append_sccl(corrupt_piqt, &len, sizeof corrupt_piqt, 0));
    CLEANUP_CHECK(append_piqt(corrupt_piqt, &len, sizeof corrupt_piqt, 16, 16));
    CLEANUP_CHECK(append_chunk(corrupt_piqt, &len, sizeof corrupt_piqt,
                               "SCEl", 8, NULL, 0));
    CLEANUP_CHECK(smac_wve_open(corrupt_piqt, len, &w) == SMAC_WVE_OK);
    CLEANUP_CHECK(smac_wve_next_frame(&w, NULL, NULL) == SMAC_WVE_ERR_INVALID);
    CLEANUP_CHECK(smac_wve_next_frame(&w, NULL, NULL) == SMAC_WVE_ERR_INVALID);
    CLEANUP_CHECK(w.decoded_video_frames == 0u && w.decoded_audio_frames == 0u);
    smac_wve_close(&w);

    result = 0;

cleanup:
    smac_wve_close(&w);
    free(play_copy);
    return result;
}

static int test_synthetic(int available)
{
    smac_wve_close(NULL);
    smac_wve zero_w = {0};
    smac_wve_close(&zero_w);
    CHECK(smac_wve_next_frame(NULL, NULL, NULL) == SMAC_WVE_ERR_INVALID);
    CHECK(smac_wve_next_frame(&zero_w, NULL, NULL) == SMAC_WVE_ERR_INVALID);
    uint8_t buf[512] = {0};
    CHECK(expect_open_error_unchanged(NULL, 16u, SMAC_WVE_ERR_INVALID));
    CHECK(smac_wve_open(buf, 16u, NULL) == SMAC_WVE_ERR_INVALID);
    uint8_t marker = 1;
    smac_wve open_w = {0};
    open_w.priv = (struct smac_wve_priv *)&marker;
    smac_wve before_open;
    memcpy(&before_open, &open_w, sizeof open_w);
    CHECK(smac_wve_open(buf, 16u, &open_w) == SMAC_WVE_ERR_INVALID);
    CHECK(memcmp(&open_w, &before_open, sizeof open_w) == 0);
    CHECK(expect_open_error_unchanged(buf, 0u, SMAC_WVE_ERR_INVALID));
    CHECK(expect_open_error_unchanged(buf, 15u, SMAC_WVE_ERR_INVALID));
    CHECK(expect_open_error_unchanged(buf, (size_t)SMAC_WVE_MAX_FILE_BYTES + 1u,
                                      SMAC_WVE_ERR_INVALID));
    CHECK(check_availability(available, 0));

    const uint8_t padding[8] = {0};
    size_t len = 0;
    len = 0;
    CHECK(append_chunk(buf, &len, sizeof buf, "SCHl", 8, padding, 7));
    CHECK(expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID));

    len = 0;
    CHECK(append_chunk(buf, &len, sizeof buf, "XXXX", 8, NULL, 0));
    CHECK(append_chunk(buf, &len, sizeof buf, "SCEl", 8, NULL, 0));
    CHECK(expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID));

    len = 0;
    CHECK(append_chunk(buf, &len, sizeof buf, "SCHl", 4, padding, 8));
    CHECK(expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID));

    len = 0;
    CHECK(append_chunk(buf, &len, sizeof buf, "SCHl", 32, padding, 8));
    CHECK(expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID));

    len = 0;
    CHECK(append_schl(buf, &len, sizeof buf));
    CHECK(append_sccl(buf, &len, sizeof buf, 0));
    CHECK(append_piqt(buf, &len, sizeof buf, 320, 240));
    CHECK(expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID));

    len = 0;
    CHECK(append_schl(buf, &len, sizeof buf));
    CHECK(append_sccl(buf, &len, sizeof buf, 0));
    CHECK(append_piqt(buf, &len, sizeof buf, 320, 240));
    CHECK(append_chunk(buf, &len, sizeof buf, "SCEl", 8, NULL, 0));
    buf[len++] = 0;
    CHECK(expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID));

    len = 0;
    CHECK(append_schl(buf, &len, sizeof buf));
    CHECK(append_piqt(buf, &len, sizeof buf, 320, 240));
    CHECK(append_chunk(buf, &len, sizeof buf, "SCEl", 8, NULL, 0));
    CHECK(expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID));

    len = 0;
    CHECK(append_schl(buf, &len, sizeof buf));
    CHECK(append_chunk(buf, &len, sizeof buf, "SCHl", 8, NULL, 0));
    CHECK(append_sccl(buf, &len, sizeof buf, 0));
    CHECK(append_piqt(buf, &len, sizeof buf, 320, 240));
    CHECK(append_chunk(buf, &len, sizeof buf, "SCEl", 8, NULL, 0));
    CHECK(expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID));

    len = 0;
    CHECK(append_schl(buf, &len, sizeof buf));
    CHECK(append_sccl(buf, &len, sizeof buf, 0));
    CHECK(append_sccl(buf, &len, sizeof buf, 0));
    CHECK(append_piqt(buf, &len, sizeof buf, 320, 240));
    CHECK(append_chunk(buf, &len, sizeof buf, "SCEl", 8, NULL, 0));
    CHECK(expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID));

    len = 0;
    CHECK(append_schl(buf, &len, sizeof buf));
    CHECK(append_chunk(buf, &len, sizeof buf, "SCCl", 8, NULL, 0));
    CHECK(append_piqt(buf, &len, sizeof buf, 320, 240));
    CHECK(append_chunk(buf, &len, sizeof buf, "SCEl", 8, NULL, 0));
    CHECK(expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID));

    len = 0;
    CHECK(append_schl(buf, &len, sizeof buf));
    CHECK(append_sccl(buf, &len, sizeof buf, 1));
    CHECK(append_piqt(buf, &len, sizeof buf, 320, 240));
    CHECK(append_chunk(buf, &len, sizeof buf, "SCEl", 8, NULL, 0));
    CHECK(expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID));

    len = 0;
    CHECK(append_schl(buf, &len, sizeof buf));
    CHECK(append_sccl(buf, &len, sizeof buf, 0));
    CHECK(append_chunk(buf, &len, sizeof buf, "XXXX", 8, NULL, 0));
    CHECK(append_piqt(buf, &len, sizeof buf, 320, 240));
    CHECK(append_chunk(buf, &len, sizeof buf, "SCEl", 8, NULL, 0));
    CHECK(expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID));

    len = 0;
    CHECK(append_schl(buf, &len, sizeof buf));
    CHECK(append_sccl(buf, &len, sizeof buf, 0));
    CHECK(append_chunk(buf, &len, sizeof buf, "SCEl", 8, NULL, 0));
    CHECK(expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID));

    len = 0;
    CHECK(append_schl(buf, &len, sizeof buf));
    CHECK(append_sccl(buf, &len, sizeof buf, 0));
    CHECK(append_chunk(buf, &len, sizeof buf, "pIQT", 8, NULL, 0));
    CHECK(append_chunk(buf, &len, sizeof buf, "SCEl", 8, NULL, 0));
    CHECK(expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID));

    len = 0;
    CHECK(append_schl(buf, &len, sizeof buf));
    CHECK(append_sccl(buf, &len, sizeof buf, 0));
    CHECK(append_piqt(buf, &len, sizeof buf, 321, 240));
    CHECK(append_chunk(buf, &len, sizeof buf, "SCEl", 8, NULL, 0));
    CHECK(expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID));

    len = 0;
    CHECK(append_schl(buf, &len, sizeof buf));
    CHECK(append_sccl(buf, &len, sizeof buf, 0));
    CHECK(append_piqt(buf, &len, sizeof buf, 0, 240));
    CHECK(append_chunk(buf, &len, sizeof buf, "SCEl", 8, NULL, 0));
    CHECK(expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID));

    len = 0;
    CHECK(append_schl(buf, &len, sizeof buf));
    CHECK(append_sccl(buf, &len, sizeof buf, 0));
    CHECK(append_piqt(buf, &len, sizeof buf, 1026, 240));
    CHECK(append_chunk(buf, &len, sizeof buf, "SCEl", 8, NULL, 0));
    CHECK(expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID));

    len = 0;
    CHECK(append_schl(buf, &len, sizeof buf));
    CHECK(append_sccl(buf, &len, sizeof buf, 0));
    CHECK(append_piqt(buf, &len, sizeof buf, 320, 240));
    CHECK(append_piqt(buf, &len, sizeof buf, 320, 224));
    CHECK(append_chunk(buf, &len, sizeof buf, "SCEl", 8, NULL, 0));
    CHECK(expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID));

    size_t big_scdl = (size_t)SMAC_WVE_MAX_AUDIO_CHUNK_BYTES + 4u;
    size_t big_cap = 28u + 12u + big_scdl + 12u + 8u;
    uint8_t *big = calloc(1, big_cap);
    CHECK(big != NULL);
    size_t blen = 0;
    int big_prep = append_schl_av(big, &blen, big_cap) &&
                   append_sccl(big, &blen, big_cap, 1);
    if (big_prep) {
        memcpy(big + blen, "SCDl", 4);
        wr_u32le(big + blen + 4, (uint32_t)big_scdl);
        blen += big_scdl;
        big_prep = append_piqt(big, &blen, big_cap, 320, 240) &&
                   append_chunk(big, &blen, big_cap, "SCEl", 8, NULL, 0);
    }
    int big_ok = big_prep && expect_open_error_unchanged(big, blen,
                                                 SMAC_WVE_ERR_INVALID);
    free(big);
    CHECK(big_ok);

    size_t big_piqt = (size_t)SMAC_WVE_MAX_VIDEO_CHUNK_BYTES + 4u;
    size_t piqt_cap = 16u + 12u + big_piqt + 8u;
    uint8_t *piqt_buf = calloc(1, piqt_cap);
    CHECK(piqt_buf != NULL);
    blen = 0;
    int piqt_prep = append_schl(piqt_buf, &blen, piqt_cap) &&
                    append_sccl(piqt_buf, &blen, piqt_cap, 0);
    if (piqt_prep) {
        memcpy(piqt_buf + blen, "pIQT", 4);
        wr_u32le(piqt_buf + blen + 4, (uint32_t)big_piqt);
        wr_u16le(piqt_buf + blen + 8, 320);
        wr_u16le(piqt_buf + blen + 10, 240);
        blen += big_piqt;
        piqt_prep = append_chunk(piqt_buf, &blen, piqt_cap, "SCEl", 8, NULL, 0);
    }
    int piqt_ok = piqt_prep && expect_open_error_unchanged(piqt_buf, blen,
                                                    SMAC_WVE_ERR_INVALID);
    free(piqt_buf);
    CHECK(piqt_ok);

    size_t big_schl = (size_t)SMAC_WVE_MAX_META_CHUNK_BYTES + 4u;
    size_t schl_cap = big_schl + 12u + 12u + 8u;
    uint8_t *schl_buf = calloc(1, schl_cap);
    CHECK(schl_buf != NULL);
    memcpy(schl_buf, "SCHl", 4);
    wr_u32le(schl_buf + 4, (uint32_t)big_schl);
    memcpy(schl_buf + 8, "PT\0\0", 4);
    blen = big_schl;
    int schl_ok = append_sccl(schl_buf, &blen, schl_cap, 0) &&
                  append_piqt(schl_buf, &blen, schl_cap, 320, 240) &&
                  append_chunk(schl_buf, &blen, schl_cap, "SCEl", 8, NULL, 0) &&
                  expect_open_error_unchanged(schl_buf, blen,
                                      SMAC_WVE_ERR_INVALID);
    free(schl_buf);
    CHECK(schl_ok);

    static const struct {
        const char *name;
        uint32_t size, samples;
    } invalid_scdl[] = {
        {"empty_scdl", 12, 28},
        {"unaligned_scdl", 35, 28},
        {"zero_samples_scdl", 50, 0},
        {"oversampled_scdl", 50, 29},
        {"underfilled_scdl", 80, 28},
    };
    for (size_t i = 0; i < sizeof invalid_scdl / sizeof invalid_scdl[0]; ++i) {
        uint8_t movie[28 + 12 + 80 + 12 + 8] = {0};
        len = 0;
        CHECK(append_schl_av(movie, &len, sizeof movie));
        CHECK(append_sccl(movie, &len, sizeof movie, 1));
        memcpy(movie + len, "SCDl", 4);
        wr_u32le(movie + len + 4, invalid_scdl[i].size);
        wr_u32le(movie + len + 8, invalid_scdl[i].samples);
        len += invalid_scdl[i].size;
        CHECK(append_piqt(movie, &len, sizeof movie, 320, 240));
        CHECK(append_chunk(movie, &len, sizeof movie, "SCEl", 8, NULL, 0));
        int ok = expect_open_error_unchanged(movie, len, SMAC_WVE_ERR_INVALID);
        if (!ok)
            fprintf(stderr, "%s\n", invalid_scdl[i].name);
        CHECK(ok);
    }

    len = 0;
    CHECK(append_chunk(buf, &len, sizeof buf, "SCHl", 8, NULL, 0));
    CHECK(append_sccl(buf, &len, sizeof buf, 0));
    CHECK(append_piqt(buf, &len, sizeof buf, 320, 240));
    CHECK(append_chunk(buf, &len, sizeof buf, "SCEl", 8, NULL, 0));
    CHECK(expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID));

    len = 0;
    CHECK(append_chunk(buf, &len, sizeof buf, "SCHl", 12,
                       (const uint8_t *)"XXXX", 4));
    CHECK(append_sccl(buf, &len, sizeof buf, 0));
    CHECK(append_piqt(buf, &len, sizeof buf, 320, 240));
    CHECK(append_chunk(buf, &len, sizeof buf, "SCEl", 8, NULL, 0));
    CHECK(expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID));

    static const struct {
        const char *name;
        uint8_t payload[20];
        uint32_t size;
    } invalid_pt[] = {
        {"bare_pt_schl",          {'P', 'T', 0, 0}, 4},
        {"unterminated_pt_schl",  {'P', 'T', 0, 0, 0x00, 0x01, 0x02, 0x00}, 8},
        {"trailing_pt_garbage",   {'P', 'T', 0, 0, 0xFF, 0x01, 0x00, 0x00}, 8},
        {"schl_missing_ch",
         {'P', 'T', 0, 0, 0xFD, 0x83, 1, 7, 0xFF}, 9},
        {"schl_missing_codec",
         {'P', 'T', 0, 0, 0xFD, 0x82, 1, 2, 0xFF}, 9},
        {"schl_dup_ch",
         {'P', 'T', 0, 0, 0xFD, 0x82, 1, 2, 0x82, 1, 2, 0x83, 1, 7, 0xFF}, 15},
        {"schl_dup_codec",
         {'P', 'T', 0, 0, 0xFD, 0x82, 1, 2, 0x83, 1, 7, 0x83, 1, 7, 0xFF}, 15},
        {"schl_zero_sr",
         {'P', 'T', 0, 0, 0xFD, 0x82, 1, 2, 0x83, 1, 7, 0x84, 1, 0, 0xFF}, 15},
        {"schl_oversized_sr",
         {'P', 'T', 0, 0, 0xFD, 0x82, 1, 2, 0x83, 1, 7, 0x84, 3, 3, 0, 0, 0xFF}, 17},
    };
    for (size_t i = 0; i < sizeof invalid_pt / sizeof invalid_pt[0]; ++i) {
        len = 0;
        CHECK(append_chunk(buf, &len, sizeof buf, "SCHl", 8u + invalid_pt[i].size,
                           invalid_pt[i].payload, invalid_pt[i].size));
        CHECK(append_sccl(buf, &len, sizeof buf, 0));
        CHECK(append_piqt(buf, &len, sizeof buf, 320, 240));
        CHECK(append_chunk(buf, &len, sizeof buf, "SCEl", 8, NULL, 0));
        int ok = expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID);
        if (!ok)
            fprintf(stderr, "%s\n", invalid_pt[i].name);
        CHECK(ok);
    }

    CHECK(test_synthetic_playable(available) == 0);
    return 0;
}

typedef struct {
    uint32_t schl, sccl, sccl_val, piqt, scdl, scel;
    uint64_t audio_samples;
    uint16_t w, h;
} oracle_ea;

static int read_ea_chunk(const uint8_t *chunk, size_t remaining, uint32_t *size)
{
    if (remaining < 8u)
        return 0;

    *size = rd_u32le(chunk + 4);
    return *size >= 8u && *size <= remaining;
}

static int oracle_scan_ea(const uint8_t *data, size_t len, oracle_ea *out)
{
    oracle_ea ora = {0};

    for (size_t off = 0; off < len;) {
        const uint8_t *header = data + off;
        uint32_t size;
        if (!read_ea_chunk(header, len - off, &size))
            return 0;
        if (off == 0 && memcmp(header, "SCHl", 4) != 0)
            return 0;

        const uint8_t *payload = header + 8;
        if (memcmp(header, "SCHl", 4) == 0) {
            if (size < 12u || memcmp(payload, "PT\0\0", 4) != 0)
                return 0;
            ++ora.schl;
        } else if (memcmp(header, "SCCl", 4) == 0) {
            if (size < 12u)
                return 0;
            ++ora.sccl;
            ora.sccl_val = rd_u32le(payload);
        } else if (memcmp(header, "pIQT", 4) == 0) {
            if (size < 12u)
                return 0;
            uint16_t w = rd_u16le(payload);
            uint16_t h = rd_u16le(payload + 2);
            if (w < 2 || h < 2 || (w & 1u) || (h & 1u) ||
                (ora.piqt != 0 && (ora.w != w || ora.h != h)))
                return 0;
            ora.w = w;
            ora.h = h;
            ++ora.piqt;
        } else if (memcmp(header, "SCDl", 4) == 0) {
            if (size <= 20u)
                return 0;
            ++ora.scdl;
            ora.audio_samples += rd_u32le(payload);
        } else if (memcmp(header, "SCEl", 4) == 0) {
            if (size != 8u || size != len - off)
                return 0;
            ++ora.scel;
        } else {
            return 0;
        }
        off += size;
    }

    if (ora.schl != 1 || ora.sccl != 1 || ora.scel != 1 ||
        ora.sccl_val != ora.scdl || ora.piqt == 0)
        return 0;
    *out = ora;
    return 1;
}

typedef struct {
    uint32_t expected_sr;
    uint16_t expected_ch;
    uint64_t frames;
    int max_abs;
    int bad;
} audio_sink_ctx;

static void audio_sink_cb(void *user, const int16_t *samples, size_t frame_count,
                          uint32_t sample_rate, uint16_t channels)
{
    audio_sink_ctx *ctx = user;
    if (samples == NULL || frame_count == 0 || sample_rate != ctx->expected_sr ||
        channels != ctx->expected_ch) {
        ctx->bad = 1;
        return;
    }

    ctx->frames += (uint64_t)frame_count;
    for (size_t i = 0; i < frame_count * channels; ++i) {
        int s = (int)samples[i];
        int a = (s < 0) ? -s : s;
        if (a > ctx->max_abs)
            ctx->max_abs = a;
    }
}

static int test_decode_error_latch(const uint8_t *data, size_t len)
{
    int result = 1;
    smac_wve w = {0};
    uint8_t buf[4096 + 12 + 12 + 8];
    uint32_t schl_sz;
    CLEANUP_CHECK(read_ea_chunk(data, len, &schl_sz));
    CLEANUP_CHECK(memcmp(data, "SCHl", 4) == 0 && schl_sz <= 4096u);
    memcpy(buf, data, schl_sz);

    size_t off = schl_sz;
    const uint8_t *dimensions = NULL;
    while (off < len) {
        const uint8_t *chunk = data + off;
        uint32_t size;
        CLEANUP_CHECK(read_ea_chunk(chunk, len - off, &size));
        if (memcmp(chunk, "pIQT", 4) == 0) {
            CLEANUP_CHECK(size >= 12u);
            dimensions = chunk + 8;
            break;
        }
        off += size;
    }
    CLEANUP_CHECK(dimensions != NULL);

    len = schl_sz;
    CLEANUP_CHECK(append_sccl(buf, &len, sizeof buf, 0));
    CLEANUP_CHECK(append_piqt(buf, &len, sizeof buf, rd_u16le(dimensions),
                             rd_u16le(dimensions + 2)));
    CLEANUP_CHECK(append_chunk(buf, &len, sizeof buf, "SCEl", 8, NULL, 0));
    CLEANUP_CHECK(smac_wve_open(buf, len, &w) == SMAC_WVE_OK);
    CLEANUP_CHECK(w.expected_video_frames == 1u && w.decoded_video_frames == 0u);
    CLEANUP_CHECK(smac_wve_next_frame(&w, NULL, NULL) == SMAC_WVE_ERR_INVALID);
    CLEANUP_CHECK(smac_wve_next_frame(&w, NULL, NULL) == SMAC_WVE_ERR_INVALID);
    result = 0;

cleanup:
    smac_wve_close(&w);
    return result;
}

static int test_midstream_audio_mismatch(smac_vfs *vfs,
                                         const char *const *paths, size_t count)
{
    int result = 1;
    smac_wve ctrl = {0};
    uint8_t *data = NULL;
    uint8_t *ctrl_buf = NULL;
    uint8_t *buf = NULL;
    const uint8_t *piqt_chunk = NULL;
    const uint8_t *scdl = NULL;
    uint32_t schl_sz = 0;
    uint32_t scdl_sz = 0;
    uint32_t piqt_sz = 0;

    for (size_t i = 0; i < count; ++i) {
        size_t data_len = 0;
        CLEANUP_CHECK(smac_vfs_read_file(vfs, paths[i], SMAC_WVE_MAX_FILE_BYTES,
                                         &data, &data_len) == 0);
        CLEANUP_CHECK(read_ea_chunk(data, data_len, &schl_sz));
        CLEANUP_CHECK(memcmp(data, "SCHl", 4) == 0 && schl_sz <= 4096u);

        for (size_t off = schl_sz; off < data_len;) {
            const uint8_t *chunk = data + off;
            uint32_t size;
            CLEANUP_CHECK(read_ea_chunk(chunk, data_len - off, &size));
            if (piqt_chunk == NULL && memcmp(chunk, "pIQT", 4) == 0) {
                CLEANUP_CHECK(size >= 12u && size <= 262144u);
                piqt_chunk = chunk;
                piqt_sz = size;
            }
            if (scdl == NULL && memcmp(chunk, "SCDl", 4) == 0 &&
                size > 20u && size <= 16384u && (size - 20u) % 30u == 0u) {
                uint32_t samples = rd_u32le(chunk + 8);
                uint32_t capacity = ((size - 20u) / 30u) * 28u;
                if (samples > 0u && samples < capacity && capacity - samples < 28u) {
                    scdl = chunk;
                    scdl_sz = size;
                }
            }
            if (piqt_chunk != NULL && scdl != NULL)
                break;
            off += size;
        }
        if (piqt_chunk != NULL && scdl != NULL)
            break;
        free(data);
        data = NULL;
        piqt_chunk = NULL;
        scdl = NULL;
    }
    CLEANUP_CHECK(piqt_chunk != NULL && scdl != NULL);
    CLEANUP_CHECK(rd_u16le(piqt_chunk + 8) != 0u &&
                  rd_u16le(piqt_chunk + 10) != 0u);

    size_t ctrl_capacity = schl_sz + 12u + piqt_sz + 8u;
    ctrl_buf = malloc(ctrl_capacity);
    CLEANUP_CHECK(ctrl_buf != NULL);
    memcpy(ctrl_buf, data, schl_sz);
    size_t ctrl_len = schl_sz;
    CLEANUP_CHECK(append_sccl(ctrl_buf, &ctrl_len, ctrl_capacity, 0));
    memcpy(ctrl_buf + ctrl_len, piqt_chunk, piqt_sz);
    ctrl_len += piqt_sz;
    CLEANUP_CHECK(append_chunk(ctrl_buf, &ctrl_len, ctrl_capacity, "SCEl", 8, NULL, 0));
    CLEANUP_CHECK(smac_wve_open(ctrl_buf, ctrl_len, &ctrl) == SMAC_WVE_OK);
    CLEANUP_CHECK(ctrl.expected_video_frames == 1u);
    CLEANUP_CHECK(smac_wve_next_frame(&ctrl, NULL, NULL) == SMAC_WVE_OK);
    CLEANUP_CHECK(ctrl.decoded_video_frames == 1u && ctrl.has_frame == 1);
    CLEANUP_CHECK(smac_wve_next_frame(&ctrl, NULL, NULL) == SMAC_WVE_EOF);
    smac_wve_close(&ctrl);

    size_t capacity = ctrl_capacity + 2u * scdl_sz;
    buf = malloc(capacity);
    CLEANUP_CHECK(buf != NULL);
    memcpy(buf, data, schl_sz);
    size_t len = schl_sz;
    CLEANUP_CHECK(append_sccl(buf, &len, capacity, 2));
    memcpy(buf + len, scdl, scdl_sz);
    len += scdl_sz;
    memcpy(buf + len, piqt_chunk, piqt_sz);
    len += piqt_sz;
    memcpy(buf + len, scdl, scdl_sz);
    len += scdl_sz;
    CLEANUP_CHECK(append_chunk(buf, &len, capacity, "SCEl", 8, NULL, 0));
    CLEANUP_CHECK(expect_open_error_unchanged(buf, len, SMAC_WVE_ERR_INVALID));
    result = 0;

cleanup:
    free(ctrl_buf);
    free(buf);
    free(data);
    smac_wve_close(&ctrl);
    return result;
}

typedef struct {
    smac_wve *wve;
    int called;
    int reentrant_rc;
} cb_reenter_ctx;

static void reentrant_audio_cb(void *user, const int16_t *samples,
                               size_t frame_count, uint32_t sr, uint16_t ch)
{
    cb_reenter_ctx *ctx = user;
    (void)samples;
    (void)frame_count;
    (void)sr;
    (void)ch;

    ctx->reentrant_rc = smac_wve_next_frame(ctx->wve, NULL, NULL);
    ++ctx->called;
    smac_wve_close(ctx->wve);
}

static int test_callback_reentrancy(const uint8_t *data, size_t len)
{
    smac_wve w = {0};
    cb_reenter_ctx ctx = {&w, 0, 999};
    int result = 1;
    int rc;

    CLEANUP_CHECK(smac_wve_open(data, len, &w) == SMAC_WVE_OK);
    do {
        rc = smac_wve_next_frame(&w, reentrant_audio_cb, &ctx);
    } while (rc == SMAC_WVE_OK && !ctx.called);

    CLEANUP_CHECK(ctx.called == 1);
    CLEANUP_CHECK(rc == SMAC_WVE_ERR_INVALID);
    CLEANUP_CHECK(ctx.reentrant_rc == SMAC_WVE_ERR_INVALID);
    CLEANUP_CHECK(w.priv == NULL && w.rgba == NULL);
    result = 0;

cleanup:
    smac_wve_close(&w);
    return result;
}

static int test_owner_corpus(const char *owner_dir, int available)
{
    enum { movie_count = 61 };
    const char *paths[movie_count];
    size_t count = 0;
    uint8_t *data = NULL;
    smac_wve w = {0};
    int result = 1;
    smac_vfs *vfs = smac_vfs_open(owner_dir, NULL);
    CLEANUP_CHECK(vfs != NULL);

    for (size_t i = 0; i < smac_vfs_count(vfs); ++i) {
        const char *path = smac_vfs_entry_path(vfs, i);
        size_t plen = strlen(path);
        if (plen <= 11u || path[6] != '/' || strchr(path + 7, '/') != NULL ||
            !smac_txt_ieq(path + plen - 4u, ".wve"))
            continue;
        char prefix[7];
        memcpy(prefix, path, 6);
        prefix[6] = '\0';
        if (smac_txt_ieq(prefix, "movies")) {
            CLEANUP_CHECK(count < movie_count);
            paths[count++] = path;
        }
    }
    CLEANUP_CHECK(count == movie_count);

    uint64_t total_video_frames = 0;
    uint64_t total_audio_frames = 0;
    size_t exact_sync_count = 0;
    for (size_t i = 0; i < count; ++i) {
        oracle_ea ora;
        size_t len = 0;
        CLEANUP_CHECK(smac_vfs_read_file(vfs, paths[i], SMAC_WVE_MAX_FILE_BYTES,
                                         &data, &len) == 0);
        CLEANUP_CHECK(oracle_scan_ea(data, len, &ora) == 1);
        CLEANUP_CHECK(ora.w >= 320 && ora.w <= 592 && (ora.w & 1u) == 0);
        CLEANUP_CHECK(ora.h >= 192 && ora.h <= 288 && (ora.h & 1u) == 0);

        if (!available) {
            CLEANUP_CHECK(expect_open_error_unchanged(data, len, SMAC_WVE_ERR_UNAVAILABLE));
            free(data);
            data = NULL;
            continue;
        }

        CLEANUP_CHECK(smac_wve_open(data, len, &w) == SMAC_WVE_OK);
        CLEANUP_CHECK(w.width == ora.w && w.height == ora.h);
        CLEANUP_CHECK(w.fps_num == 15u && w.fps_den == 1u);
        CLEANUP_CHECK(w.audio_sample_rate == 22050u && w.audio_channels == 2u);
        CLEANUP_CHECK(w.expected_video_frames == ora.piqt);
        CLEANUP_CHECK(w.priv != NULL && w.rgba != NULL);

        audio_sink_ctx sink = {.expected_sr = 22050u, .expected_ch = 2u};
        unsigned min_luma = 255000u;
        unsigned max_luma = 0;
        size_t pixels = (size_t)ora.w * ora.h;
        int rc;
        while ((rc = smac_wve_next_frame(&w, audio_sink_cb, &sink)) != SMAC_WVE_EOF) {
            CLEANUP_CHECK(rc == SMAC_WVE_OK && w.has_frame == 1 && w.rgba != NULL);
            CLEANUP_CHECK(w.frame_delay_ms == 66u || w.frame_delay_ms == 67u);
            if (w.decoded_video_frames == 1u) {
                for (size_t p = 0; p < pixels; ++p)
                    CLEANUP_CHECK(w.rgba[4 * p + 3] == 255u);
            }
            for (size_t p = 0; p < pixels; p += 97) {
                const uint8_t *pixel = w.rgba + 4 * p;
                CLEANUP_CHECK(pixel[3] == 255u);
                unsigned luma = 299u * pixel[0] + 587u * pixel[1] + 114u * pixel[2];
                if (luma < min_luma)
                    min_luma = luma;
                if (luma > max_luma)
                    max_luma = luma;
            }
        }

        CLEANUP_CHECK(smac_wve_next_frame(&w, audio_sink_cb, &sink) == SMAC_WVE_EOF);
        CLEANUP_CHECK(max_luma > min_luma);
        CLEANUP_CHECK(sink.bad == 0 && sink.max_abs > 0);
        CLEANUP_CHECK(w.decoded_video_frames == ora.piqt);
        CLEANUP_CHECK(w.decoded_audio_frames == ora.audio_samples && w.decoded_audio_frames == sink.frames);

        double video_ms = (double)w.decoded_video_frames * 1000.0 / 15.0;
        double audio_ms = (double)w.decoded_audio_frames * 1000.0 / 22050.0;
        double delta_ms = fabs(video_ms - audio_ms);
        if (ora.scdl <= ora.piqt) {
            CLEANUP_CHECK(delta_ms <= 80.0);
        } else {
            CLEANUP_CHECK(audio_ms >= video_ms - 80.0 && audio_ms - video_ms <= 4000.0);
        }
        if (delta_ms <= 80.0)
            ++exact_sync_count;

        total_video_frames += w.decoded_video_frames;
        total_audio_frames += w.decoded_audio_frames;
        smac_wve_close(&w);
        CLEANUP_CHECK(w.priv == NULL && w.rgba == NULL);
        if (i == 0) {
            CLEANUP_CHECK(test_decode_error_latch(data, len) == 0);
            CLEANUP_CHECK(test_callback_reentrancy(data, len) == 0);
        }
        free(data);
        data = NULL;
    }

    if (available) {
        CLEANUP_CHECK(exact_sync_count >= 60);
        CLEANUP_CHECK(total_video_frames == 28160u);
        CLEANUP_CHECK(total_audio_frames == 41451025ULL);
        CLEANUP_CHECK(test_midstream_audio_mismatch(vfs, paths, count) == 0);
    }
    result = 0;

cleanup:
    smac_wve_close(&w);
    free(data);
    if (vfs != NULL)
        smac_vfs_close(vfs);
    return result;
}

int main(void)
{
    const char *owner_dir = getenv("SMAC_OWNER_DIR");
    int is_owner = owner_dir != NULL && owner_dir[0] != '\0';
    int available = smac_wve_available();

    int result = 1;
    if (check_availability(available, is_owner) &&
        test_synthetic(available) == 0 &&
        (!is_owner || test_owner_corpus(owner_dir, available) == 0))
        result = 0;

    return result;
}
