/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "audio/audio.h"

#include <stdlib.h>
#include <string.h>

static uint32_t be24(const uint8_t *p)
{
    return ((uint32_t)p[0] << 16u) | ((uint32_t)p[1] << 8u) | (uint32_t)p[2];
}

static int read_vlq(const uint8_t *bytes, uint32_t *pos, uint32_t end,
                    uint32_t *out)
{
    uint32_t val = 0u;
    for (unsigned i = 0u; i < 4u; ++i) {
        if (*pos >= end)
            return -1;
        uint8_t b = bytes[(*pos)++];
        val = (val << 7u) | (b & 0x7Fu);
        if ((b & 0x80u) == 0u) {
            *out = val;
            return 0;
        }
    }
    return -1;
}

static void release_existing_amb_voices(smac_audio_engine *eng, uint32_t release_ms)
{
    uint32_t rel_frames = (uint32_t)((uint64_t)release_ms * SMAC_AUDIO_SAMPLE_RATE / 1000u);
    if (rel_frames == 0u)
        rel_frames = 1u;
    for (size_t i = 0u; i < SMAC_AUDIO_MAX_VOICES; ++i) {
        smac_audio_voice *v = &eng->voices[i];
        if (!v->active || !v->is_amb)
            continue;
        v->releasing = 1u;
        v->release_pos = 0u;
        v->release_frames = rel_frames;
    }
}

static void reset_amb_tracks(smac_audio_amb_state *st)
{
    memset(st->key_held, 0, sizeof(st->key_held));
    st->current_tick = 0u;
    st->tick_acc_rem = 0u;
    int32_t def_prog = st->amb.program_count > 0u ? st->amb.programs[0].midi_program : 0;
    for (size_t ch = 0u; ch < 16u; ++ch)
        st->chan_program[ch] = def_prog;
    size_t ntrks = st->amb.midi_track_count;
    if (ntrks > SMAC_AMB_MAX_MIDI_TRACKS)
        ntrks = SMAC_AMB_MAX_MIDI_TRACKS;
    size_t lo = 1u, hi = ntrks > 0u ? ntrks - 1u : 0u;
    if (st->amb.global_entry_count > 0u &&
        st->current_section < st->amb.global_entry_count) {
        const smac_amb_global_entry *g = &st->amb.global_entries[st->current_section];
        if (g->word_count >= 4u && g->words[2] >= 1 &&
            g->words[3] >= g->words[2] && (size_t)g->words[3] < ntrks) {
            lo = (size_t)g->words[2];
            hi = (size_t)g->words[3];
        }
    }
    for (size_t ti = 0u; ti < ntrks; ++ti) {
        const smac_amb_midi_track *mt = &st->amb.midi_tracks[ti];
        smac_audio_track_cursor *tc = &st->tracks[ti];
        int8_t pan = 0;
        for (size_t td = 0u; td < st->amb.track_def_count; ++td) {
            if (st->amb.track_defs[td].track_index == (int32_t)ti &&
                (st->amb.track_defs[td].flags & 1) != 0) {
                int32_t p = st->amb.track_defs[td].param;
                if (p < -100) p = -100;
                if (p > 100) p = 100;
                pan = (int8_t)p;
                break;
            }
        }
        tc->pos = mt->offset;
        tc->next_tick = 0u;
        tc->running_status = 0u;
        tc->ended = 0u;
        tc->pan = pan;
        if (ti >= 1u && (ti < lo || ti > hi)) {
            tc->ended = 1u;
            continue;
        }
        uint32_t end = mt->offset + mt->length;
        uint32_t delta = 0u;
        if (mt->length == 0u || read_vlq(st->amb.midi_bytes, &tc->pos, end, &delta) != 0)
            tc->ended = 1u;
        else
            tc->next_tick = delta;
    }
}

static void clear_amb_preloads_unlocked(smac_audio_engine *eng)
{
    eng->preload_head = 0u;
    eng->preload_count = 0u;
    eng->preload_theme_gen = 0u;
}

void smac_audio_stop_music_unlocked(smac_audio_engine *eng)
{
    if (!eng)
        return;
    smac_audio_unpin_all_unlocked(eng);
    eng->pending_note_count = 0u;
    clear_amb_preloads_unlocked(eng);
    for (size_t i = 0u; i < SMAC_AUDIO_MAX_VOICES; ++i) {
        if (eng->voices[i].active && eng->voices[i].is_amb)
            eng->voices[i].active = 0u;
    }
    smac_amb_free(&eng->music.amb);
    memset(&eng->music, 0, sizeof(eng->music));
}

