/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/flc.h"
#include "fmt/fmt.h"
#include "fmt/txt.h"
#include "vfs/vfs.h"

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
    PREFIX = 0xF100, FRAME = 0xF1FA,
    COLOR_256 = 4, DELTA_FLC = 7, COLOR_64 = 11, DELTA_FLI = 12,
    BLACK = 13, BYTE_RUN = 15, LITERAL = 16, PSTAMP = 18,
    WIDTH = 5, HEIGHT = 3, PIXELS = WIDTH * HEIGHT,
    HEADER = SMAC_FLC_HEADER_BYTES, FRAME_HEADER = 16, SUB_HEADER = 6
};

static void put_u16(uint8_t *dst, uint16_t value)
{
    dst[0] = (uint8_t)value;
    dst[1] = (uint8_t)(value >> 8);
}

static void put_u32(uint8_t *dst, uint32_t value)
{
    put_u16(dst, (uint16_t)value);
    put_u16(dst + 2, (uint16_t)(value >> 16));
}

static void file_header(uint8_t *buf, size_t len, uint16_t frames,
                        size_t first, size_t second)
{
    memset(buf, 0, HEADER);
    put_u32(buf, (uint32_t)len);
    put_u16(buf + 4, SMAC_FLC_MAGIC);
    put_u16(buf + 6, frames);
    put_u16(buf + 8, WIDTH);
    put_u16(buf + 10, HEIGHT);
    put_u16(buf + 12, 8);
    put_u16(buf + 14, 3);
    put_u32(buf + 16, 50);
    put_u32(buf + 80, (uint32_t)first);
    put_u32(buf + 84, (uint32_t)second);
}

static size_t frame_header(uint8_t *dst, uint16_t type, uint16_t chunks,
                           uint16_t delay, size_t payload_len)
{
    memset(dst, 0, FRAME_HEADER);
    put_u32(dst, (uint32_t)(FRAME_HEADER + payload_len));
    put_u16(dst + 4, type);
    put_u16(dst + 6, chunks);
    put_u16(dst + 8, delay);
    return FRAME_HEADER + payload_len;
}

static size_t subchunk(uint8_t *dst, uint16_t type, const uint8_t *payload,
                       size_t payload_len)
{
    put_u32(dst, (uint32_t)(SUB_HEADER + payload_len));
    put_u16(dst + 4, type);
    if (payload_len != 0u)
        memcpy(dst + SUB_HEADER, payload, payload_len);
    return SUB_HEADER + payload_len;
}

static size_t make_keyframe(uint8_t *dst, int stamp)
{
    static const uint8_t rgb[] = {1, 0, 1, 3, 10, 20, 30, 40, 50, 60, 70, 80, 90};
    static const uint8_t runs[] = {
        1, 5, 1,
        1, 5, 2,
        1, 5, 3
    };
    size_t end = FRAME_HEADER;

    if (stamp)
        end += subchunk(dst + end, PSTAMP, NULL, 0);
    end += subchunk(dst + end, COLOR_256, rgb, sizeof rgb);
    end += subchunk(dst + end, BYTE_RUN, runs, sizeof runs);
    return frame_header(dst, FRAME, (uint16_t)(2 + stamp), 0, end - FRAME_HEADER);
}

