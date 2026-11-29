# LTC sample-clock development snapshot

This directory contains libltc production sources and an offline C build scaffold.
A C99 compiler, ar, make, bash and the platform C library/libm are sufficient.
There are no downloaded packages, generated tables, submodules, Python programs,
account requirements or audio-device requirements in the build/run path.

Run `bash task_support/run.sh baseline` for the original encoder/decoder path.
The 48 kHz / 25 fps signal is fed in 317-sample pieces with an absolute position
above 2^32; the program checks decoded labels, frame spans, and DF minute changes.
This baseline does not supply an LTCClock implementation.

Implement the public API described in task_support/clock-api.md, add the regression
source tests/clock_bounds.c and the example examples/clock_bounds.c, then run
`bash task_support/run.sh target`. Register test groups using task_support/check.h;
the runner provides main. The target also builds a consumer which calls the new
API from the production archive. The example output is recreated on each run.
The Makefile builds every src/*.c; update src/Makefile.am when adding production
files so the upstream autotools source list remains complete.

libltc source files are unmodified copies. See NOTICE and COPYING for provenance
and licensing. The omitted upstream autotools, distribution packaging and external
file/device tests are not needed by this standalone source build.
