/* SPDX-License-Identifier: GPL-3.0-or-later */
/* L0-5 gate (MASTER-PLAN §5 "Determinism", AGENTS.md rule 6, family
 * swat3-port D-009): the same scripted input sequence fed through the REAL
 * input layer (synthetic SDL events -> smac_input_handle_sdl) plus the
 * seeded combat stream hashes to a bit-identical FNV-1a/64 state digest
 * across independent runs — and any change to seed, an input value, the
 * tick an event lands in, or the hotseat handover bracket changes the
 * digest. The engine-level twin of this gate is `smacport --replay N`
 * (ctest replay_e2e). */
#include <SDL2/SDL.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "core/replay.h"
#include "core/rng.h"
#include "input/input.h"

#define CHECK(c) do { if (!(c)) { \
  fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); return 1; } } \
  while (0)

/* ---- 1. FNV-1a/64 published vectors + canonical field bytes --------------- */

static uint64_t fnv_str(const char *s)
{
  struct smac_replay r;

  smac_replay_init(&r);
  smac_replay_mix_mem(&r, s, strlen(s));
  return smac_replay_digest(&r);
}

static int test_fnv_vectors(void)
{
  CHECK(fnv_str("") == 0xcbf29ce484222325ull);
  CHECK(fnv_str("a") == 0xaf63dc4c8601ec8cull);
  CHECK(fnv_str("foobar") == 0x85944171f73967e8ull);

  /* domain tags separate adjacent fields */
  {
    struct smac_replay a, b;

    smac_replay_init(&a);
    smac_replay_init(&b);
    smac_replay_mix_u8(&a, 'A', 1);
    smac_replay_mix_u8(&b, 'B', 1);
    CHECK(smac_replay_digest(&a) != smac_replay_digest(&b));
  }
  /* i32 canonical form = two's-complement bit pattern */
  {
    struct smac_replay a, b;

    smac_replay_init(&a);
    smac_replay_init(&b);
    smac_replay_mix_i32(&a, 'I', -1);
    smac_replay_mix_u32(&b, 'I', 0xffffffffu);
    CHECK(smac_replay_digest(&a) == smac_replay_digest(&b));
  }
  /* f32/f64 canonical form = IEEE-754 bits, -0.0 normalized to +0.0 */
  {
    struct smac_replay a, b, c, d;

    smac_replay_init(&a);
    smac_replay_init(&b);
    smac_replay_mix_f32(&a, 'F', 1.0f);
    smac_replay_mix_u32(&b, 'F', 0x3f800000u);
    CHECK(smac_replay_digest(&a) == smac_replay_digest(&b));
    smac_replay_init(&a);
    smac_replay_init(&b);
    smac_replay_mix_f32(&a, 'F', -0.0f);
    smac_replay_mix_f32(&b, 'F', 0.0f);
    CHECK(smac_replay_digest(&a) == smac_replay_digest(&b));
    smac_replay_init(&c);
    smac_replay_init(&d);
    smac_replay_mix_f64(&c, 'D', -0.0);
    smac_replay_mix_f64(&d, 'D', 0.0);
    CHECK(smac_replay_digest(&c) == smac_replay_digest(&d));
  }
  /* turn header: epoch + active player + count are all replay state */
  {
    struct smac_replay a, b;

    smac_replay_init(&a);
    smac_replay_init(&b);
    smac_replay_mix_turn(&a, 7, 2, 3, 5);
    smac_replay_mix_turn(&b, 7, 2, 3, 5);
    CHECK(smac_replay_digest(&a) == smac_replay_digest(&b));
    smac_replay_init(&b);
    smac_replay_mix_turn(&b, 7, 2, 4, 5); /* epoch bump */
    CHECK(smac_replay_digest(&a) != smac_replay_digest(&b));
    smac_replay_init(&b);
    smac_replay_mix_turn(&b, 7, 1, 3, 5); /* authority change */
    CHECK(smac_replay_digest(&a) != smac_replay_digest(&b));
    smac_replay_init(&b);
    smac_replay_mix_turn(&b, 7, 2, 3, 6); /* one more command */
    CHECK(smac_replay_digest(&a) != smac_replay_digest(&b));
  }
  return 0;
}

/* ---- 2. seedable combat RNG stream --------------------------------------- */