void smac_audio_stop_music(smac_audio_engine *eng)
{
    if (!eng)
        return;
    audio_lock(eng);
    smac_audio_stop_music_unlocked(eng);
    audio_unlock(eng);
}

static void install_amb_unlocked(smac_audio_engine *eng, smac_amb *parsed,
                                 smac_audio_theme theme_tag)
{
    eng->pending_note_count = 0u;
    clear_amb_preloads_unlocked(eng);
    release_existing_amb_voices(eng, SMAC_AUDIO_CROSSFADE_MS);
    smac_amb_free(&eng->music.amb);
    memset(&eng->music, 0, sizeof(eng->music));
    eng->music.theme_gen = ++eng->amb_gen_seq;
    eng->music.amb = *parsed;
    eng->music.active = 1u;
    eng->music.theme = (uint8_t)theme_tag;
    eng->music.us_per_quarter = 500000u;
    eng->music.fading_in = 1u;
    eng->music.fade_pos = 0u;
    eng->music.fade_len = (uint32_t)((uint64_t)SMAC_AUDIO_CROSSFADE_MS * SMAC_AUDIO_SAMPLE_RATE / 1000u);
    reset_amb_tracks(&eng->music);
    smac_audio_log_event(eng, SMAC_AUDIO_EV_THEME_CHANGE, 0u, (uint8_t)theme_tag,
                         0u, 0, smac_audio_theme_hash(theme_tag));
}

static void preload_amb_samples(smac_audio_engine *eng, const smac_amb *parsed)
{
    uint64_t seen[SMAC_AUDIO_CACHE_SLOTS];
    size_t seen_count = 0u;
    size_t loaded = 0u;
    if (!eng || !eng->vfs || !parsed)
        return;
    for (size_t p = 0u; p < parsed->program_count; ++p) {
        const smac_amb_program *prog = &parsed->programs[p];
        const smac_amb_keymap *keymap = NULL;
        if (prog->has_keymap && prog->keymap_index >= 0 &&
            (size_t)prog->keymap_index < parsed->keymap_count)
            keymap = &parsed->keymaps[prog->keymap_index];
        size_t count = keymap ? keymap->zone_count : 1u;
        for (size_t i = 0u; i < count; ++i) {
            size_t zone = keymap ? (size_t)keymap->zone_offset + i : 0u;
            if (keymap && zone >= parsed->zone_count)
                break;
            const char *path = keymap ? parsed->zones[zone].wav_path : prog->name;
            uint64_t hash = smac_audio_path_hash(path);
            size_t j = 0u;
            while (j < seen_count && seen[j] != hash)
                ++j;
            if (!hash || j < seen_count)
                continue;
            if (seen_count >= SMAC_AUDIO_CACHE_SLOTS)
                return;
            seen[seen_count++] = hash;
            if (smac_audio_preload_sample_pinned(eng, hash, 1) == 0)
                ++loaded;
            if (loaded >= SMAC_AUDIO_CACHE_SLOTS - 8u || seen_count >= SMAC_AUDIO_CACHE_SLOTS)
                return;
        }
    }
}

static void queue_amb_samples_unlocked(smac_audio_engine *eng, const smac_amb *parsed)
{
    eng->preload_head = 0u;
    eng->preload_count = 0u;
    eng->preload_theme_gen = eng->music.theme_gen;
    for (size_t p = 0u; p < parsed->program_count; ++p) {
        const smac_amb_program *prog = &parsed->programs[p];
        const smac_amb_keymap *keymap = NULL;
        if (prog->has_keymap && prog->keymap_index >= 0 &&
            (size_t)prog->keymap_index < parsed->keymap_count)
            keymap = &parsed->keymaps[prog->keymap_index];
        size_t count = keymap ? keymap->zone_count : 1u;
        for (size_t i = 0u; i < count; ++i) {
            size_t zone = keymap ? (size_t)keymap->zone_offset + i : 0u;
            if (keymap && zone >= parsed->zone_count)
                break;
            const char *path = keymap ? parsed->zones[zone].wav_path : prog->name;
            uint64_t hash = smac_audio_path_hash(path);
            if (hash == 0u)
                continue;
            size_t j = 0u;
            while (j < eng->preload_count && eng->preload_queue[j] != hash)
                ++j;
            if (j < eng->preload_count)
                continue;
            for (j = 0u; j < SMAC_AUDIO_CACHE_SLOTS; ++j) {
                if (eng->cache[j].used && eng->cache[j].path_hash == hash)
                    break;
            }
            if (j < SMAC_AUDIO_CACHE_SLOTS) {
                smac_audio_set_sample_pin_unlocked(eng, hash, 1);
                continue;
            }
            eng->preload_queue[eng->preload_count++] = hash;
            if (eng->preload_count == SMAC_AUDIO_CACHE_SLOTS - 8u)
                return;
        }
    }
}

