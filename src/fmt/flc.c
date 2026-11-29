/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/flc.h"

#include <stdlib.h>
#include <string.h>

enum {
    FLC_CHUNK_PREFIX = 0xF100u,
    FLC_CHUNK_FRAME = 0xF1FAu,
    FLC_SUB_COLOR_256 = 4u,
    FLC_SUB_DELTA_FLC = 7u,
    FLC_SUB_COLOR_64 = 11u,
    FLC_SUB_DELTA_FLI = 12u,
    FLC_SUB_BLACK = 13u,
    FLC_SUB_BYTE_RUN = 15u,
    FLC_SUB_LITERAL = 16u,
    FLC_SUB_PSTAMP = 18u
};

static uint16_t read_u16le(const uint8_t *data)
{
    return (uint16_t)((uint16_t)data[0] | ((uint16_t)data[1] << 8u));
}

static uint32_t read_u32le(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8u) |
           ((uint32_t)data[2] << 16u) | ((uint32_t)data[3] << 24u);
}

int smac_flc_open(const uint8_t *data, size_t len, smac_flc *out)
{
    if (!data || !out || len < SMAC_FLC_HEADER_BYTES ||
        len > SMAC_FLC_MAX_FILE_BYTES || read_u32le(data) != len) {
        return -1;
    }

    uint16_t magic = read_u16le(data + 4u);
    uint16_t frames = read_u16le(data + 6u);
    uint16_t width = read_u16le(data + 8u);
    uint16_t height = read_u16le(data + 10u);
    uint16_t depth = read_u16le(data + 12u);
    uint16_t flags = read_u16le(data + 14u);
    uint32_t speed = read_u32le(data + 16u);
    uint32_t oframe1 = read_u32le(data + 80u);
    uint32_t oframe2 = read_u32le(data + 84u);
    size_t fp = (size_t)width * (size_t)height;
    if (magic != SMAC_FLC_MAGIC || frames == 0u || frames > SMAC_FLC_MAX_FRAMES ||
        width == 0u || width > SMAC_FLC_MAX_DIM ||
        height == 0u || height > SMAC_FLC_MAX_DIM ||
        fp > SMAC_FLC_MAX_PIXELS || depth != 8u) {
        return -1;
    }

    smac_flc tmp = {0};
    tmp.frame_offsets = calloc((size_t)frames + 1u, sizeof(size_t));
    if (!tmp.frame_offsets) {
        return -1;
    }

    size_t off = SMAC_FLC_HEADER_BYTES;
    size_t found = 0;
    int saw_prefix = 0;
    while (off < len) {
        if (len - off < 6u) {
            goto fail;
        }
        uint32_t csize = read_u32le(data + off);
        uint16_t type = read_u16le(data + off + 4u);
        if (csize < 6u || (size_t)csize > len - off) {
            goto fail;
        }
        switch (type) {
        case FLC_CHUNK_PREFIX:
            if (csize < 16u || saw_prefix || found != 0u) {
                goto fail;
            }
            saw_prefix = 1;
            break;
        case FLC_CHUNK_FRAME: {
            if (csize < 16u || found >= (size_t)frames + 1u ||
                read_u16le(data + off + 6u) > SMAC_FLC_MAX_SUBCHUNKS) {
                goto fail;
            }
            uint16_t ow = read_u16le(data + off + 12u);
            uint16_t oh = read_u16le(data + off + 14u);
            if ((ow != 0u && ow != width) || (oh != 0u && oh != height)) {
                goto fail;
            }
            tmp.frame_offsets[found++] = off;
            break;
        }
        default:
            goto fail;
        }
        off += (size_t)csize;
    }

    if (found != (size_t)frames && found != (size_t)frames + 1u) {
        goto fail;
    }
    tmp.has_ring = found == (size_t)frames + 1u;
    if ((oframe1 != 0u && (size_t)oframe1 != tmp.frame_offsets[0]) ||
        (oframe2 != 0u && (found < 2u || (size_t)oframe2 != tmp.frame_offsets[1]))) {
        goto fail;
    }

    tmp.pixels = calloc(fp, 1u);
    if (!tmp.pixels) {
        goto fail;
    }

    tmp.data = data;
    tmp.data_len = len;
    tmp.width = width;
    tmp.height = height;
    tmp.frame_count = frames;
    tmp.flags = flags;
    tmp.speed_ms = speed;
    tmp.frame_delay_ms = speed;
    tmp.total_chunks = found;
    *out = tmp;
    return 0;

fail:
    smac_flc_close(&tmp);
    return -1;
}

