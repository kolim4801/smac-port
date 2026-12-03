/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/ttf.h"
#include "fmt/fmt.h"
#include "fmt/txt.h"
#include "vfs/vfs.h"
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

enum { SYNTH_CAP = 600 };

static int env_is_one(const char *name)
{
    const char *value = getenv(name);
    return value != NULL && strcmp(value, "1") == 0;
}

static void check_availability(int available, int is_owner)
{
    CHECK(strcmp(smac_fmt_component(), "fmt") == 0);
#ifndef SMAC_BUILD_FREETYPE
    CHECK(!available);
#endif
    if (env_is_one("SMAC_REQUIRE_FREETYPE"))
        CHECK(available != 0);
    if (is_owner && !available)
        CHECK(env_is_one("SMAC_ALLOW_UNAVAILABLE_OWNER"));
}

static void put16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void put32(uint8_t *p, uint32_t value)
{
    put16(p, (uint16_t)(value >> 16));
    put16(p + 2, (uint16_t)value);
}

static uint8_t *entry_for(uint8_t *font, const char *tag)
{
    size_t count = (size_t)font[4] * 256u + font[5];
    for (size_t i = 0; i < count; ++i) {
        uint8_t *entry = font + 12u + 16u * i;
        if (memcmp(entry, tag, 4) == 0)
            return entry;
    }
    CHECK(0);
    return NULL;
}

static uint8_t *table_for(uint8_t *font, const char *tag)
{
    const uint8_t *offset = entry_for(font, tag) + 8;
    size_t pos = 0;
    for (size_t i = 0; i < 4; ++i)
        pos = pos * 256u + offset[i];
    return font + pos;
}

static void build_cmap(uint8_t *p)
{
    /* The 12-byte cmap header and encoding record precede the format 4 data. */
    put16(p + 2, 1);
    put16(p + 4, 3);
    put16(p + 6, 1);
    put32(p + 8, 12);
    p += 12;
    put16(p, 4);
    put16(p + 2, 40);
    put16(p + 6, 6);
    put16(p + 8, 4);
    put16(p + 10, 1);
    put16(p + 12, 2);
    const uint16_t codes[] = {0x20, 0x41, 0xffff};
    const uint16_t deltas[] = {(uint16_t)(1 - 0x20), (uint16_t)(2 - 0x41), 1};
    for (size_t i = 0; i < 3; ++i) {
        put16(p + 14 + 2 * i, codes[i]);
        put16(p + 22 + 2 * i, codes[i]);
        put16(p + 28 + 2 * i, deltas[i]);
    }
}

static size_t build_synth_ttf(uint8_t *out, size_t cap, int with_vdmx)
{
    static const struct {
        const char *tag;
        uint16_t length;
    } tables[] = {
        {"OS/2", 78}, {"VDMX", 22}, {"cmap", 52}, {"glyf", 28},
        {"head", 54}, {"hhea", 36}, {"hmtx", 12}, {"loca", 8},
        {"maxp", 32}, {"name", 6}, {"post", 32}
    };
    uint16_t count = with_vdmx ? 11 : 10;
    size_t offset = 12u + 16u * count;
    CHECK(cap >= offset);
    memset(out, 0, cap);
    put32(out, 0x00010000u);
    put16(out + 4, count);
    put16(out + 6, 128);
    put16(out + 8, 3);
    put16(out + 10, (uint16_t)(16u * count - 128u));

    size_t dir = 12;
    for (size_t i = 0; i < sizeof tables / sizeof tables[0]; ++i) {
        if (i == 1 && !with_vdmx)
            continue;
        size_t padded = (tables[i].length + 3u) & ~(size_t)3u;
        CHECK(padded <= cap - offset);
        memcpy(out + dir, tables[i].tag, 4);
        put32(out + dir + 8, (uint32_t)offset);
        put32(out + dir + 12, tables[i].length);
        dir += 16;
        offset += padded;
    }

    uint8_t *p = table_for(out, "OS/2");
    put16(p, 0);
    put16(p + 68, 800);
    put16(p + 70, (uint16_t)-200);
    put16(p + 74, 800);
    put16(p + 76, 200);

    if (with_vdmx) {
        p = table_for(out, "VDMX");
        put16(p + 2, 1);
        put16(p + 4, 1);
        p[6] = p[7] = p[8] = p[9] = 1;
        put16(p + 10, 12);
        put16(p + 12, 1);
        p[14] = p[15] = 16;
        put16(p + 16, 16);
        put16(p + 18, 15);
        put16(p + 20, (uint16_t)-4);
    }

    build_cmap(table_for(out, "cmap"));
    p = table_for(out, "glyf");
    put16(p, 1);
    put16(p + 2, 100);
    put16(p + 6, 600);
    put16(p + 8, 700);
    put16(p + 10, 3);
    const uint8_t flags[] = {0x21, 0x21, 0x11, 0x21};
    memcpy(p + 14, flags, sizeof flags);
    put16(p + 18, 100);
    put16(p + 20, 500);
    put16(p + 22, (uint16_t)-500);
    put16(p + 24, 700);

    p = table_for(out, "head");
    put32(p, 0x00010000u);
    put32(p + 12, 0x5f0f3cf5u);
    put16(p + 18, 1000);
    put16(p + 36, 100);
    put16(p + 40, 600);
    put16(p + 42, 700);

    p = table_for(out, "hhea");
    put32(p, 0x00010000u);
    put16(p + 4, 800);
    put16(p + 6, (uint16_t)-200);
    put16(p + 10, 750);
    put16(p + 16, 600);
    put16(p + 18, 1);
    put16(p + 34, 3);

    p = table_for(out, "hmtx");
    put16(p, 500);
    put16(p + 4, 375);
    put16(p + 8, 750);
    put16(p + 10, 100);
    put16(table_for(out, "loca") + 6, 14);

    p = table_for(out, "maxp");
    put32(p, 0x00010000u);
    put16(p + 4, 3);
    put16(p + 6, 4);
    put16(p + 8, 1);
    put16(p + 14, 1);
    put16(table_for(out, "name") + 4, 6);
    put32(table_for(out, "post"), 0x00030000u);
    return offset;
}

static void expect_open_error_unchanged(const uint8_t *data, size_t len,
                                       uint16_t px, int expected_rc)
{
    smac_ttf font;
    unsigned char before[sizeof font];
    memset(&font, 0xa5, sizeof font);
    font.priv = NULL;
    memcpy(before, &font, sizeof font);
    CHECK(smac_ttf_open(data, len, px, &font) == expected_rc);
    CHECK(memcmp(before, &font, sizeof font) == 0);
}

