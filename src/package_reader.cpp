#include "package_reader.h"

#include <windows.h>

#include <msidefs.h>

#include <algorithm>
#include <cstring>
#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "database_reader.h"
#include "winstaller/package_model.h"

namespace winstaller {

namespace {

constexpr int kComponent64Bit = 256;

// Folders Windows Installer knows itself. Whatever the Directory table says, these are the real place.
bool isStandardFolder(const std::string& key) {
    static const std::set<std::string> kFolders{
        "AdminToolsFolder", "AppDataFolder", "CommonAppDataFolder", "CommonFiles64Folder", "CommonFilesFolder",
        "DesktopFolder", "FavoritesFolder", "FontsFolder", "LocalAppDataFolder", "MyPicturesFolder", "NetHoodFolder",
        "PersonalFolder", "PrintHoodFolder", "ProgramFiles64Folder", "ProgramFilesFolder", "ProgramMenuFolder",
        "RecentFolder", "SendToFolder", "StartMenuFolder", "StartupFolder", "System16Folder", "System64Folder",
        "SystemFolder", "TempFolder", "TemplateFolder", "WindowsFolder", "WindowsVolume"};
    return kFolders.count(key) != 0;
}

// The long name in a file name column: "SHORT~1.TXT|long name.txt".
std::string longName(const std::string& name) {
    const std::size_t bar = name.find('|');
    return bar == std::string::npos ? name : name.substr(bar + 1);
}

int numberIn(const std::string& text) {
    return text.empty() ? 0 : std::stoi(text);
}

// Formatted text as the author would write it: "[INSTALLDIR]bin" is "{app}\bin", and "[\[]" is "[".
std::string readable(const std::string& formatted) {
    static const std::string kInstallFolder = "[" + std::string(kInstallFolderKey) + "]";
    std::string out;
    std::size_t i = 0;
    while (i < formatted.size()) {
        if (formatted.compare(i, kInstallFolder.size(), kInstallFolder) == 0) {
            out += "{app}\\";
            i += kInstallFolder.size();
        } else if (formatted.compare(i, 2, "[\\") == 0 && i + 3 < formatted.size() && formatted[i + 3] == ']') {
            out += formatted[i + 2];
            i += 4;
        } else {
            out += formatted[i];
            ++i;
        }
    }
    return out;
}

struct Component {
    std::string code;
    std::string folder;
    int attributes = 0;
    std::string keyPath;
};

// Collects one PackageContents from the tables; owned by readPackage for one call.
class PackageReader {
public:
    explicit PackageReader(const std::filesystem::path& msi) : database_(msi) {}

    PackageContents read();

private:
    void readIdentity();
    std::string folderPath(const std::string& key, std::size_t depth = 0) const;
    void readFiles();
    void readSettings();
    void sort();

