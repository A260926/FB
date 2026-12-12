#include <cavc/polylineintersects.hpp>
#include <cstdlib>
#include <iostream>
#include <new>

static bool measuring;
static size_t allocations;
void *operator new(size_t bytes) {
  allocations += measuring;
  if (void *p = std::malloc(bytes ? bytes : 1)) return p;
  throw std::bad_alloc();
}
void *operator new[](size_t bytes) { return ::operator new(bytes); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, size_t) noexcept { std::free(p); }
void operator delete[](void *p, size_t) noexcept { std::free(p); }

int main() {
  cavc::Polyline<double> outline;
  for (int cell = 0; cell != 19; ++cell) {
    for (int i = 0; i != 12; ++i) {
      outline.addVertex(cell * 8.0 + (i % 2 ? 3.0 : 0.0), (i * 5 % 11) / 3.0, 0.0);
    }
  }
  auto index = cavc::createApproxSpatialIndex(outline);
  std::vector<cavc::PlineIntersect<double>> hits;
  hits.reserve(4000);
  measuring = true;
  cavc::globalSelfIntersects(outline, hits, index);
  measuring = false;
  std::cout << "self_contacts=" << hits.size() << " heap_requests=" << allocations << '\n';
}
