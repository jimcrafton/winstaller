#include "templates.h"

#include <windows.h>

#include <algorithm>
#include <string>
#include <system_error>

std::filesystem::path installFolder() {
    std::wstring path(32768, L'\0');
    path.resize(::GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return std::filesystem::path(path).parent_path();
}

std::vector<std::filesystem::path> noteTemplates() {
    std::vector<std::filesystem::path> out;
    std::error_code ignored;
    for (const auto& entry : std::filesystem::directory_iterator(installFolder() / "templates", ignored)) {
        if (entry.path().extension() == ".txt") {
            out.push_back(entry.path());
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}
