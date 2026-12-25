#pragma once

#include <filesystem>
#include <string>

// Notes are UTF-8 text files.
std::wstring loadNote(const std::filesystem::path& file);
bool saveNote(const std::filesystem::path& file, const std::wstring& text);