static int test_rng(void)
{
  smac_rng a, b, mid, mid2;
  uint64_t seq[8], again[8];
  uint32_t buckets[7] = {0};
  unsigned zeros = 0;

  /* same seed => identical stream, forever */
  smac_rng_seed(&a, 0x1234567890abcdefull);
  smac_rng_seed(&b, 0x1234567890abcdefull);
  for (int i = 0; i < 8; i++) {
    seq[i] = smac_rng_next(&a);
    again[i] = smac_rng_next(&b);
  }
  for (int i = 0; i < 8; i++)
    CHECK(seq[i] == again[i]);

  /* different seed => different stream */
  smac_rng_seed(&b, 0xdeadbeefcafe1234ull);
  CHECK(smac_rng_next(&b) != seq[0] || smac_rng_next(&b) != seq[1]);

  /* state copy resumes the identical stream (save/replay semantics) */
  smac_rng_seed(&a, 42);
  smac_rng_next(&a);
  smac_rng_next(&a);
  mid = a;
  for (int i = 0; i < 4; i++)
    seq[i] = smac_rng_next(&a);
  mid2 = mid;
  for (int i = 0; i < 4; i++)
    again[i] = smac_rng_next(&mid2);
  for (int i = 0; i < 4; i++)
    CHECK(seq[i] == again[i]);

  /* rng state is canonical replay state */
  {
    struct smac_replay r1, r2;

    mid2 = mid; /* two copies of the same state hash identical */
    smac_replay_init(&r1);
    smac_replay_init(&r2);
    smac_replay_mix_rng(&r1, &mid);
    smac_replay_mix_rng(&r2, &mid2);
    CHECK(smac_replay_digest(&r1) == smac_replay_digest(&r2));
    smac_rng_next(&mid2); /* one extra draw must diverge the digest */
    smac_replay_init(&r2);
    smac_replay_mix_rng(&r2, &mid2);
    CHECK(smac_replay_digest(&r1) != smac_replay_digest(&r2));
  }

  /* bounded draws: in range, covering, deterministic, roughly even */
  {
    static uint32_t draws[4096];

    smac_rng_seed(&a, 7);
    for (int i = 0; i < 4096; i++) {
      draws[i] = smac_rng_below(&a, 7);
      CHECK(draws[i] < 7);
      buckets[draws[i]]++;
    }
    for (int i = 0; i < 7; i++)
      CHECK(buckets[i] > 0);
    smac_rng_seed(&b, 7);
    for (int i = 0; i < 4096; i++)
      CHECK(smac_rng_below(&b, 7) == draws[i]); /* re-run identical */
  }
  /* fairness: bound=2 over 8192 draws stays near half (±10 sigma) */
  smac_rng_seed(&a, 99);
  for (int i = 0; i < 8192; i++)
    if (smac_rng_below(&a, 2) == 0)
      zeros++;
  CHECK(zeros > 3900 && zeros < 4300);
  CHECK(smac_rng_below(&a, 0) == 0); /* degenerate bound is safe */
  return 0;
}

/* ---- 3. full replay over the REAL input layer ----------------------------
 * Script: per-tick mouse motion + keyboard taps, a touch tap every 16th
 * tick, a hotseat handover bracket (adopt mouse seat to player 2 at turn
 * 32, back to neutral at 40) and combat rolls every 8th tick from the
 * seeded stream. Determinism note: fingers never stay down across a tick,
 * so the wall-clock driven long-press path can never fire here. */

enum {
  SCRIPT_TURNS = 48,
  RP_NONE = 0,     /* reference script                              */
  RP_DX = 1,       /* one mouse delta differs at turn 40             */
  RP_TICK = 2,     /* touch tap lands one tick later                 */
  RP_SEED = 3,     /* different combat seed                          */
  RP_HANDOVER = 4  /* no handover at turn 32                         */
};

static void s_mouse(struct smac_input *in, int32_t x, int32_t y)
{
  SDL_Event e;

  SDL_zero(e);
  e.type = SDL_MOUSEMOTION;
  e.motion.x = x; /* the adapter tracks absolute positions, not xrel/yrel */
  e.motion.y = y;
  smac_input_handle_sdl(in, &e);
}

