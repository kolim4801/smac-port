/* SPDX-License-Identifier: GPL-3.0-or-later */
/* core/replay (L0-5): FNV-1a/64 streaming hash, canonical field bytes. */
#include "core/replay.h"

#include <string.h>

static void mix_byte(struct smac_replay *r, uint8_t b)
{
  r->h ^= b;
  r->h *= SMAC_REPLAY_FNV_PRIME;
}

/* Endianness-stable width serialization: least significant byte first,
 * built from shifts only — identical bytes on LE and BE targets. */
static void mix_u64_bytes(struct smac_replay *r, uint64_t v)
{
  for (int i = 0; i < 8; i++)
    mix_byte(r, (uint8_t)(v >> (8 * i)));
}

static void mix_u32_bytes(struct smac_replay *r, uint32_t v)
{
  for (int i = 0; i < 4; i++)
    mix_byte(r, (uint8_t)(v >> (8 * i)));
}

void smac_replay_init(struct smac_replay *r)
{
  r->h = SMAC_REPLAY_FNV_OFFSET;
}

void smac_replay_mix_u8(struct smac_replay *r, uint8_t tag, uint8_t v)
{
  mix_byte(r, tag);
  mix_byte(r, v);
}

void smac_replay_mix_u32(struct smac_replay *r, uint8_t tag, uint32_t v)
{
  mix_byte(r, tag);
  mix_u32_bytes(r, v);
}

void smac_replay_mix_u64(struct smac_replay *r, uint8_t tag, uint64_t v)
{
  mix_byte(r, tag);
  mix_u64_bytes(r, v);
}

void smac_replay_mix_i32(struct smac_replay *r, uint8_t tag, int32_t v)
{
  /* signed->unsigned conversion is modulo 2^32 (well-defined): the
   * two's-complement bit pattern, stable across targets. */
  smac_replay_mix_u32(r, tag, (uint32_t)v);
}

void smac_replay_mix_f32(struct smac_replay *r, uint8_t tag, float v)
{
  uint32_t bits;

  if (v == 0.0f) /* canonical floats: kill the -0.0 bit pattern */
    v = 0.0f;
  memcpy(&bits, &v, sizeof bits);
  smac_replay_mix_u32(r, tag, bits);
}

void smac_replay_mix_f64(struct smac_replay *r, uint8_t tag, double v)
{
  uint64_t bits;

  if (v == 0.0)
    v = 0.0;
  memcpy(&bits, &v, sizeof bits);
  smac_replay_mix_u64(r, tag, bits);
}

void smac_replay_mix_mem(struct smac_replay *r, const void *p, size_t n)
{
  const uint8_t *b = p;

  for (size_t i = 0; i < n; i++)
    mix_byte(r, b[i]);
}

void smac_replay_mix_turn(struct smac_replay *r, uint64_t turn,
                          uint32_t active_player, uint64_t epoch,
                          uint32_t n_cmds)
{
  smac_replay_mix_u64(r, 'T', turn);
  smac_replay_mix_u32(r, 'P', active_player);
  smac_replay_mix_u64(r, 'E', epoch);
  smac_replay_mix_u32(r, 'N', n_cmds);
}

void smac_replay_mix_event(struct smac_replay *r, uint32_t cmd,
                           int32_t device, uint32_t player, float x, float y,
                           float dx, float dy, float zoom)
{
  smac_replay_mix_u32(r, 'c', cmd);
  smac_replay_mix_i32(r, 'd', device);
  smac_replay_mix_u32(r, 'p', player);
  smac_replay_mix_f32(r, 'x', x);
  smac_replay_mix_f32(r, 'y', y);
  smac_replay_mix_f32(r, 'X', dx);
  smac_replay_mix_f32(r, 'Y', dy);
  smac_replay_mix_f32(r, 'z', zoom);
}

void smac_replay_mix_rng(struct smac_replay *r, const smac_rng *rng)
{
  smac_replay_mix_u64(r, 'R', rng->s[0]);
  smac_replay_mix_u64(r, 'S', rng->s[1]);
  smac_replay_mix_u64(r, 'V', rng->s[2]);
  smac_replay_mix_u64(r, 'W', rng->s[3]);
}

uint64_t smac_replay_digest(const struct smac_replay *r)
{
  return r->h;
}
