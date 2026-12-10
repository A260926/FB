#!/usr/bin/env python3
"""Generate good/bad QOI corpora for hardening verification.

This is scratch test tooling (not part of qoi.h). It implements the QOI
chunk grammar and the strict acceptance rules the hardened decoder must
enforce, so generated cases carry an independent expected verdict.
"""
import os
import struct
import random
import shutil

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
CORPUS = os.path.join(HERE, "corpus")
GOOD = os.path.join(CORPUS, "good")
BAD = os.path.join(CORPUS, "bad")
SAMPLES = os.path.join(ROOT, "samples")

PAD = bytes([0, 0, 0, 0, 0, 0, 0, 1])
MAGIC = b"qoif"


def hdr(w, h, ch, cs=0):
    return MAGIC + struct.pack(">II", w & 0xffffffff, h & 0xffffffff) + bytes([ch, cs])


def s8diff(d):
    # mimic conversion of an int channel difference into signed char
    d &= 0xff
    return d - 256 if d > 127 else d


def qoi_encode(pixels, w, h, ch):
    """Mirror qoi_encode() in qoi.h exactly for the patterns we generate."""
    out = bytearray(hdr(w, h, ch))
    index = [(0, 0, 0, 0)] * 64
    prev = (0, 0, 0, 255)
    px = prev
    run = 0
    px_len = w * h * ch
    px_end = px_len - ch
    for pos in range(0, px_len, ch):
        r, g, b = pixels[pos], pixels[pos + 1], pixels[pos + 2]
        a = pixels[pos + 3] if ch == 4 else 255
        px = (r, g, b, a)
        if px == prev:
            run += 1
            if run == 62 or pos == px_end:
                out.append(0xC0 | (run - 1))
                run = 0
        else:
            if run > 0:
                out.append(0xC0 | (run - 1))
                run = 0
            ipos = (r * 3 + g * 5 + b * 7 + a * 11) & 63
            if index[ipos] == px:
                out.append(0x00 | ipos)
            else:
                index[ipos] = px
                pr, pg, pb, pa = prev
                if a == pa:
                    vr = s8diff(r - pr)
                    vg = s8diff(g - pg)
                    vb = s8diff(b - pb)
                    vg_r = s8diff(vr - vg)
                    vg_b = s8diff(vb - vg)
                    if -3 < vr < 2 and -3 < vg < 2 and -3 < vb < 2:
                        out.append(0x40 | ((vr + 2) << 4) | ((vg + 2) << 2) | (vb + 2))
                    elif -9 < vg_r < 8 and -33 < vg < 32 and -9 < vg_b < 8:
                        out.append(0x80 | (vg + 32))
                        out.append(((vg_r + 8) << 4) | (vg_b + 8))
                    else:
                        out.append(0xFE)
                        out += bytes((r, g, b))
                else:
                    out.append(0xFF)
                    out += bytes((r, g, b, a))
        prev = px
    out += PAD
    return bytes(out)


def strict_verdict(data):
    """Independent re-implementation of the hardened decoder's gate.

    Returns (ok, reason, w, h, ch).
    """
    n = len(data)
    if n < 14 + 8:
        return False, "too-short", None, None, None
    if data[:4] != MAGIC:
        return False, "bad-magic", None, None, None
    w, h = struct.unpack(">II", data[4:12])
    ch, cs = data[12], data[13]
    if w == 0 or h == 0:
        return False, "zero-dim", w, h, ch
    if ch not in (3, 4):
        return False, "bad-channels", w, h, ch
    if cs > 1:
        return False, "bad-colorspace", w, h, ch
    if data[n - 8:n] != PAD:
        return False, "bad-marker", w, h, ch
    end = n - 8
    p = 14
    total = 0
    target = w * h
    while p < end:
        b1 = data[p]
        p += 1
        if b1 == 0xFE:
            extra, npix = 3, 1
        elif b1 == 0xFF:
            extra, npix = 4, 1
        elif (b1 & 0xC0) == 0x80:
            extra, npix = 1, 1
        elif (b1 & 0xC0) == 0xC0:
            extra, npix = 0, (b1 & 0x3F) + 1
        else:
            extra, npix = 0, 1
        if p + extra > end:
            return False, "truncated-chunk", w, h, ch
        p += extra
        total += npix
        if total > target:
            return False, "too-many-pixels", w, h, ch
    if p != end:
        return False, "cursor", w, h, ch
    if total != target:
        return False, "pixel-count-mismatch", w, h, ch
    return True, "ok", w, h, ch


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)
    ok, reason, w, h, ch = strict_verdict(data)
    side = GOOD if ok else BAD
    if os.path.dirname(path) != side:
        # place according to oracle verdict under corpus/<good|bad>/<tag>/
        pass
    return ok, reason


