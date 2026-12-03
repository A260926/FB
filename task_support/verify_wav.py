#!/usr/bin/env python3
"""Independent on-disk verification for the Sonic fixed-length export demo.

Parses the WAV artifacts produced by task_support/fixed_export_check.c with
the Python standard library (no audio libraries), cross-checks every header
against the frame counts printed in fixed_report.txt, verifies the padded
tails are exact silence, and locates the marker pulses itself.

Run from the repository root:
    python3 task_support/verify_wav.py
Exit status is non-zero if any alignment invariant fails.
"""

import re
import struct
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
ART_DIR = REPO / "fixed_export_artifacts"
REPORT = REPO / "task_support" / "fixed_export_report.txt"

failures = []
checks = 0


def check(cond, msg):
    global checks
    checks += 1
    if not cond:
        failures.append(msg)
        print(f"  FAIL: {msg}")


def parse_wav(path):
    data = path.read_bytes()
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError(f"{path.name}: not a RIFF/WAVE file")
    pos = 12
    fmt = None
    pcm = None
    while pos + 8 <= len(data):
        chunk_id = data[pos:pos + 4]
        chunk_size = struct.unpack_from("<I", data, pos + 4)[0]
        body = pos + 8
        if chunk_id == b"fmt ":
            fmt = struct.unpack_from("<HHIIHH", data, body)
            # audio_format, channels, sample_rate, byte_rate, block_align, bits
        elif chunk_id == b"data":
            pcm = data[body:body + chunk_size]
        pos = body + chunk_size + (chunk_size & 1)
    if fmt is None or pcm is None:
        raise ValueError(f"{path.name}: missing fmt/data chunk")
    audio_format, channels, rate, _byte_rate, _block_align, bits = fmt
    check(audio_format == 1, f"{path.name}: PCM format {audio_format} != 1")
    check(bits == 16, f"{path.name}: bits {bits} != 16")
    frames = len(pcm) // (channels * 2)
    samples = struct.unpack("<%dh" % (len(pcm) // 2), pcm)
    return channels, rate, frames, samples


def locate_peaks(samples, channels, channel, threshold):
    """Simple local-maximum detector with 80-frame non-max suppression."""
    cand = []
    n = len(samples) // channels
    for i in range(4, n - 4):
        v = samples[i * channels + channel]
        sign = 1 if channel == 0 else -1
        if sign * v < threshold:
            continue
        if all(sign * samples[(i + w) * channels + channel] <= sign * v
               for w in range(-4, 5) if w != 0):
            cand.append((i, v))
    cand.sort(key=lambda kv: abs(kv[1]), reverse=True)
    kept = []
    for f, v in cand:
        if all(abs(f - kf) >= 80 for kf, _ in kept):
            kept.append((f, v))
    kept.sort()
    return kept


def main():
    report = REPORT.read_text() if REPORT.exists() else ""
    expected = {}
    for m in re.finditer(
            r"WAV artifact: (\S+) \((\d+) frames, (\d+) ch, (\d+) Hz, "
            r"([\d.]+) s\)", report):
        expected[Path(m.group(1)).name] = {
            "frames": int(m.group(2)), "ch": int(m.group(3)),
            "rate": int(m.group(4)), "secs": float(m.group(5))}

    wavs = sorted(ART_DIR.glob("*.wav"))
    check(len(wavs) == 12, f"expected 12 WAV artifacts, found {len(wavs)}")
    print(f"Verifying {len(wavs)} WAV files in {ART_DIR}")
    print(f"{'file':<34} {'T':>5} {'ch':>2} {'Hz':>5} {'dur_s':>8} "
          f"{'lastAnchor':>10} {'tailGap_ms':>11} {'tailZero':>8}")

    for path in wavs:
        ch, rate, frames, samples = parse_wav(path)
        exp = expected.get(path.name)
        if exp is None:
            check(False, f"{path.name}: no matching WAV line in report")
            continue
        check(frames == exp["frames"],
              f"{path.name}: header frames {frames} != report {exp['frames']}")
        check(ch == exp["ch"], f"{path.name}: channels {ch} != {exp['ch']}")
        check(rate == exp["rate"], f"{path.name}: rate {rate} != {exp['rate']}")
        dur = frames / rate
        check(abs(dur - exp["secs"]) < 0.0011,
              f"{path.name}: duration {dur:.4f} != reported {exp['secs']}")

        # Scenario-specific tail invariants from the demo design.
        tail_frames = 0
        if "_1_oneshot_pad" in path.name:
            tail_frames = 96
        elif "_3_stream_pad" in path.name:
            tail_frames = 160
        tail_zero = "n/a"
        if tail_frames:
            ok = True
            start = (frames - tail_frames) * ch
            for idx in range(start, len(samples)):
                if samples[idx] != 0:
                    ok = False
                    break
            tail_zero = "YES" if ok else "NO"
            check(ok, f"{path.name}: last {tail_frames} frames not silence")

        # Independent pulse scan.
        if ch == 1:
            peaks = locate_peaks(samples, 1, 0, 2500)
            last = peaks[-1] if peaks else None
            if last:
                lf, lv = last
                gap_ms = (frames - lf) * 1000.0 / rate
                anchor_txt = f"{lf}({lv})"
                gap_txt = f"{gap_ms:7.2f}"
            else:
                anchor_txt = "none"
                gap_txt = "    n/a"
        else:
            lp = locate_peaks(samples, 2, 0, 2500)
            rp = locate_peaks(samples, 2, 1, 2500)
            allp = [(f, v) for f, v in lp + rp]
            last = max(allp) if allp else None
            if last:
                lf, lv = last
                gap_ms = (frames - lf) * 1000.0 / rate
                anchor_txt = f"{lf}({'L' if lv>0 else 'R'}{lv})"
                gap_txt = f"{gap_ms:7.2f}"
            else:
                anchor_txt = "none"
                gap_txt = "    n/a"
            # Channel separation on disk: at each channel's own peak frames
            # the opposite channel must stay quiet.
            worst_l_at_r = max((abs(samples[f * 2]) for f, _ in rp),
                               default=0)
            worst_r_at_l = max((abs(samples[f * 2 + 1]) for f, _ in lp),
                               default=0)
            check(worst_l_at_r < 1500 and worst_r_at_l < 1500,
                  f"{path.name}: stereo separation L@R={worst_l_at_r} "
                  f"R@L={worst_r_at_l} too high")

        print(f"{path.name:<34} {frames:>5} {ch:>2} {rate:>5} {dur:8.4f} "
              f"{anchor_txt:>10} {gap_txt:<11} {tail_zero:>8}")

    print(f"\nPython verification: {checks} checks, {len(failures)} failures")
    if failures:
        for f in failures:
            print(" -", f)
        return 1
    print("All WAV files independently confirm exact frame budgets and tails.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
