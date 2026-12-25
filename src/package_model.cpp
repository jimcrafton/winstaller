#include "winstaller/package_model.h"

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

#include "winstaller/executable.h"
#include "winstaller/file_name.h"

namespace winstaller {

namespace {

namespace fs = std::filesystem;

constexpr std::size_t kMaxFiles = 32767;             // File.Sequence is a 16-bit number
constexpr std::uintmax_t kMaxFileSize = 0x7FFFFFFF;   // File.FileSize is a signed 32-bit number

char lowerCase(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

std::string lowerCase(std::string text) {
    for (char& c : text) {
        c = lowerCase(c);
    }
    return text;
}

std::string inQuotes(const std::string& text) {
    return "\"" + text + "\"";
}

// "" for a file directly in the source folder.
std::string parentOf(const std::string& path) {
    const std::size_t slash = path.rfind('/');
    return slash == std::string::npos ? std::string{} : path.substr(0, slash);
}

std::string nameOf(const std::string& path) {
    const std::size_t slash = path.rfind('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string withBackslashes(std::string path) {
    std::replace(path.begin(), path.end(), '/', '\\');
    return path;
}

bool endsWith(const std::string& text, std::string_view ending) {
    return text.size() >= ending.size() && text.compare(text.size() - ending.size(), ending.size(), ending) == 0;
}

bool isExe(const std::string& path) {
    return endsWith(lowerCase(path), ".exe");
}

bool isExecutable(const std::string& path) {
    return isExe(path) || endsWith(lowerCase(path), ".dll");
}

const char* architectureName(Architecture architecture) {
    switch (architecture) {
        case Architecture::X64: return "x64";
        case Architecture::Arm64: return "Arm64";
        case Architecture::X86: return "x86";
    }
    throw std::runtime_error("architectureName: unknown architecture");
}

// Builds one PackageModel from a checked Config; owned by makePackageModel for one call.
class ModelBuilder {
public:
    ModelBuilder(const Config& config, std::string configFile) : config_(config), configFile_(std::move(configFile)) {}

    PackageModelResult build(const std::vector<SourceFile>& sourceFiles, const std::optional<fs::path>& icon);

private:
    void error(Position at, std::string message);
    void chooseFiles(const std::vector<SourceFile>& sourceFiles);
    void addDirectories();
    void addInstallFolder();
    void addFiles();
    void findArchitecture();
    void addShortcuts();
    void addFileTypes();
    void addPath();
    void addRegistry();
    void addComClasses();
    void addShellHandlers();
    void addServices();

    // Null, with an error, if the config names a file that isn't shipped.
    const SourceFile* shippedFile(const Text& path);
    // The file as Windows Installer finds it: "[INSTALLDIR]bin\app.exe".
    static std::string installedPath(const std::string& path);
    static std::string withAppFolder(const std::string& value);
    // The GUID path of something that is in another place when the app is x86.
    std::string codePathByPlace(const std::string& codePath) const;
    std::string addRegistryComponent(const std::string& codePath, const std::string& registryKey);
    // For something that can't be a key path itself.
    std::string addMarkedComponent(const std::string& codePath, RegistryRoot root);
    std::string nextRegistryKey() const { return "r" + std::to_string(result_.model.registry.size() + 1); }

    const Config& config_;
    std::string configFile_;
    PackageModelResult result_;
    std::vector<SourceFile> files_;                     // the shipped ones, sorted
    std::map<std::string, std::size_t> fileIndex_;      // lower-case path to index in files_
    std::map<std::string, std::string> directoryKeys_;  // lower-case path to key; "" is the install folder
    std::map<std::string, std::string> msiNames_;       // path of a file or folder to its short|long name
};

void ModelBuilder::error(Position at, std::string message) {
    result_.errors.push_back({configFile_, at, std::move(message)});
}

void ModelBuilder::chooseFiles(const std::vector<SourceFile>& sourceFiles) {
    for (const SourceFile& file : sourceFiles) {
        bool excluded = false;
        for (const Text& pattern : config_.exclude) {
            excluded = excluded || matchesPattern(pattern.value, file.path);
        }
        if (!excluded) {
            files_.push_back(file);
        }
    }
    // The order decides keys, short names and the cabinet's layout, so it must not depend on the disk's.
    std::sort(files_.begin(), files_.end(), [](const SourceFile& a, const SourceFile& b) {
        const std::string left = lowerCase(a.path);
        const std::string right = lowerCase(b.path);
        return left != right ? left < right : a.path < b.path;
    });

    const Position at = config_.source.at;
    if (files_.empty()) {
        error(at, "there is nothing to ship: " + inQuotes(config_.source.value) + " has no files" +
                      (sourceFiles.empty() ? "" : " left after \"exclude\""));
    }
    if (files_.size() > kMaxFiles) {
        error(at, "there are " + std::to_string(files_.size()) + " files to ship, and an MSI holds at most " +
                      std::to_string(kMaxFiles) + "; use \"exclude\" to leave some out");
    }
    for (std::size_t i = 0; i < files_.size(); ++i) {
        const SourceFile& file = files_[i];
        if (file.size > kMaxFileSize) {
            error(at, inQuotes(file.path) + " is larger than 2 GB, which an MSI can't hold");
        }
        const auto added = fileIndex_.emplace(lowerCase(file.path), i);
        if (!added.second) {
            error(at, inQuotes(file.path) + " and " + inQuotes(files_[added.first->second].path) +
                          " differ only in upper and lower case, which is one file on Windows");
        }
    }
}

void ModelBuilder::addDirectories() {
    // Every folder that holds something, by its first spelling; a map keeps parents before children.
    std::map<std::string, std::string> folders;
    for (const SourceFile& file : files_) {
        for (std::string folder = parentOf(file.path); !folder.empty(); folder = parentOf(folder)) {
            folders.emplace(lowerCase(folder), folder);
        }
    }

    // Files and folders in one folder share their short names.
    std::map<std::string, std::vector<std::string>> contents;
    for (const auto& folder : folders) {
        contents[lowerCase(parentOf(folder.second))].push_back(folder.second);
    }
    for (const SourceFile& file : files_) {
        contents[lowerCase(parentOf(file.path))].push_back(file.path);
    }
    for (const auto& folder : contents) {
        std::vector<std::string> names;
        for (const std::string& path : folder.second) {
            names.push_back(nameOf(path));
        }
        const std::vector<std::string> msiNames = msiFileNames(names);
        for (std::size_t i = 0; i < msiNames.size(); ++i) {
            msiNames_[folder.second[i]] = msiNames[i];
        }
    }

    directoryKeys_[""] = kInstallFolderKey;
    for (const auto& folder : folders) {
        const std::string key = "d" + std::to_string(directoryKeys_.size());
        directoryKeys_[folder.first] = key;
        result_.model.directories.push_back(
            {key, directoryKeys_.at(lowerCase(parentOf(folder.second))), msiNames_.at(folder.second)});
    }
}

// On repair and uninstall, Windows Installer forgets that the install is per-user and finds each folder through
// the components installed directly in it. Without this one, an app with files only in subfolders would be
// looked for in Program Files: repair writes wrong paths and uninstall leaves the PATH entry behind.
// The name is in the GUID because it decides the folder: after a rename the old folder must go.
// Needs the architecture, which decides the folder too.
void ModelBuilder::addInstallFolder() {
    result_.model.components.push_back({"c" + std::to_string(result_.model.components.size() + 1),
                                        componentCode(config_.id.value, config_.scope,
                                                      codePathByPlace("folder:" + config_.name.value)),
                                        kInstallFolderKey, "", false});
}

void ModelBuilder::addFiles() {
    PackageModel& model = result_.model;
    for (const SourceFile& file : files_) {
        const std::string key = "f" + std::to_string(model.files.size() + 1);
        const std::string component = "c" + std::to_string(model.components.size() + 1);
        model.components.push_back({component, componentCode(config_.id.value, config_.scope, file.path),
                                    directoryKeys_.at(lowerCase(parentOf(file.path))), key, false});
        model.files.push_back({key, component, msiNames_.at(file.path), file.disk, file.size});
    }
}

const SourceFile* ModelBuilder::shippedFile(const Text& path) {
    const auto found = fileIndex_.find(lowerCase(path.value));
    if (found == fileIndex_.end()) {
        error(path.at, inQuotes(path.value) + " is not among the files to ship; check that it is in " +
                           inQuotes(config_.source.value) + " and that \"exclude\" doesn't match it");
        return nullptr;
    }
    return &files_[found->second];
}

void ModelBuilder::findArchitecture() {
    // Bundled tools can hold launchers for other CPUs, so the programs the config names decide.
    std::vector<std::pair<Position, const SourceFile*>> programs;
    const auto addProgram = [&](const Text& path) {
        const SourceFile* file = shippedFile(path);
        if (file != nullptr && isExecutable(file->path)) {
            programs.emplace_back(path.at, file);
        }
    };
    for (const Shortcut& shortcut : config_.shortcuts) {
        addProgram(shortcut.target);
    }
    for (const FileType& type : config_.fileTypes) {
        addProgram(type.open);
    }
    for (const ComClass& type : config_.com) {
        addProgram(type.dll);
    }
    for (const ShellHandler& handler : config_.shell) {
        addProgram(handler.dll);
    }
    for (const Service& service : config_.services) {
        addProgram(service.exe);
    }
    if (programs.empty()) {
        for (const SourceFile& file : files_) {
            if (isExecutable(file.path)) {
                programs.emplace_back(config_.source.at, &file);
            }
        }
    }

    const SourceFile* first = nullptr;
    for (const auto& program : programs) {
        const ArchitectureResult found = executableArchitecture(program.second->disk);
        if (!found.ok()) {
            error(program.first, found.error);
        } else if (first == nullptr) {
            first = program.second;
            result_.model.architecture = found.architecture;
        } else if (found.architecture != result_.model.architecture) {
            error(program.first, inQuotes(program.second->path) + " is built for " +
                                     architectureName(found.architecture) + " but " + inQuotes(first->path) +
                                     " for " + architectureName(result_.model.architecture) +
                                     "; one MSI can only hold programs for one CPU");
            return;
        }
    }
}

std::string ModelBuilder::installedPath(const std::string& path) {
    return "[" + std::string(kInstallFolderKey) + "]" + escapedFormatted(withBackslashes(path));
}

// "{app}" is the install folder. Windows Installer's own form ends in a backslash, so one after "{app}" is
// dropped: "{app}\bin" and "{app}/bin" give the path one would expect.
std::string ModelBuilder::withAppFolder(const std::string& value) {
    static const std::string kApp = "{app}";
    std::string out;
    std::size_t at = 0;
    while (true) {
        const std::size_t found = value.find(kApp, at);
        out += escapedFormatted(std::string_view(value).substr(at, found == std::string::npos ? found : found - at));
        if (found == std::string::npos) {
            break;
        }
        out += "[" + std::string(kInstallFolderKey) + "]";
        at = found + kApp.size();
        if (at < value.size() && (value[at] == '\\' || value[at] == '/')) {
            ++at;
        }
    }
    // A single leading '#' would make it a number.
    return !out.empty() && out.front() == '#' ? "#" + out : out;
}

// In machine scope an x86 app has its own Program Files folder and its own view of HKLM\Software. With the same GUID
// as the 64-bit version, an upgrade from one to the other would leave the old one's behind. FROZEN, see guid.h.
std::string ModelBuilder::codePathByPlace(const std::string& codePath) const {
    const bool ownPlace = config_.scope == Scope::Machine && result_.model.architecture == Architecture::X86;
    return ownPlace ? "x86:" + codePath : codePath;
}

std::string ModelBuilder::addRegistryComponent(const std::string& codePath, const std::string& registryKey) {
    PackageModel& model = result_.model;
    const std::string key = "c" + std::to_string(model.components.size() + 1);
    model.components.push_back(
        {key, componentCode(config_.id.value, config_.scope, codePath), kInstallFolderKey, registryKey, true});
    return key;
}

std::string ModelBuilder::addMarkedComponent(const std::string& codePath, RegistryRoot root) {
    const std::string registryKey = nextRegistryKey();
    const std::string component = addRegistryComponent(codePath, registryKey);
    result_.model.registry.push_back({registryKey, component, root,
                                      "Software\\winstaller\\" + escapedFormatted(config_.id.value),
                                      escapedFormatted(codePath), "#1"});
    return component;
}

void ModelBuilder::addShortcuts() {
    std::vector<std::string> names;
    for (const Shortcut& shortcut : config_.shortcuts) {
        names.push_back(shortcut.name.value);
    }
    const std::vector<std::string> msiNames = msiFileNames(names);
    for (std::size_t i = 0; i < config_.shortcuts.size(); ++i) {
        const Shortcut& shortcut = config_.shortcuts[i];
        const SourceFile* target = shippedFile(shortcut.target);
        if (target == nullptr) {
            continue;
        }
        const std::string codePath = "shortcut:" + shortcut.folder + "/" + shortcut.name.value + ".lnk";
        result_.model.shortcuts.push_back({
            "s" + std::to_string(i + 1),
            // Always the user's registry: ICE43 accepts nothing else for a shortcut.
            addMarkedComponent(codePath, RegistryRoot::CurrentUser),
            msiNames[i],
            installedPath(target->path),
            directoryKeys_.at(lowerCase(parentOf(target->path))),
        });
    }
}

void ModelBuilder::addFileTypes() {
    std::vector<ModelRegistryValue>& registry = result_.model.registry;
    for (const FileType& type : config_.fileTypes) {
        const SourceFile* program = shippedFile(type.open);
        if (program == nullptr) {
            continue;
        }
        if (!isExe(program->path)) {
            error(type.open.at, "\"open\" must be an .exe; got " + inQuotes(program->path));
            continue;
        }
        // Everything here follows from the id and the extension: during an upgrade the component is shared by
        // two versions, and keys that only the old one had would be left behind.
        const std::string extension = lowerCase(type.extension.value);
        const std::string programId = escapedFormatted(config_.id.value + extension);
        const std::string classes = "Software\\Classes\\";
        const std::string exe = "\"" + installedPath(program->path) + "\"";
        const std::string component = addRegistryComponent("fileType:" + extension, nextRegistryKey());
        const auto add = [&](const std::string& path, const std::string& name, const std::string& value) {
            registry.push_back({nextRegistryKey(), component, RegistryRoot::Scope, path, name, value});
        };
        add(classes + programId, "", withAppFolder(type.name.value));   // the key path
        add(classes + programId + "\\DefaultIcon", "", exe + ",0");
        add(classes + programId + "\\shell\\open\\command", "", exe + " \"%1\"");
        // Only offers the app: the extension's own default value may belong to another one.
        add(classes + escapedFormatted(extension) + "\\OpenWithProgids", programId, "");
    }
}

void ModelBuilder::addPath() {
    for (const Text& folder : config_.path) {
        const bool isRoot = folder.value == ".";
        if (!isRoot && directoryKeys_.count(lowerCase(folder.value)) == 0) {
            error(folder.at, inQuotes(folder.value) + " is not a folder with files to ship; check that it is in " +
                                 inQuotes(config_.source.value));
            continue;
        }
        const std::string number = std::to_string(result_.model.path.size() + 1);
        // With the install folder's name, so that a rename removes the old entry.
        const std::string codePath =
            codePathByPlace("path:" + config_.name.value + (isRoot ? "" : "/" + folder.value));
        result_.model.path.push_back({"p" + number, addMarkedComponent(codePath, RegistryRoot::Scope),
                                      installedPath(isRoot ? std::string{} : folder.value)});
    }
}

void ModelBuilder::addRegistry() {
    for (const RegistryValue& entry : config_.registry) {
        const std::string key = nextRegistryKey();
        const std::string codePath = "registry:" + entry.key.value + "/" + entry.name.value;
        const bool ownView =
            result_.model.architecture == Architecture::X86 && hasX86View(config_.scope, entry.key.value);
        const std::string component = addRegistryComponent(ownView ? "x86:" + codePath : codePath, key);
        result_.model.registry.push_back({key, component, RegistryRoot::Scope,
                                          escapedFormatted(withBackslashes(entry.key.value)),
                                          escapedFormatted(entry.name.value), withAppFolder(entry.value.value)});
    }
}

// Classes from "com", and those the shell handlers use.
void ModelBuilder::addComClasses() {
    std::vector<ComClass> classes = config_.com;
    std::set<std::string> known;
    for (const ComClass& type : classes) {
        known.insert(type.clsid.value);
    }
    for (const ShellHandler& handler : config_.shell) {
        if (known.insert(handler.clsid.value).second) {
            classes.push_back({handler.clsid, handler.dll, "Apartment"});   // what Explorer asks for
        }
    }
    std::vector<ModelRegistryValue>& registry = result_.model.registry;
    for (const ComClass& type : classes) {
        const SourceFile* dll = shippedFile(type.dll);
        if (dll == nullptr) {
            continue;
        }
        // Everything here follows from the CLSID, so the DLL can get another name in an upgrade. Unlike the other
        // settings, 32-bit programs have their own classes in user scope too ("Registry Keys Affected by WOW64").
        const std::string codePath =
            (result_.model.architecture == Architecture::X86 ? "x86:com:" : "com:") + type.clsid.value;
        const std::string component = addRegistryComponent(codePath, nextRegistryKey());
        const std::string key = "Software\\Classes\\CLSID\\" + escapedFormatted(type.clsid.value);
        const auto add = [&](const std::string& path, const std::string& name, const std::string& value) {
            registry.push_back({nextRegistryKey(), component, RegistryRoot::Scope, path, name, value});
        };
        add(key + "\\InprocServer32", "", installedPath(dll->path));   // the key path
        add(key + "\\InprocServer32", "ThreadingModel", type.threading);
        add(key, "", withAppFolder(config_.name.value));   // for tools that list classes
    }
}

// Registered for the extension and not for our ProgID, so that they work whichever program opens the file.
void ModelBuilder::addShellHandlers() {
    static const std::string kClasses = "Software\\Classes\\";
    static const std::string kCurrentVersion = "Software\\Microsoft\\Windows\\CurrentVersion\\";
    if (!config_.shell.empty() && result_.model.architecture == Architecture::X86) {
        error(config_.shell.front().dll.at, "Explorer on 64-bit Windows can't load an x86 DLL; build the app and its "
                                            "\"shell\" DLLs for x64 or Arm64");
        return;
    }
    std::vector<ModelRegistryValue>& registry = result_.model.registry;
    std::set<std::string> previewClasses;
    for (const ShellHandler& handler : config_.shell) {
        const std::string extension = lowerCase(handler.extension.value);
        const std::string clsid = escapedFormatted(handler.clsid.value);
        std::string codePath;
        std::string key;
        switch (handler.kind) {
            case ShellHandlerKind::Thumbnail:
                codePath = "shell:thumbnail/" + extension;
                key = kClasses + escapedFormatted(extension + "\\ShellEx\\{e357fccd-a995-4576-b01f-234630154e96}");
                break;
            case ShellHandlerKind::Preview:
                codePath = "shell:preview/" + extension;
                key = kClasses + escapedFormatted(extension + "\\ShellEx\\{8895b1c6-b41f-4c1c-a562-0d564250836f}");
                break;
            case ShellHandlerKind::ContextMenu:
                // The CLSID is the key's name, so it is in the GUID too.
                codePath = "shell:contextMenu/" + extension + "/" + handler.clsid.value;
                key = kClasses + "SystemFileAssociations\\" + escapedFormatted(extension) +
                      "\\ShellEx\\ContextMenuHandlers\\" + clsid;
                break;
            case ShellHandlerKind::Property:
                codePath = "shell:property/" + extension;
                key = kCurrentVersion + "PropertySystem\\PropertyHandlers\\" + escapedFormatted(extension);
                break;
        }
        const std::string row = nextRegistryKey();
        registry.push_back({row, addRegistryComponent(codePath, row), RegistryRoot::Scope, key, "", clsid});

        if (handler.kind == ShellHandlerKind::Preview && previewClasses.insert(handler.clsid.value).second) {
            // Previews run in Prevhost.exe, which this AppID stands for. The list of handlers is for debugging tools.
            const std::string hostRow = nextRegistryKey();
            const std::string component = addRegistryComponent("previewHandler:" + handler.clsid.value, hostRow);
            registry.push_back({hostRow, component, RegistryRoot::Scope, kClasses + "CLSID\\" + clsid, "AppID",
                                escapedFormatted("{6d2b5079-2f0b-48dd-ab7f-97cec514d30b}")});
            registry.push_back({nextRegistryKey(), component, RegistryRoot::Scope, kCurrentVersion + "PreviewHandlers",
                                clsid, withAppFolder(config_.name.value)});
        }
    }
}

// Windows Installer wants a service in the component of its exe. So the exe's path decides the service's fate in an
// upgrade, see comparePackages.
void ModelBuilder::addServices() {
    for (const Service& service : config_.services) {
        const SourceFile* exe = shippedFile(service.exe);
        if (exe == nullptr) {
            continue;
        }
        const std::size_t index = static_cast<std::size_t>(exe - files_.data());   // the model's files are in this order
        std::string account;
        switch (service.account) {
            case ServiceAccount::LocalService: account = "NT AUTHORITY\\LocalService"; break;
            case ServiceAccount::NetworkService: account = "NT AUTHORITY\\NetworkService"; break;
            case ServiceAccount::LocalSystem: break;
        }
        result_.model.services.push_back({"v" + std::to_string(result_.model.services.size() + 1),
                                          result_.model.files.at(index).component, escapedFormatted(service.name.value),
                                          escapedFormatted(service.display.value), account, service.automatic});
    }
}

PackageModelResult ModelBuilder::build(const std::vector<SourceFile>& sourceFiles, const std::optional<fs::path>& icon) {
    PackageModel& model = result_.model;
    model.id = config_.id.value;
    model.name = config_.name.value;
    model.publisher = config_.publisher.value;
    model.version = config_.version;
    model.scope = config_.scope;
    model.icon = icon;

    chooseFiles(sourceFiles);
    if (!result_.ok()) {
        return std::move(result_);   // everything else would only repeat it
    }
    addDirectories();
    findArchitecture();
    addInstallFolder();
    addFiles();
    if (result_.ok()) {   // otherwise the same missing files would be reported again
        addShortcuts();
        addFileTypes();
        addComClasses();
        addShellHandlers();
        addServices();
    }
    addPath();
    addRegistry();
    return std::move(result_);
}

bool matches(std::string_view pattern, std::string_view path) {
    if (pattern.empty()) {
        return path.empty();
    }
    if (pattern.substr(0, 2) == "**") {
        const std::string_view rest = pattern.substr(2);
        if (!rest.empty() && rest.front() == '/') {
            // Zero folders, or skip one and try again.
            if (matches(rest.substr(1), path)) {
                return true;
            }
            const std::size_t slash = path.find('/');
            return slash != std::string_view::npos && matches(pattern, path.substr(slash + 1));
        }
        for (std::size_t i = 0; i <= path.size(); ++i) {
            if (matches(rest, path.substr(i))) {
                return true;
            }
        }
        return false;
    }
    if (pattern.front() == '*') {
        for (std::size_t i = 0; i <= path.size(); ++i) {
            if (matches(pattern.substr(1), path.substr(i))) {
                return true;
            }
            if (i < path.size() && path[i] == '/') {
                return false;
            }
        }
        return false;
    }
    if (path.empty()) {
        return false;
    }
    const bool same = pattern.front() == '?' ? path.front() != '/'
                                             : lowerCase(pattern.front()) == lowerCase(path.front());
    return same && matches(pattern.substr(1), path.substr(1));
}

}  // namespace

std::vector<SourceFile> listSourceFiles(const fs::path& folder) {
    std::vector<SourceFile> out;
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator(folder)) {
        if (entry.is_regular_file()) {
            out.push_back({entry.path().lexically_relative(folder).generic_u8string(), entry.path(),
                           entry.file_size()});
        }
    }
    return out;
}

bool matchesPattern(std::string_view pattern, std::string_view path) {
    return matches(pattern, path);
}

bool hasX86View(Scope scope, const std::string& key) {
    static const std::string kClasses = "software/classes/";
    const bool classes = lowerCase(key.substr(0, kClasses.size())) == kClasses;
    return !isSharedMachineKey(key) && (scope == Scope::Machine || classes);
}

bool isSharedMachineKey(const std::string& key) {
    struct Rule {
        std::string_view key;
        bool shared;
    };
    // The longest match decides, and covers the keys below it.
    static constexpr Rule kRules[] = {
        {"software", false},
        {"software/wow6432node", true},   // named outright, it is the same key for both
        {"software/classes", true},
        {"software/classes/clsid", false},
        {"software/classes/directshow", false},
        {"software/classes/interface", false},
        {"software/classes/media type", false},
        {"software/classes/mediafoundation", false},
        {"software/clients", true},
        {"software/microsoft/com3", true},
        {"software/microsoft/cryptography/calais/current", true},
        {"software/microsoft/cryptography/calais/readers", true},
        {"software/microsoft/cryptography/services", true},
        {"software/microsoft/ctf/systemshared", true},
        {"software/microsoft/ctf/tip", true},
        {"software/microsoft/dfs", true},
        {"software/microsoft/driver signing", true},
        {"software/microsoft/enterprisecertificates", true},
        {"software/microsoft/eventsystem", true},
        {"software/microsoft/msmq", true},
        {"software/microsoft/non-driver signing", true},
        {"software/microsoft/notepad/defaultfonts", true},
        {"software/microsoft/ole", true},
        {"software/microsoft/ras", true},
        {"software/microsoft/rpc", true},
        {"software/microsoft/shared tools/msinfo", true},
        {"software/microsoft/systemcertificates", true},
        {"software/microsoft/termservlicensing", true},
        {"software/microsoft/transactionserver", true},
        {"software/microsoft/windows/currentversion/app paths", true},
        {"software/microsoft/windows/currentversion/control panel/cursors/schemes", true},
        {"software/microsoft/windows/currentversion/explorer/autoplayhandlers", true},
        {"software/microsoft/windows/currentversion/explorer/driveicons", true},
        {"software/microsoft/windows/currentversion/explorer/kindmap", true},
        {"software/microsoft/windows/currentversion/group policy", true},
        {"software/microsoft/windows/currentversion/policies", true},
        {"software/microsoft/windows/currentversion/previewhandlers", true},
        {"software/microsoft/windows/currentversion/setup", true},
        {"software/microsoft/windows/currentversion/telephony/locations", true},
        {"software/microsoft/windows nt/currentversion/console", true},
        {"software/microsoft/windows nt/currentversion/fontdpi", true},
        {"software/microsoft/windows nt/currentversion/fontlink", true},
        {"software/microsoft/windows nt/currentversion/fontmapper", true},
        {"software/microsoft/windows nt/currentversion/fonts", true},
        {"software/microsoft/windows nt/currentversion/fontsubstitutes", true},
        {"software/microsoft/windows nt/currentversion/gre_initialize", true},
        {"software/microsoft/windows nt/currentversion/image file execution options", true},
        {"software/microsoft/windows nt/currentversion/language pack", true},
        {"software/microsoft/windows nt/currentversion/networkcards", true},
        {"software/microsoft/windows nt/currentversion/perflib", true},
        {"software/microsoft/windows nt/currentversion/ports", true},
        {"software/microsoft/windows nt/currentversion/print", true},
        {"software/microsoft/windows nt/currentversion/profilelist", true},
        {"software/microsoft/windows nt/currentversion/time zones", true},
        {"software/policies", true},
        {"software/registeredapplications", true},
    };
    const std::string path = lowerCase(key);
    bool shared = true;   // outside Software
    std::size_t longest = 0;
    for (const Rule& rule : kRules) {
        const bool matches = path.compare(0, rule.key.size(), rule.key) == 0 &&
                             (path.size() == rule.key.size() || path[rule.key.size()] == '/');
        if (matches && rule.key.size() > longest) {
            longest = rule.key.size();
            shared = rule.shared;
        }
    }
    return shared;
}

std::string escapedFormatted(std::string_view text) {
    std::string out;
    for (const char c : text) {
        // Braces too: Windows Installer drops them around text that holds a bracketed part.
        if (c == '[' || c == ']' || c == '{' || c == '}') {
            out += "[\\";
            out += c;
            out += ']';
        } else {
            out += c;
        }
    }
    return out;
}

PackageModelResult makePackageModel(const Config& config, const std::string& configFile,
                                    const std::vector<SourceFile>& sourceFiles, const std::optional<fs::path>& icon) {
    return ModelBuilder(config, configFile).build(sourceFiles, icon);
}

}  // namespace winstaller
