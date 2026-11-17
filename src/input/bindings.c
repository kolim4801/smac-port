/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Data-driven pad/key bindings: engine-owned trigger ids, INI-family text
 * grammar ("pad.a = select"), defaults overridable from the settings INI
 * ([input] bindings = file). Pure C11, no SDL. */
#include "input/input.h"
#include "core/log.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

enum { SMAC_BINDINGS_LINE_MAX = 127, SMAC_BINDINGS_FILE_MAX = 64 * 1024 };

static const struct { smac_command cmd; const char *name; } cmd_names[] = {
  { SMAC_CMD_NONE, "none" },
  { SMAC_CMD_CURSOR, "cursor" },
  { SMAC_CMD_CURSOR_UP, "cursor_up" },
  { SMAC_CMD_CURSOR_DOWN, "cursor_down" },
  { SMAC_CMD_CURSOR_LEFT, "cursor_left" },
  { SMAC_CMD_CURSOR_RIGHT, "cursor_right" },
  { SMAC_CMD_SELECT, "select" },
  { SMAC_CMD_CANCEL, "cancel" },
  { SMAC_CMD_CONTEXT, "context" },
  { SMAC_CMD_MENU, "menu" },
  { SMAC_CMD_NAV_BACK, "nav_back" },
  { SMAC_CMD_MAP_TOGGLE, "map_toggle" },
  { SMAC_CMD_PAN, "pan" },
  { SMAC_CMD_ZOOM, "zoom" },
  { SMAC_CMD_ZOOM_IN, "zoom_in" },
  { SMAC_CMD_ZOOM_OUT, "zoom_out" }
};

static const struct { smac_pad_button btn; const char *name; } pad_names[] = {
  { SMAC_PAD_A, "a" }, { SMAC_PAD_B, "b" }, { SMAC_PAD_X, "x" },
  { SMAC_PAD_Y, "y" }, { SMAC_PAD_BACK, "back" }, { SMAC_PAD_GUIDE, "guide" },
  { SMAC_PAD_START, "start" }, { SMAC_PAD_LEFTSTICK, "leftstick" },
  { SMAC_PAD_RIGHTSTICK, "rightstick" },
  { SMAC_PAD_LEFTSHOULDER, "leftshoulder" },
  { SMAC_PAD_RIGHTSHOULDER, "rightshoulder" },
  { SMAC_PAD_DPUP, "dpup" }, { SMAC_PAD_DPDOWN, "dpdown" },
  { SMAC_PAD_DPLEFT, "dpleft" }, { SMAC_PAD_DPRIGHT, "dpright" }
};

static const struct { smac_kb_key key; const char *name; } kb_names[] = {
  { SMAC_KB_ESCAPE, "escape" }, { SMAC_KB_RETURN, "return" },
  { SMAC_KB_BACKSPACE, "backspace" }, { SMAC_KB_SPACE, "space" },
  { SMAC_KB_M, "m" }, { SMAC_KB_UP, "up" }, { SMAC_KB_DOWN, "down" },
  { SMAC_KB_LEFT, "left" }, { SMAC_KB_RIGHT, "right" }
};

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

const char *smac_command_name(smac_command cmd)
{
  for (size_t i = 0; i < sizeof(cmd_names) / sizeof(cmd_names[0]); i++)
    if (cmd_names[i].cmd == cmd)
      return cmd_names[i].name;
  return NULL;
}

smac_command smac_command_from_name(const char *name)
{
  if (name == NULL)
    return SMAC_CMD_NONE;
  for (size_t i = 0; i < sizeof(cmd_names) / sizeof(cmd_names[0]); i++)
    if (eq_ci(name, cmd_names[i].name))
      return cmd_names[i].cmd;
  return SMAC_CMD_NONE;
}

const char *smac_pad_button_name(smac_pad_button btn)
{
  for (size_t i = 0; i < sizeof(pad_names) / sizeof(pad_names[0]); i++)
    if (pad_names[i].btn == btn)
      return pad_names[i].name;
  return NULL;
}

