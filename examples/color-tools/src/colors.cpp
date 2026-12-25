#include "colors.h"

bool parseColor(const char* text, std::uint32_t* color) {
    if (text == nullptr || *text != '#') {
        return false;
    }
    std::uint32_t value = 0;
    int digits = 0;
    for (++text; *text != '\0'; ++text, ++digits) {
        const char c = *text;
        const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (digit < 0 || digits == 6) {
            return false;
        }
        value = value * 16 + static_cast<std::uint32_t>(digit);
    }
    *color = value;
    return digits == 6;
}

std::uint32_t mixColors(std::uint32_t first, std::uint32_t second, int percent) {
    std::uint32_t out = 0;
    for (int shift = 0; shift < 24; shift += 8) {
        const int a = static_cast<int>((first >> shift) & 0xFF);
        const int b = static_cast<int>((second >> shift) & 0xFF);
        out |= static_cast<std::uint32_t>((a * (100 - percent) + b * percent + 50) / 100) << shift;
    }
    return out;
}
