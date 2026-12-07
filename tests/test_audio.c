/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#include "audio/audio.h"
#include "core/replay.h"
#include "fmt/mp3.h"
#include "rules/rules.h"
#include "sim/world.h"
#include "ui/session.h"
#include "vfs/vfs.h"

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(e) do { if (!(e)) { \
    fprintf(stderr, "%s:%d: %s: %s\n", __FILE__, __LINE__, __func__, #e); \
    exit(EXIT_FAILURE); \
} } while (0)

typedef struct {
    uint8_t *data;
    size_t len;
    size_t cap;
} byte_buf;

static void bb_push(byte_buf *b, const void *src, size_t n)
{
    if (b->len + n > b->cap) {
        size_t ncap = b->cap ? b->cap * 2u + n : 1024u + n;
        uint8_t *p = realloc(b->data, ncap);
        CHECK(p != NULL);
        b->data = p;
        b->cap = ncap;
    }
    memcpy(b->data + b->len, src, n);
    b->len += n;
}

static void bb_u32le(byte_buf *b, uint32_t v)
{
    uint8_t d[4] = {(uint8_t)v, (uint8_t)(v >> 8u), (uint8_t)(v >> 16u), (uint8_t)(v >> 24u)};
    bb_push(b, d, 4u);
}

static void bb_u32be(byte_buf *b, uint32_t v)
{
    uint8_t d[4] = {(uint8_t)(v >> 24u), (uint8_t)(v >> 16u), (uint8_t)(v >> 8u), (uint8_t)v};
    bb_push(b, d, 4u);
}

static void bb_u16be(byte_buf *b, uint16_t v)
{
    uint8_t d[2] = {(uint8_t)(v >> 8u), (uint8_t)v};
    bb_push(b, d, 2u);
}

static size_t bb_begin(byte_buf *b, const char tag[4])
{
    size_t off = b->len;
    bb_push(b, tag, 4u);
    bb_u32le(b, 0u);
    return off;
}

static void bb_end_le(byte_buf *b, size_t off)
{
    uint32_t sz = (uint32_t)(b->len - off - 8u);
    b->data[off + 4u] = (uint8_t)sz;
    b->data[off + 5u] = (uint8_t)(sz >> 8u);
    b->data[off + 6u] = (uint8_t)(sz >> 16u);
    b->data[off + 7u] = (uint8_t)(sz >> 24u);
}

static void bb_end_be(byte_buf *b, size_t off)
{
    uint32_t sz = (uint32_t)(b->len - off - 8u);
    b->data[off + 4u] = (uint8_t)(sz >> 24u);
    b->data[off + 5u] = (uint8_t)(sz >> 16u);
    b->data[off + 6u] = (uint8_t)(sz >> 8u);
    b->data[off + 7u] = (uint8_t)sz;
}

static uint8_t *build_synthetic_amb(size_t *out_len, int event_boundary)
{
    byte_buf b = {0};

    size_t off = bb_begin(&b, "prgm");
    bb_u32le(&b, 0u);
    for (int i = 0; i < 6; ++i)
        bb_u32le(&b, i == 0 ? 8u : i == 5 ? 50u : 0u);
    bb_push(&b, "SYNTH0", 7u);
    bb_push(&b, "KM0", 4u);
    bb_end_le(&b, off);

    off = bb_begin(&b, "kmap");
    bb_u32le(&b, 1u);
    bb_u32le(&b, 2u);
    bb_u32le(&b, 3u);
    bb_push(&b, "KM0", 4u);
    bb_u32le(&b, 2u);
    bb_u32le(&b, 12u);
    bb_u32le(&b, 62u);
    bb_u32le(&b, 60u);
    bb_u32le(&b, 1u); /* One-shot flag ignores Note-Off. */
    bb_push(&b, "fx/syn_a.wav", 13u);
    bb_u32le(&b, 66u);
    bb_u32le(&b, 64u);
    bb_u32le(&b, 2u); /* Sustained flag honors Note-Off release. */
    bb_push(&b, "fx/syn_b.wav", 13u);
    bb_u32le(&b, event_boundary ? 1u : 50u);
    bb_end_le(&b, off);

    off = bb_begin(&b, "trak");
    bb_u32le(&b, 1u);
    bb_u32le(&b, 1u);
    bb_u32le(&b, (uint32_t)(int32_t)(event_boundary ? -100 : -80));
    bb_end_le(&b, off);

    off = bb_begin(&b, "trak");
    bb_u32le(&b, 2u);
    bb_u32le(&b, 1u);
    bb_u32le(&b, event_boundary ? 100u : 80u);
    bb_end_le(&b, off);

    off = bb_begin(&b, "glbl");
    bb_u32le(&b, 12u);
    bb_u32le(&b, 32u);
    bb_u32le(&b, 2u);
    bb_u32le(&b, 2u);
    for (int g = 0; g < 2; ++g) {
        bb_u32le(&b, 4u);
        for (int w = 1; w < 8; ++w)
            bb_u32le(&b, w <= 3 && !(event_boundary && w >= 2)
                         ? (uint32_t)(g + 1) : 0u);
    }
    bb_end_le(&b, off);

    bb_push(&b, "MThd", 4u);
    bb_u32be(&b, 6u);
    bb_u16be(&b, 1u);
    bb_u16be(&b, 3u);
    bb_u16be(&b, event_boundary == 2 ? 32767u : 120u);

    static const uint8_t trk0_slow[] = {
        0x00, 0xFF, 0x51, 0x03, 0x07, 0xA1, 0x20, /* 500000 us/quarter = 120 BPM */
        0x83, 0x60, 0xFF, 0x2F, 0x00             /* Conductor spans 480 ticks = 2 s. */
    };
    static const uint8_t trk0_fast[] = {
        0x00, 0xFF, 0x51, 0x03, 0x01, 0xE8, 0x48, /* 125000 us/quarter: tick 1 @23, tick 4 @92 */
        0x83, 0x60, 0xFF, 0x2F, 0x00
    };
    static const uint8_t trk0_tempo_change[] = {
        0x01, 0xFF, 0x51, 0x03, 0x01, 0x86, 0xA0, /* Tick 1: 500000 -> 100000 us. */
        0x83, 0x60, 0xFF, 0x2F, 0x00
    };
    static const uint8_t trk1[] = {
        0x00, 0xC0, 0x00,
        0x00, 0x90, 60, 100, /* tick 0: Note On key 60 (left, flags=1) */
        0x3C, 0x80, 60, 0,   /* tick 60: Note Off key 60 (ignored) */
        0x3C, 0xFF, 0x2F, 0x00
    };
    static const uint8_t trk2[] = {
        0x00, 0xC1, 0x00,
        0x1E, 0x91, 64, 100, /* tick 30: Note On key 64 (right, flags=2) */
        0x3C, 0x81, 64, 0,   /* tick 90: Note Off key 64 (released) */
        0x1E, 0xFF, 0x2F, 0x00
    };
    static const uint8_t delayed[] = {
        0x04, 0x90, 60, 100, /* tick 4: delayed left-only tone */
        0x74, 0xFF, 0x2F, 0x00
    };
    static const uint8_t short_note[] = {
        0x00, 0x91, 64, 100, /* tick 0: right-only sustained tone */
        0x01, 0x81, 64, 0,   /* tick 1: release after 23 sample frames */
        0x77, 0xFF, 0x2F, 0x00
    };

    const uint8_t *trks[3] = {event_boundary ? trk0_fast : trk0_slow,
                                  event_boundary ? delayed : trk1,
                                  event_boundary ? short_note : trk2};
    const size_t tlen[3] = {event_boundary ? sizeof trk0_fast : sizeof trk0_slow,
                                       event_boundary ? sizeof delayed : sizeof trk1,
                                       event_boundary ? sizeof short_note : sizeof trk2};
    for (int t = 0; t < 3; ++t) {
        off = bb_begin(&b, "MTrk");
        if (t == 0 && event_boundary == 2)
            bb_push(&b, trk0_tempo_change, sizeof trk0_tempo_change);
        else
            bb_push(&b, trks[t], tlen[t]);
        bb_end_be(&b, off);
    }
    *out_len = b.len;
    return b.data;
}

static void fill_tone(int16_t *dst, size_t nframes, int16_t amp, unsigned period)
{
    for (size_t i = 0u; i < nframes; ++i)
        dst[i] = ((i % period) < (period / 2u)) ? amp : (int16_t)-amp;
}

static int64_t abs_sum_channel(const int16_t *stereo, size_t frames, unsigned ch)
{
    int64_t sum = 0;
    for (size_t i = 0u; i < frames; ++i) {
        int32_t v = stereo[i * 2u + ch];
        sum += v < 0 ? -v : v;
    }
    return sum;
}

static void test_amb_synthetic_and_determinism(struct smac_replay *replay)
{
    size_t amb_len = 0u;
    uint8_t *amb_bytes = build_synthetic_amb(&amb_len, 0);
    int16_t *tone_a = malloc(11025u * sizeof(*tone_a));
    int16_t *tone_b = malloc(13230u * sizeof(*tone_b));
    int16_t *mix_a = calloc(11025u * 2u, sizeof(*mix_a));
    int16_t *mix_b = calloc(11025u * 2u, sizeof(*mix_b));
    int16_t *mix_c = calloc(11025u * 2u, sizeof(*mix_c));
    CHECK(amb_bytes && tone_a && tone_b && mix_a && mix_b && mix_c);

    /* End the one-shot at the section boundary so its tail cannot mask the pan change. */
    fill_tone(tone_a, 11025u, 8000, 32u);
    fill_tone(tone_b, 13230u, 8000, 18u);

    smac_audio_engine e1, e2;
    smac_audio_init(&e1, NULL, UINT64_C(0x12345678));
    smac_audio_init(&e2, NULL, UINT64_C(0x12345678));
    CHECK(strcmp(smac_audio_component(), "audio") == 0);
    CHECK(smac_audio_path_hash("FX\\Syn_A.wav") == smac_audio_path_hash("fx/syn_a.wav"));

    CHECK(smac_audio_register_pcm(&e1, smac_audio_path_hash("fx/syn_a.wav"), tone_a, 11025u, 22050u, 1u) == 0);
    CHECK(smac_audio_register_pcm(&e1, smac_audio_path_hash("fx/syn_b.wav"), tone_b, 13230u, 22050u, 1u) == 0);
    CHECK(smac_audio_register_pcm(&e2, smac_audio_path_hash("fx/syn_a.wav"), tone_a, 11025u, 22050u, 1u) == 0);
    CHECK(smac_audio_register_pcm(&e2, smac_audio_path_hash("fx/syn_b.wav"), tone_b, 13230u, 22050u, 1u) == 0);

    CHECK(smac_audio_load_amb(&e1, amb_bytes, amb_len, SMAC_AUDIO_THEME_START) == 0);
    CHECK(smac_audio_load_amb(&e2, amb_bytes, amb_len, SMAC_AUDIO_THEME_START) == 0);

    /* Section 0 selects only Track 1 over [0, 0.5s). */
    CHECK(smac_audio_mix(&e1, mix_a, 11025u) == 11025u);
    int64_t l_early = abs_sum_channel(mix_a, 11025u, 0u);
    int64_t r_early = abs_sum_channel(mix_a, 11025u, 1u);
    CHECK(l_early > 0 && r_early > 0 && l_early > r_early * 3);
    CHECK(e1.music.current_section == 1u);

    /* Section 1 selects Track 2 over [0.5s, 1.0s), including Note-Off release. */
    CHECK(smac_audio_mix(&e1, mix_b, 11025u) == 11025u);
    int64_t l_late = abs_sum_channel(mix_b, 11025u, 0u);
    int64_t r_late = abs_sum_channel(mix_b, 11025u, 1u);
    CHECK(l_late > 0 && r_late > l_late * 3);
    CHECK(e1.music.current_section == 0u);
    CHECK(smac_audio_mix(&e2, mix_c, 11025u) == 11025u);
    CHECK(memcmp(mix_a, mix_c, 11025u * 2u * sizeof(*mix_a)) == 0);
    CHECK(smac_audio_mix(&e2, mix_c, 11025u) == 11025u);
    CHECK(memcmp(mix_b, mix_c, 11025u * 2u * sizeof(*mix_b)) == 0);

    unsigned mask = 0u;
    unsigned transitions = 0u;
    for (size_t i = 0u; i < e1.event_count; ++i) {
        mask |= 1u << e1.events[i].kind;
        if (e1.events[i].kind == SMAC_AUDIO_EV_SECTION_TRANSITION) {
            ++transitions;
            CHECK(e1.events[i].sample_frame == (uint64_t)transitions * 11025u);
            CHECK(e1.events[i].program == (int32_t)(transitions & 1u));
        }
    }
    CHECK(transitions == 2u);
    CHECK(mask & (1u << SMAC_AUDIO_EV_THEME_CHANGE));
    CHECK(mask & (1u << SMAC_AUDIO_EV_PROGRAM_CHANGE));
    CHECK(mask & (1u << SMAC_AUDIO_EV_NOTE_ON));
    CHECK(mask & (1u << SMAC_AUDIO_EV_NOTE_OFF_IGNORED));
    CHECK(mask & (1u << SMAC_AUDIO_EV_NOTE_OFF));
    CHECK(mask & (1u << SMAC_AUDIO_EV_SECTION_TRANSITION));

    smac_replay_mix_mem(replay, mix_a, 11025u * 2u * sizeof(*mix_a));
    smac_replay_mix_mem(replay, mix_b, 11025u * 2u * sizeof(*mix_b));
    smac_replay_mix_u64(replay, 0xA1u, e1.total_events);
    smac_replay_mix_u64(replay, 0xA2u, e1.music.current_section);

    smac_audio_free(&e1);
    smac_audio_free(&e2);
    free(mix_c);
    free(mix_b);
    free(mix_a);
    free(tone_b);
    free(tone_a);
    free(amb_bytes);
}

static void test_amb_event_boundary_timing(struct smac_replay *replay)
{
    size_t amb_len = 0u;
    uint8_t *amb_bytes = build_synthetic_amb(&amb_len, 1);
    int16_t tone[256], mix[256 * 2];
    fill_tone(tone, 256u, 8000, 16u);
    smac_audio_engine eng;
    smac_audio_init(&eng, NULL, UINT64_C(0x87654321));
    CHECK(smac_audio_register_pcm(&eng, smac_audio_path_hash("fx/syn_a.wav"),
                                   tone, 256u, 22050u, 1u) == 0);
    CHECK(smac_audio_register_pcm(&eng, smac_audio_path_hash("fx/syn_b.wav"),
                                   tone, 256u, 22050u, 1u) == 0);
    CHECK(smac_audio_load_amb(&eng, amb_bytes, amb_len, SMAC_AUDIO_THEME_START) == 0);
    /* Isolate event timing from the initial music fade. Zero bounds select all tracks. */
    eng.music.fading_in = 0u;
    CHECK(smac_audio_mix(&eng, mix, 256u) == 256u);
    CHECK(abs_sum_channel(mix, 92u, 0u) == 0);
    CHECK(abs_sum_channel(mix + 92u * 2u, 164u, 0u) > 0);
    CHECK(abs_sum_channel(mix, 23u, 1u) > 0);
    CHECK(abs_sum_channel(mix + 60u * 2u, 196u, 1u) == 0);

    unsigned timed_events = 0u;
    for (size_t i = 0u; i < eng.event_count; ++i) {
        const smac_audio_event *ev = &eng.events[i];
        if (ev->kind == SMAC_AUDIO_EV_NOTE_ON && ev->track == 1u) {
            CHECK(ev->sample_frame == 92u);
            timed_events |= 1u;
        } else if (ev->kind == SMAC_AUDIO_EV_NOTE_ON && ev->track == 2u) {
            CHECK(ev->sample_frame == 0u);
            timed_events |= 2u;
        } else if (ev->kind == SMAC_AUDIO_EV_NOTE_OFF && ev->track == 2u) {
            CHECK(ev->sample_frame == 23u);
            timed_events |= 4u;
        }
    }
    CHECK(timed_events == 7u);
    smac_replay_mix_mem(replay, mix, sizeof(mix));
    smac_replay_mix_u64(replay, 0xA3u, eng.total_events);

    /* Outgoing left voice stays audible at frame zero; incoming right starts silent. */
    smac_audio_stop_music(&eng);
    CHECK(smac_audio_load_amb(&eng, amb_bytes, amb_len, SMAC_AUDIO_THEME_START) == 0);
    eng.music.fading_in = 0u;
    CHECK(smac_audio_mix(&eng, mix, 1u) == 1u);
    CHECK(eng.voices[0].active && eng.voices[0].is_amb);
    eng.voices[0].pan = -100;
    uint32_t old_gen = eng.music.theme_gen;
    CHECK(eng.voices[0].theme_gen == old_gen);
    CHECK(smac_audio_load_amb(&eng, amb_bytes, amb_len, SMAC_AUDIO_THEME_SET_G) == 0);
    CHECK(eng.music.theme_gen > old_gen && eng.music.fade_pos == 0u);
    eng.music.tracks[1].next_tick = 0u;
    eng.music.tracks[1].pan = 100;
    eng.music.tracks[2].ended = 1u;
    CHECK(smac_audio_mix(&eng, mix, 1u) == 1u);
    CHECK(mix[0] > 0 && mix[1] == 0);
    CHECK(eng.voices[0].releasing && eng.voices[0].release_pos == 1u);
    CHECK(eng.voices[1].active && eng.voices[1].theme_gen == eng.music.theme_gen);
    CHECK(smac_audio_mix(&eng, mix, 128u) == 128u);
    CHECK(abs_sum_channel(mix, 128u, 1u) > 0);
    old_gen = eng.music.theme_gen;
    CHECK(smac_audio_set_theme(&eng, SMAC_AUDIO_THEME_NONE) == 0);
    CHECK(smac_audio_load_amb(&eng, amb_bytes, amb_len, SMAC_AUDIO_THEME_START) == 0);
    CHECK(eng.music.theme_gen > old_gen);
    old_gen = eng.music.theme_gen;
    smac_audio_stop_music(&eng);
    free(amb_bytes);

    /* One frame crosses two old ticks: rescale whole-tick and fractional overshoot. */
    amb_bytes = build_synthetic_amb(&amb_len, 2);
    CHECK(smac_audio_load_amb(&eng, amb_bytes, amb_len, SMAC_AUDIO_THEME_START) == 0);
    CHECK(eng.music.theme_gen > old_gen);
    eng.music.fading_in = 0u;
    smac_audio_clear_events(&eng);
    uint64_t start_frame = eng.total_frames;
    CHECK(smac_audio_mix(&eng, mix, 1u) == 1u);
    uint64_t old_den = SMAC_AUDIO_SAMPLE_RATE * UINT64_C(500000);
    uint64_t elapsed_num = UINT64_C(32767000000);
    uint64_t overshoot_num = elapsed_num - old_den; /* Tempo event is at tick 1. */
    uint64_t new_den = SMAC_AUDIO_SAMPLE_RATE * UINT64_C(100000);
    CHECK(elapsed_num / old_den > 1u && eng.music.us_per_quarter == 100000u);
    CHECK(eng.music.current_tick == 1u + overshoot_num / new_den);
    CHECK(eng.music.tick_acc_rem == overshoot_num % new_den);
    CHECK(eng.music.tick_acc_rem < new_den);
    CHECK(smac_audio_mix(&eng, mix, 255u) == 255u);
    timed_events = 0u;
    for (size_t i = 0u; i < eng.event_count; ++i) {
        const smac_audio_event *ev = &eng.events[i];
        if (ev->kind == SMAC_AUDIO_EV_NOTE_ON && ev->track == 1u && timed_events == 0u) {
            CHECK(ev->sample_frame == start_frame + 1u);
            ++timed_events;
        }
    }
    CHECK(timed_events == 1u);
    smac_audio_free(&eng);
    free(amb_bytes);
}

static void test_speech_partitioning(void)
{
    int16_t pcm[1024], block[256 * 2], singles[256 * 2];
    smac_audio_engine engines[2];
    fill_tone(pcm, 1024u, 4000, 30u);
    for (unsigned i = 0u; i < 2u; ++i) {
        smac_audio_init(&engines[i], NULL, UINT64_C(0x55555555));
        CHECK(smac_audio_register_pcm(&engines[i], 0x101ULL, pcm, 1024u, 22050u, 1u) == 0);
        CHECK(smac_audio_start_voice(&engines[i], 0, 0x101ULL, 1, 0u, 60u, 0u, 1u, 0, 256u) >= 0);
        CHECK(smac_audio_mix(&engines[i], block, 1u) == 1u);
        CHECK(smac_audio_queue_speech_pcm(&engines[i], 0x901ULL, pcm, 1024u, 22050u, 1u, 0) == 0);
    }
    /* Start off the four-frame boundary; check attack and recovery independently. */
    for (unsigned phase = 0u; phase < 2u; ++phase) {
        CHECK(smac_audio_mix(&engines[0], block, 256u) == 256u);
        for (size_t f = 0u; f < 256u; ++f)
            CHECK(smac_audio_mix(&engines[1], singles + f * 2u, 1u) == 1u);
        CHECK(memcmp(block, singles, sizeof block) == 0);
        CHECK(engines[0].music_duck_q8 == engines[1].music_duck_q8);
        CHECK(engines[0].music_duck_q8 == (phase == 0u ? 192u : 256u));
        if (phase == 0u) {
            smac_audio_skip_speech(&engines[0]);
            smac_audio_skip_speech(&engines[1]);
        }
    }
    smac_audio_free(&engines[0]);
    smac_audio_free(&engines[1]);
}

static void test_speech_cache_and_sim_rng_isolation(struct smac_replay *replay)
{
    int16_t sp_pcm[2205]; /* 0.1s mono */
    int16_t music_pcm[11025]; /* 0.5s mono */
    int16_t mix[2205 * 2];
    fill_tone(sp_pcm, 2205u, 6000, 20u);
    fill_tone(music_pcm, 11025u, 4000, 30u);

    smac_audio_engine eng;
    smac_audio_init(&eng, NULL, UINT64_C(0x55555555));
    CHECK(smac_audio_register_pcm(&eng, 0x101ULL, music_pcm, 11025u, 22050u, 1u) == 0);
    CHECK(smac_audio_start_voice(&eng, 0, 0x101ULL, 1, 0u, 60u, 0u, 1u, 0, 256u) >= 0);

    CHECK(smac_audio_queue_speech_pcm(&eng, 0x901ULL, sp_pcm, 2205u, 22050u, 1u, 0) == 0);
    CHECK(smac_audio_queue_speech_pcm(&eng, 0x902ULL, sp_pcm, 2205u, 22050u, 1u, 0) == 0);
    CHECK(smac_audio_queue_speech_pcm(&eng, 0x903ULL, sp_pcm, 2205u, 22050u, 1u, 0) == 0);
    CHECK(eng.speech_count == 3u);

    CHECK(smac_audio_mix(&eng, mix, 1100u) == 1100u);
    CHECK(eng.speech_playing == 1u && eng.active_speech_hash == 0x901ULL);
    CHECK(eng.music_duck_q8 < 256u);
    smac_audio_skip_speech(&eng);
    CHECK(eng.speech_playing == 0u);
    CHECK(smac_audio_mix(&eng, mix, 2205u) == 2205u);
    /* Second queued clip completes and third starts. */
    CHECK(smac_audio_mix(&eng, mix, 2205u) == 2205u);
    CHECK(eng.speech_playing == 0u);
    for (int k = 0; k < 4; ++k)
        CHECK(smac_audio_mix(&eng, mix, 512u) == 512u);
    CHECK(eng.music_duck_q8 == 256u);

    unsigned starts = 0u, ends = 0u, skips = 0u;
    for (size_t i = 0u; i < eng.event_count; ++i) {
        if (eng.events[i].kind == SMAC_AUDIO_EV_SPEECH_START) ++starts;
        if (eng.events[i].kind == SMAC_AUDIO_EV_SPEECH_END) ++ends;
        if (eng.events[i].kind == SMAC_AUDIO_EV_SPEECH_SKIP) ++skips;
    }
    CHECK(starts == 3u && ends == 2u && skips == 1u);

    /* Enforce speech queue cap deterministically. */
    for (unsigned i = 0u; i < SMAC_AUDIO_SPEECH_QUEUE_CAP; ++i)
        CHECK(smac_audio_queue_speech_pcm(&eng, 0xA00ULL + i, sp_pcm, 2205u, 22050u, 1u, 0) == 0);
    CHECK(smac_audio_queue_speech_pcm(&eng, 0xBFFULL, sp_pcm, 2205u, 22050u, 1u, 0) == -1);
    smac_audio_clear_speech(&eng);
    CHECK(eng.speech_count == 0u && eng.speech_playing == 0u);

    /* Cache LRU byte limit and voice pool cap under heavy load. */
    eng.cache_limit_bytes = 16u * 1024u;
    for (uint64_t h = 0x2000ULL; h < 0x2030ULL; ++h) {
        CHECK(smac_audio_register_pcm(&eng, h, sp_pcm, 2048u, 22050u, 1u) == 0);
        CHECK(smac_audio_play_wav_hash(&eng, h, 0, 255u) == 0);
        CHECK(eng.cache_bytes <= eng.cache_limit_bytes);
        unsigned active_voices = 0u;
        for (size_t v = 0u; v < SMAC_AUDIO_MAX_VOICES; ++v)
            if (eng.voices[v].active) ++active_voices;
        CHECK(active_voices <= SMAC_AUDIO_MAX_VOICES);
    }

    /* Sim world + RNG isolation proof across presentation audio operations. */
    static smac_chassis ch = {.name = "Ch", .speed = 1, .preq_idx = SMAC_PREQ_NONE};
    static smac_reactor rx = {.name = "Core", .power = 1, .preq_idx = SMAC_PREQ_NONE};
    static smac_weapon wp = {.name = "Wp", .offense = 1, .cost = 1, .preq_idx = SMAC_PREQ_NONE};
    static smac_defense df = {.name = "Ar", .defense = 1, .cost = 1, .preq_idx = SMAC_PREQ_NONE};
    static smac_unit_proto un[2] = {
        {.name = "Col0", .chassis_name = "Ch", .weapon_name = "Wp", .defense_name = "Ar", .plan = 8, .preq_idx = SMAC_PREQ_NONE},
        {.name = "U0", .chassis_name = "Ch", .weapon_name = "Wp", .defense_name = "Ar", .preq_idx = SMAC_PREQ_NONE}
    };
    static smac_facility fc = {.name = "HQ", .preq_idx = SMAC_PREQ_NONE};
    static smac_faction fa[2] = {{.file_stem = "F1", .formal_name = "Fac1", .leader_name = "L1"},
                                 {.file_stem = "F2", .formal_name = "Fac2", .leader_name = "L2"}};
    static const smac_rules r = {
        .chassis = &ch, .chassis_count = 1u, .reactors = &rx, .reactor_count = 1u,
        .weapons = &wp, .weapon_count = 1u, .defenses = &df, .defense_count = 1u,
        .units = un, .unit_count = 2u, .facilities = &fc, .facility_count = 1u,
        .factions = fa, .faction_count = 2u
    };
    smac_map_tile mtiles[32] = {0};
    for (size_t i = 0u; i < 32u; ++i) mtiles[i].raw[0] = 3u << 5u;
    smac_map m = {.axis_x = 8u, .axis_y = 8u, .tiles = mtiles, .tile_count = 32u};
    smac_world w = {0};
    CHECK(smac_world_init_from_map(&w, &r, &m, UINT64_C(0xCAFEBABE), 0x02u) == 0);
    uint64_t wh0 = smac_world_hash(&w);
    smac_rng rng0 = w.rng;

    CHECK(smac_audio_register_pcm(&eng, smac_audio_cue_hash(SMAC_AUDIO_CUE_BATTLE_A), sp_pcm, 2048u, 22050u, 1u) == 0);
    CHECK(smac_audio_register_pcm(&eng, smac_audio_cue_hash(SMAC_AUDIO_CUE_BATTLE_B), sp_pcm, 2048u, 22050u, 1u) == 0);
    for (int i = 0; i < 32; ++i) {
        CHECK(smac_audio_play_battle(&eng) == 0);
        CHECK(smac_audio_mix(&eng, mix, 256u) == 256u);
    }
    CHECK(smac_world_hash(&w) == wh0 && memcmp(&w.rng, &rng0, sizeof(rng0)) == 0);

    smac_replay_mix_u64(replay, 0xB1u, starts);
    smac_replay_mix_u64(replay, 0xB2u, wh0);
    smac_world_free(&w);
    smac_audio_free(&eng);
}

static int suffix_mp3(const char *p)
{
    size_t n = strlen(p);
    if (n < 4u) return 0;
    const char *s = p + n - 4u;
    return s[0] == '.' && (s[1] == 'm' || s[1] == 'M') &&
           (s[2] == 'p' || s[2] == 'P') && s[3] == '3';
}

/* Strictly isolated from L4_AUDIO_DIGEST per repository provenance rules. */
static void test_owner_audio_corpus(void)
{
    const char *owner = getenv("SMAC_OWNER_DIR");
    if (!owner || !*owner)
        return;

    smac_vfs *vfs = smac_vfs_open(owner, NULL);
    CHECK(vfs != NULL);
    smac_audio_engine eng;
    smac_audio_init(&eng, vfs, UINT64_C(0x11223344));

    int16_t *mix = malloc(22050u * 2u * sizeof(*mix));
    CHECK(mix != NULL);

    /* 1. All 8/8 AMB dynamic music themes. */
    for (int t = SMAC_AUDIO_THEME_START; t < SMAC_AUDIO_THEME_COUNT; ++t) {
        CHECK(smac_audio_set_theme(&eng, (smac_audio_theme)t) == 0);
        int saw_note_on = 0;
        size_t total_nz = 0u;
        for (int k = 0; k < 16; ++k) {
            smac_audio_clear_events(&eng);
            CHECK(smac_audio_mix(&eng, mix, 11025u) == 11025u);
            for (size_t i = 0u; i < eng.event_count; ++i)
                if (eng.events[i].kind == SMAC_AUDIO_EV_NOTE_ON) saw_note_on = 1;
            if (saw_note_on) {
                for (size_t i = 0u; i < 11025u * 2u; ++i)
                    if (mix[i] != 0) ++total_nz;
            }
            if (saw_note_on && total_nz > 0u)
                break;
        }
        CHECK(saw_note_on && total_nz > 0u);
        CHECK(eng.cache_bytes <= SMAC_AUDIO_CACHE_MAX_BYTES);
    }

    /* 2. All 19/19 SFX cues. */
    smac_audio_stop_music(&eng);
    for (int c = 0; c < SMAC_AUDIO_CUE_COUNT; ++c) {
        smac_audio_clear_events(&eng);
        CHECK(smac_audio_play_cue(&eng, (smac_audio_cue)c) == 0);
        CHECK(smac_audio_mix(&eng, mix, 4096u) == 4096u);
        int64_t energy = abs_sum_channel(mix, 4096u, 0u) + abs_sum_channel(mix, 4096u, 1u);
        CHECK(energy > 0);
        CHECK(eng.cache_bytes <= SMAC_AUDIO_CACHE_MAX_BYTES);
    }

    /* 3. Voice MP3 sequential queue and ducking (requires runtime libav when set). */
    const char *req_libav = getenv("SMAC_REQUIRE_LIBAV");
    if (req_libav && strcmp(req_libav, "1") == 0)
        CHECK(smac_mp3_available() == 1);
    uint64_t mp3_hashes[2] = {0u, 0u};
    size_t mp3_found = 0u;
    for (size_t i = 0u; i < smac_vfs_count(vfs) && mp3_found < 2u; ++i) {
        const char *p = smac_vfs_entry_path(vfs, i);
        if (suffix_mp3(p))
            mp3_hashes[mp3_found++] = smac_audio_path_hash(p);
    }
    CHECK(mp3_found == 2u);
    if (smac_mp3_available()) {
        smac_audio_clear_events(&eng);
        CHECK(smac_audio_queue_speech_hash(&eng, mp3_hashes[0], 1, 0) == 0);
        CHECK(smac_audio_queue_speech_hash(&eng, mp3_hashes[1], 1, 0) == 0);
        CHECK(smac_audio_mix(&eng, mix, 8192u) == 8192u);
        CHECK(eng.speech_playing == 1u && eng.active_speech_hash == mp3_hashes[0]);
        CHECK(eng.music_duck_q8 < 256u);
        CHECK(abs_sum_channel(mix, 8192u, 0u) > 0);
        smac_audio_skip_speech(&eng);
        CHECK(smac_audio_mix(&eng, mix, 4096u) == 4096u);
        CHECK(eng.speech_playing == 1u && eng.active_speech_hash == mp3_hashes[1]);
        smac_audio_clear_speech(&eng);
    }

    /* 4. Real session world hash / sim RNG invariance with live AMB + cues. */
    smac_session s_quiet = {0}, s_loud = {0};
    smac_session_cfg cfg = {.data_dir = owner, .vw = 800u, .vh = 600u, .has_seed = 1u, .seed = 999u};
    CHECK(smac_session_open(&s_quiet, &cfg, NULL) == 0);
    CHECK(smac_session_open(&s_loud, &cfg, NULL) == 0);
    CHECK(s_loud.audio.music.active == 1u);
    for (int k = 0; k < 4; ++k) {
        CHECK(smac_session_mix_audio(&s_loud, mix, 4096u) == 4096u);
        (void)smac_session_play_cue(&s_loud, SMAC_AUDIO_CUE_MENU_CLICK);
    }
    CHECK(smac_session_play_cue(&s_loud, SMAC_AUDIO_CUE_NEW_ORDERS) == 0);
    CHECK(smac_world_hash(&s_quiet.world) == smac_world_hash(&s_loud.world));
    CHECK(memcmp(&s_quiet.world.rng, &s_loud.world.rng, sizeof(s_quiet.world.rng)) == 0);
    smac_session_close(&s_loud);
    smac_session_close(&s_quiet);

    free(mix);
    smac_audio_free(&eng);
    smac_vfs_close(vfs);
}

int main(void)
{
    struct smac_replay replay;
    smac_replay_init(&replay);
    test_amb_synthetic_and_determinism(&replay);
    test_amb_event_boundary_timing(&replay);
    test_speech_partitioning();
    test_speech_cache_and_sim_rng_isolation(&replay);
    test_owner_audio_corpus();
    printf("L4_AUDIO_DIGEST=%016" PRIx64 "\n", smac_replay_digest(&replay));
    return 0;
}
