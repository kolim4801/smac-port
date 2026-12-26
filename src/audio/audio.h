/* SPDX-License-Identifier: GPL-3.0-or-later */
/* audio: bounded stereo 22050 Hz mixer, SFX cue map, sequential speech queue
 * with music ducking, and AMB dynamic music scheduler isolated from sim RNG. */
#ifndef SMAC_AUDIO_H
#define SMAC_AUDIO_H

#include "core/rng.h"
#include "fmt/amb.h"
#include "vfs/vfs.h"

#include <stddef.h>
#include <stdint.h>

enum {
    SMAC_AUDIO_SAMPLE_RATE = 22050u,
    SMAC_AUDIO_CHANNELS = 2u,
    SMAC_AUDIO_MAX_VOICES = 24u,
    SMAC_AUDIO_CACHE_SLOTS = 64u,
    SMAC_AUDIO_RELOAD_QUEUE_CAP = 16u,
    SMAC_AUDIO_CACHE_MAX_BYTES = 16u * 1024u * 1024u,
    SMAC_AUDIO_SPEECH_QUEUE_CAP = 8u,
    SMAC_AUDIO_EVENT_LOG_CAP = 128u,
    SMAC_AUDIO_CROSSFADE_MS = 400u,
    SMAC_AUDIO_COOLDOWN_FRAMES = 1102u
};

typedef enum smac_audio_cue {
    SMAC_AUDIO_CUE_MENU_CLICK = 0,
    SMAC_AUDIO_CUE_BUTTON_CHANGE,
    SMAC_AUDIO_CUE_EXPLOSION,
    SMAC_AUDIO_CUE_BATTLE_A,
    SMAC_AUDIO_CUE_BATTLE_B,
    SMAC_AUDIO_CUE_INVALID_CMD,
    SMAC_AUDIO_CUE_LOW_ENERGY,
    SMAC_AUDIO_CUE_DRONE_RIOT,
    SMAC_AUDIO_CUE_DRONE_RIOT_END,
    SMAC_AUDIO_CUE_GOLDEN_AGE,
    SMAC_AUDIO_CUE_GOLDEN_AGE_END,
    SMAC_AUDIO_CUE_POD_RECOVERED,
    SMAC_AUDIO_CUE_NATIVE_ATTACK,
    SMAC_AUDIO_CUE_NEW_DATA,
    SMAC_AUDIO_CUE_MISSION_OK,
    SMAC_AUDIO_CUE_MISSION_ABORT,
    SMAC_AUDIO_CUE_FACTION_GONE,
    SMAC_AUDIO_CUE_COMBAT_REPORT,
    SMAC_AUDIO_CUE_NEW_ORDERS,
    SMAC_AUDIO_CUE_COUNT
} smac_audio_cue;

typedef enum smac_audio_theme {
    SMAC_AUDIO_THEME_NONE = 0,
    SMAC_AUDIO_THEME_START,
    SMAC_AUDIO_THEME_SET_G,
    SMAC_AUDIO_THEME_SET_B,
    SMAC_AUDIO_THEME_SET_M,
    SMAC_AUDIO_THEME_SET_P,
    SMAC_AUDIO_THEME_SET_S,
    SMAC_AUDIO_THEME_SET_U,
    SMAC_AUDIO_THEME_SET_A,
    SMAC_AUDIO_THEME_COUNT
} smac_audio_theme;

typedef enum smac_audio_event_kind {
    SMAC_AUDIO_EV_NOTE_ON = 0,
    SMAC_AUDIO_EV_NOTE_OFF,
    SMAC_AUDIO_EV_NOTE_OFF_IGNORED,
    SMAC_AUDIO_EV_PROGRAM_CHANGE,
    SMAC_AUDIO_EV_SECTION_TRANSITION,
    SMAC_AUDIO_EV_THEME_CHANGE,
    SMAC_AUDIO_EV_SFX_TRIGGER,
    SMAC_AUDIO_EV_SPEECH_START,
    SMAC_AUDIO_EV_SPEECH_END,
    SMAC_AUDIO_EV_SPEECH_SKIP
} smac_audio_event_kind;

typedef struct smac_audio_event {
    uint64_t sample_frame;
    uint8_t kind;
    uint8_t channel;
    uint8_t key;
    uint8_t track;
    int32_t program;
    uint64_t path_hash;
} smac_audio_event;

typedef struct smac_audio_sample {
    uint64_t path_hash;
    uint32_t sample_rate;
    uint16_t channels;
    size_t frame_count;
    int16_t *samples;
    size_t byte_size;
    uint64_t last_used;
    uint8_t used;
    uint8_t pinned;
} smac_audio_sample;