void smac_flc_reset(smac_flc *flc)
{
    if (!flc) {
        return;
    }
    size_t fp = (size_t)flc->width * (size_t)flc->height;
    if (flc->pixels) {
        memset(flc->pixels, 0, fp);
    }
    memset(flc->palette, 0, sizeof(flc->palette));
    flc->next_chunk = 0u;
    flc->current_frame = 0u;
    flc->has_frame = 0;
    flc->last_subchunks = 0u;
    flc->frame_delay_ms = flc->speed_ms;
}

void smac_flc_close(smac_flc *flc)
{
    if (!flc) {
        return;
    }
    free(flc->frame_offsets);
    free(flc->pixels);
    *flc = (smac_flc){0};
}

int smac_flc_to_rgba32(const smac_flc *flc, uint8_t *out_rgba, size_t out_bytes)
{
    if (!flc || !out_rgba || !flc->has_frame || !flc->pixels) {
        return -1;
    }
    size_t fp = (size_t)flc->width * (size_t)flc->height;
    if (fp > SIZE_MAX / 4u || out_bytes < fp * 4u) {
        return -1;
    }
    for (size_t i = 0; i < fp; ++i) {
        size_t rgb = (size_t)flc->pixels[i] * 3u;
        memcpy(out_rgba + i * 4u, flc->palette + rgb, 3u);
        out_rgba[i * 4u + 3u] = 0xFFu;
    }
    return 0;
}

static int decode_color_subchunk(const uint8_t *payload, size_t plen,
                                 uint16_t type, uint8_t *palette)
{
    if (plen < 2u) {
        return -1;
    }
    uint16_t packets = read_u16le(payload);
    size_t p = 2u;
    size_t index = 0u;
    for (size_t packet = 0; packet < packets; ++packet) {
        if (plen - p < 2u) {
            return -1;
        }
        index += payload[p++];
        size_t count = payload[p++];
        if (count == 0u) {
            count = 256u;
        }
        if (index >= 256u || count > 256u - index || count * 3u > plen - p) {
            return -1;
        }
        for (size_t component = 0; component < count * 3u; ++component) {
            uint8_t value = payload[p++];
            if (type == FLC_SUB_COLOR_64) {
                if (value > 63u) {
                    return -1;
                }
                value = (uint8_t)((value << 2u) | (value >> 4u));
            }
            palette[index * 3u + component] = value;
        }
        index += count;
    }
    return (plen - p <= 1u) ? 0 : -1;
}

static int decode_black_check(size_t plen)
{
    return plen <= 1u ? 0 : -1;
}

static int literal_underreports_size(size_t plen, size_t fp, uint16_t s,
                                     uint16_t subchunks, size_t remaining)
{
    return (fp & 1u) != 0u && plen == fp - 1u &&
           (size_t)s + 1u == (size_t)subchunks &&
           remaining == 6u + fp + 1u;
}

/* payload is at pos + 6 within the frame, with pos <= csize. */
static int decode_literal(const uint8_t *payload, size_t plen, uint8_t *pixels,
                          size_t fp, uint16_t s, uint16_t subchunks,
                          size_t csize, size_t pos)
{
    if (plen != fp && plen != fp + (fp & 1u) &&
        !literal_underreports_size(plen, fp, s, subchunks, csize - pos)) {
        return -1;
    }
    if (pixels != NULL) {
        memcpy(pixels, payload, fp);
    }
    return 0;
}