static int test_flc_round_trip(void)
{
    static const uint8_t initial[] = {
        1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3
    };
    static const uint8_t colors[] = {10, 20, 30, 40, 50, 60, 70, 80, 90};
    static const uint8_t colors64[] = {1, 0, 1, 1, 63, 32, 17};
    static const uint8_t ss2[] = {
        2, 0,             /* Two encoded lines. */
        0xff, 0xff,       /* Skip one line. */
        9, 0x80,          /* Set the last byte of the second line. */
        2, 0, 1, 0, 0, 1, 4, 5,
        2, 0, 0, 0xfe, 6, 7, 0, 1, 8, 0x55
    };
    static const uint8_t delta_pixels[] = {
        1, 1, 1, 1, 1,
        2, 4, 5, 2, 9,
        6, 7, 6, 7, 8
    };
    static const uint8_t black_delta_pixels[] = {
        0, 0, 0, 0, 0,
        0, 4, 5, 0, 9,
        6, 7, 6, 7, 8
    };
    static const uint8_t zero_lines[] = {0, 0};
    static const uint8_t replacement_color[] = {1, 0, 1, 1, 91, 92, 93};
    static const uint8_t literal[] = {
        15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0
    };
    static const uint8_t lc[] = {1, 0, 1, 0, 2, 1, 2, 8, 9, 0, 0xfe, 7};
    static const uint8_t lc_pixels[] = {
        1, 1, 1, 1, 1, 2, 8, 9, 7, 7, 3, 3, 3, 3, 3
    };
    uint8_t buf[512];
    uint8_t palette[768];
    uint8_t second_palette[sizeof palette];
    uint8_t rgba[4 * PIXELS];
    uint8_t expected_rgba[sizeof rgba];
    uint8_t unopened[sizeof(smac_flc)];
    smac_flc flc = {0};
    size_t first = HEADER + frame_header(buf + HEADER, PREFIX, 0, 0, 0);
    size_t second = first + make_keyframe(buf + first, 1);
    size_t pos = second + FRAME_HEADER;
    size_t delta, third, ring, len;
    int result = 1;

    put_u16(buf + first + 8u, 25u);
    pos += subchunk(buf + pos, COLOR_64, colors64, sizeof colors64);
    delta = pos;
    pos += subchunk(buf + pos, DELTA_FLC, ss2, sizeof ss2);
    frame_header(buf + second, FRAME, 2, 35, pos - second - FRAME_HEADER);
    third = pos;
    pos += FRAME_HEADER;
    pos += subchunk(buf + pos, BLACK, NULL, 0);
    pos += subchunk(buf + pos, LITERAL, literal, sizeof literal);
    put_u32(buf + pos - sizeof literal - SUB_HEADER, SUB_HEADER + PIXELS - 1u);
    frame_header(buf + third, FRAME, 2, 0, pos - third - FRAME_HEADER);
    ring = pos;
    len = ring + make_keyframe(buf + ring, 0);
    file_header(buf, len, 3, first, second);

    memcpy(unopened, &flc, sizeof flc);
    put_u32(buf + 84, (uint32_t)(second + 1u));
    CHECK(smac_flc_open(buf, len, &flc) != 0);
    CHECK(memcmp(unopened, &flc, sizeof flc) == 0);
    put_u32(buf + 84, (uint32_t)second);
    CHECK(smac_flc_open(buf, len, &flc) == 0);
    CHECK(flc.width == WIDTH && flc.height == HEIGHT && flc.speed_ms == 50u);
    CHECK(flc.frame_count == 3u && flc.total_chunks == 4u && flc.has_ring == 1);
    CHECK(flc.frame_offsets[0] == first && flc.frame_offsets[1] == second);
    CHECK(!flc.has_frame && smac_flc_to_rgba32(&flc, rgba, sizeof rgba) != 0);
    CHECK(smac_flc_next_frame(&flc) == 0);
    CHECK(flc.has_frame && flc.current_frame == 0u && flc.frame_delay_ms == 25u);
    CHECK(flc.last_subchunks == 3u && memcmp(flc.pixels, initial, PIXELS) == 0);
    CHECK(memcmp(flc.palette + 3, colors, sizeof colors) == 0);
    memcpy(palette, flc.palette, sizeof palette);
    for (size_t i = 0; i < PIXELS; ++i) {
        memcpy(expected_rgba + 4u * i, colors + 3u * (initial[i] - 1u), 3u);
        expected_rgba[4u * i + 3u] = 255u;
    }
    CHECK(smac_flc_to_rgba32(&flc, rgba, sizeof rgba) == 0);
    CHECK(memcmp(rgba, expected_rgba, sizeof rgba) == 0);

    /* Fail on the last packet after the palette and earlier pixels were updated. */
    buf[delta + SUB_HEADER + sizeof ss2 - 3u] = 2;
    smac_flc before = flc;
    /* Preserve padding bytes for the whole-object comparison. */
    memcpy(&before, &flc, sizeof before);
    CHECK(smac_flc_next_frame(&flc) != 0);
    CHECK(memcmp(&before, &flc, sizeof flc) == 0);
    CHECK(memcmp(flc.pixels, initial, PIXELS) == 0);
    CHECK(memcmp(flc.palette, palette, sizeof palette) == 0);
    buf[delta + SUB_HEADER + sizeof ss2 - 3u] = 1;

    CHECK(smac_flc_next_frame(&flc) == 0);
    CHECK(flc.current_frame == 1u && flc.frame_delay_ms == 35u);
    CHECK(memcmp(flc.pixels, delta_pixels, PIXELS) == 0);
    for (size_t i = 0; i < 3u; ++i) {
        unsigned value = colors64[4u + i];
        CHECK(flc.palette[3u + i] == ((value << 2) | (value >> 4)));
    }
    CHECK(smac_flc_next_frame(&flc) == 0);
    CHECK(flc.current_frame == 2u && memcmp(flc.pixels, literal, PIXELS) == 0);
    CHECK(flc.frame_delay_ms == 50u);
    CHECK(smac_flc_next_frame(&flc) == 0);
    CHECK(flc.current_frame == 0u && memcmp(flc.pixels, initial, PIXELS) == 0);
    CHECK(flc.frame_delay_ms == 25u);
    CHECK(memcmp(flc.palette, palette, sizeof palette) == 0);
    smac_flc_reset(&flc);
    CHECK(!flc.has_frame && smac_flc_to_rgba32(&flc, rgba, sizeof rgba) != 0);
    CHECK(smac_flc_next_frame(&flc) == 0 && flc.current_frame == 0u);
    CHECK(memcmp(flc.pixels, initial, PIXELS) == 0);
    CHECK(memcmp(flc.palette, palette, sizeof palette) == 0);
    smac_flc_close(&flc);

    first = HEADER;
    second = first + make_keyframe(buf + first, 0);
    pos = second + FRAME_HEADER;
    pos += subchunk(buf + pos, DELTA_FLI, lc, sizeof lc);
    frame_header(buf + second, FRAME, 1, 0, pos - second - FRAME_HEADER);
    file_header(buf, pos, 2, first, second);
    CHECK(smac_flc_open(buf, pos, &flc) == 0);
    CHECK(flc.has_ring == 0 && flc.total_chunks == 2u);
    CHECK(smac_flc_next_frame(&flc) == 0 && flc.current_frame == 0u);
    CHECK(smac_flc_next_frame(&flc) == 0 && flc.current_frame == 1u);
    CHECK(memcmp(flc.pixels, lc_pixels, PIXELS) == 0);
    CHECK(smac_flc_next_frame(&flc) == 0 && flc.current_frame == 0u);
    CHECK(memcmp(flc.pixels, initial, PIXELS) == 0);
    smac_flc_close(&flc);

    pos += subchunk(buf + pos, COLOR_64, colors64, sizeof colors64);
    frame_header(buf + second, FRAME, 2, 0, pos - second - FRAME_HEADER);
    len = pos + frame_header(buf + pos, FRAME, 0, 0, 0);
    file_header(buf, len, 2, first, second);
    CHECK(smac_flc_open(buf, len, &flc) == 0);
    CHECK(flc.frame_count == 2u && flc.has_ring == 1);
    CHECK(smac_flc_next_frame(&flc) == 0 && flc.current_frame == 0u);
    CHECK(memcmp(flc.pixels, initial, PIXELS) == 0);
    CHECK(memcmp(flc.palette, palette, sizeof palette) == 0);
    CHECK(smac_flc_next_frame(&flc) == 0 && flc.current_frame == 1u);
    CHECK(memcmp(flc.pixels, lc_pixels, PIXELS) == 0);
    CHECK(memcmp(flc.palette, palette, sizeof palette) != 0);
    memcpy(second_palette, flc.palette, sizeof second_palette);
    CHECK(smac_flc_next_frame(&flc) == 0 && flc.current_frame == 0u);
    CHECK(memcmp(flc.pixels, initial, PIXELS) == 0);
    CHECK(memcmp(flc.palette, palette, sizeof palette) == 0);
    CHECK(smac_flc_next_frame(&flc) == 0 && flc.current_frame == 1u);
    CHECK(memcmp(flc.pixels, lc_pixels, PIXELS) == 0);
    CHECK(memcmp(flc.palette, second_palette, sizeof second_palette) == 0);
    smac_flc_close(&flc);

    pos = second + FRAME_HEADER;
    pos += subchunk(buf + pos, COLOR_256, replacement_color,
                    sizeof replacement_color);
    pos += subchunk(buf + pos, BLACK, NULL, 0);
    pos += subchunk(buf + pos, DELTA_FLC, zero_lines, sizeof zero_lines);
    pos += subchunk(buf + pos, BLACK, NULL, 0);
    pos += subchunk(buf + pos, DELTA_FLC, ss2, sizeof ss2);
    frame_header(buf + second, FRAME, 5, 0, pos - second - FRAME_HEADER);
    file_header(buf, pos, 2, first, second);
    memcpy(second_palette, palette, sizeof second_palette);
    memcpy(second_palette + 3u, replacement_color + 4u, 3u);
    CHECK(smac_flc_open(buf, pos, &flc) == 0);
    CHECK(smac_flc_next_frame(&flc) == 0 && flc.current_frame == 0u);
    CHECK(smac_flc_next_frame(&flc) == 0 && flc.current_frame == 1u);
    CHECK(flc.last_subchunks == 5u);
    CHECK(memcmp(flc.pixels, black_delta_pixels, PIXELS) == 0);
    CHECK(memcmp(flc.palette, second_palette, sizeof second_palette) == 0);
    result = 0;

cleanup:
    smac_flc_close(&flc);
    return result;
}

