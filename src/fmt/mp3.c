/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/mp3.h"
#include "fmt/av_dl.h"

#include <stdlib.h>
#include <string.h>

#ifdef SMAC_HAVE_LIBAV_HEADERS
#include <errno.h>
#include <limits.h>
#include <math.h>
#endif

void smac_mp3_free(smac_mp3 *mp3)
{
    if (mp3 != NULL) {
        free(mp3->samples);
        *mp3 = (smac_mp3){0};
    }
}

int smac_mp3_available(void)
{
    smac_av_api api = {0};
    if (!smac_av_load_codec(&api))
        return 0;
    smac_av_unload(&api);
    return 1;
}

static int parse_id3v2(const uint8_t *data, size_t len, size_t *out_start)
{
    *out_start = 0u;
    if (len < 10u || memcmp(data, "ID3", 3u) != 0)
        return 0;

    unsigned major = data[3];
    unsigned minor = data[4];
    unsigned flags = data[5];
    if (major < 2u || major > 4u || minor == 0xFFu || flags != 0u)
        return -1;
    if (data[6] >= 0x80u || data[7] >= 0x80u ||
        data[8] >= 0x80u || data[9] >= 0x80u)
        return -1;

    size_t tag_size = ((size_t)data[6] << 21u) | ((size_t)data[7] << 14u) |
                      ((size_t)data[8] << 7u) | (size_t)data[9];
    if (tag_size > len - 10u || 10u + tag_size >= len)
        return -1;

    *out_start = 10u + tag_size;
    return 0;
}

static int parse_mpeg_l3_frame(const uint8_t hdr[4], size_t *out_frame_bytes,
                               uint32_t *out_sr, uint16_t *out_ch,
                               size_t *out_spf)
{
    static const unsigned mpeg1_br[] = {
        0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0
    };
    static const unsigned mpeg2_br[] = {
        0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0
    };
    static const uint32_t sample_rates[][3] = {
        [0] = {11025, 12000, 8000},
        [2] = {22050, 24000, 16000},
        [3] = {44100, 48000, 32000}
    };

    if (hdr[0] != 0xFFu || (hdr[1] & 0xE0u) != 0xE0u)
        return -1;

    unsigned ver = (hdr[1] >> 3) & 3u;
    unsigned layer = (hdr[1] >> 1) & 3u;
    unsigned bri = (hdr[2] >> 4) & 15u;
    unsigned sri = (hdr[2] >> 2) & 3u;
    unsigned pad = (hdr[2] >> 1) & 1u;
    unsigned ch_mode = (hdr[3] >> 6) & 3u;
    unsigned emph = hdr[3] & 3u;
    if (ver == 1u || layer != 1u || bri == 0u || bri == 15u || sri == 3u || emph == 2u)
        return -1;

    unsigned br = ver == 3u ? mpeg1_br[bri] : mpeg2_br[bri];
    uint32_t sr = sample_rates[ver][sri];
    size_t frame_bytes = ((ver == 3u ? 144u : 72u) * br * 1000u) / sr + pad;
    if (frame_bytes < 4u)
        return -1;

    *out_frame_bytes = frame_bytes;
    *out_sr = sr;
    *out_ch = ch_mode == 3u ? 1u : 2u;
    *out_spf = ver == 3u ? 1152u : 576u;
    return 0;
}

static int is_all_dashes(const uint8_t *p, const uint8_t *end)
{
    if (p >= end)
        return 0;
    while (p < end) {
        if (*p++ != '-')
            return 0;
    }
    return 1;
}

