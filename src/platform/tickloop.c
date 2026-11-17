/* SPDX-License-Identifier: GPL-3.0-or-later */
/* fixed-tick accumulator (L0-2): pure, SDL-free, deterministic for a given
 * frame-delta sequence. Subtractive stepping keeps the residual accumulator
 * free of multiply-rounding drift (a*dt may differ from a-a-a). */
#include "platform/platform.h"

void smac_tickloop_init(smac_tickloop *tl, uint32_t tick_hz, uint32_t max_catchup)
{
  if (tick_hz == 0)
    tick_hz = 1;
  if (max_catchup == 0)
    max_catchup = 1;
  tl->dt = 1.0 / (double)tick_hz;
  tl->accum = 0.0;
  tl->max_catchup = max_catchup;
  tl->ticks = 0;
}

uint32_t smac_tickloop_advance(smac_tickloop *tl, double frame_dt)
{
  uint32_t n = 0;
  const double budget = (double)tl->max_catchup * tl->dt;

  if (frame_dt <= 0.0)
    return 0;
  tl->accum += frame_dt;
  if (tl->accum > budget)
    tl->accum = budget; /* spiral-of-death guard: drop backlog beyond budget */
  while (tl->accum >= tl->dt && n < tl->max_catchup) {
    tl->accum -= tl->dt;
    n++;
  }
  tl->ticks += n;
  return n;
}

double smac_tickloop_alpha(const smac_tickloop *tl)
{
  return tl->accum / tl->dt;
}
