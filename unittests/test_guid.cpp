#include <gtest/gtest.h>

#include <string>

#include "winstaller/guid.h"

using winstaller::componentCode;
using winstaller::Guid;
using winstaller::nameBasedGuid;
using winstaller::Scope;
using winstaller::upgradeCode;

namespace {

const char* const kId = "com.example.hello";

}  // namespace

TEST(Guid, NameBasedGuidMatchesAPublishedExample) {
    // Python's uuid documentation: uuid5(NAMESPACE_DNS, 'python.org')
    const Guid dns{{0x6b, 0xa7, 0xb8, 0x10, 0x9d, 0xad, 0x11, 0xd1,
                    0x80, 0xb4, 0x00, 0xc0, 0x4f, 0xd4, 0x30, 0xc8}};
    EXPECT_EQ(nameBasedGuid(dns, "python.org").toString(), "{886313E1-3B8A-5372-9B90-0C9AEE199E5D}");
}

// FROZEN. If one of these fails, the code is wrong, not the test: installed products would lose their
// identity. Last changed on 2026-12-22, before anything had shipped. The expected values were computed separately with Python's uuid module.
TEST(Guid, DerivedCodesNeverChange) {
    EXPECT_EQ(upgradeCode(kId).toString(), "{B5174D60-7290-5D11-8488-494242B9DC8C}");
    EXPECT_EQ(componentCode(kId, Scope::User, "bin/hello.exe").toString(),
              "{9C5DBF47-503C-5DF1-AA30-562FB2F37D1F}");
    EXPECT_EQ(componentCode(kId, Scope::Machine, "bin/hello.exe").toString(),
              "{F54B4A58-4AD2-5741-9D08-FD7C4C25384B}");
    // More than one SHA-1 block.
    EXPECT_EQ(componentCode(kId, Scope::Machine, std::string(200, 'a')).toString(),
              "{D0529888-086D-5613-9E18-991EF791A424}");
    EXPECT_EQ(componentCode(kId, Scope::User, "shortcut:startMenu/Hello.lnk").toString(),
              "{4A4C3FF6-BA8E-5A48-9498-8DCF9449B1B1}");
}

TEST(Guid, SamePathSpelledDifferentlyIsTheSameComponent) {
    EXPECT_EQ(componentCode(kId, Scope::User, "bin/hello.exe"),
              componentCode(kId, Scope::User, "Bin\\Hello.EXE"));
}

TEST(Guid, EveryInputChangesTheComponent) {
    const Guid base = componentCode(kId, Scope::User, "bin/hello.exe");
    EXPECT_NE(base, componentCode("com.example.other", Scope::User, "bin/hello.exe"));
    EXPECT_NE(base, componentCode(kId, Scope::Machine, "bin/hello.exe"));
    EXPECT_NE(base, componentCode(kId, Scope::User, "bin/other.exe"));
}