static int validate_trailer(const uint8_t *data, size_t off, size_t len)
{
    if (off == len)
        return 0;

    size_t rem = len - off;
    if (rem == 128u && memcmp(data + off, "TAG", 3u) == 0)
        return 0;

    if (rem < 324u || rem > SMAC_MP3_MAX_MM_BYTES ||
        memcmp(data + len - 48u, "Brava Software Inc.             ", 32u) != 0 ||
        memcmp(data + len - 16u, "2.50            ", 16u) != 0)
        return -1;

    size_t pad = 0u;
    while (pad < SMAC_MP3_MAX_MM_PAD && data[off + pad] == 0u)
        ++pad;
    if (rem - pad < 324u)
        return -1;

    const uint8_t *mm = data + off + pad;
    const uint8_t *end = data + len - 68u;
    static const uint8_t mm_hdr[30] = {
        '1', '8', '2', '7', '3', '6', '4', '5', 0, 0,
        '1', '.', '0', '1', '0', '0', '0', '0', 0, 0,
        '2', '.', '5', '0', '0', '0', '0', '0', 0, 0
    };
    if (memcmp(mm, mm_hdr, 30u) != 0)
        return -1;
    for (size_t i = 30u; i < 256u; ++i)
        if (mm[i] != ' ')
            return -1;

    const uint8_t *p = mm + 256u;
    while (p < end && !is_all_dashes(p, end)) {
        if ((size_t)(end - p) < 2u)
            return -1;
        size_t flen = (size_t)p[0] | ((size_t)p[1] << 8u);
        p += 2u;
        if (flen > (size_t)(end - p))
            return -1;
        for (size_t i = 0u; i < flen; ++i)
            if (p[i] < 0x20u || p[i] > 0x7Eu)
                return -1;
        p += flen;
        while (p < end && *p == 0u)
            ++p;
    }
    if (!is_all_dashes(p, end))
        return -1;

    uint32_t o[5];
    for (size_t i = 0u; i < 5u; ++i) {
        const uint8_t *entry = end + 4u * i;
        o[i] = (uint32_t)entry[0] | ((uint32_t)entry[1] << 8u) |
               ((uint32_t)entry[2] << 16u) | ((uint32_t)entry[3] << 24u);
    }
    size_t mm_off = off + pad;
    if ((size_t)o[0] < off || o[0] > o[1] || o[1] > o[2] || o[2] > o[3] ||
        o[3] > o[4] || (size_t)o[3] < mm_off || (size_t)o[3] > mm_off + 1u ||
        o[4] - o[3] != 256u || (size_t)o[4] > len - 68u)
        return -1;
    return 0;
}

static int validate_mp3_stream(const uint8_t *data, size_t len,
                               size_t *out_audio_start, size_t *out_audio_end,
                               uint32_t *out_sr, uint16_t *out_ch,
                               size_t *out_expected_pcm)
{
    if (data == NULL || len < 4u || len > SMAC_MP3_MAX_FILE_BYTES)
        return -1;

    size_t start;
    if (parse_id3v2(data, len, &start) < 0)
        return -1;

    size_t off = start;
    size_t n_frames = 0u;
    size_t expected_pcm = 0u;
    uint32_t stream_sr = 0u;
    uint16_t stream_ch = 0u;
    while (len - off >= 4u && data[off] == 0xFFu &&
           (data[off + 1u] & 0xE0u) == 0xE0u) {
        size_t frame_bytes, spf;
        uint32_t sr;
        uint16_t ch;
        if (parse_mpeg_l3_frame(data + off, &frame_bytes, &sr, &ch, &spf) < 0 ||
            frame_bytes > len - off || n_frames >= SMAC_MP3_MAX_MPEG_FRAMES ||
            spf > SMAC_MP3_MAX_FRAMES - expected_pcm)
            return -1;

        if (n_frames == 0u) {
            stream_sr = sr;
            stream_ch = ch;
        } else if (sr != stream_sr || ch != stream_ch) {
            return -1;
        }

        ++n_frames;
        expected_pcm += spf;
        off += frame_bytes;
    }

    if (n_frames == 0u || expected_pcm == 0u ||
        validate_trailer(data, off, len) < 0)
        return -1;

    *out_audio_start = start;
    *out_audio_end = off;
    *out_sr = stream_sr;
    *out_ch = stream_ch;
    *out_expected_pcm = expected_pcm;
    return 0;
}

#ifdef SMAC_HAVE_LIBAV_HEADERS
typedef struct mp3_pcm {
    int16_t *samples;
    size_t cap_frames;
    size_t total_frames;
} mp3_pcm;

static int decode_error(int rc)
{
    return rc == AVERROR(ENOMEM) ? SMAC_MP3_ERR_NOMEM : SMAC_MP3_ERR_INVALID;
}

