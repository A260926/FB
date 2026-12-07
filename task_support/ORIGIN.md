Upstream: https://github.com/libsndfile/libsamplerate
Commit: 0844c208f683527c08ea8a80acc13b398aa9c8bf
License: BSD-2-Clause (COPYING). src/, include/, tests/ and selected docs are unchanged upstream files. No optional audio files or system audio libraries are needed by task_support/run.sh. Build uses C99 compiler, ar, Bash and libm only. The support baseline generates its PCM in C.
