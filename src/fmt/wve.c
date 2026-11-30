/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/wve.h"
#include "fmt/av_dl.h"

#include <stdlib.h>
#include <string.h>

#ifdef SMAC_HAVE_LIBAV_FORMAT_HEADERS
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#endif

static uint16_t read_u16le(const uint8_t *bytes)
{
    return (uint16_t)((uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8));
}

static uint32_t read_u32le(const uint8_t *bytes)
{
    return (uint32_t)read_u16le(bytes) |
           ((uint32_t)read_u16le(bytes + 2) << 16);
}

static int validate_schl_pt(const uint8_t *payload, size_t payload_len,
                            int *out_has_audio)
{
    if (payload_len < 5u || memcmp(payload, "PT\0\0", 4) != 0)
        return -1;

    int in_audio = 0, has_audio = 0, seen_end = 0;
    int seen_ch = 0, seen_codec = 0, seen_sr = 0;
    size_t pos = 4u;
    while (pos < payload_len) {
        uint8_t tag = payload[pos++];
        if (tag == 0xFFu) {
            seen_end = 1;
            break;
        }
        if (tag == 0xFDu) {
            if (in_audio)
                return -1;
            in_audio = 1;
            has_audio = 1;
            continue;
        }
        if (tag == 0xFCu || tag == 0xFEu)
            return -1;
        if (pos >= payload_len)
            return -1;
        uint8_t vlen = payload[pos++];
        if (vlen == 0u || (size_t)vlen > payload_len - pos)
            return -1;
        if (in_audio) {
            if (tag == 0x82u) {
                if (seen_ch || vlen != 1u || payload[pos] != 2u)
                    return -1;
                seen_ch = 1;
            } else if (tag == 0x83u) {
                if (seen_codec || vlen != 1u || payload[pos] != 7u)
                    return -1;
                seen_codec = 1;
            } else if (tag == 0x84u) {
                if (seen_sr || vlen > 4u)
                    return -1;
                uint32_t sr = 0;
                for (size_t i = 0; i < vlen; ++i)
                    sr = (sr << 8) | payload[pos + i];
                if (sr < 1u || sr > 192000u)
                    return -1;
                seen_sr = 1;
            }
        }
        pos += (size_t)vlen;
    }
    if (!seen_end || (has_audio && (!seen_ch || !seen_codec)))
        return -1;
    while (pos < payload_len) {
        if (payload[pos++] != 0u)
            return -1;
    }
    *out_has_audio = has_audio;
    return 0;
}

