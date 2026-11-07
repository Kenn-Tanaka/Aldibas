#pragma once
#include <cstdint>
#include <istream>
#include <vector>

namespace aldibas::detail {
// Validates the length and bounded header before allocating the complete input.
std::vector<std::uint8_t> readWebPInput(std::istream& stream,std::uint64_t length);
}
