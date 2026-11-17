/* SPDX-License-Identifier: GPL-3.0-or-later */
/* smacport entry point. L0-1 skeleton: engine identity only — the SDL2
 * window + fixed-tick loop land with the L0-2 platform slice. */
#include "core/core.h"

#include <stdio.h>
#include <string.h>

static void print_banner(void)
{
  printf("smacport %s\n", smac_version());
  printf("modules:");
  for (size_t i = 0; i < smac_component_count(); i++)
    printf(" %s", smac_components()[i]);
  printf("\n");
}

int main(int argc, char **argv)
{
  if (argc > 1 && (strcmp(argv[1], "--version") == 0 ||
                   strcmp(argv[1], "-v") == 0)) {
    printf("%s\n", smac_version());
    return 0;
  }
  print_banner();
  return 0;
}