static int validate_ea_buffer(const uint8_t *buf, size_t flen,
                              uint32_t *out_piqt, uint32_t *out_scdl,
                              uint16_t *out_w, uint16_t *out_h)
{
    size_t off = 0;
    uint32_t total_chunks = 0;
    uint32_t schl_count = 0;
    uint32_t sccl_count = 0;
    uint32_t scdl_count = 0;
    uint32_t expected_scdl = 0;
    uint32_t piqt_count = 0;
    uint16_t width = 0;
    uint16_t height = 0;
    int seen_scel = 0;
    int saw_partial_scdl = 0;
    int schl_has_audio = 0;

    while (off < flen) {
        if (seen_scel || total_chunks >= SMAC_WVE_MAX_CHUNKS ||
            flen - off < 8u)
            goto invalid;

        const uint8_t *header = buf + off;
        uint32_t sz = read_u32le(header + 4);
        if (sz < 8u || (uint64_t)sz > flen - off)
            goto invalid;
        const uint8_t *payload = header + 8;
        if (total_chunks == 0 && memcmp(header, "SCHl", 4) != 0)
            goto invalid;

        if (memcmp(header, "SCHl", 4) == 0) {
            if (total_chunks != 0 || sz < 13u ||
                sz > SMAC_WVE_MAX_META_CHUNK_BYTES ||
                validate_schl_pt(payload, (size_t)(sz - 8u), &schl_has_audio) != 0)
                goto invalid;
            ++schl_count;
        } else if (memcmp(header, "SCCl", 4) == 0) {
            if (sccl_count != 0 || sz < 12 || sz > SMAC_WVE_MAX_META_CHUNK_BYTES)
                goto invalid;
            expected_scdl = read_u32le(payload);
            ++sccl_count;
        } else if (memcmp(header, "pIQT", 4) == 0) {
            if (piqt_count >= SMAC_WVE_MAX_VIDEO_FRAMES || sz < 12 ||
                sz > SMAC_WVE_MAX_VIDEO_CHUNK_BYTES)
                goto invalid;

            uint16_t w = read_u16le(payload);
            uint16_t h = read_u16le(payload + 2);
            if (w < 2 || h < 2 || (w & 1u) != 0 || (h & 1u) != 0 ||
                w > SMAC_WVE_MAX_DIM || h > SMAC_WVE_MAX_DIM ||
                (uint64_t)w * (uint64_t)h > SMAC_WVE_MAX_PIXELS)
                goto invalid;
            if (piqt_count != 0 && (w != width || h != height))
                goto invalid;
            width = w;
            height = h;
            ++piqt_count;
        } else if (memcmp(header, "SCDl", 4) == 0) {
            if (saw_partial_scdl || sz <= 20u ||
                sz > SMAC_WVE_MAX_AUDIO_CHUNK_BYTES ||
                ((sz - 20u) % 30u) != 0u)
                goto invalid;
            uint32_t c1 = read_u32le(payload);
            uint64_t c2_64 = ((uint64_t)(sz - 20u) / 30u) * 28u;
            if (c1 == 0u || c2_64 == 0u ||
                c2_64 > SMAC_WVE_MAX_AUDIO_CHUNK_SAMPLES ||
                c1 > c2_64 || (c2_64 - c1) >= 28u)
                goto invalid;
            if (c1 < c2_64)
                saw_partial_scdl = 1;
            ++scdl_count;
        } else if (memcmp(header, "SCEl", 4) == 0) {
            if (sz > SMAC_WVE_MAX_META_CHUNK_BYTES) goto invalid;
            seen_scel = 1;
        } else {
            goto invalid;
        }

        ++total_chunks;
        off += sz;
    }

    if (off != flen || schl_count != 1u || sccl_count != 1u ||
        seen_scel != 1 || scdl_count != expected_scdl || piqt_count < 1u ||
        (scdl_count != 0u && !schl_has_audio))
        goto invalid;

    *out_piqt = piqt_count;
    *out_scdl = scdl_count;
    *out_w = width;
    *out_h = height;
    return 0;

invalid:
    return -1;
}

int smac_wve_available(void)
{
    smac_av_api api = {0};
    if (!smac_av_load_all(&api))
        return 0;
    smac_av_unload(&api);
    return 1;
}

#ifndef SMAC_HAVE_LIBAV_FORMAT_HEADERS
void smac_wve_close(smac_wve *wve)
{
    if (wve != NULL)
        *wve = (smac_wve){0};
}

int smac_wve_open(const uint8_t *data, size_t len, smac_wve *out)
{
    if (data == NULL || out == NULL || out->priv != NULL ||
        len < 16u || len > SMAC_WVE_MAX_FILE_BYTES)
        return SMAC_WVE_ERR_INVALID;

    uint32_t piqt_count;
    uint32_t scdl_count;
    uint16_t pw;
    uint16_t ph;
    if (validate_ea_buffer(data, len, &piqt_count, &scdl_count, &pw, &ph) != 0)
        return SMAC_WVE_ERR_INVALID;

    return SMAC_WVE_ERR_UNAVAILABLE;
}

int smac_wve_next_frame(smac_wve *wve, smac_wve_audio_sink audio_cb, void *user)
{
    (void)wve;
    (void)audio_cb;
    (void)user;
    return SMAC_WVE_ERR_INVALID;
}
#endif

#ifdef SMAC_HAVE_LIBAV_FORMAT_HEADERS
static void write_u32le(uint8_t *dst, uint32_t v)
{
    dst[0] = (uint8_t)v;
    dst[1] = (uint8_t)(v >> 8);
    dst[2] = (uint8_t)(v >> 16);
    dst[3] = (uint8_t)(v >> 24);
}

struct smac_wve_priv {
    smac_av_api api;
    uint8_t *file_buf;
    size_t file_size;
    size_t io_pos;
    AVIOContext *avio;
    AVFormatContext *fc;
    AVCodecContext *vc;
    AVCodecContext *ac;
    AVPacket *pkt;
    AVFrame *frm;
    int vi;
    int ai;
    AVRational tb;
    uint64_t clock_rem;
    uint8_t *rgba;
    int16_t *audio;
    uint32_t expected_audio_packets;
    uint32_t audio_pkts_seen;
    int demux_eof;
    int video_flushing;
    int video_done;
    int audio_flushing;
    int audio_done;
    int latched_err;
    int in_callback;
    int close_requested;
};

