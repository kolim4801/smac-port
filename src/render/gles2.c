/* SPDX-License-Identifier: GPL-3.0-or-later */
/* GLES2 present path: SDL_Renderer explicitly forced to the "opengles2"
 * driver (Mali-G31/Panfrost on VIM1S, Mesa/llvmpipe headless via the
 * offscreen video driver). SDL recreates the window with an OpenGL flag as
 * needed, so platform windows stay driver-agnostic. */
#include "render/backend.h"

#include <SDL.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>

#if SDL_BYTEORDER == SDL_LIL_ENDIAN && (defined(__ARM_NEON) || defined(__ARM_NEON__))
#include <arm_neon.h>
#elif SDL_BYTEORDER == SDL_LIL_ENDIAN && defined(__SSSE3__)
#include <tmmintrin.h>
#elif SDL_BYTEORDER == SDL_LIL_ENDIAN && defined(__SSE2__)
#include <emmintrin.h>
#endif

#include "core/log.h"

static void convert_rgba8888_to_rgba32_row(uint32_t *dst32,
                                            const uint32_t *src32,
                                            unsigned count)
{
  unsigned x = 0;
#if SDL_BYTEORDER == SDL_LIL_ENDIAN && (defined(__ARM_NEON) || defined(__ARM_NEON__))
  for (; count - x >= 4; x += 4) {
    uint32x4_t v = vld1q_u32(src32 + x);
    v = vreinterpretq_u32_u8(vrev32q_u8(vreinterpretq_u8_u32(v)));
    vst1q_u32(dst32 + x, vorrq_u32(v, vdupq_n_u32(0xFF000000u)));
  }
#elif SDL_BYTEORDER == SDL_LIL_ENDIAN && defined(__SSSE3__)
  const __m128i shuf = _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4,
                                     11, 10, 9, 8, 15, 14, 13, 12);
  for (; count - x >= 4; x += 4) {
    __m128i v = _mm_loadu_si128((const __m128i *)(const void *)(src32 + x));
    v = _mm_or_si128(_mm_shuffle_epi8(v, shuf), _mm_set1_epi32(-16777216));
    _mm_storeu_si128((__m128i *)(void *)(dst32 + x), v);
  }
#elif SDL_BYTEORDER == SDL_LIL_ENDIAN && defined(__SSE2__)
  for (; count - x >= 4; x += 4) {
    __m128i v = _mm_loadu_si128((const __m128i *)(const void *)(src32 + x));
    v = _mm_or_si128(_mm_slli_epi16(v, 8), _mm_srli_epi16(v, 8));
    v = _mm_or_si128(_mm_slli_epi32(v, 16), _mm_srli_epi32(v, 16));
    v = _mm_or_si128(v, _mm_set1_epi32(-16777216));
    _mm_storeu_si128((__m128i *)(void *)(dst32 + x), v);
  }
#endif
  for (; x < count; x++) {
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
    dst32[x] = SDL_Swap32(src32[x] | 0xFFu);
#else
    dst32[x] = src32[x] | 0xFFu;
#endif
  }
}


struct gles2_state {
  unsigned w, h;
  SDL_Renderer *ren;
  SDL_Texture *tex;
  uint32_t *upload;
  size_t upload_cap;
  SDL_Texture *vid_tex, *bar_tex;
  unsigned vid_w, vid_h, bar_w, bar_h;
  SDL_Rect vid_dst, bar_dst;
  uint32_t *vid_upload;
  size_t vid_upload_cap;
  int has_video;
  int opaque_rgba;
  int has_frame;
  int vsync_active;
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
  st->has_video = 0;
  st->has_frame = 0;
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
  st->opaque_rgba = 0;
  return 0;
}

