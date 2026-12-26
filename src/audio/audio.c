/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "audio/audio.h"
#include "fmt/mp3.h"
#include "fmt/wav.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

static const uint64_t cue_hashes[SMAC_AUDIO_CUE_COUNT] = {
    [SMAC_AUDIO_CUE_MENU_CLICK]      = UINT64_C(0x8b402ff75ce504f6),
    [SMAC_AUDIO_CUE_BUTTON_CHANGE]   = UINT64_C(0xeb4a2125f53fb7ed),
    [SMAC_AUDIO_CUE_EXPLOSION]       = UINT64_C(0x68dff047f0aa4883),
    [SMAC_AUDIO_CUE_BATTLE_A]        = UINT64_C(0x89e044158456f566),
    [SMAC_AUDIO_CUE_BATTLE_B]        = UINT64_C(0xc2a5e42e4837bfe1),
    [SMAC_AUDIO_CUE_INVALID_CMD]     = UINT64_C(0x4bb8e050da789e3c),
    [SMAC_AUDIO_CUE_LOW_ENERGY]      = UINT64_C(0x1c3d4c412184fdf3),
    [SMAC_AUDIO_CUE_DRONE_RIOT]      = UINT64_C(0x198794b67e94b5e7),
    [SMAC_AUDIO_CUE_DRONE_RIOT_END]  = UINT64_C(0x8f4f64ea49a4555f),
    [SMAC_AUDIO_CUE_GOLDEN_AGE]      = UINT64_C(0x89b8c3e83cf53559),
    [SMAC_AUDIO_CUE_GOLDEN_AGE_END]  = UINT64_C(0xaa6da3b8ba88f182),
    [SMAC_AUDIO_CUE_POD_RECOVERED]   = UINT64_C(0x7184f65e2f748364),
    [SMAC_AUDIO_CUE_NATIVE_ATTACK]   = UINT64_C(0x1d914e21d458b9bf),
    [SMAC_AUDIO_CUE_NEW_DATA]        = UINT64_C(0x648eb6d6b68f6648),
    [SMAC_AUDIO_CUE_MISSION_OK]      = UINT64_C(0x7085700663070776),
    [SMAC_AUDIO_CUE_MISSION_ABORT]   = UINT64_C(0xe29facbfdff7ac33),
    [SMAC_AUDIO_CUE_FACTION_GONE]    = UINT64_C(0xfc746578f3b7a845),
    [SMAC_AUDIO_CUE_COMBAT_REPORT]   = UINT64_C(0xb15edb49ddcf4ba4),
    [SMAC_AUDIO_CUE_NEW_ORDERS]      = UINT64_C(0x964a3180c712171d)
};

static const uint64_t theme_hashes[SMAC_AUDIO_THEME_COUNT] = {
    [SMAC_AUDIO_THEME_NONE]  = 0u,
    [SMAC_AUDIO_THEME_START] = UINT64_C(0xd9722e3e185f365b),
    [SMAC_AUDIO_THEME_SET_G] = UINT64_C(0xbd0f90b1d1742c64),
    [SMAC_AUDIO_THEME_SET_B] = UINT64_C(0x72ac6e9d0f3164f3),
    [SMAC_AUDIO_THEME_SET_M] = UINT64_C(0x6062af25bc6ad50a),
    [SMAC_AUDIO_THEME_SET_P] = UINT64_C(0x39e60eb06589a979),
    [SMAC_AUDIO_THEME_SET_S] = UINT64_C(0xb32d27b106b9b3d0),
    [SMAC_AUDIO_THEME_SET_U] = UINT64_C(0x9e845a4b17f70713),
    [SMAC_AUDIO_THEME_SET_A] = UINT64_C(0x0daa2e12cb14522e)
};

const char *smac_audio_component(void)
{
    return "audio";
}

uint64_t smac_audio_path_hash(const char *path)
{
    if (!path || !*path)
        return 0u;
    uint64_t h = UINT64_C(14695981039346656037);
    for (const unsigned char *p = (const unsigned char *)path; *p; ++p) {
        unsigned char c = *p;
        if (c == '\\')
            c = '/';
        else if (c >= 'A' && c <= 'Z')
            c = (unsigned char)(c + ('a' - 'A'));
        h ^= c;
        h *= UINT64_C(1099511628211);
    }
    return h;
}

uint64_t smac_audio_cue_hash(smac_audio_cue cue)
{
    return (unsigned)cue < SMAC_AUDIO_CUE_COUNT ? cue_hashes[cue] : 0u;
}

uint64_t smac_audio_theme_hash(smac_audio_theme theme)
{
    return (unsigned)theme < SMAC_AUDIO_THEME_COUNT ? theme_hashes[theme] : 0u;
}

void smac_audio_log_event(smac_audio_engine *eng, smac_audio_event_kind kind,
                          uint8_t channel, uint8_t key, uint8_t track,
                          int32_t program, uint64_t path_hash)
{
    if (!eng)
        return;
    ++eng->total_events;
    if (eng->event_count >= SMAC_AUDIO_EVENT_LOG_CAP)
        return;
    eng->events[eng->event_count++] = (smac_audio_event){
        .sample_frame = eng->total_frames,
        .kind = (uint8_t)kind,
        .channel = channel,
        .key = key,
        .track = track,
        .program = program,
        .path_hash = path_hash
    };
}

void smac_audio_clear_events(smac_audio_engine *eng)
{
    if (!eng)
        return;
    audio_lock(eng);
    eng->event_count = 0u;
    audio_unlock(eng);
}

const char *smac_audio_find_vfs_by_hash(const smac_vfs *vfs, uint64_t want_hash)
{
    return smac_vfs_find_by_hash(vfs, want_hash);
}

static void drop_voices_using_slot(smac_audio_engine *eng, size_t slot)
{
    for (size_t i = 0u; i < SMAC_AUDIO_MAX_VOICES; ++i) {
        if (eng->voices[i].active && eng->voices[i].sample_slot == slot)
            eng->voices[i].active = 0u;
    }
}

static int slot_in_use_by_voice(const smac_audio_engine *eng, size_t slot)
{
    for (size_t i = 0u; i < SMAC_AUDIO_MAX_VOICES; ++i) {
        if (eng->voices[i].active && eng->voices[i].sample_slot == slot)
            return 1;
    }
    return 0;
}

