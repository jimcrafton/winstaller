#include "msi_test.h"

#include <fstream>

#include "cabinet.h"
#include "database_reader.h"
#include "package_reader.h"
#include "winstaller/package_diff.h"

namespace {

class PackageReaderTest : public msi_test::MsiTest {};

}  // namespace

TEST_F(PackageReaderTest, ReadsWhatTheWriterWrote) {
    const winstaller::PackageContents read = winstaller::readPackage(build("a.msi", "1.2.3",
        "scope: \"machine\", path: [\"bin\", \".\"], fileTypes: [{ ext: \".foo\", name: \"[Foo]\", open: \"bin/hello.exe\" }],"
        "registry: [{ key: \"Software/X\", name: \"n[1]\", value: \"{app}/bin\" }]"));
    EXPECT_EQ(read.name, "Hello World");
    EXPECT_EQ(read.version, "1.2.3");
    EXPECT_EQ(read.publisher, "Example");
    EXPECT_EQ(read.scope, "machine");
    EXPECT_EQ(read.architecture, "x64");
    EXPECT_TRUE(read.madeByWinstaller());
    EXPECT_EQ(read.upgradeCode, winstaller::upgradeCode("com.example.hello").toString());
    EXPECT_EQ(read.installFolder, "ProgramFiles64Folder/Hello World");
    ASSERT_EQ(read.files.size(), 1u);
    EXPECT_EQ(read.shortPath(read.files[0].path), "bin/hello.exe");
    EXPECT_EQ(read.files[0].size, msi_test::fs::file_size(msi_test::thisExecutable()));
    EXPECT_NE(read.files[0].hash, "");
    EXPECT_EQ(read.files[0].component,
              winstaller::componentCode("com.example.hello", winstaller::Scope::Machine, "bin/hello.exe").toString());
    ASSERT_EQ(read.shortcuts.size(), 1u);
    EXPECT_EQ(read.shortcuts[0].path, "ProgramMenuFolder/Hello");
    EXPECT_EQ(read.shortcuts[0].target, "{app}\\bin\\hello.exe");
    ASSERT_EQ(read.variables.size(), 2u);
    EXPECT_EQ(read.variables[0].name, "PATH");
    EXPECT_TRUE(read.variables[0].machine);
    EXPECT_EQ(read.variables[1].value, "{app}\\bin");
    std::string found;
    for (const auto& entry : read.registry) {
        if (entry.key == "Software\\X") {
            found += entry.root + " " + entry.name + "=" + entry.value;
        }
    }
    EXPECT_EQ(found, "HKLM n[1]={app}\\bin");
}

TEST_F(PackageReaderTest, ExplainsWhatIsNotAnMsi) {
    EXPECT_NE(winstaller::msiProblem(folder_ / "missing.msi").find("doesn't exist"), std::string::npos);
    std::ofstream(folder_ / "text.msi") << "not an MSI";
    EXPECT_NE(winstaller::msiProblem(folder_ / "text.msi").find("can't be opened"), std::string::npos);
    EXPECT_EQ(winstaller::msiProblem(build("a.msi", "1.0.0")), "");
}

TEST_F(PackageReaderTest, RealPackagesOfTwoReleasesCompareClean) {
    const std::string settings = "path: [\"bin\"], fileTypes: [{ ext: \".foo\", name: \"Foo\", open: \"bin/hello.exe\" }]";
    const auto before = winstaller::readPackage(build("old.msi", "1.0.0", settings));
    EXPECT_TRUE(winstaller::comparePackages(before, winstaller::readPackage(build("new.msi", "1.1.0", settings))).problems.empty());
    const auto machine = winstaller::readPackage(build("machine.msi", "1.1.0", settings + ", scope: \"machine\""));
    ASSERT_EQ(winstaller::comparePackages(before, machine).problems.size(), 1u);
    EXPECT_EQ(winstaller::comparePackages(before, machine).problems[0].code, "scope-changed");
}

TEST_F(PackageReaderTest, UnpacksOneFileFromACabinet) {
    std::ofstream(folder_ / "one", std::ios::binary) << "first";
    std::ofstream(folder_ / "two", std::ios::binary) << "second";
    winstaller::writeCabinet(folder_ / "test.cab", {{folder_ / "one", "a"}, {folder_ / "two", "b"}}, folder_);
    EXPECT_TRUE(winstaller::extractFromCabinet(folder_ / "test.cab", "b", folder_ / "out"));
    EXPECT_EQ(msi_test::fs::file_size(folder_ / "out"), 6u);
    EXPECT_FALSE(winstaller::extractFromCabinet(folder_ / "test.cab", "c", folder_ / "none"));
    EXPECT_THROW(winstaller::extractFromCabinet(folder_ / "one", "a", folder_ / "none"), std::runtime_error);
}
