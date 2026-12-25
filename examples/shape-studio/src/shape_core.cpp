#include "shape_core.h"

#include <windows.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace {

namespace fs = std::filesystem;

using PointFunction = void (*)(int, int, double*, double*);

struct Plugin {
    std::wstring name;
    PointFunction point = nullptr;
};

// <install folder>\bin\ShapeStudio.exe and <install folder>\plugins\*.dll. They stay loaded until the program ends.
const std::vector<Plugin>& plugins() {
    static const std::vector<Plugin> found = [] {
        std::wstring program(32768, L'\0');
        program.resize(::GetModuleFileNameW(nullptr, program.data(), static_cast<DWORD>(program.size())));
        std::vector<Plugin> out;
        std::error_code ignored;
        for (const auto& entry : fs::directory_iterator(fs::path(program).parent_path().parent_path() / "plugins", ignored)) {
            if (entry.path().extension() != ".dll") {
                continue;
            }
            const HMODULE library = ::LoadLibraryW(entry.path().c_str());
            const FARPROC point = library != nullptr ? ::GetProcAddress(library, "shapePoint") : nullptr;
            if (point != nullptr) {
                out.push_back({entry.path().stem().wstring(), reinterpret_cast<PointFunction>(point)});
            }
        }
        std::sort(out.begin(), out.end(), [](const Plugin& a, const Plugin& b) { return a.name < b.name; });
        return out;
    }();
    return found;
}

}  // namespace

int shapeCount() {
    return static_cast<int>(plugins().size());
}

const wchar_t* shapeName(int shape) {
    return plugins().at(static_cast<std::size_t>(shape)).name.c_str();
}

void shapePointAt(int shape, int index, int count, double* x, double* y) {
    plugins().at(static_cast<std::size_t>(shape)).point(index, count, x, y);
}

int shapeInFile(const wchar_t* file) {
    std::wifstream in(file);
    std::wstring name;
    std::getline(in, name);
    for (int i = 0; i < shapeCount(); ++i) {
        if (name == shapeName(i)) {
            return i;
        }
    }
    return -1;
}
