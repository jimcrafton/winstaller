#pragma once

#include <cstdint>

#ifdef COLORS_BUILD
#define COLORS_API extern "C" __declspec(dllexport)
#else
#define COLORS_API extern "C" __declspec(dllimport)
#endif

// Reads "#RRGGBB". Returns false for anything else.
COLORS_API bool parseColor(const char* text, std::uint32_t* color);

// `percent` of `second`, and the rest of `first`.
COLORS_API std::uint32_t mixColors(std::uint32_t first, std::uint32_t second, int percent);