static int test_flc_invalid(void)
{
    static const struct {
        size_t offset;
        uint16_t value;
    } invalid_headers[] = {
        {0, 1},                    /* File size. */
        {4, 0xAF11},               /* Magic. */
        {6, 0},                    /* Frame count. */
        {8, 0}, {10, 0},           /* Dimensions. */
        {12, 16},                  /* Depth. */
        {80, HEADER + 1},          /* First frame offset. */
        {84, HEADER + 1},          /* Second frame offset. */
        {HEADER + 4, 0xFFFF},      /* Unknown top-level chunk. */
        {HEADER + 12, WIDTH + 1},  /* Frame width override. */
        {HEADER + 14, HEIGHT + 1}  /* Frame height override. */
    };
    static const struct {
        uint16_t type;
        size_t len;
        uint8_t payload[PIXELS];
    } invalid_subchunks[] = {
        {DELTA_FLC, 4, {1, 0, 0, 0x40}},
        {DELTA_FLC, 6, {1, 0, 0xfc, 0xff, 0, 0}},
        {DELTA_FLC, 8, {1, 0, 9, 0x80, 0xff, 0xff, 0, 0}},
        {DELTA_FLC, 8, {1, 0, 9, 0x80, 8, 0x80, 0, 0}},
        {DELTA_FLC, 8, {1, 0, 1, 0, 5, 1, 1, 2}},
        {BYTE_RUN, 3, {1, 0, 1}},
        {BYTE_RUN, 3, {1, 6, 1}},
        {BYTE_RUN, 11, {1, 5, 1, 1, 5, 2, 1, 5, 3, 0, 0}},
        {LITERAL, PIXELS - 1u, {0}},
        {COLOR_64, 7, {1, 0, 0, 1, 64, 0, 0}},
        {0xFFFF, 0, {0}}
    };
    uint8_t buf[512];
    uint8_t rgba[4 * PIXELS];
    uint8_t *oversized = NULL;
    smac_flc flc = {0};
    const size_t second = HEADER + FRAME_HEADER;
    size_t len = second + FRAME_HEADER;
    size_t payload;
    int result = 1;

    _Static_assert(sizeof buf >= HEADER + 2u * FRAME_HEADER +
                   (SMAC_FLC_MAX_SUBCHUNKS + 1u) * SUB_HEADER,
                   "invalid FLC buffer too small");

    frame_header(buf + HEADER, FRAME, 0, 0, 0);
    frame_header(buf + second, FRAME, 0, 0, 0);
    file_header(buf, len, 2, HEADER, second);
    CHECK(smac_flc_open(NULL, len, &flc) != 0);
    CHECK(smac_flc_open(buf, len, NULL) != 0);
    CHECK(smac_flc_open(buf, HEADER - 1u, &flc) != 0);
    CHECK(smac_flc_next_frame(NULL) != 0);
    CHECK(smac_flc_next_frame(&flc) != 0);
    CHECK(smac_flc_to_rgba32(NULL, rgba, sizeof rgba) != 0);
    smac_flc_reset(NULL);
    smac_flc_close(NULL);

    for (size_t i = 0; i < sizeof invalid_headers / sizeof invalid_headers[0]; ++i) {
        size_t offset = invalid_headers[i].offset;
        uint8_t original[2];

        memcpy(original, buf + offset, sizeof original);
        put_u16(buf + offset, invalid_headers[i].value);
        CHECK(smac_flc_open(buf, len, &flc) != 0);
        memcpy(buf + offset, original, sizeof original);
    }
    put_u16(buf + 8, 2049);
    put_u16(buf + 10, 1);
    CHECK(smac_flc_open(buf, len, &flc) != 0);

    oversized = calloc(SMAC_FLC_MAX_FILE_BYTES + 1u, 1u);
    CHECK(oversized != NULL);
    file_header(oversized, SMAC_FLC_MAX_FILE_BYTES + 1u, 1, HEADER, 0);
    frame_header(oversized + HEADER, FRAME, 0, 0,
                 SMAC_FLC_MAX_FILE_BYTES + 1u - HEADER - FRAME_HEADER);
    CHECK(smac_flc_open(oversized, SMAC_FLC_MAX_FILE_BYTES + 1u, &flc) != 0);

    frame_header(buf + second, PREFIX, 0, 0, 0);
    file_header(buf, len, 1, 0, 0);
    CHECK(smac_flc_open(buf, len, &flc) != 0);
    frame_header(buf + HEADER, PREFIX, 0, 0, 0);
    len += frame_header(buf + len, FRAME, 0, 0, 0);
    file_header(buf, len, 1, 0, 0);
    CHECK(smac_flc_open(buf, len, &flc) != 0);

    for (size_t i = 0; i < sizeof invalid_subchunks / sizeof invalid_subchunks[0]; ++i) {
        payload = subchunk(buf + second, invalid_subchunks[i].type,
                           invalid_subchunks[i].payload, invalid_subchunks[i].len);
        len = HEADER + frame_header(buf + HEADER, FRAME, 1, 0, payload);
        file_header(buf, len, 1, HEADER, 0);
        CHECK(smac_flc_open(buf, len, &flc) == 0);
        CHECK(smac_flc_next_frame(&flc) != 0);
        smac_flc_close(&flc);
    }

    {
        static const uint8_t missing_pad[PIXELS - 1u] = {0};

        payload = subchunk(buf + second, LITERAL, missing_pad, PIXELS - 1u);
        buf[second + payload] = 0u;
        payload += 1u;
        len = HEADER + frame_header(buf + HEADER, FRAME, 1, 0, payload);
        file_header(buf, len, 1, HEADER, 0);
        CHECK(smac_flc_open(buf, len, &flc) == 0);
        CHECK(smac_flc_next_frame(&flc) != 0);
        smac_flc_close(&flc);
    }

    {
        static const uint8_t padded[PIXELS + 1u] = {0};

        payload = subchunk(buf + second, LITERAL, padded, PIXELS - 1u);
        payload += subchunk(buf + second + payload, BLACK, NULL, 0);
        memcpy(buf + second + payload, padded, 2u);
        payload += 2u;
        len = HEADER + frame_header(buf + HEADER, FRAME, 2, 0, payload);
        file_header(buf, len, 1, HEADER, 0);
        CHECK(smac_flc_open(buf, len, &flc) == 0);
        CHECK(smac_flc_next_frame(&flc) != 0);
        smac_flc_close(&flc);
    }

    payload = 0;
    for (size_t i = 0; i < SMAC_FLC_MAX_SUBCHUNKS + 1u; ++i)
        payload += subchunk(buf + HEADER + FRAME_HEADER + payload, BLACK, NULL, 0);
    len = HEADER + frame_header(buf + HEADER, FRAME,
                                SMAC_FLC_MAX_SUBCHUNKS + 1u, 0, payload);
    CHECK(len <= sizeof buf);
    file_header(buf, len, 1, HEADER, 0);
    CHECK(smac_flc_open(buf, len, &flc) != 0);

    len = HEADER + make_keyframe(buf + HEADER, 0);
    file_header(buf, len, 1, HEADER, 0);
    CHECK(smac_flc_open(buf, len, &flc) == 0);
    CHECK(smac_flc_next_frame(&flc) == 0);
    CHECK(smac_flc_to_rgba32(&flc, NULL, sizeof rgba) != 0);
    CHECK(smac_flc_to_rgba32(&flc, rgba, sizeof rgba - 1u) != 0);
    result = 0;

cleanup:
    smac_flc_close(&flc);
    free(oversized);
    return result;
}

