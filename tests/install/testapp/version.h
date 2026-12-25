#pragma once

#define TEST_TEXT_OF_(x) L## #x
#define TEST_TEXT_OF(x) TEST_TEXT_OF_(x)
#define TEST_VERSION TEST_TEXT_OF(TEST_MAJOR) L"." TEST_TEXT_OF(TEST_MINOR) L".0"
