#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <new>
#include <string>
#include "ezc3d/Data.h"
#include "ezc3d/Header.h"
#include "ezc3d/ezc3d.h"

static bool trackAllocations;
static std::size_t allocations;

void *operator new(std::size_t size) {
  void *value = std::malloc(size == 0 ? 1 : size);
  if (!value)
    throw std::bad_alloc();
  allocations += trackAllocations;
  return value;
}

void *operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void *value) noexcept { std::free(value); }
void operator delete[](void *value) noexcept { std::free(value); }

int main(int argc, char **argv) {
  if (argc != 3)
    return 2;
  const std::string path(argv[1]);
  trackAllocations = true;
  ezc3d::c3d recording(path);
  trackAllocations = false;
  std::cout << recording.data().nbFrames() << ' ' << recording.header().nb3dPoints()
            << ' ' << recording.header().nbAnalogs() << ' '
            << recording.header().nbAnalogByFrame() << ' ' << allocations << '\n';
  if (std::string(argv[2]) == "--counts")
    return 0;
  recording.write(argv[2]);
  std::cout << std::setprecision(17);
  for (const auto &frame : recording.data().frames()) {
    for (const auto &point : frame.points().points()) {
      unsigned mask = 0;
      for (unsigned i = 0; i < point.cameraMask().size() && i < 7; ++i)
        if (point.cameraMask()[i])
          mask |= 1u << i;
      std::cout << "P " << point.x() << ' ' << point.y() << ' ' << point.z() << ' '
                << point.residual() << ' ' << mask << '\n';
    }
    for (const auto &subframe : frame.analogs().subframes())
      for (const auto &channel : subframe.channels())
        std::cout << "A " << channel.data() << '\n';
  }
}
