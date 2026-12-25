#pragma once

#include <filesystem>

#include "winstaller/package_contents.h"

namespace winstaller {

// Reads any MSI, also one that another tool made; tables winstaller doesn't write are left out. Throws
// std::runtime_error; use msiProblem() first for a file the user named.
PackageContents readPackage(const std::filesystem::path& msi);

}  // namespace winstaller
