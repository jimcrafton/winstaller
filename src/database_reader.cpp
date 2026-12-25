#include "database_reader.h"

#include <msiquery.h>

#include <stdexcept>
#include <system_error>

#include "winstaller/text.h"

namespace winstaller {

namespace {

std::string recordText(MSIHANDLE record, UINT field) {
    DWORD length = 0;
    wchar_t empty[1] = L"";
    const UINT result = ::MsiRecordGetStringW(record, field, empty, &length);
    if (result == ERROR_SUCCESS) {
        return {};
    }
    if (result != ERROR_MORE_DATA) {
        checkMsi(result, "MsiRecordGetStringW");
    }
    ++length;   // the terminating null
    std::wstring text(length, L'\0');
    checkMsi(::MsiRecordGetStringW(record, field, text.data(), &length), "MsiRecordGetStringW");
    text.resize(length);
    return toUtf8(text);
}

}  // namespace

DatabaseReader::DatabaseReader(const std::filesystem::path& file) {
    checkMsi(::MsiOpenDatabaseW(file.c_str(), MSIDBOPEN_READONLY, handle_.receive()), "MsiOpenDatabaseW",
             file.u8string());
}

bool DatabaseReader::hasTable(const std::string& name) const {
    return ::MsiDatabaseIsTablePersistentW(handle_.get(), toWide(name).c_str()) == MSICONDITION_TRUE;
}

std::vector<std::vector<std::string>> databaseRows(MSIHANDLE database, const std::string& table,
                                                   const std::vector<std::string>& columns) {
    std::string list;
    for (const std::string& column : columns) {
        list += (list.empty() ? "`" : ", `") + column + "`";
    }
    const std::string sql = "SELECT " + list + " FROM `" + table + "`";
    MsiHandle view;
    checkMsi(::MsiDatabaseOpenViewW(database, toWide(sql).c_str(), view.receive()), "MsiDatabaseOpenViewW", sql);
    checkMsi(::MsiViewExecute(view.get(), 0), "MsiViewExecute", sql);
    std::vector<std::vector<std::string>> out;
    while (true) {
        MsiHandle record;
        const UINT result = ::MsiViewFetch(view.get(), record.receive());
        if (result == ERROR_NO_MORE_ITEMS) {
            return out;
        }
        checkMsi(result, "MsiViewFetch", sql);
        std::vector<std::string> row;
        for (std::size_t i = 0; i < columns.size(); ++i) {
            row.push_back(recordText(record.get(), static_cast<UINT>(i + 1)));
        }
        out.push_back(std::move(row));
    }
}

std::vector<std::vector<std::string>> DatabaseReader::rows(const std::string& table,
                                                           const std::vector<std::string>& columns) const {
    if (!hasTable(table)) {
        return {};
    }
    return databaseRows(handle_.get(), table, columns);
}

std::string DatabaseReader::summaryText(unsigned property) const {
    MsiHandle summary;
    checkMsi(::MsiGetSummaryInformationW(handle_.get(), nullptr, 0, summary.receive()), "MsiGetSummaryInformationW");
    UINT type = 0;
    INT number = 0;
    FILETIME time{};
    DWORD length = 0;
    wchar_t empty[1] = L"";
    const UINT result =
        ::MsiSummaryInfoGetPropertyW(summary.get(), property, &type, &number, &time, empty, &length);
    if (result == ERROR_SUCCESS) {
        return {};
    }
    if (result != ERROR_MORE_DATA) {
        checkMsi(result, "MsiSummaryInfoGetPropertyW");
    }
    ++length;
    std::wstring text(length, L'\0');
    checkMsi(::MsiSummaryInfoGetPropertyW(summary.get(), property, &type, &number, &time, text.data(), &length),
             "MsiSummaryInfoGetPropertyW");
    text.resize(length);
    return toUtf8(text);
}

std::string msiProblem(const std::filesystem::path& file) {
    const std::string name = "\"" + file.u8string() + "\"";
    std::error_code ignored;
    if (!std::filesystem::is_regular_file(file, ignored)) {
        return "the file " + name + " doesn't exist; check the path";
    }
    MsiHandle handle;
    const UINT result = ::MsiOpenDatabaseW(file.c_str(), MSIDBOPEN_READONLY, handle.receive());
    if (result != ERROR_SUCCESS) {
        return name + " can't be opened as an MSI (code " + std::to_string(result) +
               "); check that it is one and that no other program is writing it";
    }
    if (::MsiDatabaseIsTablePersistentW(handle.get(), L"Property") != MSICONDITION_TRUE) {
        return name + " is not an MSI package: it has no Property table";
    }
    return {};
}

}  // namespace winstaller
