"""
Speckle cleanup benchmark for cc3d.dust.

Builds a speckled binary volume (one solid block plus random
single-voxel noise), runs cc3d.dust on it and reports wall time and
how far the process high-water mark moved during the call. Also runs
dust on a small signed label volume and prints the returned dtype.

Usage: python benchmarks/dust_noise.py [size] [density] [connectivity]
"""
import os
import resource
import sys
import time

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import cc3d


def maxrss_mib():
  r = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
  if sys.platform == "darwin":
    return r / 2**20
  return r / 2**10


def speckled(n, density, seed=1):
  rng = np.random.default_rng(seed)
  img = np.empty((n, n, n), dtype=np.uint8)
  for z in range(n):
    img[z] = rng.random((n, n)) < density
  img[: n // 4, : n // 4, : n // 4] = 1
  return img


def main():
  n = int(sys.argv[1]) if len(sys.argv) > 1 else 256
  density = float(sys.argv[2]) if len(sys.argv) > 2 else 0.2
  connectivity = int(sys.argv[3]) if len(sys.argv) > 3 else 6

  img = speckled(n, density)
  before = maxrss_mib()
  t0 = time.perf_counter()
  out, N = cc3d.dust(img, threshold=5, connectivity=connectivity, return_N=True)
  elapsed = time.perf_counter() - t0
  grew = maxrss_mib() - before

  print(f"input: {img.shape} {img.dtype} {img.nbytes / 2**20:.1f} MiB")
  print(f"dust: {elapsed:.3f} s, kept {N} components, {int(np.count_nonzero(out))} voxels")
  print(f"high-water mark grew by {grew:.1f} MiB ({grew / (img.nbytes / 2**20):.1f}x input)")

  labels = np.zeros((32, 32, 32), dtype=np.int32)
  labels[2:10, 2:10, 2:10] = -7
  labels[20:30, 20:30, 20:30] = 9
  res = cc3d.dust(labels, threshold=4)
  print(f"signed labels: in {labels.dtype} -> out {res.dtype}, min {res.min()}, max {res.max()}")


if __name__ == "__main__":
  main()
