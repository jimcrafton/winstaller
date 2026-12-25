#include "cabinet.h"

#include <windows.h>

#include <fci.h>
#include <fdi.h>

#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>

#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <stdexcept>

namespace winstaller {

namespace {

constexpr const char* kCabinetName = "output.cab";
constexpr const char* kTemporaryPrefix = "temporary";

// What the FCI callbacks work on; owned by writeCabinet for the length of one call. FCI only takes short
// ANSI paths, so it is given made-up names and the callbacks translate them to real paths.
struct PackingState {
    std::filesystem::path cabinet;
    std::filesystem::path workFolder;
    std::filesystem::path source;   // of the file being added
    std::size_t temporaryCount = 0;
};

std::filesystem::path realPath(const PackingState& state, const char* name) {
    return std::strcmp(name, kCabinetName) == 0 ? state.cabinet : state.workFolder / name;
}

// FCI is C code: no exception may leave a callback.

FNFCIALLOC(allocate) {
    return std::malloc(cb);
}

FNFCIFREE(release) {
    std::free(memory);
}

FNFCIOPEN(openFile) {
    try {
        int file = -1;
        *err = ::_wsopen_s(&file, realPath(*static_cast<PackingState*>(pv), pszFile).c_str(),
                           oflag | _O_BINARY, _SH_DENYNO, pmode);
        return *err == 0 ? file : -1;
    } catch (...) {
        *err = ENOMEM;
        return -1;
    }
}

FNFCIREAD(readFile) {
    (void)pv;
    const int count = ::_read(static_cast<int>(hf), memory, cb);
    if (count < 0) {
        *err = errno;
    }
    return static_cast<UINT>(count);
}

FNFCIWRITE(writeFile) {
    (void)pv;
    const int count = ::_write(static_cast<int>(hf), memory, cb);
    if (count < 0) {
        *err = errno;
    }
    return static_cast<UINT>(count);
}

FNFCICLOSE(closeFile) {
    (void)pv;
    const int result = ::_close(static_cast<int>(hf));
    if (result != 0) {
        *err = errno;
    }
    return result;
}

FNFCISEEK(seekFile) {
    (void)pv;
    const long position = ::_lseek(static_cast<int>(hf), dist, seektype);
    if (position < 0) {
        *err = errno;
    }
    return position;
}

FNFCIDELETE(deleteFile) {
    try {
        const int result = ::_wremove(realPath(*static_cast<PackingState*>(pv), pszFile).c_str());
        if (result != 0) {
            *err = errno;
        }
        return result;
    } catch (...) {
        *err = ENOMEM;
        return -1;
    }
}

FNFCIGETTEMPFILE(temporaryFile) {
    PackingState& state = *static_cast<PackingState*>(pv);
    const int length = std::snprintf(pszTempName, static_cast<std::size_t>(cbTempName), "%s%zu", kTemporaryPrefix,
                                     state.temporaryCount);
    ++state.temporaryCount;
    return length > 0 && length < cbTempName;
}

FNFCIFILEPLACED(filePlaced) {
    (void)pccab;
    (void)pszFile;
    (void)cbFile;
    (void)fContinuation;
    (void)pv;
    return 0;
}

// Everything goes into one cabinet, so running out of room is an error.
FNFCIGETNEXTCABINET(noNextCabinet) {
    (void)pccab;
    (void)cbPrevCab;
    (void)pv;
    return FALSE;
}

FNFCISTATUS(ignoreStatus) {
    (void)typeStatus;
    (void)cb1;
    (void)cb2;
    (void)pv;
    return 0;
}

FNFCIGETOPENINFO(openSource) {
    (void)pszName;
    const PackingState& state = *static_cast<PackingState*>(pv);
    WIN32_FILE_ATTRIBUTE_DATA data{};
    FILETIME local{};
    if (!::GetFileAttributesExW(state.source.c_str(), GetFileExInfoStandard, &data) ||
        !::FileTimeToLocalFileTime(&data.ftLastWriteTime, &local) ||
        !::FileTimeToDosDateTime(&local, pdate, ptime)) {
        *err = EINVAL;
        return -1;
    }
    *pattribs = _A_ARCH;   // read-only and hidden on the build machine must not reach the user's machine
    int file = -1;
    *err = ::_wsopen_s(&file, state.source.c_str(), _O_RDONLY | _O_BINARY | _O_SEQUENTIAL, _SH_DENYNO, _S_IREAD);
    return *err == 0 ? file : -1;
}

struct FciDeleter {
    void operator()(void* context) const { ::FCIDestroy(context); }
};
using FciContext = std::unique_ptr<void, FciDeleter>;

// What the FDI callbacks work on; owned by extractFromCabinet for the length of one call.
struct UnpackingState {
    std::filesystem::path cabinet;
    std::filesystem::path output;
    std::string name;
    bool found = false;
};

// FDI's open callback gets no pointer of ours, unlike FCI's.
thread_local const UnpackingState* unpacking = nullptr;

FNOPEN(openCabinet) {
    (void)pszFile;
    int file = -1;
    return ::_wsopen_s(&file, unpacking->cabinet.c_str(), oflag | _O_BINARY, _SH_DENYNO, pmode) == 0 ? file : -1;
}

FNREAD(readUnpacking) {
    return static_cast<UINT>(::_read(static_cast<int>(hf), pv, cb));
}

FNWRITE(writeUnpacking) {
    return static_cast<UINT>(::_write(static_cast<int>(hf), pv, cb));
}

FNCLOSE(closeUnpacking) {
    return ::_close(static_cast<int>(hf));
}

FNSEEK(seekUnpacking) {
    return ::_lseek(static_cast<int>(hf), dist, seektype);
}

FNFDINOTIFY(unpackNext) {
    UnpackingState& state = *static_cast<UnpackingState*>(pfdin->pv);
    if (fdint == fdintCOPY_FILE) {
        if (state.name != pfdin->psz1) {
            return 0;   // skip it
        }
        int file = -1;
        if (::_wsopen_s(&file, state.output.c_str(), _O_CREAT | _O_TRUNC | _O_WRONLY | _O_BINARY, _SH_DENYNO,
                        _S_IREAD | _S_IWRITE) != 0) {
            return -1;
        }
        state.found = true;
        return file;
    }
    if (fdint == fdintCLOSE_FILE_INFO) {
        return ::_close(static_cast<int>(pfdin->hf)) == 0;
    }
    return 0;
}

struct FdiDeleter {
    void operator()(void* context) const { ::FDIDestroy(context); }
};
using FdiContext = std::unique_ptr<void, FdiDeleter>;

[[noreturn]] void fail(const char* function, const ERF& error, const std::filesystem::path& file) {
    throw std::runtime_error(std::string(function) + " failed with FCI error " + std::to_string(error.erfOper) +
                             ", errno " + std::to_string(error.erfType) + ": " + file.u8string());
}

}  // namespace

void writeCabinet(const std::filesystem::path& cabinet, const std::vector<CabinetFile>& files,
                  const std::filesystem::path& workFolder) {
    PackingState state;
    state.cabinet = cabinet;
    state.workFolder = workFolder;

    CCAB settings{};
    settings.cb = 0x7FFFFFFF;               // the largest cabinet the format allows
    settings.cbFolderThresh = 0x7FFFFFFF;
    settings.iCab = 1;
    strcpy_s(settings.szCab, kCabinetName);

    ERF error{};
    const FciContext context(::FCICreate(&error, filePlaced, allocate, release, openFile, readFile, writeFile,
                                         closeFile, seekFile, deleteFile, temporaryFile, &settings, &state));
    if (!context) {
        fail("FCICreate", error, cabinet);
    }

    for (const CabinetFile& file : files) {
        state.source = file.source;
        std::string sourceName = "source";
        std::string name = file.name;
        if (!::FCIAddFile(context.get(), sourceName.data(), name.data(), FALSE, noNextCabinet, ignoreStatus,
                          openSource, static_cast<TCOMP>(tcompTYPE_LZX | tcompLZX_WINDOW_HI))) {
            fail("FCIAddFile", error, file.source);
        }
    }
    if (!::FCIFlushCabinet(context.get(), FALSE, noNextCabinet, ignoreStatus)) {
        fail("FCIFlushCabinet", error, cabinet);
    }
}

bool extractFromCabinet(const std::filesystem::path& cabinet, const std::string& name,
                        const std::filesystem::path& output) {
    UnpackingState state{cabinet, output, name};
    ERF error{};
    const FdiContext context(::FDICreate(allocate, release, openCabinet, readUnpacking, writeUnpacking, closeUnpacking,
                                         seekUnpacking, cpuUNKNOWN, &error));
    if (!context) {
        throw std::runtime_error("FDICreate failed with FDI error " + std::to_string(error.erfOper));
    }
    char cabinetName[] = "input.cab";
    char folder[] = "";
    unpacking = &state;
    const BOOL copied = ::FDICopy(context.get(), cabinetName, folder, 0, unpackNext, nullptr, &state);
    unpacking = nullptr;
    if (!copied) {
        throw std::runtime_error("FDICopy failed with FDI error " + std::to_string(error.erfOper) + ": " +
                                 cabinet.u8string());
    }
    return state.found;
}

}  // namespace winstaller