static void free_sample_slot(smac_audio_engine *eng, size_t slot)
{
    smac_audio_sample *s = &eng->cache[slot];
    if (!s->used)
        return;
    drop_voices_using_slot(eng, slot);
    if (eng->cache_bytes >= s->byte_size)
        eng->cache_bytes -= s->byte_size;
    else
        eng->cache_bytes = 0u;
    free(s->samples);
    *s = (smac_audio_sample){0};
}

static int evict_one_lru_slot(smac_audio_engine *eng, int allow_active_voice_slot)
{
    size_t victim = SMAC_AUDIO_CACHE_SLOTS;
    for (size_t i = 0u; i < SMAC_AUDIO_CACHE_SLOTS; ++i) {
        if (!eng->cache[i].used || eng->cache[i].pinned != 0u)
            continue;
        if (!allow_active_voice_slot && slot_in_use_by_voice(eng, i))
            continue;
        if (victim == SMAC_AUDIO_CACHE_SLOTS ||
            eng->cache[i].last_used < eng->cache[victim].last_used)
            victim = i;
    }
    if (victim == SMAC_AUDIO_CACHE_SLOTS)
        return -1;
    free_sample_slot(eng, victim);
    return 0;
}

void smac_audio_unpin_all_unlocked(smac_audio_engine *eng)
{
    if (!eng)
        return;
    for (size_t i = 0u; i < SMAC_AUDIO_CACHE_SLOTS; ++i)
        eng->cache[i].pinned = 0u;
}

void smac_audio_set_sample_pin_unlocked(smac_audio_engine *eng, uint64_t path_hash, int pin)
{
    if (!eng || !path_hash)
        return;
    smac_audio_sample *s = NULL;
    size_t pinned_slots = 0u, pinned_bytes = 0u;
    for (size_t i = 0u; i < SMAC_AUDIO_CACHE_SLOTS; ++i) {
        if (eng->cache[i].used && eng->cache[i].path_hash == path_hash)
            s = &eng->cache[i];
        if (eng->cache[i].used && eng->cache[i].pinned) {
            ++pinned_slots;
            pinned_bytes += eng->cache[i].byte_size;
        }
    }
    if (!s)
        return;
    if (!pin) {
        s->pinned = 0u;
        return;
    }
    if (s->pinned)
        return;
    size_t limit = eng->cache_limit_bytes ? eng->cache_limit_bytes : SMAC_AUDIO_CACHE_MAX_BYTES;
    size_t pin_limit = (limit / 4u) * 3u;
    if (pinned_slots < SMAC_AUDIO_CACHE_SLOTS - 8u && pinned_bytes <= pin_limit &&
        s->byte_size <= pin_limit - pinned_bytes)
        s->pinned = 1u;
}

void smac_audio_queue_pending_note_unlocked(smac_audio_engine *eng, const smac_audio_pending_note *note)
{
    if (!eng || !note || !note->path_hash)
        return;
    uint8_t ch = note->channel & 15u, k = note->key & 127u;
    for (size_t i = 0u; i < eng->pending_note_count; ++i) {
        smac_audio_pending_note *p = &eng->pending_notes[i];
        if (p->channel == ch && p->key == k && p->theme_gen == note->theme_gen) {
            *p = *note;
            p->channel = ch;
            p->key = k;
            return;
        }
    }
    if (eng->pending_note_count < SMAC_AUDIO_RELOAD_QUEUE_CAP) {
        smac_audio_pending_note *p = &eng->pending_notes[eng->pending_note_count++];
        *p = *note;
        p->channel = ch;
        p->key = k;
    }
}

void smac_audio_cancel_pending_note_unlocked(smac_audio_engine *eng, uint8_t channel, uint8_t key)
{
    if (!eng)
        return;
    uint8_t ch = channel & 15u, k = key & 127u;
    size_t out = 0u;
    for (size_t i = 0u; i < eng->pending_note_count; ++i) {
        smac_audio_pending_note *p = &eng->pending_notes[i];
        if (p->channel != ch || p->key != k || (p->amb_flags & 1u) != 0u)
            eng->pending_notes[out++] = *p;
    }
    eng->pending_note_count = out;
}

static int cache_store_owned(smac_audio_engine *eng, uint64_t path_hash,
                             int16_t *owned_samples, size_t frame_count,
                             uint32_t sample_rate, uint16_t channels, int allow_voice_evict)
{
    if (!eng || path_hash == 0u || !owned_samples || frame_count == 0u ||
        (channels != 1u && channels != 2u) ||
        (sample_rate != 22050u && sample_rate != 44100u)) {
        free(owned_samples);
        return -2;
    }
    if (frame_count > SIZE_MAX / channels / sizeof(int16_t)) {
        free(owned_samples);
        return -2;
    }
    size_t byte_size = frame_count * (size_t)channels * sizeof(int16_t);
    size_t limit = eng->cache_limit_bytes ? eng->cache_limit_bytes : SMAC_AUDIO_CACHE_MAX_BYTES;
    if (byte_size > limit) {
        free(owned_samples);
        return -2;
    }

    size_t after_bytes = eng->cache_bytes, free_or_evict = 0u, evict_bytes = 0u;
    for (size_t i = 0u; i < SMAC_AUDIO_CACHE_SLOTS; ++i) {
        if (!eng->cache[i].used) {
            ++free_or_evict;
        } else if (eng->cache[i].path_hash == path_hash) {
            ++free_or_evict;
            after_bytes = after_bytes > eng->cache[i].byte_size
                ? after_bytes - eng->cache[i].byte_size : 0u;
        } else if (!eng->cache[i].pinned &&
                   (allow_voice_evict || !slot_in_use_by_voice(eng, i))) {
            ++free_or_evict;
            evict_bytes = eng->cache[i].byte_size > SIZE_MAX - evict_bytes
                ? SIZE_MAX : evict_bytes + eng->cache[i].byte_size;
        }
    }
    size_t min_bytes = after_bytes > evict_bytes ? after_bytes - evict_bytes : 0u;
    if (free_or_evict == 0u || min_bytes > limit || byte_size > limit - min_bytes) {
        free(owned_samples);
        return -1;
    }

    uint8_t was_pinned = 0u;
    for (size_t i = 0u; i < SMAC_AUDIO_CACHE_SLOTS; ++i) {
        if (eng->cache[i].used && eng->cache[i].path_hash == path_hash) {
            if (eng->cache[i].pinned)
                was_pinned = 1u;
            free_sample_slot(eng, i);
        }
    }

    while (eng->cache_bytes > limit - byte_size) {
        if (evict_one_lru_slot(eng, 0) != 0 && (!allow_voice_evict || evict_one_lru_slot(eng, 1) != 0)) {
            free(owned_samples);
            return -1;
        }
    }

    size_t slot = SMAC_AUDIO_CACHE_SLOTS;
    for (size_t i = 0u; i < SMAC_AUDIO_CACHE_SLOTS; ++i) {
        if (!eng->cache[i].used) {
            slot = i;
            break;
        }
    }
    if (slot == SMAC_AUDIO_CACHE_SLOTS) {
        if (evict_one_lru_slot(eng, 0) != 0 && (!allow_voice_evict || evict_one_lru_slot(eng, 1) != 0)) {
            free(owned_samples);
            return -1;
        }
        for (size_t i = 0u; i < SMAC_AUDIO_CACHE_SLOTS; ++i) {
            if (!eng->cache[i].used) {
                slot = i;
                break;
            }
        }
    }
    if (slot == SMAC_AUDIO_CACHE_SLOTS) {
        free(owned_samples);
        return -1;
    }

    eng->cache[slot] = (smac_audio_sample){
        .path_hash = path_hash,
        .sample_rate = sample_rate,
        .channels = channels,
        .frame_count = frame_count,
        .samples = owned_samples,
        .byte_size = byte_size,
        .last_used = ++eng->cache_tick,
        .used = 1u
    };
    eng->cache_bytes += byte_size;
    if (was_pinned)
        smac_audio_set_sample_pin_unlocked(eng, path_hash, 1);
    return (int)slot;
}

