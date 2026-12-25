/* SPDX-License-Identifier: GPL-3.0-or-later */
/* platform: SDL2 lifecycle, clocks, filesystem adapter, device discovery, OS input
 * identity and suspend/resume (MASTER-PLAN.md §3). L0-2 adds the settings INI
 * reader, the pure fixed-tick accumulator and the window + main-loop runner. */
#ifndef SMAC_PLATFORM_H
#define SMAC_PLATFORM_H

#include <stdint.h>

/* Module id as listed in MASTER-PLAN.md §3 / smac_components(). */
const char *smac_platform_component(void);

/* ---- settings (settings.c) ------------------------------------------------
 * INI subset: "[section]" headers, "key = value", ";" / "#" comments, CRLF
 * tolerant. Forward compatibility is the rule: unknown sections and keys are
 * ignored, malformed values keep the previous value, out-of-range integers are
 * clamped (with a WARN). A missing file yields defaults, never an error. */
typedef struct {
  int32_t window_w;     /* [video] width,     clamp 320..4096, default 1024   */
  int32_t window_h;     /* [video] height,    clamp 320..4096, default 768    */
  int fullscreen;       /* [video] fullscreen bool (0/1),       default 0     */
  int vsync;            /* [video] vsync bool (0/1),            default 1     */
  int32_t shader_mode;  /* [video] shader_mode (0=sharp,1=int,2=crt), default 0 */
  int32_t graphics_mode; /* [video] graphics_mode (0=classic,1=enhanced,2=ultra), default 2 */
  char hd_pack[256]; /* [video] hd_pack override dir, default "" */
  int32_t ui_scale_pct; /* [video] ui_scale_pct (100..200), default 100        */
  uint32_t tick_hz;     /* [game] tick_hz,    clamp 10..240,    default 60    */
  uint32_t max_catchup; /* [game] max_catchup, clamp 1..60,     default 5     */
  int smart_ai;         /* [game] smart_ai bool (0/1), default 0                 */
  int bugfix_rules;     /* [game] bugfix_rules bool (0/1), default 0             */
  int32_t audio_volume; /* [audio] volume,    clamp 0..100,     default 100   */
  char language[32];    /* [ui] language string,                default "en"  */
  char input_bindings[256]; /* [input] bindings file,           default ""    */
  int edge_scroll;      /* [input] edge_scroll bool (0/1),      default 0     */
} smac_settings;

void smac_settings_defaults(smac_settings *s);
/* Load + parse `path` on top of defaults. 0 = ok (missing file falls back to
 * defaults), -1 = unreadable file / oversized (> 64 KiB). */
int smac_settings_load(smac_settings *s, const char *path);
/* Parse INI text on top of the current values (never resets, never fails). */
void smac_settings_parse(smac_settings *s, const char *text);

/* ---- fixed-tick accumulator (tickloop.c) ----------------------------------
 * Pure function of its inputs — no SDL, no wall clock. Deterministic for a
 * given sequence of frame deltas. */
typedef struct {
  double dt;         /* fixed tick length in seconds (1 / tick_hz) */
  double accum;      /* pending simulated time, always >= 0        */
  uint32_t max_catchup; /* spiral-of-death cap: max ticks per frame */
  uint64_t ticks;    /* total ticks dispatched                     */
} smac_tickloop;

void smac_tickloop_init(smac_tickloop *tl, uint32_t tick_hz, uint32_t max_catchup);
/* Feed one frame delta (clamped to [0, max_catchup * dt]); returns how many
 * fixed ticks to run this frame. */
uint32_t smac_tickloop_advance(smac_tickloop *tl, double frame_dt);
/* Render interpolation factor in [0, 1). */
double smac_tickloop_alpha(const smac_tickloop *tl);

/* ---- SDL2 window + main loop (platform.c) ---------------------------------
 * L0-3 splits the window lifecycle out of the loop runner: the render module
 * owns presenting (scene -> GLES2/soft backend), platform owns the window
 * and paces the loop that drives the on_render callback. */
typedef enum {
  SMAC_PACE_REALTIME, /* wall-clock frames; on_render every frame             */
  SMAC_PACE_INSTANT,  /* one tick per frame; no renderer output, no vsync wait */
} smac_pacing;

typedef struct {
  const smac_settings *settings;
  uint32_t max_ticks; /* 0 = run until window quit */
  smac_pacing pacing;
  /* Every polled SDL event is forwarded here before platform handling
   * (const SDL_Event* kept opaque — L0-4 input adapter hooks in here). */
  void (*on_event)(void *user, const void *sdl_event);
  void (*on_tick)(void *user, uint32_t tick_index);
  void (*on_render)(void *user, double alpha);
  void *user;
  int present_vsync;
} smac_platform_cfg;

/* Seconds since first call (SDL performance counter). */
double smac_platform_now_s(void);

/* Boot SDL2 video and open the window described by the settings (re-openable:
 * closes any previous window first). 0 = ok, -1 on init/window failure. */
int smac_platform_open_window(const smac_settings *st);

/* The live SDL_Window as an opaque void* (this header stays SDL-free);
 * NULL when no window is open. */
void *smac_platform_window(void);

void smac_platform_close_window(void);

/* Close the window and shut SDL video down (safe when never booted). */
void smac_platform_shutdown(void);

/* Fixed-tick loop over the open window (open_window must have run first).
 * Drawing and presenting are the on_render callback's job — platform only
 * paces: present_vsync reports whether the backend handles frame pacing.
 * Without backend vsync the loop delays towards the
 * next tick budget so it never spins unthrottled. Returns 0 on success (*ticks_run
 * gets the number of executed ticks) or -1 on bad cfg / missing window.
 * SMAC_PACE_INSTANT skips on_render entirely (deterministic smoke passes). */
int smac_platform_run(const smac_platform_cfg *cfg, uint32_t *ticks_run);

#endif
