/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/amb.h"

#include <stdlib.h>
#include <string.h>

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8u) |
           ((uint32_t)p[2] << 16u) | ((uint32_t)p[3] << 24u);
}

static int32_t le_s32(const uint8_t *p)
{
    uint32_t u = le32(p);
    return (u & 0x80000000u) ? (-(int32_t)(uint32_t)~u - 1) : (int32_t)u;
}

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8u) | p[1]);
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24u) | ((uint32_t)p[1] << 16u) |
           ((uint32_t)p[2] << 8u) | (uint32_t)p[3];
}

static int take_unique(uint8_t *seen, unsigned index)
{
    uint8_t mask = (uint8_t)(1u << (index % 8u));
    if (seen[index / 8u] & mask)
        return 0;
    seen[index / 8u] |= mask;
    return 1;
}

static int has_tag(const uint8_t *p, const uint8_t *end, const char *tag)
{
    return end - p >= 4 && memcmp(p, tag, 4u) == 0;
}

/* The caller has already checked the tag. */
static const uint8_t *read_chunk(const uint8_t **cursor, const uint8_t *end,
                                 size_t *size, int big_endian)
{
    const uint8_t *p = *cursor;
    if (end - p < 8)
        return NULL;
    uint32_t length = big_endian ? be32(p + 4u) : le32(p + 4u);
    p += 8u;
    if (length > (size_t)(end - p))
        return NULL;
    *size = length;
    *cursor = p + length;
    return p;
}

static int read_name(const uint8_t **cursor, const uint8_t *end, char *name)
{
    const uint8_t *start = *cursor;
    const uint8_t *p = start;
    while (p < end && *p >= 0x20u && *p <= 0x7eu &&
           p - start < SMAC_AMB_MAX_NAME)
        ++p;
    size_t length = (size_t)(p - start);
    if (p == end || *p != 0u || length == 0u || length >= SMAC_AMB_MAX_NAME)
        return 0;
    if (name != NULL)
        memcpy(name, start, length + 1u);
    *cursor = p + 1u;
    return 1;
}

static int has_wav_suffix(const uint8_t *start, size_t len)
{
    size_t segment_start = 0u;
    for (size_t i = 0u; i < len; ++i) {
        uint8_t byte = start[i];
        if (byte == ':')
            return 0;
        if (byte == '/' || byte == '\\') {
            size_t segment_len = i - segment_start;
            if (segment_len == 0u ||
                (segment_len == 1u && start[segment_start] == '.') ||
                (segment_len == 2u && start[segment_start] == '.' &&
                 start[segment_start + 1u] == '.'))
                return 0;
            segment_start = i + 1u;
        }
    }
    if (len - segment_start <= 4u)
        return 0;
    const uint8_t *suffix = start + len - 4u;
    return suffix[0] == '.' &&
           (suffix[1] == 'w' || suffix[1] == 'W') &&
           (suffix[2] == 'a' || suffix[2] == 'A') &&
           (suffix[3] == 'v' || suffix[3] == 'V');
}

static int read_program(const uint8_t *p, size_t size, uint8_t *seen,
                        const char **keymap_name, smac_amb_program *program)
{
    if (size < 30u)
        return 0;
    const uint8_t *end = p + size;
    int32_t index = le_s32(p);
    if (index < 0 || index > 127 || !take_unique(seen, (unsigned)index))
        return 0;
    if (program != NULL) {
        program->midi_program = index;
        program->keymap_index = -1;
        for (size_t i = 0u; i < 6u; ++i)
            program->params[i] = le_s32(p + 4u + 4u * i);
    }
    p += 28u;
    const uint8_t *s1_start = p;
    if (!read_name(&p, end, program != NULL ? program->name : NULL))
        return 0;
    size_t s1_len = (size_t)(p - s1_start) - 1u;
    *keymap_name = NULL;
    if (p == end)
        return has_wav_suffix(s1_start, s1_len);
    *keymap_name = (const char *)p;
    if (!read_name(&p, end, program != NULL ? program->keymap_name : NULL))
        return 0;
    if (program != NULL)
        program->has_keymap = 1;
    return p == end;
}

