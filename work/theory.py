#!/usr/bin/env python3
# Exact discrete Gaussian equilibrium for the 27pt stencil between
# neutral (natural Neumann) flat walls normal to z.
#
# H = sum_z 0.5 phi (A - kappa L27) phi,  <phi phi> = kT (A - kappa L27)^-1
#
# Eigenvectors: periodic DFT in x,y; DCT cosine modes in z (the ghost
# substitution phi(0)=phi(1) makes the cosine modes exact eigenvectors
# even for the 27pt stencil, with the same eigenvalue factor 1+2cos(kz)).
import math
import sys

def theory(nx, ny, nz, A, kappa, kT):
    # weights per plane
    acc = [0.0] * nz
    bulk = 0.0
    for mx in range(nx):
        kx = 2.0 * math.pi * mx / nx
        fx = 1.0 / nx                      # |e_x|^2 (sum over all modes)
        sx = 1.0 + 2.0 * math.cos(kx)
        for my in range(ny):
            ky = 2.0 * math.pi * my / ny
            fy = 1.0 / ny
            sy = 1.0 + 2.0 * math.cos(ky)
            for mz in range(nz):
                kz = math.pi * mz / nz
                sz = 1.0 + 2.0 * math.cos(kz)
                q2 = (27.0 - sx * sy * sz) / 9.0
                w = kT / (A + kappa * q2)
                fz0 = 1.0 / nz
                bulk += fx * fy * fz0 * w
                if mz == 0:
                    for z in range(nz):
                        acc[z] += fx * fy * fz0 * w
                else:
                    fz = 2.0 / nz
                    for z in range(nz):
                        c = math.cos(kz * (z + 0.5))
                        acc[z] += fx * fy * fz * c * c * w
    return acc, bulk

if __name__ == "__main__":
    nx = ny = 16
    nz = 32
    A = 0.01
    kappa = 0.04
    kT = 0.0001
    acc, bulk = theory(nx, ny, nz, A, kappa, kT)
    print("bulk (periodic-mode average) = %.6e" % bulk)
    for z in range(nz):
        tag = ""
        if z in (0, 1, nz - 2, nz - 1):
            tag = "  ratio %.4f" % (acc[z] / bulk)
        print("plane %2d  theory <phi^2> = %.6e%s" % (z + 1, acc[z], tag))