typedef struct oracle_flc {
    size_t w, h, frames;
    uint32_t speed;
    const uint8_t *data;
    size_t len;
    size_t *chunk_offs;
    uint8_t *pixels;
    uint8_t palette[768];
    uint32_t delay_ms;
} oracle_flc;

static uint16_t read_u16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read_u32(const uint8_t *p)
{
    return read_u16(p) | ((uint32_t)read_u16(p + 2) << 16);
}

static void oracle_flc_free(oracle_flc *ora)
{
    free(ora->pixels);
    free(ora->chunk_offs);
    *ora = (oracle_flc){0};
}

static int oracle_flc_init(oracle_flc *ora, const uint8_t *data, size_t len)
{
    size_t count = 0;

    if (len < 128u || read_u32(data) != len ||
        read_u16(data + 4) != 0xAF12u || read_u16(data + 12) != 8u)
        return -1;
    ora->frames = read_u16(data + 6);
    ora->w = read_u16(data + 8);
    ora->h = read_u16(data + 10);
    ora->speed = read_u32(data + 16);
    ora->data = data;
    ora->len = len;
    if (!ora->frames || !ora->w || !ora->h || ora->h > SIZE_MAX / ora->w)
        return -1;
    ora->chunk_offs = calloc(ora->frames + 1u, sizeof *ora->chunk_offs);
    if (!ora->chunk_offs)
        return -1;
    for (size_t off = 128u; off < ora->len;) {
        if (ora->len - off < FRAME_HEADER)
            return -1;
        size_t bytes = read_u32(data + off);
        uint16_t type = read_u16(data + off + 4);

        if (bytes < FRAME_HEADER || bytes > ora->len - off)
            return -1;
        if (type == FRAME && count <= ora->frames)
            ora->chunk_offs[count++] = off;
        else if (type != PREFIX || off != 128u)
            return -1;
        off += bytes;
    }
    if (count != ora->frames + 1u)
        return -1;
    ora->pixels = calloc(ora->w * ora->h, 1u);
    return ora->pixels ? 0 : -1;
}