int smac_audio_load_amb_unlocked(smac_audio_engine *eng, const uint8_t *data, size_t len,
                        smac_audio_theme theme_tag)
{
    if (!eng || !data || len == 0u)
        return -1;
    smac_amb parsed = {0};
    if (smac_amb_parse(data, len, &parsed) != SMAC_AMB_OK)
        return -1;

    smac_audio_unpin_all_unlocked(eng);
    install_amb_unlocked(eng, &parsed, theme_tag);
    return 0;
}

int smac_audio_load_amb(smac_audio_engine *eng, const uint8_t *data, size_t len,
                        smac_audio_theme theme_tag)
{
    if (!eng || !data || len == 0u)
        return -1;
    smac_amb parsed = {0};
    if (smac_amb_parse(data, len, &parsed) != SMAC_AMB_OK)
        return -1;
    audio_lock(eng);
    smac_audio_unpin_all_unlocked(eng);
    if (eng->lock_fn == NULL)
        preload_amb_samples(eng, &parsed);
    install_amb_unlocked(eng, &parsed, theme_tag);
    if (eng->lock_fn != NULL)
        queue_amb_samples_unlocked(eng, &eng->music.amb);
    audio_unlock(eng);
    return 0;
}

int smac_audio_set_theme(smac_audio_engine *eng, smac_audio_theme theme)
{
    if (!eng || (unsigned)theme >= SMAC_AUDIO_THEME_COUNT)
        return -1;
    audio_lock(eng);
    if (theme == SMAC_AUDIO_THEME_NONE) {
        smac_audio_unpin_all_unlocked(eng);
        eng->pending_note_count = 0u;
        clear_amb_preloads_unlocked(eng);
        release_existing_amb_voices(eng, SMAC_AUDIO_CROSSFADE_MS);
        smac_amb_free(&eng->music.amb);
        memset(&eng->music, 0, sizeof(eng->music));
        smac_audio_log_event(eng, SMAC_AUDIO_EV_THEME_CHANGE, 0u, 0u, 0u, 0, 0u);
        audio_unlock(eng);
        return 0;
    }
    if (eng->music.active && eng->music.theme == (uint8_t)theme) {
        audio_unlock(eng);
        return 0;
    }
    audio_unlock(eng);
    uint64_t hash = smac_audio_theme_hash(theme);
    const char *path = smac_audio_find_vfs_by_hash(eng->vfs, hash);
    if (!path)
        return -1;
    uint8_t *buf = NULL;
    size_t len = 0u;
    if (smac_vfs_read_file(eng->vfs, path, SMAC_AMB_MAX_FILE_BYTES, &buf, &len) != 0)
        return -1;
    smac_amb parsed = {0};
    int rc = smac_amb_parse(buf, len, &parsed);
    free(buf);
    if (rc != SMAC_AMB_OK)
        return -1;
    audio_lock(eng);
    if (eng->music.active && eng->music.theme == (uint8_t)theme) {
        smac_amb_free(&parsed);
        audio_unlock(eng);
        return 0;
    }
    smac_audio_unpin_all_unlocked(eng);
    if (eng->lock_fn == NULL)
        preload_amb_samples(eng, &parsed);
    install_amb_unlocked(eng, &parsed, theme);
    if (eng->lock_fn != NULL)
        queue_amb_samples_unlocked(eng, &eng->music.amb);
    audio_unlock(eng);
    return 0;
}

