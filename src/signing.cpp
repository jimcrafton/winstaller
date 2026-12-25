#include "signing.h"

#include <windows.h>

#include <wincrypt.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <vector>

#include "winstaller/text.h"

namespace winstaller {

namespace {

namespace fs = std::filesystem;

constexpr const char* kFilePlaceholder = "{file}";
constexpr const char* kNamePlaceholder = "{name}";
constexpr std::size_t kMaxShownOutput = 2000;

struct HandleDeleter {
    void operator()(void* handle) const { ::CloseHandle(handle); }
};
using Handle = std::unique_ptr<void, HandleDeleter>;

struct StoreDeleter {
    void operator()(void* store) const { ::CertCloseStore(store, 0); }
};
using CertificateStore = std::unique_ptr<void, StoreDeleter>;

struct MessageDeleter {
    void operator()(void* message) const { ::CryptMsgClose(message); }
};
using CryptMessage = std::unique_ptr<void, MessageDeleter>;

[[noreturn]] void failWindows(const char* function) {
    throw std::runtime_error(std::string(function) + " failed with code " + std::to_string(::GetLastError()));
}

bool isProgram(const std::string& name) {
    if (name.size() < 4) {
        return false;
    }
    std::string ending = name.substr(name.size() - 4);
    for (char& c : ending) {
        c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }
    return ending == ".exe" || ending == ".dll";
}

// Replaces a placeholder, in quotes unless the command already has them around it.
std::string withValue(const std::string& command, const std::string& placeholder, const std::string& value) {
    std::string out;
    bool inQuotes = false;
    std::size_t i = 0;
    while (i < command.size()) {
        if (command.compare(i, placeholder.size(), placeholder) == 0) {
            out += inQuotes ? value : "\"" + value + "\"";
            i += placeholder.size();
            continue;
        }
        if (command[i] == '"') {
            inQuotes = !inQuotes;
        }
        out += command[i];
        ++i;
    }
    return out;
}

// What the signing tool printed, for a message.
std::string shownOutput(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    if (!isValidUtf8(text) && text.size() < 1000000) {   // an older tool, in the system's code page
        const int size = static_cast<int>(text.size());
        std::wstring wide(static_cast<std::size_t>(::MultiByteToWideChar(CP_OEMCP, 0, text.data(), size, nullptr, 0)), L'\0');
        ::MultiByteToWideChar(CP_OEMCP, 0, text.data(), size, wide.data(), static_cast<int>(wide.size()));
        text = toUtf8(wide);
    }
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) {
        text.pop_back();
    }
    if (text.size() > kMaxShownOutput) {
        std::size_t start = text.size() - kMaxShownOutput;   // the end usually has the reason
        while (start < text.size() && (static_cast<unsigned char>(text[start]) & 0xC0) == 0x80) {
            ++start;
        }
        text = "..." + text.substr(start);
    }
    return text;
}

struct RunResult {
    DWORD startError = 0;   // 0: it ran
    DWORD exitCode = 0;
};

// The output goes to a file and not a pipe: a pipe stays open, and we would wait, if the tool leaves a helper running.
RunResult runCommand(const std::string& command, const fs::path& output) {
    SECURITY_ATTRIBUTES inherited{};
    inherited.nLength = sizeof(inherited);
    inherited.bInheritHandle = TRUE;
    const auto open = [&](const wchar_t* name, DWORD access, DWORD creation) {
        HANDLE handle = ::CreateFileW(name, access, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherited, creation,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            failWindows("CreateFileW");
        }
        return Handle(handle);
    };
    const Handle nothing = open(L"NUL", GENERIC_READ, OPEN_EXISTING);
    const Handle written = open(output.c_str(), GENERIC_WRITE, CREATE_ALWAYS);

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = nothing.get();
    startup.hStdOutput = written.get();
    startup.hStdError = written.get();
    PROCESS_INFORMATION process{};
    std::wstring line = toWide(command);
    if (!::CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup,
                          &process)) {
        return {::GetLastError(), 0};
    }
    const Handle thread(process.hThread);
    const Handle running(process.hProcess);
    RunResult result;
    if (::WaitForSingleObject(running.get(), INFINITE) != WAIT_OBJECT_0 ||
        !::GetExitCodeProcess(running.get(), &result.exitCode)) {
        failWindows("WaitForSingleObject");
    }
    return result;
}

}  // namespace

