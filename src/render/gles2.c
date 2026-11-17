/* SPDX-License-Identifier: GPL-3.0-or-later */
/* GLES2 present path: SDL_Renderer explicitly forced to the "opengles2"
 * driver (Mali-G31/Panfrost on VIM1S, Mesa/llvmpipe headless via the
 * offscreen video driver). SDL recreates the window with an OpenGL flag as
 * needed, so platform windows stay driver-agnostic. */
#include "render/backend.h"

#include <SDL.h>
#include <stdlib.h>

#include "core/log.h"

struct gles2_state {
  unsigned w, h;
  SDL_Renderer *ren;
};

static int gles2_driver_index(void)
{
  int n = SDL_GetNumRenderDrivers();
  for (int i = 0; i < n; i++) {
    SDL_RendererInfo info;
    if (SDL_GetRenderDriverInfo(i, &info) == 0 && info.name != NULL &&
        SDL_strcasecmp(info.name, "opengles2") == 0)
      return i;
  }
  return -1;
}

static int gles2_draw(void *v, const struct smac_scene *s)
{
  struct gles2_state *st = v;
  if (s->w != st->w || s->h != st->h) {
    smac_log(SMAC_LOG_ERROR, "render/gles2",
             "scene %ux%u does not match target %ux%u", s->w, s->h, st->w,
             st->h);
    return -1;
  }
  /* total API: refuse invalid scenes identically on both paths (quad
   * budget + int-range geometry — unsigned wrap would corrupt the draw) */
  if (!smac_scene_valid(s)) {
    smac_log(SMAC_LOG_ERROR, "render/gles2",
             "invalid scene (%u quads) 2014 refusing to draw", s->nquads);
    return -1;
  }
  SDL_SetRenderDrawBlendMode(st->ren, SDL_BLENDMODE_NONE);
  if (SDL_SetRenderDrawColor(st->ren, s->clear.r, s->clear.g, s->clear.b,
                             s->clear.a) != 0 ||
      SDL_RenderClear(st->ren) != 0) {
    smac_log(SMAC_LOG_ERROR, "render/gles2", "clear: %s", SDL_GetError());
    return -1;
  }
  for (unsigned i = 0; i < s->nquads; i++) {
    const struct smac_quad *q = &s->quads[i];
    SDL_Rect r = { q->x, q->y, (int)q->w, (int)q->h };
    if (SDL_SetRenderDrawColor(st->ren, q->c.r, q->c.g, q->c.b, q->c.a) != 0 ||
        SDL_RenderFillRect(st->ren, &r) != 0) {
      smac_log(SMAC_LOG_ERROR, "render/gles2", "fill quad %u: %s", i,
               SDL_GetError());
      return -1;
    }
  }
  return 0;
}

static int gles2_readback(void *v, uint32_t *px, size_t n)
{
  struct gles2_state *st = v;
  if (n < (size_t)st->w * st->h)
    return -1;
  SDL_Rect rect = { 0, 0, (int)st->w, (int)st->h };
  if (SDL_RenderReadPixels(st->ren, &rect, SDL_PIXELFORMAT_RGBA8888, px,
                           (int)(st->w * sizeof(uint32_t))) != 0) {
    smac_log(SMAC_LOG_ERROR, "render/gles2", "SDL_RenderReadPixels: %s",
             SDL_GetError());
    return -1;
  }
  return 0;
}

static int gles2_present(void *v)
{
  SDL_RenderPresent(((struct gles2_state *)v)->ren);
  return 0;
}

static void gles2_destroy(void *v)
{
  struct gles2_state *st = v;
  if (!st)
    return;
  if (st->ren)
    SDL_DestroyRenderer(st->ren);
  free(st);
}

const struct smac_backend_ops smac_gles2_ops = {
  "gles2", gles2_draw, gles2_readback, gles2_present, gles2_destroy
};

void *smac_gles2_create(void *sdl_window, unsigned w, unsigned h, int vsync)
{
  struct gles2_state *st;
  SDL_Renderer *ren;
  int idx;

  if (!sdl_window)
    return NULL;
  idx = gles2_driver_index();
  if (idx < 0) {
    smac_log(SMAC_LOG_WARN, "render/gles2",
             "SDL build has no opengles2 render driver");
    return NULL;
  }
  /* [video] vsync reaches the present path here (driver may ignore it) */
  ren = SDL_CreateRenderer((SDL_Window *)sdl_window, idx,
                           vsync ? SDL_RENDERER_PRESENTVSYNC : 0);
  if (!ren) {
    smac_log(SMAC_LOG_WARN, "render/gles2",
             "opengles2 renderer unavailable: %s", SDL_GetError());
    return NULL;
  }
  st = calloc(1, sizeof *st);
  if (!st) {
    SDL_DestroyRenderer(ren);
    return NULL;
  }
  st->w = w;
  st->h = h;
  st->ren = ren;
  return st;
}