smac_pad_button smac_pad_button_from_name(const char *name)
{
  if (name == NULL)
    return SMAC_PAD_COUNT;
  for (size_t i = 0; i < sizeof(pad_names) / sizeof(pad_names[0]); i++)
    if (eq_ci(name, pad_names[i].name))
      return pad_names[i].btn;
  return SMAC_PAD_COUNT;
}

const char *smac_kb_key_name(smac_kb_key key)
{
  for (size_t i = 0; i < sizeof(kb_names) / sizeof(kb_names[0]); i++)
    if (kb_names[i].key == key)
      return kb_names[i].name;
  return NULL;
}

smac_kb_key smac_kb_key_from_name(const char *name)
{
  if (name == NULL)
    return SMAC_KB_COUNT;
  for (size_t i = 0; i < sizeof(kb_names) / sizeof(kb_names[0]); i++)
    if (eq_ci(name, kb_names[i].name))
      return kb_names[i].key;
  return SMAC_KB_COUNT;
}

void smac_bindings_defaults(smac_bindings *b)
{
  memset(b, 0, sizeof(*b));
  /* Pad: SMAC reference layout — A selects, B cancels, Y inspects; Start and
   * Guide open the menu, Back leaves the screen. Shoulders zoom, d-pad moves
   * the cursor (sticks are analog paths in the adapter, not bindable). */
  b->pad[SMAC_PAD_A] = SMAC_CMD_SELECT;
  b->pad[SMAC_PAD_B] = SMAC_CMD_CANCEL;
  b->pad[SMAC_PAD_Y] = SMAC_CMD_CONTEXT;
  b->pad[SMAC_PAD_BACK] = SMAC_CMD_NAV_BACK;
  b->pad[SMAC_PAD_GUIDE] = SMAC_CMD_MENU;
  b->pad[SMAC_PAD_START] = SMAC_CMD_MENU;
  b->pad[SMAC_PAD_LEFTSHOULDER] = SMAC_CMD_ZOOM_IN;
  b->pad[SMAC_PAD_RIGHTSHOULDER] = SMAC_CMD_ZOOM_OUT;
  b->pad[SMAC_PAD_DPUP] = SMAC_CMD_CURSOR_UP;
  b->pad[SMAC_PAD_DPDOWN] = SMAC_CMD_CURSOR_DOWN;
  b->pad[SMAC_PAD_DPLEFT] = SMAC_CMD_CURSOR_LEFT;
  b->pad[SMAC_PAD_DPRIGHT] = SMAC_CMD_CURSOR_RIGHT;
  /* Mouse+keyboard reference set (mouse buttons live in the adapter). */
  b->kb[SMAC_KB_ESCAPE] = SMAC_CMD_MENU;
  b->kb[SMAC_KB_RETURN] = SMAC_CMD_SELECT;
  b->kb[SMAC_KB_BACKSPACE] = SMAC_CMD_NAV_BACK;
  b->kb[SMAC_KB_SPACE] = SMAC_CMD_CANCEL;
  b->kb[SMAC_KB_M] = SMAC_CMD_MAP_TOGGLE;
  b->kb[SMAC_KB_UP] = SMAC_CMD_CURSOR_UP;
  b->kb[SMAC_KB_DOWN] = SMAC_CMD_CURSOR_DOWN;
  b->kb[SMAC_KB_LEFT] = SMAC_CMD_CURSOR_LEFT;
  b->kb[SMAC_KB_RIGHT] = SMAC_CMD_CURSOR_RIGHT;
}

