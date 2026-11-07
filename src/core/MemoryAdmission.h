#pragma once
#include <cstddef>
#include <cstdint>
#include <stdexcept>

namespace aldibas {
struct MemoryBudgetExceeded : std::length_error {
    using std::length_error::length_error;
};
struct MemorySnapshot {
    std::uint64_t privateBytes{},physicalBytes{},availablePhysical{},availableCommit{};
};
void checkMemoryAdmission(const MemorySnapshot& snapshot,std::size_t additionalBytes);
using InputMemoryCheck=void(*)(std::size_t);
// Input operations are synchronous on the UI thread. Nested scopes retain
// the outer operation's check, including a deterministic test provider.
class InputMemoryScope {
public:
    explicit InputMemoryScope(InputMemoryCheck check);
    ~InputMemoryScope();
    InputMemoryScope(const InputMemoryScope&)=delete;
    InputMemoryScope& operator=(const InputMemoryScope&)=delete;
private:
    InputMemoryCheck previous_;
};
void checkInputAllocation(std::size_t bytes);
}