void smac_audio_init(smac_audio_engine *eng, const smac_vfs *vfs, uint64_t pres_seed)
{
    if (!eng)
        return;
    memset(eng, 0, sizeof(*eng));
    eng->vfs = vfs;
    smac_rng_seed(&eng->pres_rng, pres_seed ? pres_seed : UINT64_C(0xA0D10534));
    eng->cache_limit_bytes = SMAC_AUDIO_CACHE_MAX_BYTES;
    eng->music_duck_q8 = 256u;
    eng->master_vol = 256u;
    eng->music_vol = 180u;
    eng->sfx_vol = 220u;
    eng->speech_vol = 256u;
    eng->mute_gain_q8 = 256u;
}

void smac_audio_set_lock(smac_audio_engine *eng, void (*lock_fn)(void *),
                         void (*unlock_fn)(void *), void *user)
{
    if (!eng)
        return;
    eng->lock_fn = lock_fn;
    eng->unlock_fn = unlock_fn;
    eng->lock_user = user;
}

void smac_audio_free(smac_audio_engine *eng)
{
    if (!eng)
        return;
    smac_audio_stop_music_unlocked(eng);
    smac_audio_clear_speech_unlocked(eng);
    for (size_t i = 0u; i < SMAC_AUDIO_CACHE_SLOTS; ++i)
        free(eng->cache[i].samples);
    memset(eng, 0, sizeof(*eng));
}

int smac_audio_register_pcm(smac_audio_engine *eng, uint64_t path_hash,
                            const int16_t *samples, size_t frame_count,
                            uint32_t sample_rate, uint16_t channels)
{
    if (!eng || path_hash == 0u || !samples || frame_count == 0u ||
        (channels != 1u && channels != 2u) ||
        (sample_rate != 22050u && sample_rate != 44100u) ||
        frame_count > SIZE_MAX / channels / sizeof(int16_t))
        return -1;
    size_t bytes = frame_count * (size_t)channels * sizeof(int16_t);
    int16_t *copy = malloc(bytes);
    if (!copy)
        return -1;
    memcpy(copy, samples, bytes);
    audio_lock(eng);
    int rc = cache_store_owned(eng, path_hash, copy, frame_count, sample_rate, channels, 1);
    audio_unlock(eng);
    return rc >= 0 ? 0 : -1;
}

int smac_audio_find_or_load_sample(smac_audio_engine *eng, uint64_t path_hash)
{
    if (!eng || path_hash == 0u)
        return -1;
    int cached = smac_audio_find_cached_sample(eng, path_hash);
    if (cached >= 0)
        return cached;
    if (!eng->vfs)
        return -1;
    const char *path = smac_audio_find_vfs_by_hash(eng->vfs, path_hash);
    if (!path)
        return -1;
    uint8_t *buf = NULL;
    size_t len = 0u;
    if (smac_vfs_read_file(eng->vfs, path, SMAC_WAV_MAX_FILE_BYTES, &buf, &len) != 0)
        return -1;
    smac_wav wav = {0};
    int rc = smac_wav_decode(buf, len, &wav);
    free(buf);
    if (rc != 0)
        return -1;
    int slot = cache_store_owned(eng, path_hash, wav.samples, wav.frame_count,
                                 wav.sample_rate, wav.channels, 1);
    if (slot < 0)
        return -1;
    return slot;
}

int smac_audio_find_cached_sample(smac_audio_engine *eng, uint64_t path_hash)
{
    if (!eng || !path_hash)
        return -1;
    for (size_t i = 0u; i < SMAC_AUDIO_CACHE_SLOTS; ++i) {
        if (eng->cache[i].used && eng->cache[i].path_hash == path_hash) {
            eng->cache[i].last_used = ++eng->cache_tick;
            return (int)i;
        }
    }
    return -1;
}

static int prepare_wav_sample(const smac_audio_engine *eng, uint64_t path_hash,
                              smac_wav *out)
{
    if (!eng->vfs)
        return -1;
    const char *path = smac_audio_find_vfs_by_hash(eng->vfs, path_hash);
    if (!path)
        return -1;
    uint8_t *buf = NULL;
    size_t len = 0u;
    if (smac_vfs_read_file(eng->vfs, path, SMAC_WAV_MAX_FILE_BYTES, &buf, &len) != 0)
        return -1;
    int rc = smac_wav_decode(buf, len, out);
    free(buf);
    return rc == 0 ? 0 : -1;
}

