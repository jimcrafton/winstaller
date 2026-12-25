#include "commands.h"

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <system_error>

#include "database_reader.h"
#include "package_reader.h"
#include "package_writer.h"
#include "signing.h"
#include "temporary_folder.h"
#include "validation.h"
#include "winstaller/config.h"
#include "winstaller/package_diff.h"
#include "winstaller/package_model.h"
#include "winstaller/product_version.h"

namespace winstaller {

namespace {

namespace fs = std::filesystem;

struct Arguments {
    std::vector<std::string> files;
    std::map<std::string, std::string> options;
    std::string error;
};

// Splits "file --option value" lists; every option takes a value.
Arguments readArguments(const std::vector<std::string>& arguments, const std::vector<std::string>& options,
                        std::size_t fileCount) {
    Arguments out;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];
        bool known = false;
        for (const std::string& option : options) {
            known = known || option == argument;
        }
        if (known) {
            ++i;
            if (i == arguments.size()) {
                out.error = "'" + argument + "' needs a value";
                return out;
            }
            out.options[argument] = arguments[i];
        } else if (out.files.size() < fileCount && argument.compare(0, 1, "-") != 0) {
            out.files.push_back(argument);
        } else {
            out.error = "cannot use '" + argument + "'";
            return out;
        }
    }
    if (out.files.size() < fileCount) {
        out.error = fileCount == 1 ? "a file is missing" : "two files are needed";
    }
    return out;
}

int reportErrors(const std::vector<ConfigError>& errors, Reporter& reporter) {
    for (const ConfigError& error : errors) {
        reporter.report({Severity::Error, "config", error.message, error.file, error.at});
    }
    return kInputError;
}

int inputError(Reporter& reporter, const std::string& code, const std::string& message) {
    reporter.error(code, message);
    return kInputError;
}

// Deletes a file that wasn't finished; owned by runBuild.
class UnfinishedFile {
public:
    explicit UnfinishedFile(fs::path path) : path_(std::move(path)) {}
    ~UnfinishedFile() {
        std::error_code ignored;
        fs::remove(path_, ignored);
    }
    UnfinishedFile(const UnfinishedFile&) = delete;
    UnfinishedFile& operator=(const UnfinishedFile&) = delete;

    const fs::path& path() const { return path_; }

private:
    fs::path path_;
};

int writeSigned(PackageModel& model, const fs::path& msi, const std::string& command, Reporter& reporter) {
    const TemporaryFolder work;
    Signer signer(command, model.name, work.path());
    std::string problem = signer.signPrograms(model, [&](std::size_t done, std::size_t total, const std::string& file) {
        reporter.progress("sign", done, total, file);
    });
    if (!problem.empty()) {
        return inputError(reporter, "signing", problem);
    }
    reporter.progress("package", 0, 0, msi.u8string());
    // Beside the final file, so that the last step is only a rename, and still an .msi for the signing tool.
    fs::path name = msi.stem();
    name += "." + randomGuid().toString() + ".msi";
    const UnfinishedFile unfinished(msi.parent_path() / name);
    PackageWriter(model).write(unfinished.path());
    reporter.progress("sign", 0, 0, msi.u8string());
    problem = signer.sign(unfinished.path(), msi.u8string());
    if (!problem.empty()) {
        return inputError(reporter, "signing", problem);
    }
    fs::rename(unfinished.path(), msi);
    if (!signer.everythingTimestamped()) {
        reporter.report({Severity::Warning, "no-timestamp",
                         "a signature has no timestamp, so it stops being valid when the certificate expires; add your "
                         "tool's timestamp option, for example /tr <server> /td sha256 for signtool"});
    }
    return kSuccess;
}

}  // namespace

int runBuild(const std::vector<std::string>& arguments, Reporter& reporter) {
    static const std::string kVersionPrefix = "version=";
    const Arguments given = readArguments(arguments, {"--set", "--out", "--sign-command"}, 1);
    if (!given.error.empty()) {
        return usageError(reporter, given.error, kBuildUsage);
    }
    const std::string& configFile = given.files.front();
    std::optional<ProductVersion> version;
    const auto set = given.options.find("--set");
    if (set != given.options.end()) {
        if (set->second.compare(0, kVersionPrefix.size(), kVersionPrefix) != 0) {
            return usageError(reporter, "only the version can be set, not '" + set->second + "'", kBuildUsage);
        }
        const ProductVersionResult parsed = parseProductVersion(set->second.substr(kVersionPrefix.size()));
        if (!parsed.ok()) {
            return inputError(reporter, "usage", parsed.error);
        }
        version = parsed.version;
    }
    const auto signCommand = given.options.find("--sign-command");
    if (signCommand != given.options.end()) {
        const std::string problem = signCommandProblem(signCommand->second);
        if (!problem.empty()) {
            return inputError(reporter, "usage", problem);
        }
    }

    reporter.progress("config", 0, 0, configFile);
    const fs::path configPath = fs::absolute(fs::u8path(configFile));
    std::ifstream in(configPath, std::ios::binary);
    if (!in) {
        return inputError(reporter, "file", "cannot open \"" + configFile + "\"; check the path");
    }
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    const ConfigResult parsed = parseConfig(text, configFile, version);
    if (!parsed.ok()) {
        return reportErrors(parsed.errors, reporter);
    }
    const Config& config = parsed.config;

    // Paths in the config start at its own folder.
    std::vector<ConfigError> missing;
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
        return reportErrors(missing, reporter);
    }
    const auto out = given.options.find("--out");
    const fs::path msi = fs::absolute(fs::u8path(
        out == given.options.end() ? config.name.value + "-" + config.version.toString() + ".msi" : out->second));
    if (!fs::is_directory(msi.parent_path(), ignored)) {
        return inputError(reporter, "file", "the output folder \"" + msi.parent_path().u8string() + "\" doesn't exist");
    }

    reporter.progress("files", 0, 0, source.u8string());
    PackageModelResult package = makePackageModel(config, configFile, listSourceFiles(source), icon);
    if (!package.ok()) {
        return reportErrors(package.errors, reporter);
    }
    if (signCommand != given.options.end()) {
        const int result = writeSigned(package.model, msi, signCommand->second, reporter);
        if (result != kSuccess) {
            return result;
        }
    } else {
        reporter.progress("package", 0, 0, msi.u8string());
        PackageWriter(package.model).write(msi);
        reporter.report({Severity::Note, "unsigned",
                         "the MSI is not signed, so Windows warns people who download it; see --sign-command"});
    }
    reporter.setOutput(msi.u8string());
    reporter.print(msi.u8string());
    return kSuccess;
}

