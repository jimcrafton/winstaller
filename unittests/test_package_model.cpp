#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "winstaller/config.h"
#include "winstaller/package_model.h"

namespace fs = std::filesystem;
using winstaller::escapedFormatted;
using winstaller::matchesPattern;
using winstaller::PackageModel;
using winstaller::PackageModelResult;
using winstaller::SourceFile;

namespace {

class PackageModelTest : public ::testing::Test {
protected:
    void SetUp() override {
        folder_ = fs::temp_directory_path() /
                  (std::string("winstaller-model-") + ::testing::UnitTest::GetInstance()->current_test_info()->name());
        fs::create_directories(folder_);
    }
    void TearDown() override {
        std::error_code ignored;
        fs::remove_all(folder_, ignored);
    }

    // The smallest file that has a PE header.
    SourceFile program(const std::string& path, unsigned machine = 0x8664) {
        std::string data(70, '\0');
        data[0] = 'M';
        data[1] = 'Z';
        data[0x3C] = 64;
        data[64] = 'P';
        data[65] = 'E';
        data[68] = static_cast<char>(machine & 0xFF);
        data[69] = static_cast<char>(machine >> 8);
        const fs::path disk = folder_ / ("program" + std::to_string(count_));
        ++count_;
        std::ofstream(disk, std::ios::binary) << data;
        return {path, disk, data.size()};
    }

    static PackageModelResult make(const std::string& more, const std::vector<SourceFile>& files) {
        const winstaller::ConfigResult config = winstaller::parseConfig(
            R"({ id: "com.example.app", name: "App", version: "1.0.0", publisher: "P", source: "s",)" "\n" + more + "}",
            "app.json5");
        EXPECT_TRUE(config.ok()) << (config.ok() ? "" : config.errors.front().toString());
        return winstaller::makePackageModel(config.config, "app.json5", files);
    }

    fs::path folder_;
    std::size_t count_ = 0;
};

std::string messages(const PackageModelResult& result) {
    std::string out;
    for (const auto& error : result.errors) {
        out += error.toString() + "\n";
    }
    return out;
}

void expectOneError(const PackageModelResult& result, const std::string& part) {
    EXPECT_EQ(result.errors.size(), 1u) << messages(result);
    EXPECT_NE(messages(result).find(part), std::string::npos) << messages(result);
}

SourceFile plain(const std::string& path) {
    return {path, path, 1};
}

}  // namespace

TEST(Pattern, MatchesLikeAGlob) {
    EXPECT_TRUE(matchesPattern("**/*.pdb", "a.pdb"));
    EXPECT_TRUE(matchesPattern("**/*.pdb", "x/y/a.PDB"));
    EXPECT_FALSE(matchesPattern("**/*.pdb", "x/a.pdb.txt"));
    EXPECT_TRUE(matchesPattern("*.pdb", "a.pdb"));
    EXPECT_FALSE(matchesPattern("*.pdb", "x/a.pdb"));
    EXPECT_TRUE(matchesPattern("tests/**", "tests/a/b.txt"));
    EXPECT_FALSE(matchesPattern("tests/**", "mytests/a.txt"));
    EXPECT_TRUE(matchesPattern("**/__pycache__/**", "a/__pycache__/b.pyc"));
    EXPECT_TRUE(matchesPattern("a?c", "abc"));
    EXPECT_FALSE(matchesPattern("a?c", "a/c"));
}

TEST(Formatted, EscapesWhatWindowsInstallerWouldExpand) {
    EXPECT_EQ(escapedFormatted("a[b]{c}"), "a[\\[]b[\\]][\\{]c[\\}]");
}

TEST_F(PackageModelTest, BuildsTheFolderTree) {
    const PackageModelResult result = make("exclude: [\"**/*.pdb\"]", {plain("lib/deep/b.txt"), plain("readme.txt"),
                                                                       plain("lib/a.txt"), plain("x/only.pdb")});
    ASSERT_TRUE(result.ok()) << messages(result);
    const PackageModel& model = result.model;
    ASSERT_EQ(model.directories.size(), 2u);   // "x" has nothing left
    EXPECT_EQ(model.directories[0].name, "lib");
    EXPECT_EQ(model.directories[0].parent, "INSTALLDIR");
    EXPECT_EQ(model.directories[1].name, "deep");
    EXPECT_EQ(model.directories[1].parent, model.directories[0].key);
    ASSERT_EQ(model.files.size(), 3u);
    ASSERT_EQ(model.components.size(), 4u);
    EXPECT_EQ(model.components[0].directory, "INSTALLDIR");   // the install folder itself
    EXPECT_EQ(model.components[0].keyPath, "");
    EXPECT_EQ(model.files[0].name, "a.txt");
    EXPECT_EQ(model.components[1].directory, model.directories[0].key);
    EXPECT_EQ(model.components[1].keyPath, model.files[0].key);
    EXPECT_EQ(model.components[1].code,
              winstaller::componentCode("com.example.app", winstaller::Scope::User, "lib/a.txt"));
}