int smac_audio_preload_sample_pinned(smac_audio_engine *eng, uint64_t path_hash, int pin)
{
    if (!eng || !path_hash)
        return -1;
    audio_lock(eng);
    if (smac_audio_find_cached_sample(eng, path_hash) >= 0) {
        if (pin)
            smac_audio_set_sample_pin_unlocked(eng, path_hash, 1);
        audio_unlock(eng);
        return 0;
    }
    if (!eng->vfs) {
        audio_unlock(eng);
        return -1;
    }
    audio_unlock(eng);
    smac_wav wav = {0};
    if (prepare_wav_sample(eng, path_hash, &wav) != 0)
        return -1;
    audio_lock(eng);
    if (smac_audio_find_cached_sample(eng, path_hash) >= 0) {
        free(wav.samples);
        if (pin)
            smac_audio_set_sample_pin_unlocked(eng, path_hash, 1);
        audio_unlock(eng);
        return 0;
    }
    int slot = cache_store_owned(eng, path_hash, wav.samples, wav.frame_count,
                                 wav.sample_rate, wav.channels, 0);
    if (slot >= 0 && pin)
        smac_audio_set_sample_pin_unlocked(eng, path_hash, 1);
    audio_unlock(eng);
    return slot >= 0 ? 0 : (slot == -1 ? 1 : -1);
}

void smac_audio_preload_sample(smac_audio_engine *eng, uint64_t path_hash)
{
    (void)smac_audio_preload_sample_pinned(eng, path_hash, 0);
}

static void service_pending_speech(smac_audio_engine *eng);

void smac_audio_service_reloads(smac_audio_engine *eng)
{
    if (!eng)
        return;
    smac_audio_pending_note notes[SMAC_AUDIO_RELOAD_QUEUE_CAP];
    audio_lock(eng);
    size_t count = eng->pending_note_count;
    if (count > SMAC_AUDIO_RELOAD_QUEUE_CAP)
        count = SMAC_AUDIO_RELOAD_QUEUE_CAP;
    if (count > 0u)
        memcpy(notes, eng->pending_notes, count * sizeof(*notes));
    eng->pending_note_count = 0u;
    audio_unlock(eng);
    for (size_t i = 0u; i < count; ++i) {
        uint8_t ch = notes[i].channel & 15u, key = notes[i].key & 127u;
        audio_lock(eng);
        if (!(eng->music.active && eng->music.theme_gen == notes[i].theme_gen &&
              notes[i].note_gen != 0u && eng->music.key_note_gen[ch][key] == notes[i].note_gen &&
              (((notes[i].amb_flags & 1u) != 0u) ||
               ((eng->music.key_held[ch][key >> 3] & (uint8_t)(1u << (key & 7u))) != 0u)))) {
            audio_unlock(eng);
            continue;
        }
        int sslot = smac_audio_find_cached_sample(eng, notes[i].path_hash);
        if (sslot >= 0) {
            smac_audio_set_sample_pin_unlocked(eng, notes[i].path_hash, 1);
            int vslot = smac_audio_start_voice(eng, sslot, notes[i].path_hash, 1,
                ch, key, notes[i].track, notes[i].amb_flags, notes[i].pan, notes[i].gain);
            if (vslot >= 0)
                eng->voices[vslot].release_frames = notes[i].release_frames ? notes[i].release_frames : 1u;
            audio_unlock(eng);
            continue;
        }
        audio_unlock(eng);
        int prc = smac_audio_preload_sample_pinned(eng, notes[i].path_hash, 0);
        audio_lock(eng);
        if (eng->music.active && eng->music.theme_gen == notes[i].theme_gen &&
            notes[i].note_gen != 0u && eng->music.key_note_gen[ch][key] == notes[i].note_gen &&
            (((notes[i].amb_flags & 1u) != 0u) ||
             ((eng->music.key_held[ch][key >> 3] & (uint8_t)(1u << (key & 7u))) != 0u))) {
            sslot = smac_audio_find_cached_sample(eng, notes[i].path_hash);
            if (sslot >= 0) {
                smac_audio_set_sample_pin_unlocked(eng, notes[i].path_hash, 1);
                int vslot = smac_audio_start_voice(eng, sslot, notes[i].path_hash, 1,
                    ch, key, notes[i].track, notes[i].amb_flags, notes[i].pan, notes[i].gain);
                if (vslot >= 0)
                    eng->voices[vslot].release_frames = notes[i].release_frames ? notes[i].release_frames : 1u;
            } else if ((prc == 0 || prc == 1) && notes[i].retries < 60u) {
                ++notes[i].retries;
                smac_audio_queue_pending_note_unlocked(eng, &notes[i]);
            }
        }
        audio_unlock(eng);
    }

    for (unsigned i = 0u; i < 2u; ++i) {
        audio_lock(eng);
        if (eng->preload_count == 0u || !eng->music.active ||
            eng->music.theme_gen != eng->preload_theme_gen) {
            eng->preload_head = 0u;
            eng->preload_count = 0u;
            eng->preload_theme_gen = 0u;
            audio_unlock(eng);
            break;
        }
        uint32_t gen = eng->preload_theme_gen;
        uint64_t hash = eng->preload_queue[eng->preload_head];
        eng->preload_head = (eng->preload_head + 1u) % SMAC_AUDIO_CACHE_SLOTS;
        --eng->preload_count;
        audio_unlock(eng);

        (void)smac_audio_preload_sample_pinned(eng, hash, 0);
        audio_lock(eng);
        if (eng->music.active && eng->music.theme_gen == gen)
            smac_audio_set_sample_pin_unlocked(eng, hash, 1);
        audio_unlock(eng);
    }

    service_pending_speech(eng);
}

/* Success leaves the audio lock held; failure leaves it unlocked. */
static int lock_and_ensure_sample(smac_audio_engine *eng, uint64_t path_hash,
                                  int *out_slot)
{
    audio_lock(eng);
    int slot = smac_audio_find_cached_sample(eng, path_hash);
    if (slot >= 0) {
        *out_slot = slot;
        return 0;
    }
    audio_unlock(eng);
    smac_wav wav = {0};
    if (prepare_wav_sample(eng, path_hash, &wav) != 0)
        return -1;
    audio_lock(eng);
    slot = smac_audio_find_cached_sample(eng, path_hash);
    if (slot >= 0)
        free(wav.samples);
    else
        slot = cache_store_owned(eng, path_hash, wav.samples, wav.frame_count,
                                 wav.sample_rate, wav.channels, 1);
    if (slot < 0) {
        audio_unlock(eng);
        return -1;
    }
    *out_slot = slot;
    return 0;
}