Signature signatureOf(const fs::path& file) {
    HCERTSTORE openedStore = nullptr;
    HCRYPTMSG openedMessage = nullptr;
    if (!::CryptQueryObject(CERT_QUERY_OBJECT_FILE, file.c_str(), CERT_QUERY_CONTENT_FLAG_PKCS7_SIGNED_EMBED,
                            CERT_QUERY_FORMAT_FLAG_BINARY, 0, nullptr, nullptr, nullptr, &openedStore, &openedMessage,
                            nullptr)) {
        return {};
    }
    const CertificateStore store(openedStore);
    const CryptMessage message(openedMessage);
    Signature out;
    out.present = true;

    DWORD size = 0;
    if (!::CryptMsgGetParam(message.get(), CMSG_SIGNER_INFO_PARAM, 0, nullptr, &size)) {
        return out;
    }
    // The structure points into its own buffer, which must be aligned for it.
    std::vector<std::uint64_t> buffer(size / sizeof(std::uint64_t) + 1);
    if (!::CryptMsgGetParam(message.get(), CMSG_SIGNER_INFO_PARAM, 0, buffer.data(), &size)) {
        return out;
    }
    const auto* signer = reinterpret_cast<const CMSG_SIGNER_INFO*>(buffer.data());
    for (DWORD i = 0; i < signer->UnauthAttrs.cAttr; ++i) {
        const char* id = signer->UnauthAttrs.rgAttr[i].pszObjId;
        // The older kind and the RFC 3161 kind.
        if (std::strcmp(id, szOID_RSA_counterSign) == 0 || std::strcmp(id, "1.3.6.1.4.1.311.3.3.1") == 0) {
            out.timestamped = true;
        }
    }
    return out;
}

std::string signCommandProblem(const std::string& command) {
    if (command.find(kFilePlaceholder) == std::string::npos) {
        return "the sign command must contain {file}, which stands for the file to sign";
    }
    if (std::count(command.begin(), command.end(), '"') % 2 != 0) {
        return "the sign command has an odd number of quotes; check that none is missing";
    }
    return {};
}

std::string Signer::sign(const fs::path& file, const std::string& shownName) {
    // The name first: a file's path can't bring in another placeholder that way.
    const std::string command =
        withValue(withValue(command_, kNamePlaceholder, productName_), kFilePlaceholder, file.u8string());
    const fs::path output = workFolder_ / "sign-output.txt";
    const RunResult result = runCommand(command, output);
    if (result.startError != 0) {
        return "the sign command can't be started (code " + std::to_string(result.startError) +
               "); check that its program exists and give its full path";
    }
    const std::string text = shownOutput(output);
    const std::string details = text.empty() ? "" : "; it printed:\n" + text;
    if (result.exitCode != 0) {
        return "the sign command failed for \"" + shownName + "\" with exit code " + std::to_string(result.exitCode) + details;
    }
    const Signature signature = signatureOf(file);
    if (!signature.present) {
        return "the sign command reported success, but \"" + shownName + "\" has no signature" + details;
    }
    everythingTimestamped_ = everythingTimestamped_ && signature.timestamped;
    return {};
}

std::string Signer::signPrograms(
    PackageModel& model,
    const std::function<void(std::size_t done, std::size_t total, const std::string& file)>& progress) {
    std::vector<ModelFile*> unsignedFiles;
    for (ModelFile& file : model.files) {
        if (isProgram(file.disk.filename().u8string()) && !signatureOf(file.disk).present) {
            unsignedFiles.push_back(&file);
        }
    }
    for (std::size_t i = 0; i < unsignedFiles.size(); ++i) {
        ModelFile& file = *unsignedFiles[i];
        const std::string shownName = file.disk.u8string();
        progress(i, unsignedFiles.size(), shownName);
        const fs::path copy = workFolder_ / (file.key + file.disk.extension().u8string());
        fs::copy_file(file.disk, copy);
        fs::permissions(copy, fs::perms::owner_write, fs::perm_options::add);   // the original may be read-only
        const std::string problem = sign(copy, shownName);
        if (!problem.empty()) {
            return problem;
        }
        file.disk = copy;
        file.size = fs::file_size(copy);
    }
    return {};
}

}  // namespace winstaller
