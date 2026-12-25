// color-palette          lists the palettes that ship with the program
// color-palette autumn   shows one, with the step halfway to the next color

#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#include "colors.h"

namespace fs = std::filesystem;

int main(int count, char** arguments) {
    // <install folder>\bin\color-palette.exe and <install folder>\share\palettes
    std::wstring program(32768, L'\0');
    program.resize(::GetModuleFileNameW(nullptr, program.data(), static_cast<DWORD>(program.size())));
    const fs::path palettes = fs::path(program).parent_path().parent_path() / "share/palettes";

    if (count < 2) {
        std::error_code ignored;
        for (const auto& entry : fs::directory_iterator(palettes, ignored)) {
            std::puts(entry.path().stem().string().c_str());
        }
        return 0;
    }
    std::ifstream in(palettes / (std::string(arguments[1]) + ".txt"));
    if (!in) {
        std::printf("there is no palette named %s\n", arguments[1]);
        return 1;
    }
    std::vector<std::uint32_t> colors;
    std::string line;
    while (std::getline(in, line)) {
        std::uint32_t color = 0;
        if (parseColor(line.c_str(), &color)) {
            colors.push_back(color);
        }
    }
    for (std::size_t i = 0; i < colors.size(); ++i) {
        std::printf("#%06X\n", static_cast<unsigned>(colors[i]));
        if (i + 1 < colors.size()) {
            std::printf("  #%06X\n", static_cast<unsigned>(mixColors(colors[i], colors[i + 1], 50)));
        }
    }
    return 0;
}
