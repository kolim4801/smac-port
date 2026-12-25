/* SPDX-License-Identifier: GPL-3.0-or-later */
/* L0-1 gate: the src/ skeleton mirrors MASTER-PLAN.md §3 — engine identity,
 * module registry and per-module id functions stay in sync with the plan. */
#include "audio/audio.h"
#include "core/core.h"
#include "fmt/fmt.h"
#include "input/input.h"
#include "platform/platform.h"
#include "render/render.h"
#include "rules/rules.h"
#include "sim/sim.h"
#include "ui/ui.h"
#include "vfs/vfs.h"

#include <stdio.h>
#include <string.h>

/* Plain C11, no framework: return nonzero on first failure (NDEBUG-safe,
 * unlike assert()). */
static int checks_run = 0;
#define CHECK(cond)                                                        \
  do {                                                                     \
    checks_run++;                                                          \
    if (!(cond)) {                                                         \
      fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
      return 1;                                                            \
    }                                                                      \
  } while (0)

int main(void)
{
  static const char *const expected[] = {
    "core", "platform", "render", "fmt", "sim", "rules",
    "ui", "input", "vfs", "audio",
  };
  const size_t expected_count =
    sizeof(expected) / sizeof(expected[0]);

  CHECK(strcmp(smac_version(), SMAC_VERSION) == 0);
  CHECK(strcmp(smac_version(), "0.3.0") == 0);

  CHECK(smac_component_count() == expected_count);
  const char *const *comps = smac_components();
  for (size_t i = 0; i < expected_count; i++) {
    CHECK(comps[i] != NULL);
    CHECK(strcmp(comps[i], expected[i]) == 0);
  }
  CHECK(comps[expected_count] == NULL);

  /* Per-module id functions must report the registry name verbatim. */
  CHECK(strcmp(smac_platform_component(), "platform") == 0);
  CHECK(strcmp(smac_render_component(), "render") == 0);
  CHECK(strcmp(smac_fmt_component(), "fmt") == 0);
  CHECK(strcmp(smac_sim_component(), "sim") == 0);
  CHECK(strcmp(smac_rules_component(), "rules") == 0);
  CHECK(strcmp(smac_ui_component(), "ui") == 0);
  CHECK(strcmp(smac_input_component(), "input") == 0);
  CHECK(strcmp(smac_vfs_component(), "vfs") == 0);
  CHECK(strcmp(smac_audio_component(), "audio") == 0);

  printf("components: %zu checks OK\n", (size_t)checks_run);
  return 0;
}
