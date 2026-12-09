# fdelmodc (2D finite-difference elastic/acoustic modelling)

Trimmed copy of the `fdelmodc` modeller from Jan Thorbecke's OpenSource
geophysics collection (https://github.com/JanThorbecke/OpenSource), together
with the pieces it needs to build and run: the FFT library (`FFTlib/`), the
model and wavelet generators (`utils/makemod`, `utils/makewave`) and the shared
header in `include/`.  Licensed under the Common Public License (see LICENSE).

fdelmodc solves the 2D acoustic, visco-acoustic, elastic and visco-elastic wave
equations on a staggered grid (4th order in space by default, 2nd order in
time).  Boundaries can be free surface, rigid, a tapered sponge, or a CFS-CPML
absorbing layer (`left= right= top= bottom=`, value 2, thickness `npml=`).
Run `fdelmodc/fdelmodc` without arguments for the full parameter list.

Build (plain C, no external dependencies):

    make

`demo/pml_reflection.sh` runs a small acoustic example with CPML on all sides
against a large-domain reference and reports the residual boundary reflection
and the memory used by the absorbing layer.