static void test_guards(const uint8_t *data, size_t len)
{
    expect_open_error_unchanged(NULL, len, 16, SMAC_TTF_ERR_INVALID);
    const size_t bad_lengths[] = {0, 11, SMAC_TTF_MAX_FILE_BYTES + 1u};
    for (size_t i = 0; i < sizeof bad_lengths / sizeof bad_lengths[0]; ++i)
        expect_open_error_unchanged(data, bad_lengths[i], 16, SMAC_TTF_ERR_INVALID);
    const uint16_t bad_sizes[] = {0, 3, 257};
    for (size_t i = 0; i < sizeof bad_sizes / sizeof bad_sizes[0]; ++i)
        expect_open_error_unchanged(data, len, bad_sizes[i], SMAC_TTF_ERR_INVALID);
    CHECK(smac_ttf_open(data, len, 16, NULL) == SMAC_TTF_ERR_INVALID);

    smac_ttf closed = {0};
    smac_ttf busy;
    unsigned char before[sizeof busy];
    memset(&busy, 0x5a, sizeof busy);
    busy.priv = (void *)&closed;
    memcpy(before, &busy, sizeof busy);
    CHECK(smac_ttf_open(data, len, 16, &busy) == SMAC_TTF_ERR_INVALID);
    CHECK(memcmp(before, &busy, sizeof busy) == 0);

    smac_ttf *fonts[] = {NULL, &closed};
    for (size_t i = 0; i < sizeof fonts / sizeof fonts[0]; ++i) {
        smac_ttf *font = fonts[i];
        int16_t advance = -123;
        uint32_t gid = 42;
        int32_t width = -1, height = -2;
        smac_ttf_glyph glyph;
        unsigned char glyph_before[sizeof glyph];
        memset(&glyph, 0x5a, sizeof glyph);
        glyph.alpha = NULL;
        memcpy(glyph_before, &glyph, sizeof glyph);
        CHECK(smac_ttf_set_pixel_size(font, 16) == SMAC_TTF_ERR_INVALID);
        CHECK(smac_ttf_measure_glyph(font, 'A', &advance, &gid) == SMAC_TTF_ERR_INVALID);
        CHECK(advance == -123 && gid == 42);
        CHECK(smac_ttf_measure_text_ascii(font, "A", 0, &width, &height) == SMAC_TTF_ERR_INVALID);
        CHECK(width == -1 && height == -2);
        CHECK(smac_ttf_rasterize_glyph(font, 'A', SMAC_TTF_RENDER_GRAY, &glyph) ==
              SMAC_TTF_ERR_INVALID);
        CHECK(memcmp(glyph_before, &glyph, sizeof glyph) == 0);
        smac_ttf_close(font);
    }
}

