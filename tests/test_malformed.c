/* SPDX-License-Identifier: GPL-3.0-or-later */
/* L5-05: bounded, synthetic negative corpus. No files or owner data are read.
 * Binary lengths always describe real storage, except SIZE_MAX probes, which
 * exercise documented file-size guards before any input bytes may be read.
 * Text has no magic, dimensions or RLE: syntax and section/body caps apply.
 * Streaming payload validation is checked when advancing a frame as well.
 */
#include "core/replay.h"
#include "fmt/amb.h"
#include "fmt/cvr.h"
#include "fmt/flc.h"
#include "fmt/map.h"
#include "fmt/mp3.h"
#include "fmt/pcx.h"
#include "fmt/sav.h"
#include "fmt/scenario_txt.h"
#include "fmt/ttf.h"
#include "fmt/txt.h"
#include "fmt/wav.h"
#include "fmt/wve.h"
#include "sim/world.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *current_case = "setup";
#define CHECK(e) do { if (!(e)) { \
    fprintf(stderr, "test_malformed:%d (%s): %s\n", __LINE__, current_case, #e); \
    exit(EXIT_FAILURE); \
} } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

typedef enum {
    TXT, PCX, CVR, MAP, SAV, WAV, MP3, AMB, WVE, FLC, TTF, DIALOG, NATIVE,
    FORMAT_COUNT
} format;

static smac_chassis chassis[] = {{.name = "C0", .speed = 1, .cost = 1}};
static smac_weapon weapons[] = {{.name = "W0", .cost = 1}};
static smac_defense defenses[] = {{.name = "D0", .defense = 1, .cost = 1}};
static smac_reactor reactors[] = {{.power = 1}};
static smac_unit_proto units[] = {{
    .name = "U0", .chassis_name = "C0", .weapon_name = "W0",
    .defense_name = "D0", .plan = 8, .cost = 1, .preq_idx = SMAC_PREQ_NONE
}};
static smac_faction factions[] = {{.file_stem = "F0"}, {.file_stem = "F1"}};
static smac_rules rules = {
    .chassis = chassis, .chassis_count = COUNT(chassis),
    .weapons = weapons, .weapon_count = COUNT(weapons),
    .defenses = defenses, .defense_count = COUNT(defenses),
    .reactors = reactors, .reactor_count = COUNT(reactors),
    .units = units, .unit_count = COUNT(units),
    .factions = factions, .faction_count = COUNT(factions)
};

typedef struct {
    smac_txt_doc txt;
    smac_dialog_script dialog;
    smac_wav wav;
    smac_map map;
    smac_world world;
    uint8_t *map_bytes, *world_bytes;
    size_t map_len, world_len;
    uint64_t world_hash;
    smac_sav_variant variant;
    size_t rejected[FORMAT_COUNT];
} corpus;

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (8u * i));
}

static void be32(uint8_t *p, uint32_t v)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (24u - 8u * i));
}

enum { WAV_BYTES = 48 };

static void make_wav(uint8_t b[WAV_BYTES])
{
    memset(b, 0, WAV_BYTES);
    memcpy(b, "RIFF", 4); put32(b + 4, WAV_BYTES - 8);
    memcpy(b + 8, "WAVEfmt ", 8); put32(b + 16, 16);
    put16(b + 20, 1); put16(b + 22, 1); put32(b + 24, 22050);
    put32(b + 28, 44100); put16(b + 32, 2); put16(b + 34, 16);
    memcpy(b + 36, "data", 4); put32(b + 40, 4);
    put16(b + 44, 0x1234); put16(b + 46, 0xfedc);
}

static void seal_native(uint8_t *p, size_t len)
{
    struct smac_replay h;
    CHECK(len >= 8);
    smac_replay_init(&h);
    smac_replay_mix_mem(&h, p, len - 8);
    uint64_t sum = smac_replay_digest(&h);
    for (unsigned i = 0; i < 8; ++i) p[len - 8 + i] = (uint8_t)(sum >> (8u * i));
}

