import numpy as np

from calibrateml import platt_scale

observed = np.array([0, 0, 0, 1, 0, 1, 1, 1])
raw = np.array([10, 11, 12, 13, 14, 15, 16, 17], dtype=float)
shifted = 1e6 + 8 * raw
cal = platt_scale(observed, raw)
shifted_cal = platt_scale(observed, shifted)
probe = np.array([10., 12., 15., 17.])
print("native scale:", np.array2string(cal(probe), precision=8))
print("alternative export:", np.array2string(shifted_cal(1e6 + 8 * probe), precision=8))
same_score = platt_scale([1, 0, 1, 1], [13., 13., 13., 13.])
print("constant input:", np.array2string(same_score([13., 14.]), precision=8))
