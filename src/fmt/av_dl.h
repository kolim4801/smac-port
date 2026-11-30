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
#include <stddef.h>
#include <stdint.h>

#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
#include <libavutil/frame.h>
#include <libavutil/samplefmt.h>

#ifdef SMAC_HAVE_LIBAV_FORMAT_HEADERS
#include <libavformat/avformat.h>
#include <libavformat/avio.h>
#include <libavformat/version.h>
#include <libavutil/mem.h>
#endif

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

#ifdef SMAC_HAVE_LIBAV_FORMAT_HEADERS
    void *format_handle;
    void *(*av_malloc)(size_t);
    void (*av_freep)(void *);
    int (*avcodec_parameters_to_context)(AVCodecContext *, const AVCodecParameters *);
    unsigned (*avformat_version)(void);
    const AVInputFormat *(*av_find_input_format)(const char *);
    AVFormatContext *(*avformat_alloc_context)(void);
    int (*avformat_open_input)(AVFormatContext **, const char *, const AVInputFormat *, AVDictionary **);
    void (*avformat_close_input)(AVFormatContext **);
    int (*av_read_frame)(AVFormatContext *, AVPacket *);
#if LIBAVFORMAT_VERSION_MAJOR >= 61
    AVIOContext *(*avio_alloc_context)(unsigned char *, int, int, void *,
                                      int (*)(void *, uint8_t *, int),
                                      int (*)(void *, const uint8_t *, int),
                                      int64_t (*)(void *, int64_t, int));
#else
    AVIOContext *(*avio_alloc_context)(unsigned char *, int, int, void *,
                                      int (*)(void *, uint8_t *, int),
                                      int (*)(void *, uint8_t *, int),
                                      int64_t (*)(void *, int64_t, int));
#endif
    void (*avio_context_free)(AVIOContext **);
#endif
} smac_av_api;
#else
typedef struct smac_av_api { int unused; } smac_av_api;
#endif

/* smac_av_api is uniquely owned and non-copyable. Both loaders take a {0}
 * or previously initialized *api, unload its handles before loading, and
 * leave *api zeroed on failure. Returns 1 if libavutil, libavcodec, and
 * mp3 or mp3float are available, else 0. */
int smac_av_load_codec(smac_av_api *api);
/* Same ownership and reload rules as smac_av_load_codec. Returns 1 if
 * libavutil, libavcodec, libavformat, ea demuxer, eatqi, and adpcm_ea
 * are compatible and pinned, else 0. */
int smac_av_load_all(smac_av_api *api);
/* Pass a {0} or previously initialized *api. Unloads its handles and zeroes it. */
void smac_av_unload(smac_av_api *api);

#endif /* SMAC_FMT_AV_DL_H */