static void free_priv(struct smac_wve_priv *p)
{
    if (p == NULL)
        return;

    if (p->frm != NULL)
        p->api.av_frame_free(&p->frm);
    if (p->pkt != NULL)
        p->api.av_packet_free(&p->pkt);
    if (p->ac != NULL)
        p->api.avcodec_free_context(&p->ac);
    if (p->vc != NULL)
        p->api.avcodec_free_context(&p->vc);
    if (p->fc != NULL)
        p->api.avformat_close_input(&p->fc);
    if (p->avio != NULL) {
        p->api.av_freep(&p->avio->buffer);
        p->api.avio_context_free(&p->avio);
    }
    free(p->file_buf);
    free(p->audio);
    free(p->rgba);
    smac_av_unload(&p->api);
    free(p);
}

void smac_wve_close(smac_wve *wve)
{
    if (wve == NULL)
        return;
    if (wve->priv != NULL && wve->priv->in_callback) {
        wve->priv->close_requested = 1;
        return;
    }
    free_priv(wve->priv);
    *wve = (smac_wve){0};
}

static uint8_t clamp_u8(int v)
{
    if (v < 0)
        return 0;
    if (v > 255)
        return 255;
    return (uint8_t)v;
}

static uint32_t next_frame_delay_ms(struct smac_wve_priv *p)
{
    uint64_t num = (uint64_t)p->tb.num * 1000u + p->clock_rem;
    uint64_t den = (uint64_t)p->tb.den;
    uint64_t ms = num / den;
    p->clock_rem = num % den;
    return (ms > UINT32_MAX) ? UINT32_MAX : (uint32_t)ms;
}

static void yuv420p_to_rgba(const AVFrame *frm, uint16_t w, uint16_t h,
                           uint8_t *dst)
{
    for (uint16_t y = 0; y < h; ++y) {
        int cy = y >> 1;
        const uint8_t *y_row = frm->data[0] + (size_t)y * (size_t)frm->linesize[0];
        const uint8_t *u_row = frm->data[1] + (size_t)cy * (size_t)frm->linesize[1];
        const uint8_t *v_row = frm->data[2] + (size_t)cy * (size_t)frm->linesize[2];

        for (uint16_t x = 0; x < w; ++x) {
            int cx = x >> 1;
            int yv = (int)y_row[x];
            int u = (int)u_row[cx] - 128;
            int v = (int)v_row[cx] - 128;
            int r = (int)((uint32_t)(yv * 1024 + 1436 * v + 512 + 262144) >> 10) - 256;
            int g = (int)((uint32_t)(yv * 1024 - 352 * u - 731 * v + 512 + 262144) >> 10) - 256;
            int b = (int)((uint32_t)(yv * 1024 + 1815 * u + 512 + 262144) >> 10) - 256;
            *dst++ = clamp_u8(r);
            *dst++ = clamp_u8(g);
            *dst++ = clamp_u8(b);
            *dst++ = 255;
        }
    }
}

static int open_wve_codec(const smac_av_api *api, const char *name,
                          enum AVCodecID expected_id,
                          const AVCodecParameters *par, AVCodecContext **out_ctx)
{
    const AVCodec *dec = api->avcodec_find_decoder_by_name(name);
    if (dec == NULL || dec->id != expected_id)
        return SMAC_WVE_ERR_UNAVAILABLE;

    AVCodecContext *ctx = api->avcodec_alloc_context3(dec);
    if (ctx == NULL)
        return SMAC_WVE_ERR_NOMEM;

    int rc = api->avcodec_parameters_to_context(ctx, par);
    if (rc < 0) {
        api->avcodec_free_context(&ctx);
        return (rc == AVERROR(ENOMEM)) ? SMAC_WVE_ERR_NOMEM : SMAC_WVE_ERR_INVALID;
    }

    ctx->thread_count = 1;
    ctx->err_recognition = AV_EF_CRCCHECK | AV_EF_EXPLODE;
    ctx->max_pixels = (int64_t)SMAC_WVE_MAX_PIXELS;
    ctx->max_samples = (int64_t)SMAC_WVE_MAX_AUDIO_CHUNK_SAMPLES * 2;

    rc = api->avcodec_open2(ctx, dec, NULL);
    if (rc < 0) {
        api->avcodec_free_context(&ctx);
        return (rc == AVERROR(ENOMEM)) ? SMAC_WVE_ERR_NOMEM : SMAC_WVE_ERR_INVALID;
    }

    *out_ctx = ctx;
    return SMAC_WVE_OK;
}

