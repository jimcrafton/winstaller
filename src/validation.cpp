#include "validation.h"

#include <windows.h>

#include <msidefs.h>
#include <msiquery.h>
#include <wtypes.h>

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <system_error>

#include "cabinet.h"
#include "database_reader.h"
#include "package_reader.h"
#include "winstaller/text.h"

namespace winstaller {

namespace {

namespace fs = std::filesystem;

constexpr const char* kChecksFile = "darice.cub";

fs::path environmentFolder(const wchar_t* variable) {
    std::wstring value(32768, L'\0');
    value.resize(::GetEnvironmentVariableW(variable, value.data(), static_cast<DWORD>(value.size())));
    return value;
}

fs::path windowsKitsFolder() {
    std::array<wchar_t, 1024> value{};
    DWORD size = static_cast<DWORD>(sizeof(value));
    const LSTATUS result = ::RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots",
                                          L"KitsRoot10", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6432KEY, nullptr, value.data(), &size);
    return result == ERROR_SUCCESS ? fs::path(value.data()) : fs::path();
}

// "10.0.26100.0" as numbers, to find the newest.
std::vector<unsigned long> versionNumbers(const std::string& name) {
    std::vector<unsigned long> out;
    std::size_t start = 0;
    while (start < name.size()) {
        const std::size_t dot = name.find('.', start);
        const std::string part = name.substr(start, dot == std::string::npos ? dot : dot - start);
        if (part.empty() || part.size() > 9 || part.find_first_not_of("0123456789") != std::string::npos) {
            return {};
        }
        out.push_back(std::stoul(part));
        start = dot == std::string::npos ? name.size() : dot + 1;
    }
    return out;
}

// Takes the checks out of one of the SDK's installers without installing it. Its cabinets are files beside it.
bool unpackChecks(const fs::path& installer, const fs::path& output) {
    const DatabaseReader database(installer);
    std::string key;
    int sequence = 0;
    for (const auto& row : database.rows("File", {"File", "FileName", "Sequence"})) {
        const std::size_t bar = row[1].find('|');
        if ((bar == std::string::npos ? row[1] : row[1].substr(bar + 1)) == kChecksFile) {
            key = row[0];
            sequence = std::stoi(row[2]);
        }
    }
    if (key.empty()) {
        return false;
    }
    // The file is in the first cabinet whose last file comes at or after it.
    std::map<int, std::string> cabinets;
    for (const auto& row : database.rows("Media", {"LastSequence", "Cabinet"})) {
        cabinets[std::stoi(row[0])] = row[1];
    }
    const auto cabinet = cabinets.lower_bound(sequence);
    if (cabinet == cabinets.end() || cabinet->second.empty() || cabinet->second.front() == '#') {
        return false;
    }
    const fs::path file = installer.parent_path() / fs::u8path(cabinet->second);
    std::error_code ignored;
    return fs::is_regular_file(file, ignored) && extractFromCabinet(file, key, output);
}

// Collects what the checks report. Windows Installer has one message handler per process, so there is one of these at
// a time; owned by validatePackage.
class MessageCollector {
public:
    MessageCollector() {
        previousLevel_ = ::MsiSetInternalUI(INSTALLUILEVEL_NONE, nullptr);
        previousHandler_ = ::MsiSetExternalUIW(
            receive, INSTALLLOGMODE_FATALEXIT | INSTALLLOGMODE_ERROR | INSTALLLOGMODE_WARNING | INSTALLLOGMODE_USER, this);
    }
    ~MessageCollector() {
        ::MsiSetExternalUIW(previousHandler_, 0, nullptr);
        ::MsiSetInternalUI(previousLevel_, nullptr);
    }
    MessageCollector(const MessageCollector&) = delete;
    MessageCollector& operator=(const MessageCollector&) = delete;

    std::vector<std::wstring> take() { return std::move(messages_); }

private:
    // Called from C code: no exception may leave it.
    static int CALLBACK receive(void* context, UINT type, LPCWSTR text) {
        try {
            if (text != nullptr) {
                static_cast<MessageCollector*>(context)->messages_.push_back(text);
            }
        } catch (...) {
            return IDABORT;
        }
        static_cast<void>(type);
        return IDOK;
    }

