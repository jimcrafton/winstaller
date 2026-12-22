#pragma once

#include <windows.h>

#include <msi.h>

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "winstaller/msi_tables.h"

namespace winstaller {

// Owns one MSIHANDLE and closes it.
class MsiHandle {
public:
    MsiHandle() = default;
    explicit MsiHandle(MSIHANDLE handle) : handle_(handle) {}
    ~MsiHandle() { reset(); }

    MsiHandle(MsiHandle&& other) noexcept : handle_(other.handle_) { other.handle_ = 0; }
    MsiHandle& operator=(MsiHandle&& other) noexcept;
    MsiHandle(const MsiHandle&) = delete;
    MsiHandle& operator=(const MsiHandle&) = delete;

    MSIHANDLE get() const { return handle_; }
    MSIHANDLE* receive();   // for functions that return a handle through a pointer
    void reset();

private:
    MSIHANDLE handle_ = 0;
};

// Throws std::runtime_error with the function's name, the code and Windows Installer's own details.
void checkMsi(UINT result, const char* function, std::string_view context = {});

// A cell: null, text in UTF-8, a number, or a file whose contents go into a binary column.
using Value = std::variant<std::monostate, std::string, int, std::filesystem::path>;

struct SummaryInformation {
    std::string title;
    std::string subject;
    std::string author;
    std::string platformAndLanguage;   // "x64;1033"
    std::string packageCode;
    int installerVersion = 0;          // 500 = Windows Installer 5.0
    int sourceFlags = 0;               // the "Word Count" property
};

// A new MSI file, owned by whoever writes a package. Nothing reaches the disk for good without commit().
class Database {
public:
    // `workFolder` must exist and is used for a temporary file.
    Database(const std::filesystem::path& file, const std::filesystem::path& workFolder);

    // Creates the tables and describes them in _Validation, which is created too.
    void createTables(const std::vector<const Table*>& newTables);
    // One value per column, in the table's order; missing ones at the end are null.
    void insert(const Table& table, const std::vector<Value>& values);
    void insertStream(std::string_view name, const std::filesystem::path& contents);
    void setSummaryInformation(const SummaryInformation& information);
    void commit();

private:
    void execute(const std::string& sql, MSIHANDLE parameters = 0);

    MsiHandle handle_;
    std::map<std::string, MsiHandle> inserts_;   // one prepared INSERT per table; parsing it is the slow part
};

}  // namespace winstaller