static int oracle_color(oracle_flc *ora, const uint8_t *p, size_t len)
{
    if (len < 2u)
        return -1;
    unsigned packets = read_u16(p);
    size_t off = 2u, color = 0;

    for (unsigned i = 0; i < packets; ++i) {
        if (len - off < 2u)
            return -1;
        color += p[off++];
        size_t count = p[off++];
        if (count == 0u)
            count = 256u;
        if (color + count > 256u || len - off < 3u * count)
            return -1;
        memcpy(ora->palette + 3u * color, p + off, 3u * count);
        off += 3u * count;
        color += count;
    }
    return 0;
}

static int oracle_delta(oracle_flc *ora, const uint8_t *p, size_t len)
{
    size_t off = 2u, y = 0;
    const size_t stride = ora->w + (ora->w & 1u);

    if (len < 2u)
        return -1;
    for (unsigned lines = read_u16(p); lines != 0u; --lines, ++y) {
        unsigned op;
        int last = -1;

        for (;;) {
            if (len - off < 2u)
                return -1;
            op = read_u16(p + off);
            off += 2u;
            if ((op & 0xC000u) == 0u)
                break;
            if ((op & 0xC000u) == 0xC000u && last < 0)
                y += 0x10000u - op;
            else if ((op & 0xC000u) == 0x8000u && last < 0)
                last = (int)(op & 0xFFu);
            else
                return -1;
            if (y >= ora->h)
                return -1;
        }
        if (y >= ora->h)
            return -1;
        uint8_t *row = ora->pixels + y * ora->w;
        size_t x = 0;

        if (last >= 0)
            row[ora->w - 1u] = (uint8_t)last;
        for (unsigned packet = 0; packet < op; ++packet) {
            if (len - off < 2u)
                return -1;
            x += p[off++];
            unsigned code = p[off++];
            size_t span = 2u * (code < 128u ? code : 256u - code);
            size_t bytes = code < 128u ? span : 2u;

            if (x > stride || span > stride - x || bytes > len - off)
                return -1;
            for (size_t b = 0; b < span && x + b < ora->w; ++b)
                row[x + b] = p[off + (code < 128u ? b : b % 2u)];
            off += bytes;
            x += span;
        }
    }
    return 0;
}

