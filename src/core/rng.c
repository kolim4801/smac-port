/* SPDX-License-Identifier: GPL-3.0-or-later */
/* core/rng (L0-5): xoshiro256** combat stream, SplitMix64 seeding. */
#include "core/rng.h"

static uint64_t rotl64(uint64_t x, int k)
{
  return (x << k) | (x >> (64 - k));
}

/* SplitMix64 step (finalizer): the standard seeding expander. */
static uint64_t splitmix64(uint64_t *state)
{
  uint64_t z = (*state += 0x9e3779b97f4a7c15ull);

  z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
  z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
  return z ^ (z >> 31);
}

void smac_rng_seed(smac_rng *r, uint64_t seed)
{
  uint64_t sm = seed;

  for (int i = 0; i < 4; i++)
    r->s[i] = splitmix64(&sm);
  /* xoshiro's single forbidden state; unreachable via SplitMix64 for any
   * seed, guarded anyway so no caller seed can ever stall the stream. */
  if (r->s[0] == 0 && r->s[1] == 0 && r->s[2] == 0 && r->s[3] == 0)
    r->s[0] = 1;
}

uint64_t smac_rng_next(smac_rng *r)
{
  const uint64_t result = rotl64(r->s[1] * 5, 7) * 9;
  const uint64_t t = r->s[1] << 17;

  r->s[2] ^= r->s[0];
  r->s[3] ^= r->s[1];
  r->s[1] ^= r->s[2];
  r->s[0] ^= r->s[3];
  r->s[2] ^= t;
  r->s[3] = rotl64(r->s[3], 45);
  return result;
}

uint32_t smac_rng_below(smac_rng *r, uint32_t bound)
{
  uint64_t m;
  uint32_t l;

  if (bound == 0)
    return 0;
  /* Lemire 32-from-64: take the low 32 bits, multiply-shift, reject the
   * biased tail. Draws consumed on rejection are part of the stream —
   * deterministic by construction. */
  m = (uint64_t)(uint32_t)smac_rng_next(r) * bound;
  l = (uint32_t)m;
  if (l < bound) {
    const uint32_t t = (uint32_t)(0u - bound) % bound;

    while (l < t) {
      m = (uint64_t)(uint32_t)smac_rng_next(r) * bound;
      l = (uint32_t)m;
    }
  }
  return (uint32_t)(m >> 32);
}
