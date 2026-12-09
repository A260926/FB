"""Rough health check for the ingest service's hashing path.

Mirrors how the upload service uses blake3: one keyed hasher template per
tenant (max_threads=4), copied per object; one open hasher per in-flight
multipart upload; big parts hashed on a worker thread while the event loop
keeps ticking.
"""
import os
import random
import subprocess
import sys
import threading
import time

from blake3 import blake3


def os_threads():
    if os.path.isdir("/proc/self/task"):
        return len(os.listdir("/proc/self/task"))
    out = subprocess.run(["ps", "-M", "-p", str(os.getpid())], capture_output=True, text=True).stdout
    return len(out.strip().splitlines()) - 1


rng = random.Random(0)
key = rng.randbytes(32)

# 1. per-object hashing from a tenant template
template = blake3(rng.randbytes(4096), key=key, max_threads=4)
objs = [rng.randbytes(800 + i % 1200) for i in range(200)]
t0 = time.perf_counter()
for o in objs:
    template.copy().update(o).digest()
    blake3(o, max_threads=4).digest()
el = time.perf_counter() - t0
print(f"per-object: {el / len(objs) * 1e6:.1f} us/object")

# 2. open multipart uploads
base = os_threads()
uploads = [blake3(rng.randbytes(70000), max_threads=4) for _ in range(50)]
print(f"50 open uploads: OS threads {base} -> {os_threads()}")
del uploads

# 3. event-loop stall while a worker hashes big parts
for label, mt in (("single", 1), ("auto", blake3.AUTO), ("max_threads=4", 4)):
    part = rng.randbytes(64 << 20)
    h = blake3(max_threads=mt)
    done = threading.Event()

    def work():
        for _ in range(4):
            h.update(part)
        done.set()

    th = threading.Thread(target=work)
    last = time.perf_counter()
    worst = 0.0
    th.start()
    while not done.is_set():
        time.sleep(0.001)
        now = time.perf_counter()
        worst = max(worst, now - last)
        last = now
    th.join()
    print(f"event loop worst tick gap while hashing ({label}): {worst * 1000:.1f} ms")