static int wve_avio_read(void *opaque, uint8_t *buf, int buf_size)
{
    struct smac_wve_priv *p = opaque;
    if (p == NULL || buf == NULL || buf_size <= 0 || p->io_pos >= p->file_size)
        return AVERROR_EOF;

    size_t avail = p->file_size - p->io_pos;
    size_t count = (size_t)buf_size < avail ? (size_t)buf_size : avail;
    memcpy(buf, p->file_buf + p->io_pos, count);
    p->io_pos += count;
    return (int)count;
}

static int64_t wve_avio_seek(void *opaque, int64_t offset, int whence)
{
    struct smac_wve_priv *p = opaque;
    uint64_t file_size = (uint64_t)p->file_size;
    uint64_t io_pos = (uint64_t)p->io_pos;
    int w = whence & ~AVSEEK_FORCE;
    if (w == AVSEEK_SIZE)
        return (file_size > (uint64_t)INT64_MAX) ?
               AVERROR(EOVERFLOW) : (int64_t)file_size;

    int64_t base;
    switch (w) {
    case SEEK_SET:
        base = 0;
        break;
    case SEEK_CUR:
        base = (int64_t)io_pos;
        break;
    case SEEK_END:
        base = (int64_t)file_size;
        break;
    default:
        return AVERROR(EINVAL);
    }

    if ((offset > 0 && base > INT64_MAX - offset) ||
        (offset < 0 && offset < -base))
        return AVERROR(EINVAL);

    int64_t target = base + offset;
    if (target < 0 || (uint64_t)target > file_size)
        return AVERROR(EINVAL);
    p->io_pos = (size_t)target;
    return target;
}

