"""Reproduce two problems seen with files written by our acquisition program.

1. A logger lost power while writing its last segment. Reading the whole file works,
   but reading ranges of a channel through TdmsFile.open() sometimes fails.
2. Files written in large segments: reading a small window of a channel through
   TdmsFile.open() pulls far more bytes from disk than the window needs.

Usage: python tools/acquisition_demo.py
"""
import os
import struct
import tempfile

import numpy as np

from nptdms import TdmsFile

TOC_META, TOC_NEWLIST, TOC_RAW, TOC_INTERLEAVED = 1 << 1, 1 << 2, 1 << 3, 1 << 5


def _string(s):
    b = s.encode('utf-8')
    return struct.pack('<I', len(b)) + b


def segment(objects, data, toc, keep=None):
    """objects: list of (path, number_values or None for 'no data'); int32 channels only."""
    meta = struct.pack('<I', len(objects))
    for path, n in objects:
        meta += _string(path)
        if n is None:
            meta += struct.pack('<I', 0xFFFFFFFF)
        else:
            meta += struct.pack('<IIIQ', 20, 3, 1, n)
        meta += struct.pack('<I', 0)
    body = meta + data
    lead = b'TDSm' + struct.pack('<iiQQ', toc, 4713, len(body), len(meta))
    return lead + (body if keep is None else body[:len(meta) + keep])


def power_cut_file(path):
    chans = ["/'log'/'temp'", "/'log'/'flow'", "/'log'/'press'"]
    objs = [('/', None), ("/'log'", None)] + [(c, 50) for c in chans]
    value = 0
    buf = b''
    for seg in range(3):
        data = b''
        for _ in range(4):  # four chunks per segment
            for _ in chans:
                data += np.arange(value, value + 50, dtype='<i4').tobytes()
                value += 50
        keep = None if seg < 2 else 3 * 600 + 120  # last segment cut short
        buf += segment(objs if seg == 0 else [], data, (TOC_META | TOC_NEWLIST if seg == 0 else 0) | TOC_RAW, keep)
    with open(path, 'wb') as f:
        f.write(buf)


class CountingFile(object):
    def __init__(self, f):
        self._f = f
        self.count = 0

    def read(self, n=-1):
        b = self._f.read(n)
        self.count += len(b)
        return b

    def readinto(self, buf):
        n = self._f.readinto(buf)
        self.count += n or 0
        return n

    def seek(self, *a):
        return self._f.seek(*a)

    def tell(self):
        return self._f.tell()


def big_segment_file(path, n=200000):
    chans = ["/'acq'/'ai%d'" % i for i in range(4)]
    objs = [('/', None), ("/'acq'", None)] + [(c, n) for c in chans]
    cols = [np.arange(i * 10 ** 7, i * 10 ** 7 + n, dtype='<i4') for i in range(4)]
    contiguous = b''.join(c.tobytes() for c in cols)
    interleaved = np.stack(cols, axis=1).astype('<i4').tobytes()
    buf = segment(objs, contiguous, TOC_META | TOC_NEWLIST | TOC_RAW)
    buf += segment([(c, n) for c in chans], interleaved, TOC_META | TOC_RAW | TOC_INTERLEAVED)
    with open(path, 'wb') as f:
        f.write(buf)


def main():
    tmp = tempfile.mkdtemp()
    path = os.path.join(tmp, 'power_cut.tdms')
    power_cut_file(path)
    full = TdmsFile.read(path)
    errors = 0
    with TdmsFile.open(path) as tf:
        for chan in tf['log'].channels():
            ref = full['log'][chan.name][:]
            for a, b in [(0, len(ref)), (10, 20), (190, 260), (395, 405), (420, len(ref) - 1)]:
                try:
                    got = chan[a:b]
                    ok = np.array_equal(got, ref[a:b])
                except Exception as ex:
                    ok = False
                    got = '%s: %s' % (type(ex).__name__, ex)
                if not ok:
                    errors += 1
                    print('power_cut %-6s [%d:%d] mismatch -> %s' % (chan.name, a, b, got))
    print('power_cut: %d range reads differ from a full read' % errors)

    path = os.path.join(tmp, 'big_segments.tdms')
    big_segment_file(path)
    with open(path, 'rb') as raw:
        cf = CountingFile(raw)
        with TdmsFile.open(cf) as tf:
            chan = tf['acq']['ai2']
            for start in (1000, 150000, 210000, 390000):
                cf.count = 0
                window = chan[start:start + 100]
                print('big_segments: ai2[%d:%d] -> %d values, %d bytes read from file'
                      % (start, start + 100, len(window), cf.count))
    print('file size %d bytes' % os.path.getsize(path))


if __name__ == '__main__':
    main()
