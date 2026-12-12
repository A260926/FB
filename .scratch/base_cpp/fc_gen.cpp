/*
  fc_gen: synthetic point sets for trying out fc_batch.

    fc_gen <n> <dim> <seed> [group-id]   > points.csv

  Writes n points of dimension dim: a few dozen elongated Gaussian blobs
  scattered over a square field, as CSV rows "group,x0,x1,...".
*/
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <vector>

int main(int argc, char ** argv) {
  if (argc < 4) {
    std::fprintf(stderr, "usage: %s <n> <dim> <seed> [group-id]\n", argv[0]);
    return 2;
  }
  long n = std::atol(argv[1]);
  int dim = std::atoi(argv[2]);
  unsigned long seed = std::strtoul(argv[3], nullptr, 10);
  std::string gid = argc > 4 ? argv[4] : "g0";
  std::mt19937_64 rng(seed);
  std::normal_distribution<double> gauss(0.0, 1.0);
  std::uniform_real_distribution<double> unif(0.0, 1000.0);

  const int nblobs = 40;
  std::vector<double> centre(nblobs * dim), scale(nblobs * dim);
  for (int b = 0; b < nblobs; ++b)
    for (int k = 0; k < dim; ++k) {
      centre[b*dim+k] = unif(rng);
      scale[b*dim+k] = 2.0 + 18.0 * (unif(rng) / 1000.0);
    }
  for (long i = 0; i < n; ++i) {
    int b = static_cast<int>(rng() % nblobs);
    std::printf("%s", gid.c_str());
    for (int k = 0; k < dim; ++k)
      std::printf(",%.6f", centre[b*dim+k] + scale[b*dim+k] * gauss(rng));
    std::printf("\n");
  }
  return 0;
}