int smac_wve_open(const uint8_t *data, size_t len, smac_wve *out)
{
    if (data == NULL || out == NULL || out->priv != NULL ||
        len < 16u || len > SMAC_WVE_MAX_FILE_BYTES)
        return SMAC_WVE_ERR_INVALID;

    uint32_t piqt_count;
    uint32_t scdl_count;
    uint16_t pw;
    uint16_t ph;
    if (validate_ea_buffer(data, len, &piqt_count, &scdl_count, &pw, &ph) != 0)
        return SMAC_WVE_ERR_INVALID;

    smac_av_api api = {0};
    if (!smac_av_load_all(&api))
        return SMAC_WVE_ERR_UNAVAILABLE;

    struct smac_wve_priv *p = calloc(1, sizeof *p);
    uint8_t *file_buf = (p != NULL) ? malloc(len) : NULL;
    if (p == NULL || file_buf == NULL) {
        free(file_buf);
        free(p);
        smac_av_unload(&api);
        return SMAC_WVE_ERR_NOMEM;
    }

    memcpy(file_buf, data, len);
    p->api = api;
    p->file_buf = file_buf;
    p->file_size = len;
    p->io_pos = 0;
    p->vi = -1;
    p->ai = -1;
    p->expected_audio_packets = scdl_count;

    int rc = SMAC_WVE_ERR_NOMEM;
    unsigned char *avio_buf = p->api.av_malloc(32768u);
    if (avio_buf == NULL)
        goto fail;

    p->avio = p->api.avio_alloc_context(avio_buf, 32768, 0, p,
                                       wve_avio_read, NULL, wve_avio_seek);
    if (p->avio == NULL) {
        p->api.av_freep(&avio_buf);
        goto fail;
    }

    p->fc = p->api.avformat_alloc_context();
    if (p->fc == NULL)
        goto fail;

    p->fc->pb = p->avio;
    p->fc->flags |= AVFMT_FLAG_CUSTOM_IO;
    p->fc->max_streams = SMAC_WVE_MAX_STREAMS;
    p->fc->probesize = 262144;
    p->fc->max_analyze_duration = 500000;
    p->fc->max_index_size = 1048576;

    const AVInputFormat *ea_fmt = p->api.av_find_input_format("ea");
    if (ea_fmt == NULL) {
        rc = SMAC_WVE_ERR_UNAVAILABLE;
        goto fail;
    }

    int open_rc = p->api.avformat_open_input(&p->fc, NULL, ea_fmt, NULL);
    if (open_rc < 0 || p->fc == NULL) {
        rc = (open_rc == AVERROR(ENOMEM)) ? SMAC_WVE_ERR_NOMEM : SMAC_WVE_ERR_INVALID;
        goto fail;
    }

    rc = SMAC_WVE_ERR_INVALID;
    if (p->fc->nb_streams == 0 || p->fc->nb_streams > SMAC_WVE_MAX_STREAMS)
        goto fail;

    for (unsigned int i = 0; i < p->fc->nb_streams; ++i) {
        const AVStream *st = p->fc->streams[i];
        if (st == NULL || st->codecpar == NULL)
            goto fail;

        const AVCodecParameters *cp = st->codecpar;
        switch (cp->codec_type) {
        case AVMEDIA_TYPE_VIDEO:
            if (p->vi >= 0 || cp->codec_id != AV_CODEC_ID_TQI ||
                st->time_base.num <= 0 || st->time_base.den <= 0 ||
                (cp->width != 0 && cp->width != (int)pw) ||
                (cp->height != 0 && cp->height != (int)ph))
                goto fail;
            p->vi = (int)i;
            p->tb = st->time_base;
            break;
        case AVMEDIA_TYPE_AUDIO:
            if (p->ai >= 0 || cp->codec_id != AV_CODEC_ID_ADPCM_EA ||
                cp->sample_rate < 1 || cp->sample_rate > 192000 ||
                cp->ch_layout.nb_channels != 2)
                goto fail;
            p->ai = (int)i;
            break;
        default:
            goto fail;
        }
    }

    if (p->vi < 0 || (scdl_count > 0u && p->ai < 0))
        goto fail;

    rc = open_wve_codec(&p->api, "eatqi", AV_CODEC_ID_TQI,
                        p->fc->streams[p->vi]->codecpar, &p->vc);
    if (rc != SMAC_WVE_OK)
        goto fail;

    uint32_t audio_sr = 0;
    uint16_t audio_ch = 0;
    if (p->ai >= 0) {
        const AVCodecParameters *cp = p->fc->streams[p->ai]->codecpar;
        rc = open_wve_codec(&p->api, "adpcm_ea", AV_CODEC_ID_ADPCM_EA, cp, &p->ac);
        if (rc != SMAC_WVE_OK)
            goto fail;

        int sr = (p->ac->sample_rate > 0) ? p->ac->sample_rate : cp->sample_rate;
        int ch = (p->ac->ch_layout.nb_channels > 0) ?
                 p->ac->ch_layout.nb_channels : cp->ch_layout.nb_channels;
        if (sr < 1 || sr > 192000 || ch != 2) {
            rc = SMAC_WVE_ERR_INVALID;
            goto fail;
        }

        audio_sr = (uint32_t)sr;
        audio_ch = (uint16_t)ch;
        p->audio = calloc((size_t)SMAC_WVE_MAX_AUDIO_CHUNK_SAMPLES *
                          (size_t)audio_ch, sizeof(int16_t));
        if (p->audio == NULL) {
            rc = SMAC_WVE_ERR_NOMEM;
            goto fail;
        }
    } else {
        p->audio_done = 1;
    }

    p->pkt = p->api.av_packet_alloc();
    p->frm = p->api.av_frame_alloc();
    p->rgba = calloc((size_t)pw * (size_t)ph, 4u);
    if (p->pkt == NULL || p->frm == NULL || p->rgba == NULL) {
        rc = SMAC_WVE_ERR_NOMEM;
        goto fail;
    }

    smac_wve res = {0};
    res.width = pw;
    res.height = ph;
    res.fps_num = (uint32_t)p->tb.den;
    res.fps_den = (uint32_t)p->tb.num;
    res.audio_sample_rate = audio_sr;
    res.audio_channels = audio_ch;
    res.expected_video_frames = piqt_count;
    res.rgba = p->rgba;
    res.priv = p;
    *out = res;
    return SMAC_WVE_OK;

fail:
    free_priv(p);
    return rc;
}

