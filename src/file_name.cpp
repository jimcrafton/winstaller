#include "winstaller/file_name.h"

#include <cstddef>
#include <map>
#include <set>
#include <string_view>

namespace winstaller {

namespace {

bool isPlain(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
}

// At most `limit` characters that are safe in a short name, in upper case.
std::string shortened(std::string_view text, std::size_t limit) {
    std::string out;
    for (const char c : text) {
        if (out.size() == limit) {
            break;
        }
        if (isPlain(c)) {
            out += (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
        }
    }
    return out;
}

bool allPlain(std::string_view text) {
    for (const char c : text) {
        if (!isPlain(c)) {
            return false;
        }
    }
    return true;
}

struct NameParts {
    std::string_view base;
    std::string_view extension;   // without the dot
    bool isShort = false;         // a valid 8.3 name as it is
};

NameParts split(std::string_view name) {
    const std::size_t dot = name.rfind('.');
    const bool hasExtension = dot != std::string_view::npos;
    NameParts parts;
    parts.base = name.substr(0, dot);
    parts.extension = hasExtension ? name.substr(dot + 1) : std::string_view{};
    parts.isShort = !parts.base.empty() && parts.base.size() <= 8 && allPlain(parts.base) &&
                    parts.extension.size() <= 3 && allPlain(parts.extension) &&
                    (!hasExtension || !parts.extension.empty());
    return parts;
}

}  // namespace

std::vector<std::string> msiFileNames(const std::vector<std::string>& longNames) {
    std::set<std::string> used;   // upper case
    for (const std::string& name : longNames) {
        const NameParts parts = split(name);
        if (parts.isShort) {
            used.insert(shortened(parts.base, 8) + "." + shortened(parts.extension, 3));
        }
    }

    std::map<std::string, std::size_t> lastNumber;   // so that many similar names don't retry from 1
    std::vector<std::string> out;
    for (const std::string& name : longNames) {
        const NameParts parts = split(name);
        if (parts.isShort) {
            out.push_back(name);
            continue;
        }
        const std::string extension = shortened(parts.extension, 3);
        std::size_t& number = lastNumber[shortened(parts.base, 6) + "." + extension];
        std::string base;
        do {
            ++number;
            const std::string suffix = "~" + std::to_string(number);
            base = shortened(parts.base, 8 - suffix.size());
            if (base.empty()) {
                base = "_";
            }
            base += suffix;
        } while (!used.insert(base + "." + extension).second);
        out.push_back(base + (extension.empty() ? "" : "." + extension) + "|" + name);
    }
    return out;
}

}  // namespace winstaller
