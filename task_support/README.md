Run `sh task_support/run.sh` from the source root. This subset contains
the native vocoder DSP and the C plugin entry point that calls it.
The script exercises the production DSP with a deterministic two-tone
carrier and two equivalent modulator pairs of opposite phase relationships.

The bundled libsndfile header provides declarations needed by the upstream
shared compiler header. This DSP executable never calls libsndfile, and
unused file-I/O sections are removed by the system linker.