/* Compare pointees as well as the owning structures after EVERY rejection. */
static void preserved(const corpus *c)
{
    const smac_txt_section *s = smac_txt_find_section(&c->txt, "S0");
    CHECK(c->txt.section_count == 1 && s != NULL && s->line_count == 1);
    CHECK(strcmp(s->name, "S0") == 0 && strcmp(s->lines[0], "value") == 0);
    CHECK(c->dialog.entry_count == 1);
    const smac_dialog_entry *e = &c->dialog.entries[0];
    CHECK(strcmp(e->key, "K0") == 0 && e->width_hint == 320);
    CHECK(strcmp(e->caption, "caption") == 0 && e->button_count == 1);
    CHECK(strcmp(e->buttons[0], "accept") == 0);
    CHECK(e->body_len == 4 && memcmp(e->body, "body", 5) == 0);
    CHECK(c->wav.sample_rate == 22050 && c->wav.channels == 1);
    CHECK(c->wav.bits_per_sample == 16 && c->wav.frame_count == 2);
    CHECK(c->wav.samples != NULL);
    CHECK(c->wav.samples[0] == 0x1234 && c->wav.samples[1] == -292);
    CHECK(c->map.tile_count == 60);
    uint8_t *bytes = NULL;
    size_t len = 0;
    CHECK(smac_map_encode(&c->map, &bytes, &len) == 0);
    CHECK(len == c->map_len && memcmp(bytes, c->map_bytes, len) == 0);
    free(bytes);
    bytes = NULL;
    CHECK(smac_world_hash(&c->world) == c->world_hash);
    CHECK(smac_world_save_native(&c->world, &bytes, &len) == 0);
    CHECK(len == c->world_len && memcmp(bytes, c->world_bytes, len) == 0);
    free(bytes);
}

/* Automatic storage holds only empty outputs for APIs without replacement
 * semantics (PCX/FLC). Populated replacement destinations are never copied
 * back or freed via a shallow snapshot. Optional codecs must reject during
 * preflight: an unavailable backend must not disguise malformed framing.
 */
#define REJECT_INTO(obj, call) do { \
    unsigned char before[sizeof(obj)]; \
    memcpy(before, &(obj), sizeof(obj)); \
    CHECK((call) != 0); \
    CHECK(memcmp(before, &(obj), sizeof(obj)) == 0); \
} while (0)

static void reject(corpus *c, format f, const char *label,
                   const uint8_t *p, size_t n)
{
    current_case = label;
    switch (f) {
    case TXT:
        REJECT_INTO(c->txt, smac_txt_parse(p, n, &c->txt)); break;
    case DIALOG:
        REJECT_INTO(c->dialog, smac_dialog_script_parse(p, n, &c->dialog)); break;
    case MAP:
        REJECT_INTO(c->map, smac_map_decode(p, n, &c->map)); break;
    case NATIVE:
        REJECT_INTO(c->world, smac_world_load_native(p, n, &rules, &c->world)); break;
    case PCX: {
        smac_pcx_image out = {0};
        CHECK(smac_pcx_decode(p, n, &out) != 0);
        CHECK(out.pixels == NULL);
        smac_pcx_free(&out);
        break;
    }
    case CVR: {
        smac_cvr out = {0};
        REJECT_INTO(out, smac_cvr_parse(p, n, &out));
        smac_cvr_free(&out); break;
    }
    case SAV: {
        smac_sav out = {0};
        REJECT_INTO(out, smac_sav_decode(p, n, c->variant, &out));
        smac_sav_free(&out); break;
    }
    case WAV:
        REJECT_INTO(c->wav, smac_wav_decode(p, n, &c->wav)); break;
    case MP3: {
        smac_mp3 out = {0};
        REJECT_INTO(out, smac_mp3_decode(p, n, &out) != SMAC_MP3_ERR_INVALID ? 0 : -1);
        smac_mp3_free(&out); break;
    }
    case AMB: {
        smac_amb out = {0};
        REJECT_INTO(out, smac_amb_parse(p, n, &out));
        smac_amb_free(&out); break;
    }
    case WVE: {
        smac_wve out = {0};
        REJECT_INTO(out, smac_wve_open(p, n, &out) != SMAC_WVE_ERR_INVALID ? 0 : -1);
        smac_wve_close(&out); break;
    }
    case FLC: {
        smac_flc out = {0};
        REJECT_INTO(out, smac_flc_open(p, n, &out));
        smac_flc_close(&out); break;
    }
    case TTF: {
        smac_ttf out = {0};
        REJECT_INTO(out, smac_ttf_open(p, n, 16, &out) != SMAC_TTF_ERR_INVALID ? 0 : -1);
        smac_ttf_close(&out); break;
    }
    case FORMAT_COUNT: CHECK(0); break;
    }
    ++c->rejected[f];
    preserved(c);
}

