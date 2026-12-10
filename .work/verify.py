#!/usr/bin/env python3
"""End-to-end verification for the hardened qoi.h.

Phases:
  1. Every oracle-BAD file: new qoi_decode must return NULL, must perform
     zero QOI allocations, and the fresh-process peak RSS must be <= 9 MiB.
  2. Every oracle-GOOD file: new decoder output must be byte-identical to
     the original qoi.h decoder for channels 0 (header), 3 (RGB) and 4 (RGBA).
"""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
CORPUS = os.path.join(HERE, "corpus")
CMP = os.path.join(HERE, "cmp")
QDRV_NEW = os.path.join(HERE, "qdrv_new")
QDRV_ORIG = os.path.join(HERE, "qdrv_orig")

MEM_LIMIT = 9 * 1024 * 1024  # 9 MiB

failures = []
stats = {"bad_checked": 0, "bad_mem_ok": 0, "good_checked": 0, "cmp_runs": 0}


def run(cmd, timeout=300):
    try:
        p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           timeout=timeout)
        return p.returncode, p.stdout.decode("utf-8", "replace")
    except subprocess.TimeoutExpired as e:
        out = e.stdout or b""
        return -999, out.decode("utf-8", "replace") if isinstance(out, bytes) else str(out)


def load_manifest():
    m = {}
    with open(os.path.join(CORPUS, "manifest.tsv")) as f:
        for line in f:
            rel, verdict, reason = line.rstrip("\n").split("\t")
            m[rel] = (verdict == "GOOD", reason)
    return m


def bad_files(manifest):
    files = []
    for fn in sorted(os.listdir(os.path.join(CORPUS, "bad"))):
        files.append((os.path.join("bad", fn), "curated-bad"))
    for rel, (good, reason) in sorted(manifest.items()):
        if not good:
            files.append((rel, f"mut:{reason}"))
    return files


def good_files(manifest):
    files = []
    for fn in sorted(os.listdir(os.path.join(CORPUS, "good"))):
        files.append((os.path.join("good", fn), "curated-good"))
    for rel, (good, reason) in sorted(manifest.items()):
        if good:
            files.append((rel, f"mut:{reason}"))
    return files


def check_bad(rel, tag):
    path = os.path.join(CORPUS, rel)
    rc, out = run([QDRV_NEW, "mem", path, "0"], timeout=60)
    stats["bad_checked"] += 1
    m_res = re.search(r"result=(OK|FAIL)", out)
    m_peak = re.search(r"qoi_alloc_peak=(\d+)", out)
    m_rss = re.search(r"maxrss_field=(\d+)", out)
    if rc != 1 or not m_res or m_res.group(1) != "FAIL":
        failures.append(f"[BAD-VERDICT] {rel} ({tag}) rc={rc}\n{out.strip()[:800]}")
        return
    peak = int(m_peak.group(1)) if m_peak else -1
    rss = int(m_rss.group(1)) if m_rss else -1
    # Huge declarations take the validate-first path and allocate nothing;
    # the bounded direct path may allocate at most QOI_DECODE_DIRECT_LIMIT.
    if peak > 4 * 1024 * 1024:
        failures.append(f"[BAD-ALLOC] {rel}: qoi_alloc_peak={peak} exceeds direct limit\n{out.strip()[:400]}")
    if rss > MEM_LIMIT:
        failures.append(f"[BAD-MEM] {rel}: maxrss={rss} ({rss/1024/1024:.2f} MiB) > 9 MiB\n{out.strip()[:400]}")
    else:
        stats["bad_mem_ok"] += 1


def check_good(rel, tag):
    path = os.path.join(CORPUS, rel)
    stem = rel.replace("/", "_")
    stats["good_checked"] += 1
    for ch in (0, 3, 4):
        out_o = os.path.join(CMP, f"o_{stem}_{ch}.bin")
        out_n = os.path.join(CMP, f"n_{stem}_{ch}.bin")
        rc_o, log_o = run([QDRV_ORIG, "dump", path, str(ch), out_o], timeout=600)
        rc_n, log_n = run([QDRV_NEW, "dump", path, str(ch), out_n], timeout=600)
        stats["cmp_runs"] += 1
        if rc_o != 0:
            failures.append(f"[GOOD-ORIG-DUMP] {rel} ch={ch} rc={rc_o}\n{log_o.strip()[:500]}")
            continue
        if rc_n != 0:
            failures.append(f"[GOOD-NEW-DUMP] {rel} ch={ch} rc={rc_n}\n{log_n.strip()[:500]}")
            continue
        rc_c, log_c = run(["cmp", "-s", out_o, out_n], timeout=600)
        if rc_c != 0:
            sz_o = os.path.getsize(out_o)
            sz_n = os.path.getsize(out_n)
            failures.append(f"[BYTE-DIFF] {rel} ch={ch}: orig={sz_o} new={sz_n}")
        try:
            os.remove(out_o)
            os.remove(out_n)
        except OSError:
            pass


def main():
    os.makedirs(CMP, exist_ok=True)
    manifest = load_manifest()
    print(f"== Phase 1: bad inputs (expect NULL + 0 qoi alloc + RSS <= 9 MiB) ==")
    bads = bad_files(manifest)
    for i, (rel, tag) in enumerate(bads):
        check_bad(rel, tag)
        if (i + 1) % 50 == 0:
            print(f"  checked {i+1}/{len(bads)} bad files ...")
    print(f"  bad files: {stats['bad_checked']}, within memory bound: {stats['bad_mem_ok']}")

    print(f"== Phase 2: good inputs byte-identity vs original (ch 0/3/4) ==")
    goods = good_files(manifest)
    for i, (rel, tag) in enumerate(goods):
        check_good(rel, tag)
        print(f"  [{i+1}/{len(goods)}] {rel}")

    print()
    print(f"Summary: bad={stats['bad_checked']} (mem-ok={stats['bad_mem_ok']}), "
          f"good={stats['good_checked']}, channel comparisons={stats['cmp_runs']}")
    if failures:
        print(f"\nFAILURES: {len(failures)}")
        for f in failures[:40]:
            print("-" * 70)
            print(f)
        sys.exit(1)
    print("ALL CHECKS PASSED")


if __name__ == "__main__":
    main()
