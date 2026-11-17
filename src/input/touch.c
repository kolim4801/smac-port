/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Pure touch recognizer: tap / long-press / drag-pan / pinch-zoom, the
 * gesture core of the touch-first path (D-003a). No SDL, no allocation —
 * a pure function of the fed finger samples (rule 6 determinism). */
#include "input/input.h"

#include <math.h>
#include <string.h>

/* Per-event zoom clamp: one sample may jitter a finger by a pixel at small
 * pinch distances; clamping keeps the factor sane without state. */
#define SMAC_TOUCH_ZOOM_MIN 0.25f
#define SMAC_TOUCH_ZOOM_MAX 4.0f

static smac_touch_finger *finger(smac_touch *t, unsigned f)
{
  return &t->f[f > 0 ? 1 : 0];
}

void smac_touch_init(smac_touch *t)
{
  memset(t, 0, sizeof(*t));
}

void smac_touch_down(smac_touch *t, unsigned f, float x, float y, uint32_t t_ms)
{
  smac_touch_finger *fg = finger(t, f);

  memset(fg, 0, sizeof(*fg));
  fg->active = 1;
  fg->x0 = x;
  fg->y0 = y;
  fg->x = x;
  fg->y = y;
  fg->t0 = t_ms;
  /* Second finger down while one is held: pinch begins; both lose their
   * tap/long-press eligibility (moved flag set). */
  if (t->f[0].active && t->f[1].active) {
    t->pinching = 1;
    t->f[0].moved = 1;
    t->f[1].moved = 1;
  }
}

static float dist(float ax, float ay, float bx, float by)
{
  return hypotf(bx - ax, by - ay);
}

int smac_touch_move(smac_touch *t, unsigned f, float x, float y, uint32_t t_ms,
                    smac_input_event *ev)
{
  smac_touch_finger *fg = finger(t, f);

  (void)t_ms;
  if (!fg->active)
    return 0;

  if (t->pinching && t->f[0].active && t->f[1].active) {
    /* Pinch: zoom factor = new spread / old spread around the centroid. */
    smac_touch_finger *other = &t->f[f > 0 ? 0 : 1];
    float d_prev = dist(fg->x, fg->y, other->x, other->y);
    float d_new = dist(x, y, other->x, other->y);

    fg->x = x;
    fg->y = y;
    if (d_prev > 0.5f && d_new > 0.5f) {
      float factor = d_new / d_prev;

      if (factor < SMAC_TOUCH_ZOOM_MIN)
        factor = SMAC_TOUCH_ZOOM_MIN;
      if (factor > SMAC_TOUCH_ZOOM_MAX)
        factor = SMAC_TOUCH_ZOOM_MAX;
      memset(ev, 0, sizeof(*ev));
      ev->cmd = SMAC_CMD_ZOOM;
      ev->zoom = factor;
      ev->x = (t->f[0].x + t->f[1].x) * 0.5f;
      ev->y = (t->f[0].y + t->f[1].y) * 0.5f;
      return 1;
    }
    return 0;
  }

  {
    float dx = x - fg->x;
    float dy = y - fg->y;

    fg->x = x;
    fg->y = y;
    if (!fg->moved && dist(x, y, fg->x0, fg->y0) > SMAC_TOUCH_SLOP_PX)
      fg->moved = 1;
    if (!fg->moved)
      return 0;
    memset(ev, 0, sizeof(*ev));
    ev->cmd = SMAC_CMD_PAN;
    ev->dx = dx;
    ev->dy = dy;
    return 1;
  }
}

int smac_touch_poll(smac_touch *t, uint32_t t_ms, smac_input_event *ev)
{
  for (unsigned f = 0; f < 2; f++) {
    smac_touch_finger *fg = &t->f[f];

    if (!fg->active || t->pinching || fg->moved || fg->long_fired)
      continue;
    if (t_ms - fg->t0 >= (uint32_t)SMAC_TOUCH_LONGPRESS_MS) {
      fg->long_fired = 1;
      memset(ev, 0, sizeof(*ev));
      ev->cmd = SMAC_CMD_CONTEXT;
      ev->x = fg->x0;
      ev->y = fg->y0;
      return 1;
    }
  }
  return 0;
}

int smac_touch_up(smac_touch *t, unsigned f, float x, float y, uint32_t t_ms,
                  smac_input_event *ev)
{
  smac_touch_finger *fg = finger(t, f);
  float x0, y0;

  if (!fg->active)
    return 0;
  x0 = fg->x0;
  y0 = fg->y0;
  /* The release position counts: a fast down..up jump beyond the slop is
   * a drag, never a tap (same anchor-drift rule as the move path). */
  fg->x = x;
  fg->y = y;
  if (!fg->moved && dist(x, y, x0, y0) > SMAC_TOUCH_SLOP_PX)
    fg->moved = 1;
  /* Unsigned difference: tap/long-press recognition survives the 32-bit
   * SDL timestamp wrap (~49.7 days) — no t_ms >= fg->t0 guard. */
  if (!t->pinching && !fg->moved && !fg->long_fired &&
      t_ms - fg->t0 <= (uint32_t)SMAC_TOUCH_TAP_MS) {
    memset(fg, 0, sizeof(*fg));
    memset(ev, 0, sizeof(*ev));
    ev->cmd = SMAC_CMD_SELECT;
    ev->x = x0;
    ev->y = y0;
    return 1;
  }
  /* Long-press caught at release: when down and up are processed together
   * after a frame hitch (no poll ran past the threshold), the stationary
   * hold still yields its CONTEXT instead of being lost entirely. */
  if (!t->pinching && !fg->moved && !fg->long_fired &&
      t_ms - fg->t0 >= (uint32_t)SMAC_TOUCH_LONGPRESS_MS) {
    memset(fg, 0, sizeof(*fg));
    memset(ev, 0, sizeof(*ev));
    ev->cmd = SMAC_CMD_CONTEXT;
    ev->x = x0;
    ev->y = y0;
    return 1;
  }
  memset(fg, 0, sizeof(*fg));
  /* A finger staying out of a pinch keeps panning; a pinch that lost one
   * finger never taps. */
  if (t->pinching && !t->f[0].active && !t->f[1].active)
    t->pinching = 0;
  return 0;
}
