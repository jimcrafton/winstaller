#include "winstaller/package_diff.h"

#include <map>
#include <set>
#include <stdexcept>

#include "winstaller/product_version.h"

namespace winstaller {

namespace {

std::string lowerCase(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

enum class Kind { File, Folder, Shortcut, Setting };

// One thing on the user's machine that a component puts there.
struct Item {
    Kind kind = Kind::File;
    std::string name;        // for messages
    std::string component;
};

// Everything a package puts on the machine, by its real place: the same place in two packages gives the same text.
std::map<std::string, Item> itemsByPlace(const PackageContents& package) {
    const auto realFolder = [&](std::string path) {
        // A per-user install has one programs folder for every CPU.
        static const std::string kX86 = "ProgramFilesFolder/";
        if (package.scope == "user" && path.compare(0, kX86.size(), kX86) == 0) {
            path.replace(0, kX86.size(), "ProgramFiles64Folder/");
        }
        return lowerCase(path);
    };

    std::map<std::string, Item> out;
    for (const PackagedFile& file : package.files) {
        out[realFolder(file.path)] = {Kind::File, "the file " + package.shortPath(file.path), file.component};
    }
    for (const PackagedFolder& folder : package.folders) {
        out[realFolder(folder.path + "/")] = {Kind::Folder, "the folder " + folder.path, folder.component};
    }
    for (const PackagedShortcut& shortcut : package.shortcuts) {
        out[realFolder(shortcut.path + ".lnk")] = {Kind::Shortcut, "the shortcut " + shortcut.path, shortcut.component};
    }
    for (const PackagedVariable& variable : package.variables) {
        std::string value = variable.value;
        static const std::string kApp = "{app}\\";
        if (value.compare(0, kApp.size(), kApp) == 0) {
            value = package.installFolder + "/" + value.substr(kApp.size());
        }
        out["variable:" + lowerCase(variable.name) + (variable.machine ? ":machine:" : ":user:") + realFolder(value)] = {
            Kind::Setting, "the " + variable.name + " entry " + variable.value, variable.component};
    }
    for (const PackagedRegistryValue& entry : package.registry) {
        out["registry:" + entry.root + (entry.x86View ? ":x86:" : ":") + lowerCase(entry.key) + ":" + lowerCase(entry.name)] = {
            Kind::Setting, "the registry value " + entry.root + "\\" + entry.key + "\\" + entry.name, entry.component};
    }
    return out;
}

std::set<std::string> componentsOf(const std::map<std::string, Item>& items) {
    std::set<std::string> out;
    for (const auto& item : items) {
        out.insert(item.second.component);
    }
    return out;
}

ProductVersion versionOf(const PackageContents& package) {
    const ProductVersionResult parsed = parseProductVersion(package.version);
    if (!parsed.ok()) {
        throw std::runtime_error("comparePackages: a winstaller package has the version " + package.version);
    }
    return parsed.version;
}

// The new version is installed first and the old one removed after it. What both have survives only if it belongs to
// the same component, and what only the old one has goes away only if its component does.
void compareComponents(const PackageContents& before, const PackageContents& after, std::vector<Diagnostic>& problems) {
    const std::map<std::string, Item> oldItems = itemsByPlace(before);
    const std::map<std::string, Item> newItems = itemsByPlace(after);
    const std::set<std::string> newComponents = componentsOf(newItems);
    for (const auto& [place, item] : oldItems) {
        const bool componentStays = newComponents.count(item.component) != 0;
        const bool placeStays = newItems.count(place) != 0;
        // An empty folder is the only one Windows Installer removes, so a folder that is still used is safe.
        if (placeStays && !componentStays && item.kind != Kind::Folder) {
            problems.push_back({Severity::Error, "deleted-by-upgrade",
                                "the upgrade would delete " + item.name + ": it is in both versions, but under another "
                                "component code. This is a bug in winstaller; please report it"});
        }
        // Files are different: Windows Installer removes the old one from its own place although the component stays
        // (tests/install/test_upgrades.py, name and architecture).
        if (!placeStays && componentStays && item.kind != Kind::File) {
            problems.push_back({Severity::Error, "left-behind",
                                "the upgrade would leave " + item.name + " behind: only the old version has it, but its "
                                "component code is also in the new one. If you didn't change a package by hand, this is "
                                "a bug in winstaller; please report it"});
        }
    }
}

// Windows Installer removes a service together with the component of its exe, and only then.
void compareServices(const PackageContents& before, const PackageContents& after, std::vector<Diagnostic>& problems) {
    std::map<std::string, const PackagedService*> newServices;
    for (const PackagedService& service : after.services) {
        newServices[lowerCase(service.name)] = &service;
    }
    std::set<std::string> newComponents;
    for (const PackagedFile& file : after.files) {
        newComponents.insert(file.component);
    }
    for (const PackagedService& service : before.services) {
        const auto found = newServices.find(lowerCase(service.name));
        const std::string oldExe = before.shortPath(service.exe);
        if (found != newServices.end() && found->second->component != service.component) {
            problems.push_back({Severity::Error, "deleted-by-upgrade",
                                "the upgrade would delete the service \"" + service.name + "\", because its exe moved from " +
                                    oldExe + " to " + after.shortPath(found->second->exe) + "; put the exe back in its old "
                                    "place, or give the service a new \"name\" too"});
        }
        if (found == newServices.end() && newComponents.count(service.component) != 0) {
            problems.push_back({Severity::Error, "left-behind",
                                "the upgrade would leave the service \"" + service.name + "\" behind: it is not in the new "
                                "version, but its exe, " + oldExe + ", still is. Keep the service's \"name\", or ship the exe "
                                "under another file name"});
        }
    }
}

}  // namespace

PackageDiff comparePackages(const PackageContents& before, const PackageContents& after) {
    PackageDiff out;
    const auto add = [&](Severity severity, const char* code, std::string message) {
        out.problems.push_back({severity, code, std::move(message)});
    };

    bool upgrades = true;
    if (before.productCode == after.productCode) {
        add(Severity::Error, "same-build", "both files are the same build, so there is nothing to upgrade; compare two builds");
        upgrades = false;
    }
    if (before.upgradeCode != after.upgradeCode) {
        add(Severity::Error, "id-changed",
            "the \"id\" changed, so Windows sees two different products and would keep both installed; put the old "
            "\"id\" back");
        upgrades = false;
    }
    if (before.scope != after.scope) {
        add(Severity::Error, "scope-changed",
            "\"scope\" changed from \"" + before.scope + "\" to \"" + after.scope + "\". The new version doesn't replace "
            "an old one with another scope, so both would stay installed; put the old \"scope\" back, or tell users to "
            "uninstall the old version first");
        upgrades = false;
    }
    if (upgrades) {
        const ProductVersion oldVersion = versionOf(before);
        const ProductVersion newVersion = versionOf(after);
        if (newVersion < oldVersion) {
            add(Severity::Error, "lower-version",
                "the new version, " + after.version + ", is lower than the old one, " + before.version +
                    ", so it refuses to install over it; raise \"version\", or check the order of the two files");
        } else if (newVersion == oldVersion) {
            add(Severity::Warning, "same-version",
                "both are version " + after.version + ". The new build replaces the old one, but users can't tell them "
                "apart; raise \"version\" for a release");
        }
        if (before.architecture != after.architecture) {
            add(Severity::Note, "architecture-changed",
                "the architecture changed from " + before.architecture + " to " + after.architecture);
        }
        if (before.name != after.name) {
            add(Severity::Note, "name-changed",
                "the name changed from \"" + before.name + "\" to \"" + after.name + "\", and the install folder with it. "
                "Files that the app itself wrote to the old folder stay there");
        }
        compareComponents(before, after, out.problems);
        compareServices(before, after, out.problems);
    }

    std::map<std::string, const PackagedFile*> oldFiles;
    for (const PackagedFile& file : before.files) {
        oldFiles[lowerCase(before.shortPath(file.path))] = &file;
    }
    for (const PackagedFile& file : after.files) {
        const std::string path = after.shortPath(file.path);
        const auto old = oldFiles.find(lowerCase(path));
        if (old == oldFiles.end()) {
            out.added.push_back(path);
            continue;
        }
        if (old->second->size != file.size || old->second->version != file.version || old->second->hash != file.hash) {
            out.changed.push_back(path);
        }
        oldFiles.erase(old);
    }
    for (const auto& file : oldFiles) {
        out.removed.push_back(before.shortPath(file.second->path));
    }
    return out;
}

std::string PackageDiff::toText() const {
    std::string out;
    const auto list = [&](const char* label, const std::vector<std::string>& files) {
        out += std::string(label) + ": " + std::to_string(files.size()) + "\n";
        for (const std::string& file : files) {
            out += "  " + file + "\n";
        }
    };
    list("Files added", added);
    list("Files removed", removed);
    list("Files changed", changed);
    out.pop_back();   // the printer ends the line
    return out;
}

JsonObject PackageDiff::toJson() const {
    return JsonObject().text("type", "diff").texts("added", added).texts("removed", removed).texts("changed", changed);
}

}  // namespace winstaller