static int gles2_draw_rgba(void *v, const uint32_t *px, unsigned w, unsigned h)
{
  struct gles2_state *st = v;
  if (!px || w != st->w || h != st->h || w == 0 || h == 0 ||
      w > (unsigned)INT_MAX / 4u || h > (unsigned)INT_MAX ||
      h > SIZE_MAX / 4u / w)
    return -1;

  if (!st->tex) {
    st->tex = SDL_CreateTexture(st->ren, SDL_PIXELFORMAT_RGBA32,
                                SDL_TEXTUREACCESS_STREAMING, (int)w, (int)h);
    if (!st->tex) {
      smac_log(SMAC_LOG_ERROR, "render/gles2", "SDL_CreateTexture: %s",
               SDL_GetError());
      return -1;
    }
    if (SDL_SetTextureBlendMode(st->tex, SDL_BLENDMODE_NONE) != 0) {
      smac_log(SMAC_LOG_ERROR, "render/gles2", "SDL_SetTextureBlendMode: %s",
               SDL_GetError());
      SDL_DestroyTexture(st->tex);
      st->tex = NULL;
      return -1;
    }
  }

  void *pixels;
  int pitch;
  st->has_video = 0;
  int locked = SDL_LockTexture(st->tex, NULL, &pixels, &pitch) == 0;
  st->has_frame = 0;
  if (locked && (!pixels || pitch < (int)(w * 4u) ||
                 (uintptr_t)pixels % 4u != 0 || pitch % 4 != 0)) {
    SDL_UnlockTexture(st->tex);
    locked = 0;
  }
  if (!locked) {
    if (!st->upload) {
      st->upload = malloc((size_t)w * h * sizeof *st->upload);
      if (!st->upload)
        return -1;
      st->upload_cap = (size_t)w * h;
    }
    pixels = st->upload;
    pitch = (int)(w * 4u);
  }

  for (unsigned y = 0; y < h; y++) {
    const uint32_t *px_row = px + (size_t)y * w;
    uint32_t *dst32 = (uint32_t *)((uint8_t *)pixels + (size_t)y * pitch);
    convert_rgba8888_to_rgba32_row(dst32, px_row, w);
  }
  if (locked)
    SDL_UnlockTexture(st->tex);
  else if (SDL_UpdateTexture(st->tex, NULL, st->upload, pitch) != 0)
    return -1;

  SDL_Rect rect = { 0, 0, (int)w, (int)h };
  if (SDL_SetRenderDrawBlendMode(st->ren, SDL_BLENDMODE_NONE) != 0 ||
      SDL_RenderCopy(st->ren, st->tex, NULL, &rect) != 0)
    return -1;
  st->opaque_rgba = 1;
  st->has_frame = 1;
  return 0;
}

static int upload_texture(SDL_Texture *tex, const SDL_Rect *rect,
                          const uint32_t *src, unsigned stride,
                          unsigned w, unsigned h, size_t min_capacity, uint32_t **buffer,
                          size_t *capacity)
{
  void *pixels = NULL;
  int pitch = 0;
  int locked = SDL_LockTexture(tex, rect, &pixels, &pitch) == 0;
  if (locked && (!pixels || pitch < (int)(w * 4u) ||
                 (uintptr_t)pixels % 4u != 0 || pitch % 4 != 0)) {
    SDL_UnlockTexture(tex);
    locked = 0;
  }
  if (!locked) {
    size_t count = (size_t)w * h;
    if (count < min_capacity)
      count = min_capacity;
    if (*capacity < count) {
      uint32_t *next = realloc(*buffer, count * sizeof **buffer);
      if (!next)
        return -1;
      *buffer = next;
      *capacity = count;
    }
    pixels = *buffer;
    pitch = (int)(w * 4u);
  }
  for (unsigned y = 0; y < h; y++)
    convert_rgba8888_to_rgba32_row(
        (uint32_t *)((uint8_t *)pixels + (size_t)y * (size_t)pitch),
        src + (size_t)y * stride, w);
  if (locked) {
    SDL_UnlockTexture(tex);
    return 0;
  }
  return SDL_UpdateTexture(tex, rect, *buffer, pitch) == 0 ? 0 : -1;
}

