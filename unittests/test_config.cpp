#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "winstaller/config.h"

using winstaller::ConfigResult;
using winstaller::parseConfig;
using winstaller::ProductVersion;
using winstaller::Scope;

namespace {

const std::string kRequired = R"(id: "com.example.app", name: "App", version: "1.2.3", publisher: "Example", source: "s",)";

ConfigResult parseWith(const std::string& more) {
    return parseConfig("{" + kRequired + "\n" + more + "}", "app.json5");
}

// All messages, one per line, for a readable failure.
std::string messages(const ConfigResult& result) {
    std::string out;
    for (const auto& error : result.errors) {
        out += error.toString() + "\n";
    }
    return out;
}

void expectOneError(const ConfigResult& result, const std::string& part) {
    EXPECT_EQ(result.errors.size(), 1u) << messages(result);
    EXPECT_NE(messages(result).find(part), std::string::npos) << messages(result);
}

}  // namespace

TEST(Config, ReadsEverything) {
    const ConfigResult result = parseConfig(R"({
        // comments are fine
        id: "com.example.curvy",
        name: "Curvy",
        version: "1.2.0",
        publisher: "Example",
        source: "build/staging",
        exclude: ["**/*.pdb", /* here too */ "tests\\**"],
        scope: "machine",
        icon: "res/app.ico",
        shortcuts: [{ name: "Curvy", target: "bin\\curvy.exe", in: "startMenu" }],
        fileTypes: [{ ext: ".curvy", name: "Curvy Document", open: "bin/curvy.exe" }],
        path: ["bin", "."],
        registry: [{ key: "Software/Example/Curvy", name: "InstallDir", value: "{app}" },
                   { key: "Software/Example/Curvy", value: "default" }],
    })", "app.json5");
    ASSERT_TRUE(result.ok()) << messages(result);
    const winstaller::Config& config = result.config;
    EXPECT_EQ(config.id.value, "com.example.curvy");
    EXPECT_EQ(config.name.value, "Curvy");
    EXPECT_EQ(config.version.toString(), "1.2.0");
    EXPECT_EQ(config.publisher.value, "Example");
    EXPECT_EQ(config.source.value, "build/staging");
    EXPECT_EQ(config.scope, Scope::Machine);
    ASSERT_EQ(config.exclude.size(), 2u);
    EXPECT_EQ(config.exclude[1].value, "tests/**");
    ASSERT_TRUE(config.icon.has_value());
    EXPECT_EQ(config.icon->value, "res/app.ico");
    ASSERT_EQ(config.shortcuts.size(), 1u);
    EXPECT_EQ(config.shortcuts[0].target.value, "bin/curvy.exe");
    EXPECT_EQ(config.shortcuts[0].folder, "startMenu");
    ASSERT_EQ(config.fileTypes.size(), 1u);
    EXPECT_EQ(config.fileTypes[0].extension.value, ".curvy");
    ASSERT_EQ(config.path.size(), 2u);
    ASSERT_EQ(config.registry.size(), 2u);
    EXPECT_EQ(config.registry[0].value.value, "{app}");
    EXPECT_EQ(config.registry[1].name.value, "");
}

TEST(Config, ScopeIsUserUnlessGiven) {
    EXPECT_EQ(parseWith("").config.scope, Scope::User);
}

TEST(Config, ErrorsHaveAPosition) {
    const ConfigResult result = parseConfig("\xEF\xBB\xBF{\r\n  " + kRequired + "\r\n  scope: \"all\",\r\n}", "dir/app.json5");
    ASSERT_EQ(result.errors.size(), 1u) << messages(result);
    EXPECT_EQ(result.errors[0].toString(), "dir/app.json5:3:10: \"scope\" must be \"user\" or \"machine\"; got \"all\"");
}

TEST(Config, ReportsEveryErrorInFileOrder) {
    const ConfigResult result = parseConfig("{\n registry: 1,\n version: \"1.2\",\n scope: \"x\",\n}", "app.json5");
    // The four missing keys are reported at the start of the config.
    ASSERT_EQ(result.errors.size(), 7u) << messages(result);
    EXPECT_EQ(result.errors[0].at.line, 1u);
    EXPECT_EQ(result.errors[4].at.line, 2u);
    EXPECT_EQ(result.errors[5].at.line, 3u);
    EXPECT_EQ(result.errors[6].at.line, 4u);
}

TEST(Config, BrokenSyntaxIsReportedAlone) {
    const ConfigResult result = parseConfig("{\n id \"a\" }", "app.json5");
    ASSERT_FALSE(result.ok());
    EXPECT_EQ(result.errors[0].at.line, 2u);
    EXPECT_EQ(messages(result).find("needs"), std::string::npos) << messages(result);
    EXPECT_FALSE(parseConfig("", "app.json5").ok());
    EXPECT_FALSE(parseConfig("\xFF", "app.json5").ok());
    EXPECT_FALSE(parseConfig("[]", "app.json5").ok());
}

