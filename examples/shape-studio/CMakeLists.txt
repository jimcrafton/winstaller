cmake_minimum_required(VERSION 3.24)
project(shape_studio VERSION 1.0.0 LANGUAGES CXX RC)
include(../common.cmake)

add_library(shapecore SHARED src/shape_core.cpp src/shape_core.h)
target_compile_definitions(shapecore PRIVATE SHAPECORE_BUILD)
add_executable(ShapeStudio WIN32 src/main.cpp src/app.rc)
target_link_libraries(ShapeStudio PRIVATE shapecore gdi32)
add_executable(shapes src/shapes_command.cpp)
target_link_libraries(shapes PRIVATE shapecore)
install(TARGETS shapecore ShapeStudio shapes RUNTIME DESTINATION bin)

# Each plugin is a DLL that the app finds by looking in its plugins folder.
foreach(plugin circle star spiral)
    add_library(${plugin} SHARED plugins/${plugin}.cpp plugins/shape_plugin.h)
    install(TARGETS ${plugin} RUNTIME DESTINATION plugins)
endforeach()

install(DIRECTORY assets/samples assets/help DESTINATION .)
