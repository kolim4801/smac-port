/* SPDX-License-Identifier: GPL-3.0-or-later */
/* L0-3 gate (MASTER-PLAN §8): the deterministic test-pattern scene must
 * render via BOTH present paths — GLES2 (SDL opengles2 driver, real EGL
 * context through the offscreen video driver) and the in-engine software
 * rasterizer — at 640x480 and 800x600. Expected colors/geometry are
 * re-derived here on purpose: the test is the spec, not an echo of scene.c.
 * Bit-exactness is enforced twice: every probe byte must match AND the full
 * GLES2/AUTO frames must equal the software reference frame. Part 1 needs
 * no SDL video at all (pure software path). Run under SDL_VIDEODRIVER=offscreen. */
#include <SDL.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "render/render.h"

#define CHECK(cond) do { if (!(cond)) { \
  fprintf(stderr, "FAIL %s:%d [%s]: %s\n", __FILE__, __LINE__, g_ctx, #cond); \
  return 1; } } while (0)

static const char *g_ctx = "init";

/* 75%-amplitude bar order (spec: classic 8-bar, black last, clear border is
 * 26,26,30 so black stays distinguishable). */
static const unsigned char k_bars[8][3] = {
  { 191, 191, 191 }, { 191, 191, 0 }, { 0, 191, 191 }, { 0, 191, 0 },
  { 191, 0, 191 },   { 191, 0, 0 },   { 0, 0, 191 },   { 0, 0, 0 },
};

static int probe_is(const uint32_t *fb, unsigned w, unsigned x, unsigned y,
                    unsigned r, unsigned g, unsigned b)
{
  uint32_t p = fb[(size_t)y * w + x];
  return (p >> 24) == (uint32_t)r && ((p >> 16) & 0xff) == (uint32_t)g &&
         ((p >> 8) & 0xff) == (uint32_t)b && (p & 0xff) == 255;
}

static int check_pattern(const uint32_t *fb, unsigned w, unsigned h)
{
  const unsigned m = 8, iw = w - 2 * m, ih = h - 2 * m;
  const unsigned bh = ih / 2, ty = m + ih / 2, rh = ih - ih / 2;

  /* clear border on all four corners */
  CHECK(probe_is(fb, w, 2, 2, 26, 26, 30));
  CHECK(probe_is(fb, w, w - 3, 2, 26, 26, 30));
  CHECK(probe_is(fb, w, 2, h - 3, 26, 26, 30));
  CHECK(probe_is(fb, w, w - 3, h - 3, 26, 26, 30));

  /* 8 bars, centers of the top half band */
  for (unsigned i = 0; i < 8; i++) {
    unsigned x = m + (2 * i + 1) * iw / 16, y = m + bh / 2;
    CHECK(probe_is(fb, w, x, y, k_bars[i][0], k_bars[i][1], k_bars[i][2]));
  }

  /* 16-step gray ramp (0,17,...,255), bottom half, step centers */
  static const unsigned jx[] = { 0, 7, 15 };
  for (unsigned k = 0; k < 3; k++) {
    unsigned j = jx[k];
    unsigned x = w / 2, y = ty + (2 * j + 1) * rh / 32;
    unsigned g = j * 255u / 15u;
    CHECK(probe_is(fb, w, x, y, g, g, g));
  }

  /* red 8x8 center marker */
  CHECK(probe_is(fb, w, w / 2, h / 2, 255, 0, 0));
  return 0;
}

