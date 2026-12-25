#pragma once

// GUIDs for an MSI.
//
// Upgrade and component codes are derived (UUID version 5) from what the author wrote, so they are the
// same on every machine and in every release. FROZEN: once an MSI built by this code has shipped, a
// change to the derivation breaks upgrades and uninstalls for everyone who installed it. The tests pin
// the exact values.

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace winstaller {

struct Guid {
    std::array<std::uint8_t, 16> bytes{};   // RFC 4122 (big-endian) order

    // Windows Installer's form: "{XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX}", upper case.
    std::string toString() const;

    bool operator==(const Guid& other) const { return bytes == other.bytes; }
    bool operator!=(const Guid& other) const { return bytes != other.bytes; }
};

enum class Scope { User, Machine };
enum class Architecture { X64, Arm64, X86 };

// RFC 4122 version 5: SHA-1 of the namespace and the name.
Guid nameBasedGuid(const Guid& nameSpace, std::string_view name);

// `productId` is the config's `id`, compared exactly.
Guid upgradeCode(std::string_view productId);

// `installedPath` is UTF-8 and relative to the install folder. '\' and '/' are the same, and so are
// upper and lower case ASCII letters. The architecture is left out on purpose: two releases for different
// CPUs install to the same path, and with different codes, removing the old one deletes the new files.
//
// Other components use a path that can't be a file's, because ':' isn't allowed in one (docs/plan.md):
// "shortcut:startMenu/Hello.lnk", "fileType:.hello", "path:Hello/bin", "folder:Hello", "registry:Software/Example/Hello/Name".
// In machine scope, "x86:" goes in front of the last three for an x86 app, whose folder and registry are elsewhere.
// In user scope only in front of "registry:", for the keys in Software\Classes that x86 programs have for themselves.
// "com:{CLSID}", with "x86:" in both scopes; "shell:thumbnail/.hello", "shell:preview/.hello", "shell:property/.hello",
// "shell:contextMenu/.hello/{CLSID}" and "previewHandler:{CLSID}".
Guid componentCode(std::string_view productId, Scope scope, std::string_view installedPath);

}  // namespace winstaller
