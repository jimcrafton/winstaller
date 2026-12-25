#pragma once

// Everything that goes into one MSI, as plain rows: which folders, components, files and settings, with
// their keys and GUIDs. No Windows Installer calls; PackageWriter turns it into a database.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "winstaller/config.h"
#include "winstaller/guid.h"
#include "winstaller/product_version.h"

namespace winstaller {

struct SourceFile {
    std::string path;              // relative to the source folder, with '/'
    std::filesystem::path disk;
    std::uintmax_t size = 0;
};

// Every file below `folder`, in no particular order. Throws std::filesystem::filesystem_error.
std::vector<SourceFile> listSourceFiles(const std::filesystem::path& folder);

// '*' and '?' match within one name, "**" any number of folders. Upper and lower case ASCII are the same.
bool matchesPattern(std::string_view pattern, std::string_view path);

// Whether x86 and 64-bit programs see the same key under HKEY_LOCAL_MACHINE. `key` has '/' between its names.
// From "Registry Keys Affected by WOW64" (Windows 7 and later), read 2026-12-24:
// https://learn.microsoft.com/en-us/windows/win32/winprog64/shared-registry-keys
// FROZEN: the answer goes into component GUIDs. A shared key taken for a separate one is the worse mistake: an
// upgrade from x86 would delete the new version's value.
bool isSharedMachineKey(const std::string& key);

// Whether x86 programs see a key of their own instead: under HKEY_LOCAL_MACHINE for machine scope, HKEY_CURRENT_USER for
// user scope. A user's registry is shared, except for the separate keys in Software\Classes. From the same table. FROZEN.
bool hasX86View(Scope scope, const std::string& key);

// Text for a Formatted column that must come out exactly as given.
std::string escapedFormatted(std::string_view text);

struct ModelDirectory {
    std::string key;
    std::string parent;
    std::string name;       // for the DefaultDir column
};

struct ModelComponent {
    std::string key;
    Guid code;
    std::string directory;
    std::string keyPath;             // a file's key, or a registry row's; empty: the directory itself
    bool registryKeyPath = false;
};

struct ModelFile {
    std::string key;                 // also its name in the cabinet
    std::string component;
    std::string name;                // for the FileName column
    std::filesystem::path disk;
    std::uintmax_t size = 0;
};

// Follows the scope, or always the current user's part of the registry.
enum class RegistryRoot { Scope, CurrentUser };

struct ModelRegistryValue {
    std::string key;
    std::string component;
    RegistryRoot root = RegistryRoot::Scope;
    std::string path;                // the rest are Formatted
    std::string name;
    std::string value;
};

struct ModelShortcut {
    std::string key;
    std::string component;
    std::string name;                // for the Name column
    std::string target;              // Formatted
    std::string workFolder;          // a directory's key
};

struct ModelPathEntry {
    std::string key;
    std::string component;
    std::string folder;              // Formatted
};

struct ModelService {
    std::string key;
    std::string component;           // the exe's
    std::string name;                // these three are Formatted
    std::string display;
    std::string account;             // empty for LocalSystem
    bool automatic = true;
};

struct PackageModel {
    std::string id;
    std::string name;
    std::string publisher;
    ProductVersion version;
    Scope scope = Scope::User;
    Architecture architecture = Architecture::X64;
    std::optional<std::filesystem::path> icon;

    std::vector<ModelDirectory> directories;   // parents first; without the predefined ones
    std::vector<ModelComponent> components;
    std::vector<ModelFile> files;
    std::vector<ModelRegistryValue> registry;
    std::vector<ModelShortcut> shortcuts;
    std::vector<ModelPathEntry> path;
    std::vector<ModelService> services;
};

struct PackageModelResult {
    PackageModel model;                // only complete when there are no errors
    std::vector<ConfigError> errors;

    bool ok() const { return errors.empty(); }
};

// The install folder's key in the Directory table; the writer adds the row.
inline constexpr const char* kInstallFolderKey = "INSTALLDIR";

// `configFile` is for messages, `icon` the full path of the config's icon. Reads the headers of the shipped
// executables to find the architecture.
PackageModelResult makePackageModel(const Config& config, const std::string& configFile,
                                    const std::vector<SourceFile>& sourceFiles,
                                    const std::optional<std::filesystem::path>& icon = std::nullopt);

}  // namespace winstaller
