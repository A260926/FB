#!/usr/bin/env python3
"""进程组内存/时间看门狗（macOS 上 RLIMIT_AS、ulimit -v 不生效，改为轮询 RSS）。

用法：memguard.py [--rss-mb N] [--timeout S] [--interval S] -- 命令 参数…
- 命令在新会话（独立进程组）里启动，stdin/stdout/stderr 直接继承。
- 每 interval 秒用 ps 统计该进程组所有进程的 RSS 之和；超过 rss-mb 或超过 timeout
  就 SIGKILL 整个进程组。
- 退出码：命令自身退出码；超内存 137 并在 stderr 打印 MEMGUARD_RSS_EXCEEDED；
  超时 124 并打印 MEMGUARD_TIMEOUT。
"""
import argparse
import os
import signal
import subprocess
import sys
import time


def group_rss_kb(pgid: int) -> int:
    try:
        out = subprocess.run(["ps", "-o", "rss=", "-g", str(pgid)],
                             capture_output=True, text=True, timeout=5).stdout
    except Exception:
        return 0
    total = 0
    for tok in out.split():
        try:
            total += int(tok)
        except ValueError:
            pass
    return total


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--rss-mb", type=int, default=2048)
    ap.add_argument("--timeout", type=float, default=60.0)
    ap.add_argument("--interval", type=float, default=0.05)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        ap.error("缺少命令")
    p = subprocess.Popen(cmd, start_new_session=True)
    pgid = p.pid
    limit_kb = a.rss_mb * 1024
    deadline = time.monotonic() + a.timeout
    reason = None
    while True:
        try:
            rc = p.wait(timeout=a.interval)
            return rc if rc >= 0 else 128 - rc
        except subprocess.TimeoutExpired:
            pass
        if time.monotonic() > deadline:
            reason = "MEMGUARD_TIMEOUT"
        elif group_rss_kb(pgid) > limit_kb:
            reason = "MEMGUARD_RSS_EXCEEDED"
        if reason:
            try:
                os.killpg(pgid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            p.wait()
            print(f"{reason} limit={a.rss_mb}MiB timeout={a.timeout}s cmd={cmd[0]}",
                  file=sys.stderr)
            return 124 if reason == "MEMGUARD_TIMEOUT" else 137


if __name__ == "__main__":
    sys.exit(main())
