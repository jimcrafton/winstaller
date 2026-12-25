#pragma once

#include <filesystem>
#include <string>

// The folders that belong to the user and not to the installer.
struct UserData {
    std::filesystem::path roaming;   // %AppData%\Example\Journal: what the user would miss
    std::filesystem::path local;     // %LocalAppData%\Example\Journal: what the app can make again
};

// Creates both folders and copies every original that isn't there yet. A file that the user changed stays as it is, and a
// new version of the app can bring new originals. Throws std::filesystem::filesystem_error.
UserData prepareUserData(const std::filesystem::path& defaults);

void writeLog(const UserData& data, const std::string& line);
