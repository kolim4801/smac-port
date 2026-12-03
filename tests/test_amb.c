/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/amb.h"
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

typedef struct {
    uint8_t *data;
    size_t len;
    size_t cap;
    int failed;
} byte_buffer;

static void append(byte_buffer *buf, const void *data, size_t len)
{
    if (buf->failed || len == 0u)
        return;
    if (len > buf->cap - buf->len) {
        size_t cap = 2u * buf->cap + len;
        uint8_t *next = realloc(buf->data, cap);

        if (next == NULL) {
            buf->failed = 1;
            return;
        }
        buf->data = next;
        buf->cap = cap;
    }
    memcpy(buf->data + buf->len, data, len);
    buf->len += len;
}

static void put_u32(uint8_t *dst, uint32_t value, int big_endian)
{
    for (size_t i = 0; i < 4u; ++i)
        dst[big_endian ? 3u - i : i] = (uint8_t)(value >> (8u * i));
}

static void append_le32(byte_buffer *buf, uint32_t value)
{
    uint8_t bytes[4];

    put_u32(bytes, value, 0);
    append(buf, bytes, sizeof bytes);
}

static size_t begin_chunk(byte_buffer *buf, const char *tag)
{
    size_t offset = buf->len;

    append(buf, tag, 4u);
    append_le32(buf, 0u);
    return offset;
}

static void end_chunk(byte_buffer *buf, size_t offset, int big_endian)
{
    if (!buf->failed)
        put_u32(buf->data + offset + 4u, (uint32_t)(buf->len - offset - 8u),
                big_endian);
}

static void append_name(byte_buffer *buf, const char *name)
{
    append(buf, name, strlen(name) + 1u);
}

enum { PRGM0, PRGM5, KMAP0, KMAP1, TRAK0, TRAK1, GLBL, MTHD, MTRK0, MTRK1, END };

static const int32_t params[] = {INT32_MIN, -1, -32769, 0, 256, INT32_MAX};
static const uint8_t midi_header[] = {0, 1, 0, 2, 0, 120};
static const uint8_t tempo_track[] = {
    0x81, 0x00, 0xff, 0x51, 3, 0x07, 0xa1, 0x20,
    0, 0xff, 0x2f, 0
};
static const uint8_t note_track[] = {
    0, 0xc0, 5,
    0x81, 0x80, 0x00, 0x90, 60, 100,
    1, 61, 90,
    2, 60, 0,
    0, 0xf0, 2, 0x01, 0xf7,
    0, 0xff, 0x2f, 0
};

static void build_amb(byte_buffer *buf, size_t offsets[END + 1],
                      size_t tracks, uint32_t entry_size)
{
    buf->len = 0u;
    for (size_t i = 0; i < 2u; ++i) {
        size_t start = offsets[PRGM0 + i] = begin_chunk(buf, "prgm");

        append_le32(buf, (uint32_t)(5u * i));
        for (size_t j = 0; j < sizeof params / sizeof params[0]; ++j)
            append_le32(buf, (uint32_t)params[j]);
        append_name(buf, i == 0u ? "a.wav" : "b");
        if (i != 0u)
            append_name(buf, "m");
        end_chunk(buf, start, 0);
    }
    for (size_t i = 0; i < 2u; ++i) {
        size_t start = offsets[KMAP0 + i] = begin_chunk(buf, "kmap");

        append_le32(buf, 1u);
        append_le32(buf, 0x12345678u);
        append_le32(buf, 3u);
        append_name(buf, "m");
        append_le32(buf, 1u);
        append_le32(buf, 12u);
        append_le32(buf, 64u);
        append_le32(buf, 60u);
        append_le32(buf, (uint32_t)(17u + i));
        append_name(buf, i == 0u ? "b.wav" : "c.wav");
        append_le32(buf, (uint32_t)(200u + i));
        end_chunk(buf, start, 0);
    }
    for (size_t i = 0; i < 2u; ++i) {
        offsets[TRAK0 + i] = buf->len;
        if (i < tracks) {
            size_t start = begin_chunk(buf, "trak");

            append_le32(buf, (uint32_t)i);
            append_le32(buf, (uint32_t)(-2 - (int32_t)i));
            append_le32(buf, i == 0u ? (uint32_t)INT32_MIN : 42u);
            end_chunk(buf, start, 0);
        }
    }

    offsets[GLBL] = begin_chunk(buf, "glbl");
    append_le32(buf, 9u);
    append_le32(buf, entry_size);
    append_le32(buf, 1u);
    append_le32(buf, 10u);
    for (uint32_t i = 0; i < entry_size / 4u; ++i)
        append_le32(buf, (uint32_t)(-1 - (int32_t)i));
    end_chunk(buf, offsets[GLBL], 0);

    offsets[MTHD] = begin_chunk(buf, "MThd");
    append(buf, midi_header, sizeof midi_header);
    end_chunk(buf, offsets[MTHD], 1);
    offsets[MTRK0] = begin_chunk(buf, "MTrk");
    append(buf, tempo_track, sizeof tempo_track);
    end_chunk(buf, offsets[MTRK0], 1);
    offsets[MTRK1] = begin_chunk(buf, "MTrk");
    append(buf, note_track, sizeof note_track);
    end_chunk(buf, offsets[MTRK1], 1);
    offsets[END] = buf->len;
}

