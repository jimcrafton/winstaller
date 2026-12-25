#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "database.h"

namespace winstaller {

// An existing MSI file, opened for reading only; owned by the function that looks at it.
class DatabaseReader {
public:
    // Throws std::runtime_error; use msiProblem() first for a file the user named.
    explicit DatabaseReader(const std::filesystem::path& file);

    MSIHANDLE get() const { return handle_.get(); }
    bool hasTable(const std::string& name) const;
    // Every row as text in UTF-8, with numbers in decimal and null as "". No rows if the table doesn't exist.
    std::vector<std::vector<std::string>> rows(const std::string& table, const std::vector<std::string>& columns) const;
    // A text from the summary information; `property` is one of the PID_ constants.
    std::string summaryText(unsigned property) const;

private:
    MsiHandle handle_;
};

// Reads tables of any open database, such as one that is being checked.
std::vector<std::vector<std::string>> databaseRows(MSIHANDLE database, const std::string& table,
                                                   const std::vector<std::string>& columns);

// Why the user's file can't be read as an MSI, or "" if it can.
std::string msiProblem(const std::filesystem::path& file);

}  // namespace winstaller
