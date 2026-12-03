#!/usr/bin/env python3
# Generate deterministic interlaced-friendly raw YUV420p sources for IVTC fixtures.
import sys, os

OUT = sys.argv[1] if len(sys.argv) > 1 else "scratch/gen"
os.makedirs(OUT, exist_ok=True)

W = H = 64
CW = CH = W // 2  # 32x32 chroma plane (H/2 rows)

def frame_field_rows(field_labels):
    """field_labels: list of 20 labels for the 20 field-times of 10 frames.
    Each output frame n has even Y rows from label 2n (top), odd from 2n+1 (bottom).
    Field content is a smooth vertical gradient keyed by label so same-label fields
    are nearly identical and cross-label weaves show comb."""
    data = bytearray()
    for n in range(10):
        lt = field_labels[2*n]      # top/even rows
        lb = field_labels[2*n+1]    # bottom/odd rows
        yplane = bytearray(W*H)
        for y in range(H):
            lab = lt if (y & 1) == 0 else lb
            base = 24 + 16*lab
            for x in range(W):
                # smooth spatial pattern within a field row set
                v = base + 6*((x//8 + y//16) % 3) + 2*(x & 7)
                yplane[y*W+x] = max(0, min(255, v))
        data += yplane
        for p in range(2):
            cplane = bytearray(CW*CH)
            for y in range(CH):
                lab = lt if (y & 1) == 0 else lb
                cv = 100 + 20*p + 3*lab
                for x in range(CW):
                    cplane[y*CW+x] = max(0, min(255, cv + ((x//8 + y//8) & 3)))
            data += cplane
    return bytes(data)

# 3:2 pulldown style labels over 20 field times (matches fixture_source.c pattern)
pulldown = [0,0,1,1,1,2,2,3,3,3,4,4,5,5,5,6,6,7,7,7]
with open(os.path.join(OUT, "pulldown64.yuv"), "wb") as f:
    f.write(frame_field_rows(pulldown))

# alternating distinct fields (pure interlaced video, no repeats)
alt = [j & 7 for j in range(20)]
with open(os.path.join(OUT, "alt64.yuv"), "wb") as f:
    f.write(frame_field_rows(alt))

# constant color 32x32 for RFF experiments
def const_stream(w, h, nframes, yv, cb, cr):
    cw, ch = w//2, h//2
    out = bytearray()
    for _ in range(nframes):
        out += bytes([yv])*(w*h)
        out += bytes([cb])*(cw*ch)
        out += bytes([cr])*(cw*ch)
    return bytes(out)

with open(os.path.join(OUT, "const32.yuv"), "wb") as f:
    f.write(const_stream(32, 32, 6, 40, 88, 168))

# 48x32 smooth for BFF variety
with open(os.path.join(OUT, "smooth48.yuv"), "wb") as f:
    f.write(const_stream(48, 32, 8, 120, 140, 60))

print("generated", os.listdir(OUT))
