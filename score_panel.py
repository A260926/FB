import itertools
import numpy as np
import pandas as pd
import pingouin as pg

scores = np.array([
    [8, 8.5, 8.25],
    [7, 7.25, 7],
    [5.5, 6.25, 6],
    [9, 9.25, 9.5],
    [7.75, 8.75, 8.25],
    [4, 5.25, 4.5],
])
items, reviewers = zip(*itertools.product(range(scores.shape[0]), range(scores.shape[1])))
for unit in (1., 2. ** -540):
    survey = pd.DataFrame(dict(item=items, reviewer=reviewers, score=scores.ravel() * unit))
    with np.errstate(divide="ignore", invalid="ignore", over="ignore", under="ignore"):
        estimates = pg.intraclass_corr(survey, "item", "reviewer", "score")
    print("score unit", unit)
    print("ICC", estimates.ICC.tolist())