static void setup(corpus *c)
{
    static const uint8_t text[] = "#S0\nvalue\n";
    static const uint8_t dialog[] =
        "#K0\n#xs 320\n#caption caption\n#button accept\nbody\n";
    CHECK(smac_txt_parse(text, sizeof text - 1, &c->txt) == 0);
    CHECK(smac_dialog_script_parse(dialog, sizeof dialog - 1, &c->dialog) == 0);
    uint8_t audio[WAV_BYTES];
    make_wav(audio);
    CHECK(smac_wav_decode(audio, sizeof audio, &c->wav) == 0);
    smac_map_tile tiles[60] = {{{0}}};
    uint8_t abstract[2] = {17, 29};
    for (size_t i = 0; i < COUNT(tiles); ++i) {
        tiles[i].raw[0] = 4u << 5;
        tiles[i].raw[3] = 1;
        tiles[i].raw[6] = 0x80;
        tiles[i].raw[7] = 0xff;
    }
    smac_map source = {
        .version = SMAC_MAP_VERSION, .axis_x = 12, .axis_y = 10,
        .area_tiles = 60, .area_sq_root = 7, .tiles = tiles, .tile_count = 60,
        .abstract_x = 2, .abstract_y = 2, .abstract_tiles = 2,
        .abstract_area = abstract, .abstract_len = sizeof abstract
    };
    CHECK(smac_map_encode(&source, &c->map_bytes, &c->map_len) == 0);
    CHECK(smac_map_decode(c->map_bytes, c->map_len, &c->map) == 0);
    smac_world initial = {0};
    CHECK(smac_world_init_from_map(&initial, &rules, &c->map, UINT64_C(123), 2) == 0);
    CHECK(smac_world_save_native(&initial, &c->world_bytes, &c->world_len) == 0);
    CHECK(smac_world_load_native(c->world_bytes, c->world_len, &rules, &c->world) == 0);
    c->world_hash = smac_world_hash(&initial);
    smac_world_free(&initial);
    preserved(c);
}

static void common_cases(corpus *c)
{
    const uint8_t zero[32] = {0};
    for (format f = TXT; f < FORMAT_COUNT; f = (format)(f + 1)) {
        reject(c, f, "null/nonzero", NULL, 1);
        reject(c, f, "one-byte truncated or embedded NUL", zero, 1);
        reject(c, f, "short header or embedded NUL body", zero, sizeof zero);
        /* All entry points cap len before dereferencing the buffer. */
        reject(c, f, "SIZE_MAX file length", zero, SIZE_MAX);
    }
}

