// Runs Microsoft's own checks, so it needs the Windows SDK with its MSI tools. Without them these tests are skipped.

#include "msi_test.h"

#include <msiquery.h>

#include "database.h"
#include "validation.h"

namespace {

class ValidationTest : public msi_test::MsiTest {
protected:
    void SetUp() override {
        MsiTest::SetUp();
        checks_ = winstaller::findStandardChecks(folder_);
        if (checks_.empty()) {
            GTEST_SKIP() << "the standard checks are not on this machine";
        }
    }

    // The problems that aren't expected, as text.
    std::string problems(const msi_test::fs::path& msi) {
        const winstaller::ValidationResult result = winstaller::validatePackage(msi, checks_, folder_);
        EXPECT_EQ(result.error, "");
        EXPECT_GT(result.checks, 50u);
        std::string out;
        for (const auto& problem : result.problems) {
            if (problem.severity != winstaller::Severity::Note) {
                out += problem.message + "\n";
            }
        }
        return out;
    }

    msi_test::fs::path checks_;
};

const char* const kEverything =
    "path: [\"bin\"], fileTypes: [{ ext: \".foo\", name: \"Foo\", open: \"bin/hello.exe\" }],"
    "registry: [{ key: \"Software/X\", name: \"n\", value: \"{app}\" }]";

}  // namespace

TEST_F(ValidationTest, BothScopesPassTheStandardChecks) {
    EXPECT_EQ(problems(build("user.msi", "1.0.0", kEverything)), "");
    EXPECT_EQ(problems(build("machine.msi", "1.0.0", std::string(kEverything) + ", scope: \"machine\"")), "");
}

// Windows Installer doesn't open a package for another CPU, so the copy that is checked claims to be for this one.
TEST_F(ValidationTest, ChecksAPackageForAnotherCpu) {
    winstaller::PackageModel package = model("1.0.0");
    package.architecture = winstaller::Architecture::Arm64;
    winstaller::PackageWriter(package).write(folder_ / "arm.msi");
    EXPECT_EQ(problems(folder_ / "arm.msi"), "");
}

TEST_F(ValidationTest, ReportsARealMistakeAndLeavesTheFileAlone) {
    const auto msi = build("a.msi", "1.0.0");
    {
        winstaller::MsiHandle database;
        winstaller::MsiHandle view;
        winstaller::checkMsi(::MsiOpenDatabaseW(msi.c_str(), MSIDBOPEN_DIRECT, database.receive()), "MsiOpenDatabaseW");
        winstaller::checkMsi(::MsiDatabaseOpenViewW(database.get(), L"UPDATE `File` SET `Component_` = 'missing'", view.receive()),
                             "MsiDatabaseOpenViewW");
        winstaller::checkMsi(::MsiViewExecute(view.get(), 0), "MsiViewExecute");
        winstaller::checkMsi(::MsiViewClose(view.get()), "MsiViewClose");
        winstaller::checkMsi(::MsiDatabaseCommit(database.get()), "MsiDatabaseCommit");
    }
    const auto size = msi_test::fs::file_size(msi);
    const auto time = msi_test::fs::last_write_time(msi);
    EXPECT_NE(problems(msi).find("ICE03"), std::string::npos);
    EXPECT_EQ(msi_test::fs::file_size(msi), size);
    EXPECT_EQ(msi_test::fs::last_write_time(msi), time);
}