static int16_t float_to_s16(float v)
{
    if (isnan(v))
        v = 0.0f;
    float s = v * 32768.0f;
    if (s > 32767.0f)
        s = 32767.0f;
    if (s < -32768.0f)
        s = -32768.0f;
    int32_t qi = (int32_t)(s >= 0.0f ? s + 0.5f : s - 0.5f);
    if (qi > INT16_MAX)
        qi = INT16_MAX;
    if (qi < INT16_MIN)
        qi = INT16_MIN;
    return (int16_t)qi;
}

static int append_pcm_frame(mp3_pcm *pcm, const AVFrame *frm,
                            uint32_t stream_sr, uint16_t stream_ch)
{
    if (frm->decode_error_flags != 0 || (frm->flags & AV_FRAME_FLAG_CORRUPT) != 0 ||
        frm->sample_rate != (int)stream_sr ||
        frm->ch_layout.nb_channels != (int)stream_ch ||
        frm->nb_samples < 0 ||
        (size_t)frm->nb_samples > SMAC_MP3_MAX_FRAMES - pcm->total_frames ||
        frm->extended_data == NULL)
        return SMAC_MP3_ERR_INVALID;

    int format = frm->format;
    if (format != AV_SAMPLE_FMT_S16 && format != AV_SAMPLE_FMT_S16P &&
        format != AV_SAMPLE_FMT_FLT && format != AV_SAMPLE_FMT_FLTP)
        return SMAC_MP3_ERR_INVALID;

    int planar = format == AV_SAMPLE_FMT_S16P || format == AV_SAMPLE_FMT_FLTP;
    int floating = format == AV_SAMPLE_FMT_FLT || format == AV_SAMPLE_FMT_FLTP;
    for (size_t i = 0; i < (planar ? stream_ch : 1u); ++i) {
        if (frm->extended_data[i] == NULL)
            return SMAC_MP3_ERR_INVALID;
    }

    size_t needed = pcm->total_frames + (size_t)frm->nb_samples;
    if (needed > pcm->cap_frames) {
        size_t max_frames = SIZE_MAX / sizeof(*pcm->samples) / stream_ch;
        if (max_frames > SMAC_MP3_MAX_FRAMES)
            max_frames = SMAC_MP3_MAX_FRAMES;
        if (needed > max_frames)
            return SMAC_MP3_ERR_NOMEM;

        size_t cap = pcm->cap_frames;
        if (cap == 0u)
            cap = needed;
        while (cap < needed)
            cap = cap > max_frames / 2u ? max_frames : cap * 2u;

        int16_t *samples = realloc(pcm->samples,
                                   cap * stream_ch * sizeof(*pcm->samples));
        if (samples == NULL)
            return SMAC_MP3_ERR_NOMEM;
        pcm->samples = samples;
        pcm->cap_frames = cap;
    }

    int16_t *dst = pcm->samples + pcm->total_frames * stream_ch;
    for (size_t i = 0; i < (size_t)frm->nb_samples; ++i) {
        for (size_t ch = 0; ch < stream_ch; ++ch) {
            const uint8_t *plane = frm->extended_data[planar ? ch : 0u];
            size_t index = planar ? i : i * stream_ch + ch;
            if (floating) {
                float v;
                memcpy(&v, plane + index * sizeof(v), sizeof(v));
                *dst++ = float_to_s16(v);
            } else {
                memcpy(dst++, plane + index * sizeof(*dst), sizeof(*dst));
            }
        }
    }

    pcm->total_frames = needed;
    return SMAC_MP3_OK;
}

static int drain_pcm(const smac_av_api *api, AVCodecContext *ctx, AVFrame *frm,
                     mp3_pcm *pcm, uint32_t stream_sr, uint16_t stream_ch,
                     int flushing)
{
    for (;;) {
        int rc = api->avcodec_receive_frame(ctx, frm);
        if (rc == (flushing ? AVERROR_EOF : AVERROR(EAGAIN)))
            return SMAC_MP3_OK;
        if (rc < 0)
            return decode_error(rc);

        rc = append_pcm_frame(pcm, frm, stream_sr, stream_ch);
        api->av_frame_unref(frm);
        if (rc != SMAC_MP3_OK)
            return rc;
    }
}
#endif

