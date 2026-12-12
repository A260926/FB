#include <bezier/bezier.h>
#include <cmath>
#include <cstdio>

int main() {
    bezier::Bezier<3> curve({{0,0},{7,15},{4,2},{13,8}});
    double original = curve.archMidPoint(1e-7, 60);
    curve.translate(std::ldexp(1.0, 44), -std::ldexp(1.0, 44));
    double moved = curve.archMidPoint(1e-7, 60);
    std::printf("local=%.12f translated=%.12f\n", original, moved);
}
