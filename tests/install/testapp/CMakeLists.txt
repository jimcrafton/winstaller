# The program the install tests install: the same exe in two versions, each in its own folder.
function(add_test_app major minor)
    set(target winstallertest_${major}_${minor}_0)
    add_executable(${target} main.cpp version.rc)
    target_compile_definitions(${target} PRIVATE TEST_MAJOR=${major} TEST_MINOR=${minor})
    set_target_properties(${target} PROPERTIES
        OUTPUT_NAME winstallertest
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${major}.${minor}.0/$<0:>"
    )
    winstaller_compile_options(${target})
    if(MINGW)
        target_link_options(${target} PRIVATE -static)
    endif()
endfunction()

# A service and a DLL with Explorer handlers, also in two versions, in the same folders.
function(add_test_service_and_handlers major minor)
    set(version ${major}_${minor}_0)
    add_executable(winstallertest_service_${version} service.cpp version.rc)
    target_link_libraries(winstallertest_service_${version} PRIVATE advapi32)
    add_library(winstallertest_shell_${version} SHARED shell.cpp shell.def version.rc)
    target_link_libraries(winstallertest_shell_${version} PRIVATE gdi32 ole32 propsys shlwapi user32)
    set_target_properties(winstallertest_service_${version} PROPERTIES OUTPUT_NAME winstallertestservice)
    set_target_properties(winstallertest_shell_${version} PROPERTIES OUTPUT_NAME winstallertestshell PREFIX "")
    foreach(target winstallertest_service_${version} winstallertest_shell_${version})
        target_compile_definitions(${target} PRIVATE TEST_MAJOR=${major} TEST_MINOR=${minor} UNICODE _UNICODE)
        set_target_properties(${target} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${major}.${minor}.0/$<0:>"
            ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/lib/${version}")
        winstaller_compile_options(${target})
    endforeach()
endfunction()

if(MSVC)
    add_test_service_and_handlers(1 0)
    add_test_service_and_handlers(1 1)
    # Asks Windows for a thumbnail, a preview and so on, the way Explorer does.
    add_executable(winstallertest_probe probe.cpp)
    target_link_libraries(winstallertest_probe PRIVATE gdi32 ole32 propsys shell32 shlwapi user32)
    target_compile_definitions(winstallertest_probe PRIVATE UNICODE _UNICODE)
    winstaller_compile_options(winstallertest_probe)
endif()

add_test_app(1 0)
add_test_app(1 1)