static void text_cases(corpus *c)
{
    static const char *const bad[] = {
        "#", "#!", "#S0!\nvalue\n", "#S0\nvalue\rbroken\n",
        "#S0\nvalue\n#S1\nvalue\n#bad!\n", "#S0\nvalue\n#"
    };
    for (size_t i = 0; i < COUNT(bad); ++i)
        reject(c, TXT, "text syntax/header/body", (const uint8_t *)bad[i], strlen(bad[i]));
    /* Dialog intentionally ignores unknown headers; reject malformed numeric
     * directives and bounded key/body/section overflows instead. */
    size_t cap = (size_t)SMAC_DIALOG_BODY_MAX_BYTES + 64;
    uint8_t *b = malloc(cap);
    CHECK(b != NULL);
    memcpy(b, "#K0\n", 4);
    memset(b + 4, 'x', cap - 4);
    reject(c, DIALOG, "oversized dialog body", b, cap);
    memset(b, 'k', SMAC_DIALOG_KEY_BYTES + 1u);
    b[0] = '#'; b[SMAC_DIALOG_KEY_BYTES + 1u] = '\n';
    reject(c, DIALOG, "oversized dialog key", b, SMAC_DIALOG_KEY_BYTES + 2u);
    free(b);
    static const uint8_t width[] = "#K0\nbody\n#xs 4294967295\n";
    reject(c, DIALOG, "overflowing width", width, sizeof width - 1);
    static const uint8_t truncated_width[] = "#K0\nbody\n#xs +";
    reject(c, DIALOG, "truncated numeric directive", truncated_width, sizeof truncated_width - 1);
    static const uint8_t nul[] = "#K0\nbody\0tail";
    reject(c, DIALOG, "corrupt dialog payload", nul, sizeof nul - 1);
    cap = ((size_t)SMAC_TXT_MAX_SECTION_LINES + 1) * 2 + 4;
    b = malloc(cap);
    CHECK(b != NULL);
    memcpy(b, "#S0\n", 4);
    for (size_t i = 4; i < cap; i += 2) { b[i] = 'x'; b[i + 1] = '\n'; }
    reject(c, TXT, "section line allocation cap", b, cap);
    free(b);
    /* Unique keys keep both parsers on their section-count paths. */
    cap = ((size_t)SMAC_DIALOG_MAX_SECTIONS + 1) * 16;
    b = malloc(cap);
    CHECK(b != NULL);
    size_t used = 0;
    for (unsigned i = 0; i <= SMAC_DIALOG_MAX_SECTIONS; ++i) {
        int n = snprintf((char *)b + used, cap - used, "#K%u\n", i);
        CHECK(n > 0 && (size_t)n < cap - used);
        used += (size_t)n;
    }
    reject(c, TXT, "text section allocation cap", b, used);
    reject(c, DIALOG, "dialog section allocation cap", b, used);
    free(b);
}

static void map_cases(corpus *c)
{
    uint8_t *b = malloc(c->map_len);
    CHECK(b != NULL);
    reject(c, MAP, "truncated map header", c->map_bytes, SMAC_MAP_HEADER_BYTES - 1);
    reject(c, MAP, "truncated tile/abstract body", c->map_bytes, c->map_len - 1);
    static const size_t fields[] = {11, 15, 19, 35, 39, 47, 2611, 2615, 2619};
    for (size_t i = 0; i < COUNT(fields); ++i) {
        memcpy(b, c->map_bytes, c->map_len);
        put32(b + fields[i], UINT32_MAX);
        reject(c, MAP, "map version/dimension/count/payload bounds", b, c->map_len);
    }
    memcpy(b, c->map_bytes, c->map_len); b[0] ^= 0xff;
    reject(c, MAP, "map magic", b, c->map_len);
    free(b);
}

