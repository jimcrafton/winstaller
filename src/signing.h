#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>

#include "winstaller/package_model.h"

namespace winstaller {

struct Signature {
    bool present = false;
    bool timestamped = false;   // without one, it stops being valid when the certificate expires
};

// The signature inside a program or an MSI. Doesn't check whether anyone trusts it.
Signature signatureOf(const std::filesystem::path& file);

// Why the command can't be used, or "" if it can.
std::string signCommandProblem(const std::string& command);

// Runs the user's signing tool; owned by one build. The command can hold a password, so no message ever shows it.
class Signer {
public:
    // "{file}" in `command` stands for the file to sign and "{name}" for the product's name. `workFolder` must exist and
    // be private to this build.
    Signer(std::string command, std::string productName, std::filesystem::path workFolder)
        : command_(std::move(command)), productName_(std::move(productName)), workFolder_(std::move(workFolder)) {}

    // Signs one file in place. Returns what went wrong, or "". `shownName` is for the message.
    std::string sign(const std::filesystem::path& file, const std::string& shownName);

    // Signs copies of the unsigned .exe and .dll files and puts them into the model instead of the originals. Returns
    // what went wrong, or "". `progress` is called before each file.
    std::string signPrograms(PackageModel& model,
                             const std::function<void(std::size_t done, std::size_t total, const std::string& file)>& progress);

    bool everythingTimestamped() const { return everythingTimestamped_; }

private:
    std::string command_;
    std::string productName_;
    std::filesystem::path workFolder_;
    bool everythingTimestamped_ = true;
};

}  // namespace winstaller
