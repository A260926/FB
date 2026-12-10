#!/usr/bin/env python3
"""Differential testing: pristine cbordump vs modified cbordump.

Generates a deterministic corpus of valid and malformed CBOR documents,
runs both binaries across all -j flag combinations in file and pipe modes,
and compares exit code, stdout and stderr byte-for-byte.
"""
import concurrent.futures as cf
import os
import random
import subprocess
import sys
import tempfile

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
REF = os.path.join(REPO, 'build', 'perf', 'ref', 'cbordump-pristine')
NEW = os.path.join(REPO, 'build', 'tools', 'cbordump', 'cbordump')
WORK = os.path.join(REPO, 'build', 'perf', 'diffwork')

FLAGSETS = [
    ('j', ['-j']),
    ('jM', ['-j', '-M']),
    ('jS', ['-j', '-S']),
    ('jO', ['-j', '-O']),
    ('jU', ['-j', '-U']),
    ('jMSO', ['-j', '-M', '-S', '-O']),
    ('jMSOU', ['-j', '-M', '-S', '-O', '-U']),
]

# ---------- CBOR encoders ----------

def hdr(major, n):
    if n < 24:
        return bytes([(major << 5) | n])
    if n < 0x100:
        return bytes([(major << 5) | 24, n])
    if n < 0x10000:
        return bytes([(major << 5) | 25]) + n.to_bytes(2, 'big')
    if n < 0x100000000:
        return bytes([(major << 5) | 26]) + n.to_bytes(4, 'big')
    return bytes([(major << 5) | 27]) + n.to_bytes(8, 'big')


def tstr(b):
    return hdr(3, len(b)) + b


def bstr(b):
    return hdr(2, len(b)) + b


def chunked_text(chunks):
    return b'\x7f' + b''.join(tstr(c) for c in chunks) + b'\xff'


def chunked_bytes(chunks):
    return b'\x5f' + b''.join(bstr(c) for c in chunks) + b'\xff'


def arr(items):
    return hdr(4, len(items)) + b''.join(items)


def mapdoc(pairs):
    return hdr(5, len(pairs)) + b''.join(k + v for k, v in pairs)


def indef_arr(items):
    return b'\x9f' + b''.join(items) + b'\xff'


def indef_map(pairs):
    return b'\xbf' + b''.join(k + v for k, v in pairs) + b'\xff'


def tag(t, item):
    return hdr(6, t) + item


# ---------- corpus ----------