int smac_audio_start_voice(smac_audio_engine *eng, int sample_slot,
                           uint64_t path_hash, int is_amb, uint8_t channel,
                           uint8_t key, uint8_t track, uint32_t amb_flags,
                           int pan, uint16_t gain)
{
    if (!eng || sample_slot < 0 || (size_t)sample_slot >= SMAC_AUDIO_CACHE_SLOTS ||
        !eng->cache[sample_slot].used)
        return -1;
    size_t slot = SMAC_AUDIO_MAX_VOICES;
    for (size_t i = 0u; i < SMAC_AUDIO_MAX_VOICES; ++i) {
        if (!eng->voices[i].active) {
            slot = i;
            break;
        }
    }
    if (slot == SMAC_AUDIO_MAX_VOICES) {
        for (size_t i = 0u; i < SMAC_AUDIO_MAX_VOICES; ++i) {
            if (eng->voices[i].releasing &&
                (slot == SMAC_AUDIO_MAX_VOICES || eng->voices[i].age < eng->voices[slot].age))
                slot = i;
        }
    }
    if (slot == SMAC_AUDIO_MAX_VOICES) {
        for (size_t i = 0u; i < SMAC_AUDIO_MAX_VOICES; ++i) {
            if (!eng->voices[i].is_amb &&
                (slot == SMAC_AUDIO_MAX_VOICES || eng->voices[i].age < eng->voices[slot].age))
                slot = i;
        }
    }
    if (slot == SMAC_AUDIO_MAX_VOICES) {
        slot = 0u;
        for (size_t i = 1u; i < SMAC_AUDIO_MAX_VOICES; ++i) {
            if (eng->voices[i].age < eng->voices[slot].age)
                slot = i;
        }
    }
    if (pan < -100) pan = -100;
    if (pan > 100) pan = 100;
    eng->voices[slot] = (smac_audio_voice){
        .active = 1u,
        .is_amb = is_amb ? 1u : 0u,
        .releasing = 0u,
        .channel = channel,
        .key = key,
        .track = track,
        .theme_gen = is_amb ? eng->music.theme_gen : 0u,
        .amb_flags = amb_flags,
        .release_frames = 0u,
        .release_pos = 0u,
        .gain = gain,
        .pan = (int8_t)pan,
        .sample_slot = (size_t)sample_slot,
        .path_hash = path_hash,
        .cursor_fp = 0u,
        .age = ++eng->voice_tick
    };
    return (int)slot;
}

int smac_audio_play_wav_hash_unlocked(smac_audio_engine *eng, uint64_t path_hash,
                             int pan, uint8_t gain)
{
    if (!eng || path_hash == 0u)
        return -1;
    int sslot = smac_audio_find_or_load_sample(eng, path_hash);
    if (sslot < 0)
        return -1;
    return smac_audio_start_voice(eng, sslot, path_hash, 0, 0u, 0u, 0u, 0u,
                                  pan, (uint16_t)gain + (gain ? 1u : 0u)) >= 0 ? 0 : -1;
}

int smac_audio_play_wav_hash(smac_audio_engine *eng, uint64_t path_hash,
                             int pan, uint8_t gain)
{
    if (!eng || path_hash == 0u)
        return -1;
    int sslot;
    if (lock_and_ensure_sample(eng, path_hash, &sslot) != 0)
        return -1;
    int rc = smac_audio_start_voice(eng, sslot, path_hash, 0, 0u, 0u, 0u, 0u,
                                    pan, (uint16_t)gain + (gain ? 1u : 0u));
    audio_unlock(eng);
    return rc >= 0 ? 0 : -1;
}

static int cue_in_cooldown(const smac_audio_engine *eng, smac_audio_cue cue)
{
    return (cue == SMAC_AUDIO_CUE_MENU_CLICK || cue == SMAC_AUDIO_CUE_BUTTON_CHANGE) &&
           eng->cue_has_played[cue] &&
           eng->total_frames - eng->cue_last_frame[cue] < SMAC_AUDIO_COOLDOWN_FRAMES;
}

int smac_audio_play_cue(smac_audio_engine *eng, smac_audio_cue cue)
{
    if (!eng || (unsigned)cue >= SMAC_AUDIO_CUE_COUNT)
        return -1;
    if (cue == SMAC_AUDIO_CUE_MENU_CLICK || cue == SMAC_AUDIO_CUE_BUTTON_CHANGE) {
        audio_lock(eng);
        int cooldown = cue_in_cooldown(eng, cue);
        audio_unlock(eng);
        if (cooldown)
            return 0;
    }
    uint64_t hash = cue_hashes[cue];
    int sslot;
    if (lock_and_ensure_sample(eng, hash, &sslot) != 0)
        return -1;
    if (cue_in_cooldown(eng, cue)) {
        audio_unlock(eng);
        return 0;
    }
    if (smac_audio_start_voice(eng, sslot, hash, 0, 0u, 0u, 0u, 0u, 0, 256u) < 0) {
        audio_unlock(eng);
        return -1;
    }
    eng->cue_has_played[cue] = 1u;
    eng->cue_last_frame[cue] = eng->total_frames;
    smac_audio_log_event(eng, SMAC_AUDIO_EV_SFX_TRIGGER, 0u, (uint8_t)cue, 0u, 0, hash);
    audio_unlock(eng);
    return 0;
}

int smac_audio_play_battle(smac_audio_engine *eng)
{
    if (!eng)
        return -1;
    audio_lock(eng);
    smac_audio_cue cue = smac_rng_below(&eng->pres_rng, 2u)
        ? SMAC_AUDIO_CUE_BATTLE_B : SMAC_AUDIO_CUE_BATTLE_A;
    audio_unlock(eng);
    int rc = smac_audio_play_cue(eng, cue);
    if (rc != 0)
        rc = smac_audio_play_cue(eng, cue == SMAC_AUDIO_CUE_BATTLE_A
                                 ? SMAC_AUDIO_CUE_BATTLE_B : SMAC_AUDIO_CUE_BATTLE_A);
    return rc;
}

static void pop_speech_head(smac_audio_engine *eng)
{
    eng->speech_queue[eng->speech_head] = (smac_audio_speech_item){0};
    eng->speech_head = (eng->speech_head + 1u) % SMAC_AUDIO_SPEECH_QUEUE_CAP;
    --eng->speech_count;
}

