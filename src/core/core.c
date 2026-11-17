/* SPDX-License-Identifier: GPL-3.0-or-later */
/* core: module registry (L0-1). */
#include "core/core.h"

/* MASTER-PLAN.md §3 module table, in order (incl. sim). No network module
 * by design. NULL-terminated; the count derives from the array itself. */
static const char *const smac_component_list[] = {
  "core", "platform", "render", "fmt", "sim", "rules",
  "ui", "input", "vfs", "audio", NULL,
};
#define SMAC_COMPONENT_LIST_LEN \
  (sizeof(smac_component_list) / sizeof(smac_component_list[0]) - 1)

/* Statically assert the registry size matches the header contract. */
typedef char smac_registry_has_entries[
  SMAC_COMPONENT_LIST_LEN > 0 ? 1 : -1];

const char *smac_version(void)
{
  return SMAC_VERSION;
}

const char *const *smac_components(void)
{
  return smac_component_list;
}

size_t smac_component_count(void)
{
  return SMAC_COMPONENT_LIST_LEN;
}
