#pragma once

#include <string>
#include <vector>

namespace winstaller {

// Names for Windows Installer's file name columns, for everything in one folder: "name.ext" when the name
// is a valid 8.3 name, otherwise "SHORT~1.EXT|long name.ext". The short names are unique within the list.
// Same input, same output.
std::vector<std::string> msiFileNames(const std::vector<std::string>& longNames);

}  // namespace winstaller