static void pcx_cases(corpus *c)
{
    uint8_t b[899] = {0};
    b[0] = 10; b[1] = 5; b[2] = 1; b[3] = 8;
    b[65] = 1; put16(b + 66, 2);
    b[128] = 1; b[129] = 2; b[130] = 12;
    smac_pcx_image good = {0};
    CHECK(smac_pcx_decode(b, sizeof b, &good) == 0);
    smac_pcx_free(&good);
    reject(c, PCX, "PCX truncated header", b, 127);
    reject(c, PCX, "PCX truncated palette", b, sizeof b - 1);
    b[0] = 0; reject(c, PCX, "PCX magic", b, sizeof b); b[0] = 10;
    b[1] = 0; reject(c, PCX, "PCX version", b, sizeof b); b[1] = 5;
    put16(b + 8, UINT16_MAX);
    reject(c, PCX, "PCX oversized dimension", b, sizeof b); put16(b + 8, 0);
    put16(b + 66, UINT16_MAX);
    reject(c, PCX, "PCX oversized row", b, sizeof b); put16(b + 66, 2);
    b[128] = 0xc0; reject(c, PCX, "PCX zero RLE run", b, sizeof b);
    b[128] = 0xff; reject(c, PCX, "PCX overflowing RLE run", b, sizeof b);
    b[128] = 1; b[129] = 0xc1;
    reject(c, PCX, "PCX truncated RLE value", b, sizeof b);
}

static void wav_cases(corpus *c)
{
    uint8_t b[WAV_BYTES];
    make_wav(b);
    reject(c, WAV, "WAV truncated header", b, 11);
    reject(c, WAV, "WAV truncated samples", b, sizeof b - 1);
    put32(b + 4, sizeof b - 9);
    reject(c, WAV, "WAV incomplete data with matching RIFF size", b, sizeof b - 1);
    put32(b + 4, sizeof b - 8);
    b[0] = 0; reject(c, WAV, "WAV magic", b, sizeof b); b[0] = 'R';
    put16(b + 20, UINT16_MAX); reject(c, WAV, "WAV encoding", b, sizeof b); put16(b + 20, 1);
    put16(b + 22, UINT16_MAX); reject(c, WAV, "WAV channel allocation", b, sizeof b); put16(b + 22, 1);
    put32(b + 4, UINT32_MAX); reject(c, WAV, "WAV oversized RIFF", b, sizeof b); put32(b + 4, sizeof b - 8);
    put32(b + 16, UINT32_MAX); reject(c, WAV, "WAV oversized fmt chunk", b, sizeof b); put32(b + 16, 16);
    put32(b + 40, UINT32_MAX); reject(c, WAV, "WAV oversized data offset", b, sizeof b);
}

static void mp3_cases(corpus *c)
{
    uint8_t b[416] = {0xff, 0xf3, 0x80, 0xc4};
    memcpy(b + 208, b, 208);
    reject(c, MP3, "MP3 truncated frame header", b, 3);
    reject(c, MP3, "MP3 truncated frame body", b, sizeof b - 1);
    b[0] = 0; reject(c, MP3, "MP3 corrupt sync", b, sizeof b); b[0] = 0xff;
    b[1] = 0xeb; reject(c, MP3, "MP3 reserved version", b, sizeof b); b[1] = 0xf3;
    b[2] = 0xfc; reject(c, MP3, "MP3 reserved rate/bitrate", b, sizeof b);
    memset(b, 0, sizeof b); memcpy(b, "ID3", 3); b[3] = 4;
    memset(b + 6, 0x7f, 4);
    reject(c, MP3, "MP3 oversized tag payload offset", b, sizeof b);
    memset(b + 6, 0xff, 4);
    reject(c, MP3, "MP3 invalid synchsafe size", b, sizeof b);
}

