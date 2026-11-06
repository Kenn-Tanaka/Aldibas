#pragma once
#include <windows.h>
#include <array>
#include <cstdint>
#include <string>

namespace aldibas {
struct ProfileRegistryLocation { HKEY root; std::wstring path; };
struct ProfileWatchStatus { LSTATUS error{}; bool active{},ancestor{}; };

// UI-thread service. Uses asynchronous registry events without a worker thread.
// Locations are injectable so tests never change real display associations.
class MonitorProfileChanges {
public:
    MonitorProfileChanges();
    explicit MonitorProfileChanges(std::array<ProfileRegistryLocation,2> locations);
    ~MonitorProfileChanges();
    MonitorProfileChanges(const MonitorProfileChanges&)=delete;
    MonitorProfileChanges& operator=(const MonitorProfileChanges&)=delete;
    std::uint64_t poll();
    std::array<ProfileWatchStatus,2> status() const;
private:
    struct Watch {
        ProfileRegistryLocation location;
        HKEY key{};
        HANDLE event{};
        ProfileWatchStatus status;
        ULONGLONG retryAt{};
        void arm();
        bool poll();
        void close();
    };
    std::array<Watch,2> watches_;
    std::uint64_t generation_{};
};
}
