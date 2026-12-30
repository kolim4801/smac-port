# SPDX-License-Identifier: GPL-3.0-or-later
# ctest harness (L0-1/L0-2/L0-3). Plain C11 tests, no framework: the CHECK macro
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

# L0-3 gate (MASTER-PLAN §8): the deterministic test-pattern scene renders
# via BOTH present paths (GLES2 + software rasterizer) at 640x480 and
# 800x600, bit-exact (probes + full-frame cross-path compare). Part 1 runs
# the pure software rasterizer with no SDL video; part 2 drives both
# backends through SDL — the offscreen video driver gives the opengles2
# path a real EGL context headless (llvmpipe), dummy has none (AUTO->soft).
add_executable(test_render test_render.c)
target_include_directories(test_render PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_render PRIVATE smac_render smac_core PkgConfig::SDL2)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_test(NAME render COMMAND test_render)
  # ASAN_OPTIONS=detect_leaks=0: bringing up EGL/llvmpipe (offscreen GLES2)
  # leaves one-time Mesa driver allocations past SDL_Quit — LSan sees only
  # those (<unknown module>, no engine frames). ASan memory-bug checks stay on.
  set_tests_properties(render PROPERTIES
    ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0")

  # End-to-end: the real binary creates the GLES2 backend on an offscreen EGL
  # window (--render parsing, platform window handoff, clean teardown).
  add_test(NAME render_e2e_gles2
    COMMAND $<TARGET_FILE:smacport> --ticks 2 --render gles2)
  set_tests_properties(render_e2e_gles2 PROPERTIES
    ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0")
endif()

# L0-4: seat registry (active-player authority, handover epoch, hotplug slot
# recycling), data-driven bindings, pure touch recognizer and the SDL adapter.
# Events are synthesized in-process on the dummy driver — no hardware needed.
add_executable(test_input test_input.c)
target_include_directories(test_input PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_input PRIVATE smac_input smac_core PkgConfig::SDL2 ${SMAC_MATH_LIB})
add_test(NAME input COMMAND test_input)
set_tests_properties(input PROPERTIES
  ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")

# L0-5 gate (MASTER-PLAN §5, AGENTS.md rule 6, family D-009): canonical
# FNV-1a/64 field hashes (published vectors), seedable combat RNG stream and
# the same scripted input sequence through the REAL input layer hashing
# bit-identical across runs — any input/seed/tick/handover change diverges.
add_executable(test_replay test_replay.c)
target_include_directories(test_replay PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_replay PRIVATE smac_core smac_input PkgConfig::SDL2)
add_test(NAME replay COMMAND test_replay)
set_tests_properties(replay PROPERTIES
  ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")

# L0-5 engine level: --replay N drives the fixed synthetic script (inputs +
# hotseat handover + seeded combat rolls) through the real binary N times;
# every pass must yield the identical digest (exit 0) — headless by design.
add_test(NAME replay_e2e COMMAND $<TARGET_FILE:smacport> --replay 8)
set_tests_properties(replay_e2e PROPERTIES
  ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")

# Family rule (AGENTS.md rule 4): C11 only — no C++ sources under src/ or tests/.
add_test(NAME no_cxx
  COMMAND ${CMAKE_COMMAND} -DSMAC_ROOT=${CMAKE_SOURCE_DIR}
          -P ${CMAKE_SOURCE_DIR}/cmake/no_cxx.cmake)

# Clean-room scan (AGENTS.md rule 1) as part of every ctest run, label "clean".
if(EXISTS "${CMAKE_SOURCE_DIR}/.git")
  add_test(NAME check_clean
    COMMAND /bin/sh ${CMAKE_SOURCE_DIR}/tools/check-clean.sh ${CMAKE_SOURCE_DIR})
  set_tests_properties(check_clean PROPERTIES LABELS "clean")
endif()

# perf-check anchor (label "perf", MASTER-PLAN §7): the VIM1S budget table must
# stay documented; real budget measurements attach to this label from L2 on.
add_test(NAME perf_budgets_documented
  COMMAND ${CMAKE_COMMAND} -DSMAC_ROOT=${CMAKE_SOURCE_DIR}
          -P ${CMAKE_SOURCE_DIR}/cmake/perf_budgets.cmake)
set_tests_properties(perf_budgets_documented PROPERTIES LABELS "perf")

# L1-VFS: FIPS 180-4 SHA-256 vectors, immutable base+overlay VFS, traversal/symlink/collision rejection.
add_executable(test_vfs test_vfs.c)
target_include_directories(test_vfs PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_vfs PRIVATE
  SMAC_REPO_ROOT="${CMAKE_SOURCE_DIR}"
  SMAC_TEST_SCRATCH_DIR="${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(test_vfs PRIVATE smac_vfs smac_core)
add_test(NAME vfs COMMAND test_vfs)
set_tests_properties(vfs PROPERTIES TIMEOUT 180)

# L5-05: all decoder/loader rejections and populated output preservation;
# bounded synthetic inputs only, with leak checks enabled.
add_executable(test_malformed test_malformed.c)
target_include_directories(test_malformed PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_options(test_malformed PRIVATE -std=c11 -Wall -Wextra -Wpedantic -Werror)
target_link_libraries(test_malformed PRIVATE
  smac_sim smac_render smac_audio smac_rules smac_fmt smac_vfs smac_core ${SMAC_MATH_LIB})
add_test(NAME malformed COMMAND test_malformed)
set_tests_properties(malformed PROPERTIES TIMEOUT 180)

# L1-PCX: bounded ZSoft v5 8-bpp RLE PCX decoder and opt-in 760-file corpus test.
add_executable(test_pcx test_pcx.c)
target_include_directories(test_pcx PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_pcx PRIVATE smac_fmt smac_vfs smac_core)
add_test(NAME pcx COMMAND test_pcx)
set_tests_properties(pcx PROPERTIES TIMEOUT 180)

# L1-RULES: section text parser and data-driven SMAC/SMAX rules loader.
add_executable(test_rules test_rules.c)
target_include_directories(test_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_rules PRIVATE
  SMAC_TEST_SCRATCH_DIR="${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(test_rules PRIVATE smac_rules smac_fmt smac_vfs smac_core)
add_test(NAME rules COMMAND test_rules)
set_tests_properties(rules PROPERTIES TIMEOUT 180)

# L1-MAP: bounded TERRANMAP .MP reader and opt-in 4-map owner corpus test.
add_executable(test_map test_map.c)
target_include_directories(test_map PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_map PRIVATE smac_fmt smac_vfs smac_core)
add_test(NAME map COMMAND test_map)
set_tests_properties(map PROPERTIES TIMEOUT 180)

# L1-WAV: bounded RIFF PCM WAV decoder and opt-in 354-file corpus test.
add_executable(test_wav test_wav.c)
target_include_directories(test_wav PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_wav PRIVATE smac_fmt smac_vfs smac_core)
add_test(NAME wav COMMAND test_wav)
set_tests_properties(wav PROPERTIES TIMEOUT 180)

# L1-FLC: bounded streaming Autodesk FLC (0xAF12) decoder and opt-in 37-file corpus test.
add_executable(test_flc test_flc.c)
target_include_directories(test_flc PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_flc PRIVATE smac_fmt smac_vfs smac_core)
add_test(NAME flc COMMAND test_flc)
set_tests_properties(flc PROPERTIES TIMEOUT 180)

# L1-MP3: bounded runtime-dlopen MP3 voice decoder and opt-in 154-file corpus test.
add_executable(test_mp3 test_mp3.c)
if(SMAC_USE_LIBAV_CODEC)
  target_compile_definitions(test_mp3 PRIVATE SMAC_BUILD_LIBAV=1)
endif()
target_include_directories(test_mp3 PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_mp3 PRIVATE smac_fmt smac_vfs smac_core)
add_test(NAME mp3 COMMAND test_mp3)
add_test(NAME mp3_unavailable COMMAND test_mp3)
set_tests_properties(mp3_unavailable PROPERTIES TIMEOUT 180 ENVIRONMENT "SMAC_DISABLE_LIBAV=1;SMAC_REQUIRE_LIBAV=0;SMAC_ALLOW_UNAVAILABLE_OWNER=1")
if(SMAC_CTEST_REQUIRE_LIBAV_CODEC)
  set_tests_properties(mp3 PROPERTIES TIMEOUT 180 ENVIRONMENT "SMAC_DISABLE_LIBAV=0;SMAC_REQUIRE_LIBAV=1")
else()
  set_tests_properties(mp3 PROPERTIES TIMEOUT 180)
endif()

# L1-WVE: bounded runtime-dlopen EA WVE movie decoder and opt-in 61-file corpus test.
add_executable(test_wve test_wve.c)
if(SMAC_USE_LIBAV_FORMAT)
  target_compile_definitions(test_wve PRIVATE SMAC_BUILD_LIBAV_FORMAT=1)
endif()
target_include_directories(test_wve PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_wve PRIVATE smac_fmt smac_vfs smac_core ${SMAC_MATH_LIB})
add_test(NAME wve COMMAND test_wve)
add_test(NAME wve_unavailable COMMAND test_wve)
set_tests_properties(wve_unavailable PROPERTIES TIMEOUT 180 ENVIRONMENT "SMAC_DISABLE_LIBAV=1;SMAC_REQUIRE_LIBAV=0;SMAC_ALLOW_UNAVAILABLE_OWNER=1")
if(SMAC_CTEST_REQUIRE_LIBAV_FORMAT)
  set_tests_properties(wve PROPERTIES TIMEOUT 180 ENVIRONMENT "SMAC_DISABLE_LIBAV=0;SMAC_REQUIRE_LIBAV=1")
else()
  set_tests_properties(wve PROPERTIES TIMEOUT 180)
endif()

# L1-TTF: bounded runtime-dlopen FreeType TTF loader and opt-in 5-file corpus test.
add_executable(test_ttf test_ttf.c)
if(SMAC_USE_FREETYPE)
  target_compile_definitions(test_ttf PRIVATE SMAC_BUILD_FREETYPE=1)
endif()
target_include_directories(test_ttf PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_ttf PRIVATE smac_fmt smac_vfs smac_core)
add_test(NAME ttf COMMAND test_ttf)
if(SMAC_CTEST_REQUIRE_FREETYPE)
  set_tests_properties(ttf PROPERTIES TIMEOUT 180 ENVIRONMENT "SMAC_REQUIRE_FREETYPE=1")
else()
  set_tests_properties(ttf PROPERTIES TIMEOUT 180)
endif()

# L1-AMB: bounded AMB ambient audio/MIDI container reader and opt-in 8-file corpus test.
add_executable(test_amb test_amb.c)
target_include_directories(test_amb PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_amb PRIVATE smac_fmt smac_vfs smac_core)
add_test(NAME amb COMMAND test_amb)
set_tests_properties(amb PROPERTIES TIMEOUT 180)

# L1-CVR: bounded Caviar CVR 3D voxel unit reader and opt-in 140-file corpus test.
add_executable(test_cvr test_cvr.c)
target_include_directories(test_cvr PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_cvr PRIVATE smac_fmt smac_vfs smac_core ${SMAC_MATH_LIB})
add_test(NAME cvr COMMAND test_cvr)
set_tests_properties(cvr PROPERTIES TIMEOUT 180)

# L1-SAV: bounded TERRAN v86 scenario (.SC) and savegame (.sav) reader and opt-in corpus tests.
add_executable(test_sav test_sav.c)
target_include_directories(test_sav PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_sav PRIVATE smac_fmt smac_vfs smac_core)
add_test(NAME sav COMMAND test_sav)
set_tests_properties(sav PROPERTIES TIMEOUT 180)

# L2-SIM: deterministic authoritative world simulation, movement/ZOC, combat, bases, and native checkpoints.
add_executable(test_sim test_sim.c)
target_include_directories(test_sim PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_sim PRIVATE smac_sim smac_rules smac_fmt smac_vfs smac_core)
add_test(NAME sim COMMAND test_sim)
set_tests_properties(sim PROPERTIES TIMEOUT 180)
add_executable(test_diplomacy test_diplomacy.c)
target_include_directories(test_diplomacy PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_diplomacy PRIVATE smac_sim smac_rules smac_fmt smac_vfs smac_core)
add_test(NAME diplomacy COMMAND test_diplomacy)
set_tests_properties(diplomacy PROPERTIES TIMEOUT 180)
add_executable(test_probe test_probe.c)
target_include_directories(test_probe PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_probe PRIVATE smac_sim smac_rules smac_fmt smac_vfs smac_core)
add_test(NAME probe COMMAND test_probe)
set_tests_properties(probe PROPERTIES TIMEOUT 180)

add_executable(test_ai test_ai.c)
target_include_directories(test_ai PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_ai PRIVATE smac_sim smac_rules smac_fmt smac_vfs smac_core)
add_test(NAME ai COMMAND test_ai)

add_executable(test_victory test_victory.c)
target_include_directories(test_victory PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_victory PRIVATE smac_sim smac_rules smac_fmt smac_vfs smac_core)
add_test(NAME victory COMMAND test_victory)
set_tests_properties(victory PROPERTIES TIMEOUT 180)

add_executable(test_factions test_factions.c)
target_include_directories(test_factions PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_factions PRIVATE smac_sim smac_rules smac_fmt smac_vfs smac_core)
add_test(NAME factions COMMAND test_factions)
set_tests_properties(factions PROPERTIES TIMEOUT 180)

# L2-ISO: isometric map + CVR voxel renderer bit-exact across soft and gles2, fog-of-war, and picking.
add_executable(test_iso_render test_iso_render.c)
target_include_directories(test_iso_render PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_iso_render PRIVATE smac_render smac_sim smac_rules smac_fmt smac_vfs smac_core PkgConfig::SDL2 ${SMAC_MATH_LIB})
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_test(NAME iso_render COMMAND test_iso_render)
  set_tests_properties(iso_render PROPERTIES
    TIMEOUT 180
    ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0")
endif()

# L2-UI: interactive playable map/base/menu UI across mouse+kb, controller, and touch plus 6-human hotseat handover curtain.
add_executable(test_game_ui test_game_ui.c)
target_include_directories(test_game_ui PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_game_ui PRIVATE smac_ui smac_sim smac_render smac_rules smac_fmt smac_vfs smac_input smac_core ${SMAC_MATH_LIB})
add_test(NAME game_ui COMMAND test_game_ui)
set_tests_properties(game_ui PROPERTIES TIMEOUT 180)

add_executable(test_hotseat test_hotseat.c)
target_include_directories(test_hotseat PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_hotseat PRIVATE smac_ui smac_sim smac_render smac_rules smac_fmt smac_vfs smac_input smac_core PkgConfig::SDL2 ${SMAC_MATH_LIB})
add_test(NAME hotseat COMMAND test_hotseat)
set_tests_properties(hotseat PROPERTIES
  TIMEOUT 180
  ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")

# L5-04: exceptional hotseat flows, with no window or driver initialization.
add_executable(test_hotseat_flows test_hotseat_flows.c)
target_include_directories(test_hotseat_flows PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_hotseat_flows PRIVATE smac_ui smac_sim smac_render smac_audio smac_rules smac_fmt smac_vfs smac_input smac_core ${SMAC_MATH_LIB})
add_test(NAME hotseat_flows COMMAND test_hotseat_flows)
set_tests_properties(hotseat_flows PROPERTIES TIMEOUT 180)

# L2-PERF: VIM1S §7 software pan frame time, command latency, round time, RSS, and voxel cache ceiling gate.
add_executable(test_perf_l2 test_perf_l2.c)
target_include_directories(test_perf_l2 PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_perf_l2 PRIVATE smac_ui smac_sim smac_render smac_rules smac_fmt smac_vfs smac_input smac_core ${SMAC_MATH_LIB})
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_test(NAME perf_l2 COMMAND test_perf_l2)
  set_tests_properties(perf_l2 PROPERTIES LABELS "perf" TIMEOUT 180 RUN_SERIAL TRUE)
endif()

add_executable(test_worldgen test_worldgen.c)
target_include_directories(test_worldgen PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_worldgen PRIVATE smac_sim smac_rules smac_fmt smac_vfs smac_core)
add_test(NAME worldgen COMMAND test_worldgen)
set_tests_properties(worldgen PROPERTIES TIMEOUT 180)

add_executable(test_l3_gate test_l3_gate.c)
target_include_directories(test_l3_gate PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_l3_gate PRIVATE smac_ui smac_sim smac_render smac_rules smac_fmt smac_vfs smac_input smac_core ${SMAC_MATH_LIB})
add_test(NAME l3_gate COMMAND test_l3_gate)
set_tests_properties(l3_gate PROPERTIES TIMEOUT 180)

add_executable(test_expansion_factions test_expansion_factions.c)
target_include_directories(test_expansion_factions PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_expansion_factions PRIVATE smac_sim smac_rules smac_fmt smac_vfs smac_core)
add_test(NAME expansion_factions COMMAND test_expansion_factions)
set_tests_properties(expansion_factions PROPERTIES TIMEOUT 180)

add_executable(test_expansion_world test_expansion_world.c)
target_include_directories(test_expansion_world PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_expansion_world PRIVATE smac_sim smac_rules smac_fmt smac_vfs smac_core)
add_test(NAME expansion_world COMMAND test_expansion_world)
set_tests_properties(expansion_world PROPERTIES TIMEOUT 180)

add_executable(test_expansion_components test_expansion_components.c)
target_include_directories(test_expansion_components PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_expansion_components PRIVATE smac_sim smac_rules smac_fmt smac_vfs smac_core)
add_test(NAME expansion_components COMMAND test_expansion_components)
set_tests_properties(expansion_components PROPERTIES TIMEOUT 180)

add_executable(test_expansion_facilities test_expansion_facilities.c)
target_include_directories(test_expansion_facilities PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_expansion_facilities PRIVATE smac_sim smac_rules smac_fmt smac_vfs smac_core)
add_test(NAME expansion_facilities COMMAND test_expansion_facilities)
set_tests_properties(expansion_facilities PROPERTIES TIMEOUT 180)

add_executable(test_parity_complete test_parity_complete.c)
target_include_directories(test_parity_complete PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_parity_complete PRIVATE smac_sim smac_rules smac_fmt smac_vfs smac_core)
add_test(NAME parity_complete COMMAND test_parity_complete)
set_tests_properties(parity_complete PROPERTIES TIMEOUT 180)

add_executable(test_liberation_victory test_liberation_victory.c)
target_include_directories(test_liberation_victory PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_liberation_victory PRIVATE smac_sim smac_rules smac_fmt smac_vfs smac_core)
add_test(NAME liberation_victory COMMAND test_liberation_victory)
set_tests_properties(liberation_victory PROPERTIES TIMEOUT 180)

add_executable(test_editor test_editor.c)
target_include_directories(test_editor PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_editor PRIVATE smac_ui smac_sim smac_render smac_rules smac_fmt smac_vfs smac_input smac_core ${SMAC_MATH_LIB})
add_test(NAME editor COMMAND test_editor)
set_tests_properties(editor PROPERTIES TIMEOUT 180)

add_executable(test_editor_input test_editor_input.c)
target_include_directories(test_editor_input PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_editor_input PRIVATE smac_ui smac_sim smac_render smac_rules smac_fmt smac_vfs smac_input smac_core ${SMAC_MATH_LIB})
add_test(NAME editor_input COMMAND test_editor_input)
set_tests_properties(editor_input PROPERTIES TIMEOUT 180)

add_executable(test_scenarios test_scenarios.c)
target_include_directories(test_scenarios PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_scenarios PRIVATE smac_ui smac_sim smac_render smac_rules smac_fmt smac_vfs smac_input smac_core ${SMAC_MATH_LIB})
add_test(NAME scenarios COMMAND test_scenarios)
set_tests_properties(scenarios PROPERTIES TIMEOUT 180)

add_executable(test_sav_interchange test_sav_interchange.c)
target_include_directories(test_sav_interchange PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_sav_interchange PRIVATE smac_sim smac_rules smac_fmt smac_vfs smac_core ${SMAC_MATH_LIB})
add_test(NAME sav_interchange COMMAND test_sav_interchange)
set_tests_properties(sav_interchange PROPERTIES TIMEOUT 180)

add_executable(test_visual_parity test_visual_parity.c)
target_include_directories(test_visual_parity PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_visual_parity PRIVATE smac_ui smac_sim smac_render smac_rules smac_fmt smac_vfs smac_input smac_core PkgConfig::SDL2 ${SMAC_MATH_LIB})
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_test(NAME visual_parity COMMAND test_visual_parity)
  set_tests_properties(visual_parity PROPERTIES
    TIMEOUT 180
    ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0")
endif()

add_executable(test_audio test_audio.c)
target_include_directories(test_audio PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_audio PRIVATE smac_ui smac_sim smac_render smac_audio smac_rules smac_fmt smac_vfs smac_input smac_core ${SMAC_MATH_LIB})
add_test(NAME audio COMMAND test_audio)
if(SMAC_CTEST_REQUIRE_LIBAV_CODEC)
  set_tests_properties(audio PROPERTIES TIMEOUT 180 ENVIRONMENT "SMAC_REQUIRE_LIBAV=1")
else()
  set_tests_properties(audio PROPERTIES TIMEOUT 180)
endif()

add_executable(test_immersion test_immersion.c)
target_include_directories(test_immersion PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_immersion PRIVATE
  smac_ui smac_sim smac_render smac_audio smac_rules smac_fmt smac_vfs
  smac_input smac_core ${SMAC_MATH_LIB})
add_test(NAME immersion COMMAND test_immersion)
set_tests_properties(immersion PROPERTIES TIMEOUT 180)

add_executable(test_movies test_movies.c)
target_include_directories(test_movies PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_movies PRIVATE smac_ui smac_sim smac_render smac_audio smac_rules smac_fmt smac_vfs smac_input smac_core ${SMAC_MATH_LIB})
add_test(NAME movies COMMAND test_movies)
if(SMAC_CTEST_REQUIRE_LIBAV_FORMAT)
  set_tests_properties(movies PROPERTIES TIMEOUT 180 ENVIRONMENT "SMAC_REQUIRE_LIBAV=1")
else()
  set_tests_properties(movies PROPERTIES TIMEOUT 180)
endif()

add_executable(test_catalogue_audit test_catalogue_audit.c)
target_include_directories(test_catalogue_audit PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_catalogue_audit PRIVATE smac_ui smac_sim smac_render smac_audio smac_rules smac_fmt smac_vfs smac_input smac_core ${SMAC_MATH_LIB})
add_test(NAME catalogue_audit COMMAND test_catalogue_audit)

add_executable(test_long_game test_long_game.c)
target_include_directories(test_long_game PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_long_game PRIVATE smac_sim smac_rules smac_fmt smac_vfs smac_core ${SMAC_MATH_LIB})
add_test(NAME long_game COMMAND test_long_game)

add_executable(test_parity_matrix test_parity_matrix.c)
target_include_directories(test_parity_matrix PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_parity_matrix PRIVATE smac_ui smac_sim smac_render smac_audio smac_rules smac_fmt smac_vfs smac_input smac_core PkgConfig::SDL2 ${SMAC_MATH_LIB})
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_test(NAME parity_matrix COMMAND test_parity_matrix)
  set_tests_properties(parity_matrix PROPERTIES
    TIMEOUT 180
    ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0")
endif()

add_executable(test_qol_mods test_qol_mods.c)
target_include_directories(test_qol_mods PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_qol_mods PRIVATE
  SMAC_TEST_SCRATCH_DIR="${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(test_qol_mods PRIVATE
  smac_ui smac_sim smac_render smac_audio smac_rules smac_fmt smac_vfs smac_input smac_core ${SMAC_MATH_LIB})
add_test(NAME qol_mods COMMAND test_qol_mods)
set_tests_properties(qol_mods PROPERTIES TIMEOUT 180)

add_executable(test_smart_ai test_smart_ai.c)
target_include_directories(test_smart_ai PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_smart_ai PRIVATE smac_sim smac_rules smac_fmt smac_vfs smac_core ${SMAC_MATH_LIB})
add_test(NAME smart_ai COMMAND test_smart_ai)

add_executable(test_pbem test_pbem.c)
target_include_directories(test_pbem PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_pbem PRIVATE
  SMAC_TEST_SCRATCH_DIR="${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(test_pbem PRIVATE smac_net smac_sim smac_rules smac_fmt smac_vfs smac_core ${SMAC_MATH_LIB})
add_test(NAME pbem COMMAND test_pbem)

add_executable(test_net_mp test_net_mp.c)
target_include_directories(test_net_mp PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_net_mp PRIVATE smac_net smac_sim smac_rules smac_fmt smac_vfs smac_core ${SMAC_MATH_LIB})
add_test(NAME net_mp COMMAND test_net_mp)
set_tests_properties(net_mp PROPERTIES TIMEOUT 30)


add_executable(test_smoothness test_smoothness.c)
target_include_directories(test_smoothness PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_smoothness PRIVATE
  smac_ui smac_sim smac_render smac_audio smac_rules smac_fmt smac_vfs
  smac_input smac_core PkgConfig::SDL2 ${SMAC_MATH_LIB})
add_test(NAME smoothness COMMAND test_smoothness)
set_tests_properties(smoothness PROPERTIES
  TIMEOUT 180
  ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0")

add_executable(test_graphics_hd test_graphics_hd.c)
target_include_directories(test_graphics_hd PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_graphics_hd PRIVATE
  SMAC_TEST_SCRATCH_DIR="${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(test_graphics_hd PRIVATE
  smac_ui smac_sim smac_render smac_audio smac_rules smac_fmt smac_vfs
  smac_input smac_platform smac_core ${SMAC_MATH_LIB})
add_test(NAME graphics_hd COMMAND test_graphics_hd)
set_tests_properties(graphics_hd PROPERTIES TIMEOUT 180)

if(SMAC_BUILD_INSTALLER)
  add_executable(test_setup_gui test_setup_gui.c)
  add_test(NAME setup_gui COMMAND test_setup_gui $<TARGET_FILE:smacport-setup-gui>)
  set_tests_properties(setup_gui PROPERTIES SKIP_RETURN_CODE 77 ENVIRONMENT "TMPDIR=/srv/storage/tmp")
endif()
