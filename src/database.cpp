#include "database.h"

#include <msidefs.h>
#include <msiquery.h>
#include <wtypes.h>

#include <cstddef>
#include <cstdlib>
#include <fstream>
#include <stdexcept>

#include "winstaller/text.h"

namespace winstaller {

namespace {

// Null when there is no more to say about the last error.
std::string lastErrorDetails() {
    const MsiHandle record(::MsiGetLastErrorRecord());
    if (record.get() == 0) {
        return {};
    }
    DWORD length = 0;
    wchar_t empty[1] = L"";
    if (::MsiFormatRecordW(0, record.get(), empty, &length) != ERROR_MORE_DATA) {
        return {};
    }
    ++length;   // the terminating null
    std::wstring details(length, L'\0');
    if (::MsiFormatRecordW(0, record.get(), details.data(), &length) != ERROR_SUCCESS) {
        return {};
    }
    details.resize(length);
    return toUtf8(details);
}

bool isNullable(const Column& column) {
    return column.type[0] >= 'A' && column.type[0] <= 'Z';
}

std::string sqlType(const Column& column) {
    const int size = std::atoi(column.type + 1);
    std::string out;
    switch (column.type[0]) {
        case 's': case 'S': case 'l': case 'L':
            out = size == 0 ? "LONGCHAR" : "CHAR(" + std::to_string(size) + ")";
            break;
        case 'i': case 'I':
            out = size == 2 ? "SHORT" : "LONG";
            break;
        case 'v': case 'V':
            out = "OBJECT";
            break;
        default:
            throw std::runtime_error("sqlType: unknown column type " + std::string(column.type));
    }
    if (!isNullable(column)) {
        out += " NOT NULL";
    }
    if (column.type[0] == 'l' || column.type[0] == 'L') {
        out += " LOCALIZABLE";
    }
    return out;
}

std::string createStatement(const Table& table) {
    std::string columns;
    std::string keys;
    for (const Column& column : table.columns) {
        const std::string name = "`" + std::string(column.name) + "`";
        if (!columns.empty()) {
            columns += ", ";
        }
        columns += name + " " + sqlType(column);
        if (column.key) {
            if (!keys.empty()) {
                keys += ", ";
            }
            keys += name;
        }
    }
    return "CREATE TABLE `" + std::string(table.name) + "` (" + columns + " PRIMARY KEY " + keys + ")";
}

Value textOrNull(const char* text) {
    return text == nullptr ? Value{} : Value{std::string(text)};
}

Value numberOrNull(const char* text) {
    return text == nullptr ? Value{} : Value{std::atoi(text)};
}

}  // namespace

MsiHandle& MsiHandle::operator=(MsiHandle&& other) noexcept {
    if (this != &other) {
        reset();
        handle_ = other.handle_;
        other.handle_ = 0;
    }
    return *this;
}

MSIHANDLE* MsiHandle::receive() {
    reset();
    return &handle_;
}

void MsiHandle::reset() {
    if (handle_ != 0) {
        ::MsiCloseHandle(handle_);
        handle_ = 0;
    }
}

void checkMsi(UINT result, const char* function, std::string_view context) {
    if (result == ERROR_SUCCESS) {
        return;
    }
    std::string message = std::string(function) + " failed with code " + std::to_string(result);
    const std::string details = lastErrorDetails();
    if (!details.empty()) {
        message += " (" + details + ")";
    }
    if (!context.empty()) {
        message += ": " + std::string(context);
    }
    throw std::runtime_error(message);
}

Database::Database(const std::filesystem::path& file, const std::filesystem::path& workFolder) {
    checkMsi(::MsiOpenDatabaseW(file.c_str(), MSIDBOPEN_CREATE, handle_.receive()), "MsiOpenDatabaseW",
             file.u8string());

    // A new database has no code page and silently damages names outside ASCII. Importing this special
    // table is the only way to set one.
    const std::filesystem::path codePage = workFolder / "codepage.idt";
    std::ofstream out(codePage, std::ios::binary);
    out << "\r\n\r\n" << CP_UTF8 << "\t_ForceCodepage\r\n";
    out.close();
    if (!out) {
        throw std::runtime_error("Database::Database: cannot write " + codePage.u8string());
    }
    checkMsi(::MsiDatabaseImportW(handle_.get(), workFolder.c_str(), codePage.filename().c_str()),
             "MsiDatabaseImportW", codePage.u8string());
}

void Database::execute(const std::string& sql, MSIHANDLE parameters) {
    MsiHandle view;
    checkMsi(::MsiDatabaseOpenViewW(handle_.get(), toWide(sql).c_str(), view.receive()), "MsiDatabaseOpenViewW", sql);
    checkMsi(::MsiViewExecute(view.get(), parameters), "MsiViewExecute", sql);
    checkMsi(::MsiViewClose(view.get()), "MsiViewClose", sql);
}

void Database::createTables(const std::vector<const Table*>& newTables) {
    std::vector<const Table*> all{&tables::kValidation};
    all.insert(all.end(), newTables.begin(), newTables.end());
    for (const Table* table : all) {
        execute(createStatement(*table));
    }
    for (const Table* table : all) {
        for (const Column& column : table->columns) {
            insert(tables::kValidation, {
                std::string(table->name),
                std::string(column.name),
                std::string(isNullable(column) ? "Y" : "N"),
                numberOrNull(column.minValue),
                numberOrNull(column.maxValue),
                textOrNull(column.keyTable),
                column.keyTable == nullptr ? Value{} : Value{1},
                textOrNull(column.category),
                textOrNull(column.set),
            });
        }
    }
}

void Database::insert(const Table& table, const std::vector<Value>& values) {
    if (values.size() > table.columns.size()) {
        throw std::runtime_error("Database::insert: too many values for table " + std::string(table.name));
    }
    MsiHandle& view = inserts_[table.name];
    if (view.get() == 0) {
        std::string columns;
        std::string markers;
        for (const Column& column : table.columns) {
            const char* const separator = columns.empty() ? "" : ", ";
            columns += std::string(separator) + "`" + column.name + "`";
            markers += std::string(separator) + "?";
        }
        const std::string sql =
            "INSERT INTO `" + std::string(table.name) + "` (" + columns + ") VALUES (" + markers + ")";
        checkMsi(::MsiDatabaseOpenViewW(handle_.get(), toWide(sql).c_str(), view.receive()), "MsiDatabaseOpenViewW",
                 sql);
    }
    const MsiHandle record(::MsiCreateRecord(static_cast<UINT>(table.columns.size())));
    if (record.get() == 0) {
        throw std::runtime_error("MsiCreateRecord failed");
    }
    for (std::size_t i = 0; i < table.columns.size(); ++i) {
        // Fields that are never set stay null.
        const UINT field = static_cast<UINT>(i + 1);
        if (i >= values.size()) {
            continue;
        }
        if (const std::string* text = std::get_if<std::string>(&values[i])) {
            checkMsi(::MsiRecordSetStringW(record.get(), field, toWide(*text).c_str()), "MsiRecordSetStringW", *text);
        } else if (const int* number = std::get_if<int>(&values[i])) {
            checkMsi(::MsiRecordSetInteger(record.get(), field, *number), "MsiRecordSetInteger", table.name);
        } else if (const auto* contents = std::get_if<std::filesystem::path>(&values[i])) {
            checkMsi(::MsiRecordSetStreamW(record.get(), field, contents->c_str()), "MsiRecordSetStreamW",
                     contents->u8string());
        }
    }
    checkMsi(::MsiViewExecute(view.get(), record.get()), "MsiViewExecute", "INSERT INTO " + std::string(table.name));
    checkMsi(::MsiViewClose(view.get()), "MsiViewClose", table.name);
}

void Database::insertStream(std::string_view name, const std::filesystem::path& contents) {
    const MsiHandle record(::MsiCreateRecord(2));
    if (record.get() == 0) {
        throw std::runtime_error("MsiCreateRecord failed");
    }
    checkMsi(::MsiRecordSetStringW(record.get(), 1, toWide(name).c_str()), "MsiRecordSetStringW", name);
    checkMsi(::MsiRecordSetStreamW(record.get(), 2, contents.c_str()), "MsiRecordSetStreamW", contents.u8string());
    execute("INSERT INTO `_Streams` (`Name`, `Data`) VALUES (?, ?)", record.get());
}

void Database::setSummaryInformation(const SummaryInformation& information) {
    constexpr UINT kPropertyCount = 11;
    MsiHandle summary;
    checkMsi(::MsiGetSummaryInformationW(handle_.get(), nullptr, kPropertyCount, summary.receive()),
             "MsiGetSummaryInformationW");

    const auto setText = [&](UINT property, const std::string& text) {
        checkMsi(::MsiSummaryInfoSetPropertyW(summary.get(), property, VT_LPSTR, 0, nullptr, toWide(text).c_str()),
                 "MsiSummaryInfoSetPropertyW", text);
    };
    const auto setNumber = [&](UINT property, UINT type, int number) {
        checkMsi(::MsiSummaryInfoSetPropertyW(summary.get(), property, type, number, nullptr, nullptr),
                 "MsiSummaryInfoSetPropertyW", "property " + std::to_string(property));
    };

    // Not UTF-8 like the tables: Windows Installer then reads every text here back as empty, the package code
    // too. Other letters are only lost in the MSI file's Properties window.
    setNumber(PID_CODEPAGE, VT_I2, 1252);
    setText(PID_TITLE, information.title);
    setText(PID_SUBJECT, information.subject);
    setText(PID_AUTHOR, information.author);
    setText(PID_TEMPLATE, information.platformAndLanguage);
    setText(PID_REVNUMBER, information.packageCode);
    setNumber(PID_PAGECOUNT, VT_I4, information.installerVersion);
    setNumber(PID_WORDCOUNT, VT_I4, information.sourceFlags);
    setText(PID_APPNAME, "winstaller");
    setNumber(PID_SECURITY, VT_I4, 2);   // read-only recommended

    FILETIME now{};
    ::GetSystemTimeAsFileTime(&now);
    checkMsi(::MsiSummaryInfoSetPropertyW(summary.get(), PID_CREATE_DTM, VT_FILETIME, 0, &now, nullptr),
             "MsiSummaryInfoSetPropertyW", "creation time");
    checkMsi(::MsiSummaryInfoPersist(summary.get()), "MsiSummaryInfoPersist");
}

void Database::commit() {
    inserts_.clear();
    checkMsi(::MsiDatabaseCommit(handle_.get()), "MsiDatabaseCommit");
}

}  // namespace winstaller
