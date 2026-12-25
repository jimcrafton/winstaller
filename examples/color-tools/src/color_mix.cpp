// color-mix #FF0000 #0000FF 25

#include <cstdio>
#include <cstdlib>

#include "colors.h"

int main(int count, char** arguments) {
    std::uint32_t first = 0;
    std::uint32_t second = 0;
    const int percent = count > 3 ? std::atoi(arguments[3]) : 50;
    if (count < 3 || !parseColor(arguments[1], &first) || !parseColor(arguments[2], &second) || percent < 0 || percent > 100) {
        std::puts("usage: color-mix #RRGGBB #RRGGBB [percent of the second, 0 to 100]");
        return 1;
    }
    std::printf("#%06X\n", static_cast<unsigned>(mixColors(first, second, percent)));
    return 0;
}
