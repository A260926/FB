#!/usr/bin/env python3
"""Compare cbor_value_to_json_advance() via open_memstream between the
pristine and modified static libraries across the whole corpus."""
import concurrent.futures as cf
import glob
import os
import subprocess
import tempfile

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
REF = os.path.join(REPO, 'build', 'perf', 'libdiff-ref')
NEW = os.path.join(REPO, 'build', 'perf', 'libdiff-new')
WORK = os.path.join(REPO, 'build', 'perf', 'diffwork')
OUTDIR = os.path.join(REPO, 'build', 'perf', 'libout')
os.makedirs(OUTDIR, exist_ok=True)

FLAG_VALUES = [0, 1, 2, 4, 8, 1 | 2 | 8, 1 | 2 | 4 | 8]

files = sorted(glob.glob(os.path.join(WORK, '*.cbor')))
jobs = [(f, fl) for f in files for fl in FLAG_VALUES]
print(f"{len(files)} files x {len(FLAG_VALUES)} flags = {len(jobs)} library comparisons")


def run_one(binary, f, fl, tag):
    outpath = os.path.join(OUTDIR, f'{tag}-{os.path.basename(f)}-{fl}.out')
    p = subprocess.run([binary, f, str(fl), outpath], stdout=subprocess.PIPE,
                      stderr=subprocess.PIPE, timeout=120)
    rc = p.stdout.decode().strip()
    try:
        data = open(outpath, 'rb').read()
    except OSError:
        data = b'<no out>'
    try:
        os.unlink(outpath)
    except OSError:
        pass
    return rc, data, p.stderr


def work(j):
    f, fl = j
    rr = run_one(REF, f, fl, 'ref')
    rn = run_one(NEW, f, fl, 'new')
    return j, rr, rn


failures = []
with cf.ThreadPoolExecutor(max_workers=8) as ex:
    for i, (j, rr, rn) in enumerate(ex.map(work, jobs)):
        if rr[:2] != rn[:2]:  # rc and captured JSON bytes
            failures.append((j, rr, rn))
            if len(failures) <= 10:
                f, fl = j
                print(f"LIBDIFF {os.path.basename(f)} flags={fl}")
                print(f"  ref rc={rr[0]} out={rr[1][:160]!r} err={rr[2][:120]!r}")
                print(f"  new rc={rn[0]} out={rn[1][:160]!r} err={rn[2][:120]!r}")
        if (i + 1) % 2000 == 0:
            print(f"progress {i+1}/{len(jobs)} failures={len(failures)}")

print("library failures:", len(failures))
with open(os.path.join(REPO, 'build', 'perf', 'libdiff-failures.txt'), 'w') as fh:
    for j, rr, rn in failures:
        fh.write(repr((j, rr, rn)) + '\n')
raise SystemExit(1 if failures else 0)