static int latch_error(struct smac_wve_priv *p, int err)
{
    p->latched_err = err;
    return err;
}

static int drain_audio(smac_wve *wve, smac_wve_audio_sink audio_cb, void *user,
                       uint32_t expected_decoded, uint32_t deliver_count)
{
    struct smac_wve_priv *p = wve->priv;
    int seen_frame = 0;
    size_t pending_nb = 0;

    for (;;) {
        int rc = p->api.avcodec_receive_frame(p->ac, p->frm);
        if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF) {
            if (rc == AVERROR_EOF)
                p->audio_done = 1;
            if (expected_decoded > 0u) {
                if (!seen_frame)
                    return SMAC_WVE_ERR_INVALID;
                wve->decoded_audio_frames += (uint64_t)pending_nb;
                if (audio_cb != NULL) {
                    p->in_callback = 1;
                    audio_cb(user, p->audio, pending_nb, wve->audio_sample_rate,
                             wve->audio_channels);
                    p->in_callback = 0;
                    if (p->close_requested)
                        return 1;
                }
            }
            return SMAC_WVE_OK;
        }
        if (rc < 0)
            return (rc == AVERROR(ENOMEM)) ? SMAC_WVE_ERR_NOMEM : SMAC_WVE_ERR_INVALID;
        if (expected_decoded == 0u) {
            p->api.av_frame_unref(p->frm);
            return SMAC_WVE_ERR_INVALID;
        }
        if (p->frm->decode_error_flags != 0 ||
            (p->frm->flags & AV_FRAME_FLAG_CORRUPT) != 0) {
            p->api.av_frame_unref(p->frm);
            return SMAC_WVE_ERR_INVALID;
        }
        if (p->frm->nb_samples <= 0 ||
            (uint32_t)p->frm->nb_samples > SMAC_WVE_MAX_AUDIO_CHUNK_SAMPLES ||
            p->frm->sample_rate != (int)wve->audio_sample_rate ||
            p->frm->ch_layout.nb_channels != (int)wve->audio_channels) {
            p->api.av_frame_unref(p->frm);
            return SMAC_WVE_ERR_INVALID;
        }

        if (seen_frame || p->frm->nb_samples != (int)expected_decoded ||
            deliver_count == 0u || deliver_count > expected_decoded) {
            p->api.av_frame_unref(p->frm);
            return SMAC_WVE_ERR_INVALID;
        }
        size_t nb = (size_t)deliver_count;
        uint16_t ch = wve->audio_channels;
        if (p->frm->format == AV_SAMPLE_FMT_S16) {
            if (p->frm->data[0] == NULL) {
                p->api.av_frame_unref(p->frm);
                return SMAC_WVE_ERR_INVALID;
            }
            memcpy(p->audio, p->frm->data[0], nb * (size_t)ch * sizeof(int16_t));
        } else if (p->frm->format == AV_SAMPLE_FMT_S16P) {
            for (uint16_t c = 0; c < ch; ++c) {
                if (p->frm->data[c] == NULL) {
                    p->api.av_frame_unref(p->frm);
                    return SMAC_WVE_ERR_INVALID;
                }
            }
            for (size_t s = 0; s < nb; ++s) {
                for (uint16_t c = 0; c < ch; ++c) {
                    memcpy(&p->audio[s * (size_t)ch + (size_t)c],
                           p->frm->data[c] + s * sizeof(int16_t), sizeof(int16_t));
                }
            }
        } else {
            p->api.av_frame_unref(p->frm);
            return SMAC_WVE_ERR_INVALID;
        }

        p->api.av_frame_unref(p->frm);
        pending_nb = nb;
        seen_frame = 1;
    }
}

