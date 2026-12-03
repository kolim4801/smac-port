/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_FMT_AMB_H
#define SMAC_FMT_AMB_H

#include <stddef.h>
#include <stdint.h>

enum {
    SMAC_AMB_OK = 0,
    SMAC_AMB_ERR_INVALID = -1,
    SMAC_AMB_ERR_NOMEM = -2
};

enum {
    SMAC_AMB_MAX_FILE_BYTES = 1u * 1024u * 1024u,
    SMAC_AMB_MAX_NAME = 128u,
    SMAC_AMB_MAX_PROGRAMS = 128u,
    SMAC_AMB_MAX_KEYMAPS = 128u,
    SMAC_AMB_MAX_ZONES = 1024u,
    SMAC_AMB_MAX_TRACK_DEFS = 256u,
    SMAC_AMB_MAX_GLOBAL_ENTRIES = 256u,
    SMAC_AMB_MAX_GLOBAL_WORDS = 9u,
    SMAC_AMB_MAX_MIDI_TRACKS = 256u
};

typedef struct smac_amb_program {
    int32_t midi_program;
    int32_t params[6];
    int has_keymap;
    int32_t keymap_index;
    char name[SMAC_AMB_MAX_NAME];
    char keymap_name[SMAC_AMB_MAX_NAME];
} smac_amb_program;

typedef struct smac_amb_zone {
    uint8_t hi_key;
    uint8_t lo_key;
    uint32_t flags;
    char wav_path[SMAC_AMB_MAX_NAME];
} smac_amb_zone;

typedef struct smac_amb_keymap {
    uint32_t header[3];
    uint32_t release_ms;
    uint32_t zone_offset;
    uint32_t zone_count;
    char name[SMAC_AMB_MAX_NAME];
} smac_amb_keymap;

typedef struct smac_amb_track_def {
    int32_t track_index;
    int32_t flags;
    int32_t param;
} smac_amb_track_def;

typedef struct smac_amb_global_entry {
    uint8_t word_count;
    int32_t words[SMAC_AMB_MAX_GLOBAL_WORDS];
} smac_amb_global_entry;

typedef struct smac_amb_midi_track {
    uint32_t offset;
    uint32_t length;
    uint32_t event_count;
    uint32_t note_on_count;
    uint32_t program_change_count;
    uint32_t tempo_event_count;
} smac_amb_midi_track;

typedef struct smac_amb {
    smac_amb_program *programs;
    size_t program_count;
    smac_amb_keymap *keymaps;
    size_t keymap_count;
    smac_amb_zone *zones;
    size_t zone_count;
    smac_amb_track_def *track_defs;
    size_t track_def_count;
    uint32_t global_header[4];
    smac_amb_global_entry *global_entries;
    size_t global_entry_count;
    uint16_t midi_format;
    uint16_t midi_division;
    smac_amb_midi_track *midi_tracks;
    size_t midi_track_count;
    uint8_t *midi_bytes;
    size_t midi_size;
} smac_amb;

/*
 * Accepts chunks with 4-byte ASCII tags `prgm`, `kmap`, `trak`, and `glbl`.
 * Each tag is followed by a little-endian u32 payload length and its
 * payload. An embedded Standard MIDI File (`MThd` and `MTrk` chunks)
 * follows the AMB chunks and ends exactly at EOF.
 *
 * At least one `prgm` is required. Each midi_program must be unique and
 * in 0..127. Every keymap-backed `prgm` must match a `kmap` by name.
 * Duplicate `kmap` names resolve to the first match.
 * At least one `kmap` is required, each with at least one zone,
 * zone_hdr_size == 12, and 0 <= lo_key <= hi_key <= 127 for every zone.
 * Zero or more `trak` chunks are allowed. Each payload is exactly 12 bytes
 * and has a unique track_index in 0..midi_track_count - 1.
 * Exactly one `glbl` is required, with entry_size of 32 or 36, at least
 * one entry, and 16 + entry_size * entry_count == chunk_len.
 *
 * Requires len <= SMAC_AMB_MAX_FILE_BYTES and record and word counts
 * within the limits above. Strings must be non-empty, NUL-terminated
 * printable ASCII (0x20..0x7E) shorter than SMAC_AMB_MAX_NAME.
 *
 * The MIDI stream must be SMF Type-1, with a valid big-endian `MThd`
 * header, format == 1, and positive PPQN division with bit 15 clear.
 * It must contain exactly the declared number of `MTrk` chunks, from 1
 * through SMAC_AMB_MAX_MIDI_TRACKS.
 * By contract for this Type-1 AMB reader (matching all retail AMB files),
 * tempo-map and header meta events (Sequence Number `0x00`, Set Tempo
 * `0x51`, SMPTE Offset `0x54`, Time Signature `0x58`) are accepted only in
 * track 0. Sequence Number (>= 2 bytes) and SMPTE Offset may each appear
 * at most once, at tick 0 before any MIDI or SysEx event.
 * Each track must fit its declared length and end with an End of Track
 * event at the chunk boundary. Variable-length quantities must terminate
 * within four bytes. Running status, event data, and payload lengths must
 * be valid within each track. Track offsets are relative to midi_bytes.
 *
 * `*out` must be zero-initialized ({0}) or hold a previously parsed `smac_amb`.
 * On success, frees prior allocations in `*out` and swaps in the new result.
 * The result owns its arrays and a copy of the MIDI bytes. The caller retains
 * ownership of data and may release it after the call.
 * On error, leaves `*out` and its allocations unchanged. Returns
 * SMAC_AMB_ERR_INVALID for invalid input or SMAC_AMB_ERR_NOMEM on allocation
 * failure.
 */
int smac_amb_parse(const uint8_t *data, size_t len, smac_amb *out);
void smac_amb_free(smac_amb *amb);

/* Returns a borrowed pointer to the matching program, or NULL. */
const smac_amb_program *smac_amb_find_program(const smac_amb *amb, int32_t midi_program);

/* Returns a borrowed pointer to a matching zone in prog's keymap, or NULL. */
const smac_amb_zone *smac_amb_find_zone(const smac_amb *amb, const smac_amb_program *prog, uint8_t midi_key);

#endif
