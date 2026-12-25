#include "temporary_folder.h"

#include <windows.h>

#include <objbase.h>

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <system_error>

namespace winstaller {

Guid randomGuid() {
    GUID id{};
    const HRESULT result = ::CoCreateGuid(&id);
    if (FAILED(result)) {
        throw std::runtime_error("CoCreateGuid failed with code " + std::to_string(result));
    }
    Guid out;
    for (std::size_t i = 0; i < 4; ++i) {
        out.bytes[i] = static_cast<std::uint8_t>(id.Data1 >> (24 - 8 * i));
    }
    for (std::size_t i = 0; i < 2; ++i) {
        out.bytes[4 + i] = static_cast<std::uint8_t>(id.Data2 >> (8 - 8 * i));
        out.bytes[6 + i] = static_cast<std::uint8_t>(id.Data3 >> (8 - 8 * i));
    }
    for (std::size_t i = 0; i < 8; ++i) {
        out.bytes[8 + i] = id.Data4[i];
    }
    return out;
}

TemporaryFolder::TemporaryFolder()
    : path_(std::filesystem::temp_directory_path() / ("winstaller-" + randomGuid().toString())) {
    std::filesystem::create_directory(path_);
}

TemporaryFolder::~TemporaryFolder() {
    std::error_code ignored;
    std::filesystem::remove_all(path_, ignored);
}

}  // namespace winstaller
