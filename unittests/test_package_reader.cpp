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

TEST_F(PackageReaderTest, ReadsServicesAndHandlers) {
    const winstaller::PackageContents read = winstaller::readPackage(build("a.msi", "1.2.3",
        "scope: \"machine\", services: [{ name: \"B[1]\", display: \"Bee\", exe: \"bin/hello.exe\" },"
        "{ name: \"A\", exe: \"bin/hello.exe\", account: \"LocalSystem\", start: \"manual\" }],"
        "shell: [{ kind: \"preview\", ext: \".foo\", dll: \"bin/hello.dll\", clsid: \"{3F2504E0-4F89-41D3-9A0C-0305E82C3301}\" }]"));
    ASSERT_EQ(read.services.size(), 2u);
    EXPECT_EQ(read.services[0].name + "|" + read.services[0].display + "|" + read.services[0].account + "|" + read.services[0].start,
              "A|A|LocalSystem|manual");
    EXPECT_EQ(read.services[1].name + "|" + read.services[1].display + "|" + read.services[1].account + "|" + read.services[1].start,
              "B[1]|Bee|NT AUTHORITY\\LocalService|auto");
    EXPECT_EQ(read.shortPath(read.services[1].exe), "bin/hello.exe");
    EXPECT_NE(read.toText().find("B[1]: bin/hello.exe"), std::string::npos);
    std::size_t found = 0;
    for (const auto& entry : read.registry) {
        const std::string row = entry.key + "|" + entry.name + "|" + entry.value;
        found += row == "Software\\Classes\\CLSID\\{3F2504E0-4F89-41D3-9A0C-0305E82C3301}\\InprocServer32||{app}\\bin\\hello.dll" ||
                 row == "Software\\Classes\\.foo\\ShellEx\\{8895b1c6-b41f-4c1c-a562-0d564250836f}||{3F2504E0-4F89-41D3-9A0C-0305E82C3301}";
        EXPECT_FALSE(entry.x86View);
    }
    EXPECT_EQ(found, 2u);
}

// 32-bit programs have their own classes in a user's registry too, and share the rest of it.
TEST_F(PackageReaderTest, KnowsTheX86PartOfAUsersRegistry) {
    winstaller::PackageModel package = model("1.0.0",
        "com: [{ dll: \"bin/hello.dll\", clsid: \"{3F2504E0-4F89-41D3-9A0C-0305E82C3301}\" }],"
        "registry: [{ key: \"Software/X\", value: \"1\" }, { key: \"Software/Classes/X\", value: \"1\" }]");
    package.architecture = winstaller::Architecture::X86;
    winstaller::PackageWriter(package).write(folder_ / "x86.msi");
    for (const auto& entry : winstaller::readPackage(folder_ / "x86.msi").registry) {
        EXPECT_EQ(entry.x86View, entry.key.find("CLSID") != std::string::npos) << entry.key;
    }
}

// The old value is in the 32-bit part, so the 64-bit version needs another component for its own.
TEST_F(PackageReaderTest, AUserAppCanGoFromX86ToX64) {
    const winstaller::ConfigResult config = winstaller::parseConfig(
        "{ id: \"com.example.app\", name: \"App\", version: \"1.0.0\", publisher: \"P\", source: \"s\","
        "registry: [{ key: \"Software/Classes/CLSID/X\", value: \"1\" }, { key: \"Software/X\", value: \"1\" }] }", "app.json5");
    ASSERT_TRUE(config.ok());
    for (const unsigned machine : {0x014Cu, 0x8664u}) {
        std::string data(70, '\0');
        data[0] = 'M';
        data[1] = 'Z';
        data[0x3C] = 64;
        data[64] = 'P';
        data[65] = 'E';
        data[68] = static_cast<char>(machine & 0xFF);
        data[69] = static_cast<char>(machine >> 8);
        const auto exe = folder_ / ("app" + std::to_string(machine) + ".exe");
        std::ofstream(exe, std::ios::binary) << data;
        const auto made = winstaller::makePackageModel(config.config, "app.json5", {{"app.exe", exe, data.size()}});
        ASSERT_TRUE(made.ok());
        winstaller::PackageWriter(made.model).write(folder_ / (std::to_string(machine) + ".msi"));
    }
    const auto before = winstaller::readPackage(folder_ / (std::to_string(0x014Cu) + ".msi"));
    const auto after = winstaller::readPackage(folder_ / (std::to_string(0x8664u) + ".msi"));
    for (const auto& old : before.registry) {
        for (const auto& now : after.registry) {
            if (old.key == now.key) {
                EXPECT_EQ(old.component != now.component, old.x86View) << old.key;
            }
        }
    }
    for (const auto& problem : winstaller::comparePackages(before, after).problems) {
        EXPECT_NE(problem.code, "left-behind") << problem.message;
        EXPECT_NE(problem.code, "deleted-by-upgrade") << problem.message;
    }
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