// FROZEN, like the values in test_guid.cpp: these paths go into the GUIDs of installed products.
TEST_F(PackageModelTest, ComponentPathsNeverChange) {
    const PackageModelResult result = make("shortcuts: [{ name: \"My App\", target: \"bin/a.exe\" }],"
                                           "fileTypes: [{ ext: \".foo\", name: \"Foo\", open: \"bin/a.exe\" }],"
                                           "path: [\"bin\", \".\"], registry: [{ key: \"Software/X\", name: \"n\", value: \"1\" }]",
                                           {program("bin/a.exe")});
    ASSERT_TRUE(result.ok()) << messages(result);
    const std::vector<std::string> paths{"folder:App", "bin/a.exe", "shortcut:startMenu/My App.lnk", "fileType:.foo",
                                         "path:App/bin", "path:App", "registry:Software/X/n"};
    ASSERT_EQ(result.model.components.size(), paths.size());
    for (std::size_t i = 0; i < paths.size(); ++i) {
        EXPECT_EQ(result.model.components[i].code,
                  winstaller::componentCode("com.example.app", winstaller::Scope::User, paths[i])) << paths[i];
    }
}

// FROZEN too. In machine scope, x86 has its own Program Files and its own view of most of HKLM\Software.
TEST_F(PackageModelTest, OnlyX86MachineComponentPathsNameTheArchitecture) {
    const auto codes = [&](const std::string& scope, unsigned machine) {
        const PackageModelResult result = make(
            "scope: \"" + scope + "\", shortcuts: [{ name: \"My App\", target: \"bin/a.exe\" }],"
            "fileTypes: [{ ext: \".foo\", name: \"Foo\", open: \"bin/a.exe\" }], path: [\"bin\"], registry: ["
            "{ key: \"Software/X\", name: \"n\", value: \"1\" },"
            "{ key: \"Software/ClassesX\", name: \"n\", value: \"1\" },"
            "{ key: \"Software/Classes/CLSID/X\", name: \"n\", value: \"1\" },"
            "{ key: \"Software/Classes/X\", name: \"n\", value: \"1\" },"
            "{ key: \"SOFTWARE\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\App Paths\\\\a.exe\", name: \"n\", value: \"1\" },"
            "{ key: \"Software/WOW6432Node/X\", name: \"n\", value: \"1\" },"
            "{ key: \"System/X\", name: \"n\", value: \"1\" }]",
            {program("bin/a.exe", machine)});
        EXPECT_TRUE(result.ok()) << messages(result);
        std::vector<std::string> out;
        for (const auto& component : result.model.components) {
            out.push_back(component.code.toString());
        }
        return out;
    };
    const auto expected = [](winstaller::Scope scope, const std::string& x86) {
        std::vector<std::string> out;
        for (const std::string& path : std::vector<std::string>{
                 x86 + "folder:App", "bin/a.exe", "shortcut:startMenu/My App.lnk", "fileType:.foo", x86 + "path:App/bin",
                 x86 + "registry:Software/X/n", x86 + "registry:Software/ClassesX/n",
                 x86 + "registry:Software/Classes/CLSID/X/n", "registry:Software/Classes/X/n",
                 "registry:Software/Microsoft/Windows/CurrentVersion/App Paths/a.exe/n",
                 "registry:Software/WOW6432Node/X/n", "registry:System/X/n"}) {
            out.push_back(winstaller::componentCode("com.example.app", scope, path).toString());
        }
        return out;
    };
    EXPECT_EQ(codes("machine", 0x014C), expected(winstaller::Scope::Machine, "x86:"));
    EXPECT_EQ(codes("machine", 0x8664), expected(winstaller::Scope::Machine, ""));
    EXPECT_EQ(codes("machine", 0xAA64), expected(winstaller::Scope::Machine, ""));
    EXPECT_EQ(codes("user", 0x014C), expected(winstaller::Scope::User, ""));
}

TEST_F(PackageModelTest, TheOrderOnDiskDoesNotMatter) {
    const PackageModelResult a = make("", {plain("b.txt"), plain("A.txt"), plain("c/d.txt")});
    const PackageModelResult b = make("", {plain("c/d.txt"), plain("A.txt"), plain("b.txt")});
    ASSERT_EQ(a.model.files.size(), b.model.files.size());
    for (std::size_t i = 0; i < a.model.files.size(); ++i) {
        EXPECT_EQ(a.model.files[i].name, b.model.files[i].name);
        EXPECT_EQ(a.model.components[i].code, b.model.components[i].code);
    }
}

