# The native game executable, built from host.c + HLE + generated C (metro_*.c)
# when METRO_GEN_DIR points to a directory containing the player's generated C.
# Without METRO_GEN_DIR (or when empty), only the psprecomp toolkit is built.

set(METRO_GEN_DIR "" CACHE PATH
    "Directory containing generated C (metro_*.c) produced from the player's decrypted EBOOT")
set(METRO_EDITION "ce_kr" CACHE STRING
    "Target edition table under game/editions/<key>.h")

# Lato (OFL) and Noto Sans subsets (OFL) embedded as C arrays at configure time. They are generated even when only
# the toolkit/Android kit is built: the kit compiles the host's font sources (tribute.c, mfont.c) on the device.
foreach(_w Light Bold)
    string(TOLOWER ${_w} _lw)
    set(_ttf "${PROJECT_SOURCE_DIR}/third_party/lato/Lato-${_w}.ttf")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_ttf}")
    file(READ "${_ttf}" _hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _arr "${_hex}")
    file(WRITE "${PROJECT_BINARY_DIR}/generated/lato_${_lw}.inc" "${_arr}")
endforeach()
foreach(_n regular:NotoSans-Regular-sub.ttf bold:NotoSans-Bold-sub.ttf kr:NotoSansCJKkr-Regular-sub.otf jp:NotoSansCJKjp-Regular-sub.otf)
    string(REPLACE ":" ";" _p "${_n}")
    list(GET _p 0 _k)
    list(GET _p 1 _f)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/third_party/noto/${_f}")
    file(READ "${PROJECT_SOURCE_DIR}/third_party/noto/${_f}" _hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _arr "${_hex}")
    file(WRITE "${PROJECT_BINARY_DIR}/generated/noto_${_k}.inc" "${_arr}")
endforeach()

if(NOT METRO_GEN_DIR)
    message(STATUS "emotionalsense-metro: METRO_GEN_DIR not set -- building toolkit only.")
    return()
endif()

file(GLOB gen_srcs CONFIGURE_DEPENDS "${METRO_GEN_DIR}/metro_*.c")
if(NOT gen_srcs)
    message(STATUS "emotionalsense-metro: no metro_*.c in ${METRO_GEN_DIR} -- building toolkit only.")
    return()
endif()

set(_metro_table "${CMAKE_CURRENT_SOURCE_DIR}/editions/${METRO_EDITION}.h")
if(NOT EXISTS "${_metro_table}")
    message(FATAL_ERROR "METRO_EDITION=${METRO_EDITION}: missing edition table ${_metro_table}")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_metro_table}")

if(ANDROID)
    if(NOT FFMPEG_INCLUDE_DIRS OR NOT FFMPEG_LIBRARIES)
        message(FATAL_ERROR "On Android, FFMPEG_INCLUDE_DIRS and FFMPEG_LIBRARIES must be set")
    endif()
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavcodec libavutil)
endif()

set(_game_srcs
    host.c
    linkcharts.c
    sosfull.c
    linkdisc.c
    linkdisc_dir.c
    linktpk.c
    crash.c
    opt_json.c
    hle_djmax.c
    speed.c
    respect_calc.c
    fever.c
    score.c
    av_offset.c
    calib_song.c
    calibrate.c
    bsplay.c
    tribute.c
    texqueue.c
    mfont.c
    overlay.c
    dialog.c
    texfix.c
    stb_impl.c
    unlock.c
    buttons.c
    hfps.c
    hfps_calc.c
    at3_dec.c
    hitch.c
    avc_dec.c
    avc_csc.c
    ${gen_srcs}
)

if(ANDROID)
    add_library(emotionalsense-metro SHARED ${_game_srcs})
    set_target_properties(emotionalsense-metro PROPERTIES OUTPUT_NAME "emotionalsense_metro_game")
elseif(METRO_SHELL_LIB)
    # Round 36: the game as a library for the shell (shell/): metro_game_run() returns instead of ending the process.
    add_library(emotionalsense-metro SHARED ${_game_srcs})
    set_target_properties(emotionalsense-metro PROPERTIES OUTPUT_NAME "metro_game_${METRO_EDITION}")
    target_compile_definitions(emotionalsense-metro PRIVATE METRO_SHELL_LIB=1)
    if(WIN32)
        # metro_game_<edition>.dll, no "lib" prefix (launcher/metro_config.py game_lib); only metro_game_run is exported (shell_api.h)
        set_target_properties(emotionalsense-metro PROPERTIES PREFIX "")
    else()
        target_link_options(emotionalsense-metro PRIVATE -Wl,-Bsymbolic)
    endif()
else()
    add_executable(emotionalsense-metro ${_game_srcs})
    set_target_properties(emotionalsense-metro PROPERTIES OUTPUT_NAME "EmotionalSense-Metro-game")
endif()

add_dependencies(emotionalsense-metro version_header)
set_source_files_properties(stb_impl.c PROPERTIES COMPILE_OPTIONS "-w")

if(NOT CMAKE_CROSSCOMPILING)
    add_executable(test_mfont ${PROJECT_SOURCE_DIR}/tests/test_mfont.c mfont.c stb_impl.c)
    target_include_directories(test_mfont PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/third_party/stb
        ${PROJECT_BINARY_DIR}/generated ${PROJECT_SOURCE_DIR}/psprecomp/include)
    target_link_libraries(test_mfont PRIVATE psprecomp m)
    add_test(NAME mfont COMMAND test_mfont)
endif()

target_include_directories(emotionalsense-metro PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/third_party/stb
    ${METRO_GEN_DIR}
    ${PROJECT_BINARY_DIR}/generated
)
target_compile_definitions(emotionalsense-metro PRIVATE
    "METRO_EDITION_HEADER=\"editions/${METRO_EDITION}.h\""
)

if(ANDROID)
    target_include_directories(emotionalsense-metro PRIVATE ${FFMPEG_INCLUDE_DIRS})
    target_link_libraries(emotionalsense-metro PRIVATE psprecomp ${FFMPEG_LIBRARIES})
else()
    target_link_libraries(emotionalsense-metro PRIVATE psprecomp PkgConfig::FFMPEG)
endif()

file(STRINGS "${_metro_table}" _metro_fn_lines REGEX "^#define METRO_FN_[A-Z0-9_]+[ \t]+[0-9A-Fa-f]+")
set(_metro_wraps "")
foreach(_l IN LISTS _metro_fn_lines)
    string(REGEX REPLACE "^#define METRO_FN_[A-Z0-9_]+[ \t]+([0-9A-Fa-f]+).*" "-Wl,--wrap=psp_func_\\1" _w "${_l}")
    list(APPEND _metro_wraps "${_w}")
endforeach()

if(MSVC)
    target_compile_options(emotionalsense-metro PRIVATE /W1)
else()
    set_source_files_properties(${gen_srcs} PROPERTIES COMPILE_OPTIONS "-w")
    target_link_options(emotionalsense-metro PRIVATE ${_metro_wraps} -Wl,--build-id=sha1)
endif()

option(METRO_TRACE "Build the generated code with PSPRECOMP_TRACE" OFF)
if(METRO_TRACE)
    target_compile_definitions(emotionalsense-metro PRIVATE PSPRECOMP_TRACE=1)
endif()
