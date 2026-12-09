"""Analysis / re-synthesis round trip on the bundled example utterance.

Extracts F0 and mel-cepstrum from ``arctic_a0007.wav``, then regenerates the
waveform with the MLSA vocoder (pulse/noise excitation -> MLSA filter
coefficients -> MLSA filtering) and reports how long the generation part took
compared with the duration of the generated audio.

    python examples/resynthesis_rtf.py [--repeat N]
"""
import argparse
import time

import numpy as np
from scipy.io import wavfile

import pysptk
from pysptk.synthesis import MLSADF, Synthesizer


def analyze(x, fs, frame_length=1024, hop=80, order=25, alpha=0.41):
    n_frames = 1 + (len(x) - frame_length) // hop
    idx = np.arange(frame_length)[None, :] + hop * np.arange(n_frames)[:, None]
    frames = x[idx] * pysptk.blackman(frame_length)
    mc = pysptk.mcep(frames, order, alpha, eps=1e-8, etype=1)
    f0 = pysptk.swipe(x, fs=fs, hopsize=hop, min=60, max=240, otype="f0")
    f0 = f0[:n_frames]
    pitch = np.where(f0 > 0, fs / np.maximum(f0, 1e-3), 0.0)
    return mc, pitch


def generate(mc, pitch, hop, order, alpha):
    source = pysptk.excite(pitch, hop)
    b = pysptk.mc2b(mc, alpha)
    synthesizer = Synthesizer(MLSADF(order=order, alpha=alpha), hop)
    return synthesizer.synthesis(source, b)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--repeat", type=int, default=8)
    args = parser.parse_args()

    fs, x = wavfile.read(pysptk.util.example_audio_file())
    x = x.astype(np.float64)
    hop, order, alpha = 80, 25, 0.41
    mc, pitch = analyze(x, fs, hop=hop, order=order, alpha=alpha)
    mc = np.tile(mc, (args.repeat, 1))
    pitch = np.tile(pitch, args.repeat)

    w0, c0 = time.perf_counter(), time.process_time()
    y = generate(mc, pitch, hop, order, alpha)
    wall, cpu = time.perf_counter() - w0, time.process_time() - c0
    audio = len(y) / fs
    print(f"generated {audio:.1f} s of audio from {len(mc)} frames")
    print(f"wall {wall:.3f} s, cpu {cpu:.3f} s, real-time factor {wall / audio:.4f}")
    print(f"output rms {np.sqrt(np.mean(y ** 2)):.3f}")


if __name__ == "__main__":
    main()