static void handle_note_on(smac_audio_engine *eng, uint8_t track, uint8_t ch,
                           uint8_t key, uint8_t vel, int8_t pan)
{
    smac_audio_amb_state *st = &eng->music;
    uint32_t note_gen = ++st->note_gen_seq;
    if (note_gen == 0u)
        note_gen = ++st->note_gen_seq;
    st->key_note_gen[ch & 15u][key & 127u] = note_gen;
    st->key_held[ch & 15u][(key & 127u) >> 3] |= (uint8_t)(1u << (key & 7u));
    const smac_amb_program *prog = smac_amb_find_program(&st->amb, st->chan_program[ch & 15u]);
    if (!prog)
        return;

    const char *wav_path = NULL;
    uint32_t amb_flags = 0u;
    uint32_t release_ms = 250u;
    if (prog->has_keymap) {
        const smac_amb_zone *z = smac_amb_find_zone(&st->amb, prog, key);
        if (!z)
            return;
        wav_path = z->wav_path;
        amb_flags = z->flags;
        if (prog->keymap_index >= 0 && (size_t)prog->keymap_index < st->amb.keymap_count) {
            uint32_t rm = st->amb.keymaps[prog->keymap_index].release_ms;
            if (rm > 0u && rm <= 10000u)
                release_ms = rm;
        }
    } else {
        wav_path = prog->name;
        amb_flags = 1u;
    }

    uint64_t hash = smac_audio_path_hash(wav_path);
    int sslot = eng->lock_fn ? smac_audio_find_cached_sample(eng, hash)
                             : smac_audio_find_or_load_sample(eng, hash);
    uint16_t gain = (uint16_t)((uint32_t)vel * 256u / 127u);
    if (gain == 0u)
        gain = 1u;
    uint32_t rframes = (uint32_t)((uint64_t)release_ms * SMAC_AUDIO_SAMPLE_RATE / 1000u);
    if (!rframes)
        rframes = 1u;
    if (sslot >= 0) {
        int vslot = smac_audio_start_voice(eng, sslot, hash, 1, ch, key, track,
                                           amb_flags, pan, gain);
        if (vslot >= 0)
            eng->voices[vslot].release_frames = rframes;
    } else if (eng->lock_fn && hash != 0u) {
        smac_audio_pending_note note = {.path_hash = hash, .theme_gen = st->theme_gen,
            .note_gen = note_gen, .amb_flags = amb_flags, .release_frames = rframes, .gain = gain,
            .channel = ch, .key = key, .track = track, .pan = pan};
        smac_audio_queue_pending_note_unlocked(eng, &note);
    }
    smac_audio_log_event(eng, SMAC_AUDIO_EV_NOTE_ON, ch, key, track,
                         prog->midi_program, hash);
}

static void handle_note_off(smac_audio_engine *eng, uint8_t track, uint8_t ch,
                            uint8_t key)
{
    eng->music.key_held[ch & 15u][(key & 127u) >> 3] &= (uint8_t)~(1u << (key & 7u));
    smac_audio_cancel_pending_note_unlocked(eng, ch, key);
    for (size_t i = 0u; i < SMAC_AUDIO_MAX_VOICES; ++i) {
        smac_audio_voice *v = &eng->voices[i];
        if (!v->active || !v->is_amb || v->releasing ||
            v->channel != ch || v->key != key)
            continue;
        if ((v->amb_flags & 1u) != 0u) {
            smac_audio_log_event(eng, SMAC_AUDIO_EV_NOTE_OFF_IGNORED, ch, key,
                                 track, 0, v->path_hash);
        } else {
            v->releasing = 1u;
            v->release_pos = 0u;
            if (v->release_frames == 0u)
                v->release_frames = SMAC_AUDIO_SAMPLE_RATE / 4u;
            smac_audio_log_event(eng, SMAC_AUDIO_EV_NOTE_OFF, ch, key, track, 0,
                                 v->path_hash);
        }
    }
}

