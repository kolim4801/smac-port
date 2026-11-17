/* SPDX-License-Identifier: GPL-3.0-or-later */
/* scene: deterministic test-pattern builder (L0-3). Pure integer math, no
 * allocation — the same scene bits feed both present paths and later replay
 * hashes. Geometry convention: quads are painted in list order, later
 * overwrites earlier; edges are exclusive (x + w). */
#include "render/render.h"

#include <limits.h>
#include <stdint.h>

/* 75%-amplitude bars (classic 8-bar order, black last — distinct from the
 * 26,26,30 clear border so probes can tell bar 7 from margin). */
static const struct smac_rgba8 k_bar_colors[8] = {
  { 191, 191, 191, 255 }, { 191, 191, 0, 255 },
  { 0, 191, 191, 255 },   { 0, 191, 0, 255 },
  { 191, 0, 191, 255 },   { 191, 0, 0, 255 },
  { 0, 0, 191, 255 },     { 0, 0, 0, 255 },
};

static int quad_fits(const struct smac_quad *q)
{
  return q->x >= 0 && q->y >= 0 &&
         (long long)q->x + (long long)q->w <= INT_MAX &&
         (long long)q->y + (long long)q->h <= INT_MAX;
}

int smac_scene_valid(const struct smac_scene *s)
{
  if (s->nquads > SMAC_SCENE_MAX_QUADS)
    return 0;
  for (unsigned i = 0; i < s->nquads; i++)
    if (!quad_fits(&s->quads[i]))
      return 0;
  return 1;
}

static struct smac_quad *push(struct smac_scene *s, int x, int y,
                              unsigned w, unsigned h,
                              const struct smac_rgba8 *c)
{
  struct smac_quad *q;

  if (s->nquads >= SMAC_SCENE_MAX_QUADS)
    return NULL;
  q = &s->quads[s->nquads++];
  q->x = x;
  q->y = y;
  q->w = w;
  q->h = h;
  q->c = *c;
  return q;
}

void smac_scene_test_pattern(struct smac_scene *s, unsigned w, unsigned h)
{
  struct smac_rgba8 red = { 255, 0, 0, 255 };

  s->w = w;
  s->h = h;
  s->nquads = 0;
  s->clear.r = 26;
  s->clear.g = 26;
  s->clear.b = 30;
  s->clear.a = 255;

  /* Degenerate sizes keep the builder total (clear only, center marker). */
  unsigned m = 8;
  if (m > w / 4)
    m = w / 4;
  if (m > h / 4)
    m = h / 4;
  unsigned iw = w - 2 * m, ih = h - 2 * m;
  if (iw < 8 || ih < 8)
    iw = ih = 0;

  if (iw && ih) {
    unsigned bh = ih / 2; /* bars: top half of the inner rect */
    for (unsigned i = 0; i < 8; i++) {
      int x0 = (int)(m + i * iw / 8);
      int x1 = (int)(m + (i + 1) * iw / 8);
      push(s, x0, (int)m, (unsigned)(x1 - x0), bh, &k_bar_colors[i]);
    }
    unsigned ty = m + ih / 2, rh = ih - ih / 2; /* ramp: bottom half */
    for (unsigned j = 0; j < 16; j++) {
      int y0 = (int)(ty + j * rh / 16);
      int y1 = (int)(ty + (j + 1) * rh / 16);
      uint8_t g = (uint8_t)(j * 255u / 15u); /* 0,17,...,255 */
      struct smac_rgba8 c = { g, g, g, 255 };
      push(s, (int)m, y0, iw, (unsigned)(y1 - y0), &c);
    }
  }

  /* Red center marker (on-device eyeball check; probes avoid the exact
   * center, which sits on the bar/ramp boundary line). Skipped on
   * degenerate sizes — an 8x8 marker would not fit the frame. */
  if (w >= 8 && h >= 8)
    push(s, (int)(w / 2) - 4, (int)(h / 2) - 4, 8, 8, &red);
}