int main(void)
{
  static const struct {
    unsigned w, h;
  } k_res[] = { { 640, 480 }, { 800, 600 } };
  const size_t nres = sizeof k_res / sizeof k_res[0];
  const size_t maxpx = 800u * 600u;

  uint32_t *fb = malloc(maxpx * sizeof *fb);
  uint32_t *fb2 = malloc(maxpx * sizeof *fb2);
  uint32_t *ref = malloc(maxpx * sizeof *ref);
  CHECK(fb && fb2 && ref);

  /* --- part 1: pure software path, no SDL video --- */
  for (size_t r = 0; r < nres; r++) {
    unsigned w = k_res[r].w, h = k_res[r].h;
    g_ctx = "scene";
    struct smac_scene s;
    smac_scene_test_pattern(&s, w, h);
    CHECK(s.w == w && s.h == h && s.nquads == 25);
    struct smac_scene s2;
    smac_scene_test_pattern(&s2, w, h);
    /* compare the used prefix only — quad slots beyond nquads stay
     * uninitialized by design (builder writes, never reads them) */
    size_t used = offsetof(struct smac_scene, quads) +
                  s.nquads * sizeof s.quads[0];
    CHECK(memcmp(&s, &s2, used) == 0); /* deterministic build */

    g_ctx = "soft headless";
    struct smac_renderer *ren =
        smac_renderer_create(SMAC_RENDER_SOFT, NULL, w, h, 0);
    CHECK(ren && strcmp(smac_renderer_name(ren), "soft") == 0);
    CHECK(smac_renderer_draw(ren, &s) == 0);
    CHECK(smac_renderer_readback(ren, fb, maxpx) == 0);
    CHECK(smac_renderer_present(ren) == 0); /* headless: no-op, not error */
    CHECK(smac_renderer_draw(ren, &s) == 0); /* redraw -> identical bits */
    CHECK(smac_renderer_readback(ren, fb2, maxpx) == 0);
    CHECK(memcmp(fb, fb2, (size_t)w * h * sizeof *fb) == 0);
    g_ctx = "soft headless pattern";
    CHECK(check_pattern(fb, w, h) == 0);
    smac_renderer_destroy(ren);
  }

  /* --- part 2: both paths through SDL (offscreen gives GLES2 real EGL) --- */
  CHECK(SDL_Init(SDL_INIT_VIDEO) == 0);
  static const enum smac_render_path paths[] = {
    SMAC_RENDER_GLES2, SMAC_RENDER_SOFT, SMAC_RENDER_AUTO
  };
  static const char *want_name[] = { "gles2", "soft", "gles2" };
  for (size_t r = 0; r < nres; r++) {
    unsigned w = k_res[r].w, h = k_res[r].h;

    /* reference frame: software path through a real SDL window */
    g_ctx = "soft windowed reference";
    SDL_Window *win = SDL_CreateWindow(
        "smacport-testpattern", 0, 0, (int)w, (int)h, SDL_WINDOW_HIDDEN);
    CHECK(win != NULL);
    struct smac_renderer *sren =
        smac_renderer_create(SMAC_RENDER_SOFT, win, w, h, 0);
    CHECK(sren != NULL);
    struct smac_scene s;
    smac_scene_test_pattern(&s, w, h);
    CHECK(smac_renderer_draw(sren, &s) == 0);
    CHECK(smac_renderer_readback(sren, ref, maxpx) == 0);
    CHECK(check_pattern(ref, w, h) == 0);
    smac_renderer_destroy(sren);
    SDL_DestroyWindow(win);

    for (size_t p = 0; p < 3; p++) {
      char ctx[32];
      snprintf(ctx, sizeof ctx, "%s %ux%u", want_name[p], w, h);
      g_ctx = ctx;

      SDL_Window *w2 = SDL_CreateWindow(
          "smacport-testpattern", 0, 0, (int)w, (int)h,
          SDL_WINDOW_HIDDEN | SDL_WINDOW_OPENGL);
      CHECK(w2 != NULL);
      struct smac_renderer *ren =
          smac_renderer_create(paths[p], w2, w, h, 0);
      CHECK(ren != NULL);
      CHECK(strcmp(smac_renderer_name(ren), want_name[p]) == 0);
      smac_scene_test_pattern(&s, w, h);
      CHECK(smac_renderer_draw(ren, &s) == 0);
      CHECK(smac_renderer_readback(ren, fb, maxpx) == 0);
      CHECK(check_pattern(fb, w, h) == 0);
      /* cross-path bit-exactness: every pixel equals the soft reference */
      CHECK(memcmp(fb, ref, (size_t)w * h * sizeof *fb) == 0);
      CHECK(smac_renderer_present(ren) == 0);
      smac_renderer_destroy(ren);
      SDL_DestroyWindow(w2);
    }
  }
  SDL_Quit();

  free(fb);
  free(fb2);
  free(ref);
  puts("test_render OK");
  return 0;
}
