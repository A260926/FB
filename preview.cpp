#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <type_traits>
#include "fast_gaussian_blur_template.h"
int main() {
    float source[] = {1e8f, .25f, .5f, .75f, 1.f, 1.25f, 1.5f, 1.75f};
    float target[8] = {};
    float *input = source, *output = target;
    fast_gaussian_blur<float, 3, kWrap>(input, output, 4, 2, 1, .04f);
    std::printf("low samples after zero radius: %.2f %.2f %.2f\n", output[1], output[2], output[3]);
}
