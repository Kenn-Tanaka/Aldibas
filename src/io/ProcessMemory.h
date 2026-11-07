#pragma once
#include "core/MemoryAdmission.h"

namespace aldibas {
MemorySnapshot processMemorySnapshot();
void checkProcessInputMemory(std::size_t bytes);
}
