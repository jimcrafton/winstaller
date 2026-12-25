#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "winstaller/package_diff.h"

using winstaller::comparePackages;
using winstaller::PackageContents;
using winstaller::PackageDiff;
using winstaller::Severity;

namespace {

PackageContents package(const std::string& version) {
    PackageContents out;
    out.name = "Hello";
    out.version = version;
    out.productCode = "{product " + version + "}";
    out.upgradeCode = "{upgrade}";
    out.scope = "user";
    out.architecture = "x64";
    out.madeWith = "winstaller";
    out.installFolder = "ProgramFiles64Folder/Hello";
    out.files = {{"f1", "ProgramFiles64Folder/Hello/bin/a.exe", 10, version + ".0", "", "{a}"},
                 {"f2", "ProgramFiles64Folder/Hello/b.txt", 5, "", "1 2 3 4", "{b}"}};
    out.folders = {{"ProgramFiles64Folder/Hello", "{folder}"}};
    out.shortcuts = {{"ProgramMenuFolder/Hello", "{app}\\bin\\a.exe", "{shortcut}"}};
    out.registry = {{"HKCU", false, "Software\\Hello", "n", "1", "{registry}"}};
    out.variables = {{"PATH", false, "{app}\\bin", "{path}"}};
    return out;
}

std::vector<std::string> codes(const PackageDiff& diff) {
    std::vector<std::string> out;
    for (const auto& problem : diff.problems) {
        out.push_back(problem.code);
    }
    return out;
}

using Codes = std::vector<std::string>;

}  // namespace

TEST(PackageDiff, AnOrdinaryReleaseHasNoProblems) {
    PackageContents after = package("1.1.0");
    after.files[1].path = "ProgramFiles64Folder/Hello/c.txt";
    after.files[1].component = "{c}";
    const PackageDiff diff = comparePackages(package("1.0.0"), after);
    EXPECT_EQ(codes(diff), Codes{});
    EXPECT_EQ(diff.added, (std::vector<std::string>{"c.txt"}));
    EXPECT_EQ(diff.removed, (std::vector<std::string>{"b.txt"}));
    EXPECT_EQ(diff.changed, (std::vector<std::string>{"bin/a.exe"}));
}

TEST(PackageDiff, CatchesWhatStopsAnUpgrade) {
    const PackageContents before = package("1.1.0");
    PackageContents after = package("1.2.0");
    after.scope = "machine";
    EXPECT_EQ(codes(comparePackages(before, after)), Codes{"scope-changed"});
    EXPECT_EQ(comparePackages(before, after).problems[0].severity, Severity::Error);

    after = package("1.2.0");
    after.upgradeCode = "{another}";
    EXPECT_EQ(codes(comparePackages(before, after)), Codes{"id-changed"});

    EXPECT_EQ(codes(comparePackages(before, package("1.0.0"))), Codes{"lower-version"});
    EXPECT_EQ(codes(comparePackages(before, before)), Codes{"same-build"});
}

TEST(PackageDiff, AnotherBuildOfTheSameVersionIsOnlyAWarning) {
    PackageContents after = package("1.0.0");
    after.productCode = "{another}";
    const PackageDiff diff = comparePackages(package("1.0.0"), after);
    EXPECT_EQ(codes(diff), Codes{"same-version"});
    EXPECT_EQ(diff.problems[0].severity, Severity::Warning);
}

// The old version is removed last, so what it shares with the new one must have the same component.
TEST(PackageDiff, FindsWhatTheUpgradeWouldDelete) {
    PackageContents after = package("1.1.0");
    after.files[0].component = "{another}";
    after.registry[0].component = "{one more}";
    EXPECT_EQ(codes(comparePackages(package("1.0.0"), after)), (Codes{"deleted-by-upgrade", "deleted-by-upgrade"}));
}

TEST(PackageDiff, FindsWhatTheUpgradeWouldLeaveBehind) {
    PackageContents after = package("1.1.0");
    after.registry[0].name = "renamed";
    EXPECT_EQ(codes(comparePackages(package("1.0.0"), after)), Codes{"left-behind"});
}

// The bug of 2026-12-24: from x86 to x64 in machine scope, everything moves but these kept their components.
TEST(PackageDiff, FindsAnX86InstallLeftBehind) {
    PackageContents before = package("1.0.0");
    PackageContents after = package("1.1.0");
    before.scope = after.scope = "machine";
    before.architecture = "x86";
    before.installFolder = "ProgramFilesFolder/Hello";
    before.files[0].path = "ProgramFilesFolder/Hello/bin/a.exe";
    before.files[1].path = "ProgramFilesFolder/Hello/b.txt";
    before.folders[0].path = "ProgramFilesFolder/Hello";
    before.registry[0].root = after.registry[0].root = "HKLM";
    before.registry[0].x86View = true;
    EXPECT_EQ(codes(comparePackages(before, after)),
              (Codes{"architecture-changed", "left-behind", "left-behind", "left-behind"}));

    // A per-user install has one folder for both.
    before.scope = after.scope = "user";
    before.registry[0].x86View = false;
    EXPECT_EQ(codes(comparePackages(before, after)), Codes{"architecture-changed"});
}

// Windows Installer removes a service with the component of its exe, so its name and its exe have to change together.
TEST(PackageDiff, AServiceAndItsExeChangeTogether) {
    PackageContents before = package("1.0.0");
    before.scope = "machine";
    before.services = {{"Sync", "Sync", before.files[0].path, "LocalSystem", "auto", before.files[0].component}};
    PackageContents after = before;
    after.version = "1.1.0";
    after.productCode = "{another}";
    EXPECT_EQ(codes(comparePackages(before, after)), Codes{});

    PackageContents renamed = after;
    renamed.services[0].name = "Sync2";
    EXPECT_EQ(codes(comparePackages(before, renamed)), Codes{"left-behind"});

    PackageContents dropped = after;
    dropped.services.clear();
    EXPECT_EQ(codes(comparePackages(before, dropped)), Codes{"left-behind"});
    dropped.files.erase(dropped.files.begin());
    EXPECT_EQ(codes(comparePackages(before, dropped)), Codes{});

    PackageContents moved = after;
    moved.files[0].path = "ProgramFiles64Folder/Hello/new/a.exe";
    moved.files[0].component = moved.services[0].component = "{moved}";
    moved.services[0].exe = moved.files[0].path;
    EXPECT_EQ(codes(comparePackages(before, moved)), Codes{"deleted-by-upgrade"});
    moved.services[0].name = "Sync2";
    EXPECT_EQ(codes(comparePackages(before, moved)), Codes{});
}