static int oracle_byte_run(oracle_flc *ora, const uint8_t *p, size_t len)
{
    size_t off = 0;

    for (size_t y = 0; y < ora->h; ++y) {
        uint8_t *row = ora->pixels + y * ora->w;
        if (off == len)
            return -1;
        ++off; /* The packet-count byte is obsolete. */
        for (size_t x = 0; x < ora->w;) {
            if (off == len)
                return -1;
            unsigned code = p[off++];
            size_t span = code < 128u ? code : 256u - code;
            size_t bytes = code < 128u ? 1u : span;

            if (!span || span > ora->w - x || bytes > len - off)
                return -1;
            if (code < 128u)
                memset(row + x, p[off], span);
            else
                memcpy(row + x, p + off, span);
            off += bytes;
            x += span;
        }
    }
    return 0;
}

static int oracle_flc_step(oracle_flc *ora, size_t chunk)
{
    if (chunk > ora->frames)
        return -1;
    const uint8_t *first = ora->data + ora->chunk_offs[0];
    const uint8_t *frame = ora->data + ora->chunk_offs[chunk];
    size_t fp = ora->w * ora->h;
    size_t len = read_u32(frame);
    unsigned count = read_u16(frame + 6);

    ora->delay_ms = read_u16(frame + 8);
    if (chunk == ora->frames && count == 0u && len == FRAME_HEADER) {
        memset(ora->pixels, 0, fp);
        memset(ora->palette, 0, sizeof ora->palette);
        frame = first;
        len = read_u32(frame);
        count = read_u16(frame + 6);
    }
    if (ora->delay_ms == 0u && chunk == ora->frames)
        ora->delay_ms = read_u16(first + 8);
    if (ora->delay_ms == 0u)
        ora->delay_ms = ora->speed;

    size_t off = FRAME_HEADER;
    for (unsigned i = 0; i < count; ++i) {
        if (len - off < SUB_HEADER)
            return -1;
        size_t bytes = read_u32(frame + off);
        uint16_t type = read_u16(frame + off + 4);
        const uint8_t *payload = frame + off + SUB_HEADER;

        if (bytes < SUB_HEADER || bytes > len - off)
            return -1;
        off += bytes;
        size_t plen = bytes - SUB_HEADER;
        switch (type) {
        case COLOR_256:
            if (oracle_color(ora, payload, plen) != 0)
                return -1;
            break;
        case DELTA_FLC:
            if (oracle_delta(ora, payload, plen) != 0)
                return -1;
            break;
        case BYTE_RUN:
            if (oracle_byte_run(ora, payload, plen) != 0)
                return -1;
            break;
        case LITERAL:
            /* The final odd-sized payload can understate its length. */
            if ((fp & 1u) && plen == fp - 1u &&
                i + 1u == count && len - off == 2u) {
                off += 2u;
            } else if (plen != fp && (!(fp & 1u) || plen != fp + 1u)) {
                return -1;
            }
            memcpy(ora->pixels, payload, fp);
            break;
        case PSTAMP:
            break;
        default:
            return -1;
        }
    }
    return off == len ? 0 : -1;
}