static int read_keymap(const uint8_t *p, size_t size, size_t *total_zones,
                       smac_amb_keymap *keymap, smac_amb_zone *zones)
{
    if (size < 25u)
        return 0;
    const uint8_t *release = p + size - 4u;
    if (keymap != NULL) {
        for (size_t i = 0u; i < 3u; ++i)
            keymap->header[i] = le32(p + 4u * i);
    }
    p += 12u;
    if (!read_name(&p, release, keymap != NULL ? keymap->name : NULL) ||
        release - p < 8)
        return 0;
    uint32_t count = le32(p);
    if (count == 0u || count > SMAC_AMB_MAX_ZONES - *total_zones ||
        le32(p + 4u) != 12u)
        return 0;
    p += 8u;

    for (size_t i = 0u; i < count; ++i) {
        if (release - p < 14)
            return 0;
        uint32_t hi = le32(p);
        uint32_t lo = le32(p + 4u);
        if (hi > 127u || lo > hi)
            return 0;
        smac_amb_zone *zone = zones != NULL ? &zones[*total_zones + i] : NULL;
        if (zone != NULL) {
            zone->hi_key = (uint8_t)hi;
            zone->lo_key = (uint8_t)lo;
            zone->flags = le32(p + 8u);
        }
        p += 12u;
        const uint8_t *wav_start = p;
        if (!read_name(&p, release, zone != NULL ? zone->wav_path : NULL))
            return 0;
        size_t wav_len = (size_t)(p - wav_start) - 1u;
        if (!has_wav_suffix(wav_start, wav_len))
            return 0;
    }
    if (p != release)
        return 0;
    if (keymap != NULL) {
        keymap->zone_offset = (uint32_t)*total_zones;
        keymap->zone_count = count;
        keymap->release_ms = le32(release);
    }
    *total_zones += count;
    return 1;
}

static int read_globals(const uint8_t *p, size_t size, smac_amb *amb)
{
    if (size < 16u)
        return 0;
    uint32_t entry_size = le32(p + 4u);
    uint32_t count = le32(p + 8u);
    if ((entry_size != 32u && entry_size != 36u) ||
        count == 0u || count > SMAC_AMB_MAX_GLOBAL_ENTRIES ||
        size - 16u != entry_size * count)
        return 0;
    for (size_t i = 0u; i < 4u; ++i)
        amb->global_header[i] = le32(p + 4u * i);
    amb->global_entry_count = count;

    p += 16u;
    for (size_t i = 0u; amb->global_entries != NULL && i < count; ++i) {
        smac_amb_global_entry *entry = &amb->global_entries[i];
        entry->word_count = (uint8_t)(entry_size / 4u);
        for (size_t j = 0u; j < entry->word_count; ++j)
            entry->words[j] = le_s32(p + 4u * j);
        p += entry_size;
    }
    return 1;
}

static int read_vlq(const uint8_t **cursor, const uint8_t *end, uint32_t *value)
{
    uint32_t result = 0u;
    for (unsigned i = 0u; i < 4u && *cursor < end; ++i) {
        uint8_t byte = *(*cursor)++;
        if (i == 0u && byte == 0x80u)
            return 0;
        result = (result << 7u) | (byte & 0x7fu);
        if (!(byte & 0x80u)) {
            *value = result;
            return 1;
        }
    }
    return 0;
}

