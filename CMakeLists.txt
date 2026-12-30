# SPDX-License-Identifier: GPL-3.0-or-later
# smacport build: C11, CMake + Ninja, family warn level (swat3-port L0-1 style).
# The src/ tree mirrors MASTER-PLAN.md §3 1:1 — one static lib per module.
cmake_minimum_required(VERSION 3.20)
project(smacport VERSION 1.0.4 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(APPLE)
  add_compile_definitions(_DARWIN_C_SOURCE)
endif()

if(WIN32)
  set(SMAC_MATH_LIB "")
else()
  set(SMAC_MATH_LIB m)
endif()
option(SMAC_BUILD_TESTS "Build smacport CTest suite" ON)
option(SMAC_BUILD_INSTALLER "Build graphical 1-click setup wizard" ON)

option(SMAC_SANITIZE "ASan+UBSan" OFF)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
  if(SMAC_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
  endif()
endif()

set(SMAC_SDL2_INCLUDE_DIR "" CACHE PATH "Optional explicit SDL2 include dir (parent of SDL2/SDL.h)")
set(SMAC_SDL2_LIBRARY "" CACHE FILEPATH "Optional explicit SDL2 import/shared library")
if(SMAC_SDL2_INCLUDE_DIR AND SMAC_SDL2_LIBRARY)
  add_library(PkgConfig::SDL2 INTERFACE IMPORTED)
  set_target_properties(PkgConfig::SDL2 PROPERTIES
    INTERFACE_INCLUDE_DIRECTORIES "${SMAC_SDL2_INCLUDE_DIR};${SMAC_SDL2_INCLUDE_DIR}/SDL2"
    INTERFACE_LINK_LIBRARIES "${SMAC_SDL2_LIBRARY}")
  if(WIN32)
    set_property(TARGET PkgConfig::SDL2 APPEND PROPERTY INTERFACE_COMPILE_DEFINITIONS SDL_MAIN_HANDLED)
  endif()
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
endif()

# Optional runtime dlopen() libav decoders (D-015): headers only, zero DT_NEEDED
# linkage. Cross builds only use explicitly supplied target headers.
option(SMAC_WITH_LIBAV "Enable optional runtime dlopen libav decoders when headers exist" ON)
option(SMAC_TEST_REQUIRE_LIBAV "Require runtime libav in CTest when host shared libraries exist" ON)
set(SMAC_LIBAV_INCLUDE_DIR "" CACHE PATH "Directory containing target libavformat/libavcodec/libavutil headers")
unset(_smac_libav_codec_host_inc CACHE)
unset(_smac_libav_format_host_inc CACHE)
unset(SMAC_LIBAV_CODEC_HEADERS_WORK CACHE)
unset(SMAC_LIBAV_FORMAT_HEADERS_WORK CACHE)
unset(SMAC_LIBAV_CODEC_RUNTIME_WORKS CACHE)
unset(SMAC_LIBAV_FORMAT_RUNTIME_WORKS CACHE)
set(SMAC_USE_LIBAV_CODEC FALSE)
set(SMAC_USE_LIBAV_FORMAT FALSE)
set(SMAC_CTEST_REQUIRE_LIBAV_CODEC FALSE)
set(SMAC_CTEST_REQUIRE_LIBAV_FORMAT FALSE)
set(_smac_libav_codec_inc "")
set(_smac_libav_codec_extra_inc "")
set(_smac_libav_format_inc "")
set(_smac_libav_format_extra_inc "")

if(SMAC_WITH_LIBAV)
  if(NOT SMAC_LIBAV_INCLUDE_DIR AND NOT CMAKE_CROSSCOMPILING AND NOT PKG_CONFIG_FOUND)
    find_package(PkgConfig QUIET)
  endif()
  if(SMAC_LIBAV_INCLUDE_DIR)
    if(EXISTS "${SMAC_LIBAV_INCLUDE_DIR}/libavcodec/avcodec.h" AND
       EXISTS "${SMAC_LIBAV_INCLUDE_DIR}/libavutil/frame.h" AND
       EXISTS "${SMAC_LIBAV_INCLUDE_DIR}/libavutil/version.h")
      set(_smac_libav_codec_inc "${SMAC_LIBAV_INCLUDE_DIR}")
    endif()
  elseif(NOT CMAKE_CROSSCOMPILING)
    if(PKG_CONFIG_FOUND)
      pkg_check_modules(SMAC_LIBAV_CODEC_HDR QUIET libavcodec libavutil)
    endif()
    find_path(_smac_libav_codec_host_inc libavcodec/avcodec.h HINTS ${SMAC_LIBAV_CODEC_HDR_INCLUDE_DIRS})
    if(_smac_libav_codec_host_inc)
      set(_smac_libav_codec_inc "${_smac_libav_codec_host_inc}")
      set(_smac_libav_codec_extra_inc "${SMAC_LIBAV_CODEC_HDR_INCLUDE_DIRS}")
    endif()
  endif()
endif()
if(_smac_libav_codec_inc)
  include(CheckCSourceCompiles)
  set(CMAKE_REQUIRED_INCLUDES ${_smac_libav_codec_inc} ${_smac_libav_codec_extra_inc})
  check_c_source_compiles("
    #ifdef _WIN32
    #include <windows.h>
    #else
    #define _POSIX_C_SOURCE 200809L
    #include <dlfcn.h>
    #endif
    #include <libavcodec/avcodec.h>
    #include <libavutil/frame.h>
    #include <libavutil/version.h>
    int main(void) {
      AVChannelLayout l = {0};
      return l.nb_channels;
    }"
    SMAC_LIBAV_CODEC_HEADERS_WORK)
  unset(CMAKE_REQUIRED_INCLUDES)
  if(SMAC_LIBAV_CODEC_HEADERS_WORK)
    set(SMAC_USE_LIBAV_CODEC TRUE)
  endif()
endif()
if(SMAC_WITH_LIBAV AND SMAC_USE_LIBAV_CODEC)
  if(SMAC_LIBAV_INCLUDE_DIR)
    if(EXISTS "${SMAC_LIBAV_INCLUDE_DIR}/libavformat/avformat.h" AND
       EXISTS "${SMAC_LIBAV_INCLUDE_DIR}/libavformat/avio.h" AND
       EXISTS "${SMAC_LIBAV_INCLUDE_DIR}/libavutil/mem.h")
      set(_smac_libav_format_inc "${SMAC_LIBAV_INCLUDE_DIR}")
    endif()
  elseif(NOT CMAKE_CROSSCOMPILING)
    if(PKG_CONFIG_FOUND)
      pkg_check_modules(SMAC_LIBAV_FORMAT_HDR QUIET libavformat)
    endif()
    find_path(_smac_libav_format_host_inc libavformat/avformat.h HINTS ${SMAC_LIBAV_FORMAT_HDR_INCLUDE_DIRS})
    if(_smac_libav_format_host_inc)
      set(_smac_libav_format_inc "${_smac_libav_format_host_inc}")
      set(_smac_libav_format_extra_inc "${SMAC_LIBAV_FORMAT_HDR_INCLUDE_DIRS}")
    endif()
  endif()
  if(_smac_libav_format_inc)
    set(CMAKE_REQUIRED_INCLUDES
      ${_smac_libav_codec_inc} ${_smac_libav_codec_extra_inc}
      ${_smac_libav_format_inc} ${_smac_libav_format_extra_inc})
    check_c_source_compiles("
      #include <libavformat/avformat.h>
      #include <libavformat/avio.h>
      #include <libavformat/version.h>
      #include <libavutil/mem.h>
      int main(void) {
        #if LIBAVFORMAT_VERSION_MAJOR >= 61
        _Static_assert(_Generic(&avio_alloc_context,
          AVIOContext *(*)(unsigned char *, int, int, void *,
            int (*)(void *, uint8_t *, int),
            int (*)(void *, const uint8_t *, int),
            int64_t (*)(void *, int64_t, int)): 1,
          default: 0), \"avio_alloc_context signature mismatch\");
        #else
        _Static_assert(_Generic(&avio_alloc_context,
          AVIOContext *(*)(unsigned char *, int, int, void *,
            int (*)(void *, uint8_t *, int),
            int (*)(void *, uint8_t *, int),
            int64_t (*)(void *, int64_t, int)): 1,
          default: 0), \"avio_alloc_context signature mismatch\");
        #endif
        int flags = AVFMT_FLAG_CUSTOM_IO;
        int seek = AVSEEK_SIZE;
        return (flags == 0) + (seek == 0);
      }"
      SMAC_LIBAV_FORMAT_HEADERS_WORK)
    unset(CMAKE_REQUIRED_INCLUDES)
    if(SMAC_LIBAV_FORMAT_HEADERS_WORK)
      set(SMAC_USE_LIBAV_FORMAT TRUE)
    endif()
  endif()
endif()
if(SMAC_USE_LIBAV_CODEC AND SMAC_TEST_REQUIRE_LIBAV AND NOT CMAKE_CROSSCOMPILING AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  include(CheckCSourceRuns)
  set(CMAKE_REQUIRED_INCLUDES ${_smac_libav_codec_inc} ${_smac_libav_codec_extra_inc})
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
      static const char *const util_symbols[] = {
        \"av_frame_alloc\", \"av_frame_free\", \"av_frame_unref\"
      };
      static const char *const codec_symbols[] = {
        \"avcodec_alloc_context3\", \"avcodec_open2\", \"avcodec_free_context\",
        \"avcodec_send_packet\", \"avcodec_receive_frame\", \"av_packet_alloc\",
        \"av_packet_free\", \"av_packet_unref\", \"av_new_packet\"
      };
      for (size_t i = 0; i < sizeof util_symbols / sizeof util_symbols[0]; ++i)
        if (!dlsym(u, util_symbols[i])) return 1;
      for (size_t i = 0; i < sizeof codec_symbols / sizeof codec_symbols[0]; ++i)
        if (!dlsym(c, codec_symbols[i])) return 1;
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
    SMAC_LIBAV_CODEC_RUNTIME_WORKS)
  unset(CMAKE_REQUIRED_INCLUDES)
  unset(CMAKE_REQUIRED_LIBRARIES)
  if(SMAC_LIBAV_CODEC_RUNTIME_WORKS)
    set(SMAC_CTEST_REQUIRE_LIBAV_CODEC TRUE)
  endif()
endif()
if(SMAC_USE_LIBAV_FORMAT AND SMAC_TEST_REQUIRE_LIBAV AND NOT CMAKE_CROSSCOMPILING AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(CMAKE_REQUIRED_INCLUDES
    ${_smac_libav_codec_inc} ${_smac_libav_codec_extra_inc}
    ${_smac_libav_format_inc} ${_smac_libav_format_extra_inc})
  set(CMAKE_REQUIRED_LIBRARIES ${CMAKE_DL_LIBS})
  check_c_source_runs("
    #define _POSIX_C_SOURCE 200809L
    #include <dlfcn.h>
    #include <string.h>
    #include <libavcodec/avcodec.h>
    #include <libavformat/avformat.h>
    #include <libavutil/version.h>
    #define S1(x) #x
    #define S(x) S1(x)
    int main(void) {
      void *u = dlopen(\"libavutil.so.\" S(LIBAVUTIL_VERSION_MAJOR), RTLD_NOW | RTLD_LOCAL);
      void *c = dlopen(\"libavcodec.so.\" S(LIBAVCODEC_VERSION_MAJOR), RTLD_NOW | RTLD_LOCAL);
      void *a = dlopen(\"libavformat.so.\" S(LIBAVFORMAT_VERSION_MAJOR), RTLD_NOW | RTLD_LOCAL);
      if (!u || !c || !a) return 1;
      static const char *const util_symbols[] = {
        \"av_frame_alloc\", \"av_frame_free\", \"av_frame_unref\", \"av_malloc\", \"av_freep\"
      };
      static const char *const codec_symbols[] = {
        \"avcodec_alloc_context3\", \"avcodec_open2\", \"avcodec_free_context\",
        \"avcodec_send_packet\", \"avcodec_receive_frame\", \"av_packet_alloc\",
        \"av_packet_free\", \"av_packet_unref\", \"av_new_packet\",
        \"avcodec_parameters_to_context\"
      };
      static const char *const format_symbols[] = {
        \"avformat_alloc_context\", \"avformat_open_input\", \"avformat_close_input\",
        \"av_read_frame\", \"avio_alloc_context\", \"avio_context_free\"
      };
      for (size_t i = 0; i < sizeof util_symbols / sizeof util_symbols[0]; ++i)
        if (!dlsym(u, util_symbols[i])) return 1;
      for (size_t i = 0; i < sizeof codec_symbols / sizeof codec_symbols[0]; ++i)
        if (!dlsym(c, codec_symbols[i])) return 1;
      for (size_t i = 0; i < sizeof format_symbols / sizeof format_symbols[0]; ++i)
        if (!dlsym(a, format_symbols[i])) return 1;
      unsigned (*uv)(void), (*cv)(void), (*av)(void);
      const AVCodec *(*fd)(const char *);
      const AVInputFormat *(*fi)(const char *);
      void *su = dlsym(u, \"avutil_version\");
      void *sc = dlsym(c, \"avcodec_version\");
      void *sf = dlsym(c, \"avcodec_find_decoder_by_name\");
      void *sa = dlsym(a, \"avformat_version\");
      void *si = dlsym(a, \"av_find_input_format\");
      if (!su || !sc || !sf || !sa || !si) return 1;
      memcpy(&uv, &su, sizeof su);
      memcpy(&cv, &sc, sizeof sc);
      memcpy(&fd, &sf, sizeof sf);
      memcpy(&av, &sa, sizeof sa);
      memcpy(&fi, &si, sizeof si);
      unsigned uver = uv(), cver = cv(), aver = av();
      if ((uver >> 16u) != LIBAVUTIL_VERSION_MAJOR || ((uver >> 8u) & 0xFFu) < LIBAVUTIL_VERSION_MINOR) return 1;
      if ((cver >> 16u) != LIBAVCODEC_VERSION_MAJOR || ((cver >> 8u) & 0xFFu) < LIBAVCODEC_VERSION_MINOR) return 1;
      if ((aver >> 16u) != LIBAVFORMAT_VERSION_MAJOR || ((aver >> 8u) & 0xFFu) < LIBAVFORMAT_VERSION_MINOR) return 1;
      if (!fi(\"ea\")) return 1;
      const AVCodec *tqi = fd(\"eatqi\");
      if (!tqi || tqi->id != AV_CODEC_ID_TQI) return 1;
      const AVCodec *ea = fd(\"adpcm_ea\");
      if (!ea || ea->id != AV_CODEC_ID_ADPCM_EA) return 1;
      return 0;
    }"
    SMAC_LIBAV_FORMAT_RUNTIME_WORKS)
  unset(CMAKE_REQUIRED_INCLUDES)
  unset(CMAKE_REQUIRED_LIBRARIES)
  if(SMAC_LIBAV_FORMAT_RUNTIME_WORKS)
    set(SMAC_CTEST_REQUIRE_LIBAV_FORMAT TRUE)
  endif()
endif()
message(STATUS "Runtime dlopen libav codec: ${SMAC_USE_LIBAV_CODEC} (ctest require: ${SMAC_CTEST_REQUIRE_LIBAV_CODEC}); format: ${SMAC_USE_LIBAV_FORMAT} (ctest require: ${SMAC_CTEST_REQUIRE_LIBAV_FORMAT}), no libav link dependency")

option(SMAC_WITH_FREETYPE "Enable optional runtime dlopen FreeType loader when headers exist" ON)
option(SMAC_TEST_REQUIRE_FREETYPE "Require runtime FreeType in CTest on native builds with FreeType headers" ON)
set(SMAC_FREETYPE_INCLUDE_DIR "" CACHE PATH "Directory containing target ft2build.h and freetype/ headers")
unset(_smac_ft_host_inc CACHE)
unset(SMAC_FREETYPE_HEADERS_WORK CACHE)
unset(SMAC_DLOPEN_RUNTIME_WORKS CACHE)
set(SMAC_USE_FREETYPE FALSE)
set(SMAC_CTEST_REQUIRE_FREETYPE FALSE)
set(_smac_ft_inc "")
set(_smac_ft_extra_inc "")

if(NOT WIN32)
if(SMAC_WITH_FREETYPE)
  if(SMAC_FREETYPE_INCLUDE_DIR)
    if(EXISTS "${SMAC_FREETYPE_INCLUDE_DIR}/ft2build.h"
        AND EXISTS "${SMAC_FREETYPE_INCLUDE_DIR}/freetype/freetype.h"
        AND EXISTS "${SMAC_FREETYPE_INCLUDE_DIR}/freetype/tttables.h")
      set(_smac_ft_inc "${SMAC_FREETYPE_INCLUDE_DIR}")
    else()
      message(FATAL_ERROR "SMAC_FREETYPE_INCLUDE_DIR='${SMAC_FREETYPE_INCLUDE_DIR}' does not contain ft2build.h and freetype/{freetype,tttables}.h")
    endif()
  elseif(NOT CMAKE_CROSSCOMPILING)
    pkg_check_modules(SMAC_FREETYPE_HDR QUIET freetype2)
    find_path(_smac_ft_host_inc ft2build.h HINTS ${SMAC_FREETYPE_HDR_INCLUDE_DIRS} PATH_SUFFIXES freetype2)
    if(_smac_ft_host_inc)
      set(_smac_ft_inc "${_smac_ft_host_inc}")
      set(_smac_ft_extra_inc ${SMAC_FREETYPE_HDR_INCLUDE_DIRS})
      list(REMOVE_ITEM _smac_ft_extra_inc "${_smac_ft_inc}")
    endif()
  endif()

  if(_smac_ft_inc)
    include(CheckCSourceCompiles)
    include(CMakePushCheckState)
    cmake_push_check_state(RESET)
    set(CMAKE_REQUIRED_INCLUDES ${_smac_ft_inc} ${_smac_ft_extra_inc})
    check_c_source_compiles([=[
      #define _POSIX_C_SOURCE 200809L
      #include <dlfcn.h>
      #include <ft2build.h>
      #include FT_FREETYPE_H
      #include FT_TRUETYPE_TABLES_H
      _Static_assert(FREETYPE_MAJOR == 2 &&
                     (FREETYPE_MINOR > 13 ||
                      (FREETYPE_MINOR == 13 && FREETYPE_PATCH >= 3)),
                     "FreeType >= 2.13.3 required");
      int main(void)
      {
        FT_Library lib = 0;
        int flags = RTLD_NOW | RTLD_LOCAL;
        return lib != 0 || flags == 0;
      }
    ]=] SMAC_FREETYPE_HEADERS_WORK)
    cmake_pop_check_state()
    if(SMAC_FREETYPE_HEADERS_WORK)
      set(SMAC_USE_FREETYPE TRUE)
      if(SMAC_TEST_REQUIRE_FREETYPE AND NOT CMAKE_CROSSCOMPILING AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
        include(CheckCSourceRuns)
        cmake_push_check_state(RESET)
        set(CMAKE_REQUIRED_LIBRARIES ${CMAKE_DL_LIBS})
        check_c_source_runs([=[
          #define _POSIX_C_SOURCE 200809L
          #include <dlfcn.h>
          int main(void)
          {
            void *self = dlopen(0, RTLD_NOW);
            if (!self)
              return 1;
            (void)dlclose(self);
            return 0;
          }
        ]=] SMAC_DLOPEN_RUNTIME_WORKS)
        cmake_pop_check_state()
        if(SMAC_DLOPEN_RUNTIME_WORKS)
          set(SMAC_CTEST_REQUIRE_FREETYPE TRUE)
        endif()
      endif()
    endif()
  endif()
endif()
endif() # NOT WIN32

message(STATUS "Runtime dlopen libfreetype: ${SMAC_USE_FREETYPE} (ctest require: ${SMAC_CTEST_REQUIRE_FREETYPE}), no libfreetype link dependency")

# MASTER-PLAN.md §3 module table, in order (incl. sim). No network module by design.
set(SMAC_COMPONENTS core platform render fmt sim rules ui input vfs audio)

foreach(comp IN LISTS SMAC_COMPONENTS)
  if(comp STREQUAL "vfs" AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_library(smac_${comp} STATIC src/vfs/vfs_portable.c)
  else()
    add_library(smac_${comp} STATIC src/${comp}/${comp}.c)
  endif()
  target_include_directories(smac_${comp} PUBLIC src)
endforeach()

# Dependency boundaries per MASTER-PLAN.md §3. L0-2: core gains the diagnostics
# sink (log.c), platform gains the settings reader + fixed-tick accumulator.
# L0-5: core gains the canonical FNV-1a/64 replay hash + seedable combat RNG.
target_sources(smac_core PRIVATE src/core/version.c src/core/log.c
  src/core/replay.c src/core/rng.c src/core/sha256.c)
target_sources(smac_platform PRIVATE src/platform/settings.c src/platform/tickloop.c)
# L0-3: render gains the deterministic scene builder + both present backends.
target_sources(smac_render PRIVATE src/render/scene.c src/render/gles2.c src/render/soft.c
  src/render/voxel.c src/render/iso_text.c src/render/iso_assets.c src/render/iso.c
  src/render/postfx.c)
# L0-4: input gains the seat registry, data-driven bindings, pure touch
# recognizer and the SDL2 event adapter (input.c keeps the module identity).
target_sources(smac_input PRIVATE src/input/seats.c src/input/bindings.c
  src/input/touch.c src/input/sdl.c)
target_sources(smac_fmt PRIVATE src/fmt/pcx.c src/fmt/txt.c src/fmt/map.c src/fmt/wav.c src/fmt/flc.c src/fmt/av_dl.c src/fmt/mp3.c src/fmt/wve.c
  src/fmt/ft_dl.c src/fmt/ttf.c src/fmt/amb.c src/fmt/cvr.c src/fmt/sav.c
  src/fmt/scenario_txt.c src/fmt/hd_img.c)
target_sources(smac_sim PRIVATE src/sim/world.c src/sim/economy.c src/sim/init.c
  src/sim/actions.c src/sim/persist.c src/sim/socio.c src/sim/terraform.c src/sim/workshop.c src/sim/combat.c
  src/sim/diplomacy.c src/sim/legacy_sav.c
  src/sim/probe.c
  src/sim/ai.c src/sim/ai_units.c src/sim/victory.c src/sim/worldgen.c src/sim/editor.c)
target_sources(smac_ui PRIVATE src/ui/layout.c src/ui/ui_screens.c
  src/ui/game_ui.c src/ui/ui_render.c src/ui/portrait_flc.c src/ui/ui_socio.c src/ui/ui_workshop.c
  src/ui/ui_diplo.c src/ui/ui_council.c src/ui/ui_orders.c src/ui/ui_probe.c
  src/ui/ui_datalinks.c src/ui/ui_reports.c src/ui/ui_dialogs.c src/ui/ui_hotseat.c
  src/ui/ui_editor.c src/ui/session.c src/ui/movie.c src/ui/ui_mods.c src/ui/ui_multiplayer.c)
target_link_libraries(smac_platform PUBLIC PkgConfig::SDL2 smac_core)
target_link_libraries(smac_render PUBLIC smac_sim smac_fmt smac_vfs ${SMAC_MATH_LIB}
  PRIVATE PkgConfig::SDL2 smac_core)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(Threads REQUIRED)
  target_link_libraries(smac_render PRIVATE Threads::Threads)
endif()
target_link_libraries(smac_fmt PUBLIC ${SMAC_MATH_LIB})
if(SMAC_USE_FREETYPE)
  target_compile_definitions(smac_fmt PRIVATE SMAC_HAVE_FREETYPE_HEADERS=1)
  target_include_directories(smac_fmt SYSTEM PRIVATE ${_smac_ft_inc} ${_smac_ft_extra_inc})
  target_link_libraries(smac_fmt PRIVATE ${CMAKE_DL_LIBS})
endif()
if(SMAC_USE_LIBAV_CODEC)
  target_compile_definitions(smac_fmt PRIVATE SMAC_HAVE_LIBAV_HEADERS=1)
  target_include_directories(smac_fmt SYSTEM PRIVATE ${_smac_libav_codec_inc} ${_smac_libav_codec_extra_inc})
  target_link_libraries(smac_fmt PRIVATE ${CMAKE_DL_LIBS})
endif()
if(SMAC_USE_LIBAV_FORMAT)
  target_compile_definitions(smac_fmt PRIVATE SMAC_HAVE_LIBAV_FORMAT_HEADERS=1)
  target_include_directories(smac_fmt SYSTEM PRIVATE ${_smac_libav_format_inc} ${_smac_libav_format_extra_inc})
endif()
target_link_libraries(smac_rules PUBLIC smac_fmt smac_vfs ${SMAC_MATH_LIB})
target_link_libraries(smac_sim PUBLIC smac_rules smac_fmt smac_vfs smac_input smac_core ${SMAC_MATH_LIB})
target_link_libraries(smac_ui PUBLIC smac_sim smac_render smac_audio smac_net ${SMAC_MATH_LIB})
target_link_libraries(smac_input PRIVATE PkgConfig::SDL2 smac_core ${SMAC_MATH_LIB})
target_link_libraries(smac_vfs PUBLIC smac_core)
target_sources(smac_audio PRIVATE src/audio/amb_sched.c)
target_link_libraries(smac_audio PUBLIC smac_fmt smac_vfs smac_core ${SMAC_MATH_LIB})

add_library(smac_net STATIC src/net/pbem.c src/net/net_mp.c src/net/net_client.c src/net/net_host.c
                           src/net/matchmaker.c)
target_include_directories(smac_net PUBLIC src)
target_link_libraries(smac_net PUBLIC smac_sim smac_core)
if(WIN32)
  target_link_libraries(smac_net PUBLIC ws2_32)
endif()

add_executable(smacport src/main.c)
target_link_libraries(smacport PRIVATE
  smac_ui smac_net smac_sim smac_rules smac_audio smac_platform smac_core
  smac_render smac_fmt smac_vfs smac_input ${SMAC_MATH_LIB})
if(MINGW)
  target_link_options(smacport PRIVATE -static-libgcc)
endif()

if(SMAC_BUILD_INSTALLER)
  add_executable(smacport-setup-gui
    installer/gogsetup/gogsetup_core.c installer/gogsetup/gogsetup_ui.c
    installer/gogsetup/gogsetup_wizard.c installer/smac_setup_spec.c)
  target_compile_definitions(smacport-setup-gui PRIVATE SMAC_SETUP_VERSION="${PROJECT_VERSION}")
  target_link_libraries(smacport-setup-gui PRIVATE PkgConfig::SDL2)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(Threads REQUIRED)
    target_link_libraries(smacport-setup-gui PRIVATE Threads::Threads)
  endif()
  if(WIN32)
    target_link_options(smacport-setup-gui PRIVATE -mwindows -static-libgcc)
    target_link_libraries(smacport-setup-gui PRIVATE ole32 uuid shell32 advapi32)
  endif()
endif()

add_executable(smac_inspect tools/smac_inspect.c)
target_include_directories(smac_inspect PRIVATE src)
target_link_libraries(smac_inspect PRIVATE smac_rules smac_fmt smac_vfs smac_core ${SMAC_MATH_LIB})

if(SMAC_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

add_custom_target(check-clean
  COMMAND /bin/sh ${CMAKE_SOURCE_DIR}/tools/check-clean.sh ${CMAKE_SOURCE_DIR}
  USES_TERMINAL)
add_custom_target(perf-check
  COMMAND ${CMAKE_CTEST_COMMAND} --test-dir ${CMAKE_BINARY_DIR} -L perf --output-on-failure
  USES_TERMINAL)
