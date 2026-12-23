/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Software present path: rasterizes clear + quads into an engine-owned
 * RGBA frame and presents it via the SDL software renderer when windowed
 * (headless/NULL window = rasterize + readback only, present is a no-op). */
#include "render/backend.h"

#include <SDL.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "core/log.h"

struct soft_state {
  unsigned w, h;
  uint32_t *fb;
  struct smac_rgba8 clear; /* scene clear: window background beyond the blit */
  SDL_Renderer *ren;
  SDL_Texture *tex;
  int tex_dirty;
  int vsync_active;
};

static uint32_t pack_rgba(const struct smac_rgba8 *c)
{
  return (uint32_t)c->r << 24 | (uint32_t)c->g << 16 | (uint32_t)c->b << 8 |
         (uint32_t)c->a;
}

static void fill_rect(struct soft_state *st, const struct smac_quad *q)
{
  long x0 = q->x, y0 = q->y;
  long x1 = x0 + (long)q->w, y1 = y0 + (long)q->h;
  uint32_t px;

  if (x0 < 0)
    x0 = 0;
  if (y0 < 0)
    y0 = 0;
  if (x1 > (long)st->w)
    x1 = (long)st->w;
  if (y1 > (long)st->h)
    y1 = (long)st->h;
  px = pack_rgba(&q->c);
  for (long y = y0; y < y1; y++) {
    uint32_t *row = st->fb + (size_t)y * st->w;
    for (long x = x0; x < x1; x++)
      row[x] = px;
  }
}

static int soft_draw(void *v, const struct smac_scene *s)
{
  struct soft_state *st = v;
  uint32_t clear;
  size_t n;

  if (s->w != st->w || s->h != st->h) {
    smac_log(SMAC_LOG_ERROR, "render/soft",
             "scene %ux%u does not match target %ux%u", s->w, s->h, st->w,
             st->h);
    return -1;
  }
  /* total API: refuse invalid scenes identically on both paths (quad
   * budget + int-range geometry — unsigned wrap would corrupt the draw) */
  if (!smac_scene_valid(s)) {
    smac_log(SMAC_LOG_ERROR, "render/soft",
             "invalid scene (%u quads) 2014 refusing to draw", s->nquads);
    return -1;
  }
  st->clear = s->clear; /* present() clears the whole window with it */
  clear = pack_rgba(&s->clear);
  n = (size_t)st->w * st->h;
  for (size_t i = 0; i < n; i++)
    st->fb[i] = clear;
  for (unsigned i = 0; i < s->nquads; i++)
    fill_rect(st, &s->quads[i]);
  st->tex_dirty = 1;
  return 0;
}

static int soft_draw_rgba(void *v, const uint32_t *px, unsigned w, unsigned h)
{
  struct soft_state *st = v;

  if (!px || w != st->w || h != st->h)
    return -1;
  st->clear = (struct smac_rgba8){0, 0, 0, 255};
  for (size_t i = 0; i < (size_t)w * h; ++i)
    st->fb[i] = px[i] | 0xFFu;
  st->tex_dirty = 1;
  return 0;
}

static int soft_readback(void *v, uint32_t *px, size_t n)
{
  struct soft_state *st = v;
  if (n < (size_t)st->w * st->h)
    return -1;
  memcpy(px, st->fb, (size_t)st->w * st->h * sizeof *px);
  return 0;
}

static int soft_present(void *v)
{
  struct soft_state *st = v;
  if (!st->ren) {
    static unsigned warned;
    if (!warned) {
      smac_log(SMAC_LOG_WARN, "render/soft",
               "headless mode: no SDL renderer, frame not presented");
      warned = 1;
    }
    return 0;
  }
  /* 1:1 at the top-left, never stretched — the GLES2 path draws scene coords
   * 1:1 too, so both backends stay consistent under window resize */
  SDL_Rect dst = { 0, 0, (int)st->w, (int)st->h };
  /* clear the whole target with the scene clear color first (the GLES2 path
   * clears with s->clear too): beyond the 1:1 blit the previous frame would
   * linger as undefined content after a window resize */
  SDL_SetRenderDrawColor(st->ren, st->clear.r, st->clear.g,
                           st->clear.b, st->clear.a);
  if (SDL_RenderClear(st->ren) != 0 ||
      (st->tex_dirty && SDL_UpdateTexture(st->tex, NULL, st->fb,
                        (int)(st->w * sizeof(uint32_t))) != 0) ||
      SDL_RenderCopy(st->ren, st->tex, NULL, &dst) != 0) {
    smac_log(SMAC_LOG_ERROR, "render/soft", "present: %s", SDL_GetError());
    return -1;
  }
  st->tex_dirty = 0;
  SDL_RenderPresent(st->ren);
  return 0;
}