static void stop_active_speech(smac_audio_engine *eng, int log_skip)
{
    if (eng->speech_playing && log_skip) {
        smac_audio_log_event(eng, SMAC_AUDIO_EV_SPEECH_SKIP, 0u, 0u, 0u, 0,
                             eng->active_speech_hash);
        if (eng->last_speech_l != 0 || eng->last_speech_r != 0) {
            eng->speech_declick_l = eng->last_speech_l;
            eng->speech_declick_r = eng->last_speech_r;
            eng->speech_declick_rem = 64u;
        }
    }
    eng->last_speech_l = 0;
    eng->last_speech_r = 0;
    free(eng->active_speech);
    eng->active_speech = NULL;
    eng->active_speech_rate = 0u;
    eng->active_speech_ch = 0u;
    eng->active_speech_frames = 0u;
    eng->active_speech_fp = 0u;
    eng->active_speech_hash = 0u;
    eng->speech_playing = 0u;
}

void smac_audio_clear_speech_unlocked(smac_audio_engine *eng)
{
    if (!eng)
        return;
    stop_active_speech(eng, 1);
    while (eng->speech_count > 0u) {
        free(eng->speech_queue[eng->speech_head].samples);
        pop_speech_head(eng);
    }
    eng->speech_head = 0u;
    eng->speech_decode_pending = 0u;
    ++eng->speech_request_gen;
}

void smac_audio_clear_speech(smac_audio_engine *eng)
{
    if (!eng)
        return;
    audio_lock(eng);
    smac_audio_clear_speech_unlocked(eng);
    audio_unlock(eng);
}

void smac_audio_skip_speech(smac_audio_engine *eng)
{
    if (!eng)
        return;
    audio_lock(eng);
    stop_active_speech(eng, 1);
    audio_unlock(eng);
}

static int decode_speech_from_vfs(const smac_vfs *vfs, uint64_t path_hash,
                                  int is_mp3, int16_t **out_pcm,
                                  size_t *out_frames, uint32_t *out_rate,
                                  uint16_t *out_ch)
{
    const char *path = smac_audio_find_vfs_by_hash(vfs, path_hash);
    if (!path)
        return -1;
    uint8_t *buf = NULL;
    size_t len = 0u;
    size_t limit = is_mp3 ? SMAC_MP3_MAX_FILE_BYTES : SMAC_WAV_MAX_FILE_BYTES;
    if (smac_vfs_read_file(vfs, path, limit, &buf, &len) != 0)
        return -1;
    int16_t *pcm = NULL;
    size_t frames = 0u;
    uint32_t rate = 0u;
    uint16_t ch = 0u;
    if (is_mp3) {
        smac_mp3 mp3 = {0};
        if (smac_mp3_decode(buf, len, &mp3) == SMAC_MP3_OK) {
            pcm = mp3.samples;
            frames = mp3.frame_count;
            rate = mp3.sample_rate;
            ch = mp3.channels;
        }
    } else {
        smac_wav wav = {0};
        if (smac_wav_decode(buf, len, &wav) == 0) {
            pcm = wav.samples;
            frames = wav.frame_count;
            rate = wav.sample_rate;
            ch = wav.channels;
        }
    }
    free(buf);
    if (!pcm || frames == 0u || (ch != 1u && ch != 2u) ||
        (rate != 22050u && rate != 44100u)) {
        free(pcm);
        return -1;
    }
    *out_pcm = pcm;
    *out_frames = frames;
    *out_rate = rate;
    *out_ch = ch;
    return 0;
}

static void service_pending_speech(smac_audio_engine *eng)
{
    audio_lock(eng);
    if (!eng->speech_decode_pending) {
        audio_unlock(eng);
        return;
    }
    uint32_t gen = eng->speech_request_gen;
    smac_audio_speech_item item = eng->speech_queue[eng->speech_head];
    eng->speech_decode_pending = 0u;
    audio_unlock(eng);

    int decoded = decode_speech_from_vfs(eng->vfs, item.tag_hash, item.is_mp3,
                                         &item.samples, &item.frame_count,
                                         &item.sample_rate, &item.channels) == 0;

    audio_lock(eng);
    /* A clear also invalidates a request that has already started decoding. */
    if (eng->speech_request_gen != gen) {
        audio_unlock(eng);
        free(item.samples);
        return;
    }
    if (decoded) {
        item.is_pcm = 1u;
        item.awaiting_decode = 0u;
        eng->speech_queue[eng->speech_head] = item;
    } else {
        pop_speech_head(eng);
    }
    audio_unlock(eng);
}

int smac_audio_queue_speech_hash(smac_audio_engine *eng, uint64_t path_hash,
                                 int is_mp3, int interrupt_current)
{
    if (!eng || path_hash == 0u)
        return -1;
    if (eng->lock_fn != NULL && eng->vfs != NULL && interrupt_current) {
        audio_lock(eng);
        smac_audio_clear_speech_unlocked(eng);
        eng->speech_queue[eng->speech_head] = (smac_audio_speech_item){
            .tag_hash = path_hash,
            .is_mp3 = is_mp3 ? 1u : 0u,
            .awaiting_decode = 1u
        };
        eng->speech_count = 1u;
        eng->speech_decode_pending = 1u;
        audio_unlock(eng);
        return 0;
    }
    if (!interrupt_current) {
        audio_lock(eng);
        int full = eng->speech_count >= SMAC_AUDIO_SPEECH_QUEUE_CAP;
        audio_unlock(eng);
        if (full)
            return -1;
    }
    int16_t *pcm = NULL;
    size_t frames = 0u;
    uint32_t rate = 0u;
    uint16_t ch = 0u;
    int decoded = 0;
    if (eng->vfs) {
        if (decode_speech_from_vfs(eng->vfs, path_hash, is_mp3,
                                   &pcm, &frames, &rate, &ch) != 0)
            return -1;
        decoded = 1;
    }
    audio_lock(eng);
    if (interrupt_current)
        smac_audio_clear_speech_unlocked(eng);
    if (eng->speech_count >= SMAC_AUDIO_SPEECH_QUEUE_CAP) {
        audio_unlock(eng);
        free(pcm);
        return -1;
    }
    size_t tail = (eng->speech_head + eng->speech_count) % SMAC_AUDIO_SPEECH_QUEUE_CAP;
    eng->speech_queue[tail] = (smac_audio_speech_item){
        .tag_hash = path_hash,
        .is_mp3 = is_mp3 ? 1u : 0u,
        .is_pcm = decoded ? 1u : 0u,
        .sample_rate = rate,
        .channels = ch,
        .frame_count = frames,
        .samples = pcm
    };
    ++eng->speech_count;
    audio_unlock(eng);
    return 0;
}