static void test_corruptions(const uint8_t *data, size_t len)
{
    static const struct {
        const char *tag;
        size_t offset;
        uint32_t value;
        int two_bytes;
        int directory;
    } cases[] = {
        {NULL, 0, 0, 0, 0},
        {NULL, 4, 8, 1, 0},
        {NULL, 4, 65, 1, 0},
        {"cmap", 0, 0x41414141u, 0, 1}, /* Unsorted */
        {"cmap", 0, 0x56444d58u, 0, 1}, /* Duplicate VDMX */
        {"OS/2", 12, 81, 0, 1},       /* Overlap VDMX */
        {"cmap", 12, 0, 0, 1},
        {"OS/2", 8, 187, 0, 1},       /* Directory ends at 188 */
        {"post", 12, SYNTH_CAP, 0, 1}, /* Past EOF */
        {"name", 0, 0x6e616d66u, 0, 1}, /* Missing name, still sorted */
        {"name", 0, 2, 1, 0},
        {"name", 2, 1, 1, 0},
        {"post", 0, 0x00020000u, 0, 0},
        {"head", 12, 0, 0, 0},
        {"head", 18, 0, 1, 0},
        {"head", 18, 15, 1, 0},
        {"head", 18, 16385, 1, 0},
        {"head", 50, 2, 1, 0},
        {"hmtx", 12, 11, 0, 1},
        {"loca", 12, 7, 0, 1},
        {"loca", 2, 14, 1, 0}, /* Decreasing offset */
        {"loca", 6, 15, 1, 0}, /* Past glyf end */
        {"loca", 4, 10, 1, 0}, /* Truncated glyph record */
        {"loca", 6, 10, 1, 0}, /* Truncated simple glyph coordinates */
        {"cmap", 0, 1, 1, 0},
        {"cmap", 2, 0, 1, 0},
        {"cmap", 8, 52, 0, 0},
        {"cmap", 14, 41, 1, 0},
        {"maxp", 0, 0x00005000u, 0, 0},
        {"OS/2", 12, 67, 0, 1},
        {"OS/2", 0, 1, 1, 0},
        {"OS/2", 0, 6, 1, 0},
        {"VDMX", 0, 2, 1, 0},
        {"VDMX", 12, 4, 0, 1},
        {"VDMX", 10, 22, 1, 0},
        {"VDMX", 12, 2, 1, 0}
    };
    uint8_t bad[SYNTH_CAP];
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        memcpy(bad, data, len);
        uint8_t *p = bad;
        if (cases[i].tag != NULL) {
            p = cases[i].directory ? entry_for(bad, cases[i].tag)
                                   : table_for(bad, cases[i].tag);
        }
        if (cases[i].two_bytes)
            put16(p + cases[i].offset, (uint16_t)cases[i].value);
        else
            put32(p + cases[i].offset, cases[i].value);
        expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);
    }

    memcpy(bad, data, len);
    uint8_t *p = table_for(bad, "glyf");
    memset(p, 0, 28);
    put16(p, (uint16_t)-1);
    put16(p + 10, 0);
    put16(p + 12, 2); /* Composite glyph references itself */
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    put16(p + 12, 3); /* Out-of-range child glyph */
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    uint8_t *gp = table_for(bad, "glyf");
    gp[14] = 0x08;
    gp[15] = 10;
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    uint8_t *cm = table_for(bad, "cmap");
    put16(cm + 4, 1);
    put16(cm + 6, 0);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    cm = table_for(bad, "cmap");
    put16(cm + 46, 1);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    cm = table_for(bad, "cmap");
    put16(cm + 46, 2);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    gp = table_for(bad, "glyf");
    put16(gp, 0);
    put16(gp + 10, 20);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    cm = table_for(bad, "cmap");
    put16(cm + 12, 8);
    put32(cm + 16, 40);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    cm = table_for(bad, "cmap");
    memset(cm + 12, 0, 40);
    put16(cm + 12, 10);
    put32(cm + 16, 40);
    put32(cm + 28, 11);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    gp = table_for(bad, "glyf");
    memset(gp, 0, 28);
    put16(gp, (uint16_t)-1);
    put16(gp + 10, 0);
    put16(gp + 12, 1);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    cm = table_for(bad, "cmap");
    memset(cm + 12, 0, 40);
    put16(cm + 12, 12);
    put32(cm + 16, 40);
    put32(cm + 24, 2);
    put32(cm + 28, 0x41);
    put32(cm + 32, 0x42);
    put32(cm + 36, 1);
    put32(cm + 40, 0x42);
    put32(cm + 44, 0x43);
    put32(cm + 48, 1);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    put32(cm + 24, 1);
    put32(cm + 28, 0x42);
    put32(cm + 32, 0x41);
    put32(cm + 36, 1);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    cm = table_for(bad, "cmap");
    memset(cm + 12, 0, 40);
    put16(cm + 12, 12);
    put32(cm + 16, 28);
    put32(cm + 24, 1);
    put32(cm + 28, 0x41);
    put32(cm + 32, 0x42);
    put32(cm + 36, 2);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    put16(cm + 12, 13);
    put32(cm + 32, 0x45);
    put32(cm + 36, 3);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    cm = table_for(bad, "cmap");
    memset(cm + 12, 0, 40);
    put16(cm + 12, 6);
    put16(cm + 14, 12);
    put16(cm + 18, 'A');
    put16(cm + 20, 1);
    put16(cm + 22, 3);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    cm = table_for(bad, "cmap");
    put16(cm + 42, (uint16_t)(3 - 0x41));
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    cm = table_for(bad, "cmap");
    memset(cm + 12, 0, 40);
    put16(cm + 12, 10);
    put32(cm + 16, 24);
    put32(cm + 24, 0x10ffffu);
    put32(cm + 28, 2);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    cm = table_for(bad, "cmap");
    put16(cm + 44, 5);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    cm = table_for(bad, "cmap");
    memset(cm, 0, 52);
    put16(cm + 2, 2);
    put16(cm + 4, 3);
    put16(cm + 6, 1);
    put32(cm + 8, 20);
    put16(cm + 12, 0);
    put16(cm + 14, 0);
    put32(cm + 16, 24);
    put16(cm + 20, 6);
    put16(cm + 22, 10);
    put16(cm + 24, 6);
    put16(cm + 26, 10);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    uint8_t *v = table_for(bad, "VDMX");
    v[14] = 18;
    v[15] = 16;
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    v[14] = 10;
    v[15] = 15;
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    v[14] = 16;
    v[15] = 16;
    put16(v + 18, (uint16_t)-5);
    put16(v + 20, (uint16_t)-4);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    uint8_t vbuf[SYNTH_CAP + 40];
    size_t vlen = len + 28u;
    CHECK(vlen <= sizeof vbuf);
    memcpy(vbuf, data, len);
    uint8_t *vdir = entry_for(vbuf, "VDMX");
    put32(vdir + 8, (uint32_t)len);
    put32(vdir + 12, 28u);
    v = vbuf + len;
    memset(v, 0, 28u);
    put16(v + 2, 1);
    put16(v + 4, 1);
    v[6] = v[7] = v[8] = v[9] = 1;
    put16(v + 10, 12);
    put16(v + 12, 2);
    v[14] = 12;
    v[15] = 20;
    put16(v + 16, 16);
    put16(v + 18, 15);
    put16(v + 20, (uint16_t)-4);
    put16(v + 22, 16);
    put16(v + 24, 15);
    put16(v + 26, (uint16_t)-4);
    expect_open_error_unchanged(vbuf, vlen, 16, SMAC_TTF_ERR_INVALID);

    put16(v + 16, 18);
    put16(v + 22, 16);
    expect_open_error_unchanged(vbuf, vlen, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    v = table_for(bad, "VDMX");
    v[7] = 2;
    v[8] = 3;
    v[9] = 1;
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    cm = table_for(bad, "cmap");
    put16(cm + 4, 0);
    put16(cm + 6, 5);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    memcpy(entry_for(bad, "VDMX"), "SVG ", 4);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    put32(entry_for(bad, "glyf") + 12, 0u);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    memcpy(entry_for(bad, "glyf"), "glyg", 4);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    put32(entry_for(bad, "OS/2") + 12, 74u);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    put16(table_for(bad, "VDMX") + 2, 0u);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);
    put16(table_for(bad, "VDMX") + 2, 2u);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    cm = table_for(bad, "cmap");
    memset(cm + 12, 0, 40);
    put16(cm + 12, 10);
    put32(cm + 16, 22);
    put32(cm + 24, 0xd800u);
    put32(cm + 28, 1);
    put16(cm + 32, 1);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memset(cm + 12, 0, 40);
    put16(cm + 12, 12);
    put32(cm + 16, 28);
    put32(cm + 24, 1);
    put32(cm + 28, 0xd7ffu);
    put32(cm + 32, 0xd800u);
    put32(cm + 36, 1);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    put16(cm + 12, 13);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    gp = table_for(bad, "glyf");
    memset(gp, 0, 28);
    put16(gp, (uint16_t)-1);
    put16(gp + 10, 0x1802u);
    put16(gp + 12, 1);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    cm = table_for(bad, "cmap");
    put16(cm + 28, 0xd800u);
    put16(cm + 36, 0xd800u);
    put16(cm + 42, (uint16_t)(2u - 0xd800u));
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    cm = table_for(bad, "cmap");
    memset(cm + 12, 0, 40);
    put16(cm + 12, 6);
    put16(cm + 14, 12);
    put16(cm + 18, 0xd800u);
    put16(cm + 20, 1);
    put16(cm + 22, 2);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, data, len);
    v = table_for(bad, "VDMX");
    put16(v + 18, (uint16_t)-1);
    put16(v + 20, (uint16_t)-4);
    expect_open_error_unchanged(bad, len, 16, SMAC_TTF_ERR_INVALID);
}

