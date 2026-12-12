import numpy as np
from deming_regression import deming_regression

x = np.array([0, 1, 2, 6, 9], dtype=float)
y = np.array([1, 2, 4, 9, 13], dtype=float)
print("standard=", deming_regression(x, y, 0.6, 0.9), sep="")
with np.errstate(all="ignore"):
    print("scaled=", deming_regression(1e120 * x, 1e-100 * y, 0.6e120, 0.9e-100), sep="")