typedef struct smac_audio_voice {
    uint8_t active;
    uint8_t is_amb;
    uint8_t releasing;
    uint8_t channel;
    uint8_t key;
    uint8_t track;
    uint32_t theme_gen;
    uint32_t amb_flags;
    uint32_t release_frames;
    uint32_t release_pos;
    uint16_t gain;
    int8_t pan;
    size_t sample_slot;
    uint64_t path_hash;
    uint64_t cursor_fp;
    uint64_t age;
} smac_audio_voice;

typedef struct smac_audio_speech_item {
    uint64_t tag_hash;
    uint8_t is_mp3;
    uint8_t is_pcm;
    uint8_t awaiting_decode;
    uint32_t sample_rate;
    uint16_t channels;
    size_t frame_count;
    int16_t *samples;
} smac_audio_speech_item;

typedef struct smac_audio_track_cursor {
    uint32_t pos;
    uint64_t next_tick;
    uint8_t running_status;
    uint8_t ended;
    int8_t pan;
} smac_audio_track_cursor;

typedef struct smac_audio_pending_note {
    uint64_t path_hash;
    uint32_t theme_gen;
    uint32_t note_gen;
    uint32_t amb_flags;
    uint32_t release_frames;
    uint16_t gain;
    uint8_t channel;
    uint8_t key;
    uint8_t track;
    uint8_t retries;
    int8_t pan;
} smac_audio_pending_note;

typedef struct smac_audio_amb_state {
    uint8_t active;
    uint8_t theme;
    uint8_t current_section;
    uint8_t fading_in;
    smac_amb amb;
    uint32_t theme_gen;
    uint32_t note_gen_seq;
    uint32_t us_per_quarter;
    uint64_t tick_acc_rem;
    uint64_t current_tick;
    int32_t chan_program[16];
    uint8_t key_held[16][16];
    uint32_t key_note_gen[16][128];
    smac_audio_track_cursor tracks[SMAC_AMB_MAX_MIDI_TRACKS];
    uint32_t fade_pos;
    uint32_t fade_len;
} smac_audio_amb_state;

typedef struct smac_audio_engine {
    const smac_vfs *vfs;
    void (*lock_fn)(void *);
    void (*unlock_fn)(void *);
    void *lock_user;
    smac_rng pres_rng; /* Presentation-only stream; never touches sim RNG. */
    smac_audio_sample cache[SMAC_AUDIO_CACHE_SLOTS];
    size_t cache_bytes;
    size_t cache_limit_bytes;
    uint64_t cache_tick;
    smac_audio_pending_note pending_notes[SMAC_AUDIO_RELOAD_QUEUE_CAP];
    size_t pending_note_count;
    uint64_t preload_queue[SMAC_AUDIO_CACHE_SLOTS];
    size_t preload_head;
    size_t preload_count;
    uint32_t preload_theme_gen;
    smac_audio_voice voices[SMAC_AUDIO_MAX_VOICES];
    uint64_t voice_tick;
    smac_audio_speech_item speech_queue[SMAC_AUDIO_SPEECH_QUEUE_CAP];
    size_t speech_head;
    size_t speech_count;
    int16_t *active_speech;
    uint32_t active_speech_rate;
    uint16_t active_speech_ch;
    size_t active_speech_frames;
    uint64_t active_speech_fp;
    uint64_t active_speech_hash;
    uint8_t speech_playing;
    int16_t last_speech_l;
    int16_t last_speech_r;
    int16_t speech_declick_l;
    int16_t speech_declick_r;
    uint8_t speech_declick_rem;
    uint32_t speech_request_gen;
    uint8_t speech_decode_pending; /* The reserved head is ready to be claimed by the decoder. */
    uint16_t music_duck_q8;
    smac_audio_amb_state music;
    uint32_t amb_gen_seq;
    uint16_t master_vol;
    uint16_t music_vol;
    uint16_t sfx_vol;
    uint16_t speech_vol;
    uint8_t muted;
    uint16_t mute_gain_q8;
    uint64_t cue_last_frame[SMAC_AUDIO_CUE_COUNT];
    uint8_t cue_has_played[SMAC_AUDIO_CUE_COUNT];
    smac_audio_event events[SMAC_AUDIO_EVENT_LOG_CAP];
    size_t event_count;
    uint64_t total_events;
    uint64_t total_frames;
} smac_audio_engine;

/* Module id as listed in MASTER-PLAN.md §3 / smac_components(). */
const char *smac_audio_component(void);

