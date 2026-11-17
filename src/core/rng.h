/* SPDX-License-Identifier: GPL-3.0-or-later */
/* core/rng: THE seedable simulation/combat RNG stream (L0-5, MASTER-PLAN §5
 * "Determinism": the RNG algorithm + state are part of the canonical saved
 * state; AGENTS.md rule 6 requires seedable combat RNG). xoshiro256** seeded
 * through SplitMix64 expansion — pure 64-bit integer arithmetic, so every
 * draw is bit-identical across builds, compilers and architectures (unlike
 * FP paths, the L5 lockstep concern). Algorithm after the published
 * Blackman/Vigna specification (CC0 reference), re-implemented here — no
 * third-party code, no new dependency.
 *
 * Separation rule (MASTER-PLAN §6): this stream feeds simulation/combat
 * resolution ONLY. Presentation-side randomness (VFX shuffling, ambient
 * audio variation, …) must run its own stream so it can never perturb a
 * replay digest. */
#ifndef SMAC_RNG_H
#define SMAC_RNG_H

#include <stdint.h>

typedef struct {
  uint64_t s[4]; /* xoshiro256** state; part of the canonical game state */
} smac_rng;

/* Expand one 64-bit seed into the 256-bit state (SplitMix64). Any seed is
 * valid; the all-zero forbidden state is excluded by construction + guard. */
void smac_rng_seed(smac_rng *r, uint64_t seed);

/* Next raw draw of the combat stream. */
uint64_t smac_rng_next(smac_rng *r);

/* Unbiased uniform draw in [0, bound) (Lemire rejection; combat odds rolls
 * like SMAC's rand 0..10 become smac_rng_below(r, 11)). bound must be > 0;
 * 0 returns 0. */
uint32_t smac_rng_below(smac_rng *r, uint32_t bound);

#endif