static void dispatch_track_event(smac_audio_engine *eng, size_t ti)
{
    smac_audio_amb_state *st = &eng->music;
    const smac_amb_midi_track *mt = &st->amb.midi_tracks[ti];
    smac_audio_track_cursor *tc = &st->tracks[ti];
    const uint8_t *bytes = st->amb.midi_bytes;
    uint32_t end = mt->offset + mt->length;

    if (tc->pos >= end) {
        tc->ended = 1u;
        return;
    }

    uint8_t lead = bytes[tc->pos];
    if (lead == 0xFFu) {
        ++tc->pos;
        if (tc->pos >= end) { tc->ended = 1u; return; }
        uint8_t meta_type = bytes[tc->pos++];
        uint32_t mlen = 0u;
        if (read_vlq(bytes, &tc->pos, end, &mlen) != 0 || mlen > end - tc->pos) {
            tc->ended = 1u;
            return;
        }
        if (meta_type == 0x51u && mlen == 3u) {
            uint32_t us = be24(bytes + tc->pos);
            if (us >= 1000u && us <= 10000000u) {
                uint32_t old_us = st->us_per_quarter;
                if (old_us > 0u && st->current_tick >= tc->next_tick) {
                    uint64_t ev_tick = tc->next_tick;
                    uint64_t overshoot_ticks = st->current_tick - ev_tick;
                    uint64_t old_den = (uint64_t)SMAC_AUDIO_SAMPLE_RATE * old_us;
                    uint64_t new_den = (uint64_t)SMAC_AUDIO_SAMPLE_RATE * us;
                    uint64_t total_num;
                    if (overshoot_ticks <= (UINT64_MAX - st->tick_acc_rem) / old_den)
                        total_num = overshoot_ticks * old_den + st->tick_acc_rem;
                    else
                        total_num = UINT64_MAX;
                    st->current_tick = ev_tick + total_num / new_den;
                    st->tick_acc_rem = total_num % new_den;
                }
                st->us_per_quarter = us;
            }
        } else if (meta_type == 0x2Fu) {
            tc->pos += mlen;
            tc->ended = 1u;
            return;
        }
        tc->pos += mlen;
    } else if (lead == 0xF0u || lead == 0xF7u) {
        ++tc->pos;
        tc->running_status = 0u;
        uint32_t slen = 0u;
        if (read_vlq(bytes, &tc->pos, end, &slen) != 0 || slen > end - tc->pos) {
            tc->ended = 1u;
            return;
        }
        tc->pos += slen;
    } else {
        uint8_t status = tc->running_status;
        if ((lead & 0x80u) != 0u) {
            status = bytes[tc->pos++];
            tc->running_status = status;
        }
        if (status < 0x80u || status >= 0xF0u) {
            tc->ended = 1u;
            return;
        }
        uint8_t cmd = (uint8_t)(status & 0xF0u);
        uint8_t ch = (uint8_t)(status & 0x0Fu);
        uint8_t needed = (cmd == 0xC0u || cmd == 0xD0u) ? 1u : 2u;
        if (end - tc->pos < needed) {
            tc->ended = 1u;
            return;
        }
        uint8_t d0 = bytes[tc->pos++];
        uint8_t d1 = needed == 2u ? bytes[tc->pos++] : 0u;

        if (cmd == 0xC0u) {
            st->chan_program[ch] = (int32_t)(d0 & 0x7Fu);
            smac_audio_log_event(eng, SMAC_AUDIO_EV_PROGRAM_CHANGE, ch, 0u,
                                 (uint8_t)ti, st->chan_program[ch], 0u);
        } else if (cmd == 0x90u) {
            uint8_t key = (uint8_t)(d0 & 0x7Fu);
            uint8_t vel = (uint8_t)(d1 & 0x7Fu);
            if (vel > 0u)
                handle_note_on(eng, (uint8_t)ti, ch, key, vel, tc->pan);
            else
                handle_note_off(eng, (uint8_t)ti, ch, key);
        } else if (cmd == 0x80u) {
            handle_note_off(eng, (uint8_t)ti, ch, (uint8_t)(d0 & 0x7Fu));
        }
    }

    if (!tc->ended) {
        uint32_t delta = 0u;
        if (tc->pos >= end || read_vlq(bytes, &tc->pos, end, &delta) != 0)
            tc->ended = 1u;
        else
            tc->next_tick += delta;
    }
}

static uint32_t section_weight(const smac_amb_global_entry *g)
{
    int32_t weight = g->word_count > 0u ? g->words[0] : 1;
    return weight < 1 ? 1u : weight > 16 ? 16u : (uint32_t)weight;
}