static void flc_cases(corpus *c)
{
    uint8_t b[152] = {0};
    put32(b, sizeof b); put16(b + 4, SMAC_FLC_MAGIC); put16(b + 6, 1);
    put16(b + 8, 2); put16(b + 10, 1); put16(b + 12, 8);
    put32(b + 80, 128); put32(b + 128, 24); put16(b + 132, 0xf1fa);
    put16(b + 134, 1); put32(b + 144, 8); put16(b + 148, 16);
    b[150] = 1; b[151] = 2;
    smac_flc good = {0};
    CHECK(smac_flc_open(b, sizeof b, &good) == 0);
    CHECK(smac_flc_next_frame(&good) == 0); smac_flc_close(&good);
    reject(c, FLC, "FLC truncated header", b, 127);
    reject(c, FLC, "FLC truncated body", b, sizeof b - 1);
    put16(b + 4, 0xaf11); reject(c, FLC, "FLC magic/version", b, sizeof b); put16(b + 4, SMAC_FLC_MAGIC);
    put16(b + 8, UINT16_MAX); reject(c, FLC, "FLC oversized dimension", b, sizeof b); put16(b + 8, 2);
    put16(b + 6, UINT16_MAX); reject(c, FLC, "FLC oversized frame count", b, sizeof b); put16(b + 6, 1);
    put32(b + 128, UINT32_MAX); reject(c, FLC, "FLC oversized chunk", b, sizeof b); put32(b + 128, 24);
    put32(b + 80, UINT32_MAX); reject(c, FLC, "FLC payload offset", b, sizeof b); put32(b + 80, 128);
    /* Open indexes frame chunks; nested payloads are validated on advance. */
    put16(b + 148, 15); b[150] = 1; b[151] = 127;
    CHECK(smac_flc_open(b, sizeof b, &good) == 0);
    REJECT_INTO(good, smac_flc_next_frame(&good));
    CHECK(good.pixels[0] == 0 && good.pixels[1] == 0);
    smac_flc_close(&good);
    put32(b + 144, UINT32_MAX);
    CHECK(smac_flc_open(b, sizeof b, &good) == 0);
    REJECT_INTO(good, smac_flc_next_frame(&good));
    smac_flc_close(&good);
}

static void chunk_cases(corpus *c)
{
    /* Partial CVR tree: valid root/version followed by a source-name chunk.
     * Mutations exercise the root and nested chunk bounds independently. */
    uint8_t v[32] = {'C', 'V', 'R', 0};
    put32(v + 4, sizeof v); put32(v + 8, 0x01000000); put32(v + 12, 12);
    put32(v + 16, 0x41200000); put32(v + 20, 0x02000000); put32(v + 24, 12);
    memcpy(v + 28, "src0", 4);
    reject(c, CVR, "CVR missing palette/body", v, sizeof v);
    reject(c, CVR, "CVR truncated root", v, 7);
    reject(c, CVR, "CVR truncated body", v, sizeof v - 1);
    v[0] = 0; reject(c, CVR, "CVR magic", v, sizeof v); v[0] = 'C';
    put32(v + 16, UINT32_MAX); reject(c, CVR, "CVR version", v, sizeof v); put32(v + 16, 0x41200000);
    put32(v + 24, UINT32_MAX); reject(c, CVR, "CVR nested payload bounds", v, sizeof v); put32(v + 24, 12);
    put32(v + 12, UINT32_MAX); reject(c, CVR, "CVR oversized version chunk", v, sizeof v); put32(v + 12, 12);
    put32(v + 4, UINT32_MAX); reject(c, CVR, "CVR oversized root", v, sizeof v);

    uint8_t a[64] = {0};
    memcpy(a, "prgm", 4); put32(a + 4, 56);
    reject(c, AMB, "AMB incomplete program/body", a, sizeof a);
    reject(c, AMB, "AMB truncated header", a, 7);
    reject(c, AMB, "AMB truncated payload", a, sizeof a - 1);
    a[0] = 0; reject(c, AMB, "AMB chunk tag", a, sizeof a); a[0] = 'p';
    put32(a + 4, UINT32_MAX); reject(c, AMB, "AMB oversized chunk", a, sizeof a); put32(a + 4, 56);
    put32(a + 8, UINT32_MAX); reject(c, AMB, "AMB program index bounds", a, sizeof a); put32(a + 8, 0);
    memset(a + 12, 0xff, sizeof a - 12);
    reject(c, AMB, "AMB corrupt program payload/name", a, sizeof a);

    uint8_t w[48] = {'S', 'C', 'H', 'l', 16, 0, 0, 0, 'P', 'T', 0, 0, 0xff};
    memcpy(w + 16, "SCCl", 4); put32(w + 20, 12);
    memcpy(w + 28, "pIQT", 4); put32(w + 32, 12);
    put16(w + 36, 2); put16(w + 38, 2);
    memcpy(w + 40, "SCEl", 4); put32(w + 44, 8);
    uint8_t w_no_vid[36] = {'S', 'C', 'H', 'l', 16, 0, 0, 0, 'P', 'T', 0, 0, 0xff};
    memcpy(w_no_vid + 16, "SCCl", 4); put32(w_no_vid + 20, 12);
    memcpy(w_no_vid + 28, "SCEl", 4); put32(w_no_vid + 32, 8);
    /* No pIQT chunks: malformed with or without libavformat headers. */
    reject(c, WVE, "WVE missing video body", w_no_vid, sizeof w_no_vid);
    reject(c, WVE, "WVE truncated header", w, 7);
    reject(c, WVE, "WVE truncated chunk body", w, sizeof w - 1);
    w[0] = 0; reject(c, WVE, "WVE magic/tag", w, sizeof w); w[0] = 'S';
    put32(w + 4, UINT32_MAX); reject(c, WVE, "WVE oversized header chunk", w, sizeof w); put32(w + 4, 16);
    put32(w + 24, UINT32_MAX); reject(c, WVE, "WVE oversized frame count", w, sizeof w); put32(w + 24, 0);
    put16(w + 36, UINT16_MAX); put16(w + 38, UINT16_MAX);
    reject(c, WVE, "WVE oversized dimensions", w, sizeof w);
    put32(w + 32, UINT32_MAX); reject(c, WVE, "WVE payload bounds", w, sizeof w);
}

