#include "Lerc_c_api.h"
#include <array>
#include <iomanip>
#include <iostream>

int main()
{
  const double sentinel = -9999.9;
  const unsigned char missing = 1;
  const float inputs[] = {12.f, float(sentinel), 13.f, 14.f, 15.f, 21.f};
  std::array<unsigned char, 4096> blob;
  blob.fill(0x96);
  unsigned count = 0;
  if (lerc_encode_4D(inputs, 6, 2, 3, 1, 1, 0, nullptr, 0.1, blob.data(),
                     blob.size(), &count, &missing, &sentinel))
    return 1;
  unsigned char used = 0;
  double nd = 0, decoded[6] = {};
  if (lerc_decodeToDouble_4D(blob.data(), count, 0, nullptr, 2, 3, 1, 1, decoded, &used, &nd))
    return 2;
  std::cout << std::setprecision(16) << "declared noData " << nd
            << ", decoded sample " << decoded[1] << "\n";
  std::cout << "encoded " << count << " bytes, guard fill at capacity tail "
            << int(blob.back()) << " (initialized as 150)\n";
}
