#include "shape_plugin.h"

#include <cmath>

void shapePoint(int index, int count, double* x, double* y) {
    const double angle = 6.283185307179586 * index / count;
    *x = std::cos(angle);
    *y = std::sin(angle);
}
