#pragma once

#include <filesystem>
#include <string>

#include "winstaller/guid.h"

namespace winstaller {

struct ArchitectureResult {
    Architecture architecture = Architecture::X64;
    std::string error;   // empty on success; otherwise a message for the author of the config

    bool ok() const { return error.empty(); }
};

// The CPU an .exe or .dll was built for, from its PE header.
ArchitectureResult executableArchitecture(const std::filesystem::path& file);

}  // namespace winstaller