TEST_F(PackageModelTest, FilesAndFoldersShareShortNames) {
    const PackageModelResult result = make("", {plain("longfolder/a.txt"), plain("longfolderfile")});
    ASSERT_TRUE(result.ok());
    EXPECT_EQ(result.model.directories[0].name, "LONGFO~1|longfolder");
    EXPECT_EQ(result.model.files[1].name, "LONGFO~2|longfolderfile");
}

TEST_F(PackageModelTest, NamedProgramsDecideTheArchitecture) {
    const std::string shortcut = "shortcuts: [{ name: \"A\", target: \"bin/a.exe\" }]";
    const std::vector<SourceFile> files{program("bin/a.exe", 0xAA64), program("python/t32.exe", 0x014C)};
    const PackageModelResult named = make(shortcut, files);
    ASSERT_TRUE(named.ok()) << messages(named);
    EXPECT_EQ(named.model.architecture, winstaller::Architecture::Arm64);
    expectOneError(make("", files), "one CPU");
    expectOneError(make("shortcuts: [{ name: \"A\", target: \"bin/a.exe\" }, { name: \"B\", target: \"python/t32.exe\" }]",
                        files), "app.json5:2:");
}

TEST_F(PackageModelTest, ReportsWhatIsNotShipped) {
    const std::vector<SourceFile> files{program("bin/a.exe")};
    expectOneError(make("shortcuts: [{ name: \"A\", target: \"bin/b.exe\" }]", files), "not among the files");
    expectOneError(make("path: [\"lib\"]", files), "not a folder");
    expectOneError(make("exclude: [\"**\"]", files), "left after \"exclude\"");
    expectOneError(make("", {}), "nothing to ship");
    expectOneError(make("", {plain("a.txt"), plain("A.txt")}), "upper and lower case");
    expectOneError(make("fileTypes: [{ ext: \".x\", name: \"X\", open: \"a.txt\" }]", {plain("a.txt")}), "must be an .exe");
}

TEST_F(PackageModelTest, SettingsBecomeRegistryRows) {
    const PackageModelResult result = make(
        "shortcuts: [{ name: \"My App\", target: \"bin/a.exe\" }],"
        "fileTypes: [{ ext: \".Foo\", name: \"Foo Document\", open: \"bin/a.exe\" }],"
        "path: [\"bin\", \".\"],"
        "registry: [{ key: \"Software/X\", name: \"n[1]\", value: \"{app}/bin;{app};{x}\" }, { key: \"Software/X\", value: \"#1\" }]",
        {program("bin/a.exe")});
    ASSERT_TRUE(result.ok()) << messages(result);
    const PackageModel& model = result.model;
    const auto find = [&](const std::string& path, const std::string& name) -> std::string {
        for (const auto& row : model.registry) {
            if (row.path == path && row.name == name) {
                return row.value.empty() ? "<empty>" : row.value;
            }
        }
        return "<missing>";
    };
    EXPECT_EQ(find("Software\\winstaller\\com.example.app", "shortcut:startMenu/My App.lnk"), "#1");
    EXPECT_EQ(find("Software\\Classes\\com.example.app.foo", ""), "Foo Document");
    EXPECT_EQ(find("Software\\Classes\\com.example.app.foo\\shell\\open\\command", ""),
              "\"[INSTALLDIR]bin\\a.exe\" \"%1\"");
    EXPECT_EQ(find("Software\\Classes\\.foo\\OpenWithProgids", "com.example.app.foo"), "<empty>");
    EXPECT_EQ(find("Software\\X", "n[\\[]1[\\]]"), "[INSTALLDIR]bin;[INSTALLDIR];[\\{]x[\\}]");
    EXPECT_EQ(find("Software\\X", ""), "##1");

    ASSERT_EQ(model.shortcuts.size(), 1u);
    EXPECT_EQ(model.shortcuts[0].target, "[INSTALLDIR]bin\\a.exe");
    EXPECT_EQ(model.shortcuts[0].workFolder, model.directories[0].key);
    ASSERT_EQ(model.path.size(), 2u);
    EXPECT_EQ(model.path[0].folder, "[INSTALLDIR]bin");
    EXPECT_EQ(model.path[1].folder, "[INSTALLDIR]");

    // Every component's key path is a row of its own.
    ASSERT_EQ(model.components.size(), 1u + 1u + 1u + 1u + 2u + 2u);
    for (const auto& component : model.components) {
        if (component.registryKeyPath) {
            EXPECT_TRUE(std::any_of(model.registry.begin(), model.registry.end(), [&](const auto& row) {
                return row.key == component.keyPath && row.component == component.key;
            })) << component.key;
        }
    }
}
