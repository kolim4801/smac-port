/* SPDX-License-Identifier: GPL-3.0-or-later */
/* render internal: backend vtable shared by gles2.c and soft.c. Not installed,
 * not part of the public scene API. */
#ifndef SMAC_RENDER_BACKEND_H
#define SMAC_RENDER_BACKEND_H

#include <stddef.h>
#include <stdint.h>

#include "render/render.h"

struct smac_backend_ops {
  const char *name;
  int (*draw)(void *state, const struct smac_scene *s);
  int (*draw_rgba)(void *state, const uint32_t *px, unsigned w, unsigned h);
  int (*draw_rgba_rect)(void *state, const uint32_t *px, unsigned w, unsigned h,
                        unsigned rx, unsigned ry, unsigned rw, unsigned rh);
  int (*draw_video)(void *state, const uint32_t *src_px, unsigned src_w,
                    unsigned src_h, int dx, int dy, unsigned dw, unsigned dh,
                    const uint32_t *bar_px, unsigned bar_h);
  int (*readback)(void *state, uint32_t *px, size_t n);
  int (*present)(void *state);
  void (*destroy)(void *state);
  int (*resize)(void *state, unsigned w, unsigned h);
  int (*present_cached)(void *state);
int (*vsync_active)(const void *state);
int (*draw_rgba_rects)(void *state, const uint32_t *px, unsigned w, unsigned h,
                       const struct smac_rect *rects, size_t count);
int (*draw_video_rgba32)(void *state, const uint8_t *src_rgba32,
                         unsigned src_w, unsigned src_h, int dx, int dy,
                         unsigned dw, unsigned dh, const uint32_t *bar_px,
                         unsigned bar_h, int linear_filter);
int (*set_shader_mode)(void *state, uint8_t mode);
int (*draw_rgba_zoom)(void *state, const uint32_t *px, unsigned w, unsigned h,
                      unsigned map_h, float zoom_scale, float anchor_x,
                      float anchor_y);
};

/* Both return NULL on failure (reason logged). soft_create tolerates
 * sdl_window == NULL (headless/CI mode: rasterize + readback only). */
void *smac_gles2_create(void *sdl_window, unsigned w, unsigned h, int vsync);
void *smac_soft_create(void *sdl_window, unsigned w, unsigned h, int vsync);

extern const struct smac_backend_ops smac_gles2_ops;
extern const struct smac_backend_ops smac_soft_ops;

#endif
