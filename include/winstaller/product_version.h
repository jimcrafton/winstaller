#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace winstaller {

// A version Windows Installer can compare: major and minor up to 255, build up to 65535. It ignores a
// fourth number, so two releases that differ only there would look like the same version.
struct ProductVersion {
    std::uint32_t major = 0;
    std::uint32_t minor = 0;
    std::uint32_t build = 0;

    std::string toString() const;

    bool operator==(const ProductVersion& other) const;
    bool operator<(const ProductVersion& other) const;
};

struct ProductVersionResult {
    ProductVersion version;
    std::string error;   // empty on success; otherwise a message for the author of the config

    bool ok() const { return error.empty(); }
};

// Accepts "1.2.3", and "1.2.3.0" because build systems often write four numbers.
ProductVersionResult parseProductVersion(std::string_view text);

}  // namespace winstaller
