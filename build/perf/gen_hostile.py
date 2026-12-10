#!/usr/bin/env python3
"""Generate the hostile CBOR scenarios described in the task brief.

All files are written into the directory given as argv[1].
"""
import os
import struct
import sys


def head(major, n):
    if n < 24:
        return bytes([major << 5 | n])
    if n < 0x100:
        return bytes([major << 5 | 24, n])
    if n < 0x10000:
        return bytes([major << 5 | 25]) + struct.pack('>H', n)
    if n < 0x100000000:
        return bytes([major << 5 | 26]) + struct.pack('>I', n)
    return bytes([major << 5 | 27]) + struct.pack('>Q', n)


out = sys.argv[1]
os.makedirs(out, exist_ok=True)

N_CHUNKS = 150_000
# 150k one-byte text chunks; the LAST chunk header declares 128 bytes but
# only one payload byte (and no Break) remains -> truncation while reading
# the final chunk.
parts = [b'\x7f']
for i in range(N_CHUNKS - 1):
    parts.append(b'\x61')
    parts.append(bytes([97 + (i % 26)]))
# final chunk: text major, 1-byte length form, declared length 128
parts.append(b'\x78\x80')
parts.append(b'b')
chunk_trunc = b''.join(parts)
with open(os.path.join(out, 'h-chunk-trunc.cbor'), 'wb') as f:
    f.write(chunk_trunc)

# ~3 MiB definite-length text, all ASCII except the final byte (invalid UTF-8)
N_TEXT = 3 * 1024 * 1024
body = bytes(97 + (i % 26) for i in range(N_TEXT - 1)) + b'\xff'
bad_tail = head(3, N_TEXT) + body
with open(os.path.join(out, 'h-bad-tail-3m.cbor'), 'wb') as f:
    f.write(bad_tail)

# map with a key built from tens of thousands of 1-byte chunks (valid,
# closed with Break), followed by a value whose length header promises a
# large payload that is entirely absent.
K = 40_000
m = [b'\xa1', b'\x7f']
for i in range(K):
    m.append(b'\x61')
    m.append(bytes([97 + (i % 26)]))
m.append(b'\xff')                 # end of key chunks
m.append(b'\x7a' + struct.pack('>I', 0x00100000))  # value: text len 1 MiB, no payload
map_trunc = b''.join(m)
with open(os.path.join(out, 'h-map-key-trunc-value.cbor'), 'wb') as f:
    f.write(map_trunc)

# plain 2 MiB input (valid integer-ish document? make it a 2MiB text of
# ASCII so the read path alone is exercised); used for pipe read counts.
N_READ = 2 * 1024 * 1024
read_input = head(3, N_READ) + bytes(97 + (i % 26) for i in range(N_READ))
with open(os.path.join(out, 'h-read-2m.cbor'), 'wb') as f:
    f.write(read_input)

# tiny baseline document (a few bytes)
with open(os.path.join(out, 'tiny.cbor'), 'wb') as f:
    f.write(b'\x61x')            # text "x"

# valid chunked text of 150k chunks (output-equivalence / stress)
valid_chunks = [b'\x7f']
for i in range(N_CHUNKS):
    valid_chunks.append(b'\x61')
    valid_chunks.append(bytes([97 + (i % 26)]))
valid_chunks.append(b'\xff')
with open(os.path.join(out, 'valid-chunk-150k.cbor'), 'wb') as f:
    f.write(b''.join(valid_chunks))

for name in sorted(os.listdir(out)):
    p = os.path.join(out, name)
    if os.path.isfile(p):
        print(f"{name}\t{os.path.getsize(p)}")
