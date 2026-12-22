#include "winstaller/product_version.h"

#include <array>
#include <cstddef>
#include <tuple>

namespace winstaller {

namespace {

ProductVersionResult failure(std::string_view text, const std::string& reason) {
    ProductVersionResult result;
    result.error = "version \"" + std::string(text) + "\" " + reason;
    return result;
}

}  // namespace

std::string ProductVersion::toString() const {
    return std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(build);
}

bool ProductVersion::operator==(const ProductVersion& other) const {
    return major == other.major && minor == other.minor && build == other.build;
}

bool ProductVersion::operator<(const ProductVersion& other) const {
    return std::tie(major, minor, build) < std::tie(other.major, other.minor, other.build);
}

ProductVersionResult parseProductVersion(std::string_view text) {
    static const char* const kShape = "must be three numbers, like 1.2.0";
    std::array<std::uint32_t, 4> numbers{};
    std::size_t count = 0;
    bool haveDigit = false;

    for (std::size_t i = 0; i <= text.size(); ++i) {
        if (i == text.size() || text[i] == '.') {
            if (!haveDigit) {
                return failure(text, kShape);
            }
            ++count;
            haveDigit = false;
            continue;
        }
        if (text[i] < '0' || text[i] > '9' || count == numbers.size()) {
            return failure(text, kShape);
        }
        // Stops growing once it is past every limit below, so a long number can't wrap around.
        if (numbers[count] <= 65535) {
            numbers[count] = numbers[count] * 10 + static_cast<std::uint32_t>(text[i] - '0');
        }
        haveDigit = true;
    }

    if (count < 3) {
        return failure(text, kShape);
    }
    if (numbers[0] > 255 || numbers[1] > 255) {
        return failure(text, "is out of range: Windows Installer allows at most 255 for the first two numbers");
    }
    if (numbers[2] > 65535) {
        return failure(text, "is out of range: Windows Installer allows at most 65535 for the third number");
    }
    if (numbers[3] != 0) {
        return failure(text, "has a fourth number, which Windows Installer ignores when it compares versions; "
                             "use the first three");
    }

    ProductVersionResult result;
    result.version.major = numbers[0];
    result.version.minor = numbers[1];
    result.version.build = numbers[2];
    return result;
}

}  // namespace winstaller