static int check_fields(const smac_amb *amb, size_t tracks, uint32_t entry_size)
{
    int result = 1;

    CHECK(amb->program_count == 2u && amb->keymap_count == 2u);
    CHECK(amb->zone_count == 2u && amb->track_def_count == tracks);
    CHECK(amb->programs != NULL && amb->keymaps != NULL && amb->zones != NULL);
    CHECK((amb->track_defs != NULL) == (tracks != 0u));
    for (size_t i = 0; i < 2u; ++i) {
        const smac_amb_program *prog = &amb->programs[i];
        const smac_amb_keymap *map = &amb->keymaps[i];
        const smac_amb_zone *zone = &amb->zones[i];

        CHECK(prog->midi_program == (int32_t)(5u * i));
        CHECK(prog->has_keymap == (int)i && prog->keymap_index == (int32_t)i - 1);
        CHECK(strcmp(prog->name, i == 0u ? "a.wav" : "b") == 0);
        CHECK(strcmp(prog->keymap_name, i == 0u ? "" : "m") == 0);
        for (size_t j = 0; j < sizeof params / sizeof params[0]; ++j)
            CHECK(prog->params[j] == params[j]);

        CHECK(map->header[0] == 1u && map->header[1] == 0x12345678u);
        CHECK(map->header[2] == 3u && map->release_ms == 200u + i);
        CHECK(map->zone_offset == i && map->zone_count == 1u);
        CHECK(strcmp(map->name, "m") == 0);
        CHECK(zone->lo_key == 60u && zone->hi_key == 64u && zone->flags == 17u + i);
        CHECK(strcmp(zone->wav_path, i == 0u ? "b.wav" : "c.wav") == 0);
    }
    for (size_t i = 0; i < tracks; ++i) {
        CHECK(amb->track_defs[i].track_index == (int32_t)i);
        CHECK(amb->track_defs[i].flags == -2 - (int32_t)i);
        CHECK(amb->track_defs[i].param == (i == 0u ? INT32_MIN : 42));
    }
    CHECK(amb->global_header[0] == 9u && amb->global_header[1] == entry_size);
    CHECK(amb->global_header[2] == 1u && amb->global_header[3] == 10u);
    CHECK(amb->global_entry_count == 1u && amb->global_entries != NULL);
    CHECK(amb->global_entries[0].word_count == entry_size / 4u);
    for (uint32_t i = 0; i < SMAC_AMB_MAX_GLOBAL_WORDS; ++i)
        CHECK(amb->global_entries[0].words[i] ==
              (i < entry_size / 4u ? -1 - (int32_t)i : 0));

    CHECK(amb->midi_format == 1u && amb->midi_division == 120u);
    CHECK(amb->midi_track_count == 2u && amb->midi_tracks != NULL);
    CHECK(amb->midi_bytes != NULL && amb->midi_size == 30u + sizeof tempo_track + sizeof note_track);
    CHECK(amb->midi_tracks[0].offset == 22u && amb->midi_tracks[0].length == sizeof tempo_track);
    CHECK(amb->midi_tracks[0].event_count == 2u && amb->midi_tracks[0].tempo_event_count == 1u);
    CHECK(amb->midi_tracks[0].note_on_count == 0u && amb->midi_tracks[0].program_change_count == 0u);
    CHECK(amb->midi_tracks[1].offset == 30u + sizeof tempo_track);
    CHECK(amb->midi_tracks[1].length == sizeof note_track && amb->midi_tracks[1].event_count == 6u);
    CHECK(amb->midi_tracks[1].note_on_count == 2u && amb->midi_tracks[1].program_change_count == 1u);
    CHECK(amb->midi_tracks[1].tempo_event_count == 0u);
    result = 0;

cleanup:
    return result;
}

