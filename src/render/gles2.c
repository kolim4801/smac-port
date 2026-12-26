/* SPDX-License-Identifier: GPL-3.0-or-later */
/* GLES2 present path: SDL_Renderer explicitly forced to the "opengles2"
 * driver (Mali-G31/Panfrost on VIM1S, Mesa/llvmpipe headless via the
 * offscreen video driver). SDL recreates the window with an OpenGL flag as
 * needed, so platform windows stay driver-agnostic. */
#include "render/backend.h"

#include <SDL.h>
#include <limits.h>
#include <math.h>
#include <string.h>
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


static const uint8_t s1_lut[256] = {
  0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 9, 10, 11, 12, 13,
  14, 15, 16, 17, 18, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 27,
  28, 29, 30, 31, 32, 33, 34, 35, 36, 36, 37, 38, 39, 40, 41, 42,
  43, 44, 45, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 54, 55, 56,
  57, 58, 59, 60, 61, 62, 63, 63, 64, 65, 66, 67, 68, 69, 70, 71,
  72, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 81, 82, 83, 84, 85,
  86, 87, 88, 89, 90, 90, 91, 92, 93, 94, 95, 96, 97, 98, 99, 99,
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

struct gles2_state {
  unsigned w, h;
  SDL_Renderer *ren;
  SDL_Texture *tex;
  int tex_rgba8888;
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
  uint8_t shader_mode;
  SDL_Texture *crt_tex;
  unsigned crt_w, crt_h;
  int tex_linear, vid_linear;
  int has_zoom;
  unsigned zoom_map_h;
  float zoom_scale, zoom_ax, zoom_ay;
};

static SDL_Texture *create_stream_tex(struct gles2_state *st, unsigned w, unsigned h)
{
  Uint32 fmt = 0;
  SDL_Texture *tex = SDL_CreateTexture(st->ren, SDL_PIXELFORMAT_RGBA8888,
                                       SDL_TEXTUREACCESS_STREAMING, (int)w, (int)h);
  if (tex && (SDL_QueryTexture(tex, &fmt, NULL, NULL, NULL) != 0 ||
              fmt != SDL_PIXELFORMAT_RGBA8888)) {
    SDL_DestroyTexture(tex);
    tex = NULL;
  }
  if (!tex) {
    tex = SDL_CreateTexture(st->ren, SDL_PIXELFORMAT_RGBA32,
                            SDL_TEXTUREACCESS_STREAMING, (int)w, (int)h);
    fmt = tex ? SDL_PIXELFORMAT_RGBA32 : 0;
  }
  st->tex_rgba8888 = (fmt == SDL_PIXELFORMAT_RGBA8888);
  return tex;
}

static void convert_row(struct gles2_state *st, int is_rgba8888, uint32_t *dst,
                        const uint32_t *src, unsigned count)
{
  if (is_rgba8888) {
    if (st->shader_mode != 1u) {
      for (unsigned x = 0; x < count; x++)
        dst[x] = src[x] | 0xFFu;
    } else {
      for (unsigned x = 0; x < count; x++) {
        uint32_t v = src[x];
        dst[x] = ((uint32_t)s1_lut[(v >> 24) & 255u] << 24) |
                 ((uint32_t)s1_lut[(v >> 16) & 255u] << 16) |
                 ((uint32_t)s1_lut[(v >> 8) & 255u] << 8) | 0xFFu;
      }
    }
    return;
  }
  if (st->shader_mode != 1u) {
    convert_rgba8888_to_rgba32_row(dst, src, count);
  } else {
    uint8_t *bytes = (uint8_t *)dst;
    for (unsigned x = 0; x < count; x++) {
      uint32_t v = src[x];
      bytes[4u * x] = s1_lut[(v >> 24) & 255u];
      bytes[4u * x + 1u] = s1_lut[(v >> 16) & 255u];
      bytes[4u * x + 2u] = s1_lut[(v >> 8) & 255u];
      bytes[4u * x + 3u] = 255;
    }
  }
}

static void set_tex_linear(SDL_Texture *tex, int *state, int linear)
{
#if SDL_VERSION_ATLEAST(2, 0, 12)
  linear = !!linear;
  if (*state != linear &&
      SDL_SetTextureScaleMode(tex, linear ? SDL_ScaleModeLinear :
                                           SDL_ScaleModeNearest) == 0)
    *state = linear;
#else
  (void)tex;
  (void)state;
  (void)linear;
#endif
}

static int ensure_crt_overlay(struct gles2_state *st)
{
  if (st->shader_mode != 2u)
    return 0;
  if (st->crt_tex && st->crt_w == st->w && st->crt_h == st->h)
    return 0;
  if (!st->w || !st->h || st->w > (unsigned)INT_MAX / 4u ||
      st->h > (unsigned)INT_MAX || st->h > SIZE_MAX / 4u / st->w)
    return -1;
  uint8_t *pixels = malloc((size_t)st->w * st->h * 4u);
  if (!pixels)
    return -1;
  for (unsigned y = 0; y < st->h; y++) {
    for (unsigned x = 0; x < st->w; x++) {
      size_t i = ((size_t)y * st->w + x) * 4u;
      uint8_t v = (y & 1u) ? 199 : (x % 3u == 0 ? 240 : 255);
      pixels[i] = pixels[i + 1] = pixels[i + 2] = v;
      pixels[i + 3] = 255;
    }
  }
  if (st->crt_tex)
    SDL_DestroyTexture(st->crt_tex);
  st->crt_tex = SDL_CreateTexture(st->ren, SDL_PIXELFORMAT_RGBA32,
                                  SDL_TEXTUREACCESS_STATIC, (int)st->w, (int)st->h);
  st->crt_w = st->crt_h = 0;
  if (!st->crt_tex ||
      SDL_SetTextureBlendMode(st->crt_tex, SDL_BLENDMODE_MOD) != 0 ||
      SDL_UpdateTexture(st->crt_tex, NULL, pixels, (int)(st->w * 4u)) != 0) {
    free(pixels);
    if (st->crt_tex)
      SDL_DestroyTexture(st->crt_tex);
    st->crt_tex = NULL;
    return -1;
  }
  free(pixels);
  st->crt_w = st->w;
  st->crt_h = st->h;
  return 0;
}

static int draw_crt_overlay(struct gles2_state *st)
{
  if (st->shader_mode != 2u)
    return 0;
  if (ensure_crt_overlay(st) != 0)
    return -1;
  return SDL_RenderCopy(st->ren, st->crt_tex, NULL, NULL) == 0 ? 0 : -1;
}

static int render_frame(struct gles2_state *st)
{
  if (SDL_SetRenderDrawBlendMode(st->ren, SDL_BLENDMODE_NONE) != 0)
    return -1;
  if (st->has_zoom && st->zoom_scale > 1.0001f && st->zoom_map_h > 0 &&
      st->zoom_map_h <= st->h) {
    float sw = (float)st->w / st->zoom_scale;
    float sh = (float)st->zoom_map_h / st->zoom_scale;
    float ax = isfinite(st->zoom_ax) ? st->zoom_ax : 0.0f;
    float ay = isfinite(st->zoom_ay) ? st->zoom_ay : 0.0f;
    ax = fmaxf(0.0f, fminf(ax, (float)st->w));
    ay = fmaxf(0.0f, fminf(ay, (float)st->zoom_map_h));
    float sx = fmaxf(0.0f, fminf(ax - ax / st->zoom_scale, (float)st->w - sw));
    float sy = fmaxf(0.0f, fminf(ay - ay / st->zoom_scale,
                                 (float)st->zoom_map_h - sh));
    SDL_Rect src = { (int)floorf(sx + 0.5f), (int)floorf(sy + 0.5f),
                     (int)(sw + 0.5f), (int)(sh + 0.5f) };
    if (src.x >= (int)st->w) src.x = (int)st->w - 1;
    if (src.y >= (int)st->zoom_map_h) src.y = (int)st->zoom_map_h - 1;
    if (src.w < 1) src.w = 1;
    if (src.h < 1) src.h = 1;
    if (src.w > (int)st->w - src.x) src.w = (int)st->w - src.x;
    if (src.h > (int)st->zoom_map_h - src.y) src.h = (int)st->zoom_map_h - src.y;
    SDL_Rect dst = { 0, 0, (int)st->w, (int)st->zoom_map_h };
    set_tex_linear(st->tex, &st->tex_linear, 1);
    if (SDL_RenderCopy(st->ren, st->tex, &src, &dst) != 0)
      return -1;
    if (st->zoom_map_h < st->h) {
      SDL_Rect bot = { 0, (int)st->zoom_map_h, (int)st->w,
                       (int)(st->h - st->zoom_map_h) };
      set_tex_linear(st->tex, &st->tex_linear, 0);
      if (SDL_RenderCopy(st->ren, st->tex, &bot, &bot) != 0)
        return -1;
    }
  } else {
    SDL_Rect full = { 0, 0, (int)st->w, (int)st->h };
    set_tex_linear(st->tex, &st->tex_linear, 0);
    if (SDL_RenderCopy(st->ren, st->tex, NULL, &full) != 0)
      return -1;
  }
  return draw_crt_overlay(st);
}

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
    st->tex = create_stream_tex(st, w, h);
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
  st->has_zoom = 0;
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
    convert_row(st, st->tex_rgba8888, dst32, px_row, w);
  }
  if (locked)
    SDL_UnlockTexture(st->tex);
  else if (SDL_UpdateTexture(st->tex, NULL, st->upload, pitch) != 0)
    return -1;

  if (render_frame(st) != 0)
    return -1;
  st->opaque_rgba = 1;
  st->has_frame = 1;
  return 0;
}