static int decode_byte_run(const uint8_t *payload, size_t plen, uint8_t *pixels,
                           size_t width, size_t height)
{
    size_t p = 0u;
    for (size_t y = 0; y < height; ++y) {
        if (p == plen) {
            return -1;
        }
        ++p; /* The row packet count is ignored. */
        uint8_t *row = pixels != NULL ? pixels + y * width : NULL;
        size_t x = 0u;
        while (x < width) {
            if (plen - p <= 1u) {
                return -1;
            }
            uint8_t code = payload[p++];
            if (code == 0u) {
                return -1;
            }
            if (code < 0x80u) {
                if (code > width - x) {
                    return -1;
                }
                if (row != NULL) {
                    memset(row + x, payload[p], code);
                }
                ++p;
                x += code;
            } else {
                size_t count = 256u - code;
                if (count > width - x || count > plen - p) {
                    return -1;
                }
                if (row != NULL) {
                    memcpy(row + x, payload + p, count);
                }
                p += count;
                x += count;
            }
        }
    }
    return plen - p <= 1u ? 0 : -1;
}

static int decode_delta_flc(const uint8_t *pl, size_t plen, uint8_t *pix,
                            uint16_t w, uint16_t h)
{
    if (plen < 2u) {
        return -1;
    }
    uint16_t line_count = read_u16le(pl);
    size_t p = 2u;
    size_t stride = (size_t)w + ((size_t)w & 1u);
    uint16_t y = 0u;
    for (uint16_t li = 0u; li < line_count; ++li) {
        uint16_t packets;
        uint8_t last_byte = 0u;
        int have_last_byte = 0;
        for (;;) {
            if (plen - p < 2u) {
                return -1;
            }
            uint16_t word = read_u16le(pl + p);
            p += 2u;
            uint16_t tag = word & 0xC000u;
            if (tag == 0u) {
                packets = word;
                break;
            }
            if (tag == 0xC000u) {
                uint16_t skip = (uint16_t)(0u - word);
                if (have_last_byte || y >= h || skip >= (uint16_t)(h - y)) {
                    return -1;
                }
                y = (uint16_t)(y + skip);
            } else if (tag == 0x8000u) {
                if (have_last_byte) {
                    return -1;
                }
                last_byte = (uint8_t)(word & 0xFFu);
                have_last_byte = 1;
            } else {
                return -1;
            }
        }

        if (y >= h) {
            return -1;
        }
        uint8_t *row = pix != NULL ? pix + (size_t)y * w : NULL;
        if (row != NULL && have_last_byte) {
            row[w - 1u] = last_byte;
        }
        size_t x = 0u;
        for (uint16_t packet = 0u; packet < packets; ++packet) {
            if (plen - p < 2u) {
                return -1;
            }
            uint8_t xskip = pl[p++];
            uint8_t code = pl[p++];
            if ((size_t)xskip > stride - x) {
                return -1;
            }
            x += xskip;
            if (code == 0u) {
                continue;
            }
            if (code < 128u) {
                size_t bytes = (size_t)code * 2u;
                if (bytes > stride - x || bytes > plen - p) {
                    return -1;
                }
                size_t visible = x < (size_t)w ? (bytes <= (size_t)w - x ? bytes : (size_t)w - x) : 0u;
                if (row != NULL && visible > 0u) {
                    memcpy(row + x, pl + p, visible);
                }
                p += bytes;
                x += bytes;
            } else {
                size_t bytes = (256u - (size_t)code) * 2u;
                if (bytes > stride - x || plen - p < 2u) {
                    return -1;
                }
                uint8_t b0 = pl[p++], b1 = pl[p++];
                if (row != NULL) {
                    for (size_t off = 0u; off < bytes; off += 2u) {
                        if (x + off < (size_t)w) {
                            row[x + off] = b0;
                        }
                        if (x + off + 1u < (size_t)w) {
                            row[x + off + 1u] = b1;
                        }
                    }
                }
                x += bytes;
            }
        }
        ++y;
    }
    return plen - p <= 1u ? 0 : -1;
}

