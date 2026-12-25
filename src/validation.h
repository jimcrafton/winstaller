#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

#include "winstaller/package_contents.h"
#include "winstaller/report.h"

namespace winstaller {

struct ValidationResult {
    std::size_t checks = 0;               // how many ran
    std::vector<Diagnostic> problems;     // without `file`
    std::string error;                    // why the checks can't run at all, or ""
};

// Finds Microsoft's file with the standard checks (ICE), darice.cub: installed with Orca, or packed inside the Windows
// SDK's installer for it, which is unpacked into `workFolder`. Empty if there is none.
std::filesystem::path findStandardChecks(const std::filesystem::path& workFolder);

// Runs every check on a copy of the MSI in `workFolder`. Installs nothing and doesn't change `msi`.
ValidationResult validatePackage(const std::filesystem::path& msi, const std::filesystem::path& checks,
                                 const std::filesystem::path& workFolder);

}  // namespace winstaller