    INSTALLUILEVEL previousLevel_ = INSTALLUILEVEL_NOCHANGE;
    INSTALLUI_HANDLERW previousHandler_ = nullptr;
    std::vector<std::wstring> messages_;
};

// "ICE03<tab>1<tab>text<tab>help<tab>table<tab>column<tab>keys...", from Microsoft's "ICE Message Guidelines".
struct IceMessage {
    std::string check;
    int type = 3;            // 0 the check failed, 1 error, 2 warning, 3 information
    std::string text;
    std::string table;
    std::string column;
    std::string row;         // the first key
};

std::optional<IceMessage> parseIceMessage(const std::wstring& message) {
    const std::string text = toUtf8(message);
    std::vector<std::string> fields;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t tab = text.find('\t', start);
        fields.push_back(text.substr(start, tab == std::string::npos ? tab : tab - start));
        start = tab == std::string::npos ? text.size() + 1 : tab + 1;
    }
    if (fields.size() < 3 || fields[1].size() != 1 || fields[1][0] < '0' || fields[1][0] > '3') {
        return std::nullopt;
    }
    fields.resize(fields.size() < 7 ? 7 : fields.size());
    return IceMessage{fields[0], fields[1][0] - '0', fields[2], fields[4], fields[5], fields[6]};
}

bool isFont(const std::string& path) {
    const std::size_t dot = path.rfind('.');
    std::string ending = dot == std::string::npos ? "" : path.substr(dot + 1);
    for (char& c : ending) {
        c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }
    return ending == "ttf" || ending == "otf" || ending == "ttc" || ending == "fon" || ending == "fnt";
}

// Why winstaller causes this warning on purpose, or "". The reasons are in docs/plan.md, Upgrades.
std::string acceptedBecause(const IceMessage& message, const PackageContents& package) {
    if (!package.madeByWinstaller() || message.type != 2) {
        return {};
    }
    if (message.check == "ICE40" && message.row == "REINSTALLMODE") {
        return "an upgrade replaces every file";
    }
    if (message.check == "ICE61") {
        return "another build of the same version replaces the installed one";
    }
    if (message.check == "ICE33") {
        return "Microsoft calls these warnings obsolete";
    }
    if (message.check == "ICE60") {
        for (const PackagedFile& file : package.files) {
            if (file.key == message.row && isFont(file.path)) {
                return "a font has a version but no language";
            }
        }
    }
    return {};
}

Diagnostic diagnosticFor(const IceMessage& message, const PackageContents& package) {
    Diagnostic out;
    out.code = message.check;
    out.message = message.check + ": " + message.text;
    if (!message.table.empty()) {
        out.message += " [table " + message.table + ", column " + message.column + ", row " + message.row + "]";
    }
    if (message.type == 0) {
        out.message += " (the check itself failed)";
    }
    out.severity = message.type == 2 ? Severity::Warning : Severity::Error;
    const std::string reason = acceptedBecause(message, package);
    if (!reason.empty()) {
        out.severity = Severity::Note;
        out.message += " (expected: " + reason + ")";
    }
    return out;
}

// Windows Installer refuses to open a package for another CPU, and the checks don't look at which one it is.
void useThisCpu(MSIHANDLE database, const std::string& architecture) {
    if (architecture != "Arm64") {
        return;
    }
    SYSTEM_INFO system{};
    ::GetNativeSystemInfo(&system);
    if (system.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64) {
        return;
    }
    MsiHandle summary;
    checkMsi(::MsiGetSummaryInformationW(database, nullptr, 1, summary.receive()), "MsiGetSummaryInformationW");
    checkMsi(::MsiSummaryInfoSetPropertyW(summary.get(), PID_TEMPLATE, VT_LPSTR, 0, nullptr, L"x64;1033"),
             "MsiSummaryInfoSetPropertyW");
    checkMsi(::MsiSummaryInfoPersist(summary.get()), "MsiSummaryInfoPersist");
}

}  // namespace