static int try_receive_video(smac_wve *wve)
{
    struct smac_wve_priv *p = wve->priv;
    int rc = p->api.avcodec_receive_frame(p->vc, p->frm);
    if (rc == AVERROR(EAGAIN))
        return 0;
    if (rc == AVERROR_EOF) {
        p->video_done = 1;
        return 0;
    }
    if (rc < 0)
        return (rc == AVERROR(ENOMEM)) ? SMAC_WVE_ERR_NOMEM : SMAC_WVE_ERR_INVALID;

    if (p->frm->decode_error_flags != 0 ||
        (p->frm->flags & AV_FRAME_FLAG_CORRUPT) != 0 ||
        p->frm->format != AV_PIX_FMT_YUV420P ||
        p->frm->width != (int)wve->width ||
        p->frm->height != (int)wve->height ||
        p->frm->data[0] == NULL ||
        p->frm->data[1] == NULL ||
        p->frm->data[2] == NULL ||
        p->frm->linesize[0] < (int)wve->width ||
        p->frm->linesize[1] < (int)(wve->width / 2u) ||
        p->frm->linesize[2] < (int)(wve->width / 2u) ||
        wve->decoded_video_frames >= wve->expected_video_frames) {
        p->api.av_frame_unref(p->frm);
        return SMAC_WVE_ERR_INVALID;
    }

    yuv420p_to_rgba(p->frm, wve->width, wve->height, p->rgba);
    p->api.av_frame_unref(p->frm);
    wve->has_frame = 1;
    wve->decoded_video_frames += 1u;
    wve->frame_delay_ms = next_frame_delay_ms(p);
    return 1;
}

