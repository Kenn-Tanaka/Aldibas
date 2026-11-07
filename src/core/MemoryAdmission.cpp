#include "MemoryAdmission.h"
#include <algorithm>
#include <stdexcept>

namespace aldibas {
namespace {
thread_local InputMemoryCheck currentCheck{};
constexpr std::uint64_t MiB=1024ull*1024;
}
void checkMemoryAdmission(const MemorySnapshot& snapshot,std::size_t additionalBytes){
    const auto budget=std::min(4096*MiB,snapshot.physicalBytes/2);
    const auto displayReserve=std::min(1024*MiB,budget/4);
    constexpr auto workspaceReserve=256*MiB;
    if(budget<=displayReserve+workspaceReserve ||
       snapshot.privateBytes>budget-displayReserve-workspaceReserve ||
       additionalBytes>budget-displayReserve-workspaceReserve-snapshot.privateBytes ||
       snapshot.availableCommit<workspaceReserve || additionalBytes>snapshot.availableCommit-workspaceReserve ||
       snapshot.availablePhysical<workspaceReserve || additionalBytes>snapshot.availablePhysical-workspaceReserve)
        throw MemoryBudgetExceeded("画像の追加に必要なメモリ予算を超えます。不要な画像タブを閉じて、もう一度お試しください。");
}
InputMemoryScope::InputMemoryScope(InputMemoryCheck check):previous_(currentCheck){
    if(!currentCheck)currentCheck=check;
}
InputMemoryScope::~InputMemoryScope(){currentCheck=previous_;}
void checkInputAllocation(std::size_t bytes){if(currentCheck)currentCheck(bytes);}
}
