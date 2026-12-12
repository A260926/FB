import numpy as np

from pyloudnorm import Meter

rate = 8000
audio = np.full(3750, 0.06)
audio[3200:] = 0.60
meter = Meter(rate, filter_class="custom")
partial = meter.integrated_loudness(audio)
print(f"tail excerpt: windows={len(meter.blockwise_loudness)} LUFS={partial:.6f}")

samples = np.arange(4 * rate + 41)
audio = np.cos(2 * np.pi * 440 * samples / rate) * np.where(samples < 2 * rate, 0.01, 0.10)
meter.loudness_range(audio)
print(f"range excerpt: windows={len(meter.blockwise_loudness)}")