int smac_audio_queue_speech_pcm(smac_audio_engine *eng, uint64_t tag_hash,
                                const int16_t *samples, size_t frame_count,
                                uint32_t sample_rate, uint16_t channels,
                                int interrupt_current)
{
    if (!eng || !samples || frame_count == 0u ||
        (channels != 1u && channels != 2u) ||
        (sample_rate != 22050u && sample_rate != 44100u) ||
        frame_count > SIZE_MAX / channels / sizeof(int16_t))
        return -1;

    size_t bytes = frame_count * (size_t)channels * sizeof(int16_t);
    int16_t *copy = malloc(bytes);
    if (!copy)
        return -1;
    memcpy(copy, samples, bytes);
    audio_lock(eng);
    if (interrupt_current)
        smac_audio_clear_speech_unlocked(eng);
    if (eng->speech_count >= SMAC_AUDIO_SPEECH_QUEUE_CAP) {
        audio_unlock(eng);
        free(copy);
        return -1;
    }
    size_t tail = (eng->speech_head + eng->speech_count) % SMAC_AUDIO_SPEECH_QUEUE_CAP;
    eng->speech_queue[tail] = (smac_audio_speech_item){
        .tag_hash = tag_hash,
        .is_pcm = 1u,
        .sample_rate = sample_rate,
        .channels = channels,
        .frame_count = frame_count,
        .samples = copy
    };
    ++eng->speech_count;
    audio_unlock(eng);
    return 0;
}

static void start_next_speech(smac_audio_engine *eng)
{
    while (!eng->speech_playing && eng->speech_count > 0u) {
        if (eng->speech_queue[eng->speech_head].awaiting_decode)
            return;
        smac_audio_speech_item item = eng->speech_queue[eng->speech_head];
        pop_speech_head(eng);

        if (item.is_pcm && item.samples && item.frame_count > 0u) {
            eng->active_speech = item.samples;
            eng->active_speech_rate = item.sample_rate;
            eng->active_speech_ch = item.channels;
            eng->active_speech_frames = item.frame_count;
            eng->active_speech_fp = 0u;
            eng->active_speech_hash = item.tag_hash;
            eng->speech_playing = 1u;
            smac_audio_log_event(eng, SMAC_AUDIO_EV_SPEECH_START, 0u, 0u, 0u, 0,
                                 item.tag_hash);
            return;
        }
        free(item.samples);
        if (eng->lock_fn)
            continue;
        int16_t *pcm = NULL;
        size_t frames = 0u;
        uint32_t rate = 0u;
        uint16_t ch = 0u;
        if (decode_speech_from_vfs(eng->vfs, item.tag_hash, item.is_mp3,
                                   &pcm, &frames, &rate, &ch) == 0) {
            eng->active_speech = pcm;
            eng->active_speech_rate = rate;
            eng->active_speech_ch = ch;
            eng->active_speech_frames = frames;
            eng->active_speech_fp = 0u;
            eng->active_speech_hash = item.tag_hash;
            eng->speech_playing = 1u;
            smac_audio_log_event(eng, SMAC_AUDIO_EV_SPEECH_START, 0u, 0u, 0u, 0,
                                 item.tag_hash);
            return;
        }
        free(pcm);
    }
}

static int16_t clip_sample(int64_t sample)
{
    if (sample > INT16_MAX)
        return INT16_MAX;
    if (sample < INT16_MIN)
        return INT16_MIN;
    return (int16_t)sample;
}

