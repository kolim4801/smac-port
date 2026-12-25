/* SPDX-License-Identifier: GPL-3.0-or-later */
/* settings INI reader with clamping + forward compatibility (L0-2). Pure C11,
 * no SDL — parsing must stay usable headless and in tests. */
#include "platform/platform.h"
#include "core/log.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { SMAC_SETTINGS_LINE_MAX = 511 };
enum { SMAC_SETTINGS_FILE_MAX = 64 * 1024 };

static int eq_ci(const char *a, const char *b)
{
  while (*a != '\0' && *b != '\0') {
    char ca = *a, cb = *b;
    if (ca >= 'A' && ca <= 'Z')
      ca = (char)(ca - 'A' + 'a');
    if (cb >= 'A' && cb <= 'Z')
      cb = (char)(cb - 'A' + 'a');
    if (ca != cb)
      return 0;
    a++;
    b++;
  }
  return *a == '\0' && *b == '\0';
}

/* Strict integer: whole string, no trailing junk, no overflow. */
static int parse_ll(const char *v, long long *out)
{
  char *end;
  long long x;

  errno = 0;
  x = strtoll(v, &end, 10);
  if (errno != 0 || end == v || *end != '\0')
    return 0;
  *out = x;
  return 1;
}

static int parse_bool(const char *v, int *out)
{
  static const struct { const char *name; int val; } words[] = {
    { "0", 0 }, { "1", 1 },
    { "false", 0 }, { "true", 1 },
    { "no", 0 }, { "yes", 1 },
    { "off", 0 }, { "on", 1 },
  };
  for (size_t i = 0; i < sizeof(words) / sizeof(words[0]); i++)
    if (eq_ci(v, words[i].name)) {
      *out = words[i].val;
      return 1;
    }
  return 0;
}

static int32_t clamp_i32(long long x, long long lo, long long hi, const char *key)
{
  if (x < lo) {
    smac_log(SMAC_LOG_WARN, "settings", "%s: %lld below minimum %lld — clamped",
             key, x, lo);
    return (int32_t)lo;
  }
  if (x > hi) {
    smac_log(SMAC_LOG_WARN, "settings", "%s: %lld above maximum %lld — clamped",
             key, x, hi);
    return (int32_t)hi;
  }
  return (int32_t)x;
}

static void apply_bool(const char *val, int *field, const char *key)
{
  int b;
  if (parse_bool(val, &b))
    *field = b;
  else
    smac_log(SMAC_LOG_WARN, "settings", "%s: not a boolean (%s) — kept", key, val);
}

static void apply_ll(const char *val, long long lo, long long hi,
                     int32_t *field, const char *key)
{
  long long x;
  if (parse_ll(val, &x))
    *field = clamp_i32(x, lo, hi, key);
  else
    smac_log(SMAC_LOG_WARN, "settings", "%s: not an integer (%s) — kept", key, val);
}

static void apply(smac_settings *s, const char *sec, const char *key, const char *val)
{
  if (eq_ci(sec, "video")) {
    if (eq_ci(key, "width"))
      apply_ll(val, 320, 4096, &s->window_w, "video.width");
    else if (eq_ci(key, "height"))
      apply_ll(val, 320, 4096, &s->window_h, "video.height");
    else if (eq_ci(key, "fullscreen"))
      apply_bool(val, &s->fullscreen, "video.fullscreen");
    else if (eq_ci(key, "vsync"))
      apply_bool(val, &s->vsync, "video.vsync");
    else if (eq_ci(key, "shader_mode"))
      apply_ll(val, 0, 2, &s->shader_mode, "video.shader_mode");
    else if (eq_ci(key, "graphics_mode"))
      apply_ll(val, 0, 2, &s->graphics_mode, "video.graphics_mode");
    else if (eq_ci(key, "hd_pack")) {
      size_t n = strlen(val);
      if (n >= sizeof(s->hd_pack))
        n = sizeof(s->hd_pack) - 1;
      memcpy(s->hd_pack, val, n);
      s->hd_pack[n] = '\0';
    }
    else if (eq_ci(key, "ui_scale_pct"))
      apply_ll(val, 100, 200, &s->ui_scale_pct, "video.ui_scale_pct");
    /* unknown keys ignored: forward compatibility with future versions */
  } else if (eq_ci(sec, "game")) {
    if (eq_ci(key, "tick_hz")) {
      long long x;
      if (parse_ll(val, &x))
        s->tick_hz = (uint32_t)clamp_i32(x, 10, 240, "game.tick_hz");
      else
        smac_log(SMAC_LOG_WARN, "settings", "game.tick_hz: not an integer (%s) — kept", val);
    } else if (eq_ci(key, "max_catchup")) {
      long long x;
      if (parse_ll(val, &x))
        s->max_catchup = (uint32_t)clamp_i32(x, 1, 60, "game.max_catchup");
      else
        smac_log(SMAC_LOG_WARN, "settings", "game.max_catchup: not an integer (%s) — kept", val);
    } else if (eq_ci(key, "smart_ai"))
      apply_bool(val, &s->smart_ai, "game.smart_ai");
    else if (eq_ci(key, "bugfix_rules"))
      apply_bool(val, &s->bugfix_rules, "game.bugfix_rules");
  } else if (eq_ci(sec, "audio")) {
    if (eq_ci(key, "volume"))
      apply_ll(val, 0, 100, &s->audio_volume, "audio.volume");
  } else if (eq_ci(sec, "ui")) {
    if (eq_ci(key, "language")) {
      size_t n = strlen(val);
      if (n >= sizeof(s->language))
        n = sizeof(s->language) - 1;
      memcpy(s->language, val, n);
      s->language[n] = '\0';
    }
  } else if (eq_ci(sec, "input")) {
    if (eq_ci(key, "bindings")) {
      /* data-driven pad/key binding file (L0-4); empty keeps the defaults */
      size_t n = strlen(val);
      if (n >= sizeof(s->input_bindings))
        n = sizeof(s->input_bindings) - 1;
      memcpy(s->input_bindings, val, n);
      s->input_bindings[n] = '\0';
    } else if (eq_ci(key, "edge_scroll"))
      apply_bool(val, &s->edge_scroll, "input.edge_scroll");
  }
  /* unknown sections ignored: forward compatibility */
}

