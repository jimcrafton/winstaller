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

add_test_app(1 0)
add_test_app(1 1)
