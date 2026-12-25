cmake_minimum_required(VERSION 3.24)
project(journal VERSION 1.0.0 LANGUAGES CXX RC)
include(../common.cmake)

add_executable(Journal WIN32 src/main.cpp src/user_data.cpp src/user_data.h src/app.rc)
target_link_libraries(Journal PRIVATE ole32 shell32)

install(TARGETS Journal DESTINATION .)
# Originals that the app copies to the user's own folder.
install(DIRECTORY defaults DESTINATION .)
