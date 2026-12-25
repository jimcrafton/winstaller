#include "winstaller/package_contents.h"

namespace winstaller {

namespace {

std::string heading(const std::string& name, std::size_t count) {
    return "\n" + name + " (" + std::to_string(count) + ")\n";
}

}  // namespace

std::string PackageContents::shortPath(const std::string& path) const {
    const std::string prefix = installFolder + "/";
    return !installFolder.empty() && path.compare(0, prefix.size(), prefix) == 0 ? path.substr(prefix.size()) : path;
}

std::string PackageContents::toText() const {
    std::string out = name + " " + version + "\n";
    const auto line = [&](const char* label, const std::string& value) {
        if (!value.empty()) {
            out += "  " + std::string(label) + std::string(16 - std::string(label).size(), ' ') + value + "\n";
        }
    };
    line("Publisher", publisher);
    line("Scope", scope);
    line("Architecture", architecture);
    line("Install folder", installFolder);
    line("Product code", productCode);
    line("Upgrade code", upgradeCode);
    line("Package code", packageCode);
    line("Made with", madeWith);

    out += heading("Files", files.size());
    for (const PackagedFile& file : files) {
        out += "  " + shortPath(file.path) + "  " + std::to_string(file.size) + " bytes" +
               (file.version.empty() ? "" : "  " + file.version) + "\n";
    }
    if (!shortcuts.empty()) {
        out += heading("Shortcuts", shortcuts.size());
        for (const PackagedShortcut& shortcut : shortcuts) {
            out += "  " + shortcut.path + " -> " + shortcut.target + "\n";
        }
    }
    if (!variables.empty()) {
        out += heading("Environment", variables.size());
        for (const PackagedVariable& variable : variables) {
            out += "  " + variable.name + (variable.machine ? " (machine): " : " (user): ") + variable.value + "\n";
        }
    }
    if (!services.empty()) {
        out += heading("Services", services.size());
        for (const PackagedService& service : services) {
            out += "  " + service.name + ": " + shortPath(service.exe) + ", " + service.account + ", " + service.start + "\n";
        }
    }
    if (!registry.empty()) {
        out += heading("Registry", registry.size());
        for (const PackagedRegistryValue& entry : registry) {
            out += "  " + entry.root + "\\" + entry.key + (entry.x86View ? "  [32-bit]" : "") + "\n    " +
                   (entry.name.empty() ? "(default)" : entry.name) + " = " + entry.value + "\n";
        }
    }
    out.pop_back();   // the printer ends the line
    return out;
}

JsonObject PackageContents::toJson() const {
    JsonObject out;
    out.text("type", "package").text("name", name).text("version", version).text("publisher", publisher);
    out.text("scope", scope).text("architecture", architecture).text("installFolder", installFolder);
    out.text("productCode", productCode).text("upgradeCode", upgradeCode).text("packageCode", packageCode);
    out.text("madeWith", madeWith);

    std::vector<JsonObject> list;
    for (const PackagedFile& file : files) {
        JsonObject item;
        item.text("path", file.path).number("size", static_cast<long long>(file.size));
        if (!file.version.empty()) {
            item.text("version", file.version);
        }
        if (!file.hash.empty()) {
            item.text("hash", file.hash);
        }
        list.push_back(item.text("component", file.component));
    }
    out.objects("files", list);

    list.clear();
    for (const PackagedShortcut& shortcut : shortcuts) {
        list.push_back(JsonObject().text("path", shortcut.path).text("target", shortcut.target)
                           .text("component", shortcut.component));
    }
    out.objects("shortcuts", list);

    list.clear();
    for (const PackagedVariable& variable : variables) {
        list.push_back(JsonObject().text("name", variable.name).boolean("machine", variable.machine)
                           .text("value", variable.value).text("component", variable.component));
    }
    out.objects("environment", list);

    list.clear();
    for (const PackagedService& service : services) {
        list.push_back(JsonObject().text("name", service.name).text("display", service.display).text("exe", service.exe)
                           .text("account", service.account).text("start", service.start)
                           .text("component", service.component));
    }
    out.objects("services", list);

    list.clear();
    for (const PackagedRegistryValue& entry : registry) {
        list.push_back(JsonObject().text("root", entry.root).boolean("x86View", entry.x86View).text("key", entry.key)
                           .text("name", entry.name).text("value", entry.value).text("component", entry.component));
    }
    return out.objects("registry", list);
}

}  // namespace winstaller
