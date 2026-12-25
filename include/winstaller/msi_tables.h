#pragma once

// The standard Windows Installer tables this tool writes. The column types and limits are Microsoft's:
// they match the schema shipped with Orca in the Windows SDK. Plain data, no Windows headers.

#include <vector>

namespace winstaller {

struct Column {
    const char* name;
    // MsiViewGetColumnInfo's notation: a letter and a size. s = text, l = localizable text, i = integer,
    // v = binary. An upper-case letter means the column can be null.
    const char* type;
    bool key = false;

    // For the _Validation table; null where the column has no such limit.
    const char* category = nullptr;
    const char* minValue = nullptr;
    const char* maxValue = nullptr;
    const char* keyTable = nullptr;
    const char* set = nullptr;
};

struct Table {
    const char* name;
    std::vector<Column> columns;
};

namespace tables {

extern const Table kValidation;
extern const Table kProperty;
extern const Table kDirectory;
extern const Table kComponent;
extern const Table kCreateFolder;
extern const Table kFile;
extern const Table kMsiFileHash;
extern const Table kMedia;
extern const Table kFeature;
extern const Table kFeatureComponents;
extern const Table kRegistry;
extern const Table kShortcut;
extern const Table kEnvironment;
extern const Table kIcon;
extern const Table kServiceInstall;
extern const Table kServiceControl;
extern const Table kUpgrade;
extern const Table kLaunchCondition;
extern const Table kInstallExecuteSequence;
extern const Table kInstallUISequence;

}  // namespace tables

}  // namespace winstaller
