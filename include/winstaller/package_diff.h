#pragma once

// Finds out, before a release, what would go wrong when it is installed over the previous one.

#include <string>
#include <vector>

#include "winstaller/package_contents.h"
#include "winstaller/report.h"

namespace winstaller {

struct PackageDiff {
    std::vector<Diagnostic> problems;
    std::vector<std::string> added;      // files, relative to the install folder
    std::vector<std::string> removed;
    std::vector<std::string> changed;

    std::string toText() const;
    JsonObject toJson() const;
};

// Both must be made by winstaller: the rules depend on how it upgrades (docs/plan.md, Upgrades).
PackageDiff comparePackages(const PackageContents& before, const PackageContents& after);

}  // namespace winstaller
