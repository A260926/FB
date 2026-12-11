#!/usr/bin/env python3
"""Replay a pipelined producer batch against a local beanstalkd.

usage: python3 adm/pipeline-demo.py [path/to/beanstalkd]

Starts the server on a Unix socket in a private temp dir, writes the whole
batch without waiting for replies (the way our producers do), then reads the
replies back.  Every command in the batch gets exactly one reply.
"""
import os
import random
import resource
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time


def batch(seed=7):
    rng = random.Random(seed)
    cmds = []
    tubes = [b"default", b"orders", b"mail.out", b"thumbs"]
    for i in range(3000):
        r = rng.random()
        if r < 0.55:
            n = rng.choice([5, 40, 200, 900, 4000])
            if rng.random() < 0.03:
                n = rng.randrange(20000, 60000)
            body = bytes(rng.choice(b"abcdefghijklmnopqrstuvwxyz0123456789 {}:,\"") for _ in range(n))
            cmds.append(b"put %d 0 60 %d\r\n" % (rng.randrange(1 << 16), n) + body + b"\r\n")
        elif r < 0.7:
            cmds.append(b"reserve-with-timeout 0\r\n")
        elif r < 0.8:
            cmds.append(b"delete %d\r\n" % rng.randrange(1, 3000))
        elif r < 0.9:
            cmds.append(b"use " + rng.choice(tubes) + b"\r\n")
        elif r < 0.995:
            cmds.append(b"watch " + rng.choice(tubes) + b"\r\n")
        else:
            # a client bug we see in production: a mangled, over-long line
            n = rng.choice([300, 449, 1000])
            cmds.append(b"X" * (n - 2) + b"\r\n")
    # one oversized job (default max job size is 65535 bytes)
    cmds.insert(1500, b"put 0 0 60 800000\r\n" + b"z" * 800000 + b"\r\n")
    cmds.append(b"quit\r\n")
    return cmds


def count_replies(buf):
    n, i = 0, 0
    while True:
        j = buf.find(b"\r\n", i)
        if j < 0:
            return n
        line = buf[i:j]
        i = j + 2
        n += 1
        w = line.split(b" ")
        if w[0] in (b"RESERVED", b"FOUND", b"OK") and len(w) >= 2:
            i += int(w[-1]) + 2


def main():
    binary = sys.argv[1] if len(sys.argv) > 1 else "./beanstalkd"
    d = tempfile.mkdtemp(prefix="bs-demo-")
    path = os.path.join(d, "sock")
    srv = subprocess.Popen([binary, "-l", "unix:" + path])
    try:
        for _ in range(500):
            try:
                s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                s.connect(path)
                break
            except OSError:
                s.close()
                time.sleep(0.01)
        cmds = batch()
        data = b"".join(cmds)
        t0 = time.time()
        threading.Thread(target=s.sendall, args=(data,), daemon=True).start()
        out = b""
        s.settimeout(5)
        while True:
            try:
                b = s.recv(1 << 20)
            except socket.timeout:
                print("server stopped answering")
                break
            if not b:
                break
            out += b
        dt = time.time() - t0
    finally:
        srv.send_signal(signal.SIGTERM)
        srv.wait()
        shutil.rmtree(d, ignore_errors=True)
    ru = resource.getrusage(resource.RUSAGE_CHILDREN)
    got = count_replies(out) + (0 if out.endswith(b"\r\n") or not out else 1)
    # "quit" has no reply
    print("commands sent      %d (%.2f MiB)" % (len(cmds) - 1, len(data) / 1048576.0))
    print("replies received   %d" % got)
    print("wall time          %.3f s" % dt)
    print("server cpu (u+s)   %.3f s" % (ru.ru_utime + ru.ru_stime))


if __name__ == "__main__":
    main()
