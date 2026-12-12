#include "gcem.hpp"

#include <cmath>
#include <iomanip>
#include <iostream>

int main() {
  volatile double small = 1e-30;
  volatile double huge = -1e160;
  volatile double boundary = std::nextafter(1., 2.);
  std::cout << std::setprecision(16)
            << "asinh small " << gcem::asinh(small) << ", libm " << std::asinh(small) << "\n"
            << "atanh small " << gcem::atanh(small) << ", libm " << std::atanh(small) << "\n"
            << "asinh large negative " << gcem::asinh(huge) << ", libm " << std::asinh(huge) << "\n"
            << "acosh near one " << gcem::acosh(boundary) << ", libm " << std::acosh(boundary) << "\n";
}
