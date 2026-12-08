/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#include "fmt/av_dl.h"
#include <stdio.h>
#include <string.h>

#if !defined(SMAC_HAVE_LIBAV_HEADERS) || defined(_WIN32)

void smac_av_unload(smac_av_api *api)
{
    if (api != NULL)
        memset(api, 0, sizeof *api);
}

int smac_av_load_codec(smac_av_api *api)
{
    smac_av_unload(api);
    return 0;
}

int smac_av_load_all(smac_av_api *api)
{
    smac_av_unload(api);
    return 0;
}

#else

#include <dlfcn.h>

#ifndef RTLD_NODELETE
#define RTLD_NODELETE 0
#endif

#define STR_INNER(x) #x
#define STR(x) STR_INNER(x)
#ifdef __APPLE__
#define SONAME(lib, major) "lib" lib "." STR(major) ".dylib"
#else
#define SONAME(lib, major) "lib" lib ".so." STR(major)
#endif

static void *open_av_lib(const char *soname, int flags)
{
    void *h = dlopen(soname, flags);
#ifdef __APPLE__
    if (h == NULL) {
        char path[1024];
        snprintf(path, sizeof path, "/opt/homebrew/opt/ffmpeg/lib/%s", soname);
        h = dlopen(path, flags);
    }
#endif
    return h;
}

