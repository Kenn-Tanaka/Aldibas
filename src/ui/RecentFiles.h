#pragma once
#include <filesystem>
#include <vector>
#include <string>

namespace aldibas {
inline constexpr unsigned MaxRecentFiles=20;
inline constexpr size_t MaxRecentPathBytes=4096;
struct RecentFiles {
    unsigned limit{10};
    std::vector<std::filesystem::path> paths; // Newest first; normalized absolute paths.
};
std::filesystem::path normalizedRecentPath(const std::filesystem::path& path);
void rememberRecentFile(RecentFiles& recent,const std::filesystem::path& path);
void resizeRecentFiles(RecentFiles& recent,unsigned limit);
std::string encodeRecentPath(const std::filesystem::path& path);
std::filesystem::path decodeRecentPath(const std::string& value);
std::wstring recentMenuLabel(size_t index,const std::filesystem::path& path);
}
