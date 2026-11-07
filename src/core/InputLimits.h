#pragma once
#include <cstddef>

namespace aldibas {
// Separate admission limits. These do not represent a process-wide memory budget.
inline constexpr std::size_t MaxImageBytes=2ull*1024*1024*1024;
inline constexpr std::size_t MaxEncodedInputBytes=2ull*1024*1024*1024;
inline constexpr std::size_t MaxClipboardPayloadBytes=2ull*1024*1024*1024;
}
