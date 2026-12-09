# HydroC (serial)

Serial build of HydroC99_2DMpi from HydroBench/Hydro: 2D compressible Euler
equations, dimension-split Godunov scheme with MUSCL-Hancock reconstruction
and an exact iterative Riemann solver. Two ghost layers (`ExtraLayer`) per side.

Build: `make` (binary in `build/hydro`). Run: `build/hydro -i <namelist>`.

Namelist keys (subset): `nx`, `ny`, `dx`, `nxystep`, `tend`, `nstepmax`,
`courant_factor`, `niter_riemann`, `boundary_{left,right,down,up}`
(1 reflecting, 2 zero-gradient / open, any other positive value periodic),
`testcase`, `dumpfile`.

Test cases: 0 centred point explosion, 1 corner point explosion, 2 Sod tube,
3 isentropic vortex in a periodic box (domain 10x10, stream velocity (1,1)),
4 Gaussian density blob carried by a uniform stream (1,-1) towards open
boundaries.

`dumpfile` writes the final interior state: one text header line
`HYDRODUMP nx ny nvar t nstep`, then `nvar*ny*nx` little-endian doubles
(variable-major, then row, then column; variables rho, rho*u, rho*v, E).

`tools/vortex_study.py` runs test case 3 or 4 at several resolutions and
prints the L1 density error against the exact translated profile.

License: CeCILL (see License.txt).
