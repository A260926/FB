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

## LTCClock: labels to audio-sample bounds

`src/clock.c` adds a sample clock that converts decoded timecode labels into
audio-sample positions while tolerating one legal-but-wrong label per segment.
Declarations are in `src/ltc.h`; the full contract is in
`task_support/clock-api.md`.

```c
LTCClockConfig cfg;
memset(&cfg, 0, sizeof(cfg));
cfg.fps = 25;                   /* 24, 25 or 30 */
cfg.drop_frame = 0;             /* only fps 30 may use 1 */
cfg.direction = 1;              /* +1 forward, -1 reverse */
cfg.min_samples_per_frame = 1910;
cfg.max_samples_per_frame = 1930;
cfg.jitter = 32;                /* integer per-observation tolerance */
cfg.capacity = 16;              /* 4..128 observations */
ltc_frame_reset(&cfg.origin);   /* reference label, coordinate x = 0 */

LTCClock *clock = ltc_clock_create(&cfg);
/* feed production decoder output; positions must strictly increase */
ltc_clock_add(clock, &decoded_frame);
/* ... at least four accepted observations ... */
double lower, upper;
if (ltc_clock_bounds(clock, &target_label, &lower, &upper) == LTC_CLOCK_OK) {
    /* tight closed hull over every still-feasible clock line, even when
     * the feasible set splits into two omission components */
}
ltc_clock_free(clock);          /* ltc_clock_free(NULL) is safe */
```

Labels are validated as raw BCD before conversion; drop-frame `;00`/`;01`
skips, midnight wraparound and reverse playback all use one signed modular
distance from the origin, limited to +/-100000 frames. Every omission
hypothesis (including "no bad label") is kept as a separate convex polygon,
so a returned hull is the outer envelope of all clocks satisfying all but at
most one observation. `ltc_clock_reset` starts a new segment for a real splice
or direction change and leaves the old object untouched on failure.

`tests/clock_bounds.c` registers the `label_axis`, `feasible_union`,
`recovery` and `pcm_bridge` groups against hand-derived rational references.
`examples/clock_bounds.c` generates a continuous LTC PCM stream, decodes the
first eight frames through the real encoder/decoder, and prints
`CLOCK_DEMO decoded=8 bounded=8` when every back-query contains its sample.
