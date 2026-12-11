"""Generate a few large space-filling designs and report what they cost.

Run from the repository root:

    python examples/large_designs.py

Each section runs in a fresh subprocess so that the reported peak memory
belongs to that call only.
"""

from __future__ import annotations

import json
import os
import resource
import subprocess
import sys
import time


ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def _peak_rss_bytes() -> int:
    peak = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
    return peak if sys.platform == "darwin" else peak * 1024


def _child(task: str) -> None:
    import numpy as np

    from pydoe import lhs, maximin_design

    out = {}
    base = _peak_rss_bytes()
    t0 = time.process_time()
    if task == "corr":
        rows = []
        for n_factors in (4, 12, 24):
            vals = []
            for iterations in (1, 10, 50):
                H = lhs(
                    n_factors,
                    samples=200,
                    criterion="correlation",
                    iterations=iterations,
                    seed=2024,
                )
                R = np.corrcoef(H.T)
                vals.append(float(np.max(np.abs(R - np.eye(n_factors)))))
            rows.append({"factors": n_factors, "max_abs_corr": vals})
        out["rows"] = rows
    elif task == "maximin_design":
        D = maximin_design(2000, 6, iterations=250, seed=7)
        out["shape"] = list(D.shape)
    elif task == "lhs_maximin":
        H = lhs(5, samples=5000, criterion="maximin", iterations=3, seed=7)
        out["shape"] = list(H.shape)
    out["cpu_s"] = time.process_time() - t0
    out["peak_rss_delta_mib"] = (_peak_rss_bytes() - base) / 2**20
    print(json.dumps(out))


def main() -> None:
    if len(sys.argv) > 1:
        _child(sys.argv[1])
        return
    env = dict(os.environ)
    env["PYTHONPATH"] = ROOT + os.pathsep + env.get("PYTHONPATH", "")
    for task in ("corr", "maximin_design", "lhs_maximin"):
        res = subprocess.run(
            [sys.executable, os.path.abspath(__file__), task],
            capture_output=True,
            text=True,
            env=env,
            check=True,
        )
        data = json.loads(res.stdout.strip().splitlines()[-1])
        print(f"== {task}")
        if task == "corr":
            print("   iterations:        1        10        50")
            for row in data["rows"]:
                vals = "  ".join(f"{v:8.4f}" for v in row["max_abs_corr"])
                print(f"   {row['factors']:3d} factors: {vals}")
        else:
            print(f"   shape={data['shape']}")
        print(
            f"   cpu={data['cpu_s']:.3f}s "
            f"peak_rss_delta={data['peak_rss_delta_mib']:.1f} MiB"
        )


if __name__ == "__main__":
    main()
