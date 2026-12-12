"""Generate a small, independent C3D marker recording and cross-check its data."""
import math
from pathlib import Path
import struct
import subprocess
import sys


def spec(frame, marker, variant):
    code = frame * 17 + marker * 53 + variant
    if code % 13 == 0:
        return (0, 0, 0), -1, 0
    if code % 11 == 0:
        return (0, 0, 0), 0, 0
    coords = (100 + frame % 327, -47 - marker, marker * 3 - frame % 151)
    return coords, 1 + code % 255, 1 + (code * 7) % 127


def analog(frame, subframe, channel):
    return ((frame * 13 + subframe * 11 + channel * 43) % 101) - 51


def make_recording(path, frames, markers, scale, variant, channels=0, samples=0, dec=False):
    def real(value):
        raw = struct.pack('<f', value)
        if dec and value != 0:
            return bytes((raw[2], raw[3] + 1, raw[0], raw[1]))
        return raw

    def record(owner, label, body):
        key = label.encode('ascii')
        return struct.pack('<Bb', len(key), owner) + key + struct.pack('<H', len(body)+2) + body

    def param(owner, label, kind, val, dims=()):
        return record(owner, label, struct.pack('<bB', kind, len(dims)) + bytes(dims) + val + b'\0')

    def int_param(owner, label, value):
        return param(owner, label, 2, struct.pack('<h', value))

    def labels(owner, prefix, count):
        payload = ''.join(f'{prefix}{i:03}' for i in range(count)).encode('ascii')
        return param(owner, 'LABELS', -1, payload, (4, count))

    point_group = [
        record(-1, 'POINT', b'\0'),
        int_param(1, 'USED', markers),
        int_param(1, 'FRAMES', frames),
        int_param(1, 'DATA_START', 4),
        param(1, 'RATE', 4, real(100)),
        param(1, 'SCALE', 4, real(scale)),
        labels(1, 'P', markers),
    ]
    analog_group = [
        record(-2, 'ANALOG', b'\0'),
        int_param(2, 'USED', channels),
        param(2, 'RATE', 4, real(100*samples)),
    ]
    if channels:
        analog_group += [
            param(2, 'SCALE', 4, real(1)*channels, (channels,)),
            param(2, 'OFFSET', 2, bytes(2*channels), (channels,)),
            labels(2, 'A', channels),
        ]
    params = bytes((1, 80, 2, 85 if dec else 84)) + b''.join(point_group + analog_group) + b'\0'
    if len(params) > 1024:
        raise ValueError('parameters exceed two blocks')
    header = (struct.pack('<BB5H', 2, 80, markers, channels*samples, 1, frames, 10)
              + real(scale) + struct.pack('<HH', 4, samples) + real(100))
    data = bytearray()
    for f in range(frames):
        for j in range(markers):
            xyz, residual, mask = spec(f, j, variant)
            meta = (mask << 8) | residual if residual >= 0 else -1
            if scale > 0:
                data.extend(struct.pack('<4h', *xyz, meta))
            else:
                data.extend(b''.join(real(v) for v in xyz))
                data.extend(real(meta))
        for a in range(samples):
            for c in range(channels):
                v = analog(f, a, c)
                data.extend(struct.pack('<h', v) if scale > 0 else real(v))
    path.write_bytes(header.ljust(512,b'\0') + params.ljust(1024,b'\0') + data)


def expected(frame, marker, scale, variant):
    xyz, residual, mask = spec(frame, marker, variant)
    if residual < 0:
        return (math.nan, math.nan, math.nan, -1, 0)
    spatial = scale if scale > 0 else 1
    return (*[v * spatial for v in xyz], residual * abs(scale), mask)


def check_rows(rows, frames, markers, scale, variant, channels, samples):
    wanted = []
    for f in range(frames):
        for j in range(markers):
            wanted.append(expected(f, j, scale, variant))
        for a in range(samples):
            for c in range(channels):
                wanted.append((analog(f,a,c),))
    data = [tuple(map(float, row.split()[1:])) for row in rows]
    if len(data) != len(wanted):
        return abs(len(data) - len(wanted)) or 1
    return sum(
        len(actual) != len(expected_row) or
        any(a != b and not (math.isnan(a) and math.isnan(b)) for a,b in zip(actual,expected_row))
        for actual, expected_row in zip(data,wanted)
    )


def check_export(path, frames, markers, scale, variant, channels, samples):
    raw = path.read_bytes()
    data = (struct.unpack_from('<H',raw,16)[0]-1)*512
    errors = 0
    for f in range(frames):
        for j in range(markers):
            xyz, residual, mask = spec(f, j, variant)
            spatial = scale if scale > 0 else 1
            metadata = (mask << 8) | residual if residual >= 0 else -1
            want = (*[v * spatial for v in xyz], metadata)
            errors += struct.unpack_from('<4f',raw,data) != want
            data += 16
        for a in range(samples):
            for c in range(channels):
                errors += struct.unpack_from('<f',raw,data)[0] != analog(f,a,c)
                data += 4
    return errors


def observe(exe, input_file, output_file, args):
    make_recording(input_file, *args)
    result = subprocess.run([str(exe),str(input_file),str(output_file)], text=True, check=True,
                            capture_output=True).stdout.splitlines()
    nframes, nmarkers, _, _, alloc = map(int,result[0].split())
    f, m, scale, v, c, s, _ = args
    if (nframes, nmarkers) != (f, m):
        return alloc, f*m, f*m
    mismatches = check_rows(result[1:], f,m,scale,v,c,s)
    export_mismatches = check_export(output_file,f,m,scale,v,c,s)
    return alloc, mismatches, export_mismatches


def main():
    exe = Path(sys.argv[1])
    directory = Path(sys.argv[2])
    for label, args in (
        ('integer', (120,32,0.25,49,2,4,False)),
        ('float', (140,24,-0.5,17,2,2,False)),
    ):
        a,b,c = observe(exe, directory/f'{label}.c3d', directory/f'{label}-export.c3d', args)
        print(f'{label}: {b} decoded mismatches, {c} export mismatches, {a} heap allocations')


if __name__ == '__main__':
    main()