static int test_amb_round_trip(void)
{
    byte_buffer buf = {0}, midi = {0};
    size_t offsets[END + 1];
    smac_amb amb = {0}, guard = {0};
    smac_amb_keymap keymap;
    smac_amb_program bad_program;
    const smac_amb_program *direct, *mapped;
    int result = 1;

    build_amb(&buf, offsets, 2u, 32u);
    CHECK(!buf.failed);
    append(&midi, buf.data + offsets[MTHD], buf.len - offsets[MTHD]);
    CHECK(!midi.failed);
    CHECK(smac_amb_parse(buf.data, buf.len, &amb) == SMAC_AMB_OK);
    memset(buf.data, 0xa5, buf.len);
    CHECK(check_fields(&amb, 2u, 32u) == 0);
    CHECK(amb.midi_size == midi.len && memcmp(amb.midi_bytes, midi.data, midi.len) == 0);

    direct = smac_amb_find_program(&amb, 0);
    mapped = smac_amb_find_program(&amb, 5);
    CHECK(direct == &amb.programs[0] && mapped == &amb.programs[1]);
    CHECK(smac_amb_find_program(NULL, 0) == NULL);
    CHECK(smac_amb_find_program(&guard, 0) == NULL);
    CHECK(smac_amb_find_program(&amb, 1) == NULL);
    CHECK(smac_amb_find_program(&amb, -1) == NULL);
    CHECK(smac_amb_find_program(&amb, 128) == NULL);
    CHECK(smac_amb_find_zone(&amb, direct, 60u) == NULL);
    CHECK(smac_amb_find_zone(&amb, mapped, 60u) == &amb.zones[0]);
    CHECK(smac_amb_find_zone(&amb, mapped, 64u) == &amb.zones[0]);
    CHECK(smac_amb_find_zone(&amb, mapped, 59u) == NULL);
    CHECK(smac_amb_find_zone(&amb, mapped, 65u) == NULL);
    CHECK(smac_amb_find_zone(NULL, mapped, 60u) == NULL);
    CHECK(smac_amb_find_zone(&amb, NULL, 60u) == NULL);
    CHECK(smac_amb_find_zone(&guard, mapped, 60u) == NULL);
    CHECK(smac_amb_find_zone(&amb, mapped, 128u) == NULL);
    bad_program = *mapped;
    bad_program.keymap_index = -1;
    CHECK(smac_amb_find_zone(&amb, &bad_program, 60u) == NULL);
    bad_program.keymap_index = (int32_t)amb.keymap_count;
    CHECK(smac_amb_find_zone(&amb, &bad_program, 60u) == NULL);

    guard = amb;
    guard.program_count = SMAC_AMB_MAX_PROGRAMS + 1u;
    CHECK(smac_amb_find_program(&guard, 0) == NULL);
    keymap = amb.keymaps[0];
    guard.keymaps = &keymap;
    guard.keymap_count = 1u;
    keymap.zone_offset = (uint32_t)guard.zone_count + 1u;
    CHECK(smac_amb_find_zone(&guard, mapped, 60u) == NULL);
    keymap.zone_offset = (uint32_t)guard.zone_count;
    CHECK(smac_amb_find_zone(&guard, mapped, 60u) == NULL);

    build_amb(&buf, offsets, 0u, 36u);
    CHECK(!buf.failed);
    CHECK(smac_amb_parse(buf.data, buf.len, &amb) == SMAC_AMB_OK);
    CHECK(check_fields(&amb, 0u, 36u) == 0);
    CHECK(amb.midi_size == midi.len && memcmp(amb.midi_bytes, midi.data, midi.len) == 0);

    size_t header_end = offsets[MTHD] + 14u;

    midi.len = 0u;
    append(&midi, buf.data, header_end);
    append(&midi, (const uint8_t[2]){0}, 2u);
    append(&midi, buf.data + header_end, buf.len - header_end);
    CHECK(!midi.failed);
    put_u32(midi.data + offsets[MTHD] + 4u, 8u, 1);
    CHECK(smac_amb_parse(midi.data, midi.len, &amb) == SMAC_AMB_OK);
    CHECK(amb.midi_track_count == 2u);
    CHECK(amb.midi_tracks[0].offset == 24u);

    static const uint8_t sequence_number[] = {0, 0xff, 0x00, 2, 0, 1};
    static const uint8_t time_signature[] = {0, 0xff, 0x58, 5, 4, 2, 24, 8, 0};
    static const uint8_t split_sysex[] = {
        0, 0xf0, 1, 0x01,
        0, 0xff, 0x01, 1, 'x',
        0, 0xf7, 1, 0xf7
    };
    const size_t track0_data = offsets[MTRK0] + 8u;
    const size_t track0_eot = offsets[MTRK1] - 4u;

    midi.len = 0u;
    append(&midi, buf.data, track0_data);
    append(&midi, sequence_number, sizeof sequence_number);
    append(&midi, buf.data + track0_data, track0_eot - track0_data);
    append(&midi, time_signature, sizeof time_signature);
    append(&midi, split_sysex, sizeof split_sysex);
    append(&midi, buf.data + track0_eot, offsets[MTRK1] - track0_eot);
    end_chunk(&midi, offsets[MTRK0], 1);
    append(&midi, buf.data + offsets[MTRK1], buf.len - offsets[MTRK1]);
    CHECK(!midi.failed);
    CHECK(smac_amb_parse(midi.data, midi.len, &amb) == SMAC_AMB_OK);
    result = 0;

cleanup:
    smac_amb_free(&amb);
    free(midi.data);
    free(buf.data);
    return result;
}

