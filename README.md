# NozzleFlow

A 1D finite-volume solver for compressible, inviscid flow in a variable-area duct,
written in C++. It implements **four different schemes** side by side so their
behaviour can be compared on the same problem — which was the whole point of the
exercise: seeing where each one smears a contact discontinuity, where it produces
an entropy-violating expansion shock, and how much of that a source term changes.

![Shock tube solved with the Roe scheme](examples/shock_tube.png)

*Shock tube, Roe scheme, 64 001 cells. The expansion fan, the contact
discontinuity and the shock are all resolved; the structure on the left is the
reflection off the reservoir inlet.*

## What it solves

The 1D Euler equations with a cross-section source term (quasi-1D nozzle flow):

- conservative finite-volume formulation on a uniform grid,
- explicit time stepping under a CFL condition,
- ideal gas, dry air (`R = 286.9 J/(kg·K)`, `γ = 1.4`),
- reservoir or free (extrapolated) boundary conditions at each end,
- optional probe that records the full state history of a single cell.

## Schemes implemented

| Scheme | Notes |
|---|---|
| **MacCormack** | Predictor–corrector, second order, no Riemann solver |
| **Roe** | Approximate Riemann solver, with and without entropy fix |
| **HLL** | Two-wave approximation |
| **HLLC** | Three-wave; resolves the contact discontinuity |

The HLL and HLLC solvers also exist in variants that treat the area source term
separately, which is what the `S` suffix means in the source.

## Build and run

Only a C++17 compiler is needed — no dependencies.

```bash
make                                # builds ./nozzle
./nozzle examples/shock_tube.in     # runs the example
```

`make run` does both. With no argument the program looks for `inputs.in` in the
current directory.

To plot the result (needs `matplotlib`):

```bash
python3 examples/plot_shock_tube.py salida.dat -o shock_tube.png
```

## Configuration file

Values are read positionally, so **keep the line order**; the labels are
ignored. See `examples/shock_tube.in` for a working file.

| Key | Meaning |
|---|---|
| `CFL` | Courant number for the time step |
| `delta_x` | Cell size [m] |
| `N_nodos` | Number of cells |
| `simTime` | Physical time to simulate [s] |
| `intervalo_extraer` | Write a snapshot every *N* steps |
| `is_sonda`, `N_nodo_sonda` | Enable the probe, and which cell to record |
| `entrada_libre`, `salida_libre` | `0` = reservoir, `1` = free outflow |
| `PuntosDefinidos` | How many cells start a new initial-condition region |
| `nodos_definidos`, `P`, `T`, `v` | The regions and their initial state |
| `Amax`, `Amin` | Duct area at the ends and at the throat [m²] |
| `Solver` | `1` MacCormack · `2` Roe · `3` HLL · `4` HLLC |

The duct area is parabolic in `x`, defined in `areaTubo()` in `src/main.cpp`.
Setting `Amax = Amin` gives a constant-area tube, which is what the example uses.

## Output

`salida.dat` holds one block per snapshot: a line with the simulation time,
then one line per cell with

```
x  U1  U2  U3  rho  v  T  P  a  A  H  E  M
```

`U1..U3` are the conserved variables; the rest are primitives. If the probe is
enabled, `sonda.dat` holds the same columns for a single cell over time.

⚠️ **The output is large.** The example writes about 90 MB. `.gitignore`
excludes `*.dat` for that reason.

## Repository layout

```
src/       solver (main.cpp, methods.cpp/.h, constants.h)
examples/  shock_tube.in, the plotting script, and the figure above
```

## Background

Written in 2021 as part of my BSc in Physics at the Universidad de Zaragoza,
alongside a final-year dissertation on the numerical simulation of compressible
flow with shock waves. The code is unchanged apart from the build files, a
configurable path to the configuration file, and a check that the file actually
opens — the numerical output is bit-identical to the original.

Identifiers and inline comments are in Spanish, as they were written.

## License

MIT — see [LICENSE](LICENSE).
