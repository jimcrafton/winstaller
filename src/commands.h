#pragma once

// The commands that need Windows. Each takes its arguments without the command's name and returns the exit code.

#include <string>
#include <vector>

#include "winstaller/report.h"

namespace winstaller {

enum ExitCode {
    kSuccess = 0,
    kInputError = 1,      // something the user can fix: arguments, config, files
    kInternalError = 2,
};

inline constexpr const char* kBuildUsage =
    "winstaller build <config.json5> [--set version=<v>] [--out <msi>] [--sign-command <command>]";
inline constexpr const char* kValidateUsage = "winstaller validate <file.msi> [--checks <darice.cub>]";
inline constexpr const char* kInspectUsage = "winstaller inspect <file.msi>";
inline constexpr const char* kDiffUsage = "winstaller diff <old.msi> <new.msi>";
inline constexpr const char* kInitUsage = "winstaller init [<config.json5>]";

inline int usageError(Reporter& reporter, const std::string& message, const char* usage) {
    reporter.error("usage", message + "; usage: " + usage);
    return kInputError;
}

int runBuild(const std::vector<std::string>& arguments, Reporter& reporter);
int runValidate(const std::vector<std::string>& arguments, Reporter& reporter);
int runInspect(const std::vector<std::string>& arguments, Reporter& reporter);
int runDiff(const std::vector<std::string>& arguments, Reporter& reporter);

}  // namespace winstaller
