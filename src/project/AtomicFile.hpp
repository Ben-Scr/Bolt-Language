#pragma once
#include <bolt/Path.hpp>
#include <stdexcept>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace bolt::project_files {
namespace fs = std::filesystem;
inline void replace_file(const fs::path& source,const fs::path& target) {
#ifdef _WIN32
    // Replace atomically where the filesystem supports it; do not delete the old
    // file before publishing its replacement.
    // A concurrent reader can briefly hold the previous receipt without delete sharing.
    for (DWORD delay=1;;delay*=2) {
        if (MoveFileExW(source.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return;
        const DWORD error=GetLastError();
        if ((error!=ERROR_ACCESS_DENIED && error!=ERROR_SHARING_VIOLATION) || delay>128)
            throw std::runtime_error("Cannot publish file (Windows error "+std::to_string(error)+"): "+bolt::path_to_utf8(target));
        Sleep(delay);
    }
#else
    fs::rename(source,target);
#endif
}
} // namespace bolt::project_files
