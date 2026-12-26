/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Software present path: rasterizes clear + quads into an engine-owned
 * RGBA frame and presents it via the SDL software renderer when windowed
 * (headless/NULL window = rasterize + readback only, present is a no-op). */
#include "render/backend.h"

#include <SDL.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "core/log.h"

struct soft_state {
  unsigned w, h;
  uint32_t *fb;
  uint8_t shader_mode;
  uint32_t *raw_fb;
  size_t raw_cap;
  struct smac_rgba8 clear; /* scene clear: window background beyond the blit */
  SDL_Renderer *ren;
  SDL_Texture *tex;
  SDL_Rect dirty_rect;
  int has_dirty_rect;
  int dirty_full;
  int tex_dirty;
  int vsync_active;
};

static const uint8_t s1_lut[256] = {
    0,   0,   1,   2,   3,   4,   5,   6,   7,   8,   9,   9,  10,  11,  12,  13,
   14,  15,  16,  17,  18,  18,  19,  20,  21,  22,  23,  24,  25,  26,  27,  27,
   28,  29,  30,  31,  32,  33,  34,  35,  36,  36,  37,  38,  39,  40,  41,  42,
   43,  44,  45,  45,  46,  47,  48,  49,  50,  51,  52,  53,  54,  54,  55,  56,
   57,  58,  59,  60,  61,  62,  63,  63,  64,  65,  66,  67,  68,  69,  70,  71,
   72,  72,  73,  74,  75,  76,  77,  78,  79,  80,  81,  81,  82,  83,  84,  85,
   86,  87,  88,  89,  90,  90,  91,  92,  93,  94,  95,  96,  97,  98,  99,  99,
  100, 101, 102, 103, 104, 105, 106, 107, 108, 108, 109, 110, 111, 112, 113, 114,
  140, 141, 142, 143, 144, 145, 146, 147, 147, 148, 149, 150, 151, 152, 153, 154,
  155, 156, 156, 157, 158, 159, 160, 161, 162, 163, 164, 165, 165, 166, 167, 168,
  169, 170, 171, 172, 173, 174, 174, 175, 176, 177, 178, 179, 180, 181, 182, 183,
  183, 184, 185, 186, 187, 188, 189, 190, 191, 192, 192, 193, 194, 195, 196, 197,
  198, 199, 200, 201, 201, 202, 203, 204, 205, 206, 207, 208, 209, 210, 210, 211,
  212, 213, 214, 215, 216, 217, 218, 219, 219, 220, 221, 222, 223, 224, 225, 226,
  227, 228, 228, 229, 230, 231, 232, 233, 234, 235, 236, 237, 237, 238, 239, 240,
  241, 242, 243, 244, 245, 246, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255,
};

static uint32_t apply_soft_shader_px(uint32_t px, unsigned x, unsigned y,
                                     uint8_t mode)
{
  unsigned r = px >> 24, g = (px >> 16) & 255u, b = (px >> 8) & 255u;
  if (mode == 1) {
    r = s1_lut[r]; g = s1_lut[g]; b = s1_lut[b];
  } else if (mode == 2) {
    unsigned scale = (y & 1u) ? 199u : (x % 3u == 0u ? 240u : 255u);
    unsigned p = r * scale + 128u;
    r = (p + (p >> 8)) >> 8;
    p = g * scale + 128u;
    g = (p + (p >> 8)) >> 8;
    p = b * scale + 128u;
    b = (p + (p >> 8)) >> 8;
  }
  return (uint32_t)r << 24 | (uint32_t)g << 16 | (uint32_t)b << 8 | 0xFFu;
}

static int ensure_raw_fb(struct soft_state *st)
{
  size_t n = (size_t)st->w * st->h;
  if (st->raw_cap < n) {
    uint32_t *p = realloc(st->raw_fb, n * sizeof *p);
    if (!p)
      return -1;
    st->raw_fb = p;
    st->raw_cap = n;
  }
  return 0;
}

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
  st->dirty_full = 1;
  st->has_dirty_rect = 0;
  return 0;
}

