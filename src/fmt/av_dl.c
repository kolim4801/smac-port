/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#include "fmt/av_dl.h"
#include <string.h>

#if !defined(SMAC_HAVE_LIBAV_HEADERS)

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

#else

#include <dlfcn.h>

#define STR_INNER(x) #x
#define STR(x) STR_INNER(x)
#define SONAME(lib, major) "lib" lib ".so." STR(major)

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
    memset(api, 0, sizeof *api);
    api->util_handle = dlopen(SONAME("avutil", LIBAVUTIL_VERSION_MAJOR),
                              RTLD_NOW | RTLD_LOCAL);
    api->codec_handle = dlopen(SONAME("avcodec", LIBAVCODEC_VERSION_MAJOR),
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
    void *pinned = dlopen(soname, RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE);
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

#endif