int smac_wve_next_frame(smac_wve *wve, smac_wve_audio_sink audio_cb, void *user)
{
    if (wve == NULL || wve->priv == NULL)
        return SMAC_WVE_ERR_INVALID;

    struct smac_wve_priv *p = wve->priv;
    if (p->in_callback)
        return SMAC_WVE_ERR_INVALID;
    if (p->latched_err != 0)
        return p->latched_err;
    if (p->video_done && p->audio_done)
        return SMAC_WVE_EOF;

    for (;;) {
        if (!p->video_done) {
            int vr = try_receive_video(wve);
            if (vr < 0)
                return latch_error(p, vr);
            if (vr > 0)
                return SMAC_WVE_OK;
        }

        if (!p->demux_eof) {
            int rrc = p->api.av_read_frame(p->fc, p->pkt);
            if (rrc == AVERROR_EOF) {
                p->demux_eof = 1;
                continue;
            }
            if (rrc < 0)
                return latch_error(p, (rrc == AVERROR(ENOMEM)) ? SMAC_WVE_ERR_NOMEM : SMAC_WVE_ERR_INVALID);

            if ((p->pkt->flags & AV_PKT_FLAG_CORRUPT) != 0) {
                p->api.av_packet_unref(p->pkt);
                return latch_error(p, SMAC_WVE_ERR_INVALID);
            }

            int si = p->pkt->stream_index;
            if (si == p->vi) {
                if (p->pkt->data == NULL || p->pkt->size <= 0 ||
                    (uint32_t)p->pkt->size > SMAC_WVE_MAX_VIDEO_CHUNK_BYTES) {
                    p->api.av_packet_unref(p->pkt);
                    return latch_error(p, SMAC_WVE_ERR_INVALID);
                }
                int src = p->api.avcodec_send_packet(p->vc, p->pkt);
                p->api.av_packet_unref(p->pkt);
                if (src < 0)
                    return latch_error(p, (src == AVERROR(ENOMEM)) ? SMAC_WVE_ERR_NOMEM : SMAC_WVE_ERR_INVALID);
            } else if (p->ai >= 0 && si == p->ai) {
                if (p->audio_pkts_seen >= p->expected_audio_packets ||
                    p->pkt->data == NULL || p->pkt->size <= 12 ||
                    (uint32_t)p->pkt->size > SMAC_WVE_MAX_AUDIO_CHUNK_BYTES) {
                    p->api.av_packet_unref(p->pkt);
                    return latch_error(p, SMAC_WVE_ERR_INVALID);
                }
                ++p->audio_pkts_seen;

                uint32_t payload_bytes = (uint32_t)p->pkt->size - 12u;
                if ((payload_bytes % 30u) != 0u) {
                    p->api.av_packet_unref(p->pkt);
                    return latch_error(p, SMAC_WVE_ERR_INVALID);
                }

                uint32_t c1 = read_u32le(p->pkt->data);
                uint64_t c2_64 = ((uint64_t)payload_bytes / 30u) * 28u;
                if (c1 == 0u || c2_64 == 0u || c2_64 > SMAC_WVE_MAX_AUDIO_CHUNK_SAMPLES) {
                    p->api.av_packet_unref(p->pkt);
                    return latch_error(p, SMAC_WVE_ERR_INVALID);
                }

                uint32_t count2 = (uint32_t)c2_64;
                uint32_t trim_to = 0u;
                if (c1 != count2) {
                    if (p->audio_pkts_seen != p->expected_audio_packets ||
                        wve->audio_channels != 2u || c1 >= count2 ||
                        (count2 - c1) >= 28u) {
                        p->api.av_packet_unref(p->pkt);
                        return latch_error(p, SMAC_WVE_ERR_INVALID);
                    }
                    trim_to = c1;
                }

                if (trim_to > 0u) {
                    AVPacket *tmp = p->api.av_packet_alloc();
                    if (tmp == NULL || p->api.av_new_packet(tmp, p->pkt->size) < 0) {
                        if (tmp != NULL)
                            p->api.av_packet_free(&tmp);
                        p->api.av_packet_unref(p->pkt);
                        return latch_error(p, SMAC_WVE_ERR_NOMEM);
                    }

                    memcpy(tmp->data, p->pkt->data, (size_t)p->pkt->size);
                    write_u32le(tmp->data, count2);
                    tmp->pts = p->pkt->pts;
                    tmp->dts = p->pkt->dts;
                    tmp->duration = p->pkt->duration;
                    tmp->pos = p->pkt->pos;
                    tmp->flags = p->pkt->flags;
                    tmp->stream_index = p->pkt->stream_index;

                    int src = p->api.avcodec_send_packet(p->ac, tmp);
                    p->api.av_packet_free(&tmp);
                    p->api.av_packet_unref(p->pkt);
                    if (src < 0)
                        return latch_error(p, (src == AVERROR(ENOMEM)) ? SMAC_WVE_ERR_NOMEM : SMAC_WVE_ERR_INVALID);
                    int drc = drain_audio(wve, audio_cb, user, count2, trim_to);
                    if (drc > 0) {
                        free_priv(p);
                        *wve = (smac_wve){0};
                        return SMAC_WVE_ERR_INVALID;
                    }
                    if (drc < 0)
                        return latch_error(p, drc);
                } else {
                    int src = p->api.avcodec_send_packet(p->ac, p->pkt);
                    p->api.av_packet_unref(p->pkt);
                    if (src < 0)
                        return latch_error(p, (src == AVERROR(ENOMEM)) ? SMAC_WVE_ERR_NOMEM : SMAC_WVE_ERR_INVALID);
                    int drc = drain_audio(wve, audio_cb, user, count2, count2);
                    if (drc > 0) {
                        free_priv(p);
                        *wve = (smac_wve){0};
                        return SMAC_WVE_ERR_INVALID;
                    }
                    if (drc < 0)
                        return latch_error(p, drc);
                }
            } else {
                p->api.av_packet_unref(p->pkt);
                return latch_error(p, SMAC_WVE_ERR_INVALID);
            }
            continue;
        }

        if (!p->video_flushing && !p->video_done) {
            p->video_flushing = 1;
            int src = p->api.avcodec_send_packet(p->vc, NULL);
            if (src < 0 && src != AVERROR_EOF)
                return latch_error(p, (src == AVERROR(ENOMEM)) ? SMAC_WVE_ERR_NOMEM : SMAC_WVE_ERR_INVALID);
            continue;
        }
        if (!p->video_done)
            return latch_error(p, SMAC_WVE_ERR_INVALID);

        if (p->ai >= 0 && !p->audio_done) {
            if (!p->audio_flushing) {
                p->audio_flushing = 1;
                int src = p->api.avcodec_send_packet(p->ac, NULL);
                if (src < 0)
                    return latch_error(p, (src == AVERROR(ENOMEM)) ? SMAC_WVE_ERR_NOMEM : SMAC_WVE_ERR_INVALID);
            }
            int drc = drain_audio(wve, audio_cb, user, 0u, 0u);
            if (drc > 0) {
                free_priv(p);
                *wve = (smac_wve){0};
                return SMAC_WVE_ERR_INVALID;
            }
            if (drc < 0)
                return latch_error(p, drc);
            if (!p->audio_done)
                return latch_error(p, SMAC_WVE_ERR_INVALID);
        }
        if (wve->decoded_video_frames != wve->expected_video_frames ||
            p->audio_pkts_seen != p->expected_audio_packets)
            return latch_error(p, SMAC_WVE_ERR_INVALID);
        return SMAC_WVE_EOF;
    }
}

#endif /* SMAC_HAVE_LIBAV_FORMAT_HEADERS */
