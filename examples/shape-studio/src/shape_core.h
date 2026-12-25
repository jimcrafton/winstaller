#pragma once

// The part that the app and the command share: it finds the plugins and calls them.

#ifdef SHAPECORE_BUILD
#define SHAPECORE_API extern "C" __declspec(dllexport)
#else
#define SHAPECORE_API extern "C" __declspec(dllimport)
#endif

SHAPECORE_API int shapeCount();
SHAPECORE_API const wchar_t* shapeName(int shape);
SHAPECORE_API void shapePointAt(int shape, int index, int count, double* x, double* y);

// The shape a .shape file names in its first line, or -1.
SHAPECORE_API int shapeInFile(const wchar_t* file);
