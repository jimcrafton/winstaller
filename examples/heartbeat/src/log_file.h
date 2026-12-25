#pragma once

#include <filesystem>

inline constexpr const wchar_t* kServiceName = L"ExampleHeartbeat";   // as in installer.json5

// %ProgramData%\Example\Heartbeat\heartbeat.log
std::filesystem::path logFile();