static void test_invalid_hhea_preflight(const uint8_t *novdmx, size_t no_len)
{
    uint8_t bad[SYNTH_CAP];
    memcpy(bad, novdmx, no_len);
    uint8_t *os2 = table_for(bad, "OS/2");
    put16(os2 + 74, 0);
    put16(os2 + 76, 0);

    uint8_t *hhea = table_for(bad, "hhea");
    put16(hhea + 4, (uint16_t)-100);
    put16(hhea + 6, (uint16_t)-200);
    expect_open_error_unchanged(bad, no_len, 16, SMAC_TTF_ERR_INVALID);

    put16(hhea + 4, 800);
    put16(hhea + 6, 200);
    expect_open_error_unchanged(bad, no_len, 16, SMAC_TTF_ERR_INVALID);

    put16(hhea + 4, 0);
    put16(hhea + 6, 0);
    expect_open_error_unchanged(bad, no_len, 16, SMAC_TTF_ERR_INVALID);

    put16(hhea + 4, (uint16_t)-10);
    put16(hhea + 6, (uint16_t)-200);
    expect_open_error_unchanged(bad, no_len, 4, SMAC_TTF_ERR_INVALID);

    put16(hhea + 4, 800);
    put16(hhea + 6, 10);
    expect_open_error_unchanged(bad, no_len, 4, SMAC_TTF_ERR_INVALID);
}

static void check_metrics(const smac_ttf *font, int ascender, int descender)
{
    CHECK(font->ascender == ascender);
    CHECK(font->descender == descender);
    CHECK(font->line_height == ascender + descender);
}

static void check_bitmap(smac_ttf *font, uint32_t cp, uint32_t gid, int16_t advance)
{
    for (int mode = SMAC_TTF_RENDER_GRAY; mode <= SMAC_TTF_RENDER_MONO; ++mode) {
        smac_ttf_glyph glyph = {0};
        CHECK(smac_ttf_rasterize_glyph(font, cp, mode, &glyph) == SMAC_TTF_OK);
        CHECK(glyph.glyph_index == gid && glyph.advance_x == advance);
        size_t pixels = (size_t)glyph.width * glyph.height;
        CHECK(glyph.width <= SMAC_TTF_MAX_GLYPH_DIM);
        CHECK(glyph.height <= SMAC_TTF_MAX_GLYPH_DIM);
        CHECK(pixels <= SMAC_TTF_MAX_GLYPH_PIXELS);
        CHECK((glyph.alpha == NULL) == (pixels == 0));
        if (cp == ' ')
            CHECK(glyph.width == 0 && glyph.height == 0 && glyph.alpha == NULL);
        int ink = 0;
        for (size_t i = 0; i < pixels; ++i) {
            uint8_t alpha = glyph.alpha[i];
            if (mode == SMAC_TTF_RENDER_MONO)
                CHECK(alpha == 0 || alpha == 255);
            ink |= alpha != 0;
        }
        if (cp >= 'A' && cp <= 'Z')
            CHECK(ink);
    }
}

static void test_playable_errors(smac_ttf *font, const uint8_t *data, size_t len)
{
    unsigned char before[sizeof *font];
    memcpy(before, font, sizeof before);
    CHECK(smac_ttf_open(data, len, 16, font) == SMAC_TTF_ERR_INVALID);
    CHECK(memcmp(before, font, sizeof before) == 0);
    CHECK(smac_ttf_set_pixel_size(font, 3) == SMAC_TTF_ERR_INVALID);
    CHECK(memcmp(before, font, sizeof before) == 0);
    CHECK(smac_ttf_set_pixel_size(font, 257) == SMAC_TTF_ERR_INVALID);
    CHECK(memcmp(before, font, sizeof before) == 0);

    int32_t width = -1, height = -2;
    CHECK(smac_ttf_measure_text_ascii(font, "\x80", 0, &width, &height) == SMAC_TTF_ERR_INVALID);
    CHECK(width == -1 && height == -2);
    smac_ttf_glyph glyph;
    unsigned char glyph_before[sizeof glyph];
    memset(&glyph, 0xa5, sizeof glyph);
    glyph.alpha = NULL;
    memcpy(glyph_before, &glyph, sizeof glyph);
    CHECK(smac_ttf_rasterize_glyph(font, 'A', 2, &glyph) == SMAC_TTF_ERR_INVALID);
    CHECK(memcmp(glyph_before, &glyph, sizeof glyph) == 0);

    int16_t adv = 77;
    uint32_t gid = 88;
    CHECK(smac_ttf_measure_glyph(font, 0xd800u, &adv, &gid) == SMAC_TTF_ERR_INVALID);
    CHECK(smac_ttf_measure_glyph(font, 0x110000u, &adv, &gid) == SMAC_TTF_ERR_INVALID);
    CHECK(adv == 77 && gid == 88);
    CHECK(smac_ttf_rasterize_glyph(font, 0xd800u, SMAC_TTF_RENDER_GRAY, &glyph) == SMAC_TTF_ERR_INVALID);
    CHECK(smac_ttf_rasterize_glyph(font, 0x110000u, SMAC_TTF_RENDER_GRAY, &glyph) == SMAC_TTF_ERR_INVALID);
    CHECK(memcmp(glyph_before, &glyph, sizeof glyph) == 0);
    CHECK(memcmp(before, font, sizeof before) == 0);
}

