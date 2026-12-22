#include "winstaller/text.h"

#include <cstddef>
#include <cstdint>
#include <stdexcept>

namespace winstaller {

namespace {

constexpr std::uint32_t kReplacement = 0xFFFD;

void appendWide(std::wstring& out, std::uint32_t codePoint) {
    if (sizeof(wchar_t) == 2 && codePoint >= 0x10000) {
        out += static_cast<wchar_t>(0xD800 + ((codePoint - 0x10000) >> 10));
        out += static_cast<wchar_t>(0xDC00 + ((codePoint - 0x10000) & 0x3FF));
    } else {
        out += static_cast<wchar_t>(codePoint);
    }
}

void appendUtf8(std::string& out, std::uint32_t codePoint) {
    if (codePoint < 0x80) {
        out += static_cast<char>(codePoint);
    } else if (codePoint < 0x800) {
        out += static_cast<char>(0xC0 | (codePoint >> 6));
        out += static_cast<char>(0x80 | (codePoint & 0x3F));
    } else if (codePoint < 0x10000) {
        out += static_cast<char>(0xE0 | (codePoint >> 12));
        out += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (codePoint & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (codePoint >> 18));
        out += static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (codePoint & 0x3F));
    }
}

// False if the text is not valid UTF-8. `out` can be null.
bool decode(std::string_view text, std::wstring* out) {
    std::size_t i = 0;
    while (i < text.size()) {
        const auto first = static_cast<unsigned char>(text[i]);
        std::size_t length = 1;
        std::uint32_t codePoint = first;
        std::uint32_t smallest = 0;   // a longer encoding than needed is invalid
        if (first >= 0xF0 && first < 0xF8) {
            length = 4;
            codePoint = first & 0x07;
            smallest = 0x10000;
        } else if (first >= 0xE0 && first < 0xF0) {
            length = 3;
            codePoint = first & 0x0F;
            smallest = 0x800;
        } else if (first >= 0xC0 && first < 0xE0) {
            length = 2;
            codePoint = first & 0x1F;
            smallest = 0x80;
        } else if (first >= 0x80) {
            return false;
        }
        if (length > text.size() - i) {
            return false;
        }
        for (std::size_t k = 1; k < length; ++k) {
            const auto next = static_cast<unsigned char>(text[i + k]);
            if ((next & 0xC0) != 0x80) {
                return false;
            }
            codePoint = (codePoint << 6) | (next & 0x3F);
        }
        if (codePoint < smallest || codePoint > 0x10FFFF || (codePoint >= 0xD800 && codePoint < 0xE000)) {
            return false;
        }
        if (out != nullptr) {
            appendWide(*out, codePoint);
        }
        i += length;
    }
    return true;
}

}  // namespace

bool isValidUtf8(std::string_view text) {
    return decode(text, nullptr);
}

std::wstring toWide(std::string_view text) {
    std::wstring out;
    if (!decode(text, &out)) {
        throw std::runtime_error("toWide: the text is not valid UTF-8");
    }
    return out;
}

std::string toUtf8(std::wstring_view text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        auto codePoint = static_cast<std::uint32_t>(text[i]);
        if (codePoint >= 0xD800 && codePoint < 0xDC00 && i + 1 < text.size()) {
            const auto low = static_cast<std::uint32_t>(text[i + 1]);
            if (low >= 0xDC00 && low < 0xE000) {
                codePoint = 0x10000 + ((codePoint - 0xD800) << 10) + (low - 0xDC00);
                ++i;
            }
        }
        if ((codePoint >= 0xD800 && codePoint < 0xE000) || codePoint > 0x10FFFF) {
            codePoint = kReplacement;
        }
        appendUtf8(out, codePoint);
    }
    return out;
}

}  // namespace winstaller
