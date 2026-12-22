# emotionalsense-metro -- DJMAX Portable Clazziquai Edition and Black Square, statically recompiled.
#
# For now this builds the psprecomp toolkit (allegrexrecomp and the runtime) and its tests. The game targets come
# once the study (PROXIMOS_PASSOS.md, round 1) settles how the editions are laid out. The generated C is never
# committed: it is produced from the player's own decrypted EBOOT.

cmake_minimum_required(VERSION 3.16)
project(emotionalsense_metro VERSION 0.1.0 LANGUAGES C)

# The edition table the host tests include; the game target uses the same cache
# variable (game/CMakeLists.txt). Declared here because the tests are defined
# before the game subdirectory and a fresh configure has no value yet.
set(METRO_EDITION "ce_kr" CACHE STRING
    "Target edition table under game/editions/<key>.h")

set(METRO_VERSION_H "${CMAKE_CURRENT_BINARY_DIR}/generated/version.h")
set(_version_cmd ${CMAKE_COMMAND}
    "-DSRC=${CMAKE_CURRENT_SOURCE_DIR}"
    "-DOUT=${METRO_VERSION_H}"
    "-DVERSION=${PROJECT_VERSION}"
    "-DSUFFIX=${METRO_VERSION_SUFFIX}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.cmake")
execute_process(COMMAND ${_version_cmd})
add_custom_target(version_header ALL COMMAND ${_version_cmd}
    BYPRODUCTS "${METRO_VERSION_H}"
    COMMENT "version ${PROJECT_VERSION}")

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

set(PSPRECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/psprecomp" CACHE PATH "psprecomp source tree")
if(NOT EXISTS ${PSPRECOMP_DIR}/CMakeLists.txt)
    message(FATAL_ERROR
        "psprecomp not found at ${PSPRECOMP_DIR}. Run: git submodule update --init --recursive")
endif()

# The same toolkit setup as EmotionalSense-P3: DJMAX needs real guest threads; Vulkan renderer; SDL2 window.
set(PSPRECOMP_REAL_THREADS ON CACHE BOOL "DJMAX needs real guest threads" FORCE)
set(PSPRECOMP_VULKAN ON CACHE BOOL "Vulkan renderer" FORCE)
if((UNIX AND NOT APPLE) OR WIN32 OR ANDROID)
    set(PSPRECOMP_SDL2 ON CACHE BOOL "SDL2 window on Linux, Windows and Android" FORCE)
endif()
# Round 36: with METRO_SHELL_LIB the game is a shared library loaded by the shell (shell/), so the runtime inside it is position independent.
option(METRO_SHELL_LIB "Build the game as a library for the single-window shell (Linux, Windows)" OFF)
if(METRO_SHELL_LIB AND NOT WIN32)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()
add_subdirectory(${PSPRECOMP_DIR} psprecomp)

# Static PRX relocation for the Android kit (the PC launcher keeps launcher/metro_prxreloc.py).
add_executable(metro_prxreloc tools/prxreloc.c)

# psprecomp only registers its tests when it is the top-level project, so they are exposed here.
if(NOT CMAKE_CROSSCOMPILING)
    enable_testing()
    add_executable(test_raster ${PSPRECOMP_DIR}/tests/test_raster.c)
    target_link_libraries(test_raster PRIVATE psprecomp)
    add_test(NAME raster COMMAND test_raster)

    add_executable(test_emit ${PSPRECOMP_DIR}/tests/test_emit.c)
    target_link_libraries(test_emit PRIVATE allegrex_core)
    add_test(NAME emit COMMAND test_emit)

    add_executable(test_respect_calc tests/test_respect_calc.c game/respect_calc.c)
    target_link_libraries(test_respect_calc PRIVATE m)
    add_test(NAME respect_calc COMMAND test_respect_calc)

    add_executable(test_autoscale tests/test_autoscale.c)
target_include_directories(test_autoscale PRIVATE game)
add_test(NAME autoscale COMMAND test_autoscale)
add_executable(test_opt_json tests/test_opt_json.c game/opt_json.c)
add_test(NAME opt_json COMMAND test_opt_json WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
add_executable(test_linkdisc_dir tests/test_linkdisc_dir.c game/linkdisc_dir.c)
    target_include_directories(test_linkdisc_dir PRIVATE game)
    add_test(NAME linkdisc_dir COMMAND test_linkdisc_dir)

    add_executable(test_hfps tests/test_hfps.c game/hfps_calc.c)
    target_include_directories(test_hfps PRIVATE game psprecomp/include)
    target_compile_definitions(test_hfps PRIVATE "METRO_EDITION_HEADER=\"editions/${METRO_EDITION}.h\"")
    add_test(NAME hfps COMMAND test_hfps)

    add_executable(test_linktpk tests/test_linktpk.c game/linktpk.c)
    add_test(NAME linktpk COMMAND test_linktpk)

    add_executable(test_av_offset tests/test_av_offset.c)
    add_test(NAME av_offset COMMAND test_av_offset)

    add_executable(test_calibrate tests/test_calibrate.c game/calibrate.c game/calib_song.c)
    target_compile_definitions(test_calibrate PRIVATE METRO_CALIB_PURE_ONLY=1)
    target_link_libraries(test_calibrate PRIVATE m)
    add_test(NAME calibrate COMMAND test_calibrate)

    add_executable(test_overlay tests/test_overlay.c game/overlay.c)
    target_include_directories(test_overlay PRIVATE psprecomp/include)
    add_test(NAME overlay COMMAND test_overlay)

    add_executable(test_tribute tests/test_tribute.c)
    add_test(NAME tribute COMMAND test_tribute)

    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME prxreloc
                 COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_prxreloc.py"
                         $<TARGET_FILE:metro_prxreloc>)
    endif()

    if(PSPRECOMP_SDL2)
        add_executable(test_keymap ${PSPRECOMP_DIR}/tests/test_keymap.c)
        target_link_libraries(test_keymap PRIVATE psprecomp)
        add_test(NAME keymap COMMAND test_keymap)
    endif()
endif()

add_subdirectory(game)
if(((UNIX AND NOT APPLE) OR WIN32) AND NOT ANDROID AND PSPRECOMP_SDL2)
    add_subdirectory(shell)
endif()
