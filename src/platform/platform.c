/* SPDX-License-Identifier: GPL-3.0-or-later */
/* platform: SDL2 window lifecycle + fixed-tick main loop (L0-2/L0-3).
 * Settings parser and the pure tick accumulator live in settings.c /
 * tickloop.c. Since L0-3 presenting is the render module's job: platform
 * owns the window, hands it to the renderer backends and paces the frames —
 * the on_render callback draws and presents. */
#include "platform/platform.h"
#include "core/log.h"

#include <SDL.h>

/* Largest frame delta accepted from the wall clock (hitch guard). */
#define SMAC_PLATFORM_MAX_FRAME_S 0.25

static SDL_Window *g_window;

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

int smac_platform_open_window(const smac_settings *st)
{
  if (st == NULL) {
    smac_log(SMAC_LOG_ERROR, "platform", "no settings provided");
    return -1;
  }
  if (g_window != NULL)
    smac_platform_close_window();
  {
    int owned = SDL_WasInit(SDL_INIT_VIDEO) == 0;

    if (owned && SDL_Init(SDL_INIT_VIDEO) != 0) {
      smac_log(SMAC_LOG_ERROR, "platform", "SDL_Init failed: %s",
               SDL_GetError());
      return -1;
    }
    g_window = SDL_CreateWindow("smacport", SDL_WINDOWPOS_CENTERED,
                                SDL_WINDOWPOS_CENTERED, (int)st->window_w,
                                (int)st->window_h,
                                st->fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP
                                               : SDL_WINDOW_RESIZABLE);
    if (g_window == NULL) {
      smac_log(SMAC_LOG_ERROR, "platform", "SDL_CreateWindow failed: %s",
               SDL_GetError());
      if (owned) /* tear the half-booted video path down — nothing is left
        initialized behind a failed open we own */
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
      return -1;
    }
  }
  return 0;
}

void smac_platform_close_window(void)
{
  if (g_window != NULL) {
    SDL_DestroyWindow(g_window);
    g_window = NULL;
  }
}

void *smac_platform_window(void)
{
  return g_window;
}

void smac_platform_shutdown(void)
{
  smac_platform_close_window();
  if (SDL_WasInit(SDL_INIT_VIDEO) != 0)
    SDL_Quit();
}

int smac_platform_run(const smac_platform_cfg *cfg, uint32_t *ticks_run)
{
  smac_tickloop tl;
  uint32_t done = 0;
  uint32_t sink;
  uint32_t *out = ticks_run != NULL ? ticks_run : &sink;
  int quit = 0;
  double last;

  *out = 0;
  if (cfg == NULL || cfg->settings == NULL) {
    smac_log(SMAC_LOG_ERROR, "platform", "no settings provided");
    return -1;
  }
  if (g_window == NULL) {
    smac_log(SMAC_LOG_ERROR, "platform",
             "no open window — call smac_platform_open_window first");
    return -1;
  }

  smac_tickloop_init(&tl, cfg->settings->tick_hz, cfg->settings->max_catchup);
  last = smac_platform_now_s();

  while (!quit && (cfg->max_ticks == 0 || done < cfg->max_ticks)) {
    SDL_Event ev;
    const double frame_start = smac_platform_now_s();
    double fdt;

    while (SDL_PollEvent(&ev)) {
      if (cfg->on_event != NULL)
        cfg->on_event(cfg->user, &ev);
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

      /* present path lives in render/ now: the callback draws + presents */
      if (cfg->on_render != NULL)
        cfg->on_render(cfg->user, smac_tickloop_alpha(&tl));

      /* with backend vsync ([video] vsync -> PRESENTVSYNC) finished frames
       * are already held; without it this delay paces the loop to one tick
       * budget so it never spins unthrottled */
      leftover = tl.dt - (smac_platform_now_s() - frame_start);
      if (leftover > 0.001)
        SDL_Delay((Uint32)(leftover * 1000.0));
    }
  }

  smac_log(SMAC_LOG_INFO, "platform", "ran %u fixed ticks", (unsigned)done);
  *out = done;
  return 0;
}
