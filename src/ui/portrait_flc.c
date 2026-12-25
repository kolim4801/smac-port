/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/portrait_flc.h"

#include <stdlib.h>
#include <string.h>

enum {
    PORTRAIT_FLC_MAX_BYTES = 4u * 1024u * 1024u,
    PORTRAIT_FLC_DEFAULT_DELAY_MS = 67u
};

static int portrait_pack_frame(smac_portrait_flc *p)
{
    size_t pixels = (size_t)p->w * p->h;
    unsigned char *bytes = (unsigned char *)p->rgba;
    if (smac_flc_to_rgba32(&p->flc, bytes, pixels * sizeof *p->rgba) != 0)
        return -1;

    /* Pack the decoder's RGBA byte stream in place for the sprite renderer. */
    for (size_t i = 0; i < pixels; ++i) {
        const unsigned char *px = bytes + i * 4u;
        p->rgba[i] = ((uint32_t)px[0] << 24u) | ((uint32_t)px[1] << 16u) |
                     ((uint32_t)px[2] << 8u) | 0xFFu;
    }
    return 0;
}

void smac_portrait_flc_init(smac_portrait_flc *p)
{
    if (p) *p = (smac_portrait_flc){0};
}

void smac_portrait_flc_close(smac_portrait_flc *p)
{
    if (!p) return;
    smac_flc_close(&p->flc);
    free(p->raw);
    free(p->rgba);
    smac_portrait_flc_init(p);
}

int smac_portrait_flc_open_vfs(smac_portrait_flc *p, const smac_vfs *vfs, const char *stem)
{
    if (!p || !stem || !*stem) return -1;

    char path[sizeof p->stem + sizeof ".flc" - 1u];
    size_t stem_len = 0;
    while (stem_len < sizeof p->stem && stem[stem_len]) {
        char ch = stem[stem_len];
        path[stem_len++] = (ch >= 'A' && ch <= 'Z') ? (char)(ch + ('a' - 'A')) : ch;
    }
    if (stem_len == sizeof p->stem) return -1;
    path[stem_len] = '\0';
    if (p->active && strcmp(p->stem, path) == 0) return 0;
    if (!vfs) return -1;
    memcpy(path + stem_len, ".flc", sizeof ".flc");

    smac_portrait_flc_close(p);
    if (smac_vfs_read_file(vfs, path, PORTRAIT_FLC_MAX_BYTES, &p->raw, &p->raw_len) != 0 ||
        smac_flc_open(p->raw, p->raw_len, &p->flc) != 0)
        goto fail;

    p->w = p->flc.width;
    p->h = p->flc.height;
    if (p->w == 0u || p->h == 0u || p->w > SMAC_FLC_MAX_DIM || p->h > SMAC_FLC_MAX_DIM ||
        p->w > SIZE_MAX / sizeof *p->rgba / p->h)
        goto fail;
    p->rgba = malloc((size_t)p->w * p->h * sizeof *p->rgba);
    if (!p->rgba || smac_flc_next_frame(&p->flc) != 0 || portrait_pack_frame(p) != 0)
        goto fail;

    memcpy(p->stem, path, stem_len);
    p->active = 1u;
    return 0;

fail:
    smac_portrait_flc_close(p);
    return -1;
}

int smac_portrait_flc_step(smac_portrait_flc *p, uint32_t dt_ms)
{
    if (!p || !p->active) return 0;

    uint32_t delay = p->flc.frame_delay_ms;
    if (delay == 0u) delay = PORTRAIT_FLC_DEFAULT_DELAY_MS;
    uint64_t elapsed = (uint64_t)p->accum_ms + dt_ms;
    if (elapsed < delay) {
        p->accum_ms = (uint32_t)elapsed;
        return 0;
    }
    elapsed -= delay;
    p->accum_ms = elapsed > UINT32_MAX ? UINT32_MAX : (uint32_t)elapsed;

    int at_end = p->flc.next_chunk >= p->flc.frame_count;
    int result = smac_flc_next_frame(&p->flc);
    if (result != 0 && at_end) {
        smac_flc_reset(&p->flc);
        result = smac_flc_next_frame(&p->flc);
    }
    if (result != 0 || portrait_pack_frame(p) != 0) {
        smac_portrait_flc_close(p);
        return 0;
    }
    return 1;
}

int smac_portrait_flc_sprite(const smac_portrait_flc *p, smac_iso_sprite *out)
{
    if (!out) return 0;
    *out = (smac_iso_sprite){0};
    if (!p || !p->active) return 0;
    *out = (smac_iso_sprite){.rgba = p->rgba, .w = p->w, .h = p->h};
    return 1;
}