def valid_corpus():
    docs = {}
    # scalar fixed cases (from tst_tojson)
    docs['ints'] = b''.join([
        b'\x00', b'\x01', b'\x17', b'\x18\x18', b'\x18\xff',
        b'\x19\x01\x00', b'\x1a\xff\xff\xff\xff',
        b'\x1b\xff\xff\xff\xff\xff\xff\xff\xff',
        b'\x20', b'\x21', b'\x38\x00', b'\x39\x01\x00',
        b'\x3a\xff\xff\xff\xff', b'\x3b' + b'\xff' * 8,
        b'\xf4', b'\xf5', b'\xf6', b'\xf7',
        b'\xe0', b'\xf3', b'\xf8\x20', b'\xf8\xff',
        b'\xf9\x00\x00', b'\xf9\x3c\x00', b'\xf9\x7e\x00', b'\xf9\xfc\x00',
        b'\xfa\x00\x00\x00\x00', b'\xfb\x00\x00\x00\x00\x00\x00\x00\x00',
        b'\xfb\x3f\xe0\x00\x00\x00\x00\x00',
        b'\xfb\x7f\xf8\x00\x00\x00\x00\x00',
    ])
    # note: 'ints' is a concatenation of many top-level items; cbordump only
    # converts the FIRST and reports garbage at end. So split into individual
    # docs instead below.
    docs.pop('ints')
    scalar_bytes = [
        b'\x00', b'\x01', b'\x17', b'\x18\x18', b'\x18\xff',
        b'\x19\x01\x00', b'\x1a\xff\xff\xff\xff',
        b'\x1b\xff\xff\xff\xff\xff\xff\xff\xff',
        b'\x20', b'\x21', b'\x38\x00', b'\x39\x01\x00',
        b'\x3a\xff\xff\xff\xff', b'\x3b' + b'\xff' * 8,
        b'\xf4', b'\xf5', b'\xf6', b'\xf7',
        b'\xe0', b'\xf3', b'\xf8\x20', b'\xf8\xff',
        b'\xf9\x00\x00', b'\xf9\x3c\x00', b'\xf9\x7e\x00', b'\xf9\xfc\x00',
        b'\xfa\x00\x00\x00\x00', b'\xfb\x00\x00\x00\x00\x00\x00\x00\x00',
        b'\xfb\x3f\xe0\x00\x00\x00\x00\x00',
        b'\xfb\x7f\xf8\x00\x00\x00\x00\x00',
        b'\xfb\xff\xf0\x00\x00\x00\x00\x00',
    ]
    for i, d in enumerate(scalar_bytes):
        docs[f'scalar-{i:02d}'] = d

    # text strings with all escape classes and valid UTF-8
    texts = [
        b'', b' ', b'Hello', b'123456789012345678901234',
        b'\x00', b'\x07', b'\x08', b'\t', b'\n', b'\r', b'\x0c', b'\x1f',
        b'"', b'\\', b'a' * 300,
        'é'.encode(), '€'.encode(), '😀'.encode(),
        b'\xc2\x80', b'\xc3\xbf', b'\xc4\x80', b'\xdf\xbf',
        b'\xe0\xa0\x80', b'\xef\xbf\xbf', b'\xf0\x90\x80\x80', b'\xf4\x8f\xbf\xbf',
        b'abc\t\n"\\\x00\x1f\xff'[:-1] + b'\xc3\xa9',
    ]
    for i, t in enumerate(texts):
        docs[f'text-def-{i:02d}'] = tstr(t)
        # chunked variants: split at every possible boundary pattern
        if len(t) <= 64:
            chunks = [t[j:j + k] for j, k in
                      [(0, 1), (1, max(1, len(t) - 1))]] if t else [b'']
            docs[f'text-chunk2-{i:02d}'] = chunked_text(chunks)
        # one-byte chunks
        if 0 < len(t) <= 200:
            docs[f'text-1byte-{i:02d}'] = chunked_text([bytes([b]) for b in t])
        # mixed chunk sizes
        if len(t) > 1:
            sizes = [1, 3, 1, 2, 5]
            ch, j = [], 0
            while j < len(t):
                k = sizes[len(ch) % len(sizes)]
                ch.append(t[j:j + k]); j += k
            docs[f'text-mixed-{i:02d}'] = chunked_text(ch)

    # byte strings (base64/hex paths)
    for i, b in enumerate([b'', b' ', b'\0', b'Hi', b'Hey', b'Hola', b'Hello',
                           bytes(range(256)), b'\xff' * 1000, b'A' * 5000]):
        docs[f'bytes-def-{i:02d}'] = bstr(b)
        if len(b) <= 300:
            docs[f'bytes-chunk-{i:02d}'] = chunked_bytes([b[j:j + 7] for j in range(0, len(b), 7)])

    # containers and maps
    docs['empty-array'] = b'\x80'
    docs['empty-map'] = b'\xa0'
    docs['indef-empty-array'] = b'\x9f\xff'
    docs['indef-empty-map'] = b'\xbf\xff'
    docs['array-mixed'] = arr([b'\x01', tstr(b'x'), b'\xf5', bstr(b'AB'), arr([b'\x02']), mapdoc([(tstr(b'k'), b'\x03')])])
    docs['indef-array-mixed'] = indef_arr([b'\x01', chunked_text([b'A', b'B']), b'\xf4'])
    docs['map-text-keys'] = mapdoc([(tstr(b'a'), b'\x01'), (tstr(b'bb'), tstr(b'cc')),
                                    (tstr(b'\t\n"'), arr([b'\xf6', b'\xf5']))])
    docs['indef-map-text-keys'] = indef_map([(chunked_text([b'k', b'1']), b'\x00'),
                                             (tstr(b'k2'), chunked_bytes([b'A', b'B']))])
    docs['map-nonstring-keys'] = mapdoc([(b'\x00', b'\x01'), (b'\x01', tstr(b'x')),
                                         (b'\xf4', b'\xf5'), (bstr(b'k'), b'\x02'),
                                         (arr([b'\x01']), b'\x03')])
    docs['nested-deep'] = b'\x81' * 40 + b'\x00' + b']'  # not valid CBOR close; build properly below
    docs['nested-deep'] = arr([arr([arr([arr([b'\x2a'])])])])
    deep = b'\x81' * 60 + b'\x01'
    docs['nest-60'] = deep

    # tags
    for t in [0, 1, 22, 23, 24, 25, 26, 27, 100, 55799, 4294967295, 18446744073709551615]:
        inner = tstr(b'hello') if t in (0, 1) else (bstr(b'Hello') if t in (22, 23) else b'\x00')
        docs[f'tag-{t}'] = tag(t, inner)
    docs['tag-nested'] = tag(0, tag(1, tag(2, b'\x00')))
    docs['tag-bytes-b16'] = tag(23, bstr(b'Hello'))
    docs['tag-bytes-b64'] = tag(22, bstr(b'Hello'))
    docs['tag-bignum'] = tag(3, bstr(b'\x01\x02\x03'))
    docs['tag-map'] = tag(0, mapdoc([(tstr(b'z'), b'\xf5'), (tstr(b'y'), b'\x01')]))

    # randomized valid docs
    rng = random.Random(20261211)

    def rand_value(depth):
        r = rng.random()
        if depth <= 0 or r < 0.3:
            kind = rng.randrange(8)
            if kind == 0:
                return hdr(0, rng.randrange(0, 300))
            if kind == 1:
                return hdr(1, rng.randrange(0, 300))
            if kind == 2:
                n = rng.randrange(0, 40)
                return tstr(bytes(rng.randrange(0x20, 0x7f) for _ in range(n)))
            if kind == 3:
                n = rng.randrange(0, 40)
                return bstr(bytes(rng.randrange(256) for _ in range(n)))
            if kind == 4:
                return rng.choice([b'\xf4', b'\xf5', b'\xf6', b'\xf7'])
            if kind == 5:
                return rng.choice([b'\xf9\x00\x00', b'\xfa\x3f\x80\x00\x00', b'\xfb\x3f\xf0\x00\x00\x00\x00\x00\x00'])
            if kind == 6:
                t = rng.randrange(0, 10)
                return tag(t, rand_value(depth - 1))
            return bytes([rng.randrange(0xe0, 0xff)])
        if r < 0.6:
            n = rng.randrange(0, 5)
            items = [rand_value(depth - 1) for _ in range(n)]
            return arr(items) if rng.random() < 0.7 else indef_arr(items)
        n = rng.randrange(0, 4)
        pairs = []
        for _ in range(n):
            kt = rng.random()
            if kt < 0.6:
                k = tstr(bytes(rng.randrange(0x61, 0x7a) for _ in range(rng.randrange(0, 6))))
            elif kt < 0.8:
                k = hdr(0, rng.randrange(0, 20))
            else:
                k = bstr(bytes(rng.randrange(256) for _ in range(rng.randrange(0, 6))))
            pairs.append((k, rand_value(depth - 1)))
        return mapdoc(pairs) if rng.random() < 0.7 else indef_map(pairs)

    for i in range(250):
        docs[f'rand-{i:03d}'] = rand_value(5)

    # large-ish valid chunked documents (output equivalence stress)
    docs['big-chunk-text-20k'] = chunked_text([b'abcdefghij'[i % 10:i % 10 + 1] for i in range(20000)])
    docs['big-def-text-200k'] = tstr((b'The quick brown fox jumps over the lazy dog. ' * 4000)[:200000])
    docs['big-bytes-100k'] = bstr(bytes((i * 7 + 3) & 0xff for i in range(100000)))
    return docs


