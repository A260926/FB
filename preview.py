from warnings import catch_warnings

import numpy as np

from jqmcvi.base import davisbouldin, dunn, dunn_fast

groups = [np.array([[0.], [1.]]), np.array([[1.], [5.]])]
points = np.concatenate(groups)
labels = np.array(["warm", "warm", "cool", "cool"])
print("shared swatch: Dunn list={:.8g}, Dunn labeled={:.8g}".format(
    dunn(groups), dunn_fast(points, labels)))
far = [np.array([[0.], [2.]]), np.array([[9_000_000.], [9_000_003.]])]
print("converted units: Dunn={:.8g}".format(dunn(far)))
prototypes = np.array([[0.], [0.], [4.]])
groups = [np.array([[0.]]), np.array([[0.], [0.]]), np.array([[3.], [5.]])]
with catch_warnings(record=True):
    print("repeated prototypes: DB={:.8g}".format(davisbouldin(groups, prototypes)))
