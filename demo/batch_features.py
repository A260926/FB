"""Batch WORLD feature extraction over a small synthetic corpus.

Mimics the TTS data-prep loop: every utterance goes through
dio -> stonemask -> cheaptrick -> d4c and the features are kept in memory.
Prints CPU cost per second of audio and the traced heap peak of the
spectral stages relative to the size of the arrays they return.

Run from the repository root after building the extension in place.
"""
from __future__ import print_function

import os
import sys
import time
import tracemalloc

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import pyworld as pw  # noqa: E402


def make_utterance(rng, fs, seconds):
    n = int(fs * seconds)
    t = np.arange(n) / fs
    f0 = 110.0 + 60.0 * rng.random() + 25.0 * np.sin(2 * np.pi * (0.8 + rng.random()) * t)
    phase = 2 * np.pi * np.cumsum(f0) / fs
    x = np.zeros(n)
    for k in range(1, 25):
        x += np.sin(k * phase) / k ** 1.2
    envelope = np.clip(np.sin(np.pi * t / seconds) * 1.6, 0, 1)
    gap = (t > 0.45 * seconds) & (t < 0.55 * seconds)
    envelope[gap] = 0.0
    x = 0.3 * x * envelope + 0.003 * rng.standard_normal(n)
    return x


def extract(x, fs):
    f0, t = pw.dio(x, fs, frame_period=5.0)
    f0 = pw.stonemask(x, f0, t, fs)
    sp = pw.cheaptrick(x, f0, t, fs)
    ap = pw.d4c(x, f0, t, fs)
    return f0, sp, ap


def main():
    rng = np.random.default_rng(7)
    fs = 24000
    corpus = [make_utterance(rng, fs, s) for s in (0.8, 1.5, 2.5, 4.0)]

    print("utterance  seconds  cpu_s   cpu_per_audio_s")
    for i, x in enumerate(corpus):
        t0 = time.process_time()
        extract(x, fs)
        cpu = time.process_time() - t0
        print("%9d  %7.2f  %6.3f  %8.3f" % (i, len(x) / fs, cpu, cpu / (len(x) / fs)))

    x = corpus[2]
    f0, t = pw.dio(x, fs, frame_period=5.0)
    f0 = pw.stonemask(x, f0, t, fs)
    for name, fn in (("cheaptrick", pw.cheaptrick), ("d4c", pw.d4c)):
        tracemalloc.start()
        out = fn(x, f0, t, fs)
        peak = tracemalloc.get_traced_memory()[1]
        tracemalloc.stop()
        print("%-10s traced peak %.2f MiB, returned %.2f MiB (x%.2f)"
              % (name, peak / 2 ** 20, out.nbytes / 2 ** 20, peak / out.nbytes))

    # Corpora exported from MATLAB come back column-major: one utterance per row.
    batch = np.asfortranarray(np.stack([corpus[1], 0.5 * corpus[1]], axis=0))
    row = batch[0]
    try:
        extract(row, fs)
        print("row of a column-major batch: ok")
    except Exception as exc:  # noqa: BLE001
        print("row of a column-major batch: %s: %s" % (type(exc).__name__, exc))


if __name__ == "__main__":
    main()
