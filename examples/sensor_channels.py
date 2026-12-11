"""Mutual information between logged sensor channels.

The logger stores raw 12-bit ADC counts (mid-scale bias around 2048) and a
host timestamp in epoch seconds.  Feature screening runs ``ee.mi`` on these
columns as they come out of the log, and sometimes after converting counts
to volts or removing the bias.  All three views describe the same signals.
"""
import resource
import warnings

import numpy as np

from npeet import entropy_estimators as ee


def cpu_seconds():
    r = resource.getrusage(resource.RUSAGE_SELF)
    return r.ru_utime + r.ru_stime


def main():
    rng = np.random.default_rng(7)
    np.random.seed(7)
    n = 6000

    # two coupled channels: shared slow component + independent jitter
    common = rng.normal(size=n)
    a = np.round(2048 + 3.0 * common + rng.normal(size=n))
    b = np.round(2048 + 3.0 * common + rng.normal(size=n))
    # an unrelated channel recorded by the same ADC
    c = np.round(2048 + 3.0 * rng.normal(size=n))

    views = {
        "counts": (a, b, c),
        "volts": (a * 3.3 / 4096, b * 3.3 / 4096, c * 3.3 / 4096),
        "debiased": (a - 2048, b - 2048, c - 2048),
    }
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        for name, (u, v, w) in views.items():
            print(f"{name:9s} mi(a,b)={ee.mi(u, v):.4f} bits   mi(a,c)={ee.mi(u, w):.4f} bits")

        # analog front-end temperature vs. a scaled copy of the same log
        t = rng.normal(size=(n, 1))
        s = 0.8 * t + 0.6 * rng.normal(size=(n, 1))
        for scale in (1.0, 1e3, 1e5):
            print(f"temperature x{scale:g}: mi={ee.mi(scale * t, scale * s):.4f} bits")

        # nightly batch: a day of samples, shift-start timestamp vs. station pressure (Pa, 5 hPa steps)
        m = 100000
        day = np.sort(rng.integers(0, 86400, m)).astype(float)
        shift = 1.7e9 + np.floor(day / 21600) * 21600
        pres = 500.0 * np.round((1013 + 4.0 * np.sin(day / 86400 * 2 * np.pi) + 1.5 * rng.normal(size=m)) / 5)
        t0 = cpu_seconds()
        val = ee.mi(shift, pres)
        print(f"nightly mi(shift, pressure)={val:.4f} bits  cpu={cpu_seconds() - t0:.2f}s")


if __name__ == "__main__":
    main()
