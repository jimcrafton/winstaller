#include <cstddef>
#include <exception>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <system_error>

#include "package_writer.h"
#include "winstaller/text.h"
#include "winstaller/config.h"
#include "winstaller/package_model.h"
#include "winstaller/product_version.h"
#endif

namespace {

enum ExitCode {
    kSuccess = 0,
    kInputError = 1,      // something the user can fix: arguments, config, files
    kInternalError = 2,
};

void printUsage(std::ostream& out) {
    out << "winstaller " WINSTALLER_VERSION " - builds an MSI from a folder and a short JSON5 file\n"
           "\n"
           "Usage: winstaller <command> [options]\n"
           "\n"
           "Commands (only 'build' works yet, see docs/plan.md):\n"
           "  init                       write a starter config\n"
           "  build <config.json5> [--set version=<v>] [--out <msi>]\n"
           "                             build the MSI\n"
           "  validate <file.msi>        run the Windows SDK's standard checks\n"
           "  inspect <file.msi>         list the contents\n"
           "  diff <old.msi> <new.msi>   find upgrade problems between two releases\n"
           "\n"
           "Options:\n"
           "  --help                     show this text\n"
           "  --version                  show the version\n";
}

bool isPlannedCommand(const std::string& name) {
    return name == "init" || name == "build" || name == "validate" || name == "inspect" || name == "diff";
}

#ifdef _WIN32
namespace fs = std::filesystem;

int inputError(const std::string& message) {
    std::cerr << "winstaller: " << message << "\n";
    return kInputError;
}

int reportErrors(const std::vector<winstaller::ConfigError>& errors) {
    for (const winstaller::ConfigError& error : errors) {
        std::cerr << error.toString() << "\n";
    }
    return kInputError;
}

// `build <config> [--set version=<v>] [--out <msi>]`
int build(const std::vector<std::string>& arguments) {
    static const std::string kUsage = "usage: winstaller build <config.json5> [--set version=<v>] [--out <msi>]";
    static const std::string kVersionPrefix = "version=";
    std::string configFile;
    std::optional<winstaller::ProductVersion> version;
    std::string out;
    for (std::size_t i = 1; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];
        if (argument == "--set" || argument == "--out") {
            ++i;
            if (i == arguments.size()) {
                return inputError("'" + argument + "' needs a value; " + kUsage);
            }
            const std::string& value = arguments[i];
            if (argument == "--out") {
                out = value;
            } else if (value.compare(0, kVersionPrefix.size(), kVersionPrefix) == 0) {
                const winstaller::ProductVersionResult parsed =
                    winstaller::parseProductVersion(value.substr(kVersionPrefix.size()));
                if (!parsed.ok()) {
                    return inputError(parsed.error);
                }
                version = parsed.version;
            } else {
                return inputError("only the version can be set, not '" + value + "'; " + kUsage);
            }
        } else if (configFile.empty() && argument.compare(0, 1, "-") != 0) {
            configFile = argument;
        } else {
            return inputError("cannot use '" + argument + "'; " + kUsage);
        }
    }
    if (configFile.empty()) {
        return inputError(kUsage);
    }

    const fs::path configPath = fs::absolute(fs::u8path(configFile));
    std::ifstream in(configPath, std::ios::binary);
    if (!in) {
        return inputError("cannot open \"" + configFile + "\"; check the path");
    }
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    const winstaller::ConfigResult parsed = winstaller::parseConfig(text, configFile, version);
    if (!parsed.ok()) {
        return reportErrors(parsed.errors);
    }
    const winstaller::Config& config = parsed.config;

    // Paths in the config start at its own folder.
    std::vector<winstaller::ConfigError> missing;
    std::error_code ignored;
    const fs::path source = configPath.parent_path() / fs::u8path(config.source.value);
    if (!fs::is_directory(source, ignored)) {
        missing.push_back({configFile, config.source.at, "the folder \"" + source.u8string() + "\" doesn't exist"});
    }
    std::optional<fs::path> icon;
    if (config.icon) {
        icon = configPath.parent_path() / fs::u8path(config.icon->value);
        if (!fs::is_regular_file(*icon, ignored)) {
            missing.push_back({configFile, config.icon->at, "the file \"" + icon->u8string() + "\" doesn't exist"});
        }
    }
    if (!missing.empty()) {
        return reportErrors(missing);
    }
    const fs::path msi =
        fs::absolute(fs::u8path(out.empty() ? config.name.value + "-" + config.version.toString() + ".msi" : out));
    if (!fs::is_directory(msi.parent_path(), ignored)) {
        return inputError("the output folder \"" + msi.parent_path().u8string() + "\" doesn't exist");
    }

    const winstaller::PackageModelResult package =
        winstaller::makePackageModel(config, configFile, winstaller::listSourceFiles(source), icon);
    if (!package.ok()) {
        return reportErrors(package.errors);
    }
    winstaller::PackageWriter(package.model).write(msi);
    std::cout << msi.u8string() << "\n";
    return kSuccess;
}
#endif

// Arguments are UTF-8, without the program name.
int run(const std::vector<std::string>& arguments) {
    if (arguments.empty()) {
        printUsage(std::cerr);
        return kInputError;
    }
    const std::string& first = arguments.front();
    if (first == "--help" || first == "-h") {
        printUsage(std::cout);
        return kSuccess;
    }
    if (first == "--version") {
        std::cout << "winstaller " WINSTALLER_VERSION "\n";
        return kSuccess;
    }
#ifdef _WIN32
    if (first == "build") {
        return build(arguments);
    }
#endif
    if (isPlannedCommand(first)) {
        std::cerr << "winstaller: '" << first << "' is not implemented yet\n";
        return kInternalError;
    }
    std::cerr << "winstaller: unknown command '" << first << "' (try --help)\n";
    return kInputError;
}

int runGuarded(const std::vector<std::string>& arguments) {
    try {
        return run(arguments);
    } catch (const std::exception& error) {
        std::cerr << "winstaller: internal error: " << error.what() << "\n";
        return kInternalError;
    }
}

}  // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    ::SetConsoleOutputCP(CP_UTF8);
    std::vector<std::string> arguments;
    for (int i = 1; i < argc; ++i) {
        arguments.push_back(winstaller::toUtf8(argv[i]));
    }
    return runGuarded(arguments);
}
#else
int main(int argc, char** argv) {
    return runGuarded(std::vector<std::string>(argv + 1, argv + argc));
}
#endif
