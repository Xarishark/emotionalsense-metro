# Round 36: the single-window shell. It owns the SDL window and loads each edition's game library (build the game with
# -DMETRO_SHELL_LIB=ON, one build directory per edition). It does not link the runtime: everything of a game is inside its library.
find_package(SDL2 REQUIRED)
add_executable(emotionalsense-metro-shell main.c)
target_include_directories(emotionalsense-metro-shell PRIVATE ${PROJECT_SOURCE_DIR}/game)
if(TARGET SDL2::SDL2)
    target_link_libraries(emotionalsense-metro-shell PRIVATE SDL2::SDL2 ${CMAKE_DL_LIBS})
else()
    target_include_directories(emotionalsense-metro-shell PRIVATE ${SDL2_INCLUDE_DIRS})
    target_link_libraries(emotionalsense-metro-shell PRIVATE ${SDL2_LIBRARIES} ${CMAKE_DL_LIBS})
endif()