fs::path findStandardChecks(const fs::path& workFolder) {
    std::error_code ignored;
    const fs::path programs = environmentFolder(L"ProgramFiles(x86)");
    for (const wchar_t* folder : {L"Orca", L"MsiVal2"}) {
        const fs::path installed = programs / folder / kChecksFile;
        if (!programs.empty() && fs::is_regular_file(installed, ignored)) {
            return installed;
        }
    }

    const fs::path kits = windowsKitsFolder();
    if (kits.empty()) {
        return {};
    }
    std::vector<fs::path> versions;
    for (const fs::directory_entry& entry : fs::directory_iterator(kits / "bin", ignored)) {
        if (!versionNumbers(entry.path().filename().u8string()).empty()) {
            versions.push_back(entry.path());
        }
    }
    std::sort(versions.begin(), versions.end(), [](const fs::path& a, const fs::path& b) {
        return versionNumbers(b.filename().u8string()) < versionNumbers(a.filename().u8string());
    });
    const fs::path unpacked = workFolder / kChecksFile;
    for (const fs::path& version : versions) {
        for (const wchar_t* name : {L"MsiVal2-x86_en-us.msi", L"Orca-x86_en-us.msi"}) {
            const fs::path installer = version / "x86" / name;
            if (fs::is_regular_file(installer, ignored) && unpackChecks(installer, unpacked)) {
                return unpacked;
            }
        }
    }
    return {};
}

ValidationResult validatePackage(const fs::path& msi, const fs::path& checks, const fs::path& workFolder) {
    ValidationResult out;
    const PackageContents contents = readPackage(msi);
    const fs::path copy = workFolder / "checked.msi";
    fs::copy_file(msi, copy, fs::copy_options::overwrite_existing);
    fs::permissions(copy, fs::perms::owner_write, fs::perm_options::add);

    MsiHandle database;
    checkMsi(::MsiOpenDatabaseW(copy.c_str(), MSIDBOPEN_TRANSACT, database.receive()), "MsiOpenDatabaseW", copy.u8string());
    useThisCpu(database.get(), contents.architecture);
    {
        const DatabaseReader standard(checks);
        const UINT merged = ::MsiDatabaseMergeW(database.get(), standard.get(), nullptr);
        // Rows that both have, such as descriptions in _Validation, count as conflicts; the package keeps its own. The
        // checks' tables are new. Naming a table for the conflicts would add one that the checks then complain about.
        if (merged != ERROR_SUCCESS && merged != ERROR_FUNCTION_FAILED) {
            checkMsi(merged, "MsiDatabaseMergeW", checks.u8string());
        }
    }
    if (::MsiDatabaseIsTablePersistentW(database.get(), L"_ICESequence") == MSICONDITION_NONE) {
        out.error = "\"" + checks.u8string() + "\" has no standard checks in it; it should be Microsoft's darice.cub";
        return out;
    }
    std::vector<std::pair<int, std::string>> sequence;
    for (const auto& row : databaseRows(database.get(), "_ICESequence", {"Sequence", "Action"})) {
        sequence.emplace_back(row[0].empty() ? 0 : std::stoi(row[0]), row[1]);
    }
    std::sort(sequence.begin(), sequence.end());

    MessageCollector collector;
    MsiHandle package;
    const std::wstring name = L"#" + std::to_wstring(database.get());
    const UINT opened = ::MsiOpenPackageW(name.c_str(), package.receive());
    if (opened != ERROR_SUCCESS) {
        out.error = "Windows Installer can't open the package to check it (code " + std::to_string(opened) + ")";
        return out;
    }
    collector.take();
    std::map<std::string, std::pair<std::size_t, std::size_t>> expected;   // by check: index in problems, and count
    for (const auto& check : sequence) {
        const UINT result = ::MsiDoActionW(package.get(), toWide(check.second).c_str());
        const std::vector<std::wstring> messages = collector.take();
        if (result != ERROR_SUCCESS) {
            out.problems.push_back({Severity::Error, check.second,
                                    check.second + ": this check couldn't run (code " + std::to_string(result) +
                                        "). Many checks need VBScript, an optional feature in newer Windows versions"});
            continue;
        }
        ++out.checks;
        for (const std::wstring& message : messages) {
            const std::optional<IceMessage> parsed = parseIceMessage(message);
            if (!parsed || parsed->type == 3) {
                continue;
            }
            Diagnostic problem = diagnosticFor(*parsed, contents);
            if (problem.severity == Severity::Note) {   // one is enough: an app can ship hundreds of fonts
                const auto added = expected.emplace(problem.code, std::make_pair(out.problems.size(), std::size_t{0}));
                ++added.first->second.second;
                if (!added.second) {
                    continue;
                }
            }
            out.problems.push_back(std::move(problem));
        }
    }
    for (const auto& [check, place] : expected) {
        if (place.second > 1) {
            out.problems[place.first].message += " (and " + std::to_string(place.second - 1) + " more like it)";
        }
    }
    return out;
}

}  // namespace winstaller
