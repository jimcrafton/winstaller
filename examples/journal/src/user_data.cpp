#include "user_data.h"

#include <windows.h>

#include <shlobj.h>

#include <fstream>
#include <system_error>

namespace {

namespace fs = std::filesystem;

fs::path knownFolder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    const HRESULT result = ::SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &path);
    const fs::path out = SUCCEEDED(result) ? path : L"";
    ::CoTaskMemFree(path);
    if (out.empty()) {
        throw fs::filesystem_error("the user's data folder can't be found", std::error_code(result, std::system_category()));
    }
    return out;
}

}  // namespace

UserData prepareUserData(const fs::path& defaults) {
    UserData data{knownFolder(FOLDERID_RoamingAppData) / "Example/Journal", knownFolder(FOLDERID_LocalAppData) / "Example/Journal"};
    fs::create_directories(data.roaming / "entries");
    fs::create_directories(data.local);
    fs::copy(defaults, data.roaming, fs::copy_options::recursive | fs::copy_options::skip_existing);
    return data;
}

void writeLog(const UserData& data, const std::string& line) {
    std::ofstream(data.local / "journal.log", std::ios::app) << line << "\n";
}