static void s_key(struct smac_input *in, SDL_Scancode sc)
{
  SDL_Event e;

  SDL_zero(e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.scancode = sc;
  smac_input_handle_sdl(in, &e);
  e.type = SDL_KEYUP;
  smac_input_handle_sdl(in, &e);
}

static void s_touch(struct smac_input *in, float nx, float ny, uint32_t t0)
{
  SDL_Event e;

  SDL_zero(e);
  e.type = SDL_FINGERDOWN;
  e.tfinger.fingerId = 0;
  e.tfinger.x = nx;
  e.tfinger.y = ny;
  e.tfinger.timestamp = t0;
  smac_input_handle_sdl(in, &e);
  e.type = SDL_FINGERUP;
  e.tfinger.timestamp = t0 + 80; /* quick tap: SELECT, not long-press */
  smac_input_handle_sdl(in, &e);
}

static uint64_t script_digest(int perturb, uint64_t combat_seed)
{
  struct smac_input *in = smac_input_create(800, 600);
  struct smac_replay rp;
  smac_rng combat;
  smac_input_event evs[SMAC_INPUT_QUEUE_CAP];

  if (in == NULL)
    return 0;
  smac_rng_seed(&combat, combat_seed);
  smac_replay_init(&rp);
  for (uint32_t t = 0; t < SCRIPT_TURNS; t++) {
    smac_input_event ev;
    uint32_t n = 0;
    int32_t mx = 320 + (int32_t)(t * 7 % 23) - 11;
    int32_t my = 240 + (int32_t)(t * 13 % 19) - 9;

    if (perturb == RP_DX && t == 40)
      mx++;
    s_mouse(in, mx, my);
    if (t % 4 == 0)
      s_key(in, (t % 8 == 0) ? SDL_SCANCODE_M : SDL_SCANCODE_RIGHT);
    if (t % 16 == (perturb == RP_TICK ? 9u : 8u))
      s_touch(in, 0.2f + 0.01f * (float)(t % 16),
              0.6f - 0.01f * (float)(t % 16), t * 100 + 10);

    /* hotseat handover bracket: player 2 takes the mouse seat at 32 */
    if (perturb != RP_HANDOVER && t == 32) {
      smac_seats *seats = smac_input_seats(in);
      int mouse = smac_seats_find(seats, SMAC_SEAT_MOUSE_INSTANCE);

      smac_seats_adopt(seats, mouse, 2);
      smac_seats_set_active(seats, 2);
    }
    if (perturb != RP_HANDOVER && t == 40)
      smac_seats_set_active(smac_input_seats(in), 0);

    smac_input_poll(in);
    while (smac_input_next(in, &ev) && n < SMAC_INPUT_QUEUE_CAP)
      evs[n++] = ev;

    smac_replay_mix_turn(&rp, t, smac_input_seats(in)->active_player,
                         smac_input_seats(in)->epoch, n);
    for (uint32_t i = 0; i < n; i++)
      smac_replay_mix_event(&rp, (uint32_t)evs[i].cmd, evs[i].device,
                            evs[i].player, evs[i].x, evs[i].y, evs[i].dx,
                            evs[i].dy, evs[i].zoom);
    if (t % 8 == 7) { /* scripted skirmish: two rand-0..10 combat rolls */
      smac_replay_mix_u32(&rp, 'a', smac_rng_below(&combat, 11));
      smac_replay_mix_u32(&rp, 'e', smac_rng_below(&combat, 11));
    }
    smac_replay_mix_rng(&rp, &combat);
  }
  smac_input_destroy(in);
  return smac_replay_digest(&rp);
}

static int test_replay_determinism(void)
{
  uint64_t ref = script_digest(RP_NONE, 1);
  uint64_t ref2 = script_digest(RP_NONE, 1);

  CHECK(ref != 0);
  CHECK(ref == ref2);                          /* same script: identical */
  CHECK(ref != script_digest(RP_DX, 1));       /* input value changed    */
  CHECK(ref != script_digest(RP_TICK, 1));     /* event tick placement   */
  CHECK(ref != script_digest(RP_SEED, 2));     /* combat seed changed    */
  CHECK(ref != script_digest(RP_HANDOVER, 1)); /* handover bracket       */
  return 0;
}

int main(void)
{
  if (test_fnv_vectors() != 0)
    return 1;
  if (test_rng() != 0)
    return 1;
  if (test_replay_determinism() != 0)
    return 1;
  printf("replay: fnv + rng + input-layer determinism OK\n");
  return 0;
}
