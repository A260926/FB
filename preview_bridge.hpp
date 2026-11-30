#pragma once
// Link-time bridge between the original surface CLI and the volumetric
// preview. Keeping it out of the fixed task_support/transport.hpp interface
// lets the single-file baseline build (tinykaboom.cpp only, as used by
// task_support/baseline.cpp) still link: the pointer is a C++17 inline
// variable (one program-wide object, null-initialized) and volume_preview.cpp
// registers the real entry point before main runs.
#include <string>

namespace transport {
inline void (*write_transport_preview_ptr)(const std::string& path,
                                           double albedo) = nullptr;
}  // namespace transport
