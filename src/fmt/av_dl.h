/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_FMT_AV_DL_H
#define SMAC_FMT_AV_DL_H

enum {
    SMAC_AV_OK = 0,
    SMAC_AV_EOF = 1,
    SMAC_AV_ERR_INVALID = -1,
    SMAC_AV_ERR_UNAVAILABLE = -2,
    SMAC_AV_ERR_NOMEM = -3
};

#ifdef SMAC_HAVE_LIBAV_HEADERS
#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
#include <libavutil/frame.h>
#include <libavutil/samplefmt.h>

typedef struct smac_av_api {
    void *util_handle;
    void *codec_handle;

    unsigned (*avutil_version)(void);
    AVFrame *(*av_frame_alloc)(void);
    void (*av_frame_free)(AVFrame **);
    void (*av_frame_unref)(AVFrame *);

    unsigned (*avcodec_version)(void);
    const AVCodec *(*avcodec_find_decoder_by_name)(const char *);
    AVCodecContext *(*avcodec_alloc_context3)(const AVCodec *);
    int (*avcodec_open2)(AVCodecContext *, const AVCodec *, AVDictionary **);
    void (*avcodec_free_context)(AVCodecContext **);
    int (*avcodec_send_packet)(AVCodecContext *, const AVPacket *);
    int (*avcodec_receive_frame)(AVCodecContext *, AVFrame *);
    AVPacket *(*av_packet_alloc)(void);
    void (*av_packet_free)(AVPacket **);
    void (*av_packet_unref)(AVPacket *);
    int (*av_new_packet)(AVPacket *, int);
} smac_av_api;
#else
typedef struct smac_av_api { int unused; } smac_av_api;
#endif

/* Returns 1 if libavutil, libavcodec, and mp3 or mp3float are available, else 0. */
int smac_av_load_codec(smac_av_api *api);
void smac_av_unload(smac_av_api *api);

#endif /* SMAC_FMT_AV_DL_H */
