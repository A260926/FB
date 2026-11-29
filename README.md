superctr/adpcm production codecs, Unlicense. Original C/H and LICENSE are unchanged.
The local Makefile builds the codec archive and upstream converter, and includes yma_timeline.c when supplied.
No third-party library is required; use a C11 compiler, make, ar and the system C/math runtime.
Run bash task_support/run.sh baseline. Target expects tests/timeline_test.c and examples/timeline.c.
