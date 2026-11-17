/* SPDX-License-Identifier: GPL-3.0-or-later */
/* platform: SDL2 window lifecycle + fixed-tick main loop (L0-2). Settings
 * parser and the pure tick accumulator live in settings.c / tickloop.c. */
#include "platform/platform.h"
#include "core/log.h"

#include <SDL.h>

/* Largest frame delta accepted from the wall clock (hitch guard). */
#define SMAC_PLATFORM_MAX_FRAME_S 0.25

const char *smac_platform_component(void)
{
  return "platform";
}

double smac_platform_now_s(void)
{
  static Uint64 freq = 0;
  static Uint64 base = 0;

  if (freq == 0) {
    freq = SDL_GetPerformanceFrequency();
    base = SDL_GetPerformanceCounter();
  }
  return (double)(SDL_GetPerformanceCounter() - base) / (double)freq;
}

int smac_platform_run(const smac_platform_cfg *cfg, uint32_t *ticks_run)
{
  const smac_settings *st = cfg->settings;
  SDL_Window *win;
  SDL_Renderer *ren;
  smac_tickloop tl;
  Uint32 rflags;
  uint32_t done = 0;
  uint32_t sink;
  uint32_t *out = ticks_run != NULL ? ticks_run : &sink;
  int quit = 0;
  double last;

  *out = 0;
  if (st == NULL) {
    smac_log(SMAC_LOG_ERROR, "platform", "no settings provided");
    return -1;
  }
  if (SDL_Init(SDL_INIT_VIDEO) != 0) {
    smac_log(SMAC_LOG_ERROR, "platform", "SDL_Init failed: %s", SDL_GetError());
    return -1;
  }
  win = SDL_CreateWindow("smacport", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                         (int)st->window_w, (int)st->window_h,
                         st->fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP
                                        : SDL_WINDOW_RESIZABLE);
  if (win == NULL) {
    smac_log(SMAC_LOG_ERROR, "platform", "SDL_CreateWindow failed: %s", SDL_GetError());
    SDL_Quit();
    return -1;
  }

  rflags = SDL_RENDERER_ACCELERATED;
  if (st->vsync && cfg->pacing == SMAC_PACE_REALTIME)
    rflags |= SDL_RENDERER_PRESENTVSYNC; /* instant mode never waits */
  ren = SDL_CreateRenderer(win, -1, rflags);
  if (ren == NULL) {
    smac_log(SMAC_LOG_WARN, "platform",
             "accelerated%s renderer unavailable (%s) — trying accelerated",
             st->vsync ? "+vsync" : "", SDL_GetError());
    ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED);
  }
  if (ren == NULL) {
    smac_log(SMAC_LOG_WARN, "platform",
             "accelerated renderer unavailable (%s) — falling back to software",
             SDL_GetError());
    ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
  }
  if (ren == NULL) {
    smac_log(SMAC_LOG_ERROR, "platform", "all renderer paths failed: %s",
             SDL_GetError());
    SDL_DestroyWindow(win);
    SDL_Quit();
    return -1;
  }
  {
    SDL_RendererInfo ri;
    if (SDL_GetRendererInfo(ren, &ri) == 0)
      smac_log(SMAC_LOG_INFO, "platform", "renderer: %s",
               ri.name != NULL ? ri.name : "?");
  }

  smac_tickloop_init(&tl, st->tick_hz, st->max_catchup);
  last = smac_platform_now_s();

  while (!quit && (cfg->max_ticks == 0 || done < cfg->max_ticks)) {
    SDL_Event ev;
    const double frame_start = smac_platform_now_s();
    double fdt;

    while (SDL_PollEvent(&ev)) {
      if (ev.type == SDL_QUIT)
        quit = 1;
    }
    if (quit)
      break;

    if (cfg->pacing == SMAC_PACE_INSTANT) {
      fdt = tl.dt; /* deterministic: exactly one tick per frame */
    } else {
      fdt = frame_start - last; /* consecutive frame starts */
      last = frame_start;
      if (fdt < 0.0)
        fdt = 0.0;
      if (fdt > SMAC_PLATFORM_MAX_FRAME_S)
        fdt = SMAC_PLATFORM_MAX_FRAME_S;
    }

    {
      uint32_t n = smac_tickloop_advance(&tl, fdt);
      for (uint32_t i = 0; i < n; i++) {
        if (cfg->max_ticks != 0 && done >= cfg->max_ticks)
          break;
        if (cfg->on_tick != NULL)
          cfg->on_tick(cfg->user, done);
        done++;
      }
    }

    if (cfg->pacing == SMAC_PACE_REALTIME) {
      double leftover;

      SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
      SDL_RenderClear(ren);
      if (cfg->on_render != NULL)
        cfg->on_render(cfg->user, smac_tickloop_alpha(&tl));
      SDL_RenderPresent(ren);

      /* no vsync (setting off or software fallback): pace the frame to one
       * tick budget so the loop never spins unthrottled */
      leftover = tl.dt - (smac_platform_now_s() - frame_start);
      if (leftover > 0.001)
        SDL_Delay((Uint32)(leftover * 1000.0));
    }
  }

  SDL_DestroyRenderer(ren);
  SDL_DestroyWindow(win);
  SDL_Quit();
  smac_log(SMAC_LOG_INFO, "platform", "ran %u fixed ticks", (unsigned)done);
  *out = done;
  return 0;
}
