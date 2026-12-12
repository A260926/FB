import numpy as np
from arch.unitroot import VarianceRatio

positions = np.cumsum([0., 2., -1., 3., 0., -2., 1., 3., -1., 3., 2., 0., -3.])
for power in (0, -340):
    sample = np.ldexp(positions, power)
    with np.errstate(all="ignore"):
        try:
            trial = VarianceRatio(sample, lags=4)
            print("unit exponent", power, "ratio", trial.vr, "stat", trial.stat)
        except ValueError as error:
            print("unit exponent", power, "result rejected", type(error).__name__)
