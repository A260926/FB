import numpy as np
from pychebfun import Chebfun

a, b = 1.20e308, 1.43e308
q = Chebfun.from_coeff([2.0, 3.0, -1.0], domain=(a, b))
midpoint = a + (b - a) / 2
with np.errstate(over="ignore", invalid="ignore"):
    got = q(np.array([a, midpoint, b]))
print("mapped values", got, "expected [-2, 3, 4]")
