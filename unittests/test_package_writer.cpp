// Builds real MSI files in the temp folder and reads them back. Nothing is installed.

#include <gtest/gtest.h>

#include <windows.h>

#include <fcntl.h>
#include <fdi.h>
#include <io.h>
#include <msi.h>
#include <msidefs.h>
#include <msiquery.h>
#include <sys/stat.h>

#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "cabinet.h"
#include "database.h"
#include "package_writer.h"
#include "winstaller/text.h"
#include "winstaller/config.h"
#include "winstaller/package_model.h"

namespace fs = std::filesystem;
using winstaller::MsiHandle;

namespace {

fs::path thisExecutable() {
    std::wstring path(32768, L'\0');
    path.resize(::GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return path;
}

std::string contentsOf(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

class PackageWriterTest : public ::testing::Test {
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

    static winstaller::PackageModel model(const std::string& version, const std::string& more = "") {
        const winstaller::ConfigResult config = winstaller::parseConfig(
            R"({ id: "com.example.hello", name: "Hello World", publisher: "Example", source: "s", version: ")" +
                version + R"(", shortcuts: [{ name: "Hello", target: "bin/hello.exe" }], )" + more + "}", "a.json5");
        EXPECT_TRUE(config.ok());
        const winstaller::PackageModelResult package = winstaller::makePackageModel(
            config.config, "a.json5", {{"bin/hello.exe", thisExecutable(), fs::file_size(thisExecutable())}});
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

MsiHandle openReadOnly(const fs::path& msi) {
    MsiHandle database;
    winstaller::checkMsi(::MsiOpenDatabaseW(msi.c_str(), MSIDBOPEN_READONLY, database.receive()), "MsiOpenDatabaseW");
    return database;
}

// The first column of the first row, or "<none>".
std::string queryText(const fs::path& msi, const std::string& sql) {
    const MsiHandle database = openReadOnly(msi);
    MsiHandle view;
    MsiHandle record;
    winstaller::checkMsi(::MsiDatabaseOpenViewW(database.get(), winstaller::toWide(sql).c_str(), view.receive()),
                         "MsiDatabaseOpenViewW", sql);
    winstaller::checkMsi(::MsiViewExecute(view.get(), 0), "MsiViewExecute", sql);
    if (::MsiViewFetch(view.get(), record.receive()) != ERROR_SUCCESS) {
        return "<none>";
    }
    wchar_t text[256] = L"";
    DWORD length = 256;
    winstaller::checkMsi(::MsiRecordGetStringW(record.get(), 1, text, &length), "MsiRecordGetStringW", sql);
    return winstaller::toUtf8(text);
}

std::string property(const fs::path& msi, const std::string& name) {
    return queryText(msi, "SELECT `Value` FROM `Property` WHERE `Property` = '" + name + "'");
}

std::string packageCode(const fs::path& msi) {
    const MsiHandle database = openReadOnly(msi);
    MsiHandle summary;
    winstaller::checkMsi(::MsiGetSummaryInformationW(database.get(), nullptr, 0, summary.receive()),
                         "MsiGetSummaryInformationW");
    UINT type = 0;
    INT number = 0;
    FILETIME time{};
    wchar_t text[64] = L"";
    DWORD length = 64;
    winstaller::checkMsi(::MsiSummaryInfoGetPropertyW(summary.get(), PID_REVNUMBER, &type, &number, &time, text,
                                                      &length),
                         "MsiSummaryInfoGetPropertyW");
    return winstaller::toUtf8(text);
}

// Unpacking, to check what writeCabinet packed.

FNALLOC(allocate) { return std::malloc(cb); }
FNFREE(release) { std::free(pv); }
FNOPEN(openFile) {
    int file = -1;
    ::_sopen_s(&file, pszFile, oflag, _SH_DENYNO, pmode);
    return file;
}
FNREAD(readFile) { return static_cast<UINT>(::_read(static_cast<int>(hf), pv, cb)); }
FNWRITE(writeFile) { return static_cast<UINT>(::_write(static_cast<int>(hf), pv, cb)); }
FNCLOSE(closeFile) { return ::_close(static_cast<int>(hf)); }
FNSEEK(seekFile) { return ::_lseek(static_cast<int>(hf), dist, seektype); }

FNFDINOTIFY(unpackNext) {
    if (fdint == fdintCOPY_FILE) {
        static_cast<std::vector<std::string>*>(pfdin->pv)->push_back(pfdin->psz1);
        int file = -1;
        ::_sopen_s(&file, pfdin->psz1, _O_CREAT | _O_TRUNC | _O_WRONLY | _O_BINARY, _SH_DENYNO, _S_IREAD | _S_IWRITE);
        return file;
    }
    if (fdint == fdintCLOSE_FILE_INFO) {
        ::_close(static_cast<int>(pfdin->hf));
        return TRUE;
    }
    return 0;
}

}  // namespace

TEST_F(PackageWriterTest, WritesTheProduct) {
    const fs::path msi = build("a.msi", "1.2.3");
    EXPECT_EQ(property(msi, "ProductName"), "Hello World");
    EXPECT_EQ(property(msi, "ProductVersion"), "1.2.3");
    EXPECT_EQ(property(msi, "ALLUSERS"), "2");
    EXPECT_EQ(property(msi, "MSIINSTALLPERUSER"), "1");
    EXPECT_EQ(queryText(msi, "SELECT `VersionMax` FROM `Upgrade` WHERE `ActionProperty` = 'OLDERVERSIONS'"), "1.2.3");
    EXPECT_EQ(queryText(msi, "SELECT `VersionMin` FROM `Upgrade` WHERE `ActionProperty` = 'NEWERVERSION'"), "1.2.3");
    EXPECT_EQ(property(msi, "REINSTALLMODE"), "amus");
    EXPECT_EQ(queryText(msi, "SELECT `Cabinet` FROM `Media`"), "#files.cab");
    EXPECT_EQ(queryText(msi, "SELECT `Name` FROM `_Streams` WHERE `Name` = 'files.cab'"), "files.cab");
    EXPECT_FALSE(fs::exists(folder_ / "a.msi.tmp"));
}

// Any earlier and a failed per-user upgrade loses the old version's registration (docs/plan.md).
TEST_F(PackageWriterTest, RemovesTheOldVersionOnlyAfterTheNewOneIsInstalled) {
    const fs::path msi = build("a.msi", "1.0.0");
    const auto sequence = [&](const std::string& action) {
        return std::stoi(queryText(msi, "SELECT `Sequence` FROM `InstallExecuteSequence` WHERE `Action` = '" + action +
                                            "'"));
    };
    EXPECT_GT(sequence("RemoveExistingProducts"), sequence("InstallFinalize"));
}

TEST_F(PackageWriterTest, OnlyProductAndPackageCodesChangeBetweenBuilds) {
    const fs::path first = build("first.msi", "1.0.0");
    const fs::path second = build("second.msi", "1.0.0");
    EXPECT_NE(property(first, "ProductCode"), property(second, "ProductCode"));
    EXPECT_NE(packageCode(first), packageCode(second));
    EXPECT_EQ(property(first, "UpgradeCode"), "{B5174D60-7290-5D11-8488-494242B9DC8C}");
    EXPECT_EQ(property(first, "UpgradeCode"), property(second, "UpgradeCode"));
    for (const char* component : {"c1", "c2", "c3"}) {
        const std::string sql =
            "SELECT `ComponentId` FROM `Component` WHERE `Component` = '" + std::string(component) + "'";
        EXPECT_NE(queryText(first, sql), "<none>");
        EXPECT_EQ(queryText(first, sql), queryText(second, sql));
    }
}

// This test program has no version resource, so its contents are identified by hash.
TEST_F(PackageWriterTest, AFileWithoutAVersionGetsAHash) {
    const fs::path msi = build("a.msi", "1.0.0");
    EXPECT_EQ(queryText(msi, "SELECT `Version` FROM `File`"), "");
    EXPECT_EQ(queryText(msi, "SELECT `File_` FROM `MsiFileHash`"), "f1");
}

TEST_F(PackageWriterTest, ScopeDecidesElevationAndPath) {
    const std::string name = "SELECT `Name` FROM `Environment`";
    const fs::path user = build("user.msi", "1.0.0", "path: [\"bin\"]");
    EXPECT_EQ(queryText(user, name), "=-PATH");
    const fs::path machine = build("machine.msi", "1.0.0", "path: [\"bin\"], scope: \"machine\"");
    EXPECT_EQ(queryText(machine, name), "=-*PATH");
    EXPECT_EQ(property(machine, "ALLUSERS"), "1");
    EXPECT_EQ(property(machine, "MSIINSTALLPERUSER"), "<none>");
}

TEST_F(PackageWriterTest, KeepsNamesOutsideAscii) {
    const std::string name = "g\xC4\x99\xC5\x9B \xE6\x97\xA5";
    winstaller::PackageModel package = model("1.0.0");
    package.name = name;
    winstaller::PackageWriter(package).write(folder_ / "a.msi");
    EXPECT_EQ(property(folder_ / "a.msi", "ProductName"), name);
}

TEST_F(PackageWriterTest, AFailedBuildKeepsTheOldFile) {
    const fs::path msi = folder_ / "a.msi";
    std::ofstream(msi) << "old";
    winstaller::PackageModel package = model("1.0.0");
    package.files.front().disk = folder_ / "missing.exe";
    EXPECT_THROW(winstaller::PackageWriter(package).write(msi), std::runtime_error);
    EXPECT_EQ(contentsOf(msi), "old");
    EXPECT_FALSE(fs::exists(folder_ / "a.msi.tmp"));
}

TEST_F(PackageWriterTest, CabinetKeepsNamesOrderAndContents) {
    const std::string large(300000, 'x');
    std::ofstream(folder_ / "one", std::ios::binary) << "first";
    std::ofstream(folder_ / "two", std::ios::binary) << large;
    winstaller::writeCabinet(folder_ / "test.cab", {{folder_ / "two", "keyB"}, {folder_ / "one", "keyA"}}, folder_);

    // FDI takes ANSI paths, so it works in the current folder.
    const fs::path previous = fs::current_path();
    fs::current_path(folder_);
    ERF error{};
    std::vector<std::string> names;
    char cabinet[] = "test.cab";
    char here[] = "";
    HFDI context = ::FDICreate(allocate, release, openFile, readFile, writeFile, closeFile, seekFile, cpuUNKNOWN,
                               &error);
    const BOOL copied = ::FDICopy(context, cabinet, here, 0, unpackNext, nullptr, &names);
    ::FDIDestroy(context);
    fs::current_path(previous);

    ASSERT_TRUE(copied) << error.erfOper;
    EXPECT_EQ(names, (std::vector<std::string>{"keyB", "keyA"}));
    EXPECT_EQ(contentsOf(folder_ / "keyA"), "first");
    EXPECT_EQ(contentsOf(folder_ / "keyB"), large);
}