static void test_synthetic_playable(int available, const uint8_t *novdmx, size_t no_len,
                                    const uint8_t *vdmx, size_t vdmx_len)
{
    uint8_t header_only[SYNTH_CAP];
    memcpy(header_only, novdmx, no_len);
    put16(table_for(header_only, "loca") + 6, 5);
    put16(table_for(header_only, "glyf"), 0);

    uint8_t os2_68[SYNTH_CAP];
    memcpy(os2_68, novdmx, no_len);
    put16(table_for(os2_68, "OS/2") + 74, 900);
    put32(entry_for(os2_68, "OS/2") + 12, 68u);

    uint8_t zero_glyf[SYNTH_CAP];
    memcpy(zero_glyf, novdmx, no_len);
    put32(entry_for(zero_glyf, "glyf") + 12, 0u);
    memset(table_for(zero_glyf, "loca"), 0, 8);

    uint8_t vdmx_bad_hhea[SYNTH_CAP];
    memcpy(vdmx_bad_hhea, vdmx, vdmx_len);
    uint8_t *os2 = table_for(vdmx_bad_hhea, "OS/2");
    put16(os2 + 74, 0);
    put16(os2 + 76, 0);
    uint8_t *hhea = table_for(vdmx_bad_hhea, "hhea");
    put16(hhea + 4, (uint16_t)-100);
    put16(hhea + 6, 200);
    expect_open_error_unchanged(vdmx_bad_hhea, vdmx_len, 20, SMAC_TTF_ERR_INVALID);

    if (!available) {
        expect_open_error_unchanged(novdmx, no_len, 16, SMAC_TTF_ERR_UNAVAILABLE);
        expect_open_error_unchanged(vdmx, vdmx_len, 16, SMAC_TTF_ERR_UNAVAILABLE);
        expect_open_error_unchanged(header_only, no_len, 16, SMAC_TTF_ERR_UNAVAILABLE);
        expect_open_error_unchanged(os2_68, no_len, 16, SMAC_TTF_ERR_UNAVAILABLE);
        expect_open_error_unchanged(zero_glyf, no_len, 16, SMAC_TTF_ERR_UNAVAILABLE);
        expect_open_error_unchanged(vdmx_bad_hhea, vdmx_len, 16, SMAC_TTF_ERR_UNAVAILABLE);
        return;
    }

    smac_ttf font = {0};
    CHECK(smac_ttf_open(header_only, no_len, 16, &font) == SMAC_TTF_OK);
    smac_ttf_close(&font);
    CHECK(smac_ttf_open(os2_68, no_len, 16, &font) == SMAC_TTF_OK);
    check_metrics(&font, 13, 3);
    smac_ttf_close(&font);

    CHECK(smac_ttf_open(zero_glyf, no_len, 16, &font) == SMAC_TTF_OK);
    int16_t zadv = 0;
    uint32_t zgid = 0;
    CHECK(smac_ttf_measure_glyph(&font, 'A', &zadv, &zgid) == SMAC_TTF_OK);
    CHECK(zgid == 2 && zadv == 12);
    smac_ttf_glyph zglyph = {0};
    CHECK(smac_ttf_rasterize_glyph(&font, 'A', SMAC_TTF_RENDER_GRAY, &zglyph) == SMAC_TTF_OK);
    CHECK(zglyph.width == 0 && zglyph.height == 0 && zglyph.alpha == NULL);
    smac_ttf_close(&font);

    uint8_t *copy = malloc(no_len);
    CHECK(copy != NULL);
    memcpy(copy, novdmx, no_len);
    CHECK(smac_ttf_open(copy, no_len, 16, &font) == SMAC_TTF_OK);
    volatile uint8_t *wipe = copy;
    for (size_t i = 0; i < no_len; ++i)
        wipe[i] = 0xaa;
    free(copy);

    CHECK(font.units_per_em == 1000 && font.num_glyphs == 3 && font.pixel_size == 16);
    check_metrics(&font, 13, 3);
    test_playable_errors(&font, novdmx, no_len);
    int32_t width = -1, height = -1;
    CHECK(smac_ttf_measure_text_ascii(&font, "", 0, &width, &height) == SMAC_TTF_OK);
    CHECK(width == 0 && height == 16);

    const uint32_t chars[] = {' ', 'A'};
    const int16_t advances[] = {6, 12};
    for (size_t i = 0; i < sizeof chars / sizeof chars[0]; ++i) {
        uint32_t gid = 0;
        int16_t advance = 0;
        CHECK(smac_ttf_measure_glyph(&font, chars[i], &advance, &gid) == SMAC_TTF_OK);
        CHECK(gid == i + 1 && advance == advances[i]);
        check_bitmap(&font, chars[i], gid, advance);
    }
    CHECK(smac_ttf_measure_text_ascii(&font, "A A", 0, &width, &height) == SMAC_TTF_OK);
    CHECK(width == 30 && height == 16);
    smac_ttf_close(&font);

    CHECK(smac_ttf_open(vdmx, vdmx_len, 16, &font) == SMAC_TTF_OK);
    CHECK(font.pixel_size == 16);
    check_metrics(&font, 15, 4);
    CHECK(smac_ttf_set_pixel_size(&font, 20) == SMAC_TTF_OK);
    CHECK(font.pixel_size == 20);
    check_metrics(&font, 16, 4);
    smac_ttf_close(&font);

    uint8_t oversized[SYNTH_CAP];
    memcpy(oversized, novdmx, no_len);
    uint8_t *g = table_for(oversized, "glyf");
    put16(g + 6, 30100);
    put16(g + 8, 30000);
    put16(g + 20, 30000);
    put16(g + 22, (uint16_t)-30000);
    put16(g + 24, 30000);

    CHECK(smac_ttf_open(oversized, no_len, 256, &font) == SMAC_TTF_OK);
    const int modes[] = {SMAC_TTF_RENDER_GRAY, SMAC_TTF_RENDER_MONO};
    for (size_t i = 0; i < sizeof modes / sizeof modes[0]; ++i) {
        smac_ttf_glyph glyph;
        memset(&glyph, 0xa5, sizeof glyph);
        glyph.alpha = NULL;
        unsigned char glyph_before[sizeof glyph];
        memcpy(glyph_before, &glyph, sizeof glyph);
        CHECK(smac_ttf_rasterize_glyph(&font, 'A', modes[i], &glyph) == SMAC_TTF_ERR_INVALID);
        CHECK(memcmp(glyph_before, &glyph, sizeof glyph) == 0);
    }
    smac_ttf_close(&font);

    uint8_t ranged[SYNTH_CAP];
    memcpy(ranged, vdmx, vdmx_len);
    uint8_t *v = table_for(ranged, "VDMX");
    v[7] = 2;
    v[8] = 1;
    v[9] = 3;
    CHECK(smac_ttf_open(ranged, vdmx_len, 16, &font) == SMAC_TTF_OK);
    check_metrics(&font, 15, 4);
    smac_ttf_close(&font);

    v[7] = 4;
    v[8] = 3;
    v[9] = 3;
    CHECK(smac_ttf_open(ranged, vdmx_len, 16, &font) == SMAC_TTF_OK);
    check_metrics(&font, 13, 3);
    smac_ttf_close(&font);

    v[7] = 1;
    v[8] = 1;
    v[9] = 1;
    v[6] = 2;
    CHECK(smac_ttf_open(ranged, vdmx_len, 16, &font) == SMAC_TTF_OK);
    check_metrics(&font, 13, 3);
    smac_ttf_close(&font);

    v[6] = 0;
    CHECK(smac_ttf_open(ranged, vdmx_len, 16, &font) == SMAC_TTF_OK);
    check_metrics(&font, 15, 4);
    smac_ttf_close(&font);

    uint8_t non_unicode[SYNTH_CAP];
    memcpy(non_unicode, novdmx, no_len);
    uint8_t *cm = table_for(non_unicode, "cmap");
    put16(cm + 4, 1);
    put16(cm + 6, 0);
    expect_open_error_unchanged(non_unicode, no_len, 16, SMAC_TTF_ERR_INVALID);

    CHECK(smac_ttf_open(vdmx_bad_hhea, vdmx_len, 16, &font) == SMAC_TTF_OK);
    check_metrics(&font, 15, 4);
    CHECK(smac_ttf_set_pixel_size(&font, 20) == SMAC_TTF_ERR_INVALID);
    CHECK(font.pixel_size == 16);
    smac_ttf_close(&font);
}