static int read_events(const uint8_t *p, size_t size, size_t track_index,
                       smac_amb_midi_track *track)
{
    const uint8_t *end = p + size;
    uint8_t running = 0u;
    int in_sysex = 0;
    int nonzero_time = 0;
    int seen_midi = 0;
    int seen_seqnum = 0, seen_smpte = 0;
    while (p < end) {
        uint32_t dt;
        uint32_t value;
        if (!read_vlq(&p, end, &dt) || p == end)
            return 0;
        if (dt != 0u)
            nonzero_time = 1;
        uint8_t status = *p >= 0x80u ? *p++ : running;
        if (in_sysex && status != 0xf7u && status != 0xffu)
            return 0;
        ++track->event_count;
        if (status >= 0x80u && status <= 0xefu) {
            seen_midi = 1;
            running = status;
            unsigned type = status & 0xf0u;
            size_t count = type == 0xc0u || type == 0xd0u ? 1u : 2u;
            if ((size_t)(end - p) < count || p[0] >= 0x80u ||
                (count == 2u && p[1] >= 0x80u))
                return 0;
            if (type == 0x90u && p[1] != 0u)
                ++track->note_on_count;
            if (type == 0xc0u)
                ++track->program_change_count;
            p += count;
        } else {
            running = 0u;
            uint8_t meta = 0u;
            if (status == 0xffu) {
                if (p == end || *p >= 0x80u)
                    return 0;
                meta = *p++;
            } else if (status != 0xf0u && status != 0xf7u) {
                return 0;
            } else {
                seen_midi = 1;
            }
            if (!read_vlq(&p, end, &value) || value > (size_t)(end - p))
                return 0;
            if (status == 0xffu) {
                switch (meta) {
                case 0x00u:
                    if (track_index != 0u || nonzero_time || seen_midi ||
                        seen_seqnum || value < 2u)
                        return 0;
                    seen_seqnum = 1;
                    break;
                case 0x20u:
                    if (value < 1u || p[0] > 15u)
                        return 0;
                    break;
                case 0x21u:
                    if (value < 1u || p[0] > 127u)
                        return 0;
                    break;
                case 0x2fu:
                    return value == 0u && p == end && !in_sysex;
                case 0x51u:
                    if (track_index != 0u || value < 3u || (p[0] | p[1] | p[2]) == 0u)
                        return 0;
                    ++track->tempo_event_count;
                    break;
                case 0x54u: {
                    static const uint8_t fps[4] = {24u, 25u, 30u, 30u};
                    if (track_index != 0u || nonzero_time || seen_midi ||
                        seen_smpte || value < 5u || (p[0] & 0x80u) != 0u ||
                        (p[0] & 0x1fu) > 23u || p[1] > 59u || p[2] > 59u ||
                        p[3] >= fps[(p[0] >> 5u) & 3u] || p[4] > 99u)
                        return 0;
                    if (((p[0] >> 5u) & 3u) == 2u &&
                        p[1] % 10u != 0u && p[2] == 0u && p[3] < 2u)
                        return 0;
                    seen_smpte = 1;
                    break;
                }
                case 0x58u:
                    if (track_index != 0u || value < 4u ||
                        p[0] == 0u || p[2] == 0u || p[3] == 0u)
                        return 0;
                    break;
                case 0x59u:
                    if (value < 2u || (p[0] > 7u && p[0] < 249u) || p[1] > 1u)
                        return 0;
                    break;
                }
            } else if (status == 0xf0u || in_sysex) {
                in_sysex = !(value > 0u && p[value - 1u] == 0xf7u);
                uint32_t data_length = in_sysex ? value : value - 1u;
                for (uint32_t i = 0u; i < data_length; ++i) {
                    if (p[i] >= 0x80u)
                        return 0;
                }
            }
            p += value;
        }
    }
    return 0;
}