#define RESOLVE_SYM(handle, name)                                          \
    do {                                                                   \
        void *sym = dlsym((handle), #name);                                 \
        _Static_assert(sizeof sym == sizeof api->name,                     \
                       "POSIX function pointer size");                     \
        if (sym == NULL)                                                    \
            goto fail;                                                      \
        memcpy(&api->name, &sym, sizeof sym);                               \
    } while (0)

void smac_av_unload(smac_av_api *api)
{
    if (api == NULL)
        return;
#ifdef SMAC_HAVE_LIBAV_FORMAT_HEADERS
    if (api->format_handle != NULL)
        dlclose(api->format_handle);
#endif
    if (api->codec_handle != NULL)
        dlclose(api->codec_handle);
    if (api->util_handle != NULL)
        dlclose(api->util_handle);
    memset(api, 0, sizeof *api);
}

static int load_base(smac_av_api *api)
{
    if (api == NULL)
        return 0;
    smac_av_unload(api);
    api->util_handle = open_av_lib(SONAME("avutil", LIBAVUTIL_VERSION_MAJOR),
                                  RTLD_NOW | RTLD_LOCAL);
    api->codec_handle = open_av_lib(SONAME("avcodec", LIBAVCODEC_VERSION_MAJOR),
                                   RTLD_NOW | RTLD_LOCAL);
    if (api->util_handle == NULL || api->codec_handle == NULL)
        goto fail;

    RESOLVE_SYM(api->util_handle, avutil_version);
    RESOLVE_SYM(api->util_handle, av_frame_alloc);
    RESOLVE_SYM(api->util_handle, av_frame_free);
    RESOLVE_SYM(api->util_handle, av_frame_unref);

    RESOLVE_SYM(api->codec_handle, avcodec_version);
    RESOLVE_SYM(api->codec_handle, avcodec_find_decoder_by_name);
    RESOLVE_SYM(api->codec_handle, avcodec_alloc_context3);
    RESOLVE_SYM(api->codec_handle, avcodec_open2);
    RESOLVE_SYM(api->codec_handle, avcodec_free_context);
    RESOLVE_SYM(api->codec_handle, avcodec_send_packet);
    RESOLVE_SYM(api->codec_handle, avcodec_receive_frame);
    RESOLVE_SYM(api->codec_handle, av_packet_alloc);
    RESOLVE_SYM(api->codec_handle, av_packet_free);
    RESOLVE_SYM(api->codec_handle, av_packet_unref);
    RESOLVE_SYM(api->codec_handle, av_new_packet);

    unsigned util_ver = api->avutil_version();
    unsigned codec_ver = api->avcodec_version();
    if ((util_ver >> 16u) != LIBAVUTIL_VERSION_MAJOR ||
        ((util_ver >> 8u) & 0xFFu) < LIBAVUTIL_VERSION_MINOR ||
        (codec_ver >> 16u) != LIBAVCODEC_VERSION_MAJOR ||
        ((codec_ver >> 8u) & 0xFFu) < LIBAVCODEC_VERSION_MINOR)
        goto fail;

    return 1;

fail:
    smac_av_unload(api);
    return 0;
}

static int pin_nodelete(const char *soname, void **handle)
{
    if (RTLD_NODELETE == 0)
        return 1;
    void *pinned = open_av_lib(soname, RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE);
    if (pinned == NULL)
        return 0;
    dlclose(*handle);
    *handle = pinned;
    return 1;
}

int smac_av_load_codec(smac_av_api *api)
{
    if (!load_base(api))
        return 0;

    const AVCodec *decoder = api->avcodec_find_decoder_by_name("mp3");
    if (decoder == NULL || decoder->id != AV_CODEC_ID_MP3)
        decoder = api->avcodec_find_decoder_by_name("mp3float");
    if (decoder == NULL || decoder->id != AV_CODEC_ID_MP3) {
        smac_av_unload(api);
        return 0;
    }
    if (!pin_nodelete(SONAME("avutil", LIBAVUTIL_VERSION_MAJOR), &api->util_handle) ||
        !pin_nodelete(SONAME("avcodec", LIBAVCODEC_VERSION_MAJOR), &api->codec_handle)) {
        smac_av_unload(api);
        return 0;
    }
    return 1;
}

#ifndef SMAC_HAVE_LIBAV_FORMAT_HEADERS
int smac_av_load_all(smac_av_api *api)
{
    smac_av_unload(api);
    return 0;
}
#else
int smac_av_load_all(smac_av_api *api)
{
    if (!load_base(api))
        return 0;

    RESOLVE_SYM(api->util_handle, av_malloc);
    RESOLVE_SYM(api->util_handle, av_freep);
    RESOLVE_SYM(api->codec_handle, avcodec_parameters_to_context);

    api->format_handle = open_av_lib(SONAME("avformat", LIBAVFORMAT_VERSION_MAJOR),
                                    RTLD_NOW | RTLD_LOCAL);
    if (api->format_handle == NULL)
        goto fail;

    RESOLVE_SYM(api->format_handle, avformat_version);
    RESOLVE_SYM(api->format_handle, av_find_input_format);
    RESOLVE_SYM(api->format_handle, avformat_alloc_context);
    RESOLVE_SYM(api->format_handle, avformat_open_input);
    RESOLVE_SYM(api->format_handle, avformat_close_input);
    RESOLVE_SYM(api->format_handle, av_read_frame);
#if LIBAVFORMAT_VERSION_MAJOR >= 61
    _Static_assert(
        _Generic(&avio_alloc_context,
                 AVIOContext *(*)(unsigned char *, int, int, void *,
                                  int (*)(void *, uint8_t *, int),
                                  int (*)(void *, const uint8_t *, int),
                                  int64_t (*)(void *, int64_t, int)): 1,
                 default: 0),
        "avio_alloc_context signature mismatch");
#else
    _Static_assert(
        _Generic(&avio_alloc_context,
                 AVIOContext *(*)(unsigned char *, int, int, void *,
                                  int (*)(void *, uint8_t *, int),
                                  int (*)(void *, uint8_t *, int),
                                  int64_t (*)(void *, int64_t, int)): 1,
                 default: 0),
        "avio_alloc_context signature mismatch");
#endif
    RESOLVE_SYM(api->format_handle, avio_alloc_context);
    RESOLVE_SYM(api->format_handle, avio_context_free);

    unsigned fmt_ver = api->avformat_version();
    if ((fmt_ver >> 16u) != LIBAVFORMAT_VERSION_MAJOR ||
        ((fmt_ver >> 8u) & 0xFFu) < LIBAVFORMAT_VERSION_MINOR)
        goto fail;

    const AVInputFormat *ea = api->av_find_input_format("ea");
    const AVCodec *tqi = api->avcodec_find_decoder_by_name("eatqi");
    const AVCodec *ea_aud = api->avcodec_find_decoder_by_name("adpcm_ea");
    if (ea == NULL || tqi == NULL || tqi->id != AV_CODEC_ID_TQI ||
        ea_aud == NULL || ea_aud->id != AV_CODEC_ID_ADPCM_EA)
        goto fail;

    if (!pin_nodelete(SONAME("avutil", LIBAVUTIL_VERSION_MAJOR), &api->util_handle) ||
        !pin_nodelete(SONAME("avcodec", LIBAVCODEC_VERSION_MAJOR), &api->codec_handle) ||
        !pin_nodelete(SONAME("avformat", LIBAVFORMAT_VERSION_MAJOR), &api->format_handle))
        goto fail;

    return 1;

fail:
    smac_av_unload(api);
    return 0;
}
#endif

#endif
