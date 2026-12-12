# Builds the game on Linux, macOS and Windows, as a Debug or Release build.
#
#   Debug    unoptimised, full debug info, asserts on, GAME_DEBUG defined,
#            console window kept on Windows (engine messages show there).
#   Release  optimised (-O3 / /O2, plus link-time optimisation where the
#            compiler supports it), asserts off, symbols stripped on
#            Linux, no console window on Windows.
#
# Linux / macOS (Makefiles or Ninja): one build folder per type.
#
#   cmake -S game/pfs -B game/pfs/build/debug   -DCMAKE_BUILD_TYPE=Debug
#   cmake --build game/pfs/build/debug -j
#   game/pfs/bin/debug/pfs
#
#   cmake -S game/pfs -B game/pfs/build/release -DCMAKE_BUILD_TYPE=Release
#   cmake --build game/pfs/build/release -j
#   game/pfs/bin/release/pfs
#
# Windows (Visual Studio; Xcode works the same way): one build folder,
# pick the type when building.
#
#   cmake -S game/pfs -B game/pfs/build -A x64 -DSDL2_DIR=<SDL2 dev package>/cmake
#   cmake --build game/pfs/build --config Debug
#   cmake --build game/pfs/build --config Release
#
# Executables go to game/pfs/bin/debug and game/pfs/bin/release (SDL2.dll
# is copied next to them on Windows). The assets, packed from
# pfs.manifest, are compiled into the executable.
cmake_minimum_required(VERSION 3.16)
project(pfs C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

# --- build types: Debug and Release only ------------------------------------
get_property(GAME_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(GAME_MULTI_CONFIG)
    set(CMAKE_CONFIGURATION_TYPES Debug Release CACHE STRING "Build types" FORCE)
else()
    if(NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE Debug CACHE STRING "Debug or Release" FORCE)
    endif()
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS Debug Release)
    if(NOT CMAKE_BUILD_TYPE MATCHES "^(Debug|Release)$")
        message(FATAL_ERROR "CMAKE_BUILD_TYPE must be Debug or Release (got '${CMAKE_BUILD_TYPE}')")
    endif()
endif()

# Compiler flags come from CMake's per-type defaults, which the engine is
# built with too:
#   gcc/clang  Debug: -g (no optimisation)    Release: -O3 -DNDEBUG
#   MSVC       Debug: /Zi /Od /RTC1           Release: /O2 /Ob2 /DNDEBUG
# Link-time optimisation for Release, engine included (set before the
# engine is added so it applies there as well).
include(CheckIPOSupported)
check_ipo_supported(RESULT GAME_IPO OUTPUT GAME_IPO_MSG LANGUAGES C)
if(GAME_IPO)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
endif()

# --- the engine (pfs library, pfs_pack tool, CMake helpers) ------------------
set(PFS_ENGINE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../.. CACHE PATH "pfs_gl engine directory")
find_package(SDL2 REQUIRED)
add_subdirectory(${PFS_ENGINE_DIR} pfs_engine)

# --- the game ---------------------------------------------------------------
# bin/debug or bin/release, on every generator.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/bin/$<LOWER_CASE:$<CONFIG>>)

add_executable(game main.c main.h
        event.h)
set_target_properties(game PROPERTIES OUTPUT_NAME pfs)
target_link_libraries(game PRIVATE pfs)

# GAME_DEBUG is defined in Debug builds: wrap debug-only code (overlays,
# cheats, extra logging) in #ifdef GAME_DEBUG.
target_compile_definitions(game PRIVATE $<$<CONFIG:Debug>:GAME_DEBUG>)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(game PRIVATE -Wall -Wextra -Wno-unused-parameter)
elseif(MSVC)
    target_compile_options(game PRIVATE /W3 /D_CRT_SECURE_NO_WARNINGS)
endif()

# Release: no console window on Windows (a windowed app that still starts
# at main()), and symbols stripped on Linux.
if(MSVC)
    target_link_options(game PRIVATE
        $<$<CONFIG:Release>:/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup>)
elseif(WIN32)                                   # MinGW
    target_link_options(game PRIVATE $<$<CONFIG:Release>:-mwindows>)
elseif(NOT APPLE)
    target_link_options(game PRIVATE $<$<CONFIG:Release>:-s>)
endif()

pfs_copy_runtime(game)

# Asset pack, compiled into the game: build/.../embedded/game_pack.c (+ .h),
# regenerated when the manifest or anything in assets/ changes, and
# loaded with pfs_pack_load_memory(game_pack, game_pack_size).
file(GLOB_RECURSE GAME_ASSETS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/assets/*)
pfs_add_embedded_pack(game_pack ${CMAKE_CURRENT_SOURCE_DIR}/pfs.manifest
                      ${CMAKE_CURRENT_BINARY_DIR}/embedded/game_pack.c ${GAME_ASSETS})
target_link_libraries(game PRIVATE game_pack)