static int test_flc_owner(void)
{
    const char *root = getenv("SMAC_OWNER_DIR");
    const char *path = NULL;
    smac_vfs *vfs = NULL;
    smac_flc flc = {0};
    oracle_flc ora = {0};
    uint8_t *data = NULL;
    uint8_t *rgba = NULL;
    uint8_t *first_pixels = NULL;
    uint8_t first_palette[768];
    size_t total = 0, total_frames = 0, total_chunks = 0;
    size_t ring_matched = 0;
    int result = 1;

    if (root == NULL || *root == '\0')
        return 0;

    CHECK(strcmp(smac_fmt_component(), "fmt") == 0);
    vfs = smac_vfs_open(root, NULL);
    CHECK(vfs != NULL);
    for (size_t i = 0; i < smac_vfs_count(vfs); ++i) {
        size_t len, path_len, pixel_count;

        path = smac_vfs_entry_path(vfs, i);
        CHECK(path != NULL);
        path_len = strlen(path);
        if (!(strchr(path, '/') == NULL && path_len >= 4u &&
              smac_txt_ieq(path + path_len - 4u, ".flc")))
            continue;

        CHECK(smac_vfs_read_file(vfs, path, SMAC_FLC_MAX_FILE_BYTES, &data, &len) == 0);
        CHECK(oracle_flc_init(&ora, data, len) == 0);
        CHECK(smac_flc_open(data, len, &flc) == 0);
        CHECK(flc.width == ora.w && flc.height == ora.h);
        CHECK(flc.frame_count == ora.frames && flc.speed_ms == ora.speed);
        CHECK(flc.has_ring == 1 && flc.total_chunks == ora.frames + 1u);
        pixel_count = ora.w * ora.h;
        rgba = malloc(4u * pixel_count);
        first_pixels = malloc(pixel_count);
        CHECK(rgba != NULL && first_pixels != NULL);

        for (size_t frame = 0; frame < ora.frames; ++frame) {
            CHECK(oracle_flc_step(&ora, frame) == 0);
            CHECK(smac_flc_next_frame(&flc) == 0);
            CHECK(flc.current_frame == frame);
            CHECK(flc.frame_delay_ms == ora.delay_ms);
            CHECK(memcmp(flc.pixels, ora.pixels, pixel_count) == 0);
            CHECK(memcmp(flc.palette, ora.palette, 768u) == 0);
            if (frame == 0u) {
                CHECK(smac_flc_to_rgba32(&flc, rgba, 4u * pixel_count) == 0);
                for (size_t p = 0; p < pixel_count; ++p) {
                    CHECK(memcmp(rgba + 4u * p,
                                 ora.palette + 3u * ora.pixels[p], 3u) == 0);
                    CHECK(rgba[4u * p + 3u] == 255u);
                }
                memcpy(first_pixels, ora.pixels, pixel_count);
                memcpy(first_palette, ora.palette, sizeof first_palette);
            }
        }
        CHECK(oracle_flc_step(&ora, ora.frames) == 0);
        CHECK(smac_flc_next_frame(&flc) == 0 && flc.current_frame == 0u);
        CHECK(flc.frame_delay_ms == ora.delay_ms);
        CHECK(memcmp(flc.pixels, ora.pixels, pixel_count) == 0);
        CHECK(memcmp(flc.palette, ora.palette, 768u) == 0);
        CHECK(memcmp(flc.pixels, first_pixels, pixel_count) == 0);
        CHECK(memcmp(flc.palette, first_palette, sizeof first_palette) == 0);
        ++ring_matched;
        for (size_t frame = 1; frame < ora.frames; ++frame) {
            CHECK(oracle_flc_step(&ora, frame) == 0);
            CHECK(smac_flc_next_frame(&flc) == 0);
            CHECK(flc.current_frame == frame);
            CHECK(flc.frame_delay_ms == ora.delay_ms);
            CHECK(memcmp(flc.pixels, ora.pixels, pixel_count) == 0);
            CHECK(memcmp(flc.palette, ora.palette, 768u) == 0);
        }
        ++total;
        total_frames += flc.frame_count;
        total_chunks += flc.total_chunks;
        oracle_flc_free(&ora);
        smac_flc_close(&flc);
        free(first_pixels);
        first_pixels = NULL;
        free(rgba);
        rgba = NULL;
        free(data);
        data = NULL;
    }
    path = NULL;
    CHECK(total == 37u);
    CHECK(total_frames == 1173u);
    CHECK(total_chunks == 1210u);
    CHECK(ring_matched == 37u);
    result = 0;

cleanup:
    if (result != 0 && path != NULL)
        fprintf(stderr, "FLC owner asset: %s\n", path);
    oracle_flc_free(&ora);
    smac_flc_close(&flc);
    free(first_pixels);
    free(rgba);
    free(data);
    if (vfs != NULL)
        smac_vfs_close(vfs);
    return result;
}

int main(void)
{
    int result = test_flc_round_trip();

    result |= test_flc_invalid();
    result |= test_flc_owner();
    return result;
}
