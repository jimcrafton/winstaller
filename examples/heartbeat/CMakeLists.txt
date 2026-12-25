cmake_minimum_required(VERSION 3.24)
project(heartbeat VERSION 1.0.0 LANGUAGES CXX)
include(../common.cmake)

add_executable(heartbeat-service src/service.cpp src/log_file.cpp src/log_file.h)
add_executable(heartbeat src/heartbeat_command.cpp src/log_file.cpp src/log_file.h)
foreach(target heartbeat-service heartbeat)
    target_link_libraries(${target} PRIVATE advapi32 ole32 shell32)
endforeach()

install(TARGETS heartbeat-service DESTINATION service)
install(TARGETS heartbeat DESTINATION bin)
install(FILES docs/heartbeat.md DESTINATION docs)
