import time

import numpy as np

from svgpathtools import Arc, Line, Path
from svgpathtools.path import transform

matrix = np.array([[0.75, 1.4, 20.0], [1.1, 0.4, -6.0], [0.0, 0.0, 1.0]])
base = Arc(0j, 22+8j, 38, False, True, 12+4j)
changed = transform(base, matrix)
def screen(z):
    return complex(*(matrix @ [z.real, z.imag, 1])[:2])
error = abs(changed.point(0.5) - screen(base.point(0.5)))
print(f"midpoint error {error:.6f}; sweep {base.sweep} -> {changed.sweep}")
points = []
for i in range(160):
    start = i * (12+4j)
    arc = Arc(start, 22+8j, 38, False, True, start + (12+4j))
    points.append(arc)
    points.append(Line(arc.end, arc.end+8j))
panel = Path(*points)
tick = time.process_time()
for _ in range(12):
    out = transform(panel, matrix)
print(f"segments {len(out)}; cpu {time.process_time()-tick:.4f}s")
