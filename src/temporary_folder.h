#pragma once

#include <filesystem>

#include "winstaller/guid.h"

namespace winstaller {

// For product and package codes, which must differ in every build, and for names nobody else uses.
Guid randomGuid();

// A new folder in the user's temp folder, deleted with everything in it. Owned by whoever needs the space.
class TemporaryFolder {
public:
    TemporaryFolder();
    ~TemporaryFolder();
    TemporaryFolder(const TemporaryFolder&) = delete;
    TemporaryFolder& operator=(const TemporaryFolder&) = delete;

    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

}  // namespace winstaller
