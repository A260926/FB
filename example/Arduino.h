#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <cmath>
class Print { public: virtual size_t write(uint8_t) { return 0; } };
#define memcpy_P std::memcpy
