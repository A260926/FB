#include "nh_hall.hpp"
#include <cassert>
#include <cmath>

int main() {
    nh_ugens::NHHall<> hall(48000);
    assert(hall.m_initialization_was_successful);
    double left = 0, right = 0;
    for (int i = 0; i < 12000; ++i) {
        auto y = hall.process(i == 4 ? 1.0f : 0.0f, 0.0f);
        assert(std::isfinite(y[0]) && std::isfinite(y[1]));
        left += y[0]*y[0];
        right += y[1]*y[1];
    }
    assert(left > 1e-6 && right > 1e-6);
}
