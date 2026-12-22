#pragma once

#include <filesystem>

#include "winstaller/package_model.h"

namespace winstaller {

class Database;

// Turns one PackageModel into an MSI file; owned by the caller for the length of one build.
class PackageWriter {
public:
    explicit PackageWriter(const PackageModel& model) : model_(model) {}

    // Replaces `msi` only once the new file is complete. Throws std::runtime_error.
    void write(const std::filesystem::path& msi) const;

private:
    void writeProperties(Database& database) const;
    void writeDirectories(Database& database) const;
    void writeComponents(Database& database) const;
    void writeFiles(Database& database, const std::filesystem::path& workFolder) const;
    void writeSettings(Database& database) const;
    void writeUpgrade(Database& database) const;
    void writeSequences(Database& database) const;
    void writeSummary(Database& database) const;

    const PackageModel& model_;
};

}  // namespace winstaller
