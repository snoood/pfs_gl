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

# Executables (and built packs) go to ./bin
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    set(PFS_WARN -Wall -Wextra -Wno-unused-parameter)
elseif(MSVC)
    set(PFS_WARN /W3 /D_CRT_SECURE_NO_WARNINGS)
endif()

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
    src/pfs_image.c
    src/pfs_pack.c
    src/pfs_fx.c
    src/pfs_text.c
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

file(GLOB WALK_ASSETS ${CMAKE_SOURCE_DIR}/demos/walk/assets/*.png
                      ${CMAKE_SOURCE_DIR}/demos/walk/assets/*.ogg)
pfs_add_pack(walk_pack ${CMAKE_SOURCE_DIR}/demos/walk/assets/walk.manifest
             ${CMAKE_SOURCE_DIR}/bin/walk.pfs ${WALK_ASSETS})
add_dependencies(demo_walk walk_pack)

# --- tests (ctest --test-dir build) ---------------------------------------
enable_testing()
add_executable(test_engine tests/test_engine.c)
target_link_libraries(test_engine PRIVATE pfs)
target_compile_options(test_engine PRIVATE ${PFS_WARN})
add_dependencies(test_engine walk_pack)
add_test(NAME engine COMMAND test_engine ${CMAKE_SOURCE_DIR}/bin/walk.pfs)
add_test(NAME pack_list COMMAND pfs_pack --list ${CMAKE_SOURCE_DIR}/bin/walk.pfs)
# headless: no window, audio written to a file instead of the speakers
set_tests_properties(engine PROPERTIES ENVIRONMENT
    "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=disk;SDL_DISKAUDIOFILE=${CMAKE_BINARY_DIR}/test_audio.raw")