static int expect_invalid(const uint8_t *data, size_t len, smac_amb *preserved)
{
    unsigned char before[sizeof *preserved];
    int result = 1;

    memcpy(before, preserved, sizeof before);
    CHECK(smac_amb_parse(data, len, preserved) == SMAC_AMB_ERR_INVALID);
    CHECK(memcmp(before, preserved, sizeof before) == 0);
    result = 0;

cleanup:
    return result;
}

static int test_amb_invalid(void)
{
    static const unsigned section_orders[][END + 2] = {
        {KMAP0, PRGM0, PRGM5, KMAP1, TRAK0, TRAK1, GLBL, MTHD, MTRK0, MTRK1, END},
        {PRGM0, KMAP0, PRGM5, KMAP1, TRAK0, TRAK1, GLBL, MTHD, MTRK0, MTRK1, END},
        {PRGM0, PRGM5, KMAP0, TRAK0, KMAP1, TRAK1, GLBL, MTHD, MTRK0, MTRK1, END},
        {PRGM0, PRGM5, KMAP0, KMAP1, TRAK0, TRAK1, GLBL, GLBL, MTHD, MTRK0, MTRK1, END},
        {KMAP0, KMAP1, TRAK0, TRAK1, GLBL, MTHD, MTRK0, MTRK1, END},
        {PRGM0, TRAK0, TRAK1, GLBL, MTHD, MTRK0, MTRK1, END},
        {PRGM0, PRGM5, KMAP0, KMAP1, TRAK0, TRAK1, MTHD, MTRK0, MTRK1, END},
        {PRGM0, PRGM5, KMAP0, KMAP1, TRAK0, TRAK1, GLBL, MTRK0, MTRK1, END}
    };
    static const struct {
        unsigned chunk;
        size_t offset;
        uint32_t value;
        int big_endian;
    } words[] = {
        {PRGM0, 4u, 29u, 0},          /* Chunk length */
        {PRGM0, 8u, UINT32_MAX, 0},    /* MIDI program */
        {PRGM0, 8u, 128u, 0},
        {PRGM5, 8u, 0u, 0},
        {KMAP0, 22u, 0u, 0},          /* Zone count */
        {KMAP0, 26u, 8u, 0},          /* Zone header size */
        {KMAP0, 30u, 128u, 0},        /* High key */
        {KMAP0, 34u, 65u, 0},         /* Low key */
        {TRAK0, 4u, 8u, 0},           /* Chunk length */
        {TRAK0, 8u, UINT32_MAX, 0},    /* Track index */
        {TRAK1, 8u, 0u, 0},
        {TRAK1, 8u, 2u, 0},
        {GLBL, 12u, 28u, 0},          /* Entry size */
        {GLBL, 12u, 40u, 0},
        {GLBL, 16u, 0u, 0},           /* Entry count */
        {GLBL, 4u, 52u, 0},           /* Chunk length */
        {GLBL, 4u, 44u, 0},
        {MTHD, 4u, 7u, 1},            /* Header length */
        {MTHD, 4u, 5u, 1}
    };
    static const struct {
        unsigned chunk;
        size_t offset;
        uint8_t value;
    } bytes[] = {
        {KMAP1, 0u, '?'},             /* Unknown chunk tag */
        {PRGM0, 36u, 0x1f},           /* Program name */
        {PRGM0, 36u, 0x7f},
        {PRGM0, 36u, 0},
        {PRGM0, 40u, 'x'},            /* a.wax */
        {PRGM5, 38u, 'x'},            /* Keymap name */
        {KMAP0, 42u, 0x1f},           /* WAV path */
        {KMAP0, 46u, 'x'},            /* b.wax */
        {MTHD, 9u, 0},               /* MIDI format */
        {MTHD, 9u, 2},
        {MTHD, 11u, 0},              /* Track count */
        {MTHD, 13u, 0},              /* Division */
        {MTRK1, 0u, '?'}             /* Track tag */
    };
    static const struct {
        size_t len;
        uint8_t events[12];
    } bad_events[] = {
        {5u, {0x81, 0x81, 0x81, 0x81, 0x00}},                    /* VLQ */
        {3u, {0, 60, 100}},                                       /* Running status */
        {11u, {0, 0x90, 60, 100, 0, 0xff, 1, 0, 0, 61, 90}},   /* After meta */
        {11u, {0, 0x90, 60, 100, 0, 0xf0, 1, 0xf7, 0, 61, 90}}, /* After SysEx */
        {4u, {0, 0x90, 60, 0x80}},                               /* Channel data */
        {3u, {0, 0xf1, 0}},                                      /* Undefined status */
        {2u, {0, 0xf8}},
        {4u, {0, 0xff, 0x80, 0}},                                /* Meta type */
        {4u, {0, 0xff, 0x2f, 0}},                                /* Bytes after EOT */
        {9u, {0, 0xff, 0x54, 5, 0x60, 0, 0, 0, 0}},              /* SMPTE Offset in track 1 */
        {5u, {0, 0xff, 0x59, 1, 0}},                             /* Short Key Signature */
        {6u, {0, 0xff, 0x59, 2, 8, 0}},                          /* Out-of-range Key Signature */
        {4u, {0, 0xff, 0x20, 0}},                                /* Short MIDI Channel Prefix */
        {6u, {0, 0xff, 0x00, 2, 0, 1}},                          /* Sequence Number in track 1 */
        {7u, {0, 0xff, 0x51, 3, 0x07, 0xa1, 0x20}},              /* Set Tempo in track 1 */
        {8u, {0, 0xff, 0x58, 4, 4, 2, 24, 8}},                   /* Time Signature in track 1 */
        {4u, {0, 0xf0, 1, 0x01}},                                /* Unfinished SysEx at EOT */
        {5u, {0, 0xf0, 2, 0xf7, 0x01}}                           /* Embedded F7 in SysEx */
    };
    static const struct {
        size_t len;
        uint8_t events[20];
    } bad_track0_events[] = {
        {6u, {0, 0xff, 0x51, 2, 0x07, 0xa1}},                    /* Tempo length */
        {7u, {0, 0xff, 0x51, 3, 0, 0, 0}},                       /* Zero tempo */
        {4u, {0, 0xff, 0x58, 0}},                                /* Empty Time Signature */
        {8u, {0, 0xff, 0x58, 4, 0, 2, 24, 8}},                   /* Zero numerator */
        {6u, {0, 0xff, 0x54, 2, 0, 0}},                          /* Short SMPTE Offset */
        {9u, {0, 0xff, 0x54, 5, 0x00, 60, 0, 0, 0}},             /* SMPTE minute 60 */
        {9u, {0, 0xff, 0x54, 5, 0x00, 0, 0, 24, 0}},             /* SMPTE frame 24 at 24 fps */
        {9u, {0, 0xff, 0x54, 5, 0x80, 0, 0, 0, 0}},              /* SMPTE bit 7 set */
        {5u, {0, 0xff, 0x00, 1, 0}},                             /* Bad Sequence Number length */
        {9u, {0, 0xff, 0x54, 5, 0x40, 1, 0, 0, 0}},               /* Invalid drop-frame number */
        /* Duplicate Sequence Number at tick 0 */
        {12u, {0, 0xff, 0x00, 2, 0, 1, 0, 0xff, 0x00, 2, 0, 2}},
        /* Duplicate SMPTE Offset at tick 0 */
        {18u, {0, 0xff, 0x54, 5, 0x60, 0, 0, 0, 0,
               0, 0xff, 0x54, 5, 0x60, 0, 1, 0, 0}}
    };
    static const uint8_t eot[] = {0, 0xff, 0x2f, 0};
    static const uint8_t nonempty_eot[] = {0, 0xff, 0x2f, 1, 0};
    static const uint8_t overlong_eot[] = {0, 0xff, 0x2f, 0x80, 0x00};
    static const char *const unsafe_paths[] = {
        "/a.wav", "C:a.wav", "../a.wav", "fx/.wav"
    };
    static const uint8_t delayed_sequence_number[] = {1, 0xff, 0x00, 2, 0, 1};
    static const uint8_t empty_sequence_number[] = {0, 0xff, 0x00, 0};
    byte_buffer valid = {0}, bad = {0};
    size_t offsets[END + 1], start;
    smac_amb preserved = {0};
    uint8_t dummy = 0;
    char long_name[SMAC_AMB_MAX_NAME + 1u];
    int result = 1;

    build_amb(&valid, offsets, 2u, 32u);
    CHECK(!valid.failed);
    CHECK(smac_amb_parse(valid.data, valid.len, &preserved) == SMAC_AMB_OK);
    CHECK(expect_invalid(NULL, valid.len, &preserved) == 0);
    CHECK(smac_amb_parse(valid.data, valid.len, NULL) == SMAC_AMB_ERR_INVALID);
    CHECK(expect_invalid(&dummy, SMAC_AMB_MAX_FILE_BYTES + 1u, &preserved) == 0);
    for (size_t len = 0; len < valid.len; ++len) {
        if (expect_invalid(valid.data, len, &preserved) != 0) {
            fprintf(stderr, "AMB truncation length %zu\n", len);
            goto cleanup;
        }
    }

    append(&bad, valid.data, valid.len);
    append(&bad, &dummy, 1u);
    CHECK(!bad.failed && expect_invalid(bad.data, bad.len, &preserved) == 0);

    for (size_t i = 0; i < sizeof section_orders / sizeof section_orders[0]; ++i) {
        bad.len = 0u;
        for (size_t j = 0; section_orders[i][j] != END; ++j) {
            unsigned chunk = section_orders[i][j];

            append(&bad, valid.data + offsets[chunk],
                   offsets[chunk + 1u] - offsets[chunk]);
        }
        CHECK(!bad.failed && expect_invalid(bad.data, bad.len, &preserved) == 0);
    }

    for (size_t i = 0; i < sizeof words / sizeof words[0]; ++i) {
        memcpy(bad.data, valid.data, valid.len);
        put_u32(bad.data + offsets[words[i].chunk] + words[i].offset,
                words[i].value, words[i].big_endian);
        CHECK(expect_invalid(bad.data, valid.len, &preserved) == 0);
    }
    for (size_t i = 0; i < sizeof bytes / sizeof bytes[0]; ++i) {
        memcpy(bad.data, valid.data, valid.len);
        bad.data[offsets[bytes[i].chunk] + bytes[i].offset] = bytes[i].value;
        CHECK(expect_invalid(bad.data, valid.len, &preserved) == 0);
    }
    memcpy(bad.data, valid.data, valid.len);
    bad.data[offsets[MTHD] + 12u] = 0x80;
    bad.data[offsets[MTHD] + 13u] = 0;
    CHECK(expect_invalid(bad.data, valid.len, &preserved) == 0);

    memset(long_name, 'a', sizeof long_name - 1u);
    memcpy(long_name + SMAC_AMB_MAX_NAME - 4u, ".wav", 5u);
    bad.len = 0u;
    append(&bad, valid.data, offsets[PRGM0] + 36u);
    append_name(&bad, long_name);
    end_chunk(&bad, offsets[PRGM0], 0);
    append(&bad, valid.data + offsets[PRGM5], valid.len - offsets[PRGM5]);
    CHECK(!bad.failed && expect_invalid(bad.data, bad.len, &preserved) == 0);

    for (size_t i = 0; i < sizeof unsafe_paths / sizeof unsafe_paths[0]; ++i) {
        bad.len = 0u;
        append(&bad, valid.data, offsets[PRGM0] + 36u);
        append_name(&bad, unsafe_paths[i]);
        end_chunk(&bad, offsets[PRGM0], 0);
        append(&bad, valid.data + offsets[PRGM5], valid.len - offsets[PRGM5]);
        CHECK(!bad.failed && expect_invalid(bad.data, bad.len, &preserved) == 0);
    }

    bad.len = 0u;
    append(&bad, valid.data, offsets[KMAP0] + 42u);
    append_name(&bad, "../b.wav");
    append(&bad, valid.data + offsets[KMAP1] - 4u, 4u);
    end_chunk(&bad, offsets[KMAP0], 0);
    append(&bad, valid.data + offsets[KMAP1], valid.len - offsets[KMAP1]);
    CHECK(!bad.failed && expect_invalid(bad.data, bad.len, &preserved) == 0);

    bad.len = 0u;
    append(&bad, valid.data, offsets[KMAP0]);
    append_name(&bad, "extra");
    end_chunk(&bad, offsets[PRGM5], 0);
    append(&bad, valid.data + offsets[KMAP0], valid.len - offsets[KMAP0]);
    CHECK(!bad.failed && expect_invalid(bad.data, bad.len, &preserved) == 0);

    bad.len = 0u;
    append(&bad, valid.data, offsets[KMAP1] - 4u);
    append(&bad, &dummy, 1u);
    append(&bad, valid.data + offsets[KMAP1] - 4u, 4u);
    end_chunk(&bad, offsets[KMAP0], 0);
    append(&bad, valid.data + offsets[KMAP1], valid.len - offsets[KMAP1]);
    CHECK(!bad.failed && expect_invalid(bad.data, bad.len, &preserved) == 0);

    bad.len = 0u;
    append(&bad, valid.data, valid.len - sizeof eot);
    end_chunk(&bad, offsets[MTRK1], 1);
    CHECK(!bad.failed && expect_invalid(bad.data, bad.len, &preserved) == 0);

    append(&bad, nonempty_eot, sizeof nonempty_eot);
    end_chunk(&bad, offsets[MTRK1], 1);
    CHECK(!bad.failed && expect_invalid(bad.data, bad.len, &preserved) == 0);

    bad.len = 0u;
    append(&bad, valid.data, valid.len - sizeof eot);
    append(&bad, overlong_eot, sizeof overlong_eot);
    end_chunk(&bad, offsets[MTRK1], 1);
    CHECK(!bad.failed && expect_invalid(bad.data, bad.len, &preserved) == 0);

    for (size_t i = 0; i < sizeof bad_events / sizeof bad_events[0]; ++i) {
        bad.len = 0u;
        append(&bad, valid.data, offsets[MTRK1]);
        start = begin_chunk(&bad, "MTrk");
        append(&bad, bad_events[i].events, bad_events[i].len);
        append(&bad, eot, sizeof eot);
        end_chunk(&bad, start, 1);
        CHECK(!bad.failed && expect_invalid(bad.data, bad.len, &preserved) == 0);
    }

    for (size_t i = 0; i < sizeof bad_track0_events / sizeof bad_track0_events[0]; ++i) {
        bad.len = 0u;
        append(&bad, valid.data, offsets[MTRK0]);
        start = begin_chunk(&bad, "MTrk");
        append(&bad, bad_track0_events[i].events, bad_track0_events[i].len);
        append(&bad, eot, sizeof eot);
        end_chunk(&bad, start, 1);
        append(&bad, valid.data + offsets[MTRK1], valid.len - offsets[MTRK1]);
        CHECK(!bad.failed && expect_invalid(bad.data, bad.len, &preserved) == 0);
    }

    bad.len = 0u;
    append(&bad, valid.data, offsets[MTRK0]);
    start = begin_chunk(&bad, "MTrk");
    append(&bad, delayed_sequence_number, sizeof delayed_sequence_number);
    append(&bad, eot, sizeof eot);
    end_chunk(&bad, start, 1);
    append(&bad, valid.data + offsets[MTRK1], valid.len - offsets[MTRK1]);
    CHECK(!bad.failed && expect_invalid(bad.data, bad.len, &preserved) == 0);

    bad.len = 0u;
    append(&bad, valid.data, offsets[MTRK0]);
    start = begin_chunk(&bad, "MTrk");
    append(&bad, empty_sequence_number, sizeof empty_sequence_number);
    append(&bad, eot, sizeof eot);
    end_chunk(&bad, start, 1);
    append(&bad, valid.data + offsets[MTRK1], valid.len - offsets[MTRK1]);
    CHECK(!bad.failed && expect_invalid(bad.data, bad.len, &preserved) == 0);

    CHECK(check_fields(&preserved, 2u, 32u) == 0);
    result = 0;

cleanup:
    smac_amb_free(&preserved);
    free(bad.data);
    free(valid.data);
    return result;
}

