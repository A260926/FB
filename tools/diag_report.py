"""Small diagnostics report used when triaging summary/ess complaints.

Run from the repository root:

    python tools/diag_report.py

Part 1 prints the summary of one parameter recorded in two unit systems.
Part 2 times summary on a slowly mixing posterior and on a well mixed one.
"""

import logging
import time
import warnings

import numpy as np

import arviz as az

warnings.filterwarnings("ignore")
logging.getLogger("arviz").setLevel(logging.ERROR)


def ar1(rng, chains, draws, phi):
    eps = rng.standard_normal((chains, draws))
    out = np.empty((chains, draws))
    out[:, 0] = eps[:, 0]
    scale = np.sqrt(1.0 - phi * phi)
    for i in range(1, draws):
        out[:, i] = phi * out[:, i - 1] + scale * eps[:, i]
    return out


def unit_report(rng):
    # diffusion coefficient: posterior around 2.3e-9 m^2/s, sd ~ 4e-11
    base = ar1(rng, 4, 1500, 0.9)
    in_um2 = 2300.0 + 40.0 * base  # um^2/s
    in_si = in_um2 * 1e-12  # m^2/s
    cols = ["mcse_mean", "mcse_sd", "ess_bulk", "ess_tail", "r_hat"]
    s_um = az.summary(az.from_dict(posterior={"D": in_um2}), round_to="none")[cols]
    s_si = az.summary(az.from_dict(posterior={"D": in_si}), round_to="none")[cols]
    s_si[["mcse_mean", "mcse_sd"]] *= 1e12
    print("summary, um^2/s:")
    print(s_um.to_string())
    print("summary, m^2/s (mcse rescaled back to um^2/s):")
    print(s_si.to_string())
    for method in ("mean", "sd"):
        print(
            f"ess({method}): um^2/s={float(az.ess(in_um2, method=method)):.1f}  "
            f"m^2/s={float(az.ess(in_si, method=method)):.1f}  "
            f"relative m^2/s={float(az.ess(in_si, method=method, relative=True)):.4f}"
        )


def timing_report(rng):
    draws = 20000
    slow = {
        f"theta_{i}": np.cumsum(rng.standard_normal((4, draws)), axis=1) * 0.02
        + rng.standard_normal((4, draws))
        for i in range(6)
    }
    fast = {f"theta_{i}": rng.standard_normal((4, draws)) for i in range(6)}
    for name, post in (("slowly mixing", slow), ("well mixed", fast)):
        idata = az.from_dict(posterior=post)
        start = time.process_time()
        az.summary(idata)
        print(f"summary cpu, {name}, 6 vars x 4 x {draws}: {time.process_time() - start:.2f}s")


def main():
    rng = np.random.default_rng(20261211)
    unit_report(rng)
    timing_report(rng)


if __name__ == "__main__":
    main()
