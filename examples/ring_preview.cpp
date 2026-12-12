#include "harten_yee_tvd_scheme_1d.hpp"
#include "muscl_tvd_scheme_1d.hpp"

#include <cmath>
#include <iomanip>
#include <iostream>

template <class Scheme>
void report(const char* label, const Scheme& scheme, const Eigen::VectorXd& q) {
  const auto delta = scheme.solve(q);
  std::cout << label << " left=" << delta[0] << " right=" << delta[q.size() - 1]
            << " total_increment=" << delta.sum() << '\n';
}

int main() {
  constexpr int n = 41;
  Eigen::VectorXd wave(n);
  for (int i = 0; i < n; ++i)
    wave[i] = 0.6 + std::sin(6.283185307179586 * (i + 0.17) / n);
  std::cout << std::setprecision(12);
  report("MUSCL", cfd::MusclTvdScheme1d(0.002, 1.0 / n, -0.8, n, 1.0,
                                         1.0 / 3.0), wave);
  report("Harten–Yee", cfd::HartenYeeTvdScheme1d(0.002, 1.0 / n, -0.8, n), wave);
}
