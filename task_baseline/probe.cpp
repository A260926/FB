#include "Mesh2D.h"
#include <cassert>
#include <cmath>

int main() {
    stk::Mesh2D m(5, 4);
    m.setInputPosition(0.4, 0.3);
    m.noteOn(220.0, 0.75);
    double energy = 0.0;
    for (int i = 0; i < 180; ++i) {
        const auto y = m.tick();
        assert(std::isfinite(y));
        energy += y*y;
    }
    assert(energy > 0.0);
    m.clear();
    for (int i = 0; i < 17; ++i) assert(m.tick() == 0.0);
}