static void ttf_cases(corpus *c)
{
    uint8_t b[160] = {0, 1, 0, 0, 0, 9};
    memcpy(b + 12, "cmap", 4); be32(b + 20, 156); be32(b + 24, 4);
    reject(c, TTF, "TTF incomplete directory", b, sizeof b);
    reject(c, TTF, "TTF truncated header", b, 11);
    reject(c, TTF, "TTF truncated directory body", b, 155);
    b[0] = 1; reject(c, TTF, "TTF version", b, sizeof b); b[0] = 0;
    b[4] = 0xff; b[5] = 0xff;
    reject(c, TTF, "TTF oversized table count", b, sizeof b); b[4] = 0; b[5] = 9;
    be32(b + 20, UINT32_MAX); reject(c, TTF, "TTF corrupt table offset", b, sizeof b); be32(b + 20, 156);
    be32(b + 24, UINT32_MAX); reject(c, TTF, "TTF overflowing table extent", b, sizeof b);
}

static void sav_cases(corpus *c)
{
    /* A bounded header plus an embedded synthetic map, for both variants. */
    for (unsigned variant = 0; variant < 2; ++variant) {
        c->variant = (smac_sav_variant)variant;
        size_t off = variant ? SMAC_SAV_MAP_OFFSET_SMAX : SMAC_SAV_MAP_OFFSET_SMAC;
        size_t len = off + c->map_len - 15;
        uint8_t *b = calloc(len, 1);
        CHECK(b != NULL);
        const uint8_t sig[8] = {0x54, 0x45, 0x52, 0x52, 0x41, 0x4e, 0, 0x1a};
        memcpy(b, sig, sizeof sig); put32(b + 8, SMAC_SAV_VERSION);
        memcpy(b + off, c->map_bytes + 15, c->map_len - 15);
        reject(c, SAV, "SAV missing records/tail", b, len);
        reject(c, SAV, "SAV truncated header", b, 11);
        reject(c, SAV, "SAV truncated map body", b, len - 1);
        b[0] = 0; reject(c, SAV, "SAV magic", b, len); b[0] = sig[0];
        put32(b + 8, UINT32_MAX); reject(c, SAV, "SAV version", b, len); put32(b + 8, SMAC_SAV_VERSION);
        size_t h = variant ? SMAC_SAV_SMAX_HEADER_SHIFT : 0;
        put32(b + h + 68, UINT32_MAX); reject(c, SAV, "SAV oversized vehicle allocation", b, len); put32(b + h + 68, 0);
        put32(b + h + 72, UINT32_MAX); reject(c, SAV, "SAV oversized base allocation", b, len); put32(b + h + 72, 0);
        put32(b + off, UINT32_MAX); reject(c, SAV, "SAV oversized embedded dimensions", b, len);
        free(b);
    }
}

