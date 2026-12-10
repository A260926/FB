#!/usr/bin/env python3
"""Measure cbordump allocator traffic and capture exact outputs.

Runs the instrumented cbordump (allocwatch.dylib via DYLD_INSERT_LIBRARIES)
on each sample in file and pipe mode for several -j flag combinations.
Prints a TSV report and writes captured outputs under <outdir>/captured.
"""
import hashlib
import os
import subprocess
import sys
import tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
CBORDUMP = os.environ.get('CBORDUMP', os.path.join(ROOT, 'build', 'tools', 'cbordump', 'cbordump'))
DYLIB = os.path.join(ROOT, 'build', 'allocwatch.dylib')
SAMPLES = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'build', 'perf', 'samples'))
LABEL = os.environ.get('MEASURE_LABEL', 'run')
CAP = os.path.join(os.path.dirname(SAMPLES), f'captured-{LABEL}')

FLAGSETS = [
    ('j', ['-j']),
    ('jM', ['-j', '-M']),
    ('jS', ['-j', '-S']),
    ('jO', ['-j', '-O']),
    ('jU', ['-j', '-U']),
    ('jMSO', ['-j', '-M', '-S', '-O']),
    ('jMSOU', ['-j', '-M', '-S', '-O', '-U']),
]

os.makedirs(CAP, exist_ok=True)


def run_one(name, mode, flags, data):
    statfd, statpath = tempfile.mkstemp(prefix='aw-', dir=os.path.dirname(SAMPLES))
    os.close(statfd)
    env = dict(os.environ)
    env['DYLD_INSERT_LIBRARIES'] = DYLIB
    env['ALLOCWATCH_OUT'] = statpath
    args = [CBORDUMP] + flags
    stdin = None
    if mode == 'file':
        path = os.path.join(SAMPLES, name)
        args.append(path)
        inp = None
    else:
        inp = data
    try:
        p = subprocess.run(args, input=inp, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           env=env, timeout=120)
        rc = p.returncode
        out, err = p.stdout, p.stderr
    except subprocess.TimeoutExpired as e:
        rc = -999
        out = e.stdout or b''
        err = (e.stderr or b'') + b'TIMEOUT'
    calls = peak = abytes = -1
    try:
        with open(statpath) as f:
            for line in f:
                k, v = line.split()[:2]
                if k == 'calls':
                    calls = int(v)
                elif k == 'peak':
                    peak = int(v)
                elif k == 'bytes':
                    abytes = int(v)
    except FileNotFoundError:
        pass
    finally:
        try:
            os.unlink(statpath)
        except OSError:
            pass
    return rc, out, err, calls, peak, abytes


def main():
    names = sorted(n for n in os.listdir(SAMPLES) if n.endswith('.cbor'))
    print('\t'.join(['sample', 'mode', 'flags', 'size', 'rc', 'outlen', 'outsha',
                    'calls', 'peak', 'abytes', 'stderr']))
    for name in names:
        data = open(os.path.join(SAMPLES, name), 'rb').read()
        for mode in ('file', 'pipe'):
            for flabel, flags in FLAGSETS:
                rc, out, err, calls, peak, abytes = run_one(name, mode, flags, data)
                sha = hashlib.sha256(out).hexdigest()[:16]
                err1 = err.decode('utf-8', 'replace').strip().replace('\t', ' ')
                # cbordump prefixes "<fname>: " or "-: "
                if ': ' in err1:
                    err1 = err1.split(': ', 1)[1]
                capname = f"{name}.{mode}.{flabel}.out"
                with open(os.path.join(CAP, capname), 'wb') as f:
                    f.write(out)
                with open(os.path.join(CAP, capname + '.err'), 'wb') as f:
                    f.write(err)
                print('\t'.join(map(str, [name, mode, flabel, len(data), rc, len(out), sha,
                                          calls, peak, abytes, err1[:80]])))


if __name__ == '__main__':
    main()