static int read_midi(const uint8_t *midi, const uint8_t *end, smac_amb *amb)
{
    const uint8_t *p = midi;
    if (!has_tag(p, end, "MThd"))
        return 0;
    size_t hdr_len;
    const uint8_t *hdr = read_chunk(&p, end, &hdr_len, 1);
    if (hdr == NULL || hdr_len < 6u || be16(hdr) != 1u)
        return 0;
    uint16_t count = be16(hdr + 2u);
    uint16_t division = be16(hdr + 4u);
    if (count == 0u || count > SMAC_AMB_MAX_MIDI_TRACKS ||
        division == 0u || (division & 0x8000u))
        return 0;

    for (size_t i = 0u; i < count; ++i) {
        size_t size;
        if (!has_tag(p, end, "MTrk"))
            return 0;
        const uint8_t *payload = read_chunk(&p, end, &size, 1);
        if (payload == NULL)
            return 0;
        smac_amb_midi_track track = {0};
        track.offset = (uint32_t)(payload - midi);
        track.length = (uint32_t)size;
        if (!read_events(payload, size, i, &track))
            return 0;
        if (amb->midi_tracks != NULL)
            amb->midi_tracks[i] = track;
    }
    amb->midi_format = 1u;
    amb->midi_division = division;
    amb->midi_track_count = count;
    amb->midi_size = (size_t)(end - midi);
    return p == end;
}

/* Array pointers are NULL in the validation and counting pass. */
static int parse_chunks(const uint8_t *p, const uint8_t *end, smac_amb *amb)
{
    uint8_t seen_prog[16] = {0};
    uint8_t seen_trak[32] = {0};
    const char *program_keymaps[SMAC_AMB_MAX_PROGRAMS];
    const char *keymap_names[SMAC_AMB_MAX_KEYMAPS];
    size_t size;
    int32_t highest_track = -1;

    while (has_tag(p, end, "prgm")) {
        size_t i = amb->program_count;
        if (i == SMAC_AMB_MAX_PROGRAMS)
            return 0;
        const uint8_t *payload = read_chunk(&p, end, &size, 0);
        smac_amb_program *program = amb->programs != NULL ? &amb->programs[i] : NULL;
        if (payload == NULL || !read_program(payload, size, seen_prog, &program_keymaps[i], program))
            return 0;
        ++amb->program_count;
    }
    while (has_tag(p, end, "kmap")) {
        size_t i = amb->keymap_count;
        if (i == SMAC_AMB_MAX_KEYMAPS)
            return 0;
        const uint8_t *payload = read_chunk(&p, end, &size, 0);
        smac_amb_keymap *keymap = amb->keymaps != NULL ? &amb->keymaps[i] : NULL;
        if (payload == NULL || !read_keymap(payload, size, &amb->zone_count, keymap, amb->zones))
            return 0;
        keymap_names[i] = (const char *)(payload + 12u);
        ++amb->keymap_count;
    }
    if (amb->program_count == 0u || amb->keymap_count == 0u)
        return 0;

    while (has_tag(p, end, "trak")) {
        size_t i = amb->track_def_count;
        if (i == SMAC_AMB_MAX_TRACK_DEFS)
            return 0;
        const uint8_t *payload = read_chunk(&p, end, &size, 0);
        if (payload == NULL || size != 12u)
            return 0;
        int32_t index = le_s32(payload);
        if (index < 0 || index >= (int32_t)SMAC_AMB_MAX_MIDI_TRACKS ||
            !take_unique(seen_trak, (unsigned)index))
            return 0;
        if (index > highest_track)
            highest_track = index;
        if (amb->track_defs != NULL)
            amb->track_defs[i] = (smac_amb_track_def){
                index, le_s32(payload + 4u), le_s32(payload + 8u)
            };
        ++amb->track_def_count;
    }
    if (!has_tag(p, end, "glbl"))
        return 0;
    const uint8_t *payload = read_chunk(&p, end, &size, 0);
    if (payload == NULL || !read_globals(payload, size, amb) ||
        !read_midi(p, end, amb) || highest_track >= (int32_t)amb->midi_track_count)
        return 0;

    for (size_t i = 0u; i < amb->program_count; ++i) {
        const char *name = program_keymaps[i];
        if (name == NULL)
            continue;
        size_t j = 0u;
        while (j < amb->keymap_count && strcmp(name, keymap_names[j]) != 0)
            ++j;
        if (j == amb->keymap_count)
            return 0;
        if (amb->programs != NULL)
            amb->programs[i].keymap_index = (int32_t)j;
    }
    if (amb->midi_bytes != NULL)
        memcpy(amb->midi_bytes, p, amb->midi_size);
    return 1;
}

