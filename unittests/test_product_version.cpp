#include <gtest/gtest.h>

#include "winstaller/product_version.h"

using winstaller::parseProductVersion;

TEST(ProductVersion, ParsesThreeNumbers) {
    const auto result = parseProductVersion("1.20.300");
    ASSERT_TRUE(result.ok()) << result.error;
    EXPECT_EQ(result.version.toString(), "1.20.300");
}

TEST(ProductVersion, AcceptsAZeroFourthNumber) {
    const auto result = parseProductVersion("1.2.3.0");
    ASSERT_TRUE(result.ok()) << result.error;
    EXPECT_EQ(result.version.toString(), "1.2.3");
}

TEST(ProductVersion, RejectsAFourthNumberWindowsInstallerWouldIgnore) {
    EXPECT_NE(parseProductVersion("1.2.3.4").error.find("ignores"), std::string::npos);
}

TEST(ProductVersion, RejectsWrongShapes) {
    for (const char* text : {"", "1", "1.2", "1..2", ".1.2", "1.2.", "1.2.3.", "1.2.3.0.0", "v1.2.3", "1.2.3-beta",
                             "1.2.-3", " 1.2.3"}) {
        EXPECT_FALSE(parseProductVersion(text).ok()) << '"' << text << '"';
    }
}

TEST(ProductVersion, EnforcesWindowsInstallerLimits) {
    EXPECT_TRUE(parseProductVersion("255.255.65535").ok());
    EXPECT_FALSE(parseProductVersion("256.0.0").ok());
    EXPECT_FALSE(parseProductVersion("0.256.0").ok());
    EXPECT_FALSE(parseProductVersion("0.0.65536").ok());
    EXPECT_FALSE(parseProductVersion("4294967297.0.0").ok());   // must not wrap around to 1
}

TEST(ProductVersion, ComparesNumbersNotText) {
    EXPECT_TRUE(parseProductVersion("1.9.0").version < parseProductVersion("1.10.0").version);
    EXPECT_FALSE(parseProductVersion("2.0.0").version < parseProductVersion("1.9.9").version);
}
