cmake_minimum_required(VERSION 3.24)
project(quick_notes VERSION 1.0.0 LANGUAGES CXX RC)
include(../common.cmake)

add_executable(QuickNotes WIN32 src/main.cpp src/note_file.cpp src/note_file.h src/templates.cpp src/templates.h src/app.rc)
target_link_libraries(QuickNotes PRIVATE comdlg32 shell32)

# What ships: `cmake --install build --prefix build/staging`
install(TARGETS QuickNotes DESTINATION .)
install(DIRECTORY assets/templates assets/help DESTINATION .)
