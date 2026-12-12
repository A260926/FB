from pathlib import Path
import sys
from time import process_time

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import numpy as np
from filterpy.kalman import FixedLagSmoother

observations = np.cos(np.arange(1950) / 11) + np.sin(np.arange(1950) / 4) / 3
for lag in (0, 2, 22):
    pose = FixedLagSmoother(2, 1, lag)
    pose.F = np.array([[1, 0.25], [0, 0.92]])
    pose.Q = np.diag([0.02, 0.05])
    begin = process_time()
    smoothed, filtered = pose.smooth_batch(observations[:, None, None], lag)
    print('lag', lag, 'cpu', f'{process_time() - begin:.6f}',
          'maximum difference from current estimates', float(np.max(np.abs(smoothed-filtered))))