static int decode_delta_fli(const uint8_t *pl, size_t plen, uint8_t *pix,
                            uint16_t w, uint16_t h)
{
    if (plen < 4u) {
        return -1;
    }
    uint16_t start_y = read_u16le(pl);
    uint16_t lines = read_u16le(pl + 2u);
    size_t p = 4u;
    if (start_y > h || lines > (uint16_t)(h - start_y)) {
        return -1;
    }
    for (uint16_t li = 0u; li < lines; ++li) {
        if (p >= plen) {
            return -1;
        }
        uint8_t pkts = pl[p++];
        size_t x = 0u;
        uint16_t y = (uint16_t)(start_y + li);
        uint8_t *row = pix != NULL ? pix + (size_t)y * w : NULL;
        for (uint8_t packet = 0u; packet < pkts; ++packet) {
            if (plen - p < 2u) {
                return -1;
            }
            uint8_t xskip = pl[p++];
            uint8_t code = pl[p++];
            if (xskip > w - x) {
                return -1;
            }
            x += xskip;
            if (code == 0u) {
                continue;
            }
            if (code < 128u) {
                if (code > w - x || code > plen - p) {
                    return -1;
                }
                if (row != NULL) {
                    memcpy(row + x, pl + p, code);
                }
                p += code;
                x += code;
            } else {
                size_t count = 256u - (size_t)code;
                if (count > w - x || p >= plen) {
                    return -1;
                }
                if (row != NULL) {
                    memset(row + x, pl[p], count);
                }
                ++p;
                x += count;
            }
        }
    }
    return plen - p <= 1u ? 0 : -1;
}

static const uint8_t *read_frame_header(const smac_flc *flc, size_t idx,
                                        size_t *csize, uint16_t *subchunks,
                                        uint16_t *delay)
{
    size_t off = flc->frame_offsets[idx];
    if (off > flc->data_len || flc->data_len - off < 16u) {
        return NULL;
    }
    const uint8_t *frame = flc->data + off;
    *csize = read_u32le(frame);
    if (*csize < 16u || *csize > flc->data_len - off ||
        read_u16le(frame + 4u) != FLC_CHUNK_FRAME) {
        return NULL;
    }
    *subchunks = read_u16le(frame + 6u);
    uint16_t ow = read_u16le(frame + 12u);
    uint16_t oh = read_u16le(frame + 14u);
    if (*subchunks > SMAC_FLC_MAX_SUBCHUNKS ||
        (ow != 0u && ow != flc->width) || (oh != 0u && oh != flc->height)) {
        return NULL;
    }
    *delay = read_u16le(frame + 8u);
    return frame;
}

