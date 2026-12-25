#include "shape_plugin.h"

#include <cmath>

// Ten corners, far and near in turn, with straight lines between them.
void shapePoint(int index, int count, double* x, double* y) {
    const double place = 10.0 * index / count;
    const int corner = static_cast<int>(place);
    const double part = place - corner;
    const auto at = [](int i, bool horizontal) {
        const double angle = 6.283185307179586 * i / 10 - 1.5707963267948966;
        return (i % 2 == 0 ? 1.0 : 0.4) * (horizontal ? std::cos(angle) : std::sin(angle));
    };
    *x = at(corner, true) * (1 - part) + at(corner + 1, true) * part;
    *y = at(corner, false) * (1 - part) + at(corner + 1, false) * part;
}
