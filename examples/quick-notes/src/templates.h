#pragma once

#include <filesystem>
#include <vector>

std::filesystem::path installFolder();

// The .txt files in "templates" beside the program, sorted by name.
std::vector<std::filesystem::path> noteTemplates();