static int gles2_draw_rgba_rect(void *v, const uint32_t *px, unsigned w,
                                unsigned h, unsigned rx, unsigned ry,
                                unsigned rw, unsigned rh)
{
  struct gles2_state *st = v;
  if (!px || w != st->w || h != st->h || !rw || !rh || rx >= w || ry >= h ||
      rw > w - rx || rh > h - ry || w > (unsigned)INT_MAX / 4u ||
      h > (unsigned)INT_MAX || h > SIZE_MAX / 4u / w)
    return -1;
  st->has_video = 0;
  if (!st->tex || !st->has_frame)
    return gles2_draw_rgba(v, px, w, h);
  SDL_Rect sub = { (int)rx, (int)ry, (int)rw, (int)rh };
  if (upload_texture(st->tex, &sub, px + (size_t)ry * w + rx, w, rw, rh, (size_t)w * h,
                     &st->upload, &st->upload_cap) != 0) {
    st->has_frame = 0;
    return -1;
  }
  SDL_Rect full_rect = { 0, 0, (int)w, (int)h };
  if (SDL_SetRenderDrawBlendMode(st->ren, SDL_BLENDMODE_NONE) != 0 ||
      SDL_RenderCopy(st->ren, st->tex, NULL, &full_rect) != 0)
    return -1;
  st->opaque_rgba = 1;
  st->has_frame = 1;
  return 0;
}

static int ensure_video_texture(struct gles2_state *st, SDL_Texture **tex,
                                unsigned *old_w, unsigned *old_h,
                                unsigned w, unsigned h)
{
  if (*tex && *old_w == w && *old_h == h)
    return 0;
  if (*tex)
    SDL_DestroyTexture(*tex);
  *tex = SDL_CreateTexture(st->ren, SDL_PIXELFORMAT_RGBA32,
                           SDL_TEXTUREACCESS_STREAMING, (int)w, (int)h);
  *old_w = *old_h = 0;
  if (!*tex)
    return -1;
  if (SDL_SetTextureBlendMode(*tex, SDL_BLENDMODE_NONE) != 0) {
    SDL_DestroyTexture(*tex);
    *tex = NULL;
    return -1;
  }
  *old_w = w;
  *old_h = h;
  return 0;
}

static int render_video(struct gles2_state *st)
{
  if (SDL_SetRenderDrawBlendMode(st->ren, SDL_BLENDMODE_NONE) != 0 ||
      SDL_SetRenderDrawColor(st->ren, 4, 7, 11, 255) != 0 ||
      SDL_RenderClear(st->ren) != 0 ||
      SDL_RenderCopy(st->ren, st->vid_tex, NULL, &st->vid_dst) != 0 ||
      (st->bar_dst.h && SDL_RenderCopy(st->ren, st->bar_tex, NULL,
                                      &st->bar_dst) != 0))
    return -1;
  return 0;
}

static int gles2_draw_video(void *v, const uint32_t *src_px, unsigned src_w,
                            unsigned src_h, int dx, int dy, unsigned dw,
                            unsigned dh, const uint32_t *bar_px, unsigned bar_h)
{
  struct gles2_state *st = v;
  if (!src_px || !src_w || !src_h || !dw || !dh ||
      src_w > (unsigned)INT_MAX / 4u || src_h > (unsigned)INT_MAX ||
      src_h > SIZE_MAX / 4u / src_w || dw > (unsigned)INT_MAX ||
      dh > (unsigned)INT_MAX || (bar_h && (!bar_px || bar_h > st->h)))
    return -1;
  st->has_video = 0;
  st->has_frame = 0;
  if (ensure_video_texture(st, &st->vid_tex, &st->vid_w, &st->vid_h,
                           src_w, src_h) != 0 ||
      upload_texture(st->vid_tex, NULL, src_px, src_w, src_w, src_h, 0,
                     &st->vid_upload, &st->vid_upload_cap) != 0)
    return -1;
  if (bar_h &&
      (ensure_video_texture(st, &st->bar_tex, &st->bar_w, &st->bar_h,
                            st->w, bar_h) != 0 ||
       upload_texture(st->bar_tex, NULL, bar_px, st->w, st->w, bar_h, 0,
                      &st->vid_upload, &st->vid_upload_cap) != 0))
    return -1;
  st->vid_dst = (SDL_Rect){ dx, dy, (int)dw, (int)dh };
  st->bar_dst = bar_h ? (SDL_Rect){ 0, (int)(st->h - bar_h), (int)st->w,
                                     (int)bar_h } : (SDL_Rect){ 0, 0, 0, 0 };
  if (render_video(st) != 0)
    return -1;
  st->opaque_rgba = 1;
  st->has_video = 1;
  return 0;
}

