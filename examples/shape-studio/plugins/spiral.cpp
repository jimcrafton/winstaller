#include "shape_plugin.h"

#include <cmath>

void shapePoint(int index, int count, double* x, double* y) {
    const double part = static_cast<double>(index) / count;
    *x = part * std::cos(part * 25);
    *y = part * std::sin(part * 25);
}
