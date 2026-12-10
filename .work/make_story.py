#!/usr/bin/env python3
"""Craft the exact attack shape from the report: ~100 bytes, header claims
8000x8000, a varied handful of chunks and a correct end marker."""
import struct, os
HERE = os.path.dirname(os.path.abspath(__file__))
PAD = bytes([0]*7 + [1])
hdr = b"qoif" + struct.pack(">II", 8000, 8000) + bytes([4, 0])
chunks = bytearray()
chunks += bytes([0xFE, 0x12, 0x34, 0x56])      # RGB
chunks += bytes([0xFF, 0xAA, 0xBB, 0xCC, 0xFF]) # RGBA
chunks += bytes([0x40 | (2 << 4) | (1 << 2) | 0])  # DIFF
chunks += bytes([0x80 | 20, 0x44])              # LUMA
chunks += bytes([0xC0 | 61])                    # RUN max field -> 62 px
chunks += bytes([0x05])                         # INDEX
chunks += bytes([0xC1])                         # RUN field 1 -> 2 px
chunks += bytes([0x9B, 0x13])                   # LUMA
chunks += bytes([0xFD])                         # RUN 62 px
# pad chunk region with a few harmless INDEX bytes to reach ~100 total
while len(hdr) + len(chunks) + len(PAD) < 100:
    chunks += bytes([0x00 | (len(chunks) & 0x3F)])
data = hdr + bytes(chunks) + PAD
out = os.path.join(HERE, "corpus", "bad", "story_100b_8000.qoi")
with open(out, "wb") as f:
    f.write(data)
print(out, len(data), "bytes; chunk pixels far below 64000000")
