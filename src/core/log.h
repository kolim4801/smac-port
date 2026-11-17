/* SPDX-License-Identifier: GPL-3.0-or-later */
/* core diagnostics (MASTER-PLAN.md §3): levelled stderr logging. Single-threaded
 * engine at L0 — no locking; callers serialise log traffic via the main loop. */
#ifndef SMAC_CORE_LOG_H
#define SMAC_CORE_LOG_H

#include <stdio.h>

typedef enum {
  SMAC_LOG_TRACE = 0,
  SMAC_LOG_DEBUG = 1,
  SMAC_LOG_INFO = 2,
  SMAC_LOG_WARN = 3,
  SMAC_LOG_ERROR = 4,
} smac_log_level;

/* Runtime filter: messages below the level are dropped (default: INFO). */
void smac_log_set_level(smac_log_level lvl);
smac_log_level smac_log_get_level(void);
int smac_log_would_log(smac_log_level lvl);

/* Redirect output for tests/tools; NULL restores stderr. */
void smac_log_set_sink(FILE *sink);

const char *smac_log_level_name(smac_log_level lvl);

/* Forward-compatible parse: unknown strings yield `def`, never fail. */
smac_log_level smac_log_level_from_str(const char *s, smac_log_level def);

void smac_log(smac_log_level lvl, const char *mod, const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 3, 4)))
#endif
    ;

#endif