int smac_mp3_decode(const uint8_t *data, size_t len, smac_mp3 *out)
{
    if (data == NULL || out == NULL)
        return SMAC_MP3_ERR_INVALID;

    size_t audio_start, audio_end, expected_pcm;
    uint32_t stream_sr;
    uint16_t stream_ch;
    if (validate_mp3_stream(data, len, &audio_start, &audio_end, &stream_sr,
                            &stream_ch, &expected_pcm) < 0)
        return SMAC_MP3_ERR_INVALID;

#ifndef SMAC_HAVE_LIBAV_HEADERS
    return SMAC_MP3_ERR_UNAVAILABLE;
#else
    smac_av_api api = {0};
    if (!smac_av_load_codec(&api))
        return SMAC_MP3_ERR_UNAVAILABLE;

    const AVCodec *codec = api.avcodec_find_decoder_by_name("mp3");
    if (codec == NULL || codec->id != AV_CODEC_ID_MP3)
        codec = api.avcodec_find_decoder_by_name("mp3float");
    if (codec == NULL || codec->id != AV_CODEC_ID_MP3) {
        smac_av_unload(&api);
        return SMAC_MP3_ERR_UNAVAILABLE;
    }

    AVCodecContext *ctx = api.avcodec_alloc_context3(codec);
    AVPacket *pkt = api.av_packet_alloc();
    AVFrame *frm = api.av_frame_alloc();
    mp3_pcm pcm = {0};
    int status = SMAC_MP3_ERR_NOMEM;
    if (ctx == NULL || pkt == NULL || frm == NULL)
        goto cleanup;

    ctx->thread_count = 1;
    ctx->max_samples = SMAC_MP3_MAX_FRAMES;
    ctx->err_recognition = AV_EF_CRCCHECK | AV_EF_EXPLODE;
    int rc = api.avcodec_open2(ctx, codec, NULL);
    if (rc < 0) {
        status = decode_error(rc);
        goto cleanup;
    }

    if (expected_pcm > SIZE_MAX / sizeof(*pcm.samples) / stream_ch)
        goto cleanup;
    pcm.samples = malloc(expected_pcm * stream_ch * sizeof(*pcm.samples));
    if (pcm.samples == NULL)
        goto cleanup;
    pcm.cap_frames = expected_pcm;

    for (size_t off = audio_start; off < audio_end;) {
        size_t fsz, spf;
        uint32_t sr;
        uint16_t ch;
        if (parse_mpeg_l3_frame(data + off, &fsz, &sr, &ch, &spf) < 0 ||
            fsz > audio_end - off || fsz > INT_MAX) {
            status = SMAC_MP3_ERR_INVALID;
            goto cleanup;
        }

        rc = api.av_new_packet(pkt, (int)fsz);
        if (rc < 0) {
            status = decode_error(rc);
            goto cleanup;
        }
        memcpy(pkt->data, data + off, fsz);
        rc = api.avcodec_send_packet(ctx, pkt);
        if (rc < 0) {
            status = decode_error(rc);
            goto cleanup;
        }
        status = drain_pcm(&api, ctx, frm, &pcm, stream_sr, stream_ch, 0);
        api.av_packet_unref(pkt);
        if (status != SMAC_MP3_OK)
            goto cleanup;

        off += fsz;
    }

    rc = api.avcodec_send_packet(ctx, NULL);
    if (rc < 0) {
        status = decode_error(rc);
        goto cleanup;
    }
    status = drain_pcm(&api, ctx, frm, &pcm, stream_sr, stream_ch, 1);
    if (status == SMAC_MP3_OK && pcm.total_frames != expected_pcm)
        status = SMAC_MP3_ERR_INVALID;

cleanup:
    api.av_frame_free(&frm);
    api.av_packet_free(&pkt);
    api.avcodec_free_context(&ctx);
    smac_av_unload(&api);
    if (status != SMAC_MP3_OK) {
        free(pcm.samples);
        return status;
    }

    smac_mp3 result = {stream_sr, stream_ch, 16u, pcm.total_frames, pcm.samples};
    smac_mp3_free(out);
    *out = result;
    return SMAC_MP3_OK;
#endif
}
