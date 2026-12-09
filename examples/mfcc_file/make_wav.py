#!/usr/bin/env python3
"""Writes a deterministic test recording (tones + noise) as a PCM WAVE file.

Usage: make_wav.py OUT.wav RATE BITS CHANNELS SECONDS [SEED]
"""
import math
import random
import struct
import sys
import wave


def main():
    out, rate, bits, channels, seconds = sys.argv[1:6]
    rate, bits, channels = int(rate), int(bits), int(channels)
    seed = int(sys.argv[6]) if len(sys.argv) > 6 else 1
    n = int(float(seconds) * rate)
    rng = random.Random(seed)
    tones = [(rng.uniform(80, rate / 2.5), rng.uniform(0.05, 0.25)) for _ in range(5)]
    frames = bytearray()
    for i in range(n):
        t = i / rate
        env = 0.6 + 0.4 * math.sin(2 * math.pi * 0.7 * t)
        for c in range(channels):
            x = sum(a * math.sin(2 * math.pi * f * (1 + 0.03 * c) * t) for f, a in tones)
            h = math.sin(i * 12.9898 + c * 78.233 + seed) * 43758.5453
            x = env * x + 0.1 * (h - math.floor(h) - 0.5)
            x = max(-1.0, min(1.0, x))
            if bits == 8:
                frames.append(int(round(x * 127)) + 128)
            else:
                frames += struct.pack('<h', int(round(x * 32767)))
    with wave.open(out, 'wb') as w:
        w.setnchannels(channels)
        w.setsampwidth(bits // 8)
        w.setframerate(rate)
        w.writeframes(bytes(frames))


if __name__ == '__main__':
    main()