static uint64_t fnv1a_mix_u16(uint64_t h, uint16_t v)
{
    uint64_t x = v;
    for (int i = 0; i < 8; ++i) {
        h ^= (x >> (i * 8)) & 0xffu;
        h *= 1099511628211ULL;
    }
    return h;
}

typedef struct {
    int16_t asc;
    int16_t desc;
    int32_t adv_sum;
    int32_t kern_w;
    uint64_t fnv1a;
} owner_size_oracle;

typedef struct {
    size_t len;
    uint16_t num_glyphs;
    uint32_t style_flags;
    owner_size_oracle sizes[3];
} owner_font_oracle;

/* Win32 GDI reference values at 12, 16, and 20 px. */
static const owner_font_oracle OWNER_ORACLES[] = {
    {39048u, 227u, 2u, {
        {11, 3, 600, 599, 0xe28c3d5c6f14d1a1ULL},
        {14, 3, 799, 797, 0x3217cf7bb0388b34ULL},
        {18, 4, 1010, 1006, 0x8bd976178f59ea63ULL}
    }},
    {123976u, 657u, 0u, {
        {13, 3, 489, 489, 0xabac221460e48526ULL},
        {16, 4, 655, 655, 0x9657506aac4a3f6eULL},
        {19, 5, 825, 825, 0x062c76a38a8b2c9eULL}
    }},
    {127720u, 658u, 2u, {
        {13, 3, 510, 510, 0xca112a84e73a850fULL},
        {16, 4, 678, 678, 0x46efcc6149b95849ULL},
        {19, 5, 860, 860, 0xad64aca1e57321d5ULL}
    }},
    {126980u, 657u, 3u, {
        {13, 3, 510, 510, 0xca112a84e73a850fULL},
        {16, 4, 678, 678, 0x46efcc6149b95849ULL},
        {19, 5, 860, 860, 0xad64aca1e57321d5ULL}
    }},
    {130180u, 657u, 1u, {
        {13, 3, 489, 489, 0xabac221460e48526ULL},
        {16, 4, 655, 655, 0x9657506aac4a3f6eULL},
        {19, 5, 825, 825, 0x062c76a38a8b2c9eULL}
    }}
};

static void test_owner_font(const uint8_t *data, size_t len, uint16_t px,
                            const owner_font_oracle *oracle, size_t size_idx)
{
    const owner_size_oracle *sz = &oracle->sizes[size_idx];
    smac_ttf font = {0};
    CHECK(smac_ttf_open(data, len, px, &font) == SMAC_TTF_OK);
    CHECK(font.units_per_em == 2048 && font.has_kerning == 1);
    CHECK(font.num_glyphs == oracle->num_glyphs);
    CHECK(font.style_flags == oracle->style_flags);
    check_metrics(&font, sz->asc, sz->desc);

    char printable[96];
    int32_t total = 0;
    uint64_t h = 14695981039346656037ULL;
    for (uint32_t cp = 0x20; cp <= 0x7e; ++cp) {
        uint32_t gid = 0;
        int16_t advance = 0;
        CHECK(smac_ttf_measure_glyph(&font, cp, &advance, &gid) == SMAC_TTF_OK);
        CHECK(gid != 0 && gid < font.num_glyphs && advance > 0);
        check_bitmap(&font, cp, gid, advance);
        printable[cp - 0x20] = (char)cp;
        total += advance;
        h = fnv1a_mix_u16(h, (uint16_t)advance);
    }
    CHECK(total == sz->adv_sum && h == sz->fnv1a);
    printable[95] = '\0';
    int32_t width = -1, height = -1;
    CHECK(smac_ttf_measure_text_ascii(&font, printable, 0, &width, &height) == SMAC_TTF_OK);
    CHECK(width == sz->adv_sum && height == font.line_height);
    CHECK(smac_ttf_measure_text_ascii(&font, printable, 1, &width, &height) == SMAC_TTF_OK);
    CHECK(width == sz->kern_w && height == sz->asc + sz->desc);
    smac_ttf_close(&font);
}

static void test_owner(const char *root, int available)
{
    smac_vfs *vfs = smac_vfs_open(root, NULL);
    CHECK(vfs != NULL);
    const char *paths[5];
    size_t count = 0;
    for (size_t i = 0; i < smac_vfs_count(vfs); ++i) {
        const char *path = smac_vfs_entry_path(vfs, i);
        const char *ext = strrchr(path, '.');
        if (strchr(path, '/') != NULL || ext == NULL || !smac_txt_ieq(ext, ".ttf"))
            continue;
        CHECK(count < sizeof paths / sizeof paths[0]);
        paths[count++] = path;
    }
    CHECK(count == sizeof paths / sizeof paths[0]);

    unsigned int seen_mask = 0;
    const size_t oracle_count = sizeof OWNER_ORACLES / sizeof OWNER_ORACLES[0];
    for (size_t i = 0; i < count; ++i) {
        uint8_t *data = NULL;
        size_t len = 0;
        CHECK(smac_vfs_read_file(vfs, paths[i], SMAC_TTF_MAX_FILE_BYTES, &data, &len) == 0);
        size_t idx = 0;
        while (idx < oracle_count && OWNER_ORACLES[idx].len != len)
            ++idx;
        CHECK(idx < oracle_count);
        CHECK((seen_mask & (1u << idx)) == 0);
        seen_mask |= 1u << idx;
        if (available) {
            const uint16_t sizes[] = {12, 16, 20};
            for (size_t j = 0; j < sizeof sizes / sizeof sizes[0]; ++j)
                test_owner_font(data, len, sizes[j], &OWNER_ORACLES[idx], j);
        } else {
            expect_open_error_unchanged(data, len, 16, SMAC_TTF_ERR_UNAVAILABLE);
        }
        free(data);
    }
    CHECK(seen_mask == 0x1fu);
    smac_vfs_close(vfs);
}

