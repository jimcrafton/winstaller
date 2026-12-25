// shapes                  lists the shapes
// shapes star 20          prints 20 points of one

#include <cstdio>
#include <cwchar>

#include "shape_core.h"

int wmain(int count, wchar_t** arguments) {
    if (count < 2) {
        for (int i = 0; i < shapeCount(); ++i) {
            std::wprintf(L"%ls\n", shapeName(i));
        }
        return 0;
    }
    const int points = count > 2 ? static_cast<int>(std::wcstol(arguments[2], nullptr, 10)) : 12;
    for (int i = 0; i < shapeCount(); ++i) {
        if (std::wcscmp(shapeName(i), arguments[1]) == 0) {
            for (int point = 0; point < points; ++point) {
                double x = 0;
                double y = 0;
                shapePointAt(i, point, points, &x, &y);
                std::wprintf(L"%.3f %.3f\n", x, y);
            }
            return 0;
        }
    }
    std::wprintf(L"there is no shape named %ls\n", arguments[1]);
    return 1;
}
