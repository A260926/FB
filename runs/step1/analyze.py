import math, os
base = "/Volumes/UserFBWorkspace/questions/FS650FA5B20E56U70571R1211E607A0C90/attempts/20261210T173553923407Z/repo/runs/step1"
N = 200
dt = 0.002
for rk in ["ssprk3", "33", "44"]:
    d = os.path.join(base, rk)
    rows = [l.split() for l in open(os.path.join(d, "op.dat")) if l.strip()]
    final = [float(r[2]) for r in rows]
    mean = sum(final) / N
    err2 = 0.0
    for i, v in enumerate(final):
        xe = math.sin(2 * math.pi * (i / N - dt))
        err2 += (v - xe) ** 2
    l2 = math.sqrt(err2 / N)
    print(f"{rk:7s} mean={mean:.6e} single-step L2={l2:.6e}")
