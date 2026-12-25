#include "winstaller/msi_tables.h"

namespace winstaller {

namespace {

constexpr bool kKey = true;
constexpr const char* kNone = nullptr;
constexpr const char* kShortMax = "32767";
constexpr const char* kLongMax = "2147483647";

Column text(const char* name, const char* type, const char* category, bool key = false) {
    return {name, type, key, category};
}

Column reference(const char* name, const char* type, const char* keyTable, bool key = false) {
    return {name, type, key, "Identifier", kNone, kNone, keyTable};
}

Column number(const char* name, const char* type, const char* minValue = nullptr, const char* maxValue = nullptr,
              bool key = false) {
    return {name, type, key, kNone, minValue, maxValue};
}

Column oneOf(const char* name, const char* type, const char* set) {
    return {name, type, false, kNone, kNone, kNone, kNone, set};
}

std::vector<Column> sequenceColumns() {
    return {
        text("Action", "s72", "Identifier", kKey),
        text("Condition", "S255", "Condition"),
        number("Sequence", "I2", "-4", kShortMax),
    };
}

}  // namespace

namespace tables {

const Table kValidation{"_Validation", {
    text("Table", "s32", "Identifier", kKey),
    text("Column", "s32", "Identifier", kKey),
    oneOf("Nullable", "s4", "Y;N"),
    number("MinValue", "I4", "-2147483647", kLongMax),
    number("MaxValue", "I4", "-2147483647", kLongMax),
    text("KeyTable", "S255", "Identifier"),
    number("KeyColumn", "I2", "1", "32"),
    oneOf("Category", "S32",
          "Text;Formatted;Template;Condition;Guid;Path;Version;Language;Identifier;Binary;UpperCase;LowerCase;"
          "Filename;Paths;AnyPath;WildCardFilename;RegPath;KeyFormatted;CustomSource;Property;Cabinet;Shortcut;URL"),
    text("Set", "S255", "Text"),
    text("Description", "S255", "Text"),
}};

const Table kProperty{"Property", {
    text("Property", "s72", "Identifier", kKey),
    text("Value", "l0", "Text"),
}};

const Table kDirectory{"Directory", {
    text("Directory", "s72", "Identifier", kKey),
    reference("Directory_Parent", "S72", "Directory"),
    text("DefaultDir", "l255", "DefaultDir"),
}};

const Table kComponent{"Component", {
    text("Component", "s72", "Identifier", kKey),
    text("ComponentId", "S38", "Guid"),
    reference("Directory_", "s72", "Directory"),
    number("Attributes", "i2"),
    text("Condition", "S255", "Condition"),
    reference("KeyPath", "S72", "File;Registry;ODBCDataSource"),
}};

const Table kCreateFolder{"CreateFolder", {
    reference("Directory_", "s72", "Directory", kKey),
    reference("Component_", "s72", "Component", kKey),
}};

const Table kFile{"File", {
    text("File", "s72", "Identifier", kKey),
    reference("Component_", "s72", "Component"),
    text("FileName", "l255", "Filename"),
    number("FileSize", "i4", "0", kLongMax),
    {"Version", "S72", false, "Version", kNone, kNone, "File"},
    text("Language", "S20", "Language"),
    number("Attributes", "I2", "0", kShortMax),
    number("Sequence", "i2", "1", kShortMax),
}};

const Table kMsiFileHash{"MsiFileHash", {
    reference("File_", "s72", "File", kKey),
    number("Options", "i2", "0", kShortMax),
    number("HashPart1", "i4"),
    number("HashPart2", "i4"),
    number("HashPart3", "i4"),
    number("HashPart4", "i4"),
}};

const Table kMedia{"Media", {
    number("DiskId", "i2", "1", kShortMax, kKey),
    number("LastSequence", "i2", "0", kShortMax),
    text("DiskPrompt", "L64", "Text"),
    text("Cabinet", "S255", "Cabinet"),
    text("VolumeLabel", "S32", "Text"),
    text("Source", "S72", "Property"),
}};

const Table kFeature{"Feature", {
    text("Feature", "s38", "Identifier", kKey),
    reference("Feature_Parent", "S38", "Feature"),
    text("Title", "L64", "Text"),
    text("Description", "L255", "Text"),
    number("Display", "I2", "0", kShortMax),
    number("Level", "i2", "0", kShortMax),
    {"Directory_", "S72", false, "UpperCase", kNone, kNone, "Directory"},
    oneOf("Attributes", "i2",
          "0;1;2;4;5;6;8;9;10;16;17;18;20;21;22;24;25;26;32;33;34;36;37;38;48;49;50;52;53;54"),
}};

const Table kFeatureComponents{"FeatureComponents", {
    reference("Feature_", "s38", "Feature", kKey),
    reference("Component_", "s72", "Component", kKey),
}};

const Table kRegistry{"Registry", {
    text("Registry", "s72", "Identifier", kKey),
    number("Root", "i2", "-1", "3"),
    text("Key", "l255", "RegPath"),
    text("Name", "L255", "Formatted"),
    text("Value", "L0", "Formatted"),
    reference("Component_", "s72", "Component"),
}};

const Table kShortcut{"Shortcut", {
    text("Shortcut", "s72", "Identifier", kKey),
    reference("Directory_", "s72", "Directory"),
    text("Name", "l128", "Filename"),
    reference("Component_", "s72", "Component"),
    text("Target", "s72", "Shortcut"),
    text("Arguments", "S255", "Formatted"),
    text("Description", "L255", "Text"),
    number("Hotkey", "I2", "0", kShortMax),
    reference("Icon_", "S72", "Icon"),
    number("IconIndex", "I2", "-32767", kShortMax),
    oneOf("ShowCmd", "I2", "1;3;7"),
    text("WkDir", "S72", "Identifier"),
    text("DisplayResourceDLL", "S100", "Formatted"),
    number("DisplayResourceId", "I4", "0", kLongMax),
    text("DescriptionResourceDLL", "S100", "Formatted"),
    number("DescriptionResourceId", "I4", "0", kLongMax),
}};

const Table kEnvironment{"Environment", {
    text("Environment", "s72", "Identifier", kKey),
    text("Name", "l255", "Text"),
    text("Value", "L255", "Formatted"),
    reference("Component_", "s72", "Component"),
}};

const Table kIcon{"Icon", {
    text("Name", "s72", "Identifier", kKey),
    text("Data", "v0", "Binary"),
}};

const Table kServiceInstall{"ServiceInstall", {
    text("ServiceInstall", "s72", "Identifier", kKey),
    text("Name", "s255", "Formatted"),
    text("DisplayName", "L255", "Formatted"),
    number("ServiceType", "i4", "-2147483647", kLongMax),
    number("StartType", "i4", "0", "4"),
    number("ErrorControl", "i4", "-2147483647", kLongMax),
    text("LoadOrderGroup", "S255", "Formatted"),
    text("Dependencies", "S255", "Formatted"),
    text("StartName", "S255", "Formatted"),
    text("Password", "S255", "Formatted"),
    text("Arguments", "S255", "Formatted"),
    reference("Component_", "s72", "Component"),
    text("Description", "L255", "Text"),
}};

const Table kServiceControl{"ServiceControl", {
    text("ServiceControl", "s72", "Identifier", kKey),
    text("Name", "l255", "Formatted"),
    number("Event", "i2", "0", "187"),
    text("Arguments", "L255", "Formatted"),
    number("Wait", "I2", "0", "1"),
    reference("Component_", "s72", "Component"),
}};

const Table kUpgrade{"Upgrade", {
    text("UpgradeCode", "s38", "Guid", kKey),
    text("VersionMin", "S20", "Text", kKey),
    text("VersionMax", "S20", "Text", kKey),
    text("Language", "S255", "Language", kKey),
    number("Attributes", "i4", "0", kLongMax, kKey),
    text("Remove", "S255", "Formatted"),
    text("ActionProperty", "s72", "UpperCase"),
}};

const Table kLaunchCondition{"LaunchCondition", {
    text("Condition", "s255", "Condition", kKey),
    text("Description", "l255", "Formatted"),
}};

const Table kInstallExecuteSequence{"InstallExecuteSequence", sequenceColumns()};
const Table kInstallUISequence{"InstallUISequence", sequenceColumns()};

}  // namespace tables

}  // namespace winstaller
