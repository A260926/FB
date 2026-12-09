#!/usr/bin/env python3
# Writes a few hostile-but-small CBOR documents into the given directory.
import os, struct, sys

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
letters = bytes(97 + i % 26 for i in range(1 << 20))

samples = {
    # indefinite-length text made of 50k one-byte chunks
    'chunked-text.cbor': b'\x7f' + b''.join(b'\x61' + letters[i:i + 1] for i in range(50000)) + b'\xff',
    # 1 MiB text whose final byte is not UTF-8
    'bad-tail-text.cbor': head(3, len(letters)) + letters[:-1] + b'\xff',
    # 1 MiB byte string (rendered as base64url)
    'bytes.cbor': head(2, len(letters)) + letters,
}
for name, data in samples.items():
    with open(os.path.join(out, name), 'wb') as f:
        f.write(data)
    print(name)
