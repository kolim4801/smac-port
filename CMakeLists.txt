# SPDX-License-Identifier: GPL-3.0-or-later
# smacport build: C11, CMake + Ninja, family warn level (swat3-port L0-1 style).
# The src/ tree mirrors MASTER-PLAN.md §3 1:1 — one static lib per module.
cmake_minimum_required(VERSION 3.20)
project(smacport VERSION 0.1.0 LANGUAGES C)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  message(FATAL_ERROR "smacport targets Linux (x86_64/ARM64) per MASTER-PLAN.md")
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(SMAC_SANITIZE "ASan+UBSan" OFF)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
  if(SMAC_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
  endif()
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)

# MASTER-PLAN.md §3 module table, in order (incl. sim). No network module by design.
set(SMAC_COMPONENTS core platform render fmt sim rules ui input vfs audio)

foreach(comp IN LISTS SMAC_COMPONENTS)
  add_library(smac_${comp} STATIC src/${comp}/${comp}.c)
  target_include_directories(smac_${comp} PUBLIC src)
endforeach()

# Dependency boundaries per MASTER-PLAN.md §3. L0-2: core gains the diagnostics
# sink (log.c), platform gains the settings reader + fixed-tick accumulator.
# L0-5: core gains the canonical FNV-1a/64 replay hash + seedable combat RNG.
target_sources(smac_core PRIVATE src/core/version.c src/core/log.c
  src/core/replay.c src/core/rng.c src/core/sha256.c)
target_sources(smac_platform PRIVATE src/platform/settings.c src/platform/tickloop.c)
# L0-3: render gains the deterministic scene builder + both present backends.
target_sources(smac_render PRIVATE src/render/scene.c src/render/gles2.c src/render/soft.c)
# L0-4: input gains the seat registry, data-driven bindings, pure touch
# recognizer and the SDL2 event adapter (input.c keeps the module identity).
target_sources(smac_input PRIVATE src/input/seats.c src/input/bindings.c
  src/input/touch.c src/input/sdl.c)
target_sources(smac_fmt PRIVATE src/fmt/pcx.c src/fmt/txt.c src/fmt/map.c src/fmt/wav.c src/fmt/flc.c)
target_link_libraries(smac_platform PUBLIC PkgConfig::SDL2 smac_core)
target_link_libraries(smac_render PUBLIC smac_fmt smac_vfs m
  PRIVATE PkgConfig::SDL2 smac_core)
target_link_libraries(smac_fmt PUBLIC m)
target_link_libraries(smac_rules PUBLIC smac_fmt smac_vfs m)
target_link_libraries(smac_sim PUBLIC smac_rules smac_fmt smac_vfs smac_input m)
target_link_libraries(smac_ui PUBLIC smac_sim smac_render m)
target_link_libraries(smac_input PRIVATE PkgConfig::SDL2 smac_core m)
target_link_libraries(smac_vfs PUBLIC smac_core)
target_link_libraries(smac_audio PUBLIC m)

add_executable(smacport src/main.c)
target_link_libraries(smacport PRIVATE
  smac_ui smac_sim smac_rules smac_audio smac_platform smac_core
  smac_render smac_fmt smac_vfs smac_input m)

add_executable(smac_inspect tools/smac_inspect.c)
target_include_directories(smac_inspect PRIVATE src)
target_link_libraries(smac_inspect PRIVATE smac_rules smac_fmt smac_vfs smac_core m)

enable_testing()
add_subdirectory(tests)

add_custom_target(check-clean
  COMMAND /bin/sh ${CMAKE_SOURCE_DIR}/tools/check-clean.sh ${CMAKE_SOURCE_DIR}
  USES_TERMINAL)
add_custom_target(perf-check
  COMMAND ${CMAKE_CTEST_COMMAND} --test-dir ${CMAKE_BINARY_DIR} -L perf --output-on-failure
  USES_TERMINAL)
