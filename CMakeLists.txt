# ----------------------------------------------------------------------------
#
#  libaeolus - headless, JUCE-free aeolus organ engine.
#
#  A port of the aeolus_plugin DSP (Arthur Benilov, GPL-3.0) to a portable
#  library with a stable C API (include/aeolus_c_api.h).
#
#  Two ways to use it:
#
#    1. Standalone: also configures and builds the native tools
#       (aeolus-render, aeolus-capi-test).
#
#    2. As a subproject (add_subdirectory / git submodule), which is how
#       aeolus-wasm consumes it. The tools then switch themselves off and only
#       the aeolus::core and aeolus::capi targets are exported.
#
#  Build-time options live in include/aeolus_config.h, which auto-detects the
#  target and picks a profile. Nothing here needs a per-platform fork.
#
#  Copyright (C) 2026 aeolus-core contributors
#  Licensed under GPL-3.0
#
# ----------------------------------------------------------------------------

cmake_minimum_required(VERSION 3.16)

project(libaeolus VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# -O2 keeps the (huge) BinaryData translation unit fast to compile.
set(CMAKE_CXX_FLAGS_RELEASE "-O2")

# We are a subproject if somebody pulled us in with add_subdirectory.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(AEOLUS_IS_TOP_LEVEL ON)
else()
    set(AEOLUS_IS_TOP_LEVEL OFF)
endif()

option(AEOLUS_BUILD_TOOLS "Build aeolus-render and aeolus-capi-test" ${AEOLUS_IS_TOP_LEVEL})

# ----------------------------------------------------------------------------
# Target profile.
#
# aeolus_config.h detects the platform on its own, so this is only needed to
# force a profile (say, to build the embedded configuration natively in order
# to measure its footprint before flashing anything).

set(AEOLUS_PROFILE "auto" CACHE STRING "Target profile: auto|desktop|wasm|embedded")
set_property(CACHE AEOLUS_PROFILE PROPERTY STRINGS auto desktop wasm embedded)

if(AEOLUS_PROFILE STREQUAL "auto")
    if(EMSCRIPTEN)
        set(AEOLUS_RESOLVED_PROFILE "wasm")
    else()
        set(AEOLUS_RESOLVED_PROFILE "desktop")
    endif()
else()
    set(AEOLUS_RESOLVED_PROFILE "${AEOLUS_PROFILE}")
endif()

message(STATUS "libaeolus profile: ${AEOLUS_RESOLVED_PROFILE}")

# ----------------------------------------------------------------------------
# BinaryData: generates the JUCE-compatible embedded-resource namespace from
# the data directory.

# Where the embedded resources come from. Pointing this at a subset is the only
# way to shrink the footprint: EngineGlobal generates a waveform for EVERY
# model it finds in BinaryData, whether or not the organ config exposes it.
# With all 85 ranks, startup settles around 300 MB of RSS - far past what a
# microcontroller has.
set(AEOLUS_DATA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/data"
    CACHE PATH "Resource directory to embed")

set(GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")

# Without listing the resources as dependencies, changing the data directory
# regenerates nothing and the build silently uses a stale BinaryData.
file(GLOB_RECURSE AEOLUS_DATA_FILES CONFIGURE_DEPENDS "${AEOLUS_DATA_DIR}/*")

# binres has to run on the build machine. When cross-compiling (Emscripten) the
# target-built binres cannot be executed, so a native one must be passed in via
# AEOLUS_BINRES. See aeolus-wasm/scripts/build.sh.
if(AEOLUS_BINRES)
    set(BINRES_COMMAND "${AEOLUS_BINRES}")
    set(BINRES_DEPENDS "${AEOLUS_BINRES}")
else()
    add_executable(binres tools/binres/binres.cpp)
    set(BINRES_COMMAND binres)
    set(BINRES_DEPENDS binres)
endif()

add_custom_command(
    OUTPUT
        "${GEN_DIR}/BinaryData.h"
        "${GEN_DIR}/BinaryData.cpp"
    COMMAND
        ${CMAKE_COMMAND} -E make_directory "${GEN_DIR}"
    COMMAND
        "${BINRES_COMMAND}" "${AEOLUS_DATA_DIR}" "${GEN_DIR}/BinaryData.h" "${GEN_DIR}/BinaryData.cpp"
    DEPENDS ${BINRES_DEPENDS} ${AEOLUS_DATA_FILES}
    COMMENT "Generating BinaryData from ${AEOLUS_DATA_DIR}"
)

# ----------------------------------------------------------------------------
# Engine (C++): the original DSP plus the JUCE shim.

if(AEOLUS_RESOLVED_PROFILE STREQUAL "desktop")
    find_package(Threads REQUIRED)
endif()

file(GLOB AEOLUS_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/lib/aeolus/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/lib/aeolus/dsp/*.cpp"
)

# MTS-ESP: the real client only works where dlopen does. Everywhere else a stub
# with the same symbols gets compiled and the engine falls back to 12-TET, so
# engine.cpp needs no platform #ifdefs. Both files define the same symbols, so
# exactly one of them must be in the build.
if(AEOLUS_RESOLVED_PROFILE STREQUAL "desktop")
    list(APPEND AEOLUS_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/lib/aeolus/mts/libMTSClient.cpp")
else()
    list(APPEND AEOLUS_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/lib/aeolus/mts/libMTSClient_stub.cpp")
endif()

add_library(aeolus-core STATIC
    "${GEN_DIR}/BinaryData.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/lib/juce_slim/juce_slim.cpp"
    ${AEOLUS_SOURCES}
)

add_library(aeolus::core ALIAS aeolus-core)

target_include_directories(aeolus-core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/lib"
        "${GEN_DIR}"
)

target_compile_definitions(aeolus-core
    PUBLIC
        AEOLUS_MULTIBUS_OUTPUT=0
)

# Force the profile only when it was asked for explicitly; on auto we let
# aeolus_config.h detect it, so a consumer compiling the sources outside CMake
# gets the same answer.
if(NOT AEOLUS_PROFILE STREQUAL "auto")
    string(TOUPPER "${AEOLUS_RESOLVED_PROFILE}" AEOLUS_PROFILE_UPPER)
    target_compile_definitions(aeolus-core PUBLIC AEOLUS_PROFILE_${AEOLUS_PROFILE_UPPER}=1)
endif()

if(AEOLUS_RESOLVED_PROFILE STREQUAL "desktop")
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS "10")
        # GCC < 10 keeps std::filesystem in a separate runtime library.
        target_link_libraries(aeolus-core PUBLIC stdc++fs)
    endif()

    # Worker runs its job queue on a std::thread.
    target_link_libraries(aeolus-core PUBLIC Threads::Threads)

    # libMTSClient loads the MTS-ESP master with dlopen.
    if(UNIX AND NOT APPLE)
        target_link_libraries(aeolus-core PUBLIC ${CMAKE_DL_LIBS})
    endif()
endif()

# engine.cpp's IR table brace-initialises size_t members from BinaryData's
# `const int` sizes. GCC warns; clang makes it an error.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(aeolus-core PRIVATE -Wno-c++11-narrowing)
endif()

# ----------------------------------------------------------------------------
# C API: the stable boundary. It is the only thing a consumer should use.

add_library(aeolus-capi STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/aeolus_c_api.cpp"
)

add_library(aeolus::capi ALIAS aeolus-capi)

target_include_directories(aeolus-capi
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(aeolus-capi PUBLIC aeolus-core)

# ----------------------------------------------------------------------------
# Native tools (standalone builds only).

# Gated on being able to run the result, not on the profile: building the
# embedded configuration natively is how its footprint gets measured before
# anything is flashed.
if(AEOLUS_BUILD_TOOLS AND NOT EMSCRIPTEN AND NOT CMAKE_CROSSCOMPILING)

    add_executable(aeolus-render tools/render/render.cpp)
    target_link_libraries(aeolus-render PRIVATE aeolus-core)

    add_executable(aeolus-capi-test tools/capitest/capitest.c)
    # A C driver linked against C++ static libs needs the C++ runtime.
    set_target_properties(aeolus-capi-test PROPERTIES LINKER_LANGUAGE CXX)
    target_link_libraries(aeolus-capi-test PRIVATE aeolus-capi)

endif()
