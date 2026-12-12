import numpy as np
from time import process_time
from geom_median.numpy import compute_geometric_median

xy = np.array([[-1., 0.], [4., 0.], [0., 0.], [0., 0.]])
weights = np.array([4., 1., 1., 1.])
for unit in (1., 2.**-30):
    fit = compute_geometric_median(unit * xy, weights, maxiter=100)
    print(f"unit {unit:g}: coordinate {fit.median[0] / unit:.10g}, expected -1")

d = np.tile(np.array([[2., 0.], [0., 7.], [-6., -8.]]), (320, 1))
w = np.tile(np.array([3., 4., 5.]), 320)
started = process_time()
fit = compute_geometric_median(d, w, maxiter=68, ftol=0.)
print(f"repeated survey fit: {fit.median} CPU={process_time() - started:.6f}s")
