/* SPDX-License-Identifier: GPL-3.0-or-later */
/* smacport entry point. L0-2: settings INI + SDL2 window + fixed-tick loop;
 * --ticks N runs a deterministic, display-free smoke pass (SDL dummy driver). */
#define _POSIX_C_SOURCE 200809L
#include "core/core.h"
#include "core/log.h"
#include "platform/platform.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_banner(void)
{
  printf("smacport %s\n", smac_version());
  printf("modules:");
  for (size_t i = 0; i < smac_component_count(); i++)
    printf(" %s", smac_components()[i]);
  printf("\n");
}

static void usage(FILE *out)
{
  fprintf(out,
          "usage: smacport [options]\n"
          "  -v, --version      print version and exit\n"
          "  -h, --help         this help\n"
          "  --ticks N          run N fixed ticks, then exit (0 = until window quit)\n"
          "  --settings PATH    settings INI (default: ./smacport.ini if present)\n"
          "  --log-level L      trace|debug|info|warn|error (default: info; env SMAC_LOG)\n"
          "  --headless         force the SDL dummy video driver (no display needed)\n");
}

static int parse_u32(const char *s, uint32_t *out)
{
  char *end;
  unsigned long long v;

  if (*s == '\0')
    return 0;
  if (*s == '-') /* strtoull would silently negate unsigned input */
    return 0;
  errno = 0;
  v = strtoull(s, &end, 10);
  if (errno != 0 || *end != '\0' || v > 0xFFFFFFFFULL)
    return 0;
  *out = (uint32_t)v;
  return 1;
}

int main(int argc, char **argv)
{
  uint32_t ticks = 0;
  const char *settings_path = "smacport.ini";
  smac_log_level lvl = SMAC_LOG_INFO;
  int headless = 0;
  int have_log_level = 0;
  smac_settings s;
  smac_platform_cfg cfg;
  uint32_t ran = 0;

  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--version") == 0 || strcmp(argv[i], "-v") == 0) {
      printf("%s\n", smac_version());
      return 0;
    }
    if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
      usage(stdout);
      return 0;
    }
    if (strcmp(argv[i], "--headless") == 0) {
      headless = 1;
      continue;
    }
    if (i + 1 >= argc) {
      fprintf(stderr, "smacport: %s needs a value\n", argv[i]);
      usage(stderr);
      return 2;
    }
    if (strcmp(argv[i], "--ticks") == 0) {
      if (!parse_u32(argv[++i], &ticks)) {
        fprintf(stderr, "smacport: invalid tick count: %s\n", argv[i]);
        return 2;
      }
      continue;
    }
    if (strcmp(argv[i], "--settings") == 0) {
      settings_path = argv[++i];
      continue;
    }
    if (strcmp(argv[i], "--log-level") == 0) {
      const char *v = argv[++i];
      if (strcmp(v, "trace") != 0 && strcmp(v, "debug") != 0 &&
          strcmp(v, "info") != 0 && strcmp(v, "warn") != 0 &&
          strcmp(v, "warning") != 0 && strcmp(v, "error") != 0) {
        fprintf(stderr, "smacport: invalid log level: %s\n", v);
        return 2;
      }
      lvl = smac_log_level_from_str(v, SMAC_LOG_INFO);
      have_log_level = 1;
      continue;
    }
    fprintf(stderr, "smacport: unknown option: %s\n", argv[i]);
    usage(stderr);
    return 2;
  }

  if (have_log_level)
    smac_log_set_level(lvl);
  else {
    const char *e = getenv("SMAC_LOG");
    if (e != NULL)
      smac_log_set_level(smac_log_level_from_str(e, SMAC_LOG_INFO));
  }
  if (headless)
    setenv("SDL_VIDEODRIVER", "dummy", 1);

  if (smac_settings_load(&s, settings_path) != 0)
    return 1;

  print_banner();

  memset(&cfg, 0, sizeof(cfg));
  cfg.settings = &s;
  cfg.max_ticks = ticks;
  cfg.pacing = ticks > 0 ? SMAC_PACE_INSTANT : SMAC_PACE_REALTIME;

  if (smac_platform_run(&cfg, &ran) != 0)
    return 1;
  printf("ticks=%u\n", (unsigned)ran);
  return 0;
}
