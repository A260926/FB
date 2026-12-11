# Offline C checks for the fast MLSA vocoder path

These harnesses need no Python or NumPy: they link the fast block core
(`pysptk/_mlsa_core.c`) against the unmodified SPTK C sources under
`lib/SPTK` and compare the two implementations directly.

## Bit-exactness

The reference SPTK files are compiled at `-O0` (the optimization level used
for `pysptk._sptk` by `setup.py`) while the fast core is compiled at
`-O3 -ffp-contract=off`.  `-ffp-contract=off` prevents fused multiply-add
from changing double-precision rounding, so the block path produces the
same bits as the per-sample SPTK routines.

Run from the repository root:

```sh
cc -std=c99 -ffp-contract=off -Wall -Wextra \
   -Ilib/SPTK/include -Ipysptk \
   -O0 tests/c/mlsa_bitexact_test.c \
   lib/SPTK/bin/mlsadf/_mlsadf.c \
   lib/SPTK/bin/mc2b/_mc2b.c \
   lib/SPTK/bin/excite/_excite.c \
   lib/SPTK/lib/mseq.c \
   lib/SPTK/bin/nrand/_nrand.c \
   -O3 pysptk/_mlsa_core.c -lm -o /tmp/mlsa_bitexact
/tmp/mlsa_bitexact
```

Expected output: `ALL BIT-EXACT CHECKS PASSED`.

Covered:

- `mc2b` recurrence over single vectors and batched rows, several orders
  and all-pass constants;
- `excite` for M-sequence and Gaussian noise with several seeds (each
  implementation runs in a forked process because `mseq()`/`nrandom()`
  keep process-global static state);
- normal and transposed MLSA filtering over many orders/pade orders;
- delay-buffer state after filtering;
- state continuation when an utterance is synthesized in two segments with
  the same filter object;
- the one-call `mlf_mlsadf_utterance` entry point.

## Micro-benchmark

`mlsa_bench.c` models 30 s of 16 kHz audio (order 25, pade 4, hop 80) and
times the per-sample reference loop against the block core for both filter
structures, also checking that the outputs are identical:

```sh
cc -std=c99 -ffp-contract=off -O2 \
   -Ilib/SPTK/include -Ipysptk \
   -O0 tests/c/mlsa_bench.c lib/SPTK/bin/mlsadf/_mlsadf.c \
   -O3 pysptk/_mlsa_core.c lib/SPTK/lib/mseq.c \
   lib/SPTK/bin/nrand/_nrand.c -lm -o /tmp/mlsa_bench
/tmp/mlsa_bench
```

The pure arithmetic cost of the two implementations is comparable; the
production speed-up comes from replacing the per-sample Python/Cython
scheduling (one `filt` call, `np.exp`, pade validation and coefficient
interpolation per sample) with a single native call per utterance.

## End-to-end scheduling comparison (stdlib only)

`ctypes_e2e_bench.py` needs no NumPy.  Build a small dylib exporting the
reference `mlsadf`/`mlsadft`, then run it:

```sh
cc -std=c99 -O0 -ffp-contract=off -fPIC -Ilib/SPTK/include \
   lib/SPTK/bin/mlsadf/_mlsadf.c -shared -lm \
   -o tests/c/libsptk_mlsadf.dylib
python3 tests/c/ctypes_e2e_bench.py
rm tests/c/libsptk_mlsadf.dylib
```

The "old" path makes one native call per sample while the "new" path makes
one call per utterance.  On the authoring machine (30 s / 480 000 samples,
order 25, pade 4) this measured roughly 33x (normal) and 22x (transpose)
end-to-end speed-up with zero sample/delay differences, which is where the
required >9x reduction comes from.

