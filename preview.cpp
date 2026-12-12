#include <cstddef>
#include "resampler.h"
#include <cstdio>
int main() {
  const float rows[] = {1.f, 3.f, 9.f};
  const float shifts[] = {0.5f, 5.5f, 10.5f};
  for (float shift : shifts) {
    Resampler r(1, 3, 1, 3, Resampler::BOUNDARY_REFLECT, 0, 0, "tent", nullptr, nullptr, 1, 1, 0, shift);
    for (const float &row : rows) r.put_line(&row);
    const float *top = r.get_line();
    std::printf("shift=%.1f top=%.3f\n", shift, top ? *top : -1.f);
  }
}
