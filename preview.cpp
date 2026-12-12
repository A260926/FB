#include <GeographicLib/TransverseMercator.hpp>
#include <ctime>
#include <iostream>

int main()
{
  const auto& tm = GeographicLib::TransverseMercator::UTM();
  for (const bool detail : {false, true}) {
    const std::clock_t start = std::clock();
    double sum = 0;
    for (int i = 0; i < 40000; ++i) {
      const double origin = i % 37;
      const double north = 50.0 + (i % 319) * 0.015;
      double x, y, gamma, scale;
      if (detail)
        tm.Forward(origin, north, origin, x, y, gamma, scale);
      else
        tm.Forward(origin, north, origin, x, y);
      sum += x + y;
    }
    std::cout << (detail ? "coordinates and factors" : "coordinates only")
              << ", CPU ms = " << 1000.0 * (std::clock()-start)/CLOCKS_PER_SEC
              << ", check = " << sum << "\n";
  }
}
