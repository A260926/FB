Run `sh task_support/run.sh` from the source root. This subset contains
the native vocoder DSP and the C plugin entry point that calls it.
The script exercises the production DSP with a deterministic two-tone
carrier and two equivalent modulator pairs of opposite phase relationships.

The bundled libsndfile header provides declarations needed by the upstream
shared compiler header. This DSP executable never calls libsndfile, and
unused file-I/O sections are removed by the system linker.

`sh task_support/run_tests.sh` builds and runs the offline regression
suite (`test_energy_vocoder.c`) and the energy-mode usage example
(`example_energy_mode.c`) from the same production sources. The tests
cover stereo in-phase/anti-phase detection, the formant-shift power
allocation (including the virtual edge bands), end-to-end shifted PCM,
and the per-channel low/high direct-through. All samples are generated
in-process; no audio devices or external libraries are used.
