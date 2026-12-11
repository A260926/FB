#!/usr/bin/env python3
# Generates a 1D-drying wall deck in mm/day units, the exact unit-scaled twin
# of gen_ref.py metre/day decks, for cross-unit verification on refined meshes.
import sys


def gen(path, nx, nsteps, deltat_day, outname):
    L_mm = 100.0          # 0.1 m = 100 mm
    dy_mm = 3.33333333333
    dx = L_mm / nx
    nnodes = 2 * (nx + 1)
    nelem = nx
    lines = []
    lines.append(outname)
    lines.append("refined drying wall, millimetres / days")
    lines.append(f"transienttransport nsteps {nsteps} deltat {deltat_day:.16g} alpha 0.5 rtolf 1e-10 maxiter 100 smtype 1 manrmsteps 1 nmodules 0")
    lines.append("domain mass1transfer")
    lines.append(f"OutputManager tsteps_out {{{nsteps}}} dofman_all")
    lines.append(f"ndofman {nnodes} nelem {nelem} ncrosssect 1 nmat 1 nbc 1 nic 1 nltf 1 nset 2")

    n = 1
    for i in range(nx + 1):
        lines.append(f"node {n} coords 3 {(i * dx):.16g} 0 0.0")
        n += 1
    for i in range(nx + 1):
        lines.append(f"node {n} coords 3 {(i * dx):.16g} {dy_mm:.16g} 0.0")
        n += 1

    for i in range(nx):
        lines.append(f"quad1mt {i + 1} nodes 4 {i+1} {i+2} {nx+3+i} {nx+2+i}")

    lines.append(f"Set 1 elementranges {{(1 {nelem})}}")
    lines.append(f"Set 2 nodes 2 {nx + 1} {2 * nx + 2}")
    lines.append(f"SimpleTransportCS 1 mat 1 set 1 thickness {dy_mm:.16g}")
    # C1 in mm/day = 1000x the m/day value (3e-5 -> 30)
    lines.append("bazantnajjarmoisturemat 1 d 2400. C1 30 alpha0 0.05 hC 0.78 n 14")
    lines.append("BoundaryCondition 1 loadTimeFunction 1 dofs 1 14 values 1 1.0 set 2")
    lines.append("InitialCondition 1 Conditions 1 u 1.0 dofs 1 14 set 1")
    lines.append("PiecewiseLinFunction 1 t 3 -60 0.0 1.2 f(t) 3 1.0 1.0 0.55")

    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")


if __name__ == "__main__":
    gen(sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), float(sys.argv[4]), sys.argv[5])