static void mix_block(smac_audio_engine *eng, int16_t *out_stereo, size_t nframes)
{
    for (size_t f = 0u; f < nframes; ++f) {
        if (!eng->speech_playing && eng->speech_count > 0u)
            start_next_speech(eng);

        if (eng->speech_playing) {
            if (eng->music_duck_q8 > 128u && (eng->total_frames & 3u) == 0u)
                --eng->music_duck_q8;
        } else {
            if (eng->music_duck_q8 < 256u && (eng->total_frames & 3u) == 0u)
                ++eng->music_duck_q8;
        }

        uint32_t amb_fade_q8 = 256u;
        if (eng->music.active && eng->music.fading_in &&
            eng->music.fade_pos < eng->music.fade_len)
            amb_fade_q8 = (uint32_t)((uint64_t)eng->music.fade_pos * 256u /
                                    eng->music.fade_len);

        int64_t acc_l = 0;
        int64_t acc_r = 0;

        for (size_t vidx = 0u; vidx < SMAC_AUDIO_MAX_VOICES; ++vidx) {
            smac_audio_voice *v = &eng->voices[vidx];
            if (!v->active)
                continue;
            const smac_audio_sample *sp = &eng->cache[v->sample_slot];
            size_t sframe = (size_t)(v->cursor_fp >> 16u);
            if (!sp->used || !sp->samples || sframe >= sp->frame_count) {
                v->active = 0u;
                continue;
            }
            int32_t l = sp->samples[sframe * sp->channels];
            int32_t r = sp->channels == 2u ? sp->samples[sframe * 2u + 1u] : l;
            uint32_t frac = (uint32_t)(v->cursor_fp & 0xFFFFu);
            if (frac != 0u && sframe + 1u < sp->frame_count) {
                int32_t l1 = sp->samples[(sframe + 1u) * sp->channels];
                int32_t r1 = sp->channels == 2u ? sp->samples[(sframe + 1u) * 2u + 1u] : l1;
                l += (int32_t)(((int64_t)(l1 - l) * frac) / 65536);
                r += (int32_t)(((int64_t)(r1 - r) * frac) / 65536);
            } else if (sp->sample_rate > SMAC_AUDIO_SAMPLE_RATE && sframe + 1u < sp->frame_count) {
                int32_t l1 = sp->samples[(sframe + 1u) * sp->channels];
                int32_t r1 = sp->channels == 2u ? sp->samples[(sframe + 1u) * 2u + 1u] : l1;
                l = (l + l1) / 2;
                r = (r + r1) / 2;
            }
            uint32_t rel_q8 = 256u;
            if (v->releasing) {
                if (v->release_pos >= v->release_frames || v->release_frames == 0u) {
                    v->active = 0u;
                    continue;
                }
                rel_q8 = (uint32_t)((uint64_t)(v->release_frames - v->release_pos) * 256u /
                                    v->release_frames);
                ++v->release_pos;
            }
            uint32_t vfade_q8 = eng->music.active && eng->music.fading_in &&
                v->theme_gen == eng->music.theme_gen ? amb_fade_q8 : 256u;
            uint32_t chan_vol = v->is_amb
                ? ((uint32_t)eng->music_vol * eng->music_duck_q8 * vfade_q8) >> 16u
                : (uint32_t)eng->sfx_vol;
            uint32_t amp = (chan_vol * (uint32_t)v->gain * rel_q8) >> 16u;
            int32_t lg = v->pan > 0 ? 256 - ((int32_t)v->pan * 256) / 100 : 256;
            int32_t rg = v->pan < 0 ? 256 + ((int32_t)v->pan * 256) / 100 : 256;
            acc_l += ((int64_t)l * (int64_t)amp * (int64_t)lg) / 65536;
            acc_r += ((int64_t)r * (int64_t)amp * (int64_t)rg) / 65536;

            uint64_t step_fp = ((uint64_t)sp->sample_rate << 16u) / SMAC_AUDIO_SAMPLE_RATE;
            v->cursor_fp += step_fp;
            if ((size_t)(v->cursor_fp >> 16u) >= sp->frame_count)
                v->active = 0u;
        }

        if (eng->speech_playing) {
            size_t sf = (size_t)(eng->active_speech_fp >> 16u);
            if (!eng->active_speech || sf >= eng->active_speech_frames) {
                uint64_t done_hash = eng->active_speech_hash;
                stop_active_speech(eng, 0);
                smac_audio_log_event(eng, SMAC_AUDIO_EV_SPEECH_END, 0u, 0u, 0u, 0, done_hash);
            } else {
                int32_t sl = eng->active_speech[sf * eng->active_speech_ch];
                int32_t sr = eng->active_speech_ch == 2u
                    ? eng->active_speech[sf * 2u + 1u] : sl;
                uint32_t frac = (uint32_t)(eng->active_speech_fp & 0xFFFFu);
                if (frac != 0u && sf + 1u < eng->active_speech_frames) {
                    int32_t l1 = eng->active_speech[(sf + 1u) * eng->active_speech_ch];
                    int32_t r1 = eng->active_speech_ch == 2u
                        ? eng->active_speech[(sf + 1u) * 2u + 1u] : l1;
                    sl += (int32_t)(((int64_t)(l1 - sl) * frac) / 65536);
                    sr += (int32_t)(((int64_t)(r1 - sr) * frac) / 65536);
                } else if (eng->active_speech_rate > SMAC_AUDIO_SAMPLE_RATE &&
                           sf + 1u < eng->active_speech_frames) {
                    int32_t l1 = eng->active_speech[(sf + 1u) * eng->active_speech_ch];
                    int32_t r1 = eng->active_speech_ch == 2u
                        ? eng->active_speech[(sf + 1u) * 2u + 1u] : l1;
                    sl = (sl + l1) / 2;
                    sr = (sr + r1) / 2;
                }
                int32_t s_out_l = (int32_t)(((int64_t)sl * (int64_t)eng->speech_vol) / 256);
                int32_t s_out_r = (int32_t)(((int64_t)sr * (int64_t)eng->speech_vol) / 256);
                acc_l += s_out_l;
                acc_r += s_out_r;
                eng->last_speech_l = clip_sample(s_out_l);
                eng->last_speech_r = clip_sample(s_out_r);
                eng->active_speech_fp += ((uint64_t)eng->active_speech_rate << 16u) /
                                         SMAC_AUDIO_SAMPLE_RATE;
                if ((size_t)(eng->active_speech_fp >> 16u) >= eng->active_speech_frames) {
                    uint64_t done_hash = eng->active_speech_hash;
                    stop_active_speech(eng, 0);
                    smac_audio_log_event(eng, SMAC_AUDIO_EV_SPEECH_END, 0u, 0u, 0u, 0,
                                         done_hash);
                }
            }
        }

        if (eng->speech_declick_rem > 0u) {
            unsigned gain = --eng->speech_declick_rem;
            acc_l += ((int64_t)eng->speech_declick_l * gain) / 63;
            acc_r += ((int64_t)eng->speech_declick_r * gain) / 63;
            if (gain == 0u) {
                eng->speech_declick_l = 0;
                eng->speech_declick_r = 0;
            }
        }

        uint16_t mute_target = eng->muted ? 0u : 256u;
        if (eng->mute_gain_q8 < mute_target) {
            eng->mute_gain_q8 = (uint16_t)(eng->mute_gain_q8 + 2u > mute_target
                ? mute_target : eng->mute_gain_q8 + 2u);
        } else if (eng->mute_gain_q8 > mute_target) {
            eng->mute_gain_q8 = (uint16_t)(eng->mute_gain_q8 > 2u + mute_target
                ? eng->mute_gain_q8 - 2u : mute_target);
        }
        if (eng->mute_gain_q8 == 0u) {
            out_stereo[f * 2u] = 0;
            out_stereo[f * 2u + 1u] = 0;
        } else {
            acc_l = (acc_l * (int64_t)eng->master_vol * (int64_t)eng->mute_gain_q8) / 65536;
            acc_r = (acc_r * (int64_t)eng->master_vol * (int64_t)eng->mute_gain_q8) / 65536;
            out_stereo[f * 2u] = clip_sample(acc_l);
            out_stereo[f * 2u + 1u] = clip_sample(acc_r);
        }
        if (eng->music.active && eng->music.fading_in) {
            if (eng->music.fade_pos < eng->music.fade_len)
                ++eng->music.fade_pos;
            if (eng->music.fade_pos >= eng->music.fade_len)
                eng->music.fading_in = 0u;
        }
        ++eng->total_frames;
    }
}

size_t smac_audio_mix_locked(smac_audio_engine *eng, int16_t *out_stereo, size_t frame_count)
{
    if (!eng || !out_stereo)
        return 0u;
    size_t done = 0u;
    while (done < frame_count) {
        size_t rem = frame_count - done;
        if (rem > 256u)
            rem = 256u;
        size_t chunk = smac_audio_amb_next_chunk(eng, rem);
        mix_block(eng, out_stereo + done * 2u, chunk);
        smac_audio_amb_advance(eng, chunk);
        done += chunk;
    }
    return done;
}

size_t smac_audio_mix(smac_audio_engine *eng, int16_t *out_stereo, size_t frame_count)
{
    if (!eng || !out_stereo)
        return 0u;
    audio_lock(eng);
    size_t done = smac_audio_mix_locked(eng, out_stereo, frame_count);
    audio_unlock(eng);
    return done;
}