    DatabaseReader database_;
    std::map<std::string, std::vector<std::string>> directories_;   // key to parent and DefaultDir
    std::map<std::string, Component> components_;
    PackageContents contents_;
};

void PackageReader::readIdentity() {
    std::map<std::string, std::string> properties;
    for (const auto& row : database_.rows("Property", {"Property", "Value"})) {
        properties[row[0]] = row[1];
    }
    contents_.name = properties["ProductName"];
    contents_.version = properties["ProductVersion"];
    contents_.publisher = properties["Manufacturer"];
    contents_.productCode = properties["ProductCode"];
    contents_.upgradeCode = properties["UpgradeCode"];
    contents_.packageCode = database_.summaryText(PID_REVNUMBER);
    contents_.madeWith = database_.summaryText(PID_APPNAME);

    const std::string allUsers = properties["ALLUSERS"];
    if (allUsers == "1") {
        contents_.scope = "machine";
    } else if (allUsers.empty() || properties["MSIINSTALLPERUSER"] == "1") {
        contents_.scope = "user";
    } else {
        contents_.scope = "either";
    }

    // "x64;1033"
    const std::string platform = database_.summaryText(PID_TEMPLATE);
    const std::string name = platform.substr(0, platform.find(';'));
    contents_.architecture = name == "Intel" || name.empty() ? "x86" : name;
}

std::string PackageReader::folderPath(const std::string& key, std::size_t depth) const {
    const auto found = directories_.find(key);
    if (isStandardFolder(key) || found == directories_.end() || depth > directories_.size()) {
        return key;
    }
    const std::string& parent = found->second[0];
    if (parent.empty() || parent == key) {
        return key;   // the root, TARGETDIR
    }
    const std::string& names = found->second[1];
    const std::string name = longName(names.substr(0, names.find(':')));   // "target:source"
    const std::string above = folderPath(parent, depth + 1);
    return name == "." ? above : above + "/" + name;
}

void PackageReader::readFiles() {
    for (const auto& row : database_.rows("Directory", {"Directory", "Directory_Parent", "DefaultDir"})) {
        directories_[row[0]] = {row[1], row[2]};
    }
    if (directories_.count(kInstallFolderKey) != 0) {
        contents_.installFolder = folderPath(kInstallFolderKey);
    }
    for (const auto& row : database_.rows("Component", {"Component", "ComponentId", "Directory_", "Attributes", "KeyPath"})) {
        components_[row[0]] = {row[1], folderPath(row[2]), numberIn(row[3]), row[4]};
    }
    for (const auto& row : database_.rows("CreateFolder", {"Directory_", "Component_"})) {
        contents_.folders.push_back({folderPath(row[0]), components_[row[1]].code});
    }
    std::map<std::string, std::string> hashes;
    for (const auto& row : database_.rows("MsiFileHash", {"File_", "HashPart1", "HashPart2", "HashPart3", "HashPart4"})) {
        hashes[row[0]] = row[1] + " " + row[2] + " " + row[3] + " " + row[4];
    }
    for (const auto& row : database_.rows("File", {"File", "Component_", "FileName", "FileSize", "Version"})) {
        const Component& component = components_[row[1]];
        contents_.files.push_back({row[0], component.folder + "/" + longName(row[2]), std::stoull("0" + row[3]), row[4],
                                   hashes[row[0]], component.code});
    }
}

void PackageReader::readSettings() {
    for (const auto& row : database_.rows("Shortcut", {"Directory_", "Name", "Target", "Component_"})) {
        contents_.shortcuts.push_back({folderPath(row[0]) + "/" + longName(row[1]), readable(row[2]),
                                       components_[row[3]].code});
    }
    for (const auto& row : database_.rows("Environment", {"Name", "Value", "Component_"})) {
        PackagedVariable variable;
        // Signs before the name say what to do with it; '*' is the machine's variable.
        const std::size_t start = row[0].find_first_not_of("=+-!*");
        variable.name = start == std::string::npos ? row[0] : row[0].substr(start);
        variable.machine = row[0].substr(0, start).find('*') != std::string::npos;
        static const std::string kAppend = "[~];";
        variable.value = readable(row[1].compare(0, kAppend.size(), kAppend) == 0 ? row[1].substr(kAppend.size()) : row[1]);
        variable.component = components_[row[2]].code;
        contents_.variables.push_back(variable);
    }
    for (const auto& row : database_.rows("ServiceInstall", {"Name", "DisplayName", "StartName", "StartType", "Component_"})) {
        const Component& component = components_[row[4]];
        PackagedService service;
        service.name = readable(row[0]);
        service.display = readable(row[1]);
        service.account = row[2].empty() ? "LocalSystem" : readable(row[2]);
        service.start = row[3] == "2" ? "auto" : row[3] == "3" ? "manual" : row[3] == "4" ? "disabled" : row[3];
        service.component = component.code;
        for (const PackagedFile& file : contents_.files) {
            if (file.key == component.keyPath) {
                service.exe = file.path;
            }
        }
        contents_.services.push_back(service);
    }
    for (const auto& row : database_.rows("Registry", {"Root", "Key", "Name", "Value", "Component_"})) {
        const Component& component = components_[row[4]];
        PackagedRegistryValue entry;
        switch (numberIn(row[0])) {
            case 0: entry.root = "HKCR"; break;
            case 1: entry.root = "HKCU"; break;
            case 2: entry.root = "HKLM"; break;
            case 3: entry.root = "HKU"; break;
            default:   // -1 follows the scope
                entry.root = contents_.scope == "user" ? "HKCU" : contents_.scope == "machine" ? "HKLM" : "HKCU or HKLM";
        }
        entry.key = readable(row[1]);
        std::string key = entry.key;
        std::replace(key.begin(), key.end(), '\\', '/');
        entry.x86View = (component.attributes & kComponent64Bit) == 0 &&
                        ((entry.root == "HKLM" && hasX86View(Scope::Machine, key)) ||
                         (entry.root == "HKCU" && hasX86View(Scope::User, key)));
        entry.name = readable(row[2]);
        entry.value = readable(row[3]);
        entry.component = component.code;
        contents_.registry.push_back(entry);
    }
}

// Rows come in an order that differs between builds of the same config.
void PackageReader::sort() {
    const auto byPath = [](const auto& a, const auto& b) { return a.path < b.path; };
    std::sort(contents_.files.begin(), contents_.files.end(), byPath);
    std::sort(contents_.folders.begin(), contents_.folders.end(), byPath);
    std::sort(contents_.shortcuts.begin(), contents_.shortcuts.end(), byPath);
    std::sort(contents_.variables.begin(), contents_.variables.end(),
              [](const PackagedVariable& a, const PackagedVariable& b) {
                  return std::tie(a.name, a.value) < std::tie(b.name, b.value);
              });
    std::sort(contents_.services.begin(), contents_.services.end(),
              [](const PackagedService& a, const PackagedService& b) { return a.name < b.name; });
    std::sort(contents_.registry.begin(), contents_.registry.end(),
              [](const PackagedRegistryValue& a, const PackagedRegistryValue& b) {
                  return std::tie(a.root, a.key, a.name) < std::tie(b.root, b.key, b.name);
              });
}

PackageContents PackageReader::read() {
    readIdentity();
    readFiles();
    readSettings();
    sort();
    return std::move(contents_);
}

}  // namespace

PackageContents readPackage(const std::filesystem::path& msi) {
    return PackageReader(msi).read();
}

}  // namespace winstaller