def bad_corpus():
    docs = {}
    # invalid UTF-8 cases copied from tst_tojson.cpp (raw encodings)
    bad_utf8 = [
        b'\x61\x80', b'\x62\xc2\xc0', b'\x62\xc3\xdf', b'\x62\xc7\xf0',
        b'\x63\xe0\xa0\xc0', b'\x63\xe0\xc0\xa0', b'\x64\xf0\x90\x80\xc0',
        b'\x64\xf0\x90\xc0\x80', b'\x64\xf0\xc0\x80\x80',
        b'\x82\x61\xc2\x80', b'\x82\x61\xe0\x80', b'\x82\x62\xe0\xa0\x80',
        b'\x82\x61\xf0\x80', b'\x82\x62\xf0\x90\x80', b'\x82\x63\xf0\x90\x80\x80',
        b'\x63\xed\xa0\x80', b'\x63\xed\xb0\x80', b'\x66\xed\xa0\x80\xed\xb0\x80',
        b'\x64\xf4\x90\x80\x80', b'\x65\xf8\x88\x80\x80\x80', b'\x66\xfc\x84\x80\x80\x80\x80',
        b'\x66\xfd\xbf\xbf\xbf\xbf\xbf', b'\x61\xfe', b'\x61\xff',
        b'\x62\xc1\x81', b'\x63\xe0\x81\x81', b'\x64\xf0\x80\x81\x81',
        b'\x65\xf8\x80\x80\x81\x81', b'\x66\xfc\x80\x80\x80\x81\x81',
        b'\x63\xe0\x82\x80', b'\x64\xf0\x80\x82\x80', b'\x64\xf0\x80\xa0\x80',
        b'\x65\xf8\x80\x80\xa0\x80', b'\x66\xfc\x80\x80\x80\xa0\x80',
        b'\x65\xf8\x80\x84\x80\x80', b'\x66\xfc\x80\x80\x84\x80\x80',
        # split codepoints across chunks (must be rejected)
        b'\x7f\x61\xc2\x61\x80\xff', b'\x7f\x61\xc3\x61\xbf\xff',
        b'\x7f\x61\xc4\x61\x80\xff', b'\x7f\x61\xdf\x61\xbf\xff',
        b'\x7f\x61\xe0\x62\xa0\x80\xff', b'\x7f\x62\xe1\x80\x61\x80\xff',
        b'\x7f\x61\xef\x62\xbf\xbf\xff', b'\x7f\x61\xf0\x63\x90\x80\x80\xff',
        b'\x7f\x62\xf4\x8f\x62\xbf\xbf\xff',
    ]
    for i, d in enumerate(bad_utf8):
        docs[f'badutf8-{i:02d}'] = d

    # truncations of well-formed documents at every relevant cut point
    rng = random.Random(42)
    seeds = [
        tstr(b'Hello world' * 10),
        chunked_text([b'ab', b'cd', b'\xc3\xa9', b'xy']),
        chunked_text([bytes([97 + i % 26]) for i in range(500)]),
        bstr(b'Hello' * 20),
        chunked_bytes([b'AB', b'CD', b'EF']),
        arr([b'\x01', tstr(b'key'), mapdoc([(tstr(b'k'), b'\x02')])]),
        mapdoc([(tstr(b'k1'), b'\x01'), (tstr(b'k2'), tstr(b'v2'))]),
        indef_map([(chunked_text([b'a', b'b']), b'\x00'), (tstr(b'z'), arr([b'\x01', b'\x02']))]),
        tag(0, mapdoc([(tstr(b'k'), b'\xf5')])),
        b'\x81\x81\x81\x01',
    ]
    ti = 0
    for seed in seeds:
        for cut in range(1, len(seed)):
            # all cuts for small seeds, sampled cuts for big ones
            if len(seed) > 200 and cut not in (1, 2, 3, len(seed) // 2, len(seed) - 2, len(seed) - 1):
                if rng.random() > 0.08:
                    continue
            docs[f'trunc-{ti:04d}'] = seed[:cut]
            ti += 1

    # structural malformations
    docs['bad-break-top'] = b'\xff'
    docs['bad-break-in-array'] = b'\x81\xff'
    docs['bad-indef-text-break-only'] = b'\x7f\xff'      # actually valid empty
    docs['bad-text-chunk-wrong-major'] = b'\x7f\x41\x00\xff'
    docs['bad-text-chunk-overlong-ai'] = b'\x7f\x78\x00\xff'
    docs['bad-array-count'] = b'\x82\x01'
    docs['bad-map-odd'] = b'\xa2\x61a\x01'
    docs['bad-nesting'] = b'\x81' * 200 + b'\x00'
    docs['bad-garbage-after'] = b'\x01\x02'
    docs['bad-unknown-simple'] = b'\xf8\x1f'
    docs['bad-reserved-ai'] = b'\x1c'
    docs['bad-float-bad'] = b'\xf9\x00\x00'  # valid 0
    # earliest-error ordering: invalid utf8 before later truncation
    docs['order-utf8-then-trunc'] = arr([tstr(b'\xff'), b'\x82\x01'])
    docs['order-trunc-key-then-badvalue'] = mapdoc([(tstr(b'k'), b'\x82\x01')])
    docs['order-multi'] = b'\x82' + tstr(b'\xff') + b'\x82\x01'
    return docs


def run_one(binary, path, mode, flags, data):
    args = [binary] + flags
    if mode == 'file':
        args.append(path)
        inp = None
    else:
        inp = data
    try:
        p = subprocess.run(args, input=inp, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=60)
        return p.returncode, p.stdout, p.stderr
    except subprocess.TimeoutExpired as e:
        return -999, e.stdout or b'', (e.stderr or b'') + b'TIMEOUT'


def main():
    os.makedirs(WORK, exist_ok=True)
    valid = valid_corpus()
    bad = bad_corpus()
    print(f"corpus: {len(valid)} valid, {len(bad)} bad")

    # write all docs to files
    paths = {}
    for group, corpus in (('valid', valid), ('bad', bad)):
        for name, data in corpus.items():
            p = os.path.join(WORK, f'{group}__{name}.cbor')
            with open(p, 'wb') as f:
                f.write(data)
            paths[(group, name)] = (p, data)

    jobs = []
    for (group, name), (p, data) in paths.items():
        for mode in ('file', 'pipe'):
            for flabel, flags in FLAGSETS:
                jobs.append((group, name, mode, flabel, p, data, flags))

    failures = []
    done = 0
    pending = []
    with cf.ThreadPoolExecutor(max_workers=8) as ex:
        for j in jobs:
            group, name, mode, flabel, p, data, flags = j
            fr = ex.submit(run_one, REF, p, mode, flags, data)
            fn = ex.submit(run_one, NEW, p, mode, flags, data)
            pending.append((j, fr, fn))
        for j, fr, fn in pending:
            group, name, mode, flabel, p, data, flags = j
            rref = fr.result(); rnew = fn.result()
            done += 1
            if rref != rnew:
                failures.append((group, name, mode, flabel, rref, rnew))
                if len(failures) <= 20:
                    print(f"DIFF {group}/{name} {mode} {flabel}")
                    print(f"  ref rc={rref[0]} out={rref[1][:120]!r} err={rref[2][:160]!r}")
                    print(f"  new rc={rnew[0]} out={rnew[1][:120]!r} err={rnew[2][:160]!r}")
    print(f"ran {done} paired comparisons; failures={len(failures)}")
    with open(os.path.join(REPO, 'build', 'perf', 'diff-failures.txt'), 'w') as f:
        for fl in failures:
            f.write(repr(fl) + '\n')
    sys.exit(1 if failures else 0)


if __name__ == '__main__':
    main()
