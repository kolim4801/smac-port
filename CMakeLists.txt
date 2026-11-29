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

# Optional runtime dlopen() libav decoders (D-015): headers only, zero DT_NEEDED
# linkage. Cross builds only use explicitly supplied target headers.
option(SMAC_WITH_LIBAV "Enable optional runtime dlopen libav decoders when headers exist" ON)
option(SMAC_TEST_REQUIRE_LIBAV "Require runtime libav in CTest when host shared libraries exist" ON)
set(SMAC_LIBAV_INCLUDE_DIR "" CACHE PATH "Directory containing target libavcodec/libavutil headers")
set(SMAC_USE_LIBAV FALSE)
set(SMAC_CTEST_REQUIRE_LIBAV FALSE)
set(_smac_libav_inc "")
set(_smac_libav_extra_inc "")
unset(_smac_libav_host_inc CACHE)
unset(SMAC_LIBAV_HEADERS_WORK CACHE)
unset(SMAC_LIBAV_PROBED_INCLUDES CACHE)
unset(SMAC_LIBAV_RUNTIME_WORKS CACHE)
if(SMAC_WITH_LIBAV)
  if(SMAC_LIBAV_INCLUDE_DIR)
    set(_smac_libav_inc "${SMAC_LIBAV_INCLUDE_DIR}")
  elseif(NOT CMAKE_CROSSCOMPILING)
    pkg_check_modules(SMAC_LIBAV_HDR QUIET libavcodec libavutil)
    find_path(_smac_libav_host_inc libavcodec/avcodec.h
      HINTS ${SMAC_LIBAV_HDR_INCLUDE_DIRS})
    if(_smac_libav_host_inc)
      set(_smac_libav_inc "${_smac_libav_host_inc}")
      set(_smac_libav_extra_inc "${SMAC_LIBAV_HDR_INCLUDE_DIRS}")
    endif()
  endif()
endif()
if(_smac_libav_inc)
  include(CheckCSourceCompiles)
  set(CMAKE_REQUIRED_INCLUDES ${_smac_libav_inc} ${_smac_libav_extra_inc})
  check_c_source_compiles("
    #define _POSIX_C_SOURCE 200809L
    #include <dlfcn.h>
    #include <libavcodec/avcodec.h>
    #include <libavutil/frame.h>
    #include <libavutil/version.h>
    int main(void) {
      AVChannelLayout l = {0};
      int f = RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE;
      return l.nb_channels + (f == 0);
    }"
    SMAC_LIBAV_HEADERS_WORK)
  unset(CMAKE_REQUIRED_INCLUDES)
  if(SMAC_LIBAV_HEADERS_WORK)
    set(SMAC_USE_LIBAV TRUE)
  endif()
endif()
if(SMAC_USE_LIBAV AND SMAC_TEST_REQUIRE_LIBAV AND NOT CMAKE_CROSSCOMPILING)
  include(CheckCSourceRuns)
  set(CMAKE_REQUIRED_INCLUDES ${_smac_libav_inc} ${_smac_libav_extra_inc})
  set(CMAKE_REQUIRED_LIBRARIES ${CMAKE_DL_LIBS})
  check_c_source_runs("
    #define _POSIX_C_SOURCE 200809L
    #include <dlfcn.h>
    #include <string.h>
    #include <libavcodec/avcodec.h>
    #include <libavutil/version.h>
    #define S1(x) #x
    #define S(x) S1(x)
    int main(void) {
      void *u = dlopen(\"libavutil.so.\" S(LIBAVUTIL_VERSION_MAJOR), RTLD_NOW | RTLD_LOCAL);
      void *c = dlopen(\"libavcodec.so.\" S(LIBAVCODEC_VERSION_MAJOR), RTLD_NOW | RTLD_LOCAL);
      if (!u || !c) return 1;
      unsigned (*uv)(void), (*cv)(void);
      const AVCodec *(*fd)(const char *);
      void *su = dlsym(u, \"avutil_version\");
      void *sc = dlsym(c, \"avcodec_version\");
      void *sf = dlsym(c, \"avcodec_find_decoder_by_name\");
      if (!su || !sc || !sf) return 1;
      memcpy(&uv, &su, sizeof su);
      memcpy(&cv, &sc, sizeof sc);
      memcpy(&fd, &sf, sizeof sf);
      unsigned uver = uv(), cver = cv();
      if ((uver >> 16u) != LIBAVUTIL_VERSION_MAJOR || ((uver >> 8u) & 0xFFu) < LIBAVUTIL_VERSION_MINOR) return 1;
      if ((cver >> 16u) != LIBAVCODEC_VERSION_MAJOR || ((cver >> 8u) & 0xFFu) < LIBAVCODEC_VERSION_MINOR) return 1;
      const AVCodec *d = fd(\"mp3\");
      if (!d || d->id != AV_CODEC_ID_MP3) d = fd(\"mp3float\");
      return (d && d->id == AV_CODEC_ID_MP3) ? 0 : 1;
    }"
    SMAC_LIBAV_RUNTIME_WORKS)
  unset(CMAKE_REQUIRED_INCLUDES)
  unset(CMAKE_REQUIRED_LIBRARIES)
  if(SMAC_LIBAV_RUNTIME_WORKS)
    set(SMAC_CTEST_REQUIRE_LIBAV TRUE)
  endif()
endif()
message(STATUS "Runtime dlopen libav decoders: ${SMAC_USE_LIBAV} (ctest require: ${SMAC_CTEST_REQUIRE_LIBAV}, no libav link dependency)")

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
target_sources(smac_fmt PRIVATE src/fmt/pcx.c src/fmt/txt.c src/fmt/map.c src/fmt/wav.c src/fmt/flc.c src/fmt/av_dl.c src/fmt/mp3.c)
target_link_libraries(smac_platform PUBLIC PkgConfig::SDL2 smac_core)
target_link_libraries(smac_render PUBLIC smac_fmt smac_vfs m
  PRIVATE PkgConfig::SDL2 smac_core)
target_link_libraries(smac_fmt PUBLIC m)
if(SMAC_USE_LIBAV)
  target_compile_definitions(smac_fmt PRIVATE SMAC_HAVE_LIBAV_HEADERS=1)
  target_include_directories(smac_fmt SYSTEM PRIVATE ${_smac_libav_inc} ${_smac_libav_extra_inc})
  target_link_libraries(smac_fmt PRIVATE ${CMAKE_DL_LIBS})
endif()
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
