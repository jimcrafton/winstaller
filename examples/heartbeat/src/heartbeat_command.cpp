// heartbeat    says whether the service runs, and shows the last lines of its log

#include <windows.h>

#include <cstdio>
#include <deque>
#include <fstream>
#include <string>

#include "log_file.h"

int main() {
    const char* state = "not installed";
    const SC_HANDLE manager = ::OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    const SC_HANDLE service = manager != nullptr ? ::OpenServiceW(manager, kServiceName, SERVICE_QUERY_STATUS) : nullptr;
    SERVICE_STATUS status{};
    if (service != nullptr && ::QueryServiceStatus(service, &status)) {
        state = status.dwCurrentState == SERVICE_RUNNING ? "running" : "not running";
    }
    if (service != nullptr) {
        ::CloseServiceHandle(service);
    }
    if (manager != nullptr) {
        ::CloseServiceHandle(manager);
    }
    std::printf("The service is %s.\n", state);

    std::ifstream in(logFile());
    std::deque<std::string> last;
    std::string line;
    while (std::getline(in, line)) {
        last.push_back(line);
        if (last.size() > 5) {
            last.pop_front();
        }
    }
    for (const std::string& each : last) {
        std::printf("  %s\n", each.c_str());
    }
    return 0;
}
