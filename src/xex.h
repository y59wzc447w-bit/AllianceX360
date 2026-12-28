#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace xex {
namespace fs = std::filesystem;

inline bool Is(const fs::path& value, const wchar_t* name) {
    return _wcsicmp(value.c_str(), name) == 0;
}

inline const wchar_t* Check(const fs::path& path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream) return L"Cannot open XEX. Check the path and read permissions.";
    const auto size = stream.tellg();
    unsigned char header[24]{};
    stream.seekg(0);
    if (!stream.read(reinterpret_cast<char*>(header), sizeof(header)))
        return L"Incomplete XEX header. Check the extracted file.";
    if (memcmp(header, "XEX1", 4) && memcmp(header, "XEX2", 4))
        return L"Not an XEX1 or XEX2 file. Select an extracted Xbox 360 executable.";
    auto field = [&](int offset) {
        uint32_t value = 0;
        for (int index = offset; index < offset + 4; ++index)
            value = (value << 8) | header[index];
        return value;
    };
    const auto length = field(8);
    if (length < sizeof(header) || length >= static_cast<std::streamoff>(size) ||
        field(20) > (length - sizeof(header)) / 8)
        return L"Invalid XEX header size or entry count. Check for a truncated file.";
    return nullptr;
}

inline const wchar_t* Resolve(fs::path& path, bool dashboard) {
    std::error_code error;
    if (fs::is_directory(path, error)) {
        path /= dashboard ? L"dash.xex" : L"default.xex";
        if (!fs::is_regular_file(path, error))
            return dashboard ? L"No dash.xex in this folder. Choose the dashboard XEX manually."
                             : L"No default.xex here. Use F8 to scan subfolders or F3 to pick a file.";
    }
    if (!fs::is_regular_file(path, error))
        return dashboard ? L"Dashboard not found. Select an XEX in Settings."
                         : L"Game not found. Use F3 for a file or F8 for a folder.";
    if (Is(path.extension(), L".xex")) return Check(path);
    if (dashboard) return L"Dashboard must be an XEX file.";
    if (Is(path.extension(), L".iso") || Is(path.extension(), L".xcp")) return nullptr;
    return L"Choose an XEX, ISO or XCP file.";
}

struct Library {
    std::vector<fs::path> games;
    size_t skipped = 0;
};

inline Library Scan(const fs::path& root, const std::atomic_bool& stop) {
    Library result;
    std::vector<fs::path> pending{root};
    while (!stop && !pending.empty()) {
        auto folder = std::move(pending.back());
        pending.pop_back();
        std::error_code error;
        fs::directory_iterator entry(folder, error), end;
        while (!stop && !error && entry != end) {
            const auto& path = entry->path();
            const auto attributes = GetFileAttributesW(path.c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES) ++result.skipped;
            else if (!(attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                if (attributes & FILE_ATTRIBUTE_DIRECTORY) pending.push_back(path);
                else if (Is(path.filename(), L"default.xex")) {
                    if (Check(path)) ++result.skipped;
                    else result.games.push_back(path);
                }
            }
            entry.increment(error);
        }
        if (error) ++result.skipped;
    }
    std::sort(result.games.begin(), result.games.end());
    return result;
}
}
