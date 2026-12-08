/* SPDX-License-Identifier: GPL-3.0-or-later */
/* L0-2 gate: logging filter, settings INI reader (defaults, clamping, forward
 * compatibility), pure fixed-tick accumulator and the headless SDL-dummy
 * window + main loop. Runs under ctest with SDL_VIDEODRIVER=dummy. */
#define _POSIX_C_SOURCE 200809L
#include "core/log.h"
#include "platform/platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks_run = 0;
static int checks_failed = 0;
#define CHECK(cond)                                                        \
  do {                                                                     \
    checks_run++;                                                          \
    if (!(cond)) {                                                         \
      fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
      checks_failed = 1;                                                   \
      return;                                                              \
    }                                                                      \
  } while (0)

static void test_log(void)
{
  CHECK(smac_log_level_from_str(NULL, SMAC_LOG_DEBUG) == SMAC_LOG_DEBUG);
  CHECK(smac_log_level_from_str("", SMAC_LOG_WARN) == SMAC_LOG_WARN);
  CHECK(smac_log_level_from_str("info", SMAC_LOG_ERROR) == SMAC_LOG_INFO);
  CHECK(smac_log_level_from_str("INFO", SMAC_LOG_ERROR) == SMAC_LOG_INFO);
  CHECK(smac_log_level_from_str("Warning", SMAC_LOG_ERROR) == SMAC_LOG_WARN);
  CHECK(smac_log_level_from_str("warning", SMAC_LOG_ERROR) == SMAC_LOG_WARN);
  CHECK(smac_log_level_from_str("ERR", SMAC_LOG_INFO) == SMAC_LOG_ERROR);
  CHECK(smac_log_level_from_str("bogus", SMAC_LOG_INFO) == SMAC_LOG_INFO);
  CHECK(smac_log_level_from_str("trace", SMAC_LOG_INFO) == SMAC_LOG_TRACE);

  CHECK(strcmp(smac_log_level_name(SMAC_LOG_TRACE), "TRACE") == 0);
  CHECK(strcmp(smac_log_level_name(SMAC_LOG_ERROR), "ERROR") == 0);

  smac_log_set_level(SMAC_LOG_INFO);
  CHECK(smac_log_get_level() == SMAC_LOG_INFO);
  CHECK(!smac_log_would_log(SMAC_LOG_TRACE));
  CHECK(!smac_log_would_log(SMAC_LOG_DEBUG));
  CHECK(smac_log_would_log(SMAC_LOG_INFO));
  CHECK(smac_log_would_log(SMAC_LOG_WARN));
  CHECK(smac_log_would_log(SMAC_LOG_ERROR));
  /* invalid levels are ignored by the setter */
  smac_log_set_level((smac_log_level)99);
  CHECK(smac_log_get_level() == SMAC_LOG_INFO);
}

static void test_settings_defaults(void)
{
  smac_settings s;
  smac_settings_defaults(&s);
  CHECK(s.window_w == 1024);
  CHECK(s.window_h == 768);
  CHECK(s.fullscreen == 0);
  CHECK(s.vsync == 1);
  CHECK(s.tick_hz == 60);
  CHECK(s.max_catchup == 5);
  CHECK(s.audio_volume == 100);
  CHECK(strcmp(s.language, "en") == 0);
}

static void test_settings_parse_valid(void)
{
  smac_settings s;
  static const char ini[] =
      "; comment\n"
      "# comment\n"
      "\n"
      "[video]\n"
      "width = 1280\r\n"
      "height=720\n"
      "fullscreen = TRUE\n"
      "vsync=off\n"
      "[game]\n"
      "tick_hz = 30\n"
      "max_catchup=10\n"
      "[audio]\n"
      "volume=55\n"
      "[ui]\n"
      "language = de \n"
      "[future_section]\n"
      "quantum = flux\n"
      "[video]\n"
      "holographic = 1\n";

  smac_settings_defaults(&s);
  smac_settings_parse(&s, ini);
  CHECK(s.window_w == 1280);
  CHECK(s.window_h == 720);
  CHECK(s.fullscreen == 1);
  CHECK(s.vsync == 0);
  CHECK(s.tick_hz == 30);
  CHECK(s.max_catchup == 10);
  CHECK(s.audio_volume == 55);
  CHECK(strcmp(s.language, "de") == 0);
}