static int upload_texture(struct gles2_state *st, SDL_Texture *tex, int is_rgba8888,
                          const SDL_Rect *rect,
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
    convert_row(st, is_rgba8888,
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
  st->has_zoom = 0;
  if (!st->tex || !st->has_frame)
    return gles2_draw_rgba(v, px, w, h);
  SDL_Rect sub = { (int)rx, (int)ry, (int)rw, (int)rh };
  if (upload_texture(st, st->tex, st->tex_rgba8888, &sub, px + (size_t)ry * w + rx, w, rw, rh, (size_t)w * h,
                     &st->upload, &st->upload_cap) != 0) {
    st->has_frame = 0;
    return -1;
  }
  if (render_frame(st) != 0)
    return -1;
  st->opaque_rgba = 1;
  st->has_frame = 1;
  return 0;
}

static int gles2_draw_rgba_rects(void *v, const uint32_t *px, unsigned w,
                                 unsigned h, const struct smac_rect *rects,
                                 size_t count)
{
  struct gles2_state *st = v;
  if (!px || w != st->w || h != st->h || !rects || !count || count > 8 ||
      !w || w > (unsigned)INT_MAX / 4u || h > (unsigned)INT_MAX ||
      h > SIZE_MAX / 4u / w)
    return -1;
  for (size_t i = 0; i < count; i++) {
    unsigned rx = rects[i].x, ry = rects[i].y;
    unsigned rw = rects[i].w, rh = rects[i].h;
    if (!rw || !rh || rx >= w || ry >= h || rw > w - rx || rh > h - ry)
      return -1;
  }
  st->has_video = 0;
  st->has_zoom = 0;
  if (!st->tex || !st->has_frame)
    return gles2_draw_rgba(v, px, w, h);
  for (size_t i = 0; i < count; i++) {
    unsigned rx = rects[i].x, ry = rects[i].y;
    unsigned rw = rects[i].w, rh = rects[i].h;
    SDL_Rect sub = { (int)rx, (int)ry, (int)rw, (int)rh };
    if (upload_texture(st, st->tex, st->tex_rgba8888, &sub, px + (size_t)ry * w + rx,
                       w, rw, rh, (size_t)w * h, &st->upload,
                       &st->upload_cap) != 0) {
      st->has_frame = 0;
      return -1;
    }
  }
  if (render_frame(st) != 0)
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
  if (tex == &st->vid_tex)
    st->vid_linear = -1;
  *old_w = w;
  *old_h = h;
  return 0;
}

static int render_video(struct gles2_state *st)
{
  uint8_t cr = st->shader_mode == 1u ? s1_lut[4] : 4;
  uint8_t cg = st->shader_mode == 1u ? s1_lut[7] : 7;
  uint8_t cb = st->shader_mode == 1u ? s1_lut[11] : 11;
  if (SDL_SetRenderDrawBlendMode(st->ren, SDL_BLENDMODE_NONE) != 0 ||
      SDL_SetRenderDrawColor(st->ren, cr, cg, cb, 255) != 0 ||
      SDL_RenderClear(st->ren) != 0 ||
      SDL_RenderCopy(st->ren, st->vid_tex, NULL, &st->vid_dst) != 0 ||
      (st->bar_dst.h && SDL_RenderCopy(st->ren, st->bar_tex, NULL,
                                      &st->bar_dst) != 0))
    return -1;
  return draw_crt_overlay(st);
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
  st->has_zoom = 0;
  if (ensure_video_texture(st, &st->vid_tex, &st->vid_w, &st->vid_h,
                           src_w, src_h) != 0)
    return -1;
  set_tex_linear(st->vid_tex, &st->vid_linear, 0);
  if (upload_texture(st, st->vid_tex, 0, NULL, src_px, src_w, src_w, src_h, 0,
                     &st->vid_upload, &st->vid_upload_cap) != 0)
    return -1;
  if (bar_h &&
      (ensure_video_texture(st, &st->bar_tex, &st->bar_w, &st->bar_h,
                            st->w, bar_h) != 0 ||
       upload_texture(st, st->bar_tex, 0, NULL, bar_px, st->w, st->w, bar_h, 0,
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

static int gles2_draw_video_rgba32(void *v, const uint8_t *src_rgba32,
                                   unsigned src_w, unsigned src_h, int dx, int dy,
                                   unsigned dw, unsigned dh, const uint32_t *bar_px,
                                   unsigned bar_h, int linear_filter)
{
  struct gles2_state *st = v;
  if (!src_rgba32 || !src_w || !src_h || !dw || !dh ||
      src_w > (unsigned)INT_MAX / 4u || src_h > (unsigned)INT_MAX ||
      src_h > SIZE_MAX / 4u / src_w || dw > (unsigned)INT_MAX ||
      dh > (unsigned)INT_MAX || (bar_h && (!bar_px || bar_h > st->h)))
    return -1;
  st->has_video = 0;
  st->has_frame = 0;
  st->has_zoom = 0;
  if (ensure_video_texture(st, &st->vid_tex, &st->vid_w, &st->vid_h,
                           src_w, src_h) != 0)
    return -1;
  set_tex_linear(st->vid_tex, &st->vid_linear, linear_filter);
  void *pixels = NULL;
  int pitch = 0;
  int locked = SDL_LockTexture(st->vid_tex, NULL, &pixels, &pitch) == 0;
  if (locked && (!pixels || pitch < (int)(src_w * 4u))) {
    SDL_UnlockTexture(st->vid_tex);
    locked = 0;
  }
  if (!locked) {
    size_t count = (size_t)src_w * src_h;
    if (st->vid_upload_cap < count) {
      uint32_t *next = realloc(st->vid_upload, count * sizeof *next);
      if (!next)
        return -1;
      st->vid_upload = next;
      st->vid_upload_cap = count;
    }
    pixels = st->vid_upload;
    pitch = (int)(src_w * 4u);
  }
  for (unsigned y = 0; y < src_h; y++) {
    const uint8_t *src = src_rgba32 + (size_t)y * src_w * 4u;
    uint8_t *dst = (uint8_t *)pixels + (size_t)y * (size_t)pitch;
    for (unsigned x = 0; x < src_w; x++) {
      size_t i = (size_t)x * 4u;
      dst[i] = st->shader_mode == 1u ? s1_lut[src[i]] : src[i];
      dst[i + 1u] = st->shader_mode == 1u ? s1_lut[src[i + 1u]] : src[i + 1u];
      dst[i + 2u] = st->shader_mode == 1u ? s1_lut[src[i + 2u]] : src[i + 2u];
      dst[i + 3u] = 255;
    }
  }
  if (locked)
    SDL_UnlockTexture(st->vid_tex);
  else if (SDL_UpdateTexture(st->vid_tex, NULL, st->vid_upload, pitch) != 0)
    return -1;
  if (bar_h &&
      (ensure_video_texture(st, &st->bar_tex, &st->bar_w, &st->bar_h,
                            st->w, bar_h) != 0 ||
       upload_texture(st, st->bar_tex, 0, NULL, bar_px, st->w, st->w, bar_h, 0,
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

static int gles2_set_shader_mode(void *v, uint8_t mode)
{
  struct gles2_state *st = v;
  if (mode > 2u)
    return -1;
  if (mode != st->shader_mode) {
    if (mode == 1u || st->shader_mode == 1u) {
      st->has_frame = 0;
      st->has_video = 0;
    }
    st->shader_mode = mode;
  }
  return 0;
}

static int gles2_draw_rgba_zoom(void *v, const uint32_t *px, unsigned w,
                                unsigned h, unsigned map_h, float zoom_scale,
                                float anchor_x, float anchor_y)
{
  struct gles2_state *st = v;
  if (w != st->w || h != st->h || !w || !h ||
      w > (unsigned)INT_MAX / 4u || h > (unsigned)INT_MAX ||
      h > SIZE_MAX / 4u / w || map_h > h || !isfinite(zoom_scale) ||
      zoom_scale < 0.0f)
    return -1;
  if (px) {
    st->has_frame = 0;
    if (!st->tex) {
      st->tex = create_stream_tex(st, w, h);
      if (!st->tex)
        return -1;
      if (SDL_SetTextureBlendMode(st->tex, SDL_BLENDMODE_NONE) != 0) {
        SDL_DestroyTexture(st->tex);
        st->tex = NULL;
        return -1;
      }
    }
    if (upload_texture(st, st->tex, st->tex_rgba8888, NULL, px, w, w, h, (size_t)w * h,
                       &st->upload, &st->upload_cap) != 0)
      return -1;
  } else if (!st->tex || !st->has_frame) {
    return -1;
  }
  st->has_video = 0;
  st->has_frame = 1;
  st->opaque_rgba = 1;
  if (zoom_scale <= 1.0001f || map_h == 0) {
    st->has_zoom = 0;
  } else {
    st->has_zoom = 1;
    st->zoom_map_h = map_h;
    st->zoom_scale = zoom_scale > 3.2f ? 3.2f : zoom_scale;
    st->zoom_ax = anchor_x;
    st->zoom_ay = anchor_y;
  }
  return render_frame(st) == 0 ? 0 : -1;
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
    if (render_frame(st) != 0)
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
  st->tex_linear = -1;
  if (st->crt_tex)
    SDL_DestroyTexture(st->crt_tex);
  st->crt_tex = NULL;
  st->crt_w = st->crt_h = 0;
  st->has_zoom = 0;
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
  if (st->crt_tex)
    SDL_DestroyTexture(st->crt_tex);
  free(st->vid_upload);
  if (st->ren)
    SDL_DestroyRenderer(st->ren);
  free(st->upload);
  free(st);
}

const struct smac_backend_ops smac_gles2_ops = {
  "gles2", gles2_draw, gles2_draw_rgba, gles2_draw_rgba_rect,
  gles2_draw_video, gles2_readback, gles2_present,
  gles2_destroy, gles2_resize, gles2_present_cached, gles2_vsync_active,
  gles2_draw_rgba_rects, gles2_draw_video_rgba32, gles2_set_shader_mode,
  gles2_draw_rgba_zoom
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
  st->tex_linear = st->vid_linear = -1;
  SDL_RendererInfo info;
  const char *driver = SDL_GetCurrentVideoDriver();
  if (vsync && SDL_GetRendererInfo(ren, &info) == 0 &&
      (info.flags & SDL_RENDERER_PRESENTVSYNC) && driver &&
      SDL_strcmp(driver, "dummy") != 0 && SDL_strcmp(driver, "offscreen") != 0)
    st->vsync_active = 1;
  return st;
}
