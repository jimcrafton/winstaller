#pragma once

// The JSON5 file the author writes, checked and turned into plain data. Nothing here looks at the disk:
// whether a named file exists is the package model's job.

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "winstaller/guid.h"
#include "winstaller/product_version.h"

namespace winstaller {

// Both count from 1; columns count UTF-16 units, as editors do.
struct Position {
    std::size_t line = 1;
    std::size_t column = 1;
};

struct ConfigError {
    std::string file;
    Position at;
    std::string message;   // what is wrong and how to fix it

    std::string toString() const;   // "app.json5:3:12: message"
};

// Text from the config, with its position so that later steps can report it too.
struct Text {
    std::string value;
    Position at;
};

// Paths below are relative with '/' between names. "Shipped" ones are relative to `source`.

struct Shortcut {
    Text name;
    Text target;          // shipped file
    std::string folder;   // "startMenu"
};

struct FileType {
    Text extension;       // ".curvy"
    Text name;
    Text open;            // shipped file
};

struct RegistryValue {
    Text key;             // under HKCU or HKLM, which follows the scope
    Text name;            // empty for the key's default value
    Text value;           // can contain {app}
};

// A class in a DLL that other programs create by its CLSID. "Shell" means Explorer.
struct ComClass {
    Text clsid;             // "{XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX}", upper case
    Text dll;               // shipped file
    std::string threading;  // "Apartment", "Both", "Free" or "Neutral"
};

enum class ShellHandlerKind { Thumbnail, Preview, ContextMenu, Property };

struct ShellHandler {
    ShellHandlerKind kind = ShellHandlerKind::Thumbnail;
    Text extension;         // ".curvy"
    Text dll;               // shipped file
    Text clsid;             // as in ComClass
};

enum class ServiceAccount { LocalService, NetworkService, LocalSystem };

struct Service {
    Text name;
    Text display;           // the name people see; `name` if the config has none
    Text exe;               // shipped file
    ServiceAccount account = ServiceAccount::LocalService;
    bool automatic = true;  // starts with Windows and at the end of the install
};

struct Config {
    Text id;
    Text name;
    Text publisher;
    ProductVersion version;
    Scope scope = Scope::User;
    Text source;
    std::vector<Text> exclude;
    std::optional<Text> icon;
    std::vector<Shortcut> shortcuts;
    std::vector<FileType> fileTypes;
    std::vector<Text> path;   // shipped folders; "." is the install folder itself
    std::vector<RegistryValue> registry;
    std::vector<ShellHandler> shell;
    std::vector<ComClass> com;
    std::vector<Service> services;   // only in machine scope
};

struct ConfigResult {
    Config config;                     // only complete when there are no errors
    std::vector<ConfigError> errors;   // in file order

    bool ok() const { return errors.empty(); }
};

// `text` is the file's contents in UTF-8, `file` its name for messages. `version` replaces the file's own
// version, which can then be missing.
ConfigResult parseConfig(std::string_view text, const std::string& file,
                         const std::optional<ProductVersion>& version = std::nullopt);

}  // namespace winstaller