static void test_settings_clamp(void)
{
  smac_settings s;
  static const char ini[] =
      "[video]\n"
      "width=99999\n"
      "height=10\n"
      "[game]\n"
      "tick_hz=1\n"
      "max_catchup=999\n"
      "[audio]\n"
      "volume=-5\n";

  smac_settings_defaults(&s);
  smac_settings_parse(&s, ini);
  CHECK(s.window_w == 4096);
  CHECK(s.window_h == 320);
  CHECK(s.tick_hz == 10);
  CHECK(s.max_catchup == 60);
  CHECK(s.audio_volume == 0);
}

static void test_settings_forward_compat(void)
{
  smac_settings s;
  char longline[600];

  smac_settings_defaults(&s);
  smac_settings_parse(&s,
      "[video]\n"
      "width = abc\n"        /* not an integer — kept */
      "width = 12x4\n"       /* trailing junk — kept */
      "fullscreen = maybe\n" /* not a boolean — kept */
      "novalue =\n"          /* empty value — skipped */
      "justakey\n"           /* no '=' — skipped */
      "= 5\n"                /* empty key — skipped */
      "[unclosed\n"          /* bad section — skipped */
      "width=640\n");        /* still parseable after the garbage */
  CHECK(s.window_w == 640);
  CHECK(s.fullscreen == 0);
  CHECK(s.vsync == 1);
  CHECK(s.tick_hz == 60);

  /* overlong line must be skipped without overrunning anything */
  memset(longline, 'x', sizeof(longline) - 1);
  longline[sizeof(longline) - 1] = '\0';
  smac_settings_parse(&s, longline);
  CHECK(s.window_w == 640);

  /* empty text changes nothing */
  smac_settings_parse(&s, "");
  CHECK(s.window_w == 640);
}

static void test_settings_file_io(void)
{
  smac_settings s;
  FILE *f = fopen("smac-test-settings.ini", "w");

  CHECK(f != NULL);
  if (f != NULL) {
    fputs("[video]\nwidth=640\nheight=480\n", f);
    fclose(f);
  }
  CHECK(smac_settings_load(&s, "smac-test-settings.ini") == 0);
  CHECK(s.window_w == 640);
  CHECK(s.window_h == 480);
  remove("smac-test-settings.ini");

  /* missing file: defaults, not an error (forward-compatible first boot) */
  CHECK(smac_settings_load(&s, "smac-test-missing.ini") == 0);
  CHECK(s.window_w == 1024);
  CHECK(strcmp(s.language, "en") == 0);
}

static void test_tickloop(void)
{
  smac_tickloop tl;
  const double dt = 1.0 / 60.0;

  smac_tickloop_init(&tl, 60, 5);
  CHECK(tl.dt > 0.0 && tl.dt <= dt + 1e-12);
  CHECK(tl.accum == 0.0);
  CHECK(tl.ticks == 0);
  CHECK(smac_tickloop_advance(&tl, 0.0) == 0);
  CHECK(smac_tickloop_advance(&tl, -1.0) == 0); /* negative input ignored */
  CHECK(tl.ticks == 0);

  CHECK(smac_tickloop_advance(&tl, dt) == 1);
  CHECK(smac_tickloop_advance(&tl, 0.0) == 0);
  CHECK(smac_tickloop_advance(&tl, 0.05) == 3); /* 3.0000…4 ticks of time */
  CHECK(smac_tickloop_alpha(&tl) >= 0.0 && smac_tickloop_alpha(&tl) < 1.0);
  CHECK(smac_tickloop_advance(&tl, dt * 100) == 5); /* spiral guard caps at 5 */
  CHECK(tl.accum >= 0.0 && tl.accum < tl.dt);
  CHECK(tl.ticks == 9);

  /* degenerate init is guarded, never divides by zero */
  smac_tickloop_init(&tl, 0, 0);
  CHECK(tl.dt == 1.0 && tl.max_catchup == 1);
  CHECK(smac_tickloop_advance(&tl, 2.5) == 1); /* clamped to the budget */
}

