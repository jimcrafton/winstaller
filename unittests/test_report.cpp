#include <gtest/gtest.h>

#include <sstream>
#include <string>

#include "winstaller/config.h"
#include "winstaller/report.h"
#include "winstaller/starter_config.h"

using winstaller::jsonQuote;
using winstaller::JsonObject;
using winstaller::Reporter;
using winstaller::Severity;

TEST(Json, EscapesWhatJsonDoesNotAllow) {
    EXPECT_EQ(jsonQuote("a\"b\\c\n\r\t\x01"), "\"a\\\"b\\\\c\\n\\r\\t\\u0001\"");
    EXPECT_EQ(jsonQuote("\xC5\xBC"), "\"\xC5\xBC\"");
    EXPECT_EQ(jsonQuote("a\xFF"), "\"a?\"");   // not UTF-8
}

TEST(Json, KeepsTheOrderOfMembers) {
    JsonObject inner;
    inner.boolean("b", true);
    EXPECT_EQ(JsonObject().text("z", "1").number("a", -2).texts("l", {"x", "y"}).texts("e", {}).objects("o", {inner}).toString(),
              R"({"z":"1","a":-2,"l":["x","y"],"e":[],"o":[{"b":true}]})");
}

TEST(Report, JsonIsOneObjectPerLineOnOneStream) {
    std::ostringstream out;
    std::ostringstream messages;
    Reporter reporter(true, out, messages);
    reporter.progress("sign", 1, 2, "a.exe");
    reporter.report({Severity::Error, "config", "wrong", "app.json5", winstaller::Position{3, 7}});
    reporter.print(std::string("for people"));
    reporter.setOutput("a.msi");
    reporter.finish("build", 1);
    EXPECT_EQ(out.str(),
              "{\"type\":\"progress\",\"step\":\"sign\",\"done\":1,\"total\":2,\"file\":\"a.exe\"}\n"
              "{\"type\":\"diagnostic\",\"severity\":\"error\",\"code\":\"config\",\"message\":\"wrong\","
              "\"file\":\"app.json5\",\"line\":3,\"column\":7}\n"
              "{\"type\":\"result\",\"command\":\"build\",\"exitCode\":1,\"output\":\"a.msi\"}\n");
    EXPECT_EQ(messages.str(), "");
}

TEST(Report, TextKeepsMessagesApartFromResults) {
    std::ostringstream out;
    std::ostringstream messages;
    Reporter reporter(false, out, messages);
    reporter.progress("sign", 1, 2, "a.exe");
    reporter.report({Severity::Error, "config", "wrong", "app.json5", winstaller::Position{3, 7}});
    reporter.report({Severity::Warning, "same-version", "careful"});
    reporter.print(std::string("for people"));
    reporter.finish("build", 1);
    EXPECT_EQ(out.str(), "for people\n");
    EXPECT_EQ(messages.str(), "app.json5:3:7: wrong\nwinstaller: warning: careful\n");
}

// An example id must never reach a release, so the starter file asks for one and for nothing else.
TEST(StarterConfig, OnlyLacksWhatTheAuthorMustDecide) {
    const winstaller::ConfigResult result = winstaller::parseConfig(winstaller::kStarterConfig, "a.json5");
    ASSERT_EQ(result.errors.size(), 2u);
    EXPECT_NE(result.errors[0].message.find("\"id\""), std::string::npos);
    EXPECT_NE(result.errors[1].message.find("\"publisher\""), std::string::npos);
}

// The lines that are commented out have to work once the comment marks are gone.
TEST(StarterConfig, TheExamplesAreValid) {
    std::string text = winstaller::kStarterConfig;
    const auto replace = [&](const std::string& from, const std::string& to) {
        const std::size_t at = text.find(from);
        ASSERT_NE(at, std::string::npos) << from;
        text.replace(at, from.size(), to);
    };
    replace("id: \"\"", "id: \"a.b\"");
    replace("publisher: \"\"", "publisher: \"P\"");
    for (const char* key : {"icon:", "shortcuts:", "fileTypes:", "path:", "registry:"}) {
        replace("// " + std::string(key), key);
    }
    const winstaller::ConfigResult result = winstaller::parseConfig(text, "a.json5");
    EXPECT_TRUE(result.ok()) << (result.ok() ? "" : result.errors.front().toString());
    EXPECT_EQ(result.config.registry.size(), 1u);
}