int smac_amb_parse(const uint8_t *data, size_t len, smac_amb *out)
{
    if (data == NULL || out == NULL || len < 22u || len > SMAC_AMB_MAX_FILE_BYTES)
        return SMAC_AMB_ERR_INVALID;
    uint8_t *snap = malloc(len);
    if (snap == NULL)
        return SMAC_AMB_ERR_NOMEM;
    memcpy(snap, data, len);

    smac_amb counts = {0};
    smac_amb tmp = {0};
    if (!parse_chunks(snap, snap + len, &counts)) {
        free(snap);
        return SMAC_AMB_ERR_INVALID;
    }

    tmp.programs = calloc(counts.program_count, sizeof(*tmp.programs));
    tmp.keymaps = calloc(counts.keymap_count, sizeof(*tmp.keymaps));
    tmp.zones = calloc(counts.zone_count, sizeof(*tmp.zones));
    if (counts.track_def_count != 0u)
        tmp.track_defs = calloc(counts.track_def_count, sizeof(*tmp.track_defs));
    tmp.global_entries = calloc(counts.global_entry_count, sizeof(*tmp.global_entries));
    tmp.midi_tracks = calloc(counts.midi_track_count, sizeof(*tmp.midi_tracks));
    tmp.midi_bytes = malloc(counts.midi_size);
    if (tmp.programs == NULL || tmp.keymaps == NULL || tmp.zones == NULL ||
        (counts.track_def_count != 0u && tmp.track_defs == NULL) ||
        tmp.global_entries == NULL || tmp.midi_tracks == NULL || tmp.midi_bytes == NULL) {
        free(snap);
        smac_amb_free(&tmp);
        return SMAC_AMB_ERR_NOMEM;
    }
    int parsed = parse_chunks(snap, snap + len, &tmp);
    free(snap);
    if (!parsed) {
        smac_amb_free(&tmp);
        return SMAC_AMB_ERR_INVALID;
    }
    smac_amb_free(out);
    *out = tmp;
    return SMAC_AMB_OK;
}

void smac_amb_free(smac_amb *amb)
{
    if (amb == NULL)
        return;
    free(amb->programs);
    free(amb->keymaps);
    free(amb->zones);
    free(amb->track_defs);
    free(amb->global_entries);
    free(amb->midi_tracks);
    free(amb->midi_bytes);
    *amb = (smac_amb){0};
}

const smac_amb_program *smac_amb_find_program(const smac_amb *amb, int32_t midi_program)
{
    if (amb == NULL || amb->programs == NULL || midi_program < 0 ||
        midi_program > 127 || amb->program_count > SMAC_AMB_MAX_PROGRAMS)
        return NULL;
    for (size_t i = 0u; i < amb->program_count; ++i) {
        if (amb->programs[i].midi_program == midi_program)
            return &amb->programs[i];
    }
    return NULL;
}

const smac_amb_zone *smac_amb_find_zone(const smac_amb *amb, const smac_amb_program *prog,
                                      uint8_t midi_key)
{
    if (amb == NULL || prog == NULL || amb->keymaps == NULL || amb->zones == NULL ||
        !prog->has_keymap || prog->keymap_index < 0 || midi_key > 127u ||
        amb->keymap_count > SMAC_AMB_MAX_KEYMAPS || amb->zone_count > SMAC_AMB_MAX_ZONES ||
        (size_t)prog->keymap_index >= amb->keymap_count)
        return NULL;
    const smac_amb_keymap *keymap = &amb->keymaps[prog->keymap_index];
    if (keymap->zone_offset > amb->zone_count ||
        keymap->zone_count > amb->zone_count - keymap->zone_offset)
        return NULL;
    for (size_t i = 0u; i < keymap->zone_count; ++i) {
        const smac_amb_zone *zone = &amb->zones[keymap->zone_offset + i];
        if (midi_key >= zone->lo_key && midi_key <= zone->hi_key)
            return zone;
    }
    return NULL;
}
