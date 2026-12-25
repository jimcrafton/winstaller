cmake_minimum_required(VERSION 3.24)
project(winstaller VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Static runtime: winstaller.exe must run on a clean machine with nothing installed beside it.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(WINSTALLER_BUILD_TESTS "Build the unit tests" ${PROJECT_IS_TOP_LEVEL})

function(winstaller_compile_options target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra)
    endif()
endfunction()

# Portable part: identity, version, and later config and model. No Windows headers in here.
add_library(winstaller_core STATIC
    src/config.cpp
    src/executable.cpp
    src/file_name.cpp
    src/guid.cpp
    src/msi_tables.cpp
    src/package_contents.cpp
    src/package_diff.cpp
    src/package_model.cpp
    src/product_version.cpp
    src/report.cpp
    src/starter_config.cpp
    src/text.cpp
    src/lex/json5_lexer.cpp
    src/lex/json5_parser.cpp
    src/lex/lexer_base.cpp
    include/winstaller/config.h
    include/winstaller/executable.h
    include/winstaller/file_name.h
    include/winstaller/guid.h
    include/winstaller/msi_tables.h
    include/winstaller/package_contents.h
    include/winstaller/package_diff.h
    include/winstaller/package_model.h
    include/winstaller/product_version.h
    include/winstaller/report.h
    include/winstaller/starter_config.h
    include/winstaller/text.h
    include/lex/json5_ast.h
    include/lex/json5_lexer.h
    include/lex/json5_parser.h
    include/lex/lexer_base.h
)
target_include_directories(winstaller_core PUBLIC include)
winstaller_compile_options(winstaller_core)

# Writes the MSI, through msi.dll and cabinet.dll.
if(WIN32)
    add_library(winstaller_msi STATIC
        src/cabinet.cpp
        src/cabinet.h
        src/database.cpp
        src/database.h
        src/database_reader.cpp
        src/database_reader.h
        src/package_reader.cpp
        src/package_reader.h
        src/package_writer.cpp
        src/package_writer.h
        src/signing.cpp
        src/signing.h
        src/temporary_folder.cpp
        src/temporary_folder.h
        src/validation.cpp
        src/validation.h
    )
    target_include_directories(winstaller_msi PUBLIC src)
    target_link_libraries(winstaller_msi PUBLIC winstaller_core PRIVATE advapi32 cabinet crypt32 msi ole32)
    target_compile_definitions(winstaller_msi PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    winstaller_compile_options(winstaller_msi)
endif()

add_executable(winstaller src/main.cpp)
target_link_libraries(winstaller PRIVATE winstaller_core)
if(WIN32)
    target_sources(winstaller PRIVATE src/commands.cpp src/commands.h)
    target_link_libraries(winstaller PRIVATE winstaller_msi)
endif()
target_compile_definitions(winstaller PRIVATE WINSTALLER_VERSION="${PROJECT_VERSION}")
winstaller_compile_options(winstaller)
if(MINGW)
    target_link_options(winstaller PRIVATE -municode -static)
endif()

if(WINSTALLER_BUILD_TESTS)
    add_subdirectory(unittests)
    if(WIN32)
        add_subdirectory(tests/install/testapp)
    endif()
endif()
