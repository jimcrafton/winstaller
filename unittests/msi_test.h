#pragma once

// Shared by the tests that build real MSI files in the temp folder. Nothing is installed.

#include <gtest/gtest.h>

#include <windows.h>

#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include "package_writer.h"
#include "winstaller/config.h"
#include "winstaller/package_model.h"

namespace msi_test {

namespace fs = std::filesystem;

inline fs::path thisExecutable() {
    std::wstring path(32768, L'\0');
    path.resize(::GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return path;
}

class MsiTest : public ::testing::Test {
protected:
    void SetUp() override {
        const std::string test = ::testing::UnitTest::GetInstance()->current_test_info()->name();
        // Not ASCII, to catch a path that goes through the ANSI code page.
        folder_ = fs::temp_directory_path() / fs::u8path(u8"winstaller-tests-\u017C-" + test + "-" +
                                                         std::to_string(::GetCurrentProcessId()));
        fs::create_directory(folder_);
    }
    void TearDown() override {
        std::error_code ignored;
        fs::remove_all(folder_, ignored);
    }

    // `more` is added to the config.
    static winstaller::PackageModel model(const std::string& version, const std::string& more = "") {
        const winstaller::ConfigResult config = winstaller::parseConfig(
            R"({ id: "com.example.hello", name: "Hello World", publisher: "Example", source: "s", version: ")" +
                version + R"(", shortcuts: [{ name: "Hello", target: "bin/hello.exe" }], )" + more + "}", "a.json5");
        EXPECT_TRUE(config.ok()) << (config.ok() ? "" : config.errors.front().toString());
        std::vector<winstaller::SourceFile> files{{"bin/hello.exe", thisExecutable(), fs::file_size(thisExecutable())}};
        if (more.find("bin/hello.dll") != std::string::npos) {
            files.push_back({"bin/hello.dll", thisExecutable(), fs::file_size(thisExecutable())});
        }
        const winstaller::PackageModelResult package = winstaller::makePackageModel(
            config.config, "a.json5", files);
        EXPECT_TRUE(package.ok());
        return package.model;
    }

    fs::path build(const std::string& name, const std::string& version, const std::string& more = "") {
        const fs::path msi = folder_ / name;
        const winstaller::PackageModel package = model(version, more);
        winstaller::PackageWriter(package).write(msi);
        return msi;
    }

    fs::path folder_;
};

}  // namespace msi_test
