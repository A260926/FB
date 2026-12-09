#!/usr/bin/env python3
"""Grid study for the smooth test cases (3: periodic isentropic vortex,
4: density blob leaving through open boundaries).

Runs the hydro binary at several resolutions, reads the final state dump and
prints the L1 density error against the translated exact profile plus the
observed order between consecutive resolutions.
"""
import argparse, math, os, struct, subprocess, sys, tempfile
from array import array

L = 10.0
EPS = 5.0
GAMMA = 1.4


def exact_rho(x, y, xc, yc):
    dx = x - xc
    dy = y - yc
    dx -= L * round(dx / L)
    dy -= L * round(dy / L)
    r2 = dx * dx + dy * dy
    f = math.exp(0.5 * (1.0 - r2))
    tt = 1.0 - (GAMMA - 1.0) * EPS * EPS / (8.0 * GAMMA * math.pi * math.pi) * f * f
    return tt ** (1.0 / (GAMMA - 1.0))


def exact_blob(x, y, xc, yc):
    r2 = (x - xc) ** 2 + (y - yc) ** 2
    return 1.0 + 0.5 * math.exp(-0.5 * r2)


def read_dump(path):
    with open(path, "rb") as fd:
        head = fd.readline().split()
        nx, ny, nvar = int(head[1]), int(head[2]), int(head[3])
        t, nstep = float(head[4]), int(head[5])
        data = array("d")
        data.frombytes(fd.read())
    if len(data) != nx * ny * nvar:
        raise SystemExit("short dump %s" % path)
    return nx, ny, nvar, t, nstep, data


def run(binary, case, n, tend, workdir):
    bc = 3 if case == 3 else 2
    dump = os.path.join(workdir, "dump_%d_%d.bin" % (case, n))
    nml = os.path.join(workdir, "in_%d_%d.nml" % (case, n))
    with open(nml, "w") as fd:
        fd.write("&RUN\ntend=%g\ndumpfile=%s\n/\n&MESH\nnx=%d\nny=%d\ndx=%.17g\n"
                 "boundary_left=%d\nboundary_right=%d\nboundary_down=%d\nboundary_up=%d\n"
                 "testcase=%d\n/\n&HYDRO\ncourant_factor=0.8\nniter_riemann=10\n/\n"
                 % (tend, dump, n, n, L / n, bc, bc, bc, bc, case))
    out = subprocess.run([binary, "-i", nml], capture_output=True, text=True)
    if out.returncode != 0 or not os.path.exists(dump):
        sys.stderr.write(out.stdout[-2000:] + out.stderr[-4000:])
        raise SystemExit("run failed for n=%d (rc=%d)" % (n, out.returncode))
    return read_dump(dump)


def l1_error(case, nx, ny, t, data):
    h = L / nx
    err = 0.0
    for j in range(ny):
        y = (j + 0.5) * h
        row = j * nx
        for i in range(nx):
            x = (i + 0.5) * h
            if case == 3:
                ex = exact_rho(x, y, 0.5 * L + t, 0.5 * L + t)
            else:
                ex = exact_blob(x, y, 0.6 * L + t, 0.4 * L - t)
            err += abs(data[row + i] - ex)
    return err * h * h


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", default=os.path.join(os.path.dirname(__file__), "..", "build", "hydro"))
    ap.add_argument("--case", type=int, default=3, choices=(3, 4))
    ap.add_argument("--tend", type=float, default=None)
    ap.add_argument("sizes", nargs="*", type=int, default=[32, 64, 128])
    a = ap.parse_args()
    with tempfile.TemporaryDirectory() as wd:
        prev = None
        for n in a.sizes:
            nx, ny, nvar, t, nstep, data = run(os.path.abspath(a.bin), a.case, n, a.tend if a.tend else (2.0 if a.case == 3 else 3.0), wd)
            e = l1_error(a.case, nx, ny, t, data)
            line = "n=%4d steps=%5d t=%.4f L1(rho)=%.4e" % (n, nstep, t, e)
            if prev:
                line += " order=%.2f" % (math.log(prev[1] / e) / math.log(n / prev[0]))
            print(line)
            prev = (n, e)


if __name__ == "__main__":
    main()
