#!/usr/bin/env python3
"""Run the ASan/UBSan cbordump over every diffwork corpus file and fail if
any sanitizer report appears."""
import concurrent.futures as cf
import glob
import os
import subprocess
import sys

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
ASAN = os.path.join(REPO, 'build-asan', 'tools', 'cbordump', 'cbordump')
WORK = os.path.join(REPO, 'build', 'perf', 'diffwork')
MARKERS = ('AddressSanitizer', 'UndefinedBehaviorSanitizer', 'runtime error:',
           'SUMMARY: ', 'ERROR: ')

flagsets = [['-j'], ['-j', '-M'], ['-j', '-S'], ['-j', '-O'], ['-j', '-U'],
            ['-j', '-M', '-S', '-O', '-U']]

files = sorted(glob.glob(os.path.join(WORK, '*.cbor')))
jobs = []
for f in files:
    data = open(f, 'rb').read()
    for fl in flagsets:
        jobs.append((f, 'file', fl, data))
        jobs.append((f, 'pipe', fl, data))

print(f"{len(files)} files x {len(flagsets)} flags x 2 modes = {len(jobs)} runs")
reports = []


def run(job):
    f, mode, fl, data = job
    args = [ASAN] + fl
    if mode == 'file':
        args.append(f)
        inp = None
    else:
        inp = data
    env = dict(os.environ)
    env['ASAN_OPTIONS'] = 'detect_leaks=0:abort_on_error=0:halt_on_error=1'
    try:
        p = subprocess.run(args, input=inp, stdout=subprocess.DEVNULL,
                           stderr=subprocess.PIPE, env=env, timeout=120)
        err = p.stderr.decode('utf-8', 'replace')
    except subprocess.TimeoutExpired as e:
        err = (e.stderr or b'').decode('utf-8', 'replace') + 'TIMEOUT'
        p = None
    hits = [m for m in MARKERS if m in err]
    # The tool's own errors include "ERROR"? no. But ASan prints "ERROR: AddressSanitizer".
    if any(m in err for m in ('AddressSanitizer', 'UndefinedBehaviorSanitizer', 'runtime error:')):
        return (f, mode, fl, err[:4000], p.returncode if p else -999)
    return None


with cf.ThreadPoolExecutor(max_workers=8) as ex:
    for i, res in enumerate(ex.map(run, jobs)):
        if res:
            reports.append(res)
            print("SANITIZER REPORT:", res[0], res[1], res[2], "rc=", res[4])
            print(res[3][:2000])
        if (i + 1) % 2000 == 0:
            print(f"progress {i+1}/{len(jobs)}")

print("sanitizer reports:", len(reports))
sys.exit(1 if reports else 0)
