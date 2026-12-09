#!/usr/bin/env python3
"""Inspect CAF containers: atom layout, desc format, kuki ALAC cookie, pakt sizes."""
import struct
import sys


def be64(b, o=0):
    return struct.unpack_from(">Q", b, o)[0]


def be32(b, o=0):
    return struct.unpack_from(">I", b, o)[0]


def be16(b, o=0):
    return struct.unpack_from(">H", b, o)[0]


def ber(data, off):
    val = 0
    start = off
    for _ in range(5):
        b = data[off]
        off += 1
        val = (val << 7) | (b & 0x7F)
        if not (b & 0x80):
            return val, off - start
    raise ValueError("BER too long")


def main(path):
    with open(path, "rb") as f:
        d = f.read()
    print(f"== {path}  ({len(d)} bytes)")
    assert d[:4] == b"caff"
    ver, flags = be16(d, 4), be16(d, 6)
    print(f"caff version={ver} flags={flags}")
    off = 8
    data_start = data_size = None
    pakt_hdr = None
    cookie = None
    while off + 12 <= len(d):
        typ = d[off:off + 4]
        size = be64(d, off + 4)
        print(f"  atom {typ!r} offset={off} headerSize={size}")
        body = off + 12
        if typ == b"desc":
            sr = struct.unpack_from(">d", d, body)[0]
            fmt_id = be32(d, body + 8)
            fmt_flags = be32(d, body + 12)
            bpp = be32(d, body + 16)
            fpp = be32(d, body + 20)
            ch = be32(d, body + 24)
            bpc = be32(d, body + 28)
            print(f"    desc: rate={sr} fmt={chr(fmt_id>>24)}{chr((fmt_id>>16)&255)}{chr((fmt_id>>8)&255)}{chr(fmt_id&255)}"
                  f" flags={fmt_flags} bytes/pkt={bpp} frames/pkt={fpp} ch={ch} bits/ch={bpc}")
        elif typ == b"kuki":
            cookie = d[body:body + size]
            print(f"    kuki {size} bytes: {cookie.hex()}")
            # parse possible frma/alac wrappers
            p = 0
            rem = size
            if rem >= 8 and cookie[4:8] == b"frma":
                p += 12
                rem -= 12
            if rem >= 8 and cookie[4:8] == b"alac":
                p += 12
                rem -= 12
            if rem >= 24:
                c = cookie[p:p + 24]
                frame_length = be32(c, 0)
                compat, bitdepth, pb, mb, kb, nch = c[4], c[5], c[6], c[7], c[8], c[9]
                maxrun = be16(c, 10)
                maxframe = be32(c, 12)
                avgbr = be32(c, 16)
                rate = be32(c, 20)
                print(f"    ALACSpecificConfig: frameLength={frame_length} ver={compat} bitDepth={bitdepth} "
                      f"pb={pb} mb={mb} kb={kb} ch={nch} maxRun={maxrun} maxFrameBytes={maxframe} "
                      f"avgBR={avgbr} rate={rate}")
        elif typ == b"data":
            data_start = body + 4
            data_size = size - 4
            print(f"    data payload starts={data_start} payloadSize={data_size}")
        elif typ == b"pakt":
            npack, nvalid = struct.unpack_from(">QQ", d, body)
            prime, remain = struct.unpack_from(">II", d, body + 16)
            print(f"    pakt: numPackets={npack} validFrames={nvalid} priming={prime} remainder={remain}")
            p = body + 24
            sizes = []
            for i in range(min(npack, 12)):
                v, adv = ber(d, p)
                p += adv
                sizes.append(v)
            print(f"    first packet sizes: {sizes}")
            pakt_hdr = (body + 24, npack)
        off = body + size
    if pakt_hdr and data_start is not None:
        p, npack = pakt_hdr
        total = 0
        all_sizes = []
        for _ in range(npack):
            v, adv = ber(d, p)
            p += adv
            all_sizes.append(v)
            total += v
        print(f"  packets={len(all_sizes)} sumPacketBytes={total} dataPayload={data_size} "
              f"match={total == data_size}")
        print(f"  min={min(all_sizes)} max={max(all_sizes)}")


if __name__ == "__main__":
    for a in sys.argv[1:]:
        main(a)
