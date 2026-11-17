/* SPDX-License-Identifier: GPL-3.0-or-later */
/* core diagnostics: levelled logging to stderr (or a test sink). */
#include "core/log.h"

#include <stdarg.h>
#include <string.h>

static smac_log_level g_level = SMAC_LOG_INFO;
static FILE *g_sink = NULL;

void smac_log_set_level(smac_log_level lvl)
{
  if ((int)lvl >= (int)SMAC_LOG_TRACE && (int)lvl <= (int)SMAC_LOG_ERROR)
    g_level = lvl;
}

smac_log_level smac_log_get_level(void)
{
  return g_level;
}

int smac_log_would_log(smac_log_level lvl)
{
  return (int)lvl >= (int)g_level;
}

void smac_log_set_sink(FILE *sink)
{
  g_sink = sink;
}

const char *smac_log_level_name(smac_log_level lvl)
{
  switch (lvl) {
  case SMAC_LOG_TRACE: return "TRACE";
  case SMAC_LOG_DEBUG: return "DEBUG";
  case SMAC_LOG_INFO:  return "INFO";
  case SMAC_LOG_WARN:  return "WARN";
  case SMAC_LOG_ERROR: return "ERROR";
  }
  return "?";
}

smac_log_level smac_log_level_from_str(const char *s, smac_log_level def)
{
  char buf[16];
  size_t n;

  if (s == NULL)
    return def;
  n = strlen(s);
  if (n == 0 || n >= sizeof(buf))
    return def;
  for (size_t i = 0; i < n; i++) {
    char c = s[i];
    if (c >= 'A' && c <= 'Z')
      c = (char)(c - 'A' + 'a');
    buf[i] = c;
  }
  buf[n] = '\0';
  if (strcmp(buf, "trace") == 0) return SMAC_LOG_TRACE;
  if (strcmp(buf, "debug") == 0) return SMAC_LOG_DEBUG;
  if (strcmp(buf, "info") == 0)  return SMAC_LOG_INFO;
  if (strcmp(buf, "warn") == 0 || strcmp(buf, "warning") == 0)
    return SMAC_LOG_WARN;
  if (strcmp(buf, "error") == 0 || strcmp(buf, "err") == 0)
    return SMAC_LOG_ERROR;
  return def;
}

void smac_log(smac_log_level lvl, const char *mod, const char *fmt, ...)
{
  va_list ap;
  FILE *out = g_sink ? g_sink : stderr;

  if (!smac_log_would_log(lvl))
    return;
  if (fmt == NULL)
    fmt = "";
  fprintf(out, "[%s] %s: ", smac_log_level_name(lvl), mod ? mod : "?");
  va_start(ap, fmt);
  vfprintf(out, fmt, ap);
  va_end(ap);
  fputc('\n', out);
}