def put(bucket, name, data, tag=""):
    ok, reason = write(os.path.join(CORPUS, bucket, name), data)
    # Also record oracle verdict in a manifest line.
    return ok, reason


def main():
    if os.path.exists(CORPUS):
        shutil.rmtree(CORPUS)
    os.makedirs(GOOD)
    os.makedirs(BAD)

    # ---- Provided samples copied into the corpus -------------------------
    shutil.copy(os.path.join(SAMPLES, "gradient.qoi"), os.path.join(GOOD, "gradient.qoi"))
    shutil.copy(os.path.join(SAMPLES, "tiles.qoi"), os.path.join(GOOD, "tiles.qoi"))
    shutil.copy(os.path.join(SAMPLES, "upload_8192.qoi"), os.path.join(BAD, "upload_8192.qoi"))
    shutil.copy(os.path.join(SAMPLES, "upload_cut.qoi"), os.path.join(BAD, "upload_cut.qoi"))

    # ---- Hand-built good streams with exact pixel accounting -------------
    put("good", "h_1x1_rgb.qoi", hdr(1, 1, 4) + bytes([0xFE, 0x11, 0x22, 0x33]) + PAD)
    put("good", "h_1x1_rgba.qoi", hdr(1, 1, 4) + bytes([0xFF, 0x11, 0x22, 0x33, 0x44]) + PAD)
    put("good", "h_1x1_index0.qoi", hdr(1, 1, 4) + bytes([0x00]) + PAD)
    put("good", "h_1x1_diff.qoi", hdr(1, 1, 4) + bytes([0x40 | (2 << 4) | (2 << 2) | 2]) + PAD)  # dr=dg=db=0
    put("good", "h_1x1_luma.qoi", hdr(1, 1, 4) + bytes([0x80 | 32, 0x00]) + PAD)  # all diffs 0
    put("good", "h_62x1_runmax.qoi", hdr(62, 1, 4) + bytes([0xFD]) + PAD)        # RUN field 61 -> 62 px
    put("good", "h_2x1_runc0_twice.qoi", hdr(2, 1, 4) + bytes([0xC0, 0xC0]) + PAD)
    put("good", "h_63x1_rgb_then_run62.qoi",
        hdr(63, 1, 4) + bytes([0xFE, 1, 2, 3, 0xFD]) + PAD)  # 1 + 62 = 63
    # 1x63: RUN field 61 covers 62 px (0xFD), RUN field 0 covers 1 px (0xC0)
    put("good", "h_1x63_run62_plus1.qoi", hdr(1, 63, 3) + bytes([0xFD, 0xC0]) + PAD)
    put("good", "h_3x3_mix.qoi", hdr(3, 3, 4) + bytes([
        0xFF, 10, 20, 30, 255,   # pixel 1 RGBA
        0x40 | ((1) << 4) | ((-1 + 2) << 2) | (0 + 2),  # pixel2 diff dr=1,dg=-1,db=0
        0x80 | (0 + 32), ((0 + 8) << 4) | (0 + 8),       # pixel3 luma zero-ish
        0xC1,                                              # RUN field1 -> 2 px (pixels 4,5)
        0x05,                                              # INDEX 5 (pixel 6)
        0xFE, 200, 100, 50,                                # RGB (pixel 7)
        0xC0,                                              # RUN field0 (pixel 8)
        0xC0,                                              # RUN field0 (pixel 9)
    ]) + PAD)

    # ---- Encoder-generated good files ------------------------------------
    rng = random.Random(1234)

    def pattern_buf(w, h, ch, kind):
        buf = bytearray(w * h * ch)
        for y in range(h):
            for x in range(w):
                i = (y * w + x) * ch
                if kind == "gradient":
                    r = (x * 255 // max(1, w - 1)) & 0xff
                    g = (y * 255 // max(1, h - 1)) & 0xff
                    b = ((x + y) * 255 // max(1, w + h - 2)) & 0xff
                elif kind == "noise":
                    r, g, b = rng.randrange(256), rng.randrange(256), rng.randrange(256)
                elif kind == "blocks":
                    r = (x // 16 * 37) & 0xff
                    g = (y // 16 * 53) & 0xff
                    b = ((x // 16) ^ (y // 16)) * 17 & 0xff
                else:  # runs / smooth
                    r = (x // 8 * 13) & 0xff
                    g = (y // 8 * 29) & 0xff
                    b = (x + y) % 256
                buf[i] = r
                buf[i + 1] = g
                buf[i + 2] = b
                if ch == 4:
                    buf[i + 3] = 255 if kind != "alpha" else ((x * 17 + y * 31) & 0xff)
        return bytes(buf)

    for w, h, ch, kind, name in [
        (256, 256, 4, "gradient", "g_grad_256_rgba.qoi"),
        (120, 80, 3, "blocks", "g_blocks_120x80_rgb.qoi"),
        (1000, 1, 4, "runs", "g_wide_1000x1_rgba.qoi"),
        (1, 1000, 3, "runs", "g_tall_1x1000_rgb.qoi"),
        (37, 53, 4, "noise", "g_noise_37x53_rgba.qoi"),
        (64, 64, 4, "alpha", "g_alpha_64_rgba.qoi"),
        (1920, 1080, 4, "gradient", "g_grad_1920x1080_rgba.qoi"),
        (512, 512, 3, "noise", "g_noise_512_rgb.qoi"),
    ]:
        px = pattern_buf(w, h, ch, kind)
        put("good", name, qoi_encode(px, w, h, ch))

    # Large solid images: tiny compressed size, huge declared dimensions.
    for w, h, ch, color, name in [
        (8192, 8192, 4, (77, 77, 77, 255), "g_solid_8192_rgba.qoi"),
        (8000, 8000, 3, (10, 20, 30), "g_solid_8000_rgb.qoi"),
        (100000, 1, 4, (200, 100, 50, 255), "g_solid_100000x1_rgba.qoi"),
    ]:
        if ch == 4:
            px = bytes(color) * (w * h)
        else:
            px = bytes(color) * (w * h)
        put("good", name, qoi_encode(px, w, h, ch))

    # ---- Curated bad cases ------------------------------------------------
    # The signature attack: ~100 bytes, huge dims, few chunks, valid marker.
    lie = hdr(8000, 8000, 4) + bytes([
        0xFE, 0x4D, 0xCA, 0x18,   # RGB
        0xE2, 0xC0,               # LUMA-ish + byte (actually RUN? 0xe2&0xc0=0xc0 -> RUN field 0x22=34)
        0x9B, 0x13,               # LUMA
        0xC1,                     # RUN field 1 -> 2 px
    ]) + PAD
    put("bad", "lie_8000_100b.qoi", lie)
    # same shape as the shipped upload_8192 but with 8000x8000 and padding junk
    put("bad", "lie_huge_1.qoi", hdr(0xffffffff, 0xffffffff, 4) + bytes([0x00]) + PAD)
    put("bad", "lie_8192_nomarker.qoi",
        open(os.path.join(SAMPLES, "upload_8192.qoi"), "rb").read()[:-8])
    u8192 = open(os.path.join(SAMPLES, "upload_8192.qoi"), "rb").read()
    put("bad", "u8192_marker_last0.qoi", u8192[:-1] + b"\x00")
    put("bad", "u8192_marker_mid.qoi", u8192[:24] + b"\x01" + u8192[25:])  # flip one zero to 1
    put("bad", "u8192_marker_allzero.qoi", u8192[:-8] + b"\x00" * 8)
    put("bad", "u8192_append_byte.qoi", u8192 + b"\x00")
    put("bad", "u8192_append_markerlike.qoi", u8192 + PAD)
    for cut in range(14, len(u8192)):
        if cut >= 22 and cut <= 31:
            put("bad", f"u8192_trunc_{cut}.qoi", u8192[:cut])
    # truncations of the cut sample and gradient at many lengths
    cut_data = open(os.path.join(SAMPLES, "upload_cut.qoi"), "rb").read()
    for cut in [22, 23, 24, 25, 26, 27, 30, 100, 1000, 50000, 100000, 150000, 196620, 196621]:
        if cut <= len(cut_data):
            put("bad", f"cut_trunc_{cut}.qoi", cut_data[:cut])
    grad = open(os.path.join(SAMPLES, "gradient.qoi"), "rb").read()
    for cut in [22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 100, 1000, 10000, 100000, 200000, 327694, 327700, 327701]:
        if cut <= len(grad):
            put("bad", f"grad_trunc_{cut}.qoi", grad[:cut])
    # marker corruption on the valid gradient
    put("bad", "grad_marker_last0.qoi", grad[:-1] + b"\x00")
    put("bad", "grad_marker_flip.qoi", grad[:-8] + b"\x01" + grad[-7:])
    put("bad", "grad_marker_trunc8.qoi", grad[:-8])
    put("bad", "grad_append.qoi", grad + b"\x00")
    # header corruption
    put("bad", "bad_magic.qoi", b"xxxx" + u8192[4:])
    put("bad", "zero_width.qoi", hdr(0, 100, 4) + PAD)
    put("bad", "zero_height.qoi", hdr(100, 0, 4) + PAD)
    put("bad", "ch2.qoi", hdr(4, 4, 2) + PAD)
    put("bad", "ch5.qoi", hdr(4, 4, 5) + PAD)
    put("bad", "cs2.qoi", hdr(4, 4, 4, 2) + PAD)
    # header-only + marker claims 1x1 but no pixel chunk
    put("bad", "hdronly_1x1.qoi", hdr(1, 1, 4) + PAD)
    put("bad", "hdronly_2x2.qoi", hdr(2, 2, 4) + PAD)
    # truncated chunk payloads sitting before the marker
    put("bad", "trunc_rgb_2of3.qoi", hdr(1, 1, 4) + bytes([0xFE, 0x01, 0x02]) + PAD)
    put("bad", "trunc_rgba_3of4.qoi", hdr(1, 1, 4) + bytes([0xFF, 0x01, 0x02, 0x03]) + PAD)
    put("bad", "trunc_luma_0of1.qoi", hdr(1, 1, 4) + bytes([0x80]) + PAD)
    # right number of pixels but marker wrong
    put("bad", "1x1_okstream_badmarker.qoi",
        hdr(1, 1, 4) + bytes([0xFE, 1, 2, 3]) + b"\x00" * 8)
    # exact pixels plus one extra INDEX before marker -> too many
    put("bad", "1x1_plus_extra_index.qoi",
        hdr(1, 1, 4) + bytes([0xFE, 1, 2, 3, 0x00]) + PAD)
    # claims 2 pixels but stream has 1
    put("bad", "claim2_have1.qoi", hdr(2, 1, 4) + bytes([0xFE, 1, 2, 3]) + PAD)
    # claims 1 pixel but stream has run covering 62
    put("bad", "claim1_have62.qoi", hdr(1, 1, 4) + bytes([0xFD]) + PAD)
    # size below minimum
    put("bad", "tiny_10.qoi", hdr(1, 1, 4)[:10])
    put("bad", "tiny_21.qoi", hdr(1, 1, 4) + PAD[:7])

    # ---- Random mutations of every seed file (structure may go either way;
    #      the C harness checks the verdict against strict_verdict) --------
    mut_rng = random.Random(999)
    seeds = [u8192, cut_data, grad,
             qoi_encode(pattern_buf(64, 64, 4, "gradient"), 64, 64, 4),
             qoi_encode(pattern_buf(16, 16, 3, "noise"), 16, 16, 3)]
    mut_dir = os.path.join(CORPUS, "mut")
    os.makedirs(mut_dir, exist_ok=True)
    manifest = []
    for si, seed in enumerate(seeds):
        for mi in range(120):
            d = bytearray(seed)
            kind = mut_rng.randrange(6)
            if kind == 0 and len(d) > 0:  # flip byte
                d[mut_rng.randrange(len(d))] ^= 1 << mut_rng.randrange(8)
            elif kind == 1 and len(d) > 1:  # truncate
                d = d[:mut_rng.randrange(1, len(d) + 1)]
            elif kind == 2:  # append byte(s)
                d += bytes(mut_rng.randrange(2) for _ in range(mut_rng.randrange(1, 9)))
            elif kind == 3 and len(d) > 0:  # insert byte
                pos = mut_rng.randrange(len(d) + 1)
                d[pos:pos] = bytes([mut_rng.randrange(256)])
            elif kind == 4 and len(d) > 2:  # overwrite a chunk-ish region
                pos = mut_rng.randrange(len(d))
                d[pos] = mut_rng.choice([0xFE, 0xFF, 0x80, 0xC0, 0xFD, 0x00, 0x40])
            else:  # duplicate a byte
                if d:
                    pos = mut_rng.randrange(len(d))
                    d.insert(pos, d[pos])
            data = bytes(d)
            name = f"mut_s{si}_{mi:03d}.qoi"
            path = os.path.join(mut_dir, name)
            with open(path, "wb") as f:
                f.write(data)
            ok, reason, w, h, ch = strict_verdict(data)
            manifest.append((os.path.relpath(path, CORPUS), ok, reason))
    with open(os.path.join(CORPUS, "manifest.tsv"), "w") as f:
        for rel, ok, reason in manifest:
            f.write(f"{rel}\t{'GOOD' if ok else 'BAD'}\t{reason}\n")

    # Summarize curated verdicts
    counts = {"good": 0, "bad": 0}
    for bucket in (GOOD, BAD):
        for fn in sorted(os.listdir(bucket)):
            p = os.path.join(bucket, fn)
            data = open(p, "rb").read()
            ok, reason, *_ = strict_verdict(data)
            expected_bucket = os.path.basename(bucket)
            actual = "good" if ok else "bad"
            if actual != expected_bucket:
                print(f"ORACLE MISMATCH: {expected_bucket}/{fn} -> {actual} ({reason})")
            counts[actual] += 1
    print(f"curated corpus: good={counts['good']} bad={counts['bad']} "
          f"mutations={len(manifest)}")
    mg = sum(1 for _, ok, _ in manifest if ok)
    print(f"mutations oracle: good={mg} bad={len(manifest)-mg}")


if __name__ == "__main__":
    main()
