#!/usr/bin/env python3
"""Cross-check qrun_new.tsv verdicts against gen_corpus.strict_verdict."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gen_corpus import strict_verdict, CORPUS, SAMPLES  # noqa

HERE = os.path.dirname(os.path.abspath(__file__))
tsv = os.path.join(HERE, "qrun_new.tsv")

mismatch = []
total = 0
ok_count = 0
with open(tsv) as f:
    for line in f:
        parts = line.rstrip("\n").split("\t")
        if len(parts) < 2:
            continue
        verdict, path = parts[0], parts[1]
        total += 1
        data = open(path, "rb").read()
        expected_ok, reason, w, h, ch = strict_verdict(data)
        got_ok = verdict == "OK"
        if got_ok:
            ok_count += 1
        if got_ok != expected_ok:
            mismatch.append((os.path.relpath(path, HERE), verdict,
                             "expected-GOOD" if expected_ok else f"expected-BAD({reason})"))

print(f"total={total} decoder_OK={ok_count} oracle_good_should_match")
if mismatch:
    print(f"MISMATCHES {len(mismatch)}:")
    for m in mismatch[:60]:
        print(" ", m)
    sys.exit(1)
print("VERDICTS MATCH ORACLE FOR ALL FILES")