static void test_cmap_format14(const uint8_t *novdmx, size_t no_len, int available)
{
    uint8_t buf[SYNTH_CAP + 64];
    size_t total_len = no_len + 62u;
    CHECK(total_len <= sizeof buf);
    memcpy(buf, novdmx, no_len);
    uint8_t *cmap_dir = entry_for(buf, "cmap");
    put32(cmap_dir + 8, (uint32_t)no_len);
    put32(cmap_dir + 12, 62u);

    uint8_t *cm = buf + no_len;
    memset(cm, 0, 62u);
    put16(cm + 2, 2);
    put16(cm + 4, 3);
    put16(cm + 6, 1);
    put32(cm + 8, 20);
    put16(cm + 12, 0);
    put16(cm + 14, 5);
    put32(cm + 16, 32);

    put16(cm + 20, 6);
    put16(cm + 22, 12);
    put16(cm + 26, 'A');
    put16(cm + 28, 1);
    put16(cm + 30, 2);

    uint8_t *sub = cm + 32;
    put16(sub, 14);
    put32(sub + 2, 30);
    put32(sub + 6, 1);
    sub[11] = 0xfe;
    put32(sub + 17, 21);
    put32(sub + 21, 1);
    sub[27] = 'A';
    put16(sub + 28, 2);

    if (!available) {
        expect_open_error_unchanged(buf, total_len, 16, SMAC_TTF_ERR_UNAVAILABLE);
    } else {
        smac_ttf font = {0};
        CHECK(smac_ttf_open(buf, total_len, 16, &font) == SMAC_TTF_OK);
        smac_ttf_close(&font);
    }

    uint8_t bad[SYNTH_CAP + 80];
    uint8_t *bad_sub = bad + no_len + 32;
    memset(bad, 0, sizeof bad);

    memcpy(bad, buf, total_len);
    bad_sub[11] = 0;
    bad_sub[12] = 0x41;
    expect_open_error_unchanged(bad, total_len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, buf, total_len);
    put32(bad_sub + 13, 31);
    expect_open_error_unchanged(bad, total_len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, buf, total_len);
    put16(bad_sub + 28, 3);
    expect_open_error_unchanged(bad, total_len, 16, SMAC_TTF_ERR_INVALID);

    memcpy(bad, buf, total_len);
    bad_sub[26] = 0xd8;
    bad_sub[27] = 0x00;
    expect_open_error_unchanged(bad, total_len, 16, SMAC_TTF_ERR_INVALID);

    memset(bad, 0, sizeof bad);
    memcpy(bad, buf, total_len);
    put32(entry_for(bad, "cmap") + 12, 70u);
    put32(bad_sub + 2, 38u);
    put32(bad_sub + 13, 30u);
    put32(bad_sub + 30, 1u);
    bad_sub[36] = 'A';
    bad_sub[37] = 0u;
    expect_open_error_unchanged(bad, total_len + 8u, 16, SMAC_TTF_ERR_INVALID);
}

static void test_post25_and_cmap_format2(const uint8_t *novdmx, size_t no_len, int available)
{
    uint8_t buf[SYNTH_CAP + 64];
    size_t total_len = no_len + 37u;
    CHECK(total_len <= sizeof buf);
    memcpy(buf, novdmx, no_len);
    uint8_t *post_dir = entry_for(buf, "post");
    put32(post_dir + 8, (uint32_t)no_len);
    put32(post_dir + 12, 37u);

    uint8_t *post = buf + no_len;
    memset(post, 0, 37u);
    put32(post, 0x00025000u);
    put16(post + 32u, 3u);
    if (!available) {
        expect_open_error_unchanged(buf, total_len, 16, SMAC_TTF_ERR_UNAVAILABLE);
    } else {
        smac_ttf font = {0};
        CHECK(smac_ttf_open(buf, total_len, 16, &font) == SMAC_TTF_OK);
        smac_ttf_close(&font);
    }

    put32(post, 0x00028000u);
    expect_open_error_unchanged(buf, total_len, 16, SMAC_TTF_ERR_INVALID);

    put32(post, 0x00025000u);
    post[34u] = 0xffu;
    expect_open_error_unchanged(buf, total_len, 16, SMAC_TTF_ERR_INVALID);

    put32(post_dir + 12, 38u);
    memset(post, 0, 38u);
    put32(post, 0x00040000u);
    if (!available) {
        expect_open_error_unchanged(buf, no_len + 38u, 16, SMAC_TTF_ERR_UNAVAILABLE);
    } else {
        smac_ttf font = {0};
        CHECK(smac_ttf_open(buf, no_len + 38u, 16, &font) == SMAC_TTF_OK);
        smac_ttf_close(&font);
    }
    put32(post_dir + 12, 37u);
    expect_open_error_unchanged(buf, no_len + 37u, 16, SMAC_TTF_ERR_INVALID);

    uint8_t fmt2_buf[SYNTH_CAP + 640];
    size_t fmt2_total = no_len + 576u;
    CHECK(fmt2_total <= sizeof fmt2_buf);
    memcpy(fmt2_buf, novdmx, no_len);
    uint8_t *cmap_dir = entry_for(fmt2_buf, "cmap");
    put32(cmap_dir + 8, (uint32_t)no_len);
    put32(cmap_dir + 12, 576u);

    uint8_t *cm = fmt2_buf + no_len;
    memset(cm, 0, 576u);
    put16(cm + 2u, 2u);
    put16(cm + 4u, 3u);
    put16(cm + 6u, 1u);
    put32(cm + 8u, 20u);
    put16(cm + 12u, 3u);
    put16(cm + 14u, 2u);
    put32(cm + 16u, 32u);

    put16(cm + 20u, 6u);
    put16(cm + 22u, 12u);
    put16(cm + 26u, 'A');
    put16(cm + 28u, 1u);
    put16(cm + 30u, 2u);

    uint8_t *sub = cm + 32u;
    put16(sub, 2u);
    put16(sub + 2u, 544u);
    put16(sub + 8u, 16u);
    put16(sub + 534u, 'A');
    put16(sub + 536u, 1u);
    put16(sub + 540u, 2u);
    put16(sub + 542u, 2u);

    if (!available) {
        expect_open_error_unchanged(fmt2_buf, fmt2_total, 16, SMAC_TTF_ERR_UNAVAILABLE);
    } else {
        smac_ttf font = {0};
        CHECK(smac_ttf_open(fmt2_buf, fmt2_total, 16, &font) == SMAC_TTF_OK);
        smac_ttf_close(&font);
    }

    put16(cm + 14u, 1u);
    expect_open_error_unchanged(fmt2_buf, fmt2_total, 16, SMAC_TTF_ERR_INVALID);
    put16(cm + 14u, 2u);

    put32(cm + 8u, 32u);
    expect_open_error_unchanged(fmt2_buf, fmt2_total, 16, SMAC_TTF_ERR_INVALID);
    put32(cm + 8u, 20u);

    put16(sub + 526u, 200u);
    put16(sub + 528u, 100u);
    expect_open_error_unchanged(fmt2_buf, fmt2_total, 16, SMAC_TTF_ERR_INVALID);

    put16(sub + 526u, 0u);
    put16(sub + 528u, 1u);
    put16(sub + 532u, 40u);
    expect_open_error_unchanged(fmt2_buf, fmt2_total, 16, SMAC_TTF_ERR_INVALID);

    uint8_t fmt2_big[SYNTH_CAP + 3200];
    size_t fmt2_big_total = no_len + 3118u;
    CHECK(fmt2_big_total <= sizeof fmt2_big);
    memcpy(fmt2_big, novdmx, no_len);
    uint8_t *big_dir = entry_for(fmt2_big, "cmap");
    put32(big_dir + 8, (uint32_t)no_len);
    put32(big_dir + 12, 3118u);
    uint8_t *bcm = fmt2_big + no_len;
    memset(bcm, 0, 3118u);
    put16(bcm + 2u, 2u);
    put16(bcm + 4u, 3u);
    put16(bcm + 6u, 1u);
    put32(bcm + 8u, 20u);
    put16(bcm + 12u, 3u);
    put16(bcm + 14u, 2u);
    put32(bcm + 16u, 32u);
    put16(bcm + 20u, 6u);
    put16(bcm + 22u, 12u);
    put16(bcm + 26u, 'A');
    put16(bcm + 28u, 1u);
    put16(bcm + 30u, 2u);
    uint8_t *bsub = bcm + 32u;
    put16(bsub, 2u);
    put16(bsub + 2u, 3086u);
    put16(bsub + 8u, 2048u);
    for (uint32_t k = 0; k < 257u; ++k) {
        uint32_t off = 518u + k * 8u;
        put16(bsub + off + 2u, 256u);
        put16(bsub + off + 6u, (uint16_t)(2574u - (off + 6u)));
    }
    expect_open_error_unchanged(fmt2_big, fmt2_big_total, 16, SMAC_TTF_ERR_INVALID);
}

