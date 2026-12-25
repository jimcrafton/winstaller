// The published JSON Schema is written by hand, so this compares it with what the config reader accepts.

#include <gtest/gtest.h>

#include <lex/json5_parser.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "winstaller/config.h"
#include "winstaller/text.h"

namespace {

using lex::json5::ASTNode;

const ASTNode* member(const ASTNode* object, const std::string& key) {
    if (object == nullptr) {
        return nullptr;
    }
    for (const auto& child : object->children()) {
        if (!child->isComment() && winstaller::toUtf8(child->key) == key) {
            return child->valueNode();
        }
    }
    return nullptr;
}

std::vector<std::string> keysOf(const ASTNode* object) {
    std::vector<std::string> out;
    if (object != nullptr) {
        for (const auto& child : object->children()) {
            out.push_back(winstaller::toUtf8(child->key));
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

// The reader lists every key it knows when it meets one it doesn't.
std::vector<std::string> knownKeys(const std::string& config) {
    static const std::string kMarker = "use one of: ";
    for (const auto& error : winstaller::parseConfig(config, "a.json5").errors) {
        const std::size_t at = error.message.find(kMarker);
        if (at == std::string::npos) {
            continue;
        }
        std::vector<std::string> out;
        std::string rest = error.message.substr(at + kMarker.size());
        while (!rest.empty()) {
            const std::size_t comma = rest.find(", ");
            out.push_back(rest.substr(0, comma));
            rest = comma == std::string::npos ? "" : rest.substr(comma + 2);
        }
        std::sort(out.begin(), out.end());
        return out;
    }
    return {};
}

}  // namespace

TEST(Schema, HasTheSameKeysAsTheConfigReader) {
    std::ifstream in(WINSTALLER_SCHEMA, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    ASSERT_FALSE(text.empty());
    const std::wstring source = winstaller::toWide(text);
    const lex::json5::ParseResult schema = lex::json5::parse(source);
    ASSERT_TRUE(schema.errors.empty());
    const ASTNode* properties = member(schema.root.get(), "properties");

    EXPECT_EQ(keysOf(properties), knownKeys("{ zzzzzzzzzzzzzzzz: 1 }"));
    for (const std::string list : {"shortcuts", "fileTypes", "registry", "shell", "com", "services"}) {
        const std::vector<std::string> known = knownKeys("{ " + list + ": [{ zzzzzzzzzzzzzzzz: 1 }] }");
        EXPECT_FALSE(known.empty()) << list;
        EXPECT_EQ(keysOf(member(member(member(properties, list), "items"), "properties")), known) << list;
    }
}
