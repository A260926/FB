"""Nightly coverage export, reduced to the h3 calls it makes.

Service areas are stored as compacted hex-string cell sets. The export
expands them to the delivery resolution, rebuilds the compacted form, and
computes pickup rings around depots. The same work is repeated through the
integer memoryview API for comparison.

    python bench/coverage_strings.py [scale]
"""
import resource
import sys
import time

import h3
import h3.api.memview_int as h3mv


def cpu():
    r = resource.getrusage(resource.RUSAGE_SELF)
    return r.ru_utime + r.ru_stime


def peak_mib():
    v = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
    return v / 2**20 if sys.platform == 'darwin' else v / 2**10


DEPOTS = [
    (31.2304, 121.4737),
    (22.5431, 114.0579),
    (39.9042, 116.4074),
    (30.5728, 104.0668),
]


def service_areas(scale):
    areas = []
    for lat, lng in DEPOTS:
        center = h3.latlng_to_cell(lat, lng, 5)
        areas.extend(h3.grid_disk(center, scale))
    return sorted(set(areas))


def timed(label, fn, *args):
    t = cpu()
    out = fn(*args)
    dt = cpu() - t
    print(f'{label:<28} {dt:8.3f} s cpu   n={len(out):>9}   peak {peak_mib():7.1f} MiB')
    return out, dt


def main():
    scale = int(sys.argv[1]) if len(sys.argv) > 1 else 1
    coarse = service_areas(scale)
    print(f'{len(coarse)} res-5 service-area cells')

    fine, a = timed('str  uncompact -> res 10', h3.uncompact_cells, coarse, 10)
    back, b = timed('str  compact', h3.compact_cells, fine)
    depot = h3.latlng_to_cell(DEPOTS[0][0], DEPOTS[0][1], 10)
    ring, c = timed('str  grid_disk k=300', h3.grid_disk, depot, 300)

    import numpy as np
    coarse_i = np.array([h3.str_to_int(x) for x in coarse], dtype=np.uint64)
    fine_i, a2 = timed('int  uncompact -> res 10', h3mv.uncompact_cells, coarse_i, 10)
    _, b2 = timed('int  compact', h3mv.compact_cells, fine_i)
    _, c2 = timed('int  grid_disk k=300', h3mv.grid_disk, h3.str_to_int(depot), 300)

    print(f'str/int cpu ratio: uncompact {a / max(a2, 1e-9):.1f}x  '
          f'compact {b / max(b2, 1e-9):.1f}x  grid_disk {c / max(c2, 1e-9):.1f}x')
    print(f'peak RSS {peak_mib():.1f} MiB')


if __name__ == '__main__':
    main()