static void dispatch_due_events(smac_audio_engine *eng)
{
    smac_audio_amb_state *st = &eng->music;
    size_t ntrks = st->amb.midi_track_count;
    if (ntrks > SMAC_AMB_MAX_MIDI_TRACKS)
        ntrks = SMAC_AMB_MAX_MIDI_TRACKS;

    for (unsigned guard = 0u; guard < 4096u; ++guard) {
        size_t best_ti = ntrks;
        int all_ended = 1;
        for (size_t ti = 0u; ti < ntrks; ++ti) {
            const smac_audio_track_cursor *tc = &st->tracks[ti];
            if (tc->ended)
                continue;
            if (ti >= 1u || ntrks == 1u)
                all_ended = 0;
            if (tc->next_tick <= st->current_tick &&
                (best_ti == ntrks || tc->next_tick < st->tracks[best_ti].next_tick))
                best_ti = ti;
        }
        if (all_ended) {
            uint8_t next_sec = 0u;
            if (st->amb.global_entry_count > 1u) {
                uint32_t total = 0u;
                for (size_t si = 0u; si < st->amb.global_entry_count; ++si)
                    if (si != st->current_section)
                        total += section_weight(&st->amb.global_entries[si]);
                uint32_t pick = smac_rng_below(&eng->pres_rng, total);
                for (size_t si = 0u; si < st->amb.global_entry_count; ++si) {
                    if (si == st->current_section)
                        continue;
                    uint32_t weight = section_weight(&st->amb.global_entries[si]);
                    if (pick < weight) {
                        next_sec = (uint8_t)si;
                        break;
                    }
                    pick -= weight;
                }
            }
            st->current_section = next_sec;
            smac_audio_log_event(eng, SMAC_AUDIO_EV_SECTION_TRANSITION, 0u, 0u, 0u,
                                 (int32_t)next_sec, smac_audio_theme_hash((smac_audio_theme)st->theme));
            reset_amb_tracks(st);
            continue;
        }
        if (best_ti == ntrks)
            break;
        dispatch_track_event(eng, best_ti);
    }
}

size_t smac_audio_amb_next_chunk(smac_audio_engine *eng, size_t max_frames)
{
    if (!eng || !eng->music.active || eng->music.amb.midi_track_count == 0u ||
        eng->music.amb.midi_division == 0u || eng->music.us_per_quarter == 0u)
        return max_frames;

    dispatch_due_events(eng);
    smac_audio_amb_state *st = &eng->music;
    uint64_t den = (uint64_t)SMAC_AUDIO_SAMPLE_RATE * st->us_per_quarter;
    uint64_t per_frame = UINT64_C(1000000) * st->amb.midi_division;
    size_t ntrks = st->amb.midi_track_count;
    if (ntrks > SMAC_AMB_MAX_MIDI_TRACKS)
        ntrks = SMAC_AMB_MAX_MIDI_TRACKS;
    for (size_t ti = 0u; ti < ntrks; ++ti) {
        const smac_audio_track_cursor *tc = &st->tracks[ti];
        if (tc->ended)
            continue;
        /* A dispatch guard hit must not underflow the remaining tick count. */
        if (tc->next_tick <= st->current_tick)
            return max_frames > 0u ? 1u : 0u;
        uint64_t delta_ticks = tc->next_tick - st->current_tick;
        /* Such a distant event cannot bound a mixer block; avoid overflow. */
        if (delta_ticks > (UINT64_MAX - per_frame + 1u) / den)
            continue;
        uint64_t rem_num = delta_ticks * den - st->tick_acc_rem;
        uint64_t wait_frames = (rem_num + per_frame - 1u) / per_frame;
        if (wait_frames < max_frames)
            max_frames = (size_t)wait_frames;
    }
    return max_frames;
}

void smac_audio_amb_advance(smac_audio_engine *eng, size_t frames)
{
    if (!eng || !eng->music.active || eng->music.amb.midi_track_count == 0u ||
        eng->music.amb.midi_division == 0u || eng->music.us_per_quarter == 0u)
        return;

    smac_audio_amb_state *st = &eng->music;
    uint64_t num = (uint64_t)frames * UINT64_C(1000000) * st->amb.midi_division +
                   st->tick_acc_rem;
    uint64_t den = (uint64_t)SMAC_AUDIO_SAMPLE_RATE * st->us_per_quarter;
    st->current_tick += num / den;
    st->tick_acc_rem = num % den;
    dispatch_due_events(eng);
}
