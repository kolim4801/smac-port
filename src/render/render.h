/* SPDX-License-Identifier: GPL-3.0-or-later */
/* render: backend-neutral scene API (SDL-free) with two first-class present
 * paths (MASTER-PLAN §3): GLES2 (SDL_Renderer forced to "opengles2") and the
 * in-engine software rasterizer. AUTO prefers GLES2 and falls back to soft. */
#ifndef SMAC_RENDER_H
#define SMAC_RENDER_H

#include <stddef.h>
#include <stdint.h>

/* Module id as listed in MASTER-PLAN.md §3 / smac_components(). */
const char *smac_render_component(void);

/* ---- scene (SDL-free): what to draw, engine pixel format 0xRRGGBBAA ----- */

struct smac_rgba8 {
  uint8_t r, g, b, a;
};

struct smac_quad {
  int x, y;
  unsigned w, h;
  struct smac_rgba8 c;
};

#define SMAC_SCENE_MAX_QUADS 64
struct smac_scene {
  unsigned w, h;
  struct smac_rgba8 clear;
  unsigned nquads;
  struct smac_quad quads[SMAC_SCENE_MAX_QUADS];
};

/* Deterministic L0 test pattern: dark clear border, 8 75%-amplitude color
 * bars, a 16-step gray ramp and a red center marker. Pure integer math, no
 * allocation — identical bits on every target and present path. Geometry:
 * quads paint in list order (later overwrites earlier), edges exclusive. */

/* 1 iff every quad fits the int target space (0 <= x, x+w <= INT_MAX, same
 * for y/h) — both present paths refuse invalid scenes identically. */
int smac_scene_valid(const struct smac_scene *s);
void smac_scene_test_pattern(struct smac_scene *s, unsigned w, unsigned h);

/* ---- renderer: the two present paths -------------------------------------- */

enum smac_render_path {
  SMAC_RENDER_GLES2, /* Mali-G31/Panfrost on VIM1S, Mesa/llvmpipe headless */
  SMAC_RENDER_SOFT,  /* in-engine software rasterizer                     */
  SMAC_RENDER_AUTO   /* GLES2 first, soft fallback — never the reverse    */
};

struct smac_rect { unsigned x, y, w, h; };

struct smac_renderer;

/* sdl_window is an opaque SDL_Window* (void* keeps this header SDL-free).
 * soft also accepts NULL (headless rasterize + readback, no present).
 * vsync requests SDL_RENDERER_PRESENTVSYNC on the present path; drivers
 * without vsync ignore it and the platform loop self-paces instead. */
struct smac_renderer *smac_renderer_create(enum smac_render_path path,
                                           void *sdl_window, unsigned w,
                                           unsigned h, int vsync);
void smac_renderer_destroy(struct smac_renderer *r);

int smac_renderer_draw(struct smac_renderer *r, const struct smac_scene *s);
/* Blit a caller-owned w*h 0xRRGGBBAA framebuffer 1:1 onto the render target.
 * Treats the blitted framebuffer as opaque: both soft and gles2 normalize
 * alpha to 0xFF so readback is identical even on window framebuffers without
 * alpha storage.
 * Rejects NULL r/px or mismatched dimensions identically on both paths. */
int smac_renderer_draw_rgba(struct smac_renderer *r, const uint32_t *px,
                            unsigned w, unsigned h);
int smac_renderer_draw_rgba_rect(struct smac_renderer *r, const uint32_t *px,
                                 unsigned w, unsigned h, unsigned rx, unsigned ry,
                                 unsigned rw, unsigned rh);
int smac_renderer_draw_video(struct smac_renderer *r, const uint32_t *src_px,
                             unsigned src_w, unsigned src_h, int dx, int dy,
                             unsigned dw, unsigned dh, const uint32_t *bar_px,
                             unsigned bar_h);
int smac_renderer_draw_rgba_rects(struct smac_renderer *r, const uint32_t *px,
                                  unsigned w, unsigned h,
                                  const struct smac_rect *rects, size_t count);
int smac_renderer_draw_video_rgba32(struct smac_renderer *r,
                                    const uint8_t *src_rgba32,
                                    unsigned src_w, unsigned src_h, int dx, int dy,
                                    unsigned dw, unsigned dh, const uint32_t *bar_px,
                                    unsigned bar_h, int linear_filter);
int smac_renderer_set_shader_mode(struct smac_renderer *r, uint8_t mode);
int smac_renderer_draw_rgba_zoom(struct smac_renderer *r, const uint32_t *px,
                                 unsigned w, unsigned h, unsigned map_h,
                                 float zoom_scale, float anchor_x, float anchor_y);
/* Read the current frame back as w*h 0xRRGGBBAA pixels; n must be >= w*h. */
int smac_renderer_readback(struct smac_renderer *r, uint32_t *px, size_t n);
int smac_renderer_present(struct smac_renderer *r);
int smac_renderer_resize(struct smac_renderer *r, unsigned w, unsigned h);
int smac_renderer_present_cached(struct smac_renderer *r);
int smac_renderer_vsync_active(const struct smac_renderer *r);
const char *smac_renderer_name(const struct smac_renderer *r);

#endif
