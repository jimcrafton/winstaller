// Writes the time to a log once a minute until Windows stops it.

#include <windows.h>

#include <cstdio>
#include <fstream>
#include <system_error>

#include "log_file.h"

namespace {

SERVICE_STATUS_HANDLE statusHandle = nullptr;
HANDLE stopEvent = nullptr;

void report(DWORD state) {
    SERVICE_STATUS status{};
    status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    status.dwCurrentState = state;
    status.dwControlsAccepted = state == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN : 0;
    ::SetServiceStatus(statusHandle, &status);
}

DWORD WINAPI onControl(DWORD control, DWORD, void*, void*) {
    if (control == SERVICE_CONTROL_STOP || control == SERVICE_CONTROL_SHUTDOWN) {
        report(SERVICE_STOP_PENDING);
        ::SetEvent(stopEvent);
        return NO_ERROR;
    }
    return control == SERVICE_CONTROL_INTERROGATE ? NO_ERROR : ERROR_CALL_NOT_IMPLEMENTED;
}

void writeTime(const char* what) {
    std::error_code ignored;
    std::filesystem::create_directories(logFile().parent_path(), ignored);
    SYSTEMTIME now;
    ::GetLocalTime(&now);
    char line[64];
    std::snprintf(line, sizeof(line), "%04d-%02d-%02d %02d:%02d:%02d %s\n", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute,
                  now.wSecond, what);
    std::ofstream(logFile(), std::ios::app) << line;
}

void WINAPI serviceMain(DWORD, wchar_t**) {
    statusHandle = ::RegisterServiceCtrlHandlerExW(kServiceName, onControl, nullptr);
    stopEvent = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (statusHandle == nullptr || stopEvent == nullptr) {
        return;
    }
    report(SERVICE_RUNNING);
    writeTime("started");
    while (::WaitForSingleObject(stopEvent, 60 * 1000) == WAIT_TIMEOUT) {
        writeTime("still here");
    }
    writeTime("stopped");
    report(SERVICE_STOPPED);
}

}  // namespace

int main() {
    wchar_t name[] = L"ExampleHeartbeat";
    const SERVICE_TABLE_ENTRYW table[] = {{name, serviceMain}, {nullptr, nullptr}};
    if (!::StartServiceCtrlDispatcherW(table)) {
        std::puts("This is a Windows service: the installer starts it. Use \"heartbeat\" to see what it does.");
        return 1;
    }
    return 0;
}
