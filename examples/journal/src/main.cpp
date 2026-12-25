// Opens today's journal entry in the editor from the user's settings, and starts it from a template.

#include <windows.h>

#include <shellapi.h>

#include <cstdio>
#include <fstream>
#include <string>

#include "user_data.h"

namespace {

namespace fs = std::filesystem;

// One "name=value" from settings.ini.
std::wstring setting(const fs::path& settings, const wchar_t* name, const wchar_t* fallback) {
    wchar_t value[1024] = L"";
    ::GetPrivateProfileStringW(L"Journal", name, fallback, value, 1024, settings.c_str());
    return value;
}

void openToday(const fs::path& program) {
    const UserData data = prepareUserData(program.parent_path() / "defaults");
    SYSTEMTIME now;
    ::GetLocalTime(&now);
    wchar_t day[16];
    ::swprintf_s(day, L"%04d-%02d-%02d", now.wYear, now.wMonth, now.wDay);

    const fs::path settings = data.roaming / "settings.ini";
    const fs::path entry = data.roaming / "entries" / (std::wstring(day) + L".txt");
    if (!fs::exists(entry)) {
        fs::copy_file(data.roaming / "templates" / (setting(settings, L"Template", L"Day") + L".txt"), entry);
        writeLog(data, "created " + entry.filename().string());
    }
    const std::wstring file = L"\"" + entry.wstring() + L"\"";
    ::ShellExecuteW(nullptr, L"open", setting(settings, L"Editor", L"notepad.exe").c_str(), file.c_str(), nullptr, SW_SHOWNORMAL);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    std::wstring program(32768, L'\0');
    program.resize(::GetModuleFileNameW(nullptr, program.data(), static_cast<DWORD>(program.size())));
    try {
        openToday(program);
        return 0;
    } catch (const std::exception& error) {
        ::MessageBoxA(nullptr, error.what(), "Journal", MB_ICONERROR);
        return 1;
    }
}
