cmake_minimum_required(VERSION 3.24)
project(color_tools VERSION 1.0.0 LANGUAGES CXX)
include(../common.cmake)

# Two programs that share a DLL. The DLL has to be in the same folder as they are.
add_library(colors SHARED src/colors.cpp src/colors.h)
target_compile_definitions(colors PRIVATE COLORS_BUILD)
add_executable(color-mix src/color_mix.cpp)
target_link_libraries(color-mix PRIVATE colors)
add_executable(color-palette src/color_palette.cpp)
target_link_libraries(color-palette PRIVATE colors)

install(TARGETS colors color-mix color-palette RUNTIME DESTINATION bin)
install(DIRECTORY palettes DESTINATION share)
install(DIRECTORY docs/ DESTINATION docs)