static int soft_present_cached(void *v)
{
  return soft_present(v);
}

static int soft_resize(void *v, unsigned w, unsigned h)
{
  struct soft_state *st = v;
  if (w == 0 || h == 0 || w > (unsigned)INT_MAX / 4u ||
      h > (unsigned)INT_MAX || h > SIZE_MAX / 4u / w)
    return -1;
  if (w == st->w && h == st->h)
    return 0;

  uint32_t *new_fb = calloc((size_t)w * h, sizeof *new_fb);
  if (!new_fb)
    return -1;
  SDL_Texture *new_tex = NULL;
  if (st->ren) {
    new_tex = SDL_CreateTexture(st->ren, SDL_PIXELFORMAT_RGBA8888,
                                SDL_TEXTUREACCESS_STREAMING, (int)w, (int)h);
    if (!new_tex) {
      free(new_fb);
      return -1;
    }
  }
  if (st->tex)
    SDL_DestroyTexture(st->tex);
  free(st->fb);
  st->fb = new_fb;
  st->tex = new_tex;
  st->w = w;
  st->h = h;
  if (st->ren)
    (void)SDL_RenderSetViewport(st->ren, NULL);
  st->tex_dirty = 1;
  return 0;
}

static int soft_vsync_active(const void *v)
{
  return ((const struct soft_state *)v)->vsync_active;
}

static void soft_destroy(void *v)
{
  struct soft_state *st = v;
  if (!st)
    return;
  if (st->tex)
    SDL_DestroyTexture(st->tex);
  if (st->ren)
    SDL_DestroyRenderer(st->ren);
  free(st->fb);
  free(st);
}

const struct smac_backend_ops smac_soft_ops = {
  "soft", soft_draw, soft_draw_rgba, soft_readback, soft_present, soft_destroy,
  soft_resize, soft_present_cached, soft_vsync_active
};

void *smac_soft_create(void *sdl_window, unsigned w, unsigned h, int vsync)
{
  struct soft_state *st = calloc(1, sizeof *st);
  if (!st)
    return NULL;
  st->w = w;
  st->h = h;
  if (w == 0 || h == 0 || (size_t)h > SIZE_MAX / w / sizeof *st->fb) {
    free(st);
    return NULL;
  }
  st->fb = calloc((size_t)w * h, sizeof *st->fb);
  if (!st->fb) {
    free(st);
    return NULL;
  }
  if (sdl_window) {
    /* windowed present init failure is fatal for the backend — never
     * swallow a dead output path (soft_present would "succeed" silently) */
    st->ren = SDL_CreateRenderer((SDL_Window *)sdl_window, -1,
                                 SDL_RENDERER_SOFTWARE |
                                     (vsync ? SDL_RENDERER_PRESENTVSYNC
                                            : 0u));
    if (!st->ren) {
      smac_log(SMAC_LOG_ERROR, "render/soft", "SDL_CreateRenderer: %s",
               SDL_GetError());
      free(st->fb);
      free(st);
      return NULL;
    }
    st->tex = SDL_CreateTexture(
        st->ren, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_STREAMING,
        (int)w, (int)h);
    if (!st->tex) {
      smac_log(SMAC_LOG_ERROR, "render/soft", "SDL_CreateTexture: %s",
               SDL_GetError());
      SDL_DestroyRenderer(st->ren);
      free(st->fb);
      free(st);
      return NULL;
    }
    SDL_RendererInfo info;
    const char *driver = SDL_GetCurrentVideoDriver();
    if (vsync && SDL_GetRendererInfo(st->ren, &info) == 0 &&
        (info.flags & SDL_RENDERER_PRESENTVSYNC) && driver &&
        SDL_strcmp(driver, "dummy") != 0 && SDL_strcmp(driver, "offscreen") != 0)
      st->vsync_active = 1;
  }
  st->tex_dirty = 1;
  return st;
}