static int soft_draw_rgba(void *v, const uint32_t *px, unsigned w, unsigned h)
{
  struct soft_state *st = v;

  if (!px || w != st->w || h != st->h)
    return -1;
  st->clear = (struct smac_rgba8){0, 0, 0, 255};
  for (unsigned y = 0; y < h; y++)
    for (unsigned x = 0; x < w; x++) {
      size_t i = (size_t)y * w + x;
      if (st->raw_fb) st->raw_fb[i] = px[i] | 0xFFu;
      st->fb[i] = apply_soft_shader_px(px[i], x, y, st->shader_mode);
    }
  st->tex_dirty = 1;
  st->dirty_full = 1;
  st->has_dirty_rect = 0;
  return 0;
}

static int soft_draw_rgba_rect(void *v, const uint32_t *px, unsigned w,
                               unsigned h, unsigned rx, unsigned ry,
                               unsigned rw, unsigned rh)
{
  struct soft_state *st = v;
  if (!px || w != st->w || h != st->h || !rw || !rh || rx >= w || ry >= h ||
      rw > w - rx || rh > h - ry || w > (unsigned)INT_MAX / 4u ||
      h > (unsigned)INT_MAX || h > SIZE_MAX / 4u / w)
    return -1;
  for (unsigned y = ry; y < ry + rh; y++)
    for (unsigned x = rx; x < rx + rw; x++) {
      size_t i = (size_t)y * w + x;
      if (st->raw_fb) st->raw_fb[i] = px[i] | 0xFFu;
      st->fb[i] = apply_soft_shader_px(px[i], x, y, st->shader_mode);
    }
  if (!st->dirty_full) {
    SDL_Rect rect = { (int)rx, (int)ry, (int)rw, (int)rh };
    if (st->has_dirty_rect) {
      SDL_Rect combined;
      SDL_UnionRect(&st->dirty_rect, &rect, &combined);
      st->dirty_rect = combined;
    } else {
      st->dirty_rect = rect;
      st->has_dirty_rect = 1;
    }
  }
  st->tex_dirty = 1;
  return 0;
}

static int soft_draw_video(void *v, const uint32_t *src_px, unsigned src_w,
                           unsigned src_h, int dx, int dy, unsigned dw,
                           unsigned dh, const uint32_t *bar_px, unsigned bar_h)
{
  struct soft_state *st = v;
  if (!src_px || !src_w || !src_h || !dw || !dh ||
      src_w > (unsigned)INT_MAX / 4u || src_h > (unsigned)INT_MAX ||
      src_h > SIZE_MAX / 4u / src_w || dw > (unsigned)INT_MAX ||
      dh > (unsigned)INT_MAX || (bar_h && (!bar_px || bar_h > st->h)))
    return -1;
  for (unsigned y = 0; y < st->h; y++)
    for (unsigned x = 0; x < st->w; x++)
      st->fb[(size_t)y * st->w + x] =
          apply_soft_shader_px(0x04070BFFu, x, y, st->shader_mode);
  st->clear = st->shader_mode == 1u ?
      (struct smac_rgba8){ s1_lut[4], s1_lut[7], s1_lut[11], 255 } :
      (struct smac_rgba8){ 4, 7, 11, 255 };
  int64_t x0 = dx > 0 ? dx : 0, y0 = dy > 0 ? dy : 0;
  int64_t x1 = (int64_t)dx + dw, y1 = (int64_t)dy + dh;
  if (x1 > st->w)
    x1 = st->w;
  if (y1 > st->h)
    y1 = st->h;
  for (int64_t y = y0; y < y1; y++) {
    unsigned sy = (unsigned)((uint64_t)(y - dy) * src_h / dh);
    for (int64_t x = x0; x < x1; x++) {
      unsigned sx = (unsigned)((uint64_t)(x - dx) * src_w / dw);
      st->fb[(size_t)y * st->w + (size_t)x] =
          apply_soft_shader_px(src_px[(size_t)sy * src_w + sx] | 0xFFu,
                               (unsigned)x, (unsigned)y, st->shader_mode);
    }
  }
  for (unsigned y = 0; y < bar_h; y++)
    for (unsigned x = 0; x < st->w; x++) {
      unsigned dst_y = st->h - bar_h + y;
      st->fb[(size_t)dst_y * st->w + x] = apply_soft_shader_px(
          bar_px[(size_t)y * st->w + x] | 0xFFu, x, dst_y, st->shader_mode);
    }
  st->tex_dirty = 1;
  st->dirty_full = 1;
  st->has_dirty_rect = 0;
  return 0;
}