static void apply_line(smac_bindings *b, unsigned long line_no, int pad,
                       const char *trigger, const char *cmdname)
{
  smac_command cmd = smac_command_from_name(cmdname);

  if (cmd == SMAC_CMD_NONE && !eq_ci(cmdname, "none")) {
    smac_log(SMAC_LOG_WARN, "bindings",
             "line %lu: unknown command \"%s\" — skipped", line_no, cmdname);
    return;
  }
  if (pad) {
    smac_pad_button btn = smac_pad_button_from_name(trigger);
    if (btn == SMAC_PAD_COUNT) {
      smac_log(SMAC_LOG_WARN, "bindings",
               "line %lu: unknown pad trigger \"%s\" — skipped", line_no,
               trigger);
      return;
    }
    b->pad[btn] = cmd;
  } else {
    smac_kb_key key = smac_kb_key_from_name(trigger);
    if (key == SMAC_KB_COUNT) {
      smac_log(SMAC_LOG_WARN, "bindings",
               "line %lu: unknown kb trigger \"%s\" — skipped", line_no,
               trigger);
      return;
    }
    b->kb[key] = cmd;
  }
}

void smac_bindings_parse(smac_bindings *b, const char *text)
{
  const char *p = text;
  int section_pad = -1; /* -1: no binding section seen yet */
  unsigned long line_no = 0;

  while (*p != '\0') {
    const char *eol = strchr(p, '\n');
    size_t len = eol ? (size_t)(eol - p) : strlen(p);
    char line[SMAC_BINDINGS_LINE_MAX + 1];
    char *q, *eq;

    line_no++;
    if (len >= sizeof(line)) {
      smac_log(SMAC_LOG_WARN, "bindings", "line %lu too long — skipped",
               line_no);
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
      char *inner;
      if (close == NULL) {
        smac_log(SMAC_LOG_WARN, "bindings", "line %lu: unclosed section",
                 line_no);
        continue;
      }
      *close = '\0';
      inner = q + 1;
      section_pad = eq_ci(inner, "pad") ? 1 : eq_ci(inner, "kb") ? 0 : -1;
      continue;
    }

    eq = strchr(q, '=');
    if (eq == NULL) {
      smac_log(SMAC_LOG_WARN, "bindings", "line %lu: not key=value — skipped",
               line_no);
      continue;
    }
    *eq = '\0';
    {
      char *k = q, *ke = eq;
      char *v = eq + 1, *ve;
      int pad;
      const char *trigger = k;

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
        smac_log(SMAC_LOG_WARN, "bindings",
                 "line %lu: empty key or value — skipped", line_no);
        continue;
      }
      /* "pad.a" / "kb.escape" prefixes; inside a [pad]/[kb] section the
       * prefix is optional. Unknown prefixes fall through to the section. */
      if (strncmp(k, "pad.", 4) == 0) {
        pad = 1;
        trigger = k + 4;
      } else if (strncmp(k, "kb.", 3) == 0) {
        pad = 0;
        trigger = k + 3;
      } else {
        pad = section_pad;
      }
      if (pad < 0) {
        smac_log(SMAC_LOG_WARN, "bindings",
                 "line %lu: no pad./kb. prefix or section — skipped", line_no);
        continue;
      }
      apply_line(b, line_no, pad, trigger, v);
    }
  }
}

int smac_bindings_load(smac_bindings *b, const char *path)
{
  FILE *f;
  char buf[SMAC_BINDINGS_FILE_MAX + 1];
  size_t got;

  f = fopen(path, "rb");
  if (f == NULL) {
    if (errno == ENOENT) {
      smac_log(SMAC_LOG_INFO, "bindings", "no file at %s — keeping defaults",
               path);
      return 0;
    }
    smac_log(SMAC_LOG_ERROR, "bindings", "cannot open %s", path);
    return -1;
  }
  got = fread(buf, 1, sizeof(buf), f);
  if (ferror(f)) {
    smac_log(SMAC_LOG_ERROR, "bindings", "read error on %s", path);
    fclose(f);
    return -1;
  }
  fclose(f);
  if (got > SMAC_BINDINGS_FILE_MAX) {
    smac_log(SMAC_LOG_ERROR, "bindings", "%s too large (>%d bytes)", path,
             (int)SMAC_BINDINGS_FILE_MAX);
    return -1;
  }
  buf[got] = '\0';
  smac_bindings_parse(b, buf);
  return 0;
}
