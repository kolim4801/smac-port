# SPDX-License-Identifier: GPL-3.0-or-later
# Family rule (AGENTS.md rule 4, isleforge D-009 style): C11 only.
# Fails if any C++ source lives under src/ or tests/.
# Script mode: cmake -DSMAC_ROOT=<repo> -P no_cxx.cmake
file(GLOB_RECURSE _cxx
  ${SMAC_ROOT}/src/*.cpp ${SMAC_ROOT}/src/*.cc ${SMAC_ROOT}/src/*.cxx
  ${SMAC_ROOT}/src/*.hpp ${SMAC_ROOT}/src/*.hh ${SMAC_ROOT}/src/*.hxx
  ${SMAC_ROOT}/tests/*.cpp ${SMAC_ROOT}/tests/*.cc ${SMAC_ROOT}/tests/*.cxx
  ${SMAC_ROOT}/tests/*.hpp ${SMAC_ROOT}/tests/*.hh ${SMAC_ROOT}/tests/*.hxx)
if(_cxx)
  string(REPLACE ";" "\n  " _cxx_list "${_cxx}")
  message(FATAL_ERROR "C++ sources found (C11 only, AGENTS.md rule 4):\n  ${_cxx_list}")
endif()