void smac_audio_init(smac_audio_engine *eng, const smac_vfs *vfs, uint64_t pres_seed);
void smac_audio_free(smac_audio_engine *eng);
/* Configure hooks only while the audio thread is stopped. */
void smac_audio_set_lock(smac_audio_engine *eng, void (*lock_fn)(void *),
                         void (*unlock_fn)(void *), void *user);

uint64_t smac_audio_path_hash(const char *path);
uint64_t smac_audio_cue_hash(smac_audio_cue cue);
uint64_t smac_audio_theme_hash(smac_audio_theme theme);

int smac_audio_register_pcm(smac_audio_engine *eng, uint64_t path_hash,
                            const int16_t *samples, size_t frame_count,
                            uint32_t sample_rate, uint16_t channels);
int smac_audio_play_cue(smac_audio_engine *eng, smac_audio_cue cue);
int smac_audio_play_battle(smac_audio_engine *eng);
int smac_audio_play_wav_hash(smac_audio_engine *eng, uint64_t path_hash,
                             int pan, uint8_t gain);

int smac_audio_queue_speech_hash(smac_audio_engine *eng, uint64_t path_hash,
                                 int is_mp3, int interrupt_current);
int smac_audio_queue_speech_pcm(smac_audio_engine *eng, uint64_t tag_hash,
                                const int16_t *samples, size_t frame_count,
                                uint32_t sample_rate, uint16_t channels,
                                int interrupt_current);
void smac_audio_skip_speech(smac_audio_engine *eng);
void smac_audio_clear_speech(smac_audio_engine *eng);

int smac_audio_load_amb(smac_audio_engine *eng, const uint8_t *data, size_t len,
                        smac_audio_theme theme_tag);
int smac_audio_set_theme(smac_audio_engine *eng, smac_audio_theme theme);
void smac_audio_stop_music(smac_audio_engine *eng);
void smac_audio_service_reloads(smac_audio_engine *eng);

size_t smac_audio_mix(smac_audio_engine *eng, int16_t *out_stereo, size_t frame_count);
/* Caller holds the configured lock when using this entry point. */
size_t smac_audio_mix_locked(smac_audio_engine *eng, int16_t *out_stereo, size_t frame_count);
void smac_audio_clear_events(smac_audio_engine *eng);

/* Internal shared helpers between audio.c and amb_sched.c. */
static inline void audio_lock(smac_audio_engine *eng)
{
    if (eng->lock_fn)
        eng->lock_fn(eng->lock_user);
}
static inline void audio_unlock(smac_audio_engine *eng)
{
    if (eng->unlock_fn)
        eng->unlock_fn(eng->lock_user);
}
void smac_audio_stop_music_unlocked(smac_audio_engine *eng);
void smac_audio_unpin_all_unlocked(smac_audio_engine *eng);
void smac_audio_set_sample_pin_unlocked(smac_audio_engine *eng, uint64_t path_hash, int pin);
int smac_audio_preload_sample_pinned(smac_audio_engine *eng, uint64_t path_hash, int pin);
void smac_audio_queue_pending_note_unlocked(smac_audio_engine *eng, const smac_audio_pending_note *note);
void smac_audio_cancel_pending_note_unlocked(smac_audio_engine *eng, uint8_t channel, uint8_t key);
void smac_audio_clear_speech_unlocked(smac_audio_engine *eng);
int smac_audio_load_amb_unlocked(smac_audio_engine *eng, const uint8_t *data, size_t len,
                                 smac_audio_theme theme_tag);
int smac_audio_play_wav_hash_unlocked(smac_audio_engine *eng, uint64_t path_hash,
                                      int pan, uint8_t gain);
void smac_audio_log_event(smac_audio_engine *eng, smac_audio_event_kind kind,
                          uint8_t channel, uint8_t key, uint8_t track,
                          int32_t program, uint64_t path_hash);
const char *smac_audio_find_vfs_by_hash(const smac_vfs *vfs, uint64_t want_hash);
int smac_audio_find_cached_sample(smac_audio_engine *eng, uint64_t path_hash);
void smac_audio_preload_sample(smac_audio_engine *eng, uint64_t path_hash);
int smac_audio_find_or_load_sample(smac_audio_engine *eng, uint64_t path_hash);
int smac_audio_start_voice(smac_audio_engine *eng, int sample_slot,
                           uint64_t path_hash, int is_amb, uint8_t channel,
                           uint8_t key, uint8_t track, uint32_t amb_flags,
                           int pan, uint16_t gain);
size_t smac_audio_amb_next_chunk(smac_audio_engine *eng, size_t max_frames);
void smac_audio_amb_advance(smac_audio_engine *eng, size_t frames);

#endif
