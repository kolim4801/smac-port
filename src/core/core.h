/* SPDX-License-Identifier: GPL-3.0-or-later */
/* smacport core: fixed-width types, checked containers, allocators, IDs,
 * explicit arithmetic/RNG, canonical hashes, diagnostics (MASTER-PLAN §3).
 * L0-1 skeleton: engine identity + module registry. */
#ifndef SMAC_CORE_H
#define SMAC_CORE_H

#include <stddef.h>

#define SMAC_VERSION "0.3.1"

/* Engine version string ("major.minor.patch"). */
const char *smac_version(void);

/* Module ids exactly as named in MASTER-PLAN.md §3, NULL-terminated. */
const char *const *smac_components(void);

/* Registry size (number of src/ modules; 10 at L0-1). */
size_t smac_component_count(void);

#endif