static int test_amb_owner(void)
{
    static const struct {
        size_t len, programs, keymaps, zones, track_defs, global_entries;
        uint32_t entry_size;
        size_t midi_tracks;
    } expected[] = {
        {   464u,  1u,  1u,  2u,  0u,  2u, 32u,  3u },
        {  3359u,  8u,  8u, 24u,  6u,  7u, 32u, 11u },
        {  9445u, 14u, 12u, 22u, 12u, 31u, 36u, 28u },
        { 11543u,  8u,  8u, 38u, 16u, 19u, 32u, 20u },
        { 13295u,  7u, 13u, 72u,  5u, 24u, 32u, 31u },
        { 14238u, 12u, 12u, 32u,  6u, 28u, 32u, 28u },
        { 16754u, 13u, 13u, 59u, 27u, 26u, 32u, 27u },
        { 17142u, 10u, 10u, 30u, 18u, 19u, 32u, 26u }
    };
    const char *owner_dir = getenv("SMAC_OWNER_DIR");
    const char *path = NULL;
    smac_vfs *vfs = NULL;
    uint8_t *data = NULL;
    smac_amb amb = {0};
    unsigned seen[sizeof expected / sizeof expected[0]] = {0};
    size_t programs = 0, direct = 0, mapped = 0, keymaps = 0, zones = 0;
    size_t track_defs = 0, midi_tracks = 0, notes = 0, changes = 0, tempos = 0;
    int result = 1;

    if (owner_dir == NULL || *owner_dir == '\0')
        return 0;

    vfs = smac_vfs_open(owner_dir, NULL);
    CHECK(vfs != NULL);
    for (size_t i = 0; i < smac_vfs_count(vfs); ++i) {
        char dir[3];
        size_t path_len, len, match;

        path = smac_vfs_entry_path(vfs, i);
        CHECK(path != NULL);
        path_len = strlen(path);
        if (path_len < 7u || path[2] != '/' || strchr(path + 3u, '/') != NULL ||
            !smac_txt_ieq(path + path_len - 4u, ".amb"))
            continue;
        memcpy(dir, path, 2u);
        dir[2] = '\0';
        if (!smac_txt_ieq(dir, "fx"))
            continue;

        CHECK(smac_vfs_read_file(vfs, path, SMAC_AMB_MAX_FILE_BYTES, &data, &len) == 0);
        for (match = 0; match < sizeof seen / sizeof seen[0]; ++match) {
            if (expected[match].len == len)
                break;
        }
        CHECK(match < sizeof seen / sizeof seen[0] && seen[match]++ == 0u);
        CHECK(smac_amb_parse(data, len, &amb) == SMAC_AMB_OK);
        CHECK(amb.program_count == expected[match].programs);
        CHECK(amb.keymap_count == expected[match].keymaps);
        CHECK(amb.zone_count == expected[match].zones);
        CHECK(amb.track_def_count == expected[match].track_defs);
        CHECK(amb.global_entry_count == expected[match].global_entries);
        CHECK(amb.global_header[1] == expected[match].entry_size);
        CHECK(amb.midi_track_count == expected[match].midi_tracks);
        CHECK(amb.midi_format == 1u && amb.midi_division == 120u);

        for (size_t j = 0; j < amb.program_count; ++j) {
            const smac_amb_program *prog = &amb.programs[j];

            CHECK(smac_amb_find_program(&amb, prog->midi_program) == prog);
            if (prog->has_keymap)
                ++mapped;
            else
                ++direct;
        }
        for (size_t j = 0; j < amb.keymap_count; ++j) {
            const smac_amb_keymap *map = &amb.keymaps[j];
            /* Some keymaps have no referring MIDI program. */
            smac_amb_program prog = {.has_keymap = 1, .keymap_index = (int32_t)j};

            CHECK(map->zone_offset <= amb.zone_count);
            CHECK(map->zone_count <= amb.zone_count - map->zone_offset);
            for (size_t k = 0; k < map->zone_count; ++k) {
                const smac_amb_zone *first = &amb.zones[map->zone_offset];
                const uint8_t keys[] = {first[k].lo_key, first[k].hi_key};

                for (size_t b = 0; b < sizeof keys / sizeof keys[0]; ++b) {
                    const smac_amb_zone *found = smac_amb_find_zone(&amb, &prog, keys[b]);
                    size_t z = 0;

                    /* Overlapping zones resolve to the first match. */
                    while (first[z].lo_key > keys[b] || first[z].hi_key < keys[b])
                        ++z;
                    CHECK(found == &first[z]);
                }
            }
        }
        for (size_t j = 0; j < amb.midi_track_count; ++j) {
            notes += amb.midi_tracks[j].note_on_count;
            changes += amb.midi_tracks[j].program_change_count;
            tempos += amb.midi_tracks[j].tempo_event_count;
        }
        programs += amb.program_count;
        keymaps += amb.keymap_count;
        zones += amb.zone_count;
        track_defs += amb.track_def_count;
        midi_tracks += amb.midi_track_count;

        free(data);
        data = NULL;
    }
    path = NULL;
    for (size_t i = 0; i < sizeof seen / sizeof seen[0]; ++i)
        CHECK(seen[i] == 1u);
    CHECK(programs == 73u && direct == 4u && mapped == 69u);
    CHECK(keymaps == 77u && zones == 279u && track_defs == 90u);
    CHECK(midi_tracks == 174u && notes == 7172u && changes == 157u && tempos == 17u);
    result = 0;

cleanup:
    if (result != 0 && path != NULL)
        fprintf(stderr, "Owner AMB entry: %s\n", path);
    smac_amb_free(&amb);
    free(data);
    smac_vfs_close(vfs);
    return result;
}

int main(void)
{
    int result = test_amb_round_trip() | test_amb_invalid() | test_amb_owner();

    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
