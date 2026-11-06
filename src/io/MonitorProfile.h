#pragma once
#include <windows.h>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <vector>

namespace aldibas {
enum class MonitorProfileStatus { Ready, NoProfile, Unavailable, InvalidProfile };
// Empty ICC means sRGB, including the OS-managed Advanced Color case.
struct MonitorProfile {
    std::vector<std::uint8_t> icc;
    std::filesystem::path path;
    MonitorProfileStatus status{MonitorProfileStatus::NoProfile};
};
using MonitorProfileLoader=std::function<MonitorProfile(HMONITOR)>;
MonitorProfile loadMonitorProfile(HMONITOR monitor);
MonitorProfile loadMonitorProfileFile(const std::filesystem::path& path);
}
