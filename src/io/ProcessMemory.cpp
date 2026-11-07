#include "ProcessMemory.h"
#include <windows.h>
#include <psapi.h>
#include <stdexcept>

namespace aldibas {
MemorySnapshot processMemorySnapshot(){
    MEMORYSTATUSEX system{sizeof(system)};
    PROCESS_MEMORY_COUNTERS_EX process{};
    process.cb=sizeof(process);
    if(!GlobalMemoryStatusEx(&system) ||
       !GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&process),sizeof(process)))
        throw MemoryBudgetExceeded("画像の追加に必要なメモリの空き容量を確認できません。");
    return {process.PrivateUsage,system.ullTotalPhys,system.ullAvailPhys,system.ullAvailPageFile};
}
void checkProcessInputMemory(std::size_t bytes){checkMemoryAdmission(processMemorySnapshot(),bytes);}
}
