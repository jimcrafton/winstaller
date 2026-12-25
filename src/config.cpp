#include "winstaller/config.h"

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

#include <lex/json5_parser.h>

#include "winstaller/text.h"

namespace winstaller {

namespace {

using lex::json5::ASTNode;
using lex::json5::ASTNodePtr;
using lex::json5::ASTNodeType;
using lex::json5::PrimitiveKind;
using Names = std::vector<std::string>;

const Names kKeys{"id", "name", "version", "publisher", "source", "exclude", "scope", "icon", "shortcuts",
                  "fileTypes", "path", "registry", "$schema"};
const Names kPlannedKeys{"shell", "com", "services"};

bool contains(const Names& names, const std::string& name) {
    return std::find(names.begin(), names.end(), name) != names.end();
}

std::string lowerCase(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

std::string inQuotes(const std::string& text) {
    return "\"" + text + "\"";
}

// How many single-letter changes turn one word into the other.
std::size_t editDistance(const std::string& a, const std::string& b) {
    std::vector<std::size_t> row(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) {
        row[j] = j;
    }
    for (std::size_t i = 1; i <= a.size(); ++i) {
        std::size_t diagonal = row[0];
        row[0] = i;
        for (std::size_t j = 1; j <= b.size(); ++j) {
            std::size_t best = diagonal + (a[i - 1] == b[j - 1] ? 0 : 1);
            if (row[j] + 1 < best) {
                best = row[j] + 1;
            }
            if (row[j - 1] + 1 < best) {
                best = row[j - 1] + 1;
            }
            diagonal = row[j];
            row[j] = best;
        }
    }
    return row[b.size()];
}

// The known name closest to a misspelled one, or "" if none is close.
std::string suggestion(const std::string& name, const Names& known) {
    std::string best;
    std::size_t bestDistance = 3;
    for (const std::string& candidate : known) {
        const std::size_t distance = editDistance(lowerCase(name), lowerCase(candidate));
        if (distance < bestDistance && distance < candidate.size()) {
            best = candidate;
            bestDistance = distance;
        }
    }
    return best;
}

std::string joined(const Names& names) {
    std::string out;
    for (const std::string& name : names) {
        out += (out.empty() ? "" : ", ") + name;
    }
    return out;
}

// Why the text can't be one name in a Windows path, or "" if it can.
std::string fileNameProblem(const std::string& name) {
    static const std::string kForbidden = "\\/:*?\"<>|";
    static const Names kDevices{"con", "prn", "aux", "nul", "com1", "com2", "com3", "com4", "com5", "com6", "com7",
                                "com8", "com9", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8",
                                "lpt9"};
    if (name.empty()) {
        return "must not be empty";
    }
    for (const char c : name) {
        if (static_cast<unsigned char>(c) < 0x20 || kForbidden.find(c) != std::string::npos) {
            return "can't contain any of \\ / : * ? \" < > | because Windows doesn't allow them in a file name";
        }
    }
    if (name.back() == '.' || name.back() == ' ' || name.front() == ' ') {
        return "can't start with a space, or end with a space or a dot";
    }
    if (contains(kDevices, lowerCase(name.substr(0, name.find('.'))))) {
        return "is a name Windows reserves for a device";
    }
    return {};
}

std::vector<std::string> splitPath(const std::string& path) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (true) {
        const std::size_t slash = path.find('/', start);
        parts.push_back(path.substr(start, slash == std::string::npos ? slash : slash - start));
        if (slash == std::string::npos) {
            return parts;
        }
        start = slash + 1;
    }
}

// Turns one syntax tree into a Config and collects what is wrong; owned by parseConfig for one call.
class ConfigReader {
public:
    ConfigReader(std::wstring_view source, std::string file) : source_(source), file_(std::move(file)) {}

    ConfigResult read(const lex::json5::ParseResult& parsed, const std::optional<ProductVersion>& version);

private:
    // An object's values by key. Unknown and repeated keys have been reported.
    using Fields = std::map<std::string, const ASTNode*>;

