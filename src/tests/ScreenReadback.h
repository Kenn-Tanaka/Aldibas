#pragma once
#include <windows.h>
#include <array>
#include <cstring>
namespace aldibas::test {
inline std::array<BYTE,4> screenSample16(const BYTE* pixels){WORD p[4]{};memcpy(p,pixels,8);return {BYTE((unsigned(p[2])+128)/257),BYTE((unsigned(p[1])+128)/257),BYTE((unsigned(p[0])+128)/257),BYTE((unsigned(p[3])+128)/257)};}
}
