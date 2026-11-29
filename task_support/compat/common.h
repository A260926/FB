// Compiler support for TinyInst's diagnostic macros; no instrumentation code.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#define WARN(...) do { std::fprintf(stderr, __VA_ARGS__); std::fputc('\n',stderr); } while(0)
#define FATAL(...) do { std::fprintf(stderr, __VA_ARGS__); std::fputc('\n',stderr); std::abort(); } while(0)