void smac_settings_parse(smac_settings *s, const char *text)
{
  const char *p = text;
  char section[32] = "";
  unsigned long line_no = 0;

  while (*p != '\0') {
    const char *eol = strchr(p, '\n');
    size_t len = eol ? (size_t)(eol - p) : strlen(p);
    char line[SMAC_SETTINGS_LINE_MAX + 1];
    char *q, *eq;

    line_no++;
    if (len >= sizeof(line)) {
      smac_log(SMAC_LOG_WARN, "settings", "line %lu too long — skipped", line_no);
      p = eol ? eol + 1 : p + len;
      continue;
    }
    memcpy(line, p, len);
    p = eol ? eol + 1 : p + len;
    line[len] = '\0';
    if (len > 0 && line[len - 1] == '\r')
      line[len - 1] = '\0';

    q = line;
    while (*q == ' ' || *q == '\t')
      q++;
    if (*q == '\0' || *q == ';' || *q == '#')
      continue;

    if (*q == '[') {
      char *close = strchr(q, ']');
      char *inner, *e;
      if (close == NULL) {
        smac_log(SMAC_LOG_WARN, "settings", "line %lu: unclosed section — skipped", line_no);
        continue;
      }
      *close = '\0';
      inner = q + 1;
      e = close;
      while (e > inner && (e[-1] == ' ' || e[-1] == '\t'))
        e--;
      *e = '\0';
      if (*inner == '\0') {
        smac_log(SMAC_LOG_WARN, "settings", "line %lu: empty section — skipped", line_no);
        continue;
      }
      snprintf(section, sizeof(section), "%s", inner);
      continue;
    }

    eq = strchr(q, '=');
    if (eq == NULL) {
      smac_log(SMAC_LOG_WARN, "settings", "line %lu: not key=value — skipped", line_no);
      continue;
    }
    *eq = '\0';
    {
      char *k = q, *ke = eq;
      char *v = eq + 1, *ve;
      while (ke > k && (ke[-1] == ' ' || ke[-1] == '\t'))
        ke--;
      *ke = '\0';
      while (*v == ' ' || *v == '\t')
        v++;
      ve = v + strlen(v);
      while (ve > v && (ve[-1] == ' ' || ve[-1] == '\t'))
        ve--;
      *ve = '\0';
      if (*k == '\0' || *v == '\0') {
        smac_log(SMAC_LOG_WARN, "settings", "line %lu: empty key or value — skipped", line_no);
        continue;
      }
      apply(s, section, k, v);
    }
  }
}

void smac_settings_defaults(smac_settings *s)
{
  memset(s, 0, sizeof(*s));
  s->window_w = 1024;
  s->window_h = 768;
  s->fullscreen = 0;
  s->vsync = 1;
  s->shader_mode = 0;
  s->graphics_mode = 2;
  s->ui_scale_pct = 100;
  s->tick_hz = 60;
  s->max_catchup = 5;
  s->smart_ai = 0;
  s->bugfix_rules = 0;
  s->audio_volume = 100;
  memcpy(s->language, "en", 3);
  s->edge_scroll = 0;
}

int smac_settings_load(smac_settings *s, const char *path)
{
  FILE *f;
  char buf[SMAC_SETTINGS_FILE_MAX + 1];
  size_t got;

  smac_settings_defaults(s);
  f = fopen(path, "rb");
  if (f == NULL) {
    if (errno == ENOENT) {
      smac_log(SMAC_LOG_INFO, "settings", "no file at %s — using defaults", path);
      return 0;
    }
    smac_log(SMAC_LOG_ERROR, "settings", "cannot open %s", path);
    return -1;
  }
  got = fread(buf, 1, sizeof(buf), f);
  if (ferror(f)) {
    smac_log(SMAC_LOG_ERROR, "settings", "read error on %s", path);
    fclose(f);
    return -1;
  }
  fclose(f);
  if (got > SMAC_SETTINGS_FILE_MAX) {
    smac_log(SMAC_LOG_ERROR, "settings", "%s too large (>%d bytes)", path,
             (int)SMAC_SETTINGS_FILE_MAX);
    return -1;
  }
  buf[got] = '\0';
  smac_settings_parse(s, buf);
  return 0;
}
