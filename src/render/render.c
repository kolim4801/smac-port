/* SPDX-License-Identifier: GPL-3.0-or-later */
/* render (L0-3): scene API host + backend dispatch. AUTO tries GLES2 first
 * (GPU targets) and falls back to the software rasterizer — never the other
 * way round (software is not the default on GPU-equipped targets). */
#include "render/render.h"

#include <stdlib.h>

#include "core/log.h"
#include "render/backend.h"

const char *smac_render_component(void)
{
  return "render";
}

struct smac_renderer {
  const struct smac_backend_ops *ops;
  void *state;
};

struct smac_renderer *smac_renderer_create(enum smac_render_path path,
                                           void *sdl_window, unsigned w,
                                           unsigned h, int vsync)
{
  struct smac_renderer *r = calloc(1, sizeof *r);
  if (!r)
    return NULL;

  if (path == SMAC_RENDER_GLES2 || path == SMAC_RENDER_AUTO) {
    r->state = smac_gles2_create(sdl_window, w, h, vsync);
    if (r->state) {
      r->ops = &smac_gles2_ops;
    } else if (path == SMAC_RENDER_GLES2) {
      free(r);
      return NULL;
    }
  }
  if (!r->ops) { /* SOFT, or AUTO after a GLES2 miss */
    r->state = smac_soft_create(sdl_window, w, h, vsync);
    if (!r->state) {
      free(r);
      return NULL;
    }
    r->ops = &smac_soft_ops;
    if (path == SMAC_RENDER_AUTO)
      smac_log(SMAC_LOG_WARN, "render",
               "auto: falling back to software rasterizer");
  }
  return r;
}

void smac_renderer_destroy(struct smac_renderer *r)
{
  if (!r)
    return;
  r->ops->destroy(r->state);
  free(r);
}

int smac_renderer_draw(struct smac_renderer *r, const struct smac_scene *s)
{
  return r->ops->draw(r->state, s);
}

int smac_renderer_draw_rgba(struct smac_renderer *r, const uint32_t *px,
                            unsigned w, unsigned h)
{
  if (!r || !px || !r->ops || !r->ops->draw_rgba)
    return -1;
  return r->ops->draw_rgba(r->state, px, w, h);
}

int smac_renderer_draw_rgba_rect(struct smac_renderer *r, const uint32_t *px,
                                 unsigned w, unsigned h, unsigned rx, unsigned ry,
                                 unsigned rw, unsigned rh)
{
  if (!r || !px || !r->ops || !r->ops->draw_rgba_rect)
    return -1;
  return r->ops->draw_rgba_rect(r->state, px, w, h, rx, ry, rw, rh);
}

int smac_renderer_draw_video(struct smac_renderer *r, const uint32_t *src_px,
                             unsigned src_w, unsigned src_h, int dx, int dy,
                             unsigned dw, unsigned dh, const uint32_t *bar_px,
                             unsigned bar_h)
{
  if (!r || !src_px || (bar_h && !bar_px) || !r->ops || !r->ops->draw_video)
    return -1;
  return r->ops->draw_video(r->state, src_px, src_w, src_h, dx, dy, dw, dh,
                            bar_px, bar_h);
}

int smac_renderer_draw_rgba_rects(struct smac_renderer *r, const uint32_t *px,
                                  unsigned w, unsigned h,
                                  const struct smac_rect *rects, size_t count)
{
  if (!r || !px || !rects || !count || count > 8 || !r->ops ||
      !r->ops->draw_rgba_rects)
    return -1;
  return r->ops->draw_rgba_rects(r->state, px, w, h, rects, count);
}

int smac_renderer_draw_video_rgba32(struct smac_renderer *r,
                                    const uint8_t *src_rgba32,
                                    unsigned src_w, unsigned src_h, int dx, int dy,
                                    unsigned dw, unsigned dh, const uint32_t *bar_px,
                                    unsigned bar_h, int linear_filter)
{
  if (!r || !src_rgba32 || (bar_h && !bar_px) || !r->ops ||
      !r->ops->draw_video_rgba32)
    return -1;
  return r->ops->draw_video_rgba32(r->state, src_rgba32, src_w, src_h, dx, dy,
                                   dw, dh, bar_px, bar_h, linear_filter);
}

int smac_renderer_set_shader_mode(struct smac_renderer *r, uint8_t mode)
{
  if (!r || mode > 2 || !r->ops || !r->ops->set_shader_mode)
    return -1;
  return r->ops->set_shader_mode(r->state, mode);
}

int smac_renderer_draw_rgba_zoom(struct smac_renderer *r, const uint32_t *px,
                                 unsigned w, unsigned h, unsigned map_h,
                                 float zoom_scale, float anchor_x, float anchor_y)
{
  if (!r || !r->ops || !r->ops->draw_rgba_zoom)
    return -1;
  return r->ops->draw_rgba_zoom(r->state, px, w, h, map_h, zoom_scale,
                                anchor_x, anchor_y);
}

int smac_renderer_readback(struct smac_renderer *r, uint32_t *px, size_t n)
{
  return r->ops->readback(r->state, px, n);
}

int smac_renderer_present(struct smac_renderer *r)
{
  return r->ops->present(r->state);
}

int smac_renderer_resize(struct smac_renderer *r, unsigned w, unsigned h)
{
  if (!r || !r->ops || !r->ops->resize)
    return -1;
  return r->ops->resize(r->state, w, h);
}

int smac_renderer_present_cached(struct smac_renderer *r)
{
  if (!r || !r->ops || !r->ops->present_cached)
    return -1;
  return r->ops->present_cached(r->state);
}

int smac_renderer_vsync_active(const struct smac_renderer *r)
{
  if (!r || !r->ops || !r->ops->vsync_active)
    return 0;
  return r->ops->vsync_active(r->state);
}

const char *smac_renderer_name(const struct smac_renderer *r)
{
  return r->ops->name;
}
