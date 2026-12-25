#include "log_file.h"

#include <windows.h>

#include <shlobj.h>

std::filesystem::path logFile() {
    PWSTR path = nullptr;
    ::SHGetKnownFolderPath(FOLDERID_ProgramData, 0, nullptr, &path);
    const std::filesystem::path folder = path != nullptr ? path : L"C:\\ProgramData";
    ::CoTaskMemFree(path);
    return folder / "Example/Heartbeat/heartbeat.log";
}
