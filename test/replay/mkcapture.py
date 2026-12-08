#!/usr/bin/env python3
"""Write two sample client->broker captures (MQTT v5) for replay.c.

  sample.bin   mixed traffic: publishes of assorted sizes, acks, pings,
               subscribes
  backlog.bin  a few MB of small QoS 1 publishes and acks, the kind of
               backlog a busy client leaves in the socket buffer
"""
import os
import random
import sys

out = sys.argv[1] if len(sys.argv) > 1 else "."
rng = random.Random(7)


def enc_len(n):
    out = []
    while True:
        b = n % 128
        n //= 128
        if n:
            b |= 0x80
        out.append(b)
        if not n:
            return bytes(out)


def pkt(cmd, body):
    return bytes([cmd]) + enc_len(len(body)) + body


sample = []
for _ in range(300):
    r = rng.random()
    if r < 0.6:
        n = rng.choice([5, 60, 127, 128, 200, 256, 300, 1000, 4096, 9000, 16384, 30000])
        sample.append(pkt(0x30 | (rng.choice([0, 1]) << 1), rng.randbytes(n)))
    elif r < 0.8:
        sample.append(pkt(0x40, rng.randbytes(2)))
    elif r < 0.9:
        sample.append(pkt(0xC0, b""))
    else:
        sample.append(pkt(0x82, rng.randbytes(rng.choice([12, 140]))))
with open(os.path.join(out, "sample.bin"), "wb") as f:
    f.write(b"".join(sample))

backlog = []
size = 0
while size < 2 * 1024 * 1024:
    if rng.random() < 0.75:
        p = pkt(0x32, rng.randbytes(rng.randint(20, 100)))
    else:
        p = pkt(0x40, rng.randbytes(2))
    backlog.append(p)
    size += len(p)
with open(os.path.join(out, "backlog.bin"), "wb") as f:
    f.write(b"".join(backlog))
