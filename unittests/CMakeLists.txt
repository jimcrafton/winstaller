include(FetchContent)

FetchContent_Declare(googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG 52eb8108c5bdec04579160ae17225d66034bd723   # v1.17.0
)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

add_executable(winstaller_tests
    lex/json5_lexer_tests.cpp
    lex/json5_parser_tests.cpp
    lex/lex_tests.cpp
    lex/lexer_base_tests.cpp
    test_config.cpp
    test_file_name.cpp
    test_guid.cpp
    test_package_diff.cpp
    test_package_model.cpp
    test_product_version.cpp
    test_report.cpp
    test_schema.cpp
    test_text.cpp
)
target_link_libraries(winstaller_tests PRIVATE winstaller_core GTest::gtest_main)
if(WIN32)
    target_sources(winstaller_tests PRIVATE test_package_reader.cpp test_package_writer.cpp test_signing.cpp test_validation.cpp)
    target_link_libraries(winstaller_tests PRIVATE winstaller_msi msi cabinet)
endif()
target_compile_definitions(winstaller_tests PRIVATE WINSTALLER_SCHEMA="${PROJECT_SOURCE_DIR}/schema/winstaller.schema.json")
winstaller_compile_options(winstaller_tests)
if(MINGW)
    target_link_options(winstaller_tests PRIVATE -static)
endif()