TEST(Config, UnknownKeysGetASuggestion) {
    expectOneError(parseWith("shortcut: []"), "did you mean \"shortcuts\"?");
    expectOneError(parseWith("filetypes: []"), "did you mean \"fileTypes\"?");
    expectOneError(parseWith("wix: 1"), "use one of: id, name");
    expectOneError(parseWith("shortcuts: [{ name: \"A\", target: \"a.exe\", inn: \"startMenu\" }]"), "did you mean \"in\"?");
}

TEST(Config, ReadsClassesHandlersAndServices) {
    const ConfigResult result = parseWith(R"(scope: "machine",
        com: [{ clsid: "{3f2504e0-4f89-41d3-9a0c-0305e82c3301}", dll: "bin\\a.dll", threading: "Both" }],
        shell: [{ kind: "contextMenu", ext: ".foo", dll: "bin/A.DLL", clsid: "{3F2504E0-4F89-41D3-9A0C-0305E82C3301}" },
                { kind: "property", ext: ".foo", dll: "bin/b.dll", clsid: "{3F2504E0-4F89-41D3-9A0C-0305E82C3302}" }],
        services: [{ name: "Sync", display: "My Sync", exe: "bin/s.exe", account: "NetworkService", start: "manual" },
                   { name: "Other", exe: "bin/s.exe" }])");
    ASSERT_TRUE(result.ok()) << messages(result);
    const winstaller::Config& config = result.config;
    ASSERT_EQ(config.com.size(), 1u);
    EXPECT_EQ(config.com[0].clsid.value, "{3F2504E0-4F89-41D3-9A0C-0305E82C3301}");
    EXPECT_EQ(config.com[0].dll.value, "bin/a.dll");
    EXPECT_EQ(config.com[0].threading, "Both");
    ASSERT_EQ(config.shell.size(), 2u);
    EXPECT_EQ(config.shell[0].kind, winstaller::ShellHandlerKind::ContextMenu);
    EXPECT_EQ(config.shell[1].kind, winstaller::ShellHandlerKind::Property);
    ASSERT_EQ(config.services.size(), 2u);
    EXPECT_EQ(config.services[0].display.value, "My Sync");
    EXPECT_EQ(config.services[0].account, winstaller::ServiceAccount::NetworkService);
    EXPECT_FALSE(config.services[0].automatic);
    EXPECT_EQ(config.services[1].display.value, "Other");
    EXPECT_EQ(config.services[1].account, winstaller::ServiceAccount::LocalService);
    EXPECT_TRUE(config.services[1].automatic);
}

TEST(Config, ChecksClassesAndHandlers) {
    const std::string one = "clsid: \"{3F2504E0-4F89-41D3-9A0C-0305E82C3301}\"";
    for (const char* id : {"{...}", "3F2504E0-4F89-41D3-9A0C-0305E82C3301", "{00000000-0000-0000-0000-000000000000}",
                           "{3F2504E0-4F89-41D3-9A0C-0305E82C330G}"}) {
        expectOneError(parseWith("com: [{ dll: \"a.dll\", clsid: \"" + std::string(id) + "\" }]"), "source code");
    }
    expectOneError(parseWith("com: [{ dll: \"a.exe\", " + one + " }]"), "ends in \".dll\"");
    expectOneError(parseWith("com: [{ dll: \"a.dll\", threading: \"STA\", " + one + " }]"), "must be one of: Apartment");
    expectOneError(parseWith("com: [{ dll: \"a.dll\", " + one + " }, { dll: \"a.dll\", " + one + " }]"), "twice");
    const std::string handler = "ext: \".foo\", dll: \"a.dll\", " + one + " }";
    expectOneError(parseWith("com: [{ dll: \"b.dll\", " + one + " }], shell: [{ kind: \"preview\", " + handler + "]"),
                   "already in another DLL");
    expectOneError(parseWith("shell: [{ " + handler + "]"), "needs \"kind\"");
    expectOneError(parseWith("shell: [{ kind: \"icon\", " + handler + "]"), "must be one of: thumbnail, preview");
    expectOneError(parseWith("shell: [{ kind: \"preview\", " + handler + ", { kind: \"preview\", " + handler + "]"),
                   "two \"preview\" handlers");
    expectOneError(parseWith("shell: [{ kind: \"property\", " + handler + "]"), "needs \"scope\": \"machine\"");
    EXPECT_TRUE(parseWith("shell: [{ kind: \"preview\", " + handler + ", { kind: \"thumbnail\", " + handler + "]").ok());
}

