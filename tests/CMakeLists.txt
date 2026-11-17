# SPDX-License-Identifier: GPL-3.0-or-later
# ctest harness (L0-1/L0-2). Plain C11 tests, no framework: the CHECK macro
# returns nonzero on first failure (NDEBUG-safe, unlike assert()).
add_executable(test_components test_components.c)
target_include_directories(test_components PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_components PRIVATE
  smac_core smac_platform smac_render smac_fmt smac_sim smac_rules
  smac_ui smac_input smac_vfs smac_audio)
add_test(NAME components COMMAND test_components)

# L0-2: logging, settings INI (clamp/forward-compat), fixed-tick accumulator
# and the headless SDL-dummy window + main loop.
add_executable(test_platform test_platform.c)
target_include_directories(test_platform PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_platform PRIVATE smac_core smac_platform)
add_test(NAME platform COMMAND test_platform)
set_tests_properties(platform PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy")

# End-to-end: the real binary boots the window + fixed-tick loop on the SDL
# dummy driver and exits cleanly after --ticks.
add_test(NAME platform_ticks COMMAND $<TARGET_FILE:smacport> --ticks 7 --headless)
set_tests_properties(platform_ticks PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy")

# Family rule (AGENTS.md rule 4): C11 only — no C++ sources under src/ or tests/.
add_test(NAME no_cxx
  COMMAND ${CMAKE_COMMAND} -DSMAC_ROOT=${CMAKE_SOURCE_DIR}
          -P ${CMAKE_SOURCE_DIR}/cmake/no_cxx.cmake)

# Clean-room scan (AGENTS.md rule 1) as part of every ctest run, label "clean".
add_test(NAME check_clean
  COMMAND /bin/sh ${CMAKE_SOURCE_DIR}/tools/check-clean.sh ${CMAKE_SOURCE_DIR})
set_tests_properties(check_clean PROPERTIES LABELS "clean")

# perf-check anchor (label "perf", MASTER-PLAN §7): the VIM1S budget table must
# stay documented; real budget measurements attach to this label from L2 on.
add_test(NAME perf_budgets_documented
  COMMAND ${CMAKE_COMMAND} -DSMAC_ROOT=${CMAKE_SOURCE_DIR}
          -P ${CMAKE_SOURCE_DIR}/cmake/perf_budgets.cmake)
set_tests_properties(perf_budgets_documented PROPERTIES LABELS "perf")