    Position positionAt(std::size_t offset) const;
    Position positionOf(const ASTNode& node) const { return positionAt(node.startOffset); }
    void error(Position at, std::string message);

    std::optional<Fields> fields(const ASTNode& object, const std::string& what, const Names& known);
    std::optional<Text> text(const ASTNode& node, const std::string& what);
    // Null, with an error for the object, if the key is missing.
    std::optional<Text> requiredText(const ASTNode& object, const Fields& values, const std::string& key,
                                     const std::string& what);
    std::vector<const ASTNode*> items(const Fields& values, const std::string& key);
    std::optional<Text> shippedPath(std::optional<Text> path, const std::string& what);

    void readIdentity(const ASTNode& root, const Fields& values, const std::optional<ProductVersion>& version);
    void readScope(const Fields& values);
    void readFiles(const ASTNode& root, const Fields& values);
    void readShortcuts(const Fields& values);
    void readFileTypes(const Fields& values);
    void readPath(const Fields& values);
    void readRegistry(const Fields& values);

    std::wstring_view source_;
    std::string file_;
    ConfigResult result_;
};

Position ConfigReader::positionAt(std::size_t offset) const {
    Position at;
    for (std::size_t i = 0; i < offset && i < source_.size(); ++i) {
        const wchar_t c = source_[i];
        const bool pairFollows = c == L'\r' && i + 1 < source_.size() && source_[i + 1] == L'\n';
        if ((c == L'\n' || c == L'\r' || c == 0x2028 || c == 0x2029) && !pairFollows) {
            ++at.line;
            at.column = 1;
        } else {
            ++at.column;
        }
    }
    return at;
}

void ConfigReader::error(Position at, std::string message) {
    result_.errors.push_back({file_, at, std::move(message)});
}

std::optional<ConfigReader::Fields> ConfigReader::fields(const ASTNode& object, const std::string& what,
                                                         const Names& known) {
    if (object.type != ASTNodeType::Object) {
        error(positionOf(object), what + " must be an object: { ... }");
        return std::nullopt;
    }
    Fields out;
    for (const ASTNodePtr& child : object.children()) {
        if (child->isComment()) {
            continue;
        }
        const ASTNode* value = child->valueNode();
        if (value == nullptr) {
            throw std::runtime_error("ConfigReader::fields: a property without a value in a valid document");
        }
        const std::string key = toUtf8(child->key);
        if (!contains(known, key)) {
            if (&known == &kKeys && contains(kPlannedKeys, key)) {
                error(positionOf(*child), inQuotes(key) + " is not supported yet; remove it");
                continue;
            }
            const std::string close = suggestion(key, known);
            error(positionOf(*child), "unknown key " + inQuotes(key) + " in " + what + "; " +
                                          (close.empty() ? "use one of: " + joined(known)
                                                         : "did you mean " + inQuotes(close) + "?"));
            continue;
        }
        if (!out.emplace(key, value).second) {
            error(positionOf(*child), inQuotes(key) + " is given twice; remove one");
        }
    }
    return out;
}

std::optional<Text> ConfigReader::text(const ASTNode& node, const std::string& what) {
    if (node.type != ASTNodeType::Primitive || node.primitive != PrimitiveKind::String) {
        error(positionOf(node), what + " must be text in quotes");
        return std::nullopt;
    }
    Text out{toUtf8(lex::json5::decodeString(node.text())), positionOf(node)};
    // Windows Installer and the registry end a text at the first null.
    if (out.value.find('\0') != std::string::npos) {
        error(out.at, what + " can't contain a null character (\\0)");
        return std::nullopt;
    }
    return out;
}

std::optional<Text> ConfigReader::requiredText(const ASTNode& object, const Fields& values, const std::string& key,
                                               const std::string& what) {
    const auto found = values.find(key);
    if (found == values.end()) {
        error(positionOf(object), what + " needs " + inQuotes(key));
        return std::nullopt;
    }
    std::optional<Text> out = text(*found->second, inQuotes(key));
    if (out && out->value.empty()) {
        error(out->at, inQuotes(key) + " must not be empty");
        return std::nullopt;
    }
    return out;
}

std::vector<const ASTNode*> ConfigReader::items(const Fields& values, const std::string& key) {
    const auto found = values.find(key);
    if (found == values.end()) {
        return {};
    }
    if (found->second->type != ASTNodeType::Array) {
        error(positionOf(*found->second), inQuotes(key) + " must be a list: [ ... ]");
        return {};
    }
    std::vector<const ASTNode*> out;
    for (const ASTNodePtr& child : found->second->children()) {
        if (!child->isComment()) {
            out.push_back(child.get());
        }
    }
    return out;
}

// Checks a path inside the source folder and writes it with '/' between the names.
std::optional<Text> ConfigReader::shippedPath(std::optional<Text> path, const std::string& what) {
    if (!path) {
        return std::nullopt;
    }
    std::replace(path->value.begin(), path->value.end(), '\\', '/');
    for (const std::string& part : splitPath(path->value)) {
        if (part.empty() || part == "." || part == ".." || !fileNameProblem(part).empty()) {
            error(path->at, what + " must be a path inside the source folder, like \"bin/app.exe\"; got " +
                                inQuotes(path->value));
            return std::nullopt;
        }
    }
    return path;
}

void ConfigReader::readIdentity(const ASTNode& root, const Fields& values,
                                const std::optional<ProductVersion>& version) {
    if (const std::optional<Text> id = requiredText(root, values, "id", "the config")) {
        bool valid = id->value.size() <= 100;
        bool nameStarts = true;   // every name between dots has to start with a letter or digit
        for (const char c : id->value) {
            const bool letterOrDigit = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
            valid = valid && (letterOrDigit || (!nameStarts && (c == '.' || c == '-' || c == '_')));
            nameStarts = c == '.';
        }
        if (valid && !nameStarts) {
            result_.config.id = *id;
        } else {
            error(id->at, "\"id\" must look like \"com.example.app\": letters, digits, '-' and '_' in names separated "
                          "by dots, at most 100 characters");
        }
    }
    if (const std::optional<Text> name = requiredText(root, values, "name", "the config")) {
        const std::string problem = fileNameProblem(name->value);
        if (!problem.empty()) {
            error(name->at, "\"name\" is also the install folder's name, so it " + problem);
        } else {
            result_.config.name = *name;
        }
    }
    if (const std::optional<Text> publisher = requiredText(root, values, "publisher", "the config")) {
        result_.config.publisher = *publisher;
    }

    if (version && values.count("version") == 0) {
        result_.config.version = *version;
    } else if (const std::optional<Text> written = requiredText(root, values, "version", "the config")) {
        const ProductVersionResult parsed = parseProductVersion(written->value);
        if (version) {
            result_.config.version = *version;   // replaces whatever the file says
        } else if (parsed.ok()) {
            result_.config.version = parsed.version;
        } else {
            error(written->at, parsed.error);
        }
    }
}

void ConfigReader::readScope(const Fields& values) {
    const auto found = values.find("scope");
    if (found == values.end()) {
        return;
    }
    if (const std::optional<Text> scope = text(*found->second, "\"scope\"")) {
        if (scope->value == "user") {
            result_.config.scope = Scope::User;
        } else if (scope->value == "machine") {
            result_.config.scope = Scope::Machine;
        } else {
            error(scope->at, "\"scope\" must be \"user\" or \"machine\"; got " + inQuotes(scope->value));
        }
    }
}

void ConfigReader::readFiles(const ASTNode& root, const Fields& values) {
    if (const std::optional<Text> source = requiredText(root, values, "source", "the config")) {
        result_.config.source = *source;
    }
    for (const ASTNode* item : items(values, "exclude")) {
        if (std::optional<Text> pattern = text(*item, "an entry in \"exclude\"")) {
            if (pattern->value.empty()) {
                error(pattern->at, "an entry in \"exclude\" must not be empty");
                continue;
            }
            std::replace(pattern->value.begin(), pattern->value.end(), '\\', '/');
            result_.config.exclude.push_back(*pattern);
        }
    }
    if (values.count("icon") != 0) {
        result_.config.icon = requiredText(root, values, "icon", "the config");
        if (result_.config.icon) {
            const std::string name = lowerCase(result_.config.icon->value);
            if (name.size() < 5 || name.compare(name.size() - 4, 4, ".ico") != 0) {
                error(result_.config.icon->at, "\"icon\" must be an .ico file");
            }
        }
    }
}

void ConfigReader::readShortcuts(const Fields& values) {
    static const Names kKnown{"name", "target", "in"};
    std::set<std::string> seen;
    for (const ASTNode* item : items(values, "shortcuts")) {
        const std::optional<Fields> entry = fields(*item, "a shortcut", kKnown);
        if (!entry) {
            continue;
        }
        const std::optional<Text> name = requiredText(*item, *entry, "name", "a shortcut");
        const std::optional<Text> target =
            shippedPath(requiredText(*item, *entry, "target", "a shortcut"), "\"target\"");
        const auto in = entry->find("in");
        if (in != entry->end()) {
            const std::optional<Text> folder = text(*in->second, "\"in\"");
            if (folder && folder->value != "startMenu") {
                error(folder->at, "\"in\" must be \"startMenu\"; got " + inQuotes(folder->value));
            }
        }
        if (name) {
            const std::string problem = fileNameProblem(name->value);
            if (!problem.empty()) {
                error(name->at, "a shortcut's \"name\" " + problem);
            } else if (!seen.insert(lowerCase(name->value)).second) {
                error(name->at, "there are two shortcuts named " + inQuotes(name->value) + "; rename one");
            }
        }
        if (name && target) {
            result_.config.shortcuts.push_back({*name, *target, "startMenu"});
        }
    }
}

void ConfigReader::readFileTypes(const Fields& values) {
    static const Names kKnown{"ext", "name", "open"};
    std::set<std::string> seen;
    for (const ASTNode* item : items(values, "fileTypes")) {
        const std::optional<Fields> entry = fields(*item, "a file type", kKnown);
        if (!entry) {
            continue;
        }
        const std::optional<Text> extension = requiredText(*item, *entry, "ext", "a file type");
        const std::optional<Text> name = requiredText(*item, *entry, "name", "a file type");
        const std::optional<Text> open = shippedPath(requiredText(*item, *entry, "open", "a file type"), "\"open\"");
        if (extension) {
            const std::string& value = extension->value;
            if (value.size() < 2 || value.front() != '.' || value.find(' ') != std::string::npos ||
                !fileNameProblem(value).empty()) {
                error(extension->at, "\"ext\" must be a dot and an extension, like \".curvy\"; got " + inQuotes(value));
            } else if (!seen.insert(lowerCase(value)).second) {
                error(extension->at, "there are two file types for " + inQuotes(value) + "; remove one");
            }
        }
        if (extension && name && open) {
            result_.config.fileTypes.push_back({*extension, *name, *open});
        }
    }
}

void ConfigReader::readPath(const Fields& values) {
    std::set<std::string> seen;
    for (const ASTNode* item : items(values, "path")) {
        std::optional<Text> folder = text(*item, "an entry in \"path\"");
        if (folder && folder->value != ".") {
            folder = shippedPath(folder, "an entry in \"path\"");
        }
        if (!folder) {
            continue;
        }
        // It would split the PATH entry in two.
        if (folder->value.find(';') != std::string::npos) {
            error(folder->at, "a folder in \"path\" can't contain ';', which separates the entries of PATH");
        } else if (!seen.insert(lowerCase(folder->value)).second) {
            error(folder->at, inQuotes(folder->value) + " is in \"path\" twice; remove one");
        } else {
            result_.config.path.push_back(*folder);
        }
    }
}

void ConfigReader::readRegistry(const Fields& values) {
    static const Names kKnown{"key", "name", "value"};
    std::set<std::string> seen;
    for (const ASTNode* item : items(values, "registry")) {
        const std::optional<Fields> entry = fields(*item, "a registry value", kKnown);
        if (!entry) {
            continue;
        }
        std::optional<Text> key = requiredText(*item, *entry, "key", "a registry value");
        Text name;
        name.at = positionOf(*item);
        const auto foundName = entry->find("name");
        if (foundName != entry->end()) {
            const std::optional<Text> written = text(*foundName->second, "\"name\"");
            if (!written) {
                continue;
            }
            name = *written;
        }
        const std::optional<Text> value = requiredText(*item, *entry, "value", "a registry value");
        if (!key) {
            continue;
        }

        std::replace(key->value.begin(), key->value.end(), '\\', '/');
        const std::vector<std::string> parts = splitPath(key->value);
        if (contains(parts, "")) {
            error(key->at, "\"key\" must be names separated by single slashes, like \"Software/Example/App\"");
            continue;
        }
        const std::string hive = lowerCase(parts.front());
        if (hive.compare(0, 5, "hkey_") == 0 || hive == "hkcu" || hive == "hklm" || hive == "hkcr" || hive == "hku") {
            error(key->at, "\"key\" must not name a hive: \"scope\" decides between HKCU and HKLM. Start with "
                           "\"Software/\"");
            continue;
        }
        if (!seen.insert(lowerCase(key->value + "/" + name.value)).second) {
            error(name.at, "the registry value " + inQuotes(key->value + "/" + name.value) + " is given twice; remove one");
            continue;
        }
        if (value) {
            result_.config.registry.push_back({*key, name, *value});
        }
    }
}

ConfigResult ConfigReader::read(const lex::json5::ParseResult& parsed, const std::optional<ProductVersion>& version) {
    // With broken syntax the tree is a guess, so nothing more is reported.
    for (const lex::json5::ParseError& problem : parsed.errors) {
        error(positionAt(problem.offset), toUtf8(problem.message));
    }
    if (result_.ok()) {
        if (!parsed.root) {
            throw std::runtime_error("ConfigReader::read: no document and no error");
        }
        const ASTNode& root = *parsed.root;
        if (const std::optional<Fields> values = fields(root, "the config", kKeys)) {
            const auto schema = values->find("$schema");   // for editors
            if (schema != values->end()) {
                text(*schema->second, "\"$schema\"");
            }
            readIdentity(root, *values, version);
            readScope(*values);
            readFiles(root, *values);
            readShortcuts(*values);
            readFileTypes(*values);
            readPath(*values);
            readRegistry(*values);
        }
    }
    std::stable_sort(result_.errors.begin(), result_.errors.end(), [](const ConfigError& a, const ConfigError& b) {
        return a.at.line != b.at.line ? a.at.line < b.at.line : a.at.column < b.at.column;
    });
    return std::move(result_);
}

}  // namespace

std::string ConfigError::toString() const {
    return file + ":" + std::to_string(at.line) + ":" + std::to_string(at.column) + ": " + message;
}

ConfigResult parseConfig(std::string_view text, const std::string& file, const std::optional<ProductVersion>& version) {
    static constexpr std::string_view kByteOrderMark = "\xEF\xBB\xBF";
    if (text.substr(0, kByteOrderMark.size()) == kByteOrderMark) {
        text.remove_prefix(kByteOrderMark.size());
    }
    if (!isValidUtf8(text)) {
        ConfigResult result;
        result.errors.push_back({file, {}, "the file is not valid UTF-8; save it as UTF-8"});
        return result;
    }
    const std::wstring source = toWide(text);
    return ConfigReader(source, file).read(lex::json5::parse(source), version);
}

}  // namespace winstaller
