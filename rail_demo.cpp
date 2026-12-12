#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>
using std::string;
#include "fem1d_lagrange.hpp"

double heat(double) { return 1.; }
int main() {
    constexpr int n = 9;
    double nodes[n], shifted[n], a[n*n], m[n*n], b[n], c[n*n], v[n*n], d[n];
    for (int j = 0; j < n; ++j) {
        nodes[j] = j * 0.125;
        shifted[j] = 35184372088832. + nodes[j];
    }
    fem1d_lagrange_stiffness(n, nodes, 12, heat, a, m, b);
    fem1d_lagrange_stiffness(n, shifted, 12, heat, c, v, d);
    double gap = 0, scale = 0;
    for (int k = 0; k < n*n; ++k) {
        gap = std::max(gap, std::abs(a[k] - c[k]));
        scale = std::max(scale, std::abs(a[k]));
    }
    std::cout << std::setprecision(10) << "relative stiffness gap: " << gap / scale << '\n';
}
