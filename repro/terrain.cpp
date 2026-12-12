#include "heightmap.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>

int main() {
    const int w = 49, h = 35;
    std::vector<float> low, offset;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const float v = 0.5f * ((x * x + 3 * y * y + 5 * x * y) % 43);
            low.push_back(v);
            offset.push_back(v + 4194304.f);
        }
    }
    const auto a = Heightmap(w, h, low).Normalmap(0.73f);
    const auto b = Heightmap(w, h, offset).Normalmap(0.73f);
    float error = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        error = std::max(error, glm::length(a[i] - b[i]));
    }
    std::cout << "vertical datum normal difference: " << error << '\n';
}