static int soft_draw_rgba_rects(void *v, const uint32_t *px, unsigned w,
                                unsigned h, const struct smac_rect *rects,
                                size_t count)
{
  struct soft_state *st = v;
  if (!px || w != st->w || h != st->h || !rects || !count || count > 8 ||
      !w || w > (unsigned)INT_MAX / 4u || h > (unsigned)INT_MAX ||
      h > SIZE_MAX / 4u / w)
    return -1;
  for (size_t i = 0; i < count; i++) {
    unsigned x = rects[i].x, y = rects[i].y;
    unsigned rw = rects[i].w, rh = rects[i].h;
    if (!rw || !rh || x >= w || y >= h || rw > w - x || rh > h - y)
      return -1;
  }
  for (size_t i = 0; i < count; i++)
    (void)soft_draw_rgba_rect(v, px, w, h, rects[i].x, rects[i].y,
                              rects[i].w, rects[i].h);
  return 0;
}

static int soft_draw_video_rgba32(void *v, const uint8_t *src, unsigned src_w,
                                  unsigned src_h, int dx, int dy, unsigned dw,
                                  unsigned dh, const uint32_t *bar_px,
                                  unsigned bar_h, int linear_filter)
{
  struct soft_state *st = v;
  (void)linear_filter;
  if (!src || !src_w || !src_h || !dw || !dh ||
      src_w > (unsigned)INT_MAX / 4u || src_h > (unsigned)INT_MAX ||
      src_h > SIZE_MAX / 4u / src_w || dw > (unsigned)INT_MAX ||
      dh > (unsigned)INT_MAX || (bar_h && (!bar_px || bar_h > st->h)))
    return -1;
  for (unsigned y = 0; y < st->h; y++)
    for (unsigned x = 0; x < st->w; x++)
      st->fb[(size_t)y * st->w + x] =
          apply_soft_shader_px(0x04070BFFu, x, y, st->shader_mode);
  st->clear = st->shader_mode == 1u ?
      (struct smac_rgba8){ s1_lut[4], s1_lut[7], s1_lut[11], 255 } :
      (struct smac_rgba8){ 4, 7, 11, 255 };
  int64_t x0 = dx > 0 ? dx : 0, y0 = dy > 0 ? dy : 0;
  int64_t x1 = (int64_t)dx + dw, y1 = (int64_t)dy + dh;
  if (x1 > st->w) x1 = st->w;
  if (y1 > st->h) y1 = st->h;
  for (int64_t y = y0; y < y1; y++) {
    unsigned sy = (unsigned)((uint64_t)(y - dy) * src_h / dh);
    for (int64_t x = x0; x < x1; x++) {
      unsigned sx = (unsigned)((uint64_t)(x - dx) * src_w / dw);
      const uint8_t *p = src + ((size_t)sy * src_w + sx) * 4u;
      uint32_t pixel = (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 |
                       (uint32_t)p[2] << 8 | 0xFFu;
      st->fb[(size_t)y * st->w + (size_t)x] =
          apply_soft_shader_px(pixel, (unsigned)x, (unsigned)y, st->shader_mode);
    }
  }
  for (unsigned y = 0; y < bar_h; y++)
    for (unsigned x = 0; x < st->w; x++) {
      unsigned dst_y = st->h - bar_h + y;
      st->fb[(size_t)dst_y * st->w + x] = apply_soft_shader_px(
          bar_px[(size_t)y * st->w + x], x, dst_y, st->shader_mode);
    }
  st->tex_dirty = 1;
  st->dirty_full = 1;
  st->has_dirty_rect = 0;
  return 0;
}

static int soft_set_shader_mode(void *v, uint8_t mode)
{
  struct soft_state *st = v;
  if (mode > 2) return -1;
  st->shader_mode = mode;
  return 0;
}

static int soft_draw_rgba_zoom(void *v, const uint32_t *px, unsigned w,
                               unsigned h, unsigned map_h, float zoom_scale,
                               float anchor_x, float anchor_y)
{
  struct soft_state *st = v;
  if (w != st->w || h != st->h || !w || !h ||
      w > (unsigned)INT_MAX / 4u || h > (unsigned)INT_MAX ||
      h > SIZE_MAX / 4u / w || map_h > h ||
      !isfinite(zoom_scale) || zoom_scale < 0.0f)
    return -1;
  if (px) {
    if (ensure_raw_fb(st) != 0) return -1;
    for (size_t i = 0; i < (size_t)w * h; i++)
      st->raw_fb[i] = px[i] | 0xFFu;
  } else if (!st->raw_fb) {
    return -1;
  }
  int src_x = 0, src_y = 0, src_w = (int)w, src_h = (int)map_h;
  if (zoom_scale > 1.0001f && map_h) {
    float z = zoom_scale > 3.2f ? 3.2f : zoom_scale;
    float sw = (float)w / z, sh = (float)map_h / z;
    float ax = isfinite(anchor_x) ? anchor_x : 0.0f;
    float ay = isfinite(anchor_y) ? anchor_y : 0.0f;
    ax = fmaxf(0.0f, fminf(ax, (float)w));
    ay = fmaxf(0.0f, fminf(ay, (float)map_h));
    float sx = fmaxf(0.0f, fminf(ax - ax / z, (float)w - sw));
    float sy = fmaxf(0.0f, fminf(ay - ay / z, (float)map_h - sh));
    src_x = (int)floorf(sx + 0.5f); src_y = (int)floorf(sy + 0.5f);
    src_w = (int)(sw + 0.5f); src_h = (int)(sh + 0.5f);
    if (src_x >= (int)w) src_x = (int)w - 1;
    if (src_y >= (int)map_h) src_y = (int)map_h - 1;
    if (src_w < 1) src_w = 1;
    if (src_h < 1) src_h = 1;
    if (src_w > (int)w - src_x) src_w = (int)w - src_x;
    if (src_h > (int)map_h - src_y) src_h = (int)map_h - src_y;
  }
  for (unsigned y = 0; y < h; y++)
    for (unsigned x = 0; x < w; x++) {
      unsigned sx = x, sy = y;
      if (y < map_h) {
        sx = (unsigned)src_x + (unsigned)((uint64_t)x * (unsigned)src_w / w);
        sy = (unsigned)src_y + (unsigned)((uint64_t)y * (unsigned)src_h / map_h);
      }
      st->fb[(size_t)y * w + x] = apply_soft_shader_px(
          st->raw_fb[(size_t)sy * w + sx], x, y, st->shader_mode);
    }
  st->clear = (struct smac_rgba8){0, 0, 0, 255};
  st->tex_dirty = 1;
  st->dirty_full = 1;
  st->has_dirty_rect = 0;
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
  const SDL_Rect *update_rect = NULL;
  const uint32_t *update_px = st->fb;
  if (!st->dirty_full && st->has_dirty_rect) {
    update_rect = &st->dirty_rect;
    update_px += (size_t)st->dirty_rect.y * st->w + (size_t)st->dirty_rect.x;
  }
  if (SDL_RenderClear(st->ren) != 0 ||
      (st->tex_dirty && SDL_UpdateTexture(st->tex, update_rect, update_px,
                        (int)(st->w * sizeof(uint32_t))) != 0) ||
      SDL_RenderCopy(st->ren, st->tex, NULL, &dst) != 0) {
    smac_log(SMAC_LOG_ERROR, "render/soft", "present: %s", SDL_GetError());
    return -1;
  }
  st->tex_dirty = 0;
  st->has_dirty_rect = 0;
  st->dirty_full = 0;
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
  free(st->raw_fb);
  st->raw_fb = NULL;
  st->raw_cap = 0;
  st->fb = new_fb;
  st->tex = new_tex;
  st->w = w;
  st->h = h;
  if (st->ren)
    (void)SDL_RenderSetViewport(st->ren, NULL);
  st->tex_dirty = 1;
  st->dirty_full = 1;
  st->has_dirty_rect = 0;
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
  free(st->raw_fb);
  free(st);
}

const struct smac_backend_ops smac_soft_ops = {
  "soft", soft_draw, soft_draw_rgba, soft_draw_rgba_rect, soft_draw_video,
  soft_readback, soft_present, soft_destroy,
  soft_resize, soft_present_cached, soft_vsync_active,
  soft_draw_rgba_rects, soft_draw_video_rgba32, soft_set_shader_mode,
  soft_draw_rgba_zoom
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
  st->dirty_full = 1;
  st->has_dirty_rect = 0;
  return st;
}