int smac_flc_next_frame(smac_flc *flc)
{
    if (!flc || !flc->data || !flc->frame_offsets || !flc->pixels ||
        flc->total_chunks == 0u || flc->width == 0u ||
        flc->height == 0u || flc->frame_count == 0u) {
        return -1;
    }

    int reset_state = !flc->has_ring && flc->next_chunk >= (size_t)flc->frame_count;
    size_t orig_idx = reset_state ? 0u : flc->next_chunk;
    if (orig_idx >= flc->total_chunks) {
        return -1;
    }

    size_t csize;
    uint16_t subchunks;
    uint16_t delay;
    const uint8_t *frame = read_frame_header(flc, orig_idx, &csize, &subchunks, &delay);
    if (!frame) {
        return -1;
    }
    uint32_t effective_delay = delay;
    if (orig_idx == (size_t)flc->frame_count) {
        size_t f0_csize;
        uint16_t f0_subchunks;
        uint16_t f0_delay;
        const uint8_t *f0_frame = read_frame_header(flc, 0u, &f0_csize, &f0_subchunks, &f0_delay);
        if (!f0_frame) {
            return -1;
        }
        if (effective_delay == 0u) {
            effective_delay = f0_delay;
        }
        if (subchunks == 0u) {
            if (csize != 16u) {
                return -1;
            }
            reset_state = 1;
            frame = f0_frame;
            csize = f0_csize;
            subchunks = f0_subchunks;
        }
    }

    size_t fp = (size_t)flc->width * (size_t)flc->height;
    size_t subchunk_offsets[SMAC_FLC_MAX_SUBCHUNKS];
    size_t pos = 16u;
    int last_overwrite = -1;
    for (uint16_t s = 0u; s < subchunks; ++s) {
        size_t remaining = csize - pos;
        if (remaining < 6u) {
            return -1;
        }
        size_t step = read_u32le(frame + pos);
        if (step < 6u || step > remaining) {
            return -1;
        }
        uint16_t stype = read_u16le(frame + pos + 4u);
        switch (stype) {
        case FLC_SUB_LITERAL:
        case FLC_SUB_BLACK:
        case FLC_SUB_BYTE_RUN:
            last_overwrite = (int)s;
            break;
        case FLC_SUB_COLOR_256:
        case FLC_SUB_COLOR_64:
        case FLC_SUB_DELTA_FLC:
        case FLC_SUB_DELTA_FLI:
        case FLC_SUB_PSTAMP:
            break;
        default:
            return -1;
        }
        if (stype == FLC_SUB_LITERAL &&
            literal_underreports_size(step - 6u, fp, s, subchunks, remaining)) {
            step = remaining;
        }
        subchunk_offsets[s] = pos;
        pos += step;
    }
    if (pos != csize) {
        return -1;
    }

    uint8_t *work = malloc(fp);
    if (!work) {
        return -1;
    }
    uint8_t next_palette[768];
    if (reset_state) {
        memset(next_palette, 0, sizeof(next_palette));
    } else {
        memcpy(next_palette, flc->palette, sizeof(next_palette));
    }
    if (last_overwrite < 0) {
        if (reset_state) {
            memset(work, 0, fp);
        } else {
            memcpy(work, flc->pixels, fp);
        }
    }

    for (uint16_t s = 0u; s < subchunks; ++s) {
        pos = subchunk_offsets[s];
        size_t plen = (size_t)read_u32le(frame + pos) - 6u;
        uint16_t stype = read_u16le(frame + pos + 4u);
        const uint8_t *pl = frame + pos + 6u;
        uint8_t *dst_pix = ((int)s >= last_overwrite) ? work : NULL;
        int result;
        switch (stype) {
        case FLC_SUB_COLOR_256:
        case FLC_SUB_COLOR_64:
            result = decode_color_subchunk(pl, plen, stype, next_palette);
            break;
        case FLC_SUB_DELTA_FLC:
            result = decode_delta_flc(pl, plen, dst_pix, flc->width, flc->height);
            break;
        case FLC_SUB_DELTA_FLI:
            result = decode_delta_fli(pl, plen, dst_pix, flc->width, flc->height);
            break;
        case FLC_SUB_BLACK:
            result = decode_black_check(plen);
            if (result == 0 && dst_pix != NULL) {
                memset(dst_pix, 0, fp);
            }
            break;
        case FLC_SUB_BYTE_RUN:
            result = decode_byte_run(pl, plen, dst_pix, flc->width, flc->height);
            break;
        case FLC_SUB_LITERAL:
            result = decode_literal(pl, plen, dst_pix, fp, s, subchunks, csize, pos);
            break;
        case FLC_SUB_PSTAMP:
            result = 0;
            break;
        default:
            goto fail;
        }
        if (result != 0) {
            goto fail;
        }
    }

    free(flc->pixels);
    flc->pixels = work;
    memcpy(flc->palette, next_palette, sizeof(next_palette));
    flc->last_subchunks = subchunks;
    flc->frame_delay_ms = effective_delay != 0u ? effective_delay : flc->speed_ms;
    flc->has_frame = 1;
    if (orig_idx < (size_t)flc->frame_count) {
        flc->current_frame = (uint16_t)orig_idx;
        flc->next_chunk = orig_idx + 1u;
    } else {
        flc->current_frame = 0u;
        flc->next_chunk = flc->frame_count > 1u ? 1u : (size_t)flc->frame_count;
    }
    return 0;

fail:
    free(work);
    return -1;
}