static void native_cases(corpus *c)
{
    uint8_t *b = malloc(c->world_len);
    CHECK(b != NULL);
    reject(c, NATIVE, "native truncated header", c->world_bytes, 104);
    reject(c, NATIVE, "native truncated body/checksum", c->world_bytes, c->world_len - 1);
    /* Version, axes, landmark/tile/prototype/unit/base allocation counts.
     * Recompute the public FNV checksum so bounds checks beyond it run. */
    static const size_t fields[] = {8, 69, 73, 77, 81, 85, 89, 93};
    for (size_t i = 0; i < COUNT(fields); ++i) {
        memcpy(b, c->world_bytes, c->world_len);
        put32(b + fields[i], UINT32_MAX); seal_native(b, c->world_len);
        reject(c, NATIVE, "native version/dimension/allocation bounds", b, c->world_len);
    }
    memcpy(b, c->world_bytes, c->world_len); b[0] ^= 0xff; seal_native(b, c->world_len);
    reject(c, NATIVE, "native magic", b, c->world_len);
    memcpy(b, c->world_bytes, c->world_len); b[c->world_len - 1] ^= 1;
    reject(c, NATIVE, "native checksum", b, c->world_len);
    /* Header (105 bytes) precedes 13-byte tiles when no landmarks exist.
     * Toggle the first tile's base item without adding a base record. */
    CHECK(c->world.landmark_count == 0 && c->world.tile_count > 0);
    memcpy(b, c->world_bytes, c->world_len);
    put32(b + 105 + 9, c->world.tiles[0].items ^ SMAC_ITEM_BASE);
    seal_native(b, c->world_len);
    reject(c, NATIVE, "native inconsistent tile/base records", b, c->world_len);
    memcpy(b, c->world_bytes, c->world_len); b[c->world_len - 12] = 1; seal_native(b, c->world_len);
    reject(c, NATIVE, "native custom payload mask", b, c->world_len);
    memcpy(b, c->world_bytes, c->world_len); b[c->world_len - 11] = 2; seal_native(b, c->world_len);
    reject(c, NATIVE, "native invalid scenario flag", b, c->world_len);
    memcpy(b, c->world_bytes, c->world_len); seal_native(b, c->world_len - 1);
    reject(c, NATIVE, "native incomplete body with valid checksum", b, c->world_len - 1);
    free(b);
}

int main(void)
{
    corpus c = {0};
    setup(&c);
    common_cases(&c);
    text_cases(&c);
    map_cases(&c);
    pcx_cases(&c);
    wav_cases(&c);
    mp3_cases(&c);
    flc_cases(&c);
    chunk_cases(&c);
    ttf_cases(&c);
    sav_cases(&c);
    native_cases(&c);
    for (size_t i = 0; i < FORMAT_COUNT; ++i) CHECK(c.rejected[i] >= 8);
    smac_txt_free(&c.txt);
    smac_dialog_script_free(&c.dialog);
    smac_wav_free(&c.wav);
    smac_map_free(&c.map);
    smac_world_free(&c.world);
    free(c.map_bytes);
    free(c.world_bytes);
    puts("malformed: all parser and native persistence cases rejected");
    return EXIT_SUCCESS;
}
