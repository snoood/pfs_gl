cmake_minimum_required(VERSION 3.16)
project(pfs_gl C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

# SDL2 is the only external dependency (window, GL context, input, audio).
# OpenGL is loaded at runtime via SDL - no GL headers or GL link library.
# PNG and OGG decoding come from the vendored stb files in third_party/.
find_package(SDL2 REQUIRED)

# Executables (and built packs) go to ./bin. The $<1:...> generator
# expression stops multi-config generators (Visual Studio, Xcode) from
# adding a per-config subfolder, so games find packs next to themselves.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY $<1:${CMAKE_SOURCE_DIR}/bin>)

option(PFS_WERROR "Treat compiler warnings as errors" OFF)
# Video driver for tests that open a window: "offscreen" needs no display
# (EGL); CI on Linux uses "x11" under a virtual X server instead.
set(PFS_TEST_VIDEO_DRIVER "offscreen" CACHE STRING "SDL_VIDEODRIVER for ctest")

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    set(PFS_WARN -Wall -Wextra -Wno-unused-parameter)
    if(PFS_WERROR)
        list(APPEND PFS_WARN -Werror)
    endif()
elseif(MSVC)
    set(PFS_WARN /W3 /D_CRT_SECURE_NO_WARNINGS)
    if(PFS_WERROR)
        list(APPEND PFS_WARN /WX)
    endif()
endif()

# On Windows, copy SDL2.dll next to an executable so it runs from bin/.
function(pfs_copy_runtime target)
    if(WIN32)
        get_target_property(_type SDL2::SDL2 TYPE)
        if(_type STREQUAL "SHARED_LIBRARY")
            add_custom_command(TARGET ${target} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                        $<TARGET_FILE:SDL2::SDL2> $<TARGET_FILE_DIR:${target}>)
        endif()
    endif()
endfunction()

# --- vendored single-file libraries (compiled once, shared) -------------
add_library(pfs_stb OBJECT src/pfs_stb.c)
target_include_directories(pfs_stb PUBLIC third_party/stb)
if(MSVC)
    target_compile_definitions(pfs_stb PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# --- engine ---------------------------------------------------------------
add_library(pfs STATIC
    src/pfs_core.c
    src/pfs_platform_sdl.c
    src/pfs_audio_sdl.c
    src/pfs_gl.c
    src/pfs_render.c
    src/pfs_scene.c
    src/pfs_camera.c
    src/pfs_image.c
    src/pfs_pack.c
    src/pfs_fx.c
    src/pfs_text.c
    src/pfs_font.c
    $<TARGET_OBJECTS:pfs_stb>
)
target_include_directories(pfs PUBLIC include PRIVATE src third_party/stb)
target_link_libraries(pfs PUBLIC SDL2::SDL2)
if(UNIX)
    target_link_libraries(pfs PUBLIC m)
endif()
target_compile_options(pfs PRIVATE ${PFS_WARN})

# --- asset packer tool ------------------------------------------------------
add_executable(pfs_pack tools/pfs_pack/pfs_pack.c $<TARGET_OBJECTS:pfs_stb>)
target_include_directories(pfs_pack PRIVATE src third_party/stb)
if(UNIX)
    target_link_libraries(pfs_pack PRIVATE m)
endif()
target_compile_options(pfs_pack PRIVATE ${PFS_WARN})

# Helper: pfs_add_pack(<target> <manifest> <output.pfs> <asset files...>)
# Rebuilds the pack whenever the manifest, an asset or the packer changes.
function(pfs_add_pack target manifest output)
    add_custom_command(
        OUTPUT ${output}
        COMMAND pfs_pack ${manifest} ${output}
        DEPENDS pfs_pack ${manifest} ${ARGN}
        COMMENT "Packing ${output}"
        VERBATIM)
    add_custom_target(${target} ALL DEPENDS ${output})
endfunction()

# --- demos -------------------------------------------------------------------
add_executable(demo_walk demos/walk/main.c)
target_link_libraries(demo_walk PRIVATE pfs)
target_compile_options(demo_walk PRIVATE ${PFS_WARN})
pfs_copy_runtime(demo_walk)

file(GLOB WALK_ASSETS ${CMAKE_SOURCE_DIR}/demos/walk/assets/*.png
                      ${CMAKE_SOURCE_DIR}/demos/walk/assets/*.ogg
                      ${CMAKE_SOURCE_DIR}/demos/walk/assets/*.wav)
pfs_add_pack(walk_pack ${CMAKE_SOURCE_DIR}/demos/walk/assets/walk.manifest
             ${CMAKE_SOURCE_DIR}/bin/walk.pfs ${WALK_ASSETS})
add_dependencies(demo_walk walk_pack)

# --- tests (ctest --test-dir build) ---------------------------------------
enable_testing()
add_executable(test_engine tests/test_engine.c)
target_link_libraries(test_engine PRIVATE pfs)
target_compile_options(test_engine PRIVATE ${PFS_WARN})
add_dependencies(test_engine walk_pack)
pfs_copy_runtime(test_engine)
add_test(NAME engine COMMAND test_engine ${CMAKE_SOURCE_DIR}/bin/walk.pfs)
add_executable(test_pad tests/test_pad.c)
target_link_libraries(test_pad PRIVATE pfs)
target_compile_options(test_pad PRIVATE ${PFS_WARN})
pfs_copy_runtime(test_pad)
add_test(NAME pad COMMAND test_pad)
set_tests_properties(pad PROPERTIES LABELS gpu ENVIRONMENT
    "SDL_VIDEODRIVER=${PFS_TEST_VIDEO_DRIVER};SDL_AUDIODRIVER=dummy")
# Packer tests (no GPU needed - these run on every CI platform)
add_test(NAME pack_build COMMAND pfs_pack
         ${CMAKE_SOURCE_DIR}/demos/walk/assets/walk.manifest ${CMAKE_BINARY_DIR}/test_walk.pfs)
add_test(NAME pack_list COMMAND pfs_pack --list ${CMAKE_BINARY_DIR}/test_walk.pfs)
set_tests_properties(pack_list PROPERTIES DEPENDS pack_build)
add_test(NAME pack_rejects_bad_frame COMMAND pfs_pack
         ${CMAKE_SOURCE_DIR}/tests/data/bad_frame.manifest ${CMAKE_BINARY_DIR}/bad.pfs)
set_tests_properties(pack_rejects_bad_frame PROPERTIES PASS_REGULAR_EXPRESSION "is outside image")
# headless: no visible window, audio written to a file instead of the
# speakers. Label "gpu": needs an OpenGL 3.3 driver (ctest -LE gpu skips it).
set_tests_properties(engine PROPERTIES LABELS gpu ENVIRONMENT
    "SDL_VIDEODRIVER=${PFS_TEST_VIDEO_DRIVER};SDL_AUDIODRIVER=disk;SDL_DISKAUDIOFILE=${CMAKE_BINARY_DIR}/test_audio.raw")
