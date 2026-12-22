#include <gtest/gtest.h>

#include "winstaller/text.h"

using winstaller::isValidUtf8;
using winstaller::toUtf8;
using winstaller::toWide;

TEST(Text, ConvertsBothWays) {
    // One, two, three and four bytes.
    const std::string utf8 = "a\xC5\xBC\xE2\x82\xAC\xF0\x9F\x98\x80";
    EXPECT_EQ(toWide(utf8), L"a\u017C\u20AC\U0001F600");
    EXPECT_EQ(toUtf8(toWide(utf8)), utf8);
    EXPECT_EQ(toWide(""), L"");
}

TEST(Text, RejectsInvalidUtf8) {
    // A lone continuation byte, a cut-off sequence, a needlessly long '/', a surrogate, past U+10FFFF.
    for (const char* text : {"\x80", "\xC5", "\xE2\x82", "\xC0\xAF", "\xED\xA0\x80", "\xF4\x90\x80\x80", "\xFF"}) {
        EXPECT_FALSE(isValidUtf8(text));
        EXPECT_THROW(toWide(text), std::runtime_error);
    }
}

TEST(Text, ReplacesABrokenSurrogatePair) {
    const std::wstring broken{static_cast<wchar_t>(0xD800), L'a'};
    EXPECT_EQ(toUtf8(broken), "\xEF\xBF\xBD" "a");
}
