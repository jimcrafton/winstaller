#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace winstaller {

struct CabinetFile {
    std::filesystem::path source;
    std::string name;   // the name inside the cabinet: the file's key in the File table
};

// Packs `files`, in this order, into a new cabinet. `workFolder` must exist and is used for temporary
// files while packing. Throws std::runtime_error.
void writeCabinet(const std::filesystem::path& cabinet, const std::vector<CabinetFile>& files,
                  const std::filesystem::path& workFolder);

}  // namespace winstaller
