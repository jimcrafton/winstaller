#include "winstaller/executable.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>

namespace winstaller {

namespace {

ArchitectureResult failure(const std::filesystem::path& file, const std::string& reason) {
    ArchitectureResult result;
    result.error = "\"" + file.u8string() + "\" " + reason;
    return result;
}

}  // namespace

ArchitectureResult executableArchitecture(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return failure(file, "cannot be opened; check the path");
    }

    static const char* const kNotExecutable = "is not a Windows .exe or .dll";
    std::array<unsigned char, 64> dosHeader{};
    in.read(reinterpret_cast<char*>(dosHeader.data()), static_cast<std::streamsize>(dosHeader.size()));
    if (!in || dosHeader[0] != 'M' || dosHeader[1] != 'Z') {
        return failure(file, kNotExecutable);
    }
    std::uint32_t peOffset = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        peOffset |= static_cast<std::uint32_t>(dosHeader[0x3C + i]) << (8 * i);
    }

    std::array<unsigned char, 6> peHeader{};   // "PE\0\0", then the machine type
    in.seekg(static_cast<std::streamoff>(peOffset));
    in.read(reinterpret_cast<char*>(peHeader.data()), static_cast<std::streamsize>(peHeader.size()));
    if (!in || peHeader[0] != 'P' || peHeader[1] != 'E' || peHeader[2] != 0 || peHeader[3] != 0) {
        return failure(file, kNotExecutable);
    }

    ArchitectureResult result;
    switch (peHeader[4] | (peHeader[5] << 8)) {
        case 0x8664: result.architecture = Architecture::X64; return result;
        case 0xAA64: result.architecture = Architecture::Arm64; return result;
        case 0x014C: result.architecture = Architecture::X86; return result;
        default: return failure(file, "is built for a CPU that is not x64, Arm64 or x86");
    }
}

}  // namespace winstaller
