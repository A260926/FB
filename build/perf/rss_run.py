#!/usr/bin/env python3
"""Run one cbordump invocation under allocwatch and report alloc stats plus
the child's peak resident set size (ru_maxrss, bytes on macOS).

Usage: rss_run.py <sample> <file|pipe> <flag...> -- cbordump-args...
Simpler: rss_run.py <sample-path> <mode> <label> <cbordump> <dylib> <statout> [flags...]
"""
import os
import resource
import subprocess
import sys
import tempfile

sample_path = sys.argv[1]
mode = sys.argv[2]            # 'file' or 'pipe'
cbordump = sys.argv[3]
dylib = sys.argv[4]
statpath = sys.argv[5]
flags = sys.argv[6:]

data = open(sample_path, 'rb').read()
env = dict(os.environ)
if dylib != '-':
    env['DYLD_INSERT_LIBRARIES'] = dylib
    env['ALLOCWATCH_OUT'] = statpath
else:
    statpath = None

args = [cbordump] + flags
inp = data if mode == 'pipe' else None
if mode == 'file':
    args.append(sample_path)

p = subprocess.run(args, input=inp, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
rss = resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss  # bytes on Darwin
stats = {}
if statpath:
    try:
        for line in open(statpath):
            k, v = line.split()[:2]
            stats[k] = int(v)
    except FileNotFoundError:
        pass

err = p.stderr.decode('utf-8', 'replace').strip()
if ': ' in err:
    err = err.split(': ', 1)[1]
print(f"rc={p.returncode} in={len(data)} out={len(p.stdout)} rss_max={rss} "
      f"calls={stats.get('calls')} peak_heap={stats.get('peak')} err={err[:70]}")
