#include "package_writer.h"

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <system_error>
#include <vector>

#include "cabinet.h"
#include "database.h"
#include "temporary_folder.h"
#include "winstaller/file_name.h"
#include "winstaller/msi_tables.h"

namespace winstaller {

namespace {

namespace fs = std::filesystem;

constexpr const char* kStartMenu = "ProgramMenuFolder";
constexpr const char* kFeature = "Main";
constexpr const char* kIcon = "app.ico";
constexpr const char* kCabinetStream = "files.cab";
constexpr const char* kOlderVersions = "OLDERVERSIONS";
constexpr const char* kNewerVersion = "NEWERVERSION";

// Only the bits used here; the full lists are in msidefs.h.
constexpr int kComponentRegistryKeyPath = 4;
constexpr int kComponent64Bit = 256;
constexpr int kFileVital = 512;
constexpr int kFeatureNoAdvertise = 8;
constexpr int kUpgradeOnlyDetect = 2;
constexpr int kUpgradeVersionMinInclusive = 256;
constexpr int kUpgradeVersionMaxInclusive = 512;
constexpr int kSourceCompressed = 2;
constexpr int kSourceNoElevation = 8;
constexpr int kServiceOwnProcess = 0x10;
constexpr int kServiceAutomatic = 2;
constexpr int kServiceManual = 3;
constexpr int kServiceErrorNormal = 1;
constexpr int kServiceErrorVital = 0x8000;      // the install fails if the service can't be created
constexpr int kServiceEventStart = 0x1;
constexpr int kServiceEventStop = 0x2;
constexpr int kServiceEventUninstallStop = 0x20;
constexpr int kServiceEventUninstallDelete = 0x80;
constexpr int kServiceWait = 1;
constexpr int kRootFollowsScope = -1;
constexpr int kRootCurrentUser = 1;

struct FileVersion {
    std::string version;    // empty for a file without a version resource
    std::string language;
};

FileVersion fileVersion(const fs::path& file) {
    wchar_t version[64] = L"";
    wchar_t language[64] = L"";
    DWORD versionLength = 64;
    DWORD languageLength = 64;
    const UINT result = ::MsiGetFileVersionW(file.c_str(), version, &versionLength, language, &languageLength);
    if (result == ERROR_FILE_INVALID) {
        return {};
    }
    checkMsi(result, "MsiGetFileVersionW", file.u8string());
    return {fs::path(version).u8string(), fs::path(language).u8string()};
}

Value textOrNull(const std::string& text) {
    return text.empty() ? Value{} : Value{text};
}

bool is64Bit(Architecture architecture) {
    return architecture != Architecture::X86;
}

const char* templatePlatform(Architecture architecture) {
    switch (architecture) {
        case Architecture::X64: return "x64";
        case Architecture::Arm64: return "Arm64";
        case Architecture::X86: return "Intel";
    }
    throw std::runtime_error("templatePlatform: unknown architecture");
}

}  // namespace

void PackageWriter::write(const fs::path& msi) const {
    const TemporaryFolder work;
    fs::path unfinished = msi;
    unfinished += ".tmp";
    try {
        {
            Database database(unfinished, work.path());
            std::vector<const Table*> all{
                &tables::kProperty, &tables::kDirectory, &tables::kComponent, &tables::kCreateFolder, &tables::kFile,
                &tables::kMsiFileHash, &tables::kMedia, &tables::kFeature, &tables::kFeatureComponents, &tables::kRegistry,
                &tables::kShortcut, &tables::kEnvironment, &tables::kIcon, &tables::kUpgrade,
                &tables::kLaunchCondition, &tables::kInstallExecuteSequence, &tables::kInstallUISequence,
            };
            if (!model_.services.empty()) {
                all.insert(all.end(), {&tables::kServiceInstall, &tables::kServiceControl});
            }
            database.createTables(all);
            writeProperties(database);
            writeDirectories(database);
            writeComponents(database);
            writeFiles(database, work.path());
            writeSettings(database);
            writeUpgrade(database);
            writeSequences(database);
            writeSummary(database);
            database.commit();
        }
        fs::rename(unfinished, msi);
    } catch (...) {
        std::error_code ignored;
        fs::remove(unfinished, ignored);
        throw;
    }
}

void PackageWriter::writeProperties(Database& database) const {
    const auto add = [&](const char* name, const std::string& value) {
        database.insert(tables::kProperty, {std::string(name), value});
    };
    add("ProductCode", randomGuid().toString());
    add("UpgradeCode", upgradeCode(model_.id).toString());
    add("ProductName", model_.name);
    add("ProductVersion", model_.version.toString());
    add("Manufacturer", model_.publisher);
    add("ProductLanguage", "1033");
    if (model_.scope == Scope::User) {
        // Without elevation.
        add("ALLUSERS", "2");
        add("MSIINSTALLPERUSER", "1");
    } else {
        add("ALLUSERS", "1");
    }
    add("SecureCustomProperties", std::string(kOlderVersions) + ";" + kNewerVersion);
    // Replace every file. By default Windows Installer keeps an installed file with the same or a higher
    // version, which would mix the files of two releases.
    add("REINSTALLMODE", "amus");
    if (model_.icon) {
        database.insert(tables::kIcon, {std::string(kIcon), *model_.icon});
        add("ARPPRODUCTICON", kIcon);
    }
}

void PackageWriter::writeDirectories(Database& database) const {
    // In a per-user install, Windows Installer points both of these at %LocalAppData%\Programs.
    const std::string programs = is64Bit(model_.architecture) ? "ProgramFiles64Folder" : "ProgramFilesFolder";
    const std::string root = "TARGETDIR";
    database.insert(tables::kDirectory, {root, {}, std::string("SourceDir")});
    database.insert(tables::kDirectory, {programs, root, std::string(".")});
    database.insert(tables::kDirectory,
                    {std::string(kInstallFolderKey), programs, msiFileNames({model_.name}).front()});
    database.insert(tables::kDirectory, {std::string(kStartMenu), root, std::string(".")});
    for (const ModelDirectory& directory : model_.directories) {
        database.insert(tables::kDirectory, {directory.key, directory.parent, directory.name});
    }
}

void PackageWriter::writeComponents(Database& database) const {
    constexpr int kHidden = 0;
    constexpr int kAlwaysInstalled = 1;
    database.insert(tables::kFeature, {std::string(kFeature), {}, {}, {}, kHidden, kAlwaysInstalled,
                                       std::string(kInstallFolderKey), kFeatureNoAdvertise});
    for (const ModelComponent& component : model_.components) {
        const int attributes = (is64Bit(model_.architecture) ? kComponent64Bit : 0) |
                               (component.registryKeyPath ? kComponentRegistryKeyPath : 0);
        database.insert(tables::kComponent, {component.key, component.code.toString(), component.directory,
                                             attributes, {}, textOrNull(component.keyPath)});
        if (component.keyPath.empty()) {
            database.insert(tables::kCreateFolder, {component.directory, component.key});   // ICE18
        }
        database.insert(tables::kFeatureComponents, {std::string(kFeature), component.key});
    }
}

void PackageWriter::writeFiles(Database& database, const fs::path& workFolder) const {
    std::vector<CabinetFile> packed;
    for (const ModelFile& file : model_.files) {
        packed.push_back({file.disk, file.key});
        const FileVersion version = fileVersion(file.disk);
        // The sequence number is the file's place in the cabinet.
        database.insert(tables::kFile, {file.key, file.component, file.name, static_cast<int>(file.size),
                                        textOrNull(version.version), textOrNull(version.language), kFileVital,
                                        static_cast<int>(packed.size())});
        // Without a version, repair compares the contents by hash.
        if (version.version.empty()) {
            MSIFILEHASHINFO hash{};
            hash.dwFileHashInfoSize = sizeof(hash);
            checkMsi(::MsiGetFileHashW(file.disk.c_str(), 0, &hash), "MsiGetFileHashW", file.disk.u8string());
            database.insert(tables::kMsiFileHash, {
                file.key, 0, static_cast<int>(hash.dwData[0]), static_cast<int>(hash.dwData[1]),
                static_cast<int>(hash.dwData[2]), static_cast<int>(hash.dwData[3]),
            });
        }
    }

    const fs::path cabinet = workFolder / kCabinetStream;
    writeCabinet(cabinet, packed, workFolder);
    database.insertStream(kCabinetStream, cabinet);
    // '#' means the cabinet is a stream inside the MSI.
    database.insert(tables::kMedia, {1, static_cast<int>(packed.size()), {}, "#" + std::string(kCabinetStream)});
}

void PackageWriter::writeSettings(Database& database) const {
    for (const ModelRegistryValue& entry : model_.registry) {
        database.insert(tables::kRegistry, {
            entry.key,
            entry.root == RegistryRoot::Scope ? kRootFollowsScope : kRootCurrentUser,
            entry.path,
            textOrNull(entry.name),
            textOrNull(entry.value),
            entry.component,
        });
    }
    for (const ModelShortcut& shortcut : model_.shortcuts) {
        database.insert(tables::kShortcut, {shortcut.key, std::string(kStartMenu), shortcut.name, shortcut.component,
                                            shortcut.target, {}, {}, {}, {}, {}, {}, shortcut.workFolder});
    }
    // '=' sets it, '-' removes it on uninstall, '*' means the machine's PATH instead of the user's.
    // "[~];" keeps what is there and appends.
    const std::string name = model_.scope == Scope::Machine ? "=-*PATH" : "=-PATH";
    for (const ModelPathEntry& entry : model_.path) {
        database.insert(tables::kEnvironment, {entry.key, name, "[~];" + entry.folder, entry.component});
    }
    for (const ModelService& service : model_.services) {
        database.insert(tables::kServiceInstall, {
            service.key, service.name, service.display, kServiceOwnProcess,
            service.automatic ? kServiceAutomatic : kServiceManual, kServiceErrorNormal | kServiceErrorVital, {}, {},
            textOrNull(service.account), {}, {}, service.component, {},
        });
        const int events = (service.automatic ? kServiceEventStart : 0) | kServiceEventStop | kServiceEventUninstallStop |
                           kServiceEventUninstallDelete;
        database.insert(tables::kServiceControl, {service.key, service.name, events, {}, kServiceWait, service.component});
    }
}

void PackageWriter::writeUpgrade(Database& database) const {
    // Other builds of this version count as older, so that rebuilding never leaves two entries installed.
    const std::string code = upgradeCode(model_.id).toString();
    const std::string version = model_.version.toString();
    database.insert(tables::kUpgrade, {code, std::string("0.0.0"), version, {},
                                       kUpgradeVersionMinInclusive | kUpgradeVersionMaxInclusive, {},
                                       std::string(kOlderVersions)});
    database.insert(tables::kUpgrade, {code, version, {}, {}, kUpgradeOnlyDetect, {}, std::string(kNewerVersion)});
    database.insert(tables::kLaunchCondition, {
        "Installed OR NOT " + std::string(kNewerVersion),
        std::string("A newer version of [ProductName] is already installed. To go back to version [ProductVersion], "
                    "uninstall the newer one first."),
    });
}

void PackageWriter::writeSequences(Database& database) const {
    struct Step {
        const char* action;
        int sequence;
    };
    // Microsoft's suggested numbers. RemoveExistingProducts must stay after InstallFinalize: inside the
    // transaction, a failed per-user upgrade can't restore the old version's registration (docs/plan.md).
    static const Step kExecute[] = {
        {"FindRelatedProducts", 25},
        {"LaunchConditions", 100},
        {"ValidateProductID", 700},
        {"CostInitialize", 800},
        {"FileCost", 900},
        {"CostFinalize", 1000},
        {"InstallValidate", 1400},
        {"InstallInitialize", 1500},
        {"ProcessComponents", 1600},
        {"UnpublishFeatures", 1800},
        {"RemoveRegistryValues", 2600},
        {"RemoveShortcuts", 3200},
        {"RemoveEnvironmentStrings", 3300},
        {"RemoveFiles", 3500},
        {"RemoveFolders", 3600},
        {"CreateFolders", 3700},
        {"InstallFiles", 4000},
        {"CreateShortcuts", 4500},
        {"WriteRegistryValues", 5000},
        {"WriteEnvironmentStrings", 5200},
        {"RegisterUser", 6000},
        {"RegisterProduct", 6100},
        {"PublishFeatures", 6300},
        {"PublishProduct", 6400},
        {"InstallFinalize", 6600},
        {"RemoveExistingProducts", 6601},
    };
    // These need an administrator, so only packages with services have them.
    static const Step kServices[] = {
        {"StopServices", 1900},
        {"DeleteServices", 2000},
        {"InstallServices", 5800},
        {"StartServices", 5900},
    };
    static const Step kUserInterface[] = {
        {"FindRelatedProducts", 25},
        {"LaunchConditions", 100},
        {"ValidateProductID", 700},
        {"CostInitialize", 800},
        {"FileCost", 900},
        {"CostFinalize", 1000},
        {"ExecuteAction", 1300},
    };
    for (const Step& step : kExecute) {
        database.insert(tables::kInstallExecuteSequence, {std::string(step.action), {}, step.sequence});
    }
    if (!model_.services.empty()) {
        for (const Step& step : kServices) {
            database.insert(tables::kInstallExecuteSequence, {std::string(step.action), {}, step.sequence});
        }
    }
    for (const Step& step : kUserInterface) {
        database.insert(tables::kInstallUISequence, {std::string(step.action), {}, step.sequence});
    }
}

void PackageWriter::writeSummary(Database& database) const {
    SummaryInformation summary;
    summary.title = "Installation Database";
    summary.subject = model_.name;
    summary.author = model_.publisher;
    summary.platformAndLanguage = std::string(templatePlatform(model_.architecture)) + ";1033";
    summary.packageCode = randomGuid().toString();
    summary.installerVersion = 500;   // MSIINSTALLPERUSER needs Windows Installer 5.0
    summary.sourceFlags = kSourceCompressed | (model_.scope == Scope::User ? kSourceNoElevation : 0);
    database.setSummaryInformation(summary);
}

}  // namespace winstaller
