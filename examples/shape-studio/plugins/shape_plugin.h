#pragma once

// What every plugin DLL exports.

#define SHAPE_PLUGIN extern "C" __declspec(dllexport)

// Gives point `index` of `count`, each coordinate from -1 to 1.
SHAPE_PLUGIN void shapePoint(int index, int count, double* x, double* y);