TEST(Config, ChecksServices) {
    const std::string machine = "scope: \"machine\", services: ";
    expectOneError(parseWith("services: [{ name: \"A\", exe: \"a.exe\" }]"), "need \"scope\": \"machine\"");
    expectOneError(parseWith(machine + "[{ name: \"a/b\", exe: \"a.exe\" }]"), "can't contain /");
    expectOneError(parseWith(machine + "[{ name: \"" + std::string(256, 'a') + "\", exe: \"a.exe\" }]"), "255");
    expectOneError(parseWith(machine + "[{ name: \"A\", exe: \"a.exe\" }, { name: \"a\", exe: \"a.exe\" }]"), "two services");
    expectOneError(parseWith(machine + "[{ name: \"A\", exe: \"a.exe\", account: \"me\" }]"), "must be one of: LocalService");
    expectOneError(parseWith(machine + "[{ name: \"A\", exe: \"a.dll\" }]"), "ends in \".exe\"");
}

TEST(Config, RejectsARepeatedKey) {
    expectOneError(parseWith("name: \"Other\""), "given twice");
}

TEST(Config, AnotherVersionReplacesTheOneInTheFile) {
    const ProductVersion version{2, 0, 1};
    const std::string rest = R"(id: "a", name: "A", publisher: "P", source: "s" })";
    EXPECT_EQ(parseConfig("{ version: \"1.0.0\", " + rest, "a", version).config.version, version);
    EXPECT_TRUE(parseConfig("{ version: \"1.0.0.7\", " + rest, "a", version).ok());
    EXPECT_TRUE(parseConfig("{ " + rest, "a", version).ok());
    expectOneError(parseConfig("{ version: \"1.0.0.7\", " + rest, "a"), "fourth number");
}

TEST(Config, ChecksIdentity) {
    const std::string rest = R"(, version: "1.0.0", publisher: "P", source: "s" })";
    for (const char* id : {".a", "a.", "a..b", "a b", "a/b", "-a", "a.-b", "\\u017C"}) {
        EXPECT_FALSE(parseConfig("{ name: \"A\", id: \"" + std::string(id) + "\"" + rest, "a").ok()) << id;
    }
    EXPECT_TRUE(parseConfig("{ name: \"A\", id: \"com.my-company.app_2\"" + rest, "a").ok());
    for (const char* name : {"", "a/b", "a:b", "a.", "a ", " a", "nul", "COM1.x", "a\\u0000b"}) {
        EXPECT_FALSE(parseConfig("{ id: \"a\", name: \"" + std::string(name) + "\"" + rest, "a").ok()) << name;
    }
}

TEST(Config, PathsStayInsideTheSourceFolder) {
    for (const char* path : {"", "../a.exe", "a/../../b.exe", "/a.exe", "C:/a.exe", "a//b.exe", "bin/", "."}) {
        EXPECT_FALSE(parseWith("shortcuts: [{ name: \"A\", target: \"" + std::string(path) + "\" }]").ok()) << path;
    }
    EXPECT_FALSE(parseWith("path: [\"..\"]").ok());
    expectOneError(parseWith("path: [\"a;b\"]"), "separates");
}

TEST(Config, RejectsDuplicates) {
    expectOneError(parseWith("shortcuts: [{ name: \"A\", target: \"a.exe\" }, { name: \"a\", target: \"b.exe\" }]"),
                   "two shortcuts");
    expectOneError(parseWith("fileTypes: [{ ext: \".a\", name: \"A\", open: \"a.exe\" },"
                             "{ ext: \".A\", name: \"B\", open: \"a.exe\" }]"), "two file types");
    expectOneError(parseWith("path: [\"bin\", \"Bin\"]"), "twice");
    expectOneError(parseWith("registry: [{ key: \"Software/A\", name: \"n\", value: \"1\" },"
                             "{ key: \"software\\\\a\", name: \"N\", value: \"2\" }]"), "given twice");
}

TEST(Config, RegistryKeysDoNotNameAHive) {
    expectOneError(parseWith("registry: [{ key: \"HKCU/Software/A\", value: \"1\" }]"), "hive");
    expectOneError(parseWith("registry: [{ key: \"HKEY_LOCAL_MACHINE/Software/A\", value: \"1\" }]"), "hive");
    expectOneError(parseWith("registry: [{ key: \"/Software/A\", value: \"1\" }]"), "single slashes");
}

TEST(Config, ExplainsWrongTypes) {
    expectOneError(parseWith("exclude: \"*.pdb\""), "must be a list");
    expectOneError(parseWith("exclude: [1]"), "must be text in quotes");
    expectOneError(parseWith("shortcuts: [\"a.exe\"]"), "must be an object");
    expectOneError(parseWith("icon: \"app.png\""), ".ico");
}
