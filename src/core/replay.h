/* SPDX-License-Identifier: GPL-3.0-or-later */
/* core/replay: deterministic replay hashing for the rules engine (L0-5,
 * MASTER-PLAN §5 "Determinism", AGENTS.md rule 6, family swat3-port
 * D-009). Streaming FNV-1a/64 over a canonical field serialization:
 * every scalar is written endianness-stable (shift-based little-endian),
 * floats as their IEEE-754 bit pattern with -0.0 canonicalized to +0.0
 * (NaN is a caller precondition — engine state never carries one), and
 * each logical field is preceded by a 1-byte domain tag so adjacent
 * values can never blur into one another. Same seed + same ordered
 * inputs over the same build ⇒ bit-identical digest; that property is
 * anchored in ctest (tests/test_replay.c + `smacport --replay N`).
 *
 * Extension point: when the sim lands (L2), its per-turn state joins the
 * canonical mix via new tagged fields — the replay gate then covers sim
 * state automatically. Legacy-save RNG stream mapping is separate
 * OPEN-006/013 work; at L0 the guarantee is per-build (same binary,
 * same hash), cross-build equality is the L5 lockstep concern. */
#ifndef SMAC_REPLAY_H
#define SMAC_REPLAY_H

#include <stddef.h>
#include <stdint.h>

#include "core/rng.h"

/* FNV-1a/64 parameters (published test vectors guard them in tests). */
#define SMAC_REPLAY_FNV_OFFSET 0xcbf29ce484222325ull
#define SMAC_REPLAY_FNV_PRIME 0x00000100000001b3ull

struct smac_replay {
  uint64_t h; /* running FNV-1a state */
};

void smac_replay_init(struct smac_replay *r);

/* Canonical scalar mixes. Each writes the domain tag, then the value's
 * canonical bytes; different tags never collide. */
void smac_replay_mix_u8(struct smac_replay *r, uint8_t tag, uint8_t v);
void smac_replay_mix_u32(struct smac_replay *r, uint8_t tag, uint32_t v);
void smac_replay_mix_u64(struct smac_replay *r, uint8_t tag, uint64_t v);
void smac_replay_mix_i32(struct smac_replay *r, uint8_t tag, int32_t v);
void smac_replay_mix_f32(struct smac_replay *r, uint8_t tag, float v);
void smac_replay_mix_f64(struct smac_replay *r, uint8_t tag, double v);

/* Untagged raw byte mix (test vectors, bulk payloads). */
void smac_replay_mix_mem(struct smac_replay *r, const void *p, size_t n);

/* THE canonical per-turn header (L0: turn number + hotseat authority
 * bracket + drained command count; the sim appends its fields from L2 on).
 * active_player/epoch come from the seat registry (input.h): the epoch
 * brackets turn handovers, active_player the authority gate — both are
 * replay-relevant state. Call exactly once per turn, in turn order. */
void smac_replay_mix_turn(struct smac_replay *r, uint64_t turn,
                          uint32_t active_player, uint64_t epoch,
                          uint32_t n_cmds);

/* Canonical record of one drained input command (values straight from
 * smac_input_event — stable engine ids, never SDL codes, so replays stay
 * portable across SDL versions). */
void smac_replay_mix_event(struct smac_replay *r, uint32_t cmd,
                           int32_t device, uint32_t player, float x, float y,
                           float dx, float dy, float zoom);

/* Canonical combat-stream state: all four xoshiro words, so any stream
 * divergence (extra draw, reseed, different seed) changes the digest even
 * when no roll was mixed that turn. */
void smac_replay_mix_rng(struct smac_replay *r, const smac_rng *rng);

/* Final digest (the running FNV-1a state — FNV needs no finalization). */
uint64_t smac_replay_digest(const struct smac_replay *r);

#endif