static void test_cmap_format8(const uint8_t *novdmx, size_t no_len, int available)
{
    uint8_t *buf = malloc(no_len + 8232u);
    CHECK(buf != NULL);
    size_t total = no_len + 8232u;
    memcpy(buf, novdmx, no_len);
    uint8_t *cmap_dir = entry_for(buf, "cmap");
    put32(cmap_dir + 8u, (uint32_t)no_len);
    put32(cmap_dir + 12u, 8232u);

    uint8_t *cm = buf + no_len;
    memset(cm, 0, 8232u);
    put16(cm + 2u, 1u);
    put16(cm + 4u, 3u);
    put16(cm + 6u, 10u);
    put32(cm + 8u, 12u);

    uint8_t *sub = cm + 12u;
    uint8_t *is32 = sub + 12u;
    put16(sub, 8u);
    put32(sub + 4u, 8220u);
    is32[0xd800u >> 3] = (uint8_t)(0x80u >> (0xd800u & 7u));
    put32(sub + 8204u, 1u);
    put32(sub + 8208u, 0xd800dc00u);
    put32(sub + 8212u, 0xd800dc00u);
    put32(sub + 8216u, 2u);

    if (!available) {
        expect_open_error_unchanged(buf, total, 16, SMAC_TTF_ERR_UNAVAILABLE);
    } else {
        smac_ttf font = {0};
        int16_t adv;
        uint32_t gid;
        CHECK(smac_ttf_open(buf, total, 16, &font) == SMAC_TTF_OK);
        CHECK(smac_ttf_measure_glyph(&font, 0x10000u, &adv, &gid) == SMAC_TTF_OK &&
              gid == 2u && adv == 12);
        check_bitmap(&font, 0x10000u, 2u, 12);
        smac_ttf_close(&font);
    }

    put32(sub + 8208u, 0xd8001234u);
    put32(sub + 8212u, 0xd8001234u);
    expect_open_error_unchanged(buf, total, 16, SMAC_TTF_ERR_INVALID);

    is32[0xd800u >> 3] = 0;
    put32(sub + 8208u, 0xd800u);
    put32(sub + 8212u, 0xd800u);
    expect_open_error_unchanged(buf, total, 16, SMAC_TTF_ERR_INVALID);
    free(buf);
}

static void test_composite_64(const uint8_t *novdmx, size_t no_len, int available)
{
    uint8_t buf[SYNTH_CAP + 512];
    memcpy(buf, novdmx, no_len);
    uint8_t *glyf = buf + no_len;
    memset(glyf, 0, 394u);
    put16(glyf, (uint16_t)-1);
    for (size_t i = 0; i < 64u; ++i) {
        uint8_t *component = glyf + 10u + 6u * i;
        put16(component, i < 63u ? 0x0022u : 0x0002u);
        put16(component + 2u, 2u);
    }
    memcpy(glyf + 394u, table_for(buf, "glyf"), 28u);
    uint8_t *glyf_dir = entry_for(buf, "glyf");
    put32(glyf_dir + 8u, (uint32_t)no_len);
    put32(glyf_dir + 12u, 422u);
    uint8_t *loca = table_for(buf, "loca");
    put16(loca, 0u);
    put16(loca + 2u, 0u);
    put16(loca + 4u, 197u);
    put16(loca + 6u, 211u);

    if (!available) {
        expect_open_error_unchanged(buf, no_len + 422u, 16, SMAC_TTF_ERR_UNAVAILABLE);
    } else {
        smac_ttf font = {0};
        CHECK(smac_ttf_open(buf, no_len + 422u, 16, &font) == SMAC_TTF_OK);
        smac_ttf_close(&font);
    }

    memmove(glyf + 400u, glyf + 394u, 28u);
    put16(glyf + 388u, 0x0022u);
    put16(glyf + 394u, 0x0002u);
    put16(glyf + 396u, 2u);
    put16(glyf + 398u, 0u);
    put32(glyf_dir + 12u, 428u);
    put16(loca + 4u, 200u);
    put16(loca + 6u, 214u);
    expect_open_error_unchanged(buf, no_len + 428u, 16, SMAC_TTF_ERR_INVALID);
}

int main(void)
{
    uint8_t novdmx[SYNTH_CAP], vdmx[SYNTH_CAP];
    size_t no_len = build_synth_ttf(novdmx, sizeof novdmx, 0);
    size_t vdmx_len = build_synth_ttf(vdmx, sizeof vdmx, 1);
    test_guards(novdmx, no_len);
    test_corruptions(vdmx, vdmx_len);
    test_invalid_hhea_preflight(novdmx, no_len);

    const char *root = getenv("SMAC_OWNER_DIR");
    int is_owner = root != NULL && *root != '\0';
    int available = smac_ttf_available();
    check_availability(available, is_owner);
    test_cmap_format14(novdmx, no_len, available);
    test_post25_and_cmap_format2(novdmx, no_len, available);
    test_cmap_format8(novdmx, no_len, available);
    test_composite_64(novdmx, no_len, available);
    test_synthetic_playable(available, novdmx, no_len, vdmx, vdmx_len);
    if (is_owner)
        test_owner(root, available);
    return EXIT_SUCCESS;
}