static int gles2_readback(void *v, uint32_t *px, size_t n)
{
  struct gles2_state *st = v;
  size_t count = (size_t)st->w * st->h;
  if (n < count)
    return -1;
  SDL_Rect rect = { 0, 0, (int)st->w, (int)st->h };
  if (SDL_RenderReadPixels(st->ren, &rect, SDL_PIXELFORMAT_RGBA8888, px,
                           (int)(st->w * sizeof(uint32_t))) != 0) {
    smac_log(SMAC_LOG_ERROR, "render/gles2", "SDL_RenderReadPixels: %s",
             SDL_GetError());
    return -1;
  }
  if (st->opaque_rgba) {
    for (size_t i = 0; i < count; i++)
      px[i] |= 0xFFu;
  }
  return 0;
}

static int gles2_present(void *v)
{
  SDL_RenderPresent(((struct gles2_state *)v)->ren);
  return 0;
}

static int gles2_present_cached(void *v)
{
  struct gles2_state *st = v;
  if (st->has_video && st->vid_tex) {
    if (render_video(st) != 0)
      return -1;
  } else if (st->tex && st->has_frame) {
    SDL_Rect rect = { 0, 0, (int)st->w, (int)st->h };
    if (SDL_SetRenderDrawBlendMode(st->ren, SDL_BLENDMODE_NONE) != 0 ||
        SDL_RenderCopy(st->ren, st->tex, NULL, &rect) != 0)
      return -1;
  }
  return gles2_present(v);
}

static int gles2_resize(void *v, unsigned w, unsigned h)
{
  struct gles2_state *st = v;
  if (w == 0 || h == 0 || w > (unsigned)INT_MAX / 4u ||
      h > (unsigned)INT_MAX || h > SIZE_MAX / 4u / w)
    return -1;
  if (w == st->w && h == st->h)
    return 0;

  if (st->tex)
    SDL_DestroyTexture(st->tex);
  st->tex = NULL;
  if (st->bar_tex)
    SDL_DestroyTexture(st->bar_tex);
  st->bar_tex = NULL;
  st->bar_w = st->bar_h = 0;
  st->has_video = 0;
  free(st->upload);
  st->upload = NULL;
  st->upload_cap = 0;
  st->w = w;
  st->h = h;
  if (st->ren)
    (void)SDL_RenderSetViewport(st->ren, NULL);
  st->has_frame = 0;
  st->opaque_rgba = 0;
  return 0;
}

static int gles2_vsync_active(const void *v)
{
  return ((const struct gles2_state *)v)->vsync_active;
}

static void gles2_destroy(void *v)
{
  struct gles2_state *st = v;
  if (!st)
    return;
  if (st->tex)
    SDL_DestroyTexture(st->tex);
  if (st->vid_tex)
    SDL_DestroyTexture(st->vid_tex);
  if (st->bar_tex)
    SDL_DestroyTexture(st->bar_tex);
  free(st->vid_upload);
  if (st->ren)
    SDL_DestroyRenderer(st->ren);
  free(st->upload);
  free(st);
}

const struct smac_backend_ops smac_gles2_ops = {
  "gles2", gles2_draw, gles2_draw_rgba, gles2_draw_rgba_rect,
  gles2_draw_video, gles2_readback, gles2_present,
  gles2_destroy, gles2_resize, gles2_present_cached, gles2_vsync_active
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
  SDL_RendererInfo info;
  const char *driver = SDL_GetCurrentVideoDriver();
  if (vsync && SDL_GetRendererInfo(ren, &info) == 0 &&
      (info.flags & SDL_RENDERER_PRESENTVSYNC) && driver &&
      SDL_strcmp(driver, "dummy") != 0 && SDL_strcmp(driver, "offscreen") != 0)
    st->vsync_active = 1;
  return st;
}