/* headless window + loop instrumentation (single-threaded engine) */
static uint32_t hl_tick_count;
static uint32_t hl_first_index, hl_last_index;
static uint32_t hl_render_count;
static double hl_alpha_min, hl_alpha_max;

static void hl_on_tick(void *user, uint32_t index)
{
  (void)user;
  if (hl_tick_count == 0)
    hl_first_index = index;
  hl_last_index = index;
  hl_tick_count++;
}

static void hl_on_render(void *user, double alpha)
{
  (void)user;
  if (alpha < hl_alpha_min)
    hl_alpha_min = alpha;
  if (alpha > hl_alpha_max)
    hl_alpha_max = alpha;
  hl_render_count++;
}

static void test_platform_run_headless(void)
{
  smac_settings s;
  smac_platform_cfg cfg;
  uint32_t ran = 0;

#ifdef _WIN32
  (void)_putenv("SDL_VIDEODRIVER=dummy");
#else
  setenv("SDL_VIDEODRIVER", "dummy", 1);
#endif

  smac_settings_defaults(&s);
  s.window_w = 640;
  s.window_h = 480;

  memset(&cfg, 0, sizeof(cfg));
  cfg.settings = &s;
  cfg.max_ticks = 5;
  cfg.pacing = SMAC_PACE_INSTANT;
  cfg.on_tick = hl_on_tick;
  cfg.on_render = hl_on_render;

  hl_tick_count = 0;
  hl_render_count = 0;
  hl_alpha_min = 1.0;
  hl_alpha_max = 0.0;

  ran = 999;
  CHECK(smac_platform_open_window(&s) == 0);
  CHECK(smac_platform_window() != NULL);
  CHECK(smac_platform_run(&cfg, &ran) == 0);
  CHECK(ran == 5);
  CHECK(hl_tick_count == 5);
  CHECK(hl_first_index == 0);
  CHECK(hl_last_index == 4);
  /* instant pacing skips all renderer output (no vsync waiting) */
  CHECK(hl_render_count == 0);

  /* a second boot/teardown cycle must work (SDL_Init/Quit is repeatable) */
  smac_platform_shutdown();
  CHECK(smac_platform_window() == NULL);
  CHECK(smac_platform_open_window(&s) == 0);
  cfg.max_ticks = 1;
  hl_tick_count = 0;
  ran = 999;
  CHECK(smac_platform_run(&cfg, &ran) == 0);
  CHECK(ran == 1);
  CHECK(hl_tick_count == 1);

  /* realtime pacing on the dummy driver (software fallback, no vsync): the
   * frame-start deltas must feed the accumulator, so 6 ticks at 60 Hz take
   * roughly 100 ms — regression guard against post-delay timestamping and
   * unthrottled spinning alike */
  {
    const double dt = 1.0 / 60.0;
    const double t0 = smac_platform_now_s();
    double dur;

    cfg.max_ticks = 6;
    cfg.pacing = SMAC_PACE_REALTIME;
    hl_tick_count = 0;
    hl_render_count = 0;
    ran = 999;
    CHECK(smac_platform_run(&cfg, &ran) == 0);
    CHECK(ran == 6);
    CHECK(hl_tick_count == 6);
    CHECK(hl_render_count >= 6);
    dur = smac_platform_now_s() - t0;
    CHECK(dur >= 5.0 * dt); /* paced, not instantaneous */
    CHECK(dur < 3.0);       /* and not starved by lost frame time */
  }

  smac_platform_shutdown();
  CHECK(smac_platform_window() == NULL);
}

int main(void)
{
  test_log();
  smac_log_set_level(SMAC_LOG_INFO);
  test_settings_defaults();
  test_settings_parse_valid();
  test_settings_clamp();
  test_settings_forward_compat();
  test_settings_file_io();
  test_tickloop();
  test_platform_run_headless();
  printf("platform: %d checks, %d failed\n", checks_run, checks_failed);
  return checks_failed ? 1 : 0;
}
