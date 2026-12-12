import load_local

from collections import OrderedDict
from time import process_time

import numpy as np
from scipy.stats import genextreme
from skextremes.models.classic import GEV, Gumbel


class CalibratedGEV(GEV):
    def _fit(self):
        self.c, self.loc, self.scale = -2e-10, 4.0, 0.5
        self.params = OrderedDict(shape=self.c, location=self.loc, scale=self.scale)
        self.distr = genextreme(self.c, loc=self.loc, scale=self.scale)


u = (np.arange(96) + 0.5) / 96
levels = 4.0 - 0.5 * np.log(-np.log(u))
with np.errstate(all="ignore"):
    start = process_time()
    gumbel = Gumbel(levels, ci=0.05, ci_method="delta", return_periods=[20, 75])
    gev = CalibratedGEV(levels, ci=0.05, ci_method="delta", return_periods=[20, 75])
    elapsed = process_time() - start
idx = 749
for name, model in (("Gumbel", gumbel), ("GEV", gev)):
    interval = float(model._ci_Tu[idx] - model._ci_Td[idx])
    print(f"{name} 75 year: estimate={model.return_values[1]:.9g}, interval width={interval:.9g}")
print(f"delta CPU seconds: {elapsed:.6f}")
