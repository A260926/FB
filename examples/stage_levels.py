from pathlib import Path
import sys
import time
import warnings

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import numpy as np
from astroML.density_estimation import bayesian_blocks

warnings.filterwarnings("ignore", category=DeprecationWarning)
rng = np.random.default_rng(99023)
t = np.arange(36.)
x = np.repeat([-3., 5., -1.], 12) + (np.arange(36) % 5)*0.25
noise = rng.choice([.25,.5,2.1], len(x))
x[4::7] += 6
noise[4::7] = 3.
order = rng.permutation(len(t))
def estimate(t,x,noise):
    return bayesian_blocks(t, x, noise, fitness='measures', p0=.12)
print("ordered breaks", estimate(t,x,noise))
print("shuffled breaks", estimate(t[order],x[order],noise[order]))
print("shifted breaks", estimate(t,x+2.0**32,noise))
samples = np.arange(1600.)
values = np.repeat([-1.,6.,2.,-4.], 400)
begin = time.process_time()
estimate(samples, values, np.resize(noise, len(samples)))
print("batch CPU seconds", time.process_time()-begin)
