#include "winstaller/report.h"

#include <ostream>
#include <stdexcept>

#include "winstaller/text.h"

namespace winstaller {

namespace {

const char* severityName(Severity severity) {
    switch (severity) {
        case Severity::Error: return "error";
        case Severity::Warning: return "warning";
        case Severity::Note: return "note";
    }
    throw std::runtime_error("severityName: unknown severity");
}

}  // namespace

std::string jsonQuote(std::string_view text) {
    static const char kDigits[] = "0123456789abcdef";
    const bool valid = isValidUtf8(text);
    std::string out = "\"";
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (c == '\n') {
            out += "\\n";
        } else if (c == '\r') {
            out += "\\r";
        } else if (c == '\t') {
            out += "\\t";
        } else if (byte < 0x20) {
            out += "\\u00";
            out += kDigits[byte >> 4];
            out += kDigits[byte & 0x0F];
        } else if (byte >= 0x80 && !valid) {
            out += '?';
        } else {
            out += c;
        }
    }
    return out + "\"";
}

JsonObject& JsonObject::raw(std::string_view key, const std::string& json) {
    members_ += (members_.empty() ? "" : ",") + jsonQuote(key) + ":" + json;
    return *this;
}

JsonObject& JsonObject::text(std::string_view key, std::string_view value) {
    return raw(key, jsonQuote(value));
}

JsonObject& JsonObject::number(std::string_view key, long long value) {
    return raw(key, std::to_string(value));
}

JsonObject& JsonObject::boolean(std::string_view key, bool value) {
    return raw(key, value ? "true" : "false");
}

JsonObject& JsonObject::texts(std::string_view key, const std::vector<std::string>& values) {
    std::string list;
    for (const std::string& value : values) {
        list += (list.empty() ? "" : ",") + jsonQuote(value);
    }
    return raw(key, "[" + list + "]");
}

JsonObject& JsonObject::objects(std::string_view key, const std::vector<JsonObject>& values) {
    std::string list;
    for (const JsonObject& value : values) {
        list += (list.empty() ? "" : ",") + value.toString();
    }
    return raw(key, "[" + list + "]");
}

void Reporter::report(const Diagnostic& diagnostic) {
    if (json_) {
        JsonObject object;
        object.text("type", "diagnostic").text("severity", severityName(diagnostic.severity));
        object.text("code", diagnostic.code).text("message", diagnostic.message);
        if (!diagnostic.file.empty()) {
            object.text("file", diagnostic.file);
        }
        if (diagnostic.at) {
            object.number("line", static_cast<long long>(diagnostic.at->line));
            object.number("column", static_cast<long long>(diagnostic.at->column));
        }
        print(object);
        return;
    }
    std::string place = "winstaller: ";
    if (!diagnostic.file.empty()) {
        place = diagnostic.file + ":";
        if (diagnostic.at) {
            place += std::to_string(diagnostic.at->line) + ":" + std::to_string(diagnostic.at->column) + ":";
        }
        place += " ";
    }
    const std::string severity =
        diagnostic.severity == Severity::Error ? "" : std::string(severityName(diagnostic.severity)) + ": ";
    messages_ << place << severity << diagnostic.message << std::endl;
}

void Reporter::progress(const std::string& step, std::size_t done, std::size_t total, const std::string& file) {
    if (!json_) {
        return;
    }
    JsonObject object;
    object.text("type", "progress").text("step", step);
    if (total != 0) {
        object.number("done", static_cast<long long>(done)).number("total", static_cast<long long>(total));
    }
    if (!file.empty()) {
        object.text("file", file);
    }
    print(object);
}

void Reporter::print(const std::string& text) {
    if (!json_) {
        out_ << text << std::endl;
    }
}

void Reporter::print(const JsonObject& object) {
    if (json_) {
        out_ << object.toString() << std::endl;   // flushed, so that the reader sees progress as it happens
    }
}

void Reporter::finish(const std::string& command, int exitCode) {
    JsonObject object;
    object.text("type", "result").text("command", command).number("exitCode", exitCode);
    if (!output_.empty()) {
        object.text("output", output_);
    }
    print(object);
}

}  // namespace winstaller
