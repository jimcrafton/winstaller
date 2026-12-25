#pragma once

// What an MSI holds, in the terms of the config instead of tables. Plain data: PackageReader fills it from a file.

#include <cstdint>
#include <string>
#include <vector>

#include "winstaller/report.h"

namespace winstaller {

// Paths have '/' between names and start with a Windows Installer folder: "ProgramFiles64Folder/Hello/bin/hello.exe".
// `component` is the GUID of the component something belongs to.

struct PackagedFile {
    std::string key;
    std::string path;
    std::uint64_t size = 0;
    std::string version;    // empty for a file without one, which has a hash instead
    std::string hash;
    std::string component;
};

struct PackagedFolder {     // one that is created even when it stays empty
    std::string path;
    std::string component;
};

struct PackagedShortcut {
    std::string path;
    std::string target;
    std::string component;
};

struct PackagedRegistryValue {
    std::string root;       // "HKCU", "HKLM", "HKCR" or "HKU"; "HKCU or HKLM" if the installing user decides
    bool x86View = false;   // in a part of the registry that only 32-bit programs see
    std::string key;        // with '\'
    std::string name;       // empty for the default value
    std::string value;
    std::string component;
};

struct PackagedVariable {   // an entry for an environment variable, normally PATH
    std::string name;
    bool machine = false;
    std::string value;
    std::string component;
};

struct PackagedService {
    std::string name;
    std::string display;
    std::string exe;            // the file's path
    std::string account;        // "LocalSystem" if the MSI names none
    std::string start;          // "auto", "manual", "disabled", or a number winstaller doesn't know
    std::string component;
};

struct PackageContents {
    std::string name;
    std::string version;
    std::string publisher;
    std::string productCode;
    std::string upgradeCode;
    std::string packageCode;
    std::string scope;           // "user", "machine", or "either" if it is chosen during the install
    std::string architecture;    // "x64", "Arm64" or "x86"
    std::string madeWith;        // the program that wrote the MSI
    std::string installFolder;   // empty if the MSI has no folder with winstaller's key for it
    std::vector<PackagedFile> files;
    std::vector<PackagedFolder> folders;
    std::vector<PackagedShortcut> shortcuts;
    std::vector<PackagedRegistryValue> registry;
    std::vector<PackagedVariable> variables;
    std::vector<PackagedService> services;

    bool madeByWinstaller() const { return madeWith == "winstaller"; }
    // Relative to the install folder where possible: "bin/hello.exe".
    std::string shortPath(const std::string& path) const;

    std::string toText() const;
    JsonObject toJson() const;
};

}  // namespace winstaller
