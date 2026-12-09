#!/usr/bin/env python
"""Batch denoising of a multichannel recording.

The acquisition front-end writes frames as (n_samples, n_channels) float64,
so every transform runs along axis 0.  For each block the pipeline does an
undecimated (stationary) wavelet denoise and a multilevel DWT round trip that
is used for compression.  The script reports CPU time per stage and how far
the process peak RSS rises while the stage runs.
"""
import resource
import sys
import time

import numpy as np

import pywt


def peak_rss_mib():
    r = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
    return r / 2**20 if sys.platform == 'darwin' else r / 2**10


def stage(name, fn, nbytes):
    before = peak_rss_mib()
    t = time.process_time()
    out = fn()
    dt = time.process_time() - t
    grow = peak_rss_mib() - before
    print(f'{name:<10s} cpu {dt * 1e3:8.1f} ms  {nbytes / 2**20 / dt:8.1f} MiB/s  '
          f'peak RSS +{grow:7.1f} MiB')
    return out, dt


def main():
    rng = np.random.default_rng(7)
    n_samples, n_channels = 1 << 15, 64
    t = np.arange(n_samples) / 2000.0
    clean = np.sin(2 * np.pi * 7 * t)[:, None] * np.linspace(0.5, 2, n_channels)
    frame = clean + 0.4 * rng.standard_normal((n_samples, n_channels))
    nb = frame.nbytes
    print(f'frame {frame.shape} {frame.dtype}, {nb / 2**20:.1f} MiB')

    total = 0.0
    coeffs, dt = stage('swt', lambda: pywt.swt(frame, 'db4', level=5, axis=0,
                                               trim_approx=True), nb)
    total += dt
    sigma = np.median(np.abs(coeffs[-1]), axis=0) / 0.6745
    den = [coeffs[0]] + [pywt.threshold(d, sigma * 2.5, 'soft') for d in coeffs[1:]]
    rec, dt = stage('iswt', lambda: pywt.iswt(den, 'db4', axis=0), nb)
    total += dt

    dec, dt = stage('wavedec', lambda: pywt.wavedec(rec, 'sym8', mode='symmetric',
                                                    level=5, axis=0), nb)
    total += dt
    back, dt = stage('waverec', lambda: pywt.waverec(dec, 'sym8', mode='symmetric',
                                                     axis=0), nb)
    total += dt

    err = np.sqrt(np.mean((rec - clean) ** 2))
    print(f'rms error after denoise {err:.4f}, round-trip max err '
          f'{np.max(np.abs(back - rec)):.2e}')
    print(f'total cpu {total * 1e3:.1f} ms, {4 * nb / 2**20 / total:.1f} MiB/s')


if __name__ == '__main__':
    main()
