#!/usr/bin/env python3
"""Run fdtd3d N times and report the max child RSS (KiB) via getrusage."""
import os
import resource
import subprocess
import sys

BIN = '/Volumes/UserFBWorkspace/questions/FS893CE199AB2EU70492R12123B154A8E0/attempts/20261211T164214691647Z/repo/build/validation/Source/fdtd3d'


def run(cwd, args):
    """Returns peak RSS of the child in KiB using a fork+exec so ru_maxrss is per-child."""
    pid = os.fork()
    if pid == 0:
        devnull = os.open(os.devnull, os.O_WRONLY)
        os.dup2(devnull, 1)
        os.dup2(devnull, 2)
        try:
            os.chdir(cwd)
            os.execv(BIN, [BIN] + args)
        except Exception:
            os._exit(127)
    _, status, ru = os.wait4(pid, 0)
    return ru.ru_maxrss, status


if __name__ == "__main__":
    cwd = sys.argv[1]
    os.makedirs(cwd, exist_ok=True)
    rss, status = run(cwd, sys.argv[2:])
    print("peak_rss_kib=%d (%.3f MiB) status=%d" % (rss, rss / 1024.0, status))
