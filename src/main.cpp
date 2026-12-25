#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

#include "commands.h"
#include "winstaller/report.h"
#include "winstaller/starter_config.h"
#include "winstaller/text.h"

namespace {

using winstaller::Reporter;

void printUsage(std::ostream& out) {
    out << "winstaller " WINSTALLER_VERSION " - builds an MSI from a folder and a short JSON5 file\n"
           "\n"
           "Usage: winstaller <command> [options]\n"
           "\n"
           "Commands:\n"
           "  init [<config.json5>]      write a starter config (default: installer.json5)\n"
           "  build <config.json5>       build the MSI\n"
           "      --set version=<v>      use this version instead of the config's\n"
           "      --out <msi>            default: <name>-<version>.msi in the current folder\n"
           "      --sign-command <cmd>   sign the programs and the MSI; {file} is the file, {name} the app's name\n"
           "  validate <file.msi>        run the Windows SDK's standard checks\n"
           "      --checks <darice.cub>  the file with the checks, if it isn't found by itself\n"
           "  inspect <file.msi>         list the contents\n"
           "  diff <old.msi> <new.msi>   find upgrade problems between two releases\n"
           "\n"
           "Options:\n"
           "  --json                     print one JSON object per line, for other programs\n"
           "  --help                     show this text\n"
           "  --version                  show the version\n"
           "\n"
           "Exit codes: 0 success, 1 a problem in the input, 2 an internal failure.\n";
}

int runInit(const std::vector<std::string>& arguments, Reporter& reporter) {
    if (arguments.size() > 1 || (arguments.size() == 1 && arguments.front().compare(0, 1, "-") == 0)) {
        return winstaller::usageError(reporter, "cannot use '" + arguments.back() + "'", winstaller::kInitUsage);
    }
    const std::string name = arguments.empty() ? "installer.json5" : arguments.front();
    const std::filesystem::path file = std::filesystem::absolute(std::filesystem::u8path(name));
    std::error_code ignored;
    if (std::filesystem::exists(file, ignored)) {
        reporter.error("file", "\"" + name + "\" already exists and was not changed; give another name");
        return winstaller::kInputError;
    }
    std::ofstream out(file, std::ios::binary);
    out << winstaller::kStarterConfig;
    out.close();
    if (!out) {
        reporter.error("file", "cannot write \"" + name + "\"; check that the folder exists and can be written to");
        return winstaller::kInputError;
    }
    reporter.setOutput(file.u8string());
    reporter.print(file.u8string() + "\nFill in \"id\", \"publisher\" and \"source\", then run: winstaller build " + name);
    return winstaller::kSuccess;
}

int runCommand(const std::string& command, const std::vector<std::string>& arguments, Reporter& reporter) {
    if (command == "init") {
        return runInit(arguments, reporter);
    }
#ifdef _WIN32
    if (command == "build") {
        return winstaller::runBuild(arguments, reporter);
    }
    if (command == "validate") {
        return winstaller::runValidate(arguments, reporter);
    }
    if (command == "inspect") {
        return winstaller::runInspect(arguments, reporter);
    }
    if (command == "diff") {
        return winstaller::runDiff(arguments, reporter);
    }
#endif
    reporter.error("usage", "unknown command '" + command + "' (try --help)");
    return winstaller::kInputError;
}

// Arguments are UTF-8, without the program name.
int run(std::vector<std::string> arguments) {
    // "--json" can be anywhere, except as the value of an option.
    bool json = false;
    for (auto argument = arguments.begin(); argument != arguments.end(); ++argument) {
        if (*argument == "--json") {
            json = true;
            arguments.erase(argument);
            break;
        }
        if (*argument == "--sign-command" && argument + 1 != arguments.end()) {
            ++argument;
        }
    }
    Reporter reporter(json, std::cout, std::cerr);
    if (arguments.empty()) {
        if (json) {
            reporter.error("usage", "a command is missing (try --help)");
        } else {
            printUsage(std::cerr);
        }
        reporter.finish("", winstaller::kInputError);
        return winstaller::kInputError;
    }
    const std::string command = arguments.front();
    if (command == "--help" || command == "-h") {
        printUsage(std::cout);
        return winstaller::kSuccess;
    }
    if (command == "--version") {
        std::cout << "winstaller " WINSTALLER_VERSION "\n";
        return winstaller::kSuccess;
    }
    arguments.erase(arguments.begin());
    int exitCode = winstaller::kInternalError;
    try {
        exitCode = runCommand(command, arguments, reporter);
    } catch (const std::exception& error) {
        reporter.error("internal", std::string("internal error: ") + error.what());
    }
    reporter.finish(command, exitCode);
    return exitCode;
}

}  // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    ::SetConsoleOutputCP(CP_UTF8);
    std::vector<std::string> arguments;
    for (int i = 1; i < argc; ++i) {
        arguments.push_back(winstaller::toUtf8(argv[i]));
    }
    return run(arguments);
}
#else
int main(int argc, char** argv) {
    return run(std::vector<std::string>(argv + 1, argv + argc));
}
#endif