int runValidate(const std::vector<std::string>& arguments, Reporter& reporter) {
    const Arguments given = readArguments(arguments, {"--checks"}, 1);
    if (!given.error.empty()) {
        return usageError(reporter, given.error, kValidateUsage);
    }
    const fs::path msi = fs::absolute(fs::u8path(given.files.front()));
    const std::string problem = msiProblem(msi);
    if (!problem.empty()) {
        return inputError(reporter, "file", problem);
    }

    const TemporaryFolder work;
    fs::path checks;
    const auto named = given.options.find("--checks");
    if (named != given.options.end()) {
        checks = fs::absolute(fs::u8path(named->second));
        std::error_code ignored;
        if (!fs::is_regular_file(checks, ignored)) {
            return inputError(reporter, "file", "the file \"" + checks.u8string() + "\" doesn't exist; check the path");
        }
    } else {
        checks = findStandardChecks(work.path());
        if (checks.empty()) {
            return inputError(reporter, "no-checks",
                              "Microsoft's standard checks were not found. They come with the Windows SDK, as part of "
                              "\"MSI Tools\"; install that, or name the file with --checks <darice.cub>");
        }
    }
    reporter.progress("validate", 0, 0, msi.u8string());
    const ValidationResult result = validatePackage(msi, checks, work.path());
    if (!result.error.empty()) {
        return inputError(reporter, "validate", result.error);
    }
    std::size_t errors = 0;
    std::size_t warnings = 0;
    for (Diagnostic diagnostic : result.problems) {
        errors += diagnostic.severity == Severity::Error ? 1 : 0;
        warnings += diagnostic.severity == Severity::Warning ? 1 : 0;
        diagnostic.file = given.files.front();
        reporter.report(diagnostic);
    }
    reporter.print(std::to_string(result.checks) + " checks ran: " + std::to_string(errors) + " errors, " +
                   std::to_string(warnings) + " warnings, " +
                   std::to_string(result.problems.size() - errors - warnings) + " expected");
    return errors == 0 ? kSuccess : kInputError;
}

int runInspect(const std::vector<std::string>& arguments, Reporter& reporter) {
    const Arguments given = readArguments(arguments, {}, 1);
    if (!given.error.empty()) {
        return usageError(reporter, given.error, kInspectUsage);
    }
    const fs::path msi = fs::absolute(fs::u8path(given.files.front()));
    const std::string problem = msiProblem(msi);
    if (!problem.empty()) {
        return inputError(reporter, "file", problem);
    }
    const PackageContents contents = readPackage(msi);
    const Signature signature = signatureOf(msi);
    reporter.print(contents.toText() + "\n\n" + (signature.present ? "Signed" : "Not signed") +
                   (signature.present && !signature.timestamped ? ", without a timestamp" : ""));
    reporter.print(contents.toJson().boolean("signed", signature.present).boolean("timestamped", signature.timestamped));
    return kSuccess;
}

int runDiff(const std::vector<std::string>& arguments, Reporter& reporter) {
    const Arguments given = readArguments(arguments, {}, 2);
    if (!given.error.empty()) {
        return usageError(reporter, given.error, kDiffUsage);
    }
    std::vector<PackageContents> packages;
    for (const std::string& file : given.files) {
        const fs::path msi = fs::absolute(fs::u8path(file));
        const std::string problem = msiProblem(msi);
        if (!problem.empty()) {
            return inputError(reporter, "file", problem);
        }
        packages.push_back(readPackage(msi));
        if (!packages.back().madeByWinstaller()) {
            return inputError(reporter, "not-winstaller",
                              "\"" + file + "\" was not made by winstaller; diff only knows how winstaller's own packages upgrade");
        }
    }
    const PackageDiff diff = comparePackages(packages[0], packages[1]);
    bool failed = false;
    for (const Diagnostic& problem : diff.problems) {
        failed = failed || problem.severity == Severity::Error;
        reporter.report(problem);
    }
    reporter.print(diff.toText());
    reporter.print(diff.toJson());
    return failed ? kInputError : kSuccess;
}

}  // namespace winstaller
