#pragma once

// What a command tells the outside world: messages, progress and a result, as text for people or, with --json, as one
// JSON object per line for other programs. The JSON form is described in README.md.

#include <cstddef>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "winstaller/config.h"

namespace winstaller {

// `text` in quotes. Text that isn't valid UTF-8 keeps its ASCII part.
std::string jsonQuote(std::string_view text);

// Writes one JSON object, member by member, in the order given.
class JsonObject {
public:
    JsonObject& text(std::string_view key, std::string_view value);
    JsonObject& number(std::string_view key, long long value);
    JsonObject& boolean(std::string_view key, bool value);
    JsonObject& raw(std::string_view key, const std::string& json);   // an object or a list
    JsonObject& texts(std::string_view key, const std::vector<std::string>& values);
    JsonObject& objects(std::string_view key, const std::vector<JsonObject>& values);

    std::string toString() const { return "{" + members_ + "}"; }

private:
    std::string members_;
};

enum class Severity { Error, Warning, Note };

struct Diagnostic {
    Severity severity = Severity::Error;
    std::string code;               // stable, for programs: "config", "scope-changed", "ICE40"
    std::string message;
    std::string file = {};          // empty: about no file in particular
    std::optional<Position> at = std::nullopt;
};

// Prints everything a command reports; owned by main() for one run.
class Reporter {
public:
    // With `json`, everything goes to `out`. Otherwise only results do, and messages go to `messages`.
    Reporter(bool json, std::ostream& out, std::ostream& messages) : json_(json), out_(out), messages_(messages) {}

    bool json() const { return json_; }
    void report(const Diagnostic& diagnostic);
    void error(const std::string& code, const std::string& message) { report({Severity::Error, code, message}); }
    // Only shown as JSON. `total` is 0 for a step that isn't counted.
    void progress(const std::string& step, std::size_t done = 0, std::size_t total = 0, const std::string& file = {});
    // Text for people, or an object of its own type for programs; whichever is wanted.
    void print(const std::string& text);
    void print(const JsonObject& object);
    // The last line of JSON; `output` is the file that was written, if any.
    void finish(const std::string& command, int exitCode);
    void setOutput(const std::string& file) { output_ = file; }

private:
    bool json_;
    std::ostream& out_;
    std::ostream& messages_;
    std::string output_;
};

}  // namespace winstaller
