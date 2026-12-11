#!/usr/bin/env python3
"""Generate a synthetic store/item demand table (CSV, label in first column).

Usage: python3 gen_data.py <rows> <output.csv> [seed]

Columns after the label:
  0-19  continuous signals (price, promo depth, weather, distances, lags ...),
        about 4% missing
  20-24 store_id, item_id, brand_id, supplier_id, region_id (integer codes,
        long-tailed frequencies)
"""
import math
import random
import sys

N_NUM = 20
CARDS = [1800, 3000, 1200, 900, 400]


def zipf_code(rng, card, a=1.15):
    u = rng.random()
    return min(int((u ** (-1.0 / a) - 1.0) * card / 40.0), card - 1)


def main():
    n = int(sys.argv[1])
    out = sys.argv[2]
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 20261211)
    scale = [rng.uniform(0.3, 40.0) for _ in range(N_NUM)]
    eff = [[rng.gauss(0, 1) for _ in range(c)] for c in CARDS]
    with open(out, "w") as f:
        for _ in range(n):
            x = [rng.gauss(0, 1) * scale[j] for j in range(N_NUM)]
            x[3] = math.exp(rng.gauss(0, 1.2))
            x[7] = rng.randint(0, 365) + rng.random()
            c = [zipf_code(rng, card) for card in CARDS]
            y = (math.sin(x[0] / scale[0]) * x[1] / scale[1] + 0.3 * math.log1p(x[3])
                 + 0.4 * math.cos(x[7] / 58.0) + 0.6 * eff[0][c[0]] + 0.8 * eff[1][c[1]]
                 + 0.3 * eff[2][c[2]] + 0.2 * eff[3][c[3]] + rng.gauss(0, 0.7))
            cells = ["%.6g" % y]
            for j in range(N_NUM):
                cells.append("" if rng.random() < 0.04 else "%.6g" % x[j])
            cells.extend(str(v) for v in c)
            f.write(",".join(cells) + "\n")


if __name__ == "__main__":
    main()
