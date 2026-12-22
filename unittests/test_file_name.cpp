#include <gtest/gtest.h>

#include <set>
#include <string>
#include <vector>

#include "winstaller/file_name.h"

using winstaller::msiFileNames;

namespace {

std::string msiFileName(const std::string& name) {
    return msiFileNames({name}).front();
}

}  // namespace

TEST(FileName, KeepsAValidShortName) {
    EXPECT_EQ(msiFileName("hello.exe"), "hello.exe");
    EXPECT_EQ(msiFileName("Hello"), "Hello");
}

TEST(FileName, AddsAShortNameToALongOne) {
    EXPECT_EQ(msiFileName("winstallertest.exe"), "WINSTA~1.EXE|winstallertest.exe");
    EXPECT_EQ(msiFileName("winstaller Test"), "WINSTA~1|winstaller Test");
    EXPECT_EQ(msiFileName("a b.exe"), "AB~1.EXE|a b.exe");
    EXPECT_EQ(msiFileName("page.html"), "PAGE~1.HTM|page.html");
    EXPECT_EQ(msiFileName("a.b.txt"), "AB~1.TXT|a.b.txt");
    EXPECT_EQ(msiFileName(".config"), "_~1.CON|.config");
}

TEST(FileName, ShortNamesAreUniqueWithinAFolder) {
    EXPECT_EQ(msiFileNames({"longname1.txt", "longname2.txt", "LONGNA~3.TXT", "other.txt"}),
              (std::vector<std::string>{"LONGNA~1.TXT|longname1.txt", "LONGNA~2.TXT|longname2.txt",
                                        "LONGNA~3.TXT|LONGNA~3.TXT", "other.txt"}));

    std::vector<std::string> many;
    for (std::size_t i = 0; i < 1200; ++i) {
        many.push_back("module_" + std::to_string(i) + ".python");
    }
    std::set<std::string> shortNames;
    for (const std::string& name : msiFileNames(many)) {
        const std::string shortName = name.substr(0, name.find('|'));
        EXPECT_LE(shortName.size(), 12u) << shortName;
        shortNames.insert(shortName);
    }
    EXPECT_EQ(shortNames.size(), many.size());
}
